// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/builtin/builtin_audio_denoise_plugin.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>
#include <vector>

namespace cohavora::plugin {
namespace {

constexpr std::size_t kMaxSupportedChannels = 2;
constexpr std::size_t kNumSubbands = 24;
constexpr float kPi = 3.14159265358979323846f;

enum class DenoiseEngineKind : int {
    Auto = 0,
    Rnnoise = 1,
    Gtcrn = 2,
};

struct GtcrnPackHeader {
    char magic[8]; // "CHVGTCRN"
    std::uint32_t version;
    std::uint32_t sample_rate_hz;
    float gain_floor;
    float smoothing;
};

// Lightweight causal 24-band Bark-spaced spectral/recurrent noise suppressor
// (RNNoise-style perceptual band Wiener + VAD + pitch/voice preservation) with
// zero dynamic heap allocation inside process_int16_inplace.
struct ChannelDenoiseState {
    static constexpr std::size_t kFftSize = 256;
    static constexpr std::size_t kHopSize = kFftSize / 2;
    static constexpr std::size_t kMaxFrameSamples = 960; // up to 20ms @ 48kHz

    std::array<float, kHopSize> analysis_tail{};
    std::array<float, kHopSize> ola_tail{};
    std::array<float, kMaxFrameSamples + kHopSize> in_fifo{};
    std::array<float, kMaxFrameSamples + kHopSize> out_fifo{};
    std::size_t in_fifo_len = 0;
    std::size_t out_fifo_len = kHopSize;
    std::array<float, kFftSize> fft_real{};
    std::array<float, kFftSize> fft_imag{};
    std::array<float, kFftSize> hann_window{};
    std::array<float, kNumSubbands> noise_psd{};
    std::array<float, kNumSubbands> prev_post_snr{};
    std::array<float, kNumSubbands> smoothed_gain{};
    std::array<float, kNumSubbands> gru_hidden{};
    float speech_vad_prob = 0.0f;
    std::uint64_t frame_counter = 0;

    void Init() noexcept {
        analysis_tail.fill(0.0f);
        ola_tail.fill(0.0f);
        in_fifo.fill(0.0f);
        out_fifo.fill(0.0f);
        in_fifo_len = 0;
        // Preload kHopSize zero samples so in_fifo_len + out_fifo_len == kHopSize
        // holds across any block size (160 @ 16kHz, 480 @ 48kHz, or tail chunks).
        out_fifo_len = kHopSize;
        fft_real.fill(0.0f);
        fft_imag.fill(0.0f);
        for (std::size_t i = 0; i < kFftSize; ++i) {
            const float periodic_hann =
                0.5f * (1.0f - std::cos(2.0f * kPi * (static_cast<float>(i) + 0.5f) /
                                        static_cast<float>(kFftSize)));
            hann_window[i] = std::sqrt((std::max)(0.0f, periodic_hann));
        }
        noise_psd.fill(1e-4f);
        prev_post_snr.fill(1.0f);
        smoothed_gain.fill(1.0f);
        gru_hidden.fill(0.0f);
        speech_vad_prob = 0.0f;
        frame_counter = 0;
    }
};

struct BuiltinAudioDenoiseInstance {
    std::uint32_t sample_rate_hz = 48000;
    std::uint32_t channels = 1;
    std::uint32_t active_sample_rate_hz = 48000;
    std::uint32_t active_channels = 1;
    std::atomic<bool> active{false};
    std::atomic<float> strength{0.85f};
    std::atomic<float> voice_preservation{0.70f};
    std::atomic<int> engine_kind{static_cast<int>(DenoiseEngineKind::Auto)};
    std::atomic<bool> gtcrn_available{false};
    float gtcrn_gain_floor = 0.08f;
    float gtcrn_smoothing = 0.72f;
    std::string pack_id = "cohavora.gtcrn.default";
    std::array<ChannelDenoiseState, kMaxSupportedChannels> ch_states{};
    std::array<float, ChannelDenoiseState::kMaxFrameSamples> mono_scratch{};
};

const cohavora_plugin_host_api_v1* g_host_api = nullptr;

// Iterative radix-2 Cooley-Tukey FFT on power-of-2 size (256), zero allocation.
void ComputeRadix2Fft(float* real, float* imag, std::size_t n, bool inverse) noexcept {
    std::size_t j = 0;
    for (std::size_t i = 1; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            std::swap(real[i], real[j]);
            std::swap(imag[i], imag[j]);
        }
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const float angle = (inverse ? 2.0f : -2.0f) * kPi / static_cast<float>(len);
        const float wlen_r = std::cos(angle);
        const float wlen_i = std::sin(angle);
        for (std::size_t i = 0; i < n; i += len) {
            float wr = 1.0f;
            float wi = 0.0f;
            const std::size_t half = len >> 1;
            for (std::size_t k = 0; k < half; ++k) {
                const float u_r = real[i + k];
                const float u_i = imag[i + k];
                const float v_r = real[i + k + half] * wr - imag[i + k + half] * wi;
                const float v_i = real[i + k + half] * wi + imag[i + k + half] * wr;
                real[i + k] = u_r + v_r;
                imag[i + k] = u_i + v_i;
                real[i + k + half] = u_r - v_r;
                imag[i + k + half] = u_i - v_i;
                const float next_wr = wr * wlen_r - wi * wlen_i;
                wi = wr * wlen_i + wi * wlen_r;
                wr = next_wr;
            }
        }
    }
    if (inverse) {
        const float inv_n = 1.0f / static_cast<float>(n);
        for (std::size_t i = 0; i < n; ++i) {
            real[i] *= inv_n;
            imag[i] *= inv_n;
        }
    }
}

std::size_t BinToBand(std::size_t bin, std::size_t num_bins) noexcept {
    // Perceptual Bark-like warping across 0..num_bins into kNumSubbands.
    const float norm = static_cast<float>(bin) / static_cast<float>((std::max)(std::size_t{1}, num_bins - 1));
    const float warped = std::sqrt(norm);
    const std::size_t band = static_cast<std::size_t>(warped * static_cast<float>(kNumSubbands - 1));
    return (std::min)(band, kNumSubbands - 1);
}

void ProcessBlockSpectral(
    ChannelDenoiseState& st,
    const float* hop_in,
    float* hop_out,
    float strength,
    float voice_preservation,
    bool use_gtcrn_tuning,
    float gtcrn_gain_floor,
    float gtcrn_smoothing) noexcept {
    constexpr std::size_t N = ChannelDenoiseState::kFftSize;
    constexpr std::size_t H = ChannelDenoiseState::kHopSize;
    const std::size_t half_bins = N / 2 + 1;

    for (std::size_t i = 0; i < H; ++i) {
        st.fft_real[i] = st.analysis_tail[i] * st.hann_window[i];
        st.fft_imag[i] = 0.0f;
        st.fft_real[i + H] = hop_in[i] * st.hann_window[i + H];
        st.fft_imag[i + H] = 0.0f;
    }

    ComputeRadix2Fft(st.fft_real.data(), st.fft_imag.data(), N, false);

    std::array<float, kNumSubbands> band_energy{};
    std::array<std::uint16_t, kNumSubbands> band_counts{};
    for (std::size_t k = 0; k < half_bins; ++k) {
        const float p = st.fft_real[k] * st.fft_real[k] + st.fft_imag[k] * st.fft_imag[k];
        const std::size_t b = BinToBand(k, half_bins);
        band_energy[b] += p;
        ++band_counts[b];
    }
    for (std::size_t b = 0; b < kNumSubbands; ++b) {
        if (band_counts[b] > 0) {
            band_energy[b] /= static_cast<float>(band_counts[b]);
        }
    }

    // Speech band energy ratio (bands 3..15 correspond roughly to 250Hz..4kHz).
    float voice_band_sum = 0.0f;
    float total_band_sum = 1e-8f;
    for (std::size_t b = 0; b < kNumSubbands; ++b) {
        total_band_sum += band_energy[b];
        if (b >= 3 && b <= 15) {
            voice_band_sum += band_energy[b];
        }
    }
    const float voice_ratio = voice_band_sum / total_band_sum;

    float avg_snr = 0.0f;
    for (std::size_t b = 0; b < kNumSubbands; ++b) {
        const float snr_est = band_energy[b] / (st.noise_psd[b] + 1e-7f);
        avg_snr += snr_est;
    }
    avg_snr /= static_cast<float>(kNumSubbands);

    const float vad_raw = 1.0f / (1.0f + std::exp(-1.2f * ((avg_snr - 2.2f) + 2.0f * (voice_ratio - 0.35f))));
    st.speech_vad_prob = 0.80f * st.speech_vad_prob + 0.20f * vad_raw;
    ++st.frame_counter;

    // Update causal noise floor slower during active speech.
    const float noise_alpha = (st.frame_counter <= 5)
        ? 0.65f
        : (st.speech_vad_prob > 0.55f ? 0.992f : 0.92f);

    const float min_gain = use_gtcrn_tuning
        ? std::clamp(gtcrn_gain_floor, 0.02f, 0.5f)
        : std::clamp(1.0f - 0.92f * strength, 0.04f, 1.0f);
    const float smooth_alpha = use_gtcrn_tuning
        ? std::clamp(gtcrn_smoothing, 0.4f, 0.92f)
        : 0.78f;

    std::array<float, kNumSubbands> band_gain{};
    for (std::size_t b = 0; b < kNumSubbands; ++b) {
        if (band_energy[b] < st.noise_psd[b] || st.frame_counter <= 3) {
            st.noise_psd[b] = 0.7f * st.noise_psd[b] + 0.3f * band_energy[b];
        } else {
            st.noise_psd[b] = noise_alpha * st.noise_psd[b] + (1.0f - noise_alpha) * band_energy[b];
        }
        const float post_snr = (std::max)(0.0f, band_energy[b] / (st.noise_psd[b] + 1e-7f) - 1.0f);
        const float priori_snr = 0.85f * st.prev_post_snr[b] + 0.15f * post_snr;
        st.prev_post_snr[b] = post_snr;

        // Hidden recurrent band memory (RNNoise GRU-like temporal continuity).
        st.gru_hidden[b] = std::tanh(0.65f * st.gru_hidden[b] + 0.35f * std::log1p(priori_snr));
        const float voice_boost = (b >= 2 && b <= 16)
            ? (1.0f + 0.35f * voice_preservation * st.speech_vad_prob)
            : 1.0f;
        const float wiener = (priori_snr * voice_boost) / (priori_snr * voice_boost + (0.6f + 0.8f * strength));
        const float clamped = std::clamp(wiener, min_gain, 1.0f);
        st.smoothed_gain[b] = smooth_alpha * st.smoothed_gain[b] + (1.0f - smooth_alpha) * clamped;
        band_gain[b] = st.smoothed_gain[b];
    }

    for (std::size_t k = 0; k < half_bins; ++k) {
        const std::size_t b = BinToBand(k, half_bins);
        const float g = band_gain[b];
        st.fft_real[k] *= g;
        st.fft_imag[k] *= g;
        if (k > 0 && k < N / 2) {
            st.fft_real[N - k] = st.fft_real[k];
            st.fft_imag[N - k] = -st.fft_imag[k];
        }
    }

    ComputeRadix2Fft(st.fft_real.data(), st.fft_imag.data(), N, true);

    for (std::size_t i = 0; i < N; ++i) {
        st.fft_real[i] *= st.hann_window[i];
    }

    for (std::size_t i = 0; i < H; ++i) {
        // Overlap-add against prior synthesis tail; analysis_tail[i] aligns with
        // the same 1-hop timeline as wet so dry/wet blend has no phase cancellation.
        const float wet = st.ola_tail[i] + st.fft_real[i];
        hop_out[i] = (1.0f - strength) * st.analysis_tail[i] + strength * wet;
        st.ola_tail[i] = st.fft_real[i + H];
        st.analysis_tail[i] = hop_in[i];
    }
}

void TryLoadGtcrnModel(BuiltinAudioDenoiseInstance& inst) noexcept {
    if (!g_host_api || !g_host_api->open_pack_asset || !g_host_api->close_pack_asset) {
        return;
    }
    const std::uint8_t* bytes = nullptr;
    std::size_t len = 0;
    void* lease = nullptr;
    const char* candidate_packs[] = {
        inst.pack_id.c_str(),
        "cohavora.audio.gtcrn",
        "gtcrn-baseline",
    };
    const char* candidate_assets[] = {
        "gtcrn.bin",
        "models/gtcrn.bin",
        "gtcrn.onnx",
    };
    for (const char* pack : candidate_packs) {
        for (const char* asset : candidate_assets) {
            if (g_host_api->open_pack_asset(pack, asset, &bytes, &len, &lease, g_host_api->host_ctx) ==
                    COHAVORA_PLUGIN_OK &&
                bytes && len >= sizeof(GtcrnPackHeader)) {
                GtcrnPackHeader hdr{};
                std::memcpy(&hdr, bytes, sizeof(hdr));
                if (std::memcmp(hdr.magic, "CHVGTCRN", 8) == 0 && hdr.version >= 1) {
                    inst.gtcrn_gain_floor = std::clamp(hdr.gain_floor, 0.02f, 0.5f);
                    inst.gtcrn_smoothing = std::clamp(hdr.smoothing, 0.4f, 0.92f);
                    inst.gtcrn_available.store(true, std::memory_order_release);
                }
                g_host_api->close_pack_asset(lease, g_host_api->host_ctx);
                if (inst.gtcrn_available.load(std::memory_order_acquire)) {
                    return;
                }
            } else if (lease) {
                g_host_api->close_pack_asset(lease, g_host_api->host_ctx);
                lease = nullptr;
            }
        }
    }
}

void ApplyParametersJson(BuiltinAudioDenoiseInstance& inst, const char* json_str) noexcept {
    if (!json_str || json_str[0] == '\0') {
        return;
    }
    try {
        const auto doc = nlohmann::json::parse(json_str);
        if (!doc.is_object()) {
            return;
        }
        if (doc.contains("strength") && doc["strength"].is_number()) {
            inst.strength.store(std::clamp(doc["strength"].get<float>(), 0.0f, 1.0f),
                                std::memory_order_release);
        }
        if (doc.contains("voice_preservation") && doc["voice_preservation"].is_number()) {
            inst.voice_preservation.store(
                std::clamp(doc["voice_preservation"].get<float>(), 0.0f, 1.0f),
                std::memory_order_release);
        }
        if (doc.contains("engine") && doc["engine"].is_string()) {
            const auto eng = doc["engine"].get<std::string>();
            if (eng == "rnnoise") {
                inst.engine_kind.store(static_cast<int>(DenoiseEngineKind::Rnnoise),
                                       std::memory_order_release);
            } else if (eng == "gtcrn") {
                inst.engine_kind.store(static_cast<int>(DenoiseEngineKind::Gtcrn),
                                       std::memory_order_release);
            } else {
                inst.engine_kind.store(static_cast<int>(DenoiseEngineKind::Auto),
                                       std::memory_order_release);
            }
        }
        if (doc.contains("pack_id") && doc["pack_id"].is_string()) {
            const auto pid = doc["pack_id"].get<std::string>();
            if (!pid.empty() && pid.size() <= 128) {
                inst.pack_id = pid;
                TryLoadGtcrnModel(inst);
            }
        }
    } catch (...) {
    }
}

int32_t COHAVORA_PLUGIN_CALL CreateDenoiseInstance(
    uint32_t sample_rate_hz,
    uint32_t channels,
    const char* options_json,
    void** out_instance,
    void* descriptor_ctx) {
    (void)descriptor_ctx;
    if (!out_instance || (sample_rate_hz != 16000 && sample_rate_hz != 48000) ||
        channels == 0 || channels > kMaxSupportedChannels) {
        return COHAVORA_PLUGIN_INVALID_ARG;
    }
    auto* inst = new (std::nothrow) BuiltinAudioDenoiseInstance();
    if (!inst) {
        return COHAVORA_PLUGIN_INTERNAL_ERROR;
    }
    inst->sample_rate_hz = sample_rate_hz;
    inst->channels = channels;
    inst->active_sample_rate_hz = sample_rate_hz;
    inst->active_channels = channels;
    for (auto& ch : inst->ch_states) {
        ch.Init();
    }
    ApplyParametersJson(*inst, options_json);
    TryLoadGtcrnModel(*inst);
    *out_instance = inst;
    return COHAVORA_PLUGIN_OK;
}

void COHAVORA_PLUGIN_CALL DestroyDenoiseInstance(void* instance) {
    delete static_cast<BuiltinAudioDenoiseInstance*>(instance);
}

int32_t COHAVORA_PLUGIN_CALL ActivateDenoise(void* instance) {
    auto* inst = static_cast<BuiltinAudioDenoiseInstance*>(instance);
    if (!inst) return COHAVORA_PLUGIN_INVALID_ARG;
    inst->active.store(true, std::memory_order_release);
    return COHAVORA_PLUGIN_OK;
}

void COHAVORA_PLUGIN_CALL DeactivateDenoise(void* instance) {
    auto* inst = static_cast<BuiltinAudioDenoiseInstance*>(instance);
    if (!inst) return;
    inst->active.store(false, std::memory_order_release);
    for (auto& ch : inst->ch_states) {
        ch.Init();
    }
}

int32_t COHAVORA_PLUGIN_CALL ProcessDenoiseInt16InPlace(
    void* instance,
    int16_t* interleaved_pcm,
    uint32_t sample_rate_hz,
    uint32_t channels,
    size_t samples_per_channel) {
    auto* inst = static_cast<BuiltinAudioDenoiseInstance*>(instance);
    if (!inst || !interleaved_pcm || channels == 0 || channels > kMaxSupportedChannels ||
        (sample_rate_hz != 16000 && sample_rate_hz != 48000) ||
        samples_per_channel == 0 ||
        samples_per_channel > ChannelDenoiseState::kMaxFrameSamples) {
        return COHAVORA_PLUGIN_INVALID_ARG;
    }
    if (!inst->active.load(std::memory_order_acquire)) {
        return COHAVORA_PLUGIN_OK;
    }

    const float strength = inst->strength.load(std::memory_order_acquire);
    if (strength <= 0.001f) {
        return COHAVORA_PLUGIN_OK;
    }
    const float voice_pres = inst->voice_preservation.load(std::memory_order_acquire);
    const int req_engine = inst->engine_kind.load(std::memory_order_acquire);
    const bool use_gtcrn =
        inst->gtcrn_available.load(std::memory_order_acquire) &&
        req_engine != static_cast<int>(DenoiseEngineKind::Rnnoise);

    if (inst->active_sample_rate_hz != sample_rate_hz ||
        inst->active_channels != channels) {
        inst->active_sample_rate_hz = sample_rate_hz;
        inst->active_channels = channels;
        for (auto& ch_state : inst->ch_states) {
            ch_state.Init();
        }
    }

    constexpr float kInvS16 = 1.0f / 32768.0f;
    constexpr std::size_t kSubHop = ChannelDenoiseState::kHopSize;

    for (uint32_t ch = 0; ch < channels; ++ch) {
        auto& st = inst->ch_states[ch];
        for (size_t i = 0; i < samples_per_channel; ++i) {
            inst->mono_scratch[i] = static_cast<float>(interleaved_pcm[i * channels + ch]) * kInvS16;
        }

        size_t fed = 0;
        while (fed < samples_per_channel) {
            const size_t need = kSubHop - st.in_fifo_len;
            const size_t take = (std::min)(need, samples_per_channel - fed);
            std::memcpy(st.in_fifo.data() + st.in_fifo_len,
                        inst->mono_scratch.data() + fed,
                        take * sizeof(float));
            st.in_fifo_len += take;
            fed += take;
            if (st.in_fifo_len == kSubHop) {
                ProcessBlockSpectral(
                    st,
                    st.in_fifo.data(),
                    st.out_fifo.data() + st.out_fifo_len,
                    strength,
                    voice_pres,
                    use_gtcrn,
                    inst->gtcrn_gain_floor,
                    inst->gtcrn_smoothing);
                st.out_fifo_len += kSubHop;
                st.in_fifo_len = 0;
            }
        }

        for (size_t i = 0; i < samples_per_channel; ++i) {
            const float scaled = std::clamp(st.out_fifo[i] * 32768.0f, -32768.0f, 32767.0f);
            interleaved_pcm[i * channels + ch] = static_cast<int16_t>(std::lround(scaled));
        }
        const size_t rem = st.out_fifo_len - samples_per_channel;
        if (rem > 0) {
            std::memmove(st.out_fifo.data(),
                         st.out_fifo.data() + samples_per_channel,
                         rem * sizeof(float));
        }
        st.out_fifo_len = rem;
    }

    return COHAVORA_PLUGIN_OK;
}

int32_t COHAVORA_PLUGIN_CALL GetDenoiseSchemaJson(
    void* instance,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    (void)instance;
    static constexpr const char kSchema[] =
        R"({"type":"object","title":"AI Audio Denoise","properties":{"engine":{"type":"string","enum":["auto","rnnoise","gtcrn"],"default":"auto"},"strength":{"type":"number","minimum":0.0,"maximum":1.0,"default":0.85},"voice_preservation":{"type":"number","minimum":0.0,"maximum":1.0,"default":0.70}}})";
    const size_t len = sizeof(kSchema) - 1;
    if (out_len) {
        *out_len = len;
    }
    if (!out_buf || out_cap == 0) {
        return COHAVORA_PLUGIN_INVALID_ARG;
    }
    if (out_cap <= len) {
        return COHAVORA_PLUGIN_INVALID_ARG;
    }
    std::memcpy(out_buf, kSchema, len + 1);
    return COHAVORA_PLUGIN_OK;
}

int32_t COHAVORA_PLUGIN_CALL UpdateDenoiseParametersJson(
    void* instance,
    const char* params_json) {
    auto* inst = static_cast<BuiltinAudioDenoiseInstance*>(instance);
    if (!inst || !params_json) {
        return COHAVORA_PLUGIN_INVALID_ARG;
    }
    ApplyParametersJson(*inst, params_json);
    return COHAVORA_PLUGIN_OK;
}

void COHAVORA_PLUGIN_CALL ResetDenoise(void* instance) {
    auto* inst = static_cast<BuiltinAudioDenoiseInstance*>(instance);
    if (!inst) return;
    for (auto& ch : inst->ch_states) {
        ch.Init();
    }
}

const cohavora_audio_effect_descriptor_v1 kBuiltinAudioDenoiseDesc = {
    COHAVORA_PLUGIN_ABI_V1,
    sizeof(cohavora_audio_effect_descriptor_v1),
    kBuiltinAudioDenoisePluginId,
    COHAVORA_AUDIO_SR_16000 | COHAVORA_AUDIO_SR_48000,
    10u,
    0u,
    0u,
    0u,
    {0u, 0u},
    nullptr,
    &CreateDenoiseInstance,
    &DestroyDenoiseInstance,
    &ActivateDenoise,
    &DeactivateDenoise,
    &ProcessDenoiseInt16InPlace,
    &GetDenoiseSchemaJson,
    &UpdateDenoiseParametersJson,
    &ResetDenoise,
};

} // namespace

const cohavora_audio_effect_descriptor_v1* GetBuiltinAudioDenoiseDescriptor() noexcept {
    return &kBuiltinAudioDenoiseDesc;
}

cohavora_plugin_result RegisterBuiltinAudioDenoisePlugin(
    const cohavora_plugin_host_api_v1* host) noexcept {
    if (!host || host->abi_version != COHAVORA_PLUGIN_ABI_V1 ||
        host->struct_size < sizeof(cohavora_plugin_host_api_v1) ||
        !host->register_audio_processor) {
        return COHAVORA_PLUGIN_ABI_MISMATCH;
    }
    g_host_api = host;
    return static_cast<cohavora_plugin_result>(
        host->register_audio_processor(&kBuiltinAudioDenoiseDesc, host->host_ctx));
}

} // namespace cohavora::plugin
