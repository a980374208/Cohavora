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

enum class InferenceActivationMode : uint32_t {
    Inactive = 0,
    PackDownloading = 1,
    RealModel = 2,
    PlatformVision = 3,
    HeuristicFallback = 4,
    Faulted = 5,
};

inline const char* InferenceActivationModeToString(InferenceActivationMode mode) noexcept {
    switch (mode) {
        case InferenceActivationMode::Inactive: return "inactive";
        case InferenceActivationMode::PackDownloading: return "pack_downloading";
        case InferenceActivationMode::RealModel: return "real_model";
        case InferenceActivationMode::PlatformVision: return "platform_vision";
        case InferenceActivationMode::HeuristicFallback: return "heuristic_fallback";
        case InferenceActivationMode::Faulted: return "faulted";
    }
    return "inactive";
}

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
    uint32_t landmark_input_size = 256; // MediaPipe FaceLandmarker V2 default (256x256, 478 pts); adapts to 192 if model requires
    uint32_t max_threads = 2;
    uint32_t max_faces = 2;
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
    bool segmentation_zero_to_one = true;
    uint32_t segmentation_bottom_replicate_pad = 0;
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

struct OrientedFaceRoi {
    float cx = 0.5f;
    float cy = 0.5f;
    float width = 1.0f;   // Normalized square-equivalent width in image coords
    float height = 1.0f;  // Normalized square-equivalent height in image coords
    float roll_rad = 0.0f;
    bool valid = false;

    [[nodiscard]] NormalizedRect ToAxisAlignedRect() const noexcept {
        if (!valid || width <= 1e-4f || height <= 1e-4f) {
            return NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f};
        }
        return NormalizedRect{
            std::clamp(cx - 0.5f * width, 0.0f, 1.0f),
            std::clamp(cy - 0.5f * height, 0.0f, 1.0f),
            std::clamp(cx + 0.5f * width, 0.0f, 1.0f),
            std::clamp(cy + 0.5f * height, 0.0f, 1.0f),
        };
    }

    static OrientedFaceRoi FromRect(const NormalizedRect& r, float roll = 0.0f) noexcept {
        OrientedFaceRoi out;
        if (!r.IsValid()) {
            return out;
        }
        out.cx = 0.5f * (r.x_min + r.x_max);
        out.cy = 0.5f * (r.y_min + r.y_max);
        out.width = r.Width();
        out.height = r.Height();
        out.roll_rad = std::isfinite(roll) ? roll : 0.0f;
        out.valid = true;
        return out;
    }
};

struct BlazeFaceDetection {
    NormalizedRect bbox{};
    std::array<InferencePoint2f, 6> keypoints{}; // right_eye, left_eye, nose, mouth, right_ear, left_ear
    float score = 0.0f;
    float roll_rad = 0.0f;
    OrientedFaceRoi aligned_roi{};
};

struct SingleFaceLandmarks {
    bool detected = false;
    float confidence = 0.0f;
    float yaw_deg = 0.0f;
    float pitch_deg = 0.0f;
    float roll_deg = 0.0f;
    uint64_t face_id = 0;
    NormalizedRect face_bbox{};
    OrientedFaceRoi tracking_roi{};
    std::vector<InferencePoint2f> points;

    void ReleaseStorage() noexcept {
        detected = false;
        confidence = 0.0f;
        yaw_deg = 0.0f;
        pitch_deg = 0.0f;
        roll_deg = 0.0f;
        face_id = 0;
        tracking_roi = {};
        std::vector<InferencePoint2f>{}.swap(points);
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
    std::array<SingleFaceLandmarks, 2> faces{};
    uint32_t face_count = 0;
    uint64_t inference_time_us = 0;
    bool ran_full_frame_detection = false;
    bool used_hardware_ep = false;
    bool used_fallback_heuristic = false;

    void SyncPrimaryFromFaces() noexcept {
        if (face_count > 0 && faces[0].detected && !faces[0].points.empty()) {
            detected = true;
            confidence = faces[0].confidence;
            yaw_deg = faces[0].yaw_deg;
            pitch_deg = faces[0].pitch_deg;
            roll_deg = faces[0].roll_deg;
            face_bbox = faces[0].face_bbox;
            tracking_roi = faces[0].tracking_roi.ToAxisAlignedRect();
            points = faces[0].points;
        } else {
            detected = false;
            confidence = 0.0f;
            face_count = 0;
            points.clear();
        }
    }

    void ReleaseStorage() noexcept {
        detected = false;
        confidence = 0.0f;
        yaw_deg = 0.0f;
        pitch_deg = 0.0f;
        roll_deg = 0.0f;
        face_count = 0;
        std::vector<InferencePoint2f>{}.swap(points);
        for (auto& f : faces) {
            f.ReleaseStorage();
        }
    }
};

struct InferenceBackendInfo {
    InferenceBackendKind backend_kind = InferenceBackendKind::Unknown;
    InferenceActivationMode activation_mode = InferenceActivationMode::Inactive;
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

    [[nodiscard]] OrientedFaceRoi CurrentOrientedRoi(uint64_t frame_index, uint32_t slot = 0) const noexcept {
        if (ShouldRunFullFrame(frame_index) || slot >= tracked_count_ || !tracked_rois_[slot].valid) {
            return OrientedFaceRoi{0.5f, 0.5f, 1.0f, 1.0f, 0.0f, true};
        }
        return tracked_rois_[slot];
    }

    [[nodiscard]] uint32_t TrackedFaceCount() const noexcept {
        return has_state_ ? tracked_count_ : 0u;
    }

    void UpdateMultiFace(uint64_t frame_index,
                         bool ran_full_frame,
                         const std::array<OrientedFaceRoi, 2>& rois,
                         const std::array<float, 2>& confidences,
                         uint32_t count) noexcept {
        if (count == 0) {
            Reset();
            return;
        }
        uint32_t valid_n = 0;
        float min_conf = 1.0f;
        for (uint32_t i = 0; i < std::min<uint32_t>(count, 2u); ++i) {
            if (rois[i].valid && confidences[i] >= confidence_threshold_) {
                tracked_rois_[valid_n] = rois[i];
                min_conf = std::min(min_conf, confidences[i]);
                ++valid_n;
            }
        }
        if (valid_n == 0) {
            Reset();
            return;
        }
        tracked_count_ = valid_n;
        has_state_ = true;
        if (ran_full_frame) {
            last_full_detect_frame_ = frame_index;
        }
        last_confidence_ = min_conf;
        last_bbox_ = ClampRect(tracked_rois_[0].ToAxisAlignedRect());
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
    std::array<OrientedFaceRoi, 2> tracked_rois_{};
    uint32_t tracked_count_ = 0;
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
    if (frame.width == 0 || frame.height == 0 || dst_width == 0 || dst_height == 0) {
        std::fill(out_tensor.begin(), out_tensor.end(), zero_to_one ? 0.0f : -1.0f);
        return;
    }
    const NormalizedRect r = FaceRoiTracker::ClampRect(roi);
    const float roi_w = std::max(1e-4f, r.Width());
    const float roi_h = std::max(1e-4f, r.Height());
    const float scale = zero_to_one ? (1.0f / 255.0f) : (1.0f / 127.5f);
    const float bias = zero_to_one ? 0.0f : -1.0f;
    const float fw = static_cast<float>(frame.width);
    const float fh = static_cast<float>(frame.height);
    const uint32_t max_x = frame.width > 0 ? frame.width - 1u : 0u;
    const uint32_t max_y = frame.height > 0 ? frame.height - 1u : 0u;

    for (uint32_t dy = 0; dy < dst_height; ++dy) {
        const float v = r.y_min + ((static_cast<float>(dy) + 0.5f) / static_cast<float>(dst_height)) * roi_h;
        const float fy = std::clamp(v * fh - 0.5f, 0.0f, static_cast<float>(max_y));
        const uint32_t sy0 = static_cast<uint32_t>(fy);
        const uint32_t sy1 = std::min(sy0 + 1u, max_y);
        const float wy = fy - static_cast<float>(sy0);
        for (uint32_t dx = 0; dx < dst_width; ++dx) {
            const float u = r.x_min + ((static_cast<float>(dx) + 0.5f) / static_cast<float>(dst_width)) * roi_w;
            const float fx = std::clamp(u * fw - 0.5f, 0.0f, static_cast<float>(max_x));
            const uint32_t sx0 = static_cast<uint32_t>(fx);
            const uint32_t sx1 = std::min(sx0 + 1u, max_x);
            const float wx = fx - static_cast<float>(sx0);
            uint8_t r00 = 0, g00 = 0, b00 = 0, r10 = 0, g10 = 0, b10 = 0;
            uint8_t r01 = 0, g01 = 0, b01 = 0, r11 = 0, g11 = 0, b11 = 0;
            SampleRgbAt(frame, sx0, sy0, r00, g00, b00);
            SampleRgbAt(frame, sx1, sy0, r10, g10, b10);
            SampleRgbAt(frame, sx0, sy1, r01, g01, b01);
            SampleRgbAt(frame, sx1, sy1, r11, g11, b11);
            const float w00 = (1.0f - wx) * (1.0f - wy);
            const float w10 = wx * (1.0f - wy);
            const float w01 = (1.0f - wx) * wy;
            const float w11 = wx * wy;
            const float cr = r00 * w00 + r10 * w10 + r01 * w01 + r11 * w11;
            const float cg = g00 * w00 + g10 * w10 + g01 * w01 + g11 * w11;
            const float cb = b00 * w00 + b10 * w10 + b01 * w01 + b11 * w11;
            const float fr = cr * scale + bias;
            const float fg = cg * scale + bias;
            const float fb = cb * scale + bias;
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

struct LetterboxTransform {
    float pad_x = 0.0f; // normalized padding on each horizontal side in [0, 0.5)
    float pad_y = 0.0f; // normalized padding on each vertical side in [0, 0.5)
    float scale_x = 1.0f; // fraction of target width occupied by image
    float scale_y = 1.0f; // fraction of target height occupied by image
    uint32_t bottom_replicate_pad = 0; // replicated bottom rows (excluded on un-letterbox)
};

inline constexpr float kSegmentationMaxAspectStretch = 1.75f;

struct SegmentationPostProcessScratch {
    std::vector<uint8_t> raw_mask;
    std::vector<uint16_t> cc_labels;
    std::vector<uint16_t> cc_parent;
    std::vector<uint32_t> cc_area;
    std::vector<uint8_t> cc_keep;
    std::vector<uint8_t> cc_suppressed;
    std::vector<uint8_t> cc_suppressed_next;

    void Release() noexcept {
        std::vector<uint8_t>{}.swap(raw_mask);
        std::vector<uint16_t>{}.swap(cc_labels);
        std::vector<uint16_t>{}.swap(cc_parent);
        std::vector<uint32_t>{}.swap(cc_area);
        std::vector<uint8_t>{}.swap(cc_keep);
        std::vector<uint8_t>{}.swap(cc_suppressed);
        std::vector<uint8_t>{}.swap(cc_suppressed_next);
    }
};

inline bool IsIdentityLetterbox(const LetterboxTransform& xf) noexcept {
    return xf.bottom_replicate_pad == 0u &&
           xf.pad_x <= 1e-4f && xf.pad_y <= 1e-4f &&
           xf.scale_x >= 0.9999f && xf.scale_y >= 0.9999f;
}

inline LetterboxTransform ComputeSegmentationLetterbox(
    uint32_t src_w,
    uint32_t src_h,
    uint32_t dst_w,
    uint32_t dst_h,
    float max_aspect_stretch = kSegmentationMaxAspectStretch,
    uint32_t bottom_replicate_pad = 0u) noexcept {
    LetterboxTransform xform{};
    if (src_w == 0 || src_h == 0 || dst_w == 0 || dst_h == 0) {
        return xform;
    }
    const bool use_bottom_pad =
        (bottom_replicate_pad > 0u && dst_h > bottom_replicate_pad + 16u);
    const uint32_t eff_h = use_bottom_pad ? (dst_h - bottom_replicate_pad) : dst_h;
    const float eff_scale_y = static_cast<float>(eff_h) / static_cast<float>(dst_h);
    xform.bottom_replicate_pad = use_bottom_pad ? bottom_replicate_pad : 0u;
    xform.scale_x = 1.0f;
    xform.pad_x = 0.0f;
    xform.scale_y = eff_scale_y;
    xform.pad_y = 0.0f;

    const float max_s = std::max(1.0f, max_aspect_stretch);
    const float src_aspect = static_cast<float>(src_w) / static_cast<float>(src_h);
    const float dst_aspect = static_cast<float>(dst_w) / static_cast<float>(eff_h);
    if (src_aspect * max_s < dst_aspect) {
        const float active_wf = static_cast<float>(eff_h) * src_aspect * max_s;
        const uint32_t active_w = std::clamp<uint32_t>(
            static_cast<uint32_t>(std::max<long>(1L, std::lround(active_wf))),
            std::min<uint32_t>(16u, dst_w), dst_w);
        if (active_w < dst_w) {
            xform.scale_x = static_cast<float>(active_w) / static_cast<float>(dst_w);
            xform.pad_x = 0.5f * (1.0f - xform.scale_x);
            xform.scale_y = eff_scale_y;
            xform.pad_y = 0.0f;
        }
    } else if (src_aspect > dst_aspect * max_s) {
        const float active_hf = static_cast<float>(dst_w) * max_s / std::max(1e-5f, src_aspect);
        const uint32_t active_h = std::clamp<uint32_t>(
            static_cast<uint32_t>(std::max<long>(1L, std::lround(active_hf))),
            std::min<uint32_t>(16u, eff_h), eff_h);
        if (active_h < eff_h) {
            xform.scale_y = static_cast<float>(active_h) / static_cast<float>(dst_h);
            xform.pad_y = 0.5f * (eff_scale_y - xform.scale_y);
            xform.scale_x = 1.0f;
            xform.pad_x = 0.0f;
        }
    }
    return xform;
}

inline void LetterboxResizeNormalizeRgbFloatWithTransform(
    const InferenceFrameView& frame,
    uint32_t dst_width,
    uint32_t dst_height,
    TensorLayout layout,
    bool zero_to_one,
    const LetterboxTransform& xform,
    std::vector<float>& out_tensor) {
    const size_t plane = size_t{dst_width} * dst_height;
    out_tensor.assign(plane * 3, zero_to_one ? 0.0f : -1.0f);
    if (frame.width == 0 || frame.height == 0 || dst_width == 0 || dst_height == 0) {
        return;
    }
    const float scale = zero_to_one ? (1.0f / 255.0f) : (1.0f / 127.5f);
    const float bias = zero_to_one ? 0.0f : -1.0f;
    const float fw = static_cast<float>(frame.width);
    const float fh = static_cast<float>(frame.height);
    const uint32_t max_x = frame.width - 1u;
    const uint32_t max_y = frame.height - 1u;
    const uint32_t eff_h =
        (xform.bottom_replicate_pad > 0u && dst_height > xform.bottom_replicate_pad + 16u)
            ? (dst_height - xform.bottom_replicate_pad)
            : dst_height;
    for (uint32_t dy = 0; dy < dst_height; ++dy) {
        const uint32_t sample_dy =
            (xform.bottom_replicate_pad > 0u && dy >= eff_h && xform.pad_y <= 1e-4f)
                ? (eff_h - 1u)
                : dy;
        const float tv = (static_cast<float>(sample_dy) + 0.5f) / static_cast<float>(dst_height);
        const float nv = (tv - xform.pad_y) / std::max(1e-5f, xform.scale_y);
        if (nv < 0.0f || nv > 1.0f) continue;
        const float fy = std::clamp(nv * fh - 0.5f, 0.0f, static_cast<float>(max_y));
        const uint32_t sy0 = static_cast<uint32_t>(fy);
        const uint32_t sy1 = std::min(sy0 + 1u, max_y);
        const float wy = fy - static_cast<float>(sy0);
        for (uint32_t dx = 0; dx < dst_width; ++dx) {
            const float tu = (static_cast<float>(dx) + 0.5f) / static_cast<float>(dst_width);
            const float nu = (tu - xform.pad_x) / std::max(1e-5f, xform.scale_x);
            if (nu < 0.0f || nu > 1.0f) continue;
            const float fx = std::clamp(nu * fw - 0.5f, 0.0f, static_cast<float>(max_x));
            const uint32_t sx0 = static_cast<uint32_t>(fx);
            const uint32_t sx1 = std::min(sx0 + 1u, max_x);
            const float wx = fx - static_cast<float>(sx0);
            uint8_t r00 = 0, g00 = 0, b00 = 0, r10 = 0, g10 = 0, b10 = 0;
            uint8_t r01 = 0, g01 = 0, b01 = 0, r11 = 0, g11 = 0, b11 = 0;
            SampleRgbAt(frame, sx0, sy0, r00, g00, b00);
            SampleRgbAt(frame, sx1, sy0, r10, g10, b10);
            SampleRgbAt(frame, sx0, sy1, r01, g01, b01);
            SampleRgbAt(frame, sx1, sy1, r11, g11, b11);
            const float w00 = (1.0f - wx) * (1.0f - wy);
            const float w10 = wx * (1.0f - wy);
            const float w01 = (1.0f - wx) * wy;
            const float w11 = wx * wy;
            const float fr = (r00 * w00 + r10 * w10 + r01 * w01 + r11 * w11) * scale + bias;
            const float fg = (g00 * w00 + g10 * w10 + g01 * w01 + g11 * w11) * scale + bias;
            const float fb = (b00 * w00 + b10 * w10 + b01 * w01 + b11 * w11) * scale + bias;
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

inline LetterboxTransform LetterboxResizeNormalizeRgbFloat(
    const InferenceFrameView& frame,
    uint32_t dst_width,
    uint32_t dst_height,
    TensorLayout layout,
    bool zero_to_one,
    std::vector<float>& out_tensor) {
    LetterboxTransform xform{};
    if (frame.width == 0 || frame.height == 0 || dst_width == 0 || dst_height == 0) {
        out_tensor.assign(size_t{dst_width} * dst_height * 3, zero_to_one ? 0.0f : -1.0f);
        return xform;
    }
    const float src_aspect = static_cast<float>(frame.width) / static_cast<float>(frame.height);
    const float dst_aspect = static_cast<float>(dst_width) / static_cast<float>(dst_height);
    if (src_aspect > dst_aspect) {
        xform.scale_x = 1.0f;
        xform.scale_y = dst_aspect / src_aspect;
        xform.pad_y = 0.5f * (1.0f - xform.scale_y);
    } else if (src_aspect < dst_aspect) {
        xform.scale_y = 1.0f;
        xform.scale_x = src_aspect / dst_aspect;
        xform.pad_x = 0.5f * (1.0f - xform.scale_x);
    }
    LetterboxResizeNormalizeRgbFloatWithTransform(
        frame, dst_width, dst_height, layout, zero_to_one, xform, out_tensor);
    return xform;
}

inline void LetterboxResizeRgbU8WithTransform(
    const InferenceFrameView& frame,
    uint32_t dst_width,
    uint32_t dst_height,
    TensorLayout layout,
    const LetterboxTransform& xform,
    std::vector<uint8_t>& out_tensor) {
    const size_t plane = size_t{dst_width} * dst_height;
    out_tensor.assign(plane * 3, 0u);
    if (frame.width == 0 || frame.height == 0 || dst_width == 0 || dst_height == 0) {
        return;
    }
    const float fw = static_cast<float>(frame.width);
    const float fh = static_cast<float>(frame.height);
    const uint32_t max_x = frame.width - 1u;
    const uint32_t max_y = frame.height - 1u;
    const uint32_t eff_h =
        (xform.bottom_replicate_pad > 0u && dst_height > xform.bottom_replicate_pad + 16u)
            ? (dst_height - xform.bottom_replicate_pad)
            : dst_height;
    for (uint32_t dy = 0; dy < dst_height; ++dy) {
        const uint32_t sample_dy =
            (xform.bottom_replicate_pad > 0u && dy >= eff_h && xform.pad_y <= 1e-4f)
                ? (eff_h - 1u)
                : dy;
        const float tv = (static_cast<float>(sample_dy) + 0.5f) / static_cast<float>(dst_height);
        const float nv = (tv - xform.pad_y) / std::max(1e-5f, xform.scale_y);
        if (nv < 0.0f || nv > 1.0f) continue;
        const float fy = std::clamp(nv * fh - 0.5f, 0.0f, static_cast<float>(max_y));
        const uint32_t sy0 = static_cast<uint32_t>(fy);
        const uint32_t sy1 = std::min(sy0 + 1u, max_y);
        const float wy = fy - static_cast<float>(sy0);
        for (uint32_t dx = 0; dx < dst_width; ++dx) {
            const float tu = (static_cast<float>(dx) + 0.5f) / static_cast<float>(dst_width);
            const float nu = (tu - xform.pad_x) / std::max(1e-5f, xform.scale_x);
            if (nu < 0.0f || nu > 1.0f) continue;
            const float fx = std::clamp(nu * fw - 0.5f, 0.0f, static_cast<float>(max_x));
            const uint32_t sx0 = static_cast<uint32_t>(fx);
            const uint32_t sx1 = std::min(sx0 + 1u, max_x);
            const float wx = fx - static_cast<float>(sx0);
            uint8_t r00 = 0, g00 = 0, b00 = 0, r10 = 0, g10 = 0, b10 = 0;
            uint8_t r01 = 0, g01 = 0, b01 = 0, r11 = 0, g11 = 0, b11 = 0;
            SampleRgbAt(frame, sx0, sy0, r00, g00, b00);
            SampleRgbAt(frame, sx1, sy0, r10, g10, b10);
            SampleRgbAt(frame, sx0, sy1, r01, g01, b01);
            SampleRgbAt(frame, sx1, sy1, r11, g11, b11);
            const float w00 = (1.0f - wx) * (1.0f - wy);
            const float w10 = wx * (1.0f - wy);
            const float w01 = (1.0f - wx) * wy;
            const float w11 = wx * wy;
            const uint8_t cr = static_cast<uint8_t>(std::clamp(std::lround(r00 * w00 + r10 * w10 + r01 * w01 + r11 * w11), 0L, 255L));
            const uint8_t cg = static_cast<uint8_t>(std::clamp(std::lround(g00 * w00 + g10 * w10 + g01 * w01 + g11 * w11), 0L, 255L));
            const uint8_t cb = static_cast<uint8_t>(std::clamp(std::lround(b00 * w00 + b10 * w10 + b01 * w01 + b11 * w11), 0L, 255L));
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

    bool two_ch_already_prob = false;
    if (channels >= 2 && pixels > 0) {
        two_ch_already_prob = true;
        for (size_t i = 0; i < pixels; ++i) {
            const float bg = (layout == TensorLayout::NHWC) ? raw[i * channels + 0] : raw[i];
            const float fg = (layout == TensorLayout::NHWC) ? raw[i * channels + 1] : raw[pixels + i];
            if (!std::isfinite(bg) || !std::isfinite(fg) ||
                bg < -0.01f || bg > 1.01f || fg < -0.01f || fg > 1.01f ||
                std::fabs((bg + fg) - 1.0f) > 0.05f) {
                two_ch_already_prob = false;
                break;
            }
        }
    }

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
            if (two_ch_already_prob) {
                prob = std::clamp(fg, 0.0f, 1.0f);
            } else {
                const float m = std::max(bg, fg);
                const float e_bg = std::exp(std::clamp(bg - m, -20.0f, 0.0f));
                const float e_fg = std::exp(std::clamp(fg - m, -20.0f, 0.0f));
                prob = e_fg / std::max(1e-6f, e_bg + e_fg);
            }
        }
        const uint8_t q = static_cast<uint8_t>(std::clamp(std::lround(prob * 255.0f), 0L, 255L));
        out_result.mask_u8[i] = q;
    }
}

inline void UnletterboxMaskU8(const uint8_t* src,
                              uint32_t width,
                              uint32_t height,
                              const LetterboxTransform& xform,
                              std::vector<uint8_t>& dst) {
    const size_t pixels = size_t{width} * height;
    dst.resize(pixels);
    if (!src || width == 0 || height == 0) {
        return;
    }
    const float wf = static_cast<float>(width);
    const float hf = static_cast<float>(height);
    const int32_t max_xi = static_cast<int32_t>(width - 1u);
    const int32_t max_yi = static_cast<int32_t>(height - 1u);
    // Clamp strictly inside active pixel centers so zero-padded borders never bleed inward.
    int32_t active_x0 = std::clamp<int32_t>(
        static_cast<int32_t>(std::ceil(xform.pad_x * wf - 0.5f + 1e-3f)), 0, max_xi);
    int32_t active_x1 = std::clamp<int32_t>(
        static_cast<int32_t>(std::floor((xform.pad_x + xform.scale_x) * wf - 0.5f - 1e-3f)),
        active_x0, max_xi);
    int32_t active_y0 = std::clamp<int32_t>(
        static_cast<int32_t>(std::ceil(xform.pad_y * hf - 0.5f + 1e-3f)), 0, max_yi);
    int32_t active_y1 = std::clamp<int32_t>(
        static_cast<int32_t>(std::floor((xform.pad_y + xform.scale_y) * hf - 0.5f - 1e-3f)),
        active_y0, max_yi);
    const float min_xf = static_cast<float>(active_x0);
    const float max_xf = static_cast<float>(active_x1);
    const float min_yf = static_cast<float>(active_y0);
    const float max_yf = static_cast<float>(active_y1);

    for (uint32_t dy = 0; dy < height; ++dy) {
        const float nv = (static_cast<float>(dy) + 0.5f) / hf;
        const float fy = std::clamp((xform.pad_y + nv * xform.scale_y) * hf - 0.5f, min_yf, max_yf);
        const uint32_t sy0 = static_cast<uint32_t>(fy);
        const uint32_t sy1 = std::min(sy0 + 1u, static_cast<uint32_t>(active_y1));
        const float wy = fy - static_cast<float>(sy0);
        const uint8_t* row0 = src + size_t{sy0} * width;
        const uint8_t* row1 = src + size_t{sy1} * width;
        uint8_t* out_row = dst.data() + size_t{dy} * width;
        for (uint32_t dx = 0; dx < width; ++dx) {
            const float nu = (static_cast<float>(dx) + 0.5f) / wf;
            const float fx = std::clamp((xform.pad_x + nu * xform.scale_x) * wf - 0.5f, min_xf, max_xf);
            const uint32_t sx0 = static_cast<uint32_t>(fx);
            const uint32_t sx1 = std::min(sx0 + 1u, static_cast<uint32_t>(active_x1));
            const float wx = fx - static_cast<float>(sx0);
            const float top = static_cast<float>(row0[sx0]) * (1.0f - wx) + static_cast<float>(row0[sx1]) * wx;
            const float bot = static_cast<float>(row1[sx0]) * (1.0f - wx) + static_cast<float>(row1[sx1]) * wx;
            const float val = top * (1.0f - wy) + bot * wy;
            out_row[dx] = static_cast<uint8_t>(std::clamp(std::lround(val), 0L, 255L));
        }
    }
}

inline void PruneIsolatedSegmentationComponents(uint8_t* mask_u8,
                                                 uint32_t width,
                                                 uint32_t height,
                                                 SegmentationPostProcessScratch& scratch,
                                                 uint8_t fg_threshold = 82u,
                                                 float min_rel_ratio = 0.06f,
                                                 float min_abs_ratio = 0.012f) {
    if (!mask_u8 || width == 0 || height == 0) {
        return;
    }
    const size_t pixels = size_t{width} * height;
    scratch.cc_labels.assign(pixels, 0u);
    scratch.cc_parent.clear();
    scratch.cc_parent.push_back(0u);
    constexpr uint16_t kMaxTempLabels = 65000u;

    auto find_root = [&](uint16_t x) noexcept {
        while (scratch.cc_parent[x] != x) {
            scratch.cc_parent[x] = scratch.cc_parent[scratch.cc_parent[x]];
            x = scratch.cc_parent[x];
        }
        return x;
    };
    auto union_labels = [&](uint16_t a, uint16_t b) noexcept -> uint16_t {
        a = find_root(a);
        b = find_root(b);
        if (a == b) return a;
        if (a < b) {
            scratch.cc_parent[b] = a;
            return a;
        }
        scratch.cc_parent[a] = b;
        return b;
    };

    // Pass 1: 8-connected two-pass Union-Find labeling.
    for (uint32_t y = 0; y < height; ++y) {
        const size_t row_off = size_t{y} * width;
        for (uint32_t x = 0; x < width; ++x) {
            const size_t idx = row_off + x;
            if (mask_u8[idx] < fg_threshold) {
                continue;
            }
            uint16_t best = 0u;
            auto consider = [&](uint16_t lbl) noexcept {
                if (lbl == 0u) return;
                best = (best == 0u) ? find_root(lbl) : union_labels(best, lbl);
            };
            if (y > 0) {
                const size_t prev_row = row_off - width;
                if (x > 0) consider(scratch.cc_labels[prev_row + x - 1u]);
                consider(scratch.cc_labels[prev_row + x]);
                if (x + 1u < width) consider(scratch.cc_labels[prev_row + x + 1u]);
            }
            if (x > 0) consider(scratch.cc_labels[idx - 1u]);

            if (best == 0u) {
                if (scratch.cc_parent.size() >= kMaxTempLabels) {
                    return;
                }
                best = static_cast<uint16_t>(scratch.cc_parent.size());
                scratch.cc_parent.push_back(best);
            }
            scratch.cc_labels[idx] = best;
        }
    }

    const size_t num_labels = scratch.cc_parent.size();
    if (num_labels <= 1u) {
        return;
    }

    // Pass 2: compress roots and measure areas.
    scratch.cc_area.assign(num_labels, 0u);
    uint32_t max_area = 0u;
    for (size_t i = 0; i < pixels; ++i) {
        const uint16_t raw_lbl = scratch.cc_labels[i];
        if (raw_lbl == 0u) continue;
        const uint16_t root = find_root(raw_lbl);
        scratch.cc_labels[i] = root;
        const uint32_t a = ++scratch.cc_area[root];
        if (a > max_area) {
            max_area = a;
        }
    }
    if (max_area == 0u) {
        return;
    }

    const uint32_t min_keep = std::max(
        static_cast<uint32_t>(static_cast<double>(pixels) * static_cast<double>(min_abs_ratio)),
        static_cast<uint32_t>(static_cast<double>(max_area) * static_cast<double>(min_rel_ratio)));
    scratch.cc_keep.assign(num_labels, 0u);
    bool any_removed = false;
    for (size_t lbl = 1u; lbl < num_labels; ++lbl) {
        const uint32_t a = scratch.cc_area[lbl];
        if (a == 0u) continue;
        if (a == max_area || a >= min_keep) {
            scratch.cc_keep[lbl] = 1u;
        } else {
            any_removed = true;
        }
    }
    if (!any_removed) {
        return;
    }

    // Repurpose cc_labels[i] to binary 1 (kept core) / 0 (background or soft fringe),
    // and track the tight bounding box of suppressed pixels for bounded soft-fringe cleanup.
    scratch.cc_suppressed.assign(pixels, 0u);
    uint32_t min_x = width;
    uint32_t max_x = 0u;
    uint32_t min_y = height;
    uint32_t max_y = 0u;
    bool has_suppressed = false;
    for (uint32_t y = 0u; y < height; ++y) {
        const size_t row_off = size_t{y} * width;
        for (uint32_t x = 0u; x < width; ++x) {
            const size_t i = row_off + x;
            const uint16_t root = scratch.cc_labels[i];
            if (root == 0u) continue;
            if (scratch.cc_keep[root] != 0u) {
                scratch.cc_labels[i] = 1u;
            } else {
                scratch.cc_labels[i] = 0u;
                scratch.cc_suppressed[i] = 1u;
                mask_u8[i] = 0u;
                if (x < min_x) min_x = x;
                if (x > max_x) max_x = x;
                if (y < min_y) min_y = y;
                if (y > max_y) max_y = y;
                has_suppressed = true;
            }
        }
    }
    if (!has_suppressed) {
        return;
    }

    // Expand suppressed bounding box by 2 px so both 1-px rings of the 2-pass 3x3 scan are covered.
    const uint32_t roi_x0 = (min_x >= 2u) ? (min_x - 2u) : 0u;
    const uint32_t roi_x1 = ((width - 1u) - max_x > 2u) ? (max_x + 2u) : (width - 1u);
    const uint32_t roi_y0 = (min_y >= 2u) ? (min_y - 2u) : 0u;
    const uint32_t roi_y1 = ((height - 1u) - max_y > 2u) ? (max_y + 2u) : (height - 1u);

    // Clean up 2 rings of soft fringe pixels around removed islands without touching kept cores.
    scratch.cc_suppressed_next.resize(pixels);
    for (int pass = 0; pass < 2; ++pass) {
        bool any_fringe = false;
        for (uint32_t y = roi_y0; y <= roi_y1; ++y) {
            const uint32_t y0 = (y > 0u) ? (y - 1u) : 0u;
            const uint32_t y1 = std::min(y + 1u, height - 1u);
            const size_t row_off = size_t{y} * width;
            for (uint32_t x = roi_x0; x <= roi_x1; ++x) {
                const size_t idx = row_off + x;
                scratch.cc_suppressed_next[idx] = 0u;
                if (mask_u8[idx] == 0u || scratch.cc_labels[idx] != 0u) {
                    continue;
                }
                const uint32_t x0 = (x > 0u) ? (x - 1u) : 0u;
                const uint32_t x1 = std::min(x + 1u, width - 1u);
                bool touches_kept = false;
                bool touches_suppressed = false;
                for (uint32_t ny = y0; ny <= y1 && !touches_kept; ++ny) {
                    const size_t n_row = size_t{ny} * width;
                    for (uint32_t nx = x0; nx <= x1; ++nx) {
                        const size_t n_idx = n_row + nx;
                        if (scratch.cc_labels[n_idx] != 0u) {
                            touches_kept = true;
                            break;
                        }
                        if (scratch.cc_suppressed[n_idx] != 0u) {
                            touches_suppressed = true;
                        }
                    }
                }
                if (!touches_kept && touches_suppressed) {
                    mask_u8[idx] = 0u;
                    scratch.cc_suppressed_next[idx] = 1u;
                    any_fringe = true;
                }
            }
        }
        if (!any_fringe) {
            break;
        }
        for (uint32_t y = roi_y0; y <= roi_y1; ++y) {
            const size_t row_off = size_t{y} * width;
            for (uint32_t x = roi_x0; x <= roi_x1; ++x) {
                const size_t idx = row_off + x;
                if (scratch.cc_suppressed_next[idx] != 0u) {
                    scratch.cc_suppressed[idx] = 1u;
                }
            }
        }
    }
}

inline void FinalizeSegmentationMaskOutput(const float* raw,
                                           uint32_t width,
                                           uint32_t height,
                                           uint32_t channels,
                                           TensorLayout layout,
                                           const LetterboxTransform& xform,
                                           SegmentationPostProcessScratch& scratch,
                                           SegmentationResult& out_result) {
    ConvertMaskOutputToU8(raw, width, height, channels, layout, out_result);
    if (!IsIdentityLetterbox(xform)) {
        scratch.raw_mask.swap(out_result.mask_u8);
        UnletterboxMaskU8(scratch.raw_mask.data(), width, height, xform, out_result.mask_u8);
    }
    PruneIsolatedSegmentationComponents(out_result.mask_u8.data(), width, height, scratch);
    const size_t pixels = out_result.mask_u8.size();
    uint64_t sum_fg_u8 = 0u;
    const uint8_t* mask_ptr = out_result.mask_u8.data();
    for (size_t i = 0; i < pixels; ++i) {
        sum_fg_u8 += static_cast<uint64_t>(mask_ptr[i]);
    }
    out_result.mean_foreground_ratio =
        pixels > 0
            ? static_cast<float>(static_cast<double>(sum_fg_u8) / (static_cast<double>(pixels) * 255.0))
            : 0.0f;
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
    const float roi_w = std::max(1e-4f, roi.Width());
    const float roi_h = std::max(1e-4f, roi.Height());

    struct SkinSample {
        float nx = 0.0f;
        float ny = 0.0f;
        float w = 0.0f;
    };
    std::array<SkinSample, kGridW * kGridH> samples{};
    size_t sample_count = 0;
    float sum_x = 0.0f;
    float sum_y = 0.0f;
    float weight_sum = 0.0f;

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
                const float dx_c = nx - 0.5f;
                const float dy_c = ny - 0.45f;
                const float w = 1.0f / (1.0f + 2.5f * (dx_c * dx_c + dy_c * dy_c));
                samples[sample_count++] = SkinSample{nx, ny, w};
                sum_x += nx * w;
                sum_y += ny * w;
                weight_sum += w;
            }
        }
    }

    NormalizedRect bbox{0.34f, 0.20f, 0.66f, 0.72f};
    float confidence = 0.60f;
    bool detected = true;
    if (sample_count >= 24u && weight_sum > 1e-4f) {
        const float cx0 = sum_x / weight_sum;
        const float cy0 = sum_y / weight_sum;
        float var_x0 = 0.0f;
        float var_y0 = 0.0f;
        for (size_t i = 0; i < sample_count; ++i) {
            const float dx = samples[i].nx - cx0;
            const float dy = samples[i].ny - cy0;
            var_x0 += samples[i].w * dx * dx;
            var_y0 += samples[i].w * dy * dy;
        }
        const float sx0 = std::sqrt(var_x0 / weight_sum);
        const float sy0 = std::sqrt(var_y0 / weight_sum);
        const float keep_x = std::max(0.10f, 1.8f * sx0);
        const float keep_y = std::max(0.12f, 1.8f * sy0);

        float rsum_x = 0.0f;
        float rsum_y = 0.0f;
        float rw_sum = 0.0f;
        size_t kept_count = 0;
        for (size_t i = 0; i < sample_count; ++i) {
            if (std::fabs(samples[i].nx - cx0) <= keep_x &&
                std::fabs(samples[i].ny - cy0) <= keep_y) {
                rsum_x += samples[i].nx * samples[i].w;
                rsum_y += samples[i].ny * samples[i].w;
                rw_sum += samples[i].w;
                ++kept_count;
            }
        }
        float cx = cx0;
        float cy = cy0;
        float sx = sx0;
        float sy = sy0;
        if (kept_count >= 16u && rw_sum > 1e-4f) {
            cx = rsum_x / rw_sum;
            cy = rsum_y / rw_sum;
            float rvar_x = 0.0f;
            float rvar_y = 0.0f;
            for (size_t i = 0; i < sample_count; ++i) {
                if (std::fabs(samples[i].nx - cx0) <= keep_x &&
                    std::fabs(samples[i].ny - cy0) <= keep_y) {
                    const float dx = samples[i].nx - cx;
                    const float dy = samples[i].ny - cy;
                    rvar_x += samples[i].w * dx * dx;
                    rvar_y += samples[i].w * dy * dy;
                }
            }
            sx = std::sqrt(rvar_x / rw_sum);
            sy = std::sqrt(rvar_y / rw_sum);
        }

        const float aspect = (frame.height > 0)
            ? (static_cast<float>(frame.width) / static_cast<float>(frame.height))
            : (16.0f / 9.0f);
        float bh = std::clamp(3.5f * sy, 0.20f, 0.68f);
        float bw = std::clamp(3.3f * sx, 0.16f, 0.58f);
        bw = std::min(bw, std::max(0.16f, bh * 1.15f / std::max(0.5f, aspect)));
        bbox = FaceRoiTracker::ClampRect(NormalizedRect{
            cx - 0.5f * bw,
            cy - 0.5f * bh,
            cx + 0.5f * bw,
            cy + 0.5f * bh,
        });
        confidence = std::clamp(0.58f + (static_cast<float>(sample_count) / static_cast<float>(kGridW * kGridH)) * 0.40f,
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

    // Populate canonical 468-slot layout with anatomically ordered FaceOval36, eye/brow/lip loops,
    // and key anchors so both FaceReshapeMeshSolver and FaceSemanticMaskGenerator stay coherent in
    // heuristic fallback mode (before signed .chvpack models finish downloading).
    out_result.points.resize(468);
    constexpr float kFallbackTwoPi = 6.28318530718f;
    constexpr float kFallbackHalfPi = 1.57079632679f;
    for (size_t i = 0; i < out_result.points.size(); ++i) {
        const float angle = (static_cast<float>(i) / 468.0f) * kFallbackTwoPi;
        out_result.points[i] = InferencePoint2f{
            std::clamp(cx + std::cos(angle) * bw * 0.25f, 0.0f, 1.0f),
            std::clamp(cy + std::sin(angle) * bh * 0.25f, 0.0f, 1.0f),
            0.0f,
        };
    }
    auto set_pt = [&](uint16_t idx, float dx, float dy) {
        out_result.points[idx] = InferencePoint2f{
            std::clamp(cx + dx * bw, 0.0f, 1.0f),
            std::clamp(cy + dy * bh, 0.0f, 1.0f),
            0.0f,
        };
    };
    static constexpr std::array<uint16_t, 36> kFallbackOval36 = {
        10,  338, 297, 332, 284, 251, 389, 356, 454,
        323, 361, 288, 397, 365, 379, 378, 400, 377,
        152, 148, 176, 149, 150, 136, 172, 58,  132,
        93,  234, 127, 162, 21,  54,  103, 67,  109
    };
    for (size_t k = 0; k < kFallbackOval36.size(); ++k) {
        const float angle = (static_cast<float>(k) / static_cast<float>(kFallbackOval36.size())) * kFallbackTwoPi - kFallbackHalfPi;
        set_pt(kFallbackOval36[k], std::cos(angle) * 0.50f, std::sin(angle) * 0.50f);
    }
    static constexpr std::array<uint16_t, 16> kFallbackLeftEye16 = {
        33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246
    };
    static constexpr std::array<uint16_t, 16> kFallbackRightEye16 = {
        362, 382, 381, 380, 374, 373, 390, 249, 263, 466, 388, 387, 386, 385, 384, 398
    };
    for (size_t k = 0; k < 16u; ++k) {
        const float angle = (static_cast<float>(k) / 16.0f) * kFallbackTwoPi + 3.14159265f;
        set_pt(kFallbackLeftEye16[k], -0.18f + std::cos(angle) * 0.065f, -0.14f + std::sin(angle) * 0.028f);
        set_pt(kFallbackRightEye16[k], 0.18f + std::cos(angle) * 0.065f, -0.14f + std::sin(angle) * 0.028f);
    }
    static constexpr std::array<uint16_t, 10> kFallbackLeftBrow10 = {
        70, 63, 105, 66, 107, 55, 65, 52, 53, 46
    };
    static constexpr std::array<uint16_t, 10> kFallbackRightBrow10 = {
        300, 293, 334, 296, 336, 285, 295, 282, 283, 276
    };
    for (size_t k = 0; k < 10u; ++k) {
        const float angle = (static_cast<float>(k) / 10.0f) * kFallbackTwoPi + 3.14159265f;
        set_pt(kFallbackLeftBrow10[k], -0.18f + std::cos(angle) * 0.085f, -0.24f + std::sin(angle) * 0.020f);
        set_pt(kFallbackRightBrow10[k], 0.18f + std::cos(angle) * 0.085f, -0.24f + std::sin(angle) * 0.020f);
    }
    static constexpr std::array<uint16_t, 20> kFallbackOuterLip20 = {
        61, 185, 40, 39, 37, 0, 267, 269, 270, 409,
        291, 375, 321, 405, 314, 17, 84, 181, 91, 146
    };
    static constexpr std::array<uint16_t, 20> kFallbackInnerLip20 = {
        78, 191, 80, 81, 82, 13, 312, 311, 310, 415,
        308, 324, 318, 402, 317, 14, 87, 178, 88, 95
    };
    for (size_t k = 0; k < 20u; ++k) {
        const float angle = (static_cast<float>(k) / 20.0f) * kFallbackTwoPi + 3.14159265f;
        set_pt(kFallbackOuterLip20[k], std::cos(angle) * 0.14f, 0.24f + std::sin(angle) * 0.038f);
        set_pt(kFallbackInnerLip20[k], std::cos(angle) * 0.10f, 0.24f + std::sin(angle) * 0.008f);
    }
    set_pt(1, 0.0f, 0.04f);
    set_pt(2, 0.0f, 0.08f);
    set_pt(49, -0.07f, 0.08f);
    set_pt(98, -0.085f, 0.065f);
    set_pt(129, -0.095f, 0.055f);
    set_pt(279, 0.07f, 0.08f);
    set_pt(327, 0.085f, 0.065f);
    set_pt(358, 0.095f, 0.055f);
    set_pt(50, -0.22f, 0.08f);
    set_pt(205, -0.18f, 0.14f);
    set_pt(280, 0.22f, 0.08f);
    set_pt(425, 0.18f, 0.14f);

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

inline OrientedFaceRoi ComputeAlignedRoiFromBoxAndRoll(
    const NormalizedRect& bbox,
    float roll_rad,
    uint32_t frame_w,
    uint32_t frame_h,
    float scale_factor = 1.45f) noexcept {
    OrientedFaceRoi roi;
    if (!bbox.IsValid() || frame_w == 0 || frame_h == 0) {
        return roi;
    }
    const float fw = static_cast<float>(frame_w);
    const float fh = static_cast<float>(frame_h);
    const float box_w_px = bbox.Width() * fw;
    const float box_h_px = bbox.Height() * fh;
    const float side_px = std::max(box_w_px, box_h_px) * std::clamp(scale_factor, 1.0f, 2.2f);
    roi.cx = 0.5f * (bbox.x_min + bbox.x_max);
    roi.cy = 0.5f * (bbox.y_min + bbox.y_max);
    roi.width = std::clamp(side_px / fw, 0.05f, 1.5f);
    roi.height = std::clamp(side_px / fh, 0.05f, 1.5f);
    roi.roll_rad = std::isfinite(roll_rad) ? std::clamp(roll_rad, -1.2f, 1.2f) : 0.0f;
    roi.valid = true;
    return roi;
}

inline bool UnletterboxDetection(BlazeFaceDetection& det,
                                 const LetterboxTransform& xf,
                                 uint32_t frame_w,
                                 uint32_t frame_h) noexcept {
    const float sx = std::max(1e-5f, xf.scale_x);
    const float sy = std::max(1e-5f, xf.scale_y);
    const float ux0 = std::clamp((det.bbox.x_min - xf.pad_x) / sx, 0.0f, 1.0f);
    const float uy0 = std::clamp((det.bbox.y_min - xf.pad_y) / sy, 0.0f, 1.0f);
    const float ux1 = std::clamp((det.bbox.x_max - xf.pad_x) / sx, 0.0f, 1.0f);
    const float uy1 = std::clamp((det.bbox.y_max - xf.pad_y) / sy, 0.0f, 1.0f);
    if ((ux1 - ux0) < 0.01f || (uy1 - uy0) < 0.01f) {
        return false;
    }
    det.bbox = FaceRoiTracker::ClampRect(NormalizedRect{ux0, uy0, ux1, uy1});
    for (int k = 0; k < 6; ++k) {
        det.keypoints[k].x = std::clamp((det.keypoints[k].x - xf.pad_x) / sx, 0.0f, 1.0f);
        det.keypoints[k].y = std::clamp((det.keypoints[k].y - xf.pad_y) / sy, 0.0f, 1.0f);
    }
    const float fw = static_cast<float>(std::max<uint32_t>(1u, frame_w));
    const float fh = static_cast<float>(std::max<uint32_t>(1u, frame_h));
    const float edx = (det.keypoints[1].x - det.keypoints[0].x) * fw;
    const float edy = (det.keypoints[1].y - det.keypoints[0].y) * fh;
    det.roll_rad = (std::hypot(edx, edy) > 4.0f) ? std::atan2(edy, edx) : 0.0f;
    det.aligned_roi = ComputeAlignedRoiFromBoxAndRoll(det.bbox, det.roll_rad, frame_w, frame_h, 1.50f);
    return det.aligned_roi.valid;
}

inline OrientedFaceRoi ComputeAlignedRoiFromLandmarks(
    const std::vector<InferencePoint2f>& points,
    uint32_t frame_w,
    uint32_t frame_h,
    float scale_factor = 1.45f) noexcept {
    if (points.empty() || frame_w == 0 || frame_h == 0) {
        return OrientedFaceRoi{};
    }
    const NormalizedRect bbox = FaceRoiTracker::ComputeBboxFromLandmarks(points);
    float roll_rad = 0.0f;
    if (points.size() >= 468u) {
        const float dx = (points[263].x - points[33].x) * static_cast<float>(frame_w);
        const float dy = (points[263].y - points[33].y) * static_cast<float>(frame_h);
        if (std::hypot(dx, dy) > 4.0f) {
            roll_rad = std::atan2(dy, dx);
        }
    }
    return ComputeAlignedRoiFromBoxAndRoll(bbox, roll_rad, frame_w, frame_h, scale_factor);
}

// Bilinear Roll-aligned affine ROI crop & normalization for FaceLandmarker V2 (256x256) or V1 (192x192).
// Maps destination square [0, dst_width) x [0, dst_height) centered at roi.(cx, cy) rotated by roi.roll_rad.
inline void CropRotateNormalizeRgbFloat(const InferenceFrameView& frame,
                                        const OrientedFaceRoi& roi,
                                        uint32_t dst_width,
                                        uint32_t dst_height,
                                        TensorLayout layout,
                                        bool zero_to_one,
                                        std::vector<float>& out_tensor) {
    if (!roi.valid) {
        CropResizeNormalizeRgbFloat(
            frame,
            NormalizedRect{0.0f, 0.0f, 1.0f, 1.0f},
            dst_width, dst_height, layout, zero_to_one, out_tensor);
        return;
    }
    const size_t plane = size_t{dst_width} * dst_height;
    out_tensor.resize(plane * 3u);
    const float fw = static_cast<float>(frame.width);
    const float fh = static_cast<float>(frame.height);
    const float roi_w_px = std::max(4.0f, roi.width * fw);
    const float roi_h_px = std::max(4.0f, roi.height * fh);
    const float cx_px = roi.cx * fw;
    const float cy_px = roi.cy * fh;
    const float cos_r = std::cos(roi.roll_rad);
    const float sin_r = std::sin(roi.roll_rad);
    const float scale = zero_to_one ? (1.0f / 255.0f) : (1.0f / 127.5f);
    const float bias = zero_to_one ? 0.0f : -1.0f;

    for (uint32_t dy = 0; dy < dst_height; ++dy) {
        const float ly = (((static_cast<float>(dy) + 0.5f) / static_cast<float>(dst_height)) - 0.5f) * roi_h_px;
        for (uint32_t dx = 0; dx < dst_width; ++dx) {
            const float lx = (((static_cast<float>(dx) + 0.5f) / static_cast<float>(dst_width)) - 0.5f) * roi_w_px;
            const float sx_f = cx_px + lx * cos_r - ly * sin_r;
            const float sy_f = cy_px + lx * sin_r + ly * cos_r;
            float fr = 0.0f, fg = 0.0f, fb = 0.0f;
            if (sx_f >= 0.0f && sy_f >= 0.0f && sx_f <= fw - 1.0f && sy_f <= fh - 1.0f) {
                const uint32_t x0 = static_cast<uint32_t>(sx_f);
                const uint32_t y0 = static_cast<uint32_t>(sy_f);
                const uint32_t x1 = std::min(frame.width - 1u, x0 + 1u);
                const uint32_t y1 = std::min(frame.height - 1u, y0 + 1u);
                const float tx = sx_f - static_cast<float>(x0);
                const float ty = sy_f - static_cast<float>(y0);
                uint8_t r00 = 0, g00 = 0, b00 = 0, r10 = 0, g10 = 0, b10 = 0;
                uint8_t r01 = 0, g01 = 0, b01 = 0, r11 = 0, g11 = 0, b11 = 0;
                SampleRgbAt(frame, x0, y0, r00, g00, b00);
                SampleRgbAt(frame, x1, y0, r10, g10, b10);
                SampleRgbAt(frame, x0, y1, r01, g01, b01);
                SampleRgbAt(frame, x1, y1, r11, g11, b11);
                const float w00 = (1.0f - tx) * (1.0f - ty);
                const float w10 = tx * (1.0f - ty);
                const float w01 = (1.0f - tx) * ty;
                const float w11 = tx * ty;
                fr = (r00 * w00 + r10 * w10 + r01 * w01 + r11 * w11) * scale + bias;
                fg = (g00 * w00 + g10 * w10 + g01 * w01 + g11 * w11) * scale + bias;
                fb = (b00 * w00 + b10 * w10 + b01 * w01 + b11 * w11) * scale + bias;
            } else {
                const uint32_t cx_i = static_cast<uint32_t>(std::clamp(sx_f, 0.0f, fw - 1.0f));
                const uint32_t cy_i = static_cast<uint32_t>(std::clamp(sy_f, 0.0f, fh - 1.0f));
                uint8_t cr = 0, cg = 0, cb = 0;
                SampleRgbAt(frame, cx_i, cy_i, cr, cg, cb);
                fr = static_cast<float>(cr) * scale + bias;
                fg = static_cast<float>(cg) * scale + bias;
                fb = static_cast<float>(cb) * scale + bias;
            }
            const size_t idx = size_t{dy} * dst_width + dx;
            if (layout == TensorLayout::NHWC) {
                out_tensor[idx * 3u + 0u] = fr;
                out_tensor[idx * 3u + 1u] = fg;
                out_tensor[idx * 3u + 2u] = fb;
            } else {
                out_tensor[idx] = fr;
                out_tensor[plane + idx] = fg;
                out_tensor[plane * 2u + idx] = fb;
            }
        }
    }
}

// Zero-heap official MediaPipe BlazeFace short-range (128x128, 896 SSD anchors) decoder + Weighted NMS.
// Also accepts simplified 4/5-float [x_min, y_min, x_max, y_max (, score)] test outputs cleanly.
inline bool DecodeBlazeFaceShortRange896(
    const float* regressors,
    size_t reg_elems,
    const float* scores,
    size_t score_elems,
    uint32_t frame_w,
    uint32_t frame_h,
    float score_thresh,
    float nms_iou_thresh,
    std::array<BlazeFaceDetection, 2>& out_dets,
    uint32_t& out_count) noexcept {
    out_count = 0;
    if (!regressors || reg_elems < 4) {
        return false;
    }

    // Legacy simplified single-box output compatibility (used in lightweight test fixtures).
    if (reg_elems < 896u * 16u) {
        NormalizedRect box{regressors[0], regressors[1], regressors[2], regressors[3]};
        float score = (reg_elems >= 5) ? regressors[4] : 0.90f;
        if (scores && score_elems >= 1) {
            score = scores[0];
        }
        if (score < 0.0f || score > 1.0f) {
            score = 1.0f / (1.0f + std::exp(-std::clamp(score, -20.0f, 20.0f)));
        }
        if (!box.IsValid() || score < score_thresh) {
            return false;
        }
        BlazeFaceDetection d{};
        d.bbox = FaceRoiTracker::ClampRect(box);
        d.score = score;
        d.roll_rad = 0.0f;
        d.aligned_roi = ComputeAlignedRoiFromBoxAndRoll(d.bbox, 0.0f, frame_w, frame_h, 1.35f);
        out_dets[0] = d;
        out_count = 1;
        return true;
    }

    if (!scores || score_elems < 896u) {
        return false;
    }

    struct RawCand {
        float x_min, y_min, x_max, y_max;
        float kp_x[6];
        float kp_y[6];
        float score;
    };
    constexpr size_t kMaxCands = 32;
    std::array<RawCand, kMaxCands> cands{};
    size_t cand_count = 0;

    auto decode_anchor = [&](size_t a_idx, float ax, float ay) noexcept {
        const float raw_s = scores[a_idx];
        const float prob = 1.0f / (1.0f + std::exp(-std::clamp(raw_s, -20.0f, 20.0f)));
        if (prob < score_thresh) {
            return;
        }
        const float* r = regressors + a_idx * 16u;
        const float cx = ax + r[0] / 128.0f;
        const float cy = ay + r[1] / 128.0f;
        const float bw = r[2] / 128.0f;
        const float bh = r[3] / 128.0f;
        if (bw <= 0.01f || bh <= 0.01f) {
            return;
        }
        RawCand c{};
        c.x_min = std::clamp(cx - 0.5f * bw, 0.0f, 1.0f);
        c.y_min = std::clamp(cy - 0.5f * bh, 0.0f, 1.0f);
        c.x_max = std::clamp(cx + 0.5f * bw, 0.0f, 1.0f);
        c.y_max = std::clamp(cy + 0.5f * bh, 0.0f, 1.0f);
        if (c.x_max <= c.x_min || c.y_max <= c.y_min) {
            return;
        }
        for (int k = 0; k < 6; ++k) {
            c.kp_x[k] = std::clamp(ax + r[4 + k * 2] / 128.0f, 0.0f, 1.0f);
            c.kp_y[k] = std::clamp(ay + r[4 + k * 2 + 1] / 128.0f, 0.0f, 1.0f);
        }
        c.score = prob;
        if (cand_count < kMaxCands) {
            cands[cand_count++] = c;
        } else {
            size_t min_i = 0;
            for (size_t i = 1; i < kMaxCands; ++i) {
                if (cands[i].score < cands[min_i].score) min_i = i;
            }
            if (c.score > cands[min_i].score) {
                cands[min_i] = c;
            }
        }
    };

    // Official BlazeFace short-range 896 anchors:
    // Layer 0: stride 8 (16x16 grid), 2 anchors/cell = 512 anchors
    // Layer 1: stride 16 (8x8 grid), 6 anchors/cell = 384 anchors
    size_t idx = 0;
    for (uint32_t y = 0; y < 16u; ++y) {
        const float ay = (static_cast<float>(y) + 0.5f) / 16.0f;
        for (uint32_t x = 0; x < 16u; ++x) {
            const float ax = (static_cast<float>(x) + 0.5f) / 16.0f;
            decode_anchor(idx++, ax, ay);
            decode_anchor(idx++, ax, ay);
        }
    }
    for (uint32_t y = 0; y < 8u; ++y) {
        const float ay = (static_cast<float>(y) + 0.5f) / 8.0f;
        for (uint32_t x = 0; x < 8u; ++x) {
            const float ax = (static_cast<float>(x) + 0.5f) / 8.0f;
            for (int a = 0; a < 6; ++a) {
                decode_anchor(idx++, ax, ay);
            }
        }
    }

    if (cand_count == 0) {
        return false;
    }

    // Sort descending by score.
    std::sort(cands.begin(), cands.begin() + static_cast<ptrdiff_t>(cand_count),
              [](const RawCand& a, const RawCand& b) { return a.score > b.score; });

    auto compute_iou = [](const RawCand& a, const RawCand& b) noexcept -> float {
        const float ix0 = std::max(a.x_min, b.x_min);
        const float iy0 = std::max(a.y_min, b.y_min);
        const float ix1 = std::min(a.x_max, b.x_max);
        const float iy1 = std::min(a.y_max, b.y_max);
        const float iw = std::max(0.0f, ix1 - ix0);
        const float ih = std::max(0.0f, iy1 - iy0);
        const float inter = iw * ih;
        const float area_a = std::max(0.0f, a.x_max - a.x_min) * std::max(0.0f, a.y_max - a.y_min);
        const float area_b = std::max(0.0f, b.x_max - b.x_min) * std::max(0.0f, b.y_max - b.y_min);
        return inter / std::max(1e-6f, area_a + area_b - inter);
    };

    // Weighted NMS outputting up to 2 top faces.
    std::array<bool, kMaxCands> suppressed{};
    for (size_t i = 0; i < cand_count && out_count < 2u; ++i) {
        if (suppressed[i]) continue;
        float w_sum = cands[i].score;
        float x0 = cands[i].x_min * w_sum;
        float y0 = cands[i].y_min * w_sum;
        float x1 = cands[i].x_max * w_sum;
        float y1 = cands[i].y_max * w_sum;
        std::array<float, 6> kx{};
        std::array<float, 6> ky{};
        for (int k = 0; k < 6; ++k) {
            kx[k] = cands[i].kp_x[k] * w_sum;
            ky[k] = cands[i].kp_y[k] * w_sum;
        }
        suppressed[i] = true;
        for (size_t j = i + 1; j < cand_count; ++j) {
            if (suppressed[j]) continue;
            if (compute_iou(cands[i], cands[j]) >= nms_iou_thresh) {
                const float wj = cands[j].score;
                w_sum += wj;
                x0 += cands[j].x_min * wj;
                y0 += cands[j].y_min * wj;
                x1 += cands[j].x_max * wj;
                y1 += cands[j].y_max * wj;
                for (int k = 0; k < 6; ++k) {
                    kx[k] += cands[j].kp_x[k] * wj;
                    ky[k] += cands[j].kp_y[k] * wj;
                }
                suppressed[j] = true;
            }
        }
        const float inv_w = 1.0f / std::max(1e-6f, w_sum);
        BlazeFaceDetection det{};
        det.bbox = FaceRoiTracker::ClampRect(NormalizedRect{x0 * inv_w, y0 * inv_w, x1 * inv_w, y1 * inv_w});
        det.score = cands[i].score;
        for (int k = 0; k < 6; ++k) {
            det.keypoints[k] = InferencePoint2f{kx[k] * inv_w, ky[k] * inv_w, 0.0f};
        }
        // MediaPipe BlazeFace keypoints: 0 = right eye (viewer's left), 1 = left eye (viewer's right).
        const float fw = static_cast<float>(std::max<uint32_t>(1u, frame_w));
        const float fh = static_cast<float>(std::max<uint32_t>(1u, frame_h));
        const float edx = (det.keypoints[1].x - det.keypoints[0].x) * fw;
        const float edy = (det.keypoints[1].y - det.keypoints[0].y) * fh;
        if (std::hypot(edx, edy) > 4.0f) {
            det.roll_rad = std::atan2(edy, edx);
        }
        det.aligned_roi = ComputeAlignedRoiFromBoxAndRoll(det.bbox, det.roll_rad, frame_w, frame_h, 1.50f);
        out_dets[out_count++] = det;
    }
    return out_count > 0;
}

// Parses MediaPipe FaceLandmarker V2 (478x3 @ 256x256), V1 (468x3 @ 192x192), or 106-pt outputs
// and applies the exact inverse Roll affine transform back into full-frame [0, 1] coordinates.
inline void ParseAndUnrotateLandmarksV2(const float* raw,
                                        size_t count,
                                        uint32_t model_input_w,
                                        uint32_t model_input_h,
                                        const OrientedFaceRoi& roi,
                                        uint32_t frame_w,
                                        uint32_t frame_h,
                                        SingleFaceLandmarks& out_face) {
    if (!raw || count < 6) {
        out_face.detected = false;
        out_face.confidence = 0.0f;
        out_face.points.clear();
        return;
    }
    size_t num_pts = 0;
    size_t stride = 3;
    if (count >= 478u * 3u) {
        num_pts = 478u;
        stride = 3u;
    } else if (count >= 468u * 3u) {
        num_pts = 468u;
        stride = 3u;
    } else if (count >= 106u * 3u) {
        num_pts = 106u;
        stride = 3u;
    } else if (count >= 106u * 2u) {
        num_pts = 106u;
        stride = 2u;
    } else {
        num_pts = count / 3u;
        stride = 3u;
    }
    out_face.points.resize(num_pts);

    float max_abs = 0.0f;
    for (size_t i = 0; i < std::min<size_t>(num_pts, 64u); ++i) {
        max_abs = std::max(max_abs, std::max(std::abs(raw[i * stride]), std::abs(raw[i * stride + 1])));
    }
    const float inv_w = (max_abs > 2.0f) ? (1.0f / static_cast<float>(std::max<uint32_t>(1u, model_input_w))) : 1.0f;
    const float inv_h = (max_abs > 2.0f) ? (1.0f / static_cast<float>(std::max<uint32_t>(1u, model_input_h))) : 1.0f;

    const float fw = static_cast<float>(std::max<uint32_t>(1u, frame_w));
    const float fh = static_cast<float>(std::max<uint32_t>(1u, frame_h));
    const OrientedFaceRoi r = roi.valid ? roi : OrientedFaceRoi{0.5f, 0.5f, 1.0f, 1.0f, 0.0f, true};
    const float roi_w_px = std::max(1.0f, r.width * fw);
    const float roi_h_px = std::max(1.0f, r.height * fh);
    const float cx_px = r.cx * fw;
    const float cy_px = r.cy * fh;
    const float cos_r = std::cos(r.roll_rad);
    const float sin_r = std::sin(r.roll_rad);

    for (size_t i = 0; i < num_pts; ++i) {
        const float u = raw[i * stride + 0u] * inv_w;
        const float v = raw[i * stride + 1u] * inv_h;
        const float z = (stride >= 3u) ? (raw[i * stride + 2u] * inv_w) : 0.0f;
        const float lx = (u - 0.5f) * roi_w_px;
        const float ly = (v - 0.5f) * roi_h_px;
        const float fx = (cx_px + lx * cos_r - ly * sin_r) / fw;
        const float fy = (cy_px + lx * sin_r + ly * cos_r) / fh;
        out_face.points[i] = InferencePoint2f{
            std::clamp(fx, 0.0f, 1.0f),
            std::clamp(fy, 0.0f, 1.0f),
            z,
        };
    }

    out_face.face_bbox = FaceRoiTracker::ComputeBboxFromLandmarks(out_face.points);
    out_face.detected = out_face.face_bbox.IsValid();
    out_face.confidence = out_face.detected ? 0.90f : 0.0f;
    out_face.roll_deg = r.roll_rad * (180.0f / 3.14159265358979323846f);
    out_face.tracking_roi = ComputeAlignedRoiFromLandmarks(out_face.points, frame_w, frame_h, 1.45f);

    if (num_pts >= 468u) {
        const float eye_mid_x = 0.5f * (out_face.points[159].x + out_face.points[386].x);
        const float eye_span = std::max(1e-4f, std::abs(out_face.points[386].x - out_face.points[159].x));
        const float nose_x = out_face.points[1].x;
        out_face.yaw_deg = std::clamp(((nose_x - eye_mid_x) / eye_span) * 65.0f, -85.0f, 85.0f);
    } else {
        out_face.yaw_deg = 0.0f;
    }
}

inline void ParseLandmarkTensor(const float* raw,
                                size_t count,
                                const NormalizedRect& roi,
                                FaceLandmarksResult& out_result,
                                uint32_t model_input_w = 256,
                                uint32_t model_input_h = 256,
                                uint32_t frame_w = 640,
                                uint32_t frame_h = 360) {
    SingleFaceLandmarks face{};
    ParseAndUnrotateLandmarksV2(
        raw, count, model_input_w, model_input_h,
        OrientedFaceRoi::FromRect(roi, 0.0f), frame_w, frame_h, face);
    out_result.faces[0] = std::move(face);
    out_result.face_count = out_result.faces[0].detected ? 1u : 0u;
    out_result.SyncPrimaryFromFaces();
}

} // namespace detail

} // namespace cohavora::plugin
