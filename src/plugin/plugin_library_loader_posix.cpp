// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/plugin_host.h"

#if !defined(_WIN32)

#include <dlfcn.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#include <CoreFoundation/CoreFoundation.h>
#include <mach-o/loader.h>
#endif

#if defined(__linux__) || defined(__ANDROID__) || defined(__OHOS__)
#include <link.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace cohavora::plugin {
namespace {
std::atomic<MacOsTeamIdVerifierFn> g_macos_team_id_hook{nullptr};
} // namespace

void SetMacOsTeamIdVerifierHook(MacOsTeamIdVerifierFn fn) noexcept {
    g_macos_team_id_hook.store(fn, std::memory_order_release);
}
} // namespace cohavora::plugin

namespace cohavora::plugin::detail {
namespace {

std::string SanitizeModuleLabel(const std::filesystem::path& path) {
    const std::string raw = path.filename().string();
    std::string out;
    out.reserve((std::min)(raw.size(), std::size_t{63}));
    for (char ch : raw) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (std::isalnum(u) || ch == '.' || ch == '_' || ch == '-') {
            out.push_back(ch);
            if (out.size() >= 63) break;
        }
    }
    return out.empty() ? std::string("external-plugin.so") : out;
}

bool HasParentTraversal(const std::filesystem::path& path) {
    for (const auto& part : path) {
        if (part == "..") {
            return true;
        }
    }
    return false;
}

bool HasSymlinkInTree(const std::filesystem::path& target) {
    std::filesystem::path cur = target;
    while (!cur.empty()) {
        struct stat st{};
        if (lstat(cur.c_str(), &st) != 0) {
            return true;
        }
        if (S_ISLNK(st.st_mode)) {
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

bool IsTempOrWritableHijackDir(const std::filesystem::path& dir) {
    const std::string dir_str = dir.string();
    auto starts_with_dir = [&](const std::string& prefix) -> bool {
        if (prefix.empty() || dir_str.size() < prefix.size()) return false;
        if (dir_str.compare(0, prefix.size(), prefix) != 0) return false;
        return dir_str.size() == prefix.size() || dir_str[prefix.size()] == '/';
    };

    if (starts_with_dir("/tmp") || starts_with_dir("/var/tmp") ||
        starts_with_dir("/dev/shm") || starts_with_dir("/private/tmp") ||
        starts_with_dir("/private/var/tmp")) {
        return true;
    }
    if (const char* tmpdir = std::getenv("TMPDIR"); tmpdir && tmpdir[0] == '/') {
        std::string clean(tmpdir);
        while (clean.size() > 1 && clean.back() == '/') clean.pop_back();
        if (starts_with_dir(clean)) {
            return true;
        }
    }

    struct stat dir_st{};
    if (stat(dir_str.c_str(), &dir_st) != 0 || !S_ISDIR(dir_st.st_mode)) {
        return true;
    }
    if ((dir_st.st_mode & S_IWOTH) != 0) {
        return true;
    }
    return false;
}

bool QueryFileIdentityPosix(
    const std::filesystem::path& path,
    std::uint64_t& out_dev,
    std::uint64_t& out_ino) {
    struct stat st{};
    if (lstat(path.c_str(), &st) != 0 || S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
        return false;
    }
    out_dev = static_cast<std::uint64_t>(st.st_dev);
    out_ino = static_cast<std::uint64_t>(st.st_ino);
    return true;
}

#if defined(__APPLE__) && (!defined(TARGET_OS_IPHONE) || !TARGET_OS_IPHONE)
bool VerifyMacOsTeamId(
    const std::string& canonical_path,
    bool require_signed,
    std::string& out_team_id) {
    out_team_id.clear();
    if (auto hook = g_macos_team_id_hook.load(std::memory_order_acquire)) {
        char buf[128]{};
        const bool ok = hook(canonical_path.c_str(), buf, sizeof(buf));
        out_team_id.assign(buf);
        if (require_signed && out_team_id.empty()) {
            return false;
        }
        return ok;
    }

    // Dynamic lookup against Security.framework so CohavoraPlugins.cmake needs no extra link flags.
    void* sec_fw = dlopen("/System/Library/Frameworks/Security.framework/Security", RTLD_LAZY | RTLD_LOCAL);
    if (!sec_fw) {
        return !require_signed;
    }

    using SecCodeRef = const void*;
    using SecStaticCodeRef = const void*;
    using SecRequirementRef = const void*;
    using SecCSFlags = uint32_t;
    using SecStaticCodeCreateWithPathFn = OSStatus (*)(CFURLRef, SecCSFlags, SecStaticCodeRef*);
    using SecStaticCodeCheckValidityWithErrorsFn =
        OSStatus (*)(SecStaticCodeRef, SecCSFlags, SecRequirementRef, CFErrorRef*);
    using SecCodeCopySelfFn = OSStatus (*)(SecCSFlags, SecCodeRef*);
    using SecCodeCopyStaticCodeFn = OSStatus (*)(SecCodeRef, SecCSFlags, SecStaticCodeRef*);
    using SecCodeCopySigningInformationFn = OSStatus (*)(SecStaticCodeRef, SecCSFlags, CFDictionaryRef*);

    auto create_fn = reinterpret_cast<SecStaticCodeCreateWithPathFn>(
        dlsym(sec_fw, "SecStaticCodeCreateWithPath"));
    auto check_fn = reinterpret_cast<SecStaticCodeCheckValidityWithErrorsFn>(
        dlsym(sec_fw, "SecStaticCodeCheckValidityWithErrors"));
    auto copy_self_fn = reinterpret_cast<SecCodeCopySelfFn>(
        dlsym(sec_fw, "SecCodeCopySelf"));
    auto copy_static_fn = reinterpret_cast<SecCodeCopyStaticCodeFn>(
        dlsym(sec_fw, "SecCodeCopyStaticCode"));
    auto info_fn = reinterpret_cast<SecCodeCopySigningInformationFn>(
        dlsym(sec_fw, "SecCodeCopySigningInformation"));
    auto* team_key_ptr = reinterpret_cast<CFStringRef*>(
        dlsym(sec_fw, "kSecCodeInfoTeamIdentifier"));
    if (!create_fn || !check_fn || !info_fn || !team_key_ptr) {
        dlclose(sec_fw);
        return !require_signed;
    }

    auto extract_team_id = [&](SecStaticCodeRef target_code) -> std::string {
        std::string result;
        CFDictionaryRef info = nullptr;
        // kSecCSSigningInformation == 2
        if (info_fn(target_code, 2, &info) == noErr && info) {
            auto team_val = CFDictionaryGetValue(info, *team_key_ptr);
            if (team_val && CFGetTypeID(team_val) == CFStringGetTypeID()) {
                char buf[128]{};
                if (CFStringGetCString(
                        static_cast<CFStringRef>(team_val), buf, sizeof(buf), kCFStringEncodingUTF8)) {
                    result.assign(buf);
                }
            }
            CFRelease(info);
        }
        return result;
    };

    CFURLRef url = CFURLCreateFromFileSystemRepresentation(
        kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(canonical_path.data()),
        static_cast<CFIndex>(canonical_path.size()),
        false);
    if (!url) {
        dlclose(sec_fw);
        return false;
    }

    SecStaticCodeRef code = nullptr;
    OSStatus status = create_fn(url, 0, &code);
    CFRelease(url);
    if (status != noErr || !code) {
        dlclose(sec_fw);
        return !require_signed;
    }

    const OSStatus validity_status = check_fn(code, 0, nullptr, nullptr);
    if (validity_status != noErr) {
        CFRelease(code);
        dlclose(sec_fw);
        return !require_signed;
    }

    out_team_id = extract_team_id(code);
    CFRelease(code);

    bool verified = !require_signed;
    if (!out_team_id.empty()) {
        std::string host_team_id;
        if (copy_self_fn && copy_static_fn) {
            SecCodeRef self_code = nullptr;
            if (copy_self_fn(0, &self_code) == noErr && self_code) {
                SecStaticCodeRef self_static = nullptr;
                if (copy_static_fn(self_code, 0, &self_static) == noErr && self_static) {
                    if (check_fn(self_static, 0, nullptr, nullptr) == noErr) {
                        host_team_id = extract_team_id(self_static);
                    }
                    CFRelease(self_static);
                }
                CFRelease(self_code);
            }
        }
        if (host_team_id.empty() || out_team_id == host_team_id) {
            verified = true;
        } else {
            out_team_id.clear();
            verified = false;
        }
    }
    dlclose(sec_fw);
    return verified;
}
#endif

std::size_t EstimateLoadedModuleImageSize(void* base_addr) noexcept {
    if (!base_addr) return 0;
#if defined(__linux__) || defined(__ANDROID__) || defined(__OHOS__)
    struct QueryCtx {
        std::uintptr_t target_base = 0;
        std::size_t size = 0;
    } ctx{reinterpret_cast<std::uintptr_t>(base_addr), 0};
    dl_iterate_phdr(
        [](struct dl_phdr_info* info, size_t, void* data) -> int {
            auto* q = static_cast<QueryCtx*>(data);
            if (static_cast<std::uintptr_t>(info->dlpi_addr) == q->target_base) {
                std::uintptr_t max_end = 0;
                for (ElfW(Half) i = 0; i < info->dlpi_phnum; ++i) {
                    if (info->dlpi_phdr[i].p_type == PT_LOAD) {
                        const std::uintptr_t end =
                            info->dlpi_phdr[i].p_vaddr + info->dlpi_phdr[i].p_memsz;
                        if (end > max_end) max_end = end;
                    }
                }
                q->size = static_cast<std::size_t>(max_end);
                return 1;
            }
            return 0;
        },
        &ctx);
    return ctx.size;
#elif defined(__APPLE__)
    const auto* hdr = static_cast<const struct mach_header_64*>(base_addr);
    if (hdr->magic == MH_MAGIC_64) {
        const auto* cmd = reinterpret_cast<const struct load_command*>(hdr + 1);
        std::uintptr_t max_end = 0;
        for (uint32_t i = 0; i < hdr->ncmds; ++i) {
            if (cmd->cmd == LC_SEGMENT_64) {
                const auto* seg = reinterpret_cast<const struct segment_command_64*>(cmd);
                if (std::strcmp(seg->segname, "__PAGEZERO") != 0) {
                    const std::uintptr_t end = seg->vmaddr + seg->vmsize;
                    if (end > max_end) max_end = end;
                }
            }
            cmd = reinterpret_cast<const struct load_command*>(
                reinterpret_cast<const uint8_t*>(cmd) + cmd->cmdsize);
        }
        return static_cast<std::size_t>(max_end);
    }
    return 0;
#else
    (void)base_addr;
    return 0;
#endif
}

} // namespace

cohavora_plugin_result LoadPluginSharedLibrary(
    const std::string& raw_path,
    bool require_signed,
    LoadedNativeLibrary& out_lib,
    std::string& out_error_code) {
    out_lib = {};
    out_error_code.clear();

#if defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    (void)raw_path;
    out_error_code = "ios_external_dlopen_disabled";
    return require_signed ? COHAVORA_PLUGIN_E2EE_BLOCKED : COHAVORA_PLUGIN_UNSUPPORTED;
#else
    if (raw_path.empty()) {
        out_error_code = "plugin_path_invalid";
        return COHAVORA_PLUGIN_INVALID_ARG;
    }

    const std::filesystem::path raw_fs(raw_path);
    if (!raw_fs.is_absolute() || HasParentTraversal(raw_fs)) {
        out_error_code = "plugin_path_not_absolute";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }
    if (HasSymlinkInTree(raw_fs)) {
        out_error_code = "plugin_symlink_rejected";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    std::error_code ec;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(raw_fs, ec);
    if (ec || canonical.empty()) {
        out_error_code = "plugin_canonical_failed";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    const std::filesystem::path parent_dir = canonical.parent_path();
    if (parent_dir.empty() || IsTempOrWritableHijackDir(parent_dir)) {
        out_error_code = "plugin_dir_hijack_rejected";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    std::uint64_t expected_dev = 0;
    std::uint64_t expected_ino = 0;
    if (!QueryFileIdentityPosix(canonical, expected_dev, expected_ino)) {
        out_error_code = "plugin_identity_failed";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

#if defined(__APPLE__) && (!defined(TARGET_OS_IPHONE) || !TARGET_OS_IPHONE)
    std::string team_id;
    if (!VerifyMacOsTeamId(canonical.string(), require_signed, team_id)) {
        out_error_code = "macos_team_id_verify_failed";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }
#else
    if (require_signed) {
        out_error_code = "posix_signature_verification_unsupported";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }
#endif

    dlerror();
    void* handle = dlopen(canonical.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
        out_error_code = "plugin_dlopen_failed";
        return COHAVORA_PLUGIN_INIT_FAILED;
    }

    void* entry = dlsym(handle, COHAVORA_PLUGIN_ENTRY_SYMBOL);
    Dl_info dl_info{};
    std::uint64_t actual_dev = 0;
    std::uint64_t actual_ino = 0;
    if (!entry || dladdr(entry, &dl_info) == 0 || !dl_info.dli_fname ||
        !QueryFileIdentityPosix(std::filesystem::path(dl_info.dli_fname), actual_dev, actual_ino) ||
        actual_dev != expected_dev || actual_ino != expected_ino) {
        dlclose(handle);
        out_error_code = "plugin_identity_mismatch";
        return COHAVORA_PLUGIN_VERIFY_FAILED;
    }

    out_lib.handle = handle;
    out_lib.module_base = reinterpret_cast<std::uintptr_t>(dl_info.dli_fbase);
    out_lib.image_size = EstimateLoadedModuleImageSize(dl_info.dli_fbase);
    out_lib.volume_or_dev = expected_dev;
    out_lib.file_or_ino = expected_ino;
    out_lib.canonical_path = canonical.string();
    out_lib.safe_label = SanitizeModuleLabel(canonical);
#if defined(__APPLE__) && (!defined(TARGET_OS_IPHONE) || !TARGET_OS_IPHONE)
    out_lib.team_id = std::move(team_id);
#endif
    return COHAVORA_PLUGIN_OK;
#endif
}

void* LookupPluginSymbol(void* handle, const char* symbol_name) noexcept {
    if (!handle || !symbol_name) {
        return nullptr;
    }
#if defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    (void)handle;
    (void)symbol_name;
    return nullptr;
#else
    return dlsym(handle, symbol_name);
#endif
}

void UnloadPluginSharedLibrary(void* handle) noexcept {
#if defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    (void)handle;
#else
    if (handle) {
        dlclose(handle);
    }
#endif
}

} // namespace cohavora::plugin::detail

#endif // !defined(_WIN32)
