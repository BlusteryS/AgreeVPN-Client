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

QJsonObject Profile::tun(TunOptions options) {
    QJsonObject settings{{"mtu", 1400}};
#ifdef Q_OS_ANDROID
    Q_UNUSED(options);
#else
    QJsonArray gateways{"172.31.253.1/30"};
#ifdef Q_OS_MACOS
    // Darwin's Xray backend expands /0 into protected routes, leaving the
    // physical default route available for sockets bound to the uplink.
    QJsonArray routes{"0.0.0.0/0"};
    if (options.ipv6)
        routes.append("::/0");
#else
    QJsonArray routes{"0.0.0.0/1", "128.0.0.0/1"};
    if (options.ipv6) {
        gateways.append("fd69:6167:7265::1/126");
        routes.append("::/1");
        routes.append("8000::/1");
    }
#endif
    settings["gateway"] = gateways;
    settings["autoSystemRoutingTable"] = routes;
    settings["autoOutboundsInterface"] = "auto";
#if defined(Q_OS_LINUX)
    settings["name"] = "agreevpn0";
    if (options.managedDns)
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

bool Profile::usableAddress(const QHostAddress &ip) {
    if (ip.isNull() || ip.isLoopback() || ip.isMulticast() || ip.isLinkLocal() || !ip.scopeId().isEmpty())
        return false;
    bool v4 = false;
    const auto addr = ip.toIPv4Address(&v4);
    return v4 ? addr != 0 && addr != 0xffffffffu : ip != QHostAddress::AnyIPv6;
}

static bool validHost(const QString &host) {
    if (host.isEmpty() || host.size() > 253 || host != host.trimmed())
        return false;
    const QHostAddress ip(host);
    if (!ip.isNull())
        return Profile::usableAddress(ip);
    static const QRegularExpression label(R"(\A[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?\z)");
    const auto parts = host.split('.');
    if (parts.size() < 2 || !parts.last().contains(QRegularExpression("[A-Za-z]")))
        return false;
    for (const auto &part : parts)
        if (!label.match(part).hasMatch())
            return false;
    return true;
}

// Convert one VLESS server and one user to Xray's flat form, preserving stream settings.
bool Profile::normalizeEndpoint(QJsonObject &out) {
    auto settings = out["settings"].toObject();
    if (settings.contains("vnext")) {
        const auto servers = settings["vnext"].toArray();
        if (settings.size() != 1 || servers.size() != 1)
            return false;
        const auto server = servers.first().toObject();
        const auto users = server["users"].toArray();
        if (users.size() != 1)
            return false;
        settings = users.first().toObject();
        if (settings.contains("vnext") || settings.contains("address") || settings.contains("port"))
            return false;
        settings["address"] = server["address"];
        settings["port"] = server["port"];
    }
    const int port = settings["port"].toInt();
    if (settings["id"].toString().trimmed().isEmpty() || !validHost(settings["address"].toString()) ||
        port < 1 || port > 65535)
        return false;
    out["settings"] = settings;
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
