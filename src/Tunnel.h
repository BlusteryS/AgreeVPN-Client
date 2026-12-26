#pragma once
#include "Backend.h"
#include "ConnectionProbe.h"
#include "EndpointResolver.h"
#include <QDateTime>
#include <QTimer>

class Tunnel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state MEMBER state NOTIFY changed)
    Q_PROPERTY(QString warning MEMBER warning NOTIFY changed)
    Q_PROPERTY(QString error MEMBER error NOTIFY changed)
  public:
    Tunnel();
    void start(TunnelPayload data);
    Q_INVOKABLE void stop();
  signals:
    void changed();

  private:
    ConnectionProbe health;
    Backend backend;
    EndpointResolver resolver;
    bool switching = false;
    QTimer clock;
    QString state = "off", error, warning;
    QDateTime lastSuccess;
    int attempts = 0;
    bool ready = false;
    void networkChanged();
    void waitForNetwork();
    void probe();
    void recover();
    void fail(QString reason);
    void setState(QString next);
};
