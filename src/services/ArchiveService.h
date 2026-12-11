// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Types.h"

#include <QByteArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPixmap>
#include <QQueue>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QVector>
#include <functional>

namespace moodboost {

struct ArchiveSearchPage {
    int numFound = 0;
    int start = 0;
    QVector<CachedContentItem> items;
};

struct ArchiveResolvedMedia {
    QString identifier;
    QString fileName;
    QString format;
    QUrl downloadUrl;
};

class ArchiveService : public QObject {
    Q_OBJECT

public:
    explicit ArchiveService(QObject* parent = nullptr);
    ~ArchiveService() override;

    /// Strips Lucene special characters (`+ - && || ! ( ) { } [ ] ^ " ~ * ? : \ /`).
    static QString sanitizeLuceneTerms(const QString& rawInput);

    /// Curated safe query terms for each Internet Archive wellness category.
    static QString fixedQueryForCategory(const QString& category);

    /// Mood-tailored Internet Archive query (books, quotes, motivational speeches, music/songs, calming media).
    static QString queryForMood(const QString& moodKey);

    /// Builds `https://archive.org/advancedsearch.php` URL supporting `texts`, `audio`, `movies`, or all three.
    static QUrl buildSearchUrl(const QString& sanitizedTerms,
                               int page = 1,
                               int rows = 24,
                               const QString& mediaTypeFilter = QString());

    /// Parses `advancedsearch.php?output=json` payload (exposed static for Qt Test fixtures).
    static bool parseSearchResponse(const QByteArray& jsonBytes, ArchiveSearchPage& outPage, QString* errorOut = nullptr);

    /// Parses `/metadata/{identifier}` JSON and selects best non-private playable audio/video file.
    static bool resolvePlayableMediaFromMetadata(const QString& identifier,
                                                 const QString& preferredMediaType,
                                                 const QByteArray& metadataJson,
                                                 ArchiveResolvedMedia& outMedia,
                                                 QString* errorOut = nullptr);

    /// Parses `/metadata/{identifier}` JSON and selects best non-private readable text/book file (`.txt`, `DjVuTXT`).
    static bool resolveReadableTextFromMetadata(const QString& identifier,
                                                const QByteArray& metadataJson,
                                                ArchiveResolvedMedia& outTextFile,
                                                QString* errorOut = nullptr);

    static QUrl buildThumbnailUrl(const QString& identifier);

    /// Renders a uniform rounded square thumbnail (cover-cropped) or fallback icon for `texts`/`audio`/`movies`.
    static QPixmap formatThumbnailPixmap(const QPixmap& source, int size = 56);
    static QPixmap placeholderThumbnail(const QString& mediaType, int size = 56);

    /// Executes an asynchronous Library search across Internet Archive (`texts`, `audio`, `movies`).
    void search(const QString& userOrCategoryTerms,
                const QString& categoryTag,
                int page = 1,
                const QString& mediaTypeFilter = QString());

    /// Fetches automatic mood-based suggestions (books, quotes, songs, speeches, videos) for HomeWidget.
    void fetchMoodSuggestions(const QString& moodKey, int rows = 8);

    /// Resolves playable `/download/{id}/{file}` URL via `/metadata/{id}` for audio/video items.
    void resolveMediaUrl(const QString& identifier, const QString& mediaType);

    /// Fetches readable text excerpt via `/metadata/{id}` -> `/download/{id}/{file}` for `texts` (books/quotes) items.
    void fetchReadableText(const QString& identifier);

    /// Downloads thumbnail into `QPixmapCache` only (never written to disk).
    void requestThumbnail(const QString& identifier);

    /// Aborts all active and queued network requests immediately (called during vault lock).
    void abortAll();

signals:
    void searchFinished(const moodboost::ArchiveSearchPage& page, const QString& categoryTag);
    void searchFailed(const QString& errorMessage);
    void moodSuggestionsReady(const moodboost::ArchiveSearchPage& page, const QString& moodKey);
    void moodSuggestionsFailed(const QString& errorMessage);
    void mediaResolved(const moodboost::ArchiveResolvedMedia& resolved);
    void mediaResolveFailed(const QString& identifier, const QString& errorMessage);
    void textContentReady(const QString& identifier, const QString& excerptText, const QUrl& sourceUrl);
    void textContentFailed(const QString& identifier, const QString& errorMessage);
    void thumbnailReady(const QString& identifier);

private:
    struct PendingRequest {
        QUrl url;
        std::function<void(QNetworkReply*)> handler;
    };

    void enqueueGet(const QUrl& url, std::function<void(QNetworkReply*)> onFinished);
    void pumpQueue();

    static constexpr int kMaxConcurrentRequests = 4;
    static constexpr int kTransferTimeoutMs = 15000;

    QNetworkAccessManager m_nam;
    QQueue<PendingRequest> m_queue;
    QSet<QNetworkReply*> m_inFlight;
    QSet<QString> m_inFlightThumbnails;
    quint64 m_latestSearchSeq = 0;
};

} // namespace moodboost
