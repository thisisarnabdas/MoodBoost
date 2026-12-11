// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QMap>
#include <QObject>
#include <QSoundEffect>
#include <QString>

namespace moodboost {

class GameAudio : public QObject {
    Q_OBJECT

public:
    explicit GameAudio(QObject* parent = nullptr);

    void setMuted(bool muted) noexcept { m_muted = muted; }
    bool isMuted() const noexcept { return m_muted; }

    /// Plays a 16-bit PCM WAV from `:/sounds/<name>.wav` via QSoundEffect (§4.7).
    void play(const QString& soundName);

private:
    bool m_muted = false;
    QMap<QString, QSoundEffect*> m_effects;
};

struct GameMoodTuning {
    double speedMultiplier = 1.0; // -20% (0.80) for anxious/stressed, +15% (1.15) for bored (§4.7)
    bool calmPalette = false;
};

inline GameMoodTuning computeGameMoodTuning(const QString& latestMoodKey, bool tuningEnabled) {
    GameMoodTuning t;
    if (!tuningEnabled) {
        return t;
    }
    if (latestMoodKey == QStringLiteral("anxious") || latestMoodKey == QStringLiteral("stressed")) {
        t.speedMultiplier = 0.80;
        t.calmPalette = true;
    } else if (latestMoodKey == QStringLiteral("bored")) {
        t.speedMultiplier = 1.15;
    }
    return t;
}

} // namespace moodboost
