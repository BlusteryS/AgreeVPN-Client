#include "Backend.h"
#include <QCoreApplication>
#include <QDir>
#include <QJniObject>
#include <QJniEnvironment>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <unistd.h>
namespace {
std::function<void(int,int)> onTunnel;
QJniObject activity() { return QNativeInterface::QAndroidApplication::context(); }
} // namespace

extern "C" JNIEXPORT void JNICALL Java_com_tindapp_agreevpn_TunnelService_report(JNIEnv *, jclass, jint session, jint fd) {
    if (!qApp) {
        if (fd >= 0)
            ::close(fd);
        return;
    }
    QMetaObject::invokeMethod(
        qApp,
        [session, fd] {
            if (onTunnel)
                onTunnel(session, fd);
            else if (fd >= 0)
                ::close(fd);
        },
        Qt::QueuedConnection);
}

Backend::Backend() {
    stopping = true;
    onTunnel = [this](int token, int fd) {
        if (token == session)
            attach(fd);
        else if (fd >= 0)
            ::close(fd);
    };
    connect(&runner, &QProcess::finished, this, [this] {
        if (!stopping)
            emit lost();
    });
    connect(&runner, &QProcess::errorOccurred, this, [this](auto error) {
        if (!stopping && error == QProcess::FailedToStart)
            emit failed("Не удалось запустить сетевое ядро.");
    });
    runner.setStandardOutputFile(QProcess::nullDevice());
    runner.setStandardErrorFile(QProcess::nullDevice());
}
Backend::~Backend() {
    onTunnel = {};
    stop();
}
void Backend::start(QByteArray data) {
    stopping = false;
    ++session;
    const auto envelope = QJsonDocument::fromJson(data).object();
    const QDir dir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
    for (auto key : {"geoip.dat", "geosite.dat"}) {
        auto bytes = QByteArray::fromBase64(envelope[key].toString().toLatin1());
        QSaveFile file(dir.filePath(key));
        if (!file.open(QFile::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            emit failed("Не удалось сохранить правила маршрутизации.");
            return;
        }
    }
    payload = QJsonDocument(envelope["profile"].toObject()).toJson(QJsonDocument::Compact);
    runner.setWorkingDirectory(dir.absolutePath());
    auto context = activity();
    QJniEnvironment env;
    const auto mainActivity = env.findClass("com/tindapp/agreevpn/MainActivity");
    if (!context.isValid() || !mainActivity || !env->IsInstanceOf(context.object(), mainActivity)) {
        emit failed("Откройте приложение, чтобы разрешить VPN.");
        return;
    }
    context.callMethod<void>("requestTunnel", "(I)V", jint(session));
}
void Backend::attach(int fd) {
    if (stopping) {
        if (fd >= 0)
            ::close(fd);
        return;
    }
    if (fd < 0) {
        emit failed(fd == -1 ? "Разрешение VPN отклонено или отозвано." : "Android не смог создать туннель.");
        return;
    }
    if (vpnFd >= 0)
        ::close(vpnFd);
    vpnFd = fd;
    restart();
}
void Backend::restart() {
    if (vpnFd < 0)
        return;
    stopping = true;
    if (runner.state() != QProcess::NotRunning) {
        runner.kill();
        runner.waitForFinished(1000);
    }
    stopping = false;
    auto info = activity().callObjectMethod("getApplicationInfo", "()Landroid/content/pm/ApplicationInfo;");
    auto dir = info.getObjectField("nativeLibraryDir", "Ljava/lang/String;").toString();
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("XRAY_LOCATION_ASSET", runner.workingDirectory());
    env.insert("XRAY_TUN_FD", QString::number(vpnFd));
    runner.setProcessEnvironment(env);
    runner.setChildProcessModifier([fd = vpnFd] {
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) < 0 || fcntl(fd, F_SETFD, 0) < 0)
            _exit(1);
    });
    runner.start(dir + "/libxray.so", {"run", "-config", "stdin:"});
    runner.write(payload);
    runner.closeWriteChannel();
    QTimer::singleShot(1000, this, [this, token = ++launchId] {
        if (token == launchId && !stopping && runner.state() == QProcess::Running)
            emit running();
    });
}
void Backend::stop() {
    if (stopping)
        return;
    stopping = true;
    payload.clear();
    if (runner.state() != QProcess::NotRunning)
        runner.kill();
    if (vpnFd >= 0) {
        ::close(vpnFd);
        vpnFd = -1;
    }
    auto context = activity();
    QJniObject::callStaticMethod<void>("com/tindapp/agreevpn/TunnelService", "stop",
                                     "(Landroid/content/Context;I)V", context.object(), jint(session));
}
void Backend::switchLocation(QByteArray data) {
    auto conf = QJsonDocument::fromJson(data).object()["profile"].toObject();
    payload = QJsonDocument(conf).toJson(QJsonDocument::Compact);
    restart();
}
