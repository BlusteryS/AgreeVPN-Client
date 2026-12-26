#include "Snapshot.h"
#include <QCborMap>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <monocypher.h>
#include <cstring>

namespace {
constexpr int limit = 16 * 1024 * 1024;
constexpr int nonceSize = 24, overhead = nonceSize + 16;
QDir cache() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/profiles");
}
QString geoName(const GeoAsset &asset) {
    return asset.name + "." + QString::fromLatin1(asset.version);
}
QByteArray readFile(const QString &name, int maxSize) {
    QFile f(cache().filePath(name));
    if (!f.open(QFile::ReadOnly) || f.size() <= 0 || f.size() > maxSize)
        return {};
    return f.read(maxSize);
}
bool writeFile(const QString &name, const QByteArray &bytes) {
    QSaveFile f(cache().filePath(name));
    return f.open(QFile::WriteOnly) && f.setPermissions(QFile::ReadOwner | QFile::WriteOwner) &&
           f.write(bytes) == bytes.size() && f.commit();
}
QByteArray keyFor(const QByteArray &credential) {
    return QCryptographicHash::hash("AgreeVPN/profile/v1/" + credential, QCryptographicHash::Sha256);
}
const uint8_t *bytes(const QByteArray &data) {
    return reinterpret_cast<const uint8_t *>(data.constData());
}
} // namespace

bool Snapshot::parse() {
    profiles = Profile::parse(subscription);
    assets = Profile::assets(routing);
    return !profiles.isEmpty() && assets.size() == 2;
}

bool Snapshot::usable() const {
    const auto now = QDateTime::currentSecsSinceEpoch();
    return validUntil > now && validUntil <= now + 86400 && !profiles.isEmpty() &&
           assets.size() == 2 && databases.size() == 2 &&
           !databases[0].isEmpty() && !databases[1].isEmpty();
}

QByteArray Snapshot::readGeo(const GeoAsset &asset) {
    auto data = readFile(geoName(asset), limit);
    return asset.matches(data) ? data : QByteArray();
}

Snapshot Snapshot::load(const QByteArray &credential) {
    if (credential.isEmpty())
        return {};
    const auto blob = readFile("current", limit + 1024 * 1024);
    if (blob.size() <= overhead)
        return {};
    QByteArray plain(blob.size() - overhead, Qt::Uninitialized);
    auto key = keyFor(credential);
    const auto *p = bytes(blob);
    const int result = crypto_aead_unlock(reinterpret_cast<uint8_t *>(plain.data()), p + nonceSize,
                                          bytes(key), p, nullptr, 0, p + overhead, plain.size());
    crypto_wipe(key.data(), key.size());
    if (result != 0)
        return {};
    const auto map = QCborValue::fromCbor(plain).toMap();
    Snapshot snapshot;
    snapshot.validUntil = map.value(0).toInteger();
    if (snapshot.validUntil <= QDateTime::currentSecsSinceEpoch())
        return {};
    snapshot.label = map.value(1).toString();
    snapshot.subscription = map.value(2).toByteArray();
    snapshot.routing = map.value(3).toByteArray();
    if (!snapshot.parse())
        return {};
    for (const auto &asset : snapshot.assets)
        snapshot.databases.append(readGeo(asset));
    return snapshot.usable() ? snapshot : Snapshot{};
}

void Snapshot::save(const QByteArray &credential) const {
    if (credential.isEmpty() || !usable() || !cache().mkpath("."))
        return;
    QStringList keep;
    for (int i = 0; i < assets.size(); ++i) {
        const auto name = geoName(assets[i]);
        keep.append(name);
        if (readGeo(assets[i]).isEmpty() && !writeFile(name, databases[i]))
            return;
    }
    const auto plain = QCborMap{{0, validUntil}, {1, label}, {2, subscription}, {3, routing}}.toCborValue().toCbor();
    QByteArray blob(overhead + plain.size(), Qt::Uninitialized);
    quint32 nonce[nonceSize / sizeof(quint32)];
    QRandomGenerator::system()->fillRange(nonce);
    std::memcpy(blob.data(), nonce, nonceSize);
    auto *p = reinterpret_cast<uint8_t *>(blob.data());
    auto key = keyFor(credential);
    crypto_aead_lock(p + overhead, p + nonceSize, bytes(key), p, nullptr, 0, bytes(plain), plain.size());
    crypto_wipe(key.data(), key.size());
    if (writeFile("current", blob))
        for (const auto &file : cache().entryList({"*.dat.*"}, QDir::Files))
            if (!keep.contains(file))
                cache().remove(file);
}

void Snapshot::remove() {
    cache().remove("current");
}
