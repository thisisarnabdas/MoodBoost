// SPDX-License-Identifier: GPL-3.0-or-later
#include "services/TorDaemonManager.h"

#include "services/TorChatService.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTextStream>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>

namespace moodboost {

namespace {

bool isPortAvailableOnLoopback(quint16 port)
{
    QTcpServer probe;
    const bool ok = probe.listen(QHostAddress::LocalHost, port);
    if (ok) {
        probe.close();
    }
    return ok;
}

quint16 pickAvailableLoopbackPort(quint16 preferred)
{
    if (preferred >= 1024 && isPortAvailableOnLoopback(preferred)) {
        return preferred;
    }
    for (quint16 candidate : {static_cast<quint16>(9050), static_cast<quint16>(9052),
                              static_cast<quint16>(9054), static_cast<quint16>(9152)}) {
        if (isPortAvailableOnLoopback(candidate)) {
            return candidate;
        }
    }
    QTcpServer ephemeral;
    if (ephemeral.listen(QHostAddress::LocalHost, 0)) {
        const quint16 p = ephemeral.serverPort();
        ephemeral.close();
        return p;
    }
    return preferred;
}

struct VerifyExtractResult {
    bool ok = false;
    QString error;
};

struct ExistingTorProbeResult {
    bool alreadyRunning = false;
    quint16 runningPort = 0;
};

QNetworkRequest makeTorProjectRequest(const QUrl& url)
{
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("MoodBoost/%1").arg(QStringLiteral(MOODBOOST_VERSION)));
    return req;
}

} // namespace

TorDaemonManager::TorDaemonManager(const QString& dataDir, QObject* parent)
    : QObject(parent)
    , m_dataDir(dataDir)
{
    if (isTorInstalled()) {
        const QString ver = installedVersion();
        m_statusMessage = ver.isEmpty()
                              ? tr("Built-in Tor installed (stopped).")
                              : tr("Built-in Tor %1 installed (stopped).").arg(ver);
    } else {
        m_statusMessage = tr("Tor not installed yet. Click '1-Click Setup & Start Tor' to download the latest official release automatically.");
    }
}

TorDaemonManager::~TorDaemonManager()
{
    cancelSetup();
    stopDaemon();
}

QString TorDaemonManager::platformArchiveSlug()
{
#if defined(Q_OS_WIN)
    return QStringLiteral("windows-x86_64");
#elif defined(Q_OS_MACOS)
#if defined(Q_PROCESSOR_ARM)
    return QStringLiteral("macos-aarch64");
#else
    return QStringLiteral("macos-x86_64");
#endif
#else
    return QStringLiteral("linux-x86_64");
#endif
}

QUrl TorDaemonManager::latestReleaseMetadataUrl()
{
    return QUrl(QStringLiteral("https://aus1.torproject.org/torbrowser/update_3/release/downloads.json"));
}

QString TorDaemonManager::parseLatestVersionFromDownloadsJson(const QByteArray& jsonBytes)
{
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes);
    if (!doc.isObject()) {
        return {};
    }
    const QString version = doc.object().value(QStringLiteral("version")).toString().trimmed();
    // Strict semantic release version guard (digits and dots only; prevents URL/path injection)
    static const QRegularExpression kVerRe(QStringLiteral(R"(^\d+(?:\.\d+){1,3}$)"));
    return kVerRe.match(version).hasMatch() ? version : QString();
}

QString TorDaemonManager::parseSha256ForFilename(const QString& manifestText, const QString& filename)
{
    if (filename.isEmpty()) {
        return {};
    }
    static const QRegularExpression kShaRe(QStringLiteral(R"(^[0-9a-fA-F]{64}$)"));
    const QStringList lines = manifestText.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();
        const QStringList parts = line.split(QRegularExpression(QStringLiteral(R"(\s+)")), Qt::SkipEmptyParts);
        if (parts.size() >= 2) {
            const QString digest = parts[0].trimmed();
            QString entryName = parts[1].trimmed();
            if (entryName.startsWith(QLatin1Char('*'))) {
                entryName.remove(0, 1);
            }
            if (entryName == filename && kShaRe.match(digest).hasMatch()) {
                return digest.toLower();
            }
        }
    }
    return {};
}

TorBundleSpec TorDaemonManager::buildBundleSpecForVersion(const QString& version, const QString& expectedSha256Hex)
{
    TorBundleSpec spec;
    spec.version = version.trimmed();
    spec.filename = QStringLiteral("tor-expert-bundle-%1-%2.tar.gz").arg(platformArchiveSlug(), spec.version);
    spec.expectedSha256Hex = expectedSha256Hex.trimmed().toLower();
    spec.downloadUrl = QUrl(
        QStringLiteral("https://archive.torproject.org/tor-package-archive/torbrowser/%1/%2")
            .arg(spec.version, spec.filename));
    return spec;
}

int TorDaemonManager::parseBootstrapPercent(const QString& torLogLine)
{
    static const QRegularExpression kBootRe(QStringLiteral(R"(Bootstrapped\s+(\d{1,3})%)"));
    const QRegularExpressionMatch m = kBootRe.match(torLogLine);
    if (!m.hasMatch()) {
        return -1;
    }
    bool ok = false;
    const int pct = m.captured(1).toInt(&ok);
    return ok ? std::clamp(pct, 0, 100) : -1;
}

QString TorDaemonManager::buildClientTorrc(const QString& socksHost,
                                           quint16 socksPort,
                                           const QString& torDataDir,
                                           const QString& geoipFile,
                                           const QString& geoip6File)
{
    const QString host = socksHost.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : socksHost.trimmed();
    QString out;
    QTextStream ts(&out);
    ts << "# Auto-generated by MoodBoost (client-only local Tor SOCKS5 proxy)\n";
    ts << "SocksPort " << host << ":" << socksPort << "\n";
    ts << "DataDirectory " << QDir::toNativeSeparators(torDataDir) << "\n";
    ts << "ClientOnly 1\n";
    ts << "AvoidDiskWrites 1\n";
    ts << "Log notice stdout\n";
    if (!geoipFile.isEmpty() && QFileInfo::exists(geoipFile)) {
        ts << "GeoIPFile " << QDir::toNativeSeparators(geoipFile) << "\n";
    }
    if (!geoip6File.isEmpty() && QFileInfo::exists(geoip6File)) {
        ts << "GeoIPv6File " << QDir::toNativeSeparators(geoip6File) << "\n";
    }
    return out;
}

QString TorDaemonManager::computeFileSha256Hex(const QString& filePath)
{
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

QString TorDaemonManager::torBaseDirectory() const
{
    return QDir(m_dataDir).filePath(QStringLiteral("tor"));
}

QString TorDaemonManager::installedVersion() const
{
    const QStringList candidates = {
        QDir(torBaseDirectory()).filePath(QStringLiteral("installed_version.txt")),
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("tor/installed_version.txt"))
    };
    for (const QString& path : candidates) {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString ver = QString::fromUtf8(f.readAll()).trimmed();
            if (!ver.isEmpty()) {
                return ver;
            }
        }
    }
    return {};
}

QString TorDaemonManager::installedTorBinaryPath() const
{
#if defined(Q_OS_WIN)
    const QString exeName = QStringLiteral("tor.exe");
#else
    const QString exeName = QStringLiteral("tor");
#endif

    // Check user-managed (updated) Tor directory first, then installer-bundled `<AppDir>/tor`
    const QStringList searchRoots = {
        torBaseDirectory(),
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("tor"))
    };

    for (const QString& base : searchRoots) {
        const QStringList directCandidates = {
            QDir(base).filePath(QStringLiteral("tor/%1").arg(exeName)),
            QDir(base).filePath(exeName)
        };
        for (const QString& cand : directCandidates) {
            if (QFileInfo::exists(cand) && QFileInfo(cand).isFile()) {
                return cand;
            }
        }
        if (QDir(base).exists()) {
            QDirIterator it(base, {exeName}, QDir::Files, QDirIterator::Subdirectories);
            if (it.hasNext()) {
                return it.next();
            }
        }
    }

    // Fallback to system-installed `tor` binary if present in PATH
    return QStandardPaths::findExecutable(QStringLiteral("tor"));
}

bool TorDaemonManager::isTorInstalled() const
{
    return !installedTorBinaryPath().isEmpty();
}

QString TorDaemonManager::findGeoIpFile(const QString& fileName) const
{
    const QStringList searchRoots = {
        torBaseDirectory(),
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("tor"))
    };
    for (const QString& base : searchRoots) {
        if (!QDir(base).exists()) {
            continue;
        }
        QDirIterator it(base, {fileName}, QDir::Files, QDirIterator::Subdirectories);
        if (it.hasNext()) {
            return it.next();
        }
    }
    return {};
}

void TorDaemonManager::setupAndStartOneClick(const QString& socksHost, quint16 preferredSocksPort)
{
    if (isBusy()) {
        return;
    }

    m_cancelled = false;
    m_targetSocksHost = socksHost.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : socksHost.trimmed();
    m_targetSocksPort = preferredSocksPort > 0 ? preferredSocksPort : 9050;

    if (m_state == State::Running && m_process && m_process->state() == QProcess::Running) {
        emit torReady(m_targetSocksHost, m_activeSocksPort);
        return;
    }

    const quint64 gen = ++m_generation;
    setState(State::Bootstrapping, tr("Checking if Tor is already running…"), 5);

    auto* watcher = new QFutureWatcher<ExistingTorProbeResult>(this);
    connect(watcher, &QFutureWatcher<ExistingTorProbeResult>::finished, this, [this, watcher, gen]() {
        const ExistingTorProbeResult res = watcher->result();
        watcher->deleteLater();
        if (gen != m_generation || m_cancelled) {
            return;
        }
        if (res.alreadyRunning) {
            m_activeSocksPort = res.runningPort;
            setState(State::Running,
                     tr("Existing Tor SOCKS5 proxy detected on %1:%2 — Ready!")
                         .arg(m_targetSocksHost)
                         .arg(m_activeSocksPort),
                     100);
            emit torReady(m_targetSocksHost, m_activeSocksPort);
            return;
        }

        if (isTorInstalled()) {
            launchManagedTor();
            return;
        }

        resolveLatestRelease();
    });

    const QString host = m_targetSocksHost;
    const quint16 port = m_targetSocksPort;
    watcher->setFuture(QtConcurrent::run([host, port]() -> ExistingTorProbeResult {
        ExistingTorProbeResult out;
        if (TorChatService::probeTorSocksProxy(host, port, 900)) {
            out.alreadyRunning = true;
            out.runningPort = port;
            return out;
        }
        if ((host == QLatin1String("127.0.0.1") || host == QLatin1String("localhost"))
            && (port == 9050 || port == 9150)) {
            const quint16 alt = (port == 9050) ? 9150 : 9050;
            if (TorChatService::probeTorSocksProxy(host, alt, 900)) {
                out.alreadyRunning = true;
                out.runningPort = alt;
                return out;
            }
        }
        return out;
    }));
}

void TorDaemonManager::updateToLatestOneClick(const QString& socksHost, quint16 preferredSocksPort)
{
    if (isBusy()) {
        return;
    }
    stopDaemon();
    m_cancelled = false;
    m_targetSocksHost = socksHost.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : socksHost.trimmed();
    m_targetSocksPort = preferredSocksPort > 0 ? preferredSocksPort : 9050;
    ++m_generation;
    resolveLatestRelease();
}

void TorDaemonManager::resolveLatestRelease()
{
    const quint64 gen = m_generation;
    setState(State::ResolvingRelease, tr("Checking latest official Tor release from torproject.org…"), 0);

    m_activeReply = m_nam.get(makeTorProjectRequest(latestReleaseMetadataUrl()));
    connect(m_activeReply, &QNetworkReply::finished, this, [this, gen]() {
        QNetworkReply* reply = m_activeReply;
        m_activeReply = nullptr;
        if (!reply) {
            return;
        }
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        const QByteArray payload = reply->readAll();
        reply->deleteLater();

        if (gen != m_generation || m_cancelled) {
            setState(State::Stopped, tr("Tor setup cancelled."), 0);
            return;
        }
        if (netErr != QNetworkReply::NoError) {
            setState(State::Error, tr("Could not fetch latest Tor release metadata: %1").arg(errStr), 0);
            emit setupFailed(m_statusMessage);
            return;
        }

        const QString latestVersion = parseLatestVersionFromDownloadsJson(payload);
        if (latestVersion.isEmpty()) {
            setState(State::Error, tr("Tor Project release metadata did not contain a valid version string."), 0);
            emit setupFailed(m_statusMessage);
            return;
        }

        // If already running/installed with the exact latest version during an explicit update check, skip re-download
        if (isTorInstalled() && installedVersion() == latestVersion) {
            launchManagedTor();
            return;
        }

        fetchChecksumManifest(latestVersion);
    });
}

void TorDaemonManager::fetchChecksumManifest(const QString& version)
{
    const quint64 gen = m_generation;
    const QString targetFilename = QStringLiteral("tor-expert-bundle-%1-%2.tar.gz")
                                       .arg(platformArchiveSlug(), version);
    const QUrl shaUrl(
        QStringLiteral("https://archive.torproject.org/tor-package-archive/torbrowser/%1/sha256sums-signed-build.txt")
            .arg(version));

    setState(State::ResolvingRelease,
             tr("Fetching official SHA-256 checksums for Tor %1…").arg(version),
             0);

    m_activeReply = m_nam.get(makeTorProjectRequest(shaUrl));
    connect(m_activeReply, &QNetworkReply::finished, this, [this, gen, version, targetFilename]() {
        QNetworkReply* reply = m_activeReply;
        m_activeReply = nullptr;
        if (!reply) {
            return;
        }
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        const QString manifestText = QString::fromUtf8(reply->readAll());
        reply->deleteLater();

        if (gen != m_generation || m_cancelled) {
            setState(State::Stopped, tr("Tor setup cancelled."), 0);
            return;
        }
        if (netErr != QNetworkReply::NoError) {
            setState(State::Error,
                     tr("Could not fetch official SHA-256 manifest for Tor %1: %2").arg(version, errStr),
                     0);
            emit setupFailed(m_statusMessage);
            return;
        }

        const QString sha256 = parseSha256ForFilename(manifestText, targetFilename);
        if (sha256.isEmpty()) {
            setState(State::Error,
                     tr("Official checksum manifest for Tor %1 did not list %2.").arg(version, targetFilename),
                     0);
            emit setupFailed(m_statusMessage);
            return;
        }

        beginDownload(buildBundleSpecForVersion(version, sha256));
    });
}

void TorDaemonManager::beginDownload(const TorBundleSpec& spec)
{
    m_resolvedSpec = spec;
    QDir().mkpath(torBaseDirectory());

    m_partFilePath = QDir(torBaseDirectory()).filePath(spec.filename + QStringLiteral(".part"));
    QFile::remove(m_partFilePath);
    m_downloadFile.setFileName(m_partFilePath);
    if (!m_downloadFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setState(State::Error, tr("Could not create temporary download file in %1.").arg(torBaseDirectory()), 0);
        emit setupFailed(m_statusMessage);
        return;
    }

    setState(State::Downloading,
             tr("Downloading latest official Tor Expert Bundle %1…").arg(spec.version),
             0);

    m_activeReply = m_nam.get(makeTorProjectRequest(spec.downloadUrl));
    connect(m_activeReply, &QNetworkReply::readyRead, this, &TorDaemonManager::onDownloadReadyRead);
    connect(m_activeReply, &QNetworkReply::downloadProgress, this, &TorDaemonManager::onDownloadProgress);
    connect(m_activeReply, &QNetworkReply::finished, this, &TorDaemonManager::onDownloadFinished);
}

void TorDaemonManager::onDownloadReadyRead()
{
    if (m_activeReply && m_downloadFile.isOpen()) {
        m_downloadFile.write(m_activeReply->readAll());
    }
}

void TorDaemonManager::onDownloadProgress(qint64 received, qint64 total)
{
    const qint64 denom = (total > 0) ? total : m_resolvedSpec.approxSizeBytes;
    const int pct = (denom > 0) ? std::clamp(static_cast<int>((received * 100) / denom), 0, 100) : 0;
    const double rxMb = static_cast<double>(received) / (1024.0 * 1024.0);
    const double totMb = static_cast<double>(denom) / (1024.0 * 1024.0);
    m_progressPercent = pct;
    const QString detail = tr("Downloading official Tor %1… %2 / %3 MB (%4%)")
                               .arg(m_resolvedSpec.version)
                               .arg(rxMb, 0, 'f', 1)
                               .arg(totMb, 0, 'f', 1)
                               .arg(pct);
    m_statusMessage = detail;
    emit progressChanged(pct, detail);
}

void TorDaemonManager::onDownloadFinished()
{
    QNetworkReply* reply = m_activeReply;
    m_activeReply = nullptr;
    if (!reply) {
        return;
    }

    if (m_downloadFile.isOpen()) {
        m_downloadFile.write(reply->readAll());
        m_downloadFile.flush();
        m_downloadFile.close();
    }

    const auto netErr = reply->error();
    const QString errStr = reply->errorString();
    reply->deleteLater();

    if (m_cancelled) {
        QFile::remove(m_partFilePath);
        setState(State::Stopped, tr("Tor setup cancelled."), 0);
        return;
    }

    if (netErr != QNetworkReply::NoError) {
        QFile::remove(m_partFilePath);
        setState(State::Error, tr("Tor download failed: %1").arg(errStr), 0);
        emit setupFailed(m_statusMessage);
        return;
    }

    verifyAndExtractArchive(m_partFilePath, m_resolvedSpec);
}

void TorDaemonManager::verifyAndExtractArchive(const QString& archivePath, const TorBundleSpec& spec)
{
    const QString destDir = torBaseDirectory();
    const quint64 gen = m_generation;

    setState(State::Verifying,
             tr("Verifying SHA-256 checksum & extracting Tor %1…").arg(spec.version),
             100);

    auto* watcher = new QFutureWatcher<VerifyExtractResult>(this);
    connect(watcher, &QFutureWatcher<VerifyExtractResult>::finished, this, [this, watcher, gen, archivePath, spec]() {
        const VerifyExtractResult res = watcher->result();
        watcher->deleteLater();
        QFile::remove(archivePath);

        if (gen != m_generation || m_cancelled) {
            setState(State::Stopped, tr("Tor setup cancelled."), 0);
            return;
        }
        if (!res.ok) {
            setState(State::Error, res.error, 0);
            emit setupFailed(res.error);
            return;
        }

        // Persist installed Tor release version marker
        QFile verFile(QDir(torBaseDirectory()).filePath(QStringLiteral("installed_version.txt")));
        if (verFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            verFile.write(spec.version.toUtf8());
        }

        launchManagedTor();
    });

    watcher->setFuture(QtConcurrent::run([archivePath, destDir, expectedHash = spec.expectedSha256Hex]() -> VerifyExtractResult {
        VerifyExtractResult out;
        const QString actualHash = computeFileSha256Hex(archivePath);
        if (actualHash.isEmpty() || actualHash.compare(expectedHash, Qt::CaseInsensitive) != 0) {
            out.error = QObject::tr("SHA-256 verification failed for Tor Expert Bundle (expected %1…, got %2…). File discarded.")
                            .arg(expectedHash.left(12), actualHash.left(12));
            return out;
        }

        QDir().mkpath(destDir);
#if defined(Q_OS_WIN)
        QString tarExe = QStringLiteral("C:/Windows/System32/tar.exe");
        if (!QFileInfo::exists(tarExe)) {
            tarExe = QStandardPaths::findExecutable(QStringLiteral("tar"));
        }
#else
        QString tarExe = QStandardPaths::findExecutable(QStringLiteral("tar"));
#endif
        if (tarExe.isEmpty()) {
            out.error = QObject::tr("System 'tar' utility not found; unable to extract Tor Expert Bundle.");
            return out;
        }

        QProcess tarProc;
        tarProc.start(tarExe, {QStringLiteral("-xzf"), archivePath, QStringLiteral("-C"), destDir});
        if (!tarProc.waitForFinished(60000) || tarProc.exitStatus() != QProcess::NormalExit || tarProc.exitCode() != 0) {
            const QString stderrText = QString::fromUtf8(tarProc.readAllStandardError()).trimmed();
            out.error = QObject::tr("Failed to extract Tor bundle: %1")
                            .arg(stderrText.isEmpty() ? tarProc.errorString() : stderrText);
            return out;
        }

        out.ok = true;
        return out;
    }));
}

void TorDaemonManager::launchManagedTor()
{
    const QString torBin = installedTorBinaryPath();
    if (torBin.isEmpty()) {
        setState(State::Error, tr("Tor binary not found after extraction."), 0);
        emit setupFailed(m_statusMessage);
        return;
    }

    stopDaemon();

    const QString torDataDir = QDir(torBaseDirectory()).filePath(QStringLiteral("data_runtime"));
    QDir().mkpath(torDataDir);

    m_activeSocksPort = pickAvailableLoopbackPort(m_targetSocksPort);

    const QString geoip = findGeoIpFile(QStringLiteral("geoip"));
    const QString geoip6 = findGeoIpFile(QStringLiteral("geoip6"));
    const QString torrcPath = QDir(torBaseDirectory()).filePath(QStringLiteral("torrc"));

    QFile torrcFile(torrcPath);
    if (!torrcFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        setState(State::Error, tr("Could not write Tor configuration file (%1).").arg(torrcPath), 0);
        emit setupFailed(m_statusMessage);
        return;
    }
    torrcFile.write(buildClientTorrc(m_targetSocksHost, m_activeSocksPort, torDataDir, geoip, geoip6).toUtf8());
    torrcFile.close();

    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    m_process->setWorkingDirectory(QFileInfo(torBin).absolutePath());

    connect(m_process, &QProcess::readyReadStandardOutput, this, &TorDaemonManager::onProcessReadyRead);
    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &TorDaemonManager::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred, this, &TorDaemonManager::onProcessErrorOccurred);

    const QString ver = installedVersion();
    const QString verLabel = ver.isEmpty() ? tr("Tor") : tr("Tor %1").arg(ver);
    setState(State::Bootstrapping,
             tr("Starting %1 on %2:%3 — bootstrapping circuits (0%)…")
                 .arg(verLabel, m_targetSocksHost)
                 .arg(m_activeSocksPort),
             0);

    m_process->start(torBin, {QStringLiteral("-f"), torrcPath});
}

void TorDaemonManager::onProcessReadyRead()
{
    if (!m_process) {
        return;
    }
    const QByteArray chunk = m_process->readAllStandardOutput();
    const QStringList lines = QString::fromUtf8(chunk).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();
        const int pct = parseBootstrapPercent(line);
        if (pct >= 0) {
            m_progressPercent = pct;
            if (pct >= 100) {
                const QString ver = installedVersion();
                const QString verLabel = ver.isEmpty() ? tr("Tor") : tr("Tor %1").arg(ver);
                setState(State::Running,
                         tr("%1 connected (100%) on %2:%3 — Ready!")
                             .arg(verLabel, m_targetSocksHost)
                             .arg(m_activeSocksPort),
                         100);
                emit torReady(m_targetSocksHost, m_activeSocksPort);
            } else {
                const QString detail = tr("Bootstrapping Tor network… %1%").arg(pct);
                m_statusMessage = detail;
                emit progressChanged(pct, detail);
            }
        }
    }
}

void TorDaemonManager::onProcessFinished(int exitCode, QProcess::ExitStatus)
{
    if (m_process) {
        m_process->deleteLater();
        m_process = nullptr;
    }
    if (m_state == State::Stopped || m_cancelled) {
        return;
    }
    if (m_state == State::Bootstrapping) {
        setState(State::Error, tr("Tor exited unexpectedly during startup (code %1).").arg(exitCode), 0);
        emit setupFailed(m_statusMessage);
    } else {
        setState(State::Stopped, tr("Built-in Tor stopped."), 0);
    }
}

void TorDaemonManager::onProcessErrorOccurred(QProcess::ProcessError)
{
    if (!m_process || m_cancelled) {
        return;
    }
    const QString err = tr("Failed to launch Tor process: %1").arg(m_process->errorString());
    setState(State::Error, err, 0);
    emit setupFailed(err);
}

void TorDaemonManager::cancelSetup()
{
    m_cancelled = true;
    ++m_generation;

    if (m_activeReply) {
        m_activeReply->abort();
    }
    if (m_downloadFile.isOpen()) {
        m_downloadFile.close();
    }
    if (!m_partFilePath.isEmpty()) {
        QFile::remove(m_partFilePath);
    }
    if (m_state == State::Bootstrapping) {
        stopDaemon();
    } else if (isBusy()) {
        setState(State::Stopped, tr("Tor setup cancelled."), 0);
    }
}

void TorDaemonManager::stopDaemon()
{
    ++m_generation;
    if (m_process) {
        m_process->disconnect(this);
        if (m_process->state() != QProcess::NotRunning) {
#if defined(Q_OS_WIN)
            // On Windows, headless console tor.exe ignores WM_CLOSE sent by terminate(),
            // which previously caused a 2.5s UI stall on exit. Kill immediately instead.
            m_process->kill();
            m_process->waitForFinished(300);
#else
            m_process->terminate();
            if (!m_process->waitForFinished(400)) {
                m_process->kill();
                m_process->waitForFinished(300);
            }
#endif
        }
        m_process->deleteLater();
        m_process = nullptr;
    }
    if (m_state != State::Stopped) {
        const QString ver = installedVersion();
        setState(State::Stopped,
                 isTorInstalled()
                     ? (ver.isEmpty() ? tr("Built-in Tor stopped.") : tr("Built-in Tor %1 stopped.").arg(ver))
                     : tr("Tor not installed."),
                 0);
    }
}

bool TorDaemonManager::removeInstalledTor(QString* errorOut)
{
    cancelSetup();
    stopDaemon();
    QDir dir(torBaseDirectory());
    if (!dir.exists()) {
        return true;
    }
    if (!dir.removeRecursively()) {
        if (errorOut) {
            *errorOut = tr("Could not remove %1 completely.").arg(torBaseDirectory());
        }
        return false;
    }
    setState(State::Stopped, tr("Built-in Tor removed."), 0);
    return true;
}

void TorDaemonManager::setState(State newState, const QString& msg, int progress)
{
    m_state = newState;
    m_statusMessage = msg;
    if (progress >= 0) {
        m_progressPercent = std::clamp(progress, 0, 100);
        emit progressChanged(m_progressPercent, msg);
    }
    emit stateChanged(m_state, msg);
}

} // namespace moodboost
