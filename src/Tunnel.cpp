#include "Tunnel.h"
#include <QNetworkInformation>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QNetworkProxy>
#include <QRandomGenerator>

namespace {
bool offline() {
    auto *info = QNetworkInformation::instance();
    return info && info->reachability() == QNetworkInformation::Reachability::Disconnected;
}
bool tunReady() {
#ifdef Q_OS_LINUX
#ifndef Q_OS_ANDROID
    auto nic = QNetworkInterface::interfaceFromName("agreevpn0");
    return nic.flags().testFlag(QNetworkInterface::IsUp) && !nic.addressEntries().isEmpty();
#endif
#endif
    return true;
}
} // namespace
Tunnel::Tunnel() {
    network.setProxy(QNetworkProxy::NoProxy);
    clock.setSingleShot(true);
    connect(&resolver, &EndpointResolver::failed, this, &Tunnel::fail);
    connect(&resolver, &EndpointResolver::prepared, this, [this](QByteArray data) {
#ifdef Q_OS_ANDROID
        auto envelope = QJsonDocument::fromJson(data).object();
        auto profile = envelope["profile"].toObject();
        if (!health.routeThroughCore(profile)) {
            fail("Не удалось запустить проверку соединения.");
            return;
        }
        envelope["profile"] = profile;
        data = QJsonDocument(envelope).toJson(QJsonDocument::Compact);
#endif
        if (switching) {
            clock.start(15000);
            backend.switchLocation(std::move(data));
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
        cancelProbe();
        ready = false;
        if (attempts >= 4)
            fail("Не удалось запустить VPN. Проверьте TUN и настройки DNS.");
        else
            recover();
    });
    connect(&clock, &QTimer::timeout, this, [this] {
        if (state == "off")
            return;
        if (offline()) {
            setState("offline");
            clock.start(6000);
            return;
        }
        if (state == "retry" || state == "offline") {
            ready = false;
            setState("connecting");
            backend.restart();
            clock.start(15000);
        } else if (!ready)
            fail("Запуск VPN занял слишком много времени.");
        else
            probe();
    });
    QNetworkInformation::loadDefaultBackend();
    if (auto *info = QNetworkInformation::instance()) {
        connect(info, &QNetworkInformation::reachabilityChanged, this, [this] {
            if (state == "off" || (state == "connecting" && !ready))
                return;
            if (offline()) {
                cancelProbe();
                setState("offline");
                clock.start(6000);
            } else if (state == "offline")
                clock.start(700);
            else if (state == "on" && !request)
                clock.start(1200);
        });
    }
}
void Tunnel::setState(QString next) {
    state = next;
    emit changed();
}
void Tunnel::start(QByteArray data) {
    if (data.isEmpty() || (state != "off" && state != "on"))
        return;
    switching = state == "on";
    cancelProbe();
    error.clear();
    warning.clear();
    attempts = failures = 0;
    ready = false;
    setState("connecting");
    clock.start(12000);
    resolver.prepare(std::move(data));
}
void Tunnel::stop() {
    resolver.cancel();
    clock.stop();
    cancelProbe();
    backend.stop();
    warning.clear();
    ready = false;
    setState("off");
}
void Tunnel::cancelProbe() {
    if (request) {
        auto *r = request.data();
        request = nullptr;
        r->abort();
    }
}
void Tunnel::fail(QString reason) {
    error = reason;
    stop();
}
void Tunnel::recover() {
    cancelProbe();
    if (!offline() && attempts >= 4) {
        fail("Локация не отвечает. Выберите другую и повторите подключение.");
        return;
    }
    setState(offline() ? "offline" : "retry");
    clock.start(qMin(30000, 1000 << qMin(attempts, 5)) + QRandomGenerator::global()->bounded(300));
    ++attempts;
}
void Tunnel::probe() {
    if (offline()) {
        setState("offline");
        clock.start(6000);
        return;
    }
    if (!tunReady()) {
        recover();
        return;
    }
    if (request)
        return;
    network.clearConnectionCache();
    auto *r = network.get(health.request(failures));
    request = r;
    connect(r, &QNetworkReply::finished, this, [this, r] {
        r->deleteLater();
        if (r != request)
            return;
        request = nullptr;
        if (ready && tunReady() && r->error() == QNetworkReply::NoError &&
            r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 204) {
            failures = attempts = 0;
            setState("on");
            clock.start(45000);
        } else if (++failures % 2)
            clock.start(1500);
        else
            recover();
    });
    QTimer::singleShot(9000, r, [r] {
        if (r->isRunning())
            r->abort();
    });
}
