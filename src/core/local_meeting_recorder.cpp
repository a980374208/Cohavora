// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/local_meeting_recorder.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <system_error>
#include <utility>

namespace cohavora::media {
namespace {

constexpr int kMaxAllowedSampleRate = 384000;
constexpr int kMaxAllowedChannels = 16;
constexpr std::size_t kStackNormalizeSamples = 2048;

std::string FormatErrnoMessage(const char* action, int err_num) {
    std::string msg = action;
    if (err_num != 0) {
        const std::string desc = std::error_code(err_num, std::generic_category()).message();
        if (!desc.empty()) {
            msg += ": ";
            msg += desc;
        }
    }
    return msg;
}

void WriteLe32(std::array<std::uint8_t, LocalMeetingRecorder::kWavHeaderBytes>& buf,
               std::size_t offset,
               std::uint32_t value) noexcept {
    buf[offset] = static_cast<std::uint8_t>(value & 0xFFu);
    buf[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFFu);
    buf[offset + 2] = static_cast<std::uint8_t>((value >> 16) & 0xFFu);
    buf[offset + 3] = static_cast<std::uint8_t>((value >> 24) & 0xFFu);
}

void WriteLe16(std::array<std::uint8_t, LocalMeetingRecorder::kWavHeaderBytes>& buf,
               std::size_t offset,
               std::uint16_t value) noexcept {
    buf[offset] = static_cast<std::uint8_t>(value & 0xFFu);
    buf[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFFu);
}

inline std::int16_t DownmixFrameSample(
    const std::int16_t* interleaved_pcm,
    std::size_t frame_index,
    int channels) noexcept {
    if (channels == 1) {
        return interleaved_pcm[frame_index];
    }
    std::int32_t acc = 0;
    const std::size_t base = frame_index * static_cast<std::size_t>(channels);
    for (int ch = 0; ch < channels; ++ch) {
        acc += static_cast<std::int32_t>(interleaved_pcm[base + static_cast<std::size_t>(ch)]);
    }
    return static_cast<std::int16_t>(acc / channels);
}

void NormalizeTo48kMono(
    const std::int16_t* interleaved_pcm,
    std::size_t frames_per_channel,
    int sample_rate,
    int channels,
    std::int16_t* out,
    std::size_t out_len) noexcept {
    if (sample_rate == LocalMeetingRecorder::kTargetSampleRate) {
        for (std::size_t i = 0; i < out_len; ++i) {
            out[i] = DownmixFrameSample(interleaved_pcm, i, channels);
        }
        return;
    }

    if (frames_per_channel == 1) {
        const std::int16_t sample = DownmixFrameSample(interleaved_pcm, 0, channels);
        std::fill_n(out, out_len, sample);
        return;
    }

    const double ratio = static_cast<double>(sample_rate) /
        static_cast<double>(LocalMeetingRecorder::kTargetSampleRate);
    constexpr double kMinI16 = static_cast<double>((std::numeric_limits<std::int16_t>::min)());
    constexpr double kMaxI16 = static_cast<double>((std::numeric_limits<std::int16_t>::max)());

    for (std::size_t out_idx = 0; out_idx < out_len; ++out_idx) {
        const double src_pos = static_cast<double>(out_idx) * ratio;
        std::size_t idx0 = src_pos > 0.0 ? static_cast<std::size_t>(src_pos) : 0u;
        if (idx0 >= frames_per_channel) {
            idx0 = frames_per_channel - 1;
        }
        const std::size_t idx1 = (idx0 + 1 < frames_per_channel) ? (idx0 + 1) : idx0;
        const double frac = std::clamp(src_pos - static_cast<double>(idx0), 0.0, 1.0);
        const double s0 = static_cast<double>(DownmixFrameSample(interleaved_pcm, idx0, channels));
        const double s1 = static_cast<double>(DownmixFrameSample(interleaved_pcm, idx1, channels));
        const double interp = std::clamp(s0 + (s1 - s0) * frac, kMinI16, kMaxI16);
        out[out_idx] = static_cast<std::int16_t>(std::lround(interp));
    }
}

class FileOutputSink final : public LocalMeetingRecorder::OutputSink {
public:
    ~FileOutputSink() override {
        if (stream_.is_open()) {
            stream_.close();
        }
    }

    bool Open(const std::filesystem::path& path, std::string& error_out) override {
        std::error_code ec;
        if (std::filesystem::is_directory(path, ec)) {
            error_out = "Recording output path points to a directory";
            return false;
        }
        if (path.has_parent_path()) {
            const auto parent = path.parent_path();
            if (!parent.empty()) {
                ec.clear();
                std::filesystem::create_directories(parent, ec);
                if (ec) {
                    error_out = "Failed to create recording directory: " + ec.message();
                    return false;
                }
            }
        }
        errno = 0;
        stream_.open(path, std::ios::binary | std::ios::out | std::ios::trunc);
        if (!stream_.is_open() || !stream_.good()) {
            error_out = FormatErrnoMessage("Failed to open WAV output file", errno);
            return false;
        }
        return true;
    }

    bool Write(const std::uint8_t* data, std::size_t size, std::string& error_out) override {
        if (!stream_.is_open()) {
            error_out = "WAV output file is not open";
            return false;
        }
        if (size == 0) {
            return true;
        }
        errno = 0;
        stream_.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
        if (!stream_.good()) {
            error_out = FormatErrnoMessage("Failed to write WAV audio data", errno);
            return false;
        }
        return true;
    }

    bool SeekBegin(std::string& error_out) override {
        if (!stream_.is_open()) {
            error_out = "WAV output file is not open";
            return false;
        }
        stream_.clear();
        errno = 0;
        stream_.seekp(0, std::ios::beg);
        if (!stream_.good()) {
            error_out = FormatErrnoMessage("Failed to seek to WAV header", errno);
            return false;
        }
        return true;
    }

    bool Flush(std::string& error_out) override {
        if (!stream_.is_open()) {
            error_out = "WAV output file is not open";
            return false;
        }
        errno = 0;
        stream_.flush();
        if (!stream_.good()) {
            error_out = FormatErrnoMessage("Failed to flush WAV output file", errno);
            return false;
        }
        return true;
    }

    bool Close(std::string& error_out) override {
        if (!stream_.is_open()) {
            return true;
        }
        errno = 0;
        stream_.flush();
        const bool flush_ok = stream_.good();
        const int flush_err = errno;
        stream_.close();
        const bool close_ok = !stream_.fail();
        const int close_err = errno;
        if (!flush_ok) {
            error_out = FormatErrnoMessage("Failed to flush WAV file on close", flush_err);
            return false;
        }
        if (!close_ok) {
            error_out = FormatErrnoMessage("Failed to close WAV output file", close_err);
            return false;
        }
        return true;
    }

private:
    std::ofstream stream_;
};

} // namespace

LocalMeetingRecorder::PcmRingBuffer::PcmRingBuffer(std::size_t capacity)
    : capacity_(capacity), data_(capacity, 0) {}

std::size_t LocalMeetingRecorder::PcmRingBuffer::Push(
    const std::int16_t* samples,
    std::size_t count) {
    if (!samples || count == 0 || capacity_ == 0) {
        return 0;
    }
    if (data_.size() != capacity_) {
        data_.assign(capacity_, 0);
        head_ = 0;
        size_ = 0;
    }

    std::size_t dropped = 0;
    std::size_t src_offset = 0;
    if (count > capacity_) {
        src_offset = count - capacity_;
        dropped += src_offset;
        count = capacity_;
    }
    if (size_ + count > capacity_) {
        const std::size_t overflow = (size_ + count) - capacity_;
        head_ = (head_ + overflow) % capacity_;
        size_ -= overflow;
        dropped += overflow;
    }

    const std::size_t write_pos = (head_ + size_) % capacity_;
    const std::size_t first_chunk = (std::min)(count, capacity_ - write_pos);
    std::memcpy(
        data_.data() + write_pos,
        samples + src_offset,
        first_chunk * sizeof(std::int16_t));
    const std::size_t second_chunk = count - first_chunk;
    if (second_chunk > 0) {
        std::memcpy(
            data_.data(),
            samples + src_offset + first_chunk,
            second_chunk * sizeof(std::int16_t));
    }
    size_ += count;
    return dropped;
}

std::size_t LocalMeetingRecorder::PcmRingBuffer::PopAndAccumulate(
    std::size_t max_count,
    std::int32_t* accum) {
    const std::size_t take = (std::min)(max_count, size_);
    if (take == 0 || !accum || data_.empty()) {
        return 0;
    }
    const std::size_t first_chunk = (std::min)(take, capacity_ - head_);
    for (std::size_t i = 0; i < first_chunk; ++i) {
        accum[i] += static_cast<std::int32_t>(data_[head_ + i]);
    }
    const std::size_t second_chunk = take - first_chunk;
    for (std::size_t i = 0; i < second_chunk; ++i) {
        accum[first_chunk + i] += static_cast<std::int32_t>(data_[i]);
    }
    head_ = (head_ + take) % capacity_;
    size_ -= take;
    return take;
}

void LocalMeetingRecorder::PcmRingBuffer::ClearKeepCapacity() noexcept {
    head_ = 0;
    size_ = 0;
}

void LocalMeetingRecorder::PcmRingBuffer::ReleaseMemory() noexcept {
    head_ = 0;
    size_ = 0;
    decltype(data_){}.swap(data_);
}

LocalMeetingRecorder::LocalMeetingRecorder() = default;

LocalMeetingRecorder::~LocalMeetingRecorder() {
    SetStateCallback({});
    Stop();
}

void LocalMeetingRecorder::SetStateCallback(StateCallback callback) {
    std::lock_guard<std::mutex> lock(control_mutex_);
    state_callback_ = std::move(callback);
}

bool LocalMeetingRecorder::Start(const std::filesystem::path& output_path) {
    return Start(output_path, Options{});
}

bool LocalMeetingRecorder::Start(const std::filesystem::path& output_path, const Options& options) {
    LocalRecordingSnapshot snapshot_to_notify;
    bool started = false;
    {
        std::thread stale_writer;
        bool need_wait_writer = false;
        {
            std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
            {
                std::lock_guard<std::mutex> control_lock(control_mutex_);
                if (state_ == LocalRecordingState::Recording || state_ == LocalRecordingState::Paused) {
                    return false;
                }
                need_wait_writer = (active_writer_generation_ != 0);
            }
            // Reap any previous writer thread outside lifecycle_mutex_ to avoid callback deadlocks.
            stale_writer = std::move(writer_thread_);
        }
        if (stale_writer.joinable() || need_wait_writer) {
            FinishWriterThread(std::move(stale_writer));
        }

        std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
        {
            std::lock_guard<std::mutex> control_lock(control_mutex_);
            if (state_ == LocalRecordingState::Recording || state_ == LocalRecordingState::Paused) {
                return false;
            }
        }

        const auto fail_start = [&](const std::string& reason) {
            accepting_audio_.store(false, std::memory_order_release);
            data_bytes_written_atomic_.store(0, std::memory_order_release);
            dropped_samples_atomic_.store(0, std::memory_order_release);
            if (sink_) {
                std::string ignored_err;
                (void)sink_->Close(ignored_err);
                sink_.reset();
            }
            ReleaseBuffers();
            {
                std::lock_guard<std::mutex> control_lock(control_mutex_);
                state_ = LocalRecordingState::Error;
                stop_requested_ = false;
                file_path_ = output_path;
                header_written_ = false;
                last_error_ = reason;
            }
            snapshot_to_notify = Snapshot();
        };

        if (output_path.empty()) {
            fail_start("Recording output path is empty");
        } else {
            const int effective_frame_ms = (options.frame_ms > 0 && options.frame_ms <= 100)
                ? options.frame_ms
                : kDefaultFrameMs;
            const std::size_t effective_frame_samples =
                static_cast<std::size_t>(kTargetSampleRate) * static_cast<std::size_t>(effective_frame_ms) / 1000u;
            const std::size_t effective_queue_samples = (std::max)(
                options.max_source_queue_samples,
                effective_frame_samples * 4u);

            std::shared_ptr<OutputSink> next_sink = options.custom_sink
                ? options.custom_sink
                : std::make_shared<FileOutputSink>();

            std::string io_err;
            if (!next_sink->Open(output_path, io_err)) {
                fail_start(io_err.empty() ? "Failed to open recording output file" : io_err);
            } else {
                const auto placeholder = BuildWavHeader(0);
                if (!next_sink->Write(placeholder.data(), placeholder.size(), io_err)) {
                    std::string close_err;
                    (void)next_sink->Close(close_err);
                    fail_start(io_err.empty() ? "Failed to write initial WAV header" : io_err);
                } else {
                    ReleaseBuffers();
                    frame_ms_ = effective_frame_ms;
                    frame_samples_ = effective_frame_samples;
                    max_source_queue_samples_ = effective_queue_samples;
                    max_remote_sources_ = (std::max)(std::size_t{1}, options.max_remote_sources);
                    stale_source_ticks_ = static_cast<std::size_t>(3000 / effective_frame_ms);
                    if (stale_source_ticks_ == 0) stale_source_ticks_ = 1;
                    flush_interval_ticks_ = static_cast<std::size_t>(1000 / effective_frame_ms);
                    if (flush_interval_ticks_ == 0) flush_interval_ticks_ = 1;
                    ticks_since_flush_ = 0;
                    background_thread_enabled_ = options.enable_background_thread;

                    sink_ = std::move(next_sink);
                    mix_accum_.assign(frame_samples_, 0);
                    pcm_out_bytes_.assign(frame_samples_ * 2u, 0);
                    data_bytes_written_atomic_.store(0, std::memory_order_release);
                    dropped_samples_atomic_.store(0, std::memory_order_release);

                    std::uint64_t writer_gen = 0;
                    {
                        std::lock_guard<std::mutex> control_lock(control_mutex_);
                        state_ = LocalRecordingState::Recording;
                        stop_requested_ = false;
                        file_path_ = output_path;
                        header_written_ = true;
                        last_error_.clear();
                        if (background_thread_enabled_) {
                            writer_gen = ++next_writer_generation_;
                            active_writer_generation_ = writer_gen;
                            writer_thread_id_ = {};
                        }
                    }

                    accepting_audio_.store(true, std::memory_order_release);
                    if (background_thread_enabled_) {
                        writer_thread_ = std::thread(&LocalMeetingRecorder::WriterLoop, this, writer_gen);
                        std::lock_guard<std::mutex> control_lock(control_mutex_);
                        if (active_writer_generation_ == writer_gen) {
                            writer_thread_id_ = writer_thread_.get_id();
                        }
                    }
                    started = true;
                    snapshot_to_notify = Snapshot();
                }
            }
        }
    }

    NotifyStateCallback(snapshot_to_notify);
    return started;
}

bool LocalMeetingRecorder::Pause() {
    LocalRecordingSnapshot snapshot_to_notify;
    bool paused = false;
    {
        std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
        {
            std::lock_guard<std::mutex> control_lock(control_mutex_);
            if (state_ != LocalRecordingState::Recording) {
                return false;
            }
            accepting_audio_.store(false, std::memory_order_release);
            state_ = LocalRecordingState::Paused;
        }
        ClearSourceQueuesKeepCapacity();
        control_cv_.notify_all();
        paused = true;
        snapshot_to_notify = Snapshot();
    }
    if (paused) {
        NotifyStateCallback(snapshot_to_notify);
    }
    return paused;
}

bool LocalMeetingRecorder::Resume() {
    LocalRecordingSnapshot snapshot_to_notify;
    bool resumed = false;
    {
        std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
        ClearSourceQueuesKeepCapacity();
        {
            std::lock_guard<std::mutex> control_lock(control_mutex_);
            if (state_ != LocalRecordingState::Paused) {
                return false;
            }
            state_ = LocalRecordingState::Recording;
        }
        accepting_audio_.store(true, std::memory_order_release);
        control_cv_.notify_all();
        resumed = true;
        snapshot_to_notify = Snapshot();
    }
    if (resumed) {
        NotifyStateCallback(snapshot_to_notify);
    }
    return resumed;
}

LocalRecordingSnapshot LocalMeetingRecorder::Stop() {
    LocalRecordingSnapshot final_snapshot;
    bool notify_inline = false;
    std::thread thread_to_finish;
    bool wait_for_active_writer = false;
    {
        std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
        accepting_audio_.store(false, std::memory_order_release);

        if (writer_thread_.joinable()) {
            {
                std::lock_guard<std::mutex> control_lock(control_mutex_);
                stop_requested_ = true;
                wait_for_active_writer = true;
            }
            control_cv_.notify_all();
            thread_to_finish = std::move(writer_thread_);
        } else {
            bool should_finalize = false;
            bool should_drain = false;
            {
                std::lock_guard<std::mutex> control_lock(control_mutex_);
                wait_for_active_writer = (active_writer_generation_ != 0);
                if (state_ == LocalRecordingState::Recording || state_ == LocalRecordingState::Paused) {
                    should_finalize = true;
                    should_drain = (state_ == LocalRecordingState::Recording);
                }
            }
            if (should_finalize) {
                bool io_failed = false;
                std::string io_err;
                if (should_drain) {
                    DrainRemainingFrames(io_failed, io_err);
                }
                final_snapshot = FinalizeSink(io_failed, io_err);
                ReleaseBuffers();
                notify_inline = true;
            } else {
                ReleaseBuffers();
                final_snapshot = Snapshot();
            }
        }
    }

    if (thread_to_finish.joinable() || wait_for_active_writer) {
        FinishWriterThread(std::move(thread_to_finish));
        final_snapshot = Snapshot();
    }

    if (notify_inline) {
        NotifyStateCallback(final_snapshot);
    }
    return final_snapshot;
}

void LocalMeetingRecorder::FeedLocalPcm(
    const std::int16_t* interleaved_pcm,
    std::size_t frames_per_channel,
    int sample_rate,
    int channels) {
    if (!accepting_audio_.load(std::memory_order_acquire)) {
        return;
    }
    FeedPcmInternal({}, true, interleaved_pcm, frames_per_channel, sample_rate, channels);
}

void LocalMeetingRecorder::FeedRemotePcm(
    std::string_view source_key,
    const std::int16_t* interleaved_pcm,
    std::size_t frames_per_channel,
    int sample_rate,
    int channels) {
    if (!accepting_audio_.load(std::memory_order_acquire) || source_key.empty()) {
        return;
    }
    FeedPcmInternal(source_key, false, interleaved_pcm, frames_per_channel, sample_rate, channels);
}

void LocalMeetingRecorder::FeedPcmInternal(
    std::string_view key,
    bool is_local,
    const std::int16_t* interleaved_pcm,
    std::size_t frames_per_channel,
    int sample_rate,
    int channels) {
    if (!interleaved_pcm || frames_per_channel == 0 ||
        sample_rate <= 0 || sample_rate > kMaxAllowedSampleRate ||
        channels <= 0 || channels > kMaxAllowedChannels) {
        return;
    }

    // Fast path: 48 kHz mono needs zero resampling or temporary buffer.
    if (sample_rate == kTargetSampleRate && channels == 1) {
        PushNormalizedSamples(key, is_local, interleaved_pcm, frames_per_channel);
        return;
    }

    const std::uint64_t scaled =
        (static_cast<std::uint64_t>(frames_per_channel) * static_cast<std::uint64_t>(kTargetSampleRate)) /
        static_cast<std::uint64_t>(sample_rate);
    const std::size_t out_len = static_cast<std::size_t>((std::max)(std::uint64_t{1}, scaled));

    if (out_len <= kStackNormalizeSamples) {
        std::array<std::int16_t, kStackNormalizeSamples> stack_buf{};
        NormalizeTo48kMono(
            interleaved_pcm, frames_per_channel, sample_rate, channels, stack_buf.data(), out_len);
        PushNormalizedSamples(key, is_local, stack_buf.data(), out_len);
    } else {
        std::vector<std::int16_t> heap_buf(out_len);
        NormalizeTo48kMono(
            interleaved_pcm, frames_per_channel, sample_rate, channels, heap_buf.data(), out_len);
        PushNormalizedSamples(key, is_local, heap_buf.data(), out_len);
    }
}

void LocalMeetingRecorder::PushNormalizedSamples(
    std::string_view key,
    bool is_local,
    const std::int16_t* samples,
    std::size_t count) {
    if (!samples || count == 0) {
        return;
    }
    std::size_t dropped = 0;
    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        if (!accepting_audio_.load(std::memory_order_acquire)) {
            return;
        }
        if (is_local) {
            if (!local_source_active_) {
                local_source_ = BufferedSource{PcmRingBuffer(max_source_queue_samples_), 0, 0, true};
                local_source_active_ = true;
            }
            local_source_.empty_ticks = 0;
            dropped = local_source_.ring.Push(samples, count);
        } else {
            auto it = remote_queues_.find(key);
            if (it == remote_queues_.end()) {
                if (remote_queues_.size() >= max_remote_sources_) {
                    std::string victim_key;
                    std::size_t victim_empty_ticks = 0;
                    std::size_t victim_size = (std::numeric_limits<std::size_t>::max)();
                    for (const auto& [existing_key, existing_src] : remote_queues_) {
                        if (victim_key.empty() ||
                            existing_src.empty_ticks > victim_empty_ticks ||
                            (existing_src.empty_ticks == victim_empty_ticks &&
                             existing_src.ring.size() < victim_size)) {
                            victim_key = existing_key;
                            victim_empty_ticks = existing_src.empty_ticks;
                            victim_size = existing_src.ring.size();
                        }
                    }
                    if (!victim_key.empty()) {
                        auto vit = remote_queues_.find(victim_key);
                        if (vit != remote_queues_.end()) {
                            vit->second.ring.ReleaseMemory();
                            remote_queues_.erase(vit);
                        }
                    }
                }
                auto [inserted, ok] = remote_queues_.emplace(
                    std::string(key), BufferedSource{PcmRingBuffer(max_source_queue_samples_), 0, 0, false});
                (void)ok;
                it = inserted;
            }
            it->second.empty_ticks = 0;
            dropped = it->second.ring.Push(samples, count);
        }
    }
    if (dropped > 0) {
        dropped_samples_atomic_.fetch_add(static_cast<std::uint64_t>(dropped), std::memory_order_relaxed);
    }
}

std::size_t LocalMeetingRecorder::FlushPendingFrames(std::size_t max_frames) {
    std::size_t flushed = 0;
    LocalRecordingSnapshot error_snapshot;
    bool notify_error = false;
    {
        std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
        if (background_thread_enabled_) {
            return 0;
        }
        {
            std::lock_guard<std::mutex> control_lock(control_mutex_);
            if (state_ != LocalRecordingState::Recording) {
                return 0;
            }
        }
        bool io_failed = false;
        std::string io_err;
        while (flushed < max_frames) {
            const std::size_t wrote = MixAndWriteFrame(
                frame_samples_, false, false, io_failed, io_err);
            if (io_failed) {
                accepting_audio_.store(false, std::memory_order_release);
                error_snapshot = FinalizeSink(true, io_err);
                ReleaseBuffers();
                notify_error = true;
                break;
            }
            if (wrote == 0) {
                break;
            }
            ++flushed;
        }
    }
    if (notify_error) {
        NotifyStateCallback(error_snapshot);
    }
    return flushed;
}

void LocalMeetingRecorder::WriterLoop(std::uint64_t writer_gen) {
    {
        std::lock_guard<std::mutex> lock(control_mutex_);
        if (active_writer_generation_ == writer_gen) {
            writer_thread_id_ = std::this_thread::get_id();
        }
    }
    struct WriterExitGuard {
        LocalMeetingRecorder* self;
        std::uint64_t gen;
        ~WriterExitGuard() {
            std::lock_guard<std::mutex> lock(self->control_mutex_);
            if (self->active_writer_generation_ == gen) {
                self->active_writer_generation_ = 0;
                self->writer_thread_id_ = {};
                self->control_cv_.notify_all();
            }
        }
    } exit_guard{this, writer_gen};

    using Clock = std::chrono::steady_clock;
    const auto tick_interval = std::chrono::milliseconds(frame_ms_);
    auto next_tick = Clock::now() + tick_interval;

    bool io_failed = false;
    std::string io_err;
    bool drain_on_exit = true;

    while (true) {
        {
            std::unique_lock<std::mutex> lock(control_mutex_);
            if (stop_requested_) {
                drain_on_exit = (state_ == LocalRecordingState::Recording);
                break;
            }
            if (state_ == LocalRecordingState::Paused) {
                control_cv_.wait(lock, [this]() {
                    return stop_requested_ || state_ != LocalRecordingState::Paused;
                });
                if (stop_requested_) {
                    drain_on_exit = false;
                    break;
                }
                next_tick = Clock::now() + tick_interval;
                continue;
            }
            control_cv_.wait_until(lock, next_tick, [this]() {
                return stop_requested_ || state_ != LocalRecordingState::Recording;
            });
            if (stop_requested_) {
                drain_on_exit = (state_ == LocalRecordingState::Recording);
                break;
            }
            if (state_ != LocalRecordingState::Recording) {
                continue;
            }
        }

        const auto now = Clock::now();
        if (now < next_tick) {
            continue;
        }
        next_tick += tick_interval;
        // Clamp schedule after OS sleep/resume to prevent a runaway catch-up burst.
        if (next_tick + tick_interval * 5 < now) {
            next_tick = now + tick_interval;
        }

        (void)MixAndWriteFrame(frame_samples_, true, false, io_failed, io_err);
        if (io_failed) {
            accepting_audio_.store(false, std::memory_order_release);
            drain_on_exit = false;
            break;
        }
    }

    if (!io_failed && drain_on_exit) {
        DrainRemainingFrames(io_failed, io_err);
    }

    const LocalRecordingSnapshot final_snapshot = FinalizeSink(io_failed, io_err);
    ReleaseBuffers();
    NotifyStateCallback(final_snapshot);
}

void LocalMeetingRecorder::FinishWriterThread(std::thread to_join) {
    if (to_join.joinable()) {
        if (to_join.get_id() == std::this_thread::get_id()) {
            to_join.detach();
            return;
        }
        to_join.join();
        return;
    }
    std::unique_lock<std::mutex> lock(control_mutex_);
    control_cv_.wait(lock, [this]() {
        return active_writer_generation_ == 0 ||
            writer_thread_id_ == std::this_thread::get_id();
    });
}

std::size_t LocalMeetingRecorder::MaxQueuedSamples() const {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    std::size_t max_len = local_source_active_ ? local_source_.ring.size() : 0;
    for (const auto& [key, src] : remote_queues_) {
        (void)key;
        if (src.ring.size() > max_len) {
            max_len = src.ring.size();
        }
    }
    return max_len;
}

void LocalMeetingRecorder::ClearSourceQueuesKeepCapacity() {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    if (local_source_active_) {
        local_source_.ring.ClearKeepCapacity();
        local_source_.empty_ticks = 0;
        local_source_.partial_wait_ticks = 0;
    }
    for (auto& [key, src] : remote_queues_) {
        (void)key;
        src.ring.ClearKeepCapacity();
        src.empty_ticks = 0;
        src.partial_wait_ticks = 0;
    }
}

void LocalMeetingRecorder::ReleaseBuffers() {
    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        local_source_.ring.ReleaseMemory();
        local_source_.empty_ticks = 0;
        local_source_.partial_wait_ticks = 0;
        local_source_.is_local = true;
        local_source_active_ = false;
        for (auto& [key, src] : remote_queues_) {
            (void)key;
            src.ring.ReleaseMemory();
        }
        decltype(remote_queues_){}.swap(remote_queues_);
    }
    decltype(mix_accum_){}.swap(mix_accum_);
    decltype(pcm_out_bytes_){}.swap(pcm_out_bytes_);
}

std::size_t LocalMeetingRecorder::MixAndWriteFrame(
    std::size_t frame_samples,
    bool write_silence_when_empty,
    bool allow_partial,
    bool& io_failed_out,
    std::string& error_out) {
    if (!sink_ || frame_samples == 0) {
        return 0;
    }

    const std::uint64_t current_data_bytes =
        data_bytes_written_atomic_.load(std::memory_order_acquire);
    if (current_data_bytes >= kMaxWavDataBytes) {
        io_failed_out = true;
        error_out = "WAV file reached maximum 2 GiB payload limit";
        return 0;
    }

    if (mix_accum_.size() < frame_samples) {
        mix_accum_.resize(frame_samples);
    }
    std::fill_n(mix_accum_.data(), frame_samples, 0);

    constexpr std::size_t kMaxPartialWaitTicks = 2;
    std::size_t max_popped = 0;
    bool deferred_partial = false;
    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        const auto mixSource = [&](BufferedSource& src) -> bool {
            const std::size_t available = src.ring.size();
            if (!allow_partial && available > 0 && available < frame_samples) {
                ++src.partial_wait_ticks;
                if (src.partial_wait_ticks <= kMaxPartialWaitTicks) {
                    src.empty_ticks = 0;
                    deferred_partial = true;
                    return false;
                }
            }
            const std::size_t popped = src.ring.PopAndAccumulate(frame_samples, mix_accum_.data());
            if (popped > 0) {
                src.empty_ticks = 0;
                src.partial_wait_ticks = 0;
                if (popped > max_popped) {
                    max_popped = popped;
                }
                return false;
            }
            src.partial_wait_ticks = 0;
            if (!src.is_local) {
                ++src.empty_ticks;
                if (src.empty_ticks > stale_source_ticks_) {
                    return true;
                }
            }
            return false;
        };

        if (local_source_active_) {
            (void)mixSource(local_source_);
        }
        for (auto it = remote_queues_.begin(); it != remote_queues_.end();) {
            if (mixSource(it->second)) {
                it->second.ring.ReleaseMemory();
                it = remote_queues_.erase(it);
            } else {
                ++it;
            }
        }
    }

    if (max_popped == 0 && (!write_silence_when_empty || deferred_partial)) {
        return 0;
    }

    const std::size_t samples_to_write = write_silence_when_empty ? frame_samples : max_popped;
    const std::uint64_t remaining_bytes = kMaxWavDataBytes - current_data_bytes;
    const std::size_t writable_samples = static_cast<std::size_t>(
        (std::min)(static_cast<std::uint64_t>(samples_to_write), remaining_bytes / 2u));
    if (writable_samples == 0) {
        io_failed_out = true;
        error_out = "WAV file reached maximum 2 GiB payload limit";
        return 0;
    }

    const std::size_t byte_count = writable_samples * 2u;
    if (pcm_out_bytes_.size() < byte_count) {
        pcm_out_bytes_.resize(byte_count);
    }
    constexpr std::int32_t kMinI16 = static_cast<std::int32_t>((std::numeric_limits<std::int16_t>::min)());
    constexpr std::int32_t kMaxI16 = static_cast<std::int32_t>((std::numeric_limits<std::int16_t>::max)());
    for (std::size_t i = 0; i < writable_samples; ++i) {
        const std::int32_t clamped = std::clamp(mix_accum_[i], kMinI16, kMaxI16);
        const auto sample = static_cast<std::uint16_t>(static_cast<std::int16_t>(clamped));
        pcm_out_bytes_[i * 2u] = static_cast<std::uint8_t>(sample & 0xFFu);
        pcm_out_bytes_[i * 2u + 1u] = static_cast<std::uint8_t>((sample >> 8) & 0xFFu);
    }

    std::string write_err;
    if (!sink_->Write(pcm_out_bytes_.data(), byte_count, write_err)) {
        io_failed_out = true;
        error_out = write_err.empty() ? "Failed to write WAV PCM data" : write_err;
        return 0;
    }

    data_bytes_written_atomic_.fetch_add(static_cast<std::uint64_t>(byte_count), std::memory_order_release);
    ++ticks_since_flush_;
    if (ticks_since_flush_ >= flush_interval_ticks_) {
        ticks_since_flush_ = 0;
        std::string flush_err;
        if (!sink_->Flush(flush_err)) {
            io_failed_out = true;
            error_out = flush_err.empty() ? "Failed to flush WAV PCM data" : flush_err;
            return 0;
        }
    }

    return writable_samples;
}

void LocalMeetingRecorder::DrainRemainingFrames(bool& io_failed_out, std::string& error_out) {
    // Bounded drain: never exceed the maximum single-source queue capacity.
    const std::size_t max_drain_frames =
        (max_source_queue_samples_ + frame_samples_ - 1u) / (std::max)(std::size_t{1}, frame_samples_) + 1u;
    for (std::size_t iter = 0; iter < max_drain_frames; ++iter) {
        const std::size_t remaining = MaxQueuedSamples();
        if (remaining == 0) {
            break;
        }
        const std::size_t chunk = (std::min)(frame_samples_, remaining);
        if (MixAndWriteFrame(chunk, false, true, io_failed_out, error_out) == 0 || io_failed_out) {
            break;
        }
    }
}

LocalRecordingSnapshot LocalMeetingRecorder::FinalizeSink(
    bool had_prior_error,
    const std::string& prior_error) {
    bool failed = had_prior_error;
    std::string error_message = prior_error;

    if (sink_) {
        const std::uint64_t data_bytes = data_bytes_written_atomic_.load(std::memory_order_acquire);
        std::string step_err;
        if (!sink_->Flush(step_err) && !failed) {
            failed = true;
            error_message = step_err.empty() ? "Failed to flush WAV output before finalizing" : step_err;
        }

        // Best-effort WAV header patch even after a mid-recording write failure so
        // already written audio remains readable.
        step_err.clear();
        const auto header = BuildWavHeader(data_bytes);
        if (!sink_->SeekBegin(step_err)) {
            if (!failed) {
                failed = true;
                error_message = step_err.empty() ? "Failed to seek back to WAV header" : step_err;
            }
        } else {
            step_err.clear();
            if (!sink_->Write(header.data(), header.size(), step_err)) {
                if (!failed) {
                    failed = true;
                    error_message = step_err.empty() ? "Failed to finalize WAV header" : step_err;
                }
            }
        }

        step_err.clear();
        if (!sink_->Close(step_err) && !failed) {
            failed = true;
            error_message = step_err.empty() ? "Failed to close WAV output file" : step_err;
        }
        sink_.reset();
    }

    {
        std::lock_guard<std::mutex> control_lock(control_mutex_);
        stop_requested_ = false;
        if (failed) {
            state_ = LocalRecordingState::Error;
            last_error_ = error_message.empty() ? "Local recording I/O error" : error_message;
        } else {
            state_ = LocalRecordingState::Completed;
            last_error_.clear();
        }
    }

    return Snapshot();
}

void LocalMeetingRecorder::NotifyStateCallback(const LocalRecordingSnapshot& snapshot) {
    StateCallback cb;
    {
        std::lock_guard<std::mutex> lock(control_mutex_);
        cb = state_callback_;
    }
    if (cb) {
        cb(snapshot);
    }
}

LocalRecordingState LocalMeetingRecorder::state() const {
    std::lock_guard<std::mutex> lock(control_mutex_);
    return state_;
}

bool LocalMeetingRecorder::is_active() const {
    std::lock_guard<std::mutex> lock(control_mutex_);
    return state_ == LocalRecordingState::Recording || state_ == LocalRecordingState::Paused;
}

LocalRecordingSnapshot LocalMeetingRecorder::Snapshot() const {
    LocalRecordingSnapshot snap;
    {
        std::lock_guard<std::mutex> lock(control_mutex_);
        snap.state = state_;
        snap.file_path = file_path_;
        snap.last_error = last_error_;
        snap.data_bytes_written = data_bytes_written_atomic_.load(std::memory_order_acquire);
        snap.total_bytes_written = header_written_
            ? (kWavHeaderBytes + snap.data_bytes_written)
            : 0u;
    }
    snap.duration_ms = (snap.data_bytes_written * 1000u) / static_cast<std::uint64_t>(kByteRate);
    snap.dropped_samples = dropped_samples_atomic_.load(std::memory_order_relaxed);
    return snap;
}

std::array<std::uint8_t, LocalMeetingRecorder::kWavHeaderBytes> LocalMeetingRecorder::BuildWavHeader(
    std::uint64_t data_bytes) {
    const std::uint64_t clamped = (std::min)(data_bytes, kMaxWavDataBytes);
    const auto data_size = static_cast<std::uint32_t>(clamped);
    const auto riff_size = static_cast<std::uint32_t>(36u + data_size);

    std::array<std::uint8_t, kWavHeaderBytes> header{};
    header[0] = 'R';
    header[1] = 'I';
    header[2] = 'F';
    header[3] = 'F';
    WriteLe32(header, 4, riff_size);
    header[8] = 'W';
    header[9] = 'A';
    header[10] = 'V';
    header[11] = 'E';
    header[12] = 'f';
    header[13] = 'm';
    header[14] = 't';
    header[15] = ' ';
    WriteLe32(header, 16, 16u);
    WriteLe16(header, 20, 1u); // PCM
    WriteLe16(header, 22, static_cast<std::uint16_t>(kTargetChannels));
    WriteLe32(header, 24, static_cast<std::uint32_t>(kTargetSampleRate));
    WriteLe32(header, 28, static_cast<std::uint32_t>(kByteRate));
    WriteLe16(header, 32, static_cast<std::uint16_t>(kBlockAlign));
    WriteLe16(header, 34, static_cast<std::uint16_t>(kBitsPerSample));
    header[36] = 'd';
    header[37] = 'a';
    header[38] = 't';
    header[39] = 'a';
    WriteLe32(header, 40, data_size);
    return header;
}

std::string LocalMeetingRecorder::SanitizeMeetingId(std::string_view meeting_id) {
    // Strip query or fragment parameters so sensitive tokens are never embedded in filenames.
    const std::size_t qpos = meeting_id.find_first_of("?#");
    if (qpos != std::string_view::npos) {
        meeting_id = meeting_id.substr(0, qpos);
    }
    std::string out;
    out.reserve((std::min)(meeting_id.size(), std::size_t{48}));
    for (const char ch : meeting_id) {
        const auto uch = static_cast<unsigned char>(ch);
        if ((uch >= 'A' && uch <= 'Z') ||
            (uch >= 'a' && uch <= 'z') ||
            (uch >= '0' && uch <= '9') ||
            ch == '_' || ch == '-') {
            out.push_back(ch);
            if (out.size() >= 48) {
                break;
            }
        }
    }
    if (out.empty()) {
        out = "meeting";
    }
    return out;
}

std::string LocalMeetingRecorder::BuildDefaultFileName(
    std::string_view meeting_id,
    std::string_view timestamp_token) {
    const std::string safe_id = SanitizeMeetingId(meeting_id);
    std::string safe_ts;
    safe_ts.reserve((std::min)(timestamp_token.size(), std::size_t{32}));
    for (const char ch : timestamp_token) {
        const auto uch = static_cast<unsigned char>(ch);
        if ((uch >= '0' && uch <= '9') || ch == '_' || ch == '-') {
            safe_ts.push_back(ch);
            if (safe_ts.size() >= 32) {
                break;
            }
        }
    }
    if (safe_ts.empty()) {
        safe_ts = "recording";
    }
    return "meeting_" + safe_id + "_" + safe_ts + ".wav";
}

} // namespace cohavora::media
