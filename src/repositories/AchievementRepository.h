// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Database.h"
#include "core/Types.h"

#include <QObject>
#include <QString>
#include <QVector>

namespace moodboost {

struct AchievementDefinition {
    QString id;
    QString title;
    QString description;
    QString badgeEmoji;
};

class AchievementRepository : public QObject {
    Q_OBJECT

public:
    explicit AchievementRepository(Database& db, QObject* parent = nullptr);

    static const QVector<AchievementDefinition>& allDefinitions();
    static AchievementDefinition definitionFor(const QString& id);

    /// Unlocks `achievementId` if not already unlocked; returns true iff newly unlocked and emits `achievementUnlocked`.
    bool unlock(const QString& achievementId, qint64 unlockedAtMs = currentUtcMs());
    bool isUnlocked(const QString& achievementId) const;

    QVector<AchievementRecord> fetchUnlockedDesc() const;

signals:
    void achievementUnlocked(const QString& achievementId);

private:
    Database& m_db;
};

} // namespace moodboost
