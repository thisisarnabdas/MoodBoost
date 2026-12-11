// SPDX-License-Identifier: GPL-3.0-or-later
#include "games/TetrisWidget.h"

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

QColor pieceColor(int type, bool calm) {
    if (calm) {
        switch (type) {
        case 1: return QColor(QStringLiteral("#5EEAD4")); // I
        case 2: return QColor(QStringLiteral("#FDE68A")); // O
        case 3: return QColor(QStringLiteral("#C4B5FD")); // T
        case 4: return QColor(QStringLiteral("#86EFAC")); // S
        case 5: return QColor(QStringLiteral("#FCA5A5")); // Z
        case 6: return QColor(QStringLiteral("#93C5FD")); // J
        case 7: return QColor(QStringLiteral("#FDBA74")); // L
        default: return QColor(QStringLiteral("#CBD5E1"));
        }
    }
    switch (type) {
    case 1: return QColor(QStringLiteral("#06B6D4")); // I
    case 2: return QColor(QStringLiteral("#EAB308")); // O
    case 3: return QColor(QStringLiteral("#A855F7")); // T
    case 4: return QColor(QStringLiteral("#22C55E")); // S
    case 5: return QColor(QStringLiteral("#EF4444")); // Z
    case 6: return QColor(QStringLiteral("#3B82F6")); // J
    case 7: return QColor(QStringLiteral("#F97316")); // L
    default: return QColor(QStringLiteral("#94A3B8"));
    }
}

// Standard SRS kick tables converted to screen coordinates (+x right, +y down).
QVector<QPoint> srsKickOffsets(int type, int fromRot, int toRot) {
    if (type == 2) { // O piece
        return {QPoint(0, 0)};
    }

    if (type == 1) { // I piece
        if ((fromRot == 0 && toRot == 1) || (fromRot == 3 && toRot == 2)) {
            return {QPoint(0, 0), QPoint(-2, 0), QPoint(1, 0), QPoint(-2, 1), QPoint(1, -2)};
        }
        if ((fromRot == 1 && toRot == 0) || (fromRot == 2 && toRot == 3)) {
            return {QPoint(0, 0), QPoint(2, 0), QPoint(-1, 0), QPoint(2, -1), QPoint(-1, 2)};
        }
        if ((fromRot == 1 && toRot == 2) || (fromRot == 0 && toRot == 3)) {
            return {QPoint(0, 0), QPoint(-1, 0), QPoint(2, 0), QPoint(-1, -2), QPoint(2, 1)};
        }
        if ((fromRot == 2 && toRot == 1) || (fromRot == 3 && toRot == 0)) {
            return {QPoint(0, 0), QPoint(1, 0), QPoint(-2, 0), QPoint(1, 2), QPoint(-2, -1)};
        }
        return {QPoint(0, 0)};
    }

    // J, L, S, T, Z pieces
    if ((fromRot == 0 && toRot == 1) || (fromRot == 2 && toRot == 1)) {
        return {QPoint(0, 0), QPoint(-1, 0), QPoint(-1, -1), QPoint(0, 2), QPoint(-1, 2)};
    }
    if ((fromRot == 1 && toRot == 0) || (fromRot == 1 && toRot == 2)) {
        return {QPoint(0, 0), QPoint(1, 0), QPoint(1, 1), QPoint(0, -2), QPoint(1, -2)};
    }
    if ((fromRot == 2 && toRot == 3) || (fromRot == 0 && toRot == 3)) {
        return {QPoint(0, 0), QPoint(1, 0), QPoint(1, -1), QPoint(0, 2), QPoint(1, 2)};
    }
    if ((fromRot == 3 && toRot == 2) || (fromRot == 3 && toRot == 0)) {
        return {QPoint(0, 0), QPoint(-1, 0), QPoint(-1, 1), QPoint(0, -2), QPoint(-1, -2)};
    }
    return {QPoint(0, 0)};
}

} // namespace

void TetrisEngine::reset() {
    for (auto& row : board) {
        row.fill(0);
    }
    score = 0;
    linesCleared = 0;
    level = 1;
    gameOver = false;
    activeType = 1 + QRandomGenerator::global()->bounded(7);
    nextType = 1 + QRandomGenerator::global()->bounded(7);
    rotation = 0;
    pos = QPoint(3, 0);
}

std::array<QPoint, 4> TetrisEngine::shapeBlocks(int type, int rot) {
    const int r = ((rot % 4) + 4) % 4;
    switch (type) {
    case 1: { // I
        static constexpr std::array<std::array<QPoint, 4>, 4> kI{{
            {{QPoint(0, 1), QPoint(1, 1), QPoint(2, 1), QPoint(3, 1)}},
            {{QPoint(2, 0), QPoint(2, 1), QPoint(2, 2), QPoint(2, 3)}},
            {{QPoint(0, 2), QPoint(1, 2), QPoint(2, 2), QPoint(3, 2)}},
            {{QPoint(1, 0), QPoint(1, 1), QPoint(1, 2), QPoint(1, 3)}}
        }};
        return kI[r];
    }
    case 2: // O
        return {{QPoint(1, 0), QPoint(2, 0), QPoint(1, 1), QPoint(2, 1)}};
    case 3: { // T
        static constexpr std::array<std::array<QPoint, 4>, 4> kT{{
            {{QPoint(1, 0), QPoint(0, 1), QPoint(1, 1), QPoint(2, 1)}},
            {{QPoint(1, 0), QPoint(1, 1), QPoint(2, 1), QPoint(1, 2)}},
            {{QPoint(0, 1), QPoint(1, 1), QPoint(2, 1), QPoint(1, 2)}},
            {{QPoint(1, 0), QPoint(0, 1), QPoint(1, 1), QPoint(1, 2)}}
        }};
        return kT[r];
    }
    case 4: { // S
        static constexpr std::array<std::array<QPoint, 4>, 4> kS{{
            {{QPoint(1, 0), QPoint(2, 0), QPoint(0, 1), QPoint(1, 1)}},
            {{QPoint(1, 0), QPoint(1, 1), QPoint(2, 1), QPoint(2, 2)}},
            {{QPoint(1, 1), QPoint(2, 1), QPoint(0, 2), QPoint(1, 2)}},
            {{QPoint(0, 0), QPoint(0, 1), QPoint(1, 1), QPoint(1, 2)}}
        }};
        return kS[r];
    }
    case 5: { // Z
        static constexpr std::array<std::array<QPoint, 4>, 4> kZ{{
            {{QPoint(0, 0), QPoint(1, 0), QPoint(1, 1), QPoint(2, 1)}},
            {{QPoint(2, 0), QPoint(1, 1), QPoint(2, 1), QPoint(1, 2)}},
            {{QPoint(0, 1), QPoint(1, 1), QPoint(1, 2), QPoint(2, 2)}},
            {{QPoint(1, 0), QPoint(0, 1), QPoint(1, 1), QPoint(0, 2)}}
        }};
        return kZ[r];
    }
    case 6: { // J
        static constexpr std::array<std::array<QPoint, 4>, 4> kJ{{
            {{QPoint(0, 0), QPoint(0, 1), QPoint(1, 1), QPoint(2, 1)}},
            {{QPoint(1, 0), QPoint(2, 0), QPoint(1, 1), QPoint(1, 2)}},
            {{QPoint(0, 1), QPoint(1, 1), QPoint(2, 1), QPoint(2, 2)}},
            {{QPoint(1, 0), QPoint(1, 1), QPoint(0, 2), QPoint(1, 2)}}
        }};
        return kJ[r];
    }
    case 7:
    default: { // L
        static constexpr std::array<std::array<QPoint, 4>, 4> kL{{
            {{QPoint(2, 0), QPoint(0, 1), QPoint(1, 1), QPoint(2, 1)}},
            {{QPoint(1, 0), QPoint(1, 1), QPoint(1, 2), QPoint(2, 2)}},
            {{QPoint(0, 1), QPoint(1, 1), QPoint(2, 1), QPoint(0, 2)}},
            {{QPoint(0, 0), QPoint(1, 0), QPoint(1, 1), QPoint(1, 2)}}
        }};
        return kL[r];
    }
    }
}

bool TetrisEngine::collides(int type, int rot, QPoint testPos) const {
    const auto blocks = shapeBlocks(type, rot);
    for (const QPoint& b : blocks) {
        const int gx = testPos.x() + b.x();
        const int gy = testPos.y() + b.y();
        if (gx < 0 || gx >= kCols || gy < 0 || gy >= kRows) {
            return true;
        }
        if (board[gy][gx] != 0) {
            return true;
        }
    }
    return false;
}

bool TetrisEngine::tryRotateSRS(int dir) {
    if (gameOver) {
        return false;
    }
    const int step = (dir >= 0) ? 1 : 3;
    const int nextRot = (rotation + step) % 4;
    const QVector<QPoint> kicks = srsKickOffsets(activeType, rotation, nextRot);
    for (const QPoint& kick : kicks) {
        const QPoint candidate = pos + kick;
        if (!collides(activeType, nextRot, candidate)) {
            pos = candidate;
            rotation = nextRot;
            return true;
        }
    }
    return false;
}

bool TetrisEngine::tryMove(int dx, int dy) {
    if (gameOver) {
        return false;
    }
    const QPoint candidate = pos + QPoint(dx, dy);
    if (!collides(activeType, rotation, candidate)) {
        pos = candidate;
        return true;
    }
    return false;
}

int TetrisEngine::lockAndClearLines() {
    const auto blocks = shapeBlocks(activeType, rotation);
    for (const QPoint& b : blocks) {
        const int gx = pos.x() + b.x();
        const int gy = pos.y() + b.y();
        if (gx >= 0 && gx < kCols && gy >= 0 && gy < kRows) {
            board[gy][gx] = activeType;
        }
    }

    int cleared = 0;
    int writeRow = kRows - 1;
    for (int r = kRows - 1; r >= 0; --r) {
        bool full = true;
        for (int c = 0; c < kCols; ++c) {
            if (board[r][c] == 0) {
                full = false;
                break;
            }
        }
        if (full) {
            ++cleared;
        } else {
            if (writeRow != r) {
                board[writeRow] = board[r];
            }
            --writeRow;
        }
    }
    while (writeRow >= 0) {
        board[writeRow].fill(0);
        --writeRow;
    }

    if (cleared > 0) {
        static constexpr int kLinePoints[5] = {0, 100, 300, 500, 800};
        score += kLinePoints[std::min(cleared, 4)] * level;
        linesCleared += cleared;
        level = 1 + (linesCleared / 10);
    }

    activeType = nextType;
    nextType = 1 + QRandomGenerator::global()->bounded(7);
    rotation = 0;
    pos = QPoint(3, 0);

    if (collides(activeType, rotation, pos)) {
        gameOver = true;
    }
    return cleared;
}

void TetrisEngine::hardDrop() {
    if (gameOver) {
        return;
    }
    while (tryMove(0, 1)) {
        score += 2;
    }
    lockAndClearLines();
}

class TetrisCanvas : public QWidget {
public:
    explicit TetrisCanvas(TetrisWidget* owner, QWidget* parent = nullptr)
        : QWidget(parent)
        , m_owner(owner) {
        setMinimumSize(360, 440);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    QSize sizeHint() const override { return QSize(440, 520); }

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

        const auto& eng = m_owner->m_engine;
        const bool calm = m_owner->m_tuning.calmPalette;

        const int cellByH = (height() - 16) / TetrisEngine::kRows;
        const int cellByW = (width() - 16) / (TetrisEngine::kCols + 6);
        const int cell = std::max(12, std::min(cellByH, cellByW));

        const int boardW = cell * TetrisEngine::kCols;
        const int boardH = cell * TetrisEngine::kRows;
        const int previewW = cell * 5;
        const int totalW = boardW + 16 + previewW;

        const int ox = (width() - totalW) / 2;
        const int oy = (height() - boardH) / 2;

        const QColor bgColor = calm ? QColor(QStringLiteral("#F0FDFA")) : QColor(QStringLiteral("#0F172A"));
        const QColor gridColor = calm ? QColor(QStringLiteral("#CCFBF1")) : QColor(QStringLiteral("#1E293B"));
        const QColor borderColor = calm ? QColor(QStringLiteral("#5EEAD4")) : QColor(QStringLiteral("#334155"));

        p.setPen(QPen(borderColor, 2));
        p.setBrush(bgColor);
        p.drawRoundedRect(ox - 2, oy - 2, boardW + 4, boardH + 4, 8, 8);

        // Grid lines
        p.setPen(QPen(gridColor, 1));
        for (int c = 1; c < TetrisEngine::kCols; ++c) {
            p.drawLine(ox + c * cell, oy, ox + c * cell, oy + boardH);
        }
        for (int r = 1; r < TetrisEngine::kRows; ++r) {
            p.drawLine(ox, oy + r * cell, ox + boardW, oy + r * cell);
        }

        auto drawCell = [&](int gx, int gy, int type, bool ghost) {
            const QRect rect(ox + gx * cell + 1, oy + gy * cell + 1, cell - 2, cell - 2);
            QColor col = pieceColor(type, calm);
            if (ghost) {
                col.setAlpha(60);
                p.setPen(QPen(col.darker(110), 1));
                p.setBrush(col);
            } else {
                p.setPen(Qt::NoPen);
                p.setBrush(col);
            }
            p.drawRoundedRect(rect, 3, 3);
        };

        // Locked cells
        for (int r = 0; r < TetrisEngine::kRows; ++r) {
            for (int c = 0; c < TetrisEngine::kCols; ++c) {
                if (eng.board[r][c] != 0) {
                    drawCell(c, r, eng.board[r][c], false);
                }
            }
        }

        // Ghost piece & active piece
        if (!eng.gameOver) {
            QPoint ghostPos = eng.pos;
            while (!eng.collides(eng.activeType, eng.rotation, ghostPos + QPoint(0, 1))) {
                ghostPos.ry() += 1;
            }
            const auto blocks = TetrisEngine::shapeBlocks(eng.activeType, eng.rotation);
            for (const QPoint& b : blocks) {
                drawCell(ghostPos.x() + b.x(), ghostPos.y() + b.y(), eng.activeType, true);
            }
            for (const QPoint& b : blocks) {
                drawCell(eng.pos.x() + b.x(), eng.pos.y() + b.y(), eng.activeType, false);
            }
        }

        // Next piece preview box beside board
        const int px = ox + boardW + 16;
        const int py = oy;
        const int boxH = cell * 5;
        p.setPen(QPen(borderColor, 2));
        p.setBrush(bgColor);
        p.drawRoundedRect(px, py, previewW, boxH, 8, 8);

        p.setPen(calm ? QColor(QStringLiteral("#0F172A")) : Qt::white);
        QFont nf = p.font();
        nf.setBold(true);
        nf.setPixelSize(std::max(11, cell / 2));
        p.setFont(nf);
        p.drawText(QRect(px, py + 4, previewW, cell), Qt::AlignCenter, tr("Next"));

        const auto nextBlocks = TetrisEngine::shapeBlocks(eng.nextType, 0);
        int minX = 4, maxX = 0, minY = 4, maxY = 0;
        for (const QPoint& b : nextBlocks) {
            minX = std::min(minX, b.x());
            maxX = std::max(maxX, b.x());
            minY = std::min(minY, b.y());
            maxY = std::max(maxY, b.y());
        }
        const int shapeW = (maxX - minX + 1) * cell;
        const int shapeH = (maxY - minY + 1) * cell;
        const int baseX = px + (previewW - shapeW) / 2 - minX * cell;
        const int baseY = py + cell + (boxH - cell - shapeH) / 2 - minY * cell;

        p.setPen(Qt::NoPen);
        p.setBrush(pieceColor(eng.nextType, calm));
        for (const QPoint& b : nextBlocks) {
            const QRect r(baseX + b.x() * cell + 1, baseY + b.y() * cell + 1, cell - 2, cell - 2);
            p.drawRoundedRect(r, 3, 3);
        }

        // Level indicator below preview
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QRect(px, py + boxH + 10, previewW, cell * 2),
                   Qt::AlignHCenter | Qt::AlignTop,
                   tr("Level %1").arg(eng.level));

        if (eng.gameOver || m_owner->m_paused) {
            p.setBrush(QColor(15, 23, 42, 150));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(ox, oy, boardW, boardH, 6, 6);

            p.setPen(Qt::white);
            QFont of = p.font();
            of.setBold(true);
            of.setPixelSize(16);
            p.setFont(of);
            const QString msg = eng.gameOver
                ? tr("Game Over\nScore: %1").arg(eng.score)
                : tr("Paused\nPress Start or P");
            p.drawText(QRect(ox, oy, boardW, boardH), Qt::AlignCenter, msg);
        }
    }

private:
    TetrisWidget* m_owner = nullptr;
};

TetrisWidget::TetrisWidget(GameStatsRepository* statsRepo,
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
    m_linesLabel = new QLabel(tr("Lines: 0"), this);
    m_highScoreLabel = new QLabel(tr("Best: 0"), this);

    QFont bf = m_scoreLabel->font();
    bf.setBold(true);
    m_scoreLabel->setFont(bf);
    m_linesLabel->setFont(bf);
    m_highScoreLabel->setFont(bf);

    m_pauseBtn = new QPushButton(tr("Start"), this);
    m_pauseBtn->setFocusPolicy(Qt::NoFocus);
    m_pauseBtn->setProperty("primary", true);
    auto* resetBtn = new QPushButton(tr("New Game"), this);
    resetBtn->setFocusPolicy(Qt::NoFocus);

    topBar->addWidget(m_scoreLabel);
    topBar->addSpacing(12);
    topBar->addWidget(m_linesLabel);
    topBar->addSpacing(12);
    topBar->addWidget(m_highScoreLabel);
    topBar->addStretch();
    topBar->addWidget(m_pauseBtn);
    topBar->addWidget(resetBtn);
    root->addLayout(topBar);

    m_canvas = new TetrisCanvas(this, this);
    root->addWidget(m_canvas, 1);

    auto* hintLabel = new QLabel(
        tr("Left/Right: Move  ·  Up/W: Rotate  ·  Z: Rotate CCW  ·  Down: Soft Drop  ·  Space: Hard Drop  ·  P: Pause"),
        this);
    hintLabel->setAlignment(Qt::AlignCenter);
    hintLabel->setWordWrap(true);
    root->addWidget(hintLabel);

    if (m_statsRepo) {
        m_highScore = m_statsRepo->getOrDefault(QStringLiteral("tetris")).highScore;
    }

    connect(&m_timer, &QTimer::timeout, this, &TetrisWidget::onGravityTick);
    connect(m_pauseBtn, &QPushButton::clicked, this, [this]() {
        if (m_engine.gameOver) {
            resetGame();
            pauseGame();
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

void TetrisWidget::applyMoodTuning(const GameMoodTuning& tuning) {
    m_tuning = tuning;
    updateGravityInterval();
    if (m_canvas) {
        m_canvas->update();
    }
}

void TetrisWidget::resetGame() {
    m_timer.stop();
    m_engine.reset();
    m_paused = true;
    if (m_statsRepo) {
        m_highScore = std::max(m_highScore, m_statsRepo->getOrDefault(QStringLiteral("tetris")).highScore);
    }
    m_pauseBtn->setText(tr("Start"));
    updateGravityInterval();
    refreshHud();
    if (m_canvas) {
        m_canvas->update();
    }
}

void TetrisWidget::pauseGame() {
    if (m_engine.gameOver) {
        return;
    }
    m_paused = !m_paused;
    if (m_paused) {
        m_timer.stop();
        m_pauseBtn->setText(tr("Resume"));
    } else {
        updateGravityInterval();
        m_timer.start();
        m_pauseBtn->setText(tr("Pause"));
        setFocus();
    }
    if (m_canvas) {
        m_canvas->update();
    }
}

void TetrisWidget::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_P) {
        pauseGame();
        event->accept();
        return;
    }

    if (m_paused || m_engine.gameOver) {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && m_engine.gameOver) {
            resetGame();
            pauseGame();
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
        return;
    }

    switch (event->key()) {
    case Qt::Key_Left:
    case Qt::Key_A:
        m_engine.tryMove(-1, 0);
        break;
    case Qt::Key_Right:
    case Qt::Key_D:
        m_engine.tryMove(1, 0);
        break;
    case Qt::Key_Down:
    case Qt::Key_S:
        if (m_engine.tryMove(0, 1)) {
            m_engine.score += 1;
        }
        break;
    case Qt::Key_Up:
    case Qt::Key_W:
    case Qt::Key_X:
        if (m_engine.tryRotateSRS(+1) && m_audio) {
            m_audio->play(QStringLiteral("click"));
        }
        break;
    case Qt::Key_Z:
        if (m_engine.tryRotateSRS(-1) && m_audio) {
            m_audio->play(QStringLiteral("click"));
        }
        break;
    case Qt::Key_Space: {
        const int prevLines = m_engine.linesCleared;
        m_engine.hardDrop();
        const int cleared = m_engine.linesCleared - prevLines;
        if (m_audio) {
            if (m_engine.gameOver) {
                m_audio->play(QStringLiteral("gameover"));
            } else if (cleared > 0) {
                m_audio->play(QStringLiteral("clear"));
            } else {
                m_audio->play(QStringLiteral("pickup"));
            }
        }
        updateGravityInterval();
        break;
    }
    default:
        QWidget::keyPressEvent(event);
        return;
    }

    if (m_engine.score > m_highScore) {
        m_highScore = m_engine.score;
    }
    if (m_statsRepo) {
        m_statsRepo->recordScore(QStringLiteral("tetris"), m_engine.score);
    }
    if (m_achievementRepo && m_engine.score >= 1000) {
        m_achievementRepo->unlock(QStringLiteral("tetris_1000"));
    }
    if (m_engine.gameOver) {
        m_timer.stop();
        m_pauseBtn->setText(tr("Play Again"));
    }

    refreshHud();
    if (m_canvas) {
        m_canvas->update();
    }
    event->accept();
}

void TetrisWidget::onGravityTick() {
    if (m_paused || m_engine.gameOver) {
        return;
    }

    if (!m_engine.tryMove(0, 1)) {
        const int cleared = m_engine.lockAndClearLines();
        if (m_audio) {
            if (m_engine.gameOver) {
                m_audio->play(QStringLiteral("gameover"));
            } else if (cleared > 0) {
                m_audio->play(QStringLiteral("clear"));
            } else {
                m_audio->play(QStringLiteral("click"));
            }
        }
        if (m_engine.score > m_highScore) {
            m_highScore = m_engine.score;
        }
        if (m_statsRepo) {
            m_statsRepo->recordScore(QStringLiteral("tetris"), m_engine.score);
        }
        if (m_achievementRepo && m_engine.score >= 1000) {
            m_achievementRepo->unlock(QStringLiteral("tetris_1000"));
        }
        if (m_engine.gameOver) {
            m_timer.stop();
            m_pauseBtn->setText(tr("Play Again"));
        } else if (cleared > 0) {
            updateGravityInterval();
        }
    }

    refreshHud();
    if (m_canvas) {
        m_canvas->update();
    }
}

void TetrisWidget::updateGravityInterval() {
    const int baseMs = std::max(100, 650 - (m_engine.level - 1) * 55);
    const double mult = (m_tuning.speedMultiplier > 0.1) ? m_tuning.speedMultiplier : 1.0;
    const int scaledMs = std::clamp(static_cast<int>(baseMs / mult), 70, 1000);
    m_timer.setInterval(scaledMs);
}

void TetrisWidget::refreshHud() {
    m_scoreLabel->setText(tr("Score: %1").arg(m_engine.score));
    m_linesLabel->setText(tr("Lines: %1").arg(m_engine.linesCleared));
    m_highScoreLabel->setText(tr("Best: %1").arg(m_highScore));
}

} // namespace moodboost
