#pragma once
#include "Profile.h"

struct Snapshot {
    QString label;
    QByteArray subscription, routing;
    QList<Profile> profiles;
    QList<GeoAsset> assets;
    QList<QByteArray> databases;
    qint64 validUntil = 0;
    int refreshSeconds = 3600;

    bool parse();
    bool usable() const;
    static Snapshot load(const QByteArray &credential);
    void save(const QByteArray &credential) const;
    static void remove();
    static QByteArray readGeo(const GeoAsset &asset);
};
