// SPDX-License-Identifier: GPL-3.0-or-later
#include "games/Game2048Widget.h"

#include <QColor>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QRandomGenerator>
#include <QVBoxLayout>
#include <QVector>
#include <algorithm>

namespace moodboost {

namespace {

QColor tileBackground(int value, bool calm) {
    if (calm) {
        switch (value) {
        case 0:    return QColor(QStringLiteral("#E2E8F0"));
        case 2:    return QColor(QStringLiteral("#F0FDFA"));
        case 4:    return QColor(QStringLiteral("#CCFBF1"));
        case 8:    return QColor(QStringLiteral("#99F6E4"));
        case 16:   return QColor(QStringLiteral("#5EEAD4"));
        case 32:   return QColor(QStringLiteral("#2DD4BF"));
        case 64:   return QColor(QStringLiteral("#14B8A6"));
        case 128:  return QColor(QStringLiteral("#38BDF8"));
        case 256:  return QColor(QStringLiteral("#0EA5E9"));
        case 512:  return QColor(QStringLiteral("#818CF8"));
        case 1024: return QColor(QStringLiteral("#6366F1"));
        default:   return QColor(QStringLiteral("#0D9488"));
        }
    }
    switch (value) {
    case 0:    return QColor(QStringLiteral("#CBD5E1"));
    case 2:    return QColor(QStringLiteral("#F8FAFC"));
    case 4:    return QColor(QStringLiteral("#FEF3C7"));
    case 8:    return QColor(QStringLiteral("#FDBA74"));
    case 16:   return QColor(QStringLiteral("#FB923C"));
    case 32:   return QColor(QStringLiteral("#F87171"));
    case 64:   return QColor(QStringLiteral("#EF4444"));
    case 128:  return QColor(QStringLiteral("#FDE047"));
    case 256:  return QColor(QStringLiteral("#FACC15"));
    case 512:  return QColor(QStringLiteral("#EAB308"));
    case 1024: return QColor(QStringLiteral("#38BDF8"));
    default:   return QColor(QStringLiteral("#0D9488"));
    }
}

QColor tileForeground(int value) {
    return (value <= 4) ? QColor(QStringLiteral("#0F172A")) : QColor(QStringLiteral("#FFFFFF"));
}

} // namespace

bool Board2048::slideAndMergeRowLeft(std::array<int, 4>& row, int& scoreDeltaOut) {
    scoreDeltaOut = 0;

    std::array<int, 4> compacted{};
    int writeIdx = 0;
    for (int v : row) {
        if (v != 0) {
            compacted[writeIdx++] = v;
        }
    }

    std::array<int, 4> result{};
    int outIdx = 0;
    for (int i = 0; i < 4; ++i) {
        if (compacted[i] == 0) {
            break;
        }
        if (i + 1 < 4 && compacted[i] == compacted[i + 1]) {
            const int merged = compacted[i] * 2;
            result[outIdx++] = merged;
            scoreDeltaOut += merged;
            ++i; // Each merged tile merges at most once per move.
        } else {
            result[outIdx++] = compacted[i];
        }
    }

    const bool changed = (result != row);
    row = result;
    return changed;
}

bool Board2048::move(Direction dir) {
    bool moved = false;

    if (dir == Direction::Left || dir == Direction::Right) {
        for (int r = 0; r < 4; ++r) {
            std::array<int, 4> row = grid[r];
            if (dir == Direction::Right) {
                std::reverse(row.begin(), row.end());
            }
            int delta = 0;
            if (slideAndMergeRowLeft(row, delta)) {
                moved = true;
            }
            score += delta;
            if (dir == Direction::Right) {
                std::reverse(row.begin(), row.end());
            }
            grid[r] = row;
        }
    } else {
        for (int c = 0; c < 4; ++c) {
            std::array<int, 4> col{grid[0][c], grid[1][c], grid[2][c], grid[3][c]};
            if (dir == Direction::Down) {
                std::reverse(col.begin(), col.end());
            }
            int delta = 0;
            if (slideAndMergeRowLeft(col, delta)) {
                moved = true;
            }
            score += delta;
            if (dir == Direction::Down) {
                std::reverse(col.begin(), col.end());
            }
            for (int r = 0; r < 4; ++r) {
                grid[r][c] = col[r];
            }
        }
    }

    return moved;
}

bool Board2048::canMove() const {
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (grid[r][c] == 0) {
                return true;
            }
            if (c + 1 < 4 && grid[r][c] == grid[r][c + 1]) {
                return true;
            }
            if (r + 1 < 4 && grid[r][c] == grid[r + 1][c]) {
                return true;
            }
        }
    }
    return false;
}

int Board2048::maxTile() const {
    int best = 0;
    for (const auto& row : grid) {
        for (int v : row) {
            best = std::max(best, v);
        }
    }
    return best;
}

class Board2048Canvas : public QWidget {
public:
    explicit Board2048Canvas(Game2048Widget* owner, QWidget* parent = nullptr)
        : QWidget(parent)
        , m_owner(owner) {
        setMinimumSize(340, 340);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    QSize sizeHint() const override { return QSize(420, 420); }

protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (m_owner) {
            m_owner->setFocus();
        }
        QWidget::mousePressEvent(event);
    }

    void paintEvent(QPaintEvent* /*event*/) override {
        if (!m_owner) {
            return;
        }
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const int side = std::min(width(), height()) - 12;
        const int ox = (width() - side) / 2;
        const int oy = (height() - side) / 2;
        const int gap = std::max(6, side / 36);
        const int tileSize = std::max(16, (side - gap * 5) / 4);
        const int actualSide = tileSize * 4 + gap * 5;
        const int bx = ox + (side - actualSide) / 2;
        const int by = oy + (side - actualSide) / 2;

        const bool calm = m_owner->m_tuning.calmPalette;
        const QColor boardBg = calm ? QColor(QStringLiteral("#94A3B8")) : QColor(QStringLiteral("#64748B"));

        p.setPen(Qt::NoPen);
        p.setBrush(boardBg);
        p.drawRoundedRect(bx, by, actualSide, actualSide, 12, 12);

        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) {
                const int val = m_owner->m_board.grid[r][c];
                const int tx = bx + gap + c * (tileSize + gap);
                const int ty = by + gap + r * (tileSize + gap);
                const QRect rect(tx, ty, tileSize, tileSize);

                p.setBrush(tileBackground(val, calm));
                p.drawRoundedRect(rect, 8, 8);

                if (val > 0) {
                    p.setPen(tileForeground(val));
                    QFont f = p.font();
                    f.setBold(true);
                    if (val < 100) {
                        f.setPixelSize(std::max(14, tileSize / 2));
                    } else if (val < 1000) {
                        f.setPixelSize(std::max(12, static_cast<int>(tileSize * 0.40)));
                    } else {
                        f.setPixelSize(std::max(11, static_cast<int>(tileSize * 0.32)));
                    }
                    p.setFont(f);
                    p.drawText(rect, Qt::AlignCenter, QString::number(val));
                    p.setPen(Qt::NoPen);
                }
            }
        }

        if (!m_owner->m_board.canMove()) {
            p.setBrush(QColor(15, 23, 42, 150));
            p.drawRoundedRect(bx, by, actualSide, actualSide, 12, 12);
            p.setPen(Qt::white);
            QFont f = p.font();
            f.setBold(true);
            f.setPixelSize(22);
            p.setFont(f);
            p.drawText(QRect(bx, by, actualSide, actualSide),
                       Qt::AlignCenter,
                       tr("No Moves Left\nScore: %1").arg(m_owner->m_board.score));
        }
    }

private:
    Game2048Widget* m_owner = nullptr;
};

Game2048Widget::Game2048Widget(GameStatsRepository* statsRepo,
                               AchievementRepository* achievementRepo,
                               GameAudio* audio,
                               QWidget* parent)
    : QWidget(parent)
    , m_statsRepo(statsRepo)
    , m_achievementRepo(achievementRepo)
    , m_audio(audio) {
    setFocusPolicy(Qt::StrongFocus);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(10);

    auto* topBar = new QHBoxLayout();
    m_scoreLabel = new QLabel(tr("Score: 0"), this);
    m_bestLabel = new QLabel(tr("Best: 0"), this);
    m_undoBtn = new QPushButton(tr("Undo"), this);
    m_undoBtn->setFocusPolicy(Qt::NoFocus);
    auto* newGameBtn = new QPushButton(tr("New Game"), this);
    newGameBtn->setFocusPolicy(Qt::NoFocus);
    newGameBtn->setProperty("primary", true);

    QFont sf = m_scoreLabel->font();
    sf.setBold(true);
    m_scoreLabel->setFont(sf);
    m_bestLabel->setFont(sf);

    topBar->addWidget(m_scoreLabel);
    topBar->addSpacing(14);
    topBar->addWidget(m_bestLabel);
    topBar->addStretch();
    topBar->addWidget(m_undoBtn);
    topBar->addWidget(newGameBtn);
    root->addLayout(topBar);

    m_boardCanvas = new Board2048Canvas(this, this);
    root->addWidget(m_boardCanvas, 1);

    auto* hintLabel = new QLabel(tr("Use Arrow keys or WASD to slide tiles, Z to undo."), this);
    hintLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(hintLabel);

    if (m_statsRepo) {
        m_highScore = m_statsRepo->getOrDefault(QStringLiteral("2048")).highScore;
    }

    connect(m_undoBtn, &QPushButton::clicked, this, [this]() {
        undoMove();
        setFocus();
    });
    connect(newGameBtn, &QPushButton::clicked, this, [this]() {
        if (m_audio) {
            m_audio->play(QStringLiteral("click"));
        }
        resetGame();
        setFocus();
    });

    resetGame();
}

void Game2048Widget::applyMoodTuning(const GameMoodTuning& tuning) {
    m_tuning = tuning;
    if (m_boardCanvas) {
        m_boardCanvas->update();
    }
}

void Game2048Widget::resetGame() {
    m_board = Board2048{};
    m_prevBoard = Board2048{};
    m_hasUndo = false;
    m_undoBtn->setEnabled(false);

    if (m_statsRepo) {
        m_highScore = std::max(m_highScore, m_statsRepo->getOrDefault(QStringLiteral("2048")).highScore);
    }

    spawnRandomTile();
    spawnRandomTile();
    refreshLabels();
    if (m_boardCanvas) {
        m_boardCanvas->update();
    }
}

void Game2048Widget::undoMove() {
    if (!m_hasUndo) {
        return;
    }
    m_board = m_prevBoard;
    m_hasUndo = false;
    m_undoBtn->setEnabled(false);
    if (m_audio) {
        m_audio->play(QStringLiteral("click"));
    }
    refreshLabels();
    if (m_boardCanvas) {
        m_boardCanvas->update();
    }
}

void Game2048Widget::keyPressEvent(QKeyEvent* event) {
    switch (event->key()) {
    case Qt::Key_Left:
    case Qt::Key_A:
        performMove(Board2048::Direction::Left);
        event->accept();
        return;
    case Qt::Key_Right:
    case Qt::Key_D:
        performMove(Board2048::Direction::Right);
        event->accept();
        return;
    case Qt::Key_Up:
    case Qt::Key_W:
        performMove(Board2048::Direction::Up);
        event->accept();
        return;
    case Qt::Key_Down:
    case Qt::Key_S:
        performMove(Board2048::Direction::Down);
        event->accept();
        return;
    case Qt::Key_Z:
    case Qt::Key_U:
        undoMove();
        event->accept();
        return;
    default:
        QWidget::keyPressEvent(event);
    }
}

void Game2048Widget::spawnRandomTile() {
    QVector<QPoint> empties;
    empties.reserve(16);
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (m_board.grid[r][c] == 0) {
                empties.push_back(QPoint(c, r));
            }
        }
    }
    if (empties.isEmpty()) {
        return;
    }
    const QPoint pt = empties.at(QRandomGenerator::global()->bounded(empties.size()));
    m_board.grid[pt.y()][pt.x()] = (QRandomGenerator::global()->bounded(10) == 0) ? 4 : 2;
}

void Game2048Widget::performMove(Board2048::Direction dir) {
    const Board2048 snapshot = m_board;
    if (!m_board.move(dir)) {
        return;
    }

    m_prevBoard = snapshot;
    m_hasUndo = true;
    m_undoBtn->setEnabled(true);

    spawnRandomTile();

    if (m_board.score > m_highScore) {
        m_highScore = m_board.score;
    }
    if (m_statsRepo) {
        m_statsRepo->recordScore(QStringLiteral("2048"), m_board.score);
    }
    if (m_achievementRepo) {
        const int mx = m_board.maxTile();
        if (mx >= 512) {
            m_achievementRepo->unlock(QStringLiteral("2048_512"));
        }
        if (mx >= 2048) {
            m_achievementRepo->unlock(QStringLiteral("2048_2048"));
        }
    }

    if (m_audio) {
        if (!m_board.canMove()) {
            m_audio->play(QStringLiteral("gameover"));
        } else if (m_board.score > snapshot.score) {
            m_audio->play(QStringLiteral("pickup"));
        } else {
            m_audio->play(QStringLiteral("click"));
        }
    }

    refreshLabels();
    if (m_boardCanvas) {
        m_boardCanvas->update();
    }
}

void Game2048Widget::refreshLabels() {
    m_scoreLabel->setText(tr("Score: %1").arg(m_board.score));
    m_bestLabel->setText(tr("Best: %1").arg(m_highScore));
}

} // namespace moodboost
