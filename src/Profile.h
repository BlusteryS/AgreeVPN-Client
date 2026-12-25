#pragma once
#include <QJsonObject>
#include <QUrl>
#include <QVariantMap>

struct GeoAsset {
    QString name;
    QUrl url;
    QByteArray version;
    bool matches(const QByteArray &bytes) const;
};

struct Profile {
    QString name;
    QJsonObject config;
    static QJsonObject tun();
    QVariantMap location() const;
    static QList<GeoAsset> assets(const QByteArray &routingHeader);
    static QList<Profile> parse(const QByteArray &subscription);
    static bool trusted(const QUrl &url);
};
