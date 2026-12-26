#pragma once
#include <QProcess>

class Installer final : public QObject {
    Q_OBJECT
  public:
    Installer();
    void install(const QString &path);
    bool relaunch() const;
  signals:
    void incomplete(QString reason);
  private:
    void restart(const QString &executable);
    QProcess installer;
    QString restartPath;
};
