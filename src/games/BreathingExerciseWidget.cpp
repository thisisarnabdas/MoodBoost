// SPDX-License-Identifier: GPL-3.0-or-later
#include "games/BreathingExerciseWidget.h"

#include <QColor>
#include <QEasingCurve>
#include <QHBoxLayout>
#include <QPainter>
#include <QRadialGradient>
#include <QVBoxLayout>
#include <algorithm>

namespace moodboost {

class BreathingCircleCanvas : public QWidget {
public:
    explicit BreathingCircleCanvas(QWidget* parent = nullptr)
        : QWidget(parent) {
        setMinimumSize(280, 280);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    QSize sizeHint() const override { return QSize(340, 340); }

    void setRadiusRatio(double ratio) {
        m_radiusRatio = std::clamp(ratio, 0.2, 1.0);
        update();
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QPointF center(width() / 2.0, height() / 2.0);
        const double maxRadius = std::max(40.0, (std::min(width(), height()) - 24.0) / 2.0);

        // Soft outer guide ring
        p.setPen(QPen(QColor(20, 184, 166, 65), 2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(center, maxRadius * 0.88, maxRadius * 0.88);

        // Breathing circle with soothing radial gradient
        const double radius = maxRadius * m_radiusRatio;
        QRadialGradient grad(center, radius);
        grad.setColorAt(0.0, QColor(153, 246, 228, 235));
        grad.setColorAt(0.65, QColor(45, 212, 191, 200));
        grad.setColorAt(1.0, QColor(13, 148, 136, 150));

        p.setPen(QPen(QColor(13, 148, 136, 180), 2));
        p.setBrush(grad);
        p.drawEllipse(center, radius, radius);
    }

private:
    double m_radiusRatio = 0.35;
};

BreathingExerciseWidget::BreathingExerciseWidget(GameAudio* audio, QWidget* parent)
    : QWidget(parent)
    , m_audio(audio) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    auto* topBar = new QHBoxLayout();
    auto* patLabel = new QLabel(tr("Pattern:"), this);
    m_patternCombo = new QComboBox(this);
    m_patternCombo->addItem(tr("Box (4-4-4-4)"), static_cast<int>(Pattern::Box_4_4_4_4));
    m_patternCombo->addItem(tr("Calm (4-7-8)"), static_cast<int>(Pattern::Calm_4_7_8));

    m_startStopBtn = new QPushButton(tr("Start Session"), this);
    m_startStopBtn->setProperty("primary", true);

    topBar->addWidget(patLabel);
    topBar->addWidget(m_patternCombo);
    topBar->addStretch();
    topBar->addWidget(m_startStopBtn);
    root->addLayout(topBar);

    m_phaseLabel = new QLabel(tr("Ready to breathe"), this);
    QFont pf = m_phaseLabel->font();
    pf.setPointSize(16);
    pf.setBold(true);
    m_phaseLabel->setFont(pf);
    m_phaseLabel->setAlignment(Qt::AlignCenter);

    m_countdownLabel = new QLabel(tr("--"), this);
    QFont cf = m_countdownLabel->font();
    cf.setPointSize(22);
    cf.setBold(true);
    m_countdownLabel->setFont(cf);
    m_countdownLabel->setAlignment(Qt::AlignCenter);

    root->addWidget(m_phaseLabel);
    root->addWidget(m_countdownLabel);

    m_canvas = new BreathingCircleCanvas(this);
    root->addWidget(m_canvas, 1);

    m_secondTimer.setInterval(1000);
    m_radiusAnim.setEasingCurve(QEasingCurve::InOutSine);

    connect(&m_secondTimer, &QTimer::timeout, this, &BreathingExerciseWidget::onSecondTick);
    connect(&m_radiusAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& val) {
        if (m_canvas) {
            m_canvas->setRadiusRatio(val.toDouble());
        }
    });

    connect(m_startStopBtn, &QPushButton::clicked, this, [this]() {
        if (m_running) {
            endSession();
        } else {
            startSession();
        }
    });

    connect(m_patternCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (m_running) {
            endSession();
        }
    });
}

void BreathingExerciseWidget::startSession() {
    m_running = true;
    m_completedCycles = 0;
    m_startStopBtn->setText(tr("End Session"));
    m_patternCombo->setEnabled(false);
    enterPhase(0);
    m_secondTimer.start();
}

void BreathingExerciseWidget::endSession() {
    m_running = false;
    m_secondTimer.stop();
    m_radiusAnim.stop();
    m_phaseIndex = 0;
    m_secondsRemaining = 0;
    m_startStopBtn->setText(tr("Start Session"));
    m_patternCombo->setEnabled(true);
    m_phaseLabel->setText(tr("Ready to breathe"));
    m_countdownLabel->setText(tr("--"));
    if (m_canvas) {
        m_canvas->setRadiusRatio(0.35);
    }
}

void BreathingExerciseWidget::onSecondTick() {
    if (!m_running) {
        return;
    }

    --m_secondsRemaining;
    if (m_secondsRemaining <= 0) {
        const auto phases = currentPhases();
        int nextIdx = m_phaseIndex + 1;
        if (nextIdx >= phases.size()) {
            nextIdx = 0;
            ++m_completedCycles;
        }
        enterPhase(nextIdx);
    } else {
        m_countdownLabel->setText(QString::number(m_secondsRemaining));
    }
}

void BreathingExerciseWidget::enterPhase(int phaseIdx) {
    const auto phases = currentPhases();
    if (phases.isEmpty()) {
        return;
    }
    m_phaseIndex = phaseIdx % phases.size();
    const PhaseSpec& spec = phases.at(m_phaseIndex);
    m_secondsRemaining = spec.seconds;

    m_phaseLabel->setText(spec.label);
    m_countdownLabel->setText(QString::number(m_secondsRemaining));

    m_radiusAnim.stop();
    m_radiusAnim.setDuration(spec.seconds * 1000);
    m_radiusAnim.setStartValue(spec.startRadiusRatio);
    m_radiusAnim.setEndValue(spec.endRadiusRatio);
    m_radiusAnim.start();

    if (m_audio) {
        m_audio->play(QStringLiteral("chime"));
    }
}

QVector<BreathingExerciseWidget::PhaseSpec> BreathingExerciseWidget::currentPhases() const {
    const auto pattern = static_cast<Pattern>(m_patternCombo->currentData().toInt());
    if (pattern == Pattern::Calm_4_7_8) {
        return {
            {tr("Inhale"), 4, 0.35, 0.88},
            {tr("Hold"),   7, 0.88, 0.88},
            {tr("Exhale"), 8, 0.88, 0.35}
        };
    }
    return {
        {tr("Inhale"), 4, 0.35, 0.88},
        {tr("Hold"),   4, 0.88, 0.88},
        {tr("Exhale"), 4, 0.88, 0.35},
        {tr("Hold"),   4, 0.35, 0.35}
    };
}

} // namespace moodboost
