// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Types.h"
#include "repositories/TaskRepository.h"

#include <QAbstractListModel>
#include <QMimeData>
#include <QSortFilterProxyModel>
#include <QString>
#include <QVector>

namespace moodboost {

class TaskModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        TitleRole,
        NotesRole,
        DueDateRole,
        PriorityRole,
        TagsRole,
        IsCompletedRole,
        SortOrderRole,
        CreatedAtRole,
        FullTaskRole
    };

    explicit TaskModel(TaskRepository* repo = nullptr, QObject* parent = nullptr);

    void setRepository(TaskRepository* repo);
    void reload();
    void clearForLock();

    void setDragReorderEnabled(bool enabled);
    bool isDragReorderEnabled() const noexcept { return m_dragEnabled; }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;

    Qt::DropActions supportedDropActions() const override;
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;
    bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) override;

    std::optional<TaskItem> taskAt(int row) const;
    std::optional<TaskItem> taskById(qint64 id) const;

private:
    TaskRepository* m_repo = nullptr;
    QVector<TaskItem> m_tasks;
    bool m_dragEnabled = true;
};

class TaskFilterProxyModel : public QSortFilterProxyModel {
    Q_OBJECT

public:
    enum class ViewFilter {
        InboxAll,
        Today,
        Upcoming,
        Completed
    };

    enum class SortMode {
        Manual,
        DueDate,
        Priority,
        Created
    };

    explicit TaskFilterProxyModel(QObject* parent = nullptr);

    void setViewFilter(ViewFilter view);
    ViewFilter viewFilter() const noexcept { return m_viewFilter; }

    void setSortMode(SortMode mode);
    SortMode sortMode() const noexcept { return m_sortMode; }

    void setSearchQuery(const QString& query);
    QString searchQuery() const { return m_searchQuery; }

    /// Per §4.8: Drag-and-drop reordering is enabled ONLY in Inbox/All with Manual sort and an empty search.
    bool isManualReorderAllowed() const noexcept;

signals:
    void manualReorderAllowedChanged(bool allowed);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;
    bool lessThan(const QModelIndex& sourceLeft, const QModelIndex& sourceRight) const override;

private:
    void notifyReorderState();

    ViewFilter m_viewFilter = ViewFilter::InboxAll;
    SortMode m_sortMode = SortMode::Manual;
    QString m_searchQuery;
};

} // namespace moodboost
