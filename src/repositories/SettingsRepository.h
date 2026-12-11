// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Database.h"

#include <QObject>
#include <QString>

namespace moodboost {

class SettingsRepository : public QObject {
    Q_OBJECT

public:
    explicit SettingsRepository(Database& db, QObject* parent = nullptr);

    QString getString(const QString& key, const QString& defaultValue = QString()) const;
    bool getBool(const QString& key, bool defaultValue = false) const;
    int getInt(const QString& key, int defaultValue = 0) const;
    qint64 getInt64(const QString& key, qint64 defaultValue = 0) const;

    void setString(const QString& key, const QString& value);
    void setBool(const QString& key, bool value);
    void setInt(const QString& key, int value);
    void setInt64(const QString& key, qint64 value);

    // Typed accessors for all documented `app_settings` keys (§5)
    QString displayName() const;
    void setDisplayName(const QString& name);

    bool notificationsEnabled() const;
    void setNotificationsEnabled(bool enabled);

    bool dailyReminderEnabled() const;
    void setDailyReminderEnabled(bool enabled);

    QString reminderTime() const; // "HH:mm"
    void setReminderTime(const QString& hhmm);

    bool closeToTray() const;
    void setCloseToTray(bool enabled);

    int autoLockMinutes() const; // 1..60, default 5
    void setAutoLockMinutes(int minutes);

    bool lockOnMinimize() const;
    void setLockOnMinimize(bool enabled);

    bool onlineContentEnabled() const; // default false (§4.6)
    void setOnlineContentEnabled(bool enabled);

    bool gameMoodTuningEnabled() const; // default true (§4.7)
    void setGameMoodTuningEnabled(bool enabled);

    QString helplineCountry() const; // default "US"
    void setHelplineCountry(const QString& countryCode);

    bool firstRunCompleted() const;
    void setFirstRunCompleted(bool completed);

    bool aiEnabled() const; // default false (§4.12)
    void setAiEnabled(bool enabled);

    QString aiModelProfile() const; // "standard" or "lite"
    void setAiModelProfile(const QString& profile);

    bool aiSaveHistory() const; // default true (§4.12)
    void setAiSaveHistory(bool save);

    qint64 supportBannerDismissedAtMs() const;
    void setSupportBannerDismissedAtMs(qint64 utcMs);

    // Optional Tor-based anonymous fixed group chat (strictly manual opt-in, default false)
    bool torChatEnabled() const;
    void setTorChatEnabled(bool enabled);

    QString torSocksHost() const;
    void setTorSocksHost(const QString& host);

    int torSocksPort() const;
    void setTorSocksPort(int port);

    QString torOnionHost() const;
    void setTorOnionHost(const QString& host);

    int torOnionPort() const;
    void setTorOnionPort(int port);

    bool torOnionUseTls() const;
    void setTorOnionUseTls(bool useTls);

signals:
    void settingChanged(const QString& key);

private:
    Database& m_db;
};

} // namespace moodboost
