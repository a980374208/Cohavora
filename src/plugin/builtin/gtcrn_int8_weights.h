// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace cohavora::plugin::gtcrn {

// Built-in compact INT8-quantized GTCRN-style ERB Grouped Temporal-Frequency
// Recurrent Network (< 16 KB static ROM footprint, zero dynamic heap allocation).
// Processes 24 ERB subbands with a 32-dim grouped causal recurrent core and
// outputs refined perceptual speech-mask gains fused with the Wiener prior.
inline constexpr std::size_t kErbBands = 24;
inline constexpr std::size_t kInputFeat = kErbBands * 2; // log-SNR + temporal delta
inline constexpr std::size_t kHiddenDim = 32;            // 2 groups x 16
inline constexpr std::size_t kGroupDim = 16;

struct QuantizedGtcrnWeights {
    // Encoder: [kHiddenDim][kInputFeat] = 1,536 bytes
    std::array<std::array<std::int8_t, kInputFeat>, kHiddenDim> enc_w{};
    std::array<float, kHiddenDim> enc_scale{};
    std::array<float, kHiddenDim> enc_bias{};

    // Grouped recurrent update & candidate gates (2 groups of 16x16 = 512 bytes each)
    std::array<std::array<std::int8_t, kGroupDim>, kHiddenDim> gru_z_w{};
    std::array<std::array<std::int8_t, kGroupDim>, kHiddenDim> gru_n_w{};
    std::array<float, kHiddenDim> gru_scale{};

    // Mask decoder: [kErbBands][kHiddenDim] = 768 bytes
    std::array<std::array<std::int8_t, kHiddenDim>, kErbBands> dec_w{};
    std::array<float, kErbBands> dec_scale{};
    std::array<float, kErbBands> dec_bias{};
};

constexpr std::int8_t ClampInt8(int v) noexcept {
    if (v > 127) return 127;
    if (v < -127) return -127;
    return static_cast<std::int8_t>(v);
}

// Deterministic compile-time calibrated ERB-localized INT8 kernel weights.
// Diagonal band-pass + neighboring-band harmonic correlation + voice-band prior.
constexpr QuantizedGtcrnWeights BuildEmbeddedInt8Weights() noexcept {
    QuantizedGtcrnWeights w{};

    for (std::size_t h = 0; h < kHiddenDim; ++h) {
        const std::size_t center = (h * (kErbBands - 1)) / (kHiddenDim - 1);
        w.enc_scale[h] = 1.0f / 127.0f;
        w.enc_bias[h] = (center >= 2 && center <= 16) ? -0.18f : -0.35f;
        for (std::size_t b = 0; b < kErbBands; ++b) {
            const int dist = static_cast<int>(b) - static_cast<int>(center);
            const int adist = dist < 0 ? -dist : dist;
            int snr_weight = 0;
            int delta_weight = 0;
            if (adist == 0) {
                snr_weight = 96;
                delta_weight = 34;
            } else if (adist == 1) {
                snr_weight = 36;
                delta_weight = 14;
            } else if (adist == 2) {
                snr_weight = 12;
                delta_weight = 4;
            }
            // Mild harmonic coupling across formant bands (250Hz..3.8kHz).
            if (center >= 2 && center <= 15 && b >= 2 && b <= 15 && adist == 4) {
                snr_weight += 10;
            }
            w.enc_w[h][b] = ClampInt8(snr_weight);
            w.enc_w[h][kErbBands + b] = ClampInt8(delta_weight);
        }

        w.gru_scale[h] = 1.0f / 127.0f;
        const std::size_t local_h = h % kGroupDim;
        for (std::size_t g = 0; g < kGroupDim; ++g) {
            const int d = static_cast<int>(g) - static_cast<int>(local_h);
            const int ad = d < 0 ? -d : d;
            w.gru_z_w[h][g] = ClampInt8(ad == 0 ? 78 : (ad == 1 ? 18 : 0));
            w.gru_n_w[h][g] = ClampInt8(ad == 0 ? 84 : (ad == 1 ? 22 : (ad == 2 ? -8 : 0)));
        }
    }

    for (std::size_t b = 0; b < kErbBands; ++b) {
        const std::size_t center_h = (b * (kHiddenDim - 1)) / (kErbBands - 1);
        w.dec_scale[b] = 1.0f / 127.0f;
        w.dec_bias[b] = (b >= 2 && b <= 16) ? 0.12f : -0.15f;
        for (std::size_t h = 0; h < kHiddenDim; ++h) {
            const int d = static_cast<int>(h) - static_cast<int>(center_h);
            const int ad = d < 0 ? -d : d;
            int dw = 0;
            if (ad == 0) dw = 104;
            else if (ad == 1) dw = 38;
            else if (ad == 2) dw = 10;
            w.dec_w[b][h] = ClampInt8(dw);
        }
    }
    return w;
}

inline constexpr QuantizedGtcrnWeights kEmbeddedGtcrnInt8 = BuildEmbeddedInt8Weights();

inline float FastSigmoid(float x) noexcept {
    const float c = std::clamp(x, -12.0f, 12.0f);
    return 1.0f / (1.0f + std::exp(-c));
}

inline void EvaluateInt8GtcrnMask(
    const float band_log_snr[kErbBands],
    const float band_delta[kErbBands],
    const float wiener_prior[kErbBands],
    float voice_ratio,
    float vad_prob,
    float strength,
    float voice_preservation,
    float gain_floor,
    float hidden_state[kHiddenDim],
    float out_gain[kErbBands]) noexcept {
    const auto& w = kEmbeddedGtcrnInt8;

    float feat[kInputFeat];
    for (std::size_t b = 0; b < kErbBands; ++b) {
        feat[b] = band_log_snr[b];
        feat[kErbBands + b] = band_delta[b];
    }

    float next_h[kHiddenDim];
    const float voice_ctx = (voice_ratio - 0.30f) * 0.45f + (vad_prob - 0.45f) * 0.55f * voice_preservation;

    // 1. Quantized INT8 ERB Encoder + Grouped Causal Temporal-Frequency GRU
    for (std::size_t h = 0; h < kHiddenDim; ++h) {
        float acc = 0.0f;
        const auto& row = w.enc_w[h];
        for (std::size_t k = 0; k < kInputFeat; ++k) {
            acc += static_cast<float>(row[k]) * feat[k];
        }
        const float x_enc = acc * w.enc_scale[h] + w.enc_bias[h] + voice_ctx;

        const std::size_t grp_base = (h < kGroupDim) ? 0 : kGroupDim;
        float z_acc = 0.0f;
        float n_acc = 0.0f;
        const auto& zw = w.gru_z_w[h];
        const auto& nw = w.gru_n_w[h];
        for (std::size_t g = 0; g < kGroupDim; ++g) {
            const float hg = hidden_state[grp_base + g];
            z_acc += static_cast<float>(zw[g]) * hg;
            n_acc += static_cast<float>(nw[g]) * hg;
        }
        const float z = FastSigmoid(0.60f * x_enc + z_acc * w.gru_scale[h]);
        const float cand = std::tanh(x_enc + 0.50f * n_acc * w.gru_scale[h]);
        next_h[h] = (1.0f - z) * hidden_state[h] + z * cand;
    }

    for (std::size_t h = 0; h < kHiddenDim; ++h) {
        hidden_state[h] = next_h[h];
    }

    // 2. Quantized INT8 Residual ERB Mask Decoder fused with Wiener prior
    const float neural_mix = std::clamp(0.45f + 0.35f * strength, 0.25f, 0.80f);
    for (std::size_t b = 0; b < kErbBands; ++b) {
        float acc = 0.0f;
        const auto& row = w.dec_w[b];
        for (std::size_t h = 0; h < kHiddenDim; ++h) {
            acc += static_cast<float>(row[h]) * next_h[h];
        }
        const float neural_mask = FastSigmoid(acc * w.dec_scale[b] + w.dec_bias[b]);
        const float fused = (1.0f - neural_mix) * wiener_prior[b] + neural_mix * neural_mask;
        out_gain[b] = std::clamp(fused, gain_floor, 1.0f);
    }
}

} // namespace cohavora::plugin::gtcrn
