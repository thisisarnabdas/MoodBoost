// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/ArchiveService.h"

#include "models/ContentResultsModel.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QNetworkRequest>
#include <QPixmapCache>
#include <QRegularExpression>
#include <QUrlQuery>
#include <optional>
#include <utility>

#ifndef MOODBOOST_IA_COLLECTION
#define MOODBOOST_IA_COLLECTION "moodboost_wellness"
#endif

namespace moodboost {

namespace {

std::optional<int> parseRuntimeSeconds(const QJsonValue& val) {
    if (val.isArray()) {
        const QJsonArray arr = val.toArray();
        if (arr.isEmpty()) {
            return std::nullopt;
        }
        return parseRuntimeSeconds(arr.first());
    }
    if (val.isDouble()) {
        const int sec = qRound(val.toDouble());
        return sec >= 0 ? std::optional<int>(sec) : std::nullopt;
    }
    if (!val.isString()) {
        return std::nullopt;
    }

    const QString s = val.toString().trimmed();
    if (s.isEmpty()) {
        return std::nullopt;
    }

    if (s.contains(QLatin1Char(':'))) {
        const QStringList parts = s.split(QLatin1Char(':'), Qt::KeepEmptyParts);
        if (parts.size() == 2) {
            bool okM = false;
            bool okS = false;
            const int mins = parts[0].trimmed().toInt(&okM);
            const double secs = parts[1].trimmed().toDouble(&okS);
            if (okM && okS && mins >= 0 && secs >= 0.0) {
                return mins * 60 + qRound(secs);
            }
        } else if (parts.size() == 3) {
            bool okH = false;
            bool okM = false;
            bool okS = false;
            const int hrs = parts[0].trimmed().toInt(&okH);
            const int mins = parts[1].trimmed().toInt(&okM);
            const double secs = parts[2].trimmed().toDouble(&okS);
            if (okH && okM && okS && hrs >= 0 && mins >= 0 && secs >= 0.0) {
                return hrs * 3600 + mins * 60 + qRound(secs);
            }
        }
        return std::nullopt;
    }

    bool ok = false;
    const double secDouble = s.toDouble(&ok);
    if (ok && secDouble >= 0.0) {
        return qRound(secDouble);
    }
    return std::nullopt;
}

QString extractStringOrArray(const QJsonValue& val, const QString& separator = QStringLiteral(" ")) {
    if (val.isString()) {
        return val.toString();
    }
    if (val.isArray()) {
        QStringList parts;
        const QJsonArray arr = val.toArray();
        for (const QJsonValue& item : arr) {
            if (item.isString()) {
                const QString text = item.toString().trimmed();
                if (!text.isEmpty()) {
                    parts.append(text);
                }
            }
        }
        return parts.join(separator);
    }
    return {};
}

bool isPrivateFile(const QJsonObject& fileObj) {
    const QJsonValue privVal = fileObj.value(QStringLiteral("private"));
    if (privVal.isBool()) {
        return privVal.toBool();
    }
    if (privVal.isString()) {
        return privVal.toString().trimmed().compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0;
    }
    if (privVal.isDouble()) {
        return privVal.toInt(0) != 0;
    }
    return false;
}

} // namespace

ArchiveService::ArchiveService(QObject* parent)
    : QObject(parent) {
    // Privacy invariant: never persist HTTP/media responses or thumbnails in QNetworkDiskCache.
    m_nam.setCache(nullptr);
}

ArchiveService::~ArchiveService() {
    abortAll();
}

QString ArchiveService::sanitizeLuceneTerms(const QString& rawInput) {
    static const QRegularExpression luceneSpecialRe(
        QStringLiteral(R"((?:&&|\|\||[+\-!(){}\[\]^"~*?:\\/]))"));
    QString cleaned = rawInput;
    cleaned.replace(luceneSpecialRe, QStringLiteral(" "));
    return cleaned.simplified();
}

QString ArchiveService::fixedQueryForCategory(const QString& category) {
    const QString normalized = category.trimmed().toLower();
    if (normalized == QLatin1String("stress relief")) {
        return QStringLiteral("relaxation OR calm OR stress relief");
    }
    if (normalized == QLatin1String("anxiety")) {
        return QStringLiteral("anxiety OR breathing OR calming meditation");
    }
    if (normalized == QLatin1String("motivation")) {
        return QStringLiteral("motivation OR inspiration OR positive mindset");
    }
    if (normalized == QLatin1String("mindfulness")) {
        return QStringLiteral("mindfulness OR meditation OR awareness");
    }
    return QStringLiteral("mindfulness OR meditation OR relaxation");
}

QUrl ArchiveService::buildSearchUrl(const QString& sanitizedTerms,
                                    int page,
                                    int rows,
                                    const QString& mediaTypeFilter) {
    // Allow intentional OR operators from category presets while stripping dangerous Lucene syntax from raw input
    QString raw = sanitizedTerms.trimmed();
    QString termClause;
    if (raw.contains(QStringLiteral(" OR "))) {
        const QStringList branches = raw.split(QStringLiteral(" OR "), Qt::SkipEmptyParts);
        QStringList cleanBranches;
        for (const QString& b : branches) {
            const QString cb = sanitizeLuceneTerms(b);
            if (!cb.isEmpty()) {
                cleanBranches.append(cb.contains(QLatin1Char(' '))
                                         ? QStringLiteral("\"%1\"").arg(cb)
                                         : cb);
            }
        }
        termClause = cleanBranches.join(QStringLiteral(" OR "));
    } else {
        termClause = sanitizeLuceneTerms(raw);
    }

    if (termClause.isEmpty()) {
        termClause = QStringLiteral("mindfulness OR meditation OR relaxation");
    }

    const QString mtLower = mediaTypeFilter.trimmed().toLower();
    QString mediaClause;
    if (mtLower == QLatin1String("audio")) {
        mediaClause = QStringLiteral("mediatype:audio");
    } else if (mtLower == QLatin1String("movies") || mtLower == QLatin1String("video")) {
        mediaClause = QStringLiteral("mediatype:movies");
    } else {
        mediaClause = QStringLiteral("mediatype:(audio OR movies)");
    }

    const QString queryExpr =
        QStringLiteral("(title:(%1)^3 OR subject:(%1)^2 OR (%1)) AND %2 AND "
                       "(collection:(%3) OR licenseurl:*creativecommons* OR licenseurl:*publicdomain*)")
            .arg(termClause, mediaClause, QStringLiteral(MOODBOOST_IA_COLLECTION));

    QUrl url(QStringLiteral("https://archive.org/advancedsearch.php"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("q"), queryExpr);
    query.addQueryItem(QStringLiteral("fl[]"), QStringLiteral("identifier"));
    query.addQueryItem(QStringLiteral("fl[]"), QStringLiteral("title"));
    query.addQueryItem(QStringLiteral("fl[]"), QStringLiteral("description"));
    query.addQueryItem(QStringLiteral("fl[]"), QStringLiteral("mediatype"));
    query.addQueryItem(QStringLiteral("fl[]"), QStringLiteral("runtime"));
    query.addQueryItem(QStringLiteral("fl[]"), QStringLiteral("licenseurl"));
    query.addQueryItem(QStringLiteral("rows"), QString::number(qMax(1, rows)));
    query.addQueryItem(QStringLiteral("page"), QString::number(qMax(1, page)));
    query.addQueryItem(QStringLiteral("output"), QStringLiteral("json"));
    url.setQuery(query);
    return url;
}

bool ArchiveService::parseSearchResponse(const QByteArray& jsonBytes, ArchiveSearchPage& outPage, QString* errorOut) {
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid search JSON response: %1").arg(parseError.errorString());
        }
        return false;
    }

    const QJsonObject root = doc.object();
    const QJsonValue respVal = root.value(QStringLiteral("response"));
    if (!respVal.isObject()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Missing 'response' object in Archive search payload.");
        }
        return false;
    }

    const QJsonObject respObj = respVal.toObject();
    outPage = ArchiveSearchPage{};
    outPage.numFound = respObj.value(QStringLiteral("numFound")).toInt(0);
    outPage.start = respObj.value(QStringLiteral("start")).toInt(0);

    const QJsonArray docs = respObj.value(QStringLiteral("docs")).toArray();
    outPage.items.reserve(docs.size());
    for (const QJsonValue& docVal : docs) {
        if (!docVal.isObject()) {
            continue;
        }
        const QJsonObject obj = docVal.toObject();
        const QString identifier = obj.value(QStringLiteral("identifier")).toString().trimmed();
        if (identifier.isEmpty()) {
            continue;
        }

        CachedContentItem item;
        item.identifier = identifier;
        item.title = extractStringOrArray(obj.value(QStringLiteral("title"))).trimmed();
        if (item.title.isEmpty()) {
            item.title = identifier;
        }
        item.description = extractStringOrArray(obj.value(QStringLiteral("description")), QStringLiteral("\n")).trimmed();
        item.mediaType = obj.value(QStringLiteral("mediatype")).toString().trimmed().toLower();
        item.runtimeSec = parseRuntimeSeconds(obj.value(QStringLiteral("runtime")));
        item.licenseUrl = obj.value(QStringLiteral("licenseurl")).toString().trimmed();

        outPage.items.append(std::move(item));
    }

    return true;
}

bool ArchiveService::resolvePlayableMediaFromMetadata(const QString& identifier,
                                                      const QString& preferredMediaType,
                                                      const QByteArray& metadataJson,
                                                      ArchiveResolvedMedia& outMedia,
                                                      QString* errorOut) {
    if (identifier.trimmed().isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Missing Archive identifier.");
        }
        return false;
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(metadataJson, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid metadata JSON response: %1").arg(parseError.errorString());
        }
        return false;
    }

    const QJsonObject root = doc.object();
    const QJsonArray files = root.value(QStringLiteral("files")).toArray();

    struct CandidateFile {
        QString name;
        QString format;
    };
    QVector<CandidateFile> candidates;
    candidates.reserve(files.size());

    for (const QJsonValue& fileVal : files) {
        if (!fileVal.isObject()) {
            continue;
        }
        const QJsonObject fileObj = fileVal.toObject();
        if (isPrivateFile(fileObj)) {
            continue;
        }
        const QString name = fileObj.value(QStringLiteral("name")).toString();
        const QString format = fileObj.value(QStringLiteral("format")).toString().trimmed();
        if (name.trimmed().isEmpty() || format.isEmpty()) {
            continue;
        }
        candidates.append({name, format});
    }

    static const QStringList videoFormats = {
        QStringLiteral("h.264"),
        QStringLiteral("h.264 IA"),
        QStringLiteral("MPEG4"),
        QStringLiteral("512Kb MPEG4"),
        QStringLiteral("Matroska"),
        QStringLiteral("WebM"),
        QStringLiteral("Ogg Video")
    };
    static const QStringList audioFormats = {
        QStringLiteral("VBR MP3"),
        QStringLiteral("MP3"),
        QStringLiteral("128Kbps MP3"),
        QStringLiteral("64Kbps MP3"),
        QStringLiteral("Ogg Vorbis"),
        QStringLiteral("M4A"),
        QStringLiteral("AAC"),
        QStringLiteral("Flac"),
        QStringLiteral("24bit Flac"),
        QStringLiteral("WAVE"),
        QStringLiteral("Apple Lossless Audio")
    };

    const bool preferAudio =
        preferredMediaType.trimmed().compare(QStringLiteral("audio"), Qt::CaseInsensitive) == 0;
    const QStringList& primaryFormats = preferAudio ? audioFormats : videoFormats;
    const QStringList& fallbackFormats = preferAudio ? videoFormats : audioFormats;

    QStringList orderedFormats = primaryFormats;
    orderedFormats.append(fallbackFormats);

    const CandidateFile* chosen = nullptr;
    for (const QString& targetFormat : orderedFormats) {
        for (const CandidateFile& c : candidates) {
            if (c.format.compare(targetFormat, Qt::CaseInsensitive) == 0) {
                chosen = &c;
                break;
            }
        }
        if (chosen) {
            break;
        }
    }

    // Secondary fallback: match common playable audio/video file extensions
    if (!chosen) {
        static const QStringList audioExts = {
            QStringLiteral(".mp3"), QStringLiteral(".ogg"), QStringLiteral(".opus"),
            QStringLiteral(".m4a"), QStringLiteral(".flac"), QStringLiteral(".wav")
        };
        static const QStringList videoExts = {
            QStringLiteral(".mp4"), QStringLiteral(".m4v"), QStringLiteral(".webm"),
            QStringLiteral(".mkv"), QStringLiteral(".ogv")
        };
        QStringList exts = preferAudio ? audioExts : videoExts;
        exts.append(preferAudio ? videoExts : audioExts);
        for (const QString& ext : exts) {
            for (const CandidateFile& c : candidates) {
                if (c.name.endsWith(ext, Qt::CaseInsensitive)) {
                    chosen = &c;
                    break;
                }
            }
            if (chosen) {
                break;
            }
        }
    }

    if (!chosen) {
        if (errorOut) {
            *errorOut = QStringLiteral("No playable public media file found for '%1'.").arg(identifier);
        }
        return false;
    }

    QStringList segments = chosen->name.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    for (QString& seg : segments) {
        seg = QString::fromUtf8(QUrl::toPercentEncoding(seg));
    }
    const QString encodedFileName = segments.join(QLatin1Char('/'));
    const QString encodedId = QString::fromUtf8(QUrl::toPercentEncoding(identifier));
    const QString urlString = QStringLiteral("https://archive.org/download/%1/%2")
                                  .arg(encodedId, encodedFileName);

    outMedia = ArchiveResolvedMedia{};
    outMedia.identifier = identifier;
    outMedia.fileName = chosen->name;
    outMedia.format = chosen->format;
    outMedia.downloadUrl = QUrl::fromEncoded(urlString.toUtf8());
    return true;
}

QUrl ArchiveService::buildThumbnailUrl(const QString& identifier) {
    const QString encodedId = QString::fromUtf8(QUrl::toPercentEncoding(identifier));
    return QUrl::fromEncoded(QStringLiteral("https://archive.org/services/img/%1").arg(encodedId).toUtf8());
}

void ArchiveService::search(const QString& userOrCategoryTerms,
                            const QString& categoryTag,
                            int page,
                            const QString& mediaTypeFilter) {
    QString terms = userOrCategoryTerms.trimmed();
    if (terms.isEmpty()) {
        terms = fixedQueryForCategory(categoryTag);
    }

    const QUrl url = buildSearchUrl(terms, page, 24, mediaTypeFilter);
    enqueueGet(url, [this, categoryTag](QNetworkReply* reply) {
        if (reply->error() != QNetworkReply::NoError) {
            emit searchFailed(reply->errorString());
            return;
        }

        ArchiveSearchPage pageResult;
        QString err;
        if (!parseSearchResponse(reply->readAll(), pageResult, &err)) {
            emit searchFailed(err);
            return;
        }

        if (!categoryTag.trimmed().isEmpty()) {
            for (CachedContentItem& item : pageResult.items) {
                if (item.category.isEmpty()) {
                    item.category = categoryTag;
                }
            }
        }
        emit searchFinished(pageResult, categoryTag);
    });
}

void ArchiveService::resolveMediaUrl(const QString& identifier, const QString& mediaType) {
    const QString encodedId = QString::fromUtf8(QUrl::toPercentEncoding(identifier));
    const QUrl metadataUrl =
        QUrl::fromEncoded(QStringLiteral("https://archive.org/metadata/%1").arg(encodedId).toUtf8());

    enqueueGet(metadataUrl, [this, identifier, mediaType](QNetworkReply* reply) {
        if (reply->error() != QNetworkReply::NoError) {
            emit mediaResolveFailed(identifier, reply->errorString());
            return;
        }

        ArchiveResolvedMedia resolved;
        QString err;
        if (!resolvePlayableMediaFromMetadata(identifier, mediaType, reply->readAll(), resolved, &err)) {
            emit mediaResolveFailed(identifier, err);
            return;
        }
        emit mediaResolved(resolved);
    });
}

void ArchiveService::requestThumbnail(const QString& identifier) {
    if (identifier.trimmed().isEmpty()) {
        return;
    }

    QPixmap existing;
    if (QPixmapCache::find(ContentResultsModel::pixmapCacheKey(identifier), &existing)) {
        emit thumbnailReady(identifier);
        return;
    }

    const QUrl url = buildThumbnailUrl(identifier);
    enqueueGet(url, [this, identifier](QNetworkReply* reply) {
        if (reply->error() != QNetworkReply::NoError) {
            return;
        }
        QPixmap pixmap;
        if (pixmap.loadFromData(reply->readAll())) {
            QPixmapCache::insert(ContentResultsModel::pixmapCacheKey(identifier), pixmap);
            emit thumbnailReady(identifier);
        }
    });
}

void ArchiveService::abortAll() {
    m_queue.clear();
    const QList<QNetworkReply*> activeReplies = m_inFlight.values();
    m_inFlight.clear();
    for (QNetworkReply* reply : activeReplies) {
        if (reply) {
            reply->disconnect(this);
            reply->abort();
            reply->deleteLater();
        }
    }
}

void ArchiveService::enqueueGet(const QUrl& url, std::function<void(QNetworkReply*)> onFinished) {
    if (!url.isValid() || url.scheme() != QLatin1String("https")) {
        return;
    }
    m_queue.enqueue(PendingRequest{url, std::move(onFinished)});
    pumpQueue();
}

void ArchiveService::pumpQueue() {
    while (m_inFlight.size() < kMaxConcurrentRequests && !m_queue.isEmpty()) {
        PendingRequest pending = m_queue.dequeue();
        if (!pending.url.isValid() || pending.url.scheme() != QLatin1String("https")) {
            continue;
        }

        QNetworkRequest req(pending.url);
        req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("MoodBoost/2.0"));
        req.setTransferTimeout(kTransferTimeoutMs);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

        QNetworkReply* reply = m_nam.get(req);
        m_inFlight.insert(reply);

        auto handler = std::move(pending.handler);
        connect(reply, &QNetworkReply::finished, this, [this, reply, handler = std::move(handler)]() {
            if (!m_inFlight.remove(reply)) {
                reply->deleteLater();
                return;
            }
            if (handler) {
                handler(reply);
            }
            reply->deleteLater();
            pumpQueue();
        });
    }
}

} // namespace moodboost
