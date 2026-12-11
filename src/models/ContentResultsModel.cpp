// SPDX-License-Identifier: GPL-3.0-or-later
#include "models/ContentResultsModel.h"

#include "services/ArchiveService.h"

#include <QPixmapCache>

namespace moodboost {

ContentResultsModel::ContentResultsModel(QObject* parent)
    : QAbstractListModel(parent) {}

void ContentResultsModel::setItems(const QVector<UnifiedContentItem>& items) {
    beginResetModel();
    m_items = items;
    endResetModel();
}

void ContentResultsModel::clearForLock() {
    beginResetModel();
    m_items.clear();
    endResetModel();
}

void ContentResultsModel::notifyThumbnailUpdated(const QString& identifier) {
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).idOrIdentifier == identifier) {
            const QModelIndex idx = index(i, 0);
            emit dataChanged(idx, idx, {ThumbnailRole, Qt::DecorationRole});
        }
    }
}

void ContentResultsModel::updateFavoriteState(const QString& idOrIdentifier, bool isFavorite) {
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).idOrIdentifier == idOrIdentifier) {
            m_items[i].isFavorite = isFavorite;
            const QModelIndex idx = index(i, 0);
            emit dataChanged(idx, idx, {Qt::DisplayRole, IsFavoriteRole, FullItemRole});
        }
    }
}

int ContentResultsModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return m_items.size();
}

QVariant ContentResultsModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size()) {
        return {};
    }

    const UnifiedContentItem& item = m_items.at(index.row());
    switch (role) {
    case Qt::DisplayRole: {
        const QString star = item.isFavorite ? QStringLiteral("★ ") : QString();
        if (!item.type.isEmpty()) {
            return QStringLiteral("%1[%2] %3").arg(star, item.type, item.title);
        }
        return QStringLiteral("%1%2").arg(star, item.title);
    }
    case TitleRole:
        return item.title;
    case Qt::ToolTipRole:
    case SummaryRole:
        return item.summaryOrDescription;
    case IdRole:
        return item.idOrIdentifier;
    case CategoryRole:
        return item.category;
    case TypeRole:
        return item.type;
    case IsOnlineRole:
        return item.isOnline;
    case IsSavedOfflineStubRole:
        return item.isSavedOfflineStub;
    case IsFavoriteRole:
        return item.isFavorite;
    case DurationSecRole:
        return item.durationOrReadingSec;
    case ThumbnailRole: {
        QPixmap px;
        if (QPixmapCache::find(pixmapCacheKey(item.idOrIdentifier), &px)) {
            return px;
        }
        return {};
    }
    case Qt::DecorationRole: {
        QPixmap px;
        if (QPixmapCache::find(pixmapCacheKey(item.idOrIdentifier), &px)) {
            return px;
        }
        return ArchiveService::placeholderThumbnail(item.mediaType, 56);
    }
    case FullItemRole:
        return QVariant::fromValue(item);
    default:
        return {};
    }
}

std::optional<UnifiedContentItem> ContentResultsModel::itemAt(int row) const {
    if (row < 0 || row >= m_items.size()) {
        return std::nullopt;
    }
    return m_items.at(row);
}

QString ContentResultsModel::pixmapCacheKey(const QString& identifier) {
    return QStringLiteral("ia_thumb_%1").arg(identifier);
}

} // namespace moodboost
