// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/StreakService.h"

#include <QSet>
#include <algorithm>

namespace moodboost {

StreakService::StreakService(QObject* parent)
    : QObject(parent) {
}

const QVector<int>& StreakService::milestoneDays() {
    static const QVector<int> days = {3, 7, 14, 30, 60, 100, 365};
    return days;
}

StreakMetrics StreakService::calculateMetrics(const QVector<MoodEntry>& entries, const QDate& todayLocalDate) {
    StreakMetrics metrics;
    metrics.totalEntries = static_cast<int>(entries.size());
    if (entries.isEmpty()) {
        return metrics;
    }

    QSet<QDate> uniqueDatesSet;
    for (const MoodEntry& entry : entries) {
        const QDate d = entry.localDate();
        if (d.isValid()) {
            uniqueDatesSet.insert(d);
        }
    }

    if (uniqueDatesSet.isEmpty()) {
        return metrics;
    }

    QVector<QDate> sortedDates(uniqueDatesSet.cbegin(), uniqueDatesSet.cend());
    std::sort(sortedDates.begin(), sortedDates.end());

    const QDate firstDate = sortedDates.first();
    metrics.daysSinceFirstEntry = qMax(1, static_cast<int>(firstDate.daysTo(todayLocalDate)) + 1);
    metrics.averageEntriesPerDay =
        static_cast<double>(metrics.totalEntries) / static_cast<double>(metrics.daysSinceFirstEntry);

    int longest = 1;
    int run = 1;
    for (int i = 1; i < sortedDates.size(); ++i) {
        if (sortedDates[i - 1].daysTo(sortedDates[i]) == 1) {
            ++run;
            if (run > longest) {
                longest = run;
            }
        } else {
            run = 1;
        }
    }
    metrics.longestStreak = longest;

    QDate cursor;
    if (uniqueDatesSet.contains(todayLocalDate)) {
        cursor = todayLocalDate;
    } else if (uniqueDatesSet.contains(todayLocalDate.addDays(-1))) {
        cursor = todayLocalDate.addDays(-1);
    }

    int current = 0;
    while (cursor.isValid() && uniqueDatesSet.contains(cursor)) {
        ++current;
        cursor = cursor.addDays(-1);
    }
    metrics.currentStreak = current;

    return metrics;
}

StreakMetrics StreakService::evaluateAndAwardMilestones(const MoodRepository& moodRepo,
                                                          AchievementRepository& achievementRepo,
                                                          const QDate& todayLocalDate) {
    const QVector<MoodEntry> entries = moodRepo.fetchAll();
    const StreakMetrics metrics = calculateMetrics(entries, todayLocalDate);

    for (const int milestone : milestoneDays()) {
        if (metrics.longestStreak >= milestone || metrics.currentStreak >= milestone) {
            achievementRepo.unlock(QStringLiteral("streak_%1").arg(milestone));
        }
    }

    return metrics;
}

} // namespace moodboost
