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

    /// Strips Lucene special characters (`+ - && || ! ( ) { } [ ] ^ " ~ * ? : \ /`) per §4.6.
    static QString sanitizeLuceneTerms(const QString& rawInput);

    /// Fixed safe query terms for each wellness category chip (§4.6).
    static QString fixedQueryForCategory(const QString& category);

    /// Builds the `https://archive.org/advancedsearch.php` URL with optional mediaTypeFilter ("audio" / "movies") & license filter (§4.6).
    static QUrl buildSearchUrl(const QString& sanitizedTerms,
                               int page = 1,
                               int rows = 24,
                               const QString& mediaTypeFilter = QString());

    /// Parses `advancedsearch.php?output=json` payload (exposed static for Qt Test fixtures §7).
    static bool parseSearchResponse(const QByteArray& jsonBytes, ArchiveSearchPage& outPage, QString* errorOut = nullptr);

    /// Parses `/metadata/{identifier}` JSON and selects best non-private playable file & percent-encoded `/download/` URL (§4.6, §7).
    static bool resolvePlayableMediaFromMetadata(const QString& identifier,
                                                 const QString& preferredMediaType,
                                                 const QByteArray& metadataJson,
                                                 ArchiveResolvedMedia& outMedia,
                                                 QString* errorOut = nullptr);

    static QUrl buildThumbnailUrl(const QString& identifier);

    /// Executes an asynchronous search (only called on explicit user action §4.6).
    void search(const QString& userOrCategoryTerms,
                const QString& categoryTag,
                int page = 1,
                const QString& mediaTypeFilter = QString());

    /// Resolves playable `/download/{id}/{file}` URL via `/metadata/{id}`.
    void resolveMediaUrl(const QString& identifier, const QString& mediaType);

    /// Downloads thumbnail into `QPixmapCache` only (never written to disk §2.8, §4.6).
    void requestThumbnail(const QString& identifier);

    /// Aborts all active and queued network requests immediately (called during vault lock §2.6).
    void abortAll();

signals:
    void searchFinished(const moodboost::ArchiveSearchPage& page, const QString& categoryTag);
    void searchFailed(const QString& errorMessage);
    void mediaResolved(const moodboost::ArchiveResolvedMedia& resolved);
    void mediaResolveFailed(const QString& identifier, const QString& errorMessage);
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
};

} // namespace moodboost
