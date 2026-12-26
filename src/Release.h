#pragma once
#include <QByteArray>
#include <QString>
#include <QVersionNumber>

struct Release {
    QVersionNumber version;
    QByteArray digest;

    bool newerThan(const QVersionNumber &other) const { return version > other; }
    static Release verify(const QByteArray &manifest, const QString &package, const QByteArray &publicKey);
    static QString packageName();
};
