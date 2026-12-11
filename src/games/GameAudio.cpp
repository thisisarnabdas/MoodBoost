// SPDX-License-Identifier: GPL-3.0-or-later
#include "games/GameAudio.h"

#include <QStringList>
#include <QUrl>

namespace moodboost {

GameAudio::GameAudio(QObject* parent)
    : QObject(parent) {
    const QStringList soundNames = {
        QStringLiteral("click"),
        QStringLiteral("pickup"),
        QStringLiteral("clear"),
        QStringLiteral("win"),
        QStringLiteral("gameover"),
        QStringLiteral("chime")
    };

    for (const QString& name : soundNames) {
        auto* effect = new QSoundEffect(this);
        effect->setSource(QUrl(QStringLiteral("qrc:/sounds/%1.wav").arg(name)));
        effect->setLoopCount(1);
        effect->setVolume(0.4f);
        m_effects.insert(name, effect);
    }
}

void GameAudio::play(const QString& soundName) {
    if (m_muted) {
        return;
    }
    auto it = m_effects.constFind(soundName);
    if (it == m_effects.constEnd()) {
        auto* effect = new QSoundEffect(this);
        effect->setSource(QUrl(QStringLiteral("qrc:/sounds/%1.wav").arg(soundName)));
        effect->setLoopCount(1);
        effect->setVolume(0.4f);
        it = m_effects.insert(soundName, effect);
    }
    QSoundEffect* effect = it.value();
    if (effect && effect->status() != QSoundEffect::Error) {
        effect->play();
    }
}

} // namespace moodboost
