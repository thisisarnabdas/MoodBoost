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

    /// Normalizes any Archive media type to `'texts'`, `'audio'`, or `'movies'`.
    static QString normalizeMediaType(const QString& rawMediaType);

    /// Upserts an Internet Archive metadata record; sets `expires_at` = +30 days when `!isFavorite`, NULL when `isFavorite`.
    bool upsertCachedContent(CachedContentItem item);

    /// Upserts multiple Internet Archive metadata records in a single SQLite transaction.
    bool upsertCachedBatch(QVector<CachedContentItem> items);

    bool setFavorite(const QString& identifier, bool favorite);
    bool isFavorite(const QString& identifier) const;
    std::optional<CachedContentItem> findCached(const QString& identifier) const;
    QVector<CachedContentItem> fetchAllCached(bool favoritesOnly = false) const;

    /// Purges expired (`expires_at <= nowUtcMs` and `is_favorite = 0`) rows.
    int purgeExpired(qint64 nowUtcMs = currentUtcMs());

    /// Records a view in `content_history` (`source`: "ia").
    void recordView(const QString& source, const QString& contentRef, qint64 viewedAtMs = currentUtcMs());

    /// Returns set of `content_ref` IDs viewed within the last `days` days.
    QSet<QString> recentlyViewedRefs(const QString& source, int days = 7, qint64 nowUtcMs = currentUtcMs()) const;

signals:
    void contentCacheChanged();

private:
    Database& m_db;
};

} // namespace moodboost
