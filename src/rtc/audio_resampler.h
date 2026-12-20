// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace livekit {

/// High-quality windowed-Sinc multi-channel audio resampler.
/// Defaults to the bundled WebRTC SIMD SincResampler backend, with an optional
/// compile-time libsoxr backend slot when COHAVORA_HAS_LIBSOXR is defined.
class AudioResampler {
public:
    enum class ResamplerBackend {
        WebRtcSinc,
        LibSoxr
    };

    AudioResampler(int input_sample_rate, int output_sample_rate, int num_channels);
    ~AudioResampler();

    AudioResampler(const AudioResampler&) = delete;
    AudioResampler& operator=(const AudioResampler&) = delete;
    AudioResampler(AudioResampler&&) noexcept;
    AudioResampler& operator=(AudioResampler&&) noexcept;

    static ResamplerBackend activeBackend() noexcept;

    int inputSampleRate() const noexcept { return input_sample_rate_; }
    int outputSampleRate() const noexcept { return output_sample_rate_; }
    int numChannels() const noexcept { return num_channels_; }

    /// Reconfigure sample rates / channel count and discard pending internal state.
    void reset(int input_sample_rate, int output_sample_rate, int num_channels);

    /// Clear buffered input and filter history while preserving current configuration.
    void clear();

    /// Upper bound of output frames per channel that a streaming call can emit for `input_frames_per_channel`.
    size_t maxOutputFramesForInput(size_t input_frames_per_channel) const noexcept;

    /// Zero-allocation streaming resample into caller-owned interleaved signed 16-bit buffer.
    /// Returns produced per-channel output frame count (total written samples = return * numChannels()).
    size_t processInt16Into(
        const int16_t* interleaved_input,
        size_t input_frames_per_channel,
        int16_t* interleaved_output,
        size_t output_capacity_frames);

    /// Zero-allocation streaming resample into caller-owned interleaved float32 [-1.0, 1.0] buffer.
    /// Returns produced per-channel output frame count (total written samples = return * numChannels()).
    size_t processFloatInto(
        const float* interleaved_input,
        size_t input_frames_per_channel,
        float* interleaved_output,
        size_t output_capacity_frames);

    /// Resample interleaved signed 16-bit PCM frames.
    /// `input_frames_per_channel` is per-channel frame count (total samples = frames * numChannels()).
    std::vector<int16_t> resample(const int16_t* interleaved_input, size_t input_frames_per_channel);

    /// Resample interleaved float32 [-1.0, 1.0] frames.
    std::vector<float> resampleFloat(const float* interleaved_input, size_t input_frames_per_channel);

    /// Flush remaining buffered samples and kernel tail delay.
    std::vector<int16_t> flush();
    std::vector<float> flushFloat();

    /// Stateless convenience helper for resampling an entire interleaved 16-bit PCM buffer.
    static std::vector<int16_t> resampleBuffer(
        const int16_t* input,
        size_t input_frames_per_channel,
        int input_sample_rate,
        int output_sample_rate,
        int num_channels);

    /// Stateless convenience helper for resampling an entire interleaved float32 buffer.
    static std::vector<float> resampleFloatBuffer(
        const float* input,
        size_t input_frames_per_channel,
        int input_sample_rate,
        int output_sample_rate,
        int num_channels);

private:
    struct Impl;

    int input_sample_rate_{0};
    int output_sample_rate_{0};
    int num_channels_{0};
    std::unique_ptr<Impl> impl_;
};

} // namespace livekit
