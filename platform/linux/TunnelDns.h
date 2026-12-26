#pragma once
#include <QFile>
#include <QLibrary>
#include <QNetworkInterface>
#include <sys/socket.h>
#include <unistd.h>

struct nft_ctx;

// Keep the netlink owner alive only while this user's tunnel is running.
// A kernel-owned lifetime also covers SIGKILL and an unexpected helper exit.
class TunnelDns final {
    QLibrary library{"libnftables.so.1"};
    nft_ctx *context = nullptr;
    void (*release)(nft_ctx *) = nullptr;

    // A loopback stub is a separate process. Its upstream queries need not belong
    // to the VPN user, and redirecting its loopback source into a TUN breaks replies.
    static bool hasExternalResolvers(bool ipv6) {
        QFile file("/etc/resolv.conf");
        if (!file.open(QFile::ReadOnly))
            return false;
        const auto local = QNetworkInterface::allAddresses();
        bool found = false;
        for (const auto &line : file.read(65536).split('\n')) {
            const auto fields = line.simplified().split(' ');
            if (fields.first() != "nameserver")
                continue;
            const QHostAddress ip(QString::fromLatin1(fields.value(1)));
            if (ip.isNull() || ip.isLoopback() || local.contains(ip) ||
                (!ipv6 && ip.protocol() == QAbstractSocket::IPv6Protocol))
                return false;
            found = true;
        }
        return found;
    }

  public:
    TunnelDns() = default;
    Q_DISABLE_COPY(TunnelDns)
    ~TunnelDns() { reset(); }
    void reset() {
        if (context)
            release(context);
        context = nullptr;
    }

    bool enable(bool ipv6) {
        reset();
        ucred peer{};
        socklen_t size = sizeof(peer);
        if (getsockopt(STDIN_FILENO, SOL_SOCKET, SO_PEERCRED, &peer, &size) != 0 ||
            size != sizeof(peer) || !peer.uid || peer.uid == uid_t(-1))
            return false;

        // Optional on portable installations. Never invoke a shell or load profile text as rules.
        const auto create = reinterpret_cast<nft_ctx *(*)(uint32_t)>(library.resolve("nft_ctx_new"));
        release = reinterpret_cast<void (*)(nft_ctx *)>(library.resolve("nft_ctx_free"));
        const auto apply = reinterpret_cast<int (*)(nft_ctx *, const char *)>(
            library.resolve("nft_run_cmd_from_buffer"));
        if (!create || !release || !apply || !(context = create(0)))
            return false;

        // One atomic transaction. Exclude the root-owned core and other user sessions.
        QByteArray rules =
            "create table inet agreevpn_dns { flags owner; }\n"
            "add chain inet agreevpn_dns output { type nat hook output priority -101; policy accept; }\n";
        const QByteArray match = "add rule inet agreevpn_dns output meta skuid " +
            QByteArray::number(peer.uid) + " meta l4proto { tcp, udp } th dport 53 meta nfproto ";
        rules += match + "ipv4 ip daddr != 127.0.0.0/8 dnat ip to 172.31.253.2\n";
        if (ipv6)
            rules += match + "ipv6 ip6 daddr != ::1 dnat ip6 to fd69:6167:7265::2\n";
        if (apply(context, rules.constData()) == 0)
            return hasExternalResolvers(ipv6);
        reset();
        return false;
    }
};
