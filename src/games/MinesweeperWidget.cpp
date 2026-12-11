// SPDX-License-Identifier: GPL-3.0-or-later
#include "games/MinesweeperWidget.h"

#include <QColor>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPoint>
#include <QPushButton>
#include <QRandomGenerator>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <queue>
#include <random>

namespace moodboost {

namespace {

QColor numberColor(int n) {
    switch (n) {
    case 1: return QColor(QStringLiteral("#2563EB"));
    case 2: return QColor(QStringLiteral("#16A34A"));
    case 3: return QColor(QStringLiteral("#DC2626"));
    case 4: return QColor(QStringLiteral("#4F46E5"));
    case 5: return QColor(QStringLiteral("#991B1B"));
    case 6: return QColor(QStringLiteral("#0D9488"));
    case 7: return QColor(QStringLiteral("#1E293B"));
    case 8: return QColor(QStringLiteral("#475569"));
    default: return QColor(QStringLiteral("#0F172A"));
    }
}

} // namespace

void MinesweeperBoard::reset(int c, int r, int mines) {
    cols = std::max(1, c);
    rows = std::max(1, r);
    totalMines = std::clamp(mines, 0, cols * rows - 1);
    minesPlaced = false;
    exploded = false;
    won = false;
    cells.fill(Cell{}, cols * rows);
}

void MinesweeperBoard::placeMinesSafeFirstClick(int safeX, int safeY) {
    const int totalCells = cols * rows;
    const bool exclude3x3 = (totalCells - totalMines >= 9);

    QVector<int> candidates;
    candidates.reserve(totalCells);

    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            if (exclude3x3) {
                if (std::abs(x - safeX) <= 1 && std::abs(y - safeY) <= 1) {
                    continue;
                }
            } else if (x == safeX && y == safeY) {
                continue;
            }
            candidates.push_back(idx(x, y));
        }
    }

    std::mt19937 rng(QRandomGenerator::global()->generate());
    std::shuffle(candidates.begin(), candidates.end(), rng);

    const int toPlace = std::min<int>(totalMines, candidates.size());
    for (int i = 0; i < toPlace; ++i) {
        cells[candidates[i]].hasMine = true;
    }

    minesPlaced = true;
    recomputeAdjacency();
}

void MinesweeperBoard::recomputeAdjacency() {
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            Cell& c = cells[idx(x, y)];
            if (c.hasMine) {
                c.adjacentMines = 0;
                continue;
            }
            int count = 0;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) {
                        continue;
                    }
                    const int nx = x + dx;
                    const int ny = y + dy;
                    if (inBounds(nx, ny) && cells[idx(nx, ny)].hasMine) {
                        ++count;
                    }
                }
            }
            c.adjacentMines = count;
        }
    }
}

int MinesweeperBoard::revealIterative(int x, int y) {
    if (!inBounds(x, y) || exploded || won) {
        return 0;
    }

    Cell& start = cells[idx(x, y)];
    if (start.revealed || start.flagged) {
        return 0;
    }

    if (!minesPlaced) {
        placeMinesSafeFirstClick(x, y);
    }

    if (cells[idx(x, y)].hasMine) {
        cells[idx(x, y)].revealed = true;
        exploded = true;
        return -1;
    }

    // Strictly iterative BFS queue flood fill (zero recursion).
    std::queue<QPoint> queue;
    cells[idx(x, y)].revealed = true;
    queue.push(QPoint(x, y));
    int revealedCount = 1;

    while (!queue.empty()) {
        const QPoint cur = queue.front();
        queue.pop();

        if (cells[idx(cur.x(), cur.y())].adjacentMines != 0) {
            continue;
        }

        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) {
                    continue;
                }
                const int nx = cur.x() + dx;
                const int ny = cur.y() + dy;
                if (!inBounds(nx, ny)) {
                    continue;
                }
                Cell& neighbor = cells[idx(nx, ny)];
                if (neighbor.revealed || neighbor.flagged || neighbor.hasMine) {
                    continue;
                }
                neighbor.revealed = true;
                ++revealedCount;
                if (neighbor.adjacentMines == 0) {
                    queue.push(QPoint(nx, ny));
                }
            }
        }
    }

    return revealedCount;
}

void MinesweeperBoard::toggleFlag(int x, int y) {
    if (!inBounds(x, y) || exploded || won) {
        return;
    }
    Cell& c = cells[idx(x, y)];
    if (c.revealed) {
        return;
    }
    c.flagged = !c.flagged;
}

int MinesweeperBoard::flaggedCount() const {
    int count = 0;
    for (const Cell& c : cells) {
        if (c.flagged) {
            ++count;
        }
    }
    return count;
}

bool MinesweeperBoard::checkWinCondition() {
    if (exploded) {
        return false;
    }
    for (const Cell& c : cells) {
        if (!c.hasMine && !c.revealed) {
            return false;
        }
    }
    won = true;
    return true;
}

class MinesweeperCanvas : public QWidget {
public:
    explicit MinesweeperCanvas(MinesweeperWidget* owner, QWidget* parent = nullptr)
        : QWidget(parent)
        , m_owner(owner) {
        setMinimumSize(420, 320);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (!m_owner) {
            return;
        }
        const auto& b = m_owner->m_board;
        const int cell = cellSize();
        const int boardW = cell * b.cols;
        const int boardH = cell * b.rows;
        const int ox = (width() - boardW) / 2;
        const int oy = (height() - boardH) / 2;

        const int localX = static_cast<int>(event->position().x()) - ox;
        const int localY = static_cast<int>(event->position().y()) - oy;
        if (localX < 0 || localY < 0 || localX >= boardW || localY >= boardH) {
            return;
        }

        const int cx = localX / cell;
        const int cy = localY / cell;
        if (!b.inBounds(cx, cy)) {
            return;
        }

        if (event->button() == Qt::LeftButton) {
            m_owner->onLeftClickCell(cx, cy);
        } else if (event->button() == Qt::RightButton) {
            m_owner->onRightClickCell(cx, cy);
        }
    }

    void paintEvent(QPaintEvent* /*event*/) override {
        if (!m_owner) {
            return;
        }
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const auto& b = m_owner->m_board;
        const int cell = cellSize();
        const int boardW = cell * b.cols;
        const int boardH = cell * b.rows;
        const int ox = (width() - boardW) / 2;
        const int oy = (height() - boardH) / 2;

        const bool calm = m_owner->m_tuning.calmPalette;
        const QColor hiddenColor = calm ? QColor(QStringLiteral("#99F6E4")) : QColor(QStringLiteral("#94A3B8"));
        const QColor revealedColor = calm ? QColor(QStringLiteral("#F0FDFA")) : QColor(QStringLiteral("#F8FAFC"));
        const QColor gridLineColor = QColor(QStringLiteral("#CBD5E1"));

        p.setPen(QPen(QColor(QStringLiteral("#64748B")), 2));
        p.setBrush(QColor(QStringLiteral("#E2E8F0")));
        p.drawRoundedRect(ox - 2, oy - 2, boardW + 4, boardH + 4, 6, 6);

        QFont numFont = p.font();
        numFont.setBold(true);
        numFont.setPixelSize(std::max(10, static_cast<int>(cell * 0.56)));
        p.setFont(numFont);

        for (int y = 0; y < b.rows; ++y) {
            for (int x = 0; x < b.cols; ++x) {
                const auto& c = b.cells[b.idx(x, y)];
                const QRect rect(ox + x * cell + 1, oy + y * cell + 1, cell - 2, cell - 2);

                const bool showMine = b.exploded && c.hasMine;
                if (c.revealed || showMine) {
                    if (c.hasMine && c.revealed) {
                        p.setBrush(QColor(QStringLiteral("#EF4444")));
                    } else {
                        p.setBrush(revealedColor);
                    }
                    p.setPen(QPen(gridLineColor, 1));
                    p.drawRoundedRect(rect, 3, 3);

                    if (c.hasMine) {
                        p.setPen(Qt::NoPen);
                        p.setBrush(QColor(QStringLiteral("#0F172A")));
                        const int pad = std::max(4, cell / 4);
                        p.drawEllipse(rect.adjusted(pad, pad, -pad, -pad));
                    } else if (c.adjacentMines > 0) {
                        p.setPen(numberColor(c.adjacentMines));
                        p.drawText(rect, Qt::AlignCenter, QString::number(c.adjacentMines));
                    }
                } else {
                    p.setBrush(hiddenColor);
                    p.setPen(QPen(QColor(QStringLiteral("#64748B")), 1));
                    p.drawRoundedRect(rect, 3, 3);

                    if (c.flagged) {
                        p.setPen(QColor(QStringLiteral("#DC2626")));
                        p.drawText(rect, Qt::AlignCenter, QStringLiteral("🚩"));
                    }
                }
            }
        }
    }

private:
    int cellSize() const {
        if (!m_owner) {
            return 24;
        }
        const auto& b = m_owner->m_board;
        const int byW = (width() - 16) / std::max(1, b.cols);
        const int byH = (height() - 16) / std::max(1, b.rows);
        return std::clamp(std::min(byW, byH), 16, 40);
    }

    MinesweeperWidget* m_owner = nullptr;
};

MinesweeperWidget::MinesweeperWidget(GameStatsRepository* statsRepo,
                                     AchievementRepository* achievementRepo,
                                     GameAudio* audio,
                                     QWidget* parent)
    : QWidget(parent)
    , m_statsRepo(statsRepo)
    , m_achievementRepo(achievementRepo)
    , m_audio(audio) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(10);

    auto* topBar = new QHBoxLayout();
    m_sizeCombo = new QComboBox(this);
    m_sizeCombo->addItem(tr("Beginner (9x9, 10 mines)"), QStringLiteral("beginner"));
    m_sizeCombo->addItem(tr("Intermediate (16x16, 40 mines)"), QStringLiteral("intermediate"));
    m_sizeCombo->addItem(tr("Expert (30x16, 99 mines)"), QStringLiteral("expert"));

    m_mineCounterLabel = new QLabel(this);
    m_timerLabel = new QLabel(this);
    m_bestLabel = new QLabel(this);

    QFont bf = m_mineCounterLabel->font();
    bf.setBold(true);
    m_mineCounterLabel->setFont(bf);
    m_timerLabel->setFont(bf);
    m_bestLabel->setFont(bf);

    auto* newBtn = new QPushButton(tr("New Game"), this);
    newBtn->setProperty("primary", true);

    topBar->addWidget(m_sizeCombo);
    topBar->addSpacing(12);
    topBar->addWidget(m_mineCounterLabel);
    topBar->addSpacing(12);
    topBar->addWidget(m_timerLabel);
    topBar->addSpacing(12);
    topBar->addWidget(m_bestLabel);
    topBar->addStretch();
    topBar->addWidget(newBtn);
    root->addLayout(topBar);

    m_canvas = new MinesweeperCanvas(this, this);
    root->addWidget(m_canvas, 1);

    auto* hintLabel = new QLabel(tr("Left-click to reveal a tile, right-click to place or remove a flag."), this);
    hintLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(hintLabel);

    connect(&m_uiTimer, &QTimer::timeout, this, &MinesweeperWidget::updateHud);
    connect(m_sizeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        resetGame();
    });
    connect(newBtn, &QPushButton::clicked, this, [this]() {
        if (m_audio) {
            m_audio->play(QStringLiteral("click"));
        }
        resetGame();
    });

    resetGame();
}

void MinesweeperWidget::applyMoodTuning(const GameMoodTuning& tuning) {
    m_tuning = tuning;
    if (m_canvas) {
        m_canvas->update();
    }
}

void MinesweeperWidget::resetGame() {
    m_uiTimer.stop();
    m_elapsed.invalidate();
    m_timerRunning = false;

    const QString variant = currentVariantKey();
    if (variant == QStringLiteral("intermediate")) {
        m_board.reset(16, 16, 40);
    } else if (variant == QStringLiteral("expert")) {
        m_board.reset(30, 16, 99);
    } else {
        m_board.reset(9, 9, 10);
    }

    updateHud();
    if (m_canvas) {
        m_canvas->update();
    }
}

QString MinesweeperWidget::currentVariantKey() const {
    return m_sizeCombo ? m_sizeCombo->currentData().toString() : QStringLiteral("beginner");
}

void MinesweeperWidget::onLeftClickCell(int x, int y) {
    if (m_board.exploded || m_board.won) {
        return;
    }

    if (!m_timerRunning) {
        m_elapsed.start();
        m_uiTimer.start(250);
        m_timerRunning = true;
    }

    const int result = m_board.revealIterative(x, y);
    if (result == -1) {
        m_uiTimer.stop();
        m_timerRunning = false;
        if (m_audio) {
            m_audio->play(QStringLiteral("gameover"));
        }
    } else if (result > 0) {
        if (m_board.checkWinCondition()) {
            m_uiTimer.stop();
            m_timerRunning = false;
            const qint64 elapsedMs = m_elapsed.elapsed();
            if (m_audio) {
                m_audio->play(QStringLiteral("win"));
            }
            if (m_statsRepo) {
                m_statsRepo->recordCompletionTime(QStringLiteral("minesweeper"), elapsedMs, currentVariantKey());
            }
            if (m_achievementRepo) {
                m_achievementRepo->unlock(QStringLiteral("minesweeper_win"));
            }
        } else if (m_audio) {
            m_audio->play(QStringLiteral("click"));
        }
    }

    updateHud();
    if (m_canvas) {
        m_canvas->update();
    }
}

void MinesweeperWidget::onRightClickCell(int x, int y) {
    if (m_board.exploded || m_board.won) {
        return;
    }
    m_board.toggleFlag(x, y);
    if (m_audio) {
        m_audio->play(QStringLiteral("click"));
    }
    updateHud();
    if (m_canvas) {
        m_canvas->update();
    }
}

void MinesweeperWidget::updateHud() {
    const int remainingMines = m_board.totalMines - m_board.flaggedCount();
    m_mineCounterLabel->setText(tr("Mines: %1").arg(remainingMines));

    const int sec = m_elapsed.isValid() ? static_cast<int>(m_elapsed.elapsed() / 1000) : 0;
    m_timerLabel->setText(tr("Time: %1s").arg(sec));

    if (m_statsRepo) {
        const auto rec = m_statsRepo->getOrDefault(QStringLiteral("minesweeper"), currentVariantKey());
        if (rec.bestTimeMs.has_value()) {
            const double bestSec = static_cast<double>(*rec.bestTimeMs) / 1000.0;
            m_bestLabel->setText(tr("Best: %1s").arg(bestSec, 0, 'f', 1));
        } else {
            m_bestLabel->setText(tr("Best: --"));
        }
    }
}

} // namespace moodboost
