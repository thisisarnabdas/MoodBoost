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
#include <array>

namespace moodboost {

struct TetrisEngine {
    static constexpr int kCols = 10;
    static constexpr int kRows = 20;

    // 0 = empty, 1..7 = I, O, T, S, Z, J, L
    std::array<std::array<int, kCols>, kRows> board{};
    int activeType = 1; // 1..7
    int rotation = 0;   // 0..3
    QPoint pos{3, 0};
    int nextType = 2;
    int score = 0;
    int linesCleared = 0;
    int level = 1;
    bool gameOver = false;

    void reset();
    static std::array<QPoint, 4> shapeBlocks(int type, int rot);
    bool collides(int type, int rot, QPoint testPos) const;

    /// SRS rotation (+1 clockwise, -1 counter-clockwise) with standard wall-kick offset table (§4.7, §7).
    bool tryRotateSRS(int dir);
    bool tryMove(int dx, int dy);
    int lockAndClearLines();
    void hardDrop();
};

class TetrisWidget : public QWidget {
    Q_OBJECT

public:
    explicit TetrisWidget(GameStatsRepository* statsRepo,
                          AchievementRepository* achievementRepo,
                          GameAudio* audio,
                          QWidget* parent = nullptr);

    void applyMoodTuning(const GameMoodTuning& tuning);
    void resetGame();
    void pauseGame();

protected:
    void keyPressEvent(QKeyEvent* event) override;

private slots:
    void onGravityTick();

private:
    void updateGravityInterval();
    void refreshHud();

    GameStatsRepository* m_statsRepo = nullptr;
    AchievementRepository* m_achievementRepo = nullptr;
    GameAudio* m_audio = nullptr;

    QWidget* m_canvas = nullptr;
    QLabel* m_scoreLabel = nullptr;
    QLabel* m_linesLabel = nullptr;
    QLabel* m_highScoreLabel = nullptr;
    QPushButton* m_pauseBtn = nullptr;

    TetrisEngine m_engine;
    QTimer m_timer;
    bool m_paused = true;
    int m_highScore = 0;
    GameMoodTuning m_tuning;

    friend class TetrisCanvas;
};

} // namespace moodboost
