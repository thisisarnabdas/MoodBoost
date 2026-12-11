// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QLocalServer>
#include <QLockFile>
#include <QObject>
#include <QString>
#include <memory>

namespace moodboost {

/// Qt-native single-instance guard (§2.9) using `QLockFile` (`moodboost.lock`) + `QLocalServer`/`QLocalSocket`.
class SingleInstanceGuard : public QObject {
    Q_OBJECT

public:
    explicit SingleInstanceGuard(const QString& appDataDir = QString(), QObject* parent = nullptr);
    ~SingleInstanceGuard() override;

    /// Tries to acquire the vault lock. If another instance owns it, sends `"raise"` over `QLocalSocket` and returns false.
    bool tryAcquireOrNotifyExisting();

    QString serverName() const { return m_serverName; }

signals:
    void raiseRequested();

private:
    QString m_appDataDir;
    QString m_serverName;
    std::unique_ptr<QLockFile> m_lockFile;
    QLocalServer m_server;
};

} // namespace moodboost
