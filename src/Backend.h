#pragma once
#include "Profile.h"
#include <QLocalSocket>
#include <QObject>
#include <QProcess>

class Backend final : public QObject {
    Q_OBJECT
  public:
    Backend();
    ~Backend() override;
    void start(TunnelPayload data);
    void stop();
    void restart();
    void switchLocation(QJsonObject profile);
  signals:
    void running(QString warning = {});
    void lost();
    void failed(QString reason);

  private:
    QProcess runner;
#ifdef Q_OS_ANDROID
    int vpnFd = -1;
    int session = 0;
    int launchId = 0;
    void attach(int fd);
#endif
    QByteArray payload;
    bool stopping = false;
#ifndef Q_OS_ANDROID
    QLocalSocket peer;
#endif
};
