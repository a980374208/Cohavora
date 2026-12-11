// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/video/video_effect_pipeline.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <utility>

#include "src/plugin/plugin_safe_mode.h"

namespace cohavora::plugin {
namespace {

uint64_t ElapsedUsSince(const std::chrono::steady_clock::time_point& t0) noexcept {
    const auto dt = std::chrono::steady_clock::now() - t0;
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(dt).count();
    return us > 0 ? static_cast<uint64_t>(us) : 0ULL;
}

uint32_t NativeKindToEffectCap(uint32_t frame_kind) noexcept {
    switch (frame_kind) {
        case LK_NATIVE_FRAME_DX11_SHARED_NV12:
            return COHAVORA_VIDEO_EFFECT_CAP_DX11_NATIVE;
        case LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER:
        case LK_NATIVE_FRAME_OHOS_NATIVEBUFFER:
            return COHAVORA_VIDEO_EFFECT_CAP_GLES3_NATIVE;
        case LK_NATIVE_FRAME_LINUX_DMABUF:
            return COHAVORA_VIDEO_EFFECT_CAP_DMABUF_NATIVE;
        case LK_NATIVE_FRAME_METAL_CVPIXELBUFFER:
            return COHAVORA_VIDEO_EFFECT_CAP_METAL_NATIVE;
        default:
            return 0;
    }
}

void SampleCpuPixelRgb(const cohavora_video_cpu_frame_v1& frame,
                       uint32_t sx,
                       uint32_t sy,
                       uint8_t& out_r,
                       uint8_t& out_g,
                       uint8_t& out_b) noexcept {
    const uint32_t x = std::min(sx, frame.width - 1u);
    const uint32_t y = std::min(sy, frame.height - 1u);
    if (frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA &&
        frame.plane_count >= 1 && frame.planes[0].data != nullptr) {
        const uint8_t* p =
            frame.planes[0].data + size_t{y} * frame.planes[0].stride_bytes + size_t{x} * 4u;
        out_r = p[0];
        out_g = p[1];
        out_b = p[2];
        return;
    }
    if (frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12 &&
        frame.plane_count >= 2 &&
        frame.planes[0].data != nullptr && frame.planes[1].data != nullptr) {
        const int y_val = static_cast<int>(
            frame.planes[0].data[size_t{y} * frame.planes[0].stride_bytes + x]);
        const uint8_t* uv = frame.planes[1].data +
                            size_t{y / 2u} * frame.planes[1].stride_bytes + size_t{x & ~1u};
        const int u = static_cast<int>(uv[0]) - 128;
        const int v = static_cast<int>(uv[1]) - 128;
        const int c = y_val - 16;
        out_r = static_cast<uint8_t>(std::clamp((298 * c + 409 * v + 128) >> 8, 0, 255));
        out_g = static_cast<uint8_t>(std::clamp((298 * c - 100 * u - 208 * v + 128) >> 8, 0, 255));
        out_b = static_cast<uint8_t>(std::clamp((298 * c + 516 * u + 128) >> 8, 0, 255));
        return;
    }
    if (frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420 &&
        frame.plane_count >= 3 &&
        frame.planes[0].data != nullptr &&
        frame.planes[1].data != nullptr &&
        frame.planes[2].data != nullptr) {
        const int y_val = static_cast<int>(
            frame.planes[0].data[size_t{y} * frame.planes[0].stride_bytes + x]);
        const uint32_t ux = x / 2u;
        const uint32_t uy = y / 2u;
        const int u = static_cast<int>(
            frame.planes[1].data[size_t{uy} * frame.planes[1].stride_bytes + ux]) - 128;
        const int v = static_cast<int>(
            frame.planes[2].data[size_t{uy} * frame.planes[2].stride_bytes + ux]) - 128;
        const int c = y_val - 16;
        out_r = static_cast<uint8_t>(std::clamp((298 * c + 409 * v + 128) >> 8, 0, 255));
        out_g = static_cast<uint8_t>(std::clamp((298 * c - 100 * u - 208 * v + 128) >> 8, 0, 255));
        out_b = static_cast<uint8_t>(std::clamp((298 * c + 516 * u + 128) >> 8, 0, 255));
        return;
    }
    out_r = 0;
    out_g = 0;
    out_b = 0;
}

uint8_t RgbToY(uint8_t r, uint8_t g, uint8_t b) noexcept {
    const int y = ((66 * r + 129 * g + 25 * b + 128) >> 8) + 16;
    return static_cast<uint8_t>(std::clamp(y, 16, 235));
}

void RgbToUv(uint8_t r, uint8_t g, uint8_t b, uint8_t& out_u, uint8_t& out_v) noexcept {
    const int u = ((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128;
    const int v = ((112 * r - 94 * g - 18 * b + 128) >> 8) + 128;
    out_u = static_cast<uint8_t>(std::clamp(u, 16, 240));
    out_v = static_cast<uint8_t>(std::clamp(v, 16, 240));
}

bool ValidateCpuFrameInput(const cohavora_video_cpu_frame_v1& frame) noexcept {
    if (frame.struct_size != sizeof(cohavora_video_cpu_frame_v1) ||
        frame.width == 0 || frame.height == 0) {
        return false;
    }
    const uint32_t cw = (frame.width + 1u) / 2u;
    const uint32_t ch = (frame.height + 1u) / 2u;
    if (frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA) {
        return frame.plane_count >= 1 &&
               frame.planes[0].data != nullptr &&
               frame.planes[0].stride_bytes >= frame.width * 4u;
    }
    if (frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12) {
        return frame.plane_count >= 2 &&
               frame.planes[0].data != nullptr &&
               frame.planes[1].data != nullptr &&
               frame.planes[0].stride_bytes >= frame.width &&
               frame.planes[1].stride_bytes >= cw * 2u &&
               (frame.planes[1].height_samples == 0 || frame.planes[1].height_samples >= ch);
    }
    if (frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420) {
        return frame.plane_count >= 3 &&
               frame.planes[0].data != nullptr &&
               frame.planes[1].data != nullptr &&
               frame.planes[2].data != nullptr &&
               frame.planes[0].stride_bytes >= frame.width &&
               frame.planes[1].stride_bytes >= cw &&
               frame.planes[2].stride_bytes >= cw;
    }
    return false;
}

void CopyPlaneRowsLocal(uint8_t* dst,
                        uint32_t dst_stride,
                        const uint8_t* src,
                        uint32_t src_stride,
                        uint32_t rows,
                        uint32_t row_bytes) noexcept {
    for (uint32_t y = 0; y < rows; ++y) {
        std::memcpy(dst + size_t{y} * dst_stride, src + size_t{y} * src_stride, row_bytes);
    }
}

uint8_t SampleBilinearMask(const VideoEffectMaskView& mask,
                           uint32_t dst_x,
                           uint32_t dst_y,
                           uint32_t dst_w,
                           uint32_t dst_h,
                           float feather) noexcept {
    if (!mask.data || mask.width == 0 || mask.height == 0 || dst_w == 0 || dst_h == 0) {
        return 255u;
    }
    const uint32_t stride = mask.stride_bytes > 0 ? mask.stride_bytes : mask.width;
    const float fx = ((static_cast<float>(dst_x) + 0.5f) / static_cast<float>(dst_w)) *
                     static_cast<float>(mask.width) - 0.5f;
    const float fy = ((static_cast<float>(dst_y) + 0.5f) / static_cast<float>(dst_h)) *
                     static_cast<float>(mask.height) - 0.5f;
    const float cx = std::clamp(fx, 0.0f, static_cast<float>(mask.width - 1u));
    const float cy = std::clamp(fy, 0.0f, static_cast<float>(mask.height - 1u));
    const uint32_t x0 = static_cast<uint32_t>(cx);
    const uint32_t y0 = static_cast<uint32_t>(cy);
    const uint32_t x1 = std::min(x0 + 1u, mask.width - 1u);
    const uint32_t y1 = std::min(y0 + 1u, mask.height - 1u);
    const float tx = cx - static_cast<float>(x0);
    const float ty = cy - static_cast<float>(y0);

    const float v00 = static_cast<float>(mask.data[size_t{y0} * stride + x0]);
    const float v10 = static_cast<float>(mask.data[size_t{y0} * stride + x1]);
    const float v01 = static_cast<float>(mask.data[size_t{y1} * stride + x0]);
    const float v11 = static_cast<float>(mask.data[size_t{y1} * stride + x1]);
    const float top = v00 + (v10 - v00) * tx;
    const float bot = v01 + (v11 - v01) * tx;
    float alpha = (top + (bot - top) * ty) / 255.0f;

    const float edge_width = 0.08f + 0.25f * std::clamp(feather, 0.0f, 1.0f);
    const float low = std::max(0.0f, 0.5f - edge_width);
    const float high = std::min(1.0f, 0.5f + edge_width);
    if (high > low + 1e-4f) {
        const float t = std::clamp((alpha - low) / (high - low), 0.0f, 1.0f);
        alpha = t * t * (3.0f - 2.0f * t);
    }
    return static_cast<uint8_t>(std::clamp(std::lround(alpha * 255.0f), 0L, 255L));
}

void BoxBlurPlane2D(const uint8_t* src,
                    uint32_t src_stride,
                    uint8_t* dst,
                    uint32_t dst_stride,
                    uint8_t* tmp,
                    uint32_t w,
                    uint32_t h,
                    uint32_t radius) noexcept {
    if (w == 0 || h == 0 || radius == 0) {
        CopyPlaneRowsLocal(dst, dst_stride, src, src_stride, h, w);
        return;
    }
    const uint32_t r = std::min<uint32_t>(radius, 12u);
    // Horizontal pass into tmp (stride = w)
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* row = src + size_t{y} * src_stride;
        uint8_t* out_row = tmp + size_t{y} * w;
        uint32_t sum = 0;
        uint32_t count = 0;
        for (uint32_t x = 0; x <= std::min(r, w - 1u); ++x) {
            sum += row[x];
            ++count;
        }
        for (uint32_t x = 0; x < w; ++x) {
            out_row[x] = static_cast<uint8_t>(sum / std::max<uint32_t>(1u, count));
            if (x + r + 1u < w) {
                sum += row[x + r + 1u];
                ++count;
            }
            if (x >= r) {
                sum -= row[x - r];
                --count;
            }
        }
    }
    // Vertical pass into dst
    for (uint32_t x = 0; x < w; ++x) {
        uint32_t sum = 0;
        uint32_t count = 0;
        for (uint32_t y = 0; y <= std::min(r, h - 1u); ++y) {
            sum += tmp[size_t{y} * w + x];
            ++count;
        }
        for (uint32_t y = 0; y < h; ++y) {
            dst[size_t{y} * dst_stride + x] =
                static_cast<uint8_t>(sum / std::max<uint32_t>(1u, count));
            if (y + r + 1u < h) {
                sum += tmp[size_t{y + r + 1u} * w + x];
                ++count;
            }
            if (y >= r) {
                sum -= tmp[size_t{y - r} * w + x];
                --count;
            }
        }
    }
}

} // namespace

void VideoEffectPipeline::ExternalPluginInstanceState::Release() noexcept {
    if (desc && instance) {
        if (activated && desc->deactivate) {
            try {
                desc->deactivate(instance);
            } catch (...) {
            }
        }
        if (desc->destroy_instance) {
            try {
                desc->destroy_instance(instance);
            } catch (...) {
            }
        }
    }
    plugin_id.clear();
    desc = nullptr;
    instance = nullptr;
    activated = false;
    last_params_json.clear();
    lease.Release();
}

VideoEffectPipeline::VideoEffectPipeline(
    std::shared_ptr<VideoEffectController> controller,
    VideoEffectPipelineOptions options)
    : controller_(controller ? std::move(controller) : std::make_shared<VideoEffectController>()),
      options_(std::move(options)) {
    e2ee_required_.store(options_.e2ee_required, std::memory_order_release);
}

VideoEffectPipeline::~VideoEffectPipeline() {
    Stop();
}

void VideoEffectPipeline::SetController(std::shared_ptr<VideoEffectController> controller) {
    if (controller) {
        controller_ = std::move(controller);
    }
}

void VideoEffectPipeline::SetRenderer(std::shared_ptr<IVideoEffectRenderer> renderer) {
    std::lock_guard<std::mutex> lock(renderer_mutex_);
    if (renderer_ && renderer_ != renderer) {
        renderer_->ReleaseResources();
    }
    renderer_ = std::move(renderer);
    renderer_warmed_up_.store(false, std::memory_order_release);
}

void VideoEffectPipeline::SetInferenceBackend(std::unique_ptr<IInferenceBackend> backend) {
    std::lock_guard<std::mutex> lock(backend_mutex_);
    if (active_backend_) {
        active_backend_->Shutdown();
        active_backend_.reset();
    }
    injected_backend_ = std::move(backend);
    backend_initialized_ = false;
    backend_kind_ = InferenceBackendKind::Unknown;
    hardware_accelerated_ = false;
}

void VideoEffectPipeline::SetE2eeRequired(bool required) noexcept {
    e2ee_required_.store(required, std::memory_order_release);
    if (!required) {
        return;
    }
    try {
        std::lock_guard<std::mutex> lock(plugin_mutex_);
        if (ext_plugin_.instance && !ext_plugin_.plugin_id.empty()) {
            const auto catalog = PluginHost::Instance().ListCatalog();
            bool is_builtin = false;
            bool is_signed = false;
            for (const auto& entry : catalog) {
                if (entry.plugin_id == ext_plugin_.plugin_id) {
                    is_builtin = entry.is_builtin;
                    is_signed = entry.is_signed_verified;
                    break;
                }
            }
            if (PluginSafeMode::Instance().CheckAdmission(
                    ext_plugin_.plugin_id, is_builtin, is_signed, /*e2ee_required=*/true) !=
                COHAVORA_PLUGIN_OK) {
                ext_plugin_.Release();
            }
        }
    } catch (...) {
    }
}

void VideoEffectPipeline::SetBackgroundImageRgba(
    const uint8_t* rgba,
    uint32_t width,
    uint32_t height,
    uint32_t stride_bytes,
    std::string_view source_key) {
    if (!rgba || width == 0 || height == 0 || stride_bytes < width * 4u) {
        return;
    }
    const size_t row_bytes = size_t{width} * 4u;
    auto copy = std::make_shared<std::vector<uint8_t>>(row_bytes * height);
    for (uint32_t y = 0; y < height; ++y) {
        std::memcpy(copy->data() + size_t{y} * row_bytes, rgba + size_t{y} * stride_bytes, row_bytes);
    }
    std::lock_guard<std::mutex> lock(result_mutex_);
    bg_image_rgba_ = std::move(copy);
    bg_source_key_.assign(source_key);
    bg_image_w_ = width;
    bg_image_h_ = height;
    ++bg_image_rev_;
}

void VideoEffectPipeline::ClearBackgroundImage() noexcept {
    std::lock_guard<std::mutex> lock(result_mutex_);
    bg_image_rgba_.reset();
    bg_source_key_.clear();
    bg_image_w_ = 0;
    bg_image_h_ = 0;
    ++bg_image_rev_;
}

bool VideoEffectPipeline::MatchesBackgroundSourceKey(std::string_view source_key) const noexcept {
    if (source_key.empty()) {
        return false;
    }
    std::lock_guard<std::mutex> lock(result_mutex_);
    return bg_image_rgba_ != nullptr && bg_source_key_ == source_key;
}

bool VideoEffectPipeline::HasBackgroundImage() const noexcept {
    std::lock_guard<std::mutex> lock(result_mutex_);
    return bg_image_rgba_ != nullptr;
}

void VideoEffectPipeline::SetLutImageRgba(
    const uint8_t* rgba,
    uint32_t width,
    uint32_t height,
    uint32_t stride_bytes) {
    if (!rgba || width == 0 || height == 0 || stride_bytes < width * 4u) {
        return;
    }
    const size_t row_bytes = size_t{width} * 4u;
    auto copy = std::make_shared<std::vector<uint8_t>>(row_bytes * height);
    for (uint32_t y = 0; y < height; ++y) {
        std::memcpy(copy->data() + size_t{y} * row_bytes, rgba + size_t{y} * stride_bytes, row_bytes);
    }
    std::lock_guard<std::mutex> lock(result_mutex_);
    lut_image_rgba_ = std::move(copy);
    lut_image_w_ = width;
    lut_image_h_ = height;
    ++lut_image_rev_;
}

void VideoEffectPipeline::ClearLutImage() noexcept {
    std::lock_guard<std::mutex> lock(result_mutex_);
    lut_image_rgba_.reset();
    lut_image_w_ = 0;
    lut_image_h_ = 0;
    ++lut_image_rev_;
}

void VideoEffectPipeline::Start() {
    EnsureWorkerStarted();
}

bool VideoEffectPipeline::NeedsAsyncShutdown() const noexcept {
    if (frames_effect_rendered_.load(std::memory_order_acquire) != 0u ||
        render_failures_.load(std::memory_order_acquire) != 0u ||
        inference_submitted_.load(std::memory_order_acquire) != 0u) {
        return true;
    }
    {
        std::lock_guard<std::mutex> lock(mailbox_mutex_);
        if (worker_running_ || inference_thread_.joinable()) {
            return true;
        }
    }
    {
        std::lock_guard<std::mutex> lock(plugin_mutex_);
        if (ext_plugin_.instance != nullptr || ext_plugin_.activated) {
            return true;
        }
    }
    return false;
}

void VideoEffectPipeline::Stop() noexcept {
    try {
        {
            std::lock_guard<std::mutex> lock(mailbox_mutex_);
            worker_stopping_ = true;
            pending_slot_.has_frame = false;
            std::vector<uint8_t>{}.swap(pending_slot_.rgb24);
        }
        mailbox_cv_.notify_all();
        if (inference_thread_.joinable() &&
            inference_thread_.get_id() != std::this_thread::get_id()) {
            inference_thread_.join();
        }
        {
            std::lock_guard<std::mutex> lock(mailbox_mutex_);
            worker_running_ = false;
            worker_stopping_ = false;
            last_submitted_ts_us_ = -1;
            has_last_submitted_wall_ = false;
        }
        {
            std::lock_guard<std::mutex> lock(plugin_mutex_);
            ext_plugin_.Release();
        }
        {
            std::lock_guard<std::mutex> lock(renderer_mutex_);
            if (renderer_) {
                renderer_->ReleaseResources();
            }
            renderer_warmed_up_.store(false, std::memory_order_release);
        }
        {
            std::lock_guard<std::mutex> lock(backend_mutex_);
            if (active_backend_) {
                active_backend_->Shutdown();
                if (!injected_backend_) {
                    injected_backend_ = std::move(active_backend_);
                } else {
                    active_backend_.reset();
                }
            }
            backend_initialized_ = false;
        }
        ReleaseAllStagingBuffersLocked();
    } catch (...) {
    }
}

void VideoEffectPipeline::ReleaseAllStagingBuffersLocked() noexcept {
    std::vector<uint8_t>{}.swap(capture_downsample_rgb24_);
    std::vector<InferencePoint2f>{}.swap(solver_points_tmp_);
    std::vector<uint8_t>{}.swap(cpu_out_storage_);
    std::vector<uint8_t>{}.swap(cpu_temp_storage_);
    std::vector<uint8_t>{}.swap(cpu_mask_upsampled_);
    mesh_solver_.Reset();

    std::lock_guard<std::mutex> rlock(result_mutex_);
    latest_seg_result_.ReleaseStorage();
    latest_seg_revision_ = 0;
    latest_mesh_ = FaceReshapeMeshOutput{};
    has_latest_mesh_ = false;
}

void VideoEffectPipeline::ResetCircuitBreakerAtomic() const noexcept {
    circuit_broken_.store(false, std::memory_order_release);
    circuit_broken_config_rev_.store(0, std::memory_order_release);
    consecutive_inference_failures_.store(0, std::memory_order_release);
    consecutive_render_failures_.store(0, std::memory_order_release);
    throttled_to_15fps_.store(false, std::memory_order_release);
    consecutive_fast_inferences_.store(0, std::memory_order_release);
}

void VideoEffectPipeline::ResetCircuitBreaker() noexcept {
    ResetCircuitBreakerAtomic();
}

bool VideoEffectPipeline::ShouldProcess() const noexcept {
    if (!controller_) {
        return false;
    }
    const VideoEffectConfig cfg = controller_->GetConfig();
    if (!cfg.HasAnyActiveEffect()) {
        if (circuit_broken_.load(std::memory_order_acquire)) {
            ResetCircuitBreakerAtomic();
        }
        return false;
    }
    if (circuit_broken_.load(std::memory_order_acquire)) {
        if (controller_->GetRevision() !=
            circuit_broken_config_rev_.load(std::memory_order_acquire)) {
            ResetCircuitBreakerAtomic();
            return true;
        }
        return false;
    }
    return true;
}

bool VideoEffectPipeline::CanProcessNativeFrame(uint32_t frame_kind) const noexcept {
    if (!ShouldProcess()) {
        return false;
    }
    const VideoEffectConfig cfg = controller_->GetConfig();
    if (cfg.IsExternalPluginActive()) {
        auto lease = PluginHost::Instance().AcquireLease();
        const auto* desc = PluginHost::Instance().FindVideoProcessor(
            cfg.external_plugin.active_plugin_id);
        const uint32_t cap = NativeKindToEffectCap(frame_kind);
        if (desc && desc->process_native_frame && (desc->supported_frame_caps & cap) != 0) {
            return true;
        }
    }
    std::lock_guard<std::mutex> lock(renderer_mutex_);
    return renderer_ && renderer_->SupportsNativeFrameKind(frame_kind);
}

void VideoEffectPipeline::EnsureWorkerStarted() {
    std::lock_guard<std::mutex> lock(mailbox_mutex_);
    if (worker_running_) {
        return;
    }
    worker_stopping_ = false;
    worker_running_ = true;
    inference_thread_ = std::thread([this]() { InferenceWorkerLoop(); });
}

void VideoEffectPipeline::InferenceWorkerLoop() {
    PendingInferenceSlot local_slot;
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(mailbox_mutex_);
            mailbox_cv_.wait(lock, [this]() {
                return worker_stopping_ || pending_slot_.has_frame;
            });
            if (worker_stopping_) {
                break;
            }
            local_slot.has_frame = pending_slot_.has_frame;
            local_slot.width = pending_slot_.width;
            local_slot.height = pending_slot_.height;
            local_slot.timestamp_us = pending_slot_.timestamp_us;
            local_slot.frame_index = pending_slot_.frame_index;
            local_slot.need_seg = pending_slot_.need_seg;
            local_slot.need_landmarks = pending_slot_.need_landmarks;
            local_slot.max_faces = pending_slot_.max_faces;
            local_slot.reshape_params = pending_slot_.reshape_params;
            local_slot.rgb24.swap(pending_slot_.rgb24);
            pending_slot_.has_frame = false;
        }
        if (local_slot.has_frame) {
            RunSingleInferenceStep(local_slot);
            local_slot.has_frame = false;
        }
    }
    std::vector<uint8_t>{}.swap(local_slot.rgb24);
}

void VideoEffectPipeline::RunSingleInferenceStep(PendingInferenceSlot& slot) {
    if (circuit_broken_.load(std::memory_order_acquire)) {
        return;
    }

    IInferenceBackend* backend = nullptr;
    {
        std::lock_guard<std::mutex> lock(backend_mutex_);
        if (!active_backend_) {
            if (injected_backend_) {
                active_backend_ = std::move(injected_backend_);
            } else {
                active_backend_ = CreatePlatformInferenceBackend();
            }
        }
        if (active_backend_ && !backend_initialized_) {
            InferenceSessionOptions opts;
            opts.seg_input_width = options_.inference_width;
            opts.seg_input_height = options_.inference_height;
            std::string err;
            backend_initialized_ = active_backend_->Initialize(opts, InferenceModelAssets{}, &err);
            const auto info = active_backend_->Info();
            backend_kind_ = info.backend_kind;
            hardware_accelerated_ = info.hardware_accelerated;
        }
        backend = backend_initialized_ ? active_backend_.get() : nullptr;
    }

    if (!backend) {
        RecordFailure(true);
        return;
    }

    InferenceFrameView view;
    view.data[0] = slot.rgb24.data();
    view.stride_bytes[0] = slot.width * 3u;
    view.width = slot.width;
    view.height = slot.height;
    view.format = InferencePixelFormat::Rgb24;
    view.timestamp_us = slot.timestamp_us;
    view.frame_index = slot.frame_index;

    const auto t0 = std::chrono::steady_clock::now();
    bool any_ok = true;
    SegmentationResult seg_res;
    FaceLandmarksResult lm_res;
    bool ran_seg = false;
    bool ran_lm = false;

    try {
        if (slot.need_seg) {
            ran_seg = true;
            std::string err;
            if (!backend->RunSegmentation(view, seg_res, &err)) {
                any_ok = false;
            }
        }
        if (any_ok && slot.need_landmarks) {
            ran_lm = true;
            std::string err;
            if (!backend->RunFaceLandmarks(view, lm_res, &err)) {
                any_ok = false;
            }
        }
    } catch (...) {
        any_ok = false;
    }

    const uint64_t elapsed_us = ElapsedUsSince(t0);
    last_inference_us_.store(elapsed_us, std::memory_order_release);

    if (!any_ok) {
        RecordFailure(true);
        return;
    }

    inference_completed_.fetch_add(1, std::memory_order_relaxed);
    RecordSuccess(elapsed_us, true);
    if (circuit_broken_.load(std::memory_order_acquire)) {
        return;
    }

    FaceReshapeMeshOutput solved_mesh;
    bool has_mesh = false;
    if (ran_lm && lm_res.detected && !lm_res.points.empty()) {
        solver_points_tmp_.resize(lm_res.points.size());
        // Interleaved xy buffer stored as pairs inside float array via temporary vector-free pointer?
        // FaceLandmarkView takes interleaved float* xy; convert in a small fixed stack/member buffer.
        std::vector<float> xy;
        xy.resize(lm_res.points.size() * 2u);
        for (size_t i = 0; i < lm_res.points.size(); ++i) {
            xy[i * 2u + 0u] = lm_res.points[i].x;
            xy[i * 2u + 1u] = lm_res.points[i].y;
        }
        FaceLandmarkView lm_view;
        lm_view.points_xy = xy.data();
        lm_view.point_count = static_cast<uint32_t>(lm_res.points.size());
        lm_view.yaw_deg = lm_res.yaw_deg;
        lm_view.confidence = lm_res.confidence;
        lm_view.face_id = 1;
        lm_view.format = FaceLandmarkFormat::Auto;

        mesh_solver_.SetMaxFaces(slot.max_faces);
        has_mesh = mesh_solver_.SolveStabilized(
            &lm_view, 1, slot.reshape_params, 1.0f / 30.0f, &solved_mesh);
    }

    std::lock_guard<std::mutex> lock(result_mutex_);
    if (ran_seg) {
        latest_seg_result_ = std::move(seg_res);
        ++latest_seg_revision_;
    }
    if (ran_lm) {
        if (has_mesh) {
            latest_mesh_ = solved_mesh;
            has_latest_mesh_ = true;
        } else if (!lm_res.detected) {
            has_latest_mesh_ = false;
        }
    }
}

bool VideoEffectPipeline::ShouldSubmitForCadence(int64_t timestamp_us) noexcept {
    if (!throttled_to_15fps_.load(std::memory_order_acquire)) {
        if (timestamp_us > 0) {
            last_submitted_ts_us_ = timestamp_us;
        }
        last_submitted_wall_ = std::chrono::steady_clock::now();
        has_last_submitted_wall_ = true;
        return true;
    }

    if (timestamp_us > 0 && last_submitted_ts_us_ >= 0 && timestamp_us >= last_submitted_ts_us_) {
        const uint64_t dt_us = static_cast<uint64_t>(timestamp_us - last_submitted_ts_us_);
        if (dt_us < options_.throttled_interval_us) {
            return false;
        }
        last_submitted_ts_us_ = timestamp_us;
        return true;
    }

    const auto now = std::chrono::steady_clock::now();
    if (has_last_submitted_wall_) {
        const auto dt_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(now - last_submitted_wall_).count());
        if (dt_us < options_.throttled_interval_us) {
            return false;
        }
    }
    last_submitted_wall_ = now;
    has_last_submitted_wall_ = true;
    if (timestamp_us > 0) {
        last_submitted_ts_us_ = timestamp_us;
    }
    return true;
}

void VideoEffectPipeline::DownsampleToRgb24(const cohavora_video_cpu_frame_v1& src,
                                            uint32_t dst_w,
                                            uint32_t dst_h,
                                            std::vector<uint8_t>& out_rgb24) const {
    out_rgb24.resize(size_t{dst_w} * dst_h * 3u);
    for (uint32_t dy = 0; dy < dst_h; ++dy) {
        const uint32_t sy = std::min(
            src.height - 1u,
            static_cast<uint32_t>((uint64_t{dy} * src.height) / dst_h));
        for (uint32_t dx = 0; dx < dst_w; ++dx) {
            const uint32_t sx = std::min(
                src.width - 1u,
                static_cast<uint32_t>((uint64_t{dx} * src.width) / dst_w));
            uint8_t r = 0, g = 0, b = 0;
            SampleCpuPixelRgb(src, sx, sy, r, g, b);
            const size_t idx = (size_t{dy} * dst_w + dx) * 3u;
            out_rgb24[idx + 0] = r;
            out_rgb24[idx + 1] = g;
            out_rgb24[idx + 2] = b;
        }
    }
}

void VideoEffectPipeline::MaybeSubmitCpuInference(const cohavora_video_cpu_frame_v1& frame,
                                                  const VideoEffectConfig& cfg) {
    const bool need_seg = cfg.RequiresPortraitSegmentation();
    const bool need_lm = cfg.RequiresFaceLandmarks();
    if (!need_seg && !need_lm) {
        return;
    }
    if (!ShouldSubmitForCadence(frame.timestamp_us)) {
        return;
    }

    EnsureWorkerStarted();

    const uint32_t inf_w = std::max<uint32_t>(16u, options_.inference_width);
    const uint32_t inf_h = std::max<uint32_t>(16u, options_.inference_height);
    DownsampleToRgb24(frame, inf_w, inf_h, capture_downsample_rgb24_);

    // Never block capture thread: try_to_lock drops rather than stalling capture.
    std::unique_lock<std::mutex> lock(mailbox_mutex_, std::try_to_lock);
    if (!lock.owns_lock()) {
        inference_dropped_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (worker_stopping_) {
        return;
    }
    if (pending_slot_.has_frame) {
        inference_dropped_.fetch_add(1, std::memory_order_relaxed);
    }
    pending_slot_.has_frame = true;
    pending_slot_.width = inf_w;
    pending_slot_.height = inf_h;
    pending_slot_.timestamp_us = frame.timestamp_us;
    pending_slot_.frame_index = ++next_frame_index_;
    pending_slot_.need_seg = need_seg;
    pending_slot_.need_landmarks = need_lm;
    pending_slot_.max_faces = cfg.reshape.max_faces;
    pending_slot_.reshape_params = cfg.reshape.params;
    pending_slot_.rgb24.swap(capture_downsample_rgb24_);
    inference_submitted_.fetch_add(1, std::memory_order_relaxed);
    lock.unlock();
    mailbox_cv_.notify_one();
}

void VideoEffectPipeline::SubmitInferenceHintFrame(const cohavora_video_cpu_frame_v1& lowres_cpu_frame) {
    if (!controller_ || circuit_broken_.load(std::memory_order_acquire)) {
        return;
    }
    if (!ValidateCpuFrameInput(lowres_cpu_frame)) {
        return;
    }
    const VideoEffectConfig cfg = controller_->GetConfig();
    if (!cfg.HasAnyActiveEffect()) {
        return;
    }
    MaybeSubmitCpuInference(lowres_cpu_frame, cfg);
}

bool VideoEffectPipeline::EnsureExternalPluginLocked(const VideoEffectConfig& cfg) {
    const std::string& desired_id = cfg.external_plugin.active_plugin_id;
    if (desired_id.empty()) {
        ext_plugin_.Release();
        return false;
    }

    auto& host = PluginHost::Instance();
    const bool e2ee_req = e2ee_required_.load(std::memory_order_acquire);

    const auto is_admitted = [&]() -> bool {
        const auto catalog = host.ListCatalog();
        bool is_builtin = false;
        bool is_signed = false;
        for (const auto& entry : catalog) {
            if (entry.plugin_id == desired_id) {
                is_builtin = entry.is_builtin;
                is_signed = entry.is_signed_verified;
                break;
            }
        }
        return PluginSafeMode::Instance().CheckAdmission(
                   desired_id, is_builtin, is_signed, e2ee_req) == COHAVORA_PLUGIN_OK;
    };

    if (ext_plugin_.instance && ext_plugin_.plugin_id == desired_id) {
        if (!is_admitted()) {
            ext_plugin_.Release();
            return false;
        }
        if (ext_plugin_.desc && ext_plugin_.desc->update_parameters_json &&
            ext_plugin_.last_params_json != cfg.external_plugin.plugin_params_json) {
            if (ext_plugin_.desc->update_parameters_json(
                    ext_plugin_.instance,
                    cfg.external_plugin.plugin_params_json.c_str()) == COHAVORA_PLUGIN_OK) {
                ext_plugin_.last_params_json = cfg.external_plugin.plugin_params_json;
            }
        }
        return true;
    }

    ext_plugin_.Release();

    auto lease = host.AcquireLease();
    const auto* desc = host.FindVideoProcessor(desired_id);
    if (!desc) {
        return false;
    }
    if (!is_admitted()) {
        return false;
    }

    void* inst = nullptr;
    if (!desc->create_instance ||
        desc->create_instance(
            cfg.external_plugin.plugin_params_json.c_str(), &inst, desc->descriptor_ctx) !=
            COHAVORA_PLUGIN_OK ||
        !inst) {
        return false;
    }
    if (desc->activate && desc->activate(inst) != COHAVORA_PLUGIN_OK) {
        if (desc->destroy_instance) {
            desc->destroy_instance(inst);
        }
        return false;
    }

    ext_plugin_.plugin_id = desired_id;
    ext_plugin_.lease = std::move(lease);
    ext_plugin_.desc = desc;
    ext_plugin_.instance = inst;
    ext_plugin_.activated = true;
    ext_plugin_.last_params_json = cfg.external_plugin.plugin_params_json;
    return true;
}

bool VideoEffectPipeline::TryProcessExternalPluginCpu(const cohavora_video_cpu_frame_v1& in_frame,
                                                      const VideoEffectConfig& cfg,
                                                      cohavora_video_cpu_frame_v1& out_frame) {
    std::lock_guard<std::mutex> lock(plugin_mutex_);
    if (!EnsureExternalPluginLocked(cfg) ||
        !ext_plugin_.desc || !ext_plugin_.desc->process_cpu_frame ||
        (ext_plugin_.desc->supported_frame_caps & in_frame.format_cap) == 0) {
        return false;
    }

    // Prepare reusable output buffer sized like input planes.
    const uint32_t w = in_frame.width;
    const uint32_t h = in_frame.height;
    const uint32_t cw = (w + 1u) / 2u;
    const uint32_t ch = (h + 1u) / 2u;

    out_frame = {};
    out_frame.struct_size = sizeof(out_frame);
    out_frame.format_cap = in_frame.format_cap;
    out_frame.width = w;
    out_frame.height = h;
    out_frame.rotation_degrees = in_frame.rotation_degrees;
    out_frame.timestamp_us = in_frame.timestamp_us;

    if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA) {
        cpu_out_storage_.resize(size_t{w} * h * 4u);
        out_frame.plane_count = 1;
        out_frame.planes[0] = {cpu_out_storage_.data(), w * 4u, w, h, 0};
    } else if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12) {
        const size_t y_sz = size_t{w} * h;
        const size_t uv_stride = size_t{cw} * 2u;
        const size_t uv_sz = uv_stride * ch;
        cpu_out_storage_.resize(y_sz + uv_sz);
        out_frame.plane_count = 2;
        out_frame.planes[0] = {cpu_out_storage_.data(), w, w, h, 0};
        out_frame.planes[1] = {cpu_out_storage_.data() + y_sz, static_cast<uint32_t>(uv_stride), cw, ch, 0};
    } else if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420) {
        const size_t y_sz = size_t{w} * h;
        const size_t uv_sz = size_t{cw} * ch;
        cpu_out_storage_.resize(y_sz + uv_sz * 2u);
        out_frame.plane_count = 3;
        out_frame.planes[0] = {cpu_out_storage_.data(), w, w, h, 0};
        out_frame.planes[1] = {cpu_out_storage_.data() + y_sz, cw, cw, ch, 0};
        out_frame.planes[2] = {cpu_out_storage_.data() + y_sz + uv_sz, cw, cw, ch, 0};
    } else {
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();
    int32_t rc = COHAVORA_PLUGIN_INTERNAL_ERROR;
    try {
        rc = ext_plugin_.desc->process_cpu_frame(ext_plugin_.instance, &in_frame, &out_frame);
    } catch (...) {
        rc = COHAVORA_PLUGIN_INTERNAL_ERROR;
    }
    const uint64_t elapsed_us = ElapsedUsSince(t0);
    last_render_us_.store(elapsed_us, std::memory_order_release);

    if (rc != COHAVORA_PLUGIN_OK) {
        RecordFailure(false);
        return false;
    }
    RecordSuccess(elapsed_us, false);
    return !circuit_broken_.load(std::memory_order_acquire);
}

bool VideoEffectPipeline::TryProcessExternalPluginNative(const lk_native_frame_descriptor& in_frame,
                                                         const VideoEffectConfig& cfg,
                                                         lk_native_frame_descriptor& out_frame) {
    std::lock_guard<std::mutex> lock(plugin_mutex_);
    const uint32_t cap = NativeKindToEffectCap(in_frame.frame_kind);
    if (!EnsureExternalPluginLocked(cfg) ||
        !ext_plugin_.desc || !ext_plugin_.desc->process_native_frame ||
        (ext_plugin_.desc->supported_frame_caps & cap) == 0) {
        return false;
    }

    out_frame = {};
    out_frame.struct_size = sizeof(out_frame);
    const auto t0 = std::chrono::steady_clock::now();
    int32_t rc = COHAVORA_PLUGIN_INTERNAL_ERROR;
    try {
        rc = ext_plugin_.desc->process_native_frame(ext_plugin_.instance, &in_frame, &out_frame);
    } catch (...) {
        rc = COHAVORA_PLUGIN_INTERNAL_ERROR;
    }
    const uint64_t elapsed_us = ElapsedUsSince(t0);
    last_render_us_.store(elapsed_us, std::memory_order_release);

    if (rc != COHAVORA_PLUGIN_OK) {
        RecordFailure(false);
        return false;
    }
    RecordSuccess(elapsed_us, false);
    return !circuit_broken_.load(std::memory_order_acquire);
}

bool VideoEffectPipeline::ApplyBuiltinCpuEffects(const cohavora_video_cpu_frame_v1& in_frame,
                                                 const VideoEffectRenderInput& render_input,
                                                 cohavora_video_cpu_frame_v1& out_frame) {
    const uint32_t w = in_frame.width;
    const uint32_t h = in_frame.height;
    const uint32_t cw = (w + 1u) / 2u;
    const uint32_t ch = (h + 1u) / 2u;

    out_frame = {};
    out_frame.struct_size = sizeof(out_frame);
    out_frame.format_cap = in_frame.format_cap;
    out_frame.width = w;
    out_frame.height = h;
    out_frame.rotation_degrees = in_frame.rotation_degrees;
    out_frame.timestamp_us = in_frame.timestamp_us;

    const auto& cfg = render_input.config;
    const bool do_vb = (cfg.virtual_background.mode == VirtualBackgroundMode::Blur ||
                        cfg.virtual_background.mode == VirtualBackgroundMode::Image);
    const bool do_beauty = !cfg.beauty.IsIdentity();

    if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420) {
        const size_t y_sz = size_t{w} * h;
        const size_t uv_sz = size_t{cw} * ch;
        cpu_out_storage_.resize(y_sz + uv_sz * 2u);
        uint8_t* dst_y = cpu_out_storage_.data();
        uint8_t* dst_u = dst_y + y_sz;
        uint8_t* dst_v = dst_u + uv_sz;
        CopyPlaneRowsLocal(dst_y, w, in_frame.planes[0].data, in_frame.planes[0].stride_bytes, h, w);
        CopyPlaneRowsLocal(dst_u, cw, in_frame.planes[1].data, in_frame.planes[1].stride_bytes, ch, cw);
        CopyPlaneRowsLocal(dst_v, cw, in_frame.planes[2].data, in_frame.planes[2].stride_bytes, ch, cw);

        if (do_vb && render_input.segmentation_mask.data != nullptr) {
            if (cfg.virtual_background.mode == VirtualBackgroundMode::Blur) {
                cpu_temp_storage_.resize(y_sz);
                cpu_mask_upsampled_.resize(y_sz);
                const uint32_t radius = 2u + static_cast<uint32_t>(
                    std::lround(cfg.virtual_background.blur_strength * 8.0f));
                BoxBlurPlane2D(
                    in_frame.planes[0].data, in_frame.planes[0].stride_bytes,
                    cpu_mask_upsampled_.data(), w, cpu_temp_storage_.data(), w, h, radius);
                for (uint32_t y = 0; y < h; ++y) {
                    for (uint32_t x = 0; x < w; ++x) {
                        const uint8_t alpha = SampleBilinearMask(
                            render_input.segmentation_mask, x, y, w, h,
                            cfg.virtual_background.edge_feather);
                        const size_t idx = size_t{y} * w + x;
                        const uint32_t fg = dst_y[idx];
                        const uint32_t bg = cpu_mask_upsampled_[idx];
                        dst_y[idx] = static_cast<uint8_t>((fg * alpha + bg * (255u - alpha) + 127u) / 255u);
                    }
                }
            } else if (cfg.virtual_background.mode == VirtualBackgroundMode::Image) {
                const bool has_bg =
                    render_input.background_image.rgba_data != nullptr &&
                    render_input.background_image.width > 0 &&
                    render_input.background_image.height > 0;
                for (uint32_t y = 0; y < h; ++y) {
                    for (uint32_t x = 0; x < w; ++x) {
                        const uint8_t alpha = SampleBilinearMask(
                            render_input.segmentation_mask, x, y, w, h,
                            cfg.virtual_background.edge_feather);
                        uint8_t bg_y = 40;
                        if (has_bg) {
                            const uint32_t bx = std::min(
                                render_input.background_image.width - 1u,
                                static_cast<uint32_t>((uint64_t{x} * render_input.background_image.width) / w));
                            const uint32_t by = std::min(
                                render_input.background_image.height - 1u,
                                static_cast<uint32_t>((uint64_t{y} * render_input.background_image.height) / h));
                            const uint8_t* bp = render_input.background_image.rgba_data +
                                                size_t{by} * render_input.background_image.stride_bytes +
                                                size_t{bx} * 4u;
                            bg_y = RgbToY(bp[0], bp[1], bp[2]);
                        }
                        const size_t idx = size_t{y} * w + x;
                        dst_y[idx] = static_cast<uint8_t>(
                            (uint32_t{dst_y[idx]} * alpha + uint32_t{bg_y} * (255u - alpha) + 127u) / 255u);
                    }
                }
                for (uint32_t cy = 0; cy < ch; ++cy) {
                    const uint32_t y = std::min(h - 1u, cy * 2u);
                    for (uint32_t cx = 0; cx < cw; ++cx) {
                        const uint32_t x = std::min(w - 1u, cx * 2u);
                        const uint8_t alpha = SampleBilinearMask(
                            render_input.segmentation_mask, x, y, w, h,
                            cfg.virtual_background.edge_feather);
                        uint8_t bg_u = 136;
                        uint8_t bg_v = 122;
                        if (has_bg) {
                            const uint32_t bx = std::min(
                                render_input.background_image.width - 1u,
                                static_cast<uint32_t>((uint64_t{x} * render_input.background_image.width) / w));
                            const uint32_t by = std::min(
                                render_input.background_image.height - 1u,
                                static_cast<uint32_t>((uint64_t{y} * render_input.background_image.height) / h));
                            const uint8_t* bp = render_input.background_image.rgba_data +
                                                size_t{by} * render_input.background_image.stride_bytes +
                                                size_t{bx} * 4u;
                            RgbToUv(bp[0], bp[1], bp[2], bg_u, bg_v);
                        }
                        const size_t cidx = size_t{cy} * cw + cx;
                        dst_u[cidx] = static_cast<uint8_t>(
                            (uint32_t{dst_u[cidx]} * alpha + uint32_t{bg_u} * (255u - alpha) + 127u) / 255u);
                        dst_v[cidx] = static_cast<uint8_t>(
                            (uint32_t{dst_v[cidx]} * alpha + uint32_t{bg_v} * (255u - alpha) + 127u) / 255u);
                    }
                }
            }
        }

        if (do_beauty) {
            const int whiten_delta = static_cast<int>(std::lround(cfg.beauty.whiten * 18.0f));
            const int rosy_delta = static_cast<int>(std::lround(cfg.beauty.rosiness * 10.0f));
            if (whiten_delta != 0) {
                for (size_t i = 0; i < y_sz; ++i) {
                    dst_y[i] = static_cast<uint8_t>(std::clamp(int{dst_y[i]} + whiten_delta, 16, 235));
                }
            }
            if (rosy_delta != 0) {
                for (size_t i = 0; i < uv_sz; ++i) {
                    dst_v[i] = static_cast<uint8_t>(std::clamp(int{dst_v[i]} + rosy_delta, 16, 240));
                }
            }
        }

        out_frame.plane_count = 3;
        out_frame.planes[0] = {dst_y, w, w, h, 0};
        out_frame.planes[1] = {dst_u, cw, cw, ch, 0};
        out_frame.planes[2] = {dst_v, cw, cw, ch, 0};
        return true;
    }

    if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12) {
        const size_t y_sz = size_t{w} * h;
        const uint32_t uv_stride = cw * 2u;
        const size_t uv_sz = size_t{uv_stride} * ch;
        cpu_out_storage_.resize(y_sz + uv_sz);
        uint8_t* dst_y = cpu_out_storage_.data();
        uint8_t* dst_uv = dst_y + y_sz;
        CopyPlaneRowsLocal(dst_y, w, in_frame.planes[0].data, in_frame.planes[0].stride_bytes, h, w);
        CopyPlaneRowsLocal(dst_uv, uv_stride, in_frame.planes[1].data, in_frame.planes[1].stride_bytes, ch, uv_stride);

        if (do_vb && render_input.segmentation_mask.data != nullptr) {
            if (cfg.virtual_background.mode == VirtualBackgroundMode::Blur) {
                cpu_temp_storage_.resize(y_sz);
                cpu_mask_upsampled_.resize(y_sz);
                const uint32_t radius = 2u + static_cast<uint32_t>(
                    std::lround(cfg.virtual_background.blur_strength * 8.0f));
                BoxBlurPlane2D(
                    in_frame.planes[0].data, in_frame.planes[0].stride_bytes,
                    cpu_mask_upsampled_.data(), w, cpu_temp_storage_.data(), w, h, radius);
                for (uint32_t y = 0; y < h; ++y) {
                    for (uint32_t x = 0; x < w; ++x) {
                        const uint8_t alpha = SampleBilinearMask(
                            render_input.segmentation_mask, x, y, w, h,
                            cfg.virtual_background.edge_feather);
                        const size_t idx = size_t{y} * w + x;
                        dst_y[idx] = static_cast<uint8_t>(
                            (uint32_t{dst_y[idx]} * alpha +
                             uint32_t{cpu_mask_upsampled_[idx]} * (255u - alpha) + 127u) / 255u);
                    }
                }
            } else if (cfg.virtual_background.mode == VirtualBackgroundMode::Image) {
                const bool has_bg =
                    render_input.background_image.rgba_data != nullptr &&
                    render_input.background_image.width > 0 &&
                    render_input.background_image.height > 0;
                for (uint32_t y = 0; y < h; ++y) {
                    for (uint32_t x = 0; x < w; ++x) {
                        const uint8_t alpha = SampleBilinearMask(
                            render_input.segmentation_mask, x, y, w, h,
                            cfg.virtual_background.edge_feather);
                        uint8_t bg_y = 40;
                        if (has_bg) {
                            const uint32_t bx = std::min(
                                render_input.background_image.width - 1u,
                                static_cast<uint32_t>((uint64_t{x} * render_input.background_image.width) / w));
                            const uint32_t by = std::min(
                                render_input.background_image.height - 1u,
                                static_cast<uint32_t>((uint64_t{y} * render_input.background_image.height) / h));
                            const uint8_t* bp = render_input.background_image.rgba_data +
                                                size_t{by} * render_input.background_image.stride_bytes +
                                                size_t{bx} * 4u;
                            bg_y = RgbToY(bp[0], bp[1], bp[2]);
                        }
                        const size_t idx = size_t{y} * w + x;
                        dst_y[idx] = static_cast<uint8_t>(
                            (uint32_t{dst_y[idx]} * alpha + uint32_t{bg_y} * (255u - alpha) + 127u) / 255u);
                    }
                }
            }
        }

        if (do_beauty) {
            const int whiten_delta = static_cast<int>(std::lround(cfg.beauty.whiten * 18.0f));
            const int rosy_delta = static_cast<int>(std::lround(cfg.beauty.rosiness * 10.0f));
            if (whiten_delta != 0) {
                for (size_t i = 0; i < y_sz; ++i) {
                    dst_y[i] = static_cast<uint8_t>(std::clamp(int{dst_y[i]} + whiten_delta, 16, 235));
                }
            }
            if (rosy_delta != 0) {
                for (size_t i = 1; i < uv_sz; i += 2) {
                    dst_uv[i] = static_cast<uint8_t>(std::clamp(int{dst_uv[i]} + rosy_delta, 16, 240));
                }
            }
        }

        out_frame.plane_count = 2;
        out_frame.planes[0] = {dst_y, w, w, h, 0};
        out_frame.planes[1] = {dst_uv, uv_stride, cw, ch, 0};
        return true;
    }

    if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA) {
        const uint32_t stride = w * 4u;
        const size_t total = size_t{stride} * h;
        cpu_out_storage_.resize(total);
        CopyPlaneRowsLocal(
            cpu_out_storage_.data(), stride,
            in_frame.planes[0].data, in_frame.planes[0].stride_bytes, h, stride);

        if (do_vb && render_input.segmentation_mask.data != nullptr) {
            const bool has_bg =
                cfg.virtual_background.mode == VirtualBackgroundMode::Image &&
                render_input.background_image.rgba_data != nullptr &&
                render_input.background_image.width > 0 &&
                render_input.background_image.height > 0;
            for (uint32_t y = 0; y < h; ++y) {
                for (uint32_t x = 0; x < w; ++x) {
                    const uint8_t alpha = SampleBilinearMask(
                        render_input.segmentation_mask, x, y, w, h,
                        cfg.virtual_background.edge_feather);
                    uint8_t* p = cpu_out_storage_.data() + size_t{y} * stride + size_t{x} * 4u;
                    uint8_t bg_r = 28, bg_g = 34, bg_b = 46;
                    if (has_bg) {
                        const uint32_t bx = std::min(
                            render_input.background_image.width - 1u,
                            static_cast<uint32_t>((uint64_t{x} * render_input.background_image.width) / w));
                        const uint32_t by = std::min(
                            render_input.background_image.height - 1u,
                            static_cast<uint32_t>((uint64_t{y} * render_input.background_image.height) / h));
                        const uint8_t* bp = render_input.background_image.rgba_data +
                                            size_t{by} * render_input.background_image.stride_bytes +
                                            size_t{bx} * 4u;
                        bg_r = bp[0];
                        bg_g = bp[1];
                        bg_b = bp[2];
                    } else if (cfg.virtual_background.mode == VirtualBackgroundMode::Blur) {
                        const uint32_t sx0 = (x >= 4u) ? (x - 4u) : 0u;
                        const uint32_t sx1 = std::min(w - 1u, x + 4u);
                        const uint32_t sy0 = (y >= 4u) ? (y - 4u) : 0u;
                        const uint32_t sy1 = std::min(h - 1u, y + 4u);
                        const uint8_t* tl = in_frame.planes[0].data + size_t{sy0} * in_frame.planes[0].stride_bytes + size_t{sx0} * 4u;
                        const uint8_t* tr = in_frame.planes[0].data + size_t{sy0} * in_frame.planes[0].stride_bytes + size_t{sx1} * 4u;
                        const uint8_t* bl = in_frame.planes[0].data + size_t{sy1} * in_frame.planes[0].stride_bytes + size_t{sx0} * 4u;
                        const uint8_t* br = in_frame.planes[0].data + size_t{sy1} * in_frame.planes[0].stride_bytes + size_t{sx1} * 4u;
                        bg_r = static_cast<uint8_t>((int{tl[0]} + tr[0] + bl[0] + br[0]) >> 2);
                        bg_g = static_cast<uint8_t>((int{tl[1]} + tr[1] + bl[1] + br[1]) >> 2);
                        bg_b = static_cast<uint8_t>((int{tl[2]} + tr[2] + bl[2] + br[2]) >> 2);
                    }
                    p[0] = static_cast<uint8_t>((uint32_t{p[0]} * alpha + uint32_t{bg_r} * (255u - alpha) + 127u) / 255u);
                    p[1] = static_cast<uint8_t>((uint32_t{p[1]} * alpha + uint32_t{bg_g} * (255u - alpha) + 127u) / 255u);
                    p[2] = static_cast<uint8_t>((uint32_t{p[2]} * alpha + uint32_t{bg_b} * (255u - alpha) + 127u) / 255u);
                }
            }
        }

        if (do_beauty) {
            const int whiten_delta = static_cast<int>(std::lround(cfg.beauty.whiten * 18.0f));
            const int rosy_delta = static_cast<int>(std::lround(cfg.beauty.rosiness * 10.0f));
            if (whiten_delta != 0 || rosy_delta != 0) {
                for (size_t i = 0; i < total; i += 4u) {
                    cpu_out_storage_[i + 0] = static_cast<uint8_t>(
                        std::clamp(int{cpu_out_storage_[i + 0]} + whiten_delta + rosy_delta, 0, 255));
                    cpu_out_storage_[i + 1] = static_cast<uint8_t>(
                        std::clamp(int{cpu_out_storage_[i + 1]} + whiten_delta, 0, 255));
                    cpu_out_storage_[i + 2] = static_cast<uint8_t>(
                        std::clamp(int{cpu_out_storage_[i + 2]} + whiten_delta, 0, 255));
                }
            }
        }

        out_frame.plane_count = 1;
        out_frame.planes[0] = {cpu_out_storage_.data(), stride, w, h, 0};
        return true;
    }

    return false;
}

bool VideoEffectPipeline::ProcessCpuFrame(const cohavora_video_cpu_frame_v1& in_frame,
                                          cohavora_video_cpu_frame_v1& out_frame) {
    frames_processed_.fetch_add(1, std::memory_order_relaxed);
    if (!controller_ || !ValidateCpuFrameInput(in_frame)) {
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    const VideoEffectConfig cfg = controller_->GetConfig();
    if (!cfg.HasAnyActiveEffect()) {
        // Recover cleanly when effects are explicitly turned off.
        if (circuit_broken_.load(std::memory_order_acquire)) {
            ResetCircuitBreaker();
        }
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    if (circuit_broken_.load(std::memory_order_acquire)) {
        if (controller_->GetRevision() !=
            circuit_broken_config_rev_.load(std::memory_order_acquire)) {
            ResetCircuitBreaker();
        } else {
            frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
    }

    if (cfg.IsExternalPluginActive()) {
        if (TryProcessExternalPluginCpu(in_frame, cfg, out_frame)) {
            frames_effect_rendered_.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        if (circuit_broken_.load(std::memory_order_acquire) ||
            cfg.virtual_background.mode == VirtualBackgroundMode::Plugin) {
            frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
    }

    // Submit latest frame into bounded 1-slot async inference mailbox (non-blocking).
    MaybeSubmitCpuInference(in_frame, cfg);

    VideoEffectRenderInput render_input;
    render_input.config = cfg;
    render_input.rotation_degrees = in_frame.rotation_degrees;
    render_input.timestamp_us = in_frame.timestamp_us;

    FaceReshapeMeshOutput mesh_copy;
    SegmentationResult seg_copy;
    std::shared_ptr<const std::vector<uint8_t>> bg_copy;
    uint32_t bg_w = 0, bg_h = 0;
    uint64_t bg_rev = 0;
    std::shared_ptr<const std::vector<uint8_t>> lut_copy;
    uint32_t lut_w = 0, lut_h = 0;
    uint64_t lut_rev = 0;
    {
        std::lock_guard<std::mutex> lock(result_mutex_);
        if (has_latest_mesh_) {
            mesh_copy = latest_mesh_;
            render_input.reshape_mesh = &mesh_copy;
        }
        if (!latest_seg_result_.mask_u8.empty() &&
            latest_seg_result_.mask_width > 0 && latest_seg_result_.mask_height > 0) {
            seg_copy = latest_seg_result_;
            render_input.segmentation_mask = {
                seg_copy.mask_u8.data(),
                seg_copy.mask_width,
                seg_copy.mask_height,
                seg_copy.mask_width,
                latest_seg_revision_,
            };
        }
        if (bg_image_rgba_ && !bg_image_rgba_->empty()) {
            bg_copy = bg_image_rgba_;
            bg_w = bg_image_w_;
            bg_h = bg_image_h_;
            bg_rev = bg_image_rev_;
            render_input.background_image = {bg_copy->data(), bg_w, bg_h, bg_w * 4u, bg_rev};
        }
        if (lut_image_rgba_ && !lut_image_rgba_->empty()) {
            lut_copy = lut_image_rgba_;
            lut_w = lut_image_w_;
            lut_h = lut_image_h_;
            lut_rev = lut_image_rev_;
            render_input.lut_image = {lut_copy->data(), lut_w, lut_h, lut_w * 4u, lut_rev};
        }
    }

    std::shared_ptr<IVideoEffectRenderer> renderer;
    {
        std::lock_guard<std::mutex> lock(renderer_mutex_);
        renderer = renderer_;
    }

    if (renderer) {
        std::string init_err;
        if (renderer->EnsureInitialized(&init_err)) {
            const auto t0 = std::chrono::steady_clock::now();
            std::string err;
            if (renderer->ProcessCpuFrame(in_frame, render_input, &out_frame, &err)) {
                const uint64_t elapsed_us = ElapsedUsSince(t0);
                last_render_us_.store(elapsed_us, std::memory_order_release);
                const bool is_cold_start =
                    !renderer_warmed_up_.exchange(true, std::memory_order_acq_rel);
                if (is_cold_start) {
                    consecutive_render_failures_.store(0, std::memory_order_release);
                } else {
                    RecordSuccess(elapsed_us, false);
                }
                if (!circuit_broken_.load(std::memory_order_acquire)) {
                    frames_effect_rendered_.fetch_add(1, std::memory_order_relaxed);
                    return true;
                }
                frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
        }
    }

    if (!options_.enable_cpu_fallback) {
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();
    if (ApplyBuiltinCpuEffects(in_frame, render_input, out_frame)) {
        const uint64_t elapsed_us = ElapsedUsSince(t0);
        last_render_us_.store(elapsed_us, std::memory_order_release);
        RecordSuccess(elapsed_us, false);
        if (!circuit_broken_.load(std::memory_order_acquire)) {
            frames_effect_rendered_.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
    }

    frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
    return false;
}

bool VideoEffectPipeline::ProcessNativeFrame(const lk_native_frame_descriptor& in_frame,
                                             lk_native_frame_descriptor& out_frame) {
    frames_processed_.fetch_add(1, std::memory_order_relaxed);
    if (!controller_ || in_frame.struct_size != sizeof(lk_native_frame_descriptor) ||
        in_frame.width == 0 || in_frame.height == 0) {
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    const VideoEffectConfig cfg = controller_->GetConfig();
    if (!cfg.HasAnyActiveEffect()) {
        if (circuit_broken_.load(std::memory_order_acquire)) {
            ResetCircuitBreaker();
        }
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    if (circuit_broken_.load(std::memory_order_acquire)) {
        if (controller_->GetRevision() !=
            circuit_broken_config_rev_.load(std::memory_order_acquire)) {
            ResetCircuitBreaker();
        } else {
            frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
    }

    if (cfg.IsExternalPluginActive()) {
        if (TryProcessExternalPluginNative(in_frame, cfg, out_frame)) {
            frames_effect_rendered_.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        if (circuit_broken_.load(std::memory_order_acquire)) {
            frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
    }

    std::shared_ptr<IVideoEffectRenderer> renderer;
    {
        std::lock_guard<std::mutex> lock(renderer_mutex_);
        renderer = renderer_;
    }
    if (!renderer || !renderer->SupportsNativeFrameKind(in_frame.frame_kind)) {
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    VideoEffectRenderInput render_input;
    render_input.config = cfg;
    render_input.rotation_degrees = in_frame.rotation_degrees;
    render_input.timestamp_us = in_frame.timestamp_us;

    FaceReshapeMeshOutput mesh_copy;
    SegmentationResult seg_copy;
    std::shared_ptr<const std::vector<uint8_t>> bg_copy;
    uint32_t bg_w = 0, bg_h = 0;
    uint64_t bg_rev = 0;
    std::shared_ptr<const std::vector<uint8_t>> lut_copy;
    uint32_t lut_w = 0, lut_h = 0;
    uint64_t lut_rev = 0;
    {
        std::lock_guard<std::mutex> lock(result_mutex_);
        if (has_latest_mesh_) {
            mesh_copy = latest_mesh_;
            render_input.reshape_mesh = &mesh_copy;
        }
        if (!latest_seg_result_.mask_u8.empty() &&
            latest_seg_result_.mask_width > 0 && latest_seg_result_.mask_height > 0) {
            seg_copy = latest_seg_result_;
            render_input.segmentation_mask = {
                seg_copy.mask_u8.data(),
                seg_copy.mask_width,
                seg_copy.mask_height,
                seg_copy.mask_width,
                latest_seg_revision_,
            };
        }
        if (bg_image_rgba_ && !bg_image_rgba_->empty()) {
            bg_copy = bg_image_rgba_;
            bg_w = bg_image_w_;
            bg_h = bg_image_h_;
            bg_rev = bg_image_rev_;
            render_input.background_image = {bg_copy->data(), bg_w, bg_h, bg_w * 4u, bg_rev};
        }
        if (lut_image_rgba_ && !lut_image_rgba_->empty()) {
            lut_copy = lut_image_rgba_;
            lut_w = lut_image_w_;
            lut_h = lut_image_h_;
            lut_rev = lut_image_rev_;
            render_input.lut_image = {lut_copy->data(), lut_w, lut_h, lut_w * 4u, lut_rev};
        }
    }

    std::string init_err;
    if (!renderer->EnsureInitialized(&init_err)) {
        RecordFailure(false);
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();
    std::string err;
    const bool ok = renderer->ProcessNativeFrame(in_frame, render_input, &out_frame, &err);
    const uint64_t elapsed_us = ElapsedUsSince(t0);
    last_render_us_.store(elapsed_us, std::memory_order_release);

    if (!ok) {
        RecordFailure(false);
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    const bool is_cold_start = !renderer_warmed_up_.exchange(true, std::memory_order_acq_rel);
    if (is_cold_start) {
        consecutive_render_failures_.store(0, std::memory_order_release);
    } else {
        RecordSuccess(elapsed_us, false);
    }
    if (circuit_broken_.load(std::memory_order_acquire)) {
        if (out_frame.release_fn) {
            out_frame.release_fn(out_frame.release_owner, nullptr);
        }
        out_frame = {};
        frames_passed_through_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    frames_effect_rendered_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void VideoEffectPipeline::RecordSuccess(uint64_t elapsed_us, bool is_inference) noexcept {
    std::atomic<uint32_t>* const streak =
        is_inference ? &consecutive_inference_failures_ : &consecutive_render_failures_;
    if (elapsed_us > options_.circuit_break_threshold_us) {
        streak->store(options_.max_consecutive_failures, std::memory_order_release);
        circuit_broken_.store(true, std::memory_order_release);
        if (controller_) {
            circuit_broken_config_rev_.store(controller_->GetRevision(), std::memory_order_release);
        }
        return;
    }

    streak->store(0, std::memory_order_release);
    if (is_inference) {
        if (elapsed_us > options_.step_down_threshold_us) {
            throttled_to_15fps_.store(true, std::memory_order_release);
            consecutive_fast_inferences_.store(0, std::memory_order_release);
        } else if (throttled_to_15fps_.load(std::memory_order_acquire)) {
            if (elapsed_us <= 20000ULL) {
                const uint32_t fast_count =
                    consecutive_fast_inferences_.fetch_add(1, std::memory_order_acq_rel) + 1u;
                if (fast_count >= options_.recovery_fast_frames) {
                    throttled_to_15fps_.store(false, std::memory_order_release);
                    consecutive_fast_inferences_.store(0, std::memory_order_release);
                }
            } else {
                consecutive_fast_inferences_.store(0, std::memory_order_release);
            }
        }
    }
}

void VideoEffectPipeline::RecordFailure(bool is_inference) noexcept {
    if (is_inference) {
        inference_failures_.fetch_add(1, std::memory_order_relaxed);
    } else {
        render_failures_.fetch_add(1, std::memory_order_relaxed);
    }
    std::atomic<uint32_t>* const streak =
        is_inference ? &consecutive_inference_failures_ : &consecutive_render_failures_;
    const uint32_t failures = streak->fetch_add(1, std::memory_order_acq_rel) + 1u;
    if (failures >= options_.max_consecutive_failures) {
        circuit_broken_.store(true, std::memory_order_release);
        if (controller_) {
            circuit_broken_config_rev_.store(controller_->GetRevision(), std::memory_order_release);
        }
    }
}

VideoEffectPipelineDiagnostics VideoEffectPipeline::GetDiagnostics() const {
    VideoEffectPipelineDiagnostics d;
    d.frames_processed = frames_processed_.load(std::memory_order_relaxed);
    d.frames_effect_rendered = frames_effect_rendered_.load(std::memory_order_relaxed);
    d.frames_passed_through = frames_passed_through_.load(std::memory_order_relaxed);
    d.inference_submitted = inference_submitted_.load(std::memory_order_relaxed);
    d.inference_completed = inference_completed_.load(std::memory_order_relaxed);
    d.inference_dropped = inference_dropped_.load(std::memory_order_relaxed);
    d.inference_failures = inference_failures_.load(std::memory_order_relaxed);
    d.render_failures = render_failures_.load(std::memory_order_relaxed);
    d.last_inference_us = last_inference_us_.load(std::memory_order_relaxed);
    d.last_render_us = last_render_us_.load(std::memory_order_relaxed);
    d.consecutive_failures = std::max(
        consecutive_inference_failures_.load(std::memory_order_acquire),
        consecutive_render_failures_.load(std::memory_order_acquire));
    d.throttled_to_15fps = throttled_to_15fps_.load(std::memory_order_acquire);
    d.circuit_broken = circuit_broken_.load(std::memory_order_acquire);
    d.backend_kind = backend_kind_;
    d.hardware_accelerated = hardware_accelerated_;
    return d;
}

} // namespace cohavora::plugin
