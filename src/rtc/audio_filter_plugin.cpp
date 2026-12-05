// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "audio_filter_plugin.h"
#include "audio_filter_plugin_internal.h"

#include <algorithm>
#include <mutex>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <utility>

namespace livekit {

std::string AudioFilterStreamInfo::toJson() const {
    nlohmann::json j = {
        {"room_id", room_id},
        {"participant_identity", participant_identity},
        {"track_id", track_id}
    };
    return j.dump();
}

AudioFilterSession::AudioFilterSession(
    std::shared_ptr<const AudioFilterPlugin> plugin,
    void* handle,
    uint32_t input_sample_rate,
    uint32_t output_sample_rate,
    bool supports_v2)
    : plugin_(std::move(plugin)),
      handle_(handle),
      input_sample_rate_(input_sample_rate),
      output_sample_rate_(output_sample_rate),
      supports_v2_(supports_v2) {}

AudioFilterSession::~AudioFilterSession() {
    if (handle_ && plugin_ && plugin_->destroy_fn_) {
        plugin_->destroy_fn_(handle_);
        handle_ = nullptr;
    }
}

bool AudioFilterSession::processInt16(
    const int16_t* input,
    size_t input_frames_per_channel,
    int16_t* output,
    size_t output_frames_per_channel) {
    if (!handle_ || !plugin_ || !input || !output ||
        input_frames_per_channel == 0 || output_frames_per_channel == 0) {
        return false;
    }
    if (plugin_->process_i16_v2_fn_) {
        plugin_->process_i16_v2_fn_(
            handle_, input_frames_per_channel, input, output_frames_per_channel, output);
        return true;
    }
    if (plugin_->process_i16_fn_ && input_frames_per_channel == output_frames_per_channel) {
        plugin_->process_i16_fn_(handle_, input_frames_per_channel, input, output);
        return true;
    }
    return false;
}

bool AudioFilterSession::processFloat(
    const float* input,
    size_t input_frames_per_channel,
    float* output,
    size_t output_frames_per_channel) {
    if (!handle_ || !plugin_ || !input || !output ||
        input_frames_per_channel == 0 || output_frames_per_channel == 0) {
        return false;
    }
    if (plugin_->process_f32_v2_fn_) {
        plugin_->process_f32_v2_fn_(
            handle_, input_frames_per_channel, input, output_frames_per_channel, output);
        return true;
    }
    if (plugin_->process_f32_fn_ && input_frames_per_channel == output_frames_per_channel) {
        plugin_->process_f32_fn_(handle_, input_frames_per_channel, input, output);
        return true;
    }
    return false;
}

void AudioFilterSession::updateStreamInfo(const AudioFilterStreamInfo& info) {
    if (handle_ && plugin_ && plugin_->update_stream_info_fn_) {
        const std::string json = info.toJson();
        plugin_->update_stream_info_fn_(handle_, json.c_str());
    }
}

AudioFilterPlugin::~AudioFilterPlugin() {
    if (main_lib_) {
        detail::CloseSharedLibrary(main_lib_);
        main_lib_ = nullptr;
    }
    for (auto it = dependency_libs_.rbegin(); it != dependency_libs_.rend(); ++it) {
        if (*it) {
            detail::CloseSharedLibrary(*it);
        }
    }
    dependency_libs_.clear();
}

std::shared_ptr<AudioFilterPlugin> AudioFilterPlugin::load(
    const std::string& library_path,
    const std::vector<std::string>& dependencies,
    const std::string& on_load_options_json) {
    if (library_path.empty()) {
        throw std::invalid_argument("AudioFilterPlugin library path cannot be empty");
    }

    auto plugin = std::shared_ptr<AudioFilterPlugin>(new AudioFilterPlugin());
    plugin->library_path_ = library_path;

    for (const auto& dep_path : dependencies) {
        if (dep_path.empty()) continue;
        std::string err;
        void* dep = detail::OpenSharedLibrary(dep_path, err);
        if (!dep) {
            throw std::runtime_error(
                "Failed to load audio filter dependency '" + dep_path + "': " + err);
        }
        plugin->dependency_libs_.push_back(dep);
    }

    std::string load_error;
    plugin->main_lib_ = detail::OpenSharedLibrary(library_path, load_error);
    if (!plugin->main_lib_) {
        throw std::runtime_error(
            "Failed to load audio filter plugin '" + library_path + "': " + load_error);
    }

    auto lookup = [&](const char* name) -> void* {
        return detail::LookupSharedSymbol(plugin->main_lib_, name);
    };

    plugin->on_load_fn_ = reinterpret_cast<AudioFilterOnLoadFn>(lookup("audio_filter_on_load"));
    plugin->create_fn_ = reinterpret_cast<AudioFilterCreateFn>(lookup("audio_filter_create"));
    plugin->create_v2_fn_ = reinterpret_cast<AudioFilterCreateV2Fn>(lookup("audio_filter_create_v2"));
    plugin->destroy_fn_ = reinterpret_cast<AudioFilterDestroyFn>(lookup("audio_filter_destroy"));
    plugin->process_i16_fn_ = reinterpret_cast<AudioFilterProcessI16Fn>(lookup("audio_filter_process_int16"));
    plugin->process_i16_v2_fn_ = reinterpret_cast<AudioFilterProcessI16V2Fn>(lookup("audio_filter_process_int16_v2"));
    plugin->process_f32_fn_ = reinterpret_cast<AudioFilterProcessF32Fn>(lookup("audio_filter_process_float"));
    plugin->process_f32_v2_fn_ = reinterpret_cast<AudioFilterProcessF32V2Fn>(lookup("audio_filter_process_float_v2"));
    plugin->update_stream_info_fn_ = reinterpret_cast<AudioFilterUpdateStreamInfoFn>(lookup("audio_filter_update_stream_info"));
    plugin->update_token_fn_ = reinterpret_cast<AudioFilterUpdateTokenFn>(lookup("audio_filter_update_token"));

    if (!plugin->on_load_fn_) {
        throw std::runtime_error("Audio filter plugin missing required symbol: audio_filter_on_load");
    }
    if (!plugin->destroy_fn_) {
        throw std::runtime_error("Audio filter plugin missing required symbol: audio_filter_destroy");
    }
    if (!plugin->create_fn_ && !plugin->create_v2_fn_) {
        throw std::runtime_error("Audio filter plugin missing required symbol: audio_filter_create[_v2]");
    }
    if (!plugin->process_i16_fn_ && !plugin->process_i16_v2_fn_) {
        throw std::runtime_error("Audio filter plugin missing required symbol: audio_filter_process_int16[_v2]");
    }

    const std::string& opts = on_load_options_json.empty() ? std::string("{}") : on_load_options_json;
    const int32_t rc = plugin->on_load_fn_(opts.c_str());
    if (rc != 0) {
        throw std::runtime_error(
            "Audio filter plugin audio_filter_on_load failed with code " + std::to_string(rc));
    }

    return plugin;
}

std::shared_ptr<AudioFilterPlugin> AudioFilterPlugin::createFromCallbacks(
    const std::string& display_name,
    const AudioFilterCallbacks& callbacks,
    const std::string& on_load_options_json) {
    if (!callbacks.destroy) {
        throw std::runtime_error("Audio filter plugin missing required callback: destroy");
    }
    if (!callbacks.create && !callbacks.create_v2) {
        throw std::runtime_error("Audio filter plugin missing required callback: create[_v2]");
    }
    if (!callbacks.process_i16 && !callbacks.process_i16_v2) {
        throw std::runtime_error("Audio filter plugin missing required callback: process_int16[_v2]");
    }

    auto plugin = std::shared_ptr<AudioFilterPlugin>(new AudioFilterPlugin());
    plugin->library_path_ = display_name.empty() ? std::string("in-process-callbacks") : display_name;
    plugin->on_load_fn_ = callbacks.on_load;
    plugin->create_fn_ = callbacks.create;
    plugin->create_v2_fn_ = callbacks.create_v2;
    plugin->destroy_fn_ = callbacks.destroy;
    plugin->process_i16_fn_ = callbacks.process_i16;
    plugin->process_i16_v2_fn_ = callbacks.process_i16_v2;
    plugin->process_f32_fn_ = callbacks.process_f32;
    plugin->process_f32_v2_fn_ = callbacks.process_f32_v2;
    plugin->update_stream_info_fn_ = callbacks.update_stream_info;
    plugin->update_token_fn_ = callbacks.update_token;

    if (plugin->on_load_fn_) {
        const std::string& opts = on_load_options_json.empty() ? std::string("{}") : on_load_options_json;
        const int32_t rc = plugin->on_load_fn_(opts.c_str());
        if (rc != 0) {
            throw std::runtime_error(
                "Audio filter plugin audio_filter_on_load failed with code " + std::to_string(rc));
        }
    }

    return plugin;
}

std::unique_ptr<AudioFilterSession> AudioFilterPlugin::createSession(
    uint32_t sample_rate,
    const std::string& options_json,
    const AudioFilterStreamInfo& stream_info) const {
    return createSession(sample_rate, sample_rate, options_json, stream_info);
}

std::unique_ptr<AudioFilterSession> AudioFilterPlugin::createSession(
    uint32_t input_sample_rate,
    uint32_t output_sample_rate,
    const std::string& options_json,
    const AudioFilterStreamInfo& stream_info) const {
    if (input_sample_rate == 0 || output_sample_rate == 0) {
        return nullptr;
    }
    const std::string& opts = options_json.empty() ? std::string("{}") : options_json;
    const std::string info_json = stream_info.toJson();

    void* handle = nullptr;
    bool used_v2 = false;
    if (create_v2_fn_) {
        handle = create_v2_fn_(
            input_sample_rate, output_sample_rate, opts.c_str(), info_json.c_str());
        used_v2 = true;
    } else if (create_fn_ && input_sample_rate == output_sample_rate) {
        handle = create_fn_(input_sample_rate, opts.c_str(), info_json.c_str());
    }
    if (!handle) {
        return nullptr;
    }
    return std::unique_ptr<AudioFilterSession>(new AudioFilterSession(
        shared_from_this(), handle, input_sample_rate, output_sample_rate, used_v2));
}

void AudioFilterPlugin::updateToken(const std::string& url, const std::string& token) const {
    if (update_token_fn_) {
        update_token_fn_(url.c_str(), token.c_str());
    }
}

AudioFilterPluginRegistry& AudioFilterPluginRegistry::Instance() {
    static AudioFilterPluginRegistry registry;
    return registry;
}

void AudioFilterPluginRegistry::registerPlugin(
    const std::string& module_id, std::shared_ptr<AudioFilterPlugin> plugin) {
    if (module_id.empty() || !plugin) return;
    std::unique_lock<std::shared_mutex> lock(mutex_);
    plugins_[module_id] = std::move(plugin);
}

void AudioFilterPluginRegistry::unregisterPlugin(const std::string& module_id) {
    std::unique_lock<std::shared_mutex> lock(mutex_);
    plugins_.erase(module_id);
}

bool AudioFilterPluginRegistry::has(const std::string& module_id) const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return plugins_.find(module_id) != plugins_.end();
}

std::shared_ptr<AudioFilterPlugin> AudioFilterPluginRegistry::get(
    const std::string& module_id) const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    const auto it = plugins_.find(module_id);
    return it != plugins_.end() ? it->second : nullptr;
}

std::vector<std::shared_ptr<AudioFilterPlugin>> AudioFilterPluginRegistry::list() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    std::vector<std::shared_ptr<AudioFilterPlugin>> result;
    result.reserve(plugins_.size());
    for (const auto& [id, plugin] : plugins_) {
        (void)id;
        if (plugin) {
            result.push_back(plugin);
        }
    }
    return result;
}

std::vector<std::string> AudioFilterPluginRegistry::listIds() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    std::vector<std::string> ids;
    ids.reserve(plugins_.size());
    for (const auto& [id, plugin] : plugins_) {
        if (!id.empty() && plugin) {
            ids.push_back(id);
        }
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

std::string AudioFilterPluginRegistry::firstModuleId() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    std::string best;
    for (const auto& [id, plugin] : plugins_) {
        if (!id.empty() && plugin && (best.empty() || id < best)) {
            best = id;
        }
    }
    return best;
}

void AudioFilterPluginRegistry::updateTokenAll(
    const std::string& url, const std::string& token) const {
    if (url.empty() && token.empty()) return;
    const auto snapshot = list();
    for (const auto& plugin : snapshot) {
        plugin->updateToken(url, token);
    }
}

} // namespace livekit
