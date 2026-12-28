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

#if defined(Q_OS_MACOS) || (defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID))
inline void routeTunnelDns(QJsonObject &config, bool ipv6) {
#ifdef Q_OS_MACOS
    // Darwin assigns .2 to the host. The remote end of the utun pair is .1.
    Q_UNUSED(ipv6);
    QJsonArray targets{"172.31.253.1/32"};
#else
    QJsonArray targets{"172.31.253.2/32"};
    if (ipv6)
        targets.append("fd69:6167:7265::2/128");
#endif
    auto routing = config["routing"].toObject();
    auto rules = routing["rules"].toArray();
    // The subscription directs private IPs outside the tunnel. This address is internal to Xray.
    rules.prepend(QJsonObject{{"type", "field"}, {"inboundTag", QJsonArray{"tun-in"}},
                              {"ip", targets}, {"network", "tcp,udp"},
                              {"port", "53"}, {"outboundTag", "tun-dns"}});
    routing["rules"] = rules;
    config["routing"] = routing;
    auto outputs = config["outbounds"].toArray();
    outputs.append(QJsonObject{{"tag", "tun-dns"}, {"protocol", "dns"}});
    config["outbounds"] = outputs;
}
#endif

inline QByteArray tunnelConfig(const QJsonObject &envelope, TunOptions options = {}) {
    const auto supplied = envelope["profile"].toObject();
    const auto inputs = supplied["inbounds"].toArray();
    if (inputs.size() != 1 || inputs.first().toObject()["protocol"] != "tun")
        return {};
    auto outbounds = supplied["outbounds"].toArray();
    if (outbounds.isEmpty() || outbounds.size() > 128)
        return {};
    if (!portableSettings(outbounds))
        return {};
    for (qsizetype i = 0; i < outbounds.size(); ++i) {
        auto out = outbounds.at(i).toObject();
        if (out["tag"] == "tun-dns")
            return {};
        const auto protocol = out["protocol"].toString();
        if (protocol == "vless") {
            if (!Profile::normalizeEndpoint(out))
                return {};
            outbounds[i] = out;
            const auto settings = out["settings"].toObject();
            const auto stream = out["streamSettings"].toObject();
            // DNS resolution belongs to the unprivileged client, before the tunnel starts.
            if (!Profile::usableAddress(QHostAddress(settings["address"].toString())) ||
                (stream["security"] != "reality" && stream["security"] != "tls"))
                return {};
        } else if (protocol != "freedom" && protocol != "blackhole" && protocol != "dns") {
            return {};
        }
    }
    QJsonObject config;
    for (const auto &key : {"dns", "routing", "policy", "burstObservatory", "observatory"})
        if (supplied.contains(key))
            config[key] = supplied[key];
    if (!portableSettings(config))
        return {};
    for (const auto &rule : config["routing"].toObject()["rules"].toArray())
        if (rule.toObject()["outboundTag"] == "tun-dns")
            return {};
    config["outbounds"] = outbounds;
    config["inbounds"] = QJsonArray{Profile::tun(options)};
#if defined(Q_OS_MACOS) || (defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID))
    routeTunnelDns(config, options.ipv6);
#endif
    config["log"] = QJsonObject{{"loglevel","warning"},{"access","none"}};
    return QJsonDocument(config).toJson(QJsonDocument::Compact);
}
