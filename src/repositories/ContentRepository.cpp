// SPDX-License-Identifier: GPL-3.0-or-later
#include "repositories/ContentRepository.h"

#include <SQLiteCpp/Transaction.h>

#include <cstdint>
#include <exception>

namespace moodboost {

namespace {

constexpr qint64 kCacheTtlMs = 30LL * 24LL * 3600LL * 1000LL;

CachedContentItem readCachedRow(SQLite::Statement& q) {
    CachedContentItem item;
    item.identifier = QString::fromStdString(q.getColumn(0).getString());
    item.title = QString::fromStdString(q.getColumn(1).getString());
    item.description = q.getColumn(2).isNull() ? QString() : QString::fromStdString(q.getColumn(2).getString());
    item.mediaType = q.getColumn(3).isNull() ? QStringLiteral("audio") : QString::fromStdString(q.getColumn(3).getString());
    item.category = q.getColumn(4).isNull() ? QString() : QString::fromStdString(q.getColumn(4).getString());
    item.mediaUrl = q.getColumn(5).isNull() ? QString() : QString::fromStdString(q.getColumn(5).getString());
    if (!q.getColumn(6).isNull()) {
        item.runtimeSec = q.getColumn(6).getInt();
    }
    item.licenseUrl = q.getColumn(7).isNull() ? QString() : QString::fromStdString(q.getColumn(7).getString());
    item.isFavorite = q.getColumn(8).getInt() != 0;
    item.cachedAt = q.getColumn(9).getInt64();
    if (!q.getColumn(10).isNull()) {
        item.expiresAt = q.getColumn(10).getInt64();
    }
    return item;
}

void bindAndExecUpsert(SQLite::Statement& q, CachedContentItem& item) {
    if (item.cachedAt == 0) {
        item.cachedAt = currentUtcMs();
    }
    if (item.isFavorite) {
        item.expiresAt = std::nullopt;
    } else {
        item.expiresAt = item.cachedAt + kCacheTtlMs;
    }
    item.mediaType = ContentRepository::normalizeMediaType(item.mediaType);

    q.reset();
    q.clearBindings();
    q.bind(1, item.identifier.toStdString());
    q.bind(2, item.title.toStdString());
    q.bind(3, item.description.toStdString());
    q.bind(4, item.mediaType.toStdString());
    q.bind(5, item.category.toStdString());
    q.bind(6, item.mediaUrl.toStdString());
    if (item.runtimeSec.has_value()) {
        q.bind(7, *item.runtimeSec);
    } else {
        q.bind(7);
    }
    q.bind(8, item.licenseUrl.toStdString());
    q.bind(9, item.isFavorite ? 1 : 0);
    q.bind(10, static_cast<int64_t>(item.cachedAt));
    if (item.expiresAt.has_value()) {
        q.bind(11, static_cast<int64_t>(*item.expiresAt));
    } else {
        q.bind(11);
    }
    q.exec();
}

constexpr const char* kUpsertSql =
    "INSERT INTO cached_content "
    "(identifier, title, description, media_type, category, media_url, runtime_sec, "
    "license_url, is_favorite, cached_at, expires_at) "
    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
    "ON CONFLICT(identifier) DO UPDATE SET "
    "title = excluded.title, "
    "description = excluded.description, "
    "media_type = excluded.media_type, "
    "category = excluded.category, "
    "media_url = excluded.media_url, "
    "runtime_sec = excluded.runtime_sec, "
    "license_url = excluded.license_url, "
    "is_favorite = excluded.is_favorite, "
    "cached_at = excluded.cached_at, "
    "expires_at = excluded.expires_at";

} // namespace

ContentRepository::ContentRepository(Database& db, QObject* parent)
    : QObject(parent)
    , m_db(db) {}

QString ContentRepository::normalizeMediaType(const QString& rawMediaType) {
    const QString mt = rawMediaType.trimmed().toLower();
    if (mt == QLatin1String("texts") || mt == QLatin1String("text")
        || mt == QLatin1String("book") || mt == QLatin1String("books")
        || mt == QLatin1String("quotes")) {
        return QStringLiteral("texts");
    }
    if (mt == QLatin1String("movies") || mt == QLatin1String("movie")
        || mt == QLatin1String("video") || mt == QLatin1String("videos")) {
        return QStringLiteral("movies");
    }
    return QStringLiteral("audio");
}

bool ContentRepository::upsertCachedContent(CachedContentItem item) {
    if (!m_db.isOpen() || item.identifier.trimmed().isEmpty()) {
        return false;
    }

    try {
        SQLite::Statement q(m_db.handle(), kUpsertSql);
        bindAndExecUpsert(q, item);
        emit contentCacheChanged();
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool ContentRepository::upsertCachedBatch(QVector<CachedContentItem> items) {
    if (!m_db.isOpen() || items.isEmpty()) {
        return false;
    }

    try {
        SQLite::Transaction txn(m_db.handle());
        SQLite::Statement q(m_db.handle(), kUpsertSql);
        int written = 0;
        for (CachedContentItem& item : items) {
            if (item.identifier.trimmed().isEmpty()) {
                continue;
            }
            bindAndExecUpsert(q, item);
            ++written;
        }
        txn.commit();
        if (written > 0) {
            emit contentCacheChanged();
        }
        return written > 0;
    } catch (const std::exception&) {
        return false;
    }
}

bool ContentRepository::setFavorite(const QString& identifier, bool favorite) {
    if (!m_db.isOpen() || identifier.isEmpty()) {
        return false;
    }

    try {
        SQLite::Statement q(
            m_db.handle(),
            "UPDATE cached_content SET is_favorite = ?, expires_at = ? WHERE identifier = ?");
        q.bind(1, favorite ? 1 : 0);
        if (favorite) {
            q.bind(2);
        } else {
            q.bind(2, static_cast<int64_t>(currentUtcMs() + kCacheTtlMs));
        }
        q.bind(3, identifier.toStdString());

        if (q.exec() > 0) {
            emit contentCacheChanged();
            return true;
        }
        return false;
    } catch (const std::exception&) {
        return false;
    }
}

bool ContentRepository::isFavorite(const QString& identifier) const {
    if (!m_db.isOpen() || identifier.isEmpty()) {
        return false;
    }

    try {
        SQLite::Statement q(
            m_db.handle(),
            "SELECT is_favorite FROM cached_content WHERE identifier = ?");
        q.bind(1, identifier.toStdString());
        return q.executeStep() && q.getColumn(0).getInt() != 0;
    } catch (const std::exception&) {
        return false;
    }
}

std::optional<CachedContentItem> ContentRepository::findCached(const QString& identifier) const {
    if (!m_db.isOpen() || identifier.isEmpty()) {
        return std::nullopt;
    }

    try {
        SQLite::Statement q(
            m_db.handle(),
            "SELECT identifier, title, description, media_type, category, media_url, "
            "runtime_sec, license_url, is_favorite, cached_at, expires_at "
            "FROM cached_content WHERE identifier = ?");
        q.bind(1, identifier.toStdString());
        if (q.executeStep()) {
            return readCachedRow(q);
        }
        return std::nullopt;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

QVector<CachedContentItem> ContentRepository::fetchAllCached(bool favoritesOnly) const {
    if (!m_db.isOpen()) {
        return {};
    }

    try {
        const char* sql = favoritesOnly
            ? "SELECT identifier, title, description, media_type, category, media_url, "
              "runtime_sec, license_url, is_favorite, cached_at, expires_at "
              "FROM cached_content WHERE is_favorite = 1 ORDER BY cached_at DESC"
            : "SELECT identifier, title, description, media_type, category, media_url, "
              "runtime_sec, license_url, is_favorite, cached_at, expires_at "
              "FROM cached_content ORDER BY is_favorite DESC, cached_at DESC";

        SQLite::Statement q(m_db.handle(), sql);
        QVector<CachedContentItem> items;
        while (q.executeStep()) {
            items.append(readCachedRow(q));
        }
        return items;
    } catch (const std::exception&) {
        return {};
    }
}

int ContentRepository::purgeExpired(qint64 nowUtcMs) {
    if (!m_db.isOpen()) {
        return 0;
    }

    try {
        SQLite::Statement q(
            m_db.handle(),
            "DELETE FROM cached_content "
            "WHERE is_favorite = 0 AND expires_at IS NOT NULL AND expires_at <= ?");
        q.bind(1, static_cast<int64_t>(nowUtcMs));

        const int removed = q.exec();
        if (removed > 0) {
            emit contentCacheChanged();
        }
        return removed;
    } catch (const std::exception&) {
        return 0;
    }
}

void ContentRepository::recordView(const QString& /*source*/, const QString& contentRef, qint64 viewedAtMs) {
    if (!m_db.isOpen() || contentRef.isEmpty()) {
        return;
    }

    try {
        SQLite::Statement q(
            m_db.handle(),
            "INSERT INTO content_history (source, content_ref, viewed_at) VALUES ('ia', ?, ?)");
        q.bind(1, contentRef.toStdString());
        q.bind(2, static_cast<int64_t>(viewedAtMs));
        q.exec();
    } catch (const std::exception&) {
    }
}

QSet<QString> ContentRepository::recentlyViewedRefs(const QString& /*source*/, int days, qint64 nowUtcMs) const {
    if (!m_db.isOpen() || days <= 0) {
        return {};
    }

    try {
        const qint64 cutoffMs = nowUtcMs - static_cast<qint64>(days) * 24LL * 3600LL * 1000LL;
        SQLite::Statement q(
            m_db.handle(),
            "SELECT DISTINCT content_ref FROM content_history WHERE source = 'ia' AND viewed_at >= ?");
        q.bind(1, static_cast<int64_t>(cutoffMs));

        QSet<QString> refs;
        while (q.executeStep()) {
            refs.insert(QString::fromStdString(q.getColumn(0).getString()));
        }
        return refs;
    } catch (const std::exception&) {
        return {};
    }
}

} // namespace moodboost
