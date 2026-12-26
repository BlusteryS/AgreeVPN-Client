#include "Updater.h"
#include "UpdateKey.h"
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#ifdef Q_OS_ANDROID
#include <QJniObject>
#include <QJniEnvironment>
#endif

namespace {
const QString releases = "https://github.com/BlusteryS/AgreeVPN-Client/releases/";
const QString pendingKey = "updates/required";
constexpr qint64 maxPackage = 256 * 1024 * 1024;

QString updateDirectory() {
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/updates";
}

bool matches(const QString &path, const QByteArray &digest) {
    QFile f(path);
    QCryptographicHash sha(QCryptographicHash::Sha256);
    return f.open(QFile::ReadOnly) && f.size() > 0 && f.size() <= maxPackage && sha.addData(&f) &&
           sha.result() == digest;
}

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
    return out.setPermissions(input.permissions() | QFile::ExeOwner) && out.commit();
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

Updater::Updater() {
    network.setProxy(QNetworkProxy::NoProxy);
    timer.setInterval(5 * 60 * 1000);
    connect(&timer, &QTimer::timeout, this, &Updater::check);
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState s) {
        if (s == Qt::ApplicationActive && timer.isActive())
            check();
    });
    connect(&installer, &QProcess::errorOccurred, this, [this](auto) {
        failed("Не удалось открыть установщик.");
    });
    connect(&installer, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (code == 0 && status == QProcess::NormalExit)
            restart(QCoreApplication::applicationFilePath());
        else
            failed("Установка не завершена.");
    });
}

void Updater::start() {
    auto saved = QSettings().value(pendingKey).toByteArray();
    if (!saved.isEmpty()) {
        accept(saved);
        if (!required()) {
            QSettings().remove(pendingKey);
            QDir(updateDirectory()).remove(package);
        }
    }
    timer.start();
    check();
}

QNetworkReply *Updater::get(const QString &resource) {
    QNetworkRequest req(QUrl(releases + resource));
    req.setTransferTimeout(30000);
    req.setMaximumRedirectsAllowed(5);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setRawHeader("User-Agent", "AgreeVPN/" AGREE_VERSION);
    req.setRawHeader("Cache-Control", "no-cache");
    return network.get(req);
}

void Updater::check() {
    if (checking || busy || (lastCheck.isValid() && lastCheck.elapsed() < 60000))
        return;
    lastCheck.start();
    checking = true;
    auto *reply = get("latest/download/update.bin");
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > 8192)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        checking = false;
        if (reply->error() == QNetworkReply::NoError && !busy)
            accept(reply->readAll());
    });
}

void Updater::accept(const QByteArray &manifest) {
    const auto next = Release::verify(manifest, package, QByteArray::fromHex(UpdatePublicKey));
    if (!next.newerThan(installed) || (required() && !next.newerThan(release.version)))
        return;
    release = next;
    QSettings settings;
    settings.setValue(pendingKey, manifest);
    settings.sync();
    emit mandatory();
    download();
}

QString Updater::target() const {
    return QDir(updateDirectory()).filePath(package);
}

void Updater::retry() {
    if (required() && !busy)
        download();
}

void Updater::download() {
    busy = true;
    message = "Скачиваем обновление";
    progress = -1;
    emit changed();
    if (matches(target(), release.digest)) {
        install();
        return;
    }
    output.setFileName(target());
    if (!QDir().mkpath(updateDirectory()) || !output.open(QFile::WriteOnly)) {
        failed("Не удалось сохранить обновление. Проверьте свободное место.");
        return;
    }
    hash.reset();
    auto *reply = get("download/v" + version() + "/" + package);
    reply->setReadBufferSize(512 * 1024);
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        const auto block = reply->readAll();
        if (output.pos() + block.size() > maxPackage || output.write(block) != block.size()) {
            reply->abort();
            return;
        }
        hash.addData(block);
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (total <= 0)
            return;
        const int percent = int(100 * received / total);
        if (percent != progress) {
            progress = percent;
            emit changed();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError || hash.result() != release.digest) {
            output.cancelWriting();
            output.commit();
            failed("Не удалось скачать и проверить обновление.");
        } else if (!output.commit()) {
            failed("Не удалось сохранить обновление.");
        } else {
            install();
        }
    });
}

void Updater::failed(const QString &reason) {
    message = reason;
    busy = false;
    progress = -1;
    emit changed();
}

void Updater::install() {
    const auto path = target();
    progress = -1;
    message = "Устанавливаем обновление";
    emit changed();
#ifdef Q_OS_ANDROID
    auto context = QNativeInterface::QAndroidApplication::context();
    QJniEnvironment env;
    const auto activity = env.findClass("com/tindapp/agreevpn/MainActivity");
    if (context.isValid() && activity && env->IsInstanceOf(context.object(), activity)) {
        context.callMethod<void>("installUpdate", "(Ljava/lang/String;)V", QJniObject::fromString(path).object());
        failed("Подтвердите установку в Android. Если потребуется, разрешите установку и нажмите «Установить».");
        return;
    }
#elif defined(Q_OS_LINUX)
    if (package.endsWith(".AppImage")) {
        const QString app = qEnvironmentVariable("AGREE_APPIMAGE");
        QFile original(app);
        if (QDir::isAbsolutePath(app) && original.open(QFile::ReadOnly) &&
            original.read(11).mid(8) == QByteArray("AI\x02", 3) && replaceFile(path, app)) {
            restart(app);
            return;
        }
    } else if (package.endsWith(".deb")) {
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
    failed("Не удалось установить обновление. Скачайте его со страницы релиза.");
}

void Updater::restart(const QString &executable) {
    restartPath = executable;
    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
}

bool Updater::relaunch() const {
    if (restartPath.isEmpty())
        return true;
    QProcess next;
    next.setProgram(restartPath);
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    next.setProcessEnvironment(hostEnvironment());
#endif
    return next.startDetached();
}

void Updater::openRelease() {
    QDesktopServices::openUrl(QUrl(releases + "latest"));
}
