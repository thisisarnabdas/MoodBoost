// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Types.h"
#include "repositories/AchievementRepository.h"
#include "repositories/MoodRepository.h"

#include <QDate>
#include <QObject>
#include <QVector>

namespace moodboost {

struct StreakMetrics {
    int currentStreak = 0;
    int longestStreak = 0;
    int totalEntries = 0;
    int daysSinceFirstEntry = 0;
    double averageEntriesPerDay = 0.0;
};

class StreakService : public QObject {
    Q_OBJECT

public:
    explicit StreakService(QObject* parent = nullptr);

    /// Pure calculation over mood entries (each carrying UTC `createdAt` + `tzOffsetMin`) relative to `todayLocalDate` (§4.4, §7).
    /// Current streak counts consecutive local dates ending today OR yesterday (today without entry doesn't break streak).
    static StreakMetrics calculateMetrics(const QVector<MoodEntry>& entries, const QDate& todayLocalDate = QDate::currentDate());

    /// Computes metrics from `moodRepo` and unlocks any newly reached streak milestones (3, 7, 14, 30, 60, 100, 365 days).
    StreakMetrics evaluateAndAwardMilestones(const MoodRepository& moodRepo,
                                             AchievementRepository& achievementRepo,
                                             const QDate& todayLocalDate = QDate::currentDate());

    static const QVector<int>& milestoneDays();
};

} // namespace moodboost
