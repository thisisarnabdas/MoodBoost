// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/KeyDerivation.h"

#include <botan/mem_ops.h>
#include <botan/pwdhash.h>
#include <botan/system_rng.h>
#include <algorithm>
#include <span>

namespace moodboost {

KdfParams KeyDerivation::createDefaultParams() {
    KdfParams p;
    p.kdf = QStringLiteral("argon2id");
    p.mKib = kDefaultMemoryKib;
    p.t = kDefaultIterations;
    p.p = kDefaultParallelism;
    p.salt = generateSalt(kSaltBytes);
    return p;
}

KdfParams KeyDerivation::createMinimumTestParams() {
    KdfParams p;
    p.kdf = QStringLiteral("argon2id");
    p.mKib = kMinMemoryKib;
    p.t = kMinIterations;
    p.p = kMinParallelism;
    p.salt = generateSalt(kSaltBytes);
    return p;
}

bool KeyDerivation::validateParams(const KdfParams& params, QString* errorOut) {
    if (params.kdf.compare(QStringLiteral("argon2id"), Qt::CaseInsensitive) != 0) {
        if (errorOut) *errorOut = QStringLiteral("Unsupported KDF algorithm in vault metadata.");
        return false;
    }
    if (params.mKib < kMinMemoryKib) {
        if (errorOut) *errorOut = QStringLiteral("Argon2id memory parameter below minimum security floor (64 MiB).");
        return false;
    }
    if (params.mKib > 2097152U) { // Sanity cap: 2 GiB
        if (errorOut) *errorOut = QStringLiteral("Argon2id memory parameter exceeds maximum allowed threshold.");
        return false;
    }
    if (params.t < kMinIterations || params.t > 64U) {
        if (errorOut) *errorOut = QStringLiteral("Argon2id iteration count outside safe range.");
        return false;
    }
    if (params.p < kMinParallelism || params.p > 32U) {
        if (errorOut) *errorOut = QStringLiteral("Argon2id parallelism parameter outside safe range.");
        return false;
    }
    if (static_cast<std::size_t>(params.salt.size()) != kSaltBytes) {
        if (errorOut) *errorOut = QStringLiteral("Invalid Argon2id salt length (expected 16 bytes).");
        return false;
    }
    return true;
}

QByteArray KeyDerivation::generateSalt(std::size_t bytes) {
    QByteArray salt(static_cast<qsizetype>(bytes), Qt::Uninitialized);
    fillRandomBytes(reinterpret_cast<uint8_t*>(salt.data()), bytes);
    return salt;
}

void KeyDerivation::fillRandomBytes(uint8_t* buffer, std::size_t length) {
    if (buffer != nullptr && length > 0) {
        Botan::system_rng().randomize(buffer, length);
    }
}

SecureByteBuffer KeyDerivation::deriveKey(const SecureByteBuffer& passphrase, const KdfParams& params) {
    QString err;
    if (!validateParams(params, &err)) {
        return {};
    }

    auto family = Botan::PasswordHashFamily::create_or_throw("Argon2id");
    auto hasher = family->from_params(static_cast<std::size_t>(params.mKib),
                                      static_cast<std::size_t>(params.t),
                                      static_cast<std::size_t>(params.p));

    SecureByteBuffer outKey(kKeyBytes);
    const char* passPtr = passphrase.empty() ? "" : reinterpret_cast<const char*>(passphrase.data());
    hasher->derive_key(outKey.data(),
                       outKey.size(),
                       passPtr,
                       passphrase.size(),
                       reinterpret_cast<const uint8_t*>(params.salt.constData()),
                       static_cast<std::size_t>(params.salt.size()));
    return outKey;
}

bool KeyDerivation::constantTimeEquals(const SecureByteBuffer& a, const SecureByteBuffer& b) noexcept {
    if (a.size() != b.size() || a.empty()) {
        return false;
    }
    return Botan::constant_time_compare(std::span<const uint8_t>(a.data(), a.size()),
                                        std::span<const uint8_t>(b.data(), b.size()));
}

int KeyDerivation::evaluatePassphraseStrength(const QString& passphrase, QString* feedbackOut) {
    const int len = passphrase.size();
    if (len == 0) {
        if (feedbackOut) *feedbackOut = QStringLiteral("Enter a master passphrase (at least 10 characters).");
        return 0;
    }

    bool hasLower = false;
    bool hasUpper = false;
    bool hasDigit = false;
    bool hasSymbol = false;
    for (QChar ch : passphrase) {
        if (ch.isLower()) hasLower = true;
        else if (ch.isUpper()) hasUpper = true;
        else if (ch.isDigit()) hasDigit = true;
        else hasSymbol = true;
    }
    const int classes = (hasLower ? 1 : 0) + (hasUpper ? 1 : 0) + (hasDigit ? 1 : 0) + (hasSymbol ? 1 : 0);

    if (len < 10) {
        if (feedbackOut) *feedbackOut = QStringLiteral("Too short — minimum 10 characters required.");
        return std::min(35, len * 3);
    }

    int score = 40 + std::min(40, (len - 10) * 4) + classes * 5;
    score = std::clamp(score, 0, 100);

    if (feedbackOut) {
        if (score >= 80) *feedbackOut = QStringLiteral("Strong passphrase.");
        else if (score >= 60) *feedbackOut = QStringLiteral("Good passphrase — longer phrases increase strength.");
        else *feedbackOut = QStringLiteral("Acceptable length — mix character types or words for extra strength.");
    }
    return score;
}

} // namespace moodboost
