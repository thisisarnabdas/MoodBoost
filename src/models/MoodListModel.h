// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Types.h"
#include "repositories/MoodRepository.h"

#include <QAbstractListModel>
#include <QVector>

namespace moodboost {

class MoodListModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        MoodKeyRole,
        LabelRole,
        EmojiRole,
        ValenceRole,
        NoteRole,
        ReflectionRole,
        CreatedAtRole,
        LocalDateTimeStringRole,
        FullEntryRole
    };

    explicit MoodListModel(MoodRepository* repo = nullptr, QObject* parent = nullptr);

    void setRepository(MoodRepository* repo);
    void reload();
    void clearForLock();

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    bool canFetchMore(const QModelIndex& parent) const override;
    void fetchMore(const QModelIndex& parent) override;

    std::optional<MoodEntry> entryAt(int row) const;

private:
    static constexpr int kPageSize = 30;

    MoodRepository* m_repo = nullptr;
    QVector<MoodEntry> m_items;
    int m_totalCount = 0;
};

} // namespace moodboost
