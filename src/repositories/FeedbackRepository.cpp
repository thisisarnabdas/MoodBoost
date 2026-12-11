// SPDX-License-Identifier: GPL-3.0-or-later
#include "repositories/FeedbackRepository.h"

#include <QDateTime>
#include <QStringList>

#include <algorithm>
#include <cstdint>

namespace moodboost {

FeedbackRepository::FeedbackRepository(Database& db, QObject* parent)
    : QObject(parent)
    , m_db(db) {}

qint64 FeedbackRepository::insert(FeedbackEntry entry) {
    if (!m_db.isOpen()) {
        return 0;
    }

    if (entry.createdAt == 0) {
        entry.createdAt = currentUtcMs();
    }
    entry.rating = std::clamp(entry.rating, 1, 5);

    SQLite::Statement q(
        m_db.handle(),
        "INSERT INTO feedback (type, rating, message, created_at) VALUES (?, ?, ?, ?)");
    q.bind(1, entry.type.toStdString());
    q.bind(2, entry.rating);
    q.bind(3, entry.message.toStdString());
    q.bind(4, static_cast<int64_t>(entry.createdAt));
    q.exec();

    entry.id = m_db.handle().getLastInsertRowid();
    emit feedbackChanged();
    return entry.id;
}

bool FeedbackRepository::remove(qint64 id) {
    if (!m_db.isOpen()) {
        return false;
    }

    SQLite::Statement q(m_db.handle(), "DELETE FROM feedback WHERE id = ?");
    q.bind(1, static_cast<int64_t>(id));

    if (q.exec() > 0) {
        emit feedbackChanged();
        return true;
    }
    return false;
}

QVector<FeedbackEntry> FeedbackRepository::fetchAll() const {
    if (!m_db.isOpen()) {
        return {};
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT id, type, rating, message, created_at "
        "FROM feedback ORDER BY created_at DESC, id DESC");

    QVector<FeedbackEntry> result;
    while (q.executeStep()) {
        FeedbackEntry entry;
        entry.id = q.getColumn(0).getInt64();
        entry.type = QString::fromStdString(q.getColumn(1).getString());
        entry.rating = q.getColumn(2).getInt();
        entry.message = QString::fromStdString(q.getColumn(3).getString());
        entry.createdAt = q.getColumn(4).getInt64();
        result.append(entry);
    }
    return result;
}

QString FeedbackRepository::formatAsPlainText() const {
    const QVector<FeedbackEntry> entries = fetchAll();
    if (entries.isEmpty()) {
        return QStringLiteral("No feedback entries recorded.");
    }

    QStringList blocks;
    blocks.reserve(entries.size());
    for (const auto& entry : entries) {
        const QString ts = QDateTime::fromMSecsSinceEpoch(entry.createdAt).toString(Qt::ISODate);
        blocks.append(QStringLiteral("[%1] %2 (Rating: %3/5)\n%4")
                          .arg(ts, entry.type)
                          .arg(entry.rating)
                          .arg(entry.message));
    }
    return blocks.join(QStringLiteral("\n\n---\n\n"));
}

} // namespace moodboost
