// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/RecommendationService.h"

namespace moodboost {

namespace {

QString displayTypeForMediaType(const QString& mediaType) {
    const QString mt = mediaType.trimmed().toLower();
    if (mt == QLatin1String("movies")) {
        return QStringLiteral("Video");
    }
    if (mt == QLatin1String("texts")) {
        return QStringLiteral("Book / Text");
    }
    return QStringLiteral("Audio");
}

UnifiedContentItem cachedItemToUnified(const CachedContentItem& cached) {
    UnifiedContentItem item;
    item.isOnline = true;
    item.isSavedOfflineStub = true;
    item.idOrIdentifier = cached.identifier;
    item.title = cached.title;
    item.summaryOrDescription = cached.description;
    item.category = cached.category;
    item.type = displayTypeForMediaType(cached.mediaType);
    item.mediaType = cached.mediaType;
    item.resourceOrMediaUrl = cached.mediaUrl;
    item.licenseUrl = cached.licenseUrl;
    item.durationOrReadingSec = cached.runtimeSec.value_or(0);
    item.isFavorite = cached.isFavorite;
    return item;
}

} // namespace

QStringList RecommendationService::categoriesForMood(const QString& moodKey) {
    const QString key = moodKey.trimmed().toLower();
    if (key == QLatin1String("anxious") || key == QLatin1String("stressed")) {
        return {QStringLiteral("Anxiety"), QStringLiteral("Stress Relief")};
    }
    if (key == QLatin1String("sad") || key == QLatin1String("lonely")) {
        return {QStringLiteral("Motivation"), QStringLiteral("Mindfulness")};
    }
    if (key == QLatin1String("angry")) {
        return {QStringLiteral("Stress Relief")};
    }
    if (key == QLatin1String("tired") || key == QLatin1String("bored")) {
        return {QStringLiteral("Motivation")};
    }
    return {QStringLiteral("Mindfulness"), QStringLiteral("Motivation")};
}

QVector<UnifiedContentItem> RecommendationService::buildCachedFeed(const ContentRepository& contentRepo,
                                                                   const QString& categoryFilter,
                                                                   const QString& typeFilter,
                                                                   const QString& searchFilter) {
    const QString catFilter = categoryFilter.trimmed();
    const QString typFilter = typeFilter.trimmed();
    const QString query = searchFilter.trimmed();

    const bool filterByCategory = !catFilter.isEmpty() && catFilter.compare(QStringLiteral("All"), Qt::CaseInsensitive) != 0;
    const bool filterByType = !typFilter.isEmpty() && typFilter.compare(QStringLiteral("All"), Qt::CaseInsensitive) != 0;
    const bool filterByQuery = !query.isEmpty();

    auto matchesType = [&](const UnifiedContentItem& item) -> bool {
        if (!filterByType) {
            return true;
        }
        const QString tf = typFilter.toLower();
        const QString mt = item.mediaType.toLower();
        if (tf.contains(QLatin1String("book")) || tf.contains(QLatin1String("text")) || tf.contains(QLatin1String("quote"))) {
            return mt == QLatin1String("texts");
        }
        if (tf.contains(QLatin1String("video")) || tf.contains(QLatin1String("movie"))) {
            return mt == QLatin1String("movies");
        }
        if (tf.contains(QLatin1String("audio")) || tf.contains(QLatin1String("song")) || tf.contains(QLatin1String("speech"))) {
            return mt == QLatin1String("audio");
        }
        return item.type.compare(typFilter, Qt::CaseInsensitive) == 0;
    };

    const QVector<CachedContentItem> cachedItems = contentRepo.fetchAllCached(false);
    QVector<UnifiedContentItem> feed;
    feed.reserve(cachedItems.size());

    for (const CachedContentItem& cached : cachedItems) {
        UnifiedContentItem unified = cachedItemToUnified(cached);
        if (filterByCategory && unified.category.compare(catFilter, Qt::CaseInsensitive) != 0) {
            continue;
        }
        if (!matchesType(unified)) {
            continue;
        }
        if (filterByQuery) {
            const bool inTitle = unified.title.contains(query, Qt::CaseInsensitive);
            const bool inSummary = unified.summaryOrDescription.contains(query, Qt::CaseInsensitive);
            const bool inCategory = unified.category.contains(query, Qt::CaseInsensitive);
            if (!inTitle && !inSummary && !inCategory) {
                continue;
            }
        }
        feed.append(std::move(unified));
    }
    return feed;
}

} // namespace moodboost
