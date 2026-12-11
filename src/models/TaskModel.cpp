// SPDX-License-Identifier: GPL-3.0-or-later
#include "models/TaskModel.h"

#include <QByteArray>
#include <QDate>

#include <algorithm>

namespace moodboost {

namespace {

constexpr const char* kTaskMimeType = "application/x-moodboost-task-id";

} // namespace

TaskModel::TaskModel(TaskRepository* repo, QObject* parent)
    : QAbstractListModel(parent) {
    setRepository(repo);
}

void TaskModel::setRepository(TaskRepository* repo) {
    if (m_repo == repo) {
        return;
    }

    if (m_repo) {
        disconnect(m_repo, nullptr, this, nullptr);
    }

    m_repo = repo;
    if (m_repo) {
        connect(m_repo, &TaskRepository::tasksChanged, this, &TaskModel::reload);
        reload();
    } else {
        clearForLock();
    }
}

void TaskModel::reload() {
    beginResetModel();
    m_tasks = m_repo ? m_repo->fetchAll() : QVector<TaskItem>{};
    endResetModel();
}

void TaskModel::clearForLock() {
    beginResetModel();
    m_tasks.clear();
    endResetModel();
}

void TaskModel::setDragReorderEnabled(bool enabled) {
    if (m_dragEnabled == enabled) {
        return;
    }
    m_dragEnabled = enabled;
    if (!m_tasks.isEmpty()) {
        emit dataChanged(index(0, 0), index(m_tasks.size() - 1, 0));
    }
}

int TaskModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return m_tasks.size();
}

QVariant TaskModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_tasks.size()) {
        return {};
    }

    const TaskItem& task = m_tasks.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case Qt::EditRole:
    case TitleRole:
        return task.title;
    case Qt::CheckStateRole:
        return task.isCompleted ? Qt::Checked : Qt::Unchecked;
    case Qt::ToolTipRole:
        return task.notes;
    case IdRole:
        return task.id;
    case NotesRole:
        return task.notes;
    case DueDateRole:
        return task.dueDate;
    case PriorityRole:
        return task.priority;
    case TagsRole:
        return task.tags;
    case IsCompletedRole:
        return task.isCompleted;
    case SortOrderRole:
        return task.sortOrder;
    case CreatedAtRole:
        return task.createdAt;
    case FullTaskRole:
        return QVariant::fromValue(task);
    default:
        return {};
    }
}

bool TaskModel::setData(const QModelIndex& index, const QVariant& value, int role) {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_tasks.size() || !m_repo) {
        return false;
    }

    const TaskItem current = m_tasks.at(index.row());
    if (role == Qt::CheckStateRole) {
        const bool completed = (value.toInt() == Qt::Checked);
        if (current.isCompleted == completed) {
            return false;
        }
        return m_repo->setCompleted(current.id, completed);
    }

    if (role == Qt::EditRole) {
        const QString newTitle = value.toString().trimmed();
        if (newTitle.isEmpty() || newTitle == current.title) {
            return false;
        }
        TaskItem updated = current;
        updated.title = newTitle;
        return m_repo->update(updated);
    }

    return false;
}

Qt::ItemFlags TaskModel::flags(const QModelIndex& index) const {
    if (!index.isValid()) {
        return m_dragEnabled ? Qt::ItemIsDropEnabled : Qt::NoItemFlags;
    }

    Qt::ItemFlags itemFlags = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable | Qt::ItemIsEditable;
    if (m_dragEnabled) {
        itemFlags |= Qt::ItemIsDragEnabled;
    }
    return itemFlags;
}

Qt::DropActions TaskModel::supportedDropActions() const {
    return Qt::MoveAction;
}

QStringList TaskModel::mimeTypes() const {
    return {QString::fromLatin1(kTaskMimeType)};
}

QMimeData* TaskModel::mimeData(const QModelIndexList& indexes) const {
    if (!m_dragEnabled || indexes.isEmpty()) {
        return nullptr;
    }

    for (const QModelIndex& idx : indexes) {
        if (idx.isValid() && idx.row() >= 0 && idx.row() < m_tasks.size()) {
            auto* mime = new QMimeData();
            mime->setData(QString::fromLatin1(kTaskMimeType), QByteArray::number(m_tasks.at(idx.row()).id));
            return mime;
        }
    }
    return nullptr;
}

bool TaskModel::dropMimeData(const QMimeData* data,
                             Qt::DropAction action,
                             int row,
                             int column,
                             const QModelIndex& parent) {
    Q_UNUSED(column);

    if (!m_dragEnabled || !m_repo || action == Qt::IgnoreAction || !data) {
        return false;
    }
    if (!data->hasFormat(QString::fromLatin1(kTaskMimeType))) {
        return false;
    }

    bool ok = false;
    const qint64 draggedId = data->data(QString::fromLatin1(kTaskMimeType)).toLongLong(&ok);
    if (!ok || draggedId <= 0) {
        return false;
    }

    int fromRow = -1;
    QVector<qint64> orderedIds;
    orderedIds.reserve(m_tasks.size());
    for (int i = 0; i < m_tasks.size(); ++i) {
        if (m_tasks.at(i).id == draggedId) {
            fromRow = i;
        } else {
            orderedIds.append(m_tasks.at(i).id);
        }
    }

    if (fromRow < 0) {
        return false;
    }

    int targetRow = row;
    if (targetRow < 0) {
        targetRow = parent.isValid() ? parent.row() : m_tasks.size();
    }
    targetRow = std::clamp(targetRow, 0, static_cast<int>(m_tasks.size()));
    if (targetRow > fromRow) {
        targetRow -= 1;
    }
    targetRow = std::clamp(targetRow, 0, static_cast<int>(orderedIds.size()));

    if (targetRow == fromRow) {
        return false;
    }

    orderedIds.insert(targetRow, draggedId);
    return m_repo->updateSortOrders(orderedIds);
}

std::optional<TaskItem> TaskModel::taskAt(int row) const {
    if (row < 0 || row >= m_tasks.size()) {
        return std::nullopt;
    }
    return m_tasks.at(row);
}

std::optional<TaskItem> TaskModel::taskById(qint64 id) const {
    for (const TaskItem& task : m_tasks) {
        if (task.id == id) {
            return task;
        }
    }
    return std::nullopt;
}

TaskFilterProxyModel::TaskFilterProxyModel(QObject* parent)
    : QSortFilterProxyModel(parent) {
    setDynamicSortFilter(true);
    sort(0, Qt::AscendingOrder);
}

void TaskFilterProxyModel::setViewFilter(ViewFilter view) {
    if (m_viewFilter == view) {
        return;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
    m_viewFilter = view;
    endFilterChange();
#else
    m_viewFilter = view;
    invalidateFilter();
#endif
    notifyReorderState();
}

void TaskFilterProxyModel::setSortMode(SortMode mode) {
    if (m_sortMode == mode) {
        return;
    }
    m_sortMode = mode;
    invalidate();
    sort(0, Qt::AscendingOrder);
    notifyReorderState();
}

void TaskFilterProxyModel::setSearchQuery(const QString& query) {
    if (m_searchQuery == query) {
        return;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
    m_searchQuery = query;
    endFilterChange();
#else
    m_searchQuery = query;
    invalidateFilter();
#endif
    notifyReorderState();
}

bool TaskFilterProxyModel::isManualReorderAllowed() const noexcept {
    return m_viewFilter == ViewFilter::InboxAll &&
           m_sortMode == SortMode::Manual &&
           m_searchQuery.trimmed().isEmpty();
}

void TaskFilterProxyModel::notifyReorderState() {
    emit manualReorderAllowedChanged(isManualReorderAllowed());
}

bool TaskFilterProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const {
    if (!sourceModel()) {
        return false;
    }

    const QModelIndex idx = sourceModel()->index(sourceRow, 0, sourceParent);
    if (!idx.isValid()) {
        return false;
    }

    const bool isCompleted = idx.data(TaskModel::IsCompletedRole).toBool();
    const QString dueDateStr = idx.data(TaskModel::DueDateRole).toString();
    const QDate today = QDate::currentDate();

    switch (m_viewFilter) {
    case ViewFilter::InboxAll:
        break;
    case ViewFilter::Today: {
        if (isCompleted || dueDateStr.isEmpty()) {
            return false;
        }
        const QDate due = QDate::fromString(dueDateStr, Qt::ISODate);
        if (!due.isValid() || due > today) {
            return false;
        }
        break;
    }
    case ViewFilter::Upcoming: {
        if (isCompleted || dueDateStr.isEmpty()) {
            return false;
        }
        const QDate due = QDate::fromString(dueDateStr, Qt::ISODate);
        if (!due.isValid() || due <= today) {
            return false;
        }
        break;
    }
    case ViewFilter::Completed:
        if (!isCompleted) {
            return false;
        }
        break;
    }

    const QString query = m_searchQuery.trimmed();
    if (!query.isEmpty()) {
        const QString title = idx.data(TaskModel::TitleRole).toString();
        const QString notes = idx.data(TaskModel::NotesRole).toString();
        const QString tags = idx.data(TaskModel::TagsRole).toString();
        if (!title.contains(query, Qt::CaseInsensitive) &&
            !notes.contains(query, Qt::CaseInsensitive) &&
            !tags.contains(query, Qt::CaseInsensitive)) {
            return false;
        }
    }

    return true;
}

bool TaskFilterProxyModel::lessThan(const QModelIndex& sourceLeft, const QModelIndex& sourceRight) const {
    const int leftSort = sourceLeft.data(TaskModel::SortOrderRole).toInt();
    const int rightSort = sourceRight.data(TaskModel::SortOrderRole).toInt();
    const qint64 leftId = sourceLeft.data(TaskModel::IdRole).toLongLong();
    const qint64 rightId = sourceRight.data(TaskModel::IdRole).toLongLong();

    auto manualLess = [&]() {
        if (leftSort != rightSort) {
            return leftSort < rightSort;
        }
        return leftId < rightId;
    };

    switch (m_sortMode) {
    case SortMode::Manual:
        return manualLess();

    case SortMode::DueDate: {
        const QDate leftDue = QDate::fromString(sourceLeft.data(TaskModel::DueDateRole).toString(), Qt::ISODate);
        const QDate rightDue = QDate::fromString(sourceRight.data(TaskModel::DueDateRole).toString(), Qt::ISODate);
        if (leftDue.isValid() != rightDue.isValid()) {
            return leftDue.isValid();
        }
        if (leftDue.isValid() && leftDue != rightDue) {
            return leftDue < rightDue;
        }
        const int leftPrio = sourceLeft.data(TaskModel::PriorityRole).toInt();
        const int rightPrio = sourceRight.data(TaskModel::PriorityRole).toInt();
        if (leftPrio != rightPrio) {
            return leftPrio > rightPrio;
        }
        return manualLess();
    }

    case SortMode::Priority: {
        const int leftPrio = sourceLeft.data(TaskModel::PriorityRole).toInt();
        const int rightPrio = sourceRight.data(TaskModel::PriorityRole).toInt();
        if (leftPrio != rightPrio) {
            return leftPrio > rightPrio;
        }
        const QDate leftDue = QDate::fromString(sourceLeft.data(TaskModel::DueDateRole).toString(), Qt::ISODate);
        const QDate rightDue = QDate::fromString(sourceRight.data(TaskModel::DueDateRole).toString(), Qt::ISODate);
        if (leftDue.isValid() != rightDue.isValid()) {
            return leftDue.isValid();
        }
        if (leftDue.isValid() && leftDue != rightDue) {
            return leftDue < rightDue;
        }
        return manualLess();
    }

    case SortMode::Created: {
        const qint64 leftCreated = sourceLeft.data(TaskModel::CreatedAtRole).toLongLong();
        const qint64 rightCreated = sourceRight.data(TaskModel::CreatedAtRole).toLongLong();
        if (leftCreated != rightCreated) {
            return leftCreated > rightCreated;
        }
        return leftId > rightId;
    }
    }

    return manualLess();
}

} // namespace moodboost
