// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai/ModelManager.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QStorageInfo>

namespace moodboost {

ModelManager::ModelManager(const QString& appDataDir, QObject* parent)
    : QObject(parent) {
    const QString baseDir = appDataDir.trimmed().isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        : appDataDir;
    m_modelsDir = QDir(baseDir).filePath(QStringLiteral("models"));
    QDir().mkpath(m_modelsDir);
    m_nam.setCache(nullptr);
    loadManifest();
}

ModelManager::~ModelManager() {
    cancelDownload();
}

QString ModelManager::modelsDirectory() const {
    return m_modelsDir;
}

void ModelManager::loadManifest() {
    m_profiles.clear();
    QFile file(QStringLiteral(":/ai/models.json"));
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        const QJsonArray arr = doc.object().value(QStringLiteral("profiles")).toArray();
        for (const QJsonValue& v : arr) {
            const QJsonObject o = v.toObject();
            AIModelProfile p;
            p.id = o.value(QStringLiteral("id")).toString();
            p.name = o.value(QStringLiteral("name")).toString();
            p.repo = o.value(QStringLiteral("repo")).toString();
            p.filename = o.value(QStringLiteral("filename")).toString();
            p.url = QUrl(o.value(QStringLiteral("url")).toString());
            p.sizeBytes = o.value(QStringLiteral("size_bytes")).toInteger();
            p.ramMbApprox = o.value(QStringLiteral("ram_mb_approx")).toInt();
            p.sha256Hex = o.value(QStringLiteral("sha256")).toString().toLower();
            p.license = o.value(QStringLiteral("license")).toString(QStringLiteral("Apache-2.0"));
            p.useNoThink = o.value(QStringLiteral("use_no_think")).toBool(false);
            p.description = o.value(QStringLiteral("description")).toString();
            if (!p.id.isEmpty() && !p.filename.isEmpty()) {
                m_profiles.append(p);
            }
        }
    }

    if (m_profiles.isEmpty()) {
        m_profiles.append({
            QStringLiteral("standard"),
            QStringLiteral("Standard (SmolLM3-3B, richer replies)"),
            QStringLiteral("ggml-org/SmolLM3-3B-GGUF"),
            QStringLiteral("SmolLM3-Q4_K_M.gguf"),
            QUrl(QStringLiteral("https://huggingface.co/ggml-org/SmolLM3-3B-GGUF/resolve/main/SmolLM3-Q4_K_M.gguf")),
            1915305312LL,
            5120,
            QStringLiteral("8334b850b7bd46238c16b0c550df2138f0889bf433809008cc17a8b05761863e"),
            QStringLiteral("Apache-2.0"),
            true,
            QStringLiteral("Best quality for everyday companion chat.")
        });
        m_profiles.append({
            QStringLiteral("lite"),
            QStringLiteral("Lite (SmolLM2-1.7B, faster and lighter)"),
            QStringLiteral("HuggingFaceTB/SmolLM2-1.7B-Instruct-GGUF"),
            QStringLiteral("smollm2-1.7b-instruct-q4_k_m.gguf"),
            QUrl(QStringLiteral("https://huggingface.co/HuggingFaceTB/SmolLM2-1.7B-Instruct-GGUF/resolve/main/smollm2-1.7b-instruct-q4_k_m.gguf")),
            1055609536LL,
            3072,
            QStringLiteral("decd2598bc2c8ed08c19adc3c8fdd461ee19ed5708679d1c54ef54a5a30d4f33"),
            QStringLiteral("Apache-2.0"),
            false,
            QStringLiteral("Lighter footprint for older or low-RAM computers.")
        });
    }
}

void ModelManager::registerProfileForTesting(const AIModelProfile& profile) {
    for (int i = 0; i < m_profiles.size(); ++i) {
        if (m_profiles[i].id == profile.id) {
            m_profiles[i] = profile;
            return;
        }
    }
    m_profiles.append(profile);
}

std::optional<AIModelProfile> ModelManager::profileById(const QString& profileId) const {
    for (const auto& p : m_profiles) {
        if (p.id == profileId) {
            return p;
        }
    }
    return std::nullopt;
}

QString ModelManager::modelFilePath(const QString& profileId) const {
    const auto p = profileById(profileId);
    if (!p.has_value()) {
        return {};
    }
    return QDir(m_modelsDir).filePath(p->filename);
}

QString ModelManager::partFilePath(const QString& profileId) const {
    const QString base = modelFilePath(profileId);
    return base.isEmpty() ? QString() : (base + QStringLiteral(".part"));
}

bool ModelManager::isModelInstalled(const QString& profileId) const {
    const QString path = modelFilePath(profileId);
    if (path.isEmpty()) {
        return false;
    }
    const QFileInfo fi(path);
    return fi.exists() && fi.isFile() && fi.size() > 0;
}

QString ModelManager::computeFileSha256(const QString& filePath) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f)) {
        return {};
    }
    return QString::fromLatin1(hash.result().toHex()).toLower();
}

bool ModelManager::startDownload(const QString& profileId, const QUrl& overrideUrl, qint64 overrideSizeBytes) {
    if (m_reply != nullptr) {
        return false;
    }

    const auto profileOpt = profileById(profileId);
    if (!profileOpt.has_value()) {
        emit downloadFailed(profileId, QStringLiteral("Unknown AI model profile."));
        return false;
    }

    const AIModelProfile profile = *profileOpt;
    const QUrl targetUrl = overrideUrl.isValid() ? overrideUrl : profile.url;
    const qint64 expectedBytes = (overrideSizeBytes >= 0) ? overrideSizeBytes : profile.sizeBytes;

    QDir().mkpath(m_modelsDir);
    const QString partPath = partFilePath(profileId);
    const qint64 existingPartBytes = QFileInfo::exists(partPath) ? QFileInfo(partPath).size() : 0;
    const qint64 remainingBytes = std::max<qint64>(0, expectedBytes - existingPartBytes);

    // Disk free-space check via QStorageInfo (§4.12)
    QStorageInfo storage(m_modelsDir);
    if (storage.isValid() && storage.bytesAvailable() > 0) {
        const qint64 safetyMargin = 16LL * 1024 * 1024;
        if (storage.bytesAvailable() < remainingBytes + safetyMargin) {
            emit downloadFailed(profileId, QStringLiteral("Insufficient free disk space to download AI model."));
            return false;
        }
    }

    m_partFile.setFileName(partPath);
    QIODevice::OpenMode mode = QIODevice::WriteOnly;
    if (existingPartBytes > 0) {
        mode |= QIODevice::Append;
        m_resumeOffset = existingPartBytes;
    } else {
        mode |= QIODevice::Truncate;
        m_resumeOffset = 0;
    }

    if (!m_partFile.open(mode)) {
        emit downloadFailed(profileId, QStringLiteral("Unable to open partial model file for writing."));
        return false;
    }

    QNetworkRequest req(targetUrl);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("MoodBoost/2.0"));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(60000);
    if (m_resumeOffset > 0) {
        req.setRawHeader("Range", QByteArray("bytes=") + QByteArray::number(m_resumeOffset) + "-");
    }

    m_activeProfileId = profileId;
    m_expectedTotalBytes = expectedBytes;
    m_reply = m_nam.get(req);

    // If server ignores Range and responds 200 OK instead of 206 Partial Content, truncate `.part` so we don't duplicate bytes
    connect(m_reply, &QNetworkReply::metaDataChanged, this, [this]() {
        if (!m_reply || m_resumeOffset == 0) {
            return;
        }
        const int httpStatus = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (httpStatus == 200) {
            m_resumeOffset = 0;
            m_partFile.resize(0);
            m_partFile.seek(0);
        }
    });

    connect(m_reply, &QNetworkReply::readyRead, this, [this]() {
        if (!m_reply || !m_partFile.isOpen()) {
            return;
        }
        const QByteArray chunk = m_reply->readAll();
        if (!chunk.isEmpty()) {
            m_partFile.write(chunk);
        }
    });

    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 rec, qint64 tot) {
        const qint64 totalBytes = (tot > 0) ? (m_resumeOffset + tot) : m_expectedTotalBytes;
        emit downloadProgress(m_activeProfileId, m_resumeOffset + rec, totalBytes);
    });

    connect(m_reply, &QNetworkReply::finished, this, &ModelManager::finalizeDownload);
    return true;
}

void ModelManager::finalizeDownload() {
    QNetworkReply* reply = m_reply;
    m_reply = nullptr;
    if (!reply) {
        return;
    }

    if (m_partFile.isOpen()) {
        const QByteArray tail = reply->readAll();
        if (!tail.isEmpty()) {
            m_partFile.write(tail);
        }
        m_partFile.flush();
        m_partFile.close();
    }

    const QString profId = m_activeProfileId;
    const QNetworkReply::NetworkError netErr = reply->error();
    const QString errStr = reply->errorString();
    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    reply->deleteLater();

    if (netErr == QNetworkReply::OperationCanceledError) {
        emit downloadCancelled(profId);
        return;
    }

    // Note: HTTP 416 Range Not Satisfiable when `.part` is already 100% downloaded falls through to SHA-256 verification
    if (netErr != QNetworkReply::NoError && httpStatus != 416) {
        emit downloadFailed(profId, errStr);
        return;
    }

    const auto profileOpt = profileById(profId);
    if (!profileOpt.has_value()) {
        emit downloadFailed(profId, QStringLiteral("Model profile disappeared during download."));
        return;
    }

    const QString partPath = partFilePath(profId);
    const QString finalPath = modelFilePath(profId);

    // Streaming SHA-256 check (§4.12)
    const QString actualSha = computeFileSha256(partPath);
    if (actualSha.isEmpty() || actualSha.compare(profileOpt->sha256Hex, Qt::CaseInsensitive) != 0) {
        QFile::remove(partPath);
        QFile::remove(finalPath);
        emit downloadFailed(profId, QStringLiteral("SHA-256 verification failed: model file rejected and deleted."));
        return;
    }

    QFile::remove(finalPath);
    if (!QFile::rename(partPath, finalPath)) {
        emit downloadFailed(profId, QStringLiteral("Verified model SHA-256, but atomic rename to .gguf failed."));
        return;
    }

    emit downloadSucceeded(profId, finalPath);
}

void ModelManager::cancelDownload() {
    if (m_reply != nullptr) {
        m_reply->abort();
    }
}

bool ModelManager::deleteModel(const QString& profileId, QString* errorOut) {
    if (m_reply != nullptr && m_activeProfileId == profileId) {
        cancelDownload();
    }
    const QString gguf = modelFilePath(profileId);
    const QString part = partFilePath(profileId);
    bool ok = true;
    if (!gguf.isEmpty() && QFile::exists(gguf) && !QFile::remove(gguf)) {
        ok = false;
    }
    if (!part.isEmpty() && QFile::exists(part) && !QFile::remove(part)) {
        ok = false;
    }
    if (!ok && errorOut) {
        *errorOut = QStringLiteral("Failed to delete model file (ensure AI inference is idle).");
    }
    if (ok) {
        emit modelDeleted(profileId);
    }
    return ok;
}

bool ModelManager::importVerifiedLocalGguf(const QString& localFilePath,
                                           QString* matchedProfileIdOut,
                                           QString* errorOut) {
    if (!QFileInfo::exists(localFilePath)) {
        if (errorOut) *errorOut = QStringLiteral("Selected file does not exist.");
        return false;
    }
    const QString sha = computeFileSha256(localFilePath);
    if (sha.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Unable to compute SHA-256 digest of selected file.");
        return false;
    }

    for (const AIModelProfile& p : m_profiles) {
        if (sha.compare(p.sha256Hex, Qt::CaseInsensitive) == 0) {
            QDir().mkpath(m_modelsDir);
            const QString dest = modelFilePath(p.id);
            if (QFileInfo(localFilePath).canonicalFilePath() != QFileInfo(dest).canonicalFilePath()) {
                QFile::remove(dest);
                if (!QFile::copy(localFilePath, dest)) {
                    if (errorOut) *errorOut = QStringLiteral("Failed to copy verified model into app models folder.");
                    return false;
                }
            }
            if (matchedProfileIdOut) *matchedProfileIdOut = p.id;
            emit downloadSucceeded(p.id, dest);
            return true;
        }
    }

    if (errorOut) {
        *errorOut = QStringLiteral("Rejected: local .gguf SHA-256 does not match any pinned open model in manifest.");
    }
    return false;
}

} // namespace moodboost
