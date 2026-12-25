#pragma once
#include <QByteArray>

namespace SessionStore {
QByteArray read();
void save(const QByteArray &session);
} // namespace SessionStore
