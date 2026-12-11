// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "games/GameAudio.h"
#include "repositories/AchievementRepository.h"
#include "repositories/GameStatsRepository.h"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QWidget>
#include <array>

namespace moodboost {

class TicTacToeWidget : public QWidget {
    Q_OBJECT

public:
    enum class Difficulty {
        Easy,   // 100% random
        Medium, // 60% best move / 40% random
        Hard    // 100% optimal minimax (§4.7)
    };

    explicit TicTacToeWidget(GameStatsRepository* statsRepo,
                             AchievementRepository* achievementRepo,
                             GameAudio* audio,
                             QWidget* parent = nullptr);

    /// Board values: 0 = empty, 1 = human ('X'), 2 = AI ('O').
    /// Returns 1 if X won, 2 if O won, 3 if draw, 0 if ongoing.
    static int evaluateBoardStatus(const std::array<int, 9>& board);

    /// Optimal minimax move for `aiPlayer` (default 2 = 'O'). Exposed static for Qt Test verification (§7).
    static int computeBestMoveMinimax(const std::array<int, 9>& board, int aiPlayer = 2);

    void resetBoard();

private:
    void onCellClicked(int idx);
    void makeComputerMove();
    void updateStatsHeader();

    GameStatsRepository* m_statsRepo = nullptr;
    AchievementRepository* m_achievementRepo = nullptr;
    GameAudio* m_audio = nullptr;

    std::array<int, 9> m_board{};
    std::array<QPushButton*, 9> m_buttons{};
    QComboBox* m_diffCombo = nullptr;
    QLabel* m_statusLabel = nullptr;
    QLabel* m_statsLabel = nullptr;
    bool m_finished = false;
};

} // namespace moodboost
