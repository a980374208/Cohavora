// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace cohavora::plugin {

struct OneEuroFilterParams {
    float min_cutoff = 2.0f;   // Minimum cutoff frequency (Hz) at near-zero speed.
    float beta = 22.0f;        // Speed coefficient (tuned for normalized [0, 1] coords).
    float d_cutoff = 3.0f;     // Cutoff frequency (Hz) for derivative low-pass filter.
    float min_dt_sec = 1e-4f;  // Lower dt guard to prevent division blow-up.
    float max_dt_sec = 0.5f;   // Upper dt guard for frame stalls.
};

inline float ComputeOneEuroAlpha(float cutoff_hz, float dt_sec) noexcept {
    constexpr float kTwoPi = 6.28318530717958647692f;
    const float safe_cutoff = std::max(cutoff_hz, 1e-4f);
    const float safe_dt = std::max(dt_sec, 1e-5f);
    const float tau = 1.0f / (kTwoPi * safe_cutoff);
    return 1.0f / (1.0f + (tau / safe_dt));
}

class LowPassFilter {
public:
    void Reset() noexcept {
        y_ = 0.0f;
        initialized_ = false;
    }

    float Filter(float value, float alpha) noexcept {
        if (!std::isfinite(value)) {
            return initialized_ ? y_ : 0.0f;
        }
        const float clamped_alpha = std::clamp(alpha, 0.0f, 1.0f);
        if (!initialized_) {
            y_ = value;
            initialized_ = true;
            return y_;
        }
        y_ = clamped_alpha * value + (1.0f - clamped_alpha) * y_;
        return y_;
    }

    bool IsInitialized() const noexcept { return initialized_; }
    float LastValue() const noexcept { return y_; }

private:
    float y_ = 0.0f;
    bool initialized_ = false;
};

class OneEuroFilter1D {
public:
    OneEuroFilter1D() noexcept = default;
    explicit OneEuroFilter1D(const OneEuroFilterParams& params) noexcept
        : params_(params) {}

    void SetParams(const OneEuroFilterParams& params) noexcept {
        params_ = params;
    }

    const OneEuroFilterParams& Params() const noexcept { return params_; }

    void Reset() noexcept {
        x_filter_.Reset();
        dx_filter_.Reset();
    }

    bool IsInitialized() const noexcept { return x_filter_.IsInitialized(); }
    float LastValue() const noexcept { return x_filter_.LastValue(); }

    float Filter(float value, float dt_sec) noexcept {
        if (!std::isfinite(value)) {
            return x_filter_.IsInitialized() ? x_filter_.LastValue() : 0.0f;
        }
        const float dt = ClampDt(dt_sec);
        if (!x_filter_.IsInitialized()) {
            dx_filter_.Filter(0.0f, 1.0f);
            return x_filter_.Filter(value, 1.0f);
        }
        const float dx = (value - x_filter_.LastValue()) / dt;
        const float edx = dx_filter_.Filter(dx, ComputeOneEuroAlpha(params_.d_cutoff, dt));
        const float cutoff = std::max(params_.min_cutoff, 1e-4f) +
                             std::max(params_.beta, 0.0f) * std::fabs(edx);
        return x_filter_.Filter(value, ComputeOneEuroAlpha(cutoff, dt));
    }

private:
    float ClampDt(float dt_sec) const noexcept {
        if (!std::isfinite(dt_sec) || dt_sec <= 0.0f) {
            return 1.0f / 30.0f;
        }
        return std::clamp(dt_sec, params_.min_dt_sec, params_.max_dt_sec);
    }

    OneEuroFilterParams params_{};
    LowPassFilter x_filter_{};
    LowPassFilter dx_filter_{};
};

struct Point2D {
    float x = 0.0f;
    float y = 0.0f;
};

class OneEuroFilter2D {
public:
    OneEuroFilter2D() noexcept = default;
    explicit OneEuroFilter2D(const OneEuroFilterParams& params) noexcept
        : params_(params) {}

    void SetParams(const OneEuroFilterParams& params) noexcept {
        params_ = params;
    }

    const OneEuroFilterParams& Params() const noexcept { return params_; }

    void Reset() noexcept {
        x_filter_.Reset();
        y_filter_.Reset();
        dx_filter_.Reset();
        dy_filter_.Reset();
    }

    bool IsInitialized() const noexcept {
        return x_filter_.IsInitialized() && y_filter_.IsInitialized();
    }

    Point2D LastValue() const noexcept {
        return Point2D{x_filter_.LastValue(), y_filter_.LastValue()};
    }

    Point2D Filter(float x, float y, float dt_sec) noexcept {
        if (!std::isfinite(x) || !std::isfinite(y)) {
            return IsInitialized() ? LastValue() : Point2D{0.0f, 0.0f};
        }
        const float dt = ClampDt(dt_sec);
        if (!IsInitialized()) {
            dx_filter_.Filter(0.0f, 1.0f);
            dy_filter_.Filter(0.0f, 1.0f);
            return Point2D{
                x_filter_.Filter(x, 1.0f),
                y_filter_.Filter(y, 1.0f)
            };
        }
        const float dx = (x - x_filter_.LastValue()) / dt;
        const float dy = (y - y_filter_.LastValue()) / dt;
        const float alpha_d = ComputeOneEuroAlpha(params_.d_cutoff, dt);
        const float edx = dx_filter_.Filter(dx, alpha_d);
        const float edy = dy_filter_.Filter(dy, alpha_d);
        const float speed = std::hypot(edx, edy);
        const float cutoff = std::max(params_.min_cutoff, 1e-4f) +
                             std::max(params_.beta, 0.0f) * speed;
        const float alpha = ComputeOneEuroAlpha(cutoff, dt);
        return Point2D{
            x_filter_.Filter(x, alpha),
            y_filter_.Filter(y, alpha)
        };
    }

private:
    float ClampDt(float dt_sec) const noexcept {
        if (!std::isfinite(dt_sec) || dt_sec <= 0.0f) {
            return 1.0f / 30.0f;
        }
        return std::clamp(dt_sec, params_.min_dt_sec, params_.max_dt_sec);
    }

    OneEuroFilterParams params_{};
    LowPassFilter x_filter_{};
    LowPassFilter y_filter_{};
    LowPassFilter dx_filter_{};
    LowPassFilter dy_filter_{};
};

// Fixed-capacity, zero-heap-allocation 2D facial landmark stabilizer.
// Automatically resets filter history on face loss, face ID switch,
// landmark count change (e.g. 106 <-> 468), or large centroid jump.
template <size_t MaxPoints = 478>
class LandmarkOneEuroStabilizer {
public:
    static constexpr size_t kMaxPoints = MaxPoints;

    LandmarkOneEuroStabilizer() noexcept = default;

    explicit LandmarkOneEuroStabilizer(const OneEuroFilterParams& params) noexcept {
        SetParams(params);
    }

    void SetParams(const OneEuroFilterParams& params) noexcept {
        params_ = params;
        for (auto& filter : point_filters_) {
            filter.SetParams(params);
        }
        OneEuroFilterParams yaw_params = params;
        // Yaw is in degrees (~[-90, 90]) rather than normalized [0, 1] coords.
        yaw_params.beta = 0.015f;
        yaw_filter_.SetParams(yaw_params);
        regional_tuning_active_ = false;
    }

    // Applies anatomical-region adaptive 1-Euro parameters for MediaPipe 468/478 landmarks:
    // - Eyes, eyelids, lips, and iris (468..477): higher cutoff & beta for crisp blink/speech tracking.
    // - Jawline / cheek / forehead outer contour: lower min_cutoff for rock-solid contour stability.
    void ConfigureMediaPipeRegionalParams() noexcept {
        const OneEuroFilterParams contour_params{0.85f, 3.5f, 1.0f, 1e-4f, 0.5f};
        const OneEuroFilterParams feature_params{1.80f, 8.5f, 1.2f, 1e-4f, 0.5f};
        const OneEuroFilterParams default_params{1.20f, 4.5f, 1.0f, 1e-4f, 0.5f};
        params_ = default_params;
        for (auto& filter : point_filters_) {
            filter.SetParams(default_params);
        }
        constexpr uint16_t kContourIndices[] = {
            10, 338, 297, 332, 284, 251, 389, 356, 454, 323, 361, 288, 397, 365, 379, 378,
            400, 377, 152, 148, 176, 149, 150, 136, 172, 58, 132, 93, 234, 127, 162, 21,
            54, 103, 67, 109
        };
        for (uint16_t idx : kContourIndices) {
            if (idx < MaxPoints) {
                point_filters_[idx].SetParams(contour_params);
            }
        }
        constexpr uint16_t kHighResponseIndices[] = {
            // Eyes
            33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246,
            362, 382, 381, 380, 374, 373, 390, 249, 263, 466, 388, 387, 386, 385, 384, 398,
            // Outer & inner lips
            61, 185, 40, 39, 37, 0, 267, 269, 270, 409, 291, 375, 321, 405, 314, 17, 84, 181, 91, 146,
            78, 191, 80, 81, 82, 13, 312, 311, 310, 415, 308, 324, 318, 402, 317, 14, 87, 178, 88, 95
        };
        for (uint16_t idx : kHighResponseIndices) {
            if (idx < MaxPoints) {
                point_filters_[idx].SetParams(feature_params);
            }
        }
        for (size_t idx = 468; idx < MaxPoints; ++idx) {
            point_filters_[idx].SetParams(feature_params);
        }
        OneEuroFilterParams yaw_params{1.2f, 0.025f, 1.0f, 1e-4f, 0.5f};
        yaw_filter_.SetParams(yaw_params);
        regional_tuning_active_ = true;
    }

    void SetSwitchJumpThreshold(float normalized_threshold) noexcept {
        if (std::isfinite(normalized_threshold) && normalized_threshold > 0.01f) {
            switch_jump_threshold_ = normalized_threshold;
        }
    }

    void SetMaxTimestampGapUs(int64_t max_gap_us) noexcept {
        if (max_gap_us > 0) {
            max_gap_us_ = max_gap_us;
        }
    }

    void Reset() noexcept {
        for (auto& filter : point_filters_) {
            filter.Reset();
        }
        yaw_filter_.Reset();
        active_point_count_ = 0;
        active_face_id_ = 0;
        last_timestamp_us_ = -1;
        last_centroid_x_ = 0.0f;
        last_centroid_y_ = 0.0f;
        vel_x_ = 0.0f;
        vel_y_ = 0.0f;
        last_speed_ = 0.0f;
        has_centroid_ = false;
    }

    void OnFaceLost() noexcept { Reset(); }

    bool FilterFrame(
        const float* in_xy,
        float* out_xy,
        size_t point_count,
        float dt_sec,
        uint64_t face_id = 0) noexcept {
        if (!in_xy || !out_xy || point_count == 0 || point_count > MaxPoints) {
            return false;
        }

        double sum_x = 0.0;
        double sum_y = 0.0;
        size_t valid_count = 0;
        for (size_t i = 0; i < point_count; ++i) {
            const float x = in_xy[2 * i];
            const float y = in_xy[2 * i + 1];
            if (std::isfinite(x) && std::isfinite(y)) {
                sum_x += static_cast<double>(x);
                sum_y += static_cast<double>(y);
                ++valid_count;
            }
        }
        if (valid_count == 0) {
            return false;
        }
        const float cx = static_cast<float>(sum_x / static_cast<double>(valid_count));
        const float cy = static_cast<float>(sum_y / static_cast<double>(valid_count));

        const bool topology_changed =
            (active_point_count_ != 0 && active_point_count_ != point_count);
        const bool id_switched =
            (has_centroid_ && face_id != active_face_id_);
        const bool jumped =
            (has_centroid_ &&
             std::hypot(cx - last_centroid_x_, cy - last_centroid_y_) > switch_jump_threshold_);

        if (topology_changed || id_switched || jumped) {
            const int64_t preserved_ts = last_timestamp_us_;
            Reset();
            last_timestamp_us_ = preserved_ts;
        }

        // Rapid head motion speed-up + damped centroid velocity estimate for short-horizon lead.
        float effective_dt = dt_sec;
        if (has_centroid_ && dt_sec > 1e-4f) {
            const float raw_vx = (cx - last_centroid_x_) / dt_sec;
            const float raw_vy = (cy - last_centroid_y_) / dt_sec;
            const float alpha_v = ComputeOneEuroAlpha(6.0f, dt_sec);
            vel_x_ = alpha_v * raw_vx + (1.0f - alpha_v) * vel_x_;
            vel_y_ = alpha_v * raw_vy + (1.0f - alpha_v) * vel_y_;
            last_speed_ = std::hypot(vel_x_, vel_y_);
            const float centroid_speed = std::hypot(raw_vx, raw_vy);
            if (centroid_speed > 0.12f) {
                const float boost = std::clamp(1.0f + (centroid_speed - 0.12f) * 3.5f, 1.0f, 4.5f);
                effective_dt = std::min(dt_sec * boost, params_.max_dt_sec);
            }
        } else {
            vel_x_ = 0.0f;
            vel_y_ = 0.0f;
            last_speed_ = 0.0f;
        }

        const float lead_w = std::clamp((last_speed_ - 0.08f) / 0.16f, 0.0f, 1.0f);
        const float lead_sec = std::clamp(dt_sec * 0.60f, 0.0f, 0.025f) * lead_w;
        const float pred_dx = std::clamp(vel_x_ * lead_sec, -0.025f, 0.025f);
        const float pred_dy = std::clamp(vel_y_ * lead_sec, -0.025f, 0.025f);

        for (size_t i = 0; i < point_count; ++i) {
            const Point2D p = point_filters_[i].Filter(
                in_xy[2 * i], in_xy[2 * i + 1], effective_dt);
            if (lead_w > 1e-4f) {
                out_xy[2 * i] = std::clamp(p.x + pred_dx, 0.0f, 1.0f);
                out_xy[2 * i + 1] = std::clamp(p.y + pred_dy, 0.0f, 1.0f);
            } else {
                out_xy[2 * i] = p.x;
                out_xy[2 * i + 1] = p.y;
            }
        }

        active_point_count_ = point_count;
        active_face_id_ = face_id;
        last_centroid_x_ = cx;
        last_centroid_y_ = cy;
        has_centroid_ = true;
        return true;
    }

    bool FilterFrameTimestampUs(
        const float* in_xy,
        float* out_xy,
        size_t point_count,
        int64_t timestamp_us,
        uint64_t face_id = 0) noexcept {
        float dt_sec = 1.0f / 30.0f;
        if (last_timestamp_us_ >= 0) {
            const int64_t delta_us = timestamp_us - last_timestamp_us_;
            if (delta_us <= 0 || delta_us > max_gap_us_) {
                Reset();
            } else {
                dt_sec = static_cast<float>(delta_us) * 1e-6f;
            }
        }
        const bool ok = FilterFrame(in_xy, out_xy, point_count, dt_sec, face_id);
        if (ok) {
            last_timestamp_us_ = timestamp_us;
        }
        return ok;
    }

    float FilterYawDeg(float yaw_deg, float dt_sec) noexcept {
        return yaw_filter_.Filter(yaw_deg, dt_sec);
    }

    size_t ActivePointCount() const noexcept { return active_point_count_; }
    uint64_t ActiveFaceId() const noexcept { return active_face_id_; }
    float LastCentroidSpeed() const noexcept { return last_speed_; }

private:
    OneEuroFilterParams params_{};
    std::array<OneEuroFilter2D, MaxPoints> point_filters_{};
    OneEuroFilter1D yaw_filter_{OneEuroFilterParams{1.2f, 0.015f, 1.0f, 1e-4f, 0.5f}};
    size_t active_point_count_ = 0;
    uint64_t active_face_id_ = 0;
    int64_t last_timestamp_us_ = -1;
    int64_t max_gap_us_ = 500000;
    float last_centroid_x_ = 0.0f;
    float last_centroid_y_ = 0.0f;
    float vel_x_ = 0.0f;
    float vel_y_ = 0.0f;
    float last_speed_ = 0.0f;
    float switch_jump_threshold_ = 0.22f;
    bool has_centroid_ = false;
    bool regional_tuning_active_ = false;
};

using FaceLandmarkStabilizer = LandmarkOneEuroStabilizer<478>;

} // namespace cohavora::plugin
