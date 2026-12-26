#include "Installer.h"
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace {
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
QProcessEnvironment hostEnvironment() {
    auto env = QProcessEnvironment::systemEnvironment();
    if (env.contains("AGREE_APPIMAGE"))
        for (auto key : {"APPIMAGE", "APPDIR", "ARGV0", "AGREE_APPIMAGE", "LD_LIBRARY_PATH",
                         "QT_PLUGIN_PATH", "QML_IMPORT_PATH", "QML2_IMPORT_PATH"})
            env.remove(key);
    return env;
}

bool replaceFile(const QString &source, const QString &path) {
    QFile input(source);
    QSaveFile out(path);
    if (QFileInfo(path).isSymLink() || !input.open(QFile::ReadOnly) || !out.open(QFile::WriteOnly))
        return false;
    while (!input.atEnd()) {
        auto block = input.read(256 * 1024);
        if (block.isEmpty() || out.write(block) != block.size())
            return false;
    }
    auto permissions = input.permissions();
    if (source.endsWith(".AppImage"))
        permissions |= QFile::ExeOwner;
    return out.setPermissions(permissions) && out.commit();
}

bool updatePortable(const QString &archive) {
    QTemporaryDir stage;
    if (!stage.isValid() || QProcess::execute("/usr/bin/tar", {"-xzf", archive, "-C", stage.path()}) != 0)
        return false;
    const QDir app(QCoreApplication::applicationDirPath());
    // Replace only files owned by the portable package, with the launcher last.
    for (auto file : {"agreevpn.socket", "agreevpn@.service", "xray", "agreevpn-helper",
                      "network-version", "install-network", "uninstall-network", "network.version", "AgreeVPN"}) {
        if (!replaceFile(stage.filePath(file), app.filePath(file)))
            return false;
    }
    return true;
}
#endif
} // namespace

Installer::Installer() {
    connect(&installer, &QProcess::errorOccurred, this, [this](auto) {
        emit incomplete("Не удалось открыть установщик.");
    });
    connect(&installer, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (code == 0 && status == QProcess::NormalExit)
            restart(QCoreApplication::applicationFilePath());
        else
            emit incomplete("Установка не завершена.");
    });
}

void Installer::install(const QString &path) {
#ifdef Q_OS_ANDROID
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    QJniEnvironment env;
    const auto activity = env.findClass("com/tindapp/agreevpn/MainActivity");
    if (context.isValid() && activity && env->IsInstanceOf(context.object(), activity)) {
        context.callMethod<void>("installUpdate", "(Ljava/lang/String;)V", QJniObject::fromString(path).object());
        emit incomplete("Подтвердите установку в Android. Если потребуется, разрешите установку и нажмите «Установить».");
        return;
    }
#elif defined(Q_OS_LINUX)
    if (path.endsWith(".AppImage")) {
        const QString app = qEnvironmentVariable("AGREE_APPIMAGE");
        QFile original(app);
        if (QDir::isAbsolutePath(app) && original.open(QFile::ReadOnly) &&
            original.read(11).mid(8) == QByteArray("AI\x02", 3) && replaceFile(path, app)) {
            restart(app);
            return;
        }
    } else if (path.endsWith(".deb")) {
        installer.start("/usr/bin/pkexec", {"/usr/bin/dpkg", "--install", path});
        return;
    } else if (updatePortable(path)) {
        restart(QCoreApplication::applicationFilePath());
        return;
    }
#else
    if (QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        return;
    }
#endif
    emit incomplete("Не удалось установить обновление. Скачайте его со страницы релиза.");
}

void Installer::restart(const QString &executable) {
    restartPath = executable;
    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
}

bool Installer::relaunch() const {
    if (restartPath.isEmpty())
        return true;
    QProcess next;
    next.setProgram(restartPath);
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    next.setProcessEnvironment(hostEnvironment());
#endif
    return next.startDetached();
}
