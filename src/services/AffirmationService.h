// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDate>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>

namespace moodboost {

class AIService;

class AffirmationService : public QObject {
    Q_OBJECT

public:
    explicit AffirmationService(QObject* parent = nullptr);

    /// Maps a mood key (`happy`, `anxious`, etc.) to its affirmation group (`positive`, `grounding`, etc.).
    static QString groupForMoodKey(const QString& moodKey);

    /// Deterministic daily selection from curated local list (`:/content/affirmations.json`) using mood + date seed (§4.2).
    QString dailyCuratedAffirmation(const QString& latestMoodKey, const QDate& date = QDate::currentDate()) const;

    /// Picks another curated affirmation from the same mood group.
    QString refreshCuratedAffirmation(const QString& latestMoodKey);

    /// Requests an affirmation: uses AIService (10s timeout) if `aiEnabled && aiService` is ready, falling back to curated list (§4.2).
    void requestAffirmation(const QString& latestMoodKey, bool preferAi, AIService* aiService);

    int totalLoadedCount() const;

signals:
    void affirmationReady(const QString& text, bool fromAi);

private:
    void loadFromResource();

    QMap<QString, QStringList> m_byGroup;
    int m_refreshCounter = 0;
};

} // namespace moodboost
