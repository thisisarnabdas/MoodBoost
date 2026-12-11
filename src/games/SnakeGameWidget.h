// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "games/GameAudio.h"
#include "repositories/AchievementRepository.h"
#include "repositories/GameStatsRepository.h"

#include <QLabel>
#include <QPoint>
#include <QPushButton>
#include <QTimer>
#include <QWidget>
#include <deque>

namespace moodboost {

class SnakeBoardCanvas;

class SnakeGameWidget : public QWidget {
    Q_OBJECT

public:
    explicit SnakeGameWidget(GameStatsRepository* statsRepo,
                             AchievementRepository* achievementRepo,
                             GameAudio* audio,
                             QWidget* parent = nullptr);

    void applyMoodTuning(const GameMoodTuning& tuning);
    void resetGame();
    void pauseGame();

protected:
    void keyPressEvent(QKeyEvent* event) override;

private slots:
    void onTick();

private:
    void spawnFood();
    void updateInterval();

    static constexpr int kCols = 20;
    static constexpr int kRows = 20;

    GameStatsRepository* m_statsRepo = nullptr;
    AchievementRepository* m_achievementRepo = nullptr;
    GameAudio* m_audio = nullptr;

    SnakeBoardCanvas* m_canvas = nullptr;
    QLabel* m_scoreLabel = nullptr;
    QLabel* m_highScoreLabel = nullptr;
    QPushButton* m_pauseBtn = nullptr;

    QTimer m_timer;
    std::deque<QPoint> m_snake;
    QPoint m_dir{1, 0};
    QPoint m_nextDir{1, 0};
    QPoint m_food{10, 10};
    int m_score = 0;
    int m_highScore = 0;
    bool m_paused = true;
    bool m_gameOver = false;
    GameMoodTuning m_tuning;

    friend class SnakeBoardCanvas;
};

} // namespace moodboost
