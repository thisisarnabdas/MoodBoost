// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/Database.h"
#include "core/KeyDerivation.h"
#include "core/SecureBuffer.h"
#include "core/Types.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <optional>

namespace moodboost {

enum class VaultStatus {
    Ok,
    IncorrectPassphrase,
    BackoffActive,
    InvalidMetadata,
    WeakPassphrase,
    IntegrityFailure,
    DatabaseError,
    IoError
};

enum class RekeyCrashSimulation {
    None,
    StopAfterPendingMetaWrite, // Simulates crash right after Step 3 of §2.4
    StopAfterPragmaRekey       // Simulates crash right after Step 4 of §2.4
};

struct VaultResult {
    VaultStatus status = VaultStatus::Ok;
    QString errorMessage;
    int retryAfterSeconds = 0;

    bool ok() const noexcept { return status == VaultStatus::Ok; }
};

class VaultService : public QObject {
    Q_OBJECT

public:
    explicit VaultService(const QString& dataDir = QString(), QObject* parent = nullptr);
    ~VaultService() override;

    QString dataDirectory() const { return m_dataDir; }
    QString metaFilePath() const;
    QString databaseFilePath() const;

    /// Switches the active vault target to a user-chosen `.db` file (or restores default if empty).
    void setVaultFilePath(const QString& dbFilePath);
    void resetToDefaultVault();

    /// Non-sensitive list of recently opened vault `.db` paths (stored in `<dataDir>/recent_vaults.json`).
    QStringList recentVaultPaths() const;
    void recordRecentVault(const QString& dbFilePath) const;

    bool vaultExists() const;
    bool isUnlocked() const noexcept;

    /// Reads and validates `vault.meta` (including minimum Argon2id parameter checks).
    bool loadMeta(VaultMeta& outMeta, QString* errorOut = nullptr) const;
    /// Atomically writes `vault.meta` via `QSaveFile`.
    bool saveMeta(const VaultMeta& meta, QString* errorOut = nullptr) const;

    /// Reads or updates the non-sensitive `ui` block in `vault.meta` (usable before unlock per §2.3).
    VaultUiPrefs readUiPrefs() const;
    bool updateUiPrefs(const VaultUiPrefs& prefs, QString* errorOut = nullptr);

    /// Creates a brand-new encrypted vault (`vault.meta` + `moodboost.db`), runs migrations, and stores optional display name.
    VaultResult createVault(const SecureByteBuffer& passphrase,
                            const QString& initialDisplayName = QString(),
                            const std::optional<KdfParams>& customKdf = std::nullopt);

    /// Unlocks an existing vault; handles crash-recovery promotion if `pending` salt succeeds (§2.4),
    /// and enforces exponential delay after 5 consecutive failures (§2.1).
    VaultResult unlockVault(const SecureByteBuffer& passphrase);

    /// Verifies `passphrase` against the currently unlocked vault key in constant time.
    bool verifyCurrentPassphrase(const SecureByteBuffer& passphrase) const;

    /// Crash-safe two-phase `PRAGMA rekey` (§2.4).
    VaultResult changePassphrase(const SecureByteBuffer& currentPassphrase,
                                 const SecureByteBuffer& newPassphrase,
                                 const std::optional<KdfParams>& customKdf = std::nullopt,
                                 RekeyCrashSimulation crashSim = RekeyCrashSimulation::None);

    /// Encrypted `.mbbackup` export (`[MBBK][u16=1][u32 len][JSON][SQLCipher DB]`, §2.5).
    VaultResult exportBackup(const QString& destFilePath,
                             const SecureByteBuffer& backupPassphrase,
                             const std::optional<KdfParams>& customKdf = std::nullopt);

    /// Encrypted `.mbbackup` import with `PRAGMA cipher_integrity_check` and atomic rekeyed swap (§2.5).
    VaultResult importBackup(const QString& sourceFilePath,
                             const SecureByteBuffer& backupPassphrase);

    /// Restores an encrypted `.mbbackup` directly into a target `.db` vault file (usable from Welcome screen without unlocking first).
    VaultResult importBackupToVaultFile(const QString& sourceFilePath,
                                        const SecureByteBuffer& backupPassphrase,
                                        const QString& destDbFilePath);

    /// Locks the vault: commits & closes DB and scrubs in-memory 256-bit key material.
    void lockVault() noexcept;

    /// Best-effort single-pass random overwrite + deletion of DB, sidecar journal/WAL/SHM, meta, and temp files (§2.7).
    VaultResult secureWipe(const SecureByteBuffer& currentPassphrase, const QString& confirmationWord);

    int consecutiveFailures() const noexcept { return m_consecutiveFailures; }
    int remainingBackoffSeconds() const noexcept;

    Database& database() { return m_database; }
    const Database& database() const { return m_database; }

signals:
    void vaultUnlocked();
    void vaultLocked();
    void vaultWiped();
    void uiPrefsChanged(const moodboost::VaultUiPrefs& prefs);

private:
    static QByteArray serializeMetaJson(const VaultMeta& meta);
    static bool parseMetaJson(const QByteArray& raw, VaultMeta& outMeta, QString* errorOut);
    static void bestEffortOverwriteAndRemove(const QString& path);

    QString m_dataDir;
    QString m_customDbPath;
    Database m_database;
    SecureByteBuffer m_activeKey;
    KdfParams m_activeKdf;
    int m_consecutiveFailures = 0;
    qint64 m_backoffUntilUtcMs = 0;
};

} // namespace moodboost
