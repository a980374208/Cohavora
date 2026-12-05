// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "audio_filter_plugin_internal.h"

#include <windows.h>

namespace livekit::detail {

namespace {

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int required = MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (required <= 0) return {};
    std::wstring wide(static_cast<size_t>(required), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), required);
    return wide;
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
    const bool has_dir = wpath.find(L'\\') != std::wstring::npos ||
                         wpath.find(L'/') != std::wstring::npos;
    HMODULE mod = has_dir
        ? LoadLibraryExW(wpath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)
        : LoadLibraryW(wpath.c_str());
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
