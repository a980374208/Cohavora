// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace livekit {

extern "C" {
using AudioFilterOnLoadFn = int32_t (*)(const char* options_json);
using AudioFilterCreateFn = void* (*)(
    uint32_t sampling_rate,
    const char* options_json,
    const char* stream_info_json);
using AudioFilterCreateV2Fn = void* (*)(
    uint32_t input_sample_rate,
    uint32_t output_sample_rate,
    const char* options_json,
    const char* stream_info_json);
using AudioFilterDestroyFn = void (*)(const void* handle);
using AudioFilterProcessI16Fn = void (*)(
    const void* handle,
    size_t num_frames,
    const int16_t* input,
    int16_t* output);
using AudioFilterProcessI16V2Fn = void (*)(
    const void* handle,
    size_t input_num_frames,
    const int16_t* input,
    size_t output_num_frames,
    int16_t* output);
using AudioFilterProcessF32Fn = void (*)(
    const void* handle,
    size_t num_frames,
    const float* input,
    float* output);
using AudioFilterProcessF32V2Fn = void (*)(
    const void* handle,
    size_t input_num_frames,
    const float* input,
    size_t output_num_frames,
    float* output);
using AudioFilterUpdateStreamInfoFn = void (*)(
    const void* handle,
    const char* stream_info_json);
using AudioFilterUpdateTokenFn = void (*)(
    const char* url,
    const char* token);
}

struct AudioFilterStreamInfo {
    std::string room_id;
    std::string participant_identity;
    std::string track_id;

    std::string toJson() const;
};

struct AudioFilterCallbacks {
    AudioFilterOnLoadFn on_load = nullptr;
    AudioFilterCreateFn create = nullptr;
    AudioFilterCreateV2Fn create_v2 = nullptr;
    AudioFilterDestroyFn destroy = nullptr;
    AudioFilterProcessI16Fn process_i16 = nullptr;
    AudioFilterProcessI16V2Fn process_i16_v2 = nullptr;
    AudioFilterProcessF32Fn process_f32 = nullptr;
    AudioFilterProcessF32V2Fn process_f32_v2 = nullptr;
    AudioFilterUpdateStreamInfoFn update_stream_info = nullptr;
    AudioFilterUpdateTokenFn update_token = nullptr;
};

class AudioFilterPlugin;

class AudioFilterSession {
public:
    ~AudioFilterSession();

    AudioFilterSession(const AudioFilterSession&) = delete;
    AudioFilterSession& operator=(const AudioFilterSession&) = delete;

    bool processInt16(
        const int16_t* input,
        size_t input_frames_per_channel,
        int16_t* output,
        size_t output_frames_per_channel);

    bool processFloat(
        const float* input,
        size_t input_frames_per_channel,
        float* output,
        size_t output_frames_per_channel);

    void updateStreamInfo(const AudioFilterStreamInfo& info);

    uint32_t inputSampleRate() const noexcept { return input_sample_rate_; }
    uint32_t outputSampleRate() const noexcept { return output_sample_rate_; }
    bool supportsV2() const noexcept { return supports_v2_; }

private:
    friend class AudioFilterPlugin;

    AudioFilterSession(
        std::shared_ptr<const AudioFilterPlugin> plugin,
        void* handle,
        uint32_t input_sample_rate,
        uint32_t output_sample_rate,
        bool supports_v2);

    std::shared_ptr<const AudioFilterPlugin> plugin_;
    void* handle_{nullptr};
    uint32_t input_sample_rate_{0};
    uint32_t output_sample_rate_{0};
    bool supports_v2_{false};
};

class AudioFilterPlugin : public std::enable_shared_from_this<AudioFilterPlugin> {
public:
    ~AudioFilterPlugin();

    AudioFilterPlugin(const AudioFilterPlugin&) = delete;
    AudioFilterPlugin& operator=(const AudioFilterPlugin&) = delete;

    static std::shared_ptr<AudioFilterPlugin> load(
        const std::string& library_path,
        const std::vector<std::string>& dependencies = {},
        const std::string& on_load_options_json = "{}");

    static std::shared_ptr<AudioFilterPlugin> createFromCallbacks(
        const std::string& display_name,
        const AudioFilterCallbacks& callbacks,
        const std::string& on_load_options_json = "{}");

    std::unique_ptr<AudioFilterSession> createSession(
        uint32_t sample_rate,
        const std::string& options_json = "{}",
        const AudioFilterStreamInfo& stream_info = {}) const;

    std::unique_ptr<AudioFilterSession> createSession(
        uint32_t input_sample_rate,
        uint32_t output_sample_rate,
        const std::string& options_json = "{}",
        const AudioFilterStreamInfo& stream_info = {}) const;

    void updateToken(const std::string& url, const std::string& token) const;

    const std::string& libraryPath() const noexcept { return library_path_; }
    bool hasCreateV2() const noexcept { return create_v2_fn_ != nullptr; }
    bool hasFloatProcessing() const noexcept {
        return process_f32_v2_fn_ != nullptr || process_f32_fn_ != nullptr;
    }

private:
    friend class AudioFilterSession;

    AudioFilterPlugin() = default;

    std::string library_path_;
    void* main_lib_{nullptr};
    std::vector<void*> dependency_libs_;

    AudioFilterOnLoadFn on_load_fn_{nullptr};
    AudioFilterCreateFn create_fn_{nullptr};
    AudioFilterCreateV2Fn create_v2_fn_{nullptr};
    AudioFilterDestroyFn destroy_fn_{nullptr};
    AudioFilterProcessI16Fn process_i16_fn_{nullptr};
    AudioFilterProcessI16V2Fn process_i16_v2_fn_{nullptr};
    AudioFilterProcessF32Fn process_f32_fn_{nullptr};
    AudioFilterProcessF32V2Fn process_f32_v2_fn_{nullptr};
    AudioFilterUpdateStreamInfoFn update_stream_info_fn_{nullptr};
    AudioFilterUpdateTokenFn update_token_fn_{nullptr};
};

class AudioFilterPluginRegistry {
public:
    static AudioFilterPluginRegistry& Instance();

    void registerPlugin(const std::string& module_id, std::shared_ptr<AudioFilterPlugin> plugin);
    void unregisterPlugin(const std::string& module_id);
    bool has(const std::string& module_id) const;
    std::shared_ptr<AudioFilterPlugin> get(const std::string& module_id) const;
    std::vector<std::shared_ptr<AudioFilterPlugin>> list() const;
    std::vector<std::string> listIds() const;
    std::string firstModuleId() const;
    void updateTokenAll(const std::string& url, const std::string& token) const;

private:
    AudioFilterPluginRegistry() = default;

    mutable std::shared_mutex mutex_;
    std::unordered_map<std::string, std::shared_ptr<AudioFilterPlugin>> plugins_;
};

} // namespace livekit
