// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace cohavora::media {

enum class LocalRecordingState : std::int32_t {
    Idle = 0,
    Recording = 1,
    Paused = 2,
    Completed = 3,
    Error = 4,
};

struct LocalRecordingSnapshot {
    LocalRecordingState state = LocalRecordingState::Idle;
    std::filesystem::path file_path;
    std::uint64_t duration_ms = 0;
    std::uint64_t data_bytes_written = 0;
    std::uint64_t total_bytes_written = 0;
    std::uint64_t dropped_samples = 0;
    std::string last_error;
};

/**
 * Pure C++ cross-platform PCM16 meeting mixer & WAV recorder shared across
 * desktop (Windows/macOS/Linux) and Android JNI.
 *
 * Audio contract:
 * - Output: 48 kHz, Mono (1 ch), 16-bit signed little-endian PCM WAV (44-byte RIFF/WAVE header).
 * - Accepts arbitrary common sample rates and channel counts via downmix + linear resampling.
 * - Real-time audio callback threads only push into bounded per-source ring buffers and never
 *   perform disk I/O.
 * - On stop, error, or destruction, drains remaining queued tail (when stopping cleanly),
 *   patches RIFF/data sizes in the 44-byte header, closes the sink, and releases heap buffers
 *   via swap().
 */
class LocalMeetingRecorder final {
public:
    static constexpr int kTargetSampleRate = 48000;
    static constexpr int kTargetChannels = 1;
    static constexpr int kBitsPerSample = 16;
    static constexpr int kBlockAlign = kTargetChannels * (kBitsPerSample / 8);
    static constexpr int kByteRate = kTargetSampleRate * kBlockAlign;
    static constexpr int kDefaultFrameMs = 10;
    static constexpr std::size_t kDefaultFrameSamples =
        static_cast<std::size_t>(kTargetSampleRate) * static_cast<std::size_t>(kDefaultFrameMs) / 1000u;
    static constexpr std::size_t kWavHeaderBytes = 44;
    // Cap payload below signed 32-bit INT_MAX - 44 so all standard RIFF/WAVE parsers remain valid.
    static constexpr std::uint64_t kMaxWavDataBytes =
        static_cast<std::uint64_t>(0x7FFFFFFFu) - kWavHeaderBytes;

    class OutputSink {
    public:
        virtual ~OutputSink() = default;
        virtual bool Open(const std::filesystem::path& path, std::string& error_out) = 0;
        virtual bool Write(const std::uint8_t* data, std::size_t size, std::string& error_out) = 0;
        virtual bool SeekBegin(std::string& error_out) = 0;
        virtual bool Flush(std::string& error_out) = 0;
        virtual bool Close(std::string& error_out) = 0;
    };

    struct Options {
        bool enable_background_thread = true;
        int frame_ms = kDefaultFrameMs;
        std::size_t max_source_queue_samples = static_cast<std::size_t>(kTargetSampleRate) * 2u / 5u; // 400 ms
        std::size_t max_remote_sources = 64;
        std::shared_ptr<OutputSink> custom_sink;
    };

    using StateCallback = std::function<void(const LocalRecordingSnapshot&)>;

    LocalMeetingRecorder();
    ~LocalMeetingRecorder();

    LocalMeetingRecorder(const LocalMeetingRecorder&) = delete;
    LocalMeetingRecorder& operator=(const LocalMeetingRecorder&) = delete;

    void SetStateCallback(StateCallback callback);

    bool Start(const std::filesystem::path& output_path);
    bool Start(const std::filesystem::path& output_path, const Options& options);
    bool Pause();
    bool Resume();
    LocalRecordingSnapshot Stop();

    void FeedLocalPcm(
        const std::int16_t* interleaved_pcm,
        std::size_t frames_per_channel,
        int sample_rate,
        int channels);

    void FeedRemotePcm(
        std::string_view source_key,
        const std::int16_t* interleaved_pcm,
        std::size_t frames_per_channel,
        int sample_rate,
        int channels);

    // Deterministic synchronous flush for unit tests when enable_background_thread == false.
    std::size_t FlushPendingFrames(std::size_t max_frames = 64);

    LocalRecordingState state() const;
    bool is_active() const;
    LocalRecordingSnapshot Snapshot() const;

    static std::array<std::uint8_t, kWavHeaderBytes> BuildWavHeader(std::uint64_t data_bytes);
    static std::string SanitizeMeetingId(std::string_view meeting_id);
    static std::string BuildDefaultFileName(
        std::string_view meeting_id,
        std::string_view timestamp_token);

private:
    class PcmRingBuffer final {
    public:
        explicit PcmRingBuffer(std::size_t capacity = 0);

        std::size_t size() const noexcept { return size_; }
        std::size_t capacity() const noexcept { return capacity_; }

        std::size_t Push(const std::int16_t* samples, std::size_t count);
        std::size_t PopAndAccumulate(std::size_t max_count, std::int32_t* accum);
        void ClearKeepCapacity() noexcept;
        void ReleaseMemory() noexcept;

    private:
        std::size_t capacity_ = 0;
        std::vector<std::int16_t> data_;
        std::size_t head_ = 0;
        std::size_t size_ = 0;
    };

    struct BufferedSource {
        PcmRingBuffer ring;
        std::size_t empty_ticks = 0;
        std::size_t partial_wait_ticks = 0;
        bool is_local = false;
    };

    struct TransparentStringHash final {
        using is_transparent = void;
        std::size_t operator()(std::string_view sv) const noexcept {
            return std::hash<std::string_view>{}(sv);
        }
    };

    void FeedPcmInternal(
        std::string_view key,
        bool is_local,
        const std::int16_t* interleaved_pcm,
        std::size_t frames_per_channel,
        int sample_rate,
        int channels);

    void PushNormalizedSamples(
        std::string_view key,
        bool is_local,
        const std::int16_t* samples,
        std::size_t count);

    void WriterLoop(std::uint64_t writer_gen);
    void FinishWriterThread(std::thread to_join);
    std::size_t MaxQueuedSamples() const;
    void ClearSourceQueuesKeepCapacity();
    void ReleaseBuffers();

    // Writer-only helpers (called either from writer_thread_ or under lifecycle_mutex_ when no thread).
    std::size_t MixAndWriteFrame(
        std::size_t frame_samples,
        bool write_silence_when_empty,
        bool allow_partial,
        bool& io_failed_out,
        std::string& error_out);
    void DrainRemainingFrames(bool& io_failed_out, std::string& error_out);
    LocalRecordingSnapshot FinalizeSink(bool had_prior_error, const std::string& prior_error);
    void NotifyStateCallback(const LocalRecordingSnapshot& snapshot);

    // Lock hierarchy:
    // 1. lifecycle_mutex_: Start / Pause / Resume / Stop / FlushPendingFrames / ~LocalMeetingRecorder.
    // 2. control_mutex_: state_, stop_requested_, file_path_, last_error_, state_callback_.
    // 3. queue_mutex_: source_queues_ (never held alongside control_mutex_).
    mutable std::mutex lifecycle_mutex_;
    mutable std::mutex control_mutex_;
    std::condition_variable control_cv_;
    mutable std::mutex queue_mutex_;

    std::atomic<bool> accepting_audio_{false};
    std::atomic<std::uint64_t> data_bytes_written_atomic_{0};
    std::atomic<std::uint64_t> dropped_samples_atomic_{0};

    LocalRecordingState state_ = LocalRecordingState::Idle;
    bool stop_requested_ = false;
    std::uint64_t next_writer_generation_ = 0;
    std::uint64_t active_writer_generation_ = 0;
    std::thread::id writer_thread_id_{};
    bool background_thread_enabled_ = true;
    int frame_ms_ = kDefaultFrameMs;
    std::size_t frame_samples_ = kDefaultFrameSamples;
    std::size_t max_source_queue_samples_ = static_cast<std::size_t>(kTargetSampleRate) * 2u / 5u;
    std::size_t max_remote_sources_ = 64;
    std::size_t stale_source_ticks_ = 300;
    std::size_t flush_interval_ticks_ = 100;
    std::size_t ticks_since_flush_ = 0;

    std::filesystem::path file_path_;
    std::string last_error_;
    bool header_written_ = false;
    StateCallback state_callback_;

    BufferedSource local_source_{PcmRingBuffer(0), 0, 0, true};
    bool local_source_active_ = false;
    std::unordered_map<std::string, BufferedSource, TransparentStringHash, std::equal_to<>> remote_queues_;
    std::shared_ptr<OutputSink> sink_;
    std::vector<std::int32_t> mix_accum_;
    std::vector<std::uint8_t> pcm_out_bytes_;
    std::thread writer_thread_;
};

} // namespace cohavora::media
