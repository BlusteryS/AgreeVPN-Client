#include "Account.h"
#include "SessionStore.h"
#include "SubscriptionLink.h"
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkProxy>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>
#include <QtConcurrentRun>

namespace {
const QUrl origin("https://sub.tindapp.com");
const QByteArray familyPrefix("family:");
QUrl endpoint(const QString &path) { return origin.resolved(QUrl(path)); }
QByteArray session(QNetworkAccessManager &api) {
    for (const auto &item : api.cookieJar()->cookiesForUrl(origin))
        if (item.name() == "agreevpn_session")
            return item.value();
    return {};
}
QByteArray deviceId() {
    QSettings settings;
    if (!settings.contains("device"))
        settings.setValue("device", QUuid::createUuid().toString(QUuid::WithoutBraces));
    return settings.value("device").toByteArray();
}
QByteArray platform() {
#ifdef Q_OS_ANDROID
    return "Android";
#elif defined(Q_OS_WIN)
    return "Windows";
#elif defined(Q_OS_MACOS)
    return "macOS";
#else
    return "Linux";
#endif
}
} // namespace

Account::Account() : socket(origin.toString()) {
    api.setProxy(QNetworkProxy::NoProxy);
    socket.setProxy(QNetworkProxy::NoProxy);
    vault.setMaxThreadCount(1);
    expiry.setSingleShot(true);
    retry.setSingleShot(true);
    connect(&expiry, &QTimer::timeout, this, [this] { fail("Код истёк. Получите новый код."); });
    connect(&retry, &QTimer::timeout, this, &Account::listen);
    connect(&socket, &QWebSocket::textMessageReceived, this, [this](const QString &event) {
        if (page == "code" && (event == "ready" || event == "auth")) {
            delay = 750;
            check();
        }
    });
    connect(&socket, &QWebSocket::disconnected, this, [this] {
        if (page != "code")
            return;
        if (int(socket.closeCode()) == 4001) {
            fail("Получите новый код входа.");
            return;
        }
        retry.start(delay);
        delay = qMin(delay * 2, 15000);
    });
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState s) {
        if (s == Qt::ApplicationActive && page == "code")
            check();
    });
}

void Account::store(QByteArray credential) {
    vault.start([credential] { SessionStore::save(credential); });
}
void Account::start() {
    reset();
    auto *reader = new QFutureWatcher<QByteArray>(this);
    connect(reader, &QFutureWatcher<QByteArray>::finished, this, [this, reader, g = generation] {
        reader->deleteLater();
        if (g != generation)
            return;
        auto token = reader->result();
        if (token.isEmpty()) {
            cancel();
            return;
        }
        if (token.startsWith(familyPrefix)) {
            const auto link = SubscriptionLink::parse(origin.toString() + "/" +
                                                      QString::fromLatin1(token.mid(familyPrefix.size())));
            if (!link || !link->family) {
                store({});
                cancel();
                return;
            }
            memberToken = link->token;
            dashboard();
            return;
        }
        memberToken.clear();
        QNetworkCookie cookie("agreevpn_session", token);
        cookie.setSecure(true);
        cookie.setHttpOnly(true);
        cookie.setPath("/");
        api.cookieJar()->setCookiesFromUrl({cookie}, origin);
        check();
    });
    reader->setFuture(QtConcurrent::run(&vault, SessionStore::read));
}
void Account::reset() {
    ++generation;
    page = "busy";
    error.clear();
    code.clear();
    checking = pending = false;
    expiry.stop();
    retry.stop();
    socket.abort();
    for (auto *r : api.findChildren<QNetworkReply *>())
        if (r->isRunning())
            r->abort();
    emit changed();
}
void Account::fail(QString message) {
    connectAfterUpdate = false;
    reset();
    error = message;
    page = "error";
    emit changed();
}
void Account::request(QUrl url, Handler done, QByteArray method, bool profile, const QByteArray &body) {
    if (!Profile::trusted(url)) {
        fail("Неверный адрес сервиса.");
        return;
    }
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setRawHeader("User-Agent",
                     (profile ? "Happ/4.8.0 AgreeVPN/1.0 (" : "AgreeVPN/1.0 (") + platform() + ")");
    req.setRawHeader("Accept", profile ? "application/json" : "*/*");
    req.setRawHeader("Origin", origin.toEncoded());
    if (method == "POST")
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    if (profile) {
        req.setRawHeader("X-HWID", deviceId());
        req.setRawHeader("X-Device-Model", platform() + " " + QSysInfo::currentCpuArchitecture().toLatin1());
    }
    auto *r = method == "POST"     ? api.post(req, body)
              : method == "DELETE" ? api.deleteResource(req)
                                   : api.get(req);
    connect(r, &QNetworkReply::readyRead, r, [r] {
        if (r->bytesAvailable() > 16 * 1024 * 1024)
            r->abort();
    });
    connect(r, &QNetworkReply::finished, this, [this, g = generation, r, done, profile, method] {
        r->deleteLater();
        if (g != generation)
            return;
        int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (method == "DELETE") {
            done(r);
            return;
        }
        if (r->url().path() == "/api/auth/token" && (status == 401 || status == 403)) {
            clearAccount("link", status == 401 ? "Ссылка недействительна. Скопируйте её заново."
                                               : "Доступ к аккаунту ограничен.");
            return;
        }
        if (profile && !memberToken.isEmpty() && (status == 404 || status == 401)) {
            store({});
            clearAccount("link", "Семейная ссылка недействительна или подписка закончилась.");
            return;
        }
        if (status == 401) {
            store({});
            cancel();
            return;
        }
        if (profile && status == 403) {
            if (!memberToken.isEmpty()) {
                fail("Проверьте лимит устройств семейного профиля у владельца подписки.");
                return;
            }
            fail("Проверьте срок подписки и лимит устройств в профиле.");
            return;
        }
        if (r->error() != QNetworkReply::NoError || status < 200 || status >= 400) {
            if (page == "code" && r->url().path() == "/api/account/session") {
                checking = false;
                socket.abort();
                retry.start(delay);
                return;
            }
            fail("Не удалось связаться с сервером. Проверьте подключение.");
            return;
        }
        done(r);
    });
}
void Account::check() {
    if (checking) {
        pending = true;
        return;
    }
    checking = true;
    request(endpoint("/api/account/session"), [this](QNetworkReply *r) {
        checking = false;
        auto result = QJsonDocument::fromJson(r->readAll()).object();
        if (result["authenticated"].toBool()) {
            dashboard();
            return;
        }
        if (page != "code") {
            store({});
            cancel();
            return;
        }
        if (pending) {
            pending = false;
            check();
        }
    });
}
void Account::login(QString platform) {
    if (platform != "telegram" && platform != "vk")
        return;
    reset();
    provider = platform;
    request(
        endpoint("/api/auth/challenge"),
        [this](QNetworkReply *r) {
            auto result = QJsonDocument::fromJson(r->readAll()).object();
            if (result["authenticated"].toBool()) {
                dashboard();
                return;
            }
            code = result["code"].toString();
            auto deadline = QDateTime::fromString(result["expiresAt"].toString(), Qt::ISODateWithMs);
            auto ms = QDateTime::currentDateTimeUtc().msecsTo(deadline);
            if (code.isEmpty() || session(api).isEmpty() || ms <= 0) {
                fail("Не удалось получить код.");
                return;
            }
            expiry.start(int(qMin<qint64>(ms, 900000)));
            page = "code";
            emit changed();
            listen();
        },
        "POST");
}
void Account::showLinkForm() {
    clearAccount("link");
}
void Account::loginByLink(const QString &input) {
    if (page != "link")
        return;
    const auto link = SubscriptionLink::parse(input);
    if (!link) {
        error = "Вставьте полную ссылку подписки с sub.tindapp.com.";
        emit changed();
        return;
    }
    if (link->family) {
        memberToken = link->token;
        dashboard();
        return;
    }
    reset();
    const auto body = QJsonDocument(QJsonObject{{"token", link->token}}).toJson(QJsonDocument::Compact);
    request(endpoint("/api/auth/token"), [this](QNetworkReply *reply) {
        const auto result = QJsonDocument::fromJson(reply->readAll()).object();
        if (!result["authenticated"].toBool() || session(api).isEmpty()) {
            fail("Не удалось войти по ссылке.");
            return;
        }
        dashboard();
    }, "POST", false, body);
}
void Account::listen() {
    if (page != "code" || socket.state() != QAbstractSocket::UnconnectedState)
        return;
    QNetworkRequest req(QUrl("wss://sub.tindapp.com/api/live"));
    req.setRawHeader("Cookie", "agreevpn_session=" + session(api));
    req.setRawHeader("User-Agent", "AgreeVPN/1.0");
    socket.open(req);
}
void Account::copyCode() {
    if (page == "code")
        QGuiApplication::clipboard()->setText(code);
}
void Account::openBot() {
    if (page != "code")
        return;
    request(endpoint("/api/auth/" + provider + "-link"), [this](QNetworkReply *r) {
        auto url = r->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        QStringList hosts = provider == "telegram" ? QStringList{"t.me", "telegram.me"}
                                                   : QStringList{"vk.com", "vk.me", "m.vk.com", "vk.ru"};
        if (url.scheme() != "https" || !hosts.contains(url.host()) || !QDesktopServices::openUrl(url)) {
            error = "Не удалось открыть бота. Отправьте ему код вручную.";
            emit changed();
        }
    });
}
void Account::openAccount() { QDesktopServices::openUrl(origin); }
void Account::cancel() {
    clearAccount("login");
}
void Account::clearAccount(const QString &nextPage, const QString &message) {
    connectAfterUpdate = false;
    reset();
    api.setCookieJar(new QNetworkCookieJar(&api));
    memberToken.clear();
    profiles.clear();
    locations.clear();
    databases.clear();
    assets.clear();
    label.clear();
    index = 0;
    page = nextPage;
    error = message;
    emit changed();
}
void Account::logout() {
    emit signedOut();
    store({});
    if (session(api).isEmpty()) {
        cancel();
        return;
    }
    reset();
    request(endpoint("/api/account/session"), [this](QNetworkReply *) { cancel(); }, "DELETE");
}
void Account::dashboard() {
    reset();
    if (!memberToken.isEmpty()) {
        label = "Семейный профиль";
        fetchSubscription(endpoint("/" + memberToken));
        return;
    }
    store(session(api));
    request(endpoint("/api/account/dashboard"), [this](QNetworkReply *r) {
        auto data = QJsonDocument::fromJson(r->readAll()).object();
        label = data["account"].toObject()["label"].toString();
        QUrl url(data["subscription"].toObject()["subscriptionUrl"].toString(), QUrl::StrictMode);
        if (!Profile::trusted(url) || url.path().size() < 2) {
            fail("Для подключения нужна активная подписка.");
            return;
        }
        fetchSubscription(url);
    });
}
void Account::fetchSubscription(const QUrl &url) {
    request(url, [this](QNetworkReply *r) {
        profiles = Profile::parse(r->readAll());
        assets = Profile::assets(r->rawHeader("routing"));
        if (profiles.isEmpty() || assets.size() != 2) {
            fail("Не удалось получить локации и правила маршрутизации.");
            return;
        }
        if (!memberToken.isEmpty())
            store(familyPrefix + memberToken.toLatin1());
        int hours = qBound(1, r->rawHeader("profile-update-interval").toInt(), 24);
        refreshAt = QDateTime::currentDateTimeUtc().addSecs(hours * 3600);
        databases.clear();
        download(0);
    }, "GET", true);
}
void Account::download(int i) {
    if (i == assets.size()) {
        const auto saved = QSettings().value("location").toString();
        locations.clear();
        index = 0;
        for (int n = 0; n < profiles.size(); ++n) {
            locations.append(profiles[n].location());
            if (profiles[n].name == saved)
                index = n;
        }
        page = "home";
        emit changed();
        if (connectAfterUpdate) {
            connectAfterUpdate = false;
            emit connectRequested(payload());
        }
        return;
    }
    auto file = assets[i];
    QDir dir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
    dir.mkpath(".");
    QString path = dir.filePath(file.name);
    QFile cache(path);
    if (cache.open(QFile::ReadOnly) && cache.size() < 16 * 1024 * 1024) {
        auto bytes = cache.readAll();
        if (file.matches(bytes)) {
            databases.append(bytes);
            download(i + 1);
            return;
        }
    }
    request(file.url, [this, i, path, file](QNetworkReply *r) {
        auto bytes = r->readAll();
        if (!file.matches(bytes)) {
            fail("Не удалось проверить базу маршрутизации. Повторите вход.");
            return;
        }
        QSaveFile cache(path);
        if (cache.open(QFile::WriteOnly) && cache.write(bytes) == bytes.size())
            cache.commit();
        databases.append(bytes);
        download(i + 1);
    });
}
void Account::choose(int i) {
    if (i < 0 || i >= profiles.size())
        return;
    index = i;
    QSettings().setValue("location", profiles[i].name);
    emit changed();
}
void Account::activate(bool switching) {
    if (page != "home")
        return;
    if (!switching && QDateTime::currentDateTimeUtc() >= refreshAt) {
        connectAfterUpdate = true;
        dashboard();
        return;
    }
    emit connectRequested(payload());
}
QByteArray Account::payload() const {
    if (page != "home" || index >= profiles.size() || databases.size() != 2)
        return {};
    QJsonObject data{{"profile", profiles[index].config}};
    for (int i = 0; i < 2; ++i)
        data[assets[i].name] = QString::fromLatin1(databases[i].toBase64());
    return QJsonDocument(data).toJson(QJsonDocument::Compact);
}
