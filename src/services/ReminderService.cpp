// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/ReminderService.h"

#include "repositories/SettingsRepository.h"

#include <QApplication>

namespace moodboost {

namespace {

constexpr int kReminderPollIntervalMs = 60 * 1000;
constexpr int kLateFireGraceSeconds = 3600;

} // namespace

ReminderService::ReminderService(QObject* parent)
    : QObject(parent) {
    m_timer.setInterval(kReminderPollIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        checkNow();
    });
}

void ReminderService::setSettingsRepository(SettingsRepository* settingsRepo) {
    m_settings = settingsRepo;
}

void ReminderService::setTrayIcon(QSystemTrayIcon* trayIcon) {
    m_trayIcon = trayIcon;
}

void ReminderService::start() {
    m_timer.start();
}

void ReminderService::stop() {
    m_timer.stop();
}

void ReminderService::checkNow(const QDate& today, const QTime& now) {
    if (!m_settings || !m_settings->dailyReminderEnabled()) {
        return;
    }
    if (!today.isValid() || !now.isValid() || m_lastFiredDate == today) {
        return;
    }

    const QString timeStr = m_settings->reminderTime().trimmed();
    QTime targetTime = QTime::fromString(timeStr, QStringLiteral("HH:mm"));
    if (!targetTime.isValid()) {
        targetTime = QTime::fromString(timeStr, QStringLiteral("H:mm"));
    }
    if (!targetTime.isValid()) {
        return;
    }

    const bool exactMinuteMatch = (now.hour() == targetTime.hour() && now.minute() == targetTime.minute());
    const bool withinGraceWindow = (now >= targetTime && targetTime.secsTo(now) <= kLateFireGraceSeconds);
    if (!exactMinuteMatch && !withinGraceWindow) {
        return;
    }

    m_lastFiredDate = today;

    // Privacy rule: reminder notifications must use generic text with zero mood or journal details.
    const QString genericMessage = tr("Time for your daily check-in.");

    if (m_trayIcon && QSystemTrayIcon::isSystemTrayAvailable() && QSystemTrayIcon::supportsMessages()) {
        m_trayIcon->showMessage(tr("MoodBoost"), genericMessage, QSystemTrayIcon::Information, 5000);
    } else {
        emit inAppReminderBannerRequested(genericMessage);
        QApplication::alert(nullptr);
    }
}

} // namespace moodboost
