// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ai/AIService.h"
#include "repositories/AchievementRepository.h"
#include "repositories/MoodRepository.h"
#include "repositories/SettingsRepository.h"
#include "services/AffirmationService.h"
#include "services/StreakService.h"

#include <QButtonGroup>
#include <QFrame>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QWidget>

namespace moodboost {

class HomeWidget : public QWidget {
    Q_OBJECT

public:
    explicit HomeWidget(MoodRepository* moodRepo,
                        SettingsRepository* settingsRepo,
                        AchievementRepository* achievementRepo,
                        AffirmationService* affirmationService,
                        StreakService* streakService,
                        AIService* aiService,
                        QWidget* parent = nullptr);

    void refreshDashboard();
    void clearForLock();

signals:
    void navigateToTasksRequested();
    void navigateToCalmingAudioRequested();
    void navigateToGamesRequested();
    void navigateToBreathingRequested();
    void navigateToSupportRequested();

private slots:
    void onQuickLogSubmitted();
    void onRefreshAffirmation();
    void onDismissSupportBanner();

private:
    void updateSupportBannerVisibility();

    MoodRepository* m_moodRepo = nullptr;
    SettingsRepository* m_settingsRepo = nullptr;
    AchievementRepository* m_achievementRepo = nullptr;
    AffirmationService* m_affirmationService = nullptr;
    StreakService* m_streakService = nullptr;
    AIService* m_aiService = nullptr;

    QLabel* m_welcomeLabel = nullptr;
    QLabel* m_dateLabel = nullptr;
    QFrame* m_supportBanner = nullptr;

    QLabel* m_affirmationLabel = nullptr;
    QLabel* m_affirmationSourceLabel = nullptr;
    QPushButton* m_refreshAffirmationBtn = nullptr;

    QLabel* m_streakHeadlineLabel = nullptr;
    QLabel* m_streakDetailLabel = nullptr;
    QListWidget* m_recentMilestonesList = nullptr;

    QButtonGroup* m_moodGroup = nullptr;
    QWidget* m_moreMoodsPanel = nullptr;
    QPushButton* m_toggleMoreBtn = nullptr;
    QPlainTextEdit* m_quickNoteEdit = nullptr;
    QPushButton* m_saveQuickMoodBtn = nullptr;
};

} // namespace moodboost
