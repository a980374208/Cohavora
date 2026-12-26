// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::plugin {

inline constexpr const char* kBuiltinVisionEffectPackId = "cohavora.vision.effects.v1";

inline constexpr const char* kBuiltinLutIdNatural = "natural";
inline constexpr const char* kBuiltinLutIdClear = "clear";
inline constexpr const char* kBuiltinLutIdWarm = "warm";

struct BuiltinRgbaImage {
    std::shared_ptr<const std::vector<uint8_t>> rgba;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride_bytes = 0;
    uint64_t revision = 0;

    [[nodiscard]] bool IsValid() const noexcept {
        return rgba && !rgba->empty() && width > 0 && height > 0 && stride_bytes >= width * 4u;
    }
};

struct VisionPackAssetPaths {
    const char* face_detector = "";
    const char* face_landmark = "";
    const char* segmentation = "";
    const char* face_detector_flat = "";
    const char* face_landmark_flat = "";
    const char* segmentation_flat = "";
    const char* segmentation_v2 = "";
    const char* segmentation_v2_flat = "";
};

struct VisionPackDownloadSpec {
    std::string pack_id;
    std::string download_url;
    std::string dest_path;
    bool configured = false;
};

// Returns canonical asset relative paths inside cohavora.vision.effects.v1 for a given
// InferenceBackendKind numeric value (1=Ort, 2=LiteRt, 3=MindSporeLite, 4=CoreMl).
[[nodiscard]] VisionPackAssetPaths GetVisionPackAssetPaths(uint32_t backend_kind) noexcept;

// Canonical platform archive filename (e.g. cohavora.vision.effects.ort.v1.chvpack).
[[nodiscard]] const char* DefaultVisionPackFilenameForCurrentPlatform() noexcept;

// Default signed release URL for on-demand vision model pack download.
[[nodiscard]] std::string DefaultVisionPackDownloadUrlForCurrentPlatform();

// Lazily generates and caches a standard 512x512 (64^3, 8x8 tile) RGBA8 Hald CLUT
// for builtin lut_id values ("natural", "clear", "warm").
// Returns false for empty or unknown IDs.
[[nodiscard]] bool GetBuiltinHaldClut512(std::string_view lut_id, BuiltinRgbaImage& out);

// Lazily generates and caches a 640x360 RGBA8 gradient background for builtin
// "preset://studio_blue", "preset://warm_office", "preset://mint_glass" URIs.
[[nodiscard]] bool GetBuiltinPresetBackground640x360(
    std::string_view preset_uri,
    BuiltinRgbaImage& out);

// Releases cached generated LUT/background buffers (returns heap capacity via swap).
void ClearBuiltinVideoEffectAssetCache() noexcept;

// Configures on-demand download URL and local destination path for a model pack.
void ConfigureVisionPackDownload(
    std::string pack_id,
    std::string download_url,
    std::string dest_path);

[[nodiscard]] VisionPackDownloadSpec GetVisionPackDownloadSpec(
    std::string_view pack_id = kBuiltinVisionEffectPackId);

// Ensures a default platform HTTPS download callback is registered on ModelPackManager
// if the host has not already installed a custom downloader.
void EnsureDefaultPackDownloadCallbackRegistered();

// Resolves the active vision model_packs directory, honoring an optional
// non-empty COHAVORA_MODEL_PACKS_DIR override (used for isolated QA profiles).
[[nodiscard]] std::string ResolveVisionModelPacksDirectory(
    const std::string& default_model_packs_dir);

// Configures default vision pack download URL & local destination path inside
// `model_packs_dir` and registers the default HTTPS download callback.
// Idempotent; safe to call at app startup, Settings preview, and MeetingCoordinator init.
std::string ConfigureVisionPackEnvironmentForDirectory(const std::string& model_packs_dir);

// Streaming HTTPS downloader with size cap (32 MiB) and atomic temp-file rename.
// Implemented natively on Windows (WinHTTP), macOS (NSURLSession), and Linux (libcurl dlopen);
// returns false on mobile/OHOS platforms that require host-supplied download callbacks.
bool DownloadPackFileHttpsDefault(
    const std::string& download_url,
    const std::string& dest_path,
    std::string* out_error = nullptr);

bool DownloadPackFileHttpsCancelable(
    const std::string& download_url,
    const std::string& dest_path,
    const std::atomic<bool>* cancel_flag,
    std::string* out_error = nullptr);

// Immediately aborts active platform pack downloads associated with `cancel_flag`
// (or all active downloads when `cancel_flag == nullptr`). Safe to call from Stop().
void AbortActivePackDownloads(const std::atomic<bool>* cancel_flag = nullptr) noexcept;

} // namespace cohavora::plugin
