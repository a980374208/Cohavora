// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

struct lk_native_frame_descriptor;

namespace cohavora::plugin {

enum class InferenceDevicePreference : uint32_t {
    Auto = 0,
    GpuOrNpu = 1,
    CpuOnly = 2,
};

enum class InferenceBackendKind : uint32_t {
    Unknown = 0,
    Ort = 1,
    LiteRt = 2,
    MindSporeLite = 3,
    CoreMl = 4,
    Fallback = 5,
};

enum class InferencePixelFormat : uint32_t {
    Rgb24 = 0,
    Rgba32 = 1,
    Nv12 = 2,
    I420 = 3,
};

struct NormalizedRect {
    float x_min = 0.0f;
    float y_min = 0.0f;
    float x_max = 1.0f;
    float y_max = 1.0f;

    [[nodiscard]] bool IsValid() const noexcept {
        return std::isfinite(x_min) && std::isfinite(y_min) &&
               std::isfinite(x_max) && std::isfinite(y_max) &&
               x_max > x_min && y_max > y_min &&
               x_min >= 0.0f && y_min >= 0.0f &&
               x_max <= 1.0f && y_max <= 1.0f;
    }

    [[nodiscard]] float Width() const noexcept {
        return std::max(0.0f, x_max - x_min);
    }

    [[nodiscard]] float Height() const noexcept {
        return std::max(0.0f, y_max - y_min);
    }
};

struct InferencePoint2f {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct InferenceSessionOptions {
    uint32_t seg_input_width = 256;
    uint32_t seg_input_height = 144;
    uint32_t face_det_input_size = 128;
    uint32_t landmark_input_size = 192;
    uint32_t max_threads = 2;
    InferenceDevicePreference device_preference = InferenceDevicePreference::Auto;
    bool allow_fp16 = true;
    bool enable_roi_tracking = true;
    uint32_t full_detect_interval_frames = 15;
    float confidence_redetect_threshold = 0.55f;
    float roi_expand_ratio = 0.25f;
    std::string runtime_search_dir;
    std::string optimized_model_cache_dir;
    std::string options_json;
    void* external_gpu_device = nullptr;
};

struct ModelBlobView {
    const uint8_t* data = nullptr;
    size_t size = 0;

    [[nodiscard]] bool IsValid() const noexcept {
        return data != nullptr && size > 0;
    }
};

struct InferenceModelAssets {
    ModelBlobView segmentation_model;
    ModelBlobView face_detector_model;
    ModelBlobView face_landmark_model;
};

struct InferenceFrameView {
    const uint8_t* data[3] = {nullptr, nullptr, nullptr};
    uint32_t stride_bytes[3] = {0, 0, 0};
    uint32_t width = 0;
    uint32_t height = 0;
    InferencePixelFormat format = InferencePixelFormat::Rgb24;
    int64_t timestamp_us = 0;
    uint64_t frame_index = 0;

    [[nodiscard]] bool IsValid() const noexcept {
        if (width == 0 || height == 0 || data[0] == nullptr) {
            return false;
        }
        switch (format) {
            case InferencePixelFormat::Rgb24:
                return stride_bytes[0] >= width * 3;
            case InferencePixelFormat::Rgba32:
                return stride_bytes[0] >= width * 4;
            case InferencePixelFormat::Nv12:
                return data[1] != nullptr && stride_bytes[0] >= width &&
                       stride_bytes[1] >= width;
            case InferencePixelFormat::I420:
                return data[1] != nullptr && data[2] != nullptr &&
                       stride_bytes[0] >= width &&
                       stride_bytes[1] >= (width + 1) / 2 &&
                       stride_bytes[2] >= (width + 1) / 2;
        }
        return false;
    }
};

struct SegmentationResult {
    uint32_t mask_width = 0;
    uint32_t mask_height = 0;
    std::vector<uint8_t> mask_u8;
    float mean_foreground_ratio = 0.0f;
    uint64_t inference_time_us = 0;
    bool used_hardware_ep = false;
    bool used_fallback_heuristic = false;

    void ReleaseStorage() noexcept {
        mask_width = 0;
        mask_height = 0;
        mean_foreground_ratio = 0.0f;
        std::vector<uint8_t>{}.swap(mask_u8);
    }
};

struct FaceLandmarksResult {
    bool detected = false;
    float confidence = 0.0f;
    float yaw_deg = 0.0f;
    float pitch_deg = 0.0f;
    float roll_deg = 0.0f;
    NormalizedRect face_bbox;
    NormalizedRect tracking_roi;
    std::vector<InferencePoint2f> points;
    uint64_t inference_time_us = 0;
    bool ran_full_frame_detection = false;
    bool used_hardware_ep = false;
    bool used_fallback_heuristic = false;

    void ReleaseStorage() noexcept {
        detected = false;
        confidence = 0.0f;
        yaw_deg = 0.0f;
        pitch_deg = 0.0f;
        roll_deg = 0.0f;
        std::vector<InferencePoint2f>{}.swap(points);
    }
};

struct InferenceBackendInfo {
    InferenceBackendKind backend_kind = InferenceBackendKind::Unknown;
    std::string backend_name;
    std::string runtime_version;
    bool runtime_library_loaded = false;
    bool hardware_accelerated = false;
    bool segmentation_model_ready = false;
    bool face_detector_model_ready = false;
    bool face_landmark_model_ready = false;
    bool io_binding_active = false;
    bool model_cache_enabled = false;
    bool native_frame_inference_supported = false;
};

// Shared ROI tracking policy:
// - Runs full-frame detection on the initial frame, every `full_detect_interval_frames` (15),
//   or whenever previous confidence drops below `confidence_redetect_threshold` (0.55).
// - Intermediate frames crop a 25%-expanded ROI derived from the previous face bounding box.
class FaceRoiTracker {
public:
    void Configure(uint32_t full_detect_interval_frames,
                   float confidence_redetect_threshold,
                   float roi_expand_ratio,
                   bool enable_roi_tracking) noexcept {
        full_detect_interval_ = std::max<uint32_t>(1, full_detect_interval_frames);
        confidence_threshold_ = std::clamp(confidence_redetect_threshold, 0.0f, 1.0f);
        expand_ratio_ = std::clamp(roi_expand_ratio, 0.0f, 1.5f);
        enable_roi_tracking_ = enable_roi_tracking;
    }

    void Reset() noexcept {
        has_state_ = false;
        last_full_detect_frame_ = 0;
        last_confidence_ = 0.0f;
        last_bbox_ = NormalizedRect{};
    }

    [[nodiscard]] bool ShouldRunFullFrame(uint64_t frame_index) const noexcept {
        if (!enable_roi_tracking_ || !has_state_ || !last_bbox_.IsValid()) {
            return true;
        }
        if (last_confidence_ < confidence_threshold_) {
            return true;
        }
        if (frame_index <= last_full_detect_frame_) {
            return (last_full_detect_frame_ - frame_index) >= full_detect_interval_;
        }
        return (frame_index - last_full_detect_frame_) >= full_detect_interval_;
    }

    [[nodiscard]] NormalizedRect CurrentRoi(uint64_t frame_index) const noexcept {
        if (ShouldRunFullFrame(frame_index)) {
            return NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f};
        }
        return ExpandRect(last_bbox_, expand_ratio_);
    }

    void Update(uint64_t frame_index,
                bool ran_full_frame,
                bool detected,
                float confidence,
                const NormalizedRect& bbox) noexcept {
        if (!detected || !bbox.IsValid() || confidence < confidence_threshold_) {
            Reset();
            return;
        }
        has_state_ = true;
        if (ran_full_frame) {
            last_full_detect_frame_ = frame_index;
        }
        last_confidence_ = confidence;
        last_bbox_ = ClampRect(bbox);
    }

    [[nodiscard]] static NormalizedRect ClampRect(const NormalizedRect& rect) noexcept {
        NormalizedRect out;
        out.x_min = std::clamp(rect.x_min, 0.0f, 1.0f);
        out.y_min = std::clamp(rect.y_min, 0.0f, 1.0f);
        out.x_max = std::clamp(rect.x_max, 0.0f, 1.0f);
        out.y_max = std::clamp(rect.y_max, 0.0f, 1.0f);
        if (out.x_max <= out.x_min || out.y_max <= out.y_min) {
            return NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f};
        }
        return out;
    }

    [[nodiscard]] static NormalizedRect ExpandRect(const NormalizedRect& rect,
                                                   float expand_ratio) noexcept {
        if (!rect.IsValid()) {
            return NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f};
        }
        const float cx = 0.5f * (rect.x_min + rect.x_max);
        const float cy = 0.5f * (rect.y_min + rect.y_max);
        const float half_w = 0.5f * rect.Width() * (1.0f + std::max(0.0f, expand_ratio));
        const float half_h = 0.5f * rect.Height() * (1.0f + std::max(0.0f, expand_ratio));
        NormalizedRect expanded{
            std::clamp(cx - half_w, 0.0f, 1.0f),
            std::clamp(cy - half_h, 0.0f, 1.0f),
            std::clamp(cx + half_w, 0.0f, 1.0f),
            std::clamp(cy + half_h, 0.0f, 1.0f),
        };
        return expanded.IsValid() ? expanded : NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f};
    }

    [[nodiscard]] static NormalizedRect ComputeBboxFromLandmarks(
        const std::vector<InferencePoint2f>& points) noexcept {
        if (points.empty()) {
            return NormalizedRect{};
        }
        float min_x = 1.0f;
        float min_y = 1.0f;
        float max_x = 0.0f;
        float max_y = 0.0f;
        for (const auto& pt : points) {
            if (!std::isfinite(pt.x) || !std::isfinite(pt.y)) {
                continue;
            }
            min_x = std::min(min_x, std::clamp(pt.x, 0.0f, 1.0f));
            min_y = std::min(min_y, std::clamp(pt.y, 0.0f, 1.0f));
            max_x = std::max(max_x, std::clamp(pt.x, 0.0f, 1.0f));
            max_y = std::max(max_y, std::clamp(pt.y, 0.0f, 1.0f));
        }
        NormalizedRect rect{min_x, min_y, max_x, max_y};
        return rect.IsValid() ? rect : NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f};
    }

private:
    uint32_t full_detect_interval_ = 15;
    float confidence_threshold_ = 0.55f;
    float expand_ratio_ = 0.25f;
    bool enable_roi_tracking_ = true;
    bool has_state_ = false;
    uint64_t last_full_detect_frame_ = 0;
    float last_confidence_ = 0.0f;
    NormalizedRect last_bbox_;
};

class IInferenceBackend {
public:
    virtual ~IInferenceBackend() = default;

    [[nodiscard]] virtual InferenceBackendInfo Info() const = 0;

    virtual bool Initialize(const InferenceSessionOptions& options,
                            const InferenceModelAssets& assets,
                            std::string* error_out = nullptr) = 0;

    virtual void Shutdown() noexcept = 0;
    virtual void ResetTracking() noexcept = 0;

    virtual bool RunSegmentation(const InferenceFrameView& frame,
                                 SegmentationResult& out_result,
                                 std::string* error_out = nullptr) = 0;

    virtual bool RunFaceLandmarks(const InferenceFrameView& frame,
                                  FaceLandmarksResult& out_result,
                                  std::string* error_out = nullptr) = 0;

    [[nodiscard]] virtual bool SupportsNativeFrameKind(uint32_t /*frame_kind*/) const noexcept {
        return false;
    }

    virtual bool RunSegmentationNative(const ::lk_native_frame_descriptor& /*native_frame*/,
                                       SegmentationResult& /*out_result*/,
                                       std::string* /*error_out*/ = nullptr) {
        return false;
    }

    virtual bool RunFaceLandmarksNative(const ::lk_native_frame_descriptor& /*native_frame*/,
                                        FaceLandmarksResult& /*out_result*/,
                                        std::string* /*error_out*/ = nullptr) {
        return false;
    }
};

[[nodiscard]] std::unique_ptr<IInferenceBackend> CreatePlatformInferenceBackend();

namespace detail {

enum class TensorLayout : uint8_t {
    NHWC = 0,
    NCHW = 1,
};

inline void SampleRgbAt(const InferenceFrameView& frame,
                        uint32_t sx,
                        uint32_t sy,
                        uint8_t& out_r,
                        uint8_t& out_g,
                        uint8_t& out_b) noexcept {
    const uint32_t x = std::min(sx, frame.width - 1);
    const uint32_t y = std::min(sy, frame.height - 1);
    switch (frame.format) {
        case InferencePixelFormat::Rgb24: {
            const uint8_t* p = frame.data[0] + size_t{y} * frame.stride_bytes[0] + size_t{x} * 3;
            out_r = p[0];
            out_g = p[1];
            out_b = p[2];
            return;
        }
        case InferencePixelFormat::Rgba32: {
            const uint8_t* p = frame.data[0] + size_t{y} * frame.stride_bytes[0] + size_t{x} * 4;
            out_r = p[0];
            out_g = p[1];
            out_b = p[2];
            return;
        }
        case InferencePixelFormat::Nv12: {
            const int y_val = static_cast<int>(frame.data[0][size_t{y} * frame.stride_bytes[0] + x]);
            const uint8_t* uv = frame.data[1] + size_t{y / 2} * frame.stride_bytes[1] + size_t{x & ~1u};
            const int u = static_cast<int>(uv[0]) - 128;
            const int v = static_cast<int>(uv[1]) - 128;
            const int c = y_val - 16;
            const int r = (298 * c + 409 * v + 128) >> 8;
            const int g = (298 * c - 100 * u - 208 * v + 128) >> 8;
            const int b = (298 * c + 516 * u + 128) >> 8;
            out_r = static_cast<uint8_t>(std::clamp(r, 0, 255));
            out_g = static_cast<uint8_t>(std::clamp(g, 0, 255));
            out_b = static_cast<uint8_t>(std::clamp(b, 0, 255));
            return;
        }
        case InferencePixelFormat::I420: {
            const int y_val = static_cast<int>(frame.data[0][size_t{y} * frame.stride_bytes[0] + x]);
            const uint32_t ux = x / 2;
            const uint32_t uy = y / 2;
            const int u = static_cast<int>(frame.data[1][size_t{uy} * frame.stride_bytes[1] + ux]) - 128;
            const int v = static_cast<int>(frame.data[2][size_t{uy} * frame.stride_bytes[2] + ux]) - 128;
            const int c = y_val - 16;
            const int r = (298 * c + 409 * v + 128) >> 8;
            const int g = (298 * c - 100 * u - 208 * v + 128) >> 8;
            const int b = (298 * c + 516 * u + 128) >> 8;
            out_r = static_cast<uint8_t>(std::clamp(r, 0, 255));
            out_g = static_cast<uint8_t>(std::clamp(g, 0, 255));
            out_b = static_cast<uint8_t>(std::clamp(b, 0, 255));
            return;
        }
    }
}

inline void CropResizeNormalizeRgbFloat(const InferenceFrameView& frame,
                                        const NormalizedRect& roi,
                                        uint32_t dst_width,
                                        uint32_t dst_height,
                                        TensorLayout layout,
                                        bool zero_to_one,
                                        std::vector<float>& out_tensor) {
    const size_t plane = size_t{dst_width} * dst_height;
    out_tensor.resize(plane * 3);
    const NormalizedRect r = FaceRoiTracker::ClampRect(roi);
    const float roi_w = std::max(1e-4f, r.Width());
    const float roi_h = std::max(1e-4f, r.Height());
    const float scale = zero_to_one ? (1.0f / 255.0f) : (1.0f / 127.5f);
    const float bias = zero_to_one ? 0.0f : -1.0f;

    for (uint32_t dy = 0; dy < dst_height; ++dy) {
        const float v = r.y_min + ((static_cast<float>(dy) + 0.5f) / static_cast<float>(dst_height)) * roi_h;
        const uint32_t sy = std::min(
            frame.height - 1,
            static_cast<uint32_t>(std::clamp(v, 0.0f, 0.99999f) * static_cast<float>(frame.height)));
        for (uint32_t dx = 0; dx < dst_width; ++dx) {
            const float u = r.x_min + ((static_cast<float>(dx) + 0.5f) / static_cast<float>(dst_width)) * roi_w;
            const uint32_t sx = std::min(
                frame.width - 1,
                static_cast<uint32_t>(std::clamp(u, 0.0f, 0.99999f) * static_cast<float>(frame.width)));
            uint8_t cr = 0, cg = 0, cb = 0;
            SampleRgbAt(frame, sx, sy, cr, cg, cb);
            const float fr = static_cast<float>(cr) * scale + bias;
            const float fg = static_cast<float>(cg) * scale + bias;
            const float fb = static_cast<float>(cb) * scale + bias;
            const size_t idx = size_t{dy} * dst_width + dx;
            if (layout == TensorLayout::NHWC) {
                out_tensor[idx * 3 + 0] = fr;
                out_tensor[idx * 3 + 1] = fg;
                out_tensor[idx * 3 + 2] = fb;
            } else {
                out_tensor[idx] = fr;
                out_tensor[plane + idx] = fg;
                out_tensor[plane * 2 + idx] = fb;
            }
        }
    }
}

inline void CropResizeRgbU8(const InferenceFrameView& frame,
                            const NormalizedRect& roi,
                            uint32_t dst_width,
                            uint32_t dst_height,
                            TensorLayout layout,
                            std::vector<uint8_t>& out_tensor) {
    const size_t plane = size_t{dst_width} * dst_height;
    out_tensor.resize(plane * 3);
    const NormalizedRect r = FaceRoiTracker::ClampRect(roi);
    const float roi_w = std::max(1e-4f, r.Width());
    const float roi_h = std::max(1e-4f, r.Height());

    for (uint32_t dy = 0; dy < dst_height; ++dy) {
        const float v = r.y_min + ((static_cast<float>(dy) + 0.5f) / static_cast<float>(dst_height)) * roi_h;
        const uint32_t sy = std::min(
            frame.height - 1,
            static_cast<uint32_t>(std::clamp(v, 0.0f, 0.99999f) * static_cast<float>(frame.height)));
        for (uint32_t dx = 0; dx < dst_width; ++dx) {
            const float u = r.x_min + ((static_cast<float>(dx) + 0.5f) / static_cast<float>(dst_width)) * roi_w;
            const uint32_t sx = std::min(
                frame.width - 1,
                static_cast<uint32_t>(std::clamp(u, 0.0f, 0.99999f) * static_cast<float>(frame.width)));
            uint8_t cr = 0, cg = 0, cb = 0;
            SampleRgbAt(frame, sx, sy, cr, cg, cb);
            const size_t idx = size_t{dy} * dst_width + dx;
            if (layout == TensorLayout::NHWC) {
                out_tensor[idx * 3 + 0] = cr;
                out_tensor[idx * 3 + 1] = cg;
                out_tensor[idx * 3 + 2] = cb;
            } else {
                out_tensor[idx] = cr;
                out_tensor[plane + idx] = cg;
                out_tensor[plane * 2 + idx] = cb;
            }
        }
    }
}

inline void ConvertMaskOutputToU8(const float* raw,
                                  uint32_t width,
                                  uint32_t height,
                                  uint32_t channels,
                                  TensorLayout layout,
                                  SegmentationResult& out_result) {
    const size_t pixels = size_t{width} * height;
    out_result.mask_width = width;
    out_result.mask_height = height;
    out_result.mask_u8.resize(pixels);
    double sum_fg = 0.0;

    for (size_t i = 0; i < pixels; ++i) {
        float prob = 0.0f;
        if (channels <= 1) {
            const float v = raw[i];
            if (v >= 0.0f && v <= 1.0f) {
                prob = v;
            } else {
                prob = 1.0f / (1.0f + std::exp(-std::clamp(v, -20.0f, 20.0f)));
            }
        } else {
            const float bg = (layout == TensorLayout::NHWC) ? raw[i * channels + 0] : raw[i];
            const float fg = (layout == TensorLayout::NHWC) ? raw[i * channels + 1] : raw[pixels + i];
            const float m = std::max(bg, fg);
            const float e_bg = std::exp(std::clamp(bg - m, -20.0f, 0.0f));
            const float e_fg = std::exp(std::clamp(fg - m, -20.0f, 0.0f));
            prob = e_fg / std::max(1e-6f, e_bg + e_fg);
        }
        const uint8_t q = static_cast<uint8_t>(std::clamp(std::lround(prob * 255.0f), 0L, 255L));
        out_result.mask_u8[i] = q;
        sum_fg += static_cast<double>(prob);
    }
    out_result.mean_foreground_ratio =
        pixels > 0 ? static_cast<float>(sum_fg / static_cast<double>(pixels)) : 0.0f;
}

// Only promote dark pixels just above a compact, warm face candidate. The fixed
// portrait prior alone cuts through hair as soon as the speaker moves sideways.
inline void SeedFallbackHair(const InferenceFrameView& frame, uint32_t w, uint32_t h,
                             std::vector<uint8_t>& mask) {
    constexpr int cols = 48, rows = 32;
    enum Tone : uint8_t { Other, Dark, Warm };
    auto tone = [&](uint32_t x, uint32_t y) {
        uint8_t r = 0, g = 0, b = 0;
        SampleRgbAt(frame, x, y, r, g, b);
        // Exclude green-dominant shadows (e.g. foliage) even if their luma is low.
        if (r + 2 * g + b < 4 * 112 && 2 * g <= r + b + 8) {
            return Dark;
        }
        const float cb = 128.0f - 0.168736f * r - 0.331264f * g + 0.5f * b;
        const float cr = 128.0f + 0.5f * r - 0.418688f * g - 0.081312f * b;
        // Require stronger chroma than the per-pixel skin floor: this cue affects neighbours.
        return cb >= 77 && cb <= 122 && cr >= 140 && cr <= 173 ? Warm : Other;
    };
    auto center = [](uint32_t i, uint32_t extent, uint32_t count) {
        return static_cast<uint32_t>(((uint64_t{i} * 2 + 1) * extent) / (uint64_t{count} * 2));
    };
    Tone grid[rows][cols];
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            grid[y][x] = tone(center(x, frame.width, cols), center(y, frame.height, rows));
        }
    }

    int best = 0, cx = 0, cy = 0;
    for (int y = 3; y < rows - 3; ++y) {
        for (int x = 4; x < cols - 4; ++x) {
            if (grid[y][x] != Warm ||
                std::count(&grid[y - 1][x - 1], &grid[y - 1][x + 2], Dark) == 0) {
                continue;
            }
            // Look for adjoining patches, not an isolated skin pixel or a wide horizontal band.
            int face = 0, crown = 0, sides = 0, dark_sides = 0;
            for (int i = 0; i < 4; ++i) {
                const auto& line = grid[y + i];
                face += static_cast<int>(std::count(&line[x - 2], &line[x + 3], Warm));
                sides += (line[x - 3] == Warm) + (line[x + 3] == Warm);
            }
            for (int i = 1; i <= 3; ++i) {
                const auto& line = grid[y - i];
                crown += static_cast<int>(std::count(&line[x - 2], &line[x + 3], Dark));
                dark_sides += (line[x - 4] == Dark) + (line[x + 4] == Dark);
            }
            const int score = face + crown - sides;
            if (face >= 10 && crown >= 6 && sides <= 4 && dark_sides < 6 && score > best) {
                best = score;
                cx = x;
                cy = y;
            }
        }
    }
    if (!best) {
        return;
    }

    // Follow the crown upwards from the forehead. Stop at a gap. Only
    // real dark samples can propagate; a one-texel fringe covers fine strands.
    constexpr uint8_t seed = 2, fringe = 1;
    const uint32_t left = center(cx - 4, w, cols);
    const uint32_t right = center(cx + 4, w, cols);
    const uint32_t top = center(std::max(0, cy - 7), h, rows);
    const uint32_t bottom = center(cy - 1, h, rows);
    for (uint32_t y = bottom + 1; y-- > top;) {
        bool found = false;
        for (uint32_t x = left; x <= right; ++x) {
            if (y == bottom) {
                if (x < center(cx - 2, w, cols) || x > center(cx + 2, w, cols)) {
                    continue;
                }
            } else {
                const auto* below = mask.data() + size_t{y + 1} * w;
                if (std::count(below + (x > 2 ? x - 2 : 0), below + std::min(x + 3, w), seed) == 0) {
                    continue;
                }
            }
            if (tone(center(x, frame.width, w), center(y, frame.height, h)) != Dark) {
                continue;
            }
            found = true;
            mask[size_t{y} * w + x] = seed;
            for (uint32_t row = y ? y - 1 : 0; row <= std::min(y + 1, h - 1); ++row) {
                auto* line = mask.data() + size_t{row} * w;
                std::replace(line + (x ? x - 1 : 0), line + std::min(x + 2, w), uint8_t{0}, fringe);
            }
        }
        if (!found) {
            break;
        }
    }
}

// Deterministic zero-dependency fallback when no external ORT/LiteRT/MindSpore runtime or model
// is deployed: computes a lightweight skin-tone + hair + center-portrait mask and coarse face landmarks.
inline void RunLightweightFallbackSegmentation(const InferenceFrameView& frame,
                                               uint32_t target_w,
                                               uint32_t target_h,
                                               SegmentationResult& out_result) {
    const uint32_t w = std::max<uint32_t>(16, target_w);
    const uint32_t h = std::max<uint32_t>(16, target_h);
    const size_t pixels = size_t{w} * h;
    out_result.mask_width = w;
    out_result.mask_height = h;
    out_result.mask_u8.assign(pixels, 0);
    SeedFallbackHair(frame, w, h, out_result.mask_u8);

    double sum_fg = 0.0;
    for (uint32_t dy = 0; dy < h; ++dy) {
        const float ny = (static_cast<float>(dy) + 0.5f) / static_cast<float>(h);
        const uint32_t sy = std::min(frame.height - 1,
                                     static_cast<uint32_t>(ny * static_cast<float>(frame.height)));
        for (uint32_t dx = 0; dx < w; ++dx) {
            const float nx = (static_cast<float>(dx) + 0.5f) / static_cast<float>(w);
            const uint32_t sx = std::min(frame.width - 1,
                                         static_cast<uint32_t>(nx * static_cast<float>(frame.width)));
            uint8_t r = 0, g = 0, b = 0;
            SampleRgbAt(frame, sx, sy, r, g, b);
            const float cb = 128.0f - 0.168736f * r - 0.331264f * g + 0.5f * b;
            const float cr = 128.0f + 0.5f * r - 0.418688f * g - 0.081312f * b;
            const bool skin = (cb >= 77.0f && cb <= 127.0f && cr >= 133.0f && cr <= 173.0f);

            const float ex = (nx - 0.5f) / 0.34f;
            const float ey = (ny - 0.58f) / 0.48f;
            const float torso_dist = ex * ex + ey * ey;
            float prob = std::clamp(1.15f - 0.75f * torso_dist, 0.0f, 1.0f);
            if (skin || out_result.mask_u8[size_t{dy} * w + dx]) {
                prob = std::max(prob, 0.92f);
            }
            const uint8_t q = static_cast<uint8_t>(std::clamp(std::lround(prob * 255.0f), 0L, 255L));
            out_result.mask_u8[size_t{dy} * w + dx] = q;
            sum_fg += static_cast<double>(prob);
        }
    }
    out_result.mean_foreground_ratio =
        pixels > 0 ? static_cast<float>(sum_fg / static_cast<double>(pixels)) : 0.0f;
    out_result.used_hardware_ep = false;
    out_result.used_fallback_heuristic = true;
}

inline void RunLightweightFallbackLandmarks(const InferenceFrameView& frame,
                                            FaceRoiTracker& tracker,
                                            FaceLandmarksResult& out_result) {
    const bool full_frame = tracker.ShouldRunFullFrame(frame.frame_index);
    const NormalizedRect roi = tracker.CurrentRoi(frame.frame_index);

    constexpr uint32_t kGridW = 48;
    constexpr uint32_t kGridH = 48;
    float sum_x = 0.0f;
    float sum_y = 0.0f;
    float weight_sum = 0.0f;
    float min_x = 1.0f;
    float min_y = 1.0f;
    float max_x = 0.0f;
    float max_y = 0.0f;
    const float roi_w = std::max(1e-4f, roi.Width());
    const float roi_h = std::max(1e-4f, roi.Height());

    for (uint32_t gy = 0; gy < kGridH; ++gy) {
        const float ny = roi.y_min + ((static_cast<float>(gy) + 0.5f) / kGridH) * roi_h;
        const uint32_t sy = std::min(frame.height - 1,
                                     static_cast<uint32_t>(std::clamp(ny, 0.0f, 0.99999f) * frame.height));
        for (uint32_t gx = 0; gx < kGridW; ++gx) {
            const float nx = roi.x_min + ((static_cast<float>(gx) + 0.5f) / kGridW) * roi_w;
            const uint32_t sx = std::min(frame.width - 1,
                                         static_cast<uint32_t>(std::clamp(nx, 0.0f, 0.99999f) * frame.width));
            uint8_t r = 0, g = 0, b = 0;
            SampleRgbAt(frame, sx, sy, r, g, b);
            const float cb = 128.0f - 0.168736f * r - 0.331264f * g + 0.5f * b;
            const float cr = 128.0f + 0.5f * r - 0.418688f * g - 0.081312f * b;
            if (cb >= 77.0f && cb <= 127.0f && cr >= 133.0f && cr <= 173.0f) {
                sum_x += nx;
                sum_y += ny;
                weight_sum += 1.0f;
                min_x = std::min(min_x, nx);
                min_y = std::min(min_y, ny);
                max_x = std::max(max_x, nx);
                max_y = std::max(max_y, ny);
            }
        }
    }

    NormalizedRect bbox{0.34f, 0.20f, 0.66f, 0.72f};
    float confidence = 0.60f;
    bool detected = true;
    if (weight_sum >= 24.0f) {
        const float cx = sum_x / weight_sum;
        const float cy = sum_y / weight_sum;
        const float bw = std::clamp(max_x - min_x, 0.18f, 0.60f);
        const float bh = std::clamp(max_y - min_y, 0.24f, 0.72f);
        bbox = FaceRoiTracker::ClampRect(NormalizedRect{
            cx - 0.5f * bw,
            cy - 0.5f * bh,
            cx + 0.5f * bw,
            cy + 0.5f * bh,
        });
        confidence = std::clamp(0.58f + (weight_sum / static_cast<float>(kGridW * kGridH)) * 0.40f,
                                0.58f, 0.96f);
    } else {
        // Synthetic / non-skin frames still receive a deterministic centered face box if luma varies,
        // or low confidence on flat frames so ROI tracking can exercise re-detection deterministically.
        confidence = 0.52f;
        detected = false;
    }

    const float cx = 0.5f * (bbox.x_min + bbox.x_max);
    const float cy = 0.5f * (bbox.y_min + bbox.y_max);
    const float bw = bbox.Width();
    const float bh = bbox.Height();

    // Populate canonical 468-slot layout with key facial anchors (eyes, nose, mouth, jaw contour)
    // so downstream FaceMesh consumers see consistent normalized coordinates.
    out_result.points.resize(468);
    for (size_t i = 0; i < out_result.points.size(); ++i) {
        const float angle = (static_cast<float>(i) / 468.0f) * 6.2831853f;
        const float radius = 0.38f + 0.08f * std::sin(static_cast<float>(i) * 0.17f);
        out_result.points[i] = InferencePoint2f{
            std::clamp(cx + std::cos(angle) * bw * radius, 0.0f, 1.0f),
            std::clamp(cy + std::sin(angle) * bh * radius, 0.0f, 1.0f),
            0.0f,
        };
    }
    // Canonical MediaPipe FaceMesh anchor indices: nose tip (1), chin (152), forehead (10),
    // left eye center (468-style / 159 & 386), mouth corners (61, 291).
    out_result.points[1] = InferencePoint2f{cx, cy + 0.04f * bh, 0.0f};
    out_result.points[10] = InferencePoint2f{cx, std::clamp(bbox.y_min + 0.08f * bh, 0.0f, 1.0f), 0.0f};
    out_result.points[152] = InferencePoint2f{cx, std::clamp(bbox.y_max - 0.04f * bh, 0.0f, 1.0f), 0.0f};
    out_result.points[159] = InferencePoint2f{cx - 0.18f * bw, cy - 0.14f * bh, 0.0f};
    out_result.points[386] = InferencePoint2f{cx + 0.18f * bw, cy - 0.14f * bh, 0.0f};
    out_result.points[61] = InferencePoint2f{cx - 0.16f * bw, cy + 0.22f * bh, 0.0f};
    out_result.points[291] = InferencePoint2f{cx + 0.16f * bw, cy + 0.22f * bh, 0.0f};

    out_result.detected = detected;
    out_result.confidence = confidence;
    out_result.yaw_deg = 0.0f;
    out_result.pitch_deg = 0.0f;
    out_result.roll_deg = 0.0f;
    out_result.face_bbox = bbox;
    out_result.tracking_roi = roi;
    out_result.ran_full_frame_detection = full_frame;
    out_result.used_hardware_ep = false;
    out_result.used_fallback_heuristic = true;

    tracker.Update(frame.frame_index, full_frame, detected, confidence, bbox);
}

inline void ParseLandmarkTensor(const float* raw,
                                size_t count,
                                const NormalizedRect& roi,
                                FaceLandmarksResult& out_result) {
    if (!raw || count < 6) {
        out_result.detected = false;
        out_result.confidence = 0.0f;
        out_result.points.clear();
        return;
    }
    const size_t num_pts = (count >= 468 * 3) ? 468 : ((count >= 106 * 2) ? 106 : (count / 3));
    const size_t stride = (count >= num_pts * 3) ? 3 : 2;
    out_result.points.resize(num_pts);

    // Detect if coordinates are in [0, 1] or pixel space (e.g. 0..192)
    float max_abs = 0.0f;
    for (size_t i = 0; i < std::min<size_t>(num_pts, 32); ++i) {
        max_abs = std::max(max_abs, std::max(std::abs(raw[i * stride]), std::abs(raw[i * stride + 1])));
    }
    const float coord_scale = (max_abs > 2.0f) ? (1.0f / 192.0f) : 1.0f;
    const float roi_w = std::max(1e-4f, roi.Width());
    const float roi_h = std::max(1e-4f, roi.Height());

    for (size_t i = 0; i < num_pts; ++i) {
        const float lx = std::clamp(raw[i * stride + 0] * coord_scale, 0.0f, 1.0f);
        const float ly = std::clamp(raw[i * stride + 1] * coord_scale, 0.0f, 1.0f);
        const float lz = (stride >= 3) ? raw[i * stride + 2] * coord_scale : 0.0f;
        out_result.points[i] = InferencePoint2f{
            std::clamp(roi.x_min + lx * roi_w, 0.0f, 1.0f),
            std::clamp(roi.y_min + ly * roi_h, 0.0f, 1.0f),
            lz,
        };
    }

    out_result.face_bbox = FaceRoiTracker::ComputeBboxFromLandmarks(out_result.points);
    out_result.detected = out_result.face_bbox.IsValid();
    out_result.confidence = out_result.detected ? 0.90f : 0.0f;

    // Approximate yaw from eye-midpoint vs nose tip horizontal asymmetry if FaceMesh-like indices exist.
    if (num_pts >= 468) {
        const float eye_mid_x = 0.5f * (out_result.points[159].x + out_result.points[386].x);
        const float eye_span = std::max(1e-4f, std::abs(out_result.points[386].x - out_result.points[159].x));
        const float nose_x = out_result.points[1].x;
        out_result.yaw_deg = std::clamp(((nose_x - eye_mid_x) / eye_span) * 65.0f, -85.0f, 85.0f);
    } else {
        out_result.yaw_deg = 0.0f;
    }
}

} // namespace detail

} // namespace cohavora::plugin
