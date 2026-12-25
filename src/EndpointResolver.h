#pragma once
#include <QJsonObject>
#include <QObject>

// Resolve server names while the OS resolver is still reachable.
// The subscription is unchanged. Only the copy handed to this connection is updated.
class EndpointResolver final : public QObject {
    Q_OBJECT
  public:
    void prepare(QByteArray data);
    void cancel();
  signals:
    void prepared(QByteArray data);
    void failed(QString message);
  private:
    void resolveNext(QJsonObject envelope);
    int lookup = -1;
};
