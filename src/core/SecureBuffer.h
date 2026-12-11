// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <botan/secmem.h>
#include <cstddef>
#include <cstdint>

namespace moodboost {

using SecureByteBuffer = Botan::secure_vector<uint8_t>;
using SecureCharBuffer = Botan::secure_vector<char>;

/// Scrubs arbitrary memory using Botan's compiler-barrier-protected wipe.
void scrubMemory(void* ptr, std::size_t len) noexcept;

/// Copies UTF-8 bytes of `str` into locked secure memory, best-effort zeroes unshared UTF-16 data, and clears `str`.
/// Note (§2.2): Qt's QString copies cannot be guaranteed zeroed across CoW internals; callers keep QString lifetime minimal.
SecureByteBuffer secureFromQStringAndClear(QString& str);

/// Builds a null-terminated `PRAGMA key = "x'<64 hex>'";` or `PRAGMA rekey = "x'<64 hex>'";` inside locked memory.
SecureCharBuffer buildRawKeyPragmaSql(const SecureByteBuffer& key32, bool isRekey = false);

/// Builds a null-terminated `ATTACH DATABASE '<escapedPath>' AS <alias> KEY "x'<64 hex>'";` inside locked memory.
SecureCharBuffer buildAttachEncryptedSql(const QString& filePath, const QString& alias, const SecureByteBuffer& key32);

/// Disables core dumps in release builds on Unix/Linux and hardens crash dump behavior.
void hardenProcessSecurity() noexcept;

} // namespace moodboost
