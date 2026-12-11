// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Migrations.h"

namespace moodboost {

int Migrations::readUserVersion(SQLite::Database& db) {
    return db.execAndGet("PRAGMA user_version;").getInt();
}

bool Migrations::apply(SQLite::Database& db, QString* errorOut) {
    try {
        const int version = readUserVersion(db);
        if (version > kLatestVersion) {
            if (errorOut) {
                *errorOut = QStringLiteral("Database schema version (%1) is newer than this application supports (%2).")
                                .arg(version)
                                .arg(kLatestVersion);
            }
            return false;
        }

        if (version < 1) {
            SQLite::Transaction txn(db);
            db.exec(R"SQL(
                CREATE TABLE IF NOT EXISTS moods (
                  id            INTEGER PRIMARY KEY,
                  mood_key      TEXT    NOT NULL,
                  valence       INTEGER NOT NULL CHECK (valence BETWEEN -2 AND 2),
                  reflection    TEXT,
                  note          TEXT,
                  created_at    INTEGER NOT NULL,
                  tz_offset_min INTEGER NOT NULL
                );
                CREATE INDEX IF NOT EXISTS idx_moods_created ON moods(created_at DESC);
                CREATE INDEX IF NOT EXISTS idx_moods_key_created ON moods(mood_key, created_at DESC);

                CREATE TABLE IF NOT EXISTS tasks (
                  id           INTEGER PRIMARY KEY,
                  title        TEXT    NOT NULL,
                  notes        TEXT,
                  due_date     TEXT,
                  priority     INTEGER NOT NULL DEFAULT 1 CHECK (priority IN (0,1,2)),
                  tags         TEXT    NOT NULL DEFAULT '',
                  is_completed INTEGER NOT NULL DEFAULT 0,
                  sort_order   INTEGER NOT NULL,
                  created_at   INTEGER NOT NULL,
                  updated_at   INTEGER NOT NULL,
                  completed_at INTEGER
                );
                CREATE INDEX IF NOT EXISTS idx_tasks_status_due ON tasks(is_completed, due_date);
                CREATE INDEX IF NOT EXISTS idx_tasks_status_sort ON tasks(is_completed, sort_order);

                CREATE TABLE IF NOT EXISTS gratitude_entries (
                  id            INTEGER PRIMARY KEY,
                  prompt        TEXT    NOT NULL,
                  response      TEXT    NOT NULL,
                  reflection    TEXT,
                  duration_sec  INTEGER NOT NULL DEFAULT 0,
                  created_at    INTEGER NOT NULL,
                  tz_offset_min INTEGER NOT NULL
                );
                CREATE INDEX IF NOT EXISTS idx_gratitude_created ON gratitude_entries(created_at DESC);

                CREATE TABLE IF NOT EXISTS feedback (
                  id         INTEGER PRIMARY KEY,
                  type       TEXT    NOT NULL,
                  rating     INTEGER NOT NULL CHECK (rating BETWEEN 1 AND 5),
                  message    TEXT,
                  created_at INTEGER NOT NULL
                );

                CREATE TABLE IF NOT EXISTS cached_content (
                  identifier  TEXT PRIMARY KEY,
                  title       TEXT    NOT NULL,
                  description TEXT,
                  media_type  TEXT    NOT NULL CHECK (media_type IN ('texts','audio','movies')),
                  category    TEXT,
                  media_url   TEXT,
                  runtime_sec INTEGER,
                  license_url TEXT,
                  is_favorite INTEGER NOT NULL DEFAULT 0,
                  cached_at   INTEGER NOT NULL,
                  expires_at  INTEGER
                );
                CREATE INDEX IF NOT EXISTS idx_cached_content_fav_time
                  ON cached_content(is_favorite DESC, cached_at DESC);
                CREATE INDEX IF NOT EXISTS idx_cached_content_media_type
                  ON cached_content(media_type, is_favorite DESC, cached_at DESC);
                CREATE INDEX IF NOT EXISTS idx_cached_content_expires
                  ON cached_content(expires_at) WHERE is_favorite = 0 AND expires_at IS NOT NULL;

                CREATE TABLE IF NOT EXISTS content_history (
                  id          INTEGER PRIMARY KEY,
                  source      TEXT    NOT NULL DEFAULT 'ia' CHECK (source IN ('ia')),
                  content_ref TEXT    NOT NULL,
                  viewed_at   INTEGER NOT NULL
                );
                CREATE INDEX IF NOT EXISTS idx_history_source_viewed
                  ON content_history(source, viewed_at DESC);

                CREATE TABLE IF NOT EXISTS game_stats (
                  game_id       TEXT    NOT NULL,
                  variant       TEXT    NOT NULL DEFAULT '',
                  high_score    INTEGER NOT NULL DEFAULT 0,
                  best_time_ms  INTEGER,
                  wins          INTEGER NOT NULL DEFAULT 0,
                  losses        INTEGER NOT NULL DEFAULT 0,
                  draws         INTEGER NOT NULL DEFAULT 0,
                  progress_json TEXT,
                  updated_at    INTEGER NOT NULL,
                  PRIMARY KEY (game_id, variant)
                );

                CREATE TABLE IF NOT EXISTS achievements (
                  achievement_id TEXT PRIMARY KEY,
                  unlocked_at    INTEGER NOT NULL
                );

                CREATE TABLE IF NOT EXISTS ai_conversations (
                  id         INTEGER PRIMARY KEY,
                  title      TEXT    NOT NULL,
                  created_at INTEGER NOT NULL,
                  updated_at INTEGER NOT NULL
                );
                CREATE INDEX IF NOT EXISTS idx_ai_conv_updated ON ai_conversations(updated_at DESC);

                CREATE TABLE IF NOT EXISTS ai_messages (
                  id              INTEGER PRIMARY KEY,
                  conversation_id INTEGER NOT NULL REFERENCES ai_conversations(id) ON DELETE CASCADE,
                  role            TEXT    NOT NULL CHECK (role IN ('user','assistant')),
                  content         TEXT    NOT NULL,
                  created_at      INTEGER NOT NULL
                );
                CREATE INDEX IF NOT EXISTS idx_ai_messages_conv ON ai_messages(conversation_id, created_at);

                CREATE TABLE IF NOT EXISTS app_settings (
                  key   TEXT PRIMARY KEY,
                  value TEXT NOT NULL
                );

                PRAGMA user_version = 1;
            )SQL");
            txn.commit();
        }

        return true;
    } catch (const std::exception& ex) {
        if (errorOut) *errorOut = QString::fromUtf8(ex.what());
        return false;
    }
}

} // namespace moodboost
