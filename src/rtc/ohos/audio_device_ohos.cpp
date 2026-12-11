// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "audio_device_ohos.h"

#include "ohos_log.h"
#include "rtc/webrtc_manager.h"

#include "api/make_ref_counted.h"

#include <info/application_target_sdk_version.h>
#include <ohaudio/native_audiocapturer.h>
#include <ohaudio/native_audio_resource_manager.h>
#include <ohaudio/native_audio_session_manager.h>
#include <ohaudio/native_audio_stream_manager.h>
#include <ohaudio/native_audiorenderer.h>
#include <ohaudio/native_audiostream_base.h>
#include <ohaudio/native_audiostreambuilder.h>
#include <qos/qos.h>

#include <semaphore.h>
#include <time.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace livekit::ohos {
namespace {

constexpr int32_t kDefaultSampleRate = 48000;
constexpr int32_t kFrameMs = 10;
constexpr size_t kMaxScratchBytes = 48000 * 2 * 2 / 10; // 100ms max staging guard

uint64_t NowMonotonicMs() noexcept {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000ULL +
           static_cast<uint64_t>(ts.tv_nsec) / 1000000ULL;
}

int64_t NowMonotonicNs() noexcept {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000000000LL +
           static_cast<int64_t>(ts.tv_nsec);
}

void OnSessionInputDeviceChanged(OH_AudioDeviceDescriptorArray* devices,
                                 OH_AudioStream_DeviceChangeReason reason) {
    OH_AudioSessionManager* mgr = nullptr;
    if (devices) {
        COHAVORA_OHOS_LOGI("OHAudio input device changed count=%{public}u reason=%{public}d",
                           devices->size, static_cast<int>(reason));
        if (OH_AudioManager_GetAudioSessionManager(&mgr) == AUDIOCOMMON_RESULT_SUCCESS && mgr) {
            OH_AudioSessionManager_ReleaseDevices(mgr, devices);
        }
    }
}

class VoipAudioSessionKeeper {
public:
    static VoipAudioSessionKeeper& Instance() {
        static auto* const inst = new VoipAudioSessionKeeper();
        return *inst;
    }

    void Acquire() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (ref_count_++ > 0) {
            return;
        }
        OH_AudioSessionManager* mgr = nullptr;
        if (OH_AudioManager_GetAudioSessionManager(&mgr) != AUDIOCOMMON_RESULT_SUCCESS || !mgr) {
            return;
        }
        OH_AudioSessionManager_SetScene(mgr, AUDIO_SESSION_SCENE_VOICE_COMMUNICATION);
        if (APIAVAILABLE(24, 0, 0)) {
            OH_AudioSessionManager_SetBehavior(mgr, MUTE_WHEN_INTERRUPTED);
        }
        OH_AudioSession_Strategy strategy{};
        strategy.concurrencyMode = CONCURRENCY_DEFAULT;
        const auto act_rc = OH_AudioSessionManager_ActivateAudioSession(mgr, &strategy);
        if (act_rc != AUDIOCOMMON_RESULT_SUCCESS) {
            COHAVORA_OHOS_LOGW("ActivateAudioSession failed: %{public}d", static_cast<int>(act_rc));
        }
        OH_AudioDevice_Type cur_default = AUDIO_DEVICE_TYPE_INVALID;
        if (OH_AudioSessionManager_GetDefaultOutputDevice(mgr, &cur_default) != AUDIOCOMMON_RESULT_SUCCESS ||
            cur_default != AUDIO_DEVICE_TYPE_EARPIECE) {
            OH_AudioSessionManager_SetDefaultOutputDevice(mgr, AUDIO_DEVICE_TYPE_SPEAKER);
        }
        if (APIAVAILABLE(21, 0, 0)) {
            OH_AudioSessionManager_SetBluetoothAndNearlinkPreferredRecordCategory(
                mgr, PREFERRED_LOW_LATENCY);
            if (!input_cb_registered_) {
                if (OH_AudioSessionManager_RegisterCurrentInputDeviceChangeCallback(
                        mgr, &OnSessionInputDeviceChanged) == AUDIOCOMMON_RESULT_SUCCESS) {
                    input_cb_registered_ = true;
                }
            }
        }
    }

    void Release() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (ref_count_ <= 0) {
            ref_count_ = 0;
            return;
        }
        if (--ref_count_ > 0) {
            return;
        }
        OH_AudioSessionManager* mgr = nullptr;
        if (OH_AudioManager_GetAudioSessionManager(&mgr) != AUDIOCOMMON_RESULT_SUCCESS || !mgr) {
            input_cb_registered_ = false;
            return;
        }
        if (APIAVAILABLE(21, 0, 0)) {
            if (input_cb_registered_) {
                OH_AudioSessionManager_UnregisterCurrentInputDeviceChangeCallback(
                    mgr, &OnSessionInputDeviceChanged);
                input_cb_registered_ = false;
            }
        }
        OH_AudioSessionManager_DeactivateAudioSession(mgr);
    }

    void SetCaptureMuteHintIfActive(bool muted) {
        if (APIAVAILABLE(24, 0, 0)) {
            std::lock_guard<std::mutex> lock(mutex_);
            if (ref_count_ <= 0) return;
            OH_AudioSessionManager* mgr = nullptr;
            if (OH_AudioManager_GetAudioSessionManager(&mgr) == AUDIOCOMMON_RESULT_SUCCESS && mgr) {
                OH_AudioSessionManager_SetCaptureMuteHint(mgr, muted);
            }
        }
    }

private:
    std::mutex mutex_;
    int32_t ref_count_ = 0;
    bool input_cb_registered_ = false;
};

struct WorkgroupHandle {
    OH_AudioResourceManager* mgr = nullptr;
    OH_AudioWorkgroup* group = nullptr;
    int32_t thread_token = -1;
    bool thread_added = false;

    void Init(const char* name) {
        if (group) return;
        if (OH_AudioManager_GetAudioResourceManager(&mgr) != AUDIOCOMMON_RESULT_SUCCESS || !mgr) {
            mgr = nullptr;
            return;
        }
        if (OH_AudioResourceManager_CreateWorkgroup(mgr, name, &group) != AUDIOCOMMON_RESULT_SUCCESS) {
            group = nullptr;
        }
    }

    void AttachCurrentThreadOnce() {
        if (!group || thread_added) return;
        int32_t token = -1;
        if (OH_AudioWorkgroup_AddCurrentThread(group, &token) == AUDIOCOMMON_RESULT_SUCCESS) {
            thread_token = token;
            thread_added = true;
        }
    }

    void BeginFrame(uint64_t budget_ms = 10) const {
        if (!group || !thread_added) return;
        const uint64_t start_ms = NowMonotonicMs();
        OH_AudioWorkgroup_Start(group, start_ms, start_ms + budget_ms);
    }

    void EndFrame() const {
        if (!group || !thread_added) return;
        OH_AudioWorkgroup_Stop(group);
    }

    void DetachCurrentThread() {
        if (group && thread_added) {
            OH_AudioWorkgroup_RemoveThread(group, thread_token);
            thread_added = false;
            thread_token = -1;
        }
    }

    void Release() {
        if (group && mgr) {
            if (thread_added) {
                OH_AudioWorkgroup_RemoveThread(group, thread_token);
                thread_added = false;
                thread_token = -1;
            }
            OH_AudioResourceManager_ReleaseWorkgroup(mgr, group);
        }
        group = nullptr;
        mgr = nullptr;
    }
};

class OhosAudioDeviceModule : public webrtc::AudioDeviceModule {
public:
    explicit OhosAudioDeviceModule(const webrtc::Environment& env) {
        (void)env;
    }

    ~OhosAudioDeviceModule() override {
        Terminate();
    }

    int32_t ActiveAudioLayer(AudioLayer* audioLayer) const override {
        if (!audioLayer) return -1;
        *audioLayer = kPlatformDefaultAudio;
        return 0;
    }

    int32_t RegisterAudioCallback(webrtc::AudioTransport* audioCallback) override {
        std::lock_guard<std::mutex> lock(transport_mutex_);
        audio_transport_ = audioCallback;
        return 0;
    }

    int32_t Init() override {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (initialized_) return 0;
        initialized_ = true;
        COHAVORA_OHOS_LOGI("OhosAudioDeviceModule initialized");
        return 0;
    }

    int32_t Terminate() override {
        StopPlayout();
        StopRecording();
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            playout_initialized_ = false;
            recording_initialized_ = false;
            speaker_initialized_ = false;
            microphone_initialized_ = false;
            initialized_ = false;
        }
        {
            std::lock_guard<std::mutex> lock(transport_mutex_);
            audio_transport_ = nullptr;
        }
        return 0;
    }

    bool Initialized() const override {
        std::lock_guard<std::mutex> lock(state_mutex_);
        return initialized_;
    }

    int16_t PlayoutDevices() override { return 1; }
    int16_t RecordingDevices() override { return 1; }

    int32_t PlayoutDeviceName(uint16_t index,
                              char name[webrtc::kAdmMaxDeviceNameSize],
                              char guid[webrtc::kAdmMaxGuidSize]) override {
        if (index != 0) return -1;
        if (name) std::snprintf(name, webrtc::kAdmMaxDeviceNameSize, "HarmonyOS Audio Output");
        if (guid) std::snprintf(guid, webrtc::kAdmMaxGuidSize, "ohos-default-playout");
        return 0;
    }

    int32_t RecordingDeviceName(uint16_t index,
                                char name[webrtc::kAdmMaxDeviceNameSize],
                                char guid[webrtc::kAdmMaxGuidSize]) override {
        if (index != 0) return -1;
        if (name) std::snprintf(name, webrtc::kAdmMaxDeviceNameSize, "HarmonyOS Audio Input");
        if (guid) std::snprintf(guid, webrtc::kAdmMaxGuidSize, "ohos-default-recording");
        return 0;
    }

    int32_t SetPlayoutDevice(uint16_t index) override { return index == 0 ? 0 : -1; }
    int32_t SetPlayoutDevice(WindowsDeviceType) override { return 0; }
    int32_t SetRecordingDevice(uint16_t index) override { return index == 0 ? 0 : -1; }
    int32_t SetRecordingDevice(WindowsDeviceType) override { return 0; }

    int32_t PlayoutIsAvailable(bool* available) override {
        if (!available) return -1;
        *available = true;
        return 0;
    }

    int32_t InitPlayout() override {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (!initialized_) return -1;
        if (playout_initialized_) return 0;
        if (playing_.load(std::memory_order_acquire)) return -1;

        OH_AudioStreamBuilder* builder = nullptr;
        if (OH_AudioStreamBuilder_Create(&builder, AUDIOSTREAM_TYPE_RENDERER) != AUDIOSTREAM_SUCCESS ||
            !builder) {
            COHAVORA_OHOS_LOGE("OHAudio failed to create renderer builder");
            return -1;
        }

        const int32_t channels = stereo_playout_ ? 2 : 1;
        const int32_t samples_10ms = kDefaultSampleRate / (1000 / kFrameMs);
        OH_AudioStreamBuilder_SetSamplingRate(builder, kDefaultSampleRate);
        OH_AudioStreamBuilder_SetChannelCount(builder, channels);
        OH_AudioStreamBuilder_SetSampleFormat(builder, AUDIOSTREAM_SAMPLE_S16LE);
        OH_AudioStreamBuilder_SetEncodingType(builder, AUDIOSTREAM_ENCODING_TYPE_RAW);
        OH_AudioStreamBuilder_SetLatencyMode(builder, AUDIOSTREAM_LATENCY_MODE_FAST);
        OH_AudioStreamBuilder_SetRendererInfo(builder, AUDIOSTREAM_USAGE_VIDEO_COMMUNICATION);
        OH_AudioStreamBuilder_SetFrameSizeInCallback(builder, samples_10ms);

        if (OH_AudioStreamBuilder_SetRendererWriteDataCallback(
                builder, &OnRendererWriteData, this) != AUDIOSTREAM_SUCCESS ||
            OH_AudioStreamBuilder_SetRendererOutputDeviceChangeCallback(
                builder, &OnRendererOutputDeviceChange, this) != AUDIOSTREAM_SUCCESS ||
            OH_AudioStreamBuilder_SetRendererInterruptCallback(
                builder, &OnRendererInterrupt, this) != AUDIOSTREAM_SUCCESS ||
            OH_AudioStreamBuilder_SetRendererErrorCallback(
                builder, &OnRendererError, this) != AUDIOSTREAM_SUCCESS) {
            COHAVORA_OHOS_LOGE("OHAudio failed to set renderer callbacks");
            OH_AudioStreamBuilder_Destroy(builder);
            return -1;
        }

        OH_AudioRenderer* renderer = nullptr;
        const auto gen_res = OH_AudioStreamBuilder_GenerateRenderer(builder, &renderer);
        OH_AudioStreamBuilder_Destroy(builder);
        if (gen_res != AUDIOSTREAM_SUCCESS || !renderer) {
            COHAVORA_OHOS_LOGE("OHAudio GenerateRenderer failed: %{public}d (missing audio device?)", gen_res);
            return -1;
        }

        int32_t negotiated_rate = kDefaultSampleRate;
        if (OH_AudioRenderer_GetSamplingRate(renderer, &negotiated_rate) == AUDIOSTREAM_SUCCESS &&
            negotiated_rate > 0) {
            playout_sample_rate_ = negotiated_rate;
        } else {
            playout_sample_rate_ = kDefaultSampleRate;
        }
        playout_channels_ = channels;
        renderer_ = renderer;
        playout_initialized_ = true;
        COHAVORA_OHOS_LOGI("OHAudio renderer initialized: %{public}d Hz, %{public}d ch",
                           playout_sample_rate_, playout_channels_);
        return 0;
    }

    bool PlayoutIsInitialized() const override {
        std::lock_guard<std::mutex> lock(state_mutex_);
        return playout_initialized_;
    }

    int32_t RecordingIsAvailable(bool* available) override {
        if (!available) return -1;
        *available = true;
        return 0;
    }

    int32_t InitRecording() override {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (!initialized_) return -1;
        if (recording_initialized_) return 0;
        if (recording_.load(std::memory_order_acquire)) return -1;

        OH_AudioStreamBuilder* builder = nullptr;
        if (OH_AudioStreamBuilder_Create(&builder, AUDIOSTREAM_TYPE_CAPTURER) != AUDIOSTREAM_SUCCESS ||
            !builder) {
            COHAVORA_OHOS_LOGE("OHAudio failed to create capturer builder");
            return -1;
        }

        const int32_t channels = stereo_recording_ ? 2 : 1;
        const int32_t samples_10ms = kDefaultSampleRate / (1000 / kFrameMs);
        OH_AudioStreamBuilder_SetSamplingRate(builder, kDefaultSampleRate);
        OH_AudioStreamBuilder_SetChannelCount(builder, channels);
        OH_AudioStreamBuilder_SetSampleFormat(builder, AUDIOSTREAM_SAMPLE_S16LE);
        OH_AudioStreamBuilder_SetEncodingType(builder, AUDIOSTREAM_ENCODING_TYPE_RAW);
        OH_AudioStreamBuilder_SetLatencyMode(builder, AUDIOSTREAM_LATENCY_MODE_FAST);
        OH_AudioStreamBuilder_SetCapturerInfo(builder, AUDIOSTREAM_SOURCE_TYPE_VOICE_COMMUNICATION);
        OH_AudioStreamBuilder_SetCapturerWillMuteWhenInterrupted(builder, true);
        OH_AudioStreamBuilder_SetFrameSizeInCallback(builder, samples_10ms);

        if (OH_AudioStreamBuilder_SetCapturerReadDataCallback(
                builder, &OnCapturerReadData, this) != AUDIOSTREAM_SUCCESS ||
            OH_AudioStreamBuilder_SetCapturerDeviceChangeCallback(
                builder, &OnCapturerDeviceChange, this) != AUDIOSTREAM_SUCCESS ||
            OH_AudioStreamBuilder_SetCapturerInterruptCallback(
                builder, &OnCapturerInterrupt, this) != AUDIOSTREAM_SUCCESS ||
            OH_AudioStreamBuilder_SetCapturerErrorCallback(
                builder, &OnCapturerError, this) != AUDIOSTREAM_SUCCESS) {
            COHAVORA_OHOS_LOGE("OHAudio failed to set capturer callbacks");
            OH_AudioStreamBuilder_Destroy(builder);
            return -1;
        }

        OH_AudioCapturer* capturer = nullptr;
        const auto gen_res = OH_AudioStreamBuilder_GenerateCapturer(builder, &capturer);
        OH_AudioStreamBuilder_Destroy(builder);
        if (gen_res != AUDIOSTREAM_SUCCESS || !capturer) {
            COHAVORA_OHOS_LOGE("OHAudio GenerateCapturer failed: %{public}d (missing mic device?)", gen_res);
            return -1;
        }

        int32_t negotiated_rate = kDefaultSampleRate;
        if (OH_AudioCapturer_GetSamplingRate(capturer, &negotiated_rate) == AUDIOSTREAM_SUCCESS &&
            negotiated_rate > 0) {
            recording_sample_rate_ = negotiated_rate;
        } else {
            recording_sample_rate_ = kDefaultSampleRate;
        }
        recording_channels_ = channels;
        capturer_ = capturer;
        recording_initialized_ = true;
        COHAVORA_OHOS_LOGI("OHAudio capturer initialized: %{public}d Hz, %{public}d ch",
                           recording_sample_rate_, recording_channels_);
        return 0;
    }

    bool RecordingIsInitialized() const override {
        std::lock_guard<std::mutex> lock(state_mutex_);
        return recording_initialized_;
    }

    int32_t StartPlayout() override {
        OH_AudioRenderer* renderer = nullptr;
        bool acquired_session = false;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            if (!playout_initialized_ || !renderer_) return -1;
            if (playing_.load(std::memory_order_acquire)) return 0;
            renderer = renderer_;
            playout_stash_.clear();
            playout_stash_offset_ = 0;
            total_written_frames_.store(0, std::memory_order_release);
            playout_qos_set_.store(false, std::memory_order_release);
            renderer_workgroup_.Init("cohavora_adm_playout");
            playing_.store(true, std::memory_order_release);
            if (!playout_session_held_) {
                playout_session_held_ = true;
                acquired_session = true;
            }
        }
        if (acquired_session) {
            VoipAudioSessionKeeper::Instance().Acquire();
        }
        const auto res = OH_AudioRenderer_Start(renderer);
        if (res != AUDIOSTREAM_SUCCESS) {
            COHAVORA_OHOS_LOGE("OHAudio renderer Start failed: %{public}d", res);
            playing_.store(false, std::memory_order_release);
            if (acquired_session) {
                {
                    std::lock_guard<std::mutex> lock(state_mutex_);
                    playout_session_held_ = false;
                }
                VoipAudioSessionKeeper::Instance().Release();
            }
            return -1;
        }
        return 0;
    }

    int32_t StopPlayout() override {
        OH_AudioRenderer* renderer = nullptr;
        bool release_session = false;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            playing_.store(false, std::memory_order_release);
            renderer = renderer_;
            renderer_ = nullptr;
            playout_initialized_ = false;
            release_session = std::exchange(playout_session_held_, false);
        }
        if (renderer) {
            OH_AudioRenderer_Stop(renderer);
            OH_AudioRenderer_Release(renderer);
        }
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            renderer_workgroup_.Release();
        }
        if (release_session) {
            VoipAudioSessionKeeper::Instance().Release();
        }
        {
            std::lock_guard<std::mutex> lock(playout_buf_mutex_);
            std::vector<uint8_t>().swap(playout_stash_);
            playout_stash_offset_ = 0;
        }
        return 0;
    }

    bool Playing() const override {
        return playing_.load(std::memory_order_acquire);
    }

    int32_t StartRecording() override {
        OH_AudioCapturer* capturer = nullptr;
        bool acquired_session = false;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            if (!recording_initialized_ || !capturer_) return -1;
            if (recording_.load(std::memory_order_acquire)) return 0;
            capturer = capturer_;
            capture_stash_.clear();
            capture_qos_set_.store(false, std::memory_order_release);
            capturer_workgroup_.Init("cohavora_adm_capture");
            recording_.store(true, std::memory_order_release);
            if (!capture_session_held_) {
                capture_session_held_ = true;
                acquired_session = true;
            }
        }
        if (acquired_session) {
            VoipAudioSessionKeeper::Instance().Acquire();
        }
        const auto res = OH_AudioCapturer_Start(capturer);
        if (res != AUDIOSTREAM_SUCCESS) {
            COHAVORA_OHOS_LOGE("OHAudio capturer Start failed: %{public}d", res);
            recording_.store(false, std::memory_order_release);
            if (acquired_session) {
                {
                    std::lock_guard<std::mutex> lock(state_mutex_);
                    capture_session_held_ = false;
                }
                VoipAudioSessionKeeper::Instance().Release();
            }
            return -1;
        }
        return 0;
    }

    int32_t StopRecording() override {
        OH_AudioCapturer* capturer = nullptr;
        bool release_session = false;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            recording_.store(false, std::memory_order_release);
            capturer = capturer_;
            capturer_ = nullptr;
            recording_initialized_ = false;
            release_session = std::exchange(capture_session_held_, false);
        }
        if (capturer) {
            OH_AudioCapturer_Stop(capturer);
            OH_AudioCapturer_Release(capturer);
        }
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            capturer_workgroup_.Release();
        }
        if (release_session) {
            VoipAudioSessionKeeper::Instance().Release();
        }
        {
            std::lock_guard<std::mutex> lock(capture_buf_mutex_);
            std::vector<uint8_t>().swap(capture_stash_);
        }
        return 0;
    }

    bool Recording() const override {
        return recording_.load(std::memory_order_acquire);
    }

    int32_t InitSpeaker() override {
        std::lock_guard<std::mutex> lock(state_mutex_);
        speaker_initialized_ = true;
        return 0;
    }
    bool SpeakerIsInitialized() const override {
        std::lock_guard<std::mutex> lock(state_mutex_);
        return speaker_initialized_;
    }

    int32_t InitMicrophone() override {
        std::lock_guard<std::mutex> lock(state_mutex_);
        microphone_initialized_ = true;
        return 0;
    }
    bool MicrophoneIsInitialized() const override {
        std::lock_guard<std::mutex> lock(state_mutex_);
        return microphone_initialized_;
    }

    int32_t SpeakerVolumeIsAvailable(bool* available) override {
        if (!available) return -1;
        *available = true;
        return 0;
    }
    int32_t SetSpeakerVolume(uint32_t volume) override {
        const uint32_t clamped = std::min<uint32_t>(volume, 255);
        speaker_volume_.store(clamped, std::memory_order_release);
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (renderer_) {
            OH_AudioRenderer_SetVolume(renderer_, static_cast<float>(clamped) / 255.0f);
        }
        return 0;
    }
    int32_t SpeakerVolume(uint32_t* volume) const override {
        if (!volume) return -1;
        *volume = speaker_volume_.load(std::memory_order_acquire);
        return 0;
    }
    int32_t MaxSpeakerVolume(uint32_t* maxVolume) const override {
        if (!maxVolume) return -1;
        *maxVolume = 255;
        return 0;
    }
    int32_t MinSpeakerVolume(uint32_t* minVolume) const override {
        if (!minVolume) return -1;
        *minVolume = 0;
        return 0;
    }

    int32_t MicrophoneVolumeIsAvailable(bool* available) override {
        if (!available) return -1;
        *available = false;
        return 0;
    }
    int32_t SetMicrophoneVolume(uint32_t) override { return -1; }
    int32_t MicrophoneVolume(uint32_t*) const override { return -1; }
    int32_t MaxMicrophoneVolume(uint32_t*) const override { return -1; }
    int32_t MinMicrophoneVolume(uint32_t*) const override { return -1; }

    int32_t SpeakerMuteIsAvailable(bool* available) override {
        if (!available) return -1;
        *available = true;
        return 0;
    }
    int32_t SetSpeakerMute(bool enable) override {
        speaker_mute_.store(enable, std::memory_order_release);
        return 0;
    }
    int32_t SpeakerMute(bool* enabled) const override {
        if (!enabled) return -1;
        *enabled = speaker_mute_.load(std::memory_order_acquire);
        return 0;
    }

    int32_t MicrophoneMuteIsAvailable(bool* available) override {
        if (!available) return -1;
        *available = true;
        return 0;
    }
    int32_t SetMicrophoneMute(bool enable) override {
        mic_mute_.store(enable, std::memory_order_release);
        if (APIAVAILABLE(24, 0, 0)) {
            std::lock_guard<std::mutex> lock(state_mutex_);
            if (capturer_) {
                OH_AudioCapturer_SetMuteHint(capturer_, enable);
            }
        }
        VoipAudioSessionKeeper::Instance().SetCaptureMuteHintIfActive(enable);
        return 0;
    }
    int32_t MicrophoneMute(bool* enabled) const override {
        if (!enabled) return -1;
        *enabled = mic_mute_.load(std::memory_order_acquire);
        return 0;
    }

    int32_t StereoPlayoutIsAvailable(bool* available) const override {
        if (!available) return -1;
        *available = true;
        return 0;
    }
    int32_t SetStereoPlayout(bool enable) override {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (playout_initialized_) return -1;
        stereo_playout_ = enable;
        return 0;
    }
    int32_t StereoPlayout(bool* enabled) const override {
        if (!enabled) return -1;
        std::lock_guard<std::mutex> lock(state_mutex_);
        *enabled = stereo_playout_;
        return 0;
    }

    int32_t StereoRecordingIsAvailable(bool* available) const override {
        if (!available) return -1;
        *available = true;
        return 0;
    }
    int32_t SetStereoRecording(bool enable) override {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (recording_initialized_) return -1;
        stereo_recording_ = enable;
        return 0;
    }
    int32_t StereoRecording(bool* enabled) const override {
        if (!enabled) return -1;
        std::lock_guard<std::mutex> lock(state_mutex_);
        *enabled = stereo_recording_;
        return 0;
    }

    int32_t PlayoutDelay(uint16_t* delayMS) const override {
        if (!delayMS) return -1;
        *delayMS = playout_delay_ms_.load(std::memory_order_relaxed);
        return 0;
    }

    bool BuiltInAECIsAvailable() const override { return false; }
    bool BuiltInAGCIsAvailable() const override { return false; }
    bool BuiltInNSIsAvailable() const override { return false; }
    int32_t EnableBuiltInAEC(bool) override { return -1; }
    int32_t EnableBuiltInAGC(bool) override { return -1; }
    int32_t EnableBuiltInNS(bool) override { return -1; }

private:
    static OH_AudioData_Callback_Result OnRendererWriteData(OH_AudioRenderer* renderer,
                                                            void* userData,
                                                            void* buffer,
                                                            int32_t length) {
        auto* self = static_cast<OhosAudioDeviceModule*>(userData);
        if (!self || !buffer || length <= 0) {
            return AUDIO_DATA_CALLBACK_RESULT_INVALID;
        }
        if (!self->playout_qos_set_.exchange(true, std::memory_order_acq_rel)) {
            OH_QoS_SetThreadQoS(QOS_USER_INTERACTIVE);
            self->renderer_workgroup_.AttachCurrentThreadOnce();
        }
        self->renderer_workgroup_.BeginFrame(10);
        const OH_AudioData_Callback_Result rc =
            self->HandleWriteData(renderer, static_cast<uint8_t*>(buffer), static_cast<size_t>(length));
        self->renderer_workgroup_.EndFrame();
        return rc;
    }

    static void OnRendererOutputDeviceChange(OH_AudioRenderer*,
                                             void*,
                                             OH_AudioStream_DeviceChangeReason reason) {
        COHAVORA_OHOS_LOGI("OHAudio renderer output device changed reason=%{public}d",
                           static_cast<int>(reason));
    }

    static void OnRendererInterrupt(OH_AudioRenderer* renderer,
                                    void* userData,
                                    OH_AudioInterrupt_ForceType type,
                                    OH_AudioInterrupt_Hint hint) {
        COHAVORA_OHOS_LOGI("OHAudio renderer interrupt type=%{public}d hint=%{public}d",
                           static_cast<int>(type), static_cast<int>(hint));
        auto* self = static_cast<OhosAudioDeviceModule*>(userData);
        if (!self || !renderer) return;
        if (hint == AUDIOSTREAM_INTERRUPT_HINT_RESUME ||
            hint == AUDIOSTREAM_INTERRUPT_HINT_UNMUTE) {
            if (self->playing_.load(std::memory_order_acquire)) {
                OH_AudioRenderer_Start(renderer);
            }
        }
    }

    static void OnRendererError(OH_AudioRenderer*, void*, OH_AudioStream_Result error) {
        COHAVORA_OHOS_LOGE("OHAudio renderer error=%{public}d", static_cast<int>(error));
    }

    static void OnCapturerReadData(OH_AudioCapturer*,
                                   void* userData,
                                   void* buffer,
                                   int32_t length) {
        auto* self = static_cast<OhosAudioDeviceModule*>(userData);
        if (!self || !buffer || length <= 0) {
            return;
        }
        if (!self->capture_qos_set_.exchange(true, std::memory_order_acq_rel)) {
            OH_QoS_SetThreadQoS(QOS_USER_INTERACTIVE);
            self->capturer_workgroup_.AttachCurrentThreadOnce();
        }
        self->capturer_workgroup_.BeginFrame(10);
        self->HandleReadData(static_cast<const uint8_t*>(buffer), static_cast<size_t>(length));
        self->capturer_workgroup_.EndFrame();
    }

    static void OnCapturerDeviceChange(OH_AudioCapturer*,
                                       void*,
                                       OH_AudioDeviceDescriptorArray* deviceArray) {
        COHAVORA_OHOS_LOGI("OHAudio capturer device changed count=%{public}u",
                           deviceArray ? deviceArray->size : 0u);
    }

    static void OnCapturerInterrupt(OH_AudioCapturer* capturer,
                                    void* userData,
                                    OH_AudioInterrupt_ForceType type,
                                    OH_AudioInterrupt_Hint hint) {
        COHAVORA_OHOS_LOGI("OHAudio capturer interrupt type=%{public}d hint=%{public}d",
                           static_cast<int>(type), static_cast<int>(hint));
        auto* self = static_cast<OhosAudioDeviceModule*>(userData);
        if (!self || !capturer) return;
        if (hint == AUDIOSTREAM_INTERRUPT_HINT_RESUME ||
            hint == AUDIOSTREAM_INTERRUPT_HINT_UNMUTE) {
            if (self->recording_.load(std::memory_order_acquire)) {
                OH_AudioCapturer_Start(capturer);
            }
        }
    }

    static void OnCapturerError(OH_AudioCapturer*, void*, OH_AudioStream_Result error) {
        COHAVORA_OHOS_LOGE("OHAudio capturer error=%{public}d", static_cast<int>(error));
    }

    void UpdatePlayoutDelayFromRenderer(OH_AudioRenderer* renderer,
                                        size_t bytes_written,
                                        size_t bytes_per_sample,
                                        size_t sample_rate) {
        if (!renderer || bytes_per_sample == 0) return;
        const int64_t written_frames = total_written_frames_.fetch_add(
            static_cast<int64_t>(bytes_written / bytes_per_sample), std::memory_order_relaxed) +
            static_cast<int64_t>(bytes_written / bytes_per_sample);
        if (APIAVAILABLE(23, 0, 0)) {
            int32_t latency_ms = 0;
            if (OH_AudioRenderer_GetLatency(
                    renderer, AUDIOSTREAM_LATENCY_TYPE_ALL, &latency_ms) == AUDIOSTREAM_SUCCESS &&
                latency_ms > 0) {
                playout_delay_ms_.store(
                    static_cast<uint16_t>(std::clamp<int32_t>(latency_ms, 5, 500)),
                    std::memory_order_relaxed);
                return;
            }
        }
        int64_t hw_pos = 0;
        int64_t hw_ts_ns = 0;
        if (OH_AudioRenderer_GetAudioTimestampInfo(
                renderer, &hw_pos, &hw_ts_ns) == AUDIOSTREAM_SUCCESS &&
            hw_pos >= 0 && written_frames >= hw_pos) {
            const int64_t buffered_frames = written_frames - hw_pos;
            const int64_t elapsed_ms = std::max<int64_t>(0, (NowMonotonicNs() - hw_ts_ns) / 1000000LL);
            const int64_t buffered_ms =
                (buffered_frames * 1000LL) / std::max<int64_t>(1, static_cast<int64_t>(sample_rate));
            const int64_t est_ms = std::clamp<int64_t>(buffered_ms - elapsed_ms, 10, 250);
            playout_delay_ms_.store(static_cast<uint16_t>(est_ms), std::memory_order_relaxed);
            return;
        }
        OH_AudioStream_FastStatus fast = AUDIOSTREAM_FASTSTATUS_NORMAL;
        if (OH_AudioRenderer_GetFastStatus(renderer, &fast) == AUDIOSTREAM_SUCCESS) {
            playout_delay_ms_.store(
                fast == AUDIOSTREAM_FASTSTATUS_FAST ? 12 : 25, std::memory_order_relaxed);
        }
    }

    OH_AudioData_Callback_Result HandleWriteData(OH_AudioRenderer* renderer,
                                                 uint8_t* dst,
                                                 size_t dst_bytes) {
        if (!playing_.load(std::memory_order_acquire)) {
            std::memset(dst, 0, dst_bytes);
            return AUDIO_DATA_CALLBACK_RESULT_VALID;
        }

        const size_t channels = static_cast<size_t>(std::max(1, playout_channels_));
        const size_t sample_rate = static_cast<size_t>(std::max(8000, playout_sample_rate_));
        const size_t bytes_per_sample = 2 * channels;
        const size_t samples_10ms = sample_rate / 100;
        const size_t chunk_bytes = samples_10ms * bytes_per_sample;

        std::lock_guard<std::mutex> buf_lock(playout_buf_mutex_);
        size_t written = 0;
        while (written < dst_bytes) {
            if (playout_stash_offset_ >= playout_stash_.size()) {
                playout_stash_.resize(chunk_bytes);
                playout_stash_offset_ = 0;

                size_t samples_out = 0;
                int64_t elapsed_ms = 0;
                int64_t ntp_ms = 0;
                int32_t res = -1;
                {
                    std::lock_guard<std::mutex> cb_lock(transport_mutex_);
                    if (audio_transport_) {
                        res = audio_transport_->NeedMorePlayData(
                            samples_10ms, bytes_per_sample, channels,
                            static_cast<uint32_t>(sample_rate),
                            playout_stash_.data(), samples_out, &elapsed_ms, &ntp_ms);
                    }
                }
                const size_t produced_bytes = (res == 0)
                    ? std::min(chunk_bytes, samples_out * bytes_per_sample)
                    : 0;
                if (produced_bytes < chunk_bytes) {
                    std::memset(playout_stash_.data() + produced_bytes, 0,
                                chunk_bytes - produced_bytes);
                }
            }

            const size_t avail = playout_stash_.size() - playout_stash_offset_;
            const size_t to_copy = std::min(avail, dst_bytes - written);
            std::memcpy(dst + written, playout_stash_.data() + playout_stash_offset_, to_copy);
            playout_stash_offset_ += to_copy;
            written += to_copy;
        }

        if (speaker_mute_.load(std::memory_order_acquire)) {
            std::memset(dst, 0, dst_bytes);
        }
        UpdatePlayoutDelayFromRenderer(renderer, dst_bytes, bytes_per_sample, sample_rate);
        return AUDIO_DATA_CALLBACK_RESULT_VALID;
    }

    void HandleReadData(const uint8_t* src, size_t src_bytes) {
        if (!recording_.load(std::memory_order_acquire)) {
            return;
        }
        const size_t channels = static_cast<size_t>(std::max(1, recording_channels_));
        const size_t sample_rate = static_cast<size_t>(std::max(8000, recording_sample_rate_));
        const size_t bytes_per_sample = 2 * channels;
        const size_t samples_10ms = sample_rate / 100;
        const size_t chunk_bytes = samples_10ms * bytes_per_sample;
        if (chunk_bytes == 0 || src_bytes > kMaxScratchBytes) {
            return;
        }

        const bool muted = mic_mute_.load(std::memory_order_acquire);
        std::lock_guard<std::mutex> buf_lock(capture_buf_mutex_);
        if (capture_stash_.size() + src_bytes > kMaxScratchBytes) {
            capture_stash_.clear();
        }
        const size_t old_size = capture_stash_.size();
        capture_stash_.resize(old_size + src_bytes);
        if (muted) {
            std::memset(capture_stash_.data() + old_size, 0, src_bytes);
        } else {
            std::memcpy(capture_stash_.data() + old_size, src, src_bytes);
        }

        size_t consumed = 0;
        while (capture_stash_.size() - consumed >= chunk_bytes) {
            uint32_t new_mic_level = 0;
            {
                std::lock_guard<std::mutex> cb_lock(transport_mutex_);
                if (audio_transport_) {
                    audio_transport_->RecordedDataIsAvailable(
                        capture_stash_.data() + consumed,
                        samples_10ms, bytes_per_sample, channels,
                        static_cast<uint32_t>(sample_rate),
                        20, 0, 0, false, new_mic_level);
                }
            }
            consumed += chunk_bytes;
        }
        if (consumed > 0) {
            capture_stash_.erase(capture_stash_.begin(),
                                 capture_stash_.begin() + static_cast<std::ptrdiff_t>(consumed));
        }
    }

    mutable std::mutex state_mutex_;
    bool initialized_ = false;
    bool playout_initialized_ = false;
    bool recording_initialized_ = false;
    bool speaker_initialized_ = false;
    bool microphone_initialized_ = false;
    bool stereo_playout_ = false;
    bool stereo_recording_ = false;
    bool playout_session_held_ = false;
    bool capture_session_held_ = false;
    int32_t playout_sample_rate_ = kDefaultSampleRate;
    int32_t playout_channels_ = 1;
    int32_t recording_sample_rate_ = kDefaultSampleRate;
    int32_t recording_channels_ = 1;
    OH_AudioRenderer* renderer_ = nullptr;
    OH_AudioCapturer* capturer_ = nullptr;
    WorkgroupHandle renderer_workgroup_;
    WorkgroupHandle capturer_workgroup_;
    std::atomic<bool> playout_qos_set_{false};
    std::atomic<bool> capture_qos_set_{false};
    std::atomic<int64_t> total_written_frames_{0};
    std::atomic<uint16_t> playout_delay_ms_{20};

    std::atomic<bool> playing_{false};
    std::atomic<bool> recording_{false};
    std::atomic<bool> speaker_mute_{false};
    std::atomic<bool> mic_mute_{false};
    std::atomic<uint32_t> speaker_volume_{255};

    std::mutex transport_mutex_;
    webrtc::AudioTransport* audio_transport_ = nullptr;

    std::mutex playout_buf_mutex_;
    std::vector<uint8_t> playout_stash_;
    size_t playout_stash_offset_ = 0;

    std::mutex capture_buf_mutex_;
    std::vector<uint8_t> capture_stash_;
};

} // namespace

struct OhosMicCapture::Impl {
    static constexpr size_t kRingCapacitySamples = 32768; // power of 2 (~680ms @ 48kHz mono)
    static constexpr size_t kRingMask = kRingCapacitySamples - 1;

    explicit Impl(const OhosMicCaptureConfig& cfg, OhosMicStateCallback cb)
        : config(cfg), state_cb(std::move(cb)) {
        config.sample_rate = std::clamp<int32_t>(config.sample_rate, 8000, 48000);
        config.channels = std::clamp<int32_t>(config.channels, 1, 2);
        muted.store(config.initial_muted, std::memory_order_release);
        ring.resize(kRingCapacitySamples, 0);
        sem_init(&data_sem, 0, 0);
    }

    ~Impl() {
        Stop();
        sem_destroy(&data_sem);
    }

    OH_AudioStream_SourceType ResolveSourceTypeLocked() const noexcept {
        if (!config.enable_hardware_3a) {
            return AUDIOSTREAM_SOURCE_TYPE_UNPROCESSED;
        }
        if (!directive_disable_platform_ns) {
            return AUDIOSTREAM_SOURCE_TYPE_VOICE_COMMUNICATION;
        }
        if (!directive_keep_platform_aec) {
            return AUDIOSTREAM_SOURCE_TYPE_UNPROCESSED;
        }
        OH_AudioStreamManager* stream_mgr = nullptr;
        if (OH_AudioManager_GetAudioStreamManager(&stream_mgr) == AUDIOCOMMON_RESULT_SUCCESS &&
            stream_mgr) {
            static constexpr OH_AudioStream_SourceType kCandidates[] = {
                AUDIOSTREAM_SOURCE_TYPE_LIVE,
                AUDIOSTREAM_SOURCE_TYPE_MIC,
            };
            for (const OH_AudioStream_SourceType candidate : kCandidates) {
                bool aec_supported = false;
                if (OH_AudioStreamManager_IsAcousticEchoCancelerSupported(
                        stream_mgr, candidate, &aec_supported) == AUDIOCOMMON_RESULT_SUCCESS &&
                    aec_supported) {
                    bool nr_enabled = false;
                    if (APIAVAILABLE(21, 0, 0)) {
                        nr_enabled =
                            OH_AudioStreamManager_IsIntelligentNoiseReductionEnabledForCurrentDevice(
                                stream_mgr, candidate);
                    }
                    if (!nr_enabled) {
                        return candidate;
                    }
                }
            }
        }
        // Preserve hardware AEC whenever no non-NS AEC-capable source type is available.
        return AUDIOSTREAM_SOURCE_TYPE_VOICE_COMMUNICATION;
    }

    bool CreateCapturerLocked(OH_AudioCapturer** out_capturer,
                              int32_t* out_rate,
                              int32_t* out_channels,
                              OH_AudioStream_SourceType* out_source_type) {
        OH_AudioStreamBuilder* builder = nullptr;
        if (OH_AudioStreamBuilder_Create(&builder, AUDIOSTREAM_TYPE_CAPTURER) != AUDIOSTREAM_SUCCESS ||
            !builder) {
            return false;
        }
        const int32_t rate = config.sample_rate;
        const int32_t ch = config.channels;
        const int32_t samples_10ms = std::max<int32_t>(1, rate / 100);
        const OH_AudioStream_SourceType source_type = ResolveSourceTypeLocked();

        OH_AudioStreamBuilder_SetSamplingRate(builder, rate);
        OH_AudioStreamBuilder_SetChannelCount(builder, ch);
        OH_AudioStreamBuilder_SetSampleFormat(builder, AUDIOSTREAM_SAMPLE_S16LE);
        OH_AudioStreamBuilder_SetEncodingType(builder, AUDIOSTREAM_ENCODING_TYPE_RAW);
        OH_AudioStreamBuilder_SetLatencyMode(builder, AUDIOSTREAM_LATENCY_MODE_FAST);
        OH_AudioStreamBuilder_SetCapturerInfo(builder, source_type);
        OH_AudioStreamBuilder_SetCapturerWillMuteWhenInterrupted(builder, true);
        OH_AudioStreamBuilder_SetFrameSizeInCallback(builder, samples_10ms);

        if (OH_AudioStreamBuilder_SetCapturerReadDataCallback(
                builder, &OnMicReadDataStatic, this) != AUDIOSTREAM_SUCCESS ||
            OH_AudioStreamBuilder_SetCapturerDeviceChangeCallback(
                builder, &OnMicDeviceChangeStatic, this) != AUDIOSTREAM_SUCCESS ||
            OH_AudioStreamBuilder_SetCapturerInterruptCallback(
                builder, &OnMicInterruptStatic, this) != AUDIOSTREAM_SUCCESS ||
            OH_AudioStreamBuilder_SetCapturerErrorCallback(
                builder, &OnMicErrorStatic, this) != AUDIOSTREAM_SUCCESS) {
            OH_AudioStreamBuilder_Destroy(builder);
            return false;
        }

        OH_AudioCapturer* cap = nullptr;
        const auto gen_rc = OH_AudioStreamBuilder_GenerateCapturer(builder, &cap);
        OH_AudioStreamBuilder_Destroy(builder);
        if (gen_rc != AUDIOSTREAM_SUCCESS || !cap) {
            COHAVORA_OHOS_LOGE("OhosMicCapture GenerateCapturer failed: %{public}d",
                               static_cast<int>(gen_rc));
            return false;
        }
        int32_t negotiated_rate = rate;
        if (OH_AudioCapturer_GetSamplingRate(cap, &negotiated_rate) != AUDIOSTREAM_SUCCESS ||
            negotiated_rate <= 0) {
            negotiated_rate = rate;
        }
        *out_capturer = cap;
        *out_rate = negotiated_rate;
        *out_channels = ch;
        if (out_source_type) {
            *out_source_type = source_type;
        }
        return true;
    }

    bool Start() {
        std::thread old_worker;
        OH_AudioCapturer* new_cap = nullptr;
        int32_t rate = config.sample_rate;
        int32_t ch = config.channels;
        OH_AudioStream_SourceType source_type = AUDIOSTREAM_SOURCE_TYPE_VOICE_COMMUNICATION;
        bool need_session = false;
        {
            std::lock_guard<std::mutex> lock(ctrl_mutex);
            if (running.load(std::memory_order_acquire)) {
                return true;
            }
            if (!CreateCapturerLocked(&new_cap, &rate, &ch, &source_type)) {
                return false;
            }
            actual_sample_rate = rate;
            actual_channels = ch;
            active_source_type = source_type;
            read_idx.store(0, std::memory_order_relaxed);
            write_idx.store(0, std::memory_order_relaxed);
            prev_decim_sample = 0;
            worker_stopping.store(false, std::memory_order_release);
            running.store(true, std::memory_order_release);
            capturer = new_cap;
            if (worker.joinable()) {
                old_worker = std::move(worker);
            }
            if (!session_held) {
                session_held = true;
                need_session = true;
            }
        }
        if (old_worker.joinable()) {
            old_worker.join();
        }
        if (need_session) {
            VoipAudioSessionKeeper::Instance().Acquire();
        }
        {
            std::lock_guard<std::mutex> lock(ctrl_mutex);
            worker = std::thread([this] { RunSplitter(); });
        }
        const auto start_rc = OH_AudioCapturer_Start(new_cap);
        if (start_rc != AUDIOSTREAM_SUCCESS) {
            COHAVORA_OHOS_LOGE("OhosMicCapture Start failed: %{public}d", static_cast<int>(start_rc));
            Stop();
            EmitState(-1, static_cast<int32_t>(start_rc));
            return false;
        }
        if (APIAVAILABLE(24, 0, 0)) {
            if (muted.load(std::memory_order_acquire)) {
                OH_AudioCapturer_SetMuteHint(new_cap, true);
                VoipAudioSessionKeeper::Instance().SetCaptureMuteHintIfActive(true);
            }
        }
        COHAVORA_OHOS_LOGI(
            "OhosMicCapture started: rate=%{public}d ch=%{public}d hw3a=%{public}d src=%{public}d",
            rate, ch, config.enable_hardware_3a ? 1 : 0, static_cast<int>(source_type));
        EmitState(1, 0);
        return true;
    }

    void Stop() {
        OH_AudioCapturer* cap = nullptr;
        std::thread to_join;
        bool release_session = false;
        bool was_running = false;
        {
            std::lock_guard<std::mutex> lock(ctrl_mutex);
            was_running = running.exchange(false, std::memory_order_acq_rel);
            cap = std::exchange(capturer, nullptr);
            worker_stopping.store(true, std::memory_order_release);
            if (worker.joinable()) {
                to_join = std::move(worker);
            }
            release_session = std::exchange(session_held, false);
        }
        if (cap) {
            OH_AudioCapturer_Stop(cap);
            OH_AudioCapturer_Release(cap);
        }
        sem_post(&data_sem);
        if (to_join.joinable()) {
            to_join.join();
        }
        if (release_session) {
            VoipAudioSessionKeeper::Instance().Release();
        }
        audio_level.store(0.0, std::memory_order_relaxed);
        if (was_running) {
            EmitState(0, 0);
        }
    }

    bool RecreateForSourceTypeIfNeededLocked(bool* out_failed_restart) {
        if (out_failed_restart) *out_failed_restart = false;
        const OH_AudioStream_SourceType target_type = ResolveSourceTypeLocked();
        if (!running.load(std::memory_order_acquire) || !capturer) {
            return true;
        }
        if (target_type == active_source_type) {
            return true;
        }
        OH_AudioCapturer* old_cap = std::exchange(capturer, nullptr);
        OH_AudioCapturer_Stop(old_cap);
        OH_AudioCapturer_Release(old_cap);

        OH_AudioCapturer* new_cap = nullptr;
        int32_t rate = config.sample_rate;
        int32_t ch = config.channels;
        OH_AudioStream_SourceType actual_type = target_type;
        if (!CreateCapturerLocked(&new_cap, &rate, &ch, &actual_type)) {
            if (out_failed_restart) *out_failed_restart = true;
            return false;
        }
        const auto start_rc = OH_AudioCapturer_Start(new_cap);
        if (start_rc != AUDIOSTREAM_SUCCESS) {
            OH_AudioCapturer_Release(new_cap);
            if (out_failed_restart) *out_failed_restart = true;
            return false;
        }
        if (APIAVAILABLE(24, 0, 0)) {
            if (muted.load(std::memory_order_acquire)) {
                OH_AudioCapturer_SetMuteHint(new_cap, true);
                VoipAudioSessionKeeper::Instance().SetCaptureMuteHintIfActive(true);
            }
        }
        actual_sample_rate = rate;
        actual_channels = ch;
        active_source_type = actual_type;
        capturer = new_cap;
        COHAVORA_OHOS_LOGI(
            "OhosMicCapture switched sourceType=%{public}d (hw3a=%{public}d keepAec=%{public}d disableNs=%{public}d)",
            static_cast<int>(actual_type),
            config.enable_hardware_3a ? 1 : 0,
            directive_keep_platform_aec ? 1 : 0,
            directive_disable_platform_ns ? 1 : 0);
        return true;
    }

    bool SetHardware3A(bool enabled) {
        bool failed_restart = false;
        bool ok = true;
        {
            std::lock_guard<std::mutex> lock(ctrl_mutex);
            config.enable_hardware_3a = enabled;
            ok = RecreateForSourceTypeIfNeededLocked(&failed_restart);
        }
        if (failed_restart) {
            Stop();
            EmitState(-1, -1);
        }
        return ok;
    }

    bool Apply3aDirective(bool keep_platform_aec,
                          bool disable_platform_ns,
                          bool keep_platform_agc) {
        bool failed_restart = false;
        bool ok = true;
        {
            std::lock_guard<std::mutex> lock(ctrl_mutex);
            if (directive_keep_platform_aec == keep_platform_aec &&
                directive_disable_platform_ns == disable_platform_ns &&
                directive_keep_platform_agc == keep_platform_agc) {
                return true;
            }
            directive_keep_platform_aec = keep_platform_aec;
            directive_disable_platform_ns = disable_platform_ns;
            directive_keep_platform_agc = keep_platform_agc;
            ok = RecreateForSourceTypeIfNeededLocked(&failed_restart);
        }
        if (failed_restart) {
            Stop();
            EmitState(-1, -1);
        }
        return ok;
    }

    void SetMuted(bool m) {
        muted.store(m, std::memory_order_release);
        if (m) {
            audio_level.store(0.0, std::memory_order_relaxed);
        }
        if (APIAVAILABLE(24, 0, 0)) {
            std::lock_guard<std::mutex> lock(ctrl_mutex);
            if (capturer) {
                OH_AudioCapturer_SetMuteHint(capturer, m);
            }
        }
        VoipAudioSessionKeeper::Instance().SetCaptureMuteHintIfActive(m);
    }

    void EmitState(int32_t state_code, int32_t detail_code) {
        OhosMicStateCallback cb;
        {
            std::lock_guard<std::mutex> lock(state_cb_mutex);
            cb = state_cb;
        }
        if (cb) {
            cb(state_code, detail_code);
        }
    }

    // Lock-free SPSC producer called directly on OHAudio capture thread.
    void PushRing(const int16_t* samples, size_t sample_count) {
        if (!samples || sample_count == 0) return;
        const size_t w = write_idx.load(std::memory_order_relaxed);
        const size_t r = read_idx.load(std::memory_order_acquire);
        const size_t avail_space = kRingCapacitySamples - (w - r);
        const size_t to_write = std::min(sample_count, avail_space);
        if (to_write == 0) {
            sem_post(&data_sem);
            return;
        }
        const size_t pos = w & kRingMask;
        const size_t first = std::min(to_write, kRingCapacitySamples - pos);
        std::memcpy(ring.data() + pos, samples, first * sizeof(int16_t));
        if (to_write > first) {
            std::memcpy(ring.data(), samples + first, (to_write - first) * sizeof(int16_t));
        }
        write_idx.store(w + to_write, std::memory_order_release);
        sem_post(&data_sem);
    }

    // Lock-free SPSC consumer called exclusively on splitter thread.
    size_t PopRing(int16_t* dst, size_t exact_samples) {
        const size_t r = read_idx.load(std::memory_order_relaxed);
        const size_t w = write_idx.load(std::memory_order_acquire);
        const size_t avail = w - r;
        if (avail < exact_samples) {
            return 0;
        }
        const size_t pos = r & kRingMask;
        const size_t first = std::min(exact_samples, kRingCapacitySamples - pos);
        std::memcpy(dst, ring.data() + pos, first * sizeof(int16_t));
        if (exact_samples > first) {
            std::memcpy(dst + first, ring.data(), (exact_samples - first) * sizeof(int16_t));
        }
        read_idx.store(r + exact_samples, std::memory_order_release);
        return exact_samples;
    }

    void RunSplitter() {
        OH_QoS_SetThreadQoS(QOS_USER_INTERACTIVE);
        WorkgroupHandle wg;
        wg.Init("cohavora_mic_splitter");
        wg.AttachCurrentThreadOnce();

        const int32_t rate = actual_sample_rate;
        const int32_t ch = actual_channels;
        const size_t frames_10ms = static_cast<size_t>(std::max<int32_t>(80, rate / 100));
        const size_t chunk_samples = frames_10ms * static_cast<size_t>(ch);

        std::vector<int16_t> chunk_buf(chunk_samples, 0);
        std::vector<int16_t> mono_buf(frames_10ms, 0);
        std::vector<int16_t> pcm16k_buf;

        uint64_t local_epoch = 0;
        OhosMicPcmSinkFn local_webrtc;
        OhosMicPcmSinkFn local_recorder;
        OhosMicPcmSinkFn local_asr;
        OhosMicPcmSinkFn local_pcm16k;

        while (!worker_stopping.load(std::memory_order_acquire)) {
            struct timespec ts{};
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_nsec += 50000000L; // 50ms wake timeout
            if (ts.tv_nsec >= 1000000000L) {
                ts.tv_sec += 1;
                ts.tv_nsec -= 1000000000L;
            }
            sem_timedwait(&data_sem, &ts);
            if (worker_stopping.load(std::memory_order_acquire)) {
                break;
            }

            while (!worker_stopping.load(std::memory_order_acquire) &&
                   PopRing(chunk_buf.data(), chunk_samples) == chunk_samples) {
                wg.BeginFrame(10);

                const uint64_t ep = sinks_epoch.load(std::memory_order_acquire);
                if (ep != local_epoch) {
                    std::lock_guard<std::mutex> sl(sinks_mutex);
                    local_webrtc = webrtc_sink;
                    local_recorder = recorder_sink;
                    local_asr = offline_asr_sink;
                    local_pcm16k = pcm16k_sink;
                    local_epoch = ep;
                }

                if (muted.load(std::memory_order_acquire)) {
                    std::memset(chunk_buf.data(), 0, chunk_samples * sizeof(int16_t));
                    audio_level.store(0.0, std::memory_order_relaxed);
                } else {
                    double sum_sq = 0.0;
                    for (size_t i = 0; i < chunk_samples; ++i) {
                        const double v = static_cast<double>(chunk_buf[i]);
                        sum_sq += v * v;
                    }
                    const double rms = std::sqrt(sum_sq / static_cast<double>(chunk_samples)) / 32768.0;
                    audio_level.store(std::clamp(rms, 0.0, 1.0), std::memory_order_relaxed);
                }

                if (local_webrtc) {
                    local_webrtc(chunk_buf.data(), frames_10ms, rate, ch);
                }
                if (local_recorder) {
                    local_recorder(chunk_buf.data(), frames_10ms, rate, ch);
                }

                if (local_asr || local_pcm16k) {
                    const int16_t* mono_ptr = chunk_buf.data();
                    if (ch == 2) {
                        for (size_t i = 0; i < frames_10ms; ++i) {
                            const int32_t mixed = static_cast<int32_t>(chunk_buf[2 * i]) +
                                                  static_cast<int32_t>(chunk_buf[2 * i + 1]);
                            mono_buf[i] = static_cast<int16_t>(mixed / 2);
                        }
                        mono_ptr = mono_buf.data();
                    }

                    const int16_t* out16_ptr = mono_ptr;
                    size_t out16_frames = frames_10ms;
                    if (rate == 48000 && frames_10ms >= 3) {
                        out16_frames = frames_10ms / 3;
                        pcm16k_buf.resize(out16_frames);
                        for (size_t i = 0; i < out16_frames; ++i) {
                            const size_t idx = i * 3;
                            const int32_t prev = (idx == 0) ? prev_decim_sample : mono_ptr[idx - 1];
                            const int32_t cur = mono_ptr[idx];
                            const int32_t next = (idx + 1 < frames_10ms) ? mono_ptr[idx + 1] : cur;
                            const int32_t filtered = (prev + (cur * 2) + next) >> 2;
                            pcm16k_buf[i] = static_cast<int16_t>(std::clamp<int32_t>(filtered, -32768, 32767));
                        }
                        prev_decim_sample = mono_ptr[frames_10ms - 1];
                        out16_ptr = pcm16k_buf.data();
                    } else if (rate != 16000) {
                        out16_frames = std::max<size_t>(
                            1, (frames_10ms * 16000u) / static_cast<size_t>(rate));
                        pcm16k_buf.resize(out16_frames);
                        for (size_t i = 0; i < out16_frames; ++i) {
                            const size_t src_idx = std::min(
                                frames_10ms - 1, (i * frames_10ms) / out16_frames);
                            pcm16k_buf[i] = mono_ptr[src_idx];
                        }
                        out16_ptr = pcm16k_buf.data();
                    }

                    if (local_asr) {
                        local_asr(out16_ptr, out16_frames, 16000, 1);
                    }
                    if (local_pcm16k) {
                        local_pcm16k(out16_ptr, out16_frames, 16000, 1);
                    }
                }

                wg.EndFrame();
            }
        }

        wg.DetachCurrentThread();
        wg.Release();
        OH_QoS_ResetThreadQoS();
    }

    static void OnMicReadDataStatic(OH_AudioCapturer*, void* userData, void* buffer, int32_t length) {
        auto* self = static_cast<Impl*>(userData);
        if (!self || !buffer || length <= 0 || !self->running.load(std::memory_order_acquire)) {
            return;
        }
        self->PushRing(static_cast<const int16_t*>(buffer), static_cast<size_t>(length) / sizeof(int16_t));
    }

    static void OnMicDeviceChangeStatic(OH_AudioCapturer*,
                                        void* userData,
                                        OH_AudioDeviceDescriptorArray*) {
        auto* self = static_cast<Impl*>(userData);
        if (self) {
            self->EmitState(4, 0);
        }
    }

    static void OnMicInterruptStatic(OH_AudioCapturer* cap,
                                     void* userData,
                                     OH_AudioInterrupt_ForceType,
                                     OH_AudioInterrupt_Hint hint) {
        auto* self = static_cast<Impl*>(userData);
        if (!self) return;
        if (hint == AUDIOSTREAM_INTERRUPT_HINT_PAUSE ||
            hint == AUDIOSTREAM_INTERRUPT_HINT_STOP ||
            hint == AUDIOSTREAM_INTERRUPT_HINT_MUTE) {
            self->EmitState(2, static_cast<int32_t>(hint));
        } else if (hint == AUDIOSTREAM_INTERRUPT_HINT_RESUME ||
                   hint == AUDIOSTREAM_INTERRUPT_HINT_UNMUTE) {
            if (cap && self->running.load(std::memory_order_acquire)) {
                OH_AudioCapturer_Start(cap);
            }
            self->EmitState(3, static_cast<int32_t>(hint));
        }
    }

    static void OnMicErrorStatic(OH_AudioCapturer*, void* userData, OH_AudioStream_Result error) {
        auto* self = static_cast<Impl*>(userData);
        COHAVORA_OHOS_LOGE("OhosMicCapture error=%{public}d", static_cast<int>(error));
        if (self) {
            self->EmitState(-1, static_cast<int32_t>(error));
        }
    }

    OhosMicCaptureConfig config;
    std::mutex state_cb_mutex;
    OhosMicStateCallback state_cb;

    std::mutex ctrl_mutex;
    OH_AudioCapturer* capturer = nullptr;
    std::thread worker;
    bool session_held = false;
    int32_t actual_sample_rate = 48000;
    int32_t actual_channels = 1;
    OH_AudioStream_SourceType active_source_type = AUDIOSTREAM_SOURCE_TYPE_VOICE_COMMUNICATION;
    bool directive_keep_platform_aec = true;
    bool directive_disable_platform_ns = false;
    bool directive_keep_platform_agc = true;
    std::atomic<bool> running{false};
    std::atomic<bool> worker_stopping{false};
    std::atomic<bool> muted{false};
    std::atomic<double> audio_level{0.0};

    std::vector<int16_t> ring;
    alignas(64) std::atomic<size_t> write_idx{0};
    alignas(64) std::atomic<size_t> read_idx{0};
    int32_t prev_decim_sample = 0;
    sem_t data_sem{};

    std::mutex sinks_mutex;
    std::atomic<uint64_t> sinks_epoch{1};
    OhosMicPcmSinkFn webrtc_sink;
    OhosMicPcmSinkFn recorder_sink;
    OhosMicPcmSinkFn offline_asr_sink;
    OhosMicPcmSinkFn pcm16k_sink;
};

namespace {
using Mic3aDirectiveFn = std::function<bool(bool, bool, bool)>;

std::mutex& MicCaptureRegistryMutex() {
    static auto* m = new std::mutex();
    return *m;
}

std::unordered_map<OhosMicCapture*, Mic3aDirectiveFn>& MicCaptureRegistry() {
    static auto* map = new std::unordered_map<OhosMicCapture*, Mic3aDirectiveFn>();
    return *map;
}
} // namespace

std::unique_ptr<OhosMicCapture> OhosMicCapture::Create(
    const OhosMicCaptureConfig& config,
    OhosMicStateCallback state_cb) {
    auto inst = std::unique_ptr<OhosMicCapture>(new OhosMicCapture());
    inst->impl_ = std::make_unique<Impl>(config, std::move(state_cb));
    {
        Impl* raw_impl = inst->impl_.get();
        std::lock_guard<std::mutex> lock(MicCaptureRegistryMutex());
        MicCaptureRegistry()[inst.get()] = [raw_impl](bool keep_aec,
                                                      bool disable_ns,
                                                      bool keep_agc) -> bool {
            return raw_impl->Apply3aDirective(keep_aec, disable_ns, keep_agc);
        };
    }
    return inst;
}

OhosMicCapture::~OhosMicCapture() {
    {
        std::lock_guard<std::mutex> lock(MicCaptureRegistryMutex());
        MicCaptureRegistry().erase(this);
    }
    if (impl_) {
        std::lock_guard<std::mutex> lock(impl_->state_cb_mutex);
        impl_->state_cb = nullptr;
    }
    impl_.reset();
}

bool ApplyOhosMicCapture3aDirective(OhosMicCapture* capture,
                                    bool keep_platform_aec,
                                    bool disable_platform_ns,
                                    bool keep_platform_agc) {
    if (!capture) return false;
    std::lock_guard<std::mutex> lock(MicCaptureRegistryMutex());
    auto& reg = MicCaptureRegistry();
    auto it = reg.find(capture);
    if (it == reg.end() || !it->second) return false;
    return it->second(keep_platform_aec, disable_platform_ns, keep_platform_agc);
}

bool OhosMicCapture::Start() { return impl_ ? impl_->Start() : false; }
void OhosMicCapture::Stop() { if (impl_) impl_->Stop(); }
bool OhosMicCapture::IsRunning() const {
    return impl_ ? impl_->running.load(std::memory_order_acquire) : false;
}
void OhosMicCapture::SetMuted(bool muted) { if (impl_) impl_->SetMuted(muted); }
bool OhosMicCapture::SetHardware3A(bool enabled) {
    return impl_ ? impl_->SetHardware3A(enabled) : false;
}
double OhosMicCapture::GetAudioLevel() const {
    return impl_ ? impl_->audio_level.load(std::memory_order_relaxed) : 0.0;
}

void OhosMicCapture::SetWebRtcAudioSink(OhosMicPcmSinkFn sink) {
    if (!impl_) return;
    std::lock_guard<std::mutex> lock(impl_->sinks_mutex);
    impl_->webrtc_sink = std::move(sink);
    impl_->sinks_epoch.fetch_add(1, std::memory_order_release);
}
void OhosMicCapture::SetRecorderSink(OhosMicPcmSinkFn sink) {
    if (!impl_) return;
    std::lock_guard<std::mutex> lock(impl_->sinks_mutex);
    impl_->recorder_sink = std::move(sink);
    impl_->sinks_epoch.fetch_add(1, std::memory_order_release);
}
void OhosMicCapture::SetOfflineAsrSink(OhosMicPcmSinkFn sink) {
    if (!impl_) return;
    std::lock_guard<std::mutex> lock(impl_->sinks_mutex);
    impl_->offline_asr_sink = std::move(sink);
    impl_->sinks_epoch.fetch_add(1, std::memory_order_release);
}
void OhosMicCapture::SetPcm16kSink(OhosMicPcmSinkFn sink) {
    if (!impl_) return;
    std::lock_guard<std::mutex> lock(impl_->sinks_mutex);
    impl_->pcm16k_sink = std::move(sink);
    impl_->sinks_epoch.fetch_add(1, std::memory_order_release);
}

webrtc::scoped_refptr<webrtc::AudioDeviceModule> CreateOhosAudioDeviceModule(
    const webrtc::Environment& env) {
    return webrtc::make_ref_counted<OhosAudioDeviceModule>(env);
}

void RegisterOhosAudioDeviceHooks() {
    PlatformAudioDeviceHooks hooks{};
    hooks.create_adm = &CreateOhosAudioDeviceModule;
    hooks.os_managed_routing = true;
    RegisterPlatformAudioDeviceHooks(std::move(hooks));
}

} // namespace livekit::ohos
