// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "src/plugin/api/cohavora_video_effect_api.h"
#include "src/plugin/builtin/face_reshape_mesh_solver.h"
#include "src/plugin/inference/inference_backend.h"
#include "src/plugin/plugin_host.h"
#include "src/plugin/video/video_effect_controller.h"
#include "src/render/api/render_native_frame_contract.h"

namespace cohavora::plugin {

struct VideoEffectMaskView {
    const uint8_t* data = nullptr;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride_bytes = 0;
    uint64_t revision = 0;
};

struct VideoEffectImageView {
    const uint8_t* rgba_data = nullptr;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride_bytes = 0;
    uint64_t revision = 0;
};

struct VideoEffectRenderInput {
    VideoEffectConfig config{};
    const FaceReshapeMeshOutput* reshape_mesh = nullptr;
    VideoEffectMaskView segmentation_mask{};
    VideoEffectImageView background_image{};
    VideoEffectImageView lut_image{};
    uint32_t rotation_degrees = 0;
    int64_t timestamp_us = 0;
};

// Decoupled GPU/accelerated renderer interface implemented by platform adapters
// (e.g. Dx11EffectRenderer / GlDesktopEffectRenderer / Gles3EffectRenderer / Metal).
class IVideoEffectRenderer {
public:
    virtual ~IVideoEffectRenderer() = default;

    [[nodiscard]] virtual bool SupportsNativeFrameKind(uint32_t frame_kind) const noexcept {
        (void)frame_kind;
        return false;
    }

    virtual bool EnsureInitialized(std::string* out_error = nullptr) {
        (void)out_error;
        return true;
    }

    virtual bool ProcessNativeFrame(const lk_native_frame_descriptor& in_frame,
                                    const VideoEffectRenderInput& input,
                                    lk_native_frame_descriptor* out_frame,
                                    std::string* out_error = nullptr) {
        (void)in_frame;
        (void)input;
        (void)out_frame;
        if (out_error) {
            *out_error = "native_frame_unsupported";
        }
        return false;
    }

    virtual bool ProcessCpuFrame(const cohavora_video_cpu_frame_v1& in_frame,
                                 const VideoEffectRenderInput& input,
                                 cohavora_video_cpu_frame_v1* out_frame,
                                 std::string* out_error = nullptr) {
        (void)in_frame;
        (void)input;
        (void)out_frame;
        if (out_error) {
            *out_error = "cpu_frame_unsupported";
        }
        return false;
    }

    virtual void ReleaseResources() noexcept {}
};

struct VideoEffectPipelineOptions {
    uint32_t inference_width = 256;
    uint32_t inference_height = 144;
    uint64_t step_down_threshold_us = 28000;      // >28ms steps down inference to 15fps
    uint64_t circuit_break_threshold_us = 80000;  // >80ms trips circuit breaker
    uint32_t max_consecutive_failures = 3;        // 3 consecutive failures trip breaker
    uint64_t throttled_interval_us = 60000;       // ~15fps gating (66.7ms nominal, 60ms tolerance)
    uint32_t recovery_fast_frames = 15;           // consecutive <=20ms frames to restore 30fps
    bool e2ee_required = false;
    bool enable_cpu_fallback = true;
    std::string optimized_model_cache_dir;
};

struct VideoEffectPipelineDiagnostics {
    uint64_t frames_processed = 0;
    uint64_t frames_effect_rendered = 0;
    uint64_t frames_passed_through = 0;
    uint64_t inference_submitted = 0;
    uint64_t inference_completed = 0;
    uint64_t inference_dropped = 0;
    uint64_t inference_failures = 0;
    uint64_t render_failures = 0;
    uint64_t last_inference_us = 0;
    uint64_t last_render_us = 0;
    uint32_t consecutive_failures = 0;
    bool throttled_to_15fps = false;
    bool circuit_broken = false;
    InferenceBackendKind backend_kind = InferenceBackendKind::Unknown;
    bool hardware_accelerated = false;
};

// Video effect pipeline mounted upstream of VideoSource sink fanout:
// - Bounded single-slot latest-frame async inference mailbox (never blocks capture thread).
// - Adaptive cadence: >28ms inference steps down to 15fps while keeping 30fps render.
// - Circuit breaker: >80ms latency or 3 consecutive failures safely pass through original frame.
// - Releases all scratch/staging buffers via swap() on Stop() / detach.
class VideoEffectPipeline {
public:
    explicit VideoEffectPipeline(
        std::shared_ptr<VideoEffectController> controller = nullptr,
        VideoEffectPipelineOptions options = {});
    ~VideoEffectPipeline();

    VideoEffectPipeline(const VideoEffectPipeline&) = delete;
    VideoEffectPipeline& operator=(const VideoEffectPipeline&) = delete;

    std::shared_ptr<VideoEffectController> Controller() const noexcept { return controller_; }
    void SetController(std::shared_ptr<VideoEffectController> controller);

    void SetRenderer(std::shared_ptr<IVideoEffectRenderer> renderer);
    void SetInferenceBackend(std::unique_ptr<IInferenceBackend> backend);
    void SetE2eeRequired(bool required) noexcept;
    [[nodiscard]] bool IsE2eeRequired() const noexcept {
        return e2ee_required_.load(std::memory_order_acquire);
    }
    [[nodiscard]] const VideoEffectPipelineOptions& options() const noexcept {
        return options_;
    }

    // Optional caller-provided background / LUT RGBA8 images (copied into pipeline storage).
    void SetBackgroundImageRgba(
        const uint8_t* rgba,
        uint32_t width,
        uint32_t height,
        uint32_t stride_bytes,
        std::string_view source_key = {});
    void ClearBackgroundImage() noexcept;
    [[nodiscard]] bool MatchesBackgroundSourceKey(std::string_view source_key) const noexcept;
    [[nodiscard]] bool HasBackgroundImage() const noexcept;
    void SetLutImageRgba(const uint8_t* rgba, uint32_t width, uint32_t height, uint32_t stride_bytes);
    void ClearLutImage() noexcept;

    void Start();
    // CPU output views borrow storage until the interceptor finishes copying.
    [[nodiscard]] std::unique_lock<std::mutex> TryAcquireFrameLease() {
        return std::unique_lock(frame_mutex_, std::try_to_lock);
    }
    void Stop() noexcept;
    [[nodiscard]] bool NeedsAsyncShutdown() const noexcept;
    void ResetCircuitBreaker() noexcept;

    [[nodiscard]] bool ShouldProcess() const noexcept;
    [[nodiscard]] bool CanProcessNativeFrame(uint32_t frame_kind) const noexcept;
    [[nodiscard]] bool IsCircuitBroken() const noexcept {
        return circuit_broken_.load(std::memory_order_acquire);
    }
    [[nodiscard]] bool IsThrottledTo15Fps() const noexcept {
        return throttled_to_15fps_.load(std::memory_order_acquire);
    }

    // Returns true and populates out_frame when an effect was applied.
    // Returns false to pass through the original frame unmodified (off, circuit-broken, or failure).
    bool ProcessCpuFrame(const cohavora_video_cpu_frame_v1& in_frame,
                         cohavora_video_cpu_frame_v1& out_frame);

    // Zero-copy native GPU frame processing path.
    // Returns true and populates out_frame when processed by an attached GPU renderer or native plugin.
    // Returns false to pass through or fall back.
    bool ProcessNativeFrame(const lk_native_frame_descriptor& in_frame,
                            lk_native_frame_descriptor& out_frame);

    // Allows submitting an external CPU view into the async inference mailbox when processing
    // native GPU frames without GPU readback on the capture thread.
    void SubmitInferenceHintFrame(const cohavora_video_cpu_frame_v1& lowres_cpu_frame);

    // Non-blocking submission of a GPU-resident native frame into the async inference mailbox.
    // When transfer_lease is true and native_frame.release_fn is set, the pipeline invokes
    // release_fn when the frame is superseded, completed, or stopped.
    void SubmitNativeInferenceFrame(const lk_native_frame_descriptor& native_frame,
                                    bool transfer_lease = false);

    [[nodiscard]] VideoEffectPipelineDiagnostics GetDiagnostics() const;

private:
    struct PendingInferenceSlot {
        bool has_frame = false;
        bool has_native_frame = false;
        bool owns_native_lease = false;
        lk_native_frame_descriptor native_frame{};
        uint32_t width = 0;
        uint32_t height = 0;
        int64_t timestamp_us = 0;
        uint64_t frame_index = 0;
        bool need_seg = false;
        bool need_landmarks = false;
        uint32_t max_faces = kDefaultMaxReshapeFaces;
        FaceReshapeParams reshape_params{};
        std::vector<uint8_t> rgb24;

        void ReleaseNativeLease() noexcept {
            if (owns_native_lease && native_frame.release_fn) {
                native_frame.release_fn(native_frame.release_owner, nullptr);
            }
            owns_native_lease = false;
            has_native_frame = false;
            native_frame = {};
        }
    };

    struct ExternalPluginInstanceState {
        std::string plugin_id;
        PluginHost::ScopedLease lease;
        const cohavora_video_effect_descriptor_v1* desc = nullptr;
        void* instance = nullptr;
        bool activated = false;
        std::string last_params_json;

        void Release() noexcept;
    };

    struct CpuEffectCache;

    void EnsureWorkerStarted();
    void InferenceWorkerLoop();
    void RunSingleInferenceStep(PendingInferenceSlot& slot);

    void MaybeSubmitCpuInference(const cohavora_video_cpu_frame_v1& frame,
                                 const VideoEffectConfig& cfg);
    bool ShouldSubmitForCadence(int64_t timestamp_us) noexcept;
    void DownsampleToRgb24(const cohavora_video_cpu_frame_v1& src,
                           uint32_t dst_w,
                           uint32_t dst_h,
                           std::vector<uint8_t>& out_rgb24) const;

    bool TryProcessExternalPluginCpu(const cohavora_video_cpu_frame_v1& in_frame,
                                     const VideoEffectConfig& cfg,
                                     cohavora_video_cpu_frame_v1& out_frame);
    bool TryProcessExternalPluginNative(const lk_native_frame_descriptor& in_frame,
                                        const VideoEffectConfig& cfg,
                                        lk_native_frame_descriptor& out_frame);
    bool EnsureExternalPluginLocked(const VideoEffectConfig& cfg);

    bool ApplyBuiltinCpuEffects(const cohavora_video_cpu_frame_v1& in_frame,
                                const VideoEffectRenderInput& render_input,
                                cohavora_video_cpu_frame_v1& out_frame);

    void RecordSuccess(uint64_t elapsed_us, bool is_inference) noexcept;
    void RecordFailure(bool is_inference) noexcept;
    void ResetCircuitBreakerAtomic() const noexcept;
    void ReleaseAllStagingBuffersLocked() noexcept;

    std::shared_ptr<VideoEffectController> controller_;
    VideoEffectPipelineOptions options_{};

    std::mutex frame_mutex_;
    mutable std::mutex renderer_mutex_;
    std::shared_ptr<IVideoEffectRenderer> renderer_;

    std::mutex backend_mutex_;
    std::unique_ptr<IInferenceBackend> injected_backend_;
    std::unique_ptr<IInferenceBackend> active_backend_;
    bool backend_initialized_ = false;
    InferenceBackendKind backend_kind_ = InferenceBackendKind::Unknown;
    bool hardware_accelerated_ = false;

    mutable std::mutex mailbox_mutex_;
    std::condition_variable mailbox_cv_;
    bool worker_stopping_ = false;
    bool worker_running_ = false;
    std::thread inference_thread_;
    PendingInferenceSlot pending_slot_{};
    uint64_t next_frame_index_ = 0;
    int64_t last_submitted_ts_us_ = -1;
    std::chrono::steady_clock::time_point last_submitted_wall_{};
    bool has_last_submitted_wall_ = false;

    // Capture-thread reusable downsample buffer (freed with swap() on Stop).
    std::vector<uint8_t> capture_downsample_rgb24_;

    // Worker-only solver & scratch (freed with swap() on Stop).
    FaceReshapeMeshSolver mesh_solver_{};
    std::vector<InferencePoint2f> solver_points_tmp_;

    mutable std::mutex result_mutex_;
    std::shared_ptr<const SegmentationResult> latest_seg_result_;
    uint64_t latest_seg_revision_ = 0;
    std::shared_ptr<const FaceReshapeMeshOutput> latest_mesh_;
    std::shared_ptr<const std::vector<uint8_t>> bg_image_rgba_;
    std::string bg_source_key_;
    uint32_t bg_image_w_ = 0;
    uint32_t bg_image_h_ = 0;
    uint64_t bg_image_rev_ = 0;
    std::shared_ptr<const std::vector<uint8_t>> lut_image_rgba_;
    uint32_t lut_image_w_ = 0;
    uint32_t lut_image_h_ = 0;
    uint64_t lut_image_rev_ = 0;

    // CPU fallback staging buffers & lazy cache (freed with swap()/reset() on Stop).
    std::vector<uint8_t> cpu_out_storage_;
    std::vector<uint8_t> cpu_temp_storage_;
    std::vector<uint8_t> cpu_mask_upsampled_;
    std::unique_ptr<CpuEffectCache> cpu_effect_cache_;

    mutable std::mutex plugin_mutex_;
    ExternalPluginInstanceState ext_plugin_;

    std::atomic<bool> e2ee_required_{false};
    std::atomic<bool> renderer_warmed_up_{false};
    mutable std::atomic<bool> throttled_to_15fps_{false};
    mutable std::atomic<bool> circuit_broken_{false};
    mutable std::atomic<uint64_t> circuit_broken_config_rev_{0};
    mutable std::atomic<uint32_t> consecutive_inference_failures_{0};
    mutable std::atomic<uint32_t> consecutive_render_failures_{0};
    mutable std::atomic<uint32_t> consecutive_fast_inferences_{0};

    std::atomic<uint64_t> frames_processed_{0};
    std::atomic<uint64_t> frames_effect_rendered_{0};
    std::atomic<uint64_t> frames_passed_through_{0};
    std::atomic<uint64_t> inference_submitted_{0};
    std::atomic<uint64_t> inference_completed_{0};
    std::atomic<uint64_t> inference_dropped_{0};
    std::atomic<uint64_t> inference_failures_{0};
    std::atomic<uint64_t> render_failures_{0};
    std::atomic<uint64_t> last_inference_us_{0};
    std::atomic<uint64_t> last_render_us_{0};
};

} // namespace cohavora::plugin
