#include "Backend.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QTimer>
#ifdef Q_OS_WIN
#include <windows.h>
#include <winsvc.h>
#else
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {
QString endpoint() {
#ifdef Q_OS_WIN
    return "AgreeVPN.Control";
#elif defined(Q_OS_MACOS)
    return "/var/run/com.tindapp.agreevpn.sock";
#else
    return QString("/run/agreevpn-%1.sock").arg(getuid());
#endif
}

bool systemPeer(qintptr fd) {
#ifdef Q_OS_WIN
    ULONG pid = 0;
    if (!GetNamedPipeServerProcessId(reinterpret_cast<HANDLE>(fd), &pid))
        return false;
    auto scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm)
        return false;
    auto service = OpenServiceW(scm, L"AgreeVPN", SERVICE_QUERY_STATUS);
    CloseServiceHandle(scm);
    if (!service)
        return false;
    SERVICE_STATUS_PROCESS status{};
    DWORD size = 0;
    bool ok = QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO, reinterpret_cast<LPBYTE>(&status),
                                   sizeof(status), &size) && status.dwProcessId == pid;
    CloseServiceHandle(service);
    return ok;
#elif defined(Q_OS_MACOS)
    uid_t uid;
    gid_t gid;
    return getpeereid(fd, &uid, &gid) == 0 && uid == 0;
#else
    ucred cred{};
    socklen_t len = sizeof(cred);
    return getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) == 0 && cred.uid == 0;
#endif
}
#ifdef Q_OS_LINUX
bool installed() {
    QFile bundled(QCoreApplication::applicationDirPath() + "/network.version");
    QFile system(QString("/usr/local/lib/agreevpn/agreevpn-%1.version").arg(getuid()));
    return QFile::exists(endpoint()) && bundled.open(QFile::ReadOnly) && system.open(QFile::ReadOnly)
           && bundled.size() == 65 && bundled.readAll() == system.readAll();
}
#elif defined(Q_OS_MACOS)
bool installed() {
    QFile version("/Library/PrivilegedHelperTools/AgreeVPN/Contents/network.version");
    return QFile::exists(endpoint()) && version.open(QFile::ReadOnly) &&
           version.readLine(64).trimmed() == QCoreApplication::applicationVersion().toUtf8();
}
#endif
}

Backend::Backend() {
    connect(&peer, &QLocalSocket::connected, this, [this] {
        if (stopping || !systemPeer(peer.socketDescriptor())) {
            if (!stopping)
                emit failed("Не удалось подтвердить сетевую службу.");
            return;
        }
        payload.append('\n');
        peer.write(payload);
        payload.clear();
    });
    connect(&peer, &QLocalSocket::readyRead, this, [this] {
        while (!stopping && peer.canReadLine()) {
            const auto response = peer.readLine().trimmed();
            if (response == "ready")
                emit running();
            else if (response == "ready-dns-unmanaged")
                emit running("Системный DNS не управляется AgreeVPN. Запросы могут идти вне VPN.");
            else if (response == "lost")
                emit lost();
            else if (response == "error dns-backend" || response == "dns-error")
                emit failed("Не удалось настроить DNS туннеля.");
            else if (response == "error ipv6-disabled")
                emit failed("Не удалось направить активный IPv6 через VPN. Проверьте настройки IPv6.");
            else if (response == "error tun-permission")
                emit failed("Системе не хватает прав для настройки TUN. Проверьте разрешения сетевой службы.");
            else if (response == "error invalid-config")
                emit failed("Не удалось применить настройки локации и правила маршрутизации.");
            else if (response == "error core-start")
                emit failed("Не удалось запустить сетевое ядро.");
            else if (response == "error core-timeout")
                emit failed("Сетевое ядро не завершило запуск вовремя.");
            else
                emit failed("Не удалось запустить TUN. Проверьте сетевую службу.");
        }
    });
    connect(&peer, &QLocalSocket::errorOccurred, this, [this](auto) {
        if (!stopping)
            emit failed("Сетевая служба недоступна. Проверьте установку AgreeVPN.");
    });
    connect(&peer, &QLocalSocket::disconnected, this, [this] {
        if (!stopping)
            emit failed("Сетевая служба остановлена.");
    });
#ifdef Q_OS_LINUX
    connect(&runner, &QProcess::finished, this, [this](int code) {
        if (stopping)
            return;
        if (code != 0 || !installed()) {
            emit failed("Для установки сетевой службы требуется подтверждение администратора.");
            return;
        }
        peer.connectToServer(endpoint());
    });
    connect(&runner, &QProcess::errorOccurred, this, [this](auto error) {
        if (!stopping && error == QProcess::FailedToStart)
            emit failed("Для установки требуется polkit.");
    });
#elif defined(Q_OS_MACOS)
    connect(&runner, &QProcess::finished, this, [this](int code) {
        if (stopping)
            return;
        if (code != 0 || !installed()) {
            emit failed("Установите сетевую службу AgreeVPN и подключитесь снова.");
            return;
        }
        peer.connectToServer(endpoint());
    });
    connect(&runner, &QProcess::errorOccurred, this, [this](auto error) {
        if (!stopping && error == QProcess::FailedToStart)
            emit failed("Не удалось открыть установщик сетевой службы.");
    });
#endif
}

Backend::~Backend() { stop(); }

void Backend::start(TunnelPayload data) {
    stopping = false;
    QJsonObject envelope{{"profile", data.profile}};
    for (auto name : {"geoip.dat", "geosite.dat"})
        envelope[name] = QString::fromLatin1(data.databases.takeFirst().toBase64());
    payload = QJsonDocument(envelope).toJson(QJsonDocument::Compact);
#ifdef Q_OS_LINUX
    if (!QFile::exists("/dev/net/tun")) {
        emit failed("В системе недоступен TUN.");
        return;
    }
    if (QNetworkInterface::interfaceFromName("agreevpn0").isValid()) {
        emit failed("Интерфейс AgreeVPN уже занят.");
        return;
    }
    if (!installed()) {
        if (runner.state() == QProcess::NotRunning)
            runner.start("/usr/bin/pkexec",{QCoreApplication::applicationDirPath()+"/install-network"});
        return;
    }
#elif defined(Q_OS_MACOS)
    const auto installer = QCoreApplication::applicationDirPath() + "/../Resources/Network.pkg";
    if (!installed() && QFile::exists(installer)) {
        if (runner.state() == QProcess::NotRunning)
            runner.start("/usr/bin/open", {"-W", installer});
        return;
    }
#endif
    peer.connectToServer(endpoint());
}
void Backend::stop() {
    stopping = true;
    payload.clear();
    peer.abort();
}
void Backend::restart() {
    if (!stopping)
        peer.write("restart\n");
}
void Backend::switchLocation(QJsonObject profile) {
    if (!stopping)
        peer.write("switch " + QJsonDocument(QJsonObject{{"profile", profile}}).toJson(QJsonDocument::Compact) + "\n");
}
