#ifdef __APPLE__
#include "../macos/Dns.h"
#endif
#include "Profile.h"
#include "Policy.h"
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
#include <unistd.h>
#include <sys/socket.h>
#endif
#ifdef Q_OS_LINUX
#include <signal.h>
#include <sys/prctl.h>
#include <unistd.h>
#endif

class Worker final {
    QTemporaryDir directory;
    QProcess engine;
    QByteArray config;
    QString executable;
    bool restarting = false;
    QTimer watchdog;
    QByteArray startup;
    void readDiagnostics() {
        // Keep only a bounded startup buffer. Xray output can contain private destinations.
        auto bytes = engine.readAllStandardOutput();
        if (watchdog.isActive())
            startup = (startup + bytes).right(4096);
    }

  public:
    std::function<void(QByteArray)> send;
    Worker() : directory(QDir::tempPath() + "/agreevpn-XXXXXX") {
        watchdog.setSingleShot(true);
        QObject::connect(&watchdog, &QTimer::timeout, &engine, [this] {
            startup.clear();
            if (!restarting && engine.state() == QProcess::Running)
                send("ready");
        });
        QObject::connect(&engine, &QProcess::finished, &engine, [this] {
            readDiagnostics();
            const bool starting = watchdog.isActive();
            watchdog.stop();
            if (restarting)
                return;
            if (starting && (startup.contains("system DNS") || startup.contains("resolvectl")))
                send("dns-error");
            else if (starting && startup.contains("Failed to start"))
                send("error");
            else
                send("lost");
            startup.clear();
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
        if (!directory.isValid() || !config.isEmpty())
            return false;
        auto envelope = QJsonDocument::fromJson(data).object();
        config = tunnelConfig(envelope);
        if (config.isEmpty())
            return false;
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
        if (config.isEmpty())
            return false;
        config = tunnelConfig(QJsonDocument::fromJson(data).object());
        return !config.isEmpty();
    }
    bool launch() {
        if (config.isEmpty())
            return false;
        shutdown();
        restarting = false;
        QStringList args{"run", "-config", "stdin:"};
        engine.start(executable, args);
        if (!engine.waitForStarted(2500))
            return false;
        startup.clear();
        watchdog.start(1100);
        engine.write(config);
        engine.closeWriteChannel();
        return true;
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
        buffer += chunk;
        if (buffer.size() > 48 * 1024 * 1024) {
            app.quit();
            return;
        }
        while (auto count = buffer.indexOf('\n') + 1) {
            auto line = buffer.left(count - 1);
            buffer.remove(0, count);
            bool accepted =
                line == "restart" ||
                (line.startsWith("switch ") ? worker.switchLocation(line.mid(7)) : worker.init(line));
#ifdef Q_OS_MACOS
            if (accepted && !dnsEnabled) {
                dnsEnabled = dns.enable();
                if (!dnsEnabled) {
                    worker.send("dns-error");
                    app.quit();
                    return;
                }
            }
#endif
            if (!accepted || !worker.launch()) {
                worker.send("error");
                app.quit();
                return;
            }
        }
    };
#ifdef Q_OS_UNIX
    Q_UNUSED(pipe);
    worker.send = [](QByteArray line) {
        line += '\n';
        if (::write(1, line.data(), line.size()) < 0)
            QCoreApplication::quit();
    };
    QSocketNotifier input(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&input, &QSocketNotifier::activated, &app, [&] {
        char chunk[65536];
        auto n = ::read(0, chunk, sizeof(chunk));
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
