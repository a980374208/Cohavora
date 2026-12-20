// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "audio_resampler.h"

#include "audio_pcm_simd.h"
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
              io_ratio, kStreamingRequestFrames, this)) {
        fifo.reserve(2048);
    }

    size_t available() const noexcept {
        return fifo.size() - read_offset;
    }

    void push(float sample) {
        fifo.push_back(sample);
    }

    void pushBlock(const float* samples, size_t count) {
        if (count == 0) return;
        const size_t old_size = fifo.size();
        fifo.resize(old_size + count);
        std::memcpy(fifo.data() + old_size, samples, count * sizeof(float));
    }

    void compactIfNeeded() {
        if (read_offset == 0) return;
        if (read_offset >= fifo.size()) {
            fifo.clear();
            read_offset = 0;
        } else if (read_offset >= 1024 && read_offset * 2 >= fifo.size()) {
            const size_t rem = fifo.size() - read_offset;
            std::memmove(fifo.data(), fifo.data() + read_offset, rem * sizeof(float));
            fifo.resize(rem);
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

    std::vector<float> scratch_in_float;
    std::vector<float> scratch_out_float;

    size_t maxOutputFramesFor(size_t input_frames) const noexcept {
        if (input_frames == 0 || input_rate <= 0 || output_rate <= 0) {
            return 0;
        }
        if (input_rate == output_rate) {
            return input_frames;
        }
        return static_cast<size_t>(
            std::ceil(static_cast<double>(input_frames) * static_cast<double>(output_rate) /
                      static_cast<double>(input_rate))) + 64;
    }

    size_t processFloatInto(
        const float* input,
        size_t input_frames,
        float* output,
        size_t output_capacity_frames) {
        if (input_frames == 0 || !input || !output || output_capacity_frames == 0) return 0;
        const size_t ch = static_cast<size_t>(channels);
        if (input_rate == output_rate || !soxr) {
            const size_t copy_frames = (std::min)(input_frames, output_capacity_frames);
            std::memcpy(output, input, copy_frames * ch * sizeof(float));
            return copy_frames;
        }
        size_t odone = 0;
        soxr_error_t err = soxr_process(
            soxr,
            input,
            input_frames,
            nullptr,
            output,
            output_capacity_frames,
            &odone);
        if (err != nullptr) {
            throw std::runtime_error("AudioResampler libsoxr process error");
        }
        return odone;
    }

    std::vector<float> processFloat(const float* input, size_t input_frames) {
        if (input_frames == 0 || !input) return {};
        const size_t ch = static_cast<size_t>(channels);
        if (input_rate == output_rate || !soxr) {
            return std::vector<float>(input, input + input_frames * ch);
        }
        const size_t cap_frames = maxOutputFramesFor(input_frames);
        std::vector<float> output(cap_frames * ch);
        const size_t odone = processFloatInto(input, input_frames, output.data(), cap_frames);
        output.resize(odone * ch);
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
    std::vector<float> scratch_in_float;
    std::vector<float> scratch_out_float;
    std::vector<float> per_channel_flat;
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
        const size_t default_in_samples = static_cast<size_t>(in_rate / 50) * static_cast<size_t>(ch);
        const size_t default_out_samples = (static_cast<size_t>(out_rate / 50) + 64) * static_cast<size_t>(ch);
        if (scratch_in_float.capacity() < default_in_samples) {
            scratch_in_float.reserve(default_in_samples);
        }
        if (scratch_out_float.capacity() < default_out_samples) {
            scratch_out_float.reserve(default_out_samples);
        }
        if (per_channel_flat.capacity() < default_out_samples) {
            per_channel_flat.reserve(default_out_samples);
        }
        if (in_rate == out_rate) {
            return;
        }
        channel_states.reserve(static_cast<size_t>(ch));
        for (int c = 0; c < ch; ++c) {
            channel_states.push_back(std::make_unique<ChannelResamplerState>(io_ratio));
        }
    }

    size_t maxOutputFramesFor(size_t input_frames) const noexcept {
        if (input_frames == 0 || input_rate <= 0 || output_rate <= 0) {
            return 0;
        }
        if (input_rate == output_rate) {
            return input_frames;
        }
        const size_t buffered = channel_states.empty() ? 0 : channel_states[0]->available();
        const size_t total_in = buffered + input_frames;
        if (total_in <= kStreamingReserveFrames) {
            return static_cast<size_t>(
                std::ceil(static_cast<double>(input_frames) / io_ratio)) + 16;
        }
        return static_cast<size_t>(
            std::floor(static_cast<double>(total_in - kStreamingReserveFrames) / io_ratio)) + 16;
    }

    void clearState() {
        pending_output_frames = 0.0;
        queued_tail_frames = 0;
        produced_for_current_stream = 0.0;
        for (auto& st : channel_states) {
            st->clear();
        }
    }

    size_t processFloatInto(
        const float* input,
        size_t input_frames,
        float* output,
        size_t output_capacity_frames) {
        if (!input || input_frames == 0 || !output || output_capacity_frames == 0) {
            return 0;
        }
        const size_t ch_count = static_cast<size_t>(channels);
        if (input_rate == output_rate) {
            const size_t copy_frames = (std::min)(input_frames, output_capacity_frames);
            std::memcpy(output, input, copy_frames * ch_count * sizeof(float));
            return copy_frames;
        }

        if (ch_count == 1) {
            channel_states[0]->pushBlock(input, input_frames);
        } else {
            for (size_t c = 0; c < ch_count; ++c) {
                auto& fifo = channel_states[c]->fifo;
                const size_t old_sz = fifo.size();
                fifo.resize(old_sz + input_frames);
                float* dst = fifo.data() + old_sz;
                for (size_t f = 0; f < input_frames; ++f) {
                    dst[f] = input[f * ch_count + c];
                }
            }
        }
        queued_tail_frames += input_frames;

        // Keep at least kStreamingReserveFrames of lookahead in the FIFO so
        // SincResampler::Run() never zero-pads mid-stream.
        const size_t avail_frames = channel_states[0]->available();
        if (avail_frames <= kStreamingReserveFrames) {
            return 0;
        }

        const size_t consumable_in = avail_frames - kStreamingReserveFrames;
        const size_t out_frames = (std::min)(
            output_capacity_frames,
            static_cast<size_t>(std::floor(static_cast<double>(consumable_in) / io_ratio)));
        if (out_frames == 0) {
            return 0;
        }

        auto resample_channel = [&](ChannelResamplerState& st, float* dst, size_t max_frames) -> size_t {
            st.flushing = false;
            size_t produced = 0;
            // Bulk SIMD SincResampler path while well above lookahead + 1 request block.
            constexpr size_t kBulkSafeThreshold = kStreamingReserveFrames + kStreamingRequestFrames;
            while (produced < max_frames) {
                const size_t cur_avail = st.available();
                if (cur_avail < kStreamingReserveFrames) {
                    break;
                }
                if (cur_avail >= kBulkSafeThreshold) {
                    const size_t safe_in = cur_avail - kBulkSafeThreshold;
                    const size_t safe_out = (std::max)(
                        size_t{1},
                        static_cast<size_t>(std::floor(static_cast<double>(safe_in) / io_ratio)));
                    const size_t batch = (std::min)(max_frames - produced, safe_out);
                    st.resampler->Resample(batch, dst + produced);
                    produced += batch;
                } else {
                    st.resampler->Resample(1, dst + produced);
                    ++produced;
                }
            }
            return produced;
        };

        if (ch_count == 1) {
            const size_t actual_out = resample_channel(*channel_states[0], output, out_frames);
            produced_for_current_stream += static_cast<double>(actual_out);
            return actual_out;
        }

        per_channel_flat.resize(ch_count * out_frames);
        const size_t actual_out = resample_channel(*channel_states[0], per_channel_flat.data(), out_frames);
        for (size_t c = 1; c < ch_count; ++c) {
            float* ch_dst = per_channel_flat.data() + c * out_frames;
            const size_t ch_produced = resample_channel(*channel_states[c], ch_dst, actual_out);
            if (ch_produced < actual_out) {
                channel_states[c]->resampler->Resample(actual_out - ch_produced, ch_dst + ch_produced);
            }
        }

        produced_for_current_stream += static_cast<double>(actual_out);
        for (size_t f = 0; f < actual_out; ++f) {
            for (size_t c = 0; c < ch_count; ++c) {
                output[f * ch_count + c] = per_channel_flat[c * out_frames + f];
            }
        }
        return actual_out;
    }

    std::vector<float> processFloat(const float* input, size_t input_frames) {
        if (!input || input_frames == 0) {
            return {};
        }
        const size_t ch_count = static_cast<size_t>(channels);
        if (input_rate == output_rate) {
            return std::vector<float>(input, input + input_frames * ch_count);
        }
        const size_t cap = maxOutputFramesFor(input_frames);
        std::vector<float> interleaved(cap * ch_count);
        const size_t actual_out = processFloatInto(input, input_frames, interleaved.data(), cap);
        interleaved.resize(actual_out * ch_count);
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

size_t AudioResampler::maxOutputFramesForInput(size_t input_frames_per_channel) const noexcept {
    return impl_ ? impl_->maxOutputFramesFor(input_frames_per_channel) : 0;
}

size_t AudioResampler::processFloatInto(
    const float* interleaved_input,
    size_t input_frames_per_channel,
    float* interleaved_output,
    size_t output_capacity_frames) {
    if (!interleaved_input || input_frames_per_channel == 0 ||
        !interleaved_output || output_capacity_frames == 0) {
        return 0;
    }
    return impl_->processFloatInto(
        interleaved_input, input_frames_per_channel, interleaved_output, output_capacity_frames);
}

size_t AudioResampler::processInt16Into(
    const int16_t* interleaved_input,
    size_t input_frames_per_channel,
    int16_t* interleaved_output,
    size_t output_capacity_frames) {
    if (!interleaved_input || input_frames_per_channel == 0 ||
        !interleaved_output || output_capacity_frames == 0) {
        return 0;
    }
    const size_t ch = static_cast<size_t>(num_channels_);
    if (input_sample_rate_ == output_sample_rate_) {
        const size_t copy_frames = (std::min)(input_frames_per_channel, output_capacity_frames);
        std::memcpy(interleaved_output, interleaved_input, copy_frames * ch * sizeof(int16_t));
        return copy_frames;
    }
    const size_t total_in = input_frames_per_channel * ch;
    impl_->scratch_in_float.resize(total_in);
    cohavora::simd::S16ToFloatNormalized(interleaved_input, impl_->scratch_in_float.data(), total_in);

    impl_->scratch_out_float.resize(output_capacity_frames * ch);
    const size_t out_frames = impl_->processFloatInto(
        impl_->scratch_in_float.data(),
        input_frames_per_channel,
        impl_->scratch_out_float.data(),
        output_capacity_frames);
    if (out_frames > 0) {
        cohavora::simd::FloatNormalizedToS16(
            impl_->scratch_out_float.data(), interleaved_output, out_frames * ch);
    }
    return out_frames;
}

std::vector<int16_t> AudioResampler::resample(
    const int16_t* interleaved_input, size_t input_frames_per_channel) {
    if (!interleaved_input || input_frames_per_channel == 0) {
        return {};
    }
    const size_t ch = static_cast<size_t>(num_channels_);
    const size_t total_samples = input_frames_per_channel * ch;
    if (input_sample_rate_ == output_sample_rate_) {
        return std::vector<int16_t>(interleaved_input, interleaved_input + total_samples);
    }
    const size_t cap = maxOutputFramesForInput(input_frames_per_channel);
    std::vector<int16_t> out(cap * ch);
    const size_t produced = processInt16Into(interleaved_input, input_frames_per_channel, out.data(), cap);
    out.resize(produced * ch);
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
