// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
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

struct PackAssetLeaseHandle;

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
    VideoEffectImageView semantic_face_mask{}; // 256x144 RGBA8: R=FaceOval skin, G=under_eye/nasolabial, B=teeth, A=eye_brighten
    VideoEffectImageView background_image{};
    VideoEffectImageView lut_image{};
    uint32_t rotation_degrees = 0;
    int64_t timestamp_us = 0;
    float tracking_confidence_fade = 1.0f; // [0, 1] smooth staleness TTL fade (150ms->350ms)
    float backlight_lift = 0.0f;           // [0, 1] temporally damped face backlight lift
    float estimated_noise = 0.0f;          // [0, 1] low-light sensor noise level
    bool virtual_bg_privacy_shield = false; // Fail-closed heavy blur/solid bg when seg mask unavailable
    bool request_async_inference_sample = false; // Triggers 640x360 ping-pong GPU downsample slot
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

    [[nodiscard]] virtual bool SupportsCpuToNative() const noexcept {
        return false;
    }

    [[nodiscard]] virtual bool AppliesInputRotation() const noexcept {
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

    virtual bool ProcessCpuToNative(const cohavora_video_cpu_frame_v1& in_frame,
                                    const VideoEffectRenderInput& input,
                                    lk_native_frame_descriptor* out_frame,
                                    std::string* out_error = nullptr) {
        (void)in_frame;
        (void)input;
        (void)out_frame;
        if (out_error) {
            *out_error = "cpu_to_native_unsupported";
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

    // Non-blocking poll of the renderer's dual-slot 640x360 ping-pong async GPU downsample ring
    // (DX11 DO_NOT_WAIT staging / GL & GLES3 PBO). Returns true when a prior frame's RGBA8
    // sample is ready without stalling the capture/render thread.
    virtual bool PollAsyncInferenceCpuFrame(cohavora_video_cpu_frame_v1* out_lowres_frame,
                                            std::vector<uint8_t>& out_storage) {
        (void)out_lowres_frame;
        (void)out_storage;
        return false;
    }

    // Zero-copy Apple IOSurface CVPixelBuffer 640x360 async inference sample acquisition.
    // Caller assumes ownership via out_lowres_native->release_fn when true is returned.
    virtual bool AcquireAsyncInferenceNativeFrame(lk_native_frame_descriptor* out_lowres_native) {
        (void)out_lowres_native;
        return false;
    }

    virtual void ResetTemporalState() noexcept {}
    virtual void ReleaseResources() noexcept {}
};

struct VideoEffectPipelineOptions {
    uint32_t inference_width = 640;               // 640x360 preserves small-face landmarks for 256x256 V2 ROI crop
    uint32_t inference_height = 360;
    uint64_t seg_min_interval_us = 50000;         // ~20fps decoupled portrait segmentation cadence
    uint64_t step_down_threshold_us = 28000;      // >28ms steps down inference to 15fps
#if (defined(__OHOS__) || defined(COHAVORA_IS_OHOS)) && (defined(__x86_64__) || defined(_M_X64))
    // HarmonyOS x86_64 emulator ships a scalar-only libmindspore-lite.so (no AVX2/SSE SIMD),
    // so PP-HumanSeg 192 takes ~115ms on CPU; widen simulator-only breaker to 250ms while
    // release arm64-v8a devices and all other platforms retain the strict 80ms budget.
    uint64_t circuit_break_threshold_us = 250000;
#else
    uint64_t circuit_break_threshold_us = 80000;  // >80ms trips circuit breaker
#endif
    uint32_t max_consecutive_failures = 3;        // 3 consecutive failures trip breaker
    uint64_t throttled_interval_us = 60000;       // ~15fps gating (66.7ms nominal, 60ms tolerance)
    uint32_t recovery_fast_frames = 15;           // consecutive <=20ms frames to restore 30fps
    bool e2ee_required = false;
    bool enable_cpu_fallback = true;
    bool enable_on_demand_pack_download = true;
    std::string optimized_model_cache_dir;
    std::string runtime_search_dir;
};

// Computes even-aligned aspect-preserving dimensions capped by max_long_edge so
// portrait cameras (e.g. 720x960 -> 480x640) are not squashed into 16:9 640x360.
inline void ComputeAspectPreservingInferenceSize(
    uint32_t src_w,
    uint32_t src_h,
    uint32_t max_long_edge,
    uint32_t* out_w,
    uint32_t* out_h) noexcept {
    const uint32_t cap = std::max<uint32_t>(64u, max_long_edge & ~1u);
    if (src_w == 0u || src_h == 0u) {
        if (out_w) *out_w = cap;
        if (out_h) *out_h = std::max<uint32_t>(16u, ((cap * 9u) / 16u) & ~1u);
        return;
    }
    const uint32_t long_edge = std::max(src_w, src_h);
    double scale = 1.0;
    if (long_edge > cap) {
        scale = static_cast<double>(cap) / static_cast<double>(long_edge);
    }
    uint32_t w = static_cast<uint32_t>(std::lround(static_cast<double>(src_w) * scale));
    uint32_t h = static_cast<uint32_t>(std::lround(static_cast<double>(src_h) * scale));
    w = std::clamp<uint32_t>((w + 1u) & ~1u, 16u, cap);
    h = std::clamp<uint32_t>((h + 1u) & ~1u, 16u, cap);
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
}

struct VideoEffectPipelineDiagnostics {
    uint64_t frames_processed = 0;
    uint64_t frames_effect_rendered = 0;
    uint64_t frames_passed_through = 0;
    uint64_t privacy_shield_frames = 0;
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
    InferenceActivationMode activation_mode = InferenceActivationMode::Inactive;
    bool hardware_accelerated = false;
    bool pack_downloading = false;
    // A current model supplied a non-fallback input to the last successful
    // effect frame. Readiness alone is exposed by the separate flags below.
    bool real_model_active = false;
    bool segmentation_model_ready = false;
    bool face_detector_model_ready = false;
    bool face_landmark_model_ready = false;
    bool seg_model_v2_pphumanseg = false;
    uint32_t seg_mask_width = 0;
    uint32_t seg_mask_height = 0;
    bool seg_fallback_heuristic = false;
    float backlight_lift = 0.0f;
    float estimated_noise = 0.0f;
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
    void SetRuntimeSearchDir(std::string search_dir);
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
    [[nodiscard]] bool CanProcessCpuToNative() const noexcept;
    [[nodiscard]] bool IsPrivacyShieldRequired() const noexcept;
    [[nodiscard]] bool IsCircuitBroken() const noexcept {
        return circuit_broken_.load(std::memory_order_acquire);
    }
    [[nodiscard]] bool IsThrottledTo15Fps() const noexcept {
        return throttled_to_15fps_.load(std::memory_order_acquire);
    }

    // Clears cached face meshes / temporal EMA state on camera switch or topology change.
    void NotifySourceChanged() noexcept;

    // Triggers non-blocking on-demand download + Ed25519 verification of the configured vision pack.
    void TriggerVisionPackDownloadAsync();

    // Returns true and populates out_frame when an effect was applied.
    // Returns false to pass through the original frame unmodified (off, circuit-broken, or failure).
    bool ProcessCpuFrame(const cohavora_video_cpu_frame_v1& in_frame,
                         cohavora_video_cpu_frame_v1& out_frame);

    // Uploads a CPU frame to the GPU renderer and outputs a zero-readback native GPU handle.
    bool ProcessCpuToNativeFrame(const cohavora_video_cpu_frame_v1& in_frame,
                                 lk_native_frame_descriptor& out_frame);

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
        uint64_t source_generation = 0;
        bool need_seg = false;
        bool need_landmarks = false;
        uint32_t max_faces = kDefaultMaxReshapeFaces;
        FaceReshapeParams reshape_params{};
        FaceSemanticMaskParams semantic_params{};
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
                                 const VideoEffectConfig& cfg,
                                 bool apply_input_rotation);
    void PollRendererAsyncInference(IVideoEffectRenderer* renderer, const VideoEffectConfig& cfg);
    void ResolveInferenceCadence(int64_t timestamp_us,
                                 bool want_seg,
                                 bool want_lm,
                                 bool& out_need_seg,
                                 bool& out_need_lm) noexcept;
    void CheckGeometryOrTimestampReset(uint32_t width, uint32_t height, uint32_t rotation, int64_t ts_us);
    struct ActiveBackendHolder {
        std::unique_ptr<IInferenceBackend> backend;
        std::array<PackAssetLeaseHandle*, 3> pack_leases{nullptr, nullptr, nullptr};
        std::mutex exec_mutex;
        bool initialized = false;
        bool loaded_from_pack = false;
        bool from_injected = false;

        ~ActiveBackendHolder() noexcept {
            ShutdownAndCloseLeases();
        }
        void ShutdownAndCloseLeases() noexcept;
    };

    void MaybeTriggerOnDemandVisionPackDownloadLocked(const VideoEffectConfig& cfg);
    bool TryOpenVisionPackAssetsLocked(InferenceBackendKind kind,
                                       std::array<PackAssetLeaseHandle*, 3>& out_leases,
                                       InferenceModelAssets& out_assets);
    struct RenderModelUse {
        uint64_t segmentation = 0;
        uint64_t landmarks = 0;
    };
    RenderModelUse PopulateRenderInput(const VideoEffectConfig& cfg,
                             uint32_t rotation_degrees,
                             int64_t timestamp_us,
                             bool request_async_sample,
                             VideoEffectRenderInput& out_input,
                             std::shared_ptr<const FaceReshapeMeshOutput>& mesh_ref,
                             std::shared_ptr<const FaceSemanticMaskOutput>& sem_ref,
                             std::shared_ptr<const SegmentationResult>& seg_ref,
                             std::shared_ptr<const std::vector<uint8_t>>& bg_copy,
                             std::shared_ptr<const std::vector<uint8_t>>& lut_copy);
    void DownsampleToRgb24(const cohavora_video_cpu_frame_v1& src,
                           uint32_t dst_w,
                           uint32_t dst_h,
                           std::vector<uint8_t>& out_rgb24,
                           uint32_t apply_rotation_degrees = 0) const;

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
    std::shared_ptr<ActiveBackendHolder> active_backend_holder_;
    std::atomic<InferenceBackendKind> backend_kind_{InferenceBackendKind::Unknown};
    std::atomic<InferenceActivationMode> activation_mode_{InferenceActivationMode::Inactive};
    std::atomic<bool> hardware_accelerated_{false};
    std::atomic<bool> segmentation_model_ready_{false};
    std::atomic<bool> face_detector_model_ready_{false};
    std::atomic<bool> face_landmark_model_ready_{false};
    std::atomic<bool> seg_model_v2_pphumanseg_{false};
    std::atomic<bool> pack_download_in_flight_{false};
    std::atomic<bool> pack_download_cancel_{false};
    std::atomic<uint64_t> pack_ready_generation_{0};
    uint64_t loaded_pack_generation_ = 0;
    std::atomic<uint64_t> runtime_dir_generation_{0};
    uint64_t loaded_runtime_dir_generation_ = 0;
    std::chrono::steady_clock::time_point last_pack_download_attempt_{};
    bool has_pack_download_attempt_ = false;
    std::thread pack_download_thread_;
    std::atomic<bool> pipeline_stopped_{false};

    mutable std::mutex cadence_mutex_;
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
    std::vector<uint8_t> async_poll_rgba_storage_;
    uint32_t last_input_width_ = 0;
    uint32_t last_input_height_ = 0;
    uint32_t last_input_rotation_ = 0;
    int64_t last_input_ts_us_ = -1;
    int64_t last_seg_submitted_ts_us_ = -1;
    std::chrono::steady_clock::time_point last_seg_submitted_wall_{};
    bool has_last_seg_submitted_wall_ = false;
    bool last_staggered_was_seg_ = false;

    // Worker-only solver & scratch (freed with swap() on Stop).
    FaceReshapeMeshSolver mesh_solver_{};
    FaceSemanticMaskGenerator semantic_mask_gen_{};
    int64_t last_landmark_ts_us_ = -1;
    std::vector<InferencePoint2f> solver_points_tmp_;

    std::atomic<uint64_t> source_generation_{0};
    // Invalidate both queued results and late render completions on a model
    // or camera change. Zero always means no real model contribution.
    std::atomic<uint64_t> model_epoch_{1};
    std::atomic<uint64_t> rendered_model_epoch_{0};
    uint64_t seg_model_epoch_ = 0;  // result_mutex_, paired with each snapshot
    uint64_t mesh_model_epoch_ = 0;
    uint64_t semantic_model_epoch_ = 0;
    mutable std::mutex result_mutex_;
    std::shared_ptr<const SegmentationResult> latest_seg_result_;
    int64_t latest_seg_ts_us_ = -1;
    uint64_t latest_seg_revision_ = 0;
    std::shared_ptr<const FaceReshapeMeshOutput> latest_mesh_;
    int64_t latest_mesh_ts_us_ = -1;
    std::shared_ptr<const FaceSemanticMaskOutput> latest_semantic_mask_;
    uint64_t latest_semantic_mask_rev_ = 0;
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
    std::atomic<uint64_t> privacy_shield_frames_{0};
    std::atomic<uint64_t> inference_submitted_{0};
    std::atomic<uint64_t> inference_completed_{0};
    std::atomic<uint64_t> inference_dropped_{0};
    std::atomic<uint64_t> inference_failures_{0};
    std::atomic<uint64_t> render_failures_{0};
    std::atomic<uint64_t> last_inference_us_{0};
    std::atomic<uint64_t> last_render_us_{0};
};

} // namespace cohavora::plugin
