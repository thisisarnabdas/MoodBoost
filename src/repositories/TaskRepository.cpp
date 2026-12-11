// SPDX-License-Identifier: GPL-3.0-or-later
#include "repositories/TaskRepository.h"

#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cstdint>

namespace moodboost {

namespace {

TaskItem readTaskRow(SQLite::Statement& q) {
    TaskItem task;
    task.id = q.getColumn(0).getInt64();
    task.title = QString::fromStdString(q.getColumn(1).getString());
    task.notes = q.getColumn(2).isNull() ? QString() : QString::fromStdString(q.getColumn(2).getString());
    task.dueDate = q.getColumn(3).isNull() ? QString() : QString::fromStdString(q.getColumn(3).getString());
    task.priority = q.getColumn(4).getInt();
    task.tags = q.getColumn(5).isNull() ? QString() : QString::fromStdString(q.getColumn(5).getString());
    task.isCompleted = q.getColumn(6).getInt() != 0;
    task.sortOrder = q.getColumn(7).getInt();
    task.createdAt = q.getColumn(8).getInt64();
    task.updatedAt = q.getColumn(9).getInt64();
    if (!q.getColumn(10).isNull()) {
        task.completedAt = q.getColumn(10).getInt64();
    }
    return task;
}

} // namespace

TaskRepository::TaskRepository(Database& db, QObject* parent)
    : QObject(parent)
    , m_db(db) {}

QString TaskRepository::normalizeTags(const QString& rawTags) {
    static const QRegularExpression kSeparatorRe(QStringLiteral("[,\\s]+"));
    const QStringList tokens = rawTags.split(kSeparatorRe, Qt::SkipEmptyParts);

    QSet<QString> seen;
    QStringList normalized;
    normalized.reserve(tokens.size());

    for (const QString& raw : tokens) {
        QString tag = raw.trimmed().toLower();
        if (tag.isEmpty()) {
            continue;
        }
        if (!tag.startsWith(QLatin1Char('#'))) {
            tag.prepend(QLatin1Char('#'));
        }
        if (tag.size() <= 1) {
            continue;
        }
        if (!seen.contains(tag)) {
            seen.insert(tag);
            normalized.append(tag);
        }
    }
    return normalized.join(QLatin1Char(','));
}

qint64 TaskRepository::insert(TaskItem task) {
    if (!m_db.isOpen()) {
        return 0;
    }

    const qint64 now = currentUtcMs();
    task.tags = normalizeTags(task.tags);
    task.priority = std::clamp(task.priority, 0, 2);
    if (task.createdAt == 0) {
        task.createdAt = now;
    }
    if (task.updatedAt == 0) {
        task.updatedAt = now;
    }
    if (task.isCompleted && !task.completedAt.has_value()) {
        task.completedAt = now;
    } else if (!task.isCompleted) {
        task.completedAt = std::nullopt;
    }

    {
        SQLite::Statement maxQ(m_db.handle(), "SELECT COALESCE(MAX(sort_order), -1) + 1 FROM tasks");
        task.sortOrder = maxQ.executeStep() ? maxQ.getColumn(0).getInt() : 0;
    }

    SQLite::Statement q(
        m_db.handle(),
        "INSERT INTO tasks "
        "(title, notes, due_date, priority, tags, is_completed, sort_order, created_at, updated_at, completed_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    q.bind(1, task.title.toStdString());
    q.bind(2, task.notes.toStdString());
    q.bind(3, task.dueDate.toStdString());
    q.bind(4, task.priority);
    q.bind(5, task.tags.toStdString());
    q.bind(6, task.isCompleted ? 1 : 0);
    q.bind(7, task.sortOrder);
    q.bind(8, static_cast<int64_t>(task.createdAt));
    q.bind(9, static_cast<int64_t>(task.updatedAt));
    if (task.completedAt.has_value()) {
        q.bind(10, static_cast<int64_t>(*task.completedAt));
    } else {
        q.bind(10);
    }
    q.exec();

    task.id = m_db.handle().getLastInsertRowid();
    emit tasksChanged();
    return task.id;
}

bool TaskRepository::update(const TaskItem& task) {
    if (!m_db.isOpen() || task.id <= 0) {
        return false;
    }

    const qint64 now = currentUtcMs();
    const QString normalizedTags = normalizeTags(task.tags);
    const int clampedPriority = std::clamp(task.priority, 0, 2);

    std::optional<qint64> completedAt = task.completedAt;
    if (task.isCompleted && !completedAt.has_value()) {
        completedAt = now;
    } else if (!task.isCompleted) {
        completedAt = std::nullopt;
    }

    SQLite::Statement q(
        m_db.handle(),
        "UPDATE tasks SET title = ?, notes = ?, due_date = ?, priority = ?, tags = ?, "
        "is_completed = ?, updated_at = ?, completed_at = ? WHERE id = ?");
    q.bind(1, task.title.toStdString());
    q.bind(2, task.notes.toStdString());
    q.bind(3, task.dueDate.toStdString());
    q.bind(4, clampedPriority);
    q.bind(5, normalizedTags.toStdString());
    q.bind(6, task.isCompleted ? 1 : 0);
    q.bind(7, static_cast<int64_t>(now));
    if (completedAt.has_value()) {
        q.bind(8, static_cast<int64_t>(*completedAt));
    } else {
        q.bind(8);
    }
    q.bind(9, static_cast<int64_t>(task.id));

    if (q.exec() > 0) {
        emit tasksChanged();
        return true;
    }
    return false;
}

bool TaskRepository::setCompleted(qint64 id, bool completed) {
    if (!m_db.isOpen()) {
        return false;
    }

    const qint64 now = currentUtcMs();
    SQLite::Statement q(
        m_db.handle(),
        "UPDATE tasks SET is_completed = ?, updated_at = ?, completed_at = ? WHERE id = ?");
    q.bind(1, completed ? 1 : 0);
    q.bind(2, static_cast<int64_t>(now));
    if (completed) {
        q.bind(3, static_cast<int64_t>(now));
    } else {
        q.bind(3);
    }
    q.bind(4, static_cast<int64_t>(id));

    if (q.exec() > 0) {
        emit tasksChanged();
        return true;
    }
    return false;
}

bool TaskRepository::remove(qint64 id) {
    if (!m_db.isOpen()) {
        return false;
    }

    SQLite::Statement q(m_db.handle(), "DELETE FROM tasks WHERE id = ?");
    q.bind(1, static_cast<int64_t>(id));

    if (q.exec() > 0) {
        emit tasksChanged();
        return true;
    }
    return false;
}

bool TaskRepository::updateSortOrders(const QVector<qint64>& orderedIds) {
    if (!m_db.isOpen()) {
        return false;
    }

    const qint64 now = currentUtcMs();
    SQLite::Transaction tx(m_db.handle());
    SQLite::Statement q(
        m_db.handle(),
        "UPDATE tasks SET sort_order = ?, updated_at = ? WHERE id = ?");

    for (int i = 0; i < orderedIds.size(); ++i) {
        q.bind(1, i);
        q.bind(2, static_cast<int64_t>(now));
        q.bind(3, static_cast<int64_t>(orderedIds.at(i)));
        q.exec();
        q.reset();
    }
    tx.commit();

    emit tasksChanged();
    return true;
}

std::optional<TaskItem> TaskRepository::findById(qint64 id) const {
    if (!m_db.isOpen()) {
        return std::nullopt;
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT id, title, notes, due_date, priority, tags, is_completed, sort_order, "
        "created_at, updated_at, completed_at FROM tasks WHERE id = ?");
    q.bind(1, static_cast<int64_t>(id));
    if (q.executeStep()) {
        return readTaskRow(q);
    }
    return std::nullopt;
}

QVector<TaskItem> TaskRepository::fetchAll() const {
    if (!m_db.isOpen()) {
        return {};
    }

    SQLite::Statement q(
        m_db.handle(),
        "SELECT id, title, notes, due_date, priority, tags, is_completed, sort_order, "
        "created_at, updated_at, completed_at FROM tasks ORDER BY sort_order ASC, id ASC");

    QVector<TaskItem> result;
    while (q.executeStep()) {
        result.append(readTaskRow(q));
    }
    return result;
}

} // namespace moodboost
