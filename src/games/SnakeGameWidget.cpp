// SPDX-License-Identifier: GPL-3.0-or-later
#include "games/SnakeGameWidget.h"

#include <QColor>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QRandomGenerator>
#include <QVector>
#include <QVBoxLayout>
#include <algorithm>

namespace moodboost {

class SnakeBoardCanvas : public QWidget {
public:
    explicit SnakeBoardCanvas(SnakeGameWidget* owner, QWidget* parent = nullptr)
        : QWidget(parent)
        , m_owner(owner) {
        setMinimumSize(360, 360);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    QSize sizeHint() const override { return QSize(440, 440); }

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

        const int side = std::min(width(), height()) - 8;
        const int cell = std::max(8, side / SnakeGameWidget::kCols);
        const int boardW = cell * SnakeGameWidget::kCols;
        const int boardH = cell * SnakeGameWidget::kRows;
        const int ox = (width() - boardW) / 2;
        const int oy = (height() - boardH) / 2;

        const bool calm = m_owner->m_tuning.calmPalette;
        const QColor bgColor = calm ? QColor(QStringLiteral("#ECFDF5")) : QColor(QStringLiteral("#0F172A"));
        const QColor gridColor = calm ? QColor(QStringLiteral("#D1FAE5")) : QColor(QStringLiteral("#1E293B"));
        const QColor headColor = calm ? QColor(QStringLiteral("#0D9488")) : QColor(QStringLiteral("#10B981"));
        const QColor bodyColor = calm ? QColor(QStringLiteral("#5EEAD4")) : QColor(QStringLiteral("#34D399"));
        const QColor foodColor = calm ? QColor(QStringLiteral("#F59E0B")) : QColor(QStringLiteral("#F43F5E"));
        const QColor borderColor = calm ? QColor(QStringLiteral("#99F6E4")) : QColor(QStringLiteral("#334155"));

        p.setPen(QPen(borderColor, 2));
        p.setBrush(bgColor);
        p.drawRoundedRect(ox - 2, oy - 2, boardW + 4, boardH + 4, 8, 8);

        // Subtle grid
        p.setPen(QPen(gridColor, 1));
        for (int c = 1; c < SnakeGameWidget::kCols; ++c) {
            p.drawLine(ox + c * cell, oy, ox + c * cell, oy + boardH);
        }
        for (int r = 1; r < SnakeGameWidget::kRows; ++r) {
            p.drawLine(ox, oy + r * cell, ox + boardW, oy + r * cell);
        }

        // Food
        {
            const QRect foodRect(ox + m_owner->m_food.x() * cell + 3,
                                 oy + m_owner->m_food.y() * cell + 3,
                                 std::max(4, cell - 6),
                                 std::max(4, cell - 6));
            p.setPen(Qt::NoPen);
            p.setBrush(foodColor);
            p.drawEllipse(foodRect);
        }

        // Snake segments
        for (std::size_t i = 0; i < m_owner->m_snake.size(); ++i) {
            const QPoint& seg = m_owner->m_snake[i];
            const QRect segRect(ox + seg.x() * cell + 2,
                                oy + seg.y() * cell + 2,
                                std::max(4, cell - 4),
                                std::max(4, cell - 4));
            p.setPen(Qt::NoPen);
            p.setBrush(i == 0 ? headColor : bodyColor);
            p.drawRoundedRect(segRect, 5, 5);
        }

        // Overlay when paused or game over
        if (m_owner->m_gameOver || m_owner->m_paused) {
            p.setBrush(QColor(15, 23, 42, 145));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(ox, oy, boardW, boardH, 6, 6);

            p.setPen(Qt::white);
            QFont f = p.font();
            f.setBold(true);
            f.setPointSize(14);
            p.setFont(f);

            const QString msg = m_owner->m_gameOver
                ? tr("Game Over (Score: %1)\nPress Reset or Enter to Play Again").arg(m_owner->m_score)
                : tr("Paused\nPress Start or Arrow / WASD Keys");
            p.drawText(QRect(ox, oy, boardW, boardH), Qt::AlignCenter, msg);
        }
    }

private:
    SnakeGameWidget* m_owner = nullptr;
};

SnakeGameWidget::SnakeGameWidget(GameStatsRepository* statsRepo,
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
    m_highScoreLabel = new QLabel(tr("Best: 0"), this);
    m_pauseBtn = new QPushButton(tr("Start"), this);
    m_pauseBtn->setFocusPolicy(Qt::NoFocus);
    m_pauseBtn->setProperty("primary", true);
    auto* resetBtn = new QPushButton(tr("Reset"), this);
    resetBtn->setFocusPolicy(Qt::NoFocus);

    QFont statFont = m_scoreLabel->font();
    statFont.setBold(true);
    m_scoreLabel->setFont(statFont);
    m_highScoreLabel->setFont(statFont);

    topBar->addWidget(m_scoreLabel);
    topBar->addSpacing(12);
    topBar->addWidget(m_highScoreLabel);
    topBar->addStretch();
    topBar->addWidget(m_pauseBtn);
    topBar->addWidget(resetBtn);
    root->addLayout(topBar);

    m_canvas = new SnakeBoardCanvas(this, this);
    root->addWidget(m_canvas, 1);

    auto* hintLabel = new QLabel(tr("Use Arrow keys or WASD to steer, Space to pause/resume."), this);
    hintLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(hintLabel);

    if (m_statsRepo) {
        m_highScore = m_statsRepo->getOrDefault(QStringLiteral("snake")).highScore;
    }

    connect(&m_timer, &QTimer::timeout, this, &SnakeGameWidget::onTick);
    connect(m_pauseBtn, &QPushButton::clicked, this, [this]() {
        if (m_gameOver) {
            resetGame();
            pauseGame(); // unpause after reset
            return;
        }
        pauseGame();
    });
    connect(resetBtn, &QPushButton::clicked, this, [this]() {
        if (m_audio) {
            m_audio->play(QStringLiteral("click"));
        }
        resetGame();
        setFocus();
    });

    resetGame();
}

void SnakeGameWidget::applyMoodTuning(const GameMoodTuning& tuning) {
    m_tuning = tuning;
    updateInterval();
    if (m_canvas) {
        m_canvas->update();
    }
}

void SnakeGameWidget::resetGame() {
    m_timer.stop();
    m_snake.clear();
    m_snake.push_back(QPoint(10, 10));
    m_snake.push_back(QPoint(9, 10));
    m_snake.push_back(QPoint(8, 10));
    m_dir = QPoint(1, 0);
    m_nextDir = QPoint(1, 0);
    m_score = 0;
    m_paused = true;
    m_gameOver = false;

    if (m_statsRepo) {
        m_highScore = std::max(m_highScore, m_statsRepo->getOrDefault(QStringLiteral("snake")).highScore);
    }

    spawnFood();
    updateInterval();

    m_scoreLabel->setText(tr("Score: %1").arg(m_score));
    m_highScoreLabel->setText(tr("Best: %1").arg(m_highScore));
    m_pauseBtn->setText(tr("Start"));

    if (m_canvas) {
        m_canvas->update();
    }
}

void SnakeGameWidget::pauseGame() {
    if (m_gameOver) {
        return;
    }
    m_paused = !m_paused;
    if (m_paused) {
        m_timer.stop();
        m_pauseBtn->setText(tr("Resume"));
    } else {
        updateInterval();
        m_timer.start();
        m_pauseBtn->setText(tr("Pause"));
        setFocus();
    }
    if (m_canvas) {
        m_canvas->update();
    }
}

void SnakeGameWidget::keyPressEvent(QKeyEvent* event) {
    QPoint desired(0, 0);
    switch (event->key()) {
    case Qt::Key_Up:
    case Qt::Key_W:
        desired = QPoint(0, -1);
        break;
    case Qt::Key_Down:
    case Qt::Key_S:
        desired = QPoint(0, 1);
        break;
    case Qt::Key_Left:
    case Qt::Key_A:
        desired = QPoint(-1, 0);
        break;
    case Qt::Key_Right:
    case Qt::Key_D:
        desired = QPoint(1, 0);
        break;
    case Qt::Key_Space:
    case Qt::Key_P:
        pauseGame();
        event->accept();
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (m_gameOver) {
            resetGame();
            pauseGame();
            event->accept();
            return;
        }
        break;
    default:
        QWidget::keyPressEvent(event);
        return;
    }

    if (desired != QPoint(0, 0)) {
        if (m_paused && !m_gameOver) {
            // Allow steering immediately to start playing
            if (desired + m_dir != QPoint(0, 0)) {
                m_nextDir = desired;
            }
            pauseGame();
        } else if (desired + m_dir != QPoint(0, 0)) {
            m_nextDir = desired;
        }
        event->accept();
    }
}

void SnakeGameWidget::onTick() {
    if (m_paused || m_gameOver || m_snake.empty()) {
        return;
    }

    m_dir = m_nextDir;
    const QPoint nextHead = m_snake.front() + m_dir;

    if (nextHead.x() < 0 || nextHead.x() >= kCols || nextHead.y() < 0 || nextHead.y() >= kRows) {
        m_gameOver = true;
        m_timer.stop();
        m_pauseBtn->setText(tr("Play Again"));
        if (m_audio) {
            m_audio->play(QStringLiteral("gameover"));
        }
        if (m_statsRepo) {
            m_statsRepo->recordScore(QStringLiteral("snake"), m_score);
        }
        m_canvas->update();
        return;
    }

    const bool willEat = (nextHead == m_food);
    // Tail moves away on non-eating ticks, so exclude it from self-collision check.
    const std::size_t checkLimit = willEat ? m_snake.size() : (m_snake.size() - 1);
    for (std::size_t i = 0; i < checkLimit; ++i) {
        if (m_snake[i] == nextHead) {
            m_gameOver = true;
            m_timer.stop();
            m_pauseBtn->setText(tr("Play Again"));
            if (m_audio) {
                m_audio->play(QStringLiteral("gameover"));
            }
            if (m_statsRepo) {
                m_statsRepo->recordScore(QStringLiteral("snake"), m_score);
            }
            m_canvas->update();
            return;
        }
    }

    m_snake.push_front(nextHead);
    if (willEat) {
        m_score += 10;
        if (m_score > m_highScore) {
            m_highScore = m_score;
        }
        if (m_audio) {
            m_audio->play(QStringLiteral("pickup"));
        }
        if (m_statsRepo) {
            m_statsRepo->recordScore(QStringLiteral("snake"), m_score);
        }
        if (m_achievementRepo) {
            if (m_score >= 100) {
                m_achievementRepo->unlock(QStringLiteral("snake_100"));
            }
            if (m_score >= 500) {
                m_achievementRepo->unlock(QStringLiteral("snake_500"));
            }
        }
        spawnFood();
        updateInterval();
    } else {
        m_snake.pop_back();
    }

    m_scoreLabel->setText(tr("Score: %1").arg(m_score));
    m_highScoreLabel->setText(tr("Best: %1").arg(m_highScore));
    if (m_canvas) {
        m_canvas->update();
    }
}

void SnakeGameWidget::spawnFood() {
    QVector<QPoint> freeCells;
    freeCells.reserve(kCols * kRows);

    for (int y = 0; y < kRows; ++y) {
        for (int x = 0; x < kCols; ++x) {
            const QPoint pt(x, y);
            bool occupied = false;
            for (const QPoint& seg : m_snake) {
                if (seg == pt) {
                    occupied = true;
                    break;
                }
            }
            if (!occupied) {
                freeCells.push_back(pt);
            }
        }
    }

    if (freeCells.isEmpty()) {
        // Board completely filled!
        m_gameOver = true;
        m_timer.stop();
        m_pauseBtn->setText(tr("Play Again"));
        if (m_audio) {
            m_audio->play(QStringLiteral("win"));
        }
        return;
    }

    const int pick = QRandomGenerator::global()->bounded(freeCells.size());
    m_food = freeCells.at(pick);
}

void SnakeGameWidget::updateInterval() {
    const int baseMs = std::max(60, 150 - (m_score / 20) * 5);
    const double mult = (m_tuning.speedMultiplier > 0.1) ? m_tuning.speedMultiplier : 1.0;
    const int scaledMs = std::clamp(static_cast<int>(baseMs / mult), 45, 400);
    m_timer.setInterval(scaledMs);
}

} // namespace moodboost
