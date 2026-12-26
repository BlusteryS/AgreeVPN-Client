#pragma once
#include <QJsonObject>
#include <QHostAddress>
#include <QUrl>
#include <QVariantMap>

struct GeoAsset {
    QString name;
    QUrl url;
    QByteArray version;
    bool matches(const QByteArray &bytes) const;
};

struct TunOptions {
    bool ipv6 = true;
    bool managedDns = true;
};

struct Profile {
    QString name;
    QJsonObject config;
    static QJsonObject tun(TunOptions options = {});
    static bool usableAddress(const QHostAddress &ip);
    static bool normalizeEndpoint(QJsonObject &out);
    QVariantMap location() const;
    static QList<GeoAsset> assets(const QByteArray &routingHeader);
    static QList<Profile> parse(const QByteArray &subscription);
    static bool trusted(const QUrl &url);
};

struct TunnelPayload {
    QJsonObject profile;
    QList<QByteArray> databases;
};
Q_DECLARE_METATYPE(TunnelPayload)
