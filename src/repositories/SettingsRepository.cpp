// SPDX-License-Identifier: GPL-3.0-or-later
#include "repositories/SettingsRepository.h"

#include <algorithm>
#include <exception>

namespace moodboost {

SettingsRepository::SettingsRepository(Database& db, QObject* parent)
    : QObject(parent)
    , m_db(db) {}

QString SettingsRepository::getString(const QString& key, const QString& defaultValue) const {
    if (!m_db.isOpen() || key.isEmpty()) {
        return defaultValue;
    }

    try {
        SQLite::Statement q(m_db.handle(), "SELECT value FROM app_settings WHERE key = ?");
        q.bind(1, key.toStdString());
        if (q.executeStep() && !q.getColumn(0).isNull()) {
            return QString::fromStdString(q.getColumn(0).getString());
        }
    } catch (const std::exception&) {
    }
    return defaultValue;
}

bool SettingsRepository::getBool(const QString& key, bool defaultValue) const {
    const QString raw = getString(key);
    if (raw.isEmpty()) {
        return defaultValue;
    }

    const QString lower = raw.trimmed().toLower();
    if (lower == QLatin1String("true") || lower == QLatin1String("1") || lower == QLatin1String("yes")) {
        return true;
    }
    if (lower == QLatin1String("false") || lower == QLatin1String("0") || lower == QLatin1String("no")) {
        return false;
    }
    return defaultValue;
}

int SettingsRepository::getInt(const QString& key, int defaultValue) const {
    const QString raw = getString(key);
    if (raw.isEmpty()) {
        return defaultValue;
    }

    bool ok = false;
    const int val = raw.trimmed().toInt(&ok);
    return ok ? val : defaultValue;
}

qint64 SettingsRepository::getInt64(const QString& key, qint64 defaultValue) const {
    const QString raw = getString(key);
    if (raw.isEmpty()) {
        return defaultValue;
    }

    bool ok = false;
    const qint64 val = raw.trimmed().toLongLong(&ok);
    return ok ? val : defaultValue;
}

void SettingsRepository::setString(const QString& key, const QString& value) {
    if (!m_db.isOpen() || key.isEmpty()) {
        return;
    }

    try {
        SQLite::Statement q(
            m_db.handle(),
            "INSERT INTO app_settings (key, value) VALUES (?, ?) "
            "ON CONFLICT(key) DO UPDATE SET value = excluded.value");
        q.bind(1, key.toStdString());
        q.bind(2, value.toStdString());
        q.exec();
        emit settingChanged(key);
    } catch (const std::exception&) {
    }
}

void SettingsRepository::setBool(const QString& key, bool value) {
    setString(key, value ? QStringLiteral("true") : QStringLiteral("false"));
}

void SettingsRepository::setInt(const QString& key, int value) {
    setString(key, QString::number(value));
}

void SettingsRepository::setInt64(const QString& key, qint64 value) {
    setString(key, QString::number(value));
}

QString SettingsRepository::displayName() const {
    return getString(QStringLiteral("display_name"));
}

void SettingsRepository::setDisplayName(const QString& name) {
    setString(QStringLiteral("display_name"), name.trimmed());
}

bool SettingsRepository::notificationsEnabled() const {
    return getBool(QStringLiteral("notifications_enabled"), true);
}

void SettingsRepository::setNotificationsEnabled(bool enabled) {
    setBool(QStringLiteral("notifications_enabled"), enabled);
}

bool SettingsRepository::dailyReminderEnabled() const {
    return getBool(QStringLiteral("daily_reminder_enabled"), false);
}

void SettingsRepository::setDailyReminderEnabled(bool enabled) {
    setBool(QStringLiteral("daily_reminder_enabled"), enabled);
}

QString SettingsRepository::reminderTime() const {
    return getString(QStringLiteral("reminder_time"), QStringLiteral("20:00"));
}

void SettingsRepository::setReminderTime(const QString& hhmm) {
    setString(QStringLiteral("reminder_time"), hhmm);
}

bool SettingsRepository::closeToTray() const {
    return getBool(QStringLiteral("close_to_tray"), false);
}

void SettingsRepository::setCloseToTray(bool enabled) {
    setBool(QStringLiteral("close_to_tray"), enabled);
}

int SettingsRepository::autoLockMinutes() const {
    return std::clamp(getInt(QStringLiteral("auto_lock_minutes"), 5), 1, 60);
}

void SettingsRepository::setAutoLockMinutes(int minutes) {
    setInt(QStringLiteral("auto_lock_minutes"), std::clamp(minutes, 1, 60));
}

bool SettingsRepository::lockOnMinimize() const {
    return getBool(QStringLiteral("lock_on_minimize"), false);
}

void SettingsRepository::setLockOnMinimize(bool enabled) {
    setBool(QStringLiteral("lock_on_minimize"), enabled);
}

bool SettingsRepository::onlineContentEnabled() const {
    return getBool(QStringLiteral("online_content_enabled"), true);
}

void SettingsRepository::setOnlineContentEnabled(bool enabled) {
    setBool(QStringLiteral("online_content_enabled"), enabled);
}

bool SettingsRepository::gameMoodTuningEnabled() const {
    return getBool(QStringLiteral("game_mood_tuning"), true);
}

void SettingsRepository::setGameMoodTuningEnabled(bool enabled) {
    setBool(QStringLiteral("game_mood_tuning"), enabled);
}

QString SettingsRepository::helplineCountry() const {
    return getString(QStringLiteral("helpline_country"), QStringLiteral("US"));
}

void SettingsRepository::setHelplineCountry(const QString& countryCode) {
    setString(QStringLiteral("helpline_country"), countryCode);
}

bool SettingsRepository::firstRunCompleted() const {
    return getBool(QStringLiteral("first_run_completed"), false);
}

void SettingsRepository::setFirstRunCompleted(bool completed) {
    setBool(QStringLiteral("first_run_completed"), completed);
}

bool SettingsRepository::aiEnabled() const {
    return getBool(QStringLiteral("ai_enabled"), false);
}

void SettingsRepository::setAiEnabled(bool enabled) {
    setBool(QStringLiteral("ai_enabled"), enabled);
}

QString SettingsRepository::aiModelProfile() const {
    const QString profile = getString(QStringLiteral("ai_model_profile"), QStringLiteral("standard"));
    return (profile == QLatin1String("lite")) ? QStringLiteral("lite") : QStringLiteral("standard");
}

void SettingsRepository::setAiModelProfile(const QString& profile) {
    setString(
        QStringLiteral("ai_model_profile"),
        (profile == QLatin1String("lite")) ? QStringLiteral("lite") : QStringLiteral("standard"));
}

bool SettingsRepository::aiSaveHistory() const {
    return getBool(QStringLiteral("ai_save_history"), true);
}

void SettingsRepository::setAiSaveHistory(bool save) {
    setBool(QStringLiteral("ai_save_history"), save);
}

qint64 SettingsRepository::supportBannerDismissedAtMs() const {
    return getInt64(QStringLiteral("support_banner_dismissed_at_ms"), 0);
}

void SettingsRepository::setSupportBannerDismissedAtMs(qint64 utcMs) {
    setInt64(QStringLiteral("support_banner_dismissed_at_ms"), utcMs);
}

bool SettingsRepository::torChatEnabled() const {
    return getBool(QStringLiteral("tor_chat_enabled"), false);
}

void SettingsRepository::setTorChatEnabled(bool enabled) {
    setBool(QStringLiteral("tor_chat_enabled"), enabled);
}

QString SettingsRepository::torSocksHost() const {
    const QString host = getString(QStringLiteral("tor_socks_host"), QStringLiteral("127.0.0.1")).trimmed();
    return host.isEmpty() ? QStringLiteral("127.0.0.1") : host;
}

void SettingsRepository::setTorSocksHost(const QString& host) {
    const QString clean = host.trimmed();
    setString(QStringLiteral("tor_socks_host"), clean.isEmpty() ? QStringLiteral("127.0.0.1") : clean);
}

int SettingsRepository::torSocksPort() const {
    return std::clamp(getInt(QStringLiteral("tor_socks_port"), 9050), 1, 65535);
}

void SettingsRepository::setTorSocksPort(int port) {
    setInt(QStringLiteral("tor_socks_port"), std::clamp(port, 1, 65535));
}

QString SettingsRepository::torOnionHost() const {
    const QString fallback = QStringLiteral(MOODBOOST_TOR_CHAT_HOST);
    const QString host = getString(QStringLiteral("tor_onion_host"), fallback).trimmed().toLower();
    // Auto-migrate away from the previous SASL-only default relay so existing users connect anonymously immediately
    if (host.isEmpty() || host == QLatin1String("dtlbunzs5b7s5sl775quwezleyeplxzicdoh3cnhm7feolxmkfd42nqd.onion")) {
        return fallback;
    }
    return host;
}

void SettingsRepository::setTorOnionHost(const QString& host) {
    const QString clean = host.trimmed().toLower();
    setString(QStringLiteral("tor_onion_host"),
              clean.isEmpty() ? QStringLiteral(MOODBOOST_TOR_CHAT_HOST) : clean);
}

int SettingsRepository::torOnionPort() const {
    return std::clamp(getInt(QStringLiteral("tor_onion_port"), MOODBOOST_TOR_CHAT_PORT), 1, 65535);
}

void SettingsRepository::setTorOnionPort(int port) {
    setInt(QStringLiteral("tor_onion_port"), std::clamp(port, 1, 65535));
}

bool SettingsRepository::torOnionUseTls() const {
    return getBool(QStringLiteral("tor_onion_use_tls"), false);
}

void SettingsRepository::setTorOnionUseTls(bool useTls) {
    setBool(QStringLiteral("tor_onion_use_tls"), useTls);
}

} // namespace moodboost
