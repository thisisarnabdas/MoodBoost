// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QDate>
#include <QDateTime>
#include <QMetaType>
#include <QString>
#include <QStringList>
#include <QTimeZone>
#include <QVector>
#include <cstdint>
#include <optional>

namespace moodboost {

struct MoodDefinition {
    QString key;
    QString label;
    QString emoji;
    int valence = 0;
    bool primary = false;
    QString affirmationGroup;
    QString iconPath;
};

inline const QVector<MoodDefinition>& allMoodDefinitions() {
    static const QVector<MoodDefinition> defs = {
        {QStringLiteral("happy"),    QStringLiteral("Happy"),    QStringLiteral("😊"),  2, true,  QStringLiteral("positive"),  QStringLiteral(":/icons/moods/happy.svg")},
        {QStringLiteral("sad"),      QStringLiteral("Sad"),      QStringLiteral("😢"), -2, true,  QStringLiteral("comfort"),   QStringLiteral(":/icons/moods/sad.svg")},
        {QStringLiteral("angry"),    QStringLiteral("Angry"),    QStringLiteral("😠"), -2, true,  QStringLiteral("release"),   QStringLiteral(":/icons/moods/angry.svg")},
        {QStringLiteral("tired"),    QStringLiteral("Tired"),    QStringLiteral("😴"), -1, true,  QStringLiteral("energy"),    QStringLiteral(":/icons/moods/tired.svg")},
        {QStringLiteral("anxious"),  QStringLiteral("Anxious"),  QStringLiteral("😰"), -2, true,  QStringLiteral("grounding"), QStringLiteral(":/icons/moods/anxious.svg")},
        {QStringLiteral("calm"),     QStringLiteral("Calm"),     QStringLiteral("😌"),  1, false, QStringLiteral("positive"),  QStringLiteral(":/icons/moods/calm.svg")},
        {QStringLiteral("grateful"), QStringLiteral("Grateful"), QStringLiteral("🙏"),  2, false, QStringLiteral("positive"),  QStringLiteral(":/icons/moods/grateful.svg")},
        {QStringLiteral("excited"),  QStringLiteral("Excited"),  QStringLiteral("🤩"),  2, false, QStringLiteral("positive"),  QStringLiteral(":/icons/moods/excited.svg")},
        {QStringLiteral("neutral"),  QStringLiteral("Neutral"),  QStringLiteral("😐"),  0, false, QStringLiteral("balance"),   QStringLiteral(":/icons/moods/neutral.svg")},
        {QStringLiteral("bored"),    QStringLiteral("Bored"),    QStringLiteral("😑"), -1, false, QStringLiteral("energy"),    QStringLiteral(":/icons/moods/bored.svg")},
        {QStringLiteral("stressed"), QStringLiteral("Stressed"), QStringLiteral("😫"), -2, false, QStringLiteral("grounding"), QStringLiteral(":/icons/moods/stressed.svg")},
        {QStringLiteral("lonely"),   QStringLiteral("Lonely"),   QStringLiteral("🥺"), -2, false, QStringLiteral("comfort"),   QStringLiteral(":/icons/moods/lonely.svg")},
    };
    return defs;
}

inline std::optional<MoodDefinition> findMoodDefinition(const QString& key) {
    for (const auto& d : allMoodDefinitions()) {
        if (d.key == key) {
            return d;
        }
    }
    return std::nullopt;
}

inline qint64 currentUtcMs() {
    return QDateTime::currentMSecsSinceEpoch();
}

inline int currentTzOffsetMinutes() {
    return QDateTime::currentDateTime().offsetFromUtc() / 60;
}

inline QDate utcMsToLocalDate(qint64 utcMs, int tzOffsetMin) {
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(utcMs, QTimeZone::fromSecondsAheadOfUtc(tzOffsetMin * 60));
    return dt.date();
}

inline QDateTime utcMsToLocalDateTime(qint64 utcMs, int tzOffsetMin) {
    return QDateTime::fromMSecsSinceEpoch(utcMs, QTimeZone::fromSecondsAheadOfUtc(tzOffsetMin * 60));
}

struct MoodEntry {
    qint64 id = 0;
    QString moodKey;
    int valence = 0;
    QString reflection;
    QString note;
    qint64 createdAt = 0;
    int tzOffsetMin = 0;

    QDate localDate() const { return utcMsToLocalDate(createdAt, tzOffsetMin); }
    QDateTime localDateTime() const { return utcMsToLocalDateTime(createdAt, tzOffsetMin); }
};

enum class TaskPriority : int {
    Low = 0,
    Medium = 1,
    High = 2
};

struct TaskItem {
    qint64 id = 0;
    QString title;
    QString notes;
    QString dueDate; // 'YYYY-MM-DD' or empty
    int priority = 1; // 0 low, 1 medium, 2 high
    QString tags;     // normalized lowercase comma-separated, e.g. "#work,#wellness"
    bool isCompleted = false;
    int sortOrder = 0;
    qint64 createdAt = 0;
    qint64 updatedAt = 0;
    std::optional<qint64> completedAt;

    QStringList tagList() const {
        if (tags.trimmed().isEmpty()) {
            return {};
        }
        QStringList parts = tags.split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (QString& p : parts) {
            p = p.trimmed().toLower();
        }
        return parts;
    }
};

struct GratitudeEntry {
    qint64 id = 0;
    QString prompt;
    QString response;
    QString reflection;
    int durationSec = 0;
    qint64 createdAt = 0;
    int tzOffsetMin = 0;

    QDate localDate() const { return utcMsToLocalDate(createdAt, tzOffsetMin); }
};

struct FeedbackEntry {
    qint64 id = 0;
    QString type; // General, Bug, Suggestion
    int rating = 5;
    QString message;
    qint64 createdAt = 0;
};

struct CachedContentItem {
    QString identifier;
    QString title;
    QString description;
    QString mediaType; // "movies" or "audio"
    QString category;
    QString mediaUrl;
    std::optional<int> runtimeSec;
    QString licenseUrl;
    bool isFavorite = false;
    qint64 cachedAt = 0;
    std::optional<qint64> expiresAt;
};

struct UnifiedContentItem {
    bool isOnline = true;
    bool isSavedOfflineStub = false;
    QString idOrIdentifier;
    QString title;
    QString summaryOrDescription;
    QString category;
    QString type;      // "Book / Text", "Audio", "Video"
    QString mediaType; // "texts", "audio", "movies"
    QString resourceOrMediaUrl;
    QString licenseUrl;
    int durationOrReadingSec = 0;
    bool isFavorite = false;
};

struct ContentHistoryEntry {
    qint64 id = 0;
    QString source; // "local" or "ia"
    QString contentRef;
    qint64 viewedAt = 0;
};

struct GameStatRecord {
    QString gameId;
    QString variant;
    int highScore = 0;
    std::optional<qint64> bestTimeMs;
    int wins = 0;
    int losses = 0;
    int draws = 0;
    QString progressJson;
    qint64 updatedAt = 0;
};

struct AchievementRecord {
    QString achievementId;
    qint64 unlockedAt = 0;
};

struct AIConversation {
    qint64 id = 0;
    QString title;
    qint64 createdAt = 0;
    qint64 updatedAt = 0;
};

struct AIMessage {
    qint64 id = 0;
    qint64 conversationId = 0;
    QString role; // "user" or "assistant"
    QString content;
    qint64 createdAt = 0;
};

struct DailyValencePoint {
    QDate date;
    double averageValence = 0.0;
    int entryCount = 0;
    bool hasEntries = false;
};

struct VaultUiPrefs {
    QString theme = QStringLiteral("system"); // "light", "dark", "system"
    QString language = QStringLiteral("en");
    int textScale = 100; // 85..150
};

struct KdfParams {
    QString kdf = QStringLiteral("argon2id");
    uint32_t mKib = 131072;
    uint32_t t = 3;
    uint32_t p = 1;
    QByteArray salt; // 16 raw bytes
};

struct VaultMeta {
    int format = 2;
    KdfParams main;
    std::optional<KdfParams> pending;
    VaultUiPrefs ui;
};

} // namespace moodboost

Q_DECLARE_METATYPE(moodboost::MoodEntry)
Q_DECLARE_METATYPE(moodboost::TaskItem)
Q_DECLARE_METATYPE(moodboost::GratitudeEntry)
Q_DECLARE_METATYPE(moodboost::UnifiedContentItem)
Q_DECLARE_METATYPE(moodboost::CachedContentItem)
Q_DECLARE_METATYPE(moodboost::AIConversation)
Q_DECLARE_METATYPE(moodboost::AIMessage)
Q_DECLARE_METATYPE(moodboost::VaultUiPrefs)
