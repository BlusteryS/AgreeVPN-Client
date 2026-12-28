#include "Tunnel.h"
#include <QGuiApplication>
#include <QNetworkInformation>
#include <QNetworkInterface>
#include <QRandomGenerator>
#ifdef Q_OS_MACOS
#include <QNetworkProxy>
#include <QUdpSocket>
#endif

namespace {
bool offline() {
    auto *info = QNetworkInformation::instance();
    return info && info->reachability() == QNetworkInformation::Reachability::Disconnected;
}
bool tunReady() {
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    auto nic = QNetworkInterface::interfaceFromName("agreevpn0");
    return nic.flags().testFlag(QNetworkInterface::IsUp) && !nic.addressEntries().isEmpty();
#elif defined(Q_OS_MACOS)
    const QHostAddress local("172.31.253.2");
    for (const auto &nic : QNetworkInterface::allInterfaces()) {
        if (!nic.name().startsWith("utun") || !nic.flags().testFlag(QNetworkInterface::IsUp))
            continue;
        for (const auto &entry : nic.addressEntries()) {
            if (entry.ip() != local)
                continue;
            // UDP connect selects the source address without transmitting a packet.
            // Check both halves of IPv4 before accepting a successful web probe.
            for (const auto &ip : {"1.1.1.1", "149.112.112.112"}) {
                QUdpSocket route;
                route.setProxy(QNetworkProxy::NoProxy);
                route.connectToHost(QHostAddress(ip), 53);
                if (route.state() != QAbstractSocket::ConnectedState || route.localAddress() != local)
                    return false;
            }
            return true;
        }
    }
    return false;
#else
    return true;
#endif
}
} // namespace
Tunnel::Tunnel() {
    clock.setSingleShot(true);
    connect(&health, &ConnectionProbe::finished, this, [this](bool success) {
        if (!success || !ready || !tunReady()) {
            recover();
            return;
        }
        lastSuccess = QDateTime::currentDateTimeUtc();
        attempts = 0;
        setState("on");
        clock.start(45000);
    });
    connect(&resolver, &EndpointResolver::failed, this, &Tunnel::fail);
    connect(&resolver, &EndpointResolver::prepared, this, [this](TunnelPayload data) {
#ifdef Q_OS_ANDROID
        if (!health.routeThroughCore(data.profile)) {
            fail("Не удалось запустить проверку соединения.");
            return;
        }
#endif
        if (switching) {
            clock.start(15000);
            backend.switchLocation(std::move(data.profile));
        } else {
            clock.start(90000);
            backend.start(std::move(data));
        }
    });
    connect(&backend, &Backend::failed, this, &Tunnel::fail);
    connect(&backend, &Backend::running, this, [this](const QString &notice) {
        if (state == "off")
            return;
        warning = notice;
        ready = true;
        clock.stop();
        probe();
    });
    connect(&backend, &Backend::lost, this, [this] {
        if (state == "off")
            return;
        ready = false;
        recover();
    });
    connect(&clock, &QTimer::timeout, this, [this] {
        if (state == "off")
            return;
        // A timeout before the backend has received its first profile must never
        // send "restart" to an uninitialized service.
        if (state == "connecting" && !ready) {
            fail("Запуск VPN занял слишком много времени.");
            return;
        }
        if (offline()) {
            waitForNetwork();
        } else if (state == "retry") {
            ready = false;
            setState("connecting");
            clock.start(15000);
            backend.restart();
        } else if (!ready) {
            recover();
        } else {
            // Wi-Fi may have been lost briefly. Reuse a healthy TUN after wake.
            probe();
        }
    });
    QNetworkInformation::loadDefaultBackend();
    if (auto *info = QNetworkInformation::instance())
        connect(info, &QNetworkInformation::reachabilityChanged, this, &Tunnel::networkChanged);
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState s) {
        if (s == Qt::ApplicationActive && state == "on" && !health.active() &&
            lastSuccess.secsTo(QDateTime::currentDateTimeUtc()) >= 45)
            clock.start(0);
    });
}
void Tunnel::networkChanged() {
    if (state == "off" || (state == "connecting" && !ready))
        return;
    if (offline())
        waitForNetwork();
    else if (state == "offline")
        clock.start(700);
    else if (state == "on" && !health.active())
        clock.start(1200);
}
void Tunnel::waitForNetwork() {
    health.cancel();
    // Route changes can briefly report "offline" on every restart. Only a
    // successful probe or a new connection should replenish the retry budget.
    setState("offline");
    clock.start(15000);
}
void Tunnel::setState(QString next) {
    if (state == next)
        return;
    state = next;
    emit changed();
}
void Tunnel::start(TunnelPayload data) {
    if (data.profile.isEmpty() || data.databases.size() != 2 || (state != "off" && state != "on"))
        return;
    switching = state == "on";
    health.cancel();
    error.clear();
    warning.clear();
    attempts = 0;
    ready = false;
    setState("connecting");
    clock.start(12000);
    resolver.prepare(std::move(data));
}
void Tunnel::stop() {
    resolver.cancel();
    clock.stop();
    health.cancel();
    backend.stop();
    warning.clear();
    ready = false;
    setState("off");
}
void Tunnel::fail(QString reason) {
    error = reason;
    stop();
}
void Tunnel::recover() {
    health.cancel();
    if (offline()) {
        waitForNetwork();
        return;
    }
    if (attempts >= 4) {
        if (ready && !tunReady())
            fail("Не удалось направить трафик через VPN. Отключите другие VPN и повторите подключение.");
        else
            fail("Локация не отвечает. Выберите другую и повторите подключение.");
        return;
    }
    setState("retry");
    clock.start((1000 << attempts) + QRandomGenerator::global()->bounded(300));
    ++attempts;
}
void Tunnel::probe() {
    if (offline()) {
        waitForNetwork();
        return;
    }
    if (!tunReady()) {
        recover();
        return;
    }
    health.start();
}
