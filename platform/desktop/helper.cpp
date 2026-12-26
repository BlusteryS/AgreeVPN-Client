#ifdef __APPLE__
#include "../macos/Dns.h"
#endif
#include "Profile.h"
#include "Policy.h"
#include "Startup.h"
#include <QCoreApplication>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#ifdef Q_OS_UNIX
#include <QSocketNotifier>
#include <cerrno>
#include <csignal>
#include <unistd.h>
#include <sys/socket.h>
#endif
#ifdef Q_OS_LINUX
#include "../linux/TunnelDns.h"
#include <sys/prctl.h>
#include <unistd.h>
#endif

class Worker final {
    QTemporaryDir directory;
#ifdef Q_OS_LINUX
    TunnelDns dns;
#endif
    QProcess engine;
    QJsonObject profile;
    TunOptions options;
    unsigned generation = 0;
    QString executable;
    bool restarting = false;
    QTimer watchdog;
    QByteArray startup;
    void readDiagnostics() {
        // Keep only a bounded startup buffer. Xray output can contain private destinations.
        auto bytes = engine.readAllStandardOutput();
        if (!watchdog.isActive())
            return;
        startup = (startup + bytes).right(8192);
        // The pinned Xray emits this warning only after all components have started.
        const auto marker = startup.lastIndexOf("core: Xray ");
        if (marker >= 0 && startup.indexOf(" started", marker) >= 0 && engine.state() == QProcess::Running) {
            watchdog.stop();
            startup.clear();
            bool managed = options.managedDns;
#ifdef Q_OS_LINUX
            if (!managed)
                managed = dns.enable(options.ipv6);
#endif
            send(managed ? "ready" : "ready-dns-unmanaged");
        }
    }

  public:
    std::function<void(QByteArray)> send;
    Worker() : directory(QDir::tempPath() + "/agreevpn-XXXXXX") {
        watchdog.setSingleShot(true);
        QObject::connect(&watchdog, &QTimer::timeout, &engine, [this] {
            shutdown();
            send("error core-timeout");
        });
        QObject::connect(&engine, &QProcess::finished, &engine, [this](int code) {
            readDiagnostics();
#ifdef Q_OS_LINUX
            dns.reset();
#endif
            const bool starting = watchdog.isActive();
            watchdog.stop();
            if (restarting)
                return;
            if (!starting) {
                send("lost");
                return;
            }
            const auto error = Startup::failure(startup, code, options);
            startup.clear();
            if (!error.isEmpty()) {
                send(error);
                return;
            }
            QTimer::singleShot(0, &engine, [this, token = generation] {
                if (token == generation)
                    launch();
            });
        });
        engine.setProcessChannelMode(QProcess::MergedChannels);
        QObject::connect(&engine, &QProcess::readyReadStandardOutput, &engine,
                         [this] { readDiagnostics(); });
#ifdef Q_OS_LINUX
        engine.setChildProcessModifier([] {
            const pid_t parent = getppid();
            if (parent == 1 || prctl(PR_SET_PDEATHSIG, SIGKILL) < 0 || getppid() != parent)
                _exit(1);
        });
#endif
    }
    ~Worker() { shutdown(); }
    void shutdown() {
#ifdef Q_OS_LINUX
        dns.reset();
#endif
        ++generation;
        restarting = true;
        watchdog.stop();
        if (engine.state() != QProcess::NotRunning) {
            engine.terminate();
            if (!engine.waitForFinished(1600)) {
                engine.kill();
                engine.waitForFinished(800);
            }
        }
    }
    bool init(const QByteArray &data) {
        if (!directory.isValid() || !profile.isEmpty())
            return false;
        auto envelope = QJsonDocument::fromJson(data).object();
        profile = envelope["profile"].toObject();
        if (profile.isEmpty())
            return false;
        options = Startup::detect();
        for (auto key : {"geoip.dat", "geosite.dat"}) {
            auto raw = QByteArray::fromBase64(envelope[key].toString().toLatin1());
            QFile file(directory.filePath(key));
            if (raw.isEmpty() || !file.open(QFile::NewOnly | QFile::WriteOnly) ||
                file.write(raw) != raw.size())
                return false;
        }
        executable = QCoreApplication::applicationDirPath() + "/xray";
#ifdef Q_OS_WIN
        executable += ".exe";
#endif
#ifdef Q_OS_LINUX
        QFile core(executable);
        if (!core.open(QFile::ReadOnly) || core.size() > 128 * 1024 * 1024)
            return false;
        QCryptographicHash digest(QCryptographicHash::Sha256);
        if (!digest.addData(&core) || digest.result().toHex() != CORE_HASH)
            return false;
#endif
        QProcessEnvironment env;
#ifdef Q_OS_WIN
        env.insert("SystemRoot", qEnvironmentVariable("SystemRoot"));
#endif
#ifndef Q_OS_WIN
        env.insert("PATH", "/usr/bin:/bin:/usr/sbin:/sbin");
#else
        env.insert("PATH", qEnvironmentVariable("SystemRoot") + "/System32");
        env.insert("TEMP", directory.path());
        env.insert("TMP", directory.path());
#endif
        env.insert("XRAY_LOCATION_ASSET", directory.path());
        engine.setProcessEnvironment(env);
        engine.setWorkingDirectory(directory.path());
        return true;
    }
    bool switchLocation(QByteArray data) {
        if (profile.isEmpty())
            return false;
        profile = QJsonDocument::fromJson(data).object()["profile"].toObject();
        return !profile.isEmpty();
    }
    void launch() {
        shutdown();
        if (!options.ipv6 && Startup::ipv6InUse()) {
            send("error ipv6-disabled");
            return;
        }
        const auto config = tunnelConfig({{"profile", profile}}, options);
        if (config.isEmpty()) {
            send("error invalid-config");
            return;
        }
        restarting = false;
        startup.clear();
        engine.start(executable, {"run", "-config", "stdin:"});
        if (!engine.waitForStarted(2500)) {
            send("error core-start");
            return;
        }
        watchdog.start(10000);
        engine.write(config);
        engine.closeWriteChannel();
    }
};

int runSession(QCoreApplication &app, QLocalSocket *pipe) {
    Worker worker;
#ifdef Q_OS_MACOS
    Dns dns;
    bool dnsEnabled = false;
#endif
    QByteArray buffer;
    auto read = [&](QByteArray chunk) {
        qsizetype start = buffer.size();
        buffer += chunk;
        if (buffer.size() > 48 * 1024 * 1024) {
            app.quit();
            return;
        }
        while (auto count = buffer.indexOf('\n', start) + 1) {
            start = 0;
            auto line = buffer.left(count - 1);
            buffer.remove(0, count);
            bool accepted =
                line == "restart" ||
                (line.startsWith("switch ") ? worker.switchLocation(line.mid(7)) : worker.init(line));
#ifdef Q_OS_MACOS
            if (accepted && !dnsEnabled) {
                dnsEnabled = dns.enable();
                if (!dnsEnabled) {
                    worker.send("error dns-backend");
                    app.quit();
                    return;
                }
            }
#endif
            if (!accepted) {
                worker.send("error invalid-config");
                app.quit();
                return;
            }
            worker.launch();
        }
    };
#ifdef Q_OS_UNIX
    Q_UNUSED(pipe);
    // Route service termination through the same cleanup as a closed GUI socket.
    // Only async-signal-safe operations belong in the handler.
    std::signal(SIGTERM, [](int) {
        const int saved = errno;
        ::shutdown(STDIN_FILENO, SHUT_RD);
        errno = saved;
    });
    std::signal(SIGPIPE, SIG_IGN);
    worker.send = [](QByteArray line) {
        line += '\n';
        if (::write(1, line.data(), line.size()) < 0)
            QCoreApplication::quit();
    };
    QSocketNotifier input(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&input, &QSocketNotifier::activated, &app, [&] {
        char chunk[65536];
        auto n = ::read(0, chunk, sizeof(chunk));
        if (n < 0 && (errno == EINTR || errno == EAGAIN))
            return;
        if (n <= 0)
            app.quit();
        else
            read(QByteArray(chunk, n));
    });
#else
    QObject context;
    QObject::connect(pipe, &QLocalSocket::readyRead, &context, [&] { read(pipe->readAll()); });
    QObject::connect(pipe, &QLocalSocket::disconnected, &context, [&] { app.quit(); });
    worker.send = [pipe](QByteArray line) {
        pipe->write(line + "\n");
        pipe->flush();
    };
    QTimer::singleShot(0, &context, [&] { if (pipe->bytesAvailable()) read(pipe->readAll()); });
#endif
    auto result = app.exec();
    worker.shutdown();
    return result;
}

#ifdef Q_OS_UNIX
int main(int argc, char **argv) {
    if (geteuid() != 0)
        return 1;
#ifdef Q_OS_MACOS
    uid_t owner;
    gid_t group;
    if (argc != 2 || getpeereid(STDIN_FILENO, &owner, &group) != 0 || !owner ||
        owner != QByteArray(argv[1]).toUInt())
        return 1;
#else
    if (argc != 1)
        return 1;
#endif
    QCoreApplication app(argc, argv);
    return runSession(app, nullptr);
}
#endif
