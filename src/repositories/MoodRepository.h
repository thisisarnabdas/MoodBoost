// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Database.h"
#include "core/Types.h"

#include <QDate>
#include <QMap>
#include <QObject>
#include <QString>
#include <QVector>
#include <optional>

namespace moodboost {

class MoodRepository : public QObject {
    Q_OBJECT

public:
    explicit MoodRepository(Database& db, QObject* parent = nullptr);

    /// Inserts a mood entry (copies valence from MoodDefinition if not overridden, sets UTC ms & tz_offset_min if 0).
    /// Emits `moodLogged` and `moodsChanged`.
    qint64 insert(MoodEntry entry);

    /// Updates mood_key, valence, and note of an existing entry. Emits `moodsChanged`.
    bool update(qint64 id, const QString& moodKey, int valence, const QString& note);

    /// Saves or clears an AI reflection on an existing entry (§4.12). Emits `moodsChanged`.
    bool saveReflection(qint64 id, const QString& reflection);

    /// Deletes an entry by id. Emits `moodsChanged`.
    bool remove(qint64 id);

    std::optional<MoodEntry> findById(qint64 id) const;
    std::optional<MoodEntry> latest() const;

    int totalCount() const;
    QVector<MoodEntry> fetchPage(int limit, int offset) const;
    QVector<MoodEntry> fetchAll() const;

    /// Distribution counts keyed by `mood_key` for `MoodPieChartWidget`.
    QMap<QString, int> distributionByMoodKey() const;

    /// Daily average valence points for the last `days` local calendar days ending at `endLocalDate` (§4.5).
    QVector<DailyValencePoint> dailyAverageValence(const QDate& endLocalDate, int days = 7) const;

    /// Returns ordered distinct local calendar dates (ascending) that have >= 1 logged mood entry.
    /// Uses each row's stored `created_at + tz_offset_min` (§4.4).
    QVector<QDate> distinctLoggedLocalDatesAsc() const;

    /// Checks gentle check-in trigger (§4.10): daily average valence <= -1.5 on 3 consecutive logged days (most recent 3 logged days).
    bool hasThreeConsecutiveLowValenceLoggedDays(double threshold = -1.5) const;

signals:
    void moodLogged(const moodboost::MoodEntry& entry);
    void moodsChanged();

private:
    Database& m_db;
};

} // namespace moodboost
