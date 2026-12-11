// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Types.h"

#include <QAbstractListModel>
#include <QPixmap>
#include <QString>
#include <QVector>

namespace moodboost {

class ContentResultsModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        TitleRole,
        SummaryRole,
        CategoryRole,
        TypeRole,
        IsOnlineRole,
        IsSavedOfflineStubRole,
        IsFavoriteRole,
        DurationSecRole,
        ThumbnailRole,
        FullItemRole
    };

    explicit ContentResultsModel(QObject* parent = nullptr);

    void setItems(const QVector<UnifiedContentItem>& items);
    void clearForLock();

    void notifyThumbnailUpdated(const QString& identifier);
    void updateFavoriteState(const QString& idOrIdentifier, bool isFavorite);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

    std::optional<UnifiedContentItem> itemAt(int row) const;

    static QString pixmapCacheKey(const QString& identifier);

private:
    QVector<UnifiedContentItem> m_items;
};

} // namespace moodboost
