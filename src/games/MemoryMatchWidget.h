// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "games/GameAudio.h"
#include "repositories/AchievementRepository.h"
#include "repositories/GameStatsRepository.h"

#include <QElapsedTimer>
#include <QLabel>
#include <QPushButton>
#include <QString>
#include <QTimer>
#include <QVector>
#include <QWidget>

namespace moodboost {

class MemoryMatchWidget : public QWidget {
    Q_OBJECT

public:
    explicit MemoryMatchWidget(GameStatsRepository* statsRepo,
                               AchievementRepository* achievementRepo,
                               GameAudio* audio,
                               QWidget* parent = nullptr);

    void resetGame();

private:
    void onCardClicked(int index);
    void updateHeader();

    GameStatsRepository* m_statsRepo = nullptr;
    AchievementRepository* m_achievementRepo = nullptr;
    GameAudio* m_audio = nullptr;

    QVector<QString> m_symbols;
    QVector<bool> m_matched;
    QVector<QPushButton*> m_cards;
    int m_firstPick = -1;
    int m_secondPick = -1;
    int m_attempts = 0;
    int m_pairsFound = 0;
    bool m_locked = false;

    QElapsedTimer m_elapsed;
    QTimer m_uiTimer;
    QLabel* m_infoLabel = nullptr;
    QLabel* m_bestLabel = nullptr;
};

} // namespace moodboost
