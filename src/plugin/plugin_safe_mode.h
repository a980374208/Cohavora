// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/plugin/api/cohavora_plugin_api.h"

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace cohavora::plugin {

struct PluginSafeModeEntry {
    std::string plugin_id;
    std::uint32_t consecutive_crashes = 0;
    bool quarantined = false;
};

struct PluginSafeModeStatus {
    bool safe_mode_active = false;
    std::uint32_t total_crashes = 0;
    std::vector<PluginSafeModeEntry> entries;
};

// Tracks plugin startup/runtime crashes and enforces E2EE Required room
// admission gates. Safe mode disables external third-party plugins while
// preserving built-in static plugins and verified .chvpack model packs.
class PluginSafeMode final {
public:
    static constexpr std::uint32_t kDefaultCrashThreshold = 2;
    static constexpr std::size_t kMaxTrackedPlugins = 64;

    static PluginSafeMode& Instance();

    PluginSafeMode() = default;
    ~PluginSafeMode() = default;
    PluginSafeMode(const PluginSafeMode&) = delete;
    PluginSafeMode& operator=(const PluginSafeMode&) = delete;

    // Optional persistent sentinel directory (e.g. LocalAppData/Cohavora/plugins).
    // Empty path disables disk persistence and operates purely in-memory.
    bool ConfigureStorageDir(const std::filesystem::path& dir_path);

    // Admission gate combining safe mode, per-plugin quarantine, and E2EE Required
    // room policy. Unsigned external plugins are blocked in E2EE Required rooms.
    cohavora_plugin_result CheckAdmission(
        const std::string& plugin_id,
        bool is_builtin,
        bool is_signed_verified,
        bool e2ee_required) const;

    // Marks an in-flight plugin load/init sentinel. Call EndPluginOperation when
    // complete; if the process crashes or RecordPluginCrash is called before End,
    // consecutive crash counts advance toward quarantine and safe mode.
    void BeginPluginOperation(const std::string& plugin_id);
    void EndPluginOperation(const std::string& plugin_id);
    void RecordPluginCrash(const std::string& plugin_id);

    void SetSafeModeActive(bool active);
    bool IsSafeModeActive() const;
    bool IsPluginQuarantined(const std::string& plugin_id) const;
    PluginSafeModeStatus GetStatus() const;
    void Reset();

private:
    bool LoadFromDiskLocked();
    bool PersistToDiskLocked() const;
    PluginSafeModeEntry* FindOrCreateEntryLocked(const std::string& plugin_id);
    PluginSafeModeEntry* FindEntryLocked(const std::string& plugin_id);
    const PluginSafeModeEntry* FindEntryLocked(const std::string& plugin_id) const;

    mutable std::mutex mutex_;
    std::filesystem::path storage_dir_;
    bool safe_mode_active_ = false;
    std::uint32_t total_crashes_ = 0;
    std::vector<PluginSafeModeEntry> entries_;
    std::vector<std::string> inflight_plugins_;
};

} // namespace cohavora::plugin
