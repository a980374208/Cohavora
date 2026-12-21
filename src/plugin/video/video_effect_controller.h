// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>

#include "src/plugin/builtin/face_reshape_mesh_solver.h"

namespace cohavora::plugin {

enum class VirtualBackgroundMode : int32_t {
    Off = 0,
    Blur = 1,
    Image = 2,
    Plugin = 3,
};

const char* VirtualBackgroundModeToString(VirtualBackgroundMode mode) noexcept;
bool ParseVirtualBackgroundMode(std::string_view str, VirtualBackgroundMode& out_mode) noexcept;

struct VirtualBackgroundConfig {
    VirtualBackgroundMode mode = VirtualBackgroundMode::Off;
    float blur_strength = 0.65f; // [0.0, 1.0]
    std::string image_path;      // File path or asset URI when mode == Image
    float edge_feather = 0.50f;  // [0.0, 1.0]

    bool operator==(const VirtualBackgroundConfig&) const noexcept = default;
};

struct SkinBeautyConfig {
    bool enabled = false;
    float smooth = 0.0f;       // [0.0, 1.0]
    float whiten = 0.0f;       // [0.0, 1.0]
    float rosiness = 0.0f;     // [0.0, 1.0]
    float sharpen = 0.0f;      // [0.0, 1.0]
    float lut_strength = 0.0f; // [0.0, 1.0]
    std::string lut_id;        // Optional 512x512 Hald CLUT preset ("natural","clear","warm") or custom ID
    float backlight = 0.0f;    // [0.0, 1.0] Face backlight exposure compensation (P2)
    float under_eye = 0.0f;    // [0.0, 1.0] Natural under-eye shadow / tear-trough softening (P2)
    float teeth_whiten = 0.0f; // [0.0, 1.0] Subtle inner-lip teeth de-yellowing (P3)
    float eye_brighten = 0.0f; // [0.0, 1.0] Subtle sclera / iris clarity boost (P3)
    float nasolabial = 0.0f;   // [0.0, 1.0] Light nasolabial shadow softening (P3)

    bool IsIdentity(float eps = 1e-4f) const noexcept;
    bool RequiresSpatialFaceLandmarks(float eps = 1e-4f) const noexcept;
    bool operator==(const SkinBeautyConfig&) const noexcept = default;
};

struct FaceReshapeConfig {
    bool enabled = false;
    uint32_t max_faces = kDefaultMaxReshapeFaces; // Default 1 (primary speaker lock), clamped [1, 2]
    FaceReshapeParams params{};

    bool IsIdentity(float eps = 1e-4f) const noexcept;
    bool operator==(const FaceReshapeConfig& other) const noexcept;
};

struct ExternalPluginSelection {
    std::string active_plugin_id;
    bool active = false;
    std::string plugin_params_json = "{}";

    bool operator==(const ExternalPluginSelection&) const noexcept = default;
};

struct VideoEffectConfig {
    uint32_t schema_version = 1;
    VirtualBackgroundConfig virtual_background{};
    SkinBeautyConfig beauty{};
    FaceReshapeConfig reshape{};
    ExternalPluginSelection external_plugin{};

    void ClampAndNormalize() noexcept;
    bool RequiresPortraitSegmentation() const noexcept;
    bool RequiresFaceLandmarks() const noexcept;
    bool HasAnyActiveEffect() const noexcept;
    bool IsExternalPluginActive() const noexcept;

    bool operator==(const VideoEffectConfig&) const noexcept = default;
};

// Thread-safe single-source-of-truth controller for video virtual background,
// skin beauty, 8-dim facial reshape, and external plugin configuration.
class VideoEffectController {
public:
    using ChangeCallback = std::function<void(const VideoEffectConfig&, uint64_t revision)>;

    VideoEffectController() = default;

    VideoEffectConfig GetConfig() const;
    uint64_t GetRevision() const noexcept;
    bool IsDirtyComparedTo(uint64_t last_saved_revision) const noexcept;

    // Applies a full config (clamped & normalized). Returns true if config changed.
    bool SetConfig(const VideoEffectConfig& config);

    // Parses full or partial patch JSON, clamps & normalizes, and applies if changed.
    // Returns false only on malformed JSON / invalid schema root / type error.
    bool SetConfigJson(std::string_view json_str, std::string* out_error = nullptr);
    std::string GetConfigJson() const;

    bool SetVirtualBackgroundMode(VirtualBackgroundMode mode);
    bool SetVirtualBackgroundBlur(float strength);
    bool SetVirtualBackgroundImage(std::string_view image_path);

    // Selects or deactivates an external video effect plugin.
    // Blocks untrusted/unsigned plugins when e2ee_required == true.
    bool SetActiveExternalPlugin(
        std::string_view plugin_id,
        bool active,
        bool e2ee_required,
        bool plugin_is_signed_trusted,
        std::string* out_error = nullptr);

    bool UpdateExternalPluginParamsJson(
        std::string_view params_json,
        std::string* out_error = nullptr);

    bool ResetBeauty();
    bool ResetReshape();
    bool ResetAll();

    // Exports OBS-style declarative JSON Schema property tree for native UI dynamic forms.
    // If external_plugin_schema_json is valid JSON, it is embedded under the external_plugin group.
    std::string ExportPropertiesSchemaJson(
        std::string_view external_plugin_schema_json = {}) const;

    void SetChangeCallback(ChangeCallback callback);

    void SetE2eeRequired(bool required) noexcept {
        e2ee_required_.store(required, std::memory_order_release);
    }
    [[nodiscard]] bool IsE2eeRequired() const noexcept {
        return e2ee_required_.load(std::memory_order_acquire);
    }

private:
    bool ApplyLocked(VideoEffectConfig candidate, ChangeCallback& out_cb, uint64_t& out_rev);

    mutable std::mutex mutex_;
    VideoEffectConfig config_{};
    std::atomic<uint64_t> revision_{0};
    std::atomic<bool> e2ee_required_{false};
    ChangeCallback change_callback_{};
};

} // namespace cohavora::plugin
