// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/update/update_service.h"
#include "src/update/update_config.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QSaveFile>
#include <QtCore/QSettings>
#include <QtCore/QSysInfo>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtCore/QThreadPool>
#include <QtCore/QTimer>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <algorithm>
#include <mutex>
#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <Aclapi.h>
#include <Sddl.h>
#include <Shellapi.h>
#include <Softpub.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <fcntl.h>
#include <io.h>
#include <vector>
#endif
#ifdef Q_OS_LINUX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace Cohavora::Update {
namespace {

constexpr qint64 FileChunkBytes = 256 * 1024;
constexpr int MaximumRedirects = 5;

bool LinuxPackagePlatformSupported() {
#if defined(Q_OS_LINUX) && defined(__x86_64__)
    const QString version = QSysInfo::productVersion();
    return QSysInfo::productType() == QStringLiteral("ubuntu") &&
        (version == QStringLiteral("22.04") || version == QStringLiteral("24.04"));
#else
    return false;
#endif
}

bool IsRedirect(int status) {
    return status == 301 || status == 302 || status == 303 ||
           status == 307 || status == 308;
}

bool MakeDirectoryPrivate(const QString &path) {
#ifdef Q_OS_WIN
    const auto nativePath = QDir::toNativeSeparators(path);
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<BYTE> buffer(size);
    const bool tokenRead = size > 0 &&
        GetTokenInformation(token, TokenUser, buffer.data(), size, &size);
    CloseHandle(token);
    if (!tokenRead) return false;

    LPWSTR userSid = nullptr;
    if (!ConvertSidToStringSidW(
            reinterpret_cast<TOKEN_USER *>(buffer.data())->User.Sid, &userSid)) {
        return false;
    }
    const auto sddl = QStringLiteral("D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;") +
                      QString::fromWCharArray(userSid) + QStringLiteral(")");
    LocalFree(userSid);
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            reinterpret_cast<LPCWSTR>(sddl.utf16()), SDDL_REVISION_1,
            &descriptor, nullptr)) {
        return false;
    }
    PACL acl = nullptr;
    BOOL present = FALSE;
    BOOL defaulted = FALSE;
    const bool aclRead = GetSecurityDescriptorDacl(descriptor, &present, &acl, &defaulted);
    const auto result = aclRead && present
        ? SetNamedSecurityInfoW(
              const_cast<LPWSTR>(reinterpret_cast<LPCWSTR>(nativePath.utf16())),
              SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
              nullptr, nullptr, acl, nullptr)
        : ERROR_INVALID_SECURITY_DESCR;
    LocalFree(descriptor);
    return result == ERROR_SUCCESS;
#else
    return QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                      QFileDevice::ExeOwner);
#endif
}

std::unique_ptr<QFile> OpenLockedInstaller(const QString &path) {
#ifdef Q_OS_WIN
    const auto nativePath = QDir::toNativeSeparators(path);
    const auto handle = CreateFileW(reinterpret_cast<LPCWSTR>(nativePath.utf16()),
        GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr);
    if (handle == INVALID_HANDLE_VALUE) return {};
    BY_HANDLE_FILE_INFORMATION information{};
    if (!GetFileInformationByHandle(handle, &information) ||
        (information.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
        CloseHandle(handle);
        return {};
    }
    const int descriptor = _open_osfhandle(reinterpret_cast<intptr_t>(handle), _O_RDONLY | _O_BINARY);
    if (descriptor == -1) {
        CloseHandle(handle);
        return {};
    }
    auto file = std::make_unique<QFile>();
    if (!file->open(descriptor, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        _close(descriptor);
        return {};
    }
    return file;
#elif defined(Q_OS_LINUX)
    const auto encoded = QFile::encodeName(path);
    const int descriptor = ::open(encoded.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (descriptor < 0) return {};
    struct stat status{};
    if (::fstat(descriptor,&status) != 0 || !S_ISREG(status.st_mode)) { ::close(descriptor); return {}; }
    auto file = std::make_unique<QFile>();
    if (!file->open(descriptor,QIODevice::ReadOnly,QFileDevice::AutoCloseHandle)) { ::close(descriptor); return {}; }
    return file;
#else
    return {};
#endif
}

#ifdef Q_OS_WIN
HANDLE LockInstallerDirectory(const QString &path) {
    const auto nativePath = QDir::toNativeSeparators(path);
    const auto handle = CreateFileW(reinterpret_cast<LPCWSTR>(nativePath.utf16()),
        FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return nullptr;
    BY_HANDLE_FILE_INFORMATION information{};
    if (!GetFileInformationByHandle(handle, &information) ||
        !(information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (information.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        CloseHandle(handle);
        return nullptr;
    }
    return handle;
}
#endif

bool StartVerifiedInstaller(const QString &path, const QString &workingDirectory) {
#ifdef Q_OS_WIN
    const auto nativePath = QDir::toNativeSeparators(path);
    const auto nativeDirectory = QDir::toNativeSeparators(workingDirectory);
    SHELLEXECUTEINFOW request{};
    request.cbSize = sizeof(request);
    request.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    request.lpVerb = L"runas";
    request.lpFile = reinterpret_cast<LPCWSTR>(nativePath.utf16());
    request.lpParameters = nullptr;
    request.lpDirectory = reinterpret_cast<LPCWSTR>(nativeDirectory.utf16());
    request.nShow = SW_SHOWNORMAL;
    const bool started = ShellExecuteExW(&request);
    if (request.hProcess) CloseHandle(request.hProcess);
    return started;
#else
    Q_UNUSED(path);
    Q_UNUSED(workingDirectory);
    return false;
#endif
}

struct ScopedDirectoryLock {
    void *handle = nullptr;

    ~ScopedDirectoryLock() {
#ifdef Q_OS_WIN
        if (handle) CloseHandle(handle);
#endif
    }
};

QStringList SplitConfigTokens(const QString &raw) {
    QStringList out;
    const auto parts = raw.split(QChar(';'));
    for (const auto &part : parts) {
        const auto subparts = part.split(QChar(','));
        for (const auto &token : subparts) {
            const auto trimmed = token.trimmed();
            if (!trimmed.isEmpty()) out.append(trimmed);
        }
    }
    return out;
}

} // namespace

#ifdef Q_OS_WIN
namespace {

bool VerifyWindowsInstallerSignatureInternal(
    const QString &filePath,
    HANDLE hFile,
    const QList<QByteArray> &buildTrustedSignerSha256s,
    const QStringList &buildTrustedPublisherNames,
    const QList<QByteArray> &manifestSignerSha256s,
    bool offlineCacheOnly) {
    if (filePath.isEmpty() || !hFile || hFile == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER zeroOffset{};
    if (!SetFilePointerEx(hFile, zeroOffset, nullptr, FILE_BEGIN)) {
        return false;
    }

    const auto nativePath = QDir::toNativeSeparators(filePath);
    WINTRUST_FILE_INFO fileInfo{};
    fileInfo.cbStruct = sizeof(fileInfo);
    fileInfo.pcwszFilePath = reinterpret_cast<LPCWSTR>(nativePath.utf16());
    fileInfo.hFile = hFile;
    fileInfo.pgKnownSubject = nullptr;

    WINTRUST_DATA trustData{};
    trustData.cbStruct = sizeof(trustData);
    trustData.dwUIChoice = WTD_UI_NONE;
    trustData.fdwRevocationChecks = offlineCacheOnly ? WTD_REVOKE_NONE : WTD_REVOKE_WHOLECHAIN;
    trustData.dwUnionChoice = WTD_CHOICE_FILE;
    trustData.pFile = &fileInfo;
    trustData.dwStateAction = WTD_STATEACTION_VERIFY;
    trustData.dwProvFlags = WTD_SAFER_FLAG | WTD_REVOCATION_CHECK_CHAIN_EXCLUDE_ROOT |
        (offlineCacheOnly ? WTD_CACHE_ONLY_URL_RETRIEVAL : 0);

    GUID actionId = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    struct StateCloser {
        WINTRUST_DATA *data;
        GUID *action;
        ~StateCloser() {
            if (data && data->hWVTStateData) {
                data->dwStateAction = WTD_STATEACTION_CLOSE;
                WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), action, data);
            }
        }
    } closer{&trustData, &actionId};

    const LONG trustStatus = WinVerifyTrust(
        static_cast<HWND>(INVALID_HANDLE_VALUE), &actionId, &trustData);
    if (trustStatus != ERROR_SUCCESS) {
        return false;
    }

    if (buildTrustedSignerSha256s.isEmpty() &&
        buildTrustedPublisherNames.isEmpty() &&
        manifestSignerSha256s.isEmpty()) {
        return true;
    }

    CRYPT_PROVIDER_DATA *provData = WTHelperProvDataFromStateData(trustData.hWVTStateData);
    CRYPT_PROVIDER_SGNR *signer = provData ? WTHelperGetProvSignerFromChain(provData, 0, FALSE, 0) : nullptr;
    if (!signer || signer->csCertChain == 0 || !signer->pasCertChain || !signer->pasCertChain[0].pCert) {
        return false;
    }

    if (!buildTrustedPublisherNames.isEmpty()) {
        PCCERT_CONTEXT leaf = signer->pasCertChain[0].pCert;
        const DWORD needed = CertGetNameStringW(
            leaf, CERT_NAME_ATTR_TYPE, 0, const_cast<LPSTR>(szOID_COMMON_NAME), nullptr, 0);
        if (needed <= 1) {
            return false;
        }
        std::vector<wchar_t> cnBuf(needed, L'\0');
        const DWORD copied = CertGetNameStringW(
            leaf, CERT_NAME_ATTR_TYPE, 0, const_cast<LPSTR>(szOID_COMMON_NAME), cnBuf.data(), needed);
        if (copied <= 1) {
            return false;
        }
        const QString leafCn = QString::fromWCharArray(cnBuf.data(), static_cast<int>(copied - 1)).trimmed();
        if (!buildTrustedPublisherNames.contains(leafCn)) {
            return false;
        }
    }

    if (!buildTrustedSignerSha256s.isEmpty() || !manifestSignerSha256s.isEmpty()) {
        bool buildPinMatched = buildTrustedSignerSha256s.isEmpty();
        bool manifestPinMatched = manifestSignerSha256s.isEmpty();
        for (DWORD idx = 0; idx < signer->csCertChain; ++idx) {
            PCCERT_CONTEXT cert = signer->pasCertChain[idx].pCert;
            if (!cert || !cert->pbCertEncoded || cert->cbCertEncoded == 0) continue;
            const QByteArray der(
                reinterpret_cast<const char *>(cert->pbCertEncoded),
                static_cast<int>(cert->cbCertEncoded));
            const QByteArray digest = QCryptographicHash::hash(der, QCryptographicHash::Sha256);
            if (!buildPinMatched && buildTrustedSignerSha256s.contains(digest)) {
                buildPinMatched = true;
            }
            if (!manifestPinMatched && manifestSignerSha256s.contains(digest)) {
                manifestPinMatched = true;
            }
            if (buildPinMatched && manifestPinMatched) {
                break;
            }
        }
        if (!buildPinMatched || !manifestPinMatched) {
            return false;
        }
    }

    return true;
}

} // namespace

struct UpdateService::SignatureTaskState {
    std::mutex mutex;
    UpdateService *owner = nullptr;
};

bool VerifyWindowsInstallerSignature(
    const QString &filePath,
    void *lockedFileHandle,
    const QList<QByteArray> &trustedSignerSha256s,
    const QStringList &trustedPublisherNames,
    bool offlineCacheOnly) {
    return VerifyWindowsInstallerSignatureInternal(
        filePath,
        reinterpret_cast<HANDLE>(lockedFileHandle),
        trustedSignerSha256s,
        trustedPublisherNames,
        QList<QByteArray>(),
        offlineCacheOnly);
}
#endif

UpdateService::UpdateService(Configuration configuration, QString currentVersion, QObject *parent,
                             QNetworkAccessManager *network)
    : QObject(parent)
    , configuration_(std::move(configuration))
    , currentVersion_(std::move(currentVersion))
    , network_(network)
    , deadline_(new QTimer(this)) {
    if (network_) {
        Q_ASSERT(network_->thread() == thread());
        network_->setParent(this);
    }
    deadline_->setSingleShot(true);
    connect(deadline_, &QTimer::timeout, this, [this] {
        if (operation_ == Operation::Manifest || operation_ == Operation::Installer) {
            retryOrFail(Error::Network);
        }
    });
    loadPersistedManifestWatermark();
}

QString UpdateService::manifestWatermarkSettingsKey() const {
    if (configuration_.primaryUrl.isEmpty() || configuration_.publicKey.size() != 32) {
        return {};
    }
    QCryptographicHash scopeHash(QCryptographicHash::Sha256);
    scopeHash.addData(configuration_.primaryUrl.toEncoded());
    scopeHash.addData(QByteArrayLiteral("\n"));
    scopeHash.addData(configuration_.publicKey);
    return QStringLiteral("updates/highestPublishedAt/") +
        QString::fromLatin1(scopeHash.result().toHex());
}

void UpdateService::loadPersistedManifestWatermark() {
    if (QCoreApplication::organizationName().isEmpty() ||
        QCoreApplication::applicationName().isEmpty()) {
        return;
    }
    const QString key = manifestWatermarkSettingsKey();
    if (key.isEmpty()) return;
    QSettings settings;
    if (settings.status() != QSettings::NoError) return;
    bool ok = false;
    const qint64 stored = settings.value(key, 0LL).toLongLong(&ok);
    if (ok && stored > 0) {
        persistedPublishedAtSec_ = stored;
        highestSeenPublishedAtSec_ = std::max(highestSeenPublishedAtSec_, stored);
    }
}

void UpdateService::persistManifestWatermarkIfAdvanced(qint64 publishedAtEpochSec) {
    if (publishedAtEpochSec <= 0 || publishedAtEpochSec <= persistedPublishedAtSec_) {
        return;
    }
    if (QCoreApplication::organizationName().isEmpty() ||
        QCoreApplication::applicationName().isEmpty()) {
        return;
    }
    const QString key = manifestWatermarkSettingsKey();
    if (key.isEmpty()) return;
    QSettings settings;
    if (settings.status() != QSettings::NoError) return;
    settings.setValue(key, publishedAtEpochSec);
    if (settings.status() == QSettings::NoError) {
        persistedPublishedAtSec_ = publishedAtEpochSec;
    }
}

UpdateService::~UpdateService() {
    stopActiveOperation();
}

Configuration UpdateService::BuildConfiguration() {
    Configuration result;
#ifdef Q_OS_WIN
    result.allowCleartextStaticOrigin = (COHAVORA_UPDATE_ALLOW_HTTP_ORIGIN_INT != 0);
    result.requireAuthenticode = true;
    const auto primaryText = QString::fromUtf8(COHAVORA_UPDATE_PRIMARY_URL);
#else
    const auto primaryText = QString::fromUtf8(COHAVORA_LINUX_UPDATE_PRIMARY_URL);
#endif
    result.primaryUrl = QUrl(primaryText);
    if (result.primaryUrl.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0
        && (!result.allowCleartextStaticOrigin || !IsAllowedUpdateUrlText(primaryText))) {
        // Keep the original-text rejection visible to hasValidConfiguration()
        // after QUrl has canonicalized escaped characters and padded ports.
        result.primaryUrl = QUrl(QStringLiteral("invalid-update-primary"));
    }
#ifdef Q_OS_WIN
    result.fallbackUrl = QUrl(QString::fromUtf8(COHAVORA_UPDATE_FALLBACK_URL));
    const auto key = QByteArray(COHAVORA_UPDATE_PUBLIC_KEY_HEX);
#else
    result.fallbackUrl = QUrl(QString::fromUtf8(COHAVORA_LINUX_UPDATE_FALLBACK_URL));
    const auto key = QByteArray(COHAVORA_LINUX_UPDATE_PUBLIC_KEY_HEX);
#endif
    // QByteArray::fromHex ignores invalid characters, so validate the source first.
    const bool validHex = key.size() == 64 && std::all_of(key.cbegin(), key.cend(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    });
    result.publicKey = key.isEmpty() ? QByteArray() :
        validHex ? QByteArray::fromHex(key) : QByteArray(1, '\0');
#ifdef Q_OS_WIN
    for (const auto &hexToken : SplitConfigTokens(QString::fromUtf8(COHAVORA_UPDATE_TRUSTED_SIGNER_SHA256S))) {
        const auto clean = QString(hexToken).remove(QChar(':')).toLatin1();
        const bool okHex = clean.size() == 64 && std::all_of(clean.cbegin(), clean.cend(), [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        });
        result.trustedSignerSha256s.append(okHex ? QByteArray::fromHex(clean) : QByteArray(1, '\0'));
    }
    result.trustedPublisherNames = SplitConfigTokens(QString::fromUtf8(COHAVORA_UPDATE_TRUSTED_PUBLISHER_NAMES));
#endif
    return result;
}

bool UpdateService::isAllowedRequest(const QUrl &url) const {
#ifdef Q_OS_WIN
    return configuration_.allowCleartextStaticOrigin ? IsAllowedUpdateUrl(url) : IsSecureUrl(url);
#else
    return IsSecureUrl(url);
#endif
}

bool UpdateService::checksConfigured() const {
#ifndef Q_OS_WIN
    if (!LinuxPackagePlatformSupported()) return false;
#endif
    const bool validPins = std::all_of(
        configuration_.trustedSignerSha256s.cbegin(), configuration_.trustedSignerSha256s.cend(),
        [](const QByteArray &pin) { return pin.size() == 32; });
    return isAllowedRequest(configuration_.primaryUrl) && configuration_.publicKey.size() == 32 && validPins &&
        (configuration_.fallbackUrl.isEmpty() || IsSecureUrl(configuration_.fallbackUrl));
}

bool UpdateService::hasValidConfiguration() {
#ifndef Q_OS_WIN
    if (!LinuxPackagePlatformSupported()) { fail(Error::NotConfigured); return false; }
#endif
    if (configuration_.primaryUrl.isEmpty() || configuration_.publicKey.isEmpty()) {
        fail(Error::NotConfigured);
        return false;
    }
    const bool validPins = std::all_of(
        configuration_.trustedSignerSha256s.cbegin(), configuration_.trustedSignerSha256s.cend(),
        [](const QByteArray &pin) { return pin.size() == 32; });
    if (!isAllowedRequest(configuration_.primaryUrl) ||
        (!configuration_.fallbackUrl.isEmpty() && !IsSecureUrl(configuration_.fallbackUrl)) ||
        configuration_.publicKey.size() != 32 || !validPins || !IsValidVersion(currentVersion_) ||
        configuration_.requestTimeoutMs <= 0 || configuration_.downloadTimeoutMs <= 0 ||
        configuration_.maxManifestAgeSeconds < 0) {
        fail(Error::InvalidConfiguration);
        return false;
    }
    return true;
}

void UpdateService::setState(State state, Error error) {
    state_ = state;
    error_ = error;
    emit changed();
}

void UpdateService::stopActiveOperation() {
    ++generation_;
#ifdef Q_OS_WIN
    if (signatureTaskState_) {
        std::lock_guard<std::mutex> lock(signatureTaskState_->mutex);
        signatureTaskState_->owner = nullptr;
    }
    signatureTaskState_.reset();
#endif
    deadline_->stop();
    if (reply_) {
        auto *reply = reply_.data();
        reply_.clear();
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    file_.reset();
    hash_.reset();
    exportFile_.reset();
    exportDirectory_.reset();
#ifdef Q_OS_LINUX
    if (exportDirectoryDescriptor_ >= 0) ::close(exportDirectoryDescriptor_);
    if (exportParentDescriptor_ >= 0) ::close(exportParentDescriptor_);
#endif
    exportDirectoryDescriptor_ = -1;
    exportParentDescriptor_ = -1;
    exportDirectoryPath_.clear();
#ifdef Q_OS_WIN
    if (directoryLock_) CloseHandle(directoryLock_);
#endif
    directoryLock_ = nullptr;
    manifestBytes_ = QByteArray();
    operation_ = Operation::None;
    drainQueued_ = false;
    launchPending_ = false;
}

void UpdateService::discardDownload() {
    file_.reset();
    hash_.reset();
    installerPath_.clear();
    downloadDirectory_.reset();
    receivedBytes_ = 0;
}

void UpdateService::check() {
    Q_ASSERT(QThread::currentThread() == thread());
    if (operation_ != Operation::None) return;
    stopActiveOperation();
    discardDownload();
    bestManifestCandidate_.reset();
    release_ = {};
    exportedPackagePath_.clear();
    if (!hasValidConfiguration()) return;
    sources_ = {configuration_.primaryUrl};
    if (!configuration_.fallbackUrl.isEmpty() && configuration_.fallbackUrl != configuration_.primaryUrl) {
        sources_.append(configuration_.fallbackUrl);
    }
    sourceIndex_ = 0;
    operation_ = Operation::Manifest;
    setState(State::Checking);
    if (operation_ == Operation::Manifest) beginManifestSource();
}

void UpdateService::beginManifestSource() {
    operation_ = Operation::Manifest;
    manifestBytes_.clear();
    receivedBytes_ = 0;
    redirectCount_ = 0;
    deadline_->start(configuration_.requestTimeoutMs);
    beginRequest(sources_.at(sourceIndex_));
}

void UpdateService::download() {
    Q_ASSERT(QThread::currentThread() == thread());
    if (state_ != State::Available || operation_ != Operation::None) return;
    stopActiveOperation();
    discardDownload();
    if (release_.urls.isEmpty() || release_.size <= 0 || release_.size > MaxInstallerBytes ||
        release_.sha256.size() != 32 || !IsValidVersion(release_.version)) {
        fail(Error::InvalidManifest);
        return;
    }
    const auto temporaryRoot = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    if (temporaryRoot.isEmpty()) {
        fail(Error::Disk);
        return;
    }
    downloadDirectory_ = std::make_unique<QTemporaryDir>(
        QDir(temporaryRoot).filePath(QStringLiteral("Cohavora-update-XXXXXX")));
    if (!downloadDirectory_->isValid() || !MakeDirectoryPrivate(downloadDirectory_->path())) {
        fail(Error::Disk);
        return;
    }
    installerPath_ = QDir(downloadDirectory_->path()).filePath(
#ifdef Q_OS_WIN
        QStringLiteral("Cohavora-%1-x64-Setup.exe").arg(release_.version));
#else
        QStringLiteral("cohavora_%1_amd64.deb").arg(release_.packageVersion));
#endif
    sources_ = release_.urls;
    sourceIndex_ = 0;
    operation_ = Operation::Installer;
    setState(State::Downloading);
    if (operation_ == Operation::Installer) beginDownloadSource();
}

void UpdateService::beginDownloadSource() {
    operation_ = Operation::Installer;
    receivedBytes_ = 0;
    redirectCount_ = 0;
    file_ = std::make_unique<QFile>(installerPath_ + QStringLiteral(".part"));
    if ((QFileInfo::exists(file_->fileName()) && !QFile::remove(file_->fileName())) ||
        !file_->open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        fail(Error::Disk);
        return;
    }
    hash_ = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
    deadline_->start(configuration_.downloadTimeoutMs);
    emit downloadProgress(0, release_.size);
    if (operation_ == Operation::Installer) beginRequest(sources_.at(sourceIndex_));
}

void UpdateService::beginRequest(const QUrl &url) {
    if (!isAllowedRequest(url)) {
        retryOrFail(operation_ == Operation::Manifest ? Error::InvalidManifest : Error::Integrity);
        return;
    }
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setRawHeader("Accept-Encoding", "identity");
    request.setRawHeader("Accept", operation_ == Operation::Manifest ? "application/json" : "application/octet-stream");
    request.setRawHeader("User-Agent", "Cohavora/" + currentVersion_.toLatin1() + " Updater");
    if (!network_) {
        network_ = new QNetworkAccessManager(this);
    }
    auto *reply = network_->get(request);
    reply_ = reply;
    drainQueued_ = false;
    reply->setReadBufferSize(FileChunkBytes * 2);
    const auto generation = generation_;
    connect(reply, &QNetworkReply::metaDataChanged, this, [this, reply, generation] {
        if (!isCurrent(reply, generation)) return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (IsRedirect(status) || (status != 0 && status != 200)) {
            finishReply(reply, generation);
            return;
        }
        if (status != 200) return;
        const auto encoding = reply->rawHeader("Content-Encoding").trimmed();
        if (!encoding.isEmpty() && encoding.toLower() != "identity") {
            retryOrFail(Error::Network);
            return;
        }
        if (reply->hasRawHeader("Content-Length")) {
            bool valid = false;
            const auto size = reply->rawHeader("Content-Length").toLongLong(&valid);
            if (!valid || size < 0) {
                retryOrFail(Error::Network);
            } else if (operation_ == Operation::Manifest && size > MaxManifestBytes) {
                retryOrFail(Error::InvalidManifest);
            } else if (operation_ == Operation::Installer && size != release_.size) {
                retryOrFail(Error::Integrity);
            }
        }
    });
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, generation] {
        consumeReply(reply, generation);
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation] {
        finishReply(reply, generation);
    });
}

bool UpdateService::isCurrent(QNetworkReply *reply, quint64 generation) const {
    return generation == generation_ && reply_ == reply &&
           (operation_ == Operation::Manifest || operation_ == Operation::Installer);
}

void UpdateService::consumeReply(QNetworkReply *reply, quint64 generation) {
    if (!isCurrent(reply, generation) ||
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) return;
    const auto chunk = reply->read(FileChunkBytes);
    if (!chunk.isEmpty()) {
        const auto maximum = operation_ == Operation::Manifest ? MaxManifestBytes : release_.size;
        if (chunk.size() > maximum - receivedBytes_) {
            retryOrFail(operation_ == Operation::Manifest ? Error::InvalidManifest : Error::Integrity);
            return;
        }
        receivedBytes_ += chunk.size();
        if (operation_ == Operation::Manifest) {
            manifestBytes_.append(chunk);
        } else {
            if (!file_ || file_->write(chunk) != chunk.size()) {
                fail(Error::Disk);
                return;
            }
            hash_->addData(chunk);
            emit downloadProgress(receivedBytes_, release_.size);
            if (!isCurrent(reply, generation)) return;
        }
    }
    if (reply->bytesAvailable() > 0 && !drainQueued_) {
        drainQueued_ = true;
        const QPointer<QNetworkReply> guardedReply(reply);
        QTimer::singleShot(0, this, [this, guardedReply, generation] {
            if (!guardedReply || !isCurrent(guardedReply.data(), generation)) return;
            drainQueued_ = false;
            consumeReply(guardedReply.data(), generation);
            if (guardedReply && isCurrent(guardedReply.data(), generation) &&
                guardedReply->isFinished() && guardedReply->bytesAvailable() == 0) {
                finishReply(guardedReply.data(), generation);
            }
        });
    }
}

void UpdateService::finishReply(QNetworkReply *reply, quint64 generation) {
    if (!isCurrent(reply, generation)) return;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (IsRedirect(status)) {
        const auto redirection = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        const auto target = reply->url().resolved(redirection);
        bool canonicalWebLocation = true;
        if (!IsSecureUrl(target)) {
            // Read the original Location before QUrl removes dot segments or
            // normalizes percent-encoded letters and noncanonical port forms.
            const auto rawLocation = reply->rawHeader("Location");
            const auto locationText = QString::fromUtf8(rawLocation);
            if (rawLocation.isEmpty() || locationText.toUtf8() != rawLocation) {
                canonicalWebLocation = false;
            } else if (!redirection.isRelative()) {
                canonicalWebLocation = IsAllowedUpdateUrlText(locationText);
            } else if (locationText.startsWith(QStringLiteral("//"))) {
                canonicalWebLocation = IsAllowedUpdateUrlText(QStringLiteral("http:") + locationText);
            } else if (locationText.startsWith(QLatin1Char('/'))) {
                canonicalWebLocation = IsAllowedUpdateUrlText(
                    QStringLiteral("http://123.56.225.164") + locationText);
            } else {
                canonicalWebLocation = IsAllowedUpdateUrlText(
                    QStringLiteral("http://123.56.225.164/downloads/") + locationText);
            }
        }
        // A signed HTTP primary may redirect within the allowed Web subtree or
        // to HTTPS. Requests that started on HTTPS never downgrade to HTTP.
        if (!isAllowedRequest(target)
            || !canonicalWebLocation
            || (IsSecureUrl(reply->url()) && !IsSecureUrl(target))
            || ++redirectCount_ > MaximumRedirects) {
            retryOrFail(Error::Network);
            return;
        }
        reply_.clear();
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
        // The per-source deadline keeps running across redirects.
        beginRequest(target);
        return;
    }
    if (status != 200 || reply->error() != QNetworkReply::NoError) {
        retryOrFail(Error::Network);
        return;
    }
    if (!reply->isFinished()) return;
    consumeReply(reply, generation);
    if (!isCurrent(reply, generation) || reply->bytesAvailable() > 0) return;

    if (operation_ == Operation::Manifest) {
        const QByteArray rawManifest = std::exchange(manifestBytes_, QByteArray());
#ifdef Q_OS_WIN
        const auto parsed = ParseManifest(rawManifest, configuration_.publicKey);
#else
        const auto parsed = ParseLinuxManifest(rawManifest, configuration_.publicKey);
#endif
        if (!parsed) {
            retryOrFail(Error::InvalidManifest);
            return;
        }
        const qint64 nowSec = configuration_.referenceNowEpochSec.value_or(
            QDateTime::currentSecsSinceEpoch());
        if (!IsManifestFresh(*parsed, nowSec, configuration_.maxManifestAgeSeconds)) {
            retryOrFail(Error::InvalidManifest);
            return;
        }
        if (highestSeenPublishedAtSec_ > 0 && parsed->publishedAtEpochSec < highestSeenPublishedAtSec_) {
            retryOrFail(Error::InvalidManifest);
            return;
        }
        const bool hasAllowedDownloadUrl = std::any_of(
            parsed->urls.cbegin(), parsed->urls.cend(),
            [this](const QUrl &u) { return isAllowedRequest(u); });
        if (!hasAllowedDownloadUrl) {
            retryOrFail(Error::InvalidManifest);
            return;
        }
        if (!bestManifestCandidate_
            || IsNewerVersion(parsed->version, bestManifestCandidate_->version)
            || (parsed->version == bestManifestCandidate_->version
                && parsed->publishedAtEpochSec > bestManifestCandidate_->publishedAtEpochSec)) {
            bestManifestCandidate_ = *parsed;
        }
        const bool newer = IsNewerVersion(parsed->version, currentVersion_);
        if (!newer && sourceIndex_ + 1 < sources_.size()) {
            retryOrFail(Error::None);
            return;
        }
        const Release chosen = *bestManifestCandidate_;
        bestManifestCandidate_.reset();
        highestSeenPublishedAtSec_ = std::max(highestSeenPublishedAtSec_, chosen.publishedAtEpochSec);
        persistManifestWatermarkIfAdvanced(highestSeenPublishedAtSec_);
        lastVerifiedManifestDigest_ = chosen.manifestDigest;
        const bool chosenNewer = IsNewerVersion(chosen.version, currentVersion_);
        release_ = chosen;
        stopActiveOperation();
        setState(chosenNewer ? State::Available : State::UpToDate);
        return;
    }

    if (receivedBytes_ != release_.size || !hash_ || hash_->result() != release_.sha256) {
        retryOrFail(Error::Integrity);
        return;
    }
    if (!file_ || file_->size() != release_.size || !file_->flush()) {
        fail(Error::Disk);
        return;
    }
    const auto partialPath = file_->fileName();
    file_->close();
    if (!QFile::rename(partialPath, installerPath_)) {
        fail(Error::Disk);
        return;
    }
    stopActiveOperation();
    setState(State::Ready);
}

void UpdateService::retryOrFail(Error error) {
    const auto operation = operation_;
    if (operation != Operation::Manifest && operation != Operation::Installer) return;
    stopActiveOperation();
    ++sourceIndex_;
    if (sourceIndex_ >= sources_.size()) {
        if (operation == Operation::Manifest && bestManifestCandidate_.has_value()) {
            const Release chosen = *bestManifestCandidate_;
            bestManifestCandidate_.reset();
            highestSeenPublishedAtSec_ = std::max(highestSeenPublishedAtSec_, chosen.publishedAtEpochSec);
            persistManifestWatermarkIfAdvanced(highestSeenPublishedAtSec_);
            lastVerifiedManifestDigest_ = chosen.manifestDigest;
            const bool chosenNewer = IsNewerVersion(chosen.version, currentVersion_);
            release_ = chosen;
            setState(chosenNewer ? State::Available : State::UpToDate);
            return;
        }
        fail(error);
        return;
    }
    if (operation == Operation::Manifest) beginManifestSource();
    else beginDownloadSource();
}

void UpdateService::fail(Error error) {
    bestManifestCandidate_.reset();
    stopActiveOperation();
    discardDownload();
    setState(State::Failed, error);
}

void UpdateService::cancel() {
    Q_ASSERT(QThread::currentThread() == thread());
    if (operation_ == Operation::None && state_ != State::Ready) return;
    bestManifestCandidate_.reset();
    stopActiveOperation();
    discardDownload();
    setState(State::Idle);
}

bool UpdateService::launchInstaller() {
    Q_ASSERT(QThread::currentThread() == thread());
#ifndef Q_OS_WIN
    return false;
#else
    if (state_ != State::Ready || operation_ != Operation::None || installerPath_.isEmpty()) return false;
    directoryLock_ = LockInstallerDirectory(downloadDirectory_->path());
    if (!directoryLock_) {
        fail(Error::Integrity);
        return false;
    }
    file_ = OpenLockedInstaller(installerPath_);
    if (!file_ || file_->size() != release_.size) {
        fail(Error::Integrity);
        return false;
    }
    hash_ = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
    receivedBytes_ = 0;
    operation_ = Operation::Launch;
    launchPending_ = true;
    const auto generation = generation_;
    setState(State::Verifying);
    QTimer::singleShot(0, this, [this, generation] { verifyInstallerChunk(generation); });
    return true;
#endif
}

bool UpdateService::exportPackage(const QString &parentDirectory) {
    Q_ASSERT(QThread::currentThread() == thread());
#ifndef Q_OS_LINUX
    Q_UNUSED(parentDirectory);
    return false;
#else
    if (!checksConfigured() || state_ != State::Ready || operation_ != Operation::None ||
        release_.artifact != Artifact::Ubuntu2404Amd64Deb) return false;
    const auto canonicalParent = QFileInfo(parentDirectory).canonicalFilePath();
    if (!QDir::isAbsolutePath(parentDirectory) || canonicalParent.isEmpty()) {
        fail(Error::Disk);
        return false;
    }
    exportParentDescriptor_ = ::open(QFile::encodeName(canonicalParent).constData(),
        O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat parentStatus{};
    if (exportParentDescriptor_ < 0 || ::fstat(exportParentDescriptor_,&parentStatus) != 0 ||
        parentStatus.st_uid != ::getuid() || (parentStatus.st_mode & 0022) != 0) {
        fail(Error::Disk);
        return false;
    }
    file_ = OpenLockedInstaller(installerPath_);
    if (!file_ || file_->size() != release_.size) { fail(Error::Integrity); return false; }
    const auto anchoredParent = QStringLiteral("/proc/self/fd/%1").arg(exportParentDescriptor_);
    exportDirectory_ = std::make_unique<QTemporaryDir>(QDir(anchoredParent).filePath(
        QStringLiteral("Cohavora-update-%1-XXXXXX").arg(release_.version)));
    if (!exportDirectory_->isValid() || !MakeDirectoryPrivate(exportDirectory_->path())) {
        fail(Error::Disk); return false;
    }
    exportDirectoryPath_ = QDir(canonicalParent).filePath(QFileInfo(exportDirectory_->path()).fileName());
    exportDirectoryDescriptor_ = ::open(QFile::encodeName(exportDirectory_->path()).constData(),
        O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (!exportDirectoryMatchesPath()) { fail(Error::Disk); return false; }
    const auto anchoredDirectory = QStringLiteral("/proc/self/fd/%1").arg(exportDirectoryDescriptor_);
    exportFile_ = std::make_unique<QSaveFile>(QDir(anchoredDirectory).filePath(
        QStringLiteral("cohavora_%1_amd64.deb").arg(release_.packageVersion)));
    exportFile_->setDirectWriteFallback(false);
    if (!exportFile_->open(QIODevice::WriteOnly) ||
        !exportFile_->setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        fail(Error::Disk); return false;
    }
    hash_ = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
    receivedBytes_ = 0;
    operation_ = Operation::Export;
    const auto generation = generation_;
    QTimer::singleShot(0,this,[this,generation] { verifyInstallerChunk(generation); });
    setState(State::Verifying);
    return true;
#endif
}

bool UpdateService::exportDirectoryMatchesPath() const {
#ifdef Q_OS_LINUX
    struct stat opened{}, visible{};
    return exportDirectoryDescriptor_ >= 0 &&
        ::fstat(exportDirectoryDescriptor_,&opened) == 0 &&
        ::lstat(QFile::encodeName(exportDirectoryPath_).constData(),&visible) == 0 &&
        S_ISDIR(visible.st_mode) && opened.st_dev == visible.st_dev && opened.st_ino == visible.st_ino;
#else
    return false;
#endif
}

void UpdateService::verifyInstallerChunk(quint64 generation) {
    if (generation != generation_ || (operation_ != Operation::Launch && operation_ != Operation::Export) || !file_) return;
    const auto chunk = file_->read(FileChunkBytes);
    if (chunk.isEmpty() && (file_->error() != QFileDevice::NoError || !file_->atEnd())) {
        fail(Error::Disk);
        return;
    }
    if (chunk.size() > release_.size - receivedBytes_) {
        fail(Error::Integrity);
        return;
    }
    receivedBytes_ += chunk.size();
    hash_->addData(chunk);
    if (operation_ == Operation::Export && (!exportFile_ || exportFile_->write(chunk) != chunk.size())) {
        fail(Error::Disk); return;
    }
    if (!file_->atEnd()) {
        QTimer::singleShot(0, this, [this, generation] { verifyInstallerChunk(generation); });
        return;
    }
    if (receivedBytes_ != release_.size || file_->size() != release_.size ||
        hash_->result() != release_.sha256) {
        fail(Error::Integrity);
        return;
    }
#ifdef Q_OS_WIN
    if (operation_ == Operation::Launch && configuration_.requireAuthenticode) {
        const int fd = file_->handle();
        HANDLE lockedHandle = (fd >= 0) ? reinterpret_cast<HANDLE>(_get_osfhandle(fd)) : INVALID_HANDLE_VALUE;
        HANDLE dupHandle = INVALID_HANDLE_VALUE;
        if (!lockedHandle || lockedHandle == INVALID_HANDLE_VALUE ||
            !DuplicateHandle(
                GetCurrentProcess(),
                lockedHandle,
                GetCurrentProcess(),
                &dupHandle,
                0,
                FALSE,
                DUPLICATE_SAME_ACCESS)) {
            fail(Error::Integrity);
            return;
        }
        std::shared_ptr<void> ownedHandle(dupHandle, [](void *h) {
            if (h && h != INVALID_HANDLE_VALUE) {
                CloseHandle(reinterpret_cast<HANDLE>(h));
            }
        });
        auto taskState = std::make_shared<SignatureTaskState>();
        taskState->owner = this;
        signatureTaskState_ = taskState;
        const QString path = installerPath_;
        const QList<QByteArray> buildPins = configuration_.trustedSignerSha256s;
        const QStringList buildPublishers = configuration_.trustedPublisherNames;
        const QList<QByteArray> manifestPins = release_.signerSha256s;
        // Keep file_ and directoryLock_ open on UpdateService while the single
        // WinVerifyTrust call runs in the background to prevent TOCTOU tampering.
        QThreadPool::globalInstance()->start(
            [taskState, ownedHandle, path, buildPins, buildPublishers, manifestPins, generation]() {
                {
                    std::lock_guard<std::mutex> lock(taskState->mutex);
                    if (!taskState->owner) {
                        return;
                    }
                }
                const bool signatureOk = VerifyWindowsInstallerSignatureInternal(
                    path,
                    reinterpret_cast<HANDLE>(ownedHandle.get()),
                    buildPins,
                    buildPublishers,
                    manifestPins,
                    false);
                std::lock_guard<std::mutex> lock(taskState->mutex);
                if (!taskState->owner) {
                    return;
                }
                UpdateService *owner = taskState->owner;
                QMetaObject::invokeMethod(
                    owner,
                    [owner, generation, signatureOk]() {
                        owner->finishLaunchAfterSignature(generation, signatureOk);
                    },
                    Qt::QueuedConnection);
            });
        return;
    }
#endif
    if (operation_ == Operation::Export) {
        if (!exportDirectoryMatchesPath()) { fail(Error::Disk); return; }
        if (!exportFile_->commit()) { fail(Error::Disk); return; }
        if (!exportDirectoryMatchesPath()) { fail(Error::Disk); return; }
        exportedPackagePath_ = QDir(exportDirectoryPath_).filePath(QFileInfo(exportFile_->fileName()).fileName());
        exportDirectory_->setAutoRemove(false);
        stopActiveOperation();
        discardDownload();
        setState(State::Exported);
        return;
    }
    executeVerifiedLaunch(generation);
}

#ifdef Q_OS_WIN
void UpdateService::finishLaunchAfterSignature(quint64 generation, bool signatureOk) {
    if (generation != generation_ || operation_ != Operation::Launch) return;
    signatureTaskState_.reset();
    if (!signatureOk) {
        fail(Error::Integrity);
        return;
    }
    executeVerifiedLaunch(generation);
}
#endif

void UpdateService::executeVerifiedLaunch(quint64 generation) {
    // Keep the Windows read lock until the launch API has started the executable.
    // The user explicitly requests startup; Windows presents the existing
    // all-users installer's UAC prompt. No server-supplied arguments are passed.
    // ShellExecuteEx can pump native messages: cancellation or destruction must
    // not release this attempt's files or locks while that call is running.
    const auto path = installerPath_;
    auto directory = std::move(downloadDirectory_);
    auto installer = std::move(file_);
    const ScopedDirectoryLock directoryLock{std::exchange(directoryLock_, nullptr)};
    const QPointer<UpdateService> guardedThis(this);
    const bool started = StartVerifiedInstaller(path, directory->path());
    // A detached installer must survive destruction of the application/service.
    if (started) directory->setAutoRemove(false);
    if (!guardedThis || generation != guardedThis->generation_ ||
        guardedThis->operation_ != Operation::Launch) return;
    if (!started) {
        guardedThis->fail(Error::Launch);
        return;
    }
    guardedThis->stopActiveOperation();
    guardedThis->setState(State::InstallerStarted);
    if (guardedThis) emit guardedThis->installerStarted();
}

} // namespace Cohavora::Update
