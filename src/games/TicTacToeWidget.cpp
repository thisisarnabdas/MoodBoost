// SPDX-License-Identifier: GPL-3.0-or-later
#include "games/TicTacToeWidget.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QRandomGenerator>
#include <QVBoxLayout>
#include <QVector>
#include <algorithm>

namespace moodboost {

namespace {

int minimaxScore(std::array<int, 9>& board,
                 int depth,
                 bool isMaximizing,
                 int aiPlayer,
                 int humanPlayer,
                 int alpha,
                 int beta) {
    const int status = TicTacToeWidget::evaluateBoardStatus(board);
    if (status == aiPlayer) {
        return 10 - depth;
    }
    if (status == humanPlayer) {
        return depth - 10;
    }
    if (status == 3) {
        return 0;
    }

    if (isMaximizing) {
        int best = -1000;
        for (int i = 0; i < 9; ++i) {
            if (board[i] != 0) {
                continue;
            }
            board[i] = aiPlayer;
            const int score = minimaxScore(board, depth + 1, false, aiPlayer, humanPlayer, alpha, beta);
            board[i] = 0;
            best = std::max(best, score);
            alpha = std::max(alpha, best);
            if (beta <= alpha) {
                break;
            }
        }
        return best;
    }

    int best = 1000;
    for (int i = 0; i < 9; ++i) {
        if (board[i] != 0) {
            continue;
        }
        board[i] = humanPlayer;
        const int score = minimaxScore(board, depth + 1, true, aiPlayer, humanPlayer, alpha, beta);
        board[i] = 0;
        best = std::min(best, score);
        beta = std::min(beta, best);
        if (beta <= alpha) {
            break;
        }
    }
    return best;
}

QString difficultyVariantKey(TicTacToeWidget::Difficulty diff) {
    switch (diff) {
    case TicTacToeWidget::Difficulty::Easy:
        return QStringLiteral("easy");
    case TicTacToeWidget::Difficulty::Medium:
        return QStringLiteral("medium");
    case TicTacToeWidget::Difficulty::Hard:
        return QStringLiteral("hard");
    }
    return QStringLiteral("medium");
}

} // namespace

TicTacToeWidget::TicTacToeWidget(GameStatsRepository* statsRepo,
                                 AchievementRepository* achievementRepo,
                                 GameAudio* audio,
                                 QWidget* parent)
    : QWidget(parent)
    , m_statsRepo(statsRepo)
    , m_achievementRepo(achievementRepo)
    , m_audio(audio) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    auto* topBar = new QHBoxLayout();
    auto* diffLabel = new QLabel(tr("Difficulty:"), this);
    m_diffCombo = new QComboBox(this);
    m_diffCombo->addItem(tr("Easy"), static_cast<int>(Difficulty::Easy));
    m_diffCombo->addItem(tr("Medium"), static_cast<int>(Difficulty::Medium));
    m_diffCombo->addItem(tr("Hard"), static_cast<int>(Difficulty::Hard));
    m_diffCombo->setCurrentIndex(1);

    auto* newGameBtn = new QPushButton(tr("New Game"), this);
    newGameBtn->setProperty("primary", true);

    topBar->addWidget(diffLabel);
    topBar->addWidget(m_diffCombo);
    topBar->addStretch();
    topBar->addWidget(newGameBtn);
    root->addLayout(topBar);

    m_statsLabel = new QLabel(this);
    m_statusLabel = new QLabel(tr("Your turn (X)"), this);
    QFont statusFont = m_statusLabel->font();
    statusFont.setBold(true);
    statusFont.setPointSize(statusFont.pointSize() + 1);
    m_statusLabel->setFont(statusFont);
    m_statusLabel->setAlignment(Qt::AlignCenter);

    root->addWidget(m_statsLabel);
    root->addWidget(m_statusLabel);

    auto* gridWrapper = new QHBoxLayout();
    gridWrapper->addStretch();

    auto* grid = new QGridLayout();
    grid->setSpacing(8);
    for (int i = 0; i < 9; ++i) {
        auto* btn = new QPushButton(this);
        btn->setFixedSize(96, 96);
        QFont bf = btn->font();
        bf.setPointSize(24);
        bf.setBold(true);
        btn->setFont(bf);
        m_buttons[i] = btn;
        grid->addWidget(btn, i / 3, i % 3);
        connect(btn, &QPushButton::clicked, this, [this, i]() { onCellClicked(i); });
    }
    gridWrapper->addLayout(grid);
    gridWrapper->addStretch();
    root->addLayout(gridWrapper, 1);

    connect(m_diffCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        resetBoard();
    });
    connect(newGameBtn, &QPushButton::clicked, this, [this]() {
        if (m_audio) {
            m_audio->play(QStringLiteral("click"));
        }
        resetBoard();
    });

    resetBoard();
}

int TicTacToeWidget::evaluateBoardStatus(const std::array<int, 9>& board) {
    static constexpr int kLines[8][3] = {
        {0, 1, 2}, {3, 4, 5}, {6, 7, 8},
        {0, 3, 6}, {1, 4, 7}, {2, 5, 8},
        {0, 4, 8}, {2, 4, 6}
    };

    for (const auto& line : kLines) {
        const int a = board[line[0]];
        if (a != 0 && a == board[line[1]] && a == board[line[2]]) {
            return a;
        }
    }

    for (int cell : board) {
        if (cell == 0) {
            return 0;
        }
    }
    return 3;
}

int TicTacToeWidget::computeBestMoveMinimax(const std::array<int, 9>& board, int aiPlayer) {
    if (evaluateBoardStatus(board) != 0) {
        return -1;
    }

    const int humanPlayer = (aiPlayer == 1) ? 2 : 1;
    std::array<int, 9> scratch = board;
    int bestMove = -1;
    int bestScore = -1000;

    for (int i = 0; i < 9; ++i) {
        if (scratch[i] != 0) {
            continue;
        }
        scratch[i] = aiPlayer;
        const int score = minimaxScore(scratch, 0, false, aiPlayer, humanPlayer, -1000, 1000);
        scratch[i] = 0;
        if (score > bestScore) {
            bestScore = score;
            bestMove = i;
        }
    }
    return bestMove;
}

void TicTacToeWidget::resetBoard() {
    m_board.fill(0);
    m_finished = false;
    for (int i = 0; i < 9; ++i) {
        m_buttons[i]->setText(QString());
        m_buttons[i]->setEnabled(true);
    }
    m_statusLabel->setText(tr("Your turn (X)"));
    updateStatsHeader();
}

void TicTacToeWidget::onCellClicked(int idx) {
    if (m_finished || idx < 0 || idx >= 9 || m_board[idx] != 0) {
        return;
    }

    m_board[idx] = 1;
    m_buttons[idx]->setText(QStringLiteral("X"));
    m_buttons[idx]->setEnabled(false);
    if (m_audio) {
        m_audio->play(QStringLiteral("click"));
    }

    const int status = evaluateBoardStatus(m_board);
    if (status != 0) {
        m_finished = true;
        const auto diff = static_cast<Difficulty>(m_diffCombo->currentData().toInt());
        const QString variant = difficultyVariantKey(diff);

        if (status == 1) {
            m_statusLabel->setText(tr("You win! 🎉"));
            if (m_audio) {
                m_audio->play(QStringLiteral("win"));
            }
            if (m_statsRepo) {
                m_statsRepo->recordMatchOutcome(QStringLiteral("tictactoe"), 1, variant);
            }
            if (diff == Difficulty::Hard && m_achievementRepo) {
                m_achievementRepo->unlock(QStringLiteral("ttt_hard_win"));
            }
        } else {
            m_statusLabel->setText(tr("It's a draw!"));
            if (m_audio) {
                m_audio->play(QStringLiteral("clear"));
            }
            if (m_statsRepo) {
                m_statsRepo->recordMatchOutcome(QStringLiteral("tictactoe"), 0, variant);
            }
        }
        updateStatsHeader();
        return;
    }

    makeComputerMove();
}

void TicTacToeWidget::makeComputerMove() {
    QVector<int> emptyCells;
    for (int i = 0; i < 9; ++i) {
        if (m_board[i] == 0) {
            emptyCells.push_back(i);
        }
    }
    if (emptyCells.isEmpty()) {
        return;
    }

    const auto diff = static_cast<Difficulty>(m_diffCombo->currentData().toInt());
    int chosen = -1;

    if (diff == Difficulty::Easy) {
        chosen = emptyCells.at(QRandomGenerator::global()->bounded(emptyCells.size()));
    } else if (diff == Difficulty::Medium) {
        if (QRandomGenerator::global()->bounded(100) < 60) {
            chosen = computeBestMoveMinimax(m_board, 2);
        } else {
            chosen = emptyCells.at(QRandomGenerator::global()->bounded(emptyCells.size()));
        }
    } else {
        chosen = computeBestMoveMinimax(m_board, 2);
    }

    if (chosen < 0 || chosen >= 9 || m_board[chosen] != 0) {
        chosen = emptyCells.first();
    }

    m_board[chosen] = 2;
    m_buttons[chosen]->setText(QStringLiteral("O"));
    m_buttons[chosen]->setEnabled(false);

    const int status = evaluateBoardStatus(m_board);
    if (status != 0) {
        m_finished = true;
        const QString variant = difficultyVariantKey(diff);
        if (status == 2) {
            m_statusLabel->setText(tr("Computer wins!"));
            if (m_audio) {
                m_audio->play(QStringLiteral("gameover"));
            }
            if (m_statsRepo) {
                m_statsRepo->recordMatchOutcome(QStringLiteral("tictactoe"), -1, variant);
            }
        } else {
            m_statusLabel->setText(tr("It's a draw!"));
            if (m_audio) {
                m_audio->play(QStringLiteral("clear"));
            }
            if (m_statsRepo) {
                m_statsRepo->recordMatchOutcome(QStringLiteral("tictactoe"), 0, variant);
            }
        }
        updateStatsHeader();
    } else {
        m_statusLabel->setText(tr("Your turn (X)"));
    }
}

void TicTacToeWidget::updateStatsHeader() {
    if (!m_statsRepo) {
        m_statsLabel->setText(QString());
        return;
    }
    const auto diff = static_cast<Difficulty>(m_diffCombo->currentData().toInt());
    const GameStatRecord rec = m_statsRepo->getOrDefault(QStringLiteral("tictactoe"), difficultyVariantKey(diff));
    m_statsLabel->setText(tr("Record (%1): %2 W  ·  %3 D  ·  %4 L")
                              .arg(m_diffCombo->currentText())
                              .arg(rec.wins)
                              .arg(rec.draws)
                              .arg(rec.losses));
}

} // namespace moodboost
