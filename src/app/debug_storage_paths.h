// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#if !defined(COHAVORA_ENABLE_DEBUG_OPTIONS)
#define COHAVORA_ENABLE_DEBUG_OPTIONS 1
#endif

#include <QtCore/QString>
#include <filesystem>

namespace MeetingApp {

struct DebugStoragePaths final {
	bool valid = true;
	bool enabled = false;
	std::filesystem::path root;
	std::filesystem::path crashEvidence;
	std::filesystem::path diagnostics;
	std::filesystem::path stabilityLedger;
	std::filesystem::path telemetryReports;
	std::filesystem::path emojiCache;
};

} // namespace MeetingApp

#include <QtCore/QDir>
#include <QtCore/QRegularExpression>
#include <cstring>
#ifdef Q_OS_WIN
#include <QtCore/qt_windows.h>
#include <aclapi.h>
#include <sddl.h>
#ifdef _MSC_VER
#pragma comment(lib, "advapi32.lib")
#endif
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include "src/platform/qt_path.h"
#endif
#include <array>
#include <memory>
#include <vector>

namespace MeetingApp {
inline bool NativeDebugOptionEnabled(int argc, char *const argv[]) noexcept {
#if !COHAVORA_ENABLE_DEBUG_OPTIONS
	(void)argc;
	(void)argv;
	return false;
#else
	bool enabled = false;
	for (int i = 1; i < argc; ++i) {
		const auto argument = argv[i];
		if (!argument) continue;
		if (!std::strcmp(argument, "-u") || !std::strcmp(argument, "--username") ||
			!std::strcmp(argument, "-p") || !std::strcmp(argument, "--password")) {
			if (i + 1 < argc) ++i;
		} else if (!std::strcmp(argument, "--debug")) {
			enabled = true;
		}
	}
	return enabled;
#endif
}

#ifdef Q_OS_WIN
namespace debug_storage_detail {
inline bool IsPrivateDirectory(const std::filesystem::path &path) {
	PSID owner = nullptr;
	PACL acl = nullptr;
	PSECURITY_DESCRIPTOR descriptor = nullptr;
	if (GetNamedSecurityInfoW(const_cast<wchar_t *>(path.c_str()), SE_FILE_OBJECT,
		OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
		&owner, nullptr, &acl, nullptr, &descriptor) != ERROR_SUCCESS) return false;
	const std::unique_ptr<void, decltype(&LocalFree)> descriptorGuard(descriptor, &LocalFree);
	if (!owner || !acl) return false;
	HANDLE token = nullptr;
	if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
	const std::unique_ptr<void, decltype(&CloseHandle)> tokenGuard(token, &CloseHandle);
	DWORD length = 0;
	GetTokenInformation(token, TokenUser, nullptr, 0, &length);
	if (!length) return false;
	std::vector<BYTE> buffer(length);
	if (!GetTokenInformation(token, TokenUser, buffer.data(), length, &length) ||
		!EqualSid(owner, reinterpret_cast<TOKEN_USER *>(buffer.data())->User.Sid)) return false;
	// Match the diagnostic sink's privacy contract; never weaken it for a debug root.
	for (const auto kind : {WinWorldSid, WinAuthenticatedUserSid, WinBuiltinUsersSid}) {
		std::array<BYTE, SECURITY_MAX_SID_SIZE> sid{};
		DWORD size = static_cast<DWORD>(sid.size());
		if (!CreateWellKnownSid(kind, nullptr, sid.data(), &size)) return false;
		TRUSTEE_W trustee{};
		BuildTrusteeWithSidW(&trustee, sid.data());
		ACCESS_MASK rights = 0;
		if (GetEffectiveRightsFromAclW(acl, &trustee, &rights) != ERROR_SUCCESS) return false;
		constexpr ACCESS_MASK unsafe = GENERIC_ALL | GENERIC_READ | GENERIC_WRITE |
			FILE_READ_DATA | FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_DELETE_CHILD;
		if (rights & unsafe) return false;
	}
	return true;
}

inline bool CreatePrivateRoot(const std::filesystem::path &path) {
	HANDLE token = nullptr;
	if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
	const std::unique_ptr<void, decltype(&CloseHandle)> tokenGuard(token, &CloseHandle);
	DWORD length = 0;
	GetTokenInformation(token, TokenUser, nullptr, 0, &length);
	if (!length) return false;
	std::vector<BYTE> buffer(length);
	if (!GetTokenInformation(token, TokenUser, buffer.data(), length, &length)) return false;
	LPWSTR sid = nullptr;
	if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER *>(buffer.data())->User.Sid,
		&sid)) return false;
	const std::unique_ptr<void, decltype(&LocalFree)> sidGuard(sid, &LocalFree);
	const auto user = std::wstring(sid);
	const auto sddl = L"O:" + user + L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;" + user + L")";
	PSECURITY_DESCRIPTOR descriptor = nullptr;
	if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(),
		SDDL_REVISION_1, &descriptor, nullptr)) return false;
	const std::unique_ptr<void, decltype(&LocalFree)> descriptorGuard(descriptor, &LocalFree);
	SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
	// The private ACL is present at creation. Never rewrite an existing directory's ACL.
	if (!CreateDirectoryW(path.c_str(), &attributes) && GetLastError() != ERROR_ALREADY_EXISTS)
		return false;
	return IsPrivateDirectory(path);
}

inline bool SafeAncestors(const std::filesystem::path &path) {
	for (auto current = path; !current.empty(); current = current.parent_path()) {
		const auto attributes = GetFileAttributesW(current.c_str());
		if (attributes == INVALID_FILE_ATTRIBUTES) {
			const auto error = GetLastError();
			if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) return false;
		} else if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
			!(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
			return false;
		}
		if (current == current.parent_path()) break;
	}
	return true;
}
} // namespace

inline bool EnsurePrivateDebugDirectory(
	bool debugEnabled,
	const QString &root,
	std::filesystem::path *resolvedOut = nullptr) {
#if !COHAVORA_ENABLE_DEBUG_OPTIONS
	(void)resolvedOut;
	return !debugEnabled && root.isEmpty();
#else
	if (!debugEnabled || root.isEmpty()) return true;
	const auto normalized = QDir::fromNativeSeparators(root);
	// Local fully qualified drive paths only: no UNC/device namespace or drive-relative paths.
	if (normalized.size() < 4 || !normalized.at(0).isLetter() ||
		normalized.at(0).unicode() > 127 || normalized.at(1) != ':' ||
		normalized.at(2) != '/') return false;
	const auto components = normalized.mid(3).split('/');
	const QRegularExpression reserved(QStringLiteral(
		"^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])($|\\.)"),
		QRegularExpression::CaseInsensitiveOption);
	for (const auto &component : components) {
		if (component.isEmpty() || component == "." || component == ".." ||
			component.endsWith(' ') || component.endsWith('.') || reserved.match(component).hasMatch()) return false;
		for (const auto ch : component) {
			if (ch.unicode() < 32 || QStringLiteral(":*?\"<>|").contains(ch)) return false;
		}
	}
	const std::filesystem::path rootPath(normalized.toStdWString());
	if (!debug_storage_detail::SafeAncestors(rootPath)) return false;
	std::error_code parentError;
	std::filesystem::create_directories(rootPath.parent_path(), parentError);
	if (parentError || !debug_storage_detail::SafeAncestors(rootPath) ||
		!debug_storage_detail::CreatePrivateRoot(rootPath)) return false;
	if (resolvedOut) {
		*resolvedOut = rootPath;
	}
	return true;
#endif
}

inline DebugStoragePaths ResolveDebugStoragePaths(bool debugEnabled, const QString &root) {
	DebugStoragePaths result;
#if !COHAVORA_ENABLE_DEBUG_OPTIONS
	(void)debugEnabled;
	(void)root;
	return result;
#else
	if (!debugEnabled || root.isEmpty()) return result;
	result.valid = false;
	if (!EnsurePrivateDebugDirectory(debugEnabled, root, &result.root)) return result;
	result.crashEvidence = result.root / L"crash-evidence";
	result.diagnostics = result.root / L"diagnostics";
	result.stabilityLedger = result.root / L"telemetry" / L"stability-ledger-v1.json";
	result.telemetryReports = result.root / L"telemetry" / L"reports";
	result.emojiCache = result.root / L"cache" / L"emoji";
	const auto ledgerAttributes = GetFileAttributesW(result.stabilityLedger.c_str());
	if (ledgerAttributes != INVALID_FILE_ATTRIBUTES) {
		if (ledgerAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) return result;
	} else {
		const auto error = GetLastError();
		if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) return result;
	}
	for (const auto &directory : {result.crashEvidence, result.diagnostics,
		result.stabilityLedger.parent_path(), result.telemetryReports,
		result.emojiCache.parent_path(), result.emojiCache}) {
		if (!debug_storage_detail::SafeAncestors(directory)) return result;
		std::error_code error;
		std::filesystem::create_directories(directory, error);
		if (error || !debug_storage_detail::SafeAncestors(directory) ||
			!debug_storage_detail::IsPrivateDirectory(directory)) return result;
	}
	result.valid = true;
	result.enabled = true;
	return result;
#endif
}
#else
namespace debug_storage_detail {
struct Directory {
    int fd = -1;
    ~Directory() { if (fd >= 0) ::close(fd); }
    bool descend(const char *name, bool create) {
        if (create && ::mkdirat(fd, name, 0700) != 0 && errno != EEXIST) return false;
        const int next = ::openat(fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (next < 0) return false;
        ::close(fd);
        fd = next;
        return true;
    }
    bool isPrivate() const {
        struct stat value{};
        return ::fstat(fd, &value) == 0 && value.st_uid == ::geteuid()
            && (value.st_mode & 0077) == 0;
    }
};
}
inline bool EnsurePrivateDebugDirectory(
    bool debugEnabled,
    const QString &root,
    std::filesystem::path *resolvedOut = nullptr) {
#if !COHAVORA_ENABLE_DEBUG_OPTIONS
    (void)resolvedOut;
    return !debugEnabled && root.isEmpty();
#else
    if (!debugEnabled || root.isEmpty()) return true;
    if (!root.startsWith('/') || root.contains(QChar(0))) return false;
    const auto parts = root.mid(1).split('/');
    for (const auto &part : parts) {
        if (part.isEmpty() || part == "." || part == "..") return false;
    }
    debug_storage_detail::Directory directory{::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
    if (directory.fd < 0) return false;
    for (const auto &part : parts) {
        if (!directory.descend(part.toUtf8().constData(), true)) return false;
    }
    if (!directory.isPrivate()) return false;
    if (resolvedOut) {
        *resolvedOut = cohavora::platform::PathFromQString(root);
    }
    return true;
#endif
}
inline DebugStoragePaths ResolveDebugStoragePaths(bool debugEnabled, const QString &root) {
    DebugStoragePaths result;
#if !COHAVORA_ENABLE_DEBUG_OPTIONS
    (void)debugEnabled;
    (void)root;
    return result;
#else
    if (!debugEnabled || root.isEmpty()) return result;
    result.valid = false;
    if (!root.startsWith('/') || root.contains(QChar(0))) return result;
    const auto parts = root.mid(1).split('/');
    for (const auto &part : parts) {
        if (part.isEmpty() || part == "." || part == "..") return result;
    }
    debug_storage_detail::Directory directory{::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
    if (directory.fd < 0) return result;
    for (const auto &part : parts) {
        if (!directory.descend(part.toUtf8().constData(), true)) return result;
    }
    if (!directory.isPrivate()) return result;
    for (const auto *relative : {"crash-evidence", "diagnostics", "telemetry", "telemetry/reports", "cache", "cache/emoji"}) {
        debug_storage_detail::Directory child{::dup(directory.fd)};
        if (child.fd < 0) return result;
        for (const auto &part : QByteArray(relative).split('/')) {
            if (!child.descend(part.constData(), true) || !child.isPrivate()) return result;
        }
    }
    struct stat ledger{};
    if (::fstatat(directory.fd, "telemetry/stability-ledger-v1.json", &ledger, AT_SYMLINK_NOFOLLOW) == 0) {
        if (!S_ISREG(ledger.st_mode) || ledger.st_uid != ::geteuid() || (ledger.st_mode & 0077)) return result;
    } else if (errno != ENOENT) return result;
    result.root = cohavora::platform::PathFromQString(root);
    result.crashEvidence = result.root / "crash-evidence";
    result.diagnostics = result.root / "diagnostics";
    result.stabilityLedger = result.root / "telemetry" / "stability-ledger-v1.json";
    result.telemetryReports = result.root / "telemetry" / "reports";
    result.emojiCache = result.root / "cache" / "emoji";
    result.valid = result.enabled = true;
    return result;
#endif
}
#endif
} // namespace MeetingApp
