// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Database.h"
#include "core/Types.h"

#include <QObject>
#include <QString>
#include <QVector>

namespace moodboost {

class FeedbackRepository : public QObject {
    Q_OBJECT

public:
    explicit FeedbackRepository(Database& db, QObject* parent = nullptr);

    qint64 insert(FeedbackEntry entry);
    bool remove(qint64 id);
    QVector<FeedbackEntry> fetchAll() const;

    /// Formats feedback entries as human-readable plaintext for user-initiated export or mailto body (§4.9).
    QString formatAsPlainText() const;

signals:
    void feedbackChanged();

private:
    Database& m_db;
};

} // namespace moodboost
