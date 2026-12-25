#include "ConnectionProbe.h"
#include <QJsonArray>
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
