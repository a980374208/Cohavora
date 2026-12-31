// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/speech/offline_asr_engine.h"

#include "src/core/json/fast_json.h"
#include "src/rtc/audio_pcm_simd.h"

#include <openssl/rand.h>

#if !defined(COHAVORA_HAS_YYJSON)
#include <nlohmann/json.hpp>
#endif

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <string_view>
#include <type_traits>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#if defined(__OHOS__)
#include <qos/qos.h>
#elif defined(__APPLE__)
#include <pthread/qos.h>
#endif
#endif

namespace cohavora::speech {
namespace {

struct SystemVoskState {
    std::mutex mutex;
    bool vosk_loaded = false;
    bool sherpa_loaded = false;
    bool attempted = false;
    uint64_t search_dir_version = 1;
    uint64_t last_attempted_version = 0;
    std::string runtime_search_dir;
    VoskApiTable table;
    SherpaOnnxApiTable sherpa_table;
    bool sherpa_present = false;
#if defined(_WIN32)
    HMODULE lib_handle = nullptr;
    HMODULE sherpa_handle = nullptr;
#else
    void* lib_handle = nullptr;
    void* sherpa_handle = nullptr;
#endif
};

// Binary-compatible subset of upstream k2-fsa/sherpa-onnx c-api.h
// (SherpaOnnxOnlineRecognizerConfig through hr; v1.12+ ABI).
struct SherpaDynamicFeatureConfig {
    int32_t sample_rate = 16000;
    int32_t feature_dim = 80;
};

struct SherpaDynamicTransducerConfig {
    const char* encoder = nullptr;
    const char* decoder = nullptr;
    const char* joiner = nullptr;
};

struct SherpaDynamicParaformerConfig {
    const char* encoder = nullptr;
    const char* decoder = nullptr;
};

struct SherpaDynamicZipformer2CtcConfig {
    const char* model = nullptr;
};

struct SherpaDynamicNemoCtcConfig {
    const char* model = nullptr;
};

struct SherpaDynamicToneCtcConfig {
    const char* model = nullptr;
};

struct SherpaDynamicModelConfig {
    SherpaDynamicTransducerConfig transducer{};
    SherpaDynamicParaformerConfig paraformer{};
    SherpaDynamicZipformer2CtcConfig zipformer2_ctc{};
    const char* tokens = nullptr;
    int32_t num_threads = 2;
    const char* provider = "cpu";
    int32_t debug = 0;
    const char* model_type = "";
    const char* modeling_unit = "cjkchar";
    const char* bpe_vocab = "";
    const char* tokens_buf = nullptr;
    int32_t tokens_buf_size = 0;
    SherpaDynamicNemoCtcConfig nemo_ctc{};
    SherpaDynamicToneCtcConfig t_one_ctc{};
};

struct SherpaDynamicCtcFstConfig {
    const char* graph = nullptr;
    int32_t max_active = 3000;
};

struct SherpaDynamicHomophoneReplacerConfig {
    const char* dict_dir = nullptr;
    const char* lexicon = nullptr;
    const char* rule_fsts = nullptr;
};

struct SherpaDynamicRecognizerConfig {
    SherpaDynamicFeatureConfig feat_config{};
    SherpaDynamicModelConfig model_config{};
    const char* decoding_method = "greedy_search";
    int32_t max_active_paths = 4;
    int32_t enable_endpoint = 1;
    float rule1_min_trailing_silence = 2.4f;
    float rule2_min_trailing_silence = 1.2f;
    float rule3_min_utterance_length = 20.0f;
    const char* hotwords_file = "";
    float hotwords_score = 1.5f;
    SherpaDynamicCtcFstConfig ctc_fst_decoder_config{};
    const char* rule_fsts = "";
    const char* rule_fars = "";
    float blank_penalty = 0.0f;
    const char* hotwords_buf = nullptr;
    int32_t hotwords_buf_size = 0;
    SherpaDynamicHomophoneReplacerConfig hr{};
};

static_assert(std::is_standard_layout_v<SherpaDynamicModelConfig>);
static_assert(std::is_standard_layout_v<SherpaDynamicRecognizerConfig>);

#if defined(_WIN32)
std::filesystem::path Utf8ToPath(const char* utf8) {
    if (!utf8 || utf8[0] == '\0') {
        return {};
    }
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, nullptr, 0);
    if (needed <= 1) {
        return {};
    }
    std::wstring wide(static_cast<size_t>(needed - 1), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, wide.data(), needed) <= 0) {
        return {};
    }
    return std::filesystem::path(std::move(wide));
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const auto u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

HMODULE LoadSafeDllWin(const wchar_t* dll_name) {
    if (!dll_name || dll_name[0] == L'\0') {
        return nullptr;
    }
    std::vector<wchar_t> exe_buf(MAX_PATH, L'\0');
    DWORD len = 0;
    for (;;) {
        len = GetModuleFileNameW(nullptr, exe_buf.data(), static_cast<DWORD>(exe_buf.size()));
        if (len == 0) {
            break;
        }
        if (len < exe_buf.size() - 1) {
            break;
        }
        if (exe_buf.size() >= 32768) {
            len = 0;
            break;
        }
        exe_buf.resize(exe_buf.size() * 2, L'\0');
    }
    HMODULE lib = nullptr;
    if (len > 0) {
        const std::filesystem::path candidate =
            std::filesystem::path(std::wstring(exe_buf.data(), len)).parent_path() / dll_name;
        std::error_code ec;
        if (std::filesystem::is_regular_file(candidate, ec) && !ec) {
            // LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR requires a fully qualified path and blocks CWD/PATH hijacking.
            lib = LoadLibraryExW(
                candidate.c_str(),
                nullptr,
                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        }
    }
    if (!lib) {
        lib = LoadLibraryExW(dll_name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    }
    return lib;
}
#else
std::filesystem::path Utf8ToPath(const char* utf8) {
    if (!utf8 || utf8[0] == '\0') {
        return {};
    }
    return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(utf8)));
}

std::string PathToUtf8(const std::filesystem::path& path) {
    return path.string();
}
#endif

using SherpaRawCreateRecognizerFn = void* (*)(const SherpaDynamicRecognizerConfig*);
SherpaRawCreateRecognizerFn g_raw_sherpa_create_recognizer = nullptr;

void* CreateDynamicSherpaRecognizer(const char* model_path, const char* /*language*/) {
    if (!g_raw_sherpa_create_recognizer || !model_path || model_path[0] == '\0') {
        return nullptr;
    }
    const std::filesystem::path root = Utf8ToPath(model_path);
    if (root.empty()) {
        return nullptr;
    }
    const std::filesystem::path enc_path = root / "encoder.onnx";
    const std::filesystem::path dec_path = root / "decoder.onnx";
    const std::filesystem::path join_path = root / "joiner.onnx";
    const std::filesystem::path ctc_path = root / "model.onnx";
    const std::filesystem::path tok_path = root / "tokens.txt";
    std::error_code ec;
    if (!std::filesystem::exists(tok_path, ec) || ec) {
        return nullptr;
    }

    const std::string enc = PathToUtf8(enc_path);
    const std::string dec = PathToUtf8(dec_path);
    const std::string join = PathToUtf8(join_path);
    const std::string ctc = PathToUtf8(ctc_path);
    const std::string tok = PathToUtf8(tok_path);

    SherpaDynamicRecognizerConfig cfg{};
    cfg.model_config.tokens = tok.c_str();
    cfg.model_config.num_threads = 2;
    cfg.model_config.provider = "cpu";
    if (std::filesystem::exists(enc_path, ec) && !ec &&
        std::filesystem::exists(dec_path, ec) && !ec &&
        std::filesystem::exists(join_path, ec) && !ec) {
        cfg.model_config.transducer.encoder = enc.c_str();
        cfg.model_config.transducer.decoder = dec.c_str();
        cfg.model_config.transducer.joiner = join.c_str();
    } else if (std::filesystem::exists(ctc_path, ec) && !ec) {
        cfg.model_config.zipformer2_ctc.model = ctc.c_str();
    } else {
        return nullptr;
    }
    return g_raw_sherpa_create_recognizer(&cfg);
}

#if defined(_WIN32)
template <typename Fn>
Fn LoadProc(HMODULE lib, const char* name) {
    return reinterpret_cast<Fn>(GetProcAddress(lib, name));
}
#else
template <typename Fn>
Fn LoadProc(void* lib, const char* name) {
    return reinterpret_cast<Fn>(dlsym(lib, name));
}
#endif

SystemVoskState& GlobalSystemVoskState() {
    static SystemVoskState state;
    return state;
}

#if !defined(_WIN32)
std::vector<std::string> SplitRuntimeSearchDirs(const std::string& raw) {
    std::vector<std::string> dirs;
    size_t start = 0;
    while (start <= raw.size()) {
        const size_t sep = raw.find(':', start);
        const size_t end = (sep == std::string::npos) ? raw.size() : sep;
        if (end > start) {
            dirs.push_back(raw.substr(start, end - start));
        }
        if (sep == std::string::npos) {
            break;
        }
        start = sep + 1;
    }
    return dirs;
}

void* LoadPosixAsrLib(const std::string& search_dir, const char* lib_name) {
    for (const auto& dir_str : SplitRuntimeSearchDirs(search_dir)) {
        std::error_code ec;
        const auto dir = std::filesystem::weakly_canonical(std::filesystem::path(dir_str), ec);
        if (ec || !std::filesystem::is_directory(dir, ec)) {
            continue;
        }
        const auto candidate = dir / lib_name;
        if (!candidate.is_absolute() || !std::filesystem::is_regular_file(candidate, ec) || ec) {
            continue;
        }
        if (void* handle = dlopen(candidate.c_str(), RTLD_NOW | RTLD_LOCAL)) {
            return handle;
        }
    }
    return dlopen(lib_name, RTLD_NOW | RTLD_LOCAL);
}
#endif

struct SystemVoskSnapshot {
    VoskApiTable table;
    SherpaOnnxApiTable sherpa_table;
    bool sherpa_present = false;
};

SystemVoskSnapshot GetSystemVoskSnapshot() {
    auto& state = GlobalSystemVoskState();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.vosk_loaded && state.sherpa_loaded) {
        return SystemVoskSnapshot{state.table, state.sherpa_table, state.sherpa_present};
    }
    if (state.attempted && state.last_attempted_version == state.search_dir_version) {
        return SystemVoskSnapshot{state.table, state.sherpa_table, state.sherpa_present};
    }
    state.attempted = true;
    state.last_attempted_version = state.search_dir_version;

    if (!state.vosk_loaded) {
#if defined(_WIN32)
        state.lib_handle = LoadSafeDllWin(L"libvosk.dll");
        if (!state.lib_handle) {
            state.lib_handle = LoadSafeDllWin(L"vosk.dll");
        }
#elif defined(__APPLE__)
        state.lib_handle = LoadPosixAsrLib(state.runtime_search_dir, "libvosk.dylib");
#else
        state.lib_handle = LoadPosixAsrLib(state.runtime_search_dir, "libvosk.so");
#endif
        if (state.lib_handle) {
            state.table.model_new =
                LoadProc<void* (*)(const char*)>(state.lib_handle, "vosk_model_new");
            state.table.model_free =
                LoadProc<void (*)(void*)>(state.lib_handle, "vosk_model_free");
            state.table.recognizer_new =
                LoadProc<void* (*)(void*, float)>(state.lib_handle, "vosk_recognizer_new");
            state.table.recognizer_free =
                LoadProc<void (*)(void*)>(state.lib_handle, "vosk_recognizer_free");
            state.table.recognizer_accept_waveform_s =
                LoadProc<int (*)(void*, const int16_t*, int)>(
                    state.lib_handle, "vosk_recognizer_accept_waveform_s");
            state.table.recognizer_result =
                LoadProc<const char* (*)(void*)>(state.lib_handle, "vosk_recognizer_result");
            state.table.recognizer_partial_result =
                LoadProc<const char* (*)(void*)>(
                    state.lib_handle, "vosk_recognizer_partial_result");
            state.table.recognizer_final_result =
                LoadProc<const char* (*)(void*)>(
                    state.lib_handle, "vosk_recognizer_final_result");
            if (!state.table.IsComplete()) {
                state.table = VoskApiTable{};
#if defined(_WIN32)
                FreeLibrary(state.lib_handle);
#else
                dlclose(state.lib_handle);
#endif
                state.lib_handle = nullptr;
            } else {
                state.vosk_loaded = true;
            }
        }
    }
    if (!state.sherpa_loaded) {
#if defined(_WIN32)
        state.sherpa_handle = LoadSafeDllWin(L"sherpa-onnx-c-api.dll");
#elif defined(__APPLE__)
        state.sherpa_handle = LoadPosixAsrLib(state.runtime_search_dir, "libsherpa-onnx-c-api.dylib");
#else
        state.sherpa_handle = LoadPosixAsrLib(state.runtime_search_dir, "libsherpa-onnx-c-api.so");
#endif
        if (state.sherpa_handle) {
            g_raw_sherpa_create_recognizer =
                LoadProc<SherpaRawCreateRecognizerFn>(state.sherpa_handle, "SherpaOnnxCreateOnlineRecognizer");
            state.sherpa_table.create_recognizer = g_raw_sherpa_create_recognizer ? &CreateDynamicSherpaRecognizer : nullptr;
            state.sherpa_table.destroy_recognizer =
                LoadProc<void (*)(void*)>(state.sherpa_handle, "SherpaOnnxDestroyOnlineRecognizer");
            state.sherpa_table.create_stream =
                LoadProc<void* (*)(void*)>(state.sherpa_handle, "SherpaOnnxCreateOnlineStream");
            state.sherpa_table.destroy_stream =
                LoadProc<void (*)(void*)>(state.sherpa_handle, "SherpaOnnxDestroyOnlineStream");
            state.sherpa_table.accept_waveform =
                LoadProc<void (*)(void*, int32_t, const float*, int32_t)>(
                    state.sherpa_handle, "SherpaOnnxOnlineStreamAcceptWaveform");
            state.sherpa_table.is_ready =
                LoadProc<int32_t (*)(void*, void*)>(state.sherpa_handle, "SherpaOnnxIsOnlineStreamReady");
            state.sherpa_table.decode_stream =
                LoadProc<void (*)(void*, void*)>(state.sherpa_handle, "SherpaOnnxDecodeOnlineStream");
            state.sherpa_table.decode_multiple_streams =
                LoadProc<void (*)(void*, void**, int32_t)>(
                    state.sherpa_handle, "SherpaOnnxDecodeMultipleOnlineStreams");
            state.sherpa_table.get_result =
                LoadProc<const SherpaOnnxOnlineRecognizerResultView* (*)(void*, void*)>(
                    state.sherpa_handle, "SherpaOnnxGetOnlineStreamResult");
            state.sherpa_table.destroy_result =
                LoadProc<void (*)(const SherpaOnnxOnlineRecognizerResultView*)>(
                    state.sherpa_handle, "SherpaOnnxDestroyOnlineRecognizerResult");
            state.sherpa_table.is_endpoint =
                LoadProc<int32_t (*)(void*, void*)>(state.sherpa_handle, "SherpaOnnxOnlineStreamIsEndpoint");
            state.sherpa_table.reset =
                LoadProc<void (*)(void*, void*)>(state.sherpa_handle, "SherpaOnnxOnlineStreamReset");
            state.sherpa_present = state.sherpa_table.IsComplete();
            if (!state.sherpa_present) {
                g_raw_sherpa_create_recognizer = nullptr;
                state.sherpa_table = SherpaOnnxApiTable{};
#if defined(_WIN32)
                FreeLibrary(state.sherpa_handle);
#else
                dlclose(state.sherpa_handle);
#endif
                state.sherpa_handle = nullptr;
            } else {
                state.sherpa_loaded = true;
            }
        }
    }
    return SystemVoskSnapshot{state.table, state.sherpa_table, state.sherpa_present};
}

std::mutex& TestOverrideMutex() {
    static std::mutex m;
    return m;
}

const VoskApiTable*& TestOverrideSlot() {
    static const VoskApiTable* table = nullptr;
    return table;
}

const SherpaOnnxApiTable*& TestSherpaOverrideSlot() {
    static const SherpaOnnxApiTable* table = nullptr;
    return table;
}

class ThreadUtilityQosGuard {
public:
    ThreadUtilityQosGuard() {
#if defined(_WIN32)
        previous_priority_ = GetThreadPriority(GetCurrentThread());
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#elif defined(__OHOS__)
        OH_QoS_SetThreadQoS(QOS_UTILITY);
#elif defined(__APPLE__)
        pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#endif
    }

    ~ThreadUtilityQosGuard() {
#if defined(_WIN32)
        if (previous_priority_ != THREAD_PRIORITY_ERROR_RETURN) {
            SetThreadPriority(GetCurrentThread(), previous_priority_);
        }
#elif defined(__OHOS__)
        OH_QoS_ResetThreadQoS();
#endif
    }

    ThreadUtilityQosGuard(const ThreadUtilityQosGuard&) = delete;
    ThreadUtilityQosGuard& operator=(const ThreadUtilityQosGuard&) = delete;

private:
#if defined(_WIN32)
    int previous_priority_ = THREAD_PRIORITY_ERROR_RETURN;
#endif
};

std::string TrimUtf8(const std::string& raw) {
    size_t start = 0;
    while (start < raw.size() &&
           (raw[start] == ' ' || raw[start] == '\t' || raw[start] == '\r' || raw[start] == '\n')) {
        ++start;
    }
    size_t end = raw.size();
    while (end > start &&
           (raw[end - 1] == ' ' || raw[end - 1] == '\t' || raw[end - 1] == '\r' || raw[end - 1] == '\n')) {
        --end;
    }
    std::string trimmed = raw.substr(start, end - start);
    if (trimmed.size() > kOfflineAsrMaxCaptionChars) {
        trimmed.resize(kOfflineAsrMaxCaptionChars);
    }
    return trimmed;
}

std::string ExtractJsonField(const char* raw_json, const char* key) {
    if (!raw_json || raw_json[0] == '\0') {
        return {};
    }
#if defined(COHAVORA_HAS_YYJSON)
    auto doc = cohavora::json::ParseReadOnly(std::string_view(raw_json));
    yyjson_val* root = doc ? yyjson_doc_get_root(doc.get()) : nullptr;
    if (const auto sv = cohavora::json::GetStringView(root, key)) {
        return TrimUtf8(std::string(sv->data(), sv->size()));
    }
    return {};
#else
    try {
        auto j = nlohmann::json::parse(raw_json, nullptr, false);
        if (!j.is_discarded() && j.contains(key) && j[key].is_string()) {
            return TrimUtf8(j[key].get<std::string>());
        }
    } catch (...) {
    }
    return {};
#endif
}

using DecoderHandle = std::unique_ptr<void, void (*)(void*)>;

// A failed input does not own an empty pool slot. Keep a bounded retry history
// independent of which decoder the next speaker will reuse.
class DecoderFailures {
public:
    struct Entry {
        std::string speaker;
        std::string track;
        int32_t sample_rate = 0;
        std::chrono::steady_clock::time_point retry_after{};
    };

    Entry* Find(const std::string& speaker, const std::string& track, int32_t sample_rate) {
        for (auto& entry : entries_) {
            if (entry.sample_rate == sample_rate && entry.speaker == speaker && entry.track == track) {
                return &entry;
            }
        }
        return nullptr;
    }

    void Record(Entry* prior, std::string speaker, std::string track, int32_t sample_rate) {
        if (prior) {
            prior->retry_after = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
            return;
        }
        // The first failure permits an immediate retry on the next input frame.
        auto target = std::find_if(entries_.begin(), entries_.end(),
                                   [](const Entry& entry) { return entry.sample_rate == 0; });
        if (target == entries_.end()) {
            target = entries_.begin() + next_eviction_;
            next_eviction_ = (next_eviction_ + 1) % entries_.size();
        }
        *target = {std::move(speaker), std::move(track), sample_rate, {}};
    }

private:
    std::array<Entry, kOfflineAsrMaxRecognizerPool> entries_{};
    size_t next_eviction_ = 0;
};

struct DecoderSlot {
    bool active = false;
    std::string speaker;
    std::string track;
    DecoderHandle recognizer{nullptr, nullptr};
    int32_t rate = 16000;
    std::string segment_id;
    std::string previous_partial;
    bool has_partial_time = false;
    int64_t partial_at_ms = 0;
    uint64_t last_used_seq = 0;

    template <typename Create>
    bool EnsureDecoder(Create create, void (*destroy)(void*)) noexcept {
        if (recognizer) return true;
        try {
            recognizer = DecoderHandle(create(), destroy);
        } catch (...) {
            return false;
        }
        return bool(recognizer);
    }

    void Clear() {
        active = false;
        speaker.clear();
        track.clear();
        recognizer.reset();
        rate = 16000;
        segment_id.clear();
        previous_partial.clear();
        has_partial_time = false;
        partial_at_ms = 0;
        last_used_seq = 0;
    }
};

} // namespace

void SetOfflineAsrRuntimeSearchDir(const std::string& search_dir) {
    auto& state = GlobalSystemVoskState();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.runtime_search_dir != search_dir) {
        state.runtime_search_dir = search_dir;
        ++state.search_dir_version;
    }
}

OfflineAsrBackendInfo ProbeSystemOfflineAsrBackends() {
    OfflineAsrBackendInfo info;
    {
        std::lock_guard<std::mutex> lock(TestOverrideMutex());
        const bool has_test_vosk = TestOverrideSlot() && TestOverrideSlot()->IsComplete();
        const bool has_test_sherpa = TestSherpaOverrideSlot() && TestSherpaOverrideSlot()->IsComplete();
        if (has_test_vosk || has_test_sherpa) {
            info.vosk_available = has_test_vosk;
            info.sherpa_present = has_test_sherpa;
            return info;
        }
    }
    const auto snap = GetSystemVoskSnapshot();
    info.vosk_available = snap.table.IsComplete();
    info.sherpa_present = snap.sherpa_present;
    return info;
}

VoskApiTable GetSystemVoskApi() {
    return GetSystemVoskSnapshot().table;
}

SherpaOnnxApiTable GetSystemSherpaApi() {
    return GetSystemVoskSnapshot().sherpa_table;
}

VoskApiTable GetActiveVoskApi() {
    {
        std::lock_guard<std::mutex> lock(TestOverrideMutex());
        if (TestOverrideSlot() != nullptr) {
            return *TestOverrideSlot();
        }
    }
    return GetSystemVoskSnapshot().table;
}

SherpaOnnxApiTable GetActiveSherpaApi() {
    {
        std::lock_guard<std::mutex> lock(TestOverrideMutex());
        if (TestSherpaOverrideSlot() != nullptr) {
            return *TestSherpaOverrideSlot();
        }
    }
    return GetSystemVoskSnapshot().sherpa_table;
}

ScopedTestVoskApiOverride::ScopedTestVoskApiOverride(const VoskApiTable* table) {
    std::lock_guard<std::mutex> lock(TestOverrideMutex());
    previous_ = TestOverrideSlot();
    TestOverrideSlot() = table;
}

ScopedTestVoskApiOverride::~ScopedTestVoskApiOverride() {
    std::lock_guard<std::mutex> lock(TestOverrideMutex());
    TestOverrideSlot() = previous_;
}

ScopedTestSherpaApiOverride::ScopedTestSherpaApiOverride(const SherpaOnnxApiTable* table) {
    std::lock_guard<std::mutex> lock(TestOverrideMutex());
    previous_ = TestSherpaOverrideSlot();
    TestSherpaOverrideSlot() = table;
}

ScopedTestSherpaApiOverride::~ScopedTestSherpaApiOverride() {
    std::lock_guard<std::mutex> lock(TestOverrideMutex());
    TestSherpaOverrideSlot() = previous_;
}

OfflineAsrEngine::OfflineAsrEngine(OfflineAsrOptions options,
                                   OfflineAsrCaptionCallback on_caption,
                                   const VoskApiTable* custom_api)
    : options_(std::move(options)),
      custom_api_(custom_api),
      on_caption_(std::move(on_caption)) {
    if (options_.language.empty()) {
        options_.language = "zh";
    }
    if (options_.partial_throttle_ms < 0) {
        options_.partial_throttle_ms = kOfflineAsrDefaultPartialThrottleMs;
    }
}

OfflineAsrEngine::~OfflineAsrEngine() {
    Stop();
}

bool OfflineAsrEngine::Start() {
    if (started_.load(std::memory_order_acquire) ||
        stopped_.load(std::memory_order_acquire) ||
        options_.model_path.empty()) {
        return false;
    }

    const SherpaOnnxApiTable sherpa_api = custom_api_ ? SherpaOnnxApiTable{} : GetActiveSherpaApi();
    const VoskApiTable vosk_api = custom_api_ ? *custom_api_ : GetActiveVoskApi();

    bool use_sherpa = false;
    if (!custom_api_ && sherpa_api.IsComplete()) {
        std::lock_guard<std::mutex> lock(TestOverrideMutex());
        // Prefer Sherpa-ONNX C direct streaming engine unless a test explicitly installed only a Vosk mock.
        const bool explicit_vosk_only = (TestOverrideSlot() != nullptr) && (TestSherpaOverrideSlot() == nullptr);
        use_sherpa = !explicit_vosk_only;
    }

    if (!use_sherpa && !vosk_api.IsComplete()) {
        return false;
    }

    std::lock_guard<std::mutex> stop_lock(stop_mutex_);
    if (started_.load(std::memory_order_acquire) ||
        stopped_.load(std::memory_order_acquire) ||
        joining_) {
        return false;
    }
    try {
        // Captions can outlive this engine, including on remote transcript consumers.
        // Keep the prefix stable for partial/final pairs but unique across restarts.
        std::array<unsigned char, 16> nonce{};
        if (RAND_bytes(nonce.data(), static_cast<int>(nonce.size())) != 1) {
            return false;
        }
        constexpr char hex[] = "0123456789abcdef";
        segment_prefix_ = "asr_";
        for (const auto byte : nonce) {
            segment_prefix_ += hex[byte >> 4];
            segment_prefix_ += hex[byte & 0x0f];
        }
        segment_prefix_ += '_';
        started_.store(true, std::memory_order_release);
        worker_ = std::thread([this, use_sherpa, sherpa_api, vosk_api] {
            try {
                if (use_sherpa) RunSherpaWorker(sherpa_api);
                else RunWorker(vosk_api);
            } catch (...) {
                ReportReadiness(false);
            }
        });
    } catch (...) {
        started_.store(false, std::memory_order_release);
        return false;
    }
    return true;
}

bool OfflineAsrEngine::WaitUntilReady() {
    std::unique_lock<std::mutex> lock(queue_mutex_);
    if (!started_.load(std::memory_order_acquire)) {
        return false;
    }
    queue_cv_.wait(lock, [this] {
        return ready_ || stopped_.load(std::memory_order_acquire);
    });
    return ready_ && !stopped_.load(std::memory_order_acquire);
}

void OfflineAsrEngine::ReportReadiness(bool success) {
    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        ready_ = success;
        if (!success) {
            stopped_.store(true, std::memory_order_release);
        }
    }
    queue_cv_.notify_all();
}

bool OfflineAsrEngine::OfferFrame(std::string speaker,
                                  std::string track,
                                  const int16_t* samples,
                                  size_t sample_count,
                                  int32_t sample_rate,
                                  int32_t channels) {
    if (!started_.load(std::memory_order_acquire) ||
        stopped_.load(std::memory_order_acquire) ||
        !samples || sample_count == 0 ||
        sample_count > kOfflineAsrMaxInputSamples ||
        channels < 1 || channels > 2 ||
        sample_rate < 8000 || sample_rate > 48000) {
        return false;
    }
    std::lock_guard<std::mutex> lock(queue_mutex_);
    if (stopped_.load(std::memory_order_relaxed) ||
        queue_.size() >= kOfflineAsrMaxQueuedFrames) {
        return false;
    }
    PcmFrame frame;
    frame.speaker = std::move(speaker);
    frame.track = std::move(track);
    frame.pcm.assign(samples, samples + sample_count);
    frame.sample_rate = sample_rate;
    frame.channels = channels;
    queue_.push_back(std::move(frame));
    queue_cv_.notify_one();
    return true;
}

void OfflineAsrEngine::Stop() {
    std::thread to_join;
    bool owns_join = false;
    bool should_cleanup = false;
    {
        std::unique_lock<std::mutex> stop_lock(stop_mutex_);
        {
            std::lock_guard<std::mutex> ql(queue_mutex_);
            stopped_.store(true, std::memory_order_release);
        }
        queue_cv_.notify_all();
        if (worker_.joinable()) {
            if (worker_.get_id() == std::this_thread::get_id()) {
                // Self-stop from inside caption callback: never join self and NEVER detach
                // because worker captures `this`; leave joinable for external Stop()/dtor.
                return;
            }
            to_join = std::move(worker_);
            joining_ = true;
            joining_thread_id_ = to_join.get_id();
            owns_join = true;
            should_cleanup = true;
        } else if (joining_) {
            if (joining_thread_id_ == std::this_thread::get_id()) {
                // Worker re-entered Stop() while another thread is joining it.
                return;
            }
            stop_cv_.wait(stop_lock, [this] { return !joining_; });
            return;
        } else {
            should_cleanup = true;
        }
    }
    if (to_join.joinable()) {
        to_join.join();
    }
    if (should_cleanup) {
        {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            // Release deque backing blocks cleanly after stopping.
            std::deque<PcmFrame>{}.swap(queue_);
        }
        {
            std::lock_guard<std::mutex> cb_lock(callback_mutex_);
            on_caption_ = nullptr;
        }
    }
    if (owns_join) {
        {
            std::lock_guard<std::mutex> stop_lock(stop_mutex_);
            joining_ = false;
            joining_thread_id_ = std::thread::id{};
        }
        stop_cv_.notify_all();
    }
}

std::string OfflineAsrEngine::NextSegmentId() {
    return segment_prefix_ + std::to_string(++segment_seq_);
}

void OfflineAsrEngine::EmitCaption(const std::string& speaker,
                                   const std::string& track,
                                   const std::string& segment_id,
                                   const std::string& text,
                                   bool is_final) {
    if (stopped_.load(std::memory_order_acquire) || text.empty()) {
        return;
    }
    OfflineAsrCaptionCallback cb;
    {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        if (stopped_.load(std::memory_order_relaxed)) {
            return;
        }
        cb = on_caption_;
    }
    if (!cb) {
        return;
    }
    OfflineAsrCaption caption;
    caption.speaker = speaker;
    caption.track = track;
    caption.segment_id = segment_id;
    caption.text = text;
    caption.language = options_.language;
    caption.is_final = is_final;
    cb(caption);
}

void OfflineAsrEngine::RunWorker(VoskApiTable api) {
    ThreadUtilityQosGuard qos_guard;
    const DecoderHandle model(api.model_new(options_.model_path.c_str()), api.model_free);
    if (!model || stopped_.load(std::memory_order_acquire)) {
        ReportReadiness(false);
        return;
    }

    // Fixed-capacity 8-slot LRU recognizer pool (zero linked-list or map node heap churn).
    std::array<DecoderSlot, kOfflineAsrMaxRecognizerPool> slots{};
    DecoderFailures failures;
    uint64_t lru_use_seq = 0;

    // Reserve no speaker identity. The first frame can reuse this 16 kHz decoder
    // or replace it at its actual input rate, just like a later rate change.
    slots.front().recognizer = DecoderHandle(
        api.recognizer_new(model.get(), static_cast<float>(slots.front().rate)), api.recognizer_free);
    ReportReadiness(bool(slots.front().recognizer));
    if (!slots.front().recognizer) return;

    while (!stopped_.load(std::memory_order_acquire)) {
        PcmFrame frame;
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            queue_cv_.wait_for(lock, std::chrono::milliseconds(200), [&]() {
                return stopped_.load(std::memory_order_relaxed) || !queue_.empty();
            });
            if (stopped_.load(std::memory_order_acquire)) {
                break;
            }
            if (queue_.empty()) {
                continue;
            }
            frame = std::move(queue_.front());
            queue_.pop_front();
        }

        std::vector<int16_t> mono;
        if (frame.channels == 1) {
            mono = std::move(frame.pcm);
        } else {
            const size_t n = frame.pcm.size() / 2;
            mono.resize(n);
            for (size_t i = 0; i < n; ++i) {
                const int32_t mixed = static_cast<int32_t>(frame.pcm[2 * i]) +
                                      static_cast<int32_t>(frame.pcm[2 * i + 1]);
                mono[i] = static_cast<int16_t>(mixed / 2);
            }
        }
        if (mono.empty()) {
            continue;
        }

        const int32_t target_rate = std::max<int32_t>(16000, frame.sample_rate);
        std::vector<int16_t> resampled;
        const int16_t* feed_ptr = mono.data();
        size_t feed_len = mono.size();
        if (frame.sample_rate < 16000) {
            const size_t out_len =
                (mono.size() * 16000u) / static_cast<size_t>(frame.sample_rate);
            if (out_len == 0) {
                continue;
            }
            resampled.resize(out_len);
            for (size_t idx = 0; idx < out_len; ++idx) {
                const size_t pos = idx * static_cast<size_t>(frame.sample_rate);
                const size_t left = std::min(pos / 16000u, mono.size() - 1);
                const size_t frac = pos % 16000u;
                const size_t right = std::min(left + 1, mono.size() - 1);
                const int32_t val =
                    (static_cast<int32_t>(mono[left]) * static_cast<int32_t>(16000u - frac) +
                     static_cast<int32_t>(mono[right]) * static_cast<int32_t>(frac)) /
                    16000;
                resampled[idx] = static_cast<int16_t>(val);
            }
            feed_ptr = resampled.data();
            feed_len = resampled.size();
        }

        size_t slot_idx = kOfflineAsrMaxRecognizerPool;
        DecoderSlot* rate_change = nullptr;
        for (size_t i = 0; i < slots.size(); ++i) {
            if (slots[i].active &&
                slots[i].speaker == frame.speaker &&
                slots[i].track == frame.track) {
                if (slots[i].rate != target_rate) {
                    rate_change = &slots[i];
                } else {
                    slot_idx = i;
                }
                break;
            }
        }

        if (slot_idx == kOfflineAsrMaxRecognizerPool) {
            auto* prior = failures.Find(frame.speaker, frame.track, frame.sample_rate);
            if (prior && std::chrono::steady_clock::now() < prior->retry_after) continue;
            if (rate_change) rate_change->Clear();
            size_t free_idx = kOfflineAsrMaxRecognizerPool;
            size_t oldest_idx = 0;
            uint64_t oldest_seq = (std::numeric_limits<uint64_t>::max)();
            for (size_t i = 0; i < slots.size(); ++i) {
                if (!slots[i].active) {
                    free_idx = i;
                    break;
                }
                if (slots[i].last_used_seq < oldest_seq) {
                    oldest_seq = slots[i].last_used_seq;
                    oldest_idx = i;
                }
            }
            if (free_idx != kOfflineAsrMaxRecognizerPool) {
                slot_idx = free_idx;
            } else {
                slot_idx = oldest_idx;
                slots[slot_idx].Clear();
            }

            auto& slot = slots[slot_idx];
            if (slot.recognizer && slot.rate != target_rate) slot.Clear();
            if (!slot.EnsureDecoder([&] {
                    return api.recognizer_new(model.get(), static_cast<float>(target_rate));
                }, api.recognizer_free)) {
                failures.Record(prior, std::move(frame.speaker), std::move(frame.track), frame.sample_rate);
                continue;
            }
            if (prior) *prior = {};
            slots[slot_idx].active = true;
            slots[slot_idx].speaker = std::move(frame.speaker);
            slots[slot_idx].track = std::move(frame.track);
            slots[slot_idx].rate = target_rate;
            slots[slot_idx].segment_id = NextSegmentId();
            slots[slot_idx].previous_partial.clear();
            slots[slot_idx].has_partial_time = false;
            slots[slot_idx].partial_at_ms = 0;
        }

        DecoderSlot& active = slots[slot_idx];
        active.last_used_seq = ++lru_use_seq;

        const int accepted = api.recognizer_accept_waveform_s(
            active.recognizer.get(), feed_ptr, static_cast<int>(feed_len));
        const bool is_final = accepted != 0;
        const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now().time_since_epoch())
                                   .count();
        if (!is_final && active.has_partial_time &&
            (now_ms - active.partial_at_ms) < options_.partial_throttle_ms) {
            continue;
        }
        active.has_partial_time = true;
        active.partial_at_ms = now_ms;

        const char* raw_json = is_final
            ? api.recognizer_result(active.recognizer.get())
            : api.recognizer_partial_result(active.recognizer.get());
        const std::string text = ExtractJsonField(raw_json, is_final ? "text" : "partial");
        if (!text.empty() && (is_final || text != active.previous_partial)) {
            EmitCaption(active.speaker, active.track, active.segment_id, text, is_final);
        }
        if (is_final) {
            active.previous_partial.clear();
            active.segment_id = NextSegmentId();
            active.has_partial_time = false;
        } else {
            active.previous_partial = text;
        }
    }

}

void OfflineAsrEngine::RunSherpaWorker(SherpaOnnxApiTable api) {
    ThreadUtilityQosGuard qos_guard;
    const DecoderHandle owner(api.create_recognizer(options_.model_path.c_str(), options_.language.c_str()),
                              api.destroy_recognizer);
    void* recognizer = owner.get();
    if (!recognizer || stopped_.load(std::memory_order_acquire)) {
        ReportReadiness(false);
        return;
    }

    std::array<DecoderSlot, kOfflineAsrMaxRecognizerPool> slots{};
    DecoderFailures failures;
    uint64_t lru_use_seq = 0;
    std::vector<int16_t> mono_scratch;
    std::vector<int16_t> resampled_scratch;
    std::vector<float> float_scratch;
    mono_scratch.reserve(kOfflineAsrMaxInputSamples);
    float_scratch.reserve(kOfflineAsrMaxInputSamples);
    std::vector<PcmFrame> drained_frames;
    drained_frames.reserve(16);

    slots.front().recognizer = DecoderHandle(api.create_stream(recognizer), api.destroy_stream);
    ReportReadiness(bool(slots.front().recognizer));
    if (!slots.front().recognizer) return;

    while (!stopped_.load(std::memory_order_acquire)) {
        drained_frames.clear();
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            queue_cv_.wait_for(lock, std::chrono::milliseconds(20), [&]() {
                return stopped_.load(std::memory_order_relaxed) || !queue_.empty();
            });
            if (stopped_.load(std::memory_order_acquire)) {
                break;
            }
            while (!queue_.empty() && drained_frames.size() < 16) {
                drained_frames.push_back(std::move(queue_.front()));
                queue_.pop_front();
            }
        }
        if (drained_frames.empty()) {
            continue;
        }

        // Feed waveforms into per-speaker LRU stream slots.
        for (auto& frame : drained_frames) {
            const int16_t* mono_ptr = nullptr;
            size_t mono_len = 0;
            if (frame.channels == 1) {
                mono_ptr = frame.pcm.data();
                mono_len = frame.pcm.size();
            } else {
                const size_t n = frame.pcm.size() / 2;
                mono_scratch.resize(n);
                for (size_t i = 0; i < n; ++i) {
                    const int32_t mixed = static_cast<int32_t>(frame.pcm[2 * i]) +
                                          static_cast<int32_t>(frame.pcm[2 * i + 1]);
                    mono_scratch[i] = static_cast<int16_t>(mixed / 2);
                }
                mono_ptr = mono_scratch.data();
                mono_len = n;
            }
            if (!mono_ptr || mono_len == 0) {
                continue;
            }

            const int32_t target_rate = std::max<int32_t>(16000, frame.sample_rate);
            const int16_t* feed_ptr = mono_ptr;
            size_t feed_len = mono_len;
            if (frame.sample_rate < 16000) {
                const size_t out_len =
                    (mono_len * 16000u) / static_cast<size_t>(frame.sample_rate);
                if (out_len == 0) continue;
                resampled_scratch.resize(out_len);
                for (size_t idx = 0; idx < out_len; ++idx) {
                    const size_t pos = idx * static_cast<size_t>(frame.sample_rate);
                    const size_t left = std::min(pos / 16000u, mono_len - 1);
                    const size_t frac = pos % 16000u;
                    const size_t right = std::min(left + 1, mono_len - 1);
                    const int32_t val =
                        (static_cast<int32_t>(mono_ptr[left]) * static_cast<int32_t>(16000u - frac) +
                         static_cast<int32_t>(mono_ptr[right]) * static_cast<int32_t>(frac)) /
                        16000;
                    resampled_scratch[idx] = static_cast<int16_t>(val);
                }
                feed_ptr = resampled_scratch.data();
                feed_len = resampled_scratch.size();
            }

            size_t slot_idx = kOfflineAsrMaxRecognizerPool;
            for (size_t i = 0; i < slots.size(); ++i) {
                if (slots[i].active &&
                    slots[i].speaker == frame.speaker &&
                    slots[i].track == frame.track) {
                    slot_idx = i;
                    break;
                }
            }
            if (slot_idx == kOfflineAsrMaxRecognizerPool) {
                auto* prior = failures.Find(frame.speaker, frame.track, frame.sample_rate);
                if (prior && std::chrono::steady_clock::now() < prior->retry_after) continue;
                size_t free_idx = kOfflineAsrMaxRecognizerPool;
                size_t oldest_idx = 0;
                uint64_t oldest_seq = (std::numeric_limits<uint64_t>::max)();
                for (size_t i = 0; i < slots.size(); ++i) {
                    if (!slots[i].active) {
                        free_idx = i;
                        break;
                    }
                    if (slots[i].last_used_seq < oldest_seq) {
                        oldest_seq = slots[i].last_used_seq;
                        oldest_idx = i;
                    }
                }
                if (free_idx != kOfflineAsrMaxRecognizerPool) {
                    slot_idx = free_idx;
                } else {
                    slot_idx = oldest_idx;
                    slots[slot_idx].Clear();
                }

                if (!slots[slot_idx].EnsureDecoder([&] {
                        return api.create_stream(recognizer);
                    }, api.destroy_stream)) {
                    failures.Record(prior, std::move(frame.speaker), std::move(frame.track), frame.sample_rate);
                    continue;
                }
                if (prior) *prior = {};
                slots[slot_idx].active = true;
                slots[slot_idx].speaker = std::move(frame.speaker);
                slots[slot_idx].track = std::move(frame.track);
                slots[slot_idx].rate = target_rate;
                slots[slot_idx].segment_id = NextSegmentId();
                slots[slot_idx].previous_partial.clear();
                slots[slot_idx].has_partial_time = false;
                slots[slot_idx].partial_at_ms = 0;
            }

            slots[slot_idx].last_used_seq = ++lru_use_seq;
            float_scratch.resize(feed_len);
            cohavora::simd::S16ToFloatNormalized(feed_ptr, float_scratch.data(), feed_len);
            api.accept_waveform(
                slots[slot_idx].recognizer.get(),
                target_rate,
                float_scratch.data(),
                static_cast<int32_t>(feed_len));
        }

        // Multi-speaker batched decoding (Batch = 1..4 streams per pass, zero JSON parsing).
        std::array<bool, kOfflineAsrMaxRecognizerPool> decoded_mask{};
        for (int pass = 0; pass < 8; ++pass) {
            void* batch_streams[kOfflineAsrSherpaMaxBatch]{};
            size_t batch_slot_indices[kOfflineAsrSherpaMaxBatch]{};
            int32_t batch_count = 0;
            for (size_t i = 0; i < slots.size() && batch_count < static_cast<int32_t>(kOfflineAsrSherpaMaxBatch); ++i) {
                if (slots[i].active && slots[i].recognizer &&
                    api.is_ready(recognizer, slots[i].recognizer.get()) != 0) {
                    batch_streams[batch_count] = slots[i].recognizer.get();
                    batch_slot_indices[batch_count] = i;
                    ++batch_count;
                }
            }
            if (batch_count == 0) {
                break;
            }
            if (api.decode_multiple_streams) {
                api.decode_multiple_streams(recognizer, batch_streams, batch_count);
            } else {
                for (int32_t b = 0; b < batch_count; ++b) {
                    api.decode_stream(recognizer, batch_streams[b]);
                }
            }
            for (int32_t b = 0; b < batch_count; ++b) {
                decoded_mask[batch_slot_indices[b]] = true;
            }
        }

        const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now().time_since_epoch())
                                   .count();
        for (size_t i = 0; i < slots.size(); ++i) {
            if (!decoded_mask[i] || !slots[i].active || !slots[i].recognizer) {
                continue;
            }
            auto& active = slots[i];
            const bool is_final = api.is_endpoint(recognizer, active.recognizer.get()) != 0;
            if (!is_final && active.has_partial_time &&
                (now_ms - active.partial_at_ms) < options_.partial_throttle_ms) {
                continue;
            }
            active.has_partial_time = true;
            active.partial_at_ms = now_ms;

            const SherpaOnnxOnlineRecognizerResultView* res =
                api.get_result(recognizer, active.recognizer.get());
            std::string text;
            if (res && res->text) {
                text = TrimUtf8(std::string(res->text));
            }
            if (res) {
                api.destroy_result(res);
            }
            if (!text.empty() && (is_final || text != active.previous_partial)) {
                EmitCaption(active.speaker, active.track, active.segment_id, text, is_final);
            }
            if (is_final) {
                api.reset(recognizer, active.recognizer.get());
                active.previous_partial.clear();
                active.segment_id = NextSegmentId();
                active.has_partial_time = false;
            } else {
                active.previous_partial = text;
            }
        }
    }

}

} // namespace cohavora::speech
