#pragma once
#include "Release.h"
#include "UpdateKey.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QNetworkAccessManager>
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
    explicit Updater(QNetworkAccessManager &manager, QByteArray key = QByteArray::fromHex(UpdatePublicKey));
    void start();
    void check();
    bool required() const { return !release.digest.isEmpty(); }
    QString version() const { return release.version.toString(); }
    Q_INVOKABLE void retry();
    Q_INVOKABLE void openRelease();
    void failed(const QString &reason);
  signals:
    void changed();
    void mandatory();
    void verified(QString file);

  private:
    void accept(const QByteArray &manifest);
    void download();
    void install();
    QString target() const;
    QNetworkReply *get(const QString &resource);
    const QString package = Release::packageName();
    const QVersionNumber installed = QVersionNumber::fromString(AGREE_VERSION);
    Release release;
    QElapsedTimer lastCheck;
    QTimer timer;
    QNetworkAccessManager &network;
    const QByteArray publicKey;
    QSaveFile output;
    QCryptographicHash hash{QCryptographicHash::Sha256};
    QString message;
    bool checking = false, busy = false;
    int progress = -1;
};
