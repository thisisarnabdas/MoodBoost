// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDate>
#include <QObject>
#include <QSystemTrayIcon>
#include <QTime>
#include <QTimer>

namespace moodboost {

class SettingsRepository;

class ReminderService : public QObject {
    Q_OBJECT

public:
    explicit ReminderService(QObject* parent = nullptr);

    void setSettingsRepository(SettingsRepository* settingsRepo);
    void setTrayIcon(QSystemTrayIcon* trayIcon);

    void start();
    void stop();

    /// Exposed for testing / immediate check on unlock.
    void checkNow(const QDate& today = QDate::currentDate(), const QTime& now = QTime::currentTime());

signals:
    /// Emitted when system tray notifications are unavailable so MainWindow displays an in-app banner + QApplication::alert() (§4.4).
    void inAppReminderBannerRequested(const QString& genericMessage);

private:
    SettingsRepository* m_settings = nullptr;
    QSystemTrayIcon* m_trayIcon = nullptr;
    QTimer m_timer;
    QDate m_lastFiredDate;
};

} // namespace moodboost
