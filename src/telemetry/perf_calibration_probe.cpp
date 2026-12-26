// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "telemetry/perf_calibration_probe.h"

#include "api/environment/environment_factory.h"
#include "api/video/encoded_image.h"
#include "api/video/i420_buffer.h"
#include "api/video/video_frame.h"
#include "api/video_codecs/sdp_video_format.h"
#include "api/video_codecs/video_codec.h"
#include "api/video_codecs/video_decoder.h"
#include "api/video_codecs/video_decoder_factory.h"
#include "api/video_codecs/video_encoder.h"
#include "api/video_codecs/video_encoder_factory.h"
#include "libyuv.h"
#include "modules/video_coding/include/video_error_codes.h"
#include "rtc/webrtc_manager.h"
#include "telemetry/codec_timing_probe.h"
#include "telemetry/perf_platform.h"
#include "telemetry/thread_role_metrics.h"

#include <nlohmann/json.hpp>
#include <openssl/evp.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace livekit::telemetry {
namespace {

using Clock = std::chrono::steady_clock;

std::atomic<bool> g_probe_running{false};
std::mutex g_cache_mutex;
std::optional<PerfCalibrationReceipt> g_cached_receipt;

struct ScopedRunningFlag final {
    bool acquired = false;
    ScopedRunningFlag() noexcept {
        bool expected = false;
        acquired = g_probe_running.compare_exchange_strong(
            expected, true, std::memory_order_acq_rel);
    }
    ~ScopedRunningFlag() noexcept {
        if (acquired) {
            g_probe_running.store(false, std::memory_order_release);
        }
    }
};

std::string ComputeSha256Hex(const std::string& data) {
    std::array<unsigned char, 32> digest{};
    unsigned int digest_len = 0;
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(
        EVP_MD_CTX_new(), EVP_MD_CTX_free);
    if (!ctx ||
        EVP_DigestInit_ex(ctx.get(), EVP_sha256(), nullptr) != 1 ||
        EVP_DigestUpdate(ctx.get(), data.data(), data.size()) != 1 ||
        EVP_DigestFinal_ex(ctx.get(), digest.data(), &digest_len) != 1 ||
        digest_len != 32) {
        return {};
    }
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.resize(64);
    for (std::size_t i = 0; i < 32; ++i) {
        out[i * 2] = kHex[(digest[i] >> 4) & 0x0f];
        out[i * 2 + 1] = kHex[digest[i] & 0x0f];
    }
    return out;
}

struct IntCryptoBench {
    static constexpr std::size_t kBufBytes = 64u * 1024u;
    std::vector<std::uint8_t> buf;
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx{nullptr, EVP_MD_CTX_free};
    std::array<unsigned char, 32> digest{};
    std::uint64_t state = 0x9e3779b97f4a7c15ULL;

    void Allocate() {
        buf.resize(kBufBytes);
        for (std::size_t i = 0; i < buf.size(); ++i) {
            buf[i] = static_cast<std::uint8_t>((i * 131u + 17u) & 0xffu);
        }
        ctx.reset(EVP_MD_CTX_new());
    }

    std::uint64_t RunOneOp() noexcept {
        if (!ctx) return 0;
        unsigned int out_len = 0;
        if (EVP_DigestInit_ex(ctx.get(), EVP_sha256(), nullptr) != 1 ||
            EVP_DigestUpdate(ctx.get(), buf.data(), buf.size()) != 1 ||
            EVP_DigestFinal_ex(ctx.get(), digest.data(), &out_len) != 1) {
            return 0;
        }
        std::uint64_t x = state;
        for (int i = 0; i < 4; ++i) {
            std::uint64_t word = 0;
            std::memcpy(&word, digest.data() + static_cast<std::size_t>(i * 8), sizeof(word));
            x ^= word;
        }
        // 256 deterministic 64-bit integer mixing steps (branchless + data-dependent).
        for (int i = 0; i < 256; ++i) {
            x += 0x9e3779b97f4a7c15ULL;
            std::uint64_t z = x;
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
            x = z ^ (z >> 31);
        }
        state = x;
        buf[static_cast<std::size_t>(x) & (kBufBytes - 1u)] = static_cast<std::uint8_t>(x & 0xffu);
        return x;
    }

    void Release() noexcept {
        ctx.reset();
        std::vector<std::uint8_t>{}.swap(buf);
    }
};

struct Fp32MatBench {
    static constexpr std::size_t kN = 64u;
    static constexpr double kFlopsPerOp = 2.0 * static_cast<double>(kN * kN * kN); // 524,288 FLOPs
    std::vector<float> a;
    std::vector<float> b;
    std::vector<float> c;
    std::size_t iter = 0;

    void Allocate() {
        a.resize(kN * kN);
        b.resize(kN * kN);
        c.resize(kN * kN);
        for (std::size_t i = 0; i < kN * kN; ++i) {
            a[i] = 0.001f * static_cast<float>((i % 97u) + 1u);
            b[i] = 0.001f * static_cast<float>((i % 89u) + 1u);
            c[i] = 0.0f;
        }
    }

    std::uint64_t RunOneOp() noexcept {
        const float* ap = a.data();
        const float* bp = b.data();
        float* cp = c.data();
        for (std::size_t i = 0; i < kN; ++i) {
            float* c_row = cp + i * kN;
            const float* a_row = ap + i * kN;
            for (std::size_t j = 0; j < kN; ++j) {
                c_row[j] = 0.0f;
            }
            for (std::size_t k = 0; k < kN; ++k) {
                const float aik = a_row[k];
                const float* b_row = bp + k * kN;
                for (std::size_t j = 0; j < kN; j += 4) {
                    c_row[j + 0] += aik * b_row[j + 0];
                    c_row[j + 1] += aik * b_row[j + 1];
                    c_row[j + 2] += aik * b_row[j + 2];
                    c_row[j + 3] += aik * b_row[j + 3];
                }
            }
        }
        // Perturb one input slot per op to prevent dead-code / loop-invariant hoisting.
        const std::size_t idx = (iter++) & (kN - 1u);
        a[idx] = 0.001f + 0.999f * std::fmod(std::fabs(c[idx]), 1.0f);
        return static_cast<std::uint64_t>(std::fabs(c[idx]) * 1000.0f);
    }

    void Release() noexcept {
        std::vector<float>{}.swap(a);
        std::vector<float>{}.swap(b);
        std::vector<float>{}.swap(c);
    }
};

struct CpuBenchBuffers {
    static constexpr int kSrcW = 1920;
    static constexpr int kSrcH = 1080;
    static constexpr int kDstW = 1280;
    static constexpr int kDstH = 720;

    std::vector<std::uint8_t> src_y;
    std::vector<std::uint8_t> src_u;
    std::vector<std::uint8_t> src_v;
    std::vector<std::uint8_t> dst_y;
    std::vector<std::uint8_t> dst_u;
    std::vector<std::uint8_t> dst_v;
    std::vector<std::uint8_t> argb;

    void Allocate() {
        src_y.resize(kSrcW * kSrcH);
        src_u.resize((kSrcW / 2) * (kSrcH / 2));
        src_v.resize((kSrcW / 2) * (kSrcH / 2));
        dst_y.resize(kDstW * kDstH);
        dst_u.resize((kDstW / 2) * (kDstH / 2));
        dst_v.resize((kDstW / 2) * (kDstH / 2));
        argb.resize(kDstW * kDstH * 4);
        for (int y = 0; y < kSrcH; ++y) {
            for (int x = 0; x < kSrcW; ++x) {
                src_y[static_cast<std::size_t>(y * kSrcW + x)] =
                    static_cast<std::uint8_t>((x * 3 + y * 5) & 0xff);
            }
        }
        for (std::size_t i = 0; i < src_u.size(); ++i) {
            src_u[i] = static_cast<std::uint8_t>((i * 7 + 32) & 0xff);
            src_v[i] = static_cast<std::uint8_t>((i * 11 + 96) & 0xff);
        }
    }

    std::uint64_t RunOneOp() noexcept {
        libyuv::I420Scale(
            src_y.data(), kSrcW,
            src_u.data(), kSrcW / 2,
            src_v.data(), kSrcW / 2,
            kSrcW, kSrcH,
            dst_y.data(), kDstW,
            dst_u.data(), kDstW / 2,
            dst_v.data(), kDstW / 2,
            kDstW, kDstH,
            libyuv::kFilterLinear);
        libyuv::I420ToARGB(
            dst_y.data(), kDstW,
            dst_u.data(), kDstW / 2,
            dst_v.data(), kDstW / 2,
            argb.data(), kDstW * 4,
            kDstW, kDstH);
        return static_cast<std::uint64_t>(argb[0]) +
               static_cast<std::uint64_t>(argb[argb.size() / 2]) +
               static_cast<std::uint64_t>(argb.back());
    }

    void Release() noexcept {
        std::vector<std::uint8_t>{}.swap(src_y);
        std::vector<std::uint8_t>{}.swap(src_u);
        std::vector<std::uint8_t>{}.swap(src_v);
        std::vector<std::uint8_t>{}.swap(dst_y);
        std::vector<std::uint8_t>{}.swap(dst_u);
        std::vector<std::uint8_t>{}.swap(dst_v);
        std::vector<std::uint8_t>{}.swap(argb);
    }
};

std::atomic<std::uint64_t> g_dce_sink{0};

template <typename BenchT>
double RunSingleCoreOpsPerSec(
    std::uint32_t measure_ms,
    const std::function<bool()>& should_abort) {
    if (should_abort && should_abort()) return 0.0;
    detail::ScopedPerfCorePreference pcore_guard;
    BenchT buf;
    buf.Allocate();
    const auto warmup_end = Clock::now() + std::chrono::milliseconds(20);
    std::uint64_t sink = 0;
    while (Clock::now() < warmup_end) {
        if (should_abort && should_abort()) {
            g_dce_sink.fetch_add(sink, std::memory_order_relaxed);
            buf.Release();
            return 0.0;
        }
        sink += buf.RunOneOp();
    }
    const auto t0 = Clock::now();
    const auto end = t0 + std::chrono::milliseconds((std::max)(std::uint32_t{40}, measure_ms));
    std::uint64_t ops = 0;
    while (Clock::now() < end) {
        if (should_abort && should_abort()) break;
        sink += buf.RunOneOp();
        ++ops;
    }
    const double elapsed_s = std::chrono::duration<double>(Clock::now() - t0).count();
    g_dce_sink.fetch_add(sink, std::memory_order_relaxed);
    buf.Release();
    if (should_abort && should_abort()) return 0.0;
    return (elapsed_s > 1e-6 && ops > 0) ? (static_cast<double>(ops) / elapsed_s) : 0.0;
}

template <typename BenchT>
double RunMultiCoreOpsPerSec(
    std::uint32_t logical_cores,
    std::uint32_t measure_ms,
    const std::function<bool()>& should_abort) {
    if (should_abort && should_abort()) return 0.0;
    const std::uint32_t workers_count = std::clamp(logical_cores, std::uint32_t{1}, std::uint32_t{64});
    const auto dur_ms = (std::max)(std::uint32_t{40}, measure_ms);
    std::atomic<std::uint32_t> ready{0};
    std::atomic<bool> go{false};
    std::atomic<bool> stop{false};
    std::atomic<std::uint64_t> total_ops{0};
    std::vector<std::thread> threads;
    threads.reserve(workers_count);
    for (std::uint32_t i = 0; i < workers_count; ++i) {
        threads.emplace_back([&] {
            BenchT buf;
            buf.Allocate();
            // Warm up each thread before synchronized start.
            std::uint64_t sink = buf.RunOneOp();
            ready.fetch_add(1, std::memory_order_release);
            while (!go.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            std::uint64_t ops = 0;
            while (!stop.load(std::memory_order_acquire)) {
                sink += buf.RunOneOp();
                ++ops;
            }
            total_ops.fetch_add(ops, std::memory_order_relaxed);
            g_dce_sink.fetch_add(sink, std::memory_order_relaxed);
            buf.Release();
        });
    }
    while (ready.load(std::memory_order_acquire) < workers_count) {
        std::this_thread::yield();
    }
    const auto t0 = Clock::now();
    const auto deadline = t0 + std::chrono::milliseconds(dur_ms);
    go.store(true, std::memory_order_release);
    while (Clock::now() < deadline) {
        if (should_abort && should_abort()) break;
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - Clock::now());
        if (remaining.count() <= 0) break;
        std::this_thread::sleep_for(
            (std::min)(remaining, std::chrono::milliseconds{10}));
    }
    stop.store(true, std::memory_order_release);
    const double elapsed_s = std::chrono::duration<double>(Clock::now() - t0).count();
    for (auto& t : threads) {
        if (t.joinable()) t.join();
    }
    if (should_abort && should_abort()) return 0.0;
    const auto ops = total_ops.load(std::memory_order_relaxed);
    return (elapsed_s > 1e-6 && ops > 0) ? (static_cast<double>(ops) / elapsed_s) : 0.0;
}

class CalibrationEncodedCollector final : public webrtc::EncodedImageCallback {
public:
    struct Packet {
        std::vector<std::uint8_t> bytes;
        std::uint32_t rtp_ts = 0;
        webrtc::VideoFrameType frame_type = webrtc::VideoFrameType::kVideoFrameDelta;
    };

    std::vector<Packet> packets;
    std::uint64_t encoded_count = 0;

    Result OnEncodedImage(
        const webrtc::EncodedImage& image,
        const webrtc::CodecSpecificInfo*) override {
        ++encoded_count;
        if (packets.size() < 90 && image.data() && image.size() > 0 && image.size() <= 4u * 1024u * 1024u) {
            Packet pkt;
            pkt.bytes.assign(image.data(), image.data() + image.size());
            pkt.rtp_ts = image.RtpTimestamp();
            pkt.frame_type = image._frameType;
            packets.push_back(std::move(pkt));
        }
        return Result(Result::OK);
    }

    void Release() noexcept {
        std::vector<Packet>{}.swap(packets);
    }
};

class CalibrationDecodedCounter final : public webrtc::DecodedImageCallback {
public:
    std::uint64_t decoded_count = 0;

    int32_t Decoded(webrtc::VideoFrame&) override {
        ++decoded_count;
        return 0;
    }
    int32_t Decoded(webrtc::VideoFrame&, int64_t) override {
        ++decoded_count;
        return 0;
    }
    void Decoded(webrtc::VideoFrame&, std::optional<int32_t>, std::optional<uint8_t>) override {
        ++decoded_count;
    }
};

void RunMediaBench(
    PerfCalibrationReceipt& receipt,
    std::uint32_t frame_count,
    const std::function<bool()>& should_abort) {
    if (should_abort && should_abort()) return;
    CodecTimingProbe::ScopedSuppress suppress(CodecTimingProbe::Global());
    const auto frames_target = std::clamp(frame_count, std::uint32_t{10}, std::uint32_t{90});
    auto env = webrtc::CreateEnvironment();

    auto enc_factory = livekit::CreateVideoEncoderFactory();
    auto dec_factory = livekit::CreateVideoDecoderFactory();
    if (!enc_factory || !dec_factory) return;

    const auto enc_formats = enc_factory->GetSupportedFormats();
    webrtc::SdpVideoFormat chosen_format("VP8");
    webrtc::VideoCodecType codec_type = webrtc::kVideoCodecVP8;
    bool found_h264 = false;
    bool found_vp8 = false;
    webrtc::SdpVideoFormat h264_fmt("H264");
    webrtc::SdpVideoFormat vp8_fmt("VP8");
    for (const auto& f : enc_formats) {
        if (!found_h264 && f.name == "H264") {
            h264_fmt = f;
            found_h264 = true;
        } else if (!found_vp8 && f.name == "VP8") {
            vp8_fmt = f;
            found_vp8 = true;
        }
    }

    std::unique_ptr<webrtc::VideoEncoder> encoder;
    if (found_h264) {
        encoder = enc_factory->Create(env, h264_fmt);
        if (encoder) {
            webrtc::VideoCodec codec;
            codec.codecType = webrtc::kVideoCodecH264;
            codec.width = 1920;
            codec.height = 1080;
            codec.maxFramerate = 30;
            codec.startBitrate = 2500;
            codec.maxBitrate = 4000;
            codec.minBitrate = 300;
            codec.active = true;
            codec.numberOfSimulcastStreams = 0;
            codec.mode = webrtc::VideoCodecMode::kRealtimeVideo;
            codec.SetScalabilityMode(webrtc::ScalabilityMode::kL1T1);
            *codec.H264() = webrtc::VideoEncoder::GetDefaultH264Settings();
            codec.H264()->numberOfTemporalLayers = 1;
            const webrtc::VideoEncoder::Settings settings(
                webrtc::VideoEncoder::Capabilities(false), 1, 1200);
            if (encoder->InitEncode(&codec, settings) == WEBRTC_VIDEO_CODEC_OK) {
                chosen_format = h264_fmt;
                codec_type = webrtc::kVideoCodecH264;
            } else {
                encoder->Release();
                encoder.reset();
            }
        }
    }
    if (!encoder && found_vp8) {
        encoder = enc_factory->Create(env, vp8_fmt);
        if (encoder) {
            webrtc::VideoCodec codec;
            codec.codecType = webrtc::kVideoCodecVP8;
            codec.width = 1920;
            codec.height = 1080;
            codec.maxFramerate = 30;
            codec.startBitrate = 2500;
            codec.maxBitrate = 4000;
            codec.minBitrate = 300;
            codec.active = true;
            codec.numberOfSimulcastStreams = 0;
            codec.mode = webrtc::VideoCodecMode::kRealtimeVideo;
            codec.SetScalabilityMode(webrtc::ScalabilityMode::kL1T1);
            *codec.VP8() = webrtc::VideoEncoder::GetDefaultVp8Settings();
            codec.VP8()->numberOfTemporalLayers = 1;
            const webrtc::VideoEncoder::Settings settings(
                webrtc::VideoEncoder::Capabilities(false), 1, 1200);
            if (encoder->InitEncode(&codec, settings) == WEBRTC_VIDEO_CODEC_OK) {
                chosen_format = vp8_fmt;
                codec_type = webrtc::kVideoCodecVP8;
            } else {
                encoder->Release();
                encoder.reset();
            }
        }
    }
    if (!encoder) return;

    receipt.media_codec = codec_type == webrtc::kVideoCodecH264 ? "H264" : "VP8";
    const auto enc_info = encoder->GetEncoderInfo();
    receipt.hw_encode_used = enc_info.is_hardware_accelerated;
    receipt.encode_impl = CodecImplKindName(
        ClassifyCodecImpl(enc_info.implementation_name.c_str(), enc_info.is_hardware_accelerated));

    // Pre-generate 4 dynamic-pattern 1080p I420 frames and rotate through them.
    constexpr int kW = 1920;
    constexpr int kH = 1080;
    std::array<webrtc::scoped_refptr<webrtc::I420Buffer>, 4> buffers;
    for (int f = 0; f < 4; ++f) {
        buffers[f] = webrtc::I420Buffer::Create(kW, kH);
        std::uint8_t* y_ptr = buffers[f]->MutableDataY();
        const int y_stride = buffers[f]->StrideY();
        for (int y = 0; y < kH; ++y) {
            for (int x = 0; x < kW; ++x) {
                y_ptr[y * y_stride + x] = static_cast<std::uint8_t>((x + y * 2 + f * 61) & 0xff);
            }
        }
        std::uint8_t* u_ptr = buffers[f]->MutableDataU();
        std::uint8_t* v_ptr = buffers[f]->MutableDataV();
        const int u_stride = buffers[f]->StrideU();
        const int v_stride = buffers[f]->StrideV();
        for (int y = 0; y < kH / 2; ++y) {
            std::memset(u_ptr + y * u_stride, 64 + f * 35, static_cast<std::size_t>(kW / 2));
            std::memset(v_ptr + y * v_stride, 180 - f * 29, static_cast<std::size_t>(kW / 2));
        }
    }

    CalibrationEncodedCollector collector;
    encoder->RegisterEncodeCompleteCallback(&collector);
    const std::vector<webrtc::VideoFrameType> keyframe_req{webrtc::VideoFrameType::kVideoFrameKey};
    const std::vector<webrtc::VideoFrameType> delta_req{webrtc::VideoFrameType::kVideoFrameDelta};

    const auto enc_t0 = Clock::now();
    bool aborted = false;
    for (std::uint32_t i = 0; i < frames_target; ++i) {
        if (should_abort && should_abort()) {
            aborted = true;
            break;
        }
        auto frame = webrtc::VideoFrame::Builder()
            .set_video_frame_buffer(buffers[i % 4])
            .set_timestamp_rtp(90000u + i * 3000u)
            .set_timestamp_us(static_cast<std::int64_t>(i) * 33333)
            .build();
        encoder->Encode(frame, (i % 30 == 0) ? &keyframe_req : &delta_req);
    }
    const double enc_s = std::chrono::duration<double>(Clock::now() - enc_t0).count();
    encoder->RegisterEncodeCompleteCallback(nullptr);
    encoder->Release();
    encoder.reset();
    for (auto& b : buffers) b = nullptr;

    if (aborted || (should_abort && should_abort())) {
        collector.Release();
        return;
    }

    if (enc_s > 1e-6 && collector.encoded_count > 0) {
        receipt.hw_encode_max_fps_1080p =
            static_cast<double>(collector.encoded_count) / enc_s;
    }

    if (!collector.packets.empty()) {
        auto decoder = dec_factory->Create(env, chosen_format);
        if (decoder) {
            webrtc::VideoDecoder::Settings dec_settings;
            dec_settings.set_codec_type(codec_type);
            dec_settings.set_max_render_resolution({kW, kH});
            dec_settings.set_number_of_cores(1);
            if (decoder->Configure(dec_settings)) {
                const auto dec_info = decoder->GetDecoderInfo();
                receipt.hw_decode_used = dec_info.is_hardware_accelerated;
                receipt.decode_impl = CodecImplKindName(
                    ClassifyCodecImpl(dec_info.implementation_name.c_str(), dec_info.is_hardware_accelerated));
                CalibrationDecodedCounter decoded_counter;
                decoder->RegisterDecodeCompleteCallback(&decoded_counter);
                const auto dec_t0 = Clock::now();
                for (std::size_t i = 0; i < collector.packets.size(); ++i) {
                    if (should_abort && should_abort()) {
                        aborted = true;
                        break;
                    }
                    const auto& pkt = collector.packets[i];
                    webrtc::EncodedImage image;
                    image.SetEncodedData(
                        webrtc::EncodedImageBuffer::Create(pkt.bytes.data(), pkt.bytes.size()));
                    image.SetRtpTimestamp(pkt.rtp_ts);
                    image._frameType = pkt.frame_type;
                    image._encodedWidth = kW;
                    image._encodedHeight = kH;
                    decoder->Decode(image, static_cast<std::int64_t>(i) * 33);
                }
                const double dec_s = std::chrono::duration<double>(Clock::now() - dec_t0).count();
                decoder->RegisterDecodeCompleteCallback(nullptr);
                if (!aborted && dec_s > 1e-6 && decoded_counter.decoded_count > 0) {
                    receipt.hw_decode_max_fps_1080p =
                        static_cast<double>(decoded_counter.decoded_count) / dec_s;
                }
            }
            decoder->Release();
            decoder.reset();
        }
    }
    collector.Release();
}

nlohmann::json BuildReceiptJsonWithoutHash(const PerfCalibrationReceipt& r) {
    return {
        {"schema_version", r.schema_version},
        {"probe_algo_version", r.probe_algo_version},
        {"status", r.status},
        {"confidence", r.confidence},
        {"cpu_model", r.cpu_model},
        {"logical_cores", r.logical_cores},
        {"p_cores", r.p_cores},
        {"e_cores", r.e_cores},
        {"hybrid_topology", r.hybrid_topology},
        {"topology_tier", r.topology_tier},
        {"cpu_nominal_mhz", r.cpu_nominal_mhz},
        {"cpu_freq_mhz_at_cal", r.cpu_freq_mhz_at_cal},
        {"cpu_max_mhz_at_cal", r.cpu_max_mhz_at_cal},
        {"cpu_freq_ratio_at_cal", r.cpu_freq_ratio_at_cal},
        {"gpu_model", r.gpu_model},
        {"gpu_vendor_id", r.gpu_vendor_id},
        {"gpu_device_id", r.gpu_device_id},
        {"gpu_dedicated_vram_mib", r.gpu_dedicated_vram_mib},
        {"render_backend", r.render_backend},
        {"ac_power_status", r.ac_power_status},
        {"cpu_sc_ops_per_sec", r.cpu_sc_ops_per_sec},
        {"cpu_mc_ops_per_sec", r.cpu_mc_ops_per_sec},
        {"cpu_mc_sc_ratio", r.cpu_mc_sc_ratio},
        {"cpu_int_sc_ops_per_sec", r.cpu_int_sc_ops_per_sec},
        {"cpu_int_mc_ops_per_sec", r.cpu_int_mc_ops_per_sec},
        {"cpu_fp_sc_gflops", r.cpu_fp_sc_gflops},
        {"cpu_fp_mc_gflops", r.cpu_fp_mc_gflops},
        {"gpu_probe_supported", r.gpu_probe_supported},
        {"gpu_render_mpix_per_sec", r.gpu_render_mpix_per_sec},
        {"gpu_shader_bench_supported", r.gpu_shader_bench_supported},
        {"gpu_shader_gflops", r.gpu_shader_gflops},
        {"gpu_tex_gpix_per_sec", r.gpu_tex_gpix_per_sec},
        {"media_codec", r.media_codec},
        {"hw_encode_max_fps_1080p", r.hw_encode_max_fps_1080p},
        {"hw_encode_used", r.hw_encode_used},
        {"encode_impl", r.encode_impl},
        {"hw_decode_max_fps_1080p", r.hw_decode_max_fps_1080p},
        {"hw_decode_used", r.hw_decode_used},
        {"decode_impl", r.decode_impl},
        {"total_elapsed_ms", r.total_elapsed_ms},
    };
}

} // namespace

PerfCalibrationReceipt RunPerfCalibrationProbe(const PerfCalibrationOptions& options) {
    const auto is_busy = [&options]() -> bool {
        return options.is_busy_predicate && options.is_busy_predicate();
    };
    PerfCalibrationReceipt receipt;
    if (is_busy()) {
        receipt.status = "BUSY_IN_MEETING";
        receipt.confidence = "UNKNOWN";
        receipt.receipt_sha256 = ComputeSha256Hex(BuildReceiptJsonWithoutHash(receipt).dump());
        return receipt;
    }

    ScopedRunningFlag running_guard;
    if (!running_guard.acquired) {
        receipt.status = "ALREADY_RUNNING";
        receipt.confidence = "UNKNOWN";
        receipt.receipt_sha256 = ComputeSha256Hex(BuildReceiptJsonWithoutHash(receipt).dump());
        return receipt;
    }

    const auto start = Clock::now();
    const bool has_timeout = options.timeout_ms > 0;
    const auto deadline = has_timeout
        ? (start + std::chrono::milliseconds(options.timeout_ms))
        : (Clock::time_point::max)();
    std::atomic<int> abort_reason{0}; // 0=none, 1=busy, 2=timed_out
    const std::function<bool()> should_abort = [&]() -> bool {
        if (abort_reason.load(std::memory_order_acquire) != 0) {
            return true;
        }
        if (is_busy()) {
            int expected = 0;
            abort_reason.compare_exchange_strong(expected, 1, std::memory_order_acq_rel);
            return true;
        }
        if (has_timeout && Clock::now() >= deadline) {
            int expected = 0;
            abort_reason.compare_exchange_strong(expected, 2, std::memory_order_acq_rel);
            return true;
        }
        return false;
    };
    const auto make_aborted_receipt = [&]() {
        PerfCalibrationReceipt aborted;
        aborted.status = (abort_reason.load(std::memory_order_acquire) == 2)
            ? "TIMED_OUT"
            : "BUSY_IN_MEETING";
        aborted.confidence = "UNKNOWN";
        aborted.total_elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            Clock::now() - start).count();
        aborted.receipt_sha256 = ComputeSha256Hex(BuildReceiptJsonWithoutHash(aborted).dump());
        return aborted;
    };

    const auto topo = ThreadRoleMetricsRegistry::Instance().Topology();
    const auto identity = detail::PlatformQueryHostIdentity();
    const auto freq = detail::PlatformQueryCpuFrequency();
    receipt.cpu_model = identity.cpu_model;
    receipt.logical_cores = topo.logical_cores > 0 ? topo.logical_cores : 1u;
    receipt.p_cores = topo.p_cores;
    receipt.e_cores = topo.e_cores;
    receipt.hybrid_topology = topo.hybrid_detected;
    receipt.topology_tier = topo.tier;
    receipt.ac_power_status = identity.ac_power_status;
    receipt.cpu_nominal_mhz = identity.cpu_nominal_mhz;
    if (freq.valid) {
        receipt.cpu_freq_mhz_at_cal = freq.current_mhz;
        receipt.cpu_max_mhz_at_cal = freq.max_mhz;
        receipt.cpu_freq_ratio_at_cal = freq.freq_ratio;
    }

    if (should_abort()) return make_aborted_receipt();

    bool partial = false;
    if (options.run_cpu) {
        const auto sub_sc_ms = (std::max)(std::uint32_t{80}, options.cpu_sc_measure_ms / 3u);
        const auto sub_mc_ms = (std::max)(std::uint32_t{80}, options.cpu_mc_measure_ms / 3u);
        receipt.cpu_sc_ops_per_sec = RunSingleCoreOpsPerSec<CpuBenchBuffers>(
            sub_sc_ms, should_abort);
        if (should_abort()) return make_aborted_receipt();
        receipt.cpu_mc_ops_per_sec = RunMultiCoreOpsPerSec<CpuBenchBuffers>(
            receipt.logical_cores, sub_mc_ms, should_abort);
        if (should_abort()) return make_aborted_receipt();
        receipt.cpu_int_sc_ops_per_sec = RunSingleCoreOpsPerSec<IntCryptoBench>(
            sub_sc_ms, should_abort);
        if (should_abort()) return make_aborted_receipt();
        receipt.cpu_int_mc_ops_per_sec = RunMultiCoreOpsPerSec<IntCryptoBench>(
            receipt.logical_cores, sub_mc_ms, should_abort);
        if (should_abort()) return make_aborted_receipt();
        const double fp_sc_ops = RunSingleCoreOpsPerSec<Fp32MatBench>(
            sub_sc_ms, should_abort);
        if (should_abort()) return make_aborted_receipt();
        const double fp_mc_ops = RunMultiCoreOpsPerSec<Fp32MatBench>(
            receipt.logical_cores, sub_mc_ms, should_abort);
        if (should_abort()) return make_aborted_receipt();
        receipt.cpu_fp_sc_gflops = (fp_sc_ops * Fp32MatBench::kFlopsPerOp) / 1e9;
        receipt.cpu_fp_mc_gflops = (fp_mc_ops * Fp32MatBench::kFlopsPerOp) / 1e9;

        if (receipt.cpu_sc_ops_per_sec > 1e-6) {
            receipt.cpu_mc_sc_ratio = receipt.cpu_mc_ops_per_sec / receipt.cpu_sc_ops_per_sec;
        } else {
            partial = true;
        }
        if (receipt.cpu_int_sc_ops_per_sec <= 1e-6 || receipt.cpu_fp_sc_gflops <= 1e-6) {
            partial = true;
        }
    }

    if (options.run_gpu) {
        if (should_abort()) return make_aborted_receipt();
        const auto gpu = options.gpu_bench_hook
            ? options.gpu_bench_hook()
            : detail::PlatformRunDefaultGpuBench();
        if (should_abort()) return make_aborted_receipt();
        receipt.gpu_probe_supported = gpu.supported;
        receipt.gpu_render_mpix_per_sec = gpu.render_mpix_per_sec;
        receipt.gpu_shader_bench_supported = gpu.shader_bench_supported;
        receipt.gpu_shader_gflops = gpu.shader_gflops;
        receipt.gpu_tex_gpix_per_sec = gpu.tex_gpix_per_sec;
        receipt.gpu_vendor_id = gpu.vendor_id;
        receipt.gpu_device_id = gpu.device_id;
        receipt.gpu_dedicated_vram_mib = gpu.dedicated_vram_mib;
        receipt.render_backend = gpu.backend;
        receipt.gpu_model = gpu.gpu_model;
        if (!gpu.supported) partial = true;
    }

    if (options.run_media) {
        if (should_abort()) return make_aborted_receipt();
        RunMediaBench(receipt, options.media_frame_count, should_abort);
        if (should_abort()) return make_aborted_receipt();
        if (receipt.hw_encode_max_fps_1080p <= 0.0) partial = true;
    }

    if (should_abort()) return make_aborted_receipt();

    receipt.total_elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        Clock::now() - start).count();

    if (receipt.ac_power_status == "BATTERY") {
        receipt.confidence = "DEGRADED_BATTERY";
    } else if (partial) {
        receipt.confidence = "MEDIUM";
    } else {
        receipt.confidence = "HIGH";
    }
    receipt.status = partial ? "PARTIAL" : "OK";
    receipt.receipt_sha256 = ComputeSha256Hex(BuildReceiptJsonWithoutHash(receipt).dump());

    SetCachedPerfCalibrationReceipt(receipt);
    return receipt;
}

std::optional<PerfCalibrationReceipt> CachedPerfCalibrationReceipt() {
    std::lock_guard<std::mutex> lock(g_cache_mutex);
    return g_cached_receipt;
}

void SetCachedPerfCalibrationReceipt(const PerfCalibrationReceipt& receipt) {
    std::lock_guard<std::mutex> lock(g_cache_mutex);
    g_cached_receipt = receipt;
}

void ClearCachedPerfCalibrationReceipt() {
    std::lock_guard<std::mutex> lock(g_cache_mutex);
    g_cached_receipt.reset();
}

std::string PerfCalibrationReceiptToJson(const PerfCalibrationReceipt& receipt) {
    auto doc = BuildReceiptJsonWithoutHash(receipt);
    doc["receipt_sha256"] = receipt.receipt_sha256.empty()
        ? ComputeSha256Hex(doc.dump())
        : receipt.receipt_sha256;
    return doc.dump();
}

} // namespace livekit::telemetry
