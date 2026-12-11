// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Types.h"
#include "repositories/ContentRepository.h"

#include <QString>
#include <QStringList>
#include <QVector>

namespace moodboost {

class RecommendationService {
public:
    /// Maps latest `moodKey` to recommended categories per §4.6 rule table.
    static QStringList categoriesForMood(const QString& moodKey);

    /// Ranks local curated items by category match -> favorites -> excludes items viewed in last 7 days for novelty (§4.6).
    static QVector<UnifiedContentItem> recommendLocalContent(const QString& latestMoodKey,
                                                             const QVector<LocalLibraryItem>& allLocal,
                                                             const ContentRepository& contentRepo);

    /// Converts local library + cached items into unified display items for filtering in LibraryWidget.
    static QVector<UnifiedContentItem> buildOfflineFeed(const QVector<LocalLibraryItem>& allLocal,
                                                        const ContentRepository& contentRepo,
                                                        const QString& categoryFilter = QStringLiteral("All"),
                                                        const QString& typeFilter = QStringLiteral("All"),
                                                        const QString& searchFilter = QString());
};

} // namespace moodboost
