// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "charts/MoodPieChartWidget.h"
#include "charts/MoodTrendChartWidget.h"
#include "models/MoodListModel.h"
#include "repositories/AchievementRepository.h"
#include "repositories/MoodRepository.h"
#include "services/StreakService.h"

#include <QLabel>
#include <QListView>
#include <QWidget>

namespace moodboost {

class AnalyticsWidget : public QWidget {
    Q_OBJECT

public:
    explicit AnalyticsWidget(MoodRepository* moodRepo,
                             AchievementRepository* achievementRepo,
                             StreakService* streakService,
                             QWidget* parent = nullptr);

    void refreshAnalytics();
    void clearForLock();

private:
    MoodRepository* m_moodRepo = nullptr;
    AchievementRepository* m_achievementRepo = nullptr;
    StreakService* m_streakService = nullptr;

    QLabel* m_currentStreakLbl = nullptr;
    QLabel* m_longestStreakLbl = nullptr;
    QLabel* m_totalEntriesLbl = nullptr;
    QLabel* m_daysSinceFirstLbl = nullptr;
    QLabel* m_avgPerDayLbl = nullptr;

    MoodPieChartWidget* m_pieChart = nullptr;
    MoodTrendChartWidget* m_trendChart = nullptr;
    MoodListModel* m_recentModel = nullptr;
    QListView* m_recentList = nullptr;
};

} // namespace moodboost
