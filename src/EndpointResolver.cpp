#include "EndpointResolver.h"
#include <QHostInfo>
#include <QJsonArray>
#include <QNetworkInterface>
#include <utility>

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
    const auto active = std::exchange(lookups, {});
    pending = {};
    for (auto id : active.keys())
        QHostInfo::abortHostLookup(id);
}

void EndpointResolver::prepare(TunnelPayload data) {
    cancel();
    QHash<QString, QList<qsizetype>> names;
    const auto outputs = data.profile["outbounds"].toArray();
    for (qsizetype i = 0; i < outputs.size(); ++i) {
        const auto out = outputs.at(i).toObject();
        if (out["protocol"] != "vless")
            continue;
        const auto name = out["settings"].toObject()["address"].toString();
        if (QHostAddress(name).isNull())
            names[name.toLower()].append(i);
    }
    if (names.isEmpty()) {
        emit prepared(std::move(data));
        return;
    }
    pending = std::move(data);
    for (auto it = names.cbegin(); it != names.cend(); ++it) {
        const auto id = QHostInfo::lookupHost(it.key(), this, &EndpointResolver::resolved);
        lookups.insert(id, it.value());
    }
}

void EndpointResolver::resolved(const QHostInfo &result) {
    const auto indexes = lookups.take(result.lookupId());
    if (indexes.isEmpty())
        return;
    const auto ip = selectAddress(result.addresses());
    if (ip.isNull()) {
        cancel();
        emit failed("Не удалось определить IP локации. Проверьте подключение к сети.");
        return;
    }
    auto outputs = pending.profile.take("outbounds").toArray();
    for (const auto i : indexes) {
        auto out = outputs.at(i).toObject();
        auto settings = out["settings"].toObject();
        settings["address"] = ip.toString();
        out["settings"] = settings;
        outputs[i] = out;
    }
    pending.profile["outbounds"] = outputs;
    if (lookups.isEmpty())
        emit prepared(std::exchange(pending, {}));
}
