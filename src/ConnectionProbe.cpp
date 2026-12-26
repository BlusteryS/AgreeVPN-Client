#include "ConnectionProbe.h"
#include <QJsonArray>
#include <QNetworkProxy>
#include <QTcpServer>

namespace {
constexpr std::array hosts{"connectivitycheck.gstatic.com", "cp.cloudflare.com"};
}

bool ConnectionProbe::routeThroughCore(QJsonObject &profile) {
    // Loopback can reach exactly two TLS destinations, never a general purpose proxy.
    std::array<QTcpServer, hosts.size()> reservations;
    auto inputs = profile["inbounds"].toArray();
    for (size_t i = 0; i < hosts.size(); ++i) {
        if (!reservations[i].listen(QHostAddress::LocalHost, 0))
            return false;
        ports[i] = reservations[i].serverPort();
        const QJsonObject target{{"network", "tcp"}, {"address", hosts[i]}, {"port", 443}};
        inputs.append(QJsonObject{{"tag", QString("health-%1").arg(i)}, {"protocol", "tunnel"},
                                  {"listen", "127.0.0.1"}, {"port", ports[i]}, {"settings", target}});
    }
    profile["inbounds"] = inputs;
    return true;
}

QNetworkRequest ConnectionProbe::request(int attempt) const {
    const auto i = size_t(attempt) % hosts.size();
    QUrl url(QString("https://%1/generate_204").arg(hosts[i]));
    if (ports[i]) {
        url.setHost("127.0.0.1");
        url.setPort(ports[i]);
    }
    QNetworkRequest request(url);
    if (ports[i]) {
        request.setPeerVerifyName(hosts[i]);
        request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
        request.setRawHeader("Host", hosts[i]);
    }
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(7000);
    return request;
}

ConnectionProbe::ConnectionProbe() {
    network.setProxy(QNetworkProxy::NoProxy);
    alternate.setSingleShot(true);
    deadline.setSingleShot(true);
    connect(&alternate, &QTimer::timeout, this, [this] { launch(1 - preferred); });
    connect(&deadline, &QTimer::timeout, this, [this] {
        cancel();
        emit finished(false);
    });
}

void ConnectionProbe::start() {
    if (active())
        return;
    // Never validate a new route over a socket retained from the previous one.
    network.clearConnectionCache();
    alternate.start(1200);
    deadline.start(10000);
    launch(preferred);
}

void ConnectionProbe::cancel() {
    alternate.stop();
    deadline.stop();
    for (auto &reply : replies) {
        if (auto *r = reply.data()) {
            reply = nullptr;
            r->abort();
        }
    }
}

void ConnectionProbe::launch(int index) {
    auto *r = network.get(request(index));
    replies[index] = r;
    connect(r, &QNetworkReply::finished, this, [this, index, r] {
        r->deleteLater();
        if (replies[index] != r)
            return;
        replies[index] = nullptr;
        if (r->error() == QNetworkReply::NoError &&
            r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 204) {
            preferred = index;
            cancel();
            emit finished(true);
        } else if (alternate.isActive()) {
            alternate.stop();
            launch(1 - preferred);
        } else if (!active()) {
            deadline.stop();
            emit finished(false);
        }
    });
}
