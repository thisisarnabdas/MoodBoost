// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ai/AIService.h"
#include "games/GameAudio.h"
#include "repositories/AchievementRepository.h"
#include "repositories/GameStatsRepository.h"
#include "repositories/GratitudeRepository.h"
#include "repositories/MoodRepository.h"
#include "repositories/SettingsRepository.h"

#include <QListWidget>
#include <QStackedWidget>
#include <QTabWidget>
#include <QWidget>

namespace moodboost {

class SnakeGameWidget;
class TicTacToeWidget;
class MemoryMatchWidget;
class Game2048Widget;
class MinesweeperWidget;
class TetrisWidget;
class GratitudeJournalWidget;
class BreathingExerciseWidget;

class GamesWidget : public QWidget {
    Q_OBJECT

public:
    explicit GamesWidget(MoodRepository* moodRepo,
                         GratitudeRepository* gratitudeRepo,
                         GameStatsRepository* statsRepo,
                         AchievementRepository* achievementRepo,
                         SettingsRepository* settingsRepo,
                         AIService* aiService,
                         QWidget* parent = nullptr);

    void refreshState();
    void openBreathingTool();
    void openGratitudeTool();
    void clearForLock();

signals:
    void supportResourcesRequested();

private:
    void openToolByIndex(int stackIndex);
    void rebuildRecommendedTab();
    void rebuildAchievementsTab();

    MoodRepository* m_moodRepo = nullptr;
    GratitudeRepository* m_gratitudeRepo = nullptr;
    GameStatsRepository* m_statsRepo = nullptr;
    AchievementRepository* m_achievementRepo = nullptr;
    SettingsRepository* m_settingsRepo = nullptr;

    GameAudio* m_audio = nullptr;
    QTabWidget* m_tabs = nullptr;
    QWidget* m_recommendedContainer = nullptr;
    QListWidget* m_achievementsList = nullptr;
    QStackedWidget* m_toolStack = nullptr;

    SnakeGameWidget* m_snake = nullptr;
    TicTacToeWidget* m_ticTacToe = nullptr;
    MemoryMatchWidget* m_memory = nullptr;
    Game2048Widget* m_game2048 = nullptr;
    MinesweeperWidget* m_minesweeper = nullptr;
    TetrisWidget* m_tetris = nullptr;
    GratitudeJournalWidget* m_gratitude = nullptr;
    BreathingExerciseWidget* m_breathing = nullptr;
};

} // namespace moodboost
