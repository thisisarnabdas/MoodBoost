// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Database.h"
#include "core/Types.h"

#include <QObject>
#include <QString>
#include <QVector>
#include <optional>

namespace moodboost {

class GratitudeRepository : public QObject {
    Q_OBJECT

public:
    explicit GratitudeRepository(Database& db, QObject* parent = nullptr);

    qint64 insert(GratitudeEntry entry);
    bool saveReflection(qint64 id, const QString& reflection);
    bool remove(qint64 id);

    std::optional<GratitudeEntry> findById(qint64 id) const;
    QVector<GratitudeEntry> fetchAll(int limit = 200) const;

signals:
    void gratitudeEntriesChanged();

private:
    Database& m_db;
};

} // namespace moodboost
