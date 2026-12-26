#pragma once
#include "Release.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QProcess>
#include <QSaveFile>
#include <QTimer>

class Updater final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool required READ required NOTIFY changed)
    Q_PROPERTY(QString version READ version NOTIFY changed)
    Q_PROPERTY(QString message MEMBER message NOTIFY changed)
    Q_PROPERTY(int progress MEMBER progress NOTIFY changed)
    Q_PROPERTY(bool busy MEMBER busy NOTIFY changed)
  public:
    Updater();
    void start();
    void check();
    bool required() const { return !release.digest.isEmpty(); }
    QString version() const { return release.version.toString(); }
    Q_INVOKABLE void retry();
    Q_INVOKABLE void openRelease();
    bool relaunch() const;
  signals:
    void changed();
    void mandatory();

  private:
    void accept(const QByteArray &manifest);
    void download();
    void failed(const QString &reason);
    void install();
    void restart(const QString &executable);
    QString target() const;
    QNetworkReply *get(const QString &resource);
    const QString package = Release::packageName();
    const QVersionNumber installed = QVersionNumber::fromString(AGREE_VERSION);
    Release release;
    QElapsedTimer lastCheck;
    QTimer timer;
    QNetworkAccessManager network;
    QSaveFile output;
    QCryptographicHash hash{QCryptographicHash::Sha256};
    QProcess installer;
    QString message, restartPath;
    bool checking = false, busy = false;
    int progress = -1;
};
