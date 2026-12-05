// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "audio_resampler.h"

#include "common_audio/resampler/sinc_resampler.h"

#ifdef COHAVORA_HAS_LIBSOXR
#include <soxr.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace livekit {

namespace {

int16_t FloatToPcm16(float sample) {
    if (!std::isfinite(sample)) {
        return 0;
    }
    const long rounded = std::lrintf(sample * 32768.0f);
    if (rounded > 32767L) return 32767;
    if (rounded < -32768L) return -32768;
    return static_cast<int16_t>(rounded);
}

#ifndef COHAVORA_HAS_LIBSOXR

constexpr size_t kStreamingRequestFrames = 96;
constexpr size_t kStreamingReserveFrames = 144;

struct ChannelResamplerState final : public webrtc::SincResamplerCallback {
    std::vector<float> fifo;
    size_t read_offset = 0;
    bool flushing = false;
    std::unique_ptr<webrtc::SincResampler> resampler;

    explicit ChannelResamplerState(double io_ratio)
        : resampler(std::make_unique<webrtc::SincResampler>(
              io_ratio, kStreamingRequestFrames, this)) {}

    size_t available() const noexcept {
        return fifo.size() - read_offset;
    }

    void push(float sample) {
        fifo.push_back(sample);
    }

    void compactIfNeeded() {
        if (read_offset == 0) return;
        if (read_offset >= fifo.size()) {
            fifo.clear();
            read_offset = 0;
        } else if (read_offset >= 1024 && read_offset * 2 >= fifo.size()) {
            fifo.erase(fifo.begin(), fifo.begin() + static_cast<std::ptrdiff_t>(read_offset));
            read_offset = 0;
        }
    }

    void clear() {
        fifo.clear();
        read_offset = 0;
        flushing = false;
        if (resampler) {
            resampler->Flush();
        }
    }

    void Run(size_t frames, float* destination) override {
        const size_t avail = available();
        const size_t to_copy = (std::min)(frames, avail);
        if (to_copy > 0) {
            std::memcpy(destination, fifo.data() + read_offset, to_copy * sizeof(float));
            read_offset += to_copy;
            compactIfNeeded();
        }
        if (to_copy < frames) {
            std::memset(destination + to_copy, 0, (frames - to_copy) * sizeof(float));
        }
    }
};

#endif

} // namespace

struct AudioResampler::Impl {
    int input_rate = 0;
    int output_rate = 0;
    int channels = 0;
    double io_ratio = 1.0;

#ifdef COHAVORA_HAS_LIBSOXR
    soxr_t soxr = nullptr;

    ~Impl() {
        destroySoxr();
    }

    void destroySoxr() {
        if (soxr) {
            soxr_delete(soxr);
            soxr = nullptr;
        }
    }

    void configure(int in_rate, int out_rate, int ch) {
        destroySoxr();
        input_rate = in_rate;
        output_rate = out_rate;
        channels = ch;
        io_ratio = static_cast<double>(in_rate) / static_cast<double>(out_rate);
        if (in_rate == out_rate) {
            return;
        }
        soxr_error_t err = nullptr;
        soxr_io_spec_t io_spec = soxr_io_spec(SOXR_FLOAT32_I, SOXR_FLOAT32_I);
        soxr_quality_spec_t q_spec = soxr_quality_spec(SOXR_HQ, 0);
        soxr = soxr_create(
            static_cast<double>(in_rate),
            static_cast<double>(out_rate),
            static_cast<unsigned>(ch),
            &err,
            &io_spec,
            &q_spec,
            nullptr);
        if (!soxr || err != nullptr) {
            destroySoxr();
            throw std::runtime_error("AudioResampler failed to initialize libsoxr");
        }
    }

    void clearState() {
        if (soxr) {
            soxr_clear(soxr);
        }
    }

    std::vector<float> processFloat(const float* input, size_t input_frames) {
        if (input_frames == 0 || !input) return {};
        if (input_rate == output_rate || !soxr) {
            return std::vector<float>(input, input + input_frames * static_cast<size_t>(channels));
        }
        const size_t cap_frames = static_cast<size_t>(
            std::ceil(static_cast<double>(input_frames) * static_cast<double>(output_rate) /
                      static_cast<double>(input_rate))) + 64;
        std::vector<float> output(cap_frames * static_cast<size_t>(channels));
        size_t odone = 0;
        soxr_error_t err = soxr_process(
            soxr,
            input,
            input_frames,
            nullptr,
            output.data(),
            cap_frames,
            &odone);
        if (err != nullptr) {
            throw std::runtime_error("AudioResampler libsoxr process error");
        }
        output.resize(odone * static_cast<size_t>(channels));
        return output;
    }

    std::vector<float> flushFloat() {
        if (input_rate == output_rate || !soxr) {
            return {};
        }
        std::vector<float> result;
        constexpr size_t kDrainChunk = 256;
        std::vector<float> chunk(kDrainChunk * static_cast<size_t>(channels));
        while (true) {
            size_t odone = 0;
            soxr_error_t err = soxr_process(
                soxr,
                nullptr,
                0,
                nullptr,
                chunk.data(),
                kDrainChunk,
                &odone);
            if (err != nullptr) {
                throw std::runtime_error("AudioResampler libsoxr flush error");
            }
            if (odone == 0) break;
            result.insert(result.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(odone * static_cast<size_t>(channels)));
        }
        return result;
    }
#else
    std::vector<std::unique_ptr<ChannelResamplerState>> channel_states;
    double pending_output_frames = 0.0;
    size_t queued_tail_frames = 0;
    double produced_for_current_stream = 0.0;

    void configure(int in_rate, int out_rate, int ch) {
        input_rate = in_rate;
        output_rate = out_rate;
        channels = ch;
        io_ratio = static_cast<double>(in_rate) / static_cast<double>(out_rate);
        channel_states.clear();
        pending_output_frames = 0.0;
        queued_tail_frames = 0;
        produced_for_current_stream = 0.0;
        if (in_rate == out_rate) {
            return;
        }
        channel_states.reserve(static_cast<size_t>(ch));
        for (int c = 0; c < ch; ++c) {
            channel_states.push_back(std::make_unique<ChannelResamplerState>(io_ratio));
        }
    }

    void clearState() {
        pending_output_frames = 0.0;
        queued_tail_frames = 0;
        produced_for_current_stream = 0.0;
        for (auto& st : channel_states) {
            st->clear();
        }
    }

    std::vector<float> processFloat(const float* input, size_t input_frames) {
        if (!input || input_frames == 0) {
            return {};
        }
        if (input_rate == output_rate) {
            return std::vector<float>(input, input + input_frames * static_cast<size_t>(channels));
        }

        const size_t ch_count = static_cast<size_t>(channels);
        for (size_t f = 0; f < input_frames; ++f) {
            for (size_t c = 0; c < ch_count; ++c) {
                channel_states[c]->push(input[f * ch_count + c]);
            }
        }
        queued_tail_frames += input_frames;

        // Keep at least kStreamingReserveFrames of lookahead in the FIFO so
        // SincResampler::Run() never zero-pads mid-stream.
        const size_t avail_frames = channel_states[0]->available();
        if (avail_frames <= kStreamingReserveFrames) {
            return {};
        }

        const size_t consumable_in = avail_frames - kStreamingReserveFrames;
        const size_t out_frames = static_cast<size_t>(
            std::floor(static_cast<double>(consumable_in) / io_ratio));
        if (out_frames == 0) {
            return {};
        }

        std::vector<std::vector<float>> per_channel(ch_count, std::vector<float>(out_frames));
        for (size_t c = 0; c < ch_count; ++c) {
            auto& st = *channel_states[c];
            st.flushing = false;
            for (size_t i = 0; i < out_frames; ++i) {
                if (st.available() < kStreamingReserveFrames) {
                    // Track exact produced count if an internal pull consumed slightly more.
                    if (c == 0) {
                        per_channel[0].resize(i);
                    } else {
                        per_channel[c].resize(per_channel[0].size());
                    }
                    break;
                }
                st.resampler->Resample(1, &per_channel[c][i]);
            }
        }

        const size_t actual_out = per_channel[0].size();
        for (size_t c = 1; c < ch_count; ++c) {
            while (per_channel[c].size() < actual_out) {
                float extra = 0.0f;
                channel_states[c]->resampler->Resample(1, &extra);
                per_channel[c].push_back(extra);
            }
        }

        produced_for_current_stream += static_cast<double>(actual_out);
        std::vector<float> interleaved(actual_out * ch_count);
        for (size_t f = 0; f < actual_out; ++f) {
            for (size_t c = 0; c < ch_count; ++c) {
                interleaved[f * ch_count + c] = per_channel[c][f];
            }
        }
        return interleaved;
    }

    std::vector<float> flushFloat() {
        if (input_rate == output_rate || queued_tail_frames == 0 || channel_states.empty()) {
            return {};
        }
        const size_t ch_count = static_cast<size_t>(channels);
        const double total_expected_exact =
            static_cast<double>(queued_tail_frames) *
            static_cast<double>(output_rate) / static_cast<double>(input_rate);
        const size_t total_expected = static_cast<size_t>(
            (std::max)(1.0, std::round(total_expected_exact)));
        const size_t produced_so_far = static_cast<size_t>(produced_for_current_stream);
        const size_t remaining_out =
            total_expected > produced_so_far ? (total_expected - produced_so_far) : 0;

        // Account for SincResampler's half-kernel (16 input samples) group delay.
        const size_t delay_out = static_cast<size_t>(
            std::llround((static_cast<double>(webrtc::SincResampler::kKernelSize) * 0.5) / io_ratio));
        const size_t drain_frames = remaining_out + (produced_so_far == 0 ? delay_out : 0);
        if (drain_frames == 0) {
            clearState();
            return {};
        }

        std::vector<std::vector<float>> per_channel(ch_count, std::vector<float>(drain_frames));
        for (size_t c = 0; c < ch_count; ++c) {
            auto& st = *channel_states[c];
            st.flushing = true;
            st.resampler->Resample(drain_frames, per_channel[c].data());
        }

        const size_t skip = (produced_so_far == 0) ? (std::min)(delay_out, drain_frames) : 0;
        const size_t final_out = drain_frames > skip ? (drain_frames - skip) : 0;
        std::vector<float> interleaved(final_out * ch_count);
        for (size_t f = 0; f < final_out; ++f) {
            for (size_t c = 0; c < ch_count; ++c) {
                interleaved[f * ch_count + c] = per_channel[c][skip + f];
            }
        }
        clearState();
        return interleaved;
    }
#endif
};

AudioResampler::AudioResampler(int input_sample_rate, int output_sample_rate, int num_channels)
    : impl_(std::make_unique<Impl>()) {
    reset(input_sample_rate, output_sample_rate, num_channels);
}

AudioResampler::~AudioResampler() = default;
AudioResampler::AudioResampler(AudioResampler&&) noexcept = default;
AudioResampler& AudioResampler::operator=(AudioResampler&&) noexcept = default;

AudioResampler::ResamplerBackend AudioResampler::activeBackend() noexcept {
#ifdef COHAVORA_HAS_LIBSOXR
    return ResamplerBackend::LibSoxr;
#else
    return ResamplerBackend::WebRtcSinc;
#endif
}

void AudioResampler::reset(int input_sample_rate, int output_sample_rate, int num_channels) {
    if (input_sample_rate <= 0 || output_sample_rate <= 0 || num_channels <= 0) {
        throw std::invalid_argument("AudioResampler requires positive sample rates and channel count");
    }
    input_sample_rate_ = input_sample_rate;
    output_sample_rate_ = output_sample_rate;
    num_channels_ = num_channels;
    impl_->configure(input_sample_rate, output_sample_rate, num_channels);
}

void AudioResampler::clear() {
    if (impl_) {
        impl_->clearState();
    }
}

std::vector<int16_t> AudioResampler::resample(
    const int16_t* interleaved_input, size_t input_frames_per_channel) {
    if (!interleaved_input || input_frames_per_channel == 0) {
        return {};
    }
    const size_t total_samples = input_frames_per_channel * static_cast<size_t>(num_channels_);
    if (input_sample_rate_ == output_sample_rate_) {
        return std::vector<int16_t>(interleaved_input, interleaved_input + total_samples);
    }
    std::vector<float> input_f(total_samples);
    for (size_t i = 0; i < total_samples; ++i) {
        input_f[i] = static_cast<float>(interleaved_input[i]) / 32768.0f;
    }
    const std::vector<float> out_f = impl_->processFloat(input_f.data(), input_frames_per_channel);
    std::vector<int16_t> out(out_f.size());
    for (size_t i = 0; i < out_f.size(); ++i) {
        out[i] = FloatToPcm16(out_f[i]);
    }
    return out;
}

std::vector<float> AudioResampler::resampleFloat(
    const float* interleaved_input, size_t input_frames_per_channel) {
    if (!interleaved_input || input_frames_per_channel == 0) {
        return {};
    }
    return impl_->processFloat(interleaved_input, input_frames_per_channel);
}

std::vector<int16_t> AudioResampler::flush() {
    const std::vector<float> out_f = impl_->flushFloat();
    std::vector<int16_t> out(out_f.size());
    for (size_t i = 0; i < out_f.size(); ++i) {
        out[i] = FloatToPcm16(out_f[i]);
    }
    return out;
}

std::vector<float> AudioResampler::flushFloat() {
    return impl_->flushFloat();
}

std::vector<int16_t> AudioResampler::resampleBuffer(
    const int16_t* input,
    size_t input_frames_per_channel,
    int input_sample_rate,
    int output_sample_rate,
    int num_channels) {
    if (!input || input_frames_per_channel == 0 ||
        input_sample_rate <= 0 || output_sample_rate <= 0 || num_channels <= 0) {
        return {};
    }
    const size_t ch = static_cast<size_t>(num_channels);
    if (input_sample_rate == output_sample_rate) {
        return std::vector<int16_t>(input, input + input_frames_per_channel * ch);
    }
    std::vector<float> input_f(input_frames_per_channel * ch);
    for (size_t i = 0; i < input_f.size(); ++i) {
        input_f[i] = static_cast<float>(input[i]) / 32768.0f;
    }
    const std::vector<float> out_f = resampleFloatBuffer(
        input_f.data(), input_frames_per_channel, input_sample_rate, output_sample_rate, num_channels);
    std::vector<int16_t> out(out_f.size());
    for (size_t i = 0; i < out_f.size(); ++i) {
        out[i] = FloatToPcm16(out_f[i]);
    }
    return out;
}

std::vector<float> AudioResampler::resampleFloatBuffer(
    const float* input,
    size_t input_frames_per_channel,
    int input_sample_rate,
    int output_sample_rate,
    int num_channels) {
    if (!input || input_frames_per_channel == 0 ||
        input_sample_rate <= 0 || output_sample_rate <= 0 || num_channels <= 0) {
        return {};
    }
    const size_t ch = static_cast<size_t>(num_channels);
    if (input_sample_rate == output_sample_rate) {
        return std::vector<float>(input, input + input_frames_per_channel * ch);
    }

    const size_t expected_out_frames = static_cast<size_t>((std::max)(
        1.0,
        std::round(static_cast<double>(input_frames_per_channel) *
                   static_cast<double>(output_sample_rate) /
                   static_cast<double>(input_sample_rate))));

#ifdef COHAVORA_HAS_LIBSOXR
    AudioResampler resampler(input_sample_rate, output_sample_rate, num_channels);
    std::vector<float> result = resampler.resampleFloat(input, input_frames_per_channel);
    auto tail = resampler.flushFloat();
    result.insert(result.end(), tail.begin(), tail.end());
    if (result.size() > expected_out_frames * ch) {
        result.resize(expected_out_frames * ch);
    } else if (result.size() < expected_out_frames * ch) {
        result.resize(expected_out_frames * ch, 0.0f);
    }
    return result;
#else
    struct OneShotChannel final : public webrtc::SincResamplerCallback {
        const float* data = nullptr;
        size_t total_frames = 0;
        size_t channels = 1;
        size_t channel_index = 0;
        size_t cursor = 0;

        void Run(size_t frames, float* destination) override {
            const size_t avail = cursor < total_frames ? (total_frames - cursor) : 0;
            const size_t to_copy = (std::min)(frames, avail);
            for (size_t i = 0; i < to_copy; ++i) {
                destination[i] = data[(cursor + i) * channels + channel_index];
            }
            cursor += to_copy;
            if (to_copy < frames) {
                std::memset(destination + to_copy, 0, (frames - to_copy) * sizeof(float));
            }
        }
    };

    const double io_ratio =
        static_cast<double>(input_sample_rate) / static_cast<double>(output_sample_rate);
    const size_t delay_out = static_cast<size_t>(
        std::llround((static_cast<double>(webrtc::SincResampler::kKernelSize) * 0.5) / io_ratio));
    const size_t total_render_frames = expected_out_frames + delay_out;
    constexpr size_t kOneShotRequestFrames = 256;

    std::vector<std::vector<float>> per_channel(ch, std::vector<float>(total_render_frames));
    for (size_t c = 0; c < ch; ++c) {
        OneShotChannel cb;
        cb.data = input;
        cb.total_frames = input_frames_per_channel;
        cb.channels = ch;
        cb.channel_index = c;
        webrtc::SincResampler sinc(io_ratio, kOneShotRequestFrames, &cb);
        sinc.Resample(total_render_frames, per_channel[c].data());
    }

    std::vector<float> out(expected_out_frames * ch);
    for (size_t f = 0; f < expected_out_frames; ++f) {
        for (size_t c = 0; c < ch; ++c) {
            out[f * ch + c] = per_channel[c][delay_out + f];
        }
    }
    return out;
#endif
}

} // namespace livekit
