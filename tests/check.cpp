#include "Account.h"
#include "SubscriptionLink.h"
#include "Tunnel.h"
#include "Updater.h"
#include "UpdateKey.h"
#include <monocypher-ed25519.h>
#include <QJsonArray>
#include <QJsonDocument>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QStandardPaths>
#include <QSettings>
#include <QTest>
#include <QSignalSpy>

#include "check.h"
#include <QDir>
#include "../platform/desktop/Policy.h"
#include "../platform/desktop/Startup.h"

static QString corePath() {
#ifdef Q_OS_WIN
    return QDir::current().absoluteFilePath("xray.exe");
#else
    return QDir::current().absoluteFilePath("xray");
#endif
}

void Check::probe() {
    ConnectionProbe probe;
    QJsonObject conf{{"outbounds",QJsonArray{QJsonObject{{"protocol","freedom"}}}}};
    QVERIFY(probe.routeThroughCore(conf));
    checkCore(conf);
    QVERIFY(probe.request(0).url().port() != probe.request(1).url().port());
    for (int i : {0, 1}) {
        auto request = probe.request(i);
        QCOMPARE(request.url().host(), "127.0.0.1");
        QCOMPARE(request.peerVerifyName(), QString::fromLatin1(request.rawHeader("Host")));
        QVERIFY(!request.peerVerifyName().isEmpty());
    }
    // Both loopback reservations are now closed. A cancelled check must not
    // finish the next check or leave a second retry queued.
    QSignalSpy results(&probe, &ConnectionProbe::finished);
    probe.start();
    probe.cancel();
    QVERIFY(!probe.active());
    QCOMPARE(results.count(), 0);
    probe.start();
    QTRY_COMPARE_WITH_TIMEOUT(results.count(), 1, 12000);
    QVERIFY(!results.first().first().toBool());
    QVERIFY(!probe.active());
}

void Check::startup() {
    TunOptions options;
    const QByteArray ipv6 = "failed to add interface address fd69:6167:7265::1/126";
    QVERIFY(Startup::failure(ipv6, 1, options).isEmpty());
    QVERIFY(!options.ipv6 && options.managedDns);
    QCOMPARE(Startup::failure(ipv6, 1, options), QByteArray("error ipv6-disabled"));
    const QByteArray dns = "resolvectl dns failed";
    QCOMPARE(Startup::failure("revert failed; " + dns, 1, options), QByteArray("error dns-backend"));
    QVERIFY(options.managedDns);
#ifdef Q_OS_LINUX
    QVERIFY(Startup::failure(dns, 1, options).isEmpty());
    QVERIFY(!options.managedDns);
#endif
    QCOMPARE(Startup::failure(dns, 1, options), QByteArray("error dns-backend"));
    options = {};
    QCOMPARE(Startup::failure("failed to add interface address 172.31.253.1/30: operation not permitted", 1, options),
             QByteArray("error tun-permission"));
    QCOMPARE(Startup::failure("invalid", 23, options), QByteArray("error invalid-config"));
    QVERIFY(options.ipv6 && options.managedDns);
}

void Check::rules() {
    QByteArray profile = R"([{"remarks":"Авто","dns":{"queryStrategy":"UseIPv4","servers":["1.1.1.1","8.8.8.8"]},"inbounds":[{"protocol":"socks"}],
          "outbounds":[{"tag":"proxy","protocol":"vless","streamSettings":{"network":"raw","security":"reality","realitySettings":{"fingerprint":"chrome","publicKey":"D0zNcM6V7wib7if28fMGU4kVbpBeBMLtC6p0jTYvzAs","serverName":"example.org","shortId":"1234"}},"settings":{"vnext":[{"address":"192.0.2.1","port":443,"users":[{"id":"ba319769-1655-4e84-a037-eaa515d31350","encryption":"none"}]}]}},{"protocol":"freedom","tag":"DIRECT"},{"protocol":"blackhole","tag":"BLOCK"}],
          "routing":{"domainStrategy":"IPOnDemand","rules":[{"type":"field","outboundTag":"BLOCK","ip":["::/0"]},{"type":"field","outboundTag":"DIRECT","domain":["geosite:agreevpn"]},{"type":"field","outboundTag":"DIRECT","ip":["geoip:agreevpn"]},{"type":"field","outboundTag":"proxy","network":"tcp,udp"}]}}])";
    auto parsed = Profile::parse(profile);
    QCOMPARE(parsed.size(), 1);
    auto conf = parsed.first().config;
    const QJsonObject envelope{{"profile", conf}};
    const auto managed = QJsonDocument::fromJson(tunnelConfig(envelope)).object();
    const auto minimal = QJsonDocument::fromJson(tunnelConfig(envelope, {false, false})).object();
    QVERIFY(!minimal.isEmpty());
    const auto ipv4 = minimal["inbounds"].toArray().first().toObject()["settings"].toObject();
    QCOMPARE(ipv4["gateway"].toArray(), QJsonArray{"172.31.253.1/30"});
#ifdef Q_OS_MACOS
    QCOMPARE(ipv4["autoSystemRoutingTable"].toArray(), QJsonArray{"0.0.0.0/0"});
#else
    QCOMPARE(ipv4["autoSystemRoutingTable"].toArray(), (QJsonArray{"0.0.0.0/1", "128.0.0.0/1"}));
#endif
    QVERIFY(!ipv4.contains("autoSystemDnsToGateway"));
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    auto fallbackRules = minimal["routing"].toObject()["rules"].toArray();
    const auto fallbackDns = fallbackRules.takeAt(0).toObject();
#ifdef Q_OS_MACOS
    QCOMPARE(fallbackDns["ip"].toArray(), QJsonArray{"172.31.253.1/32"});
#else
    QCOMPARE(fallbackDns["ip"].toArray(), QJsonArray{"172.31.253.2/32"});
#endif
    QCOMPARE(fallbackDns["outboundTag"].toString(), QString("tun-dns"));
    QCOMPARE(fallbackRules, conf["routing"].toObject()["rules"].toArray());
    QCOMPARE(minimal["outbounds"], managed["outbounds"]);
#else
    QCOMPARE(minimal["routing"], conf["routing"]);
    QCOMPARE(minimal["outbounds"], conf["outbounds"]);
#endif
    checkCore(minimal);
    checkCore(managed);
    auto inbound = managed["inbounds"].toArray();
    QCOMPARE(inbound.size(), 1);
    QCOMPARE(inbound.first().toObject()["protocol"].toString(), QString("tun"));
    const auto settings = inbound.first().toObject()["settings"].toObject();
    QCOMPARE(settings["mtu"].toInt(), 1400);
#ifdef Q_OS_MACOS
    QCOMPARE(settings["autoSystemRoutingTable"].toArray(), (QJsonArray{"0.0.0.0/0", "::/0"}));
    QCOMPARE(settings["gateway"].toArray(), QJsonArray{"172.31.253.1/30"});
    QCOMPARE(managed["routing"], minimal["routing"]);
#else
    QVERIFY(settings["autoSystemRoutingTable"].toArray().contains("0.0.0.0/1"));
    QVERIFY(settings["autoSystemRoutingTable"].toArray().contains("128.0.0.0/1"));
#endif
#ifdef Q_OS_LINUX
    QVERIFY(settings["autoSystemDnsToGateway"].toBool());
    const auto first = managed["routing"].toObject()["rules"].toArray().first().toObject();
    QCOMPARE(first["inboundTag"].toArray().first().toString(), QString("tun-in"));
    QCOMPARE(first["ip"].toArray().first().toString(), QString("172.31.253.2/32"));
    QVERIFY(first["ip"].toArray().contains("fd69:6167:7265::2/128"));
    QCOMPARE(first["port"].toString(), QString("53"));
    QCOMPARE(first["network"].toString(), QString("tcp,udp"));
    const auto dns = managed["outbounds"].toArray().last().toObject();
    QCOMPARE(dns["protocol"].toString(), QString("dns"));
    QCOMPARE(dns["tag"], first["outboundTag"]);
#elif defined(Q_OS_WIN)
    QCOMPARE(settings["name"].toString(), "AgreeVPN");
    QVERIFY(settings["autoSystemWfpBlockLeak"].toArray().contains("dns"));
    QVERIFY(!settings["dns"].toArray().isEmpty());
#elif defined(Q_OS_MACOS)
    QVERIFY(!settings.contains("autoSystemDnsToGateway"));
    QCOMPARE(settings["autoOutboundsInterface"].toString(), "auto");
    if (qEnvironmentVariableIsSet("AGREE_MAC_TUN_TEST")) {
        // Exercise the real DNS rule without replacing the runner's default routes.
        auto fixture = managed;
        auto tun = inbound.first().toObject();
        auto scoped = settings;
        scoped["autoSystemRoutingTable"] = QJsonArray{"203.0.113.1/32"};
        tun["settings"] = scoped;
        fixture["inbounds"] = QJsonArray{tun};
        auto dns = fixture["dns"].toObject();
        dns["hosts"] = QJsonObject{{"dns-test.example", "192.0.2.29"}};
        fixture["dns"] = dns;
        QFile file("utun-test.json");
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const auto data = QJsonDocument(fixture).toJson();
        QCOMPARE(file.write(data), data.size());
    }
#endif
    const auto original = QJsonDocument::fromJson(profile).array().first().toObject();
    QVERIFY(!tunnelConfig({{"profile", QJsonObject{{"inbounds", inbound}, {"outbounds", original["outbounds"]}}}}).isEmpty());
    auto flat = conf;
    flat["remarks"] = "Example";
    const auto flatWire = QJsonDocument(QJsonArray{flat}).toJson(QJsonDocument::Compact);
    for (const char *host : {"example.org", "2001:db8::1", "192.0.2.1"}) {
        const auto profiles = Profile::parse(QByteArray(flatWire).replace("192.0.2.1", host));
        QCOMPARE(profiles.size(), 1);
        const auto cfg = tunnelConfig({{"profile", profiles.first().config}});
        QCOMPARE(cfg.isEmpty(), QString(host) == "example.org");
    }
    for (const char *bad : {"127.0.0.1", "::1", "0.0.0.0", "224.1.1.1", "host/other", "bad..example",
                            "fe80::1%eth0", "999.1.1.1", "user@example.org", "https://example.org"})
        QVERIFY(Profile::parse(QByteArray(flatWire).replace("192.0.2.1", bad)).isEmpty());
    QVERIFY(Profile::parse(profile.replace("geoip:agreevpn", "geoip:other")).isEmpty());
    QVERIFY(!Profile::trusted(QUrl("https://sub.tindapp.com@untrusted.org/")));
    QVERIFY(!Profile::trusted(QUrl("http://sub.tindapp.com/a")));
    checkCore(conf);
    auto sanitized = [](const QJsonObject &obj) {return tunnelConfig({{"profile",obj}});};
    QVERIFY(!sanitized(conf).isEmpty());
    auto unsafe = conf;
    unsafe["log"] = QJsonObject{{"access","/tmp/access.log"}};
    QVERIFY(!sanitized(unsafe).contains("/tmp/access.log"));
    unsafe["dns"] = QJsonObject{{"servers", QJsonArray{"ext:other:path"}}};
    QVERIFY(sanitized(unsafe).isEmpty());
    auto outs = conf["outbounds"].toArray();
    auto primary = outs.first().toObject();
    auto routing = conf["routing"].toObject();
    auto rules = routing["rules"].toArray();
    rules.removeLast();
    rules.append(QJsonObject{{"network", "tcp,udp"}, {"balancerTag", "auto"}, {"type", "field"}});
    routing["rules"] = rules;
    routing["balancers"] =
        QJsonDocument::fromJson(
            R"([{"tag":"auto","selector":["proxy"],"fallbackTag":"BLOCK","strategy":{"type":"leastLoad","settings":{"expected":1,"maxRTT":"5s","tolerance":0.1}}}])")
            .array();
    auto autoConfig = conf;
    autoConfig["routing"] = routing;
    autoConfig["burstObservatory"] =
        QJsonDocument::fromJson(
            R"({"subjectSelector":["proxy"],"pingConfig":{"destination":"https://connectivitycheck.gstatic.com/generate_204","interval":"15s","sampling":3,"timeout":"5s","httpMethod":"GET"}})")
            .object();
    QVERIFY(!sanitized(autoConfig).isEmpty());
    checkCore(autoConfig);
    primary["streamSettings"] =
        QJsonDocument::fromJson(
            R"({"network":"xhttp","security":"tls","tlsSettings":{"serverName":"example.org"},"xhttpSettings":{"path":"/","mode":"auto"}})")
            .object();
    outs[0] = primary;
    conf["outbounds"] = outs;
    QVERIFY(!sanitized(conf).isEmpty());
    checkCore(conf);
}

void Check::checkCore(const QJsonObject &conf) {
    QProcess core;
    core.start(corePath(), {"run", "-test", "-config", "stdin:"});
    core.write(QJsonDocument(conf).toJson());
    core.closeWriteChannel();
    QVERIFY(core.waitForFinished(6000));
    if (core.exitCode())
        qWarning() << core.readAllStandardOutput() << core.readAllStandardError();
    QCOMPARE(core.exitCode(), 0);
}
class UpdateFeed final : public QNetworkAccessManager {
  public:
    QByteArray manifest;
    QByteArray package;
    int downloads = 0;
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &request, QIODevice *body) override {
        const bool metadata = request.url().path().endsWith("/update.bin");
        if (!metadata)
            ++downloads;
        const auto data = metadata ? manifest : package;
        QNetworkRequest local(QUrl("data:application/octet-stream;base64," + data.toBase64()));
        return QNetworkAccessManager::createRequest(op, local, body);
    }
};

void Check::updates() {
    QCoreApplication::setOrganizationName("AgreeVPNTests");
    QStandardPaths::setTestModeEnabled(true);
    QSettings().remove("updates/required");
    uint8_t seed[32]{}, secret[64], publicKey[32];
    crypto_ed25519_key_pair(secret, publicKey, seed);
    const QByteArray key(reinterpret_cast<const char *>(publicKey), 32);
    const auto name = Release::packageName();
    const auto digest = QCryptographicHash::hash("installer", QCryptographicHash::Sha256);
    auto sign = [&](const QByteArray &tag) {
        const auto text = tag + "\n" + digest.toHex() + "  " + name.toLatin1() + "\n";
        QByteArray sig(64, Qt::Uninitialized);
        crypto_ed25519_sign(reinterpret_cast<uint8_t *>(sig.data()), secret,
                            reinterpret_cast<const uint8_t *>(text.constData()), text.size());
        return sig + text;
    };
    auto manifest = sign("v1.10.0");
    const auto release = Release::verify(manifest, name, key);
    QCOMPARE(release.digest, digest);
    QVERIFY(release.newerThan(QVersionNumber(1, 9, 9)));
    QVERIFY(!release.newerThan(QVersionNumber(1, 10, 0)));
    QVERIFY(!release.newerThan(QVersionNumber(2, 0, 0)));
    QVERIFY(Release::verify(manifest, "other.exe", key).digest.isEmpty());
    QVERIFY(Release::verify(manifest, name, QByteArray::fromHex(UpdatePublicKey)).digest.isEmpty());
    QVERIFY(Release::verify(sign("v1.2.3-beta"), name, key).digest.isEmpty());
    UpdateFeed feed;
    feed.manifest = sign("v9999.1.0");
    feed.package = "damaged";
    {
        Updater updater(feed, key);
        QSignalSpy blocked(&updater, &Updater::mandatory);
        QSignalSpy verified(&updater, &Updater::verified);
        updater.start();
        QTRY_COMPARE(blocked.size(), 1);
        QTRY_VERIFY(!updater.property("busy").toBool());
        QVERIFY(updater.required());
        QCOMPARE(verified.size(), 0);
    }
    feed.manifest = {};
    feed.package = "installer";
    {
        Updater updater(feed, key);
        QSignalSpy verified(&updater, &Updater::verified);
        updater.start();
        QVERIFY(updater.required());
        QTRY_COMPARE(verified.size(), 1);
        const auto file = verified.first().first().toString();
        QVERIFY(QFile::exists(file));
        updater.failed("cancelled");
        updater.retry();
        QCOMPARE(verified.size(), 2);
        QCOMPARE(feed.downloads, 2);
        QVERIFY(QFile::remove(file));
    }
    QSettings().remove("updates/required");
    manifest[70] = '9';
    QVERIFY(Release::verify(manifest, name, key).digest.isEmpty());
}

void Check::geo() {
    QJsonObject data;
    QList<QByteArray> bytes;
    for (QString name : {"geoip", "geosite"}) {
        QFile file(name + ".dat");
        QVERIFY(file.open(QFile::ReadOnly));
        bytes << file.readAll();
        auto hash = QCryptographicHash::hash(bytes.last(), QCryptographicHash::Sha256).toHex().left(16);
        QString key = name + "url";
        key[0] = key[0].toUpper();
        data[key] = "https://sub.tindapp.com/geo/" + name + ".dat?v=" + hash;
    }
    const auto header = "happ://routing/onadd/" + QJsonDocument(data).toJson().toBase64();
    auto assets = Profile::assets(header);
    QCOMPARE(assets.size(), 2);
    for (int i = 0; i < 2; ++i) {
        QVERIFY(assets[i].matches(bytes[i]));
        QVERIFY(!assets[i].matches(bytes[i] + "a"));
    }
    QStandardPaths::setTestModeEnabled(true);
    Snapshot snapshot;
    snapshot.label = "family member";
    snapshot.databases = bytes;
    snapshot.routing = header;
    snapshot.subscription = R"([{"remarks":"Test","outbounds":[{"protocol":"vless","settings":{"address":"example.org","port":443,"id":"private-test-value"}}],"routing":{"rules":[{"outboundTag":"DIRECT","ip":["geoip:agreevpn"],"domain":["geosite:agreevpn"]}]}}])";
    snapshot.validUntil = QDateTime::currentSecsSinceEpoch() + 300;
    QVERIFY(snapshot.parse());
    snapshot.save("first");
    auto restored = Snapshot::load("first");
    QVERIFY(restored.usable());
    QCOMPARE(restored.label, snapshot.label);
    QCOMPARE(restored.databases, bytes);
    QCOMPARE(restored.profiles.first().config, snapshot.profiles.first().config);
    QVERIFY(!Snapshot::load("other-account").usable());
    QVERIFY(!Snapshot::load("").usable());
    restored.validUntil = QDateTime::currentSecsSinceEpoch() - 1;
    QVERIFY(!restored.usable());
    QFile file(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/profiles/current");
    QVERIFY(file.open(QFile::ReadWrite));
    QVERIFY(!file.readAll().contains("private-test-value"));
    QVERIFY(file.write("x") == 1);
    file.close();
    QVERIFY(!Snapshot::load("first").usable());
    Snapshot::remove();
    QVERIFY(!file.exists());
}
void Check::endpoint() {
    EndpointResolver resolver;
    QSignalSpy prepared(&resolver, &EndpointResolver::prepared);
    QSignalSpy failed(&resolver, &EndpointResolver::failed);
    const auto direct = QJsonDocument::fromJson(
        R"({"outbounds":[{"protocol":"vless","settings":{"address":"192.0.2.1"}}]})").object();
    const QList<QByteArray> databases{"ip", "site"};
    const auto local = QJsonDocument::fromJson(
        R"({"outbounds":[{"protocol":"vless","settings":{"address":"localhost"}},{"protocol":"vless","settings":{"address":"LOCALHOST"}}]})").object();
    resolver.prepare({local, databases});
    resolver.prepare({direct, databases});
    QCOMPARE(prepared.count(), 1);
    const auto payload = prepared.first().first().value<TunnelPayload>();
    QCOMPARE(payload.profile, direct);
    QCOMPARE(payload.databases, databases);
    resolver.prepare({local, databases});
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 3000);
    QCOMPARE(prepared.count(), 1);
}

void Check::links() {
    auto owner = SubscriptionLink::parse("  https://sub.tindapp.com/abcDEFGHij12_-34/\n");
    QVERIFY(owner && !owner->family);
    QCOMPARE(owner->token, QString("abcDEFGHij12_-34"));
    auto member = SubscriptionLink::parse("https://sub.tindapp.com/0123456789abcdef0123456789abcdef");
    QVERIFY(member && member->family);
    QCOMPARE(member->token, QString("0123456789abcdef0123456789abcdef"));
    for (const auto *invalid : {"", "abcDEFGHij12_-34", "http://sub.tindapp.com/abcDEFGHij12_-34",
         "https://sub.tindapp.com.example.org/abcDEFGHij12_-34",
         "https://sub.tindapp.com@other.example/abcDEFGHij12_-34",
         "https://user@sub.tindapp.com/abcDEFGHij12_-34",
         "https://sub.tindapp.com:8080/abcDEFGHij12_-34",
         "https://sub.tindapp.com/api/account/session",
         "https://sub.tindapp.com/abcDEFGHij12_-34?redirect=example.org",
         "https://sub.tindapp.com/abcDEFGHij12_-34#other",
         "https://sub.tindapp.com/abcDEFGHij12_-34%2F",
         "https://sub.tindapp.com/abcDEFGHij12_-3"})
        QVERIFY(!SubscriptionLink::parse(invalid));
}
void Check::screens() {
    QQuickStyle::setStyle("Basic");
    Account account;
    Tunnel tunnel;
    QNetworkAccessManager updates;
    Updater updater(updates);
    QQmlApplicationEngine engine;
    QList<QQmlError> errors;
    connect(&engine, &QQmlEngine::warnings, this, [&](auto list) { errors.append(list); });
    engine.rootContext()->setContextProperty("updater", &updater);
    engine.rootContext()->setContextProperty("account", &account);
    engine.rootContext()->setContextProperty("tunnel", &tunnel);
    engine.load(QUrl("qrc:/ui/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    account.setProperty("page", "login");
    QTRY_VERIFY(window->isExposed());
    auto *link = window->findChild<QQuickItem *>("linkLogin");
    QVERIFY(link);
    QVERIFY(link->mapToScene({0, link->height()}).y() <= window->height());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      link->mapToScene({link->width()/2, link->height()/2}).toPoint());
    QTRY_COMPARE(account.property("page").toString(), QString("link"));
    auto *field = window->findChild<QQuickItem *>("subscriptionUrl");
    auto *submit = window->findChild<QQuickItem *>("linkSubmit");
    QVERIFY(field && submit);
    QVERIFY(!submit->isEnabled());
    field->setProperty("text", "https://example.org/invalid");
    QTRY_VERIFY(submit->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(submit, "clicked"));
    QCOMPARE(account.property("page").toString(), QString("link"));
    QVERIFY(!account.property("error").toString().isEmpty());
    account.cancel();
    QCOMPARE(account.property("page").toString(), QString("login"));
    QVERIFY(account.property("error").toString().isEmpty());
    QVariantList places;
    for (QString name : {"🇪🇺Авто","🇫🇮Финляндия 1","🇫🇮Финляндия 2","🇫🇮Финляндия 3","🇸🇪Швеция 1",
                         "🇩🇪 Германия 1","🇳🇱Нидерланды 1","🇷🇺✨ Белые списки"})
        places.append(Profile{name,{}}.location());
    QCOMPARE(places.first().toMap()["title"].toString(), QString("Авто"));
    QCOMPARE(places.last().toMap()["title"].toString(), QString("Белые списки"));
    for(const auto &place: places)
        QVERIFY(!place.toMap()["icon"].toString().isEmpty());
    Profile plain{"Название 🇸🇪", {}};
    QCOMPARE(plain.location()["title"].toString(), plain.name);
    account.setProperty("locations",places);
    account.setProperty("label","Александр");
    account.setProperty("provider", "telegram");
    account.setProperty("code", "123456");
    account.setProperty("page","home");
    for (int w: {420,340}) {
        window->resize(w,w==420 ? 680:480);
        QTRY_COMPARE(window->width(), w);
        QCoreApplication::processEvents();
        auto *selector = window->findChild<QQuickItem*>("selector");
        auto *label = window->findChild<QQuickItem*>("accountName");
        auto *logout = window->findChild<QQuickItem*>("logoutLabel");
        QVERIFY(selector && label && logout);
        auto *title = selector->findChild<QQuickItem*>("locationTitle");
        QVERIFY(title);
        QTRY_VERIFY(title->width() > 0 && label->width() > 0);
        QTRY_COMPARE(title->mapToScene({0,0}).x(),label->mapToScene({0,0}).x());
        auto mid=[](QQuickItem *t){return t->mapToScene({0,t->height()/2}).y();};
        QTRY_VERIFY(qAbs(mid(label)-mid(logout))<=1);
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,selector->mapToScene({15,15}).toPoint());
        auto *picker = window->findChild<QObject*>("locationPicker");
        QVERIFY(picker);
        QTRY_VERIFY(picker->property("opened").toBool());
        auto *body = picker->property("contentItem").value<QQuickItem*>();
        QVERIFY(body);
        auto *heading = body->findChild<QQuickItem*>("pickerHeading");
        auto *list = body->findChild<QQuickItem*>("pickerList");
        QVERIFY(heading && list);
        auto offset = heading->mapToItem(body, QPointF());
        QVERIFY(qAbs(offset.x()-offset.y()) <= 1);
        QCOMPARE(picker->property("leftPadding"),picker->property("bottomPadding"));
        QTRY_COMPARE(list->y() + list->height(), body->height());
        if (w == 420)
            QTRY_COMPARE(list->height(), list->property("contentHeight").toReal());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!picker->property("visible").toBool());
    }
    for (const auto &error : errors)
        qWarning() << error;
    QVERIFY(errors.isEmpty());
}
QTEST_MAIN(Check)
