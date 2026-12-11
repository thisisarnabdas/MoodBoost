// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "games/GameAudio.h"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

namespace moodboost {

class BreathingCircleCanvas;

class BreathingExerciseWidget : public QWidget {
    Q_OBJECT

public:
    enum class Pattern {
        Box_4_4_4_4, // Inhale 4s, Hold 4s, Exhale 4s, Hold 4s (§4.7)
        Calm_4_7_8   // Inhale 4s, Hold 7s, Exhale 8s (§4.7)
    };

    explicit BreathingExerciseWidget(GameAudio* audio, QWidget* parent = nullptr);

    void startSession();
    void endSession();

private slots:
    void onSecondTick();

private:
    struct PhaseSpec {
        QString label;
        int seconds = 4;
        double startRadiusRatio = 0.35;
        double endRadiusRatio = 0.88;
    };

    void enterPhase(int phaseIdx);
    QVector<PhaseSpec> currentPhases() const;

    GameAudio* m_audio = nullptr;
    QComboBox* m_patternCombo = nullptr;
    QLabel* m_phaseLabel = nullptr;
    QLabel* m_countdownLabel = nullptr;
    QPushButton* m_startStopBtn = nullptr;
    BreathingCircleCanvas* m_canvas = nullptr;

    QTimer m_secondTimer;
    QVariantAnimation m_radiusAnim;
    int m_phaseIndex = 0;
    int m_secondsRemaining = 0;
    int m_completedCycles = 0;
    bool m_running = false;
};

} // namespace moodboost
