#include <QtGlobal>
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
#include "../platform/linux/DesktopEntry.h"
#endif
#include "Account.h"
#include "Tunnel.h"
#include "Updater.h"
#include "Installer.h"
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QStandardPaths>
#ifdef Q_OS_WIN
#include <windows.h>
#include <shobjidl.h>
#endif

int main(int argc, char **argv) {
#ifdef Q_OS_WIN
    SetCurrentProcessExplicitAppUserModelID(L"com.tindapp.AgreeVPN");
#endif
    QGuiApplication app(argc, argv);
    app.setApplicationVersion(AGREE_VERSION);
    app.setApplicationName("AgreeVPN");
    app.setOrganizationDomain("tindapp.com");
    app.setOrganizationName("AgreeVPN");
    app.setWindowIcon(QIcon(":/assets/icon.png"));
    auto path = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(path);
    QLockFile lock(path + "/app.lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock())
        return 0;
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    DesktopEntry::install();
#endif
    QQuickStyle::setStyle("Basic");
    Account account;
    Tunnel tunnel;
    QNetworkAccessManager updates;
    Updater updater(updates);
    Installer installer;
    QObject::connect(&updater, &Updater::verified, &installer, &Installer::install);
    QObject::connect(&installer, &Installer::incomplete, &updater, &Updater::failed);
    QObject::connect(&updater, &Updater::mandatory, &tunnel, &Tunnel::stop);
    QObject::connect(&account, &Account::signedOut, &tunnel, &Tunnel::stop);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &tunnel, &Tunnel::stop);
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlEngine::warnings, &app, [](const QList<QQmlError> &errors) {
        for (auto error : errors)
            fprintf(stderr, "%s\n", qPrintable(error.toString()));
    });
    engine.rootContext()->setContextProperty("updater", &updater);
    engine.rootContext()->setContextProperty("account", &account);
    engine.rootContext()->setContextProperty("tunnel", &tunnel);
    QObject::connect(&engine, &QQmlApplicationEngine::quit, &app, &QGuiApplication::quit);
    QObject::connect(&account, &Account::connectRequested, &tunnel, [&](TunnelPayload data) {
        updater.check();
        if (!updater.required())
            tunnel.start(std::move(data));
    });
    engine.load(QUrl("qrc:/ui/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    updater.start();
    if (!updater.required())
        account.start();
    const int result = app.exec();
    lock.unlock();
    return installer.relaunch() ? result : 1;
}
