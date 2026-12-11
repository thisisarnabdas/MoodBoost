// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/SecureBuffer.h"

#include <QByteArray>
#include <botan/mem_ops.h>
#include <cstring>

#if defined(Q_OS_UNIX)
#include <sys/resource.h>
#endif
#if defined(Q_OS_LINUX)
#include <sys/prctl.h>
#endif
#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace moodboost {

namespace {

constexpr char kHexDigits[] = "0123456789abcdef";

void appendCStr(SecureCharBuffer& out, const char* s) {
    while (*s != '\0') {
        out.push_back(*s++);
    }
}

void appendKeyHex(SecureCharBuffer& out, const SecureByteBuffer& key32) {
    for (uint8_t byte : key32) {
        out.push_back(kHexDigits[(byte >> 4) & 0x0F]);
        out.push_back(kHexDigits[byte & 0x0F]);
    }
}

} // namespace

void scrubMemory(void* ptr, std::size_t len) noexcept {
    if (ptr != nullptr && len > 0) {
        Botan::secure_scrub_memory(ptr, len);
    }
}

SecureByteBuffer secureFromQStringAndClear(QString& str) {
    QByteArray utf8 = str.toUtf8();
    SecureByteBuffer result(utf8.size());
    if (!utf8.isEmpty()) {
        std::memcpy(result.data(), utf8.constData(), static_cast<std::size_t>(utf8.size()));
        Botan::secure_scrub_memory(utf8.data(), static_cast<std::size_t>(utf8.size()));
    }
    if (!str.isEmpty() && str.isDetached()) {
        Botan::secure_scrub_memory(str.data(), static_cast<std::size_t>(str.size()) * sizeof(QChar));
    }
    str.clear();
    return result;
}

SecureCharBuffer buildRawKeyPragmaSql(const SecureByteBuffer& key32, bool isRekey) {
    SecureCharBuffer sql;
    sql.reserve(96);
    appendCStr(sql, isRekey ? "PRAGMA rekey = \"x'" : "PRAGMA key = \"x'");
    appendKeyHex(sql, key32);
    appendCStr(sql, "'\";");
    sql.push_back('\0');
    return sql;
}

SecureCharBuffer buildAttachEncryptedSql(const QString& filePath, const QString& alias, const SecureByteBuffer& key32) {
    QString escapedPath = filePath;
    escapedPath.replace(QLatin1Char('\''), QStringLiteral("''"));
    const QByteArray pathUtf8 = escapedPath.toUtf8();
    const QByteArray aliasUtf8 = alias.toUtf8();

    SecureCharBuffer sql;
    sql.reserve(static_cast<std::size_t>(pathUtf8.size() + aliasUtf8.size() + 128));
    appendCStr(sql, "ATTACH DATABASE '");
    for (char c : pathUtf8) {
        sql.push_back(c);
    }
    appendCStr(sql, "' AS ");
    for (char c : aliasUtf8) {
        sql.push_back(c);
    }
    appendCStr(sql, " KEY \"x'");
    appendKeyHex(sql, key32);
    appendCStr(sql, "'\";");
    sql.push_back('\0');
    return sql;
}

void hardenProcessSecurity() noexcept {
#if defined(NDEBUG) || defined(QT_NO_DEBUG)
#if defined(Q_OS_UNIX)
    struct rlimit rl {};
    rl.rlim_cur = 0;
    rl.rlim_max = 0;
    (void)::setrlimit(RLIMIT_CORE, &rl);
#endif
#if defined(Q_OS_LINUX)
    (void)::prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
#endif
#if defined(Q_OS_WIN)
    ::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
#endif
}

} // namespace moodboost
