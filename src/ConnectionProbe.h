#pragma once
#include <QJsonObject>
#include <QNetworkRequest>
#include <array>

class ConnectionProbe {
  public:
    // Only needed on Android, where VpnService excludes the UID shared with Xray.
    bool routeThroughCore(QJsonObject &profile);
    QNetworkRequest request(int attempt) const;
  private:
    std::array<quint16, 2> ports{};
};
