// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"

#include "src/core/local_meeting_recorder.h"

#include <cstring>
#include <memory>
#include <mutex>
#include <string>

namespace {

using namespace cohavora::business_c;
using Recorder = cohavora::media::LocalMeetingRecorder;
using Snapshot = cohavora::media::LocalRecordingSnapshot;

std::filesystem::path PathFromUtf8(const char* utf8) {
    if (!utf8 || !utf8[0]) return {};
    const auto len = std::strlen(utf8);
    return std::filesystem::path(
        reinterpret_cast<const char8_t*>(utf8),
        reinterpret_cast<const char8_t*>(utf8 + len));
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const auto u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

void FillSnapshot(const Snapshot& src, cohavora_recorder_snapshot* dst) noexcept {
    std::memset(dst, 0, sizeof(*dst));
    dst->struct_size = sizeof(*dst);
    dst->state = static_cast<int32_t>(src.state);
    dst->duration_ms = src.duration_ms;
    dst->data_bytes_written = src.data_bytes_written;
    dst->total_bytes_written = src.total_bytes_written;
    dst->dropped_samples = src.dropped_samples;
}

} // namespace

struct cohavora_recorder {
    struct CallbackState {
        std::mutex mutex;
        cohavora_recorder_state_fn callback = nullptr;
        void* user_data = nullptr;
    };
    std::shared_ptr<Recorder> impl = std::make_shared<Recorder>();
    std::shared_ptr<CallbackState> cb_state = std::make_shared<CallbackState>();
};

namespace cohavora::business_c {
std::shared_ptr<Recorder> GetRecorderShared(const cohavora_recorder* recorder) noexcept {
    return recorder ? recorder->impl : nullptr;
}
} // namespace cohavora::business_c

uint32_t cohavora_business_abi_version(void) {
    return COHAVORA_BUSINESS_C_ABI_VERSION;
}

const char* cohavora_business_abi_tag(void) {
    return COHAVORA_BUSINESS_C_ABI_TAG;
}

cohavora_recorder* cohavora_recorder_create(void) {
    return GuardValue<cohavora_recorder*>(nullptr, []() {
        return new cohavora_recorder();
    });
}

void cohavora_recorder_destroy(cohavora_recorder* recorder) {
    if (!recorder) return;
    GuardVoid([&]() {
        if (recorder->cb_state) {
            std::lock_guard lock(recorder->cb_state->mutex);
            recorder->cb_state->callback = nullptr;
            recorder->cb_state->user_data = nullptr;
        }
        if (recorder->impl) {
            recorder->impl->SetStateCallback({});
            recorder->impl->Stop();
        }
    });
    GuardVoid([&]() {
        delete recorder;
    });
}

cohavora_business_status cohavora_recorder_set_state_callback(
    cohavora_recorder* recorder,
    cohavora_recorder_state_fn callback,
    void* user_data) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!recorder || !recorder->impl || !recorder->cb_state) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        auto cb_state = recorder->cb_state;
        {
            std::lock_guard lock(cb_state->mutex);
            cb_state->callback = callback;
            cb_state->user_data = user_data;
        }
        if (!callback) {
            recorder->impl->SetStateCallback({});
        } else {
            recorder->impl->SetStateCallback([cb_state](const Snapshot& snap) {
                cohavora_recorder_state_fn fn = nullptr;
                void* ctx = nullptr;
                {
                    std::lock_guard lock(cb_state->mutex);
                    fn = cb_state->callback;
                    ctx = cb_state->user_data;
                }
                if (!fn) return;
                cohavora_recorder_snapshot c_snap{};
                FillSnapshot(snap, &c_snap);
                const std::string path = PathToUtf8(snap.file_path);
                fn(&c_snap, path.c_str(), snap.last_error.c_str(), ctx);
            });
        }
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_recorder_start(
    cohavora_recorder* recorder,
    const char* output_path,
    const cohavora_recorder_options* options) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!recorder || !recorder->impl || IsNullOrEmpty(output_path)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if (options && !HasValidStructSize(options)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        Recorder::Options cpp_opts;
        if (options) {
            cpp_opts.enable_background_thread = options->enable_background_thread != 0;
            if (options->frame_ms > 0) cpp_opts.frame_ms = options->frame_ms;
            if (options->max_source_queue_samples > 0) {
                cpp_opts.max_source_queue_samples = options->max_source_queue_samples;
            }
            if (options->max_remote_sources > 0) {
                cpp_opts.max_remote_sources = options->max_remote_sources;
            }
        }
        const bool ok = recorder->impl->Start(PathFromUtf8(output_path), cpp_opts);
        return ok ? COHAVORA_BIZ_STATUS_OK : COHAVORA_BIZ_STATUS_INIT_FAILED;
    });
}

cohavora_business_status cohavora_recorder_pause(cohavora_recorder* recorder) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!recorder || !recorder->impl) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        return recorder->impl->Pause() ? COHAVORA_BIZ_STATUS_OK : COHAVORA_BIZ_STATUS_INVALID_STATE;
    });
}

cohavora_business_status cohavora_recorder_resume(cohavora_recorder* recorder) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!recorder || !recorder->impl) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        return recorder->impl->Resume() ? COHAVORA_BIZ_STATUS_OK : COHAVORA_BIZ_STATUS_INVALID_STATE;
    });
}

cohavora_business_status cohavora_recorder_stop(
    cohavora_recorder* recorder,
    cohavora_recorder_snapshot* out_snapshot,
    char* out_error_buf,
    size_t out_error_cap) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!recorder || !recorder->impl) {
            CopyStringTruncated(out_error_buf, out_error_cap, "Invalid recorder handle.");
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if (out_snapshot && !HasValidStructSize(out_snapshot)) {
            CopyStringTruncated(out_error_buf, out_error_cap, "Invalid snapshot struct_size.");
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto snap = recorder->impl->Stop();
        if (out_snapshot) FillSnapshot(snap, out_snapshot);
        if (out_error_buf && out_error_cap > 0) {
            if (snap.last_error.empty()) {
                CopyStringTruncated(out_error_buf, out_error_cap, "");
            } else {
                WriteSafeErrorSummary(out_error_buf, out_error_cap, snap.last_error);
            }
        }
        return COHAVORA_BIZ_STATUS_OK;
    }, out_error_buf, out_error_cap);
}

void cohavora_recorder_feed_local_pcm(
    cohavora_recorder* recorder,
    const int16_t* interleaved_pcm,
    size_t frames_per_channel,
    int32_t sample_rate,
    int32_t channels) {
    GuardVoid([&]() {
        if (!recorder || !recorder->impl) return;
        recorder->impl->FeedLocalPcm(interleaved_pcm, frames_per_channel, sample_rate, channels);
    });
}

void cohavora_recorder_feed_remote_pcm(
    cohavora_recorder* recorder,
    const char* source_key,
    const int16_t* interleaved_pcm,
    size_t frames_per_channel,
    int32_t sample_rate,
    int32_t channels) {
    GuardVoid([&]() {
        if (!recorder || !recorder->impl || !source_key) return;
        recorder->impl->FeedRemotePcm(
            std::string_view(source_key),
            interleaved_pcm,
            frames_per_channel,
            sample_rate,
            channels);
    });
}

cohavora_business_status cohavora_recorder_flush_pending_frames(
    cohavora_recorder* recorder,
    size_t max_frames,
    size_t* out_flushed_frames) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!recorder || !recorder->impl) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        const size_t flushed = recorder->impl->FlushPendingFrames(max_frames);
        if (out_flushed_frames) *out_flushed_frames = flushed;
        return COHAVORA_BIZ_STATUS_OK;
    });
}

int32_t cohavora_recorder_state(const cohavora_recorder* recorder) {
    return GuardValue<int32_t>(COHAVORA_RECORDING_ERROR, [&]() -> int32_t {
        if (!recorder || !recorder->impl) return COHAVORA_RECORDING_IDLE;
        return static_cast<int32_t>(recorder->impl->state());
    });
}

uint8_t cohavora_recorder_is_active(const cohavora_recorder* recorder) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!recorder || !recorder->impl) return 0u;
        return recorder->impl->is_active() ? 1u : 0u;
    });
}

cohavora_business_status cohavora_recorder_get_snapshot(
    const cohavora_recorder* recorder,
    cohavora_recorder_snapshot* out_snapshot,
    char* out_path_buf,
    size_t out_path_cap,
    char* out_error_buf,
    size_t out_error_cap) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!recorder || !recorder->impl || !HasValidStructSize(out_snapshot)) {
            CopyStringTruncated(out_error_buf, out_error_cap, "Invalid recorder or snapshot argument.");
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto snap = recorder->impl->Snapshot();
        FillSnapshot(snap, out_snapshot);
        if (out_path_buf && out_path_cap > 0) {
            CopyStringTruncated(out_path_buf, out_path_cap, PathToUtf8(snap.file_path));
        }
        if (out_error_buf && out_error_cap > 0) {
            if (snap.last_error.empty()) {
                CopyStringTruncated(out_error_buf, out_error_cap, "");
            } else {
                WriteSafeErrorSummary(out_error_buf, out_error_cap, snap.last_error);
            }
        }
        return COHAVORA_BIZ_STATUS_OK;
    }, out_error_buf, out_error_cap);
}

cohavora_business_status cohavora_recorder_build_wav_header(
    uint64_t data_bytes,
    uint8_t out_header[44]) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!out_header) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        const auto header = Recorder::BuildWavHeader(data_bytes);
        std::memcpy(out_header, header.data(), header.size());
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_recorder_sanitize_meeting_id(
    const char* meeting_id,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        const auto sanitized = Recorder::SanitizeMeetingId(SafeStringView(meeting_id));
        return WriteStringBuffer(sanitized, out_buf, out_cap, out_len);
    });
}

cohavora_business_status cohavora_recorder_build_default_filename(
    const char* meeting_id,
    const char* timestamp_token,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        const auto name = Recorder::BuildDefaultFileName(
            SafeStringView(meeting_id), SafeStringView(timestamp_token));
        return WriteStringBuffer(name, out_buf, out_cap, out_len);
    });
}
