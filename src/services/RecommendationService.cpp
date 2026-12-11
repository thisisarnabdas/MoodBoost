// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/RecommendationService.h"

#include <algorithm>
#include <limits>

namespace moodboost {

namespace {

UnifiedContentItem localItemToUnified(const LocalLibraryItem& local, bool isFavorite) {
    UnifiedContentItem item;
    item.isOnline = false;
    item.isSavedOfflineStub = false;
    item.idOrIdentifier = local.id;
    item.title = local.title;
    item.summaryOrDescription = local.summary;
    item.category = local.category;
    item.type = local.type;
    item.mediaType = QString();
    item.resourceOrMediaUrl = local.filePath;
    item.licenseUrl = QString();
    item.durationOrReadingSec = qMax(0, local.readingTimeMin) * 60;
    item.isFavorite = isFavorite;
    return item;
}

UnifiedContentItem cachedItemToUnified(const CachedContentItem& cached) {
    UnifiedContentItem item;
    item.isOnline = false;
    item.isSavedOfflineStub = true;
    item.idOrIdentifier = cached.identifier;
    item.title = cached.title;
    item.summaryOrDescription = cached.description;
    item.category = cached.category;
    item.type = (cached.mediaType.compare(QStringLiteral("movies"), Qt::CaseInsensitive) == 0)
                    ? QStringLiteral("Video")
                    : QStringLiteral("Audio");
    item.mediaType = cached.mediaType;
    item.resourceOrMediaUrl = cached.mediaUrl;
    item.licenseUrl = cached.licenseUrl;
    item.durationOrReadingSec = cached.runtimeSec.value_or(0);
    item.isFavorite = cached.isFavorite;
    return item;
}

int categoryMatchRank(const QString& itemCategory, const QStringList& preferredCategories) {
    for (int i = 0; i < preferredCategories.size(); ++i) {
        if (itemCategory.compare(preferredCategories[i], Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    return std::numeric_limits<int>::max();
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
    // happy, calm, grateful, excited, neutral, and default fallback
    return {QStringLiteral("Mindfulness"), QStringLiteral("Motivation")};
}

QVector<UnifiedContentItem> RecommendationService::recommendLocalContent(const QString& latestMoodKey,
                                                                         const QVector<LocalLibraryItem>& allLocal,
                                                                         const ContentRepository& contentRepo) {
    if (allLocal.isEmpty()) {
        return {};
    }

    const QStringList preferredCategories = categoriesForMood(latestMoodKey);
    const QSet<QString> recentRefs = contentRepo.recentlyViewedRefs(QStringLiteral("local"), 7);

    QVector<LocalLibraryItem> candidates;
    candidates.reserve(allLocal.size());
    for (const LocalLibraryItem& item : allLocal) {
        if (!recentRefs.contains(item.id)) {
            candidates.append(item);
        }
    }

    // Fall back to including recently viewed items if excluding them leaves 0 items.
    if (candidates.isEmpty()) {
        candidates = allLocal;
    }

    QVector<UnifiedContentItem> result;
    result.reserve(candidates.size());
    for (const LocalLibraryItem& local : candidates) {
        result.append(localItemToUnified(local, contentRepo.isFavorite(local.id)));
    }

    std::stable_sort(result.begin(), result.end(),
                     [&preferredCategories](const UnifiedContentItem& a, const UnifiedContentItem& b) {
                         const int rankA = categoryMatchRank(a.category, preferredCategories);
                         const int rankB = categoryMatchRank(b.category, preferredCategories);
                         if (rankA != rankB) {
                             return rankA < rankB;
                         }
                         if (a.isFavorite != b.isFavorite) {
                             return a.isFavorite && !b.isFavorite;
                         }
                         return false;
                     });

    return result;
}

QVector<UnifiedContentItem> RecommendationService::buildOfflineFeed(const QVector<LocalLibraryItem>& allLocal,
                                                                    const ContentRepository& contentRepo,
                                                                    const QString& categoryFilter,
                                                                    const QString& typeFilter,
                                                                    const QString& searchFilter) {
    const QString catFilter = categoryFilter.trimmed();
    const QString typFilter = typeFilter.trimmed();
    const QString query = searchFilter.trimmed();

    const bool filterByCategory = !catFilter.isEmpty() && catFilter.compare(QStringLiteral("All"), Qt::CaseInsensitive) != 0;
    const bool filterByType = !typFilter.isEmpty() && typFilter.compare(QStringLiteral("All"), Qt::CaseInsensitive) != 0;
    const bool filterByQuery = !query.isEmpty();

    auto matchesFilters = [&](const UnifiedContentItem& item) -> bool {
        if (filterByCategory && item.category.compare(catFilter, Qt::CaseInsensitive) != 0) {
            return false;
        }
        if (filterByType && item.type.compare(typFilter, Qt::CaseInsensitive) != 0) {
            return false;
        }
        if (filterByQuery) {
            const bool inTitle = item.title.contains(query, Qt::CaseInsensitive);
            const bool inSummary = item.summaryOrDescription.contains(query, Qt::CaseInsensitive);
            const bool inCategory = item.category.contains(query, Qt::CaseInsensitive);
            if (!inTitle && !inSummary && !inCategory) {
                return false;
            }
        }
        return true;
    };

    QVector<UnifiedContentItem> feed;
    const QVector<CachedContentItem> cachedItems = contentRepo.fetchAllCached(false);
    feed.reserve(allLocal.size() + cachedItems.size());

    for (const LocalLibraryItem& local : allLocal) {
        UnifiedContentItem unified = localItemToUnified(local, contentRepo.isFavorite(local.id));
        if (matchesFilters(unified)) {
            feed.append(std::move(unified));
        }
    }

    for (const CachedContentItem& cached : cachedItems) {
        UnifiedContentItem unified = cachedItemToUnified(cached);
        if (matchesFilters(unified)) {
            feed.append(std::move(unified));
        }
    }

    return feed;
}

} // namespace moodboost
