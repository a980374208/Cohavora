// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include <array>
#include <cstdint>
#include <optional>

namespace OpenMeeting {

/**
 * @brief Encrypt and authenticate local JSON archives using AES-256-GCM with an OS-keystore-protected 256-bit DEK.
 *
 * Compact binary envelope ("COHARCH2"):
 *   [8B magic "COHARCH2"][1B alg=0x01][12B random IV][16B GCM tag][ciphertext]
 * AAD binds store kind, account scope segment, and record identifier to prevent cross-file swap attacks.
 */
class LocalArchiveCipher final {
public:
    static constexpr int kMagicLength = 8;
    static constexpr int kAlgorithmAes256Gcm = 1;
    static constexpr int kIvLength = 12;
    static constexpr int kTagLength = 16;
    static constexpr int kKeyLength = 32;
    static constexpr qint64 kEnvelopeOverheadBytes =
        kMagicLength + 1 + kIvLength + kTagLength; // 37 bytes

    enum class KeyLoadStatus {
        Loaded,
        Missing,
        TransientFailure,
    };

    using MasterKey = std::array<uint8_t, kKeyLength>;

    struct MasterKeyLoadResult {
        KeyLoadStatus status = KeyLoadStatus::Missing;
        MasterKey key{};

        MasterKeyLoadResult() = default;
        ~MasterKeyLoadResult();
        MasterKeyLoadResult(const MasterKeyLoadResult &) = delete;
        MasterKeyLoadResult &operator=(const MasterKeyLoadResult &) = delete;
        MasterKeyLoadResult(MasterKeyLoadResult &&other) noexcept;
        MasterKeyLoadResult &operator=(MasterKeyLoadResult &&other) noexcept;
    };

    static void wipeMasterKey(MasterKey &key) noexcept;

    [[nodiscard]] static bool isEncryptedEnvelope(const QByteArray &rawBytes);

    [[nodiscard]] static std::optional<QByteArray> sealArchiveBlob(
        const QByteArray &plaintext,
        const QString &storeKind,
        const QString &safeScope,
        const QString &safeRecordId);

    [[nodiscard]] static std::optional<QByteArray> openArchiveBlob(
        const QByteArray &rawBytes,
        const QString &storeKind,
        const QString &safeScope,
        const QString &safeRecordId,
        bool *wasPlaintextOut = nullptr);

    static void clearCachedMasterKey();
    static void hardenPrivateArchivePath(const QString &dirPath, const QString &filePath = {});

    class ScopedTestMasterKey final {
    public:
        // Pass std::nullopt to simulate an unavailable keystore, or a 32-byte key for deterministic tests.
        explicit ScopedTestMasterKey(std::nullopt_t);
        explicit ScopedTestMasterKey(const MasterKey &key);
        explicit ScopedTestMasterKey(const std::optional<MasterKey> &keyOrUnavailable);
        // Backwards-compatible adapter for callers passing a 32-byte QByteArray.
        explicit ScopedTestMasterKey(const QByteArray &key);
        ~ScopedTestMasterKey();

        ScopedTestMasterKey(const ScopedTestMasterKey &) = delete;
        ScopedTestMasterKey &operator=(const ScopedTestMasterKey &) = delete;

    private:
        bool _hadPrevOverride = false;
        bool _hadPrevKey = false;
        MasterKey _prevKey{};
    };
};

#ifdef Q_OS_MACOS
LocalArchiveCipher::MasterKeyLoadResult loadMacArchiveMasterKey();
bool saveMacArchiveMasterKey(const LocalArchiveCipher::MasterKey &key);
#endif

} // namespace OpenMeeting
