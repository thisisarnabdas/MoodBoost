// SPDX-License-Identifier: GPL-3.0-or-later
#include "repositories/GratitudeRepository.h"

#include <cstdint>

namespace moodboost {

namespace {

GratitudeEntry readGratitudeRow(SQLite::Statement& q) {
    GratitudeEntry entry;
    entry.id = q.getColumn(0).getInt64();
    entry.prompt = QString::fromStdString(q.getColumn(1).getString());
    entry.response = QString::fromStdString(q.getColumn(2).getString());
    entry.reflection = q.getColumn(3).isNull() ? QString() : QString::fromStdString(q.getColumn(3).getString());
    entry.durationSec = q.getColumn(4).getInt();
    entry.createdAt = q.getColumn(5).getInt64();
    entry.tzOffsetMin = q.getColumn(6).getInt();
    return entry;
}

} // namespace

GratitudeRepository::GratitudeRepository(Database& db, QObject* parent)
    : QObject(parent)
    , m_db(db) {}

qint64 GratitudeRepository::insert(GratitudeEntry entry) {
    if (!m_db.isOpen()) {
        return 0;
    }

    if (entry.createdAt == 0) {
        entry.createdAt = currentUtcMs();
        entry.tzOffsetMin = currentTzOffsetMinutes();
    }

    SQLite::Statement q(
        m_db.handle(),
        "INSERT INTO gratitude_entries "
        "(prompt, response, reflection, duration_sec, created_at, tz_offset_min) "
        "VALUES (?, ?, ?, ?, ?, ?)");
    q.bind(1, entry.prompt.toStdString());
    q.bind(2, entry.response.toStdString());
    q.bind(3, entry.reflection.toStdString());
    q.bind(4, entry.durationSec);
    q.bind(5, static_cast<int64_t>(entry.createdAt));
    q.bind(6, entry.tzOffsetMin);
    q.exec();

    entry.id = m_db.handle().getLastInsertRowid();
    emit gratitudeEntriesChanged();
    return entry.id;
}

bool GratitudeRepository::saveReflection(qint64 id, const QString& reflection) {
    if (!m_db.isOpen()) {
        return false;
    }

    SQLite::Statement q(
        m_db.handle(),
        "UPDATE gratitude_entries SET reflection = ? WHERE id = ?");
    q.bind(1, reflection.toStdString());
    q.bind(2, static_cast<int64_t>(id));

    if (q.exec() > 0) {
        emit gratitudeEntriesChanged();
        return true;
    }
    return false;
}

bool GratitudeRepository::remove(qint64 id) {
    if (!m_db.isOpen()) {
        return false;
    }

    SQLite::Statement q(m_db.handle(), "DELETE FROM gratitude_entries WHERE id = ?");
    q.bind(1, static_cast<int64_t>(id));

    if (q.exec() > 0) {
        emit gratitudeEntriesChanged();
        return true;
    }
    return false;
}

std::optional<GratitudeEntry> GratitudeRepository::findById(qint64 id) const {
    if (!m_db.isOpen()) {
        return std::nullopt;
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT id, prompt, response, reflection, duration_sec, created_at, tz_offset_min "
        "FROM gratitude_entries WHERE id = ?");
    q.bind(1, static_cast<int64_t>(id));
    if (q.executeStep()) {
        return readGratitudeRow(q);
    }
    return std::nullopt;
}

QVector<GratitudeEntry> GratitudeRepository::fetchAll(int limit) const {
    if (!m_db.isOpen() || limit <= 0) {
        return {};
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT id, prompt, response, reflection, duration_sec, created_at, tz_offset_min "
        "FROM gratitude_entries ORDER BY created_at DESC, id DESC LIMIT ?");
    q.bind(1, limit);

    QVector<GratitudeEntry> result;
    while (q.executeStep()) {
        result.append(readGratitudeRow(q));
    }
    return result;
}

} // namespace moodboost
