// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/plugin_safe_mode.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <system_error>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace cohavora::plugin {
namespace {

constexpr const char* kSentinelFileName = "plugin-safe-mode-v1.json";
constexpr const char* kSentinelTempName = "plugin-safe-mode-v1.json.tmp";

std::string SanitizePluginId(const std::string& raw) {
    std::string out;
    out.reserve((std::min)(raw.size(), std::size_t{96}));
    for (char ch : raw) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (std::isalnum(u) || ch == '.' || ch == '_' || ch == '-') {
            out.push_back(ch);
            if (out.size() >= 96) {
                break;
            }
        }
    }
    return out.empty() ? std::string("unknown-plugin") : out;
}

bool IsSafeDirNoSymlinks(const std::filesystem::path& root) {
    std::error_code ec;
    if (root.empty() || !std::filesystem::is_directory(root, ec) || ec) {
        return false;
    }
    for (auto cur = root; !cur.empty(); cur = cur.parent_path()) {
        if (std::filesystem::is_symlink(cur, ec) || ec) {
            return false;
        }
        if (cur == cur.parent_path()) {
            break;
        }
    }
    return true;
}

} // namespace

PluginSafeMode& PluginSafeMode::Instance() {
    static auto* const inst = new PluginSafeMode();
    return *inst;
}

bool PluginSafeMode::ConfigureStorageDir(const std::filesystem::path& dir_path) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (dir_path.empty()) {
        storage_dir_.clear();
        return true;
    }
    std::error_code ec;
    std::filesystem::create_directories(dir_path, ec);
    if (ec || !IsSafeDirNoSymlinks(dir_path)) {
        return false;
    }
    storage_dir_ = dir_path;
    LoadFromDiskLocked();
    return true;
}

cohavora_plugin_result PluginSafeMode::CheckAdmission(
    const std::string& plugin_id,
    bool is_builtin,
    bool is_signed_verified,
    bool e2ee_required) const {
    if (is_builtin) {
        return COHAVORA_PLUGIN_OK;
    }
    if (e2ee_required && !is_signed_verified) {
        return COHAVORA_PLUGIN_E2EE_BLOCKED;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (safe_mode_active_) {
        return COHAVORA_PLUGIN_INIT_FAILED;
    }
    const std::string safe_id = SanitizePluginId(plugin_id);
    if (const auto* entry = FindEntryLocked(safe_id); entry && entry->quarantined) {
        return COHAVORA_PLUGIN_INIT_FAILED;
    }
    return COHAVORA_PLUGIN_OK;
}

void PluginSafeMode::BeginPluginOperation(const std::string& plugin_id) {
    const std::string safe_id = SanitizePluginId(plugin_id);
    std::lock_guard<std::mutex> lock(mutex_);
    if (inflight_plugins_.size() < kMaxTrackedPlugins) {
        inflight_plugins_.push_back(safe_id);
    }
    PersistToDiskLocked();
}

void PluginSafeMode::EndPluginOperation(const std::string& plugin_id) {
    const std::string safe_id = SanitizePluginId(plugin_id);
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find(inflight_plugins_.begin(), inflight_plugins_.end(), safe_id);
    if (it != inflight_plugins_.end()) {
        inflight_plugins_.erase(it);
    }
    if (auto* entry = FindEntryLocked(safe_id)) {
        entry->consecutive_crashes = 0;
    }
    PersistToDiskLocked();
}

void PluginSafeMode::RecordPluginCrash(const std::string& plugin_id) {
    const std::string safe_id = SanitizePluginId(plugin_id);
    std::lock_guard<std::mutex> lock(mutex_);
    ++total_crashes_;
    if (auto* entry = FindOrCreateEntryLocked(safe_id)) {
        ++entry->consecutive_crashes;
        if (entry->consecutive_crashes >= kDefaultCrashThreshold) {
            entry->quarantined = true;
            safe_mode_active_ = true;
        }
    }
    auto it = std::find(inflight_plugins_.begin(), inflight_plugins_.end(), safe_id);
    if (it != inflight_plugins_.end()) {
        inflight_plugins_.erase(it);
    }
    PersistToDiskLocked();
}

void PluginSafeMode::SetSafeModeActive(bool active) {
    std::lock_guard<std::mutex> lock(mutex_);
    safe_mode_active_ = active;
    PersistToDiskLocked();
}

bool PluginSafeMode::IsSafeModeActive() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return safe_mode_active_;
}

bool PluginSafeMode::IsPluginQuarantined(const std::string& plugin_id) const {
    const std::string safe_id = SanitizePluginId(plugin_id);
    std::lock_guard<std::mutex> lock(mutex_);
    const auto* entry = FindEntryLocked(safe_id);
    return entry != nullptr && entry->quarantined;
}

PluginSafeModeStatus PluginSafeMode::GetStatus() const {
    std::lock_guard<std::mutex> lock(mutex_);
    PluginSafeModeStatus st;
    st.safe_mode_active = safe_mode_active_;
    st.total_crashes = total_crashes_;
    st.entries = entries_;
    return st;
}

void PluginSafeMode::Reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    safe_mode_active_ = false;
    total_crashes_ = 0;
    entries_.clear();
    inflight_plugins_.clear();
    if (!storage_dir_.empty()) {
        std::error_code ec;
        std::filesystem::remove(storage_dir_ / kSentinelFileName, ec);
    }
}

PluginSafeModeEntry* PluginSafeMode::FindOrCreateEntryLocked(const std::string& plugin_id) {
    for (auto& entry : entries_) {
        if (entry.plugin_id == plugin_id) {
            return &entry;
        }
    }
    if (entries_.size() >= kMaxTrackedPlugins) {
        return nullptr;
    }
    entries_.push_back(PluginSafeModeEntry{plugin_id, 0, false});
    return &entries_.back();
}

PluginSafeModeEntry* PluginSafeMode::FindEntryLocked(const std::string& plugin_id) {
    for (auto& entry : entries_) {
        if (entry.plugin_id == plugin_id) {
            return &entry;
        }
    }
    return nullptr;
}

const PluginSafeModeEntry* PluginSafeMode::FindEntryLocked(const std::string& plugin_id) const {
    for (const auto& entry : entries_) {
        if (entry.plugin_id == plugin_id) {
            return &entry;
        }
    }
    return nullptr;
}

bool PluginSafeMode::LoadFromDiskLocked() {
    if (storage_dir_.empty() || !IsSafeDirNoSymlinks(storage_dir_)) {
        return false;
    }
    const auto path = storage_dir_ / kSentinelFileName;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || ec) {
        return true;
    }
    if (std::filesystem::is_symlink(path, ec) || ec ||
        !std::filesystem::is_regular_file(path, ec) || ec ||
        std::filesystem::file_size(path, ec) > 65536 || ec) {
        return false;
    }
    try {
        std::ifstream in(path, std::ios::binary);
        const auto doc = nlohmann::json::parse(in);
        if (!doc.is_object() || doc.value("version", 0u) != 1u) {
            return false;
        }
        safe_mode_active_ = doc.value("safe_mode_active", false);
        total_crashes_ = doc.value("total_crashes", 0u);
        entries_.clear();
        if (doc.contains("entries") && doc["entries"].is_array()) {
            for (const auto& item : doc["entries"]) {
                if (!item.is_object() || entries_.size() >= kMaxTrackedPlugins) {
                    continue;
                }
                PluginSafeModeEntry e;
                e.plugin_id = SanitizePluginId(item.value("plugin_id", std::string{}));
                e.consecutive_crashes = item.value("consecutive_crashes", 0u);
                e.quarantined = item.value("quarantined", false);
                entries_.push_back(std::move(e));
            }
        }
        // Any plugin still marked in-flight from a prior unclean exit counts as a crash.
        if (doc.contains("inflight") && doc["inflight"].is_array()) {
            for (const auto& id_val : doc["inflight"]) {
                if (!id_val.is_string()) {
                    continue;
                }
                const std::string safe_id = SanitizePluginId(id_val.get<std::string>());
                ++total_crashes_;
                if (auto* entry = FindOrCreateEntryLocked(safe_id)) {
                    ++entry->consecutive_crashes;
                    if (entry->consecutive_crashes >= kDefaultCrashThreshold) {
                        entry->quarantined = true;
                        safe_mode_active_ = true;
                    }
                }
            }
        }
        inflight_plugins_.clear();
        PersistToDiskLocked();
        return true;
    } catch (...) {
        return false;
    }
}

bool PluginSafeMode::PersistToDiskLocked() const {
    if (storage_dir_.empty() || !IsSafeDirNoSymlinks(storage_dir_)) {
        return false;
    }
    try {
        const auto path = storage_dir_ / kSentinelFileName;
        const auto tmp = storage_dir_ / kSentinelTempName;
        std::error_code ec;
        for (const auto& p : {path, tmp}) {
            if (std::filesystem::exists(p, ec) && (ec || std::filesystem::is_symlink(p, ec))) {
                return false;
            }
            if (ec) {
                return false;
            }
        }
        nlohmann::json entries_json = nlohmann::json::array();
        for (const auto& entry : entries_) {
            entries_json.push_back({
                {"plugin_id", entry.plugin_id},
                {"consecutive_crashes", entry.consecutive_crashes},
                {"quarantined", entry.quarantined},
            });
        }
        nlohmann::json doc = {
            {"version", 1},
            {"safe_mode_active", safe_mode_active_},
            {"total_crashes", total_crashes_},
            {"entries", std::move(entries_json)},
            {"inflight", inflight_plugins_},
        };
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out << doc.dump();
            out.flush();
            if (!out) {
                return false;
            }
        }
#if defined(_WIN32)
        return MoveFileExW(tmp.c_str(), path.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
        std::filesystem::rename(tmp, path, ec);
        return !ec;
#endif
    } catch (...) {
        return false;
    }
}

} // namespace cohavora::plugin
