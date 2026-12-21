// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/builtin/face_reshape_mesh_solver.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace cohavora::plugin {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kSectorStepRad = kTwoPi / static_cast<float>(kReshapeMeshSectors);

inline float Clamp01(float v) noexcept {
    if (!std::isfinite(v)) {
        return 0.0f;
    }
    return std::clamp(v, 0.0f, 1.0f);
}

inline float ClampSigned1(float v) noexcept {
    if (!std::isfinite(v)) {
        return 0.0f;
    }
    return std::clamp(v, -1.0f, 1.0f);
}

inline float SmoothStep01(float t) noexcept {
    const float c = std::clamp(t, 0.0f, 1.0f);
    return c * c * (3.0f - 2.0f * c);
}

// Smooth C1 compactly supported Wendland-like radial kernel: (1 - d/R)^2 * (1 + 2*d/R) for d < R.
inline float CompactKernel(float dx, float dy, float radius) noexcept {
    if (radius <= 1e-5f) {
        return 0.0f;
    }
    const float d = std::hypot(dx, dy);
    if (d >= radius) {
        return 0.0f;
    }
    const float q = d / radius;
    const float one_minus_q = 1.0f - q;
    return one_minus_q * one_minus_q * (1.0f + 2.0f * q);
}

inline Point2D GetPt(const float* pts, uint32_t idx) noexcept {
    return Point2D{pts[2u * idx], pts[2u * idx + 1u]};
}

inline Point2D AvgPts(const float* pts, std::initializer_list<uint32_t> indices) noexcept {
    float sx = 0.0f;
    float sy = 0.0f;
    float count = 0.0f;
    for (uint32_t idx : indices) {
        sx += pts[2u * idx];
        sy += pts[2u * idx + 1u];
        count += 1.0f;
    }
    if (count <= 0.0f) {
        return Point2D{0.0f, 0.0f};
    }
    return Point2D{sx / count, sy / count};
}

inline float SignedArea2(const ReshapeMeshVertex& a,
                         const ReshapeMeshVertex& b,
                         const ReshapeMeshVertex& c) noexcept {
    return (b.dst_x - a.dst_x) * (c.dst_y - a.dst_y) -
           (b.dst_y - a.dst_y) * (c.dst_x - a.dst_x);
}

inline float SignedSrcArea2(const ReshapeMeshVertex& a,
                            const ReshapeMeshVertex& b,
                            const ReshapeMeshVertex& c) noexcept {
    return (b.src_u - a.src_u) * (c.src_v - a.src_v) -
           (b.src_v - a.src_v) * (c.src_u - a.src_u);
}

constexpr std::array<uint16_t, kReshapeMeshIndexCount> BuildMeshIndices() noexcept {
    std::array<uint16_t, kReshapeMeshIndexCount> indices{};
    size_t write_pos = 0;

    // Ring 0 (index 0) -> Ring 1 (indices 1..24)
    for (uint32_t s = 0; s < kReshapeMeshSectors; ++s) {
        const uint16_t next_s = static_cast<uint16_t>((s + 1u) % kReshapeMeshSectors);
        indices[write_pos++] = 0;
        indices[write_pos++] = static_cast<uint16_t>(1u + s);
        indices[write_pos++] = static_cast<uint16_t>(1u + next_s);
    }

    // Ring r -> Ring r+1 (r in 1..5)
    for (uint32_t r = 1; r < kReshapeMeshRings; ++r) {
        const uint32_t base_r = 1u + (r - 1u) * kReshapeMeshSectors;
        const uint32_t base_r1 = 1u + r * kReshapeMeshSectors;
        for (uint32_t s = 0; s < kReshapeMeshSectors; ++s) {
            const uint32_t next_s = (s + 1u) % kReshapeMeshSectors;
            const uint16_t a = static_cast<uint16_t>(base_r + s);
            const uint16_t b = static_cast<uint16_t>(base_r + next_s);
            const uint16_t c = static_cast<uint16_t>(base_r1 + s);
            const uint16_t d = static_cast<uint16_t>(base_r1 + next_s);

            indices[write_pos++] = a;
            indices[write_pos++] = c;
            indices[write_pos++] = d;

            indices[write_pos++] = a;
            indices[write_pos++] = d;
            indices[write_pos++] = b;
        }
    }

    return indices;
}

inline constexpr std::array<uint16_t, kReshapeMeshIndexCount> kMeshIndices = BuildMeshIndices();

// 24 clockwise MediaPipe FaceMesh oval indices starting from forehead top (10).
inline constexpr std::array<uint16_t, kReshapeMeshSectors> kMediaPipeOval24 = {
    10,  338, 297, 332, 284, 251,
    454, 323, 361, 288, 365, 378,
    152, 149, 136, 58,  132, 93,
    234, 21,  54,  103, 67,  109
};

Point2D IntersectRayAxisAlignedBox(
    Point2D origin,
    Point2D dir,
    float min_x,
    float max_x,
    float min_y,
    float max_y) noexcept {
    float t_min = std::numeric_limits<float>::max();
    if (dir.x > 1e-6f) {
        t_min = std::min(t_min, (max_x - origin.x) / dir.x);
    } else if (dir.x < -1e-6f) {
        t_min = std::min(t_min, (min_x - origin.x) / dir.x);
    }
    if (dir.y > 1e-6f) {
        t_min = std::min(t_min, (max_y - origin.y) / dir.y);
    } else if (dir.y < -1e-6f) {
        t_min = std::min(t_min, (min_y - origin.y) / dir.y);
    }
    if (!std::isfinite(t_min) || t_min <= 0.0f) {
        t_min = 1.0f;
    }
    return Point2D{origin.x + t_min * dir.x, origin.y + t_min * dir.y};
}

} // namespace

struct FaceReshapeMeshSolver::ExtractedFeatures {
    Point2D center{};
    Point2D axis_x{1.0f, 0.0f};
    Point2D axis_y{0.0f, 1.0f};
    float roll_rad = 0.0f;
    float yaw_deg = 0.0f;
    float half_width = 0.1f;
    float half_height = 0.12f;
    float radius = 0.12f;
    float bounding_area = 0.0f;

    Point2D left_eye_center{};
    Point2D right_eye_center{};
    float left_eye_rx = 0.02f;
    float left_eye_ry = 0.01f;
    float right_eye_rx = 0.02f;
    float right_eye_ry = 0.01f;

    Point2D left_brow{};
    Point2D right_brow{};
    float brow_rx = 0.03f;
    float brow_ry = 0.01f;

    Point2D nose_tip{};
    Point2D nose_left_alar{};
    Point2D nose_right_alar{};
    Point2D nose_base{};

    Point2D mouth_center{};
    Point2D mouth_left{};
    Point2D mouth_right{};
    float mouth_rx = 0.03f;
    float mouth_ry = 0.015f;

    Point2D left_cheek{};
    Point2D right_cheek{};
    Point2D left_jaw{};
    Point2D right_jaw{};
    Point2D chin{};
    Point2D forehead{};

    std::array<Point2D, kReshapeMeshSectors> oval_pts{};
};

void FaceReshapeParams::Clamp() noexcept {
    slim_face = Clamp01(slim_face);
    jaw_slim = Clamp01(jaw_slim);
    chin_length = ClampSigned1(chin_length);
    eye_enlarge = Clamp01(eye_enlarge);
    nose_slim = Clamp01(nose_slim);
    mouth_width = ClampSigned1(mouth_width);
    forehead = ClampSigned1(forehead);
    brow_lift = ClampSigned1(brow_lift);
}

bool FaceReshapeParams::IsIdentity(float eps) const noexcept {
    return std::fabs(slim_face) <= eps &&
           std::fabs(jaw_slim) <= eps &&
           std::fabs(chin_length) <= eps &&
           std::fabs(eye_enlarge) <= eps &&
           std::fabs(nose_slim) <= eps &&
           std::fabs(mouth_width) <= eps &&
           std::fabs(forehead) <= eps &&
           std::fabs(brow_lift) <= eps;
}

void FaceReshapeMeshSolver::SetMaxFaces(uint32_t max_faces) noexcept {
    max_faces_ = std::clamp(max_faces, 1u, kMaxReshapeFaces);
}

void FaceReshapeMeshSolver::SetStabilizerParams(const OneEuroFilterParams& params) noexcept {
    for (auto& stab : stabilizers_) {
        stab.SetParams(params);
    }
}

void FaceReshapeMeshSolver::Reset() noexcept {
    locked_primary_face_id_ = 0;
    locked_primary_cx_ = 0.5f;
    locked_primary_cy_ = 0.5f;
    has_locked_primary_ = false;
    for (auto& stab : stabilizers_) {
        stab.Reset();
    }
}

const std::array<uint16_t, kReshapeMeshIndexCount>&
FaceReshapeMeshSolver::TriangleIndices() noexcept {
    return kMeshIndices;
}

float FaceReshapeMeshSolver::ComputeYawAttenuation(float yaw_deg) noexcept {
    if (!std::isfinite(yaw_deg)) {
        return 1.0f;
    }
    const float abs_yaw = std::fabs(yaw_deg);
    if (abs_yaw <= kReshapeYawAttenStartDeg) {
        return 1.0f;
    }
    if (abs_yaw >= kReshapeYawAttenEndDeg) {
        return 0.0f;
    }
    const float t = (abs_yaw - kReshapeYawAttenStartDeg) /
                    (kReshapeYawAttenEndDeg - kReshapeYawAttenStartDeg);
    return 1.0f - SmoothStep01(t);
}

bool FaceReshapeMeshSolver::ExtractFeatures(
    const FaceLandmarkView& face,
    ExtractedFeatures& f) const noexcept {
    if (!face.points_xy || (face.point_count != 106u && face.point_count < 468u)) {
        return false;
    }

    const float* pts = face.points_xy;
    for (uint32_t i = 0; i < face.point_count; ++i) {
        if (!std::isfinite(pts[2u * i]) || !std::isfinite(pts[2u * i + 1u])) {
            return false;
        }
    }

    FaceLandmarkFormat resolved_format = face.format;
    if (resolved_format == FaceLandmarkFormat::Auto) {
        if (face.point_count >= 468u) {
            resolved_format = FaceLandmarkFormat::MediaPipeFaceMesh468;
        } else {
            // In InsightFace 106, indices 52..71 belong to the mouth (lower than nose 72..86),
            // whereas in SenseTime 106, indices 51..63 belong to the nose (higher than mouth 88..105).
            const Point2D p58 = GetPt(pts, 58u);
            const Point2D p95 = GetPt(pts, 95u);
            resolved_format = (p58.y > p95.y)
                                  ? FaceLandmarkFormat::Landmarks106InsightFace
                                  : FaceLandmarkFormat::Landmarks106SenseTime;
        }
    }

    if (resolved_format == FaceLandmarkFormat::MediaPipeFaceMesh468) {
        if (face.point_count < 468u) {
            return false;
        }
        const Point2D l_outer = GetPt(pts, 33u);
        const Point2D l_inner = GetPt(pts, 133u);
        const Point2D l_up = GetPt(pts, 159u);
        const Point2D l_lo = GetPt(pts, 145u);
        f.left_eye_center = (face.point_count >= 478u)
                                ? GetPt(pts, 468u)
                                : AvgPts(pts, {33u, 133u, 159u, 145u});
        f.left_eye_rx = std::max(0.5f * std::hypot(l_inner.x - l_outer.x, l_inner.y - l_outer.y), 0.005f);
        f.left_eye_ry = std::max(0.5f * std::hypot(l_lo.x - l_up.x, l_lo.y - l_up.y), 0.003f);

        const Point2D r_inner = GetPt(pts, 362u);
        const Point2D r_outer = GetPt(pts, 263u);
        const Point2D r_up = GetPt(pts, 386u);
        const Point2D r_lo = GetPt(pts, 374u);
        f.right_eye_center = (face.point_count >= 478u)
                                 ? GetPt(pts, 473u)
                                 : AvgPts(pts, {362u, 263u, 386u, 374u});
        f.right_eye_rx = std::max(0.5f * std::hypot(r_outer.x - r_inner.x, r_outer.y - r_inner.y), 0.005f);
        f.right_eye_ry = std::max(0.5f * std::hypot(r_lo.x - r_up.x, r_lo.y - r_up.y), 0.003f);

        f.left_brow = AvgPts(pts, {70u, 105u, 107u});
        f.right_brow = AvgPts(pts, {336u, 334u, 300u});

        f.nose_tip = GetPt(pts, 1u);
        f.nose_base = GetPt(pts, 2u);
        f.nose_left_alar = AvgPts(pts, {98u, 129u});
        f.nose_right_alar = AvgPts(pts, {327u, 358u});

        f.mouth_left = GetPt(pts, 61u);
        f.mouth_right = GetPt(pts, 291u);
        const Point2D mouth_up = GetPt(pts, 0u);
        const Point2D mouth_lo = GetPt(pts, 17u);
        f.mouth_center = AvgPts(pts, {61u, 291u, 0u, 17u});
        f.mouth_rx = std::max(0.5f * std::hypot(f.mouth_right.x - f.mouth_left.x,
                                                f.mouth_right.y - f.mouth_left.y),
                              0.01f);
        f.mouth_ry = std::max(0.5f * std::hypot(mouth_lo.x - mouth_up.x, mouth_lo.y - mouth_up.y), 0.006f);

        f.left_cheek = AvgPts(pts, {50u, 205u, 93u});
        f.right_cheek = AvgPts(pts, {280u, 425u, 323u});
        f.left_jaw = AvgPts(pts, {58u, 172u, 136u});
        f.right_jaw = AvgPts(pts, {288u, 397u, 365u});
        f.chin = GetPt(pts, 152u);
        f.forehead = GetPt(pts, 10u);

        for (uint32_t s = 0; s < kReshapeMeshSectors; ++s) {
            f.oval_pts[s] = GetPt(pts, kMediaPipeOval24[s]);
        }
    } else {
        // 106-point layouts (SenseTime or InsightFace): jaw contour 0..32 is shared.
        if (face.point_count < 106u) {
            return false;
        }
        if (resolved_format == FaceLandmarkFormat::Landmarks106InsightFace) {
            const Point2D l_outer = GetPt(pts, 35u);
            const Point2D l_inner = GetPt(pts, 39u);
            f.left_eye_center = AvgPts(pts, {35u, 39u, 37u, 41u});
            f.left_eye_rx = std::max(0.5f * std::hypot(l_inner.x - l_outer.x, l_inner.y - l_outer.y), 0.005f);
            f.left_eye_ry = 0.45f * f.left_eye_rx;

            const Point2D r_inner = GetPt(pts, 89u);
            const Point2D r_outer = GetPt(pts, 93u);
            f.right_eye_center = AvgPts(pts, {89u, 93u, 91u, 95u});
            f.right_eye_rx = std::max(0.5f * std::hypot(r_outer.x - r_inner.x, r_outer.y - r_inner.y), 0.005f);
            f.right_eye_ry = 0.45f * f.right_eye_rx;

            f.left_brow = AvgPts(pts, {43u, 47u, 51u});
            f.right_brow = AvgPts(pts, {97u, 101u, 105u});

            f.nose_tip = GetPt(pts, 86u);
            f.nose_base = GetPt(pts, 80u);
            f.nose_left_alar = GetPt(pts, 77u);
            f.nose_right_alar = GetPt(pts, 83u);

            f.mouth_left = GetPt(pts, 52u);
            f.mouth_right = GetPt(pts, 61u);
            const Point2D mouth_up = GetPt(pts, 55u);
            const Point2D mouth_lo = GetPt(pts, 58u);
            f.mouth_center = AvgPts(pts, {52u, 61u, 55u, 58u});
            f.mouth_rx = std::max(0.5f * std::hypot(f.mouth_right.x - f.mouth_left.x,
                                                    f.mouth_right.y - f.mouth_left.y),
                                  0.01f);
            f.mouth_ry = std::max(0.5f * std::hypot(mouth_lo.x - mouth_up.x, mouth_lo.y - mouth_up.y), 0.006f);
        } else {
            // Landmarks106SenseTime
            const Point2D l_outer = GetPt(pts, 64u);
            const Point2D l_inner = GetPt(pts, 70u);
            f.left_eye_center = AvgPts(pts, {64u, 70u, 67u, 73u});
            f.left_eye_rx = std::max(0.5f * std::hypot(l_inner.x - l_outer.x, l_inner.y - l_outer.y), 0.005f);
            f.left_eye_ry = std::max(0.5f * std::hypot(GetPt(pts, 73u).x - GetPt(pts, 67u).x,
                                                       GetPt(pts, 73u).y - GetPt(pts, 67u).y),
                                     0.003f);

            const Point2D r_inner = GetPt(pts, 76u);
            const Point2D r_outer = GetPt(pts, 82u);
            f.right_eye_center = AvgPts(pts, {76u, 82u, 79u, 85u});
            f.right_eye_rx = std::max(0.5f * std::hypot(r_outer.x - r_inner.x, r_outer.y - r_inner.y), 0.005f);
            f.right_eye_ry = std::max(0.5f * std::hypot(GetPt(pts, 85u).x - GetPt(pts, 79u).x,
                                                        GetPt(pts, 85u).y - GetPt(pts, 79u).y),
                                      0.003f);

            f.left_brow = AvgPts(pts, {33u, 37u, 41u});
            f.right_brow = AvgPts(pts, {42u, 46u, 50u});

            f.nose_tip = GetPt(pts, 54u);
            f.nose_base = GetPt(pts, 60u);
            f.nose_left_alar = GetPt(pts, 58u);
            f.nose_right_alar = GetPt(pts, 62u);

            f.mouth_left = GetPt(pts, 88u);
            f.mouth_right = GetPt(pts, 94u);
            const Point2D mouth_up = GetPt(pts, 91u);
            const Point2D mouth_lo = GetPt(pts, 97u);
            f.mouth_center = AvgPts(pts, {88u, 94u, 91u, 97u});
            f.mouth_rx = std::max(0.5f * std::hypot(f.mouth_right.x - f.mouth_left.x,
                                                    f.mouth_right.y - f.mouth_left.y),
                                  0.01f);
            f.mouth_ry = std::max(0.5f * std::hypot(mouth_lo.x - mouth_up.x, mouth_lo.y - mouth_up.y), 0.006f);
        }

        // Contour 0..32: 0=left temple, 4=left cheek, 9=left jaw, 16=chin, 23=right jaw, 28=right cheek, 32=right temple
        f.left_cheek = GetPt(pts, 4u);
        f.right_cheek = GetPt(pts, 28u);
        f.left_jaw = GetPt(pts, 9u);
        f.right_jaw = GetPt(pts, 23u);
        f.chin = GetPt(pts, 16u);

        // Synthesize forehead crown above brows along face up axis.
        const Point2D eye_mid{
            0.5f * (f.left_eye_center.x + f.right_eye_center.x),
            0.5f * (f.left_eye_center.y + f.right_eye_center.y)
        };
        const Point2D brow_mid{
            0.5f * (f.left_brow.x + f.right_brow.x),
            0.5f * (f.left_brow.y + f.right_brow.y)
        };
        const float eye_to_chin = std::max(
            std::hypot(f.chin.x - eye_mid.x, f.chin.y - eye_mid.y), 0.04f);
        float dx_e = f.right_eye_center.x - f.left_eye_center.x;
        float dy_e = f.right_eye_center.y - f.left_eye_center.y;
        const float eye_len = std::max(std::hypot(dx_e, dy_e), 1e-4f);
        const Point2D ax{dx_e / eye_len, dy_e / eye_len};
        const Point2D ay{-ax.y, ax.x};
        f.forehead = Point2D{
            brow_mid.x - ay.x * (0.42f * eye_to_chin),
            brow_mid.y - ay.y * (0.42f * eye_to_chin)
        };

        const Point2D temple_l = GetPt(pts, 0u);
        const Point2D temple_r = GetPt(pts, 32u);
        const Point2D jaw_mid_center{
            0.5f * (temple_l.x + temple_r.x),
            0.5f * (temple_l.y + temple_r.y)
        };
        const float temple_half_w = 0.5f * std::hypot(temple_r.x - temple_l.x, temple_r.y - temple_l.y);
        const float forehead_h = std::hypot(f.forehead.x - jaw_mid_center.x,
                                            f.forehead.y - jaw_mid_center.y);

        // Sectors 6..18 cover right temple -> chin -> left temple (13 points from 32 down to 0).
        const std::array<uint32_t, 13> lower_contour = {
            32u, 29u, 27u, 24u, 21u, 19u, 16u, 13u, 11u, 8u, 5u, 3u, 0u
        };
        for (uint32_t i = 0; i < 13u; ++i) {
            f.oval_pts[6u + i] = GetPt(pts, lower_contour[i]);
        }
        // Sectors 19..23 and 0..5 synthesize upper forehead ellipse arc smoothly.
        for (uint32_t s = 0; s < 6u; ++s) {
            const float angle = -kPi * 0.5f + static_cast<float>(s) * kSectorStepRad;
            const float lx = temple_half_w * std::cos(angle);
            const float ly = forehead_h * std::sin(angle); // negative (upwards)
            f.oval_pts[s] = Point2D{
                jaw_mid_center.x + ax.x * lx + ay.x * ly,
                jaw_mid_center.y + ax.y * lx + ay.y * ly
            };
        }
        for (uint32_t s = 19u; s < kReshapeMeshSectors; ++s) {
            const float angle = -kPi * 0.5f + static_cast<float>(s) * kSectorStepRad;
            const float lx = temple_half_w * std::cos(angle);
            const float ly = forehead_h * std::sin(angle);
            f.oval_pts[s] = Point2D{
                jaw_mid_center.x + ax.x * lx + ay.x * ly,
                jaw_mid_center.y + ax.y * lx + ay.y * ly
            };
        }
    }

    // Face local axes from eye vector (roll invariant).
    const float edx = f.right_eye_center.x - f.left_eye_center.x;
    const float edy = f.right_eye_center.y - f.left_eye_center.y;
    const float inter_ocular = std::hypot(edx, edy);
    if (inter_ocular < 1e-4f) {
        return false;
    }
    f.axis_x = Point2D{edx / inter_ocular, edy / inter_ocular};
    f.axis_y = Point2D{-f.axis_x.y, f.axis_x.x};
    f.roll_rad = std::atan2(edy, edx);

    // Compute oval bounding box and centroid.
    float min_x = f.oval_pts[0].x;
    float max_x = f.oval_pts[0].x;
    float min_y = f.oval_pts[0].y;
    float max_y = f.oval_pts[0].y;
    for (uint32_t s = 1; s < kReshapeMeshSectors; ++s) {
        min_x = std::min(min_x, f.oval_pts[s].x);
        max_x = std::max(max_x, f.oval_pts[s].x);
        min_y = std::min(min_y, f.oval_pts[s].y);
        max_y = std::max(max_y, f.oval_pts[s].y);
    }
    f.half_width = std::max(0.5f * (max_x - min_x), inter_ocular * 0.85f);
    f.half_height = std::max(0.5f * (max_y - min_y), inter_ocular * 1.0f);
    f.radius = std::max(f.half_width, f.half_height);
    f.bounding_area = std::max((max_x - min_x) * (max_y - min_y), 1e-6f);

    // Anchor mesh center cleanly inside the oval around the nose bridge/tip.
    const Point2D oval_mid{0.5f * (min_x + max_x), 0.5f * (min_y + max_y)};
    f.center = Point2D{
        0.5f * (f.nose_tip.x + oval_mid.x),
        0.5f * (f.nose_tip.y + oval_mid.y)
    };

    f.brow_rx = std::max(inter_ocular * 0.36f, 0.015f);
    f.brow_ry = std::max(inter_ocular * 0.12f, 0.006f);

    if (std::isfinite(face.yaw_deg)) {
        f.yaw_deg = face.yaw_deg;
    } else {
        // Geometric yaw proxy from nose tip offset relative to eye midpoint.
        const Point2D eye_mid{
            0.5f * (f.left_eye_center.x + f.right_eye_center.x),
            0.5f * (f.left_eye_center.y + f.right_eye_center.y)
        };
        const float rel_x = (f.nose_tip.x - eye_mid.x) * f.axis_x.x +
                            (f.nose_tip.y - eye_mid.y) * f.axis_x.y;
        f.yaw_deg = std::clamp((rel_x / inter_ocular) * 90.0f, -85.0f, 85.0f);
    }

    return true;
}

bool FaceReshapeMeshSolver::SolveSingleFace(
    const FaceLandmarkView& face,
    const FaceReshapeParams& raw_params,
    SolvedFaceMesh& out) const noexcept {
    ExtractedFeatures f{};
    if (!ExtractFeatures(face, f)) {
        return false;
    }

    FaceReshapeParams params = raw_params;
    params.Clamp();

    const float yaw_atten = ComputeYawAttenuation(f.yaw_deg);
    out.face_id = face.face_id;
    out.yaw_deg = f.yaw_deg;
    out.yaw_attenuation = yaw_atten;
    out.center_x = f.center.x;
    out.center_y = f.center.y;
    out.bounding_area = f.bounding_area;
    out.confidence = std::clamp(std::isfinite(face.confidence) ? face.confidence : 1.0f, 0.0f, 1.0f);

    // Populate Pass 1 protection ellipses regardless of whether reshape params are identity.
    // Heuristic fallback landmarks lack accurate feature coordinates, so never punch hard cutouts.
    if (face.is_heuristic_fallback) {
        out.protection = FaceProtectionRegions{};
    } else {
        out.protection.left_eye = FeatureProtectionEllipse{
            f.left_eye_center.x, f.left_eye_center.y, f.left_eye_rx * 1.35f, f.left_eye_ry * 1.6f, f.roll_rad};
        out.protection.right_eye = FeatureProtectionEllipse{
            f.right_eye_center.x, f.right_eye_center.y, f.right_eye_rx * 1.35f, f.right_eye_ry * 1.6f, f.roll_rad};
        out.protection.left_brow = FeatureProtectionEllipse{
            f.left_brow.x, f.left_brow.y, f.brow_rx, f.brow_ry, f.roll_rad};
        out.protection.right_brow = FeatureProtectionEllipse{
            f.right_brow.x, f.right_brow.y, f.brow_rx, f.brow_ry, f.roll_rad};
        out.protection.mouth = FeatureProtectionEllipse{
            f.mouth_center.x, f.mouth_center.y, f.mouth_rx * 1.15f, std::max(f.mouth_ry * 1.45f, 0.01f), f.roll_rad};
        const float inter_ocular = std::hypot(
            f.right_eye_center.x - f.left_eye_center.x,
            f.right_eye_center.y - f.left_eye_center.y);
        const float nostril_w = std::clamp(
            std::hypot(f.nose_right_alar.x - f.nose_left_alar.x, f.nose_right_alar.y - f.nose_left_alar.y) * 0.55f,
            0.01f,
            std::max(0.01f, inter_ocular * 0.45f));
        out.protection.nostrils = FeatureProtectionEllipse{
            f.nose_base.x, f.nose_base.y, nostril_w, nostril_w * 0.55f, f.roll_rad};
    }

    // Build monotonically ordered radial rays for Rings 0..6 (guaranteed planar, zero fold).
    std::array<float, kReshapeMeshSectors> ray_angles{};
    std::array<float, kReshapeMeshSectors> oval_radii{};
    float max_ring5_abs = 1.0f;

    for (uint32_t s = 0; s < kReshapeMeshSectors; ++s) {
        const float canonical_angle = -kPi * 0.5f + f.roll_rad + static_cast<float>(s) * kSectorStepRad;
        const float dx = f.oval_pts[s].x - f.center.x;
        const float dy = f.oval_pts[s].y - f.center.y;
        const float raw_r = std::max(std::hypot(dx, dy), f.radius * 0.35f);
        float delta_theta = std::atan2(dy, dx) - canonical_angle;
        while (delta_theta > kPi) {
            delta_theta -= kTwoPi;
        }
        while (delta_theta < -kPi) {
            delta_theta += kTwoPi;
        }
        // Keep each ray strictly inside its angular wedge to guarantee planar topology.
        delta_theta = std::clamp(delta_theta, -0.32f * kSectorStepRad, 0.32f * kSectorStepRad);
        ray_angles[s] = canonical_angle + delta_theta;
        oval_radii[s] = raw_r;

        const float r5_x = std::fabs(f.center.x + 1.065f * raw_r * std::cos(ray_angles[s]));
        const float r5_y = std::fabs(f.center.y + 1.065f * raw_r * std::sin(ray_angles[s]));
        max_ring5_abs = std::max({max_ring5_abs, r5_x, r5_y});
    }

    // Ring 6 outer fixed-anchor box strictly encloses both [0, 1] and Ring 5 + generous margin.
    const float box_pad = std::max(0.5f, max_ring5_abs - 0.5f);
    const float box_min = -box_pad;
    const float box_max = 1.0f + box_pad;

    auto set_vertex_undeformed = [&](uint32_t idx, float u, float v) noexcept {
        out.vertices[idx] = ReshapeMeshVertex{u, v, u, v};
    };

    // Ring 0 (center)
    set_vertex_undeformed(0u, f.center.x, f.center.y);

    // Rings 1..4 (face interior -> oval), Ring 5 (1.08x attenuation), Ring 6 (canvas anchor).
    constexpr std::array<float, kReshapeMeshRings> kRingFractions = {
        0.22f, 0.48f, 0.74f, 1.00f, 1.065f, 0.0f /* Ring 6 uses ray-box intersection */
    };

    for (uint32_t r = 1; r <= kReshapeMeshRings; ++r) {
        const uint32_t base = 1u + (r - 1u) * kReshapeMeshSectors;
        for (uint32_t s = 0; s < kReshapeMeshSectors; ++s) {
            const float ca = std::cos(ray_angles[s]);
            const float sa = std::sin(ray_angles[s]);
            Point2D p{};
            if (r < kReshapeMeshRings) {
                const float rad = oval_radii[s] * kRingFractions[r - 1u];
                p.x = f.center.x + rad * ca;
                p.y = f.center.y + rad * sa;
            } else {
                p = IntersectRayAxisAlignedBox(
                    f.center, Point2D{ca, sa}, box_min, box_max, box_min, box_max);
            }
            set_vertex_undeformed(base + s, p.x, p.y);
        }
    }

    const bool active_reshape = !params.IsIdentity() && (yaw_atten > 1e-4f);
    out.has_deformation = active_reshape;

    const float eye_eff = params.eye_enlarge / (1.0f + 0.65f * params.eye_enlarge);
    const float eye_rad_base = std::max(f.left_eye_rx, f.right_eye_rx) * 1.55f;
    const float eye_radial_k = active_reshape ? (0.19f * eye_eff * yaw_atten) : 0.0f;
    const float slim_eff = params.slim_face / (1.0f + 0.65f * params.slim_face);
    const float jaw_eff = params.jaw_slim / (1.0f + 0.65f * params.jaw_slim);

    auto eval_displacement = [&](float x, float y) noexcept -> Point2D {
        if (!active_reshape) {
            return Point2D{0.0f, 0.0f};
        }
        float dx_total = 0.0f;
        float dy_total = 0.0f;

        // 1. Slim face (cheeks pulled inward along -/+ axis_x toward center).
        if (params.slim_face > 1e-4f) {
            const float r_k = 0.36f * f.radius;
            const float amp = 0.068f * f.half_width * slim_eff * yaw_atten;
            const float wl = CompactKernel(x - f.left_cheek.x, y - f.left_cheek.y, r_k);
            const float wr = CompactKernel(x - f.right_cheek.x, y - f.right_cheek.y, r_k);
            dx_total += (wl - wr) * amp * f.axis_x.x;
            dy_total += (wl - wr) * amp * f.axis_x.y;
        }

        // 2. Jaw slim / V-face (lower jaw tapered inward toward chin midline + slight upward lift).
        if (params.jaw_slim > 1e-4f) {
            const float r_k = 0.36f * f.radius;
            const float amp = 0.066f * f.half_width * jaw_eff * yaw_atten;
            const float wl = CompactKernel(x - f.left_jaw.x, y - f.left_jaw.y, r_k);
            const float wr = CompactKernel(x - f.right_jaw.x, y - f.right_jaw.y, r_k);
            dx_total += (wl - wr) * amp * f.axis_x.x - (wl + wr) * 0.18f * amp * f.axis_y.x;
            dy_total += (wl - wr) * amp * f.axis_x.y - (wl + wr) * 0.18f * amp * f.axis_y.y;
        }

        // 3. Chin length (elongate +axis_y or shorten -axis_y).
        if (std::fabs(params.chin_length) > 1e-4f) {
            const float r_k = 0.40f * f.radius;
            const float amp = 0.105f * f.half_height * params.chin_length * yaw_atten;
            const float wc = CompactKernel(x - f.chin.x, y - f.chin.y, r_k);
            dx_total += wc * amp * f.axis_y.x;
            dy_total += wc * amp * f.axis_y.y;
        }

        // 4. Forehead height (+ raises hairline along -axis_y, - lowers along +axis_y).
        if (std::fabs(params.forehead) > 1e-4f) {
            const float r_k = 0.44f * f.radius;
            const float amp = -0.095f * f.half_height * params.forehead * yaw_atten;
            const float wf = CompactKernel(x - f.forehead.x, y - f.forehead.y, r_k);
            dx_total += wf * amp * f.axis_y.x;
            dy_total += wf * amp * f.axis_y.y;
        }

        // 5. Brow lift (+ lifts along -axis_y).
        if (std::fabs(params.brow_lift) > 1e-4f) {
            const float r_k = 0.27f * f.radius;
            const float amp = -0.065f * f.half_height * params.brow_lift * yaw_atten;
            const float wb = CompactKernel(x - f.left_brow.x, y - f.left_brow.y, r_k) +
                             CompactKernel(x - f.right_brow.x, y - f.right_brow.y, r_k);
            dx_total += wb * amp * f.axis_y.x;
            dy_total += wb * amp * f.axis_y.y;
        }

        // 6. Nose slim (nostril alar wings pulled inward toward nose midline).
        if (params.nose_slim > 1e-4f) {
            const float r_k = 0.28f * f.radius;
            const float amp = 0.082f * f.half_width * params.nose_slim * yaw_atten;
            const float wl = CompactKernel(x - f.nose_left_alar.x, y - f.nose_left_alar.y, r_k);
            const float wr = CompactKernel(x - f.nose_right_alar.x, y - f.nose_right_alar.y, r_k);
            dx_total += (wl - wr) * amp * f.axis_x.x;
            dy_total += (wl - wr) * amp * f.axis_x.y;
        }

        // 7. Mouth width (+ widens mouth corners outward, - narrows inward).
        if (std::fabs(params.mouth_width) > 1e-4f) {
            const float r_k = 0.26f * f.radius;
            const float amp = 0.082f * f.half_width * params.mouth_width * yaw_atten;
            const float wl = CompactKernel(x - f.mouth_left.x, y - f.mouth_left.y, r_k);
            const float wr = CompactKernel(x - f.mouth_right.x, y - f.mouth_right.y, r_k);
            dx_total += (wr - wl) * amp * f.axis_x.x;
            dy_total += (wr - wl) * amp * f.axis_x.y;
        }

        // 8. Eye enlarge subtle orbital opening around eye rim (vanishes at pupil center).
        if (params.eye_enlarge > 1e-4f) {
            const float r_outer = std::max(eye_rad_base * 1.45f, 0.03f);
            const float amp = 0.018f * r_outer * eye_eff * yaw_atten;
            auto apply_eye_ring = [&](const Point2D& ec) noexcept {
                const float ex = x - ec.x;
                const float ey = y - ec.y;
                const float dist = std::hypot(ex, ey);
                if (dist > 1e-5f && dist < r_outer) {
                    const float ring_w = std::sin(kPi * (dist / r_outer));
                    const float w = ring_w * ring_w;
                    dx_total += (ex / dist) * amp * w;
                    dy_total += (ey / dist) * amp * w;
                }
            };
            apply_eye_ring(f.left_eye_center);
            apply_eye_ring(f.right_eye_center);
        }

        return Point2D{dx_total, dy_total};
    };

    if (active_reshape) {
        // Apply deformation only to Rings 0..4 (vertices 0..96).
        // Ring 5 (97..120, 1.08x) and Ring 6 (121..144, canvas anchor) stay strictly fixed (dst == src).
        constexpr uint32_t kDeformableVertexCount = 1u + 4u * kReshapeMeshSectors; // 97
        constexpr uint32_t kRing4Start = 1u + 3u * kReshapeMeshSectors; // 73
        const float max_rx = std::max(0.026f * f.half_width, 1e-4f);
        const float max_ry = std::max(0.048f * f.half_height, 1e-4f);
        std::array<Point2D, kReshapeMeshSectors> r4_raw{};
        std::array<Point2D, kReshapeMeshSectors> r4_tmp{};
        for (uint32_t v = 0; v < kDeformableVertexCount; ++v) {
            Point2D d = eval_displacement(out.vertices[v].src_u, out.vertices[v].src_v);
            if (v >= kRing4Start) {
                r4_raw[v - kRing4Start] = d;
            } else {
                out.vertices[v].dst_x = out.vertices[v].src_u + d.x;
                out.vertices[v].dst_y = out.vertices[v].src_v + d.y;
            }
        }
        // 2-pass zero-heap [0.25, 0.50, 0.25] circular Laplacian smoothing on Ring 4
        // to keep background lines straight and eliminate jaw pinch notches.
        for (uint32_t s = 0; s < kReshapeMeshSectors; ++s) {
            const uint32_t prev_s = (s + kReshapeMeshSectors - 1u) % kReshapeMeshSectors;
            const uint32_t next_s = (s + 1u) % kReshapeMeshSectors;
            r4_tmp[s] = Point2D{
                0.25f * r4_raw[prev_s].x + 0.50f * r4_raw[s].x + 0.25f * r4_raw[next_s].x,
                0.25f * r4_raw[prev_s].y + 0.50f * r4_raw[s].y + 0.25f * r4_raw[next_s].y
            };
        }
        for (uint32_t s = 0; s < kReshapeMeshSectors; ++s) {
            const uint32_t prev_s = (s + kReshapeMeshSectors - 1u) % kReshapeMeshSectors;
            const uint32_t next_s = (s + 1u) % kReshapeMeshSectors;
            Point2D d{
                0.25f * r4_tmp[prev_s].x + 0.50f * r4_tmp[s].x + 0.25f * r4_tmp[next_s].x,
                0.25f * r4_tmp[prev_s].y + 0.50f * r4_tmp[s].y + 0.25f * r4_tmp[next_s].y
            };
            const float norm_r = std::hypot(d.x / max_rx, d.y / max_ry);
            if (norm_r > 1.0f) {
                const float inv_r = 1.0f / norm_r;
                d.x *= inv_r;
                d.y *= inv_r;
            }
            const uint32_t v = kRing4Start + s;
            out.vertices[v].dst_x = out.vertices[v].src_u + d.x;
            out.vertices[v].dst_y = out.vertices[v].src_v + d.y;
        }

        // Fast zero-heap Jacobian non-inversion guard across Rings 0..4:
        // Ensures every single one of the 264 triangles retains >= 20% of its undeformed positive area.
        auto check_vertex_triangles_valid = [&](uint32_t v) noexcept -> bool {
            if (v == 0u) {
                for (uint32_t s = 0; s < kReshapeMeshSectors; ++s) {
                    const uint32_t v1 = 1u + s;
                    const uint32_t v2 = 1u + ((s + 1u) % kReshapeMeshSectors);
                    const float ref_a = SignedSrcArea2(out.vertices[0], out.vertices[v1], out.vertices[v2]);
                    const float cur_a = SignedArea2(out.vertices[0], out.vertices[v1], out.vertices[v2]);
                    if (cur_a < 0.20f * ref_a) {
                        return false;
                    }
                }
                return true;
            }
            const uint32_t r = 1u + (v - 1u) / kReshapeMeshSectors; // 1..4
            const uint32_t s = (v - 1u) % kReshapeMeshSectors;
            const uint32_t prev_s = (s + kReshapeMeshSectors - 1u) % kReshapeMeshSectors;
            const uint32_t next_s = (s + 1u) % kReshapeMeshSectors;

            auto tri_ok = [&](uint32_t ia, uint32_t ib, uint32_t ic) noexcept -> bool {
                const float ref_a = SignedSrcArea2(out.vertices[ia], out.vertices[ib], out.vertices[ic]);
                const float cur_a = SignedArea2(out.vertices[ia], out.vertices[ib], out.vertices[ic]);
                return cur_a >= 0.20f * ref_a;
            };

            const uint32_t base_r = 1u + (r - 1u) * kReshapeMeshSectors;
            if (r == 1u) {
                if (!tri_ok(0u, base_r + prev_s, v) || !tri_ok(0u, v, base_r + next_s)) {
                    return false;
                }
            } else {
                const uint32_t base_prev = 1u + (r - 2u) * kReshapeMeshSectors;
                if (!tri_ok(base_prev + prev_s, base_r + prev_s, v) ||
                    !tri_ok(base_prev + prev_s, v, base_prev + s) ||
                    !tri_ok(base_prev + s, v, base_r + next_s)) {
                    return false;
                }
            }

            const uint32_t base_next = 1u + r * kReshapeMeshSectors;
            if (!tri_ok(base_r + prev_s, base_next + s, v) ||
                !tri_ok(v, base_next + s, base_next + next_s) ||
                !tri_ok(v, base_next + next_s, base_r + next_s)) {
                return false;
            }
            return true;
        };

        for (int iter = 0; iter < 2; ++iter) {
            for (uint32_t v = 0; v < kDeformableVertexCount; ++v) {
                if (check_vertex_triangles_valid(v)) {
                    continue;
                }
                const float ux = out.vertices[v].src_u;
                const float uy = out.vertices[v].src_v;
                const float dx = out.vertices[v].dst_x - ux;
                const float dy = out.vertices[v].dst_y - uy;
                float lo = 0.0f;
                float hi = 1.0f;
                for (int step = 0; step < 5; ++step) {
                    const float mid = 0.5f * (lo + hi);
                    out.vertices[v].dst_x = ux + mid * dx;
                    out.vertices[v].dst_y = uy + mid * dy;
                    if (check_vertex_triangles_valid(v)) {
                        lo = mid;
                    } else {
                        hi = mid;
                    }
                }
                out.vertices[v].dst_x = ux + lo * dx;
                out.vertices[v].dst_y = uy + lo * dy;
            }
        }
    }

    // Export eye radial warps centered at deformed eye coordinates so fragment warp tracks pupil cleanly.
    const Point2D d_le = eval_displacement(f.left_eye_center.x, f.left_eye_center.y);
    const Point2D d_re = eval_displacement(f.right_eye_center.x, f.right_eye_center.y);
    out.left_eye = EyeRadialWarp{
        f.left_eye_center.x + d_le.x,
        f.left_eye_center.y + d_le.y,
        eye_rad_base,
        eye_radial_k
    };
    out.right_eye = EyeRadialWarp{
        f.right_eye_center.x + d_re.x,
        f.right_eye_center.y + d_re.y,
        eye_rad_base,
        eye_radial_k
    };

    return true;
}

bool FaceReshapeMeshSolver::Solve(
    const FaceLandmarkView* faces,
    size_t face_count,
    const FaceReshapeParams& params,
    FaceReshapeMeshOutput* out_mesh) noexcept {
    if (!out_mesh) {
        return false;
    }
    out_mesh->active_face_count = 0;
    out_mesh->has_any_deformation = false;

    if (!faces || face_count == 0) {
        has_locked_primary_ = false;
        locked_primary_face_id_ = 0;
        return false;
    }

    // Score and rank up to kMaxReshapeFaces primary speaker faces with zero heap allocation.
    constexpr size_t kMaxCandidateScan = 16;
    const size_t scan_count = std::min(face_count, kMaxCandidateScan);

    std::array<size_t, kMaxReshapeFaces> best_indices{};
    std::array<float, kMaxReshapeFaces> best_scores{-1.0f, -1.0f};
    uint32_t found_count = 0;

    for (size_t i = 0; i < scan_count; ++i) {
        ExtractedFeatures feat{};
        if (!ExtractFeatures(faces[i], feat)) {
            continue;
        }
        const float dist_center = std::hypot(feat.center.x - 0.5f, feat.center.y - 0.5f);
        const float center_weight = std::max(0.25f, 1.15f - dist_center);
        const float conf = std::clamp(
            std::isfinite(faces[i].confidence) ? faces[i].confidence : 1.0f, 0.2f, 1.0f);
        float score = feat.bounding_area * center_weight * conf;

        // Primary speaker sticky hysteresis prevents rapid lock oscillation between similar faces.
        if (has_locked_primary_) {
            const bool id_match =
                (faces[i].face_id != 0 && faces[i].face_id == locked_primary_face_id_);
            const bool pos_match =
                (std::hypot(feat.center.x - locked_primary_cx_, feat.center.y - locked_primary_cy_) < 0.12f);
            if (id_match || pos_match) {
                score *= 1.25f;
            }
        }

        if (score > best_scores[0]) {
            if (found_count >= 1) {
                best_scores[1] = best_scores[0];
                best_indices[1] = best_indices[0];
            }
            best_scores[0] = score;
            best_indices[0] = i;
            found_count = std::min<uint32_t>(found_count + 1u, kMaxReshapeFaces);
        } else if (score > best_scores[1]) {
            best_scores[1] = score;
            best_indices[1] = i;
            if (found_count < 2) {
                found_count = 2;
            }
        }
    }

    if (found_count == 0) {
        has_locked_primary_ = false;
        locked_primary_face_id_ = 0;
        return false;
    }

    const uint32_t target_count = std::min(found_count, max_faces_);
    for (uint32_t slot = 0; slot < target_count; ++slot) {
        if (!SolveSingleFace(faces[best_indices[slot]], params, out_mesh->faces[slot])) {
            continue;
        }
        if (slot == 0) {
            locked_primary_face_id_ = out_mesh->faces[0].face_id;
            locked_primary_cx_ = out_mesh->faces[0].center_x;
            locked_primary_cy_ = out_mesh->faces[0].center_y;
            has_locked_primary_ = true;
        }
        if (out_mesh->faces[slot].has_deformation) {
            out_mesh->has_any_deformation = true;
        }
        ++out_mesh->active_face_count;
    }

    return out_mesh->active_face_count > 0;
}

bool FaceReshapeMeshSolver::SolveStabilized(
    const FaceLandmarkView* faces,
    size_t face_count,
    const FaceReshapeParams& params,
    float dt_sec,
    FaceReshapeMeshOutput* out_mesh) noexcept {
    if (!faces || face_count == 0 || !out_mesh) {
        for (auto& stab : stabilizers_) {
            stab.OnFaceLost();
        }
        if (out_mesh) {
            out_mesh->active_face_count = 0;
            out_mesh->has_any_deformation = false;
        }
        return false;
    }

    // First rank/select up to max_faces_ faces using raw landmarks, then stabilize selected slots.
    FaceReshapeMeshOutput dummy_select{};
    const size_t scan_count = std::min<size_t>(face_count, 16);
    std::array<FaceLandmarkView, kMaxReshapeFaces> stabilized_views{};
    std::array<size_t, kMaxReshapeFaces> selected_idx{};
    std::array<float, kMaxReshapeFaces> best_scores{-1.0f, -1.0f};
    uint32_t valid_found = 0;
    (void)dummy_select;

    for (size_t i = 0; i < scan_count; ++i) {
        ExtractedFeatures feat{};
        if (!ExtractFeatures(faces[i], feat)) {
            continue;
        }
        const float dist_center = std::hypot(feat.center.x - 0.5f, feat.center.y - 0.5f);
        const float center_weight = std::max(0.25f, 1.15f - dist_center);
        const float conf = std::clamp(
            std::isfinite(faces[i].confidence) ? faces[i].confidence : 1.0f, 0.2f, 1.0f);
        float score = feat.bounding_area * center_weight * conf;
        if (has_locked_primary_ &&
            ((faces[i].face_id != 0 && faces[i].face_id == locked_primary_face_id_) ||
             std::hypot(feat.center.x - locked_primary_cx_, feat.center.y - locked_primary_cy_) < 0.12f)) {
            score *= 1.25f;
        }
        if (score > best_scores[0]) {
            if (valid_found >= 1) {
                best_scores[1] = best_scores[0];
                selected_idx[1] = selected_idx[0];
            }
            best_scores[0] = score;
            selected_idx[0] = i;
            valid_found = std::min<uint32_t>(valid_found + 1u, kMaxReshapeFaces);
        } else if (score > best_scores[1]) {
            best_scores[1] = score;
            selected_idx[1] = i;
            if (valid_found < 2) {
                valid_found = 2;
            }
        }
    }

    const uint32_t active_slots = std::min(valid_found, max_faces_);
    for (uint32_t slot = active_slots; slot < kMaxReshapeFaces; ++slot) {
        stabilizers_[slot].OnFaceLost();
    }
    if (active_slots == 0) {
        out_mesh->active_face_count = 0;
        out_mesh->has_any_deformation = false;
        has_locked_primary_ = false;
        return false;
    }

    for (uint32_t slot = 0; slot < active_slots; ++slot) {
        const FaceLandmarkView& src_view = faces[selected_idx[slot]];
        const uint32_t pt_count = std::min<uint32_t>(
            src_view.point_count, static_cast<uint32_t>(FaceLandmarkStabilizer::kMaxPoints));
        stabilized_views[slot] = src_view;
        if (stabilizers_[slot].FilterFrame(
                src_view.points_xy,
                stabilized_xy_[slot].data(),
                pt_count,
                dt_sec,
                src_view.face_id)) {
            stabilized_views[slot].points_xy = stabilized_xy_[slot].data();
            stabilized_views[slot].point_count = pt_count;
            stabilized_views[slot].motion_speed = stabilizers_[slot].LastCentroidSpeed();
            if (std::isfinite(src_view.yaw_deg)) {
                stabilized_views[slot].yaw_deg =
                    stabilizers_[slot].FilterYawDeg(src_view.yaw_deg, dt_sec);
            }
        }
    }

    return Solve(stabilized_views.data(), active_slots, params, out_mesh);
}

bool FaceReshapeMeshSolver::SolveStabilizedTimestampUs(
    const FaceLandmarkView* faces,
    size_t face_count,
    const FaceReshapeParams& params,
    int64_t timestamp_us,
    FaceReshapeMeshOutput* out_mesh,
    std::array<FaceLandmarkView, kMaxReshapeFaces>* out_stabilized_views,
    uint32_t* out_stabilized_count) noexcept {
    if (out_stabilized_count) {
        *out_stabilized_count = 0;
    }
    if (!faces || face_count == 0 || !out_mesh) {
        for (auto& stab : stabilizers_) {
            stab.OnFaceLost();
        }
        if (out_mesh) {
            out_mesh->active_face_count = 0;
            out_mesh->has_any_deformation = false;
        }
        return false;
    }

    const size_t scan_count = std::min<size_t>(face_count, 16);
    std::array<FaceLandmarkView, kMaxReshapeFaces> stabilized_views{};
    std::array<size_t, kMaxReshapeFaces> selected_idx{};
    std::array<float, kMaxReshapeFaces> best_scores{-1.0f, -1.0f};
    uint32_t valid_found = 0;

    for (size_t i = 0; i < scan_count; ++i) {
        ExtractedFeatures feat{};
        if (!ExtractFeatures(faces[i], feat)) {
            continue;
        }
        const float dist_center = std::hypot(feat.center.x - 0.5f, feat.center.y - 0.5f);
        const float center_weight = std::max(0.25f, 1.15f - dist_center);
        const float conf = std::clamp(
            std::isfinite(faces[i].confidence) ? faces[i].confidence : 1.0f, 0.2f, 1.0f);
        float score = feat.bounding_area * center_weight * conf;
        if (has_locked_primary_ &&
            ((faces[i].face_id != 0 && faces[i].face_id == locked_primary_face_id_) ||
             std::hypot(feat.center.x - locked_primary_cx_, feat.center.y - locked_primary_cy_) < 0.12f)) {
            score *= 1.25f;
        }
        if (score > best_scores[0]) {
            if (valid_found >= 1) {
                best_scores[1] = best_scores[0];
                selected_idx[1] = selected_idx[0];
            }
            best_scores[0] = score;
            selected_idx[0] = i;
            valid_found = std::min<uint32_t>(valid_found + 1u, kMaxReshapeFaces);
        } else if (score > best_scores[1]) {
            best_scores[1] = score;
            selected_idx[1] = i;
            if (valid_found < 2) {
                valid_found = 2;
            }
        }
    }

    const uint32_t active_slots = std::min(valid_found, max_faces_);
    for (uint32_t slot = active_slots; slot < kMaxReshapeFaces; ++slot) {
        stabilizers_[slot].OnFaceLost();
    }
    if (active_slots == 0) {
        out_mesh->active_face_count = 0;
        out_mesh->has_any_deformation = false;
        has_locked_primary_ = false;
        return false;
    }

    for (uint32_t slot = 0; slot < active_slots; ++slot) {
        const FaceLandmarkView& src_view = faces[selected_idx[slot]];
        const uint32_t pt_count = std::min<uint32_t>(
            src_view.point_count, static_cast<uint32_t>(FaceLandmarkStabilizer::kMaxPoints));
        stabilized_views[slot] = src_view;
        const bool ok = (timestamp_us > 0)
            ? stabilizers_[slot].FilterFrameTimestampUs(
                  src_view.points_xy,
                  stabilized_xy_[slot].data(),
                  pt_count,
                  timestamp_us,
                  src_view.face_id)
            : stabilizers_[slot].FilterFrame(
                  src_view.points_xy,
                  stabilized_xy_[slot].data(),
                  pt_count,
                  1.0f / 30.0f,
                  src_view.face_id);
        if (ok) {
            stabilized_views[slot].points_xy = stabilized_xy_[slot].data();
            stabilized_views[slot].point_count = pt_count;
            stabilized_views[slot].motion_speed = stabilizers_[slot].LastCentroidSpeed();
            if (std::isfinite(src_view.yaw_deg)) {
                stabilized_views[slot].yaw_deg =
                    stabilizers_[slot].FilterYawDeg(src_view.yaw_deg, 1.0f / 30.0f);
            }
        }
    }

    if (out_stabilized_views) {
        *out_stabilized_views = stabilized_views;
    }
    if (out_stabilized_count) {
        *out_stabilized_count = active_slots;
    }
    return Solve(stabilized_views.data(), active_slots, params, out_mesh);
}

namespace {

// Full 36-point canonical MediaPipe FaceOval contour.
constexpr std::array<uint16_t, 36> kMediaPipeFaceOval36 = {
    10,  338, 297, 332, 284, 251, 389, 356, 454,
    323, 361, 288, 397, 365, 379, 378, 400, 377,
    152, 148, 176, 149, 150, 136, 172, 58,  132,
    93,  234, 127, 162, 21,  54,  103, 67,  109
};

// 16-point left/right eye contours & 20-point outer/inner lip loops.
constexpr std::array<uint16_t, 16> kMediaPipeLeftEye16 = {
    33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246
};
constexpr std::array<uint16_t, 16> kMediaPipeRightEye16 = {
    362, 382, 381, 380, 374, 373, 390, 249, 263, 466, 388, 387, 386, 385, 384, 398
};
constexpr std::array<uint16_t, 20> kMediaPipeOuterLip20 = {
    61, 185, 40, 39, 37, 0, 267, 269, 270, 409,
    291, 375, 321, 405, 314, 17, 84, 181, 91, 146
};
constexpr std::array<uint16_t, 20> kMediaPipeInnerLip20 = {
    78, 191, 80, 81, 82, 13, 312, 311, 310, 415,
    308, 324, 318, 402, 317, 14, 87, 178, 88, 95
};
constexpr std::array<uint16_t, 10> kMediaPipeLeftBrow10 = {
    70, 63, 105, 66, 107, 55, 65, 52, 53, 46
};
constexpr std::array<uint16_t, 10> kMediaPipeRightBrow10 = {
    300, 293, 334, 296, 336, 285, 295, 282, 283, 276
};
constexpr std::array<uint16_t, 7> kMediaPipeLeftUnderEyeArc = {
    33, 7, 163, 144, 145, 153, 133
};
constexpr std::array<uint16_t, 7> kMediaPipeRightUnderEyeArc = {
    362, 382, 381, 374, 373, 390, 263
};

template <size_t N>
void RasterizePolygonChannel(
    uint8_t* rgba,
    uint32_t w,
    uint32_t h,
    uint32_t channel,
    const std::array<Point2D, N>& poly,
    uint8_t value,
    bool subtract_mode) noexcept {
    if (N < 3) return;
    float min_y = 1.0f;
    float max_y = 0.0f;
    for (const auto& p : poly) {
        min_y = std::min(min_y, p.y);
        max_y = std::max(max_y, p.y);
    }
    const int y0 = std::max(0, static_cast<int>(std::floor(min_y * static_cast<float>(h))));
    const int y1 = std::min(static_cast<int>(h) - 1, static_cast<int>(std::ceil(max_y * static_cast<float>(h))));
    if (y0 > y1) return;

    std::array<float, N> xs{};
    for (int y = y0; y <= y1; ++y) {
        const float py = (static_cast<float>(y) + 0.5f) / static_cast<float>(h);
        size_t node_count = 0;
        for (size_t i = 0, j = N - 1; i < N; j = i++) {
            const float yi = poly[i].y;
            const float yj = poly[j].y;
            if ((yi < py && yj >= py) || (yj < py && yi >= py)) {
                const float t = (py - yi) / std::max(1e-6f, std::fabs(yj - yi));
                const float x = (yj > yi)
                    ? (poly[i].x + t * (poly[j].x - poly[i].x))
                    : (poly[i].x + ((yi - py) / std::max(1e-6f, yi - yj)) * (poly[j].x - poly[i].x));
                if (node_count < N) {
                    xs[node_count++] = x;
                }
            }
        }
        if (node_count < 2) continue;
        std::sort(xs.begin(), xs.begin() + static_cast<ptrdiff_t>(node_count));
        uint8_t* row = rgba + size_t{static_cast<uint32_t>(y)} * w * 4u;
        for (size_t k = 0; k + 1 < node_count; k += 2) {
            const int x0 = std::max(0, static_cast<int>(std::floor(xs[k] * static_cast<float>(w))));
            const int x1 = std::min(static_cast<int>(w) - 1, static_cast<int>(std::ceil(xs[k + 1] * static_cast<float>(w))));
            for (int x = x0; x <= x1; ++x) {
                uint8_t& dst = row[size_t{static_cast<uint32_t>(x)} * 4u + channel];
                if (subtract_mode) {
                    dst = (dst > value) ? static_cast<uint8_t>(dst - value) : uint8_t{0};
                } else {
                    dst = std::max(dst, value);
                }
            }
        }
    }
}

void RasterizeSoftRibbonChannel(
    uint8_t* rgba,
    uint32_t w,
    uint32_t h,
    uint32_t channel,
    const Point2D* pts,
    size_t count,
    float radius_norm,
    uint8_t peak_value) noexcept {
    if (!pts || count < 2 || radius_norm <= 1e-5f || peak_value == 0) return;
    const float r = radius_norm;
    for (size_t i = 0; i + 1 < count; ++i) {
        const Point2D a = pts[i];
        const Point2D b = pts[i + 1];
        const float min_x = std::min(a.x, b.x) - r;
        const float max_x = std::max(a.x, b.x) + r;
        const float min_y = std::min(a.y, b.y) - r;
        const float max_y = std::max(a.y, b.y) + r;
        const int x0 = std::max(0, static_cast<int>(std::floor(min_x * static_cast<float>(w))));
        const int x1 = std::min(static_cast<int>(w) - 1, static_cast<int>(std::ceil(max_x * static_cast<float>(w))));
        const int y0 = std::max(0, static_cast<int>(std::floor(min_y * static_cast<float>(h))));
        const int y1 = std::min(static_cast<int>(h) - 1, static_cast<int>(std::ceil(max_y * static_cast<float>(h))));
        const float abx = b.x - a.x;
        const float aby = b.y - a.y;
        const float ab_len2 = std::max(1e-8f, abx * abx + aby * aby);
        for (int y = y0; y <= y1; ++y) {
            const float py = (static_cast<float>(y) + 0.5f) / static_cast<float>(h);
            uint8_t* row = rgba + size_t{static_cast<uint32_t>(y)} * w * 4u;
            for (int x = x0; x <= x1; ++x) {
                const float px = (static_cast<float>(x) + 0.5f) / static_cast<float>(w);
                const float t = std::clamp(((px - a.x) * abx + (py - a.y) * aby) / ab_len2, 0.0f, 1.0f);
                const float qx = a.x + t * abx;
                const float qy = a.y + t * aby;
                const float d = std::hypot(px - qx, (py - qy) * (static_cast<float>(h) / static_cast<float>(w)));
                if (d < r) {
                    const float u = 1.0f - d / r;
                    const float falloff = u * u * (3.0f - 2.0f * u);
                    const uint8_t v = static_cast<uint8_t>(std::lround(static_cast<float>(peak_value) * falloff));
                    uint8_t& dst = row[size_t{static_cast<uint32_t>(x)} * 4u + channel];
                    dst = std::max(dst, v);
                }
            }
        }
    }
}

void SeparableBlur5TapRgba(
    const uint8_t* src,
    uint8_t* tmp,
    uint8_t* dst,
    uint32_t w,
    uint32_t h) noexcept {
    // Horizontal 5-tap binomial [1, 4, 6, 4, 1] / 16
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* srow = src + size_t{y} * w * 4u;
        uint8_t* trow = tmp + size_t{y} * w * 4u;
        for (uint32_t x = 0; x < w; ++x) {
            const uint32_t xm2 = (x >= 2u) ? (x - 2u) : 0u;
            const uint32_t xm1 = (x >= 1u) ? (x - 1u) : 0u;
            const uint32_t xp1 = std::min(w - 1u, x + 1u);
            const uint32_t xp2 = std::min(w - 1u, x + 2u);
            for (uint32_t c = 0; c < 4u; ++c) {
                const uint32_t sum =
                    uint32_t{srow[xm2 * 4u + c]} +
                    4u * uint32_t{srow[xm1 * 4u + c]} +
                    6u * uint32_t{srow[x * 4u + c]} +
                    4u * uint32_t{srow[xp1 * 4u + c]} +
                    uint32_t{srow[xp2 * 4u + c]};
                trow[x * 4u + c] = static_cast<uint8_t>((sum + 8u) >> 4u);
            }
        }
    }
    // Vertical 5-tap binomial [1, 4, 6, 4, 1] / 16
    for (uint32_t y = 0; y < h; ++y) {
        const uint32_t ym2 = (y >= 2u) ? (y - 2u) : 0u;
        const uint32_t ym1 = (y >= 1u) ? (y - 1u) : 0u;
        const uint32_t yp1 = std::min(h - 1u, y + 1u);
        const uint32_t yp2 = std::min(h - 1u, y + 2u);
        const uint8_t* r0 = tmp + size_t{ym2} * w * 4u;
        const uint8_t* r1 = tmp + size_t{ym1} * w * 4u;
        const uint8_t* r2 = tmp + size_t{y} * w * 4u;
        const uint8_t* r3 = tmp + size_t{yp1} * w * 4u;
        const uint8_t* r4 = tmp + size_t{yp2} * w * 4u;
        uint8_t* drow = dst + size_t{y} * w * 4u;
        for (uint32_t x = 0; x < w; ++x) {
            for (uint32_t c = 0; c < 4u; ++c) {
                const uint32_t off = x * 4u + c;
                const uint32_t sum =
                    uint32_t{r0[off]} + 4u * uint32_t{r1[off]} + 6u * uint32_t{r2[off]} +
                    4u * uint32_t{r3[off]} + uint32_t{r4[off]};
                drow[off] = static_cast<uint8_t>((sum + 8u) >> 4u);
            }
        }
    }
}

void SeparableBlur5TapSingleChannel(
    uint8_t* rgba,
    uint8_t* tmp,
    uint32_t w,
    uint32_t h,
    uint32_t c) noexcept {
    if (w == 0u || h == 0u || c >= 4u) {
        return;
    }
    // Horizontal 5-tap binomial [1, 4, 6, 4, 1] / 16
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* srow = rgba + size_t{y} * w * 4u;
        uint8_t* trow = tmp + size_t{y} * w * 4u;
        for (uint32_t x = 0; x < w; ++x) {
            const uint32_t xm2 = (x >= 2u) ? (x - 2u) : 0u;
            const uint32_t xm1 = (x >= 1u) ? (x - 1u) : 0u;
            const uint32_t xp1 = std::min(w - 1u, x + 1u);
            const uint32_t xp2 = std::min(w - 1u, x + 2u);
            const uint32_t sum =
                uint32_t{srow[xm2 * 4u + c]} +
                4u * uint32_t{srow[xm1 * 4u + c]} +
                6u * uint32_t{srow[x * 4u + c]} +
                4u * uint32_t{srow[xp1 * 4u + c]} +
                uint32_t{srow[xp2 * 4u + c]};
            trow[x * 4u + c] = static_cast<uint8_t>((sum + 8u) >> 4u);
        }
    }
    // Vertical 5-tap binomial [1, 4, 6, 4, 1] / 16
    for (uint32_t y = 0; y < h; ++y) {
        const uint32_t ym2 = (y >= 2u) ? (y - 2u) : 0u;
        const uint32_t ym1 = (y >= 1u) ? (y - 1u) : 0u;
        const uint32_t yp1 = std::min(h - 1u, y + 1u);
        const uint32_t yp2 = std::min(h - 1u, y + 2u);
        const uint8_t* r0 = tmp + size_t{ym2} * w * 4u;
        const uint8_t* r1 = tmp + size_t{ym1} * w * 4u;
        const uint8_t* r2 = tmp + size_t{y} * w * 4u;
        const uint8_t* r3 = tmp + size_t{yp1} * w * 4u;
        const uint8_t* r4 = tmp + size_t{yp2} * w * 4u;
        uint8_t* drow = rgba + size_t{y} * w * 4u;
        for (uint32_t x = 0; x < w; ++x) {
            const uint32_t off = x * 4u + c;
            const uint32_t sum =
                uint32_t{r0[off]} + 4u * uint32_t{r1[off]} + 6u * uint32_t{r2[off]} +
                4u * uint32_t{r3[off]} + uint32_t{r4[off]};
            drow[off] = static_cast<uint8_t>((sum + 8u) >> 4u);
        }
    }
}

} // namespace

void FaceSemanticMaskGenerator::Reset() noexcept {
    damped_backlight_lift_ = 0.0f;
    damped_noise_ = 0.0f;
    photometry_initialized_ = false;
}

bool FaceSemanticMaskGenerator::Generate(
    const FaceLandmarkView* faces,
    size_t face_count,
    const FaceSemanticMaskParams& params,
    const uint8_t* lowres_rgb24,
    uint32_t rgb_w,
    uint32_t rgb_h,
    uint32_t rgb_stride_bytes,
    float dt_sec,
    FaceSemanticMaskOutput* out_mask) noexcept {
    if (!out_mask) {
        return false;
    }
    out_mask->width = kFaceSemanticMaskWidth;
    out_mask->height = kFaceSemanticMaskHeight;
    out_mask->active_face_count = 0;
    out_mask->valid = false;
    out_mask->rgba.fill(0);

    if (!faces || face_count == 0) {
        return false;
    }

    constexpr uint32_t W = kFaceSemanticMaskWidth;
    constexpr uint32_t H = kFaceSemanticMaskHeight;
    const size_t n_faces = std::min<size_t>(face_count, kMaxReshapeFaces);

    // Pass 1: Channel R 36-point FaceOval base with soft upward forehead lift toward hairline.
    for (size_t fi = 0; fi < n_faces; ++fi) {
        const FaceLandmarkView& face = faces[fi];
        if (!face.points_xy || face.point_count < 468u) {
            continue;
        }
        const float* pts = face.points_xy;
        const float conf = std::clamp(
            std::isfinite(face.confidence) ? face.confidence : 1.0f, 0.0f, 1.0f);
        if (conf < 0.25f) {
            continue;
        }
        const float conf_w = SmoothStep01((conf - 0.25f) / 0.40f);
        const uint8_t skin_val = static_cast<uint8_t>(std::lround(conf_w * 255.0f));

        std::array<Point2D, 36> oval_poly{};
        for (size_t i = 0; i < 36u; ++i) {
            oval_poly[i] = GetPt(pts, kMediaPipeFaceOval36[i]);
        }
        const Point2D top = GetPt(pts, 10u);
        const Point2D chin = GetPt(pts, 152u);
        const Point2D face_up{top.x - chin.x, top.y - chin.y};
        for (size_t k = 0; k <= 6u; ++k) {
            const float w_lift = 0.5f * (1.0f + std::cos(kPi * static_cast<float>(k) / 6.5f));
            const float lift = 0.14f * w_lift;
            oval_poly[k].x = Clamp01(oval_poly[k].x + face_up.x * lift);
            oval_poly[k].y = Clamp01(oval_poly[k].y + face_up.y * lift);
            if (k > 0u) {
                const size_t mk = 36u - k;
                oval_poly[mk].x = Clamp01(oval_poly[mk].x + face_up.x * lift);
                oval_poly[mk].y = Clamp01(oval_poly[mk].y + face_up.y * lift);
            }
        }
        const float motion_expand = 0.05f * SmoothStep01((face.motion_speed - 0.08f) / 0.20f);
        if (motion_expand > 1e-4f) {
            float mcx = 0.0f;
            float mcy = 0.0f;
            for (const auto& pt : oval_poly) {
                mcx += pt.x;
                mcy += pt.y;
            }
            mcx /= 36.0f;
            mcy /= 36.0f;
            const float scale = 1.0f + motion_expand;
            for (auto& pt : oval_poly) {
                pt.x = Clamp01(mcx + (pt.x - mcx) * scale);
                pt.y = Clamp01(mcy + (pt.y - mcy) * scale);
            }
        }
        RasterizePolygonChannel(out_mask->rgba.data(), W, H, 0u, oval_poly, skin_val, false);
        // Zero-heap 2-tier soft upper-neck transition (< 128u to leave face_luma_avg untouched).
        const Point2D face_down{chin.x - top.x, chin.y - top.y};
        const Point2D jaw_mid{
            0.5f * (oval_poly[14].x + oval_poly[22].x),
            0.5f * (oval_poly[14].y + oval_poly[22].y)
        };
        auto make_neck_poly = [&](float taper, float side_drop, float chin_drop) noexcept {
            return std::array<Point2D, 6>{
                oval_poly[14],
                oval_poly[18],
                oval_poly[22],
                Point2D{
                    Clamp01(jaw_mid.x + (oval_poly[22].x - jaw_mid.x) * taper + face_down.x * side_drop),
                    Clamp01(jaw_mid.y + (oval_poly[22].y - jaw_mid.y) * taper + face_down.y * side_drop)
                },
                Point2D{
                    Clamp01(oval_poly[18].x + face_down.x * chin_drop),
                    Clamp01(oval_poly[18].y + face_down.y * chin_drop)
                },
                Point2D{
                    Clamp01(jaw_mid.x + (oval_poly[14].x - jaw_mid.x) * taper + face_down.x * side_drop),
                    Clamp01(jaw_mid.y + (oval_poly[14].y - jaw_mid.y) * taper + face_down.y * side_drop)
                },
            };
        };
        const auto neck_hi = make_neck_poly(0.90f, 0.22f, 0.24f);
        const auto neck_lo = make_neck_poly(0.82f, 0.38f, 0.40f);
        RasterizePolygonChannel(
            out_mask->rgba.data(), W, H, 0u, neck_hi, static_cast<uint8_t>(std::lround(conf_w * 120.0f)), false);
        RasterizePolygonChannel(
            out_mask->rgba.data(), W, H, 0u, neck_lo, static_cast<uint8_t>(std::lround(conf_w * 78.0f)), false);
        ++out_mask->active_face_count;
    }

    if (out_mask->active_face_count == 0) {
        return false;
    }

    // Wide outer-contour feathering on channel R BEFORE feature carving so forehead/jaw edges
    // blend seamlessly without softening eye/brow/lip exclusions.
    for (int pass = 0; pass < 3; ++pass) {
        SeparableBlur5TapSingleChannel(out_mask->rgba.data(), scratch_rgba_.data(), W, H, 0u);
    }

    // Pass 2: Feature cutouts on channel R + semantic channels G/B/A.
    for (size_t fi = 0; fi < n_faces; ++fi) {
        const FaceLandmarkView& face = faces[fi];
        if (!face.points_xy || face.point_count < 468u || face.is_heuristic_fallback) {
            continue;
        }
        const float* pts = face.points_xy;
        const float conf = std::clamp(
            std::isfinite(face.confidence) ? face.confidence : 1.0f, 0.0f, 1.0f);
        if (conf < 0.25f) {
            continue;
        }
        // Smooth confidence modulation: full at >= 0.65, softly attenuated below.
        const float conf_w = SmoothStep01((conf - 0.25f) / 0.40f);

        std::array<Point2D, 16> leye_poly{};
        std::array<Point2D, 16> reye_poly{};
        for (size_t i = 0; i < 16u; ++i) {
            leye_poly[i] = GetPt(pts, kMediaPipeLeftEye16[i]);
            reye_poly[i] = GetPt(pts, kMediaPipeRightEye16[i]);
        }
        // Brows are no longer carved out of sem.r to eliminate forehead dark bands during head motion;
        // zero-lag per-pixel dark_anchor/skin_prob protects brow color and feat_prot keeps brow crisp.
        // Eye/lip cutouts fade out smoothly during fast head motion to prevent trailing dark holes.
        const float cutout_keep = 1.0f - SmoothStep01((face.motion_speed - 0.06f) / 0.16f);
        if (cutout_keep > 0.02f) {
            const uint8_t eye_cut = static_cast<uint8_t>(std::lround(240.0f * cutout_keep));
            const uint8_t lip_cut = static_cast<uint8_t>(std::lround(235.0f * cutout_keep));
            RasterizePolygonChannel(out_mask->rgba.data(), W, H, 0u, leye_poly, eye_cut, true);
            RasterizePolygonChannel(out_mask->rgba.data(), W, H, 0u, reye_poly, eye_cut, true);

            std::array<Point2D, 20> outer_lip{};
            float lip_cx = 0.0f;
            float lip_cy = 0.0f;
            for (size_t i = 0; i < 20u; ++i) {
                outer_lip[i] = GetPt(pts, kMediaPipeOuterLip20[i]);
                lip_cx += outer_lip[i].x;
                lip_cy += outer_lip[i].y;
            }
            lip_cx *= 0.05f;
            lip_cy *= 0.05f;
            for (size_t i = 0; i < 20u; ++i) {
                outer_lip[i].x = std::clamp(lip_cx + (outer_lip[i].x - lip_cx) * 1.08f, 0.0f, 1.0f);
                outer_lip[i].y = std::clamp(lip_cy + (outer_lip[i].y - lip_cy) * 1.08f, 0.0f, 1.0f);
            }
            RasterizePolygonChannel(out_mask->rgba.data(), W, H, 0u, outer_lip, lip_cut, true);
        }

        const Point2D l_outer = GetPt(pts, 33u);
        const Point2D r_outer = GetPt(pts, 263u);
        const float eye_span = std::max(std::hypot(r_outer.x - l_outer.x, r_outer.y - l_outer.y), 0.04f);
        const Point2D axis_x{(r_outer.x - l_outer.x) / eye_span, (r_outer.y - l_outer.y) / eye_span};
        const Point2D axis_y{-axis_x.y, axis_x.x};

        // 2. Channel G: Under-eye tear-trough shadow ribbon (P2) + light nasolabial ribbon (P3).
        const float under_eye_w = Clamp01(params.under_eye) * conf_w;
        if (under_eye_w > 1e-3f) {
            const float drop = eye_span * 0.145f;
            const float ribbon_r = eye_span * 0.105f;
            const uint8_t g_val = static_cast<uint8_t>(std::lround(under_eye_w * 255.0f));
            std::array<Point2D, 7> l_arc{};
            std::array<Point2D, 7> r_arc{};
            for (size_t i = 0; i < 7u; ++i) {
                const Point2D pl = GetPt(pts, kMediaPipeLeftUnderEyeArc[i]);
                const Point2D pr = GetPt(pts, kMediaPipeRightUnderEyeArc[i]);
                l_arc[i] = Point2D{pl.x + axis_y.x * drop, pl.y + axis_y.y * drop};
                r_arc[i] = Point2D{pr.x + axis_y.x * drop, pr.y + axis_y.y * drop};
            }
            RasterizeSoftRibbonChannel(out_mask->rgba.data(), W, H, 1u, l_arc.data(), l_arc.size(), ribbon_r, g_val);
            RasterizeSoftRibbonChannel(out_mask->rgba.data(), W, H, 1u, r_arc.data(), r_arc.size(), ribbon_r, g_val);
        }
        const float naso_w = Clamp01(params.nasolabial) * conf_w * 0.85f;
        if (naso_w > 1e-3f) {
            const float ribbon_r = eye_span * 0.085f;
            const uint8_t g_val = static_cast<uint8_t>(std::lround(naso_w * 255.0f));
            const std::array<Point2D, 3> l_naso = {GetPt(pts, 98u), GetPt(pts, 206u), GetPt(pts, 61u)};
            const std::array<Point2D, 3> r_naso = {GetPt(pts, 327u), GetPt(pts, 426u), GetPt(pts, 291u)};
            RasterizeSoftRibbonChannel(out_mask->rgba.data(), W, H, 1u, l_naso.data(), l_naso.size(), ribbon_r, g_val);
            RasterizeSoftRibbonChannel(out_mask->rgba.data(), W, H, 1u, r_naso.data(), r_naso.size(), ribbon_r, g_val);
        }

        // 3. Channel B: 20-point inner-lip oral cavity mask (only active when mouth is open).
        const float teeth_w = Clamp01(params.teeth_whiten) * conf_w;
        if (teeth_w > 1e-3f) {
            const Point2D lip_top = GetPt(pts, 13u);
            const Point2D lip_bot = GetPt(pts, 14u);
            const Point2D m_left = GetPt(pts, 78u);
            const Point2D m_right = GetPt(pts, 308u);
            const float mouth_w = std::max(std::hypot(m_right.x - m_left.x, m_right.y - m_left.y), 0.01f);
            const float mouth_h = std::hypot(lip_bot.x - lip_top.x, lip_bot.y - lip_top.y);
            const float open_gate = SmoothStep01((mouth_h / mouth_w - 0.08f) / 0.14f);
            if (open_gate > 0.05f) {
                std::array<Point2D, 20> inner_lip{};
                for (size_t i = 0; i < 20u; ++i) {
                    inner_lip[i] = GetPt(pts, kMediaPipeInnerLip20[i]);
                }
                const uint8_t b_val = static_cast<uint8_t>(std::lround(teeth_w * open_gate * 255.0f));
                RasterizePolygonChannel(out_mask->rgba.data(), W, H, 2u, inner_lip, b_val, false);
            }
        }

        // 4. Channel A: Eye slit + 478-point iris ring mask for subtle eye brightening.
        const float eye_w = Clamp01(params.eye_brighten) * conf_w;
        if (eye_w > 1e-3f) {
            const uint8_t a_val = static_cast<uint8_t>(std::lround(eye_w * 255.0f));
            RasterizePolygonChannel(out_mask->rgba.data(), W, H, 3u, leye_poly, a_val, false);
            RasterizePolygonChannel(out_mask->rgba.data(), W, H, 3u, reye_poly, a_val, false);
        }
    }

    // Soften all 4 mask channels with a fast 5-tap separable binomial filter for zero hard seams.
    SeparableBlur5TapRgba(out_mask->rgba.data(), scratch_rgba_.data(), out_mask->rgba.data(), W, H);

    // 5. Zero-GPU-readback face/background photometry & dark-scene noise estimation.
    float target_backlight = 0.0f;
    float target_noise = 0.0f;
    float face_luma_avg = 0.5f;
    float bg_luma_avg = 0.5f;
    if (lowres_rgb24 && rgb_w >= 16u && rgb_h >= 16u && rgb_stride_bytes >= rgb_w * 3u) {
        double face_sum = 0.0;
        double bg_sum = 0.0;
        double dark_diff_sum = 0.0;
        uint32_t face_cnt = 0;
        uint32_t bg_cnt = 0;
        uint32_t dark_cnt = 0;

        for (uint32_t y = 4u; y + 4u < H; y += 6u) {
            const uint32_t sy = std::min(rgb_h - 1u, (y * rgb_h) / H);
            const uint32_t sy_n = std::min(rgb_h - 1u, sy + 1u);
            const uint8_t* mrow = out_mask->rgba.data() + size_t{y} * W * 4u;
            const uint8_t* rrow = lowres_rgb24 + size_t{sy} * rgb_stride_bytes;
            const uint8_t* rrow_n = lowres_rgb24 + size_t{sy_n} * rgb_stride_bytes;
            for (uint32_t x = 4u; x + 4u < W; x += 8u) {
                const uint32_t sx = std::min(rgb_w - 2u, (x * rgb_w) / W);
                const uint8_t* p = rrow + size_t{sx} * 3u;
                const float luma = (0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]) / 255.0f;
                const uint8_t skin_m = mrow[size_t{x} * 4u + 0u];
                if (skin_m >= 128u) {
                    face_sum += luma;
                    ++face_cnt;
                    if (luma < 0.42f) {
                        const uint8_t* px1 = rrow + size_t{sx + 1u} * 3u;
                        const uint8_t* py1 = rrow_n + size_t{sx} * 3u;
                        const float l_x1 = (0.299f * px1[0] + 0.587f * px1[1] + 0.114f * px1[2]) / 255.0f;
                        const float l_y1 = (0.299f * py1[0] + 0.587f * py1[1] + 0.114f * py1[2]) / 255.0f;
                        const float grad = 0.5f * (std::fabs(luma - l_x1) + std::fabs(luma - l_y1));
                        // Fine pixel-to-pixel chatter in dark skin correlates with high-ISO noise.
                        if (grad < 0.14f) {
                            dark_diff_sum += grad;
                            ++dark_cnt;
                        }
                    }
                } else if (skin_m <= 16u && luma >= 0.015f) {
                    bg_sum += luma;
                    ++bg_cnt;
                }
            }
        }
        if (face_cnt >= 8u) {
            face_luma_avg = static_cast<float>(face_sum / static_cast<double>(face_cnt));
            bg_luma_avg = (bg_cnt >= 8u)
                ? static_cast<float>(bg_sum / static_cast<double>(bg_cnt))
                : face_luma_avg;
            // Backlight occurs when background is noticeably brighter than face or face is underexposed.
            const float bg_contrast = std::max(0.0f, bg_luma_avg - face_luma_avg - 0.08f);
            const float underexposed = std::max(0.0f, 0.48f - face_luma_avg);
            target_backlight = std::clamp(bg_contrast * 1.45f + underexposed * 1.10f, 0.0f, 1.0f);

            const float darkness = std::clamp((0.40f - face_luma_avg) / 0.30f, 0.0f, 1.0f);
            const float chatter = (dark_cnt >= 6u)
                ? std::clamp(static_cast<float>(dark_diff_sum / static_cast<double>(dark_cnt)) * 18.0f, 0.0f, 1.0f)
                : 0.0f;
            target_noise = std::clamp(0.45f * darkness + 0.55f * chatter, 0.0f, 1.0f);
        }
    }

    const float safe_dt = std::clamp(std::isfinite(dt_sec) ? dt_sec : (1.0f / 20.0f), 0.005f, 0.5f);
    if (!photometry_initialized_) {
        damped_backlight_lift_ = target_backlight;
        damped_noise_ = target_noise;
        photometry_initialized_ = true;
    } else {
        // Asymmetric damping (tau_up=0.60s, tau_down=0.40s) prevents exposure breathing flicker.
        const float tau_bl = (target_backlight >= damped_backlight_lift_) ? 0.60f : 0.40f;
        const float alpha_bl = 1.0f - std::exp(-safe_dt / tau_bl);
        damped_backlight_lift_ += alpha_bl * (target_backlight - damped_backlight_lift_);

        const float alpha_n = 1.0f - std::exp(-safe_dt / 0.35f);
        damped_noise_ += alpha_n * (target_noise - damped_noise_);
    }

    out_mask->backlight_lift = std::clamp(damped_backlight_lift_, 0.0f, 1.0f);
    out_mask->estimated_noise = std::clamp(damped_noise_, 0.0f, 1.0f);
    out_mask->mean_face_luma = face_luma_avg;
    out_mask->mean_bg_luma = bg_luma_avg;
    out_mask->valid = true;
    return true;
}

} // namespace cohavora::plugin
