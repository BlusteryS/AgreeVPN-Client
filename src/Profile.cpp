#include "Profile.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUrlQuery>

bool Profile::trusted(const QUrl &url) {
    return url.isValid() && url.scheme() == "https" && url.host() == "sub.tindapp.com" &&
           url.port(443) == 443 && url.userInfo().isEmpty() && !url.hasFragment();
}

bool GeoAsset::matches(const QByteArray &bytes) const {
    return !bytes.isEmpty() && version.size() == 16 &&
           QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().startsWith(version);
}

QList<GeoAsset> Profile::assets(const QByteArray &header) {
    const QByteArray prefix = "happ://routing/onadd/";
    if (!header.startsWith(prefix))
        return {};
    auto routing = QJsonDocument::fromJson(QByteArray::fromBase64(header.mid(prefix.size()))).object();
    QList<GeoAsset> files;
    for (QString key : {QStringLiteral("Geoip"), QStringLiteral("Geosite")}) {
        QString name = key.toLower() + ".dat";
        QUrl url(routing[key + "url"].toString(), QUrl::StrictMode);
        auto version = QUrlQuery(url).queryItemValue("v");
        if (!trusted(url) || url.path() != "/geo/" + name ||
            !QRegularExpression("^[a-f0-9]{16}$").match(version).hasMatch())
            return {};
        files.append({name, url, version.toLatin1()});
    }
    return files;
}

#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
// Xray advertises the address immediately after the TUN gateway to systemd-resolved.
static void routeTunnelDns(QJsonObject &config) {
    auto routing = config["routing"].toObject();
    auto rules = routing["rules"].toArray();
    // The subscription directs private IPs outside the tunnel. This address is internal to Xray.
    rules.prepend(QJsonObject{{"type", "field"}, {"inboundTag", QJsonArray{"tun-in"}},
                              {"ip", QJsonArray{"172.31.253.2/32"}}, {"network", "tcp,udp"},
                              {"port", "53"}, {"outboundTag", "tun-dns"}});
    routing["rules"] = rules;
    config["routing"] = routing;
    auto outputs = config["outbounds"].toArray();
    outputs.append(QJsonObject{{"tag", "tun-dns"}, {"protocol", "dns"}});
    config["outbounds"] = outputs;
}
#endif

QJsonObject Profile::tun() {
    QJsonObject settings{{"mtu", 1400}};
#ifndef Q_OS_ANDROID
    settings["gateway"] = QJsonArray{"172.31.253.1/30", "fd69:6167:7265::1/126"};
    settings["autoSystemRoutingTable"] = QJsonArray{"0.0.0.0/1", "128.0.0.0/1", "::/1", "8000::/1"};
    settings["autoOutboundsInterface"] = "auto";
#if defined(Q_OS_LINUX)
    settings["name"] = "agreevpn0";
    settings["autoSystemDnsToGateway"] = true;
#elif defined(Q_OS_WIN)
    settings["name"] = "AgreeVPN";
    settings["dns"] = QJsonArray{"1.1.1.1", "8.8.8.8"};
    settings["autoSystemWfpBlockLeak"] = QJsonArray{"dns", "misconfigtun"};
#endif
#endif
    return {
        {"tag", "tun-in"},
        {"protocol", "tun"},
        {"settings", settings},
        {"sniffing", QJsonObject{{"enabled", true}, {"destOverride", QJsonArray{"http", "tls", "quic"}}}}};
}

// The subscription endpoint uses Happ's nested VLESS wire format.
// Xray accepts exactly one endpoint and user per outbound.
static bool normalizeEndpoint(QJsonObject &out) {
    auto endpoints = out["settings"].toObject()["vnext"].toArray();
    if (endpoints.size() != 1)
        return false;
    auto server = endpoints.first().toObject();
    auto users = server["users"].toArray();
    if (users.size() != 1)
        return false;
    auto user = users.first().toObject();
    int port = server["port"].toInt();
    if (user["id"].toString().isEmpty() || server["address"].toString().isEmpty() || port < 1 || port > 65535)
        return false;
    user["address"] = server["address"];
    user["port"] = port;
    out["settings"] = user;
    return true;
}

QList<Profile> Profile::parse(const QByteArray &bytes) {
    QList<Profile> list;
    for (const auto &value : QJsonDocument::fromJson(bytes).array()) {
        auto source = value.toObject();
        auto name = source["remarks"].toString().trimmed();
        auto rules = source["routing"].toObject()["rules"].toArray();
        auto outbound = source["outbounds"].toArray();
        bool vless = false, valid = true, ip = false, site = false;
        for (qsizetype i = 0; i < outbound.size(); ++i) {
            auto out = outbound.at(i).toObject();
            QString protocol = out["protocol"].toString();
            if (protocol == "vless") {
                if (!normalizeEndpoint(out)) {
                    valid = false;
                    break;
                }
                outbound[i] = out;
                vless = true;
            } else if (protocol != "freedom" && protocol != "blackhole" && protocol != "dns")
                valid = false;
        }
        for (const auto &r : rules) {
            const auto rule = r.toObject();
            if (rule["outboundTag"] != "DIRECT")
                continue;
            ip |= rule["ip"].toArray().contains("geoip:agreevpn");
            site |= rule["domain"].toArray().contains("geosite:agreevpn");
        }
        if (!valid || !vless || !ip || !site || name.isEmpty())
            continue;
        QJsonObject config{{"inbounds", QJsonArray{tun()}}, {"log", QJsonObject{{"loglevel", "warning"}}}};
        config["outbounds"] = outbound;
        for (const auto &key : {"dns", "routing", "policy", "burstObservatory", "observatory"})
            if (source.contains(key))
                config[key] = source[key];
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
        routeTunnelDns(config);
#endif
        list.append({name, config});
    }
    return list;
}

QVariantMap Profile::location() const {
    // Match a pair of regional indicators only at the start of the displayed name.
    static const QRegularExpression prefix(
        QStringLiteral(R"(^([\x{1F1E6}-\x{1F1FF}]{2})\x{FE0F}?)"));
    QString title = name.simplified();
    const auto match = prefix.match(title);
    QString icon, flag;
    if (match.hasMatch()) {
        flag = match.captured(1);
        title = title.mid(match.capturedLength()).trimmed();
        QString code;
        for (char32_t c : flag.toUcs4())
            code += QChar(char16_t('a' + c - 0x1f1e6));
        const QString path = ":/assets/flags/" + code + ".svg";
        if (QFile::exists(path))
            icon = "qrc" + path;
    }
    if (title.startsWith(QStringLiteral("✨")))
        title = title.mid(1).trimmed();
    return {{"title", title.isEmpty() ? name : title}, {"flag", flag}, {"icon", icon}};
}
