// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Database.h"
#include "core/Types.h"

#include <QObject>
#include <QSet>
#include <QString>
#include <QVector>
#include <optional>

namespace moodboost {

class ContentRepository : public QObject {
    Q_OBJECT

public:
    explicit ContentRepository(Database& db, QObject* parent = nullptr);

    /// Loads read-only curated offline items from `:/content/library.json`.
    static QVector<LocalLibraryItem> loadLocalCuratedLibrary();

    /// Upserts an Internet Archive metadata record; sets `expires_at` = +30 days when `!isFavorite`, NULL when `isFavorite` (§4.6).
    bool upsertCachedContent(CachedContentItem item);
    bool setFavorite(const QString& identifier, bool favorite);
    bool isFavorite(const QString& identifier) const;
    std::optional<CachedContentItem> findCached(const QString& identifier) const;
    QVector<CachedContentItem> fetchAllCached(bool favoritesOnly = false) const;

    /// Purges expired (`expires_at <= nowUtcMs` and `is_favorite = 0`) rows.
    int purgeExpired(qint64 nowUtcMs = currentUtcMs());

    /// Records a view in `content_history` (`source`: "local" or "ia").
    void recordView(const QString& source, const QString& contentRef, qint64 viewedAtMs = currentUtcMs());

    /// Returns set of `content_ref` IDs viewed within the last `days` days (used for novelty filtering §4.6).
    QSet<QString> recentlyViewedRefs(const QString& source, int days = 7, qint64 nowUtcMs = currentUtcMs()) const;

signals:
    void contentCacheChanged();

private:
    Database& m_db;
};

} // namespace moodboost
