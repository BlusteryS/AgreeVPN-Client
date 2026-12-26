#pragma once
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QTimer>
#include <array>

class ConnectionProbe final : public QObject {
    Q_OBJECT
  public:
    ConnectionProbe();
    // Android excludes the UID shared with Xray from VpnService.
    bool routeThroughCore(QJsonObject &profile);
    QNetworkRequest request(int attempt) const;
    void start();
    void cancel();
    bool active() const { return replies[0] || replies[1]; }
  signals:
    void finished(bool success);
  private:
    void launch(int index);
    QNetworkAccessManager network;
    std::array<quint16, 2> ports{};
    std::array<QPointer<QNetworkReply>, 2> replies;
    QTimer alternate, deadline;
    int preferred = 0;
};
