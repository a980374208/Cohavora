// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "ohos_screen_capture.h"

#include "ohos_log.h"
#include "ohos_native_image_reader.h"
#include "ohos_xcomponent_renderer.h"
#include "render/native_video_frame_contract.h"

#include <info/application_target_sdk_version.h>
#include <multimedia/player_framework/native_avbuffer.h>
#include <multimedia/player_framework/native_avbuffer_info.h>
#include <multimedia/player_framework/native_avscreen_capture.h>
#include <multimedia/player_framework/native_avscreen_capture_base.h>
#include <multimedia/player_framework/native_avscreen_capture_errors.h>
#include <native_buffer/native_buffer.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <utility>
#include <vector>

namespace livekit::ohos {
namespace {

struct CapturedLeaseOwner {
    std::shared_ptr<OhosNativeImageReader::Frame> frame;
};

void ReleaseCapturedLease(void* owner, const lk_native_sync_token* sync) noexcept {
    auto* holder = static_cast<CapturedLeaseOwner*>(owner);
    if (!holder) return;
    if (holder->frame) {
        holder->frame->AccumulateRetirementFence(sync);
    }
    delete holder;
}

} // namespace

struct OhosScreenCapture::Impl {
    OhosScreenCaptureConfig config;
    OhosScreenVideoFrameCallback on_video;
    OhosScreenAudioPcmCallback on_audio;
    OhosScreenStateCallback on_state;

    std::mutex mutex;
    OH_AVScreenCapture* capture = nullptr;
    std::unique_ptr<OhosNativeImageReader> reader;
    std::atomic<bool> running{false};
    std::atomic<bool> paused{false};
    std::atomic<bool> released{false};

    ~Impl() {
        ReleaseAll();
    }

    static void OnStateChange(struct OH_AVScreenCapture* cap,
                              OH_AVScreenCaptureStateCode state_code,
                              void* user_data) {
        auto* self = static_cast<Impl*>(user_data);
        if (!self || self->released.load(std::memory_order_acquire)) return;
        COHAVORA_OHOS_LOGI("OH_AVScreenCapture state changed: %{public}d", static_cast<int>(state_code));
        if (state_code == OH_SCREEN_CAPTURE_STATE_STARTED && cap) {
            const auto fps_res = OH_AVScreenCapture_SetMaxVideoFrameRate(
                cap, std::clamp(self->config.fps, 1, 60));
            if (fps_res != AV_SCREEN_CAPTURE_ERR_OK) {
                COHAVORA_OHOS_LOGW("OH_AVScreenCapture_SetMaxVideoFrameRate returned: %{public}d",
                                   static_cast<int>(fps_res));
            }
        } else if (state_code == OH_SCREEN_CAPTURE_STATE_CANCELED ||
            state_code == OH_SCREEN_CAPTURE_STATE_STOPPED_BY_USER ||
            state_code == OH_SCREEN_CAPTURE_STATE_INTERRUPTED_BY_OTHER ||
            state_code == OH_SCREEN_CAPTURE_STATE_STOPPED_BY_CALL ||
            state_code == OH_SCREEN_CAPTURE_STATE_STOPPED_BY_USER_SWITCHES) {
            self->running.store(false, std::memory_order_release);
        } else if (state_code == OH_SCREEN_CAPTURE_STATE_PAUSED_BY_USER ||
                   state_code == OH_SCREEN_CAPTURE_STATE_PAUSED_BY_APP) {
            self->paused.store(true, std::memory_order_release);
        } else if (state_code == OH_SCREEN_CAPTURE_STATE_RESUMED_BY_USER ||
                   state_code == OH_SCREEN_CAPTURE_STATE_RESUMED_BY_APP) {
            self->paused.store(false, std::memory_order_release);
        }
        if (self->on_state) {
            self->on_state(static_cast<int32_t>(state_code), 0);
        }
    }

    static void OnContentChanged(OH_AVScreenCapture*,
                                 OH_AVScreenCaptureContentChangedEvent event,
                                 OH_Rect*,
                                 void* user_data) {
        auto* self = static_cast<Impl*>(user_data);
        if (!self || self->released.load(std::memory_order_acquire)) return;
        COHAVORA_OHOS_LOGI("OH_AVScreenCapture content changed: %{public}d", static_cast<int>(event));
        if (event == OH_SCREEN_CAPTURE_CONTENT_UNAVAILABLE) {
            self->running.store(false, std::memory_order_release);
        }
        if (self->on_state) {
            self->on_state(static_cast<int32_t>(event) + 1000, 0);
        }
    }

    static void OnPrivacyProtect(OH_AVScreenCapture*,
                                 OH_PrivacyProtectInfo* info,
                                 void* user_data) {
        auto* self = static_cast<Impl*>(user_data);
        if (!self || !info || self->released.load(std::memory_order_acquire)) return;
        COHAVORA_OHOS_LOGI(
            "OH_AVScreenCapture privacy protect: sys=%{public}d, app=%{public}d",
            info->systemWindowProtection ? 1 : 0,
            info->sensitiveAppProtection ? 1 : 0);
    }

    static void OnError(OH_AVScreenCapture*, int32_t error_code, void* user_data) {
        auto* self = static_cast<Impl*>(user_data);
        if (!self || self->released.load(std::memory_order_acquire)) return;
        COHAVORA_OHOS_LOGE("OH_AVScreenCapture error: %{public}d", error_code);
        self->running.store(false, std::memory_order_release);
        if (self->on_state) {
            self->on_state(-1, error_code);
        }
    }

    static void OnBufferAvailable(OH_AVScreenCapture*,
                                  OH_AVBuffer* buffer,
                                  OH_AVScreenCaptureBufferType buffer_type,
                                  int64_t timestamp,
                                  void* user_data) {
        auto* self = static_cast<Impl*>(user_data);
        if (!self || !buffer || !self->running.load(std::memory_order_acquire) ||
            self->paused.load(std::memory_order_acquire)) {
            return;
        }

        if (buffer_type == OH_SCREEN_CAPTURE_BUFFERTYPE_AUDIO_INNER && self->on_audio) {
            OH_AVCodecBufferAttr attr{};
            if (OH_AVBuffer_GetBufferAttr(buffer, &attr) != AV_ERR_OK ||
                attr.size <= 0 || attr.offset < 0) {
                return;
            }
            const uint8_t* addr = OH_AVBuffer_GetAddr(buffer);
            const int32_t capacity = OH_AVBuffer_GetCapacity(buffer);
            if (!addr || capacity <= 0) return;
            const size_t offset = static_cast<size_t>(attr.offset);
            const size_t avail_bytes = static_cast<size_t>(attr.size);
            const size_t total_cap = static_cast<size_t>(capacity);
            if (offset > total_cap || avail_bytes > total_cap - offset) {
                return;
            }
            const int32_t channels = std::max<int32_t>(1, self->config.audio_channels);
            const size_t bytes_per_frame = static_cast<size_t>(channels) * sizeof(int16_t);
            const size_t frames = avail_bytes / bytes_per_frame;
            if (frames == 0) return;
            const uint8_t* raw_pcm = addr + offset;
            const size_t total_samples = frames * static_cast<size_t>(channels);
            const size_t valid_bytes = total_samples * sizeof(int16_t);
            if ((reinterpret_cast<uintptr_t>(raw_pcm) % alignof(int16_t)) == 0) {
                const auto* samples = reinterpret_cast<const int16_t*>(raw_pcm);
                self->on_audio(
                    samples,
                    frames,
                    self->config.audio_sample_rate,
                    channels,
                    timestamp / 1000);
            } else {
                constexpr size_t kStackSamples = 2048;
                if (total_samples <= kStackSamples) {
                    int16_t aligned_stack[kStackSamples];
                    std::memcpy(aligned_stack, raw_pcm, valid_bytes);
                    self->on_audio(
                        aligned_stack,
                        frames,
                        self->config.audio_sample_rate,
                        channels,
                        timestamp / 1000);
                } else {
                    std::vector<int16_t> aligned_heap(total_samples);
                    std::memcpy(aligned_heap.data(), raw_pcm, valid_bytes);
                    self->on_audio(
                        aligned_heap.data(),
                        frames,
                        self->config.audio_sample_rate,
                        channels,
                        timestamp / 1000);
                }
            }
        }
    }

    void OnSurfaceFrameAvailable(std::shared_ptr<OhosNativeImageReader::Frame> frame) {
        if (!frame || !running.load(std::memory_order_acquire) ||
            paused.load(std::memory_order_acquire)) {
            return;
        }
        if (!config.preview_xcomponent_id.empty()) {
            OhosXComponentRendererRegistry::Instance().SubmitNativeReaderFrame(
                config.preview_xcomponent_id, frame, 0);
        }
        if (!on_video) {
            return;
        }

        lk_native_frame_descriptor desc = frame->descriptor();
        auto* owner = new (std::nothrow) CapturedLeaseOwner{frame};
        if (!owner) return;
        desc.release_owner = owner;
        desc.release_fn = &ReleaseCapturedLease;
        on_video(desc);
    }

    void StopCapture() {
        OH_AVScreenCapture* cap = nullptr;
        {
            std::lock_guard<std::mutex> lock(mutex);
            running.store(false, std::memory_order_release);
            cap = capture;
        }
        if (reader) {
            reader->Retire();
        }
        if (cap) {
            OH_AVScreenCapture_StopScreenCapture(cap);
        }
    }

    void ReleaseAll() {
        if (released.exchange(true, std::memory_order_acq_rel)) return;
        StopCapture();
        OH_AVScreenCapture* cap = nullptr;
        std::unique_ptr<OhosNativeImageReader> dead_reader;
        {
            std::lock_guard<std::mutex> lock(mutex);
            cap = capture;
            capture = nullptr;
            dead_reader = std::move(reader);
        }
        if (cap) {
            OH_AVScreenCapture_Release(cap);
        }
        dead_reader.reset();
    }
};

std::unique_ptr<OhosScreenCapture> OhosScreenCapture::Create(
    const OhosScreenCaptureConfig& config,
    OhosScreenVideoFrameCallback on_video,
    OhosScreenAudioPcmCallback on_audio,
    OhosScreenStateCallback on_state) {
    if (config.width <= 0 || config.height <= 0 || config.width > 4096 || config.height > 4096) {
        return {};
    }

    auto impl = std::make_unique<Impl>();
    impl->config = config;
    impl->on_video = std::move(on_video);
    impl->on_audio = std::move(on_audio);
    impl->on_state = std::move(on_state);

    impl->reader = OhosNativeImageReader::Create(
        config.width, config.height, LK_NATIVE_PATH_ENCODE_INPUT, /*cpu_readable=*/false);
    if (!impl->reader || !impl->reader->window()) {
        COHAVORA_OHOS_LOGE("OhosScreenCapture failed to create surface consumer");
        return {};
    }

    impl->capture = OH_AVScreenCapture_Create();
    if (!impl->capture) {
        COHAVORA_OHOS_LOGE("OH_AVScreenCapture_Create failed");
        return {};
    }

    OH_AVScreenCaptureConfig sc_cfg{};
    sc_cfg.captureMode = config.display_id != 0
        ? OH_CAPTURE_SPECIFIED_SCREEN
        : OH_CAPTURE_HOME_SCREEN;
    sc_cfg.dataType = OH_ORIGINAL_STREAM;

    sc_cfg.videoInfo.videoCapInfo.displayId = config.display_id;
    sc_cfg.videoInfo.videoCapInfo.videoFrameWidth = config.width;
    sc_cfg.videoInfo.videoCapInfo.videoFrameHeight = config.height;
    sc_cfg.videoInfo.videoCapInfo.videoSource = OH_VIDEO_SOURCE_SURFACE_RGBA;
    sc_cfg.videoInfo.videoEncInfo.videoFrameRate = std::clamp(config.fps, 1, 60);

    if (config.capture_system_audio) {
        sc_cfg.audioInfo.innerCapInfo.audioSampleRate = config.audio_sample_rate;
        sc_cfg.audioInfo.innerCapInfo.audioChannels = config.audio_channels;
        sc_cfg.audioInfo.innerCapInfo.audioSource = OH_ALL_PLAYBACK;
    } else {
        sc_cfg.audioInfo.innerCapInfo.audioSource = OH_SOURCE_INVALID;
    }
    sc_cfg.audioInfo.micCapInfo.audioSource = OH_SOURCE_INVALID;

    Impl* raw_impl = impl.get();
    if (OH_AVScreenCapture_SetStateCallback(impl->capture, &Impl::OnStateChange, raw_impl) != AV_SCREEN_CAPTURE_ERR_OK ||
        OH_AVScreenCapture_SetErrorCallback(impl->capture, &Impl::OnError, raw_impl) != AV_SCREEN_CAPTURE_ERR_OK ||
        (config.capture_system_audio &&
         OH_AVScreenCapture_SetDataCallback(impl->capture, &Impl::OnBufferAvailable, raw_impl) != AV_SCREEN_CAPTURE_ERR_OK)) {
        return {};
    }
    OH_AVScreenCapture_SetCaptureContentChangedCallback(
        impl->capture, &Impl::OnContentChanged, raw_impl);
    if (APIAVAILABLE(24, 0, 0)) {
        OH_AVScreenCapture_SetPrivacyProtectCallback(
            impl->capture, &Impl::OnPrivacyProtect, raw_impl);
    }

    OH_AVScreenCapture_SetMicrophoneEnabled(impl->capture, false);

    if (OH_AVScreenCapture_CaptureStrategy* strategy = OH_AVScreenCapture_CreateCaptureStrategy()) {
        OH_AVScreenCapture_StrategyForCanvasFollowRotation(strategy, true);
        OH_AVScreenCapture_StrategyForKeepCaptureDuringCall(strategy, true);
        OH_AVScreenCapture_StrategyForPrivacyMaskMode(strategy, 1);
        OH_AVScreenCapture_StrategyForBFramesEncoding(strategy, false);
        OH_AVScreenCapture_StrategyForFillMode(strategy, OH_SCREENCAPTURE_FILLMODE_ASPECT_SCALE_FIT);
        if (APIAVAILABLE(26, 0, 0)) {
            OH_AVScreenCapture_StrategyForPause(strategy, true);
        }
        const auto strategy_res = OH_AVScreenCapture_SetCaptureStrategy(impl->capture, strategy);
        if (strategy_res != AV_SCREEN_CAPTURE_ERR_OK) {
            COHAVORA_OHOS_LOGW("OH_AVScreenCapture_SetCaptureStrategy returned: %{public}d",
                               static_cast<int>(strategy_res));
        }
        OH_AVScreenCapture_ReleaseCaptureStrategy(strategy);
    }

    if (OH_AVScreenCapture_ContentFilter* filter = OH_AVScreenCapture_CreateContentFilter()) {
        OH_AVScreenCapture_ContentFilter_AddAudioContent(
            filter, OH_SCREEN_CAPTURE_CURRENT_APP_AUDIO);
        OH_AVScreenCapture_ContentFilter_AddAudioContent(
            filter, OH_SCREEN_CAPTURE_NOTIFICATION_AUDIO);
        if (!config.exclude_window_ids.empty()) {
            OH_AVScreenCapture_ContentFilter_AddWindowContent(
                filter,
                const_cast<int32_t*>(config.exclude_window_ids.data()),
                static_cast<int32_t>(config.exclude_window_ids.size()));
        }
        const auto exclude_res = OH_AVScreenCapture_ExcludeContent(impl->capture, filter);
        if (exclude_res != AV_SCREEN_CAPTURE_ERR_OK) {
            COHAVORA_OHOS_LOGW("OH_AVScreenCapture_ExcludeContent returned: %{public}d",
                               static_cast<int>(exclude_res));
        }
        OH_AVScreenCapture_ReleaseContentFilter(filter);
    }

    const auto init_res = OH_AVScreenCapture_Init(impl->capture, sc_cfg);
    if (init_res != AV_SCREEN_CAPTURE_ERR_OK) {
        COHAVORA_OHOS_LOGE("OH_AVScreenCapture_Init failed: %{public}d", static_cast<int>(init_res));
        return {};
    }

    const auto rot_res = OH_AVScreenCapture_SetCanvasRotation(impl->capture, true);
    if (rot_res != AV_SCREEN_CAPTURE_ERR_OK) {
        COHAVORA_OHOS_LOGW("OH_AVScreenCapture_SetCanvasRotation returned: %{public}d",
                           static_cast<int>(rot_res));
    }
    const auto cursor_res = OH_AVScreenCapture_ShowCursor(impl->capture, true);
    if (cursor_res != AV_SCREEN_CAPTURE_ERR_OK) {
        COHAVORA_OHOS_LOGW("OH_AVScreenCapture_ShowCursor returned: %{public}d",
                           static_cast<int>(cursor_res));
    }

    if (APIAVAILABLE(22, 0, 0)) {
        const auto picker_res = OH_AVScreenCapture_SetPickerMode(
            impl->capture, OH_CAPTURE_PICKER_MODE_SCREEN_AND_WINDOW);
        if (picker_res != AV_SCREEN_CAPTURE_ERR_OK) {
            COHAVORA_OHOS_LOGW("OH_AVScreenCapture_SetPickerMode returned: %{public}d",
                               static_cast<int>(picker_res));
        }
        if (!config.exclude_window_ids.empty()) {
            OH_AVScreenCapture_ExcludePickerWindows(
                impl->capture,
                config.exclude_window_ids.data(),
                static_cast<uint32_t>(config.exclude_window_ids.size()));
        }
        OH_AVScreenCaptureHighlightConfig hi{};
        hi.mode = OH_HIGHLIGHT_MODE_CORNER_WRAP;
        hi.lineThickness = 3;
        hi.lineColor = 0xFF22C55Eu;
        OH_AVScreenCapture_SetCaptureAreaHighlight(impl->capture, hi);
    }

    impl->reader->StartFrameDelivery([raw_impl](std::shared_ptr<OhosNativeImageReader::Frame> frame) {
        raw_impl->OnSurfaceFrameAvailable(std::move(frame));
    });

    return std::unique_ptr<OhosScreenCapture>(new OhosScreenCapture(std::move(impl)));
}

OhosScreenCapture::OhosScreenCapture(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl)) {}

OhosScreenCapture::~OhosScreenCapture() = default;

bool OhosScreenCapture::Start() {
    if (!impl_ || impl_->released.load(std::memory_order_acquire)) return false;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->capture || !impl_->reader || !impl_->reader->window()) return false;
    if (impl_->running.load(std::memory_order_acquire)) return true;

    impl_->running.store(true, std::memory_order_release);
    const auto res = OH_AVScreenCapture_StartScreenCaptureWithSurface(
        impl_->capture, impl_->reader->window());
    if (res != AV_SCREEN_CAPTURE_ERR_OK) {
        COHAVORA_OHOS_LOGE("OH_AVScreenCapture_StartScreenCaptureWithSurface failed: %{public}d",
                           static_cast<int>(res));
        impl_->running.store(false, std::memory_order_release);
        return false;
    }
    COHAVORA_OHOS_LOGI("OH_AVScreenCapture started (%{public}dx%{public}d, audio=%{public}d)",
                       impl_->config.width, impl_->config.height,
                       impl_->config.capture_system_audio ? 1 : 0);
    return true;
}

void OhosScreenCapture::Stop() {
    if (impl_) {
        impl_->StopCapture();
    }
}

bool OhosScreenCapture::IsRunning() const noexcept {
    return impl_ && impl_->running.load(std::memory_order_acquire);
}

void OhosScreenCapture::SetPaused(bool paused) noexcept {
    if (!impl_) return;
    impl_->paused.store(paused, std::memory_order_release);
    if (APIAVAILABLE(26, 0, 0)) {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->capture && impl_->running.load(std::memory_order_acquire)) {
            if (paused) {
                OH_AVScreenCapture_PauseScreenCapture(impl_->capture);
            } else {
                OH_AVScreenCapture_ResumeScreenCapture(impl_->capture);
            }
        }
    }
}

bool OhosScreenCapture::IsPaused() const noexcept {
    return impl_ && impl_->paused.load(std::memory_order_acquire);
}

bool OhosScreenCapture::PresentPicker() noexcept {
    if (!impl_ || impl_->released.load(std::memory_order_acquire)) return false;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->capture || !impl_->running.load(std::memory_order_acquire)) return false;
    if (APIAVAILABLE(22, 0, 0)) {
        return OH_AVScreenCapture_PresentPicker(impl_->capture) == AV_SCREEN_CAPTURE_ERR_OK;
    }
    return false;
}

bool OhosScreenCapture::UpdateVideoSpec(int32_t width, int32_t height, int32_t fps) noexcept {
    if (!impl_ || impl_->released.load(std::memory_order_acquire) || width <= 0 || height <= 0) {
        return false;
    }
    const int32_t clamped_w = std::clamp(width, 16, 4096) & ~1;
    const int32_t clamped_h = std::clamp(height, 16, 4096) & ~1;
    const int32_t clamped_fps = std::clamp(fps, 1, 60);

    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->capture || !impl_->running.load(std::memory_order_acquire)) {
        return false;
    }

    const auto resize_res = OH_AVScreenCapture_ResizeCanvas(impl_->capture, clamped_w, clamped_h);
    if (resize_res != AV_SCREEN_CAPTURE_ERR_OK) {
        COHAVORA_OHOS_LOGW("OH_AVScreenCapture_ResizeCanvas(%{public}dx%{public}d) returned: %{public}d",
                           clamped_w, clamped_h, static_cast<int>(resize_res));
    } else {
        impl_->config.width = clamped_w;
        impl_->config.height = clamped_h;
    }

    const auto fps_res = OH_AVScreenCapture_SetMaxVideoFrameRate(impl_->capture, clamped_fps);
    if (fps_res != AV_SCREEN_CAPTURE_ERR_OK) {
        COHAVORA_OHOS_LOGW("OH_AVScreenCapture_SetMaxVideoFrameRate(%{public}d) returned: %{public}d",
                           clamped_fps, static_cast<int>(fps_res));
    } else {
        impl_->config.fps = clamped_fps;
    }

    return resize_res == AV_SCREEN_CAPTURE_ERR_OK && fps_res == AV_SCREEN_CAPTURE_ERR_OK;
}

} // namespace livekit::ohos
