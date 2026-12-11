// SPDX-License-Identifier: GPL-3.0-or-later
#include "repositories/MoodRepository.h"

#include <QDateTime>
#include <QTime>
#include <QTimeZone>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>
#include <set>

namespace moodboost {

namespace {

MoodEntry readMoodRow(SQLite::Statement& q) {
    MoodEntry entry;
    entry.id = q.getColumn(0).getInt64();
    entry.moodKey = QString::fromStdString(q.getColumn(1).getString());
    entry.valence = q.getColumn(2).getInt();
    entry.reflection = q.getColumn(3).isNull() ? QString() : QString::fromStdString(q.getColumn(3).getString());
    entry.note = q.getColumn(4).isNull() ? QString() : QString::fromStdString(q.getColumn(4).getString());
    entry.createdAt = q.getColumn(5).getInt64();
    entry.tzOffsetMin = q.getColumn(6).getInt();
    return entry;
}

} // namespace

MoodRepository::MoodRepository(Database& db, QObject* parent)
    : QObject(parent)
    , m_db(db) {}

qint64 MoodRepository::insert(MoodEntry entry) {
    if (!m_db.isOpen()) {
        return 0;
    }

    if (entry.createdAt == 0) {
        entry.createdAt = currentUtcMs();
        entry.tzOffsetMin = currentTzOffsetMinutes();
    }

    if (const auto def = findMoodDefinition(entry.moodKey)) {
        if (entry.valence == 0 && def->valence != 0) {
            entry.valence = def->valence;
        } else if (entry.valence < -2 || entry.valence > 2) {
            entry.valence = std::clamp(entry.valence, -2, 2);
        }
    } else {
        entry.valence = std::clamp(entry.valence, -2, 2);
    }

    SQLite::Statement q(
        m_db.handle(),
        "INSERT INTO moods (mood_key, valence, reflection, note, created_at, tz_offset_min) "
        "VALUES (?, ?, ?, ?, ?, ?)");
    q.bind(1, entry.moodKey.toStdString());
    q.bind(2, entry.valence);
    q.bind(3, entry.reflection.toStdString());
    q.bind(4, entry.note.toStdString());
    q.bind(5, static_cast<int64_t>(entry.createdAt));
    q.bind(6, entry.tzOffsetMin);
    q.exec();

    entry.id = m_db.handle().getLastInsertRowid();
    emit moodLogged(entry);
    emit moodsChanged();
    return entry.id;
}

bool MoodRepository::update(qint64 id, const QString& moodKey, int valence, const QString& note) {
    if (!m_db.isOpen()) {
        return false;
    }

    const int clampedValence = std::clamp(valence, -2, 2);
    SQLite::Statement q(
        m_db.handle(),
        "UPDATE moods SET mood_key = ?, valence = ?, note = ? WHERE id = ?");
    q.bind(1, moodKey.toStdString());
    q.bind(2, clampedValence);
    q.bind(3, note.toStdString());
    q.bind(4, static_cast<int64_t>(id));

    if (q.exec() > 0) {
        emit moodsChanged();
        return true;
    }
    return false;
}

bool MoodRepository::saveReflection(qint64 id, const QString& reflection) {
    if (!m_db.isOpen()) {
        return false;
    }

    SQLite::Statement q(
        m_db.handle(),
        "UPDATE moods SET reflection = ? WHERE id = ?");
    q.bind(1, reflection.toStdString());
    q.bind(2, static_cast<int64_t>(id));

    if (q.exec() > 0) {
        emit moodsChanged();
        return true;
    }
    return false;
}

bool MoodRepository::remove(qint64 id) {
    if (!m_db.isOpen()) {
        return false;
    }

    SQLite::Statement q(m_db.handle(), "DELETE FROM moods WHERE id = ?");
    q.bind(1, static_cast<int64_t>(id));

    if (q.exec() > 0) {
        emit moodsChanged();
        return true;
    }
    return false;
}

std::optional<MoodEntry> MoodRepository::findById(qint64 id) const {
    if (!m_db.isOpen()) {
        return std::nullopt;
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT id, mood_key, valence, reflection, note, created_at, tz_offset_min "
        "FROM moods WHERE id = ?");
    q.bind(1, static_cast<int64_t>(id));
    if (q.executeStep()) {
        return readMoodRow(q);
    }
    return std::nullopt;
}

std::optional<MoodEntry> MoodRepository::latest() const {
    if (!m_db.isOpen()) {
        return std::nullopt;
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT id, mood_key, valence, reflection, note, created_at, tz_offset_min "
        "FROM moods ORDER BY created_at DESC, id DESC LIMIT 1");
    if (q.executeStep()) {
        return readMoodRow(q);
    }
    return std::nullopt;
}

int MoodRepository::totalCount() const {
    if (!m_db.isOpen()) {
        return 0;
    }

    SQLite::Statement q(m_db.handle(), "SELECT COUNT(*) FROM moods");
    if (q.executeStep()) {
        return q.getColumn(0).getInt();
    }
    return 0;
}

QVector<MoodEntry> MoodRepository::fetchPage(int limit, int offset) const {
    if (!m_db.isOpen() || limit <= 0 || offset < 0) {
        return {};
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT id, mood_key, valence, reflection, note, created_at, tz_offset_min "
        "FROM moods ORDER BY created_at DESC, id DESC LIMIT ? OFFSET ?");
    q.bind(1, limit);
    q.bind(2, offset);

    QVector<MoodEntry> result;
    while (q.executeStep()) {
        result.append(readMoodRow(q));
    }
    return result;
}

QVector<MoodEntry> MoodRepository::fetchAll() const {
    if (!m_db.isOpen()) {
        return {};
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT id, mood_key, valence, reflection, note, created_at, tz_offset_min "
        "FROM moods ORDER BY created_at DESC, id DESC");

    QVector<MoodEntry> result;
    while (q.executeStep()) {
        result.append(readMoodRow(q));
    }
    return result;
}

QMap<QString, int> MoodRepository::distributionByMoodKey() const {
    if (!m_db.isOpen()) {
        return {};
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT mood_key, COUNT(*) FROM moods GROUP BY mood_key");

    QMap<QString, int> dist;
    while (q.executeStep()) {
        const QString key = QString::fromStdString(q.getColumn(0).getString());
        const int count = q.getColumn(1).getInt();
        dist.insert(key, count);
    }
    return dist;
}

QVector<DailyValencePoint> MoodRepository::dailyAverageValence(const QDate& endLocalDate, int days) const {
    if (!m_db.isOpen() || !endLocalDate.isValid() || days <= 0) {
        return {};
    }

    const QDate startDate = endLocalDate.addDays(-(days - 1));
    // Pad by +/- 2 days in UTC to cover any row timezone offset (-12h to +14h).
    const qint64 minUtcMs = QDateTime(startDate.addDays(-2), QTime(0, 0), QTimeZone::utc()).toMSecsSinceEpoch();
    const qint64 maxUtcMs = QDateTime(endLocalDate.addDays(2), QTime(23, 59, 59, 999), QTimeZone::utc()).toMSecsSinceEpoch();

    SQLite::Statement q(
        m_db.handle(),
        "SELECT valence, created_at, tz_offset_min FROM moods "
        "WHERE created_at >= ? AND created_at <= ?");
    q.bind(1, static_cast<int64_t>(minUtcMs));
    q.bind(2, static_cast<int64_t>(maxUtcMs));

    struct DayAccum {
        double sum = 0.0;
        int count = 0;
    };
    QMap<QDate, DayAccum> byDate;

    while (q.executeStep()) {
        const int valence = q.getColumn(0).getInt();
        const qint64 createdAt = q.getColumn(1).getInt64();
        const int tzOffsetMin = q.getColumn(2).getInt();
        const QDate localDate = utcMsToLocalDate(createdAt, tzOffsetMin);
        if (localDate >= startDate && localDate <= endLocalDate) {
            auto& acc = byDate[localDate];
            acc.sum += static_cast<double>(valence);
            acc.count += 1;
        }
    }

    QVector<DailyValencePoint> points;
    points.reserve(days);
    for (int i = 0; i < days; ++i) {
        const QDate d = startDate.addDays(i);
        DailyValencePoint pt;
        pt.date = d;
        const auto it = byDate.constFind(d);
        if (it != byDate.constEnd() && it->count > 0) {
            pt.hasEntries = true;
            pt.entryCount = it->count;
            pt.averageValence = it->sum / static_cast<double>(it->count);
        }
        points.append(pt);
    }
    return points;
}

QVector<QDate> MoodRepository::distinctLoggedLocalDatesAsc() const {
    if (!m_db.isOpen()) {
        return {};
    }

    SQLite::Statement q(m_db.handle(), "SELECT created_at, tz_offset_min FROM moods");
    std::set<QDate> uniqueDates;
    while (q.executeStep()) {
        const qint64 createdAt = q.getColumn(0).getInt64();
        const int tzOffsetMin = q.getColumn(1).getInt();
        const QDate localDate = utcMsToLocalDate(createdAt, tzOffsetMin);
        if (localDate.isValid()) {
            uniqueDates.insert(localDate);
        }
    }

    QVector<QDate> dates;
    dates.reserve(static_cast<int>(uniqueDates.size()));
    for (const QDate& d : uniqueDates) {
        dates.append(d);
    }
    return dates;
}

bool MoodRepository::hasThreeConsecutiveLowValenceLoggedDays(double threshold) const {
    if (!m_db.isOpen()) {
        return false;
    }

    SQLite::Statement q(m_db.handle(), "SELECT valence, created_at, tz_offset_min FROM moods");

    struct DayAccum {
        double sum = 0.0;
        int count = 0;
    };
    std::map<QDate, DayAccum> byDate;

    while (q.executeStep()) {
        const int valence = q.getColumn(0).getInt();
        const qint64 createdAt = q.getColumn(1).getInt64();
        const int tzOffsetMin = q.getColumn(2).getInt();
        const QDate localDate = utcMsToLocalDate(createdAt, tzOffsetMin);
        if (localDate.isValid()) {
            auto& acc = byDate[localDate];
            acc.sum += static_cast<double>(valence);
            acc.count += 1;
        }
    }

    if (byDate.size() < 3) {
        return false;
    }

    auto it = std::prev(byDate.end(), 3);
    const auto& [d0, a0] = *it++;
    const auto& [d1, a1] = *it++;
    const auto& [d2, a2] = *it;

    if (d0.daysTo(d1) != 1 || d1.daysTo(d2) != 1) {
        return false;
    }

    const double avg0 = a0.sum / static_cast<double>(a0.count);
    const double avg1 = a1.sum / static_cast<double>(a1.count);
    const double avg2 = a2.sum / static_cast<double>(a2.count);

    return avg0 <= threshold && avg1 <= threshold && avg2 <= threshold;
}

} // namespace moodboost
