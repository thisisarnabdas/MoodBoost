// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "games/GameAudio.h"
#include "repositories/AchievementRepository.h"
#include "repositories/GameStatsRepository.h"

#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QTimer>
#include <QVector>
#include <QWidget>

namespace moodboost {

struct MinesweeperBoard {
    struct Cell {
        bool hasMine = false;
        bool revealed = false;
        bool flagged = false;
        int adjacentMines = 0;
    };

    int cols = 9;
    int rows = 9;
    int totalMines = 10;
    bool minesPlaced = false;
    bool exploded = false;
    bool won = false;
    QVector<Cell> cells;

    void reset(int c, int r, int mines);
    int idx(int x, int y) const noexcept { return y * cols + x; }
    bool inBounds(int x, int y) const noexcept { return x >= 0 && x < cols && y >= 0 && y < rows; }

    /// Places mines guaranteeing `(safeX, safeY)` and its immediate 3x3 neighborhood (when board permits) are mine-free (§4.7).
    void placeMinesSafeFirstClick(int safeX, int safeY);
    void recomputeAdjacency();

    /// Iterative queue-based flood fill reveal (§4.7, §7 — never recursive!).
    /// Returns number of newly revealed cells, or -1 if `(x, y)` hit a mine.
    int revealIterative(int x, int y);

    void toggleFlag(int x, int y);
    int flaggedCount() const;
    bool checkWinCondition();
};

class MinesweeperWidget : public QWidget {
    Q_OBJECT

public:
    explicit MinesweeperWidget(GameStatsRepository* statsRepo,
                               AchievementRepository* achievementRepo,
                               GameAudio* audio,
                               QWidget* parent = nullptr);

    void applyMoodTuning(const GameMoodTuning& tuning);
    void resetGame();

private:
    QString currentVariantKey() const;
    void onLeftClickCell(int x, int y);
    void onRightClickCell(int x, int y);
    void updateHud();

    GameStatsRepository* m_statsRepo = nullptr;
    AchievementRepository* m_achievementRepo = nullptr;
    GameAudio* m_audio = nullptr;

    QComboBox* m_sizeCombo = nullptr;
    QLabel* m_mineCounterLabel = nullptr;
    QLabel* m_timerLabel = nullptr;
    QLabel* m_bestLabel = nullptr;
    QWidget* m_canvas = nullptr;

    MinesweeperBoard m_board;
    QElapsedTimer m_elapsed;
    QTimer m_uiTimer;
    bool m_timerRunning = false;
    GameMoodTuning m_tuning;

    friend class MinesweeperCanvas;
};

} // namespace moodboost
