// SPDX-License-Identifier: GPL-3.0-or-later
#include "repositories/AchievementRepository.h"

#include <cstdint>

namespace moodboost {

AchievementRepository::AchievementRepository(Database& db, QObject* parent)
    : QObject(parent)
    , m_db(db) {}

const QVector<AchievementDefinition>& AchievementRepository::allDefinitions() {
    static const QVector<AchievementDefinition> defs = {
        {QStringLiteral("streak_3"), QStringLiteral("3-Day Spark"), QStringLiteral("Log your mood for 3 consecutive days."), QStringLiteral("🔥")},
        {QStringLiteral("streak_7"), QStringLiteral("Week of Reflection"), QStringLiteral("Log your mood for 7 consecutive days."), QStringLiteral("🌟")},
        {QStringLiteral("streak_14"), QStringLiteral("Two-Week Habit"), QStringLiteral("Log your mood for 14 consecutive days."), QStringLiteral("💪")},
        {QStringLiteral("streak_30"), QStringLiteral("30-Day Dedication"), QStringLiteral("Log your mood for 30 consecutive days."), QStringLiteral("🏆")},
        {QStringLiteral("streak_60"), QStringLiteral("60-Day Steadfast"), QStringLiteral("Log your mood for 60 consecutive days."), QStringLiteral("💎")},
        {QStringLiteral("streak_100"), QStringLiteral("Century Club"), QStringLiteral("Log your mood for 100 consecutive days."), QStringLiteral("👑")},
        {QStringLiteral("streak_365"), QStringLiteral("Full Year of Mindfulness"), QStringLiteral("Log your mood for 365 consecutive days."), QStringLiteral("🌈")},
        {QStringLiteral("snake_100"), QStringLiteral("Snake Charmer"), QStringLiteral("Score 100 or more points in Snake."), QStringLiteral("🐍")},
        {QStringLiteral("snake_500"), QStringLiteral("Serpent Master"), QStringLiteral("Score 500 or more points in Snake."), QStringLiteral("🐉")},
        {QStringLiteral("ttt_hard_win"), QStringLiteral("Grand Tactician"), QStringLiteral("Win a game of Tic-Tac-Toe on Hard difficulty."), QStringLiteral("⭕")},
        {QStringLiteral("memory_fast"), QStringLiteral("Sharp Mind"), QStringLiteral("Complete Memory Match in record time."), QStringLiteral("🧠")},
        {QStringLiteral("2048_512"), QStringLiteral("Rising Powers"), QStringLiteral("Reach the 512 tile in 2048."), QStringLiteral("🔢")},
        {QStringLiteral("2048_2048"), QStringLiteral("2048 Champion"), QStringLiteral("Reach the 2048 tile in 2048."), QStringLiteral("🎯")},
        {QStringLiteral("minesweeper_win"), QStringLiteral("Mine Clearer"), QStringLiteral("Clear a Minesweeper board."), QStringLiteral("🚩")},
        {QStringLiteral("tetris_1000"), QStringLiteral("Block Architect"), QStringLiteral("Score 1,000 or more points in Tetris."), QStringLiteral("🧱")},
    };
    return defs;
}

AchievementDefinition AchievementRepository::definitionFor(const QString& id) {
    for (const auto& def : allDefinitions()) {
        if (def.id == id) {
            return def;
        }
    }
    return AchievementDefinition{id, id, QString(), QStringLiteral("🏅")};
}

bool AchievementRepository::unlock(const QString& achievementId, qint64 unlockedAtMs) {
    if (!m_db.isOpen() || achievementId.isEmpty()) {
        return false;
    }

    SQLite::Statement q(
        m_db.handle(),
        "INSERT OR IGNORE INTO achievements (achievement_id, unlocked_at) VALUES (?, ?)");
    q.bind(1, achievementId.toStdString());
    q.bind(2, static_cast<int64_t>(unlockedAtMs));

    if (q.exec() > 0) {
        emit achievementUnlocked(achievementId);
        return true;
    }
    return false;
}

bool AchievementRepository::isUnlocked(const QString& achievementId) const {
    if (!m_db.isOpen() || achievementId.isEmpty()) {
        return false;
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT 1 FROM achievements WHERE achievement_id = ? LIMIT 1");
    q.bind(1, achievementId.toStdString());
    return q.executeStep();
}

QVector<AchievementRecord> AchievementRepository::fetchUnlockedDesc() const {
    if (!m_db.isOpen()) {
        return {};
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT achievement_id, unlocked_at FROM achievements ORDER BY unlocked_at DESC, achievement_id ASC");

    QVector<AchievementRecord> result;
    while (q.executeStep()) {
        AchievementRecord rec;
        rec.achievementId = QString::fromStdString(q.getColumn(0).getString());
        rec.unlockedAt = q.getColumn(1).getInt64();
        result.append(rec);
    }
    return result;
}

} // namespace moodboost
