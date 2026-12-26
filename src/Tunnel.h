#pragma once
#include "Backend.h"
#include "ConnectionProbe.h"
#include "EndpointResolver.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QTimer>

class Tunnel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state MEMBER state NOTIFY changed)
    Q_PROPERTY(QString warning MEMBER warning NOTIFY changed)
    Q_PROPERTY(QString error MEMBER error NOTIFY changed)
  public:
    Tunnel();
    void start(QByteArray data);
    Q_INVOKABLE void stop();
  signals:
    void changed();

  private:
    ConnectionProbe health;
    Backend backend;
    EndpointResolver resolver;
    bool switching = false;
    QNetworkAccessManager network;
    QPointer<QNetworkReply> request;
    QTimer clock;
    QString state = "off", error, warning;
    int attempts = 0, failures = 0;
    bool ready = false;
    void probe();
    void recover();
    void fail(QString reason);
    void cancelProbe();
    void setState(QString next);
};
