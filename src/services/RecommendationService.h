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
    /// Maps latest `moodKey` to recommended wellness categories.
    static QStringList categoriesForMood(const QString& moodKey);

    /// Converts cached/favorited Internet Archive items into unified display items (offline fallback / favorites view).
    static QVector<UnifiedContentItem> buildCachedFeed(const ContentRepository& contentRepo,
                                                       const QString& categoryFilter = QStringLiteral("All"),
                                                       const QString& typeFilter = QStringLiteral("All"),
                                                       const QString& searchFilter = QString());
};

} // namespace moodboost
