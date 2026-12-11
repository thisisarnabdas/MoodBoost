// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ai/AIService.h"
#include "repositories/AchievementRepository.h"
#include "repositories/MoodRepository.h"
#include "repositories/SettingsRepository.h"
#include "services/AffirmationService.h"
#include "services/ArchiveService.h"
#include "services/StreakService.h"

#include <QButtonGroup>
#include <QFrame>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVector>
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
                        ArchiveService* archiveService,
                        AIService* aiService,
                        QWidget* parent = nullptr);

    void refreshDashboard();
    void clearForLock();

signals:
    void navigateToTasksRequested();
    void navigateToCalmingAudioRequested();
    void navigateToLibraryRequested();
    void navigateToGamesRequested();
    void navigateToBreathingRequested();
    void navigateToSupportRequested();
    void openArchiveItemRequested(const moodboost::CachedContentItem& item);

private slots:
    void onQuickLogSubmitted();
    void onRefreshAffirmation();
    void onDismissSupportBanner();
    void onRefreshMoodSuggestions();
    void onSuggestionItemActivated(QListWidgetItem* listItem);

private:
    void updateSupportBannerVisibility();
    void fetchMoodSuggestionsIfNeeded(const QString& latestMoodKey, bool force);

    MoodRepository* m_moodRepo = nullptr;
    SettingsRepository* m_settingsRepo = nullptr;
    AchievementRepository* m_achievementRepo = nullptr;
    AffirmationService* m_affirmationService = nullptr;
    StreakService* m_streakService = nullptr;
    ArchiveService* m_archiveService = nullptr;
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

    QLabel* m_suggestionsMoodBadge = nullptr;
    QLabel* m_suggestionsStatusLabel = nullptr;
    QPushButton* m_refreshSuggestionsBtn = nullptr;
    QListWidget* m_moodSuggestionsList = nullptr;
    QVector<CachedContentItem> m_suggestedItems;
    QString m_lastSuggestedMood;
    bool m_hasLoadedSuggestions = false;
    bool m_suggestionsInFlight = false;
};

} // namespace moodboost
