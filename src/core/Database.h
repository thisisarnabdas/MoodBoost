// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/SecureBuffer.h"

#include <QString>
#include <SQLiteCpp/SQLiteCpp.h>
#include <memory>

namespace moodboost {

enum class DbOpenStatus {
    Ok,
    IncorrectPassphrase,
    NotSqlCipher,
    IoOrCorruptError
};

class Database {
public:
    Database() = default;
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    /// Startup self-check (§2.1): runs `PRAGMA cipher_version;` and returns true iff non-empty.
    /// In unit tests `forceSimulatedMissingCipher` can be toggled to test fatal startup handling.
    static bool verifySqlCipherLinked(QString* cipherVersionOut = nullptr);
    static void setSimulateMissingCipherForTests(bool simulate) noexcept;

    /// Verifies that an on-disk database file exists and does NOT begin with plaintext "SQLite format 3".
    static bool isFileEncryptedOnDisk(const QString& filePath);

    /// Opens (or creates) an encrypted SQLCipher database using a 32-byte raw Argon2id key (`PRAGMA key = "x'...'"`).
    /// Applies all required security pragmas (§2.1) and probes `sqlite_master` to detect wrong passphrases.
    DbOpenStatus openEncrypted(const QString& dbPath, const SecureByteBuffer& rawKey32, QString* errorOut = nullptr);

    /// Re-encrypts the open database in-place using `PRAGMA rekey = "x'<64 hex>'";`.
    bool rekey(const SecureByteBuffer& newRawKey32, QString* errorOut = nullptr);

    /// Exports a full encrypted copy of this database to `destPath` keyed with `destRawKey32` via `sqlcipher_export`.
    bool exportEncryptedCopy(const QString& destPath, const SecureByteBuffer& destRawKey32, QString* errorOut = nullptr);

    /// Runs `PRAGMA cipher_integrity_check;` — returns true iff zero corrupt/tampered pages are reported.
    bool checkCipherIntegrity(QString* errorOut = nullptr);

    void close() noexcept;
    bool isOpen() const noexcept;
    QString dbPath() const { return m_dbPath; }

    SQLite::Database& handle();
    const SQLite::Database& handle() const;

private:
    std::unique_ptr<SQLite::Database> m_db;
    QString m_dbPath;
};

} // namespace moodboost
