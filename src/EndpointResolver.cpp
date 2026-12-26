#include "EndpointResolver.h"
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>

#include "Profile.h"
#include <QNetworkInterface>

namespace {
QHostAddress selectAddress(const QList<QHostAddress> &addresses) {
    QHostAddress v4, v6;
    for (const auto &ip : addresses) {
        if (!Profile::usableAddress(ip))
            continue;
        auto &candidate = ip.protocol() == QAbstractSocket::IPv4Protocol ? v4 : v6;
        if (candidate.isNull())
            candidate = ip;
    }
    if (v4.isNull() || v6.isNull())
        return v4.isNull() ? v6 : v4;
    for (const auto &ip : QNetworkInterface::allAddresses())
        if (ip.protocol() == QAbstractSocket::IPv4Protocol && Profile::usableAddress(ip) &&
            ip != QHostAddress("172.31.253.1"))
            return v4;
    return v6;
}
} // namespace

void EndpointResolver::cancel() {
    if (lookup != -1) {
        QHostInfo::abortHostLookup(lookup);
        lookup = -1;
    }
}

void EndpointResolver::prepare(QByteArray data) {
    cancel();
    resolveNext(QJsonDocument::fromJson(data).object());
}

void EndpointResolver::resolveNext(QJsonObject envelope) {
    const auto outputs = envelope["profile"].toObject()["outbounds"].toArray();
    for (qsizetype i = 0; i < outputs.size(); ++i) {
        const auto out = outputs.at(i).toObject();
        if (out["protocol"] != "vless")
            continue;
        const QString name = out["settings"].toObject()["address"].toString();
        if (!QHostAddress(name).isNull())
            continue;
        lookup = QHostInfo::lookupHost(name, this, [this, envelope, i](const QHostInfo &result) mutable {
            if (lookup != result.lookupId())
                return;
            lookup = -1;
            const auto ip = selectAddress(result.addresses());
            if (!ip.isNull()) {
                auto profile = envelope["profile"].toObject();
                auto outputs = profile["outbounds"].toArray();
                auto out = outputs.at(i).toObject();
                auto settings = out["settings"].toObject();
                settings["address"] = ip.toString();
                out["settings"] = settings;
                outputs[i] = out;
                profile["outbounds"] = outputs;
                envelope["profile"] = profile;
                resolveNext(std::move(envelope));
                return;
            }
            emit failed("Не удалось определить IP локации. Проверьте подключение к сети.");
        });
        return;
    }
    emit prepared(QJsonDocument(envelope).toJson(QJsonDocument::Compact));
}
