#include "Account.h"
#include "SessionStore.h"
#include "SubscriptionLink.h"
#include <QClipboard>
#include <QDesktopServices>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkProxy>
#include <QSettings>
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
    refresh.setSingleShot(true);
    lifetime.setSingleShot(true);
    lifetime.setTimerType(Qt::PreciseTimer);
    connect(&refresh, &QTimer::timeout, this, &Account::dashboard);
    connect(&lifetime, &QTimer::timeout, this, [this] {
        rejectAccess("Срок данных подписки истёк. Подключитесь к сети и повторите попытку.");
    });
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
        if (s != Qt::ApplicationActive)
            return;
        if (page == "code")
            check();
        else if (page == "home" && !current.usable())
            dashboard();
    });
}

void Account::store(QByteArray credential) {
    vault.start([credential] { SessionStore::save(credential); });
}
void Account::start() {
    reset();
    using Restore = std::pair<QByteArray, Snapshot>;
    auto *reader = new QFutureWatcher<Restore>(this);
    connect(reader, &QFutureWatcher<Restore>::finished, this, [this, reader, g = generation] {
        reader->deleteLater();
        if (g != generation)
            return;
        auto [token, snapshot] = reader->result();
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
        } else {
            memberToken.clear();
            QNetworkCookie cookie("agreevpn_session", token);
            cookie.setSecure(true);
            cookie.setHttpOnly(true);
            cookie.setPath("/");
            api.cookieJar()->setCookiesFromUrl({cookie}, origin);
        }
        credential = token;
        if (snapshot.usable())
            publish(std::move(snapshot));
        dashboard();
    });
    reader->setFuture(QtConcurrent::run(&vault, [] {
        const auto token = SessionStore::read();
        return Restore{token, Snapshot::load(token)};
    }));
}
void Account::reset(bool keepHome) {
    ++generation;
    incoming = {};
    refresh.stop();
    if (!keepHome) {
        lifetime.stop();
        page = "busy";
    }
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
    if (page == "home" && current.usable()) {
        reset(true);
        refresh.start(60000);
        return;
    }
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
    req.setRawHeader("User-Agent", (profile ? "Happ/4.8.0 AgreeVPN/" AGREE_VERSION " (" :
                                             "AgreeVPN/" AGREE_VERSION " (") + platform() + ")");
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
        if (status == 403 || (profile && (status == 404 || status == 410))) {
            if (!memberToken.isEmpty()) {
                rejectAccess("Проверьте лимит устройств семейного профиля у владельца подписки.");
                return;
            }
            rejectAccess("Проверьте срок подписки и лимит устройств в профиле.");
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
    req.setRawHeader("User-Agent", "AgreeVPN/" AGREE_VERSION);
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
    clearCache();
    reset();
    api.setCookieJar(new QNetworkCookieJar(&api));
    memberToken.clear();
    locations.clear();
    label.clear();
    index = 0;
    page = nextPage;
    error = message;
    emit changed();
}
void Account::logout() {
    clearCache();
    store({});
    if (session(api).isEmpty()) {
        cancel();
        return;
    }
    reset();
    request(endpoint("/api/account/session"), [this](QNetworkReply *) { cancel(); }, "DELETE");
}
void Account::clearCache() {
    if (!credential.isEmpty() || !current.profiles.isEmpty()) {
        emit signedOut();
        vault.start([] { Snapshot::remove(); });
    }
    credential.clear();
    current = {};
}

void Account::rejectAccess(QString message) {
    clearCache();
    fail(message);
}

void Account::dashboard() {
    if (page == "home" && !current.usable())
        clearCache();
    reset(page == "home" && current.usable());
    if (!memberToken.isEmpty()) {
        incoming.label = "Семейный профиль";
        fetchSubscription(endpoint("/" + memberToken));
        return;
    }
    const auto token = session(api);
    if (!token.isEmpty() && token != credential) {
        credential = token;
        store(token);
    }
    request(endpoint("/api/account/dashboard"), [this](QNetworkReply *r) {
        const auto data = QJsonDocument::fromJson(r->readAll()).object();
        if (data.isEmpty()) {
            fail("Не удалось загрузить данные подписки.");
            return;
        }
        incoming.label = data["account"].toObject()["label"].toString();
        QUrl url(data["subscription"].toObject()["subscriptionUrl"].toString(), QUrl::StrictMode);
        if (!Profile::trusted(url) || url.path().size() < 2) {
            rejectAccess("Для подключения нужна активная подписка.");
            return;
        }
        fetchSubscription(url);
    });
}

void Account::fetchSubscription(const QUrl &url) {
    request(url, [this](QNetworkReply *r) {
        incoming.subscription = r->readAll();
        incoming.routing = r->rawHeader("routing");
        const auto now = QDateTime::currentSecsSinceEpoch();
        incoming.validUntil = now + 86400;
        for (const auto &part : r->rawHeader("subscription-userinfo").split(';')) {
            const auto field = part.trimmed();
            if (field.startsWith("expire=") && field.mid(7).toLongLong() > 0)
                incoming.validUntil = qMin(incoming.validUntil, field.mid(7).toLongLong());
        }
        if (incoming.validUntil <= now) {
            rejectAccess("Срок подписки истёк.");
            return;
        }
        if (!incoming.parse()) {
            fail("Не удалось получить локации и правила маршрутизации.");
            return;
        }
        incoming.refreshSeconds = qBound(1, r->rawHeader("profile-update-interval").toInt(), 24) * 3600;
        prepareDatabases();
    }, "GET", true);
}

void Account::prepareDatabases() {
    remaining = incoming.assets.size();
    incoming.databases.resize(remaining);
    auto ready = [this](int i, QByteArray bytes) {
        incoming.databases[i] = std::move(bytes);
        if (--remaining)
            return;
        if (!incoming.usable()) {
            rejectAccess("Срок подписки истёк.");
            return;
        }
        const auto token = memberToken.isEmpty() ? session(api) : familyPrefix + memberToken.toLatin1();
        if (token.isEmpty()) {
            clearAccount("login");
            return;
        }
        if (credential != token) {
            credential = token;
            store(token);
        }
        vault.start([data = incoming, token] { data.save(token); });
        publish(std::move(incoming));
    };
    for (int i = 0; i < incoming.assets.size(); ++i) {
        const auto file = incoming.assets[i];
        if (current.assets.size() > i && current.assets[i].version == file.version) {
            ready(i, current.databases[i]);
            continue;
        }
        const auto bytes = Snapshot::readGeo(file);
        if (!bytes.isEmpty()) {
            ready(i, bytes);
            continue;
        }
        request(file.url, [this, ready, i, file](QNetworkReply *r) {
            auto bytes = r->readAll();
            if (!file.matches(bytes)) {
                fail("Не удалось проверить базу маршрутизации.");
                return;
            }
            ready(i, std::move(bytes));
        });
    }
}

void Account::publish(Snapshot data) {
    const auto saved = QSettings().value("location").toString();
    current = std::move(data);
    current.subscription.clear();
    current.routing.clear();
    label = current.label;
    locations.clear();
    index = 0;
    for (int i = 0; i < current.profiles.size(); ++i) {
        const auto &profile = current.profiles[i];
        locations.append(profile.location());
        if (profile.name == saved)
            index = i;
    }
    const int seconds = int(qMax<qint64>(1, current.validUntil - QDateTime::currentSecsSinceEpoch()));
    lifetime.start(seconds * 1000);
    if (seconds > 30)
        refresh.start(qMin(current.refreshSeconds, seconds - 30) * 1000);
    page = "home";
    emit changed();
}

void Account::choose(int i) {
    if (i < 0 || i >= current.profiles.size())
        return;
    index = i;
    QSettings().setValue("location", current.profiles[i].name);
    emit changed();
}

void Account::activate(bool switching) {
    if (page != "home")
        return;
    if (!current.usable()) {
        rejectAccess("Обновите данные подписки.");
        return;
    }
    emit connectRequested(payload(switching));
}

QByteArray Account::payload(bool switching) const {
    if (page != "home" || !current.usable() || index < 0 || index >= current.profiles.size())
        return {};
    QJsonObject data{{"profile", current.profiles[index].config}};
    if (!switching)
        for (int i = 0; i < current.assets.size(); ++i)
            data[current.assets[i].name] = QString::fromLatin1(current.databases[i].toBase64());
    return QJsonDocument(data).toJson(QJsonDocument::Compact);
}
