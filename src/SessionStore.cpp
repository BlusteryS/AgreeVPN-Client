#include "SessionStore.h"
#include <QProcess>
#ifdef Q_OS_WIN
#include <windows.h>
#include <wincred.h>
#elif defined(Q_OS_MACOS)
#include <Security/Security.h>
#elif defined(Q_OS_ANDROID)
#include <QCoreApplication>
#include <QJniObject>
#endif

namespace {
QByteArray access(const QByteArray *value) {
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    QProcess secret;
    QStringList args;
    if (!value)
        args << "lookup";
    else if (value->isEmpty())
        args << "clear";
    else
        args << "store" << "--label=AgreeVPN";
    args << "service" << "com.tindapp.agreevpn" << "type" << "session";
    secret.start("/usr/bin/secret-tool", args);
    if (value)
        secret.write(*value);
    secret.closeWriteChannel();
    if (!secret.waitForFinished(5000)) {
        secret.kill();
        secret.waitForFinished();
        return {};
    }
    return secret.readAllStandardOutput().trimmed();
#elif defined(Q_OS_WIN)
    wchar_t target[] = L"com.tindapp.agreevpn";
    if (value) {
        if (value->isEmpty())
            CredDeleteW(target, CRED_TYPE_GENERIC, 0);
        else {
            CREDENTIALW item{};
            item.TargetName = target;
            item.Type = CRED_TYPE_GENERIC;
            item.Persist = CRED_PERSIST_LOCAL_MACHINE;
            item.CredentialBlobSize = value->size();
            item.CredentialBlob = (LPBYTE)value->constData();
            CredWriteW(&item, 0);
        }
    } else {
        PCREDENTIALW item = nullptr;
        if (CredReadW(target, CRED_TYPE_GENERIC, 0, &item)) {
            QByteArray result((char *)item->CredentialBlob, item->CredentialBlobSize);
            CredFree(item);
            return result;
        }
    }
#elif defined(Q_OS_MACOS)
    constexpr char service[] = "com.tindapp.agreevpn";
    SecKeychainItemRef item = nullptr;
    UInt32 size = 0;
    void *data = nullptr;
    auto status = SecKeychainFindGenericPassword(nullptr, sizeof(service) - 1, service, 7, "session", &size,
                                                 &data, &item);
    QByteArray result(static_cast<char *>(data), size);
    if (data)
        SecKeychainItemFreeContent(nullptr, data);
    if (value && status == errSecItemNotFound && !value->isEmpty())
        SecKeychainAddGenericPassword(nullptr, sizeof(service) - 1, service, 7, "session", value->size(),
                                      value->data(), nullptr);
    if (item) {
        if (value && value->isEmpty())
            SecKeychainItemDelete(item);
        else if (value)
            SecKeychainItemModifyAttributesAndData(item, nullptr, value->size(), value->data());
        CFRelease(item);
    }
    return result;
#elif defined(Q_OS_ANDROID)
    auto context = QNativeInterface::QAndroidApplication::context();
    auto input = value ? QJniObject::fromString(QString::fromLatin1(*value)) : QJniObject();
    return QJniObject::callStaticObjectMethod(
               "com/tindapp/agreevpn/Vault", "session",
               "(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;", context.object(),
               input.object())
        .toString()
        .toLatin1();
#endif
    return {};
}
} // namespace
QByteArray SessionStore::read() { return access(nullptr); }
void SessionStore::save(const QByteArray &session) { access(&session); }
