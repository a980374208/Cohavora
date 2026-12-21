// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/local_archive_cipher.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QSettings>

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <cstdlib>
#include <mutex>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincrypt.h>
#else
#include <sys/stat.h>
#endif

#ifdef Q_OS_LINUX
#include "src/net/linux_secret_service.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QUuid>

#include <chrono>
#include <condition_variable>
#include <memory>
#endif

namespace OpenMeeting {

#ifdef Q_OS_MACOS
std::optional<QByteArray> loadMacArchiveMasterKey();
bool saveMacArchiveMasterKey(const QByteArray &key);
#endif

namespace {

constexpr char kMagicBytes[LocalArchiveCipher::kMagicLength] = {'C', 'O', 'H', 'A', 'R', 'C', 'H', '2'};
constexpr auto kDpapiKeySettingsPath = "security/localArchiveKeyDpapi";
constexpr auto kLinuxKeyRecordSettingsPath = "security/localArchiveKeyRecord";
constexpr int kMaxDpapiBlobBytes = 16 * 1024;

void secureWipe(QByteArray &buf) {
    if (!buf.isEmpty()) {
#ifdef Q_OS_WIN
        SecureZeroMemory(buf.data(), static_cast<SIZE_T>(buf.size()));
#else
        OPENSSL_cleanse(buf.data(), static_cast<size_t>(buf.size()));
#endif
    }
    buf.clear();
}

struct MasterKeyState {
    std::mutex mutex;
    QByteArray cachedKey;
    bool testOverrideActive = false;
    std::optional<QByteArray> testOverrideKey;
    std::once_flag exitHookOnce;
};

MasterKeyState &masterKeyState() {
    static MasterKeyState state;
    return state;
}

QByteArray buildArchiveAad(
    const QString &storeKind,
    const QString &safeScope,
    const QString &safeRecordId) {
    QByteArray aad;
    aad.reserve(64 + storeKind.size() + safeScope.size() + safeRecordId.size());
    aad.append("cohavora-archive-ver2|");
    aad.append(storeKind.toUtf8());
    aad.append('|');
    aad.append(safeScope.toUtf8());
    aad.append('|');
    aad.append(safeRecordId.toUtf8());
    return aad;
}

QSettings openArchiveKeySettings() {
    if (!qEnvironmentVariableIsEmpty("LIVEKIT_UIA_DATA_ROOT")) {
        const QString uiaRoot = qEnvironmentVariable("LIVEKIT_UIA_DATA_ROOT").trimmed();
        if (!uiaRoot.isEmpty()) {
            QDir().mkpath(uiaRoot);
            return QSettings(QDir(uiaRoot).filePath(QStringLiteral("local_archive_key.ini")), QSettings::IniFormat);
        }
    }
    const QString org = QCoreApplication::organizationName().trimmed().isEmpty()
        ? QStringLiteral("Cohavora")
        : QCoreApplication::organizationName().trimmed();
    const QString app = QCoreApplication::applicationName().trimmed().isEmpty()
        ? QStringLiteral("Cohavora")
        : QCoreApplication::applicationName().trimmed();
    return QSettings(org, app);
}

#ifdef Q_OS_WIN
bool dpapiTransform(const QByteArray &in, QByteArray &out, bool encrypt) {
    DATA_BLOB src{
        static_cast<DWORD>(in.size()),
        reinterpret_cast<BYTE *>(const_cast<char *>(in.constData())),
    };
    DATA_BLOB dst{};
    const BOOL ok = encrypt
        ? CryptProtectData(
            &src,
            L"Cohavora Local Archive Key",
            nullptr,
            nullptr,
            nullptr,
            CRYPTPROTECT_UI_FORBIDDEN,
            &dst)
        : CryptUnprotectData(
            &src,
            nullptr,
            nullptr,
            nullptr,
            nullptr,
            CRYPTPROTECT_UI_FORBIDDEN,
            &dst);
    if (!ok) {
        return false;
    }
    const DWORD maxAllowed = static_cast<DWORD>(encrypt ? kMaxDpapiBlobBytes : LocalArchiveCipher::kKeyLength);
    const bool valid = dst.cbData > 0 && dst.cbData <= maxAllowed;
    if (valid) {
        out = QByteArray(reinterpret_cast<const char *>(dst.pbData), static_cast<int>(dst.cbData));
    }
    if (dst.pbData) {
        SecureZeroMemory(dst.pbData, dst.cbData);
        LocalFree(dst.pbData);
    }
    return valid;
}

std::optional<QByteArray> loadPlatformMasterKey() {
    QSettings settings = openArchiveKeySettings();
    const QString encoded = settings.value(QLatin1String(kDpapiKeySettingsPath)).toString().trimmed();
    if (encoded.isEmpty()) {
        return std::nullopt;
    }
    const QByteArray blob = QByteArray::fromBase64(encoded.toLatin1());
    if (blob.isEmpty() || blob.size() > kMaxDpapiBlobBytes) {
        return std::nullopt;
    }
    QByteArray plain;
    if (!dpapiTransform(blob, plain, false) || plain.size() != LocalArchiveCipher::kKeyLength) {
        secureWipe(plain);
        return std::nullopt;
    }
    return plain;
}

bool savePlatformMasterKey(const QByteArray &key) {
    if (key.size() != LocalArchiveCipher::kKeyLength) {
        return false;
    }
    QByteArray blob;
    if (!dpapiTransform(key, blob, true) || blob.isEmpty()) {
        secureWipe(blob);
        return false;
    }
    QSettings settings = openArchiveKeySettings();
    settings.setValue(QLatin1String(kDpapiKeySettingsPath), QString::fromLatin1(blob.toBase64()));
    secureWipe(blob);
    settings.sync();
    return settings.status() == QSettings::NoError;
}
#elif defined(Q_OS_LINUX)
bool isValidUuid(const QString &value) {
    const QUuid parsed(value);
    return !value.isEmpty() && !parsed.isNull() && parsed.toString(QUuid::WithoutBraces) == value;
}

SecretServiceTransport *sharedLinuxTransport() {
    static std::unique_ptr<SecretServiceTransport> transport =
        makeSecretServiceTransport(SecretServiceNamespace::Product);
    return transport.get();
}

template <typename LaunchFn>
SecretServiceResult runLinuxSecretBlocking(int timeoutMs, LaunchFn &&launch) {
    SecretServiceTransport *transport = sharedLinuxTransport();
    if (!transport) {
        return {};
    }
    struct SyncState {
        std::mutex mu;
        std::condition_variable cv;
        bool done = false;
        SecretServiceResult result;
    };
    auto sync = std::make_shared<SyncState>();
    const auto reqId = launch(*transport, [sync](SecretServiceResult res) {
        {
            std::lock_guard<std::mutex> lock(sync->mu);
            sync->result = std::move(res);
            sync->done = true;
        }
        sync->cv.notify_one();
    });
    std::unique_lock<std::mutex> lock(sync->mu);
    if (!sync->cv.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] { return sync->done; })) {
        lock.unlock();
        transport->cancel(reqId);
        SecretServiceResult timedOut;
        timedOut.status = CredentialStatus::TimedOut;
        return timedOut;
    }
    return std::move(sync->result);
}

std::optional<QByteArray> loadPlatformMasterKey() {
    QSettings settings = openArchiveKeySettings();
    const QString uuid = settings.value(QLatin1String(kLinuxKeyRecordSettingsPath)).toString().trimmed();
    if (!isValidUuid(uuid)) {
        return std::nullopt;
    }
    const auto res = runLinuxSecretBlocking(2500, [&](SecretServiceTransport &t, SecretServiceTransport::Completion cb) {
        return t.load(uuid, CredentialStore::Interaction::Background, std::move(cb));
    });
    if (res.status != CredentialStatus::Ready || !res.secret || res.secret->bytes().isEmpty()) {
        return std::nullopt;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(res.secret->bytes());
    if (!doc.isObject()) {
        return std::nullopt;
    }
    QByteArray decoded = QByteArray::fromBase64(doc.object().value(QStringLiteral("dek")).toString().toLatin1());
    if (decoded.size() != LocalArchiveCipher::kKeyLength) {
        secureWipe(decoded);
        return std::nullopt;
    }
    return decoded;
}

bool savePlatformMasterKey(const QByteArray &key) {
    if (key.size() != LocalArchiveCipher::kKeyLength) {
        return false;
    }
    QJsonObject obj;
    obj.insert(QStringLiteral("ver"), 2);
    obj.insert(QStringLiteral("dek"), QString::fromLatin1(key.toBase64()));
    QByteArray payload = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    auto secret = std::make_shared<SecretBytes>(payload);
    secureWipe(payload);

    QSettings settings = openArchiveKeySettings();
    const QString oldUuid = settings.value(QLatin1String(kLinuxKeyRecordSettingsPath)).toString().trimmed();
    const QString nextUuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto res = runLinuxSecretBlocking(10000, [&](SecretServiceTransport &t, SecretServiceTransport::Completion cb) {
        return t.save(nextUuid, secret, CredentialStore::Interaction::UserInitiated, std::move(cb));
    });
    if (res.status != CredentialStatus::Ready) {
        return false;
    }
    settings.setValue(QLatin1String(kLinuxKeyRecordSettingsPath), nextUuid);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        if (auto *t = sharedLinuxTransport()) {
            t->erase({nextUuid}, [](SecretServiceResult) {});
        }
        return false;
    }
    if (isValidUuid(oldUuid) && oldUuid != nextUuid) {
        if (auto *t = sharedLinuxTransport()) {
            t->erase({oldUuid}, [](SecretServiceResult) {});
        }
    }
    return true;
}
#elif defined(Q_OS_MACOS)
std::optional<QByteArray> loadPlatformMasterKey() {
    return loadMacArchiveMasterKey();
}

bool savePlatformMasterKey(const QByteArray &key) {
    return saveMacArchiveMasterKey(key);
}
#else
std::optional<QByteArray> loadPlatformMasterKey() {
    return std::nullopt;
}

bool savePlatformMasterKey(const QByteArray &) {
    return false;
}
#endif

std::optional<QByteArray> resolveMasterKey(bool createIfMissing) {
    auto &st = masterKeyState();
    std::lock_guard<std::mutex> lock(st.mutex);
    std::call_once(st.exitHookOnce, [] {
        std::atexit(&LocalArchiveCipher::clearCachedMasterKey);
    });

    if (st.testOverrideActive) {
        if (!st.testOverrideKey || st.testOverrideKey->size() != LocalArchiveCipher::kKeyLength) {
            return std::nullopt;
        }
        return *st.testOverrideKey;
    }

    if (st.cachedKey.size() == LocalArchiveCipher::kKeyLength) {
        return st.cachedKey;
    }

    if (auto loaded = loadPlatformMasterKey(); loaded && loaded->size() == LocalArchiveCipher::kKeyLength) {
        st.cachedKey = std::move(*loaded);
        return st.cachedKey;
    }

    if (!createIfMissing) {
        return std::nullopt;
    }

    QByteArray generated(LocalArchiveCipher::kKeyLength, Qt::Uninitialized);
    if (RAND_bytes(reinterpret_cast<unsigned char *>(generated.data()), LocalArchiveCipher::kKeyLength) != 1) {
        secureWipe(generated);
        return std::nullopt;
    }
    if (!savePlatformMasterKey(generated)) {
        secureWipe(generated);
        return std::nullopt;
    }
    st.cachedKey = std::move(generated);
    return st.cachedKey;
}

bool looksLikeJsonObject(const QByteArray &raw) {
    for (const char ch : raw) {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            continue;
        }
        return ch == '{';
    }
    return false;
}

} // namespace

bool LocalArchiveCipher::isEncryptedEnvelope(const QByteArray &rawBytes) {
    return rawBytes.size() >= kEnvelopeOverheadBytes &&
        std::memcmp(rawBytes.constData(), kMagicBytes, kMagicLength) == 0;
}

std::optional<QByteArray> LocalArchiveCipher::sealArchiveBlob(
    const QByteArray &plaintext,
    const QString &storeKind,
    const QString &safeScope,
    const QString &safeRecordId) {
    auto keyOpt = resolveMasterKey(/*createIfMissing=*/true);
    if (!keyOpt || keyOpt->size() != kKeyLength) {
        return std::nullopt;
    }
    QByteArray key = std::move(*keyOpt);
    struct KeyGuard {
        QByteArray &k;
        ~KeyGuard() { secureWipe(k); }
    } keyGuard{key};

    unsigned char iv[kIvLength]{};
    if (RAND_bytes(iv, kIvLength) != 1) {
        return std::nullopt;
    }

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) {
        return std::nullopt;
    }
    struct CtxGuard {
        EVP_CIPHER_CTX *c;
        ~CtxGuard() { EVP_CIPHER_CTX_free(c); }
    } ctxGuard{ctx};

    const QByteArray aad = buildArchiveAad(storeKind, safeScope, safeRecordId);
    QByteArray out(static_cast<int>(kEnvelopeOverheadBytes) + plaintext.size(), Qt::Uninitialized);
    std::memcpy(out.data(), kMagicBytes, kMagicLength);
    out[kMagicLength] = static_cast<char>(kAlgorithmAes256Gcm);
    std::memcpy(out.data() + kMagicLength + 1, iv, kIvLength);

    unsigned char *tagPtr = reinterpret_cast<unsigned char *>(out.data() + kMagicLength + 1 + kIvLength);
    unsigned char *cipherPtr = reinterpret_cast<unsigned char *>(out.data() + kEnvelopeOverheadBytes);

    int outLen = 0;
    int totalLen = 0;
    bool ok = EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1
        && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, kIvLength, nullptr) == 1
        && EVP_EncryptInit_ex(
            ctx,
            nullptr,
            nullptr,
            reinterpret_cast<const unsigned char *>(key.constData()),
            iv) == 1;
    if (ok && !aad.isEmpty()) {
        int aadOut = 0;
        ok = EVP_EncryptUpdate(
            ctx,
            nullptr,
            &aadOut,
            reinterpret_cast<const unsigned char *>(aad.constData()),
            aad.size()) == 1;
    }
    if (ok && !plaintext.isEmpty()) {
        ok = EVP_EncryptUpdate(
            ctx,
            cipherPtr,
            &outLen,
            reinterpret_cast<const unsigned char *>(plaintext.constData()),
            plaintext.size()) == 1;
        totalLen += outLen;
    }
    if (ok) {
        ok = EVP_EncryptFinal_ex(ctx, cipherPtr + totalLen, &outLen) == 1;
        totalLen += outLen;
    }
    if (ok) {
        ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, kTagLength, tagPtr) == 1;
    }
    if (!ok || totalLen != plaintext.size()) {
        secureWipe(out);
        return std::nullopt;
    }
    return out;
}

std::optional<QByteArray> LocalArchiveCipher::openArchiveBlob(
    const QByteArray &rawBytes,
    const QString &storeKind,
    const QString &safeScope,
    const QString &safeRecordId,
    bool *wasPlaintextOut) {
    if (wasPlaintextOut) {
        *wasPlaintextOut = false;
    }
    if (rawBytes.isEmpty()) {
        return std::nullopt;
    }
    if (!isEncryptedEnvelope(rawBytes)) {
        if (looksLikeJsonObject(rawBytes)) {
            if (wasPlaintextOut) {
                *wasPlaintextOut = true;
            }
            return rawBytes;
        }
        return std::nullopt;
    }

    const unsigned char alg = static_cast<unsigned char>(rawBytes[kMagicLength]);
    if (alg != kAlgorithmAes256Gcm) {
        return std::nullopt;
    }

    auto keyOpt = resolveMasterKey(/*createIfMissing=*/false);
    if (!keyOpt || keyOpt->size() != kKeyLength) {
        return std::nullopt;
    }
    QByteArray key = std::move(*keyOpt);
    struct KeyGuard {
        QByteArray &k;
        ~KeyGuard() { secureWipe(k); }
    } keyGuard{key};

    const unsigned char *ivPtr = reinterpret_cast<const unsigned char *>(rawBytes.constData() + kMagicLength + 1);
    const unsigned char *tagPtr = reinterpret_cast<const unsigned char *>(rawBytes.constData() + kMagicLength + 1 + kIvLength);
    const unsigned char *cipherPtr = reinterpret_cast<const unsigned char *>(rawBytes.constData() + kEnvelopeOverheadBytes);
    const int cipherLen = rawBytes.size() - static_cast<int>(kEnvelopeOverheadBytes);

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) {
        return std::nullopt;
    }
    struct CtxGuard {
        EVP_CIPHER_CTX *c;
        ~CtxGuard() { EVP_CIPHER_CTX_free(c); }
    } ctxGuard{ctx};

    const QByteArray aad = buildArchiveAad(storeKind, safeScope, safeRecordId);
    QByteArray plain(cipherLen, Qt::Uninitialized);
    int outLen = 0;
    int totalLen = 0;

    bool ok = EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1
        && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, kIvLength, nullptr) == 1
        && EVP_DecryptInit_ex(
            ctx,
            nullptr,
            nullptr,
            reinterpret_cast<const unsigned char *>(key.constData()),
            ivPtr) == 1;
    if (ok && !aad.isEmpty()) {
        int aadOut = 0;
        ok = EVP_DecryptUpdate(
            ctx,
            nullptr,
            &aadOut,
            reinterpret_cast<const unsigned char *>(aad.constData()),
            aad.size()) == 1;
    }
    if (ok && cipherLen > 0) {
        ok = EVP_DecryptUpdate(
            ctx,
            reinterpret_cast<unsigned char *>(plain.data()),
            &outLen,
            cipherPtr,
            cipherLen) == 1;
        totalLen += outLen;
    }
    if (ok) {
        ok = EVP_CIPHER_CTX_ctrl(
            ctx,
            EVP_CTRL_GCM_SET_TAG,
            kTagLength,
            const_cast<unsigned char *>(tagPtr)) == 1;
    }
    if (ok) {
        ok = EVP_DecryptFinal_ex(
            ctx,
            reinterpret_cast<unsigned char *>(plain.data()) + totalLen,
            &outLen) == 1;
        totalLen += outLen;
    }
    if (!ok) {
        secureWipe(plain);
        return std::nullopt;
    }
    plain.resize(totalLen);
    return plain;
}

void LocalArchiveCipher::clearCachedMasterKey() {
    auto &st = masterKeyState();
    std::lock_guard<std::mutex> lock(st.mutex);
    secureWipe(st.cachedKey);
}

void LocalArchiveCipher::hardenPrivateArchivePath(const QString &dirPath, const QString &filePath) {
#ifndef Q_OS_WIN
    if (!dirPath.trimmed().isEmpty()) {
        const QByteArray dirUtf8 = dirPath.toUtf8();
        ::chmod(dirUtf8.constData(), 0700);
    }
    if (!filePath.trimmed().isEmpty()) {
        const QByteArray fileUtf8 = filePath.toUtf8();
        ::chmod(fileUtf8.constData(), 0600);
    }
#else
    Q_UNUSED(dirPath);
    Q_UNUSED(filePath);
#endif
}

LocalArchiveCipher::ScopedTestMasterKey::ScopedTestMasterKey(std::optional<QByteArray> keyOrUnavailable) {
    auto &st = masterKeyState();
    std::lock_guard<std::mutex> lock(st.mutex);
    _hadPrevOverride = st.testOverrideActive;
    _prevKey = st.testOverrideKey;
    st.testOverrideActive = true;
    st.testOverrideKey = std::move(keyOrUnavailable);
}

LocalArchiveCipher::ScopedTestMasterKey::~ScopedTestMasterKey() {
    auto &st = masterKeyState();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (st.testOverrideKey) {
        secureWipe(*st.testOverrideKey);
    }
    st.testOverrideActive = _hadPrevOverride;
    st.testOverrideKey = std::move(_prevKey);
}

} // namespace OpenMeeting
