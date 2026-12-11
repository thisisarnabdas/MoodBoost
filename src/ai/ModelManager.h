// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVector>
#include <optional>

namespace moodboost {

struct AIModelProfile {
    QString id;          // "standard" or "lite"
    QString name;
    QString repo;
    QString filename;
    QUrl url;
    qint64 sizeBytes = 0;
    int ramMbApprox = 0;
    QString sha256Hex;   // lowercase 64-char SHA-256
    QString license;
    bool useNoThink = false;
    QString description;
};

class ModelManager : public QObject {
    Q_OBJECT

public:
    explicit ModelManager(const QString& appDataDir = QString(), QObject* parent = nullptr);
    ~ModelManager() override;

    QString modelsDirectory() const;
    QVector<AIModelProfile> availableProfiles() const { return m_profiles; }
    std::optional<AIModelProfile> profileById(const QString& profileId) const;

    QString modelFilePath(const QString& profileId) const;
    QString partFilePath(const QString& profileId) const;

    bool isModelInstalled(const QString& profileId) const;
    bool isDownloading() const noexcept { return m_reply != nullptr; }

    /// Computes streaming SHA-256 hex digest of a file on disk without loading it all into RAM (§4.12).
    static QString computeFileSha256(const QString& filePath);

    /// Checks `QStorageInfo` free disk space and starts or resumes (`Range: bytes=<offset>-`) download to `.part` file (§4.12).
    /// Allows overriding download URL in tests (`overrideUrl`) to test partial resume and SHA-256 mismatch rejection (§7).
    bool startDownload(const QString& profileId, const QUrl& overrideUrl = QUrl(), qint64 overrideSizeBytes = -1);
    void cancelDownload();

    bool deleteModel(const QString& profileId, QString* errorOut = nullptr);

    /// Advanced (§4.12): copies/imports a local `.gguf` file ONLY if its streaming SHA-256 matches a manifest entry.
    bool importVerifiedLocalGguf(const QString& localFilePath, QString* matchedProfileIdOut = nullptr, QString* errorOut = nullptr);

    ///Test helper to inject custom test profile for local HTTP/file download & SHA-256 tests (§7).
    void registerProfileForTesting(const AIModelProfile& profile);

signals:
    void downloadProgress(const QString& profileId, qint64 bytesReceived, qint64 bytesTotal);
    void downloadSucceeded(const QString& profileId, const QString& finalPath);
    void downloadFailed(const QString& profileId, const QString& errorMessage);
    void downloadCancelled(const QString& profileId);
    void modelDeleted(const QString& profileId);

private:
    void loadManifest();
    void finalizeDownload();

    QString m_modelsDir;
    QVector<AIModelProfile> m_profiles;
    QNetworkAccessManager m_nam;
    QNetworkReply* m_reply = nullptr;
    QFile m_partFile;
    QString m_activeProfileId;
    qint64 m_resumeOffset = 0;
    qint64 m_expectedTotalBytes = 0;
};

} // namespace moodboost
