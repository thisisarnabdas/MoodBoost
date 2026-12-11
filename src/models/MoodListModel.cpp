// SPDX-License-Identifier: GPL-3.0-or-later
#include "models/MoodListModel.h"

#include <QIcon>

namespace moodboost {

MoodListModel::MoodListModel(MoodRepository* repo, QObject* parent)
    : QAbstractListModel(parent) {
    setRepository(repo);
}

void MoodListModel::setRepository(MoodRepository* repo) {
    if (m_repo == repo) {
        return;
    }

    if (m_repo) {
        disconnect(m_repo, nullptr, this, nullptr);
    }

    m_repo = repo;
    if (m_repo) {
        connect(m_repo, &MoodRepository::moodsChanged, this, &MoodListModel::reload);
        reload();
    } else {
        clearForLock();
    }
}

void MoodListModel::reload() {
    beginResetModel();
    m_items.clear();
    m_totalCount = 0;

    if (m_repo) {
        m_totalCount = m_repo->totalCount();
        if (m_totalCount > 0) {
            m_items = m_repo->fetchPage(kPageSize, 0);
        }
    }
    endResetModel();
}

void MoodListModel::clearForLock() {
    beginResetModel();
    m_items.clear();
    m_totalCount = 0;
    endResetModel();
}

int MoodListModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return m_items.size();
}

QVariant MoodListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size()) {
        return {};
    }

    const MoodEntry& entry = m_items.at(index.row());
    const auto def = findMoodDefinition(entry.moodKey);
    const QString label = def ? def->label : entry.moodKey;
    const QString emoji = def ? def->emoji : QString();
    const QString iconPath = def ? def->iconPath : QStringLiteral(":/icons/moods/neutral.svg");
    const QString localDtStr = entry.localDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));

    switch (role) {
    case Qt::DisplayRole:
        if (entry.note.trimmed().isEmpty()) {
            return QStringLiteral("%1  (%2)").arg(label, localDtStr);
        }
        return QStringLiteral("%1  (%2)\n%3").arg(label, localDtStr, entry.note.trimmed());
    case Qt::DecorationRole:
        return QIcon(iconPath);
    case Qt::ToolTipRole:
        return entry.note.trimmed().isEmpty() ? localDtStr : entry.note;
    case IdRole:
        return entry.id;
    case MoodKeyRole:
        return entry.moodKey;
    case LabelRole:
        return label;
    case EmojiRole:
        return emoji;
    case ValenceRole:
        return entry.valence;
    case NoteRole:
        return entry.note;
    case ReflectionRole:
        return entry.reflection;
    case CreatedAtRole:
        return entry.createdAt;
    case LocalDateTimeStringRole:
        return localDtStr;
    case FullEntryRole:
        return QVariant::fromValue(entry);
    default:
        return {};
    }
}

bool MoodListModel::canFetchMore(const QModelIndex& parent) const {
    if (parent.isValid() || !m_repo) {
        return false;
    }
    return m_items.size() < m_totalCount;
}

void MoodListModel::fetchMore(const QModelIndex& parent) {
    if (parent.isValid() || !m_repo) {
        return;
    }

    const int remaining = m_totalCount - m_items.size();
    if (remaining <= 0) {
        return;
    }

    const QVector<MoodEntry> nextPage = m_repo->fetchPage(kPageSize, m_items.size());
    if (nextPage.isEmpty()) {
        m_totalCount = m_items.size();
        return;
    }

    const int first = m_items.size();
    const int last = first + nextPage.size() - 1;
    beginInsertRows(QModelIndex(), first, last);
    m_items.append(nextPage);
    endInsertRows();
}

std::optional<MoodEntry> MoodListModel::entryAt(int row) const {
    if (row < 0 || row >= m_items.size()) {
        return std::nullopt;
    }
    return m_items.at(row);
}

} // namespace moodboost
