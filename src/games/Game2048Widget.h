// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "games/GameAudio.h"
#include "repositories/AchievementRepository.h"
#include "repositories/GameStatsRepository.h"

#include <QLabel>
#include <QPushButton>
#include <QWidget>
#include <array>

namespace moodboost {

struct Board2048 {
    enum class Direction { Left, Right, Up, Down };

    std::array<std::array<int, 4>, 4> grid{};
    int score = 0;

    /// Slides and merges one row of 4 tiles to the left; adds merged values to `scoreOut`.
    /// Returns true if any tile moved or merged. Exposed for unit tests (§7).
    static bool slideAndMergeRowLeft(std::array<int, 4>& row, int& scoreDeltaOut);

    bool move(Direction dir);
    bool canMove() const;
    int maxTile() const;
};

class Game2048Widget : public QWidget {
    Q_OBJECT

public:
    explicit Game2048Widget(GameStatsRepository* statsRepo,
                            AchievementRepository* achievementRepo,
                            GameAudio* audio,
                            QWidget* parent = nullptr);

    void applyMoodTuning(const GameMoodTuning& tuning);
    void resetGame();
    void undoMove();

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    void spawnRandomTile();
    void performMove(Board2048::Direction dir);
    void refreshLabels();

    GameStatsRepository* m_statsRepo = nullptr;
    AchievementRepository* m_achievementRepo = nullptr;
    GameAudio* m_audio = nullptr;

    QWidget* m_boardCanvas = nullptr;
    QLabel* m_scoreLabel = nullptr;
    QLabel* m_bestLabel = nullptr;
    QPushButton* m_undoBtn = nullptr;

    Board2048 m_board;
    Board2048 m_prevBoard;
    bool m_hasUndo = false;
    int m_highScore = 0;
    GameMoodTuning m_tuning;

    friend class Board2048Canvas;
};

} // namespace moodboost
