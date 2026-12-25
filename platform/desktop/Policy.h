#pragma once
#include "Profile.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QHostAddress>

// The network service never accepts executable paths, file logging, listeners,
// extra APIs, client certificates or caller-supplied OS routing settings.
inline bool portableSettings(const QJsonValue &item, int depth = 0) {
    if (depth > 32)
        return false;
    if (item.isObject()) {
        const auto obj = item.toObject();
        for (auto i = obj.begin(); i != obj.end(); ++i) {
            const auto key = i.key().toLower();
            if (key.contains("file") || key == "certificates" || key == "masterkeylog" ||
                key == "sockopt" || key == "dialerproxy" || key == "proxysettings" ||
                !portableSettings(i.value(), depth + 1))
                return false;
        }
    } else if (item.isArray()) {
        for (const auto &v : item.toArray())
            if (!portableSettings(v, depth + 1))
                return false;
    } else if (item.isString()) {
        const auto str = item.toString();
        if (str.contains("ext:", Qt::CaseInsensitive) || str.contains("ext-ip:", Qt::CaseInsensitive) ||
            str.contains("ext-domain:", Qt::CaseInsensitive) || str.contains(QChar::Null))
            return false;
    }
    return true;
}

inline QByteArray tunnelConfig(const QJsonObject &envelope) {
    const auto supplied = envelope["profile"].toObject();
    const auto inputs = supplied["inbounds"].toArray();
    if (inputs.size() != 1 || inputs.first().toObject()["protocol"] != "tun")
        return {};
    const auto outbounds = supplied["outbounds"].toArray();
    if (outbounds.isEmpty() || outbounds.size() > 128)
        return {};
    for (const auto &value : outbounds) {
        const auto out = value.toObject();
        const auto protocol = out["protocol"].toString();
        if (protocol == "vless") {
            const auto settings = out["settings"].toObject();
            const auto stream = out["streamSettings"].toObject();
            if (QHostAddress(settings["address"].toString()).protocol() != QAbstractSocket::IPv4Protocol ||
                (stream["security"] != "reality" && stream["security"] != "tls"))
                return {};
        } else if (protocol != "freedom" && protocol != "blackhole" && protocol != "dns") {
            return {};
        }
    }
    QJsonObject config;
    for (const auto &key : {"dns", "routing", "outbounds", "policy", "burstObservatory", "observatory"})
        if (supplied.contains(key))
            config[key] = supplied[key];
    if (!portableSettings(config))
        return {};
    config["inbounds"] = QJsonArray{Profile::tun()};
    config["log"] = QJsonObject{{"loglevel","warning"},{"access","none"}};
    return QJsonDocument(config).toJson(QJsonDocument::Compact);
}
