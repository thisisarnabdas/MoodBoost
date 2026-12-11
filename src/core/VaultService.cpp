// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/VaultService.h"

#include "core/Migrations.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace moodboost {

namespace {
constexpr char kBackupMagic[4] = {'M', 'B', 'B', 'K'};
constexpr quint16 kBackupFormatVersion = 1;
constexpr quint32 kMaxBackupHeaderBytes = 65536;

QJsonObject kdfToJson(const KdfParams& kdf) {
    QJsonObject obj;
    obj.insert(QStringLiteral("kdf"), kdf.kdf);
    obj.insert(QStringLiteral("m_kib"), static_cast<qint64>(kdf.mKib));
    obj.insert(QStringLiteral("t"), static_cast<qint64>(kdf.t));
    obj.insert(QStringLiteral("p"), static_cast<qint64>(kdf.p));
    obj.insert(QStringLiteral("salt"), QString::fromLatin1(kdf.salt.toBase64()));
    return obj;
}

bool kdfFromJson(const QJsonObject& obj, KdfParams& out, QString* errorOut) {
    out.kdf = obj.value(QStringLiteral("kdf")).toString(QStringLiteral("argon2id"));
    const qint64 m = obj.value(QStringLiteral("m_kib")).toInteger(-1);
    const qint64 t = obj.value(QStringLiteral("t")).toInteger(-1);
    const qint64 p = obj.value(QStringLiteral("p")).toInteger(-1);
    if (m <= 0 || t <= 0 || p <= 0) {
        if (errorOut) *errorOut = QStringLiteral("Missing or non-positive Argon2id parameters.");
        return false;
    }
    out.mKib = static_cast<uint32_t>(m);
    out.t = static_cast<uint32_t>(t);
    out.p = static_cast<uint32_t>(p);

    const QByteArray saltB64 = obj.value(QStringLiteral("salt")).toString().toLatin1();
    const auto decoded = QByteArray::fromBase64Encoding(saltB64, QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded) {
        if (errorOut) *errorOut = QStringLiteral("Invalid base64 salt in metadata.");
        return false;
    }
    out.salt = *decoded;
    return KeyDerivation::validateParams(out, errorOut);
}

} // namespace

VaultService::VaultService(const QString& dataDir, QObject* parent)
    : QObject(parent)
    , m_dataDir(dataDir.trimmed().isEmpty()
                    ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                    : dataDir) {
    QDir().mkpath(m_dataDir);
}

VaultService::~VaultService() {
    lockVault();
}

QString VaultService::metaFilePath() const {
    if (m_customDbPath.isEmpty()) {
        return QDir(m_dataDir).filePath(QStringLiteral("vault.meta"));
    }
    const QFileInfo fi(m_customDbPath);
    const QString dir = fi.absolutePath();
    if (fi.fileName().compare(QStringLiteral("moodboost.db"), Qt::CaseInsensitive) == 0) {
        return QDir(dir).filePath(QStringLiteral("vault.meta"));
    }
    const QString companionMeta = QDir(dir).filePath(fi.completeBaseName() + QStringLiteral(".meta"));
    const QString legacyMeta = QDir(dir).filePath(QStringLiteral("vault.meta"));
    if (!QFileInfo::exists(companionMeta) && QFileInfo::exists(legacyMeta)) {
        return legacyMeta;
    }
    return companionMeta;
}

QString VaultService::databaseFilePath() const {
    if (!m_customDbPath.isEmpty()) {
        return m_customDbPath;
    }
    return QDir(m_dataDir).filePath(QStringLiteral("moodboost.db"));
}

void VaultService::setVaultFilePath(const QString& dbFilePath) {
    lockVault();
    const QString cleaned = dbFilePath.trimmed().isEmpty()
                                ? QString()
                                : QDir::cleanPath(QFileInfo(dbFilePath.trimmed()).absoluteFilePath());
    const QString defaultPath = QDir::cleanPath(QDir(m_dataDir).filePath(QStringLiteral("moodboost.db")));
    if (cleaned.isEmpty() || cleaned.compare(defaultPath, Qt::CaseInsensitive) == 0) {
        m_customDbPath.clear();
    } else {
        m_customDbPath = cleaned;
    }
    m_consecutiveFailures = 0;
    m_backoffUntilUtcMs = 0;
}

void VaultService::resetToDefaultVault() {
    setVaultFilePath(QString());
}

QStringList VaultService::recentVaultPaths() const {
    QStringList out;
    const QString recFile = QDir(m_dataDir).filePath(QStringLiteral("recent_vaults.json"));
    QFile f(recFile);
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        if (doc.isArray()) {
            for (const QJsonValue& v : doc.array()) {
                const QString p = QDir::cleanPath(v.toString().trimmed());
                if (!p.isEmpty() && QFileInfo::exists(p) && !out.contains(p, Qt::CaseInsensitive)) {
                    out.append(p);
                }
            }
        }
    }
    const QString defaultDb = QDir::cleanPath(QDir(m_dataDir).filePath(QStringLiteral("moodboost.db")));
    const QString defaultMeta = QDir(m_dataDir).filePath(QStringLiteral("vault.meta"));
    if (QFileInfo::exists(defaultDb) && QFileInfo::exists(defaultMeta)
        && !out.contains(defaultDb, Qt::CaseInsensitive)) {
        out.append(defaultDb);
    }
    return out;
}

void VaultService::recordRecentVault(const QString& dbFilePath) const {
    const QString clean = QDir::cleanPath(QFileInfo(dbFilePath).absoluteFilePath());
    if (clean.isEmpty() || !QFileInfo::exists(clean)) {
        return;
    }
    QStringList list = recentVaultPaths();
    for (int i = list.size() - 1; i >= 0; --i) {
        if (list[i].compare(clean, Qt::CaseInsensitive) == 0) {
            list.removeAt(i);
        }
    }
    list.prepend(clean);
    while (list.size() > 6) {
        list.removeLast();
    }

    QJsonArray arr;
    for (const QString& p : list) {
        arr.append(p);
    }
    QDir().mkpath(m_dataDir);
    QSaveFile sf(QDir(m_dataDir).filePath(QStringLiteral("recent_vaults.json")));
    if (sf.open(QIODevice::WriteOnly)) {
        sf.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
        sf.commit();
    }
}

bool VaultService::vaultExists() const {
    return QFileInfo::exists(metaFilePath()) && QFileInfo::exists(databaseFilePath());
}

bool VaultService::isUnlocked() const noexcept {
    return m_database.isOpen() && m_activeKey.size() == KeyDerivation::kKeyBytes;
}

QByteArray VaultService::serializeMetaJson(const VaultMeta& meta) {
    QJsonObject root;
    root.insert(QStringLiteral("format"), meta.format);
    root.insert(QStringLiteral("kdf"), meta.main.kdf);
    root.insert(QStringLiteral("m_kib"), static_cast<qint64>(meta.main.mKib));
    root.insert(QStringLiteral("t"), static_cast<qint64>(meta.main.t));
    root.insert(QStringLiteral("p"), static_cast<qint64>(meta.main.p));
    root.insert(QStringLiteral("salt"), QString::fromLatin1(meta.main.salt.toBase64()));

    if (meta.pending.has_value()) {
        root.insert(QStringLiteral("pending"), kdfToJson(*meta.pending));
    } else {
        root.insert(QStringLiteral("pending"), QJsonValue::Null);
    }

    QJsonObject uiObj;
    uiObj.insert(QStringLiteral("theme"), meta.ui.theme);
    uiObj.insert(QStringLiteral("language"), meta.ui.language);
    uiObj.insert(QStringLiteral("text_scale"), std::clamp(meta.ui.textScale, 85, 150));
    root.insert(QStringLiteral("ui"), uiObj);

    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool VaultService::parseMetaJson(const QByteArray& raw, VaultMeta& outMeta, QString* errorOut) {
    QJsonParseError parseErr{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = QStringLiteral("Corrupted vault.meta JSON.");
        return false;
    }

    const QJsonObject root = doc.object();
    const int fmt = root.value(QStringLiteral("format")).toInt(-1);
    if (fmt != 2) {
        if (errorOut) *errorOut = QStringLiteral("Unsupported vault.meta format version.");
        return false;
    }
    outMeta.format = fmt;

    if (!kdfFromJson(root, outMeta.main, errorOut)) {
        return false;
    }

    const QJsonValue pendingVal = root.value(QStringLiteral("pending"));
    if (!pendingVal.isNull() && !pendingVal.isUndefined()) {
        if (!pendingVal.isObject()) {
            if (errorOut) *errorOut = QStringLiteral("Invalid pending KDF structure in vault.meta.");
            return false;
        }
        KdfParams pendingKdf;
        if (!kdfFromJson(pendingVal.toObject(), pendingKdf, errorOut)) {
            return false;
        }
        outMeta.pending = pendingKdf;
    } else {
        outMeta.pending = std::nullopt;
    }

    const QJsonObject uiObj = root.value(QStringLiteral("ui")).toObject();
    outMeta.ui.theme = uiObj.value(QStringLiteral("theme")).toString(QStringLiteral("system"));
    outMeta.ui.language = uiObj.value(QStringLiteral("language")).toString(QStringLiteral("en"));
    outMeta.ui.textScale = std::clamp(uiObj.value(QStringLiteral("text_scale")).toInt(100), 85, 150);
    return true;
}

bool VaultService::loadMeta(VaultMeta& outMeta, QString* errorOut) const {
    QFile file(metaFilePath());
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("Unable to open vault.meta.");
        return false;
    }
    return parseMetaJson(file.readAll(), outMeta, errorOut);
}

bool VaultService::saveMeta(const VaultMeta& meta, QString* errorOut) const {
    const QString metaPath = metaFilePath();
    QDir().mkpath(QFileInfo(metaPath).absolutePath());
    QSaveFile saveFile(metaPath);
    if (!saveFile.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = QStringLiteral("Unable to write vault.meta atomically.");
        return false;
    }
    const QByteArray payload = serializeMetaJson(meta);
    if (saveFile.write(payload) != payload.size()) {
        saveFile.cancelWriting();
        if (errorOut) *errorOut = QStringLiteral("Incomplete write to vault.meta.");
        return false;
    }
    if (!saveFile.commit()) {
        if (errorOut) *errorOut = QStringLiteral("Atomic commit failed for vault.meta.");
        return false;
    }
    return true;
}

VaultUiPrefs VaultService::readUiPrefs() const {
    QFile file(metaFilePath());
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return {};
    }
    const QJsonObject uiObj = doc.object().value(QStringLiteral("ui")).toObject();
    VaultUiPrefs prefs;
    prefs.theme = uiObj.value(QStringLiteral("theme")).toString(QStringLiteral("system"));
    prefs.language = uiObj.value(QStringLiteral("language")).toString(QStringLiteral("en"));
    prefs.textScale = std::clamp(uiObj.value(QStringLiteral("text_scale")).toInt(100), 85, 150);
    return prefs;
}

bool VaultService::updateUiPrefs(const VaultUiPrefs& prefs, QString* errorOut) {
    VaultMeta meta;
    if (QFileInfo::exists(metaFilePath())) {
        if (!loadMeta(meta, errorOut)) {
            return false;
        }
        meta.ui = prefs;
        meta.ui.textScale = std::clamp(meta.ui.textScale, 85, 150);
        if (!saveMeta(meta, errorOut)) {
            return false;
        }
    }
    emit uiPrefsChanged(prefs);
    return true;
}

VaultResult VaultService::createVault(const SecureByteBuffer& passphrase,
                                      const QString& initialDisplayName,
                                      const std::optional<KdfParams>& customKdf) {
    lockVault();

    // Count UTF-8 code points (minimum 10 characters per §4.1)
    const QString tempCheck = QString::fromUtf8(reinterpret_cast<const char*>(passphrase.data()),
                                                static_cast<qsizetype>(passphrase.size()));
    const int charLen = tempCheck.size();
    if (charLen < 10) {
        return {VaultStatus::WeakPassphrase, QStringLiteral("Master passphrase must be at least 10 characters."), 0};
    }

    VaultMeta meta;
    meta.format = 2;
    meta.main = customKdf.has_value() ? *customKdf : KeyDerivation::createDefaultParams();
    if (meta.main.salt.isEmpty()) {
        meta.main.salt = KeyDerivation::generateSalt();
    }
    meta.ui = readUiPrefs();

    QString err;
    if (!KeyDerivation::validateParams(meta.main, &err)) {
        return {VaultStatus::InvalidMetadata, err, 0};
    }

    SecureByteBuffer key = KeyDerivation::deriveKey(passphrase, meta.main);
    if (key.size() != KeyDerivation::kKeyBytes) {
        return {VaultStatus::InvalidMetadata, QStringLiteral("Argon2id key derivation failed."), 0};
    }

    QDir().mkpath(QFileInfo(databaseFilePath()).absolutePath());
    QFile::remove(databaseFilePath());
    const DbOpenStatus dbStatus = m_database.openEncrypted(databaseFilePath(), key, &err);
    if (dbStatus != DbOpenStatus::Ok) {
        scrubMemory(key.data(), key.size());
        return {VaultStatus::DatabaseError, err, 0};
    }

    if (!Migrations::apply(m_database.handle(), &err)) {
        m_database.close();
        QDir().mkpath(QFileInfo(databaseFilePath()).absolutePath());
    QFile::remove(databaseFilePath());
        scrubMemory(key.data(), key.size());
        return {VaultStatus::DatabaseError, err, 0};
    }

    try {
        SQLite::Transaction txn(m_database.handle());
        if (!initialDisplayName.trimmed().isEmpty()) {
            SQLite::Statement st(m_database.handle(),
                                 "INSERT OR REPLACE INTO app_settings(key, value) VALUES ('display_name', ?);");
            st.bind(1, initialDisplayName.trimmed().toUtf8().constData());
            st.exec();
        }
        m_database.handle().exec("INSERT OR REPLACE INTO app_settings(key, value) VALUES ('first_run_completed', '1');");
        txn.commit();
    } catch (const std::exception& ex) {
        m_database.close();
        QDir().mkpath(QFileInfo(databaseFilePath()).absolutePath());
    QFile::remove(databaseFilePath());
        scrubMemory(key.data(), key.size());
        return {VaultStatus::DatabaseError, QString::fromUtf8(ex.what()), 0};
    }

    if (!saveMeta(meta, &err)) {
        m_database.close();
        QDir().mkpath(QFileInfo(databaseFilePath()).absolutePath());
    QFile::remove(databaseFilePath());
        scrubMemory(key.data(), key.size());
        return {VaultStatus::IoError, err, 0};
    }

    m_activeKey = std::move(key);
    m_activeKdf = meta.main;
    m_consecutiveFailures = 0;
    m_backoffUntilUtcMs = 0;

    emit vaultUnlocked();
    return {VaultStatus::Ok, QString(), 0};
}

int VaultService::remainingBackoffSeconds() const noexcept {
    const qint64 now = currentUtcMs();
    if (m_backoffUntilUtcMs <= now) {
        return 0;
    }
    return static_cast<int>((m_backoffUntilUtcMs - now + 999) / 1000);
}

VaultResult VaultService::unlockVault(const SecureByteBuffer& passphrase) {
    const int waitSec = remainingBackoffSeconds();
    if (waitSec > 0) {
        return {VaultStatus::BackoffActive,
                QStringLiteral("Too many failed attempts. Please wait %1 seconds.").arg(waitSec),
                waitSec};
    }

    lockVault();

    VaultMeta meta;
    QString err;
    if (!loadMeta(meta, &err)) {
        return {VaultStatus::InvalidMetadata, err, 0};
    }

    if (!QFileInfo::exists(databaseFilePath())) {
        return {VaultStatus::IoError, QStringLiteral("Encrypted vault database file is missing."), 0};
    }

    // Reject plaintext SQLite databases (§2.1, §7)
    if (!Database::isFileEncryptedOnDisk(databaseFilePath())) {
        return {VaultStatus::IntegrityFailure, QStringLiteral("Vault file is not an encrypted SQLCipher database."), 0};
    }

    auto tryOpenWithKdf = [&](const KdfParams& kdf, SecureByteBuffer& derivedOut, DbOpenStatus& statusOut) -> bool {
        derivedOut = KeyDerivation::deriveKey(passphrase, kdf);
        if (derivedOut.size() != KeyDerivation::kKeyBytes) {
            statusOut = DbOpenStatus::IoOrCorruptError;
            return false;
        }
        statusOut = m_database.openEncrypted(databaseFilePath(), derivedOut, &err);
        return statusOut == DbOpenStatus::Ok;
    };

    SecureByteBuffer candidateKey;
    DbOpenStatus openStatus = DbOpenStatus::IncorrectPassphrase;
    bool usedPending = false;

    if (!tryOpenWithKdf(meta.main, candidateKey, openStatus)) {
        if (!candidateKey.empty()) {
            scrubMemory(candidateKey.data(), candidateKey.size());
            candidateKey.clear();
        }
        // Crash recovery (§2.4): if `pending` exists and main failed with IncorrectPassphrase, try `pending`
        if (openStatus == DbOpenStatus::IncorrectPassphrase && meta.pending.has_value()) {
            if (tryOpenWithKdf(*meta.pending, candidateKey, openStatus)) {
                usedPending = true;
            } else if (!candidateKey.empty()) {
                scrubMemory(candidateKey.data(), candidateKey.size());
                candidateKey.clear();
            }
        }
    }

    if (openStatus == DbOpenStatus::IncorrectPassphrase) {
        ++m_consecutiveFailures;
        int delaySec = 0;
        if (m_consecutiveFailures >= 5) {
            const int expShift = std::min(5, m_consecutiveFailures - 5);
            delaySec = std::min(30, 1 << expShift);
            m_backoffUntilUtcMs = currentUtcMs() + static_cast<qint64>(delaySec) * 1000LL;
        }
        return {VaultStatus::IncorrectPassphrase, QStringLiteral("Incorrect passphrase"), delaySec};
    }

    if (openStatus != DbOpenStatus::Ok) {
        return {VaultStatus::DatabaseError, err, 0};
    }

    // If pending key succeeded (crash after PRAGMA rekey), promote pending -> main and clear pending (§2.4)
    if (usedPending && meta.pending.has_value()) {
        meta.main = *meta.pending;
        meta.pending = std::nullopt;
        if (!saveMeta(meta, &err)) {
            m_database.close();
            scrubMemory(candidateKey.data(), candidateKey.size());
            return {VaultStatus::IoError, err, 0};
        }
    } else if (!usedPending && meta.pending.has_value()) {
        // Main key worked (crash happened after writing pending to vault.meta, before PRAGMA rekey): clean up stale pending
        meta.pending = std::nullopt;
        (void)saveMeta(meta, nullptr);
    }

    if (!Migrations::apply(m_database.handle(), &err)) {
        m_database.close();
        scrubMemory(candidateKey.data(), candidateKey.size());
        return {VaultStatus::DatabaseError, err, 0};
    }

    m_activeKey = std::move(candidateKey);
    m_activeKdf = meta.main;
    m_consecutiveFailures = 0;
    m_backoffUntilUtcMs = 0;

    emit vaultUnlocked();
    return {VaultStatus::Ok, QString(), 0};
}

bool VaultService::verifyCurrentPassphrase(const SecureByteBuffer& passphrase) const {
    if (!isUnlocked()) {
        return false;
    }
    SecureByteBuffer derived = KeyDerivation::deriveKey(passphrase, m_activeKdf);
    const bool match = KeyDerivation::constantTimeEquals(derived, m_activeKey);
    if (!derived.empty()) {
        scrubMemory(derived.data(), derived.size());
    }
    return match;
}

VaultResult VaultService::changePassphrase(const SecureByteBuffer& currentPassphrase,
                                           const SecureByteBuffer& newPassphrase,
                                           const std::optional<KdfParams>& customKdf,
                                           RekeyCrashSimulation crashSim) {
    if (!isUnlocked()) {
        return {VaultStatus::DatabaseError, QStringLiteral("Vault is currently locked."), 0};
    }

    // Step 1 (§2.4): re-derive current passphrase and compare in constant time
    if (!verifyCurrentPassphrase(currentPassphrase)) {
        return {VaultStatus::IncorrectPassphrase, QStringLiteral("Incorrect passphrase"), 0};
    }

    const QString lenCheck = QString::fromUtf8(reinterpret_cast<const char*>(newPassphrase.data()),
                                               static_cast<qsizetype>(newPassphrase.size()));
    if (lenCheck.size() < 10) {
        return {VaultStatus::WeakPassphrase, QStringLiteral("New passphrase must be at least 10 characters."), 0};
    }

    VaultMeta meta;
    QString err;
    if (!loadMeta(meta, &err)) {
        return {VaultStatus::InvalidMetadata, err, 0};
    }

    // Step 2 (§2.4): generate fresh salt & derive new key
    KdfParams nextKdf = customKdf.has_value() ? *customKdf : KeyDerivation::createDefaultParams();
    nextKdf.salt = KeyDerivation::generateSalt();
    if (!KeyDerivation::validateParams(nextKdf, &err)) {
        return {VaultStatus::InvalidMetadata, err, 0};
    }

    SecureByteBuffer nextKey = KeyDerivation::deriveKey(newPassphrase, nextKdf);
    if (nextKey.size() != KeyDerivation::kKeyBytes) {
        return {VaultStatus::InvalidMetadata, QStringLiteral("Failed to derive new key."), 0};
    }

    // Step 3 (§2.4): write vault.meta with `pending` while keeping old salt as `main`
    meta.pending = nextKdf;
    if (!saveMeta(meta, &err)) {
        scrubMemory(nextKey.data(), nextKey.size());
        return {VaultStatus::IoError, err, 0};
    }

    if (crashSim == RekeyCrashSimulation::StopAfterPendingMetaWrite) {
        scrubMemory(nextKey.data(), nextKey.size());
        return {VaultStatus::Ok, QStringLiteral("Simulated crash after Step 3"), 0};
    }

    // Step 4 (§2.4): PRAGMA rekey
    if (!m_database.rekey(nextKey, &err)) {
        meta.pending = std::nullopt;
        (void)saveMeta(meta, nullptr);
        scrubMemory(nextKey.data(), nextKey.size());
        return {VaultStatus::DatabaseError, err, 0};
    }

    if (crashSim == RekeyCrashSimulation::StopAfterPragmaRekey) {
        scrubMemory(m_activeKey.data(), m_activeKey.size());
        m_activeKey = std::move(nextKey);
        m_activeKdf = nextKdf;
        return {VaultStatus::Ok, QStringLiteral("Simulated crash after Step 4"), 0};
    }

    // Step 5 (§2.4): promote new salt/params to main and clear pending
    meta.main = nextKdf;
    meta.pending = std::nullopt;
    if (!saveMeta(meta, &err)) {
        // Even if Step 5 fails on disk, DB is rekeyed and `pending` holds nextKdf so unlock recovery works
        scrubMemory(m_activeKey.data(), m_activeKey.size());
        m_activeKey = std::move(nextKey);
        m_activeKdf = nextKdf;
        return {VaultStatus::IoError, err, 0};
    }

    scrubMemory(m_activeKey.data(), m_activeKey.size());
    m_activeKey = std::move(nextKey);
    m_activeKdf = nextKdf;
    return {VaultStatus::Ok, QString(), 0};
}

VaultResult VaultService::exportBackup(const QString& destFilePath,
                                       const SecureByteBuffer& backupPassphrase,
                                       const std::optional<KdfParams>& customKdf) {
    if (!isUnlocked()) {
        return {VaultStatus::DatabaseError, QStringLiteral("Vault must be unlocked before exporting a backup."), 0};
    }

    const QString lenCheck = QString::fromUtf8(reinterpret_cast<const char*>(backupPassphrase.data()),
                                               static_cast<qsizetype>(backupPassphrase.size()));
    if (lenCheck.size() < 10) {
        return {VaultStatus::WeakPassphrase, QStringLiteral("Backup passphrase must be at least 10 characters."), 0};
    }

    KdfParams backupKdf = customKdf.has_value() ? *customKdf : KeyDerivation::createDefaultParams();
    backupKdf.salt = KeyDerivation::generateSalt();

    QString err;
    if (!KeyDerivation::validateParams(backupKdf, &err)) {
        return {VaultStatus::InvalidMetadata, err, 0};
    }

    SecureByteBuffer backupKey = KeyDerivation::deriveKey(backupPassphrase, backupKdf);
    const QString tmpCipherPath = QDir(m_dataDir).filePath(
        QStringLiteral("backup_export_%1.tmp").arg(QUuid::createUuid().toString(QUuid::Id128)));

    const bool exported = m_database.exportEncryptedCopy(tmpCipherPath, backupKey, &err);
    scrubMemory(backupKey.data(), backupKey.size());
    if (!exported) {
        bestEffortOverwriteAndRemove(tmpCipherPath);
        return {VaultStatus::DatabaseError, err, 0};
    }

    QFile tmpDbFile(tmpCipherPath);
    if (!tmpDbFile.open(QIODevice::ReadOnly)) {
        bestEffortOverwriteAndRemove(tmpCipherPath);
        return {VaultStatus::IoError, QStringLiteral("Failed to read temporary encrypted backup."), 0};
    }

    const QByteArray headerJson = QJsonDocument(kdfToJson(backupKdf)).toJson(QJsonDocument::Compact);
    const quint16 fmtBe = qToBigEndian<quint16>(kBackupFormatVersion);
    const quint32 lenBe = qToBigEndian<quint32>(static_cast<quint32>(headerJson.size()));

    QSaveFile out(destFilePath);
    if (!out.open(QIODevice::WriteOnly)) {
        tmpDbFile.close();
        bestEffortOverwriteAndRemove(tmpCipherPath);
        return {VaultStatus::IoError, QStringLiteral("Cannot open destination backup path for writing."), 0};
    }

    out.write(kBackupMagic, 4);
    out.write(reinterpret_cast<const char*>(&fmtBe), sizeof(fmtBe));
    out.write(reinterpret_cast<const char*>(&lenBe), sizeof(lenBe));
    out.write(headerJson);

    QByteArray chunk(65536, Qt::Uninitialized);
    while (!tmpDbFile.atEnd()) {
        const qint64 n = tmpDbFile.read(chunk.data(), chunk.size());
        if (n < 0 || out.write(chunk.constData(), n) != n) {
            out.cancelWriting();
            tmpDbFile.close();
            bestEffortOverwriteAndRemove(tmpCipherPath);
            return {VaultStatus::IoError, QStringLiteral("I/O error while streaming encrypted backup."), 0};
        }
    }
    tmpDbFile.close();
    bestEffortOverwriteAndRemove(tmpCipherPath);

    if (!out.commit()) {
        return {VaultStatus::IoError, QStringLiteral("Failed to commit backup file atomically."), 0};
    }

    return {VaultStatus::Ok, QString(), 0};
}

VaultResult VaultService::importBackup(const QString& sourceFilePath,
                                       const SecureByteBuffer& backupPassphrase) {
    if (!isUnlocked()) {
        return {VaultStatus::DatabaseError, QStringLiteral("Vault must be unlocked before importing a backup."), 0};
    }

    QFile src(sourceFilePath);
    if (!src.open(QIODevice::ReadOnly)) {
        return {VaultStatus::IoError, QStringLiteral("Cannot open backup file."), 0};
    }

    char magic[4]{};
    quint16 fmtBe = 0;
    quint32 lenBe = 0;
    if (src.read(magic, 4) != 4 ||
        std::memcmp(magic, kBackupMagic, 4) != 0 ||
        src.read(reinterpret_cast<char*>(&fmtBe), sizeof(fmtBe)) != sizeof(fmtBe) ||
        src.read(reinterpret_cast<char*>(&lenBe), sizeof(lenBe)) != sizeof(lenBe)) {
        return {VaultStatus::InvalidMetadata, QStringLiteral("Not a valid MoodBoost .mbbackup file."), 0};
    }

    const quint16 fmt = qFromBigEndian<quint16>(fmtBe);
    const quint32 headerLen = qFromBigEndian<quint32>(lenBe);
    if (fmt != kBackupFormatVersion || headerLen == 0 || headerLen > kMaxBackupHeaderBytes) {
        return {VaultStatus::InvalidMetadata, QStringLiteral("Unsupported or corrupted .mbbackup header."), 0};
    }

    const QByteArray headerBytes = src.read(headerLen);
    if (static_cast<quint32>(headerBytes.size()) != headerLen) {
        return {VaultStatus::InvalidMetadata, QStringLiteral("Truncated .mbbackup header."), 0};
    }

    QJsonParseError jErr{};
    const QJsonDocument headerDoc = QJsonDocument::fromJson(headerBytes, &jErr);
    if (jErr.error != QJsonParseError::NoError || !headerDoc.isObject()) {
        return {VaultStatus::InvalidMetadata, QStringLiteral("Invalid JSON header in .mbbackup."), 0};
    }

    KdfParams backupKdf;
    QString err;
    if (!kdfFromJson(headerDoc.object(), backupKdf, &err)) {
        return {VaultStatus::InvalidMetadata, err, 0};
    }

    const QString tmpExtracted = QDir(m_dataDir).filePath(
        QStringLiteral("import_src_%1.tmp").arg(QUuid::createUuid().toString(QUuid::Id128)));
    const QString tmpRekeyed = QDir(m_dataDir).filePath(
        QStringLiteral("import_rekey_%1.tmp").arg(QUuid::createUuid().toString(QUuid::Id128)));

    {
        QFile tmpOut(tmpExtracted);
        if (!tmpOut.open(QIODevice::WriteOnly)) {
            return {VaultStatus::IoError, QStringLiteral("Failed to create temporary import file."), 0};
        }
        QByteArray chunk(65536, Qt::Uninitialized);
        qint64 totalWritten = 0;
        while (!src.atEnd()) {
            const qint64 n = src.read(chunk.data(), chunk.size());
            if (n < 0 || tmpOut.write(chunk.constData(), n) != n) {
                tmpOut.close();
                bestEffortOverwriteAndRemove(tmpExtracted);
                return {VaultStatus::IoError, QStringLiteral("Failed reading backup payload."), 0};
            }
            totalWritten += n;
        }
        tmpOut.flush();
        tmpOut.close();
        if (totalWritten < 1024) {
            bestEffortOverwriteAndRemove(tmpExtracted);
            return {VaultStatus::IntegrityFailure, QStringLiteral("Backup database payload is empty or truncated."), 0};
        }
    }

    if (!Database::isFileEncryptedOnDisk(tmpExtracted)) {
        bestEffortOverwriteAndRemove(tmpExtracted);
        return {VaultStatus::IntegrityFailure, QStringLiteral("Backup payload is not encrypted."), 0};
    }

    SecureByteBuffer backupKey = KeyDerivation::deriveKey(backupPassphrase, backupKdf);
    Database stagingDb;
    const DbOpenStatus stStatus = stagingDb.openEncrypted(tmpExtracted, backupKey, &err);
    scrubMemory(backupKey.data(), backupKey.size());

    if (stStatus == DbOpenStatus::IncorrectPassphrase) {
        bestEffortOverwriteAndRemove(tmpExtracted);
        return {VaultStatus::IncorrectPassphrase, QStringLiteral("Incorrect backup passphrase or tampered header."), 0};
    }
    if (stStatus != DbOpenStatus::Ok) {
        bestEffortOverwriteAndRemove(tmpExtracted);
        return {VaultStatus::IntegrityFailure, err, 0};
    }

    // Verify per-page HMAC integrity (`PRAGMA cipher_integrity_check;`) and schema version (§2.5)
    if (!stagingDb.checkCipherIntegrity(&err)) {
        stagingDb.close();
        bestEffortOverwriteAndRemove(tmpExtracted);
        return {VaultStatus::IntegrityFailure, err, 0};
    }

    const int backupSchemaVer = Migrations::readUserVersion(stagingDb.handle());
    if (backupSchemaVer < 1 || backupSchemaVer > Migrations::kLatestVersion) {
        stagingDb.close();
        bestEffortOverwriteAndRemove(tmpExtracted);
        return {VaultStatus::InvalidMetadata,
                QStringLiteral("Backup schema version (%1) cannot be imported into this version (%2).")
                    .arg(backupSchemaVer)
                    .arg(Migrations::kLatestVersion),
                0};
    }

    // Re-export into `tmpRekeyed` encrypted with the CURRENT live vault key (§2.5)
    if (!stagingDb.exportEncryptedCopy(tmpRekeyed, m_activeKey, &err)) {
        stagingDb.close();
        bestEffortOverwriteAndRemove(tmpExtracted);
        bestEffortOverwriteAndRemove(tmpRekeyed);
        return {VaultStatus::DatabaseError, err, 0};
    }
    stagingDb.close();
    bestEffortOverwriteAndRemove(tmpExtracted);

    // Close live DB, atomically swap files, reopen with current vault key, and run migrations (§2.5)
    const QString livePath = databaseFilePath();
    const QString rollbackPath = livePath + QStringLiteral(".import_bak");
    m_database.close();

    QFile::remove(rollbackPath);
    if (QFile::exists(livePath) && !QFile::rename(livePath, rollbackPath)) {
        (void)m_database.openEncrypted(livePath, m_activeKey, nullptr);
        bestEffortOverwriteAndRemove(tmpRekeyed);
        return {VaultStatus::IoError, QStringLiteral("Could not swap active database file."), 0};
    }

    if (!QFile::rename(tmpRekeyed, livePath)) {
        QFile::rename(rollbackPath, livePath);
        (void)m_database.openEncrypted(livePath, m_activeKey, nullptr);
        bestEffortOverwriteAndRemove(tmpRekeyed);
        return {VaultStatus::IoError, QStringLiteral("Failed to move imported database into place."), 0};
    }

    if (m_database.openEncrypted(livePath, m_activeKey, &err) != DbOpenStatus::Ok ||
        !Migrations::apply(m_database.handle(), &err)) {
        m_database.close();
        QFile::remove(livePath);
        QFile::rename(rollbackPath, livePath);
        (void)m_database.openEncrypted(livePath, m_activeKey, nullptr);
        return {VaultStatus::DatabaseError, err, 0};
    }

    bestEffortOverwriteAndRemove(rollbackPath);
    return {VaultStatus::Ok, QString(), 0};
}

VaultResult VaultService::importBackupToVaultFile(const QString& sourceFilePath,
                                                  const SecureByteBuffer& backupPassphrase,
                                                  const QString& destDbFilePath) {
    QFile src(sourceFilePath);
    if (!src.open(QIODevice::ReadOnly)) {
        return {VaultStatus::IoError, QStringLiteral("Cannot open backup file."), 0};
    }

    char magic[4]{};
    quint16 fmtBe = 0;
    quint32 lenBe = 0;
    if (src.read(magic, 4) != 4 ||
        std::memcmp(magic, kBackupMagic, 4) != 0 ||
        src.read(reinterpret_cast<char*>(&fmtBe), sizeof(fmtBe)) != sizeof(fmtBe) ||
        src.read(reinterpret_cast<char*>(&lenBe), sizeof(lenBe)) != sizeof(lenBe)) {
        return {VaultStatus::InvalidMetadata, QStringLiteral("Not a valid MoodBoost .mbbackup file."), 0};
    }

    const quint16 fmt = qFromBigEndian<quint16>(fmtBe);
    const quint32 headerLen = qFromBigEndian<quint32>(lenBe);
    if (fmt != kBackupFormatVersion || headerLen == 0 || headerLen > kMaxBackupHeaderBytes) {
        return {VaultStatus::InvalidMetadata, QStringLiteral("Unsupported or corrupted .mbbackup header."), 0};
    }

    const QByteArray headerBytes = src.read(headerLen);
    if (static_cast<quint32>(headerBytes.size()) != headerLen) {
        return {VaultStatus::InvalidMetadata, QStringLiteral("Truncated .mbbackup header."), 0};
    }

    QJsonParseError jErr{};
    const QJsonDocument headerDoc = QJsonDocument::fromJson(headerBytes, &jErr);
    if (jErr.error != QJsonParseError::NoError || !headerDoc.isObject()) {
        return {VaultStatus::InvalidMetadata, QStringLiteral("Invalid JSON header in .mbbackup."), 0};
    }

    KdfParams backupKdf;
    QString err;
    if (!kdfFromJson(headerDoc.object(), backupKdf, &err)) {
        return {VaultStatus::InvalidMetadata, err, 0};
    }

    const QString targetDb = destDbFilePath.trimmed().isEmpty()
                                 ? QDir(m_dataDir).filePath(QStringLiteral("moodboost.db"))
                                 : QDir::cleanPath(QFileInfo(destDbFilePath.trimmed()).absoluteFilePath());
    QDir().mkpath(QFileInfo(targetDb).absolutePath());

    const QString tmpExtracted = QDir(m_dataDir).filePath(
        QStringLiteral("restore_src_%1.tmp").arg(QUuid::createUuid().toString(QUuid::Id128)));

    {
        QFile tmpOut(tmpExtracted);
        if (!tmpOut.open(QIODevice::WriteOnly)) {
            return {VaultStatus::IoError, QStringLiteral("Failed to create temporary restore file."), 0};
        }
        QByteArray chunk(65536, Qt::Uninitialized);
        qint64 totalWritten = 0;
        while (!src.atEnd()) {
            const qint64 n = src.read(chunk.data(), chunk.size());
            if (n < 0 || tmpOut.write(chunk.constData(), n) != n) {
                tmpOut.close();
                bestEffortOverwriteAndRemove(tmpExtracted);
                return {VaultStatus::IoError, QStringLiteral("Failed reading backup payload."), 0};
            }
            totalWritten += n;
        }
        tmpOut.flush();
        tmpOut.close();
        if (totalWritten < 1024) {
            bestEffortOverwriteAndRemove(tmpExtracted);
            return {VaultStatus::IntegrityFailure, QStringLiteral("Backup database payload is empty or truncated."), 0};
        }
    }

    if (!Database::isFileEncryptedOnDisk(tmpExtracted)) {
        bestEffortOverwriteAndRemove(tmpExtracted);
        return {VaultStatus::IntegrityFailure, QStringLiteral("Backup payload is not encrypted."), 0};
    }

    SecureByteBuffer backupKey = KeyDerivation::deriveKey(backupPassphrase, backupKdf);
    Database stagingDb;
    const DbOpenStatus stStatus = stagingDb.openEncrypted(tmpExtracted, backupKey, &err);
    if (stStatus == DbOpenStatus::IncorrectPassphrase) {
        scrubMemory(backupKey.data(), backupKey.size());
        bestEffortOverwriteAndRemove(tmpExtracted);
        return {VaultStatus::IncorrectPassphrase, QStringLiteral("Incorrect backup passphrase or tampered header."), 0};
    }
    if (stStatus != DbOpenStatus::Ok || !stagingDb.checkCipherIntegrity(&err)) {
        stagingDb.close();
        scrubMemory(backupKey.data(), backupKey.size());
        bestEffortOverwriteAndRemove(tmpExtracted);
        return {VaultStatus::IntegrityFailure, err, 0};
    }

    const int backupSchemaVer = Migrations::readUserVersion(stagingDb.handle());
    if (backupSchemaVer < 1 || backupSchemaVer > Migrations::kLatestVersion) {
        stagingDb.close();
        scrubMemory(backupKey.data(), backupKey.size());
        bestEffortOverwriteAndRemove(tmpExtracted);
        return {VaultStatus::InvalidMetadata,
                QStringLiteral("Backup schema version (%1) cannot be imported into this version (%2).")
                    .arg(backupSchemaVer)
                    .arg(Migrations::kLatestVersion),
                0};
    }
    stagingDb.close();

    // Switch VaultService to targetDb, write companion meta + encrypted DB, and unlock immediately
    const VaultUiPrefs currentUi = readUiPrefs();
    setVaultFilePath(targetDb);

    QFile::remove(targetDb);
    if (!QFile::rename(tmpExtracted, targetDb)) {
        if (!QFile::copy(tmpExtracted, targetDb)) {
            scrubMemory(backupKey.data(), backupKey.size());
            bestEffortOverwriteAndRemove(tmpExtracted);
            return {VaultStatus::IoError, QStringLiteral("Failed to write restored vault database."), 0};
        }
        bestEffortOverwriteAndRemove(tmpExtracted);
    }

    VaultMeta newMeta;
    newMeta.format = 2;
    newMeta.main = backupKdf;
    newMeta.ui = currentUi;
    if (!saveMeta(newMeta, &err)) {
        scrubMemory(backupKey.data(), backupKey.size());
        return {VaultStatus::IoError, err, 0};
    }

    if (m_database.openEncrypted(targetDb, backupKey, &err) != DbOpenStatus::Ok ||
        !Migrations::apply(m_database.handle(), &err)) {
        m_database.close();
        scrubMemory(backupKey.data(), backupKey.size());
        return {VaultStatus::DatabaseError, err, 0};
    }

    m_activeKey = std::move(backupKey);
    m_activeKdf = backupKdf;
    recordRecentVault(targetDb);
    emit vaultUnlocked();
    return {VaultStatus::Ok, QString(), 0};
}

void VaultService::lockVault() noexcept {
    const bool wasOpen = m_database.isOpen() || !m_activeKey.empty();
    m_database.close();
    if (!m_activeKey.empty()) {
        scrubMemory(m_activeKey.data(), m_activeKey.size());
        m_activeKey.clear();
    }
    if (!m_activeKdf.salt.isEmpty()) {
        scrubMemory(m_activeKdf.salt.data(), static_cast<std::size_t>(m_activeKdf.salt.size()));
        m_activeKdf.salt.clear();
    }
    if (wasOpen) {
        emit vaultLocked();
    }
}

void VaultService::bestEffortOverwriteAndRemove(const QString& path) {
    if (!QFileInfo::exists(path)) {
        return;
    }
    QFile file(path);
    if (file.open(QIODevice::ReadWrite)) {
        const qint64 sz = file.size();
        file.seek(0);
        QByteArray randBuf(32768, Qt::Uninitialized);
        qint64 remaining = sz;
        while (remaining > 0) {
            const qint64 chunk = std::min<qint64>(remaining, randBuf.size());
            KeyDerivation::fillRandomBytes(reinterpret_cast<uint8_t*>(randBuf.data()), static_cast<std::size_t>(chunk));
            if (file.write(randBuf.constData(), chunk) <= 0) {
                break;
            }
            remaining -= chunk;
        }
        file.flush();
        file.close();
        scrubMemory(randBuf.data(), static_cast<std::size_t>(randBuf.size()));
    }
    QFile::remove(path);
}

VaultResult VaultService::secureWipe(const SecureByteBuffer& currentPassphrase, const QString& confirmationWord) {
    if (confirmationWord != QStringLiteral("DELETE")) {
        return {VaultStatus::InvalidMetadata, QStringLiteral("Type DELETE in uppercase to confirm secure wipe."), 0};
    }
    if (!verifyCurrentPassphrase(currentPassphrase)) {
        return {VaultStatus::IncorrectPassphrase, QStringLiteral("Incorrect passphrase"), 0};
    }

    lockVault();

    // Overwrite and remove DB, journal/WAL/SHM sidecars, vault.meta, and leftover temp files (§2.7)
    const QString dbBase = databaseFilePath();
    const QStringList fixedTargets = {
        dbBase,
        dbBase + QStringLiteral("-journal"),
        dbBase + QStringLiteral("-wal"),
        dbBase + QStringLiteral("-shm"),
        dbBase + QStringLiteral(".import_bak"),
        metaFilePath()
    };
    for (const QString& target : fixedTargets) {
        bestEffortOverwriteAndRemove(target);
    }

    QDir dir(m_dataDir);
    const QFileInfoList leftovers = dir.entryInfoList(
        {QStringLiteral("vault.meta*"), QStringLiteral("*.tmp"), QStringLiteral("*.bak")},
        QDir::Files | QDir::Hidden);
    for (const QFileInfo& info : leftovers) {
        bestEffortOverwriteAndRemove(info.absoluteFilePath());
    }

    m_consecutiveFailures = 0;
    m_backoffUntilUtcMs = 0;
    emit vaultWiped();
    return {VaultStatus::Ok, QString(), 0};
}

} // namespace moodboost
