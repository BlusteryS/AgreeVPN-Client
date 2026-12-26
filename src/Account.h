#pragma once
#include "Snapshot.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QThreadPool>
#include <QTimer>
#include <QWebSocket>

class Account final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString page MEMBER page NOTIFY changed)
    Q_PROPERTY(QString error MEMBER error NOTIFY changed)
    Q_PROPERTY(QString provider MEMBER provider NOTIFY changed)
    Q_PROPERTY(QString code MEMBER code NOTIFY changed)
    Q_PROPERTY(QString label MEMBER label NOTIFY changed)
    Q_PROPERTY(QVariantList locations MEMBER locations NOTIFY changed)
    Q_PROPERTY(int selected READ selected WRITE choose NOTIFY changed)
  public:
    Account();
    Q_INVOKABLE void start();
    Q_INVOKABLE void login(QString platform);
    Q_INVOKABLE void showLinkForm();
    Q_INVOKABLE void loginByLink(const QString &input);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void openBot();
    Q_INVOKABLE void copyCode();
    Q_INVOKABLE void logout();
    Q_INVOKABLE void openAccount();
    Q_INVOKABLE void activate(bool switching = false);
    int selected() const { return index; }
    void choose(int i);
    QByteArray payload(bool switching = false) const;
  signals:
    void changed();
    void signedOut();
    void connectRequested(QByteArray payload);

  private:
    using Handler = std::function<void(QNetworkReply *)>;
    void request(QUrl url, Handler done, QByteArray method = "GET", bool profile = false,
                 const QByteArray &body = {});
    void check();
    void listen();
    void dashboard();
    void fetchSubscription(const QUrl &url);
    void prepareDatabases();
    void publish(Snapshot data);
    void rejectAccess(QString message);
    void clearCache();
    void fail(QString message);
    void reset(bool keepHome = false);
    void clearAccount(const QString &nextPage, const QString &message = {});
    void store(QByteArray credential);
    QString memberToken;
    QString page = "busy", error, provider, code, label;
    int index = 0, generation = 0, delay = 750;
    bool checking = false, pending = false;
    QByteArray credential;
    Snapshot current, incoming;
    int remaining = 0;
    QNetworkAccessManager api;
    QWebSocket socket;
    QTimer expiry, retry, refresh, lifetime;
    QThreadPool vault;
    QVariantList locations;
};
