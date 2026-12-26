#pragma once
#include <QDir>
#include <QGuiApplication>
#include <QSaveFile>
#include <QStandardPaths>

namespace DesktopEntry {
inline bool save(const QString &path, const QByteArray &data) {
    if (data.isEmpty())
        return false;
    QFile current(path);
    if (current.open(QFile::ReadOnly) && current.read(data.size() + 1) == data)
        return true;
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QSaveFile file(path);
    return file.open(QFile::WriteOnly) && file.write(data) == data.size() && file.commit();
}

inline void install() {
    const QString id = QStringLiteral("com.tindapp.AgreeVPN");
    QGuiApplication::setDesktopFileName(id);
    const auto binary = QCoreApplication::applicationFilePath();
    const auto root = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (binary == "/usr/lib/agreevpn/AgreeVPN" || root.isEmpty() ||
        !QFile::exists(QCoreApplication::applicationDirPath() + "/network.version"))
        return;

    const QString entry = root + "/applications/" + id + ".desktop";
    const QString icon = root + "/icons/hicolor/64x64/apps/" + id + ".png";
    const QByteArray marker = "X-AgreeVPN-Portable=true\n";
    QFile current(entry);
    if (current.exists() && (!current.open(QFile::ReadOnly) || !current.read(8192).contains(marker)))
        return; // Respect a manually created launcher.
    QFile png(":/assets/icon.png");
    if (!png.open(QFile::ReadOnly) || !save(icon, png.readAll()))
        return;

    // Exec is first unescaped as a desktop entry string, then parsed as a quoted command.
    auto escaped = [](QString value) {
        return value.replace("\\", "\\\\").replace("\n", "\\n").replace("\r", "\\r").replace("\t", "\\t").toUtf8();
    };
    QString command = binary;
    command.replace("\\", "\\\\").replace("\"", "\\\"").replace("$", "\\$").replace("`", "\\`").replace("%", "%%");
    save(entry, "[Desktop Entry]\nType=Application\nName=AgreeVPN\nExec=\"" + escaped(command) +
                "\"\nIcon=" + escaped(icon) + "\nStartupWMClass=AgreeVPN\nCategories=Network;\n" + marker);
}
} // namespace DesktopEntry
