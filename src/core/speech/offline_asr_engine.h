// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace cohavora::speech {

inline constexpr size_t kOfflineAsrMaxQueuedFrames = 48;
inline constexpr size_t kOfflineAsrMaxRecognizerPool = 8;
inline constexpr size_t kOfflineAsrSherpaMaxBatch = 4;
inline constexpr int64_t kOfflineAsrDefaultPartialThrottleMs = 350;
inline constexpr size_t kOfflineAsrMaxCaptionChars = 1024;
inline constexpr size_t kOfflineAsrMaxInputSamples = 8192;

// Direct C-struct result view compatible with upstream SherpaOnnxOnlineRecognizerResult
// (zero JSON parsing on the streaming ASR hot path).
struct SherpaOnnxOnlineRecognizerResultView {
    const char* text = nullptr;
    const char* tokens = nullptr;
    const char* const* tokens_arr = nullptr;
    float* timestamps = nullptr;
    int32_t count = 0;
    const char* json = nullptr;
};

// Dynamic Sherpa-ONNX C API bindings loaded from sherpa-onnx-c-api or injected by tests.
struct SherpaOnnxApiTable {
    void* (*create_recognizer)(const char* model_path, const char* language) = nullptr;
    void (*destroy_recognizer)(void* recognizer) = nullptr;
    void* (*create_stream)(void* recognizer) = nullptr;
    void (*destroy_stream)(void* stream) = nullptr;
    void (*accept_waveform)(void* stream, int32_t sample_rate, const float* samples, int32_t n) = nullptr;
    int32_t (*is_ready)(void* recognizer, void* stream) = nullptr;
    void (*decode_stream)(void* recognizer, void* stream) = nullptr;
    void (*decode_multiple_streams)(void* recognizer, void** streams, int32_t n) = nullptr;
    const SherpaOnnxOnlineRecognizerResultView* (*get_result)(void* recognizer, void* stream) = nullptr;
    void (*destroy_result)(const SherpaOnnxOnlineRecognizerResultView* result) = nullptr;
    int32_t (*is_endpoint)(void* recognizer, void* stream) = nullptr;
    void (*reset)(void* recognizer, void* stream) = nullptr;

    [[nodiscard]] bool IsComplete() const noexcept {
        return create_recognizer && destroy_recognizer && create_stream && destroy_stream &&
               accept_waveform && is_ready && (decode_multiple_streams || decode_stream) &&
               get_result && destroy_result && is_endpoint && reset;
    }
};

// Dynamic Vosk C ABI bindings loaded at runtime when libvosk is present, or
// supplied by callers/tests via VoskApiTable.
struct VoskApiTable {
    void* (*model_new)(const char* model_path) = nullptr;
    void (*model_free)(void* model) = nullptr;
    void* (*recognizer_new)(void* model, float sample_rate) = nullptr;
    void (*recognizer_free)(void* recognizer) = nullptr;
    int (*recognizer_accept_waveform_s)(void* recognizer, const int16_t* data, int length) = nullptr;
    const char* (*recognizer_result)(void* recognizer) = nullptr;
    const char* (*recognizer_partial_result)(void* recognizer) = nullptr;
    const char* (*recognizer_final_result)(void* recognizer) = nullptr;

    [[nodiscard]] bool IsComplete() const noexcept {
        return model_new && model_free && recognizer_new && recognizer_free &&
               recognizer_accept_waveform_s && recognizer_result &&
               recognizer_partial_result;
    }
};

struct OfflineAsrBackendInfo {
    bool vosk_available = false;
    bool sherpa_present = false;
};

struct OfflineAsrCaption {
    std::string speaker;
    std::string track;
    std::string segment_id;
    std::string text;
    std::string language;
    bool is_final = false;
};

struct OfflineAsrOptions {
    std::string model_path;
    std::string language = "zh";
    int64_t partial_throttle_ms = kOfflineAsrDefaultPartialThrottleMs;
};

using OfflineAsrCaptionCallback = std::function<void(const OfflineAsrCaption&)>;

// Probes process-wide dynamic Vosk / Sherpa-ONNX C API libraries.
// Sets an optional extra search directory (':' separated on POSIX, ';' on Windows)
// used when probing unloaded backends on subsequent calls.
void SetOfflineAsrRuntimeSearchDir(const std::string& search_dir);
OfflineAsrBackendInfo ProbeSystemOfflineAsrBackends();
VoskApiTable GetSystemVoskApi();
SherpaOnnxApiTable GetSystemSherpaApi();

// Returns a snapshot of the active Vosk / Sherpa-ONNX API table (test override if active, otherwise system).
VoskApiTable GetActiveVoskApi();
SherpaOnnxApiTable GetActiveSherpaApi();

// RAII override for unit tests to inject a deterministic in-memory VoskApiTable
// without loading an external dynamic library.
class ScopedTestVoskApiOverride {
public:
    explicit ScopedTestVoskApiOverride(const VoskApiTable* table);
    ~ScopedTestVoskApiOverride();

    ScopedTestVoskApiOverride(const ScopedTestVoskApiOverride&) = delete;
    ScopedTestVoskApiOverride& operator=(const ScopedTestVoskApiOverride&) = delete;

private:
    const VoskApiTable* previous_ = nullptr;
};

// RAII override for unit tests to inject a deterministic in-memory SherpaOnnxApiTable
// (streaming multi-speaker Batch=1..4 direct C-struct decoding, zero JSON parsing).
class ScopedTestSherpaApiOverride {
public:
    explicit ScopedTestSherpaApiOverride(const SherpaOnnxApiTable* table);
    ~ScopedTestSherpaApiOverride();

    ScopedTestSherpaApiOverride(const ScopedTestSherpaApiOverride&) = delete;
    ScopedTestSherpaApiOverride& operator=(const ScopedTestSherpaApiOverride&) = delete;

private:
    const SherpaOnnxApiTable* previous_ = nullptr;
};

class OfflineAsrEngine {
public:
    OfflineAsrEngine(OfflineAsrOptions options,
                     OfflineAsrCaptionCallback on_caption,
                     const VoskApiTable* custom_api = nullptr);
    ~OfflineAsrEngine();

    OfflineAsrEngine(const OfflineAsrEngine&) = delete;
    OfflineAsrEngine& operator=(const OfflineAsrEngine&) = delete;

    bool Start();
    // Background callers wait for both the model and the first decoder, before offering PCM.
    bool WaitUntilReady();
    bool OfferFrame(std::string speaker,
                    std::string track,
                    const int16_t* samples,
                    size_t sample_count,
                    int32_t sample_rate,
                    int32_t channels);
    void Stop();

private:
    struct PcmFrame {
        std::string speaker;
        std::string track;
        std::vector<int16_t> pcm;
        int32_t sample_rate = 16000;
        int32_t channels = 1;
    };

    std::string NextSegmentId();
    void ReportReadiness(bool success);
    void EmitCaption(const std::string& speaker,
                     const std::string& track,
                     const std::string& segment_id,
                     const std::string& text,
                     bool is_final);
    void RunWorker(VoskApiTable api);
    void RunSherpaWorker(SherpaOnnxApiTable api);

    OfflineAsrOptions options_;
    const VoskApiTable* custom_api_ = nullptr;
    std::mutex callback_mutex_;
    OfflineAsrCaptionCallback on_caption_;
    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    bool ready_ = false; // Protected by queue_mutex_.
    std::deque<PcmFrame> queue_;
    std::mutex stop_mutex_;
    std::condition_variable stop_cv_;
    bool joining_ = false;
    std::thread::id joining_thread_id_{};
    std::thread worker_;
    std::atomic<bool> started_{false};
    std::atomic<bool> stopped_{false};
    std::string segment_prefix_;
    uint64_t segment_seq_ = 0; // Only the selected decoder worker issues segment IDs.
};

} // namespace cohavora::speech
