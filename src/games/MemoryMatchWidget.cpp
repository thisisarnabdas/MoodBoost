// SPDX-License-Identifier: GPL-3.0-or-later
#include "games/MemoryMatchWidget.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QRandomGenerator>
#include <QVBoxLayout>
#include <algorithm>
#include <random>

namespace moodboost {

MemoryMatchWidget::MemoryMatchWidget(GameStatsRepository* statsRepo,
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
    m_infoLabel = new QLabel(this);
    m_bestLabel = new QLabel(this);
    auto* resetBtn = new QPushButton(tr("New Game"), this);
    resetBtn->setProperty("primary", true);

    QFont f = m_infoLabel->font();
    f.setBold(true);
    m_infoLabel->setFont(f);
    m_bestLabel->setFont(f);

    topBar->addWidget(m_infoLabel);
    topBar->addSpacing(16);
    topBar->addWidget(m_bestLabel);
    topBar->addStretch();
    topBar->addWidget(resetBtn);
    root->addLayout(topBar);

    auto* gridWrapper = new QHBoxLayout();
    gridWrapper->addStretch();
    auto* grid = new QGridLayout();
    grid->setSpacing(10);

    m_cards.reserve(16);
    for (int i = 0; i < 16; ++i) {
        auto* btn = new QPushButton(QStringLiteral("?"), this);
        btn->setFixedSize(84, 84);
        QFont cf = btn->font();
        cf.setPointSize(24);
        btn->setFont(cf);
        m_cards.push_back(btn);
        grid->addWidget(btn, i / 4, i % 4);
        connect(btn, &QPushButton::clicked, this, [this, i]() { onCardClicked(i); });
    }
    gridWrapper->addLayout(grid);
    gridWrapper->addStretch();
    root->addLayout(gridWrapper, 1);

    connect(&m_uiTimer, &QTimer::timeout, this, &MemoryMatchWidget::updateHeader);
    connect(resetBtn, &QPushButton::clicked, this, [this]() {
        if (m_audio) {
            m_audio->play(QStringLiteral("click"));
        }
        resetGame();
    });

    resetGame();
}

void MemoryMatchWidget::resetGame() {
    m_uiTimer.stop();
    m_elapsed.invalidate();

    m_symbols = {
        QStringLiteral("🌿"), QStringLiteral("🌿"),
        QStringLiteral("🌸"), QStringLiteral("🌸"),
        QStringLiteral("🌊"), QStringLiteral("🌊"),
        QStringLiteral("☀️"), QStringLiteral("☀️"),
        QStringLiteral("🌙"), QStringLiteral("🌙"),
        QStringLiteral("⭐"), QStringLiteral("⭐"),
        QStringLiteral("🦋"), QStringLiteral("🦋"),
        QStringLiteral("🕊️"), QStringLiteral("🕊️")
    };

    std::mt19937 rng(QRandomGenerator::global()->generate());
    std::shuffle(m_symbols.begin(), m_symbols.end(), rng);

    m_matched.fill(false, 16);
    m_firstPick = -1;
    m_secondPick = -1;
    m_attempts = 0;
    m_pairsFound = 0;
    m_locked = false;

    for (int i = 0; i < 16; ++i) {
        m_cards[i]->setText(QStringLiteral("?"));
        m_cards[i]->setEnabled(true);
    }

    updateHeader();
}

void MemoryMatchWidget::onCardClicked(int index) {
    if (m_locked || index < 0 || index >= 16 || m_matched[index] || index == m_firstPick) {
        return;
    }

    if (!m_elapsed.isValid()) {
        m_elapsed.start();
        m_uiTimer.start(250);
    }

    m_cards[index]->setText(m_symbols[index]);
    if (m_audio) {
        m_audio->play(QStringLiteral("click"));
    }

    if (m_firstPick == -1) {
        m_firstPick = index;
        return;
    }

    m_secondPick = index;
    ++m_attempts;

    if (m_symbols[m_firstPick] == m_symbols[m_secondPick]) {
        m_matched[m_firstPick] = true;
        m_matched[m_secondPick] = true;
        m_cards[m_firstPick]->setEnabled(false);
        m_cards[m_secondPick]->setEnabled(false);
        m_firstPick = -1;
        m_secondPick = -1;
        ++m_pairsFound;

        if (m_pairsFound == 8) {
            m_uiTimer.stop();
            const qint64 elapsedMs = m_elapsed.elapsed();
            if (m_audio) {
                m_audio->play(QStringLiteral("win"));
            }
            if (m_statsRepo) {
                m_statsRepo->recordCompletionTime(QStringLiteral("memory"), elapsedMs);
            }
            if (elapsedMs < 45000 && m_achievementRepo) {
                m_achievementRepo->unlock(QStringLiteral("memory_fast"));
            }
        } else if (m_audio) {
            m_audio->play(QStringLiteral("pickup"));
        }
        updateHeader();
    } else {
        m_locked = true;
        const int first = m_firstPick;
        const int second = m_secondPick;
        QTimer::singleShot(700, this, [this, first, second]() {
            if (!m_matched[first]) {
                m_cards[first]->setText(QStringLiteral("?"));
            }
            if (!m_matched[second]) {
                m_cards[second]->setText(QStringLiteral("?"));
            }
            m_firstPick = -1;
            m_secondPick = -1;
            m_locked = false;
        });
        updateHeader();
    }
}

void MemoryMatchWidget::updateHeader() {
    const int sec = m_elapsed.isValid() ? static_cast<int>(m_elapsed.elapsed() / 1000) : 0;
    const QString timeStr = QStringLiteral("%1:%2")
                                .arg(sec / 60, 2, 10, QLatin1Char('0'))
                                .arg(sec % 60, 2, 10, QLatin1Char('0'));
    m_infoLabel->setText(tr("Pairs: %1/8  ·  Attempts: %2  ·  Time: %3")
                             .arg(m_pairsFound)
                             .arg(m_attempts)
                             .arg(timeStr));

    if (m_statsRepo) {
        const auto rec = m_statsRepo->getOrDefault(QStringLiteral("memory"));
        if (rec.bestTimeMs.has_value()) {
            const double bestSec = static_cast<double>(*rec.bestTimeMs) / 1000.0;
            m_bestLabel->setText(tr("Best: %1 s").arg(bestSec, 0, 'f', 1));
        } else {
            m_bestLabel->setText(tr("Best: --"));
        }
    }
}

} // namespace moodboost
