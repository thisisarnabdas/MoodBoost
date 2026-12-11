// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/Database.h"

#include <QFile>
#include <QFileInfo>
#include <atomic>
#include <sqlite3.h>

namespace moodboost {

namespace {
std::atomic<bool> g_simulateMissingCipher{false};
} // namespace

Database::~Database() {
    close();
}

void Database::setSimulateMissingCipherForTests(bool simulate) noexcept {
    g_simulateMissingCipher.store(simulate);
}

bool Database::verifySqlCipherLinked(QString* cipherVersionOut) {
    if (g_simulateMissingCipher.load()) {
        if (cipherVersionOut) cipherVersionOut->clear();
        return false;
    }

    try {
        SQLite::Database probe(":memory:", SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        SQLite::Statement stmt(probe, "PRAGMA cipher_version;");
        if (stmt.executeStep()) {
            const QString ver = QString::fromUtf8(stmt.getColumn(0).getString());
            if (cipherVersionOut) *cipherVersionOut = ver;
            return !ver.trimmed().isEmpty();
        }
    } catch (...) {
    }

    if (cipherVersionOut) cipherVersionOut->clear();
    return false;
}

bool Database::isFileEncryptedOnDisk(const QString& filePath) {
    QFile file(filePath);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray header = file.read(16);
    if (header.size() < 16) {
        return false;
    }
    return !header.startsWith("SQLite format 3");
}

DbOpenStatus Database::openEncrypted(const QString& dbPath, const SecureByteBuffer& rawKey32, QString* errorOut) {
    close();

    if (rawKey32.size() != 32) {
        if (errorOut) *errorOut = QStringLiteral("Invalid raw encryption key length.");
        return DbOpenStatus::IoOrCorruptError;
    }

    if (!verifySqlCipherLinked()) {
        if (errorOut) *errorOut = QStringLiteral("Fatal error: SQLCipher engine is not linked.");
        return DbOpenStatus::NotSqlCipher;
    }

    try {
        auto db = std::make_unique<SQLite::Database>(
            dbPath.toUtf8().constData(),
            SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);

        // Key immediately with raw 256-bit Argon2id key (`PRAGMA key = "x'<64 hex>'";`) to skip SQLCipher PBKDF2 (§2.1)
        {
            SecureCharBuffer keyPragma = buildRawKeyPragmaSql(rawKey32, false);
            char* errMsg = nullptr;
            const int rc = sqlite3_exec(db->getHandle(), keyPragma.data(), nullptr, nullptr, &errMsg);
            scrubMemory(keyPragma.data(), keyPragma.size());
            if (errMsg != nullptr) {
                sqlite3_free(errMsg);
            }
            if (rc != SQLITE_OK) {
                if (errorOut) *errorOut = QStringLiteral("Failed to apply SQLCipher raw encryption key.");
                return DbOpenStatus::IoOrCorruptError;
            }
        }

        // Apply post-key security pragmas (§2.1)
        db->exec("PRAGMA cipher_memory_security = ON;");
        db->exec("PRAGMA secure_delete = ON;");
        db->exec("PRAGMA temp_store = MEMORY;");

        // Probe sqlite_master to detect wrong passphrase (`SQLITE_NOTADB`) before setting journal/fk pragmas (§2.1)
        {
            SQLite::Statement checkStmt(*db, "SELECT count(*) FROM sqlite_master;");
            (void)checkStmt.executeStep();
        }

        db->exec("PRAGMA journal_mode = DELETE;");
        db->exec("PRAGMA synchronous = NORMAL;");
        db->exec("PRAGMA cache_size = -8000;");
        db->exec("PRAGMA foreign_keys = ON;");

        m_db = std::move(db);
        m_dbPath = dbPath;
        return DbOpenStatus::Ok;
    } catch (const SQLite::Exception& ex) {
        if (ex.getErrorCode() == SQLITE_NOTADB) {
            if (errorOut) *errorOut = QStringLiteral("Incorrect passphrase");
            return DbOpenStatus::IncorrectPassphrase;
        }
        if (errorOut) *errorOut = QString::fromUtf8(ex.what());
        return DbOpenStatus::IoOrCorruptError;
    } catch (const std::exception& ex) {
        if (errorOut) *errorOut = QString::fromUtf8(ex.what());
        return DbOpenStatus::IoOrCorruptError;
    }
}

bool Database::rekey(const SecureByteBuffer& newRawKey32, QString* errorOut) {
    if (!isOpen() || newRawKey32.size() != 32) {
        if (errorOut) *errorOut = QStringLiteral("Database is not open or new key is invalid.");
        return false;
    }

    SecureCharBuffer rekeyPragma = buildRawKeyPragmaSql(newRawKey32, true);
    char* errMsg = nullptr;
    const int rc = sqlite3_exec(m_db->getHandle(), rekeyPragma.data(), nullptr, nullptr, &errMsg);
    scrubMemory(rekeyPragma.data(), rekeyPragma.size());
    if (rc != SQLITE_OK) {
        if (errorOut) {
            *errorOut = errMsg ? QString::fromUtf8(errMsg) : QStringLiteral("PRAGMA rekey failed.");
        }
        if (errMsg) sqlite3_free(errMsg);
        return false;
    }
    if (errMsg) sqlite3_free(errMsg);
    return true;
}

bool Database::exportEncryptedCopy(const QString& destPath, const SecureByteBuffer& destRawKey32, QString* errorOut) {
    if (!isOpen() || destRawKey32.size() != 32) {
        if (errorOut) *errorOut = QStringLiteral("Database is not open or backup key is invalid.");
        return false;
    }

    QFile::remove(destPath);
    SecureCharBuffer attachSql = buildAttachEncryptedSql(destPath, QStringLiteral("mb_export_db"), destRawKey32);
    char* errMsg = nullptr;
    int rc = sqlite3_exec(m_db->getHandle(), attachSql.data(), nullptr, nullptr, &errMsg);
    scrubMemory(attachSql.data(), attachSql.size());

    if (rc != SQLITE_OK) {
        if (errorOut) *errorOut = errMsg ? QString::fromUtf8(errMsg) : QStringLiteral("Failed to attach export database.");
        if (errMsg) sqlite3_free(errMsg);
        return false;
    }
    if (errMsg) sqlite3_free(errMsg);

    bool exportedOk = false;
    try {
        {
            SQLite::Statement expStmt(*m_db, "SELECT sqlcipher_export('mb_export_db');");
            (void)expStmt.executeStep();
        }
        const int userVer = m_db->execAndGet("PRAGMA user_version;").getInt();
        m_db->exec("PRAGMA mb_export_db.user_version = " + std::to_string(userVer) + ";");
        exportedOk = true;
    } catch (const std::exception& ex) {
        if (errorOut) *errorOut = QString::fromUtf8(ex.what());
    }

    try {
        m_db->exec("DETACH DATABASE mb_export_db;");
    } catch (...) {
        if (exportedOk) {
            exportedOk = false;
            if (errorOut) *errorOut = QStringLiteral("Failed to detach export database cleanly.");
        }
    }

    if (!exportedOk) {
        QFile::remove(destPath);
    }
    return exportedOk;
}

bool Database::checkCipherIntegrity(QString* errorOut) {
    if (!isOpen()) {
        if (errorOut) *errorOut = QStringLiteral("Database is not open.");
        return false;
    }

    try {
        SQLite::Statement stmt(*m_db, "PRAGMA cipher_integrity_check;");
        if (stmt.executeStep()) {
            const QString issue = QString::fromUtf8(stmt.getColumn(0).getString());
            if (!issue.trimmed().isEmpty()) {
                if (errorOut) *errorOut = QStringLiteral("Cipher integrity check failed: ") + issue;
                return false;
            }
        }
        return true;
    } catch (const std::exception& ex) {
        if (errorOut) *errorOut = QString::fromUtf8(ex.what());
        return false;
    }
}

void Database::close() noexcept {
    m_db.reset();
    m_dbPath.clear();
}

bool Database::isOpen() const noexcept {
    return m_db != nullptr;
}

SQLite::Database& Database::handle() {
    return *m_db;
}

const SQLite::Database& Database::handle() const {
    return *m_db;
}

} // namespace moodboost
