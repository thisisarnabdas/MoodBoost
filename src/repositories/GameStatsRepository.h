// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Database.h"
#include "core/Types.h"

#include <QObject>
#include <QString>
#include <QVector>
#include <optional>

namespace moodboost {

class GameStatsRepository : public QObject {
    Q_OBJECT

public:
    explicit GameStatsRepository(Database& db, QObject* parent = nullptr);

    GameStatRecord getOrDefault(const QString& gameId, const QString& variant = QString()) const;
    bool upsert(const GameStatRecord& record);

    /// Convenience helpers that update high score / best time / win-loss-draw atomically.
    bool recordScore(const QString& gameId, int score, const QString& variant = QString());
    bool recordCompletionTime(const QString& gameId, qint64 elapsedMs, const QString& variant = QString());
    bool recordMatchOutcome(const QString& gameId, int outcome /* 1=win, 0=draw, -1=loss */, const QString& variant = QString());

    QVector<GameStatRecord> fetchAll() const;

signals:
    void gameStatsChanged();

private:
    Database& m_db;
};

} // namespace moodboost
