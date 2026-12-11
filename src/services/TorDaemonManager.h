// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QUrl>

namespace moodboost {

struct TorBundleSpec {
    QString version;
    QString filename;
    QUrl downloadUrl;
    QString expectedSha256Hex;
    qint64 approxSizeBytes = 24 * 1024 * 1024;
};

/// 1-click managed Tor daemon installer & runner using official Tor Project Expert Bundle releases.
///
/// Features:
/// - Dynamically resolves the latest stable Tor Browser / Expert Bundle version from
///   `https://aus1.torproject.org/torbrowser/update_3/release/downloads.json`.
/// - Fetches the official `sha256sums-signed-build.txt` manifest for that exact version from
///   `https://archive.torproject.org/tor-package-archive/torbrowser/<version>/`.
/// - Downloads the matching platform `tor-expert-bundle-*.tar.gz` over HTTPS and verifies SHA-256.
/// - Extracts cleanly into `<dataDir>/tor/` using native system `tar`.
/// - Writes a minimal `ClientOnly 1` / `AvoidDiskWrites 1` loopback-only `torrc`.
/// - Launches `tor` silently via `QProcess` and parses live `Bootstrapped XX%` progress.
/// - Cleanly terminates managed `tor` process on stop, Vault Lock, or application exit.
class TorDaemonManager : public QObject {
    Q_OBJECT

public:
    enum class State {
        Stopped,
        ResolvingRelease,
        Downloading,
        Verifying,
        Extracting,
        Bootstrapping,
        Running,
        Error
    };
    Q_ENUM(State)

    explicit TorDaemonManager(const QString& dataDir, QObject* parent = nullptr);
    ~TorDaemonManager() override;

    static QString platformArchiveSlug();
    static QUrl latestReleaseMetadataUrl();
    static QString parseLatestVersionFromDownloadsJson(const QByteArray& jsonBytes);
    static QString parseSha256ForFilename(const QString& manifestText, const QString& filename);
    static TorBundleSpec buildBundleSpecForVersion(const QString& version, const QString& expectedSha256Hex);

    static int parseBootstrapPercent(const QString& torLogLine);
    static QString buildClientTorrc(const QString& socksHost,
                                    quint16 socksPort,
                                    const QString& torDataDir,
                                    const QString& geoipFile,
                                    const QString& geoip6File);
    static QString computeFileSha256Hex(const QString& filePath);

    QString torBaseDirectory() const;
    QString installedTorBinaryPath() const;
    QString installedVersion() const;
    bool isTorInstalled() const;

    State state() const { return m_state; }
    bool isRunning() const { return m_state == State::Running; }
    bool isBusy() const {
        return m_state == State::ResolvingRelease || m_state == State::Downloading
               || m_state == State::Verifying || m_state == State::Extracting
               || m_state == State::Bootstrapping;
    }
    int progressPercent() const { return m_progressPercent; }
    QString statusMessage() const { return m_statusMessage; }
    quint16 activeSocksPort() const { return m_activeSocksPort; }

    /// 1-click entry point: if Tor is already listening on socksHost:socksPort (or 9150),
    /// reports ready immediately; if installed locally, starts it; otherwise resolves the
    /// latest official Tor Expert Bundle release, verifies SHA-256, extracts, and bootstraps it.
    void setupAndStartOneClick(const QString& socksHost = QStringLiteral("127.0.0.1"),
                               quint16 preferredSocksPort = 9050);

    /// Forces resolving and downloading the latest official Tor Expert Bundle release.
    void updateToLatestOneClick(const QString& socksHost = QStringLiteral("127.0.0.1"),
                                quint16 preferredSocksPort = 9050);

    void cancelSetup();
    void stopDaemon();
    bool removeInstalledTor(QString* errorOut = nullptr);

signals:
    void stateChanged(moodboost::TorDaemonManager::State state, const QString& statusMessage);
    void progressChanged(int percent, const QString& detail);
    void torReady(const QString& socksHost, quint16 socksPort);
    void setupFailed(const QString& errorMessage);

private slots:
    void onDownloadReadyRead();
    void onDownloadProgress(qint64 received, qint64 total);
    void onDownloadFinished();
    void onProcessReadyRead();
    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onProcessErrorOccurred(QProcess::ProcessError error);

private:
    void setState(State newState, const QString& msg, int progress = -1);
    void resolveLatestRelease();
    void fetchChecksumManifest(const QString& version);
    void beginDownload(const TorBundleSpec& spec);
    void verifyAndExtractArchive(const QString& archivePath, const TorBundleSpec& spec);
    void launchManagedTor();
    QString findGeoIpFile(const QString& fileName) const;

    QString m_dataDir;
    QNetworkAccessManager m_nam;
    QNetworkReply* m_activeReply = nullptr;
    QFile m_downloadFile;
    QString m_partFilePath;
    TorBundleSpec m_resolvedSpec;

    QProcess* m_process = nullptr;
    State m_state = State::Stopped;
    int m_progressPercent = 0;
    QString m_statusMessage;

    QString m_targetSocksHost = QStringLiteral("127.0.0.1");
    quint16 m_targetSocksPort = 9050;
    quint16 m_activeSocksPort = 9050;
    quint64 m_generation = 0;
    bool m_cancelled = false;
};

} // namespace moodboost
