// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/plugin_host.h"

#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#include <wintrust.h>
#include <softpub.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <vector>

namespace cohavora::plugin::detail {
namespace {

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int needed = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring wide(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    return wide;
}

std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    const int needed = WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring ToLowerWide(std::wstring s) {
    for (wchar_t& ch : s) {
        ch = static_cast<wchar_t>(::towlower(ch));
    }
    return s;
}

std::string SanitizeModuleLabel(const std::filesystem::path& path) {
    const std::string raw = WideToUtf8(path.filename().wstring());
    std::string out;
    out.reserve((std::min)(raw.size(), std::size_t{63}));
    for (char ch : raw) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (std::isalnum(u) || ch == '.' || ch == '_' || ch == '-') {
            out.push_back(ch);
            if (out.size() >= 63) break;
        }
    }
    return out.empty() ? std::string("external-plugin.dll") : out;
}

bool HasParentTraversal(const std::filesystem::path& path) {
    for (const auto& part : path) {
        if (part == L"..") {
            return true;
        }
    }
    return false;
}

bool HasAlternateDataStream(const std::wstring& path) {
    // Allow drive letter colon at index 1 only (e.g. "C:\...").
    const std::size_t start = (path.size() >= 2 && path[1] == L':') ? 2 : 0;
    return path.find(L':', start) != std::wstring::npos;
}

bool IsUncOrDevicePath(const std::wstring& path) {
    if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') {
        return true;
    }
    if (path.size() >= 2 && path[0] == L'/' && path[1] == L'/') {
        return true;
    }
    return false;
}

bool HasReparsePointInTree(const std::filesystem::path& target) {
    std::filesystem::path cur = target;
    while (!cur.empty()) {
        const DWORD attrs = GetFileAttributesW(cur.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES &&
            (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            return true;
        }
        const auto parent = cur.parent_path();
        if (parent.empty() || parent == cur) {
            break;
        }
        cur = parent;
    }
    return false;
}

bool StartsWithPathPrefix(const std::wstring& lower_path, const std::wstring& lower_prefix) {
    if (lower_prefix.empty() || lower_path.size() < lower_prefix.size()) {
        return false;
    }
    if (lower_path.compare(0, lower_prefix.size(), lower_prefix) != 0) {
        return false;
    }
    if (lower_path.size() == lower_prefix.size()) {
        return true;
    }
    return lower_prefix.back() == L'\\' || lower_path[lower_prefix.size()] == L'\\';
}

bool IsTempOrPublicHijackPath(const std::filesystem::path& canonical_dir) {
    std::wstring norm = canonical_dir.wstring();
    std::replace(norm.begin(), norm.end(), L'/', L'\\');
    if (norm.rfind(L"\\\\?\\", 0) == 0) {
        norm.erase(0, 4);
    }
    const std::wstring lower = ToLowerWide(norm);

    auto check_dir_var = [&](const wchar_t* env_name) -> bool {
        wchar_t buf[MAX_PATH + 1]{};
        const DWORD len = GetEnvironmentVariableW(env_name, buf, MAX_PATH);
        if (len == 0 || len > MAX_PATH) return false;
        std::error_code ec;
        auto p = std::filesystem::weakly_canonical(std::filesystem::path(buf), ec);
        std::wstring pstr = ec ? std::wstring(buf) : p.wstring();
        std::replace(pstr.begin(), pstr.end(), L'/', L'\\');
        if (pstr.rfind(L"\\\\?\\", 0) == 0) pstr.erase(0, 4);
        return StartsWithPathPrefix(lower, ToLowerWide(pstr));
    };

    wchar_t temp_buf[MAX_PATH + 1]{};
    const DWORD temp_len = GetTempPathW(MAX_PATH, temp_buf);
    if (temp_len > 0 && temp_len <= MAX_PATH) {
        std::error_code ec;
        auto p = std::filesystem::weakly_canonical(std::filesystem::path(temp_buf), ec);
        std::wstring pstr = ec ? std::wstring(temp_buf) : p.wstring();
        std::replace(pstr.begin(), pstr.end(), L'/', L'\\');
        while (pstr.size() > 3 && pstr.back() == L'\\') pstr.pop_back();
        if (pstr.rfind(L"\\\\?\\", 0) == 0) pstr.erase(0, 4);
        if (StartsWithPathPrefix(lower, ToLowerWide(pstr))) {
            return true;
        }
    }

    if (check_dir_var(L"TEMP") || check_dir_var(L"TMP")) {
        return true;
    }

    if (lower.find(L"\\windows\\temp") != std::wstring::npos ||
        lower.find(L"\\appdata\\local\\temp") != std::wstring::npos ||
        lower.find(L"\\users\\public\\") != std::wstring::npos ||
        lower.ends_with(L"\\users\\public")) {
        return true;
    }
    return false;
}

bool IsDirectoryWorldWritable(const std::filesystem::path& dir) {
    HANDLE dir_handle = CreateFileW(
        dir.c_str(),
        READ_CONTROL,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS,
        nullptr);
    if (dir_handle == INVALID_HANDLE_VALUE) {
        return true; // Fail-closed if directory DACL cannot be inspected.
    }

    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR sd = nullptr;
    const DWORD sec_rc = GetSecurityInfo(
        dir_handle,
        SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION,
        nullptr,
        nullptr,
        &dacl,
        nullptr,
        &sd);
    CloseHandle(dir_handle);
    if (sec_rc != ERROR_SUCCESS) {
        if (sd) LocalFree(sd);
        return true;
    }

    // Null DACL grants Everyone full access.
    if (!dacl) {
        if (sd) LocalFree(sd);
        return true;
    }

    BYTE world_sid_buf[SECURITY_MAX_SID_SIZE]{};
    DWORD world_sid_size = sizeof(world_sid_buf);
    BYTE anon_sid_buf[SECURITY_MAX_SID_SIZE]{};
    DWORD anon_sid_size = sizeof(anon_sid_buf);
    const bool has_world = CreateWellKnownSid(WinWorldSid, nullptr, world_sid_buf, &world_sid_size) != FALSE;
    const bool has_anon = CreateWellKnownSid(WinAnonymousSid, nullptr, anon_sid_buf, &anon_sid_size) != FALSE;

    constexpr DWORD kWriteMask =
        FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY |
        GENERIC_WRITE | GENERIC_ALL | WRITE_DAC | WRITE_OWNER;

    bool world_writable = false;
    ACL_SIZE_INFORMATION acl_info{};
    if (GetAclInformation(dacl, &acl_info, sizeof(acl_info), AclSizeInformation)) {
        for (DWORD i = 0; i < acl_info.AceCount; ++i) {
            LPVOID ace_ptr = nullptr;
            if (!GetAce(dacl, i, &ace_ptr) || !ace_ptr) continue;
            const auto* header = static_cast<const ACE_HEADER*>(ace_ptr);
            if (header->AceType == ACCESS_ALLOWED_ACE_TYPE) {
                const auto* allowed = static_cast<const ACCESS_ALLOWED_ACE*>(ace_ptr);
                if ((allowed->Mask & kWriteMask) != 0) {
                    PSID sid = const_cast<PSID>(reinterpret_cast<const void*>(&allowed->SidStart));
                    if ((has_world && EqualSid(sid, world_sid_buf)) ||
                        (has_anon && EqualSid(sid, anon_sid_buf))) {
                        world_writable = true;
                        break;
                    }
                }
            }
        }
    }
    if (sd) LocalFree(sd);
    return world_writable;
}

bool QueryFileIdentityWin(
    const std::filesystem::path& path,
    std::uint64_t& out_volume,
    std::uint64_t& out_file_index) {
    const HANDLE handle = CreateFileW(
        path.c_str(),
        FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    BY_HANDLE_FILE_INFORMATION info{};
    const BOOL ok = GetFileInformationByHandle(handle, &info);
    CloseHandle(handle);
    if (!ok) {
        return false;
    }
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        return false;
    }
    out_volume = static_cast<std::uint64_t>(info.dwVolumeSerialNumber);
    out_file_index = (static_cast<std::uint64_t>(info.nFileIndexHigh) << 32) |
                     static_cast<std::uint64_t>(info.nFileIndexLow);
    return true;
}

struct ScopedWinFileHandle final {
    HANDLE handle = INVALID_HANDLE_VALUE;
    ~ScopedWinFileHandle() {
        if (handle != INVALID_HANDLE_VALUE) {
            CloseHandle(handle);
        }
    }
    ScopedWinFileHandle() = default;
    ScopedWinFileHandle(const ScopedWinFileHandle&) = delete;
    ScopedWinFileHandle& operator=(const ScopedWinFileHandle&) = delete;
};

bool QueryFileIdentityFromHandle(
    HANDLE handle,
    std::uint64_t& out_volume,
    std::uint64_t& out_file_index) {
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle, &info)) {
        return false;
    }
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        return false;
    }
    out_volume = static_cast<std::uint64_t>(info.dwVolumeSerialNumber);
    out_file_index = (static_cast<std::uint64_t>(info.nFileIndexHigh) << 32) |
                     static_cast<std::uint64_t>(info.nFileIndexLow);
    return true;
}

bool VerifyAuthenticodeOnLockedHandle(
    const std::filesystem::path& canonical_path,
    HANDLE locked_handle) noexcept {
    if (locked_handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    using WinVerifyTrustFn = LONG(WINAPI*)(HWND, GUID*, LPVOID);
    static const WinVerifyTrustFn verify_fn = []() noexcept -> WinVerifyTrustFn {
        HMODULE mod = LoadLibraryExW(L"wintrust.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return mod ? reinterpret_cast<WinVerifyTrustFn>(GetProcAddress(mod, "WinVerifyTrust"))
                   : nullptr;
    }();
    if (!verify_fn) {
        return false;
    }

    WINTRUST_FILE_INFO file_info{};
    file_info.cbStruct = sizeof(file_info);
    file_info.pcwszFilePath = canonical_path.c_str();
    file_info.hFile = locked_handle;
    file_info.pgKnownSubject = nullptr;

    WINTRUST_DATA trust_data{};
    trust_data.cbStruct = sizeof(trust_data);
    trust_data.dwUIChoice = WTD_UI_NONE;
    trust_data.fdwRevocationChecks = WTD_REVOKE_WHOLECHAIN;
    trust_data.dwUnionChoice = WTD_CHOICE_FILE;
    trust_data.pFile = &file_info;
    trust_data.dwStateAction = WTD_STATEACTION_VERIFY;
    trust_data.dwProvFlags = WTD_SAFER_FLAG |
                             WTD_REVOCATION_CHECK_CHAIN_EXCLUDE_ROOT |
                             WTD_CACHE_ONLY_URL_RETRIEVAL;

    GUID action_id = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    struct TrustStateCloser final {
        WinVerifyTrustFn fn;
        WINTRUST_DATA* data;
        GUID* action;
        ~TrustStateCloser() {
            if (fn && data && data->hWVTStateData) {
                data->dwStateAction = WTD_STATEACTION_CLOSE;
                (void)fn(static_cast<HWND>(INVALID_HANDLE_VALUE), action, data);
            }
        }
    } closer{verify_fn, &trust_data, &action_id};

    const LONG status = verify_fn(static_cast<HWND>(INVALID_HANDLE_VALUE), &action_id, &trust_data);
    return status == ERROR_SUCCESS;
}

std::size_t QueryPeImageSize(HMODULE mod) noexcept {
    if (!mod) return 0;
    const auto base = reinterpret_cast<std::uintptr_t>(mod);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0) {
        return 0;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return 0;
    }
    return static_cast<std::size_t>(nt->OptionalHeader.SizeOfImage);
}

} // namespace

cohavora_plugin_result LoadPluginSharedLibrary(
    const std::string& raw_path,
    bool require_signed,
    LoadedNativeLibrary& out_lib,
    std::string& out_error_code) {
    out_lib = {};
    out_error_code.clear();

    const std::wstring wide_raw = Utf8ToWide(raw_path);
    if (wide_raw.empty()) {
        out_error_code = "plugin_path_invalid";
        return COHAVORA_PLUGIN_INVALID_ARG;
    }
    if (IsUncOrDevicePath(wide_raw) || HasAlternateDataStream(wide_raw)) {
        out_error_code = "plugin_path_unsafe";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    const std::filesystem::path raw_fs(wide_raw);
    if (!raw_fs.is_absolute() || HasParentTraversal(raw_fs)) {
        out_error_code = "plugin_path_not_absolute";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    std::error_code ec;
    if (!std::filesystem::exists(raw_fs, ec) || ec ||
        !std::filesystem::is_regular_file(raw_fs, ec) || ec) {
        out_error_code = "plugin_not_found";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    if (HasReparsePointInTree(raw_fs)) {
        out_error_code = "plugin_symlink_rejected";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    const std::filesystem::path canonical = std::filesystem::weakly_canonical(raw_fs, ec);
    if (ec || canonical.empty()) {
        out_error_code = "plugin_canonical_failed";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    const std::filesystem::path parent_dir = canonical.parent_path();
    if (parent_dir.empty() || IsTempOrPublicHijackPath(parent_dir)) {
        out_error_code = "plugin_temp_hijack_rejected";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }
    if (IsDirectoryWorldWritable(parent_dir)) {
        out_error_code = "plugin_dir_writable_hijack";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    // Hold a read-locked handle (no FILE_SHARE_WRITE / FILE_SHARE_DELETE) across
    // identity inspection, Authenticode WinVerifyTrust, and LoadLibraryExW so
    // the file cannot be swapped or modified between verification and mapping.
    ScopedWinFileHandle locked_file;
    locked_file.handle = CreateFileW(
        canonical.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    std::uint64_t expected_vol = 0;
    std::uint64_t expected_file = 0;
    if (locked_file.handle == INVALID_HANDLE_VALUE ||
        !QueryFileIdentityFromHandle(locked_file.handle, expected_vol, expected_file)) {
        out_error_code = "plugin_identity_failed";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    if (require_signed && !VerifyAuthenticodeOnLockedHandle(canonical, locked_file.handle)) {
        out_error_code = "plugin_signature_verify_failed";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    HMODULE mod = LoadLibraryExW(
        canonical.c_str(),
        nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
        LOAD_LIBRARY_SEARCH_APPLICATION_DIR |
        LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!mod) {
        out_error_code = "plugin_dlopen_failed";
        return COHAVORA_PLUGIN_INIT_FAILED;
    }

    std::vector<wchar_t> loaded_buf(512, L'\0');
    std::wstring loaded_wpath;
    for (;;) {
        const DWORD len = GetModuleFileNameW(
            mod, loaded_buf.data(), static_cast<DWORD>(loaded_buf.size()));
        if (len == 0) {
            break;
        }
        if (len < loaded_buf.size()) {
            loaded_wpath.assign(loaded_buf.data(), len);
            break;
        }
        if (loaded_buf.size() >= 32768) {
            break;
        }
        loaded_buf.resize(loaded_buf.size() * 2, L'\0');
    }

    std::uint64_t actual_vol = 0;
    std::uint64_t actual_file = 0;
    if (loaded_wpath.empty() ||
        !QueryFileIdentityWin(std::filesystem::path(loaded_wpath), actual_vol, actual_file) ||
        actual_vol != expected_vol || actual_file != expected_file) {
        FreeLibrary(mod);
        out_error_code = "plugin_identity_mismatch";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    out_lib.handle = static_cast<void*>(mod);
    out_lib.module_base = reinterpret_cast<std::uintptr_t>(mod);
    out_lib.image_size = QueryPeImageSize(mod);
    out_lib.volume_or_dev = expected_vol;
    out_lib.file_or_ino = expected_file;
    out_lib.canonical_path = WideToUtf8(canonical.wstring());
    out_lib.safe_label = SanitizeModuleLabel(canonical);
    return COHAVORA_PLUGIN_OK;
}

void* LookupPluginSymbol(void* handle, const char* symbol_name) noexcept {
    if (!handle || !symbol_name) {
        return nullptr;
    }
    return reinterpret_cast<void*>(
        GetProcAddress(static_cast<HMODULE>(handle), symbol_name));
}

void UnloadPluginSharedLibrary(void* handle) noexcept {
    if (handle) {
        FreeLibrary(static_cast<HMODULE>(handle));
    }
}

} // namespace cohavora::plugin::detail

#endif // defined(_WIN32)
