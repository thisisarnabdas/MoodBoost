// SPDX-License-Identifier: GPL-3.0-or-later
#include <QtTest>

#include "core/Database.h"
#include "core/KeyDerivation.h"
#include "core/SecureBuffer.h"
#include "core/Types.h"
#include "core/VaultService.h"
#include "repositories/MoodRepository.h"

#include <QByteArray>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <memory>

using namespace moodboost;

namespace {

SecureByteBuffer makeSecret(const char* utf8) {
    QString s = QString::fromUtf8(utf8);
    return secureFromQStringAndClear(s);
}

struct CipherSimulationResetGuard {
    ~CipherSimulationResetGuard() {
        Database::setSimulateMissingCipherForTests(false);
    }
};

} // namespace

class TestSecurity : public QObject {
    Q_OBJECT

private slots:
    void testSqlCipherStartupSelfCheck();
    void testArgon2idValidationAndDowngradeRejection();
    void testVaultCreateUnlockEncryptionAndWrongPassphrase();
    void testRekeyCrashRecoveryAfterPendingMetaWrite();
    void testRekeyCrashRecoveryAfterPragmaRekey();
    void testBackupExportImportRoundTripAndTamperRejection();
};

void TestSecurity::testSqlCipherStartupSelfCheck() {
    CipherSimulationResetGuard guard;

    QString version;
    QVERIFY(Database::verifySqlCipherLinked(&version));
    QVERIFY(!version.trimmed().isEmpty());

    Database::setSimulateMissingCipherForTests(true);
    QString simulatedVersion;
    QVERIFY(!Database::verifySqlCipherLinked(&simulatedVersion));

    Database::setSimulateMissingCipherForTests(false);
    QString restoredVersion;
    QVERIFY(Database::verifySqlCipherLinked(&restoredVersion));
    QVERIFY(!restoredVersion.trimmed().isEmpty());
}

void TestSecurity::testArgon2idValidationAndDowngradeRejection() {
    KdfParams minParams = KeyDerivation::createMinimumTestParams();
    if (minParams.salt.isEmpty()) {
        minParams.salt = KeyDerivation::generateSalt();
    }
    QCOMPARE(minParams.mKib, KeyDerivation::kMinMemoryKib);
    QCOMPARE(minParams.t, KeyDerivation::kMinIterations);
    QCOMPARE(minParams.p, KeyDerivation::kMinParallelism);
    QVERIFY(KeyDerivation::validateParams(minParams));

    KdfParams defaultParams = KeyDerivation::createDefaultParams();
    if (defaultParams.salt.isEmpty()) {
        defaultParams.salt = KeyDerivation::generateSalt();
    }
    QCOMPARE(defaultParams.mKib, KeyDerivation::kDefaultMemoryKib);
    QCOMPARE(defaultParams.t, KeyDerivation::kDefaultIterations);
    QCOMPARE(defaultParams.p, KeyDerivation::kDefaultParallelism);
    QVERIFY(KeyDerivation::validateParams(defaultParams));

    // Reject downgraded memory cost (< 64 MiB)
    {
        KdfParams bad = minParams;
        bad.mKib = 32768;
        QVERIFY(!KeyDerivation::validateParams(bad));
    }

    // Reject downgraded iterations (< 2)
    {
        KdfParams bad = minParams;
        bad.t = 1;
        QVERIFY(!KeyDerivation::validateParams(bad));
    }

    // Reject invalid parallelism (< 1)
    {
        KdfParams bad = minParams;
        bad.p = 0;
        QVERIFY(!KeyDerivation::validateParams(bad));
    }

    // Reject wrong salt length
    {
        KdfParams bad = minParams;
        bad.salt = QByteArray(8, '\x01');
        QVERIFY(!KeyDerivation::validateParams(bad));

        bad.salt.clear();
        QVERIFY(!KeyDerivation::validateParams(bad));

        bad.salt = QByteArray(32, '\x02');
        QVERIFY(!KeyDerivation::validateParams(bad));
    }

    // Reject non-argon2id KDF
    {
        KdfParams bad = minParams;
        bad.kdf = QStringLiteral("pbkdf2");
        QVERIFY(!KeyDerivation::validateParams(bad));

        bad.kdf = QStringLiteral("argon2i");
        QVERIFY(!KeyDerivation::validateParams(bad));

        bad.kdf.clear();
        QVERIFY(!KeyDerivation::validateParams(bad));
    }

    // Tampered downgraded vault.meta must be rejected on unlockVault with InvalidMetadata
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    {
        VaultService vault(tmpDir.path());
        const VaultResult createRes = vault.createVault(
            makeSecret("CorrectHorseBattery99!"),
            QStringLiteral("Tester"),
            KeyDerivation::createMinimumTestParams());
        QVERIFY2(createRes.ok(), qPrintable(createRes.errorMessage));
        vault.lockVault();
    }

    QFile metaFile(tmpDir.filePath(QStringLiteral("vault.meta")));
    QVERIFY(metaFile.open(QIODevice::ReadOnly));
    const QByteArray rawMeta = metaFile.readAll();
    metaFile.close();

    QJsonParseError parseErr{};
    QJsonDocument doc = QJsonDocument::fromJson(rawMeta, &parseErr);
    QCOMPARE(parseErr.error, QJsonParseError::NoError);
    QVERIFY(doc.isObject());

    QJsonObject root = doc.object();
    root[QStringLiteral("m_kib")] = 32768;

    QVERIFY(metaFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
    metaFile.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    metaFile.close();

    VaultService tamperedVault(tmpDir.path());
    const VaultResult unlockRes = tamperedVault.unlockVault(makeSecret("CorrectHorseBattery99!"));
    QCOMPARE(unlockRes.status, VaultStatus::InvalidMetadata);
    QVERIFY(!tamperedVault.isUnlocked());
}

void TestSecurity::testVaultCreateUnlockEncryptionAndWrongPassphrase() {
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    VaultService vault(tmpDir.path());
    const VaultResult createRes = vault.createVault(
        makeSecret("CorrectHorseBattery99!"),
        QStringLiteral("SecurityUser"),
        KeyDerivation::createMinimumTestParams());
    QVERIFY2(createRes.ok(), qPrintable(createRes.errorMessage));
    QVERIFY(vault.isUnlocked());
    QVERIFY(vault.vaultExists());

    // On-disk DB must be SQLCipher-encrypted and must not start with plaintext SQLite header
    QVERIFY(Database::isFileEncryptedOnDisk(vault.databaseFilePath()));
    {
        QFile dbFile(vault.databaseFilePath());
        QVERIFY(dbFile.open(QIODevice::ReadOnly));
        const QByteArray header = dbFile.read(16);
        QCOMPARE(header.size(), 16);
        QVERIFY(!header.startsWith("SQLite format 3"));
    }

    // Insert a MoodEntry while unlocked
    qint64 insertedId = 0;
    {
        MoodRepository moodRepo(vault.database());
        MoodEntry entry;
        entry.moodKey = QStringLiteral("happy");
        entry.valence = 2;
        entry.note = QStringLiteral("Vault encryption round-trip check");
        entry.createdAt = 1773000000000LL;
        entry.tzOffsetMin = 60;
        insertedId = moodRepo.insert(entry);
        QVERIFY(insertedId > 0);
    }

    vault.lockVault();
    QVERIFY(!vault.isUnlocked());

    // Wrong passphrase must fail with IncorrectPassphrase
    const VaultResult wrongRes = vault.unlockVault(makeSecret("WrongPassphrase123!"));
    QCOMPARE(wrongRes.status, VaultStatus::IncorrectPassphrase);
    QVERIFY(!vault.isUnlocked());

    // Correct passphrase must unlock and read back the MoodEntry
    const VaultResult unlockRes = vault.unlockVault(makeSecret("CorrectHorseBattery99!"));
    QVERIFY2(unlockRes.ok(), qPrintable(unlockRes.errorMessage));
    QVERIFY(vault.isUnlocked());

    MoodRepository moodRepoAfter(vault.database());
    const auto loaded = moodRepoAfter.findById(insertedId);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->moodKey, QStringLiteral("happy"));
    QCOMPARE(loaded->valence, 2);
    QCOMPARE(loaded->note, QStringLiteral("Vault encryption round-trip check"));
}

void TestSecurity::testRekeyCrashRecoveryAfterPendingMetaWrite() {
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const char* oldPass = "OldStrongPassphrase99!";
    const char* newPass = "NewStrongPassphrase99!";
    qint64 entryId = 0;

    {
        VaultService vault(tmpDir.path());
        const VaultResult createRes = vault.createVault(
            makeSecret(oldPass),
            QStringLiteral("RekeyUser1"),
            KeyDerivation::createMinimumTestParams());
        QVERIFY2(createRes.ok(), qPrintable(createRes.errorMessage));

        MoodRepository moodRepo(vault.database());
        MoodEntry entry;
        entry.moodKey = QStringLiteral("calm");
        entry.valence = 1;
        entry.note = QStringLiteral("Persisted before pending meta crash");
        entry.createdAt = 1773000100000LL;
        entry.tzOffsetMin = -300;
        entryId = moodRepo.insert(entry);
        QVERIFY(entryId > 0);

        // Simulate crash immediately after writing pending KDF params to vault.meta (before PRAGMA rekey)
        Q_UNUSED(vault.changePassphrase(
            makeSecret(oldPass),
            makeSecret(newPass),
            KeyDerivation::createMinimumTestParams(),
            RekeyCrashSimulation::StopAfterPendingMetaWrite));
    }

    // Recreate VaultService on the same directory and unlock with OLD passphrase
    VaultService recovered(tmpDir.path());
    const VaultResult unlockRes = recovered.unlockVault(makeSecret(oldPass));
    QVERIFY2(unlockRes.ok(), qPrintable(unlockRes.errorMessage));
    QVERIFY(recovered.isUnlocked());

    MoodRepository moodRepo(recovered.database());
    const auto loaded = moodRepo.findById(entryId);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->moodKey, QStringLiteral("calm"));
    QCOMPARE(loaded->note, QStringLiteral("Persisted before pending meta crash"));
}

void TestSecurity::testRekeyCrashRecoveryAfterPragmaRekey() {
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const char* oldPass = "OldVaultPassphrase2026!";
    const char* newPass = "NewVaultPassphrase2026!";
    qint64 entryId = 0;

    {
        VaultService vault(tmpDir.path());
        const VaultResult createRes = vault.createVault(
            makeSecret(oldPass),
            QStringLiteral("RekeyUser2"),
            KeyDerivation::createMinimumTestParams());
        QVERIFY2(createRes.ok(), qPrintable(createRes.errorMessage));

        MoodRepository moodRepo(vault.database());
        MoodEntry entry;
        entry.moodKey = QStringLiteral("grateful");
        entry.valence = 2;
        entry.note = QStringLiteral("Must survive PRAGMA rekey crash");
        entry.createdAt = 1773000200000LL;
        entry.tzOffsetMin = 360;
        entryId = moodRepo.insert(entry);
        QVERIFY(entryId > 0);

        // Simulate crash immediately after PRAGMA rekey succeeded (vault.meta still has main=old, pending=new)
        Q_UNUSED(vault.changePassphrase(
            makeSecret(oldPass),
            makeSecret(newPass),
            KeyDerivation::createMinimumTestParams(),
            RekeyCrashSimulation::StopAfterPragmaRekey));
    }

    VaultService recovered(tmpDir.path());
    VaultMeta preUnlockMeta;
    QVERIFY(recovered.loadMeta(preUnlockMeta));
    QVERIFY(preUnlockMeta.pending.has_value());
    const QByteArray expectedPromotedSalt = preUnlockMeta.pending->salt;

    // Unlock with NEW passphrase must succeed, promote pending -> main, clear pending, and preserve data
    const VaultResult unlockRes = recovered.unlockVault(makeSecret(newPass));
    QVERIFY2(unlockRes.ok(), qPrintable(unlockRes.errorMessage));
    QVERIFY(recovered.isUnlocked());

    VaultMeta postUnlockMeta;
    QVERIFY(recovered.loadMeta(postUnlockMeta));
    QVERIFY(!postUnlockMeta.pending.has_value());
    QCOMPARE(postUnlockMeta.main.salt, expectedPromotedSalt);

    MoodRepository moodRepo(recovered.database());
    const auto loaded = moodRepo.findById(entryId);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->moodKey, QStringLiteral("grateful"));
    QCOMPARE(loaded->note, QStringLiteral("Must survive PRAGMA rekey crash"));
}

void TestSecurity::testBackupExportImportRoundTripAndTamperRejection() {
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const char* vaultPass = "ActiveVaultPass2026!";
    const char* backupPass = "DistinctBackupPass2026!";
    const QString backupPath = tmpDir.filePath(QStringLiteral("vault_backup.mbbackup"));

    VaultService vault(tmpDir.path());
    const VaultResult createRes = vault.createVault(
        makeSecret(vaultPass),
        QStringLiteral("BackupUser"),
        KeyDerivation::createMinimumTestParams());
    QVERIFY2(createRes.ok(), qPrintable(createRes.errorMessage));

    qint64 originalId = 0;
    {
        MoodRepository moodRepo(vault.database());
        MoodEntry entry;
        entry.moodKey = QStringLiteral("happy");
        entry.valence = 2;
        entry.note = QStringLiteral("Original row before backup");
        entry.createdAt = 1773000300000LL;
        entry.tzOffsetMin = 60;
        originalId = moodRepo.insert(entry);
        QVERIFY(originalId > 0);
        QCOMPARE(moodRepo.totalCount(), 1);
    }

    const VaultResult exportRes = vault.exportBackup(
        backupPath,
        makeSecret(backupPass),
        KeyDerivation::createMinimumTestParams());
    QVERIFY2(exportRes.ok(), qPrintable(exportRes.errorMessage));
    QVERIFY(QFile::exists(backupPath));

    // Mutate the live database after export
    {
        MoodRepository moodRepo(vault.database());
        MoodEntry extra;
        extra.moodKey = QStringLiteral("sad");
        extra.valence = -2;
        extra.note = QStringLiteral("Post-backup live mutation");
        extra.createdAt = 1773000400000LL;
        extra.tzOffsetMin = 60;
        QVERIFY(moodRepo.insert(extra) > 0);
        QCOMPARE(moodRepo.totalCount(), 2);
    }

    // Import the backup and verify original rows are restored
    const VaultResult importRes = vault.importBackup(backupPath, makeSecret(backupPass));
    QVERIFY2(importRes.ok(), qPrintable(importRes.errorMessage));
    QVERIFY(vault.isUnlocked());

    {
        MoodRepository moodRepo(vault.database());
        QCOMPARE(moodRepo.totalCount(), 1);
        const auto restored = moodRepo.findById(originalId);
        QVERIFY(restored.has_value());
        QCOMPARE(restored->note, QStringLiteral("Original row before backup"));
    }

    // Verify DB remains encrypted with the ACTIVE vault key (not the backup passphrase)
    QVERIFY(Database::isFileEncryptedOnDisk(vault.databaseFilePath()));
    vault.lockVault();
    QVERIFY(!vault.isUnlocked());

    const VaultResult wrongUnlock = vault.unlockVault(makeSecret(backupPass));
    QCOMPARE(wrongUnlock.status, VaultStatus::IncorrectPassphrase);

    const VaultResult activeUnlock = vault.unlockVault(makeSecret(vaultPass));
    QVERIFY2(activeUnlock.ok(), qPrintable(activeUnlock.errorMessage));

    // Read valid backup bytes to construct tampered copies
    QByteArray validBackupBytes;
    {
        QFile f(backupPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        validBackupBytes = f.readAll();
    }
    QVERIFY(validBackupBytes.size() > 128);

    // 1) Tamper bytes inside the .mbbackup SQLCipher ciphertext payload
    {
        QByteArray tamperedPayload = validBackupBytes;
        const int offset = tamperedPayload.size() - 64;
        for (int i = 0; i < 8; ++i) {
            tamperedPayload[offset + i] = static_cast<char>(tamperedPayload[offset + i] ^ 0xFF);
        }
        const QString tamperedPath = tmpDir.filePath(QStringLiteral("tampered_payload.mbbackup"));
        QFile out(tamperedPath);
        QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Truncate));
        out.write(tamperedPayload);
        out.close();

        const VaultResult res = vault.importBackup(tamperedPath, makeSecret(backupPass));
        QVERIFY(!res.ok());
    }

    // 2) Tamper header magic
    {
        QByteArray tamperedMagic = validBackupBytes;
        tamperedMagic[0] = 'X';
        tamperedMagic[1] = 'X';
        const QString tamperedMagicPath = tmpDir.filePath(QStringLiteral("tampered_magic.mbbackup"));
        QFile out(tamperedMagicPath);
        QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Truncate));
        out.write(tamperedMagic);
        out.close();

        const VaultResult res = vault.importBackup(tamperedMagicPath, makeSecret(backupPass));
        QVERIFY(!res.ok());
    }

    // 3) Tamper header KDF JSON inside the backup
    {
        QByteArray tamperedKdf = validBackupBytes;
        const int kdfIdx = tamperedKdf.indexOf("argon2id");
        if (kdfIdx >= 0) {
            tamperedKdf.replace(kdfIdx, 8, "pbkdf2xx");
        } else {
            // Corrupt metadata length / JSON bytes right after magic+version+len
            tamperedKdf[12] = static_cast<char>(tamperedKdf[12] ^ 0x55);
        }
        const QString tamperedKdfPath = tmpDir.filePath(QStringLiteral("tampered_kdf.mbbackup"));
        QFile out(tamperedKdfPath);
        QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Truncate));
        out.write(tamperedKdf);
        out.close();

        const VaultResult res = vault.importBackup(tamperedKdfPath, makeSecret(backupPass));
        QVERIFY(!res.ok());
    }

    // Live vault must remain completely intact and uncorrupted after all tampered import attempts
    QVERIFY(vault.isUnlocked());
    MoodRepository moodRepoFinal(vault.database());
    QCOMPARE(moodRepoFinal.totalCount(), 1);
    const auto finalRow = moodRepoFinal.findById(originalId);
    QVERIFY(finalRow.has_value());
    QCOMPARE(finalRow->note, QStringLiteral("Original row before backup"));
}

QTEST_MAIN(TestSecurity)
#include "tst_security.moc"
