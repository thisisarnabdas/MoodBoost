// SPDX-License-Identifier: GPL-3.0-or-later
#include "repositories/GameStatsRepository.h"

#include <algorithm>
#include <cstdint>

namespace moodboost {

namespace {

GameStatRecord readStatRow(SQLite::Statement& q) {
    GameStatRecord rec;
    rec.gameId = QString::fromStdString(q.getColumn(0).getString());
    rec.variant = QString::fromStdString(q.getColumn(1).getString());
    rec.highScore = q.getColumn(2).getInt();
    if (!q.getColumn(3).isNull()) {
        rec.bestTimeMs = q.getColumn(3).getInt64();
    }
    rec.wins = q.getColumn(4).getInt();
    rec.losses = q.getColumn(5).getInt();
    rec.draws = q.getColumn(6).getInt();
    rec.progressJson = q.getColumn(7).isNull() ? QString() : QString::fromStdString(q.getColumn(7).getString());
    rec.updatedAt = q.getColumn(8).getInt64();
    return rec;
}

void writeUpsert(Database& db, const GameStatRecord& record, qint64 updatedAtMs) {
    SQLite::Statement q(
        db.handle(),
        "INSERT INTO game_stats "
        "(game_id, variant, high_score, best_time_ms, wins, losses, draws, progress_json, updated_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(game_id, variant) DO UPDATE SET "
        "high_score = excluded.high_score, "
        "best_time_ms = excluded.best_time_ms, "
        "wins = excluded.wins, "
        "losses = excluded.losses, "
        "draws = excluded.draws, "
        "progress_json = excluded.progress_json, "
        "updated_at = excluded.updated_at");

    q.bind(1, record.gameId.toStdString());
    q.bind(2, record.variant.toStdString());
    q.bind(3, record.highScore);
    if (record.bestTimeMs.has_value()) {
        q.bind(4, static_cast<int64_t>(*record.bestTimeMs));
    } else {
        q.bind(4);
    }
    q.bind(5, record.wins);
    q.bind(6, record.losses);
    q.bind(7, record.draws);
    q.bind(8, record.progressJson.toStdString());
    q.bind(9, static_cast<int64_t>(updatedAtMs));
    q.exec();
}

} // namespace

GameStatsRepository::GameStatsRepository(Database& db, QObject* parent)
    : QObject(parent)
    , m_db(db) {}

GameStatRecord GameStatsRepository::getOrDefault(const QString& gameId, const QString& variant) const {
    GameStatRecord rec;
    rec.gameId = gameId;
    rec.variant = variant;

    if (!m_db.isOpen() || gameId.isEmpty()) {
        return rec;
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT game_id, variant, high_score, best_time_ms, wins, losses, draws, progress_json, updated_at "
        "FROM game_stats WHERE game_id = ? AND variant = ?");
    q.bind(1, gameId.toStdString());
    q.bind(2, variant.toStdString());
    if (q.executeStep()) {
        return readStatRow(q);
    }
    return rec;
}

bool GameStatsRepository::upsert(const GameStatRecord& record) {
    if (!m_db.isOpen() || record.gameId.isEmpty()) {
        return false;
    }

    const qint64 now = record.updatedAt != 0 ? record.updatedAt : currentUtcMs();
    writeUpsert(m_db, record, now);
    emit gameStatsChanged();
    return true;
}

bool GameStatsRepository::recordScore(const QString& gameId, int score, const QString& variant) {
    if (!m_db.isOpen() || gameId.isEmpty()) {
        return false;
    }

    SQLite::Transaction tx(m_db.handle());
    GameStatRecord rec = getOrDefault(gameId, variant);
    rec.highScore = std::max(rec.highScore, score);
    const qint64 now = currentUtcMs();
    writeUpsert(m_db, rec, now);
    tx.commit();

    emit gameStatsChanged();
    return true;
}

bool GameStatsRepository::recordCompletionTime(const QString& gameId, qint64 elapsedMs, const QString& variant) {
    if (!m_db.isOpen() || gameId.isEmpty() || elapsedMs < 0) {
        return false;
    }

    SQLite::Transaction tx(m_db.handle());
    GameStatRecord rec = getOrDefault(gameId, variant);
    if (!rec.bestTimeMs.has_value() || elapsedMs < *rec.bestTimeMs) {
        rec.bestTimeMs = elapsedMs;
    }
    const qint64 now = currentUtcMs();
    writeUpsert(m_db, rec, now);
    tx.commit();

    emit gameStatsChanged();
    return true;
}

bool GameStatsRepository::recordMatchOutcome(const QString& gameId, int outcome, const QString& variant) {
    if (!m_db.isOpen() || gameId.isEmpty()) {
        return false;
    }

    SQLite::Transaction tx(m_db.handle());
    GameStatRecord rec = getOrDefault(gameId, variant);
    if (outcome > 0) {
        rec.wins += 1;
    } else if (outcome < 0) {
        rec.losses += 1;
    } else {
        rec.draws += 1;
    }
    const qint64 now = currentUtcMs();
    writeUpsert(m_db, rec, now);
    tx.commit();

    emit gameStatsChanged();
    return true;
}

QVector<GameStatRecord> GameStatsRepository::fetchAll() const {
    if (!m_db.isOpen()) {
        return {};
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT game_id, variant, high_score, best_time_ms, wins, losses, draws, progress_json, updated_at "
        "FROM game_stats ORDER BY game_id ASC, variant ASC");

    QVector<GameStatRecord> result;
    while (q.executeStep()) {
        result.append(readStatRow(q));
    }
    return result;
}

} // namespace moodboost
