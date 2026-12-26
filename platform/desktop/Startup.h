#pragma once
#include "Profile.h"
#include <QNetworkInterface>
#ifdef Q_OS_LINUX
#include <QFile>
#include <QProcess>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace Startup {
inline bool ipv6InUse() {
    for (const auto &nic : QNetworkInterface::allInterfaces()) {
        if (!nic.flags().testFlag(QNetworkInterface::IsUp) || nic.name() == "agreevpn0")
            continue;
        for (const auto &entry : nic.addressEntries()) {
            const auto ip = entry.ip();
            if (ip.protocol() == QAbstractSocket::IPv6Protocol && Profile::usableAddress(ip))
                return true;
        }
    }
    return false;
}

#ifdef Q_OS_LINUX
inline bool ipv6Available() {
    const int fd = socket(AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return false;
    close(fd);
    for (auto scope : {"all", "default"}) {
        QFile value(QString("/proc/sys/net/ipv6/conf/%1/disable_ipv6").arg(scope));
        if (value.open(QFile::ReadOnly) && value.readAll().trimmed() == "1")
            return false;
    }
    return true;
}

inline bool resolvedAvailable() {
    QProcess probe;
    probe.setStandardOutputFile(QProcess::nullDevice());
    probe.setStandardErrorFile(QProcess::nullDevice());
    probe.start("/usr/bin/resolvectl", {"status", "--no-pager"});
    if (!probe.waitForFinished(1500)) {
        probe.kill();
        probe.waitForFinished(500);
        return false;
    }
    return probe.exitStatus() == QProcess::NormalExit && probe.exitCode() == 0;
}
#endif

inline TunOptions detect() {
#ifdef Q_OS_LINUX
    return {ipv6Available(), resolvedAvailable()};
#else
    return {};
#endif
}

// An empty result requests a retry. Each transition can happen only once per session.
inline QByteArray failure(const QByteArray &output, int exitCode, TunOptions &options) {
    if (output.contains("revert failed") || output.contains("revert still failing"))
        return "error dns-backend";
    if (output.contains("resolvectl dns failed") || output.contains("resolvectl domain failed") ||
        output.contains("resolvectl default-route failed")) {
#ifdef Q_OS_LINUX
        if (options.managedDns) {
            options.managedDns = false;
            return {};
        }
#endif
        return "error dns-backend";
    }
    if (output.contains("no DNS path") || output.contains("system DNS"))
        return "error dns-backend";
    if (output.contains("failed to add interface address fd69:6167:7265::1") ||
        output.contains("failed to add system route ::/1") ||
        output.contains("failed to add system route 8000::/1")) {
        if (options.ipv6) {
            options.ipv6 = false;
            return {};
        }
        return "error ipv6-disabled";
    }
    if (output.contains("operation not permitted") || output.contains("permission denied") ||
        output.contains("Access is denied"))
        return "error tun-permission";
    if (exitCode == 23)
        return "error invalid-config";
    return "error core-start";
}
} // namespace Startup
