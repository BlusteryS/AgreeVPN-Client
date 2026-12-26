#pragma once
#include <QObject>
#include <QJsonObject>
class Check final : public QObject {
    Q_OBJECT
  private slots:
    void rules();
    void startup();
    void probe();
    void endpoint();
    void geo();
    void updates();
    void links();
    void screens();
    void challenge();
  private:
    void checkCore(const QJsonObject &conf);
};
