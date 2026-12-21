// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "src/plugin/builtin/one_euro_filter.h"

namespace cohavora::plugin {

inline constexpr uint32_t kReshapeMeshSectors = 24;
inline constexpr uint32_t kReshapeMeshRings = 6;
// Ring 0 (center: 1) + Rings 1..4 (inner face to oval) + Ring 5 (1.35x attenuation) + Ring 6 (canvas anchor).
inline constexpr uint32_t kReshapeMeshVertexCount =
    1u + kReshapeMeshSectors * kReshapeMeshRings; // 145 vertices
inline constexpr uint32_t kReshapeMeshTriangleCount =
    kReshapeMeshSectors + kReshapeMeshSectors * 2u * (kReshapeMeshRings - 1u); // 264 triangles
inline constexpr uint32_t kReshapeMeshIndexCount = kReshapeMeshTriangleCount * 3u; // 792 indices

inline constexpr uint32_t kMaxReshapeFaces = 2;
inline constexpr uint32_t kDefaultMaxReshapeFaces = 1;
inline constexpr float kReshapeYawAttenStartDeg = 40.0f;
inline constexpr float kReshapeYawAttenEndDeg = 70.0f;

struct FaceReshapeParams {
    float slim_face = 0.0f;    // [0.0, 1.0]
    float jaw_slim = 0.0f;     // [0.0, 1.0]
    float chin_length = 0.0f;  // [-1.0, 1.0]
    float eye_enlarge = 0.0f;  // [0.0, 1.0]
    float nose_slim = 0.0f;    // [0.0, 1.0]
    float mouth_width = 0.0f;  // [-1.0, 1.0]
    float forehead = 0.0f;     // [-1.0, 1.0]
    float brow_lift = 0.0f;    // [-1.0, 1.0]

    void Clamp() noexcept;
    bool IsIdentity(float eps = 1e-4f) const noexcept;
};

enum class FaceLandmarkFormat : uint8_t {
    Auto = 0,
    MediaPipeFaceMesh468 = 1,
    Landmarks106SenseTime = 2,
    Landmarks106InsightFace = 3,
};

struct FaceLandmarkView {
    const float* points_xy = nullptr; // Interleaved normalized [0, 1] x, y pairs.
    uint32_t point_count = 0;         // Supports 106, 468, or 478 (FaceMesh + iris).
    float yaw_deg = 0.0f;             // Non-finite triggers geometric yaw estimation.
    float confidence = 1.0f;          // [0.0, 1.0]
    uint64_t face_id = 0;             // Optional tracker ID for primary lock & 1-Euro reset.
    FaceLandmarkFormat format = FaceLandmarkFormat::Auto;
    bool is_heuristic_fallback = false;
    float motion_speed = 0.0f;        // Smoothed normalized centroid speed (coords/sec).
};

// Forward mesh vertex: rasterize at (dst_x, dst_y) in normalized [0, 1] image coords,
// sample source color / segmentation mask at (src_u, src_v).
// Ring 5 (1.35x face radius) and Ring 6 (outer canvas anchor) guarantee dst == src (zero tearing).
struct ReshapeMeshVertex {
    float dst_x = 0.0f;
    float dst_y = 0.0f;
    float src_u = 0.0f;
    float src_v = 0.0f;
};

// Fragment-shader quadratic radial eye enlargement parameters (in post-warp dst space).
struct EyeRadialWarp {
    float center_x = 0.0f;
    float center_y = 0.0f;
    float radius = 0.0f;
    float strength = 0.0f;
};

// Oriented ellipse for Pass 1 skin-beauty detail protection (keep eyes/brows/mouth/nostrils crisp).
struct FeatureProtectionEllipse {
    float center_x = 0.0f;
    float center_y = 0.0f;
    float radius_x = 0.0f;
    float radius_y = 0.0f;
    float angle_rad = 0.0f;
};

struct FaceProtectionRegions {
    FeatureProtectionEllipse left_eye{};
    FeatureProtectionEllipse right_eye{};
    FeatureProtectionEllipse left_brow{};
    FeatureProtectionEllipse right_brow{};
    FeatureProtectionEllipse mouth{};
    FeatureProtectionEllipse nostrils{};
};

struct SolvedFaceMesh {
    std::array<ReshapeMeshVertex, kReshapeMeshVertexCount> vertices{};
    EyeRadialWarp left_eye{};
    EyeRadialWarp right_eye{};
    FaceProtectionRegions protection{};
    uint64_t face_id = 0;
    float yaw_deg = 0.0f;
    float yaw_attenuation = 1.0f;
    float center_x = 0.5f;
    float center_y = 0.5f;
    float bounding_area = 0.0f;
    float confidence = 1.0f;
    bool has_deformation = false;
};

struct FaceReshapeMeshOutput {
    std::array<SolvedFaceMesh, kMaxReshapeFaces> faces{};
    uint32_t active_face_count = 0;
    bool has_any_deformation = false;
};

// Packed 4-channel 256x144 RGBA8 facial semantic mask generated on the async inference
// worker (zero heap allocation, zero extra mobile GPU FBO switches, 100% bit-exact parity):
//   R: 36-point MediaPipe FaceOval clean skin soft mask (eyes/brows/lips subtracted, * confidence)
//   G: Shadow-fill mask for under-eye tear-trough (P2) + optional nasolabial ribbon (P3)
//   B: 20-point inner-lip oral cavity mask for conservative teeth de-yellowing (P3, 0 when closed)
//   A: Eye sclera + 478-point iris ring mask for subtle eye brightening (P3)
inline constexpr uint32_t kFaceSemanticMaskWidth = 256;
inline constexpr uint32_t kFaceSemanticMaskHeight = 144;

struct FaceSemanticMaskOutput {
    std::array<uint8_t, size_t{kFaceSemanticMaskWidth} * kFaceSemanticMaskHeight * 4u> rgba{};
    uint32_t width = kFaceSemanticMaskWidth;
    uint32_t height = kFaceSemanticMaskHeight;
    uint32_t active_face_count = 0;
    float backlight_lift = 0.0f;    // [0, 1] temporally damped face backlight exposure lift
    float estimated_noise = 0.0f;   // [0, 1] temporally damped low-light sensor noise estimate
    float mean_face_luma = 0.5f;    // [0, 1]
    float mean_bg_luma = 0.5f;      // [0, 1]
    bool valid = false;
};

struct FaceSemanticMaskParams {
    float under_eye = 0.0f;
    float nasolabial = 0.0f;
    float teeth_whiten = 0.0f;
    float eye_brighten = 0.0f;
};

// Zero-dynamic-heap-allocation generator for FaceSemanticMaskOutput + face/bg photometric stats.
class FaceSemanticMaskGenerator {
public:
    void Reset() noexcept;

    // Generates the 4-channel 256x144 RGBA8 semantic mask from stabilized faces and optionally
    // samples a low-res RGB24 frame to compute temporally damped backlight_lift and estimated_noise.
    bool Generate(
        const FaceLandmarkView* faces,
        size_t face_count,
        const FaceSemanticMaskParams& params,
        const uint8_t* lowres_rgb24,
        uint32_t rgb_w,
        uint32_t rgb_h,
        uint32_t rgb_stride_bytes,
        float dt_sec,
        FaceSemanticMaskOutput* out_mask) noexcept;

private:
    std::array<uint8_t, size_t{kFaceSemanticMaskWidth} * kFaceSemanticMaskHeight * 4u> scratch_rgba_{};
    float damped_backlight_lift_ = 0.0f;
    float damped_noise_ = 0.0f;
    bool photometry_initialized_ = false;
};

// Zero-dynamic-heap-allocation 2D facial reshape mesh solver (~264 triangles).
class FaceReshapeMeshSolver {
public:
    FaceReshapeMeshSolver() noexcept {
        for (auto& stab : stabilizers_) {
            stab.ConfigureMediaPipeRegionalParams();
        }
    }

    void SetMaxFaces(uint32_t max_faces) noexcept;
    uint32_t MaxFaces() const noexcept { return max_faces_; }

    void SetStabilizerParams(const OneEuroFilterParams& params) noexcept;
    void Reset() noexcept;

    // Solves directly from provided landmarks without heap allocation.
    bool Solve(
        const FaceLandmarkView* faces,
        size_t face_count,
        const FaceReshapeParams& params,
        FaceReshapeMeshOutput* out_mesh) noexcept;

    // Applies per-slot 1-Euro landmark stabilization before solving (zero heap allocation).
    bool SolveStabilized(
        const FaceLandmarkView* faces,
        size_t face_count,
        const FaceReshapeParams& params,
        float dt_sec,
        FaceReshapeMeshOutput* out_mesh) noexcept;

    // Applies per-slot real-timestamp 1-Euro landmark stabilization (handling variable FPS
    // 10..30Hz, pauses >500ms, and regional eye/lip vs contour cutoffs) without heap allocation.
    // Optionally returns the stabilized FaceLandmarkViews (backed by internal buffers until next call).
    bool SolveStabilizedTimestampUs(
        const FaceLandmarkView* faces,
        size_t face_count,
        const FaceReshapeParams& params,
        int64_t timestamp_us,
        FaceReshapeMeshOutput* out_mesh,
        std::array<FaceLandmarkView, kMaxReshapeFaces>* out_stabilized_views = nullptr,
        uint32_t* out_stabilized_count = nullptr) noexcept;

    // Compile-time constant 264-triangle topology index list (792 uint16_t indices).
    static const std::array<uint16_t, kReshapeMeshIndexCount>& TriangleIndices() noexcept;

    // Smooth C1 attenuation: 1.0 for |yaw| <= 40 deg, smoothly decaying to 0.0 at |yaw| >= 70 deg.
    static float ComputeYawAttenuation(float yaw_deg) noexcept;

private:
    struct ExtractedFeatures;

    bool ExtractFeatures(const FaceLandmarkView& face, ExtractedFeatures& out_features) const noexcept;
    bool SolveSingleFace(
        const FaceLandmarkView& face,
        const FaceReshapeParams& params,
        SolvedFaceMesh& out_face) const noexcept;

    uint32_t max_faces_ = kDefaultMaxReshapeFaces;
    uint64_t locked_primary_face_id_ = 0;
    float locked_primary_cx_ = 0.5f;
    float locked_primary_cy_ = 0.5f;
    bool has_locked_primary_ = false;

    // Preallocated fixed buffers for zero-heap SolveStabilized.
    std::array<FaceLandmarkStabilizer, kMaxReshapeFaces> stabilizers_{};
    std::array<std::array<float, FaceLandmarkStabilizer::kMaxPoints * 2>, kMaxReshapeFaces>
        stabilized_xy_{};
};

} // namespace cohavora::plugin
