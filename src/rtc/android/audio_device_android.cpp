// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "audio_device_android.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include "api/audio/audio_device_defines.h"
#include "modules/audio_device/audio_device_buffer.h"
#include "sdk/android/src/jni/audio_device/audio_common.h"
#include "sdk/android/src/jni/audio_device/audio_device_module.h"
#include "sdk/android/src/jni/audio_device/opensles_player.h"
#include "sdk/android/src/jni/audio_device/opensles_recorder.h"

namespace livekit {
namespace {

// Dynamic Android AAudio C ABI declarations (API 26+, loaded via dlopen("libaaudio.so")).
struct AAudioStreamBuilderOpaque;
struct AAudioStreamOpaque;

using aaudio_result_t = int32_t;
using aaudio_direction_t = int32_t;
using aaudio_format_t = int32_t;
using aaudio_sharing_mode_t = int32_t;
using aaudio_performance_mode_t = int32_t;
using aaudio_usage_t = int32_t;
using aaudio_content_type_t = int32_t;
using aaudio_input_preset_t = int32_t;
using aaudio_data_callback_result_t = int32_t;

constexpr aaudio_result_t kAAudioOk = 0;
constexpr aaudio_direction_t kAAudioDirectionOutput = 0;
constexpr aaudio_direction_t kAAudioDirectionInput = 1;
constexpr aaudio_format_t kAAudioFormatPcmI16 = 1;
constexpr aaudio_sharing_mode_t kAAudioSharingExclusive = 0;
constexpr aaudio_sharing_mode_t kAAudioSharingShared = 1;
constexpr aaudio_performance_mode_t kAAudioPerfLowLatency = 12;
constexpr aaudio_usage_t kAAudioUsageVoiceCommunication = 2;
constexpr aaudio_content_type_t kAAudioContentSpeech = 1;
constexpr aaudio_input_preset_t kAAudioInputPresetVoiceRecognition = 6;
constexpr aaudio_input_preset_t kAAudioInputPresetVoiceCommunication = 7;
constexpr aaudio_result_t kAAudioErrorDisconnected = -899;
constexpr aaudio_data_callback_result_t kAAudioCallbackContinue = 0;
constexpr aaudio_data_callback_result_t kAAudioCallbackStop = 1;

using AAudioDataCallbackFn = aaudio_data_callback_result_t (*)(
    AAudioStreamOpaque* stream,
    void* user_data,
    void* audio_data,
    int32_t num_frames);
using AAudioErrorCallbackFn = void (*)(
    AAudioStreamOpaque* stream,
    void* user_data,
    aaudio_result_t error);

struct AAudioApiTable {
    void* handle = nullptr;
    aaudio_result_t (*create_stream_builder)(AAudioStreamBuilderOpaque**) = nullptr;
    aaudio_result_t (*builder_delete)(AAudioStreamBuilderOpaque*) = nullptr;
    void (*builder_set_direction)(AAudioStreamBuilderOpaque*, aaudio_direction_t) = nullptr;
    void (*builder_set_sample_rate)(AAudioStreamBuilderOpaque*, int32_t) = nullptr;
    void (*builder_set_channel_count)(AAudioStreamBuilderOpaque*, int32_t) = nullptr;
    void (*builder_set_format)(AAudioStreamBuilderOpaque*, aaudio_format_t) = nullptr;
    void (*builder_set_sharing_mode)(AAudioStreamBuilderOpaque*, aaudio_sharing_mode_t) = nullptr;
    void (*builder_set_performance_mode)(AAudioStreamBuilderOpaque*, aaudio_performance_mode_t) = nullptr;
    void (*builder_set_usage)(AAudioStreamBuilderOpaque*, aaudio_usage_t) = nullptr;
    void (*builder_set_content_type)(AAudioStreamBuilderOpaque*, aaudio_content_type_t) = nullptr;
    void (*builder_set_input_preset)(AAudioStreamBuilderOpaque*, aaudio_input_preset_t) = nullptr;
    void (*builder_set_data_callback)(AAudioStreamBuilderOpaque*, AAudioDataCallbackFn, void*) = nullptr;
    void (*builder_set_error_callback)(AAudioStreamBuilderOpaque*, AAudioErrorCallbackFn, void*) = nullptr;
    aaudio_result_t (*builder_open_stream)(AAudioStreamBuilderOpaque*, AAudioStreamOpaque**) = nullptr;
    aaudio_result_t (*stream_close)(AAudioStreamOpaque*) = nullptr;
    aaudio_result_t (*stream_request_start)(AAudioStreamOpaque*) = nullptr;
    aaudio_result_t (*stream_request_stop)(AAudioStreamOpaque*) = nullptr;
    int32_t (*stream_get_sample_rate)(AAudioStreamOpaque*) = nullptr;
    int32_t (*stream_get_channel_count)(AAudioStreamOpaque*) = nullptr;
    int32_t (*stream_get_xrun_count)(AAudioStreamOpaque*) = nullptr;
    int32_t (*stream_get_frames_per_burst)(AAudioStreamOpaque*) = nullptr;
    aaudio_result_t (*stream_set_buffer_size)(AAudioStreamOpaque*, int32_t) = nullptr;
    aaudio_result_t (*stream_get_timestamp)(AAudioStreamOpaque*, clockid_t, int64_t*, int64_t*) = nullptr;
    int64_t (*stream_get_frames_written)(AAudioStreamOpaque*) = nullptr;

    bool IsComplete() const noexcept {
        return create_stream_builder && builder_delete && builder_set_direction &&
               builder_set_sample_rate && builder_set_channel_count && builder_set_format &&
               builder_set_sharing_mode && builder_set_performance_mode &&
               builder_set_data_callback && builder_open_stream && stream_close &&
               stream_request_start && stream_request_stop && stream_get_sample_rate &&
               stream_get_channel_count;
    }
};

template <typename Fn>
Fn LoadSym(void* handle, const char* name) noexcept {
    return reinterpret_cast<Fn>(dlsym(handle, name));
}

const AAudioApiTable& GetAAudioApi() noexcept {
    static AAudioApiTable api;
    static std::once_flag once;
    std::call_once(once, []() {
        void* lib = dlopen("libaaudio.so", RTLD_NOW | RTLD_LOCAL);
        if (!lib) {
            return;
        }
        api.handle = lib;
        api.create_stream_builder = LoadSym<decltype(api.create_stream_builder)>(lib, "AAudio_createStreamBuilder");
        api.builder_delete = LoadSym<decltype(api.builder_delete)>(lib, "AAudioStreamBuilder_delete");
        api.builder_set_direction = LoadSym<decltype(api.builder_set_direction)>(lib, "AAudioStreamBuilder_setDirection");
        api.builder_set_sample_rate = LoadSym<decltype(api.builder_set_sample_rate)>(lib, "AAudioStreamBuilder_setSampleRate");
        api.builder_set_channel_count = LoadSym<decltype(api.builder_set_channel_count)>(lib, "AAudioStreamBuilder_setChannelCount");
        api.builder_set_format = LoadSym<decltype(api.builder_set_format)>(lib, "AAudioStreamBuilder_setFormat");
        api.builder_set_sharing_mode = LoadSym<decltype(api.builder_set_sharing_mode)>(lib, "AAudioStreamBuilder_setSharingMode");
        api.builder_set_performance_mode = LoadSym<decltype(api.builder_set_performance_mode)>(lib, "AAudioStreamBuilder_setPerformanceMode");
        api.builder_set_usage = LoadSym<decltype(api.builder_set_usage)>(lib, "AAudioStreamBuilder_setUsage");
        api.builder_set_content_type = LoadSym<decltype(api.builder_set_content_type)>(lib, "AAudioStreamBuilder_setContentType");
        api.builder_set_input_preset = LoadSym<decltype(api.builder_set_input_preset)>(lib, "AAudioStreamBuilder_setInputPreset");
        api.builder_set_data_callback = LoadSym<decltype(api.builder_set_data_callback)>(lib, "AAudioStreamBuilder_setDataCallback");
        api.builder_set_error_callback = LoadSym<decltype(api.builder_set_error_callback)>(lib, "AAudioStreamBuilder_setErrorCallback");
        api.builder_open_stream = LoadSym<decltype(api.builder_open_stream)>(lib, "AAudioStreamBuilder_openStream");
        api.stream_close = LoadSym<decltype(api.stream_close)>(lib, "AAudioStream_close");
        api.stream_request_start = LoadSym<decltype(api.stream_request_start)>(lib, "AAudioStream_requestStart");
        api.stream_request_stop = LoadSym<decltype(api.stream_request_stop)>(lib, "AAudioStream_requestStop");
        api.stream_get_sample_rate = LoadSym<decltype(api.stream_get_sample_rate)>(lib, "AAudioStream_getSampleRate");
        api.stream_get_channel_count = LoadSym<decltype(api.stream_get_channel_count)>(lib, "AAudioStream_getChannelCount");
        api.stream_get_xrun_count = LoadSym<decltype(api.stream_get_xrun_count)>(lib, "AAudioStream_getXRunCount");
        api.stream_get_frames_per_burst = LoadSym<decltype(api.stream_get_frames_per_burst)>(lib, "AAudioStream_getFramesPerBurst");
        api.stream_set_buffer_size = LoadSym<decltype(api.stream_set_buffer_size)>(lib, "AAudioStream_setBufferSizeInFrames");
        api.stream_get_timestamp = LoadSym<decltype(api.stream_get_timestamp)>(lib, "AAudioStream_getTimestamp");
        api.stream_get_frames_written = LoadSym<decltype(api.stream_get_frames_written)>(lib, "AAudioStream_getFramesWritten");
        if (!api.IsComplete()) {
            dlclose(lib);
            api = AAudioApiTable{};
        }
    });
    return api;
}

class AAudioInputDevice final : public webrtc::jni::AudioInput {
public:
    AAudioInputDevice(const AAudioApiTable& api, int32_t sample_rate, int32_t channels)
        : api_(api), requested_sample_rate_(sample_rate), requested_channels_(channels) {}

    ~AAudioInputDevice() override { Terminate(); }

    int32_t Init() override {
        std::lock_guard<std::mutex> lock(stream_mutex_);
        initialized_ = true;
        return 0;
    }

    int32_t Terminate() override {
        StopRecording();
        std::lock_guard<std::mutex> lock(stream_mutex_);
        initialized_ = false;
        return 0;
    }

    int32_t InitRecording() override {
        std::lock_guard<std::mutex> lock(stream_mutex_);
        if (!initialized_) return -1;
        if (recording_initialized_) return 0;
        if (!OpenStream(kAAudioSharingExclusive) && !OpenStream(kAAudioSharingShared)) {
            return -1;
        }
        const int32_t sr = api_.stream_get_sample_rate(stream_);
        const int32_t ch = api_.stream_get_channel_count(stream_);
        actual_sample_rate_ = sr > 0 ? sr : requested_sample_rate_;
        actual_channels_ = ch > 0 ? ch : requested_channels_;
        frames_per_10ms_ = static_cast<size_t>(actual_sample_rate_ / 100);
        staging_.assign(frames_per_10ms_ * static_cast<size_t>(actual_channels_) * 4, 0);
        staging_count_ = 0;
        if (audio_buffer_) {
            audio_buffer_->SetRecordingSampleRate(static_cast<uint32_t>(actual_sample_rate_));
            audio_buffer_->SetRecordingChannels(static_cast<size_t>(actual_channels_));
        }
        recording_initialized_ = true;
        return 0;
    }

    bool RecordingIsInitialized() const override { return recording_initialized_; }

    int32_t StartRecording() override {
        std::lock_guard<std::mutex> lock(stream_mutex_);
        if (!recording_initialized_ || !stream_) return -1;
        {
            std::lock_guard<std::mutex> reopen_lock(reopen_mutex_);
            if (recording_.load(std::memory_order_acquire)) return 0;
            // A disconnected stream belongs to the recovery worker until it retires.
            if (reopen_in_flight_.load(std::memory_order_acquire)) return -1;
            staging_count_ = 0;
            allow_reopen_ = true;
            reopen_stop_.store(false, std::memory_order_release);
            ++reopen_generation_;
            desired_recording_.store(true, std::memory_order_release);
            recording_.store(true, std::memory_order_release);
        }
        if (api_.stream_request_start(stream_) != kAAudioOk) {
            std::lock_guard<std::mutex> reopen_lock(reopen_mutex_);
            allow_reopen_ = false;
            reopen_stop_.store(true, std::memory_order_release);
            ++reopen_generation_;
            desired_recording_.store(false, std::memory_order_release);
            recording_.store(false, std::memory_order_release);
            return -1;
        }
        return 0;
    }

    int32_t StopRecording() override {
        // Lock order guardrail: never hold stream_mutex_ across JoinReopenWorker()/join(),
        // and never hold reopen_mutex_ across AAudioStream_close().
        JoinReopenWorker();
        std::lock_guard<std::mutex> lock(stream_mutex_);
        if (stream_) {
            api_.stream_request_stop(stream_);
            api_.stream_close(stream_);
            stream_ = nullptr;
        }
        desired_recording_.store(false, std::memory_order_release);
        recording_.store(false, std::memory_order_release);
        recording_initialized_ = false;
        return 0;
    }

    bool Recording() const override { return recording_.load(std::memory_order_acquire); }

    void AttachAudioBuffer(webrtc::AudioDeviceBuffer* audioBuffer) override {
        std::lock_guard<std::mutex> lock(stream_mutex_);
        audio_buffer_ = audioBuffer;
        if (audio_buffer_) {
            audio_buffer_->SetRecordingSampleRate(static_cast<uint32_t>(actual_sample_rate_));
            audio_buffer_->SetRecordingChannels(static_cast<size_t>(actual_channels_));
        }
    }

    bool IsAcousticEchoCancelerSupported() const override { return true; }
    bool IsNoiseSuppressorSupported() const override { return true; }

    int32_t EnableBuiltInAEC(bool enable) override {
        const bool ns = hw_ns_enabled_.load(std::memory_order_acquire);
        const bool prev_aec = hw_aec_enabled_.exchange(enable, std::memory_order_acq_rel);
        const bool prev_voice_comm = prev_aec || ns;
        const bool next_voice_comm = enable || ns;
        if (prev_voice_comm != next_voice_comm && desired_recording_.load(std::memory_order_acquire)) {
            ScheduleAsyncReopen();
        }
        return 0;
    }

    int32_t EnableBuiltInNS(bool enable) override {
        const bool aec = hw_aec_enabled_.load(std::memory_order_acquire);
        const bool prev_ns = hw_ns_enabled_.exchange(enable, std::memory_order_acq_rel);
        const bool prev_voice_comm = aec || prev_ns;
        const bool next_voice_comm = aec || enable;
        if (prev_voice_comm != next_voice_comm && desired_recording_.load(std::memory_order_acquire)) {
            ScheduleAsyncReopen();
        }
        return 0;
    }

    int32_t SetMicrophoneMute(bool mute) override {
        muted_.store(mute, std::memory_order_release);
        return 0;
    }

    std::optional<bool> MicrophoneMute() const override {
        return muted_.load(std::memory_order_acquire);
    }

    std::optional<bool> BuiltInAECIsRequested() const override {
        return hw_aec_enabled_.load(std::memory_order_acquire);
    }
    std::optional<bool> BuiltInAECIsEnabled() const override {
        return hw_aec_enabled_.load(std::memory_order_acquire);
    }
    std::optional<bool> BuiltInNSIsRequested() const override {
        return hw_ns_enabled_.load(std::memory_order_acquire);
    }
    std::optional<bool> BuiltInNSIsEnabled() const override {
        return hw_ns_enabled_.load(std::memory_order_acquire);
    }

private:
    bool OpenStream(aaudio_sharing_mode_t sharing_mode) {
        AAudioStreamBuilderOpaque* builder = nullptr;
        if (api_.create_stream_builder(&builder) != kAAudioOk || !builder) {
            return false;
        }
        api_.builder_set_direction(builder, kAAudioDirectionInput);
        api_.builder_set_sample_rate(builder, requested_sample_rate_);
        api_.builder_set_channel_count(builder, requested_channels_);
        api_.builder_set_format(builder, kAAudioFormatPcmI16);
        api_.builder_set_sharing_mode(builder, sharing_mode);
        api_.builder_set_performance_mode(builder, kAAudioPerfLowLatency);
        if (api_.builder_set_input_preset) {
            const aaudio_input_preset_t preset =
                (hw_aec_enabled_.load(std::memory_order_acquire) ||
                 hw_ns_enabled_.load(std::memory_order_acquire))
                    ? kAAudioInputPresetVoiceCommunication
                    : kAAudioInputPresetVoiceRecognition;
            api_.builder_set_input_preset(builder, preset);
        }
        api_.builder_set_data_callback(builder, &OnDataCallback, this);
        if (api_.builder_set_error_callback) {
            api_.builder_set_error_callback(builder, &OnErrorCallback, this);
        }
        AAudioStreamOpaque* opened = nullptr;
        const aaudio_result_t rc = api_.builder_open_stream(builder, &opened);
        api_.builder_delete(builder);
        if (rc != kAAudioOk || !opened) {
            return false;
        }
        stream_ = opened;
        return true;
    }

    static aaudio_data_callback_result_t OnDataCallback(
        AAudioStreamOpaque*,
        void* user_data,
        void* audio_data,
        int32_t num_frames) {
        auto* self = static_cast<AAudioInputDevice*>(user_data);
        if (!self || !self->recording_.load(std::memory_order_acquire)) {
            return kAAudioCallbackStop;
        }
        if (!self->audio_buffer_ || !audio_data || num_frames <= 0) {
            return kAAudioCallbackContinue;
        }
        const size_t ch = static_cast<size_t>(self->actual_channels_);
        const size_t samples_10ms = self->frames_per_10ms_ * ch;
        const size_t incoming = static_cast<size_t>(num_frames) * ch;
        const auto* src = static_cast<const int16_t*>(audio_data);
        const bool muted = self->muted_.load(std::memory_order_acquire);

        size_t consumed = 0;
        while (consumed < incoming) {
            const size_t room = self->staging_.size() - self->staging_count_;
            if (room == 0) {
                self->staging_count_ = 0;
                break;
            }
            const size_t take = (std::min)(room, incoming - consumed);
            if (muted) {
                std::memset(self->staging_.data() + self->staging_count_, 0, take * sizeof(int16_t));
            } else {
                std::memcpy(self->staging_.data() + self->staging_count_, src + consumed, take * sizeof(int16_t));
            }
            self->staging_count_ += take;
            consumed += take;

            while (self->staging_count_ >= samples_10ms) {
                self->audio_buffer_->SetRecordedBuffer(self->staging_.data(), self->frames_per_10ms_);
                self->audio_buffer_->DeliverRecordedData();
                const size_t rem = self->staging_count_ - samples_10ms;
                if (rem > 0) {
                    std::memmove(self->staging_.data(), self->staging_.data() + samples_10ms, rem * sizeof(int16_t));
                }
                self->staging_count_ = rem;
            }
        }
        return kAAudioCallbackContinue;
    }

    bool CanReopen(uint64_t gen) {
        std::lock_guard<std::mutex> lock(reopen_mutex_);
        return allow_reopen_ &&
               !reopen_stop_.load(std::memory_order_acquire) &&
               reopen_generation_ == gen &&
               desired_recording_.load(std::memory_order_acquire);
    }

    void JoinReopenWorker() {
        std::thread worker;
        {
            std::lock_guard<std::mutex> lock(reopen_mutex_);
            allow_reopen_ = false;
            reopen_stop_.store(true, std::memory_order_release);
            ++reopen_generation_;
            desired_recording_.store(false, std::memory_order_release);
            recording_.store(false, std::memory_order_release);
            worker = std::move(reopen_thread_);
        }
        {
            std::lock_guard<std::mutex> cv_lock(reopen_cv_mutex_);
        }
        reopen_cv_.notify_all();
        if (worker.joinable()) {
            worker.join();
        }
    }

    void ScheduleAsyncReopen(std::optional<aaudio_result_t> error = std::nullopt) {
        std::lock_guard<std::mutex> lock(reopen_mutex_);
        if (error) {
            // Serialize the inactive transition and recovery claim with external Start.
            recording_.store(false, std::memory_order_release);
            if (*error != kAAudioErrorDisconnected || !desired_recording_.load(std::memory_order_acquire)) {
                return;
            }
        }
        if (!allow_reopen_ || reopen_stop_.load(std::memory_order_acquire)) {
            return;
        }
        if (reopen_in_flight_.exchange(true, std::memory_order_acq_rel)) {
            return;
        }
        if (reopen_thread_.joinable()) {
            reopen_thread_.join();
        }
        const uint64_t gen = reopen_generation_;
        reopen_thread_ = std::thread([this, gen]() {
            for (int attempt = 0; attempt < 3; ++attempt) {
                {
                    std::unique_lock<std::mutex> cv_lock(reopen_cv_mutex_);
                    reopen_cv_.wait_for(cv_lock, std::chrono::milliseconds(80), [this]() {
                        return reopen_stop_.load(std::memory_order_acquire) ||
                               !desired_recording_.load(std::memory_order_acquire);
                    });
                }
                if (!CanReopen(gen)) {
                    break;
                }
                // Consistent lock order: stream_mutex_ -> reopen_mutex_.
                // Never hold reopen_mutex_ across AAudioStream_close() or stream_request_start().
                std::lock_guard<std::mutex> lock(stream_mutex_);
                if (!CanReopen(gen)) {
                    break;
                }
                if (stream_) {
                    api_.stream_request_stop(stream_);
                    api_.stream_close(stream_);
                    stream_ = nullptr;
                }
                if (OpenStream(kAAudioSharingExclusive) || OpenStream(kAAudioSharingShared)) {
                    if (!CanReopen(gen)) {
                        api_.stream_close(stream_);
                        stream_ = nullptr;
                        break;
                    }
                    const int32_t sr = api_.stream_get_sample_rate(stream_);
                    const int32_t ch = api_.stream_get_channel_count(stream_);
                    actual_sample_rate_ = sr > 0 ? sr : requested_sample_rate_;
                    actual_channels_ = ch > 0 ? ch : requested_channels_;
                    frames_per_10ms_ = static_cast<size_t>(actual_sample_rate_ / 100);
                    staging_.assign(frames_per_10ms_ * static_cast<size_t>(actual_channels_) * 4, 0);
                    staging_count_ = 0;
                    if (audio_buffer_) {
                        audio_buffer_->SetRecordingSampleRate(static_cast<uint32_t>(actual_sample_rate_));
                        audio_buffer_->SetRecordingChannels(static_cast<size_t>(actual_channels_));
                    }
                    bool allow_start = false;
                    {
                        std::lock_guard<std::mutex> reopen_lock(reopen_mutex_);
                        allow_start = allow_reopen_ &&
                                      !reopen_stop_.load(std::memory_order_acquire) &&
                                      reopen_generation_ == gen &&
                                      desired_recording_.load(std::memory_order_acquire);
                        if (allow_start) {
                            recording_.store(true, std::memory_order_release);
                        }
                    }
                    if (!allow_start) {
                        api_.stream_close(stream_);
                        stream_ = nullptr;
                        break;
                    }
                    if (api_.stream_request_start(stream_) == kAAudioOk) {
                        // Publish completion under the scheduler lock. A disconnect
                        // during start either consumes another attempt here or
                        // schedules a fresh worker after this one retires.
                        std::lock_guard<std::mutex> done_lock(reopen_mutex_);
                        if (recording_.load(std::memory_order_acquire)) {
                            reopen_in_flight_.store(false, std::memory_order_release);
                            return;
                        }
                    }
                    recording_.store(false, std::memory_order_release);
                    api_.stream_close(stream_);
                    stream_ = nullptr;
                }
                if (attempt == 2) {
                    // Exhaustion must allow the next Init to open a fresh stream.
                    recording_initialized_.store(false, std::memory_order_release);
                    std::lock_guard<std::mutex> failed_lock(reopen_mutex_);
                    allow_reopen_ = false;
                    desired_recording_.store(false, std::memory_order_release);
                    reopen_in_flight_.store(false, std::memory_order_release);
                    return;
                }
            }
            // Cancelled by Stop; Stop owns final stream cleanup.
            std::lock_guard<std::mutex> done_lock(reopen_mutex_);
            reopen_in_flight_.store(false, std::memory_order_release);
        });
    }

    static void OnErrorCallback(AAudioStreamOpaque*, void* user_data, aaudio_result_t error) {
        auto* self = static_cast<AAudioInputDevice*>(user_data);
        if (!self) return;
        self->ScheduleAsyncReopen(error);
    }

    const AAudioApiTable& api_;
    int32_t requested_sample_rate_ = 48000;
    int32_t requested_channels_ = 1;
    int32_t actual_sample_rate_ = 48000;
    int32_t actual_channels_ = 1;
    size_t frames_per_10ms_ = 480;
    bool initialized_ = false;
    std::atomic<bool> recording_initialized_{false};
    std::atomic<bool> hw_aec_enabled_{true};
    std::atomic<bool> hw_ns_enabled_{true};
    std::atomic<bool> desired_recording_{false};
    std::atomic<bool> recording_{false};
    std::atomic<bool> muted_{false};
    std::mutex stream_mutex_;
    std::mutex reopen_mutex_;
    std::mutex reopen_cv_mutex_;
    std::condition_variable reopen_cv_;
    bool allow_reopen_ = false;         // guarded by reopen_mutex_
    uint64_t reopen_generation_ = 0;    // guarded by reopen_mutex_
    std::atomic<bool> reopen_stop_{true};
    std::atomic<bool> reopen_in_flight_{false};
    std::thread reopen_thread_;
    webrtc::AudioDeviceBuffer* audio_buffer_ = nullptr;
    AAudioStreamOpaque* stream_ = nullptr;
    std::vector<int16_t> staging_;
    size_t staging_count_ = 0;
};

class AAudioOutputDevice final : public webrtc::jni::AudioOutput {
public:
    AAudioOutputDevice(const AAudioApiTable& api, int32_t sample_rate, int32_t channels)
        : api_(api), requested_sample_rate_(sample_rate), requested_channels_(channels) {}

    ~AAudioOutputDevice() override { Terminate(); }

    int32_t Init() override {
        std::lock_guard<std::mutex> lock(stream_mutex_);
        initialized_ = true;
        return 0;
    }

    int32_t Terminate() override {
        StopPlayout();
        std::lock_guard<std::mutex> lock(stream_mutex_);
        initialized_ = false;
        return 0;
    }

    int32_t InitPlayout() override {
        std::lock_guard<std::mutex> lock(stream_mutex_);
        if (!initialized_) return -1;
        if (playout_initialized_) return 0;
        if (!OpenStream(kAAudioSharingExclusive) && !OpenStream(kAAudioSharingShared)) {
            return -1;
        }
        const int32_t sr = api_.stream_get_sample_rate(stream_);
        const int32_t ch = api_.stream_get_channel_count(stream_);
        actual_sample_rate_ = sr > 0 ? sr : requested_sample_rate_;
        actual_channels_ = ch > 0 ? ch : requested_channels_;
        frames_per_10ms_ = static_cast<size_t>(actual_sample_rate_ / 100);
        playout_fifo_.assign(frames_per_10ms_ * static_cast<size_t>(actual_channels_) * 4, 0);
        fifo_read_ = 0;
        fifo_write_ = 0;
        if (audio_buffer_) {
            audio_buffer_->SetPlayoutSampleRate(static_cast<uint32_t>(actual_sample_rate_));
            audio_buffer_->SetPlayoutChannels(static_cast<size_t>(actual_channels_));
        }
        playout_initialized_ = true;
        return 0;
    }

    bool PlayoutIsInitialized() const override { return playout_initialized_; }

    int32_t StartPlayout() override {
        std::lock_guard<std::mutex> lock(stream_mutex_);
        if (!playout_initialized_ || !stream_) return -1;
        {
            std::lock_guard<std::mutex> reopen_lock(reopen_mutex_);
            if (playing_.load(std::memory_order_acquire)) return 0;
            // A disconnected stream belongs to the recovery worker until it retires.
            if (reopen_in_flight_.load(std::memory_order_acquire)) return -1;
            fifo_read_ = 0;
            fifo_write_ = 0;
            allow_reopen_ = true;
            reopen_stop_.store(false, std::memory_order_release);
            ++reopen_generation_;
            desired_playing_.store(true, std::memory_order_release);
            playing_.store(true, std::memory_order_release);
        }
        if (api_.stream_request_start(stream_) != kAAudioOk) {
            std::lock_guard<std::mutex> reopen_lock(reopen_mutex_);
            allow_reopen_ = false;
            reopen_stop_.store(true, std::memory_order_release);
            ++reopen_generation_;
            desired_playing_.store(false, std::memory_order_release);
            playing_.store(false, std::memory_order_release);
            return -1;
        }
        return 0;
    }

    int32_t StopPlayout() override {
        // Lock order guardrail: never hold stream_mutex_ across JoinReopenWorker()/join(),
        // and never hold reopen_mutex_ across AAudioStream_close().
        JoinReopenWorker();
        std::lock_guard<std::mutex> lock(stream_mutex_);
        if (stream_) {
            api_.stream_request_stop(stream_);
            api_.stream_close(stream_);
            stream_ = nullptr;
        }
        desired_playing_.store(false, std::memory_order_release);
        playing_.store(false, std::memory_order_release);
        playout_initialized_ = false;
        return 0;
    }

    bool Playing() const override { return playing_.load(std::memory_order_acquire); }
    bool SpeakerVolumeIsAvailable() override { return false; }
    int SetSpeakerVolume(uint32_t) override { return -1; }
    std::optional<uint32_t> SpeakerVolume() const override { return std::nullopt; }
    std::optional<uint32_t> MaxSpeakerVolume() const override { return std::nullopt; }
    std::optional<uint32_t> MinSpeakerVolume() const override { return std::nullopt; }

    void AttachAudioBuffer(webrtc::AudioDeviceBuffer* audioBuffer) override {
        std::lock_guard<std::mutex> lock(stream_mutex_);
        audio_buffer_ = audioBuffer;
        if (audio_buffer_) {
            audio_buffer_->SetPlayoutSampleRate(static_cast<uint32_t>(actual_sample_rate_));
            audio_buffer_->SetPlayoutChannels(static_cast<size_t>(actual_channels_));
        }
    }

    int GetPlayoutUnderrunCount() override {
        std::lock_guard<std::mutex> lock(stream_mutex_);
        if (stream_ && api_.stream_get_xrun_count) {
            return api_.stream_get_xrun_count(stream_);
        }
        return 0;
    }

    std::optional<webrtc::AudioDeviceModule::Stats> GetStats() const override {
        std::lock_guard<std::mutex> lock(stats_mutex_);
        if (stats_.total_samples_count == 0) {
            return std::nullopt;
        }
        return stats_;
    }

private:
    double EstimatePlayoutDelaySecondsLocked(AAudioStreamOpaque* stream) const {
        if (stream && api_.stream_get_timestamp && api_.stream_get_frames_written && actual_sample_rate_ > 0) {
            int64_t presented_pos = 0;
            int64_t presented_ns = 0;
            if (api_.stream_get_timestamp(stream, CLOCK_MONOTONIC, &presented_pos, &presented_ns) == kAAudioOk) {
                const int64_t written = api_.stream_get_frames_written(stream);
                struct timespec now_ts{};
                if (clock_gettime(CLOCK_MONOTONIC, &now_ts) == 0 && written >= presented_pos) {
                    const int64_t now_ns =
                        static_cast<int64_t>(now_ts.tv_sec) * 1'000'000'000LL + now_ts.tv_nsec;
                    const double queued_s =
                        static_cast<double>(written - presented_pos) / static_cast<double>(actual_sample_rate_);
                    const double elapsed_since_ts_s = static_cast<double>(now_ns - presented_ns) / 1e9;
                    const double est_s = queued_s - elapsed_since_ts_s;
                    if (est_s >= 0.005 && est_s <= 0.250) {
                        return est_s;
                    }
                }
            }
        }
        return 0.020;
    }
    bool OpenStream(aaudio_sharing_mode_t sharing_mode) {
        AAudioStreamBuilderOpaque* builder = nullptr;
        if (api_.create_stream_builder(&builder) != kAAudioOk || !builder) {
            return false;
        }
        api_.builder_set_direction(builder, kAAudioDirectionOutput);
        api_.builder_set_sample_rate(builder, requested_sample_rate_);
        api_.builder_set_channel_count(builder, requested_channels_);
        api_.builder_set_format(builder, kAAudioFormatPcmI16);
        api_.builder_set_sharing_mode(builder, sharing_mode);
        api_.builder_set_performance_mode(builder, kAAudioPerfLowLatency);
        if (api_.builder_set_usage) {
            api_.builder_set_usage(builder, kAAudioUsageVoiceCommunication);
        }
        if (api_.builder_set_content_type) {
            api_.builder_set_content_type(builder, kAAudioContentSpeech);
        }
        api_.builder_set_data_callback(builder, &OnDataCallback, this);
        if (api_.builder_set_error_callback) {
            api_.builder_set_error_callback(builder, &OnErrorCallback, this);
        }
        AAudioStreamOpaque* opened = nullptr;
        const aaudio_result_t rc = api_.builder_open_stream(builder, &opened);
        api_.builder_delete(builder);
        if (rc != kAAudioOk || !opened) {
            return false;
        }
        if (api_.stream_get_frames_per_burst && api_.stream_set_buffer_size) {
            const int32_t burst = api_.stream_get_frames_per_burst(opened);
            if (burst > 0) {
                (void)api_.stream_set_buffer_size(opened, burst * 2);
            }
        }
        stream_ = opened;
        return true;
    }

    static aaudio_data_callback_result_t OnDataCallback(
        AAudioStreamOpaque* stream,
        void* user_data,
        void* audio_data,
        int32_t num_frames) {
        auto* self = static_cast<AAudioOutputDevice*>(user_data);
        if (!self || !self->playing_.load(std::memory_order_acquire)) {
            return kAAudioCallbackStop;
        }
        if (!audio_data || num_frames <= 0) {
            return kAAudioCallbackContinue;
        }
        const size_t ch = static_cast<size_t>(self->actual_channels_);
        const size_t needed = static_cast<size_t>(num_frames) * ch;
        const size_t block_samples = self->frames_per_10ms_ * ch;
        auto* dst = static_cast<int16_t*>(audio_data);
        if (!self->audio_buffer_ || block_samples == 0) {
            std::memset(dst, 0, needed * sizeof(int16_t));
            return kAAudioCallbackContinue;
        }

        size_t written = 0;
        while (written < needed) {
            const size_t avail = self->fifo_write_ - self->fifo_read_;
            if (avail == 0) {
                self->fifo_read_ = 0;
                self->fifo_write_ = 0;
                const int32_t pulled = self->audio_buffer_->RequestPlayoutData(self->frames_per_10ms_);
                if (pulled > 0) {
                    const int32_t got = self->audio_buffer_->GetPlayoutData(self->playout_fifo_.data());
                    if (got > 0) {
                        self->fifo_write_ = static_cast<size_t>(got) * ch;
                    }
                }
                if (self->fifo_write_ == 0) {
                    std::memset(dst + written, 0, (needed - written) * sizeof(int16_t));
                    break;
                }
            }
            const size_t copy_n = (std::min)(needed - written, self->fifo_write_ - self->fifo_read_);
            std::memcpy(dst + written, self->playout_fifo_.data() + self->fifo_read_, copy_n * sizeof(int16_t));
            self->fifo_read_ += copy_n;
            written += copy_n;
        }
        if (self->actual_sample_rate_ > 0) {
            const double delay_s = self->EstimatePlayoutDelaySecondsLocked(stream);
            const double dur_s = static_cast<double>(num_frames) / static_cast<double>(self->actual_sample_rate_);
            std::lock_guard<std::mutex> slock(self->stats_mutex_);
            self->stats_.total_samples_count += static_cast<uint64_t>(num_frames);
            self->stats_.total_samples_duration_s += dur_s;
            self->stats_.total_playout_delay_s += delay_s * static_cast<double>(num_frames);
        }
        return kAAudioCallbackContinue;
    }

    bool CanReopen(uint64_t gen) {
        std::lock_guard<std::mutex> lock(reopen_mutex_);
        return allow_reopen_ &&
               !reopen_stop_.load(std::memory_order_acquire) &&
               reopen_generation_ == gen &&
               desired_playing_.load(std::memory_order_acquire);
    }

    void JoinReopenWorker() {
        std::thread worker;
        {
            std::lock_guard<std::mutex> lock(reopen_mutex_);
            allow_reopen_ = false;
            reopen_stop_.store(true, std::memory_order_release);
            ++reopen_generation_;
            desired_playing_.store(false, std::memory_order_release);
            playing_.store(false, std::memory_order_release);
            worker = std::move(reopen_thread_);
        }
        {
            std::lock_guard<std::mutex> cv_lock(reopen_cv_mutex_);
        }
        reopen_cv_.notify_all();
        if (worker.joinable()) {
            worker.join();
        }
    }

    void ScheduleAsyncReopen(std::optional<aaudio_result_t> error = std::nullopt) {
        std::lock_guard<std::mutex> lock(reopen_mutex_);
        if (error) {
            // Serialize the inactive transition and recovery claim with external Start.
            playing_.store(false, std::memory_order_release);
            if (*error != kAAudioErrorDisconnected || !desired_playing_.load(std::memory_order_acquire)) {
                return;
            }
        }
        if (!allow_reopen_ || reopen_stop_.load(std::memory_order_acquire)) {
            return;
        }
        if (reopen_in_flight_.exchange(true, std::memory_order_acq_rel)) {
            return;
        }
        if (reopen_thread_.joinable()) {
            reopen_thread_.join();
        }
        const uint64_t gen = reopen_generation_;
        reopen_thread_ = std::thread([this, gen]() {
            for (int attempt = 0; attempt < 3; ++attempt) {
                {
                    std::unique_lock<std::mutex> cv_lock(reopen_cv_mutex_);
                    reopen_cv_.wait_for(cv_lock, std::chrono::milliseconds(80), [this]() {
                        return reopen_stop_.load(std::memory_order_acquire) ||
                               !desired_playing_.load(std::memory_order_acquire);
                    });
                }
                if (!CanReopen(gen)) {
                    break;
                }
                // Consistent lock order: stream_mutex_ -> reopen_mutex_.
                // Never hold reopen_mutex_ across AAudioStream_close() or stream_request_start().
                std::lock_guard<std::mutex> lock(stream_mutex_);
                if (!CanReopen(gen)) {
                    break;
                }
                if (stream_) {
                    api_.stream_request_stop(stream_);
                    api_.stream_close(stream_);
                    stream_ = nullptr;
                }
                if (OpenStream(kAAudioSharingExclusive) || OpenStream(kAAudioSharingShared)) {
                    if (!CanReopen(gen)) {
                        api_.stream_close(stream_);
                        stream_ = nullptr;
                        break;
                    }
                    const int32_t sr = api_.stream_get_sample_rate(stream_);
                    const int32_t ch = api_.stream_get_channel_count(stream_);
                    actual_sample_rate_ = sr > 0 ? sr : requested_sample_rate_;
                    actual_channels_ = ch > 0 ? ch : requested_channels_;
                    frames_per_10ms_ = static_cast<size_t>(actual_sample_rate_ / 100);
                    playout_fifo_.assign(frames_per_10ms_ * static_cast<size_t>(actual_channels_) * 4, 0);
                    fifo_read_ = 0;
                    fifo_write_ = 0;
                    if (audio_buffer_) {
                        audio_buffer_->SetPlayoutSampleRate(static_cast<uint32_t>(actual_sample_rate_));
                        audio_buffer_->SetPlayoutChannels(static_cast<size_t>(actual_channels_));
                    }
                    bool allow_start = false;
                    {
                        std::lock_guard<std::mutex> reopen_lock(reopen_mutex_);
                        allow_start = allow_reopen_ &&
                                      !reopen_stop_.load(std::memory_order_acquire) &&
                                      reopen_generation_ == gen &&
                                      desired_playing_.load(std::memory_order_acquire);
                        if (allow_start) {
                            playing_.store(true, std::memory_order_release);
                        }
                    }
                    if (!allow_start) {
                        api_.stream_close(stream_);
                        stream_ = nullptr;
                        break;
                    }
                    if (api_.stream_request_start(stream_) == kAAudioOk) {
                        // Publish completion under the scheduler lock. A disconnect
                        // during start either consumes another attempt here or
                        // schedules a fresh worker after this one retires.
                        std::lock_guard<std::mutex> done_lock(reopen_mutex_);
                        if (playing_.load(std::memory_order_acquire)) {
                            reopen_in_flight_.store(false, std::memory_order_release);
                            return;
                        }
                    }
                    playing_.store(false, std::memory_order_release);
                    api_.stream_close(stream_);
                    stream_ = nullptr;
                }
                if (attempt == 2) {
                    // Exhaustion must allow the next Init to open a fresh stream.
                    playout_initialized_.store(false, std::memory_order_release);
                    std::lock_guard<std::mutex> failed_lock(reopen_mutex_);
                    allow_reopen_ = false;
                    desired_playing_.store(false, std::memory_order_release);
                    reopen_in_flight_.store(false, std::memory_order_release);
                    return;
                }
            }
            // Cancelled by Stop; Stop owns final stream cleanup.
            std::lock_guard<std::mutex> done_lock(reopen_mutex_);
            reopen_in_flight_.store(false, std::memory_order_release);
        });
    }

    static void OnErrorCallback(AAudioStreamOpaque*, void* user_data, aaudio_result_t error) {
        auto* self = static_cast<AAudioOutputDevice*>(user_data);
        if (!self) return;
        self->ScheduleAsyncReopen(error);
    }

    const AAudioApiTable& api_;
    int32_t requested_sample_rate_ = 48000;
    int32_t requested_channels_ = 1;
    int32_t actual_sample_rate_ = 48000;
    int32_t actual_channels_ = 1;
    size_t frames_per_10ms_ = 480;
    bool initialized_ = false;
    std::atomic<bool> playout_initialized_{false};
    std::atomic<bool> desired_playing_{false};
    std::atomic<bool> playing_{false};
    std::mutex stream_mutex_;
    std::mutex reopen_mutex_;
    std::mutex reopen_cv_mutex_;
    std::condition_variable reopen_cv_;
    bool allow_reopen_ = false;         // guarded by reopen_mutex_
    uint64_t reopen_generation_ = 0;    // guarded by reopen_mutex_
    std::atomic<bool> reopen_stop_{true};
    std::atomic<bool> reopen_in_flight_{false};
    std::thread reopen_thread_;
    mutable std::mutex stats_mutex_;
    webrtc::AudioDeviceModule::Stats stats_{};
    webrtc::AudioDeviceBuffer* audio_buffer_ = nullptr;
    AAudioStreamOpaque* stream_ = nullptr;
    std::vector<int16_t> playout_fifo_;
    size_t fifo_read_ = 0;
    size_t fifo_write_ = 0;
};

} // namespace

webrtc::scoped_refptr<webrtc::AudioDeviceModule> CreateAndroidPlayoutDevice(
    const webrtc::Environment& env) {
    constexpr int sample_rate = 48000;
    const auto& aaudio = GetAAudioApi();
    if (aaudio.IsComplete()) {
        auto input = std::make_unique<AAudioInputDevice>(aaudio, sample_rate, 1);
        auto output = std::make_unique<AAudioOutputDevice>(aaudio, sample_rate, 1);
        return webrtc::jni::CreateAudioDeviceModuleFromInputAndOutput(
            env, webrtc::AudioDeviceModule::kPlatformDefaultAudio,
            false, false, webrtc::jni::kLowLatencyModeDelayEstimateInMilliseconds,
            std::move(input), std::move(output));
    }

    // OpenSL ES rescue when libaaudio.so is unavailable (older Android devices).
    const webrtc::AudioParameters parameters(sample_rate, 1, sample_rate / 100);
    webrtc::scoped_refptr<webrtc::jni::OpenSLEngineManager> engine(
        new webrtc::jni::OpenSLEngineManager());
    auto input = std::make_unique<webrtc::jni::OpenSLESRecorder>(parameters, engine);
    auto output = std::make_unique<webrtc::jni::OpenSLESPlayer>(parameters, std::move(engine));
    return webrtc::jni::CreateAudioDeviceModuleFromInputAndOutput(
        env, webrtc::AudioDeviceModule::kAndroidOpenSLESAudio,
        false, false, webrtc::jni::kLowLatencyModeDelayEstimateInMilliseconds,
        std::move(input), std::move(output));
}

} // namespace livekit
