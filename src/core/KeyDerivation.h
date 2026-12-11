// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/SecureBuffer.h"
#include "core/Types.h"

#include <QByteArray>
#include <QString>
#include <cstddef>
#include <cstdint>

namespace moodboost {

class KeyDerivation {
public:
    static constexpr uint32_t kDefaultMemoryKib = 131072; // 128 MiB
    static constexpr uint32_t kDefaultIterations = 3;
    static constexpr uint32_t kDefaultParallelism = 1;

    static constexpr uint32_t kMinMemoryKib = 65536; // 64 MiB minimum accepted (§2.2)
    static constexpr uint32_t kMinIterations = 2;
    static constexpr uint32_t kMinParallelism = 1;

    static constexpr std::size_t kSaltBytes = 16;
    static constexpr std::size_t kKeyBytes = 32; // 256-bit key

    static KdfParams createDefaultParams();
    static KdfParams createMinimumTestParams();

    /// Validates KDF algorithm, memory (>= 64 MiB), iterations (>= 2), parallelism (>= 1), and 16-byte salt.
    static bool validateParams(const KdfParams& params, QString* errorOut = nullptr);

    /// Generates cryptographically secure random bytes via Botan::System_RNG.
    static QByteArray generateSalt(std::size_t bytes = kSaltBytes);
    static void fillRandomBytes(uint8_t* buffer, std::size_t length);

    /// Derives a 32-byte raw key using Botan Argon2id. Throws or returns empty on invalid parameters.
    static SecureByteBuffer deriveKey(const SecureByteBuffer& passphrase, const KdfParams& params);

    /// Constant-time comparison of two equal-length keys using Botan::constant_time_compare.
    static bool constantTimeEquals(const SecureByteBuffer& a, const SecureByteBuffer& b) noexcept;

    /// Evaluates passphrase strength locally (0..100 score; requires >= 10 characters per §4.1).
    static int evaluatePassphraseStrength(const QString& passphrase, QString* feedbackOut = nullptr);
};

} // namespace moodboost
