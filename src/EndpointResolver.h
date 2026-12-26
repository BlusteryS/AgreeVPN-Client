#pragma once
#include "Profile.h"
#include <QHash>
#include <QObject>

class QHostInfo;

// Resolve each distinct server once. Never modify the cached subscription.
class EndpointResolver final : public QObject {
    Q_OBJECT
  public:
    void prepare(TunnelPayload data);
    void cancel();
  signals:
    void prepared(TunnelPayload data);
    void failed(QString message);
  private:
    void resolved(const QHostInfo &result);
    TunnelPayload pending;
    QHash<int, QList<qsizetype>> lookups;
};
