// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "audio_filter_plugin_internal.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <system_error>

namespace livekit::detail {

namespace {

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int required = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (required <= 0) return {};
    std::wstring wide(static_cast<size_t>(required), L'\0');
    MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), wide.data(), required);
    return wide;
}

std::wstring ToLowerWide(std::wstring s) {
    for (wchar_t& ch : s) {
        ch = static_cast<wchar_t>(std::towlower(ch));
    }
    return s;
}

bool IsUncOrDevicePath(const std::wstring& path) {
    return (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') ||
           (path.size() >= 2 && path[0] == L'/' && path[1] == L'/');
}

bool HasAlternateDataStream(const std::wstring& path) {
    const size_t start = (path.size() >= 2 && path[1] == L':') ? 2 : 0;
    return path.find(L':', start) != std::wstring::npos;
}

bool HasParentTraversal(const std::filesystem::path& path) {
    for (const auto& part : path) {
        if (part == L"..") {
            return true;
        }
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
        while (pstr.size() > 3 && pstr.back() == L'\\') pstr.pop_back();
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

    return lower.find(L"\\windows\\temp") != std::wstring::npos ||
           lower.find(L"\\appdata\\local\\temp") != std::wstring::npos ||
           lower.find(L"\\users\\public\\") != std::wstring::npos ||
           lower.ends_with(L"\\users\\public");
}

std::string FormatWin32Error(DWORD code) {
    if (code == 0) return "unknown error";
    LPSTR buf = nullptr;
    const DWORD len = FormatMessageA(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        code,
        MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US),
        reinterpret_cast<LPSTR>(&buf),
        0,
        nullptr);
    std::string msg;
    if (len > 0 && buf) {
        msg.assign(buf, len);
        LocalFree(buf);
        while (!msg.empty() && (msg.back() == '\r' || msg.back() == '\n' || msg.back() == ' ')) {
            msg.pop_back();
        }
    }
    if (msg.empty()) {
        msg = "Win32 error " + std::to_string(code);
    }
    return msg;
}

} // namespace

void* OpenSharedLibrary(const std::string& path, std::string& out_error) {
    const std::wstring wpath = Utf8ToWide(path);
    if (wpath.empty()) {
        out_error = "invalid UTF-8 library path";
        return nullptr;
    }
    if (IsUncOrDevicePath(wpath) || HasAlternateDataStream(wpath)) {
        out_error = "unsafe UNC or alternate data stream library path";
        return nullptr;
    }
    const std::filesystem::path raw_fs(wpath);
    if (!raw_fs.is_absolute() || HasParentTraversal(raw_fs)) {
        out_error = "library path must be normalized and absolute";
        return nullptr;
    }
    std::error_code ec;
    if (!std::filesystem::exists(raw_fs, ec) || ec ||
        !std::filesystem::is_regular_file(raw_fs, ec) || ec) {
        out_error = "library file does not exist";
        return nullptr;
    }
    if (HasReparsePointInTree(raw_fs)) {
        out_error = "reparse point or symlink rejected";
        return nullptr;
    }
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(raw_fs, ec);
    if (ec || canonical.empty()) {
        out_error = "failed to canonicalize library path";
        return nullptr;
    }
    const std::filesystem::path parent_dir = canonical.parent_path();
    if (parent_dir.empty() || IsTempOrPublicHijackPath(parent_dir)) {
        out_error = "temporary or public directory rejected";
        return nullptr;
    }
    HMODULE mod = LoadLibraryExW(
        canonical.c_str(),
        nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!mod) {
        out_error = FormatWin32Error(GetLastError());
        return nullptr;
    }
    return static_cast<void*>(mod);
}

void CloseSharedLibrary(void* handle) noexcept {
    if (handle) {
        FreeLibrary(static_cast<HMODULE>(handle));
    }
}

void* LookupSharedSymbol(void* handle, const char* symbol_name) noexcept {
    if (!handle || !symbol_name) return nullptr;
    return reinterpret_cast<void*>(
        GetProcAddress(static_cast<HMODULE>(handle), symbol_name));
}

} // namespace livekit::detail
