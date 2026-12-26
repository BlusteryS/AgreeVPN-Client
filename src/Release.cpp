#include "Release.h"
#include <QCoreApplication>
#include <QDir>
#include <QRegularExpression>
#include <monocypher-ed25519.h>

Release Release::verify(const QByteArray &manifest, const QString &package, const QByteArray &publicKey) {
    constexpr int signatureSize = 64;
    if (publicKey.size() != 32 || manifest.size() <= signatureSize || manifest.size() > 8192)
        return {};
    auto *data = reinterpret_cast<const uint8_t *>(manifest.constData());
    auto *key = reinterpret_cast<const uint8_t *>(publicKey.constData());
    if (crypto_ed25519_check(data, key, data + signatureSize, manifest.size() - signatureSize) != 0)
        return {};
    auto lines = manifest.mid(signatureSize).split('\n');
    const auto tag = QString::fromLatin1(lines.takeFirst());
    static const QRegularExpression versionPattern(R"(\Av[0-9]{1,6}\.[0-9]{1,6}\.[0-9]{1,6}\z)");
    if (!versionPattern.match(tag).hasMatch())
        return {};
    QByteArray hash;
    for (const auto &line : lines) {
        if (line.mid(64) != "  " + package.toLatin1())
            continue;
        const auto hex = line.left(64);
        const auto digest = QByteArray::fromHex(hex);
        if (!hash.isEmpty() || digest.size() != 32 || digest.toHex() != hex)
            return {};
        hash = digest;
    }
    if (hash.isEmpty())
        return {};
    return {QVersionNumber::fromString(tag.mid(1)), hash};
}

QString Release::packageName() {
#if defined(Q_PROCESSOR_ARM_64)
    constexpr bool arm = true;
#else
    constexpr bool arm = false;
#endif
#ifdef Q_OS_ANDROID
    return arm ? "AgreeVPN-Android-arm64-v8a.apk" : "AgreeVPN-Android-x86_64.apk";
#elif defined(Q_OS_WIN)
    return "AgreeVPN-Windows-x64.exe";
#elif defined(Q_OS_MACOS)
    return arm ? "AgreeVPN-macOS-arm64.pkg" : "AgreeVPN-macOS-x86_64.pkg";
#else
    if (!qEnvironmentVariableIsEmpty("AGREE_APPIMAGE"))
        return arm ? "AgreeVPN-Linux-aarch64.AppImage" : "AgreeVPN-Linux-x86_64.AppImage";
    const QString arch = arm ? "arm64" : "amd64";
    return "AgreeVPN-Linux-" + arch +
           (QCoreApplication::applicationDirPath() == "/usr/lib/agreevpn" ? ".deb" : ".tar.gz");
#endif
}
