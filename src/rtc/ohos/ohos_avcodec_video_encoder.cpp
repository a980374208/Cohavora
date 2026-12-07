// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "ohos_avcodec_video_encoder.h"

#include "ohos_avcodec_video_decoder.h"
#include "ohos_log.h"
#include "ohos_native_frame_painter.h"
#include "render/api/render_backend_api.h"
#include "rtc/video_frame.h"

#include "api/video/encoded_image.h"
#include "api/video/i420_buffer.h"
#include "api/video/nv12_buffer.h"
#include "api/video_codecs/h264_profile_level_id.h"
#include "api/video_codecs/video_encoder_software_fallback_wrapper.h"
#include "common_video/h264/h264_bitstream_parser.h"
#include "common_video/h264/h264_common.h"
#include "libyuv/convert.h"
#include "libyuv/planar_functions.h"
#include "modules/video_coding/codecs/h264/include/h264.h"
#include "modules/video_coding/include/video_codec_interface.h"
#include "modules/video_coding/include/video_error_codes.h"

#include <multimedia/player_framework/native_avbuffer.h>
#include <multimedia/player_framework/native_avbuffer_info.h>
#include <multimedia/player_framework/native_avcapability.h>
#include <multimedia/player_framework/native_avcodec_base.h>
#include <multimedia/player_framework/native_avcodec_videobase.h>
#include <multimedia/player_framework/native_avcodec_videoencoder.h>
#include <multimedia/player_framework/native_averrors.h>
#include <multimedia/player_framework/native_avformat.h>
#include <native_buffer/native_buffer.h>
#include <native_window/external_window.h>
#include <info/application_target_sdk_version.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace livekit::ohos {
namespace {

constexpr size_t kMaxPendingMeta = 48;
constexpr unsigned kMaxConsecutiveDrops = 10;

struct EncoderProbeSlot {
    bool available = false;
    std::string name;
    int32_t pixel_format = AV_PIXEL_FORMAT_NV12;
    bool supports_cbr = true;
    bool supports_vbr = false;
};

struct ProbedEncoderNames {
    bool probed = false;
    EncoderProbeSlot h264_hw;
    EncoderProbeSlot h264_sw;
    EncoderProbeSlot h265_hw;
    EncoderProbeSlot h265_sw;
    bool h264_openh264 = false;
};

int32_t PickSupportedEncoderPixelFormat(OH_AVCapability* cap) {
    if (!cap) return AV_PIXEL_FORMAT_NV12;
    const int32_t* fmts = nullptr;
    uint32_t num = 0;
    if (OH_AVCapability_GetVideoSupportedPixelFormats(cap, &fmts, &num) != AV_ERR_OK ||
        !fmts || num == 0) {
        return AV_PIXEL_FORMAT_NV12;
    }
    bool has_nv12 = false;
    bool has_i420 = false;
    bool has_nv21 = false;
    for (uint32_t i = 0; i < num; ++i) {
        if (fmts[i] == AV_PIXEL_FORMAT_NV12) has_nv12 = true;
        else if (fmts[i] == AV_PIXEL_FORMAT_YUVI420) has_i420 = true;
        else if (fmts[i] == AV_PIXEL_FORMAT_NV21) has_nv21 = true;
    }
    if (has_nv12) return AV_PIXEL_FORMAT_NV12;
    if (has_i420) return AV_PIXEL_FORMAT_YUVI420;
    if (has_nv21) return AV_PIXEL_FORMAT_NV21;
    return AV_PIXEL_FORMAT_NV12;
}

void ProbeEncoderSlot(const char* mime,
                      OH_AVCodecCategory category,
                      bool require_hardware,
                      EncoderProbeSlot& slot) {
    OH_AVCapability* cap = OH_AVCodec_GetCapabilityByCategory(mime, true, category);
    if (!cap) return;
    const bool is_hw = OH_AVCapability_IsHardware(cap);
    if (require_hardware != is_hw) return;
    const char* name = OH_AVCapability_GetName(cap);
    if (!name || name[0] == '\0') return;
    slot.available = true;
    slot.name = name;
    slot.pixel_format = PickSupportedEncoderPixelFormat(cap);
    slot.supports_cbr = OH_AVCapability_IsEncoderBitrateModeSupported(cap, BITRATE_MODE_CBR);
    slot.supports_vbr = OH_AVCapability_IsEncoderBitrateModeSupported(cap, BITRATE_MODE_VBR);
}

ProbedEncoderNames ProbeEncoders() {
    ProbedEncoderNames out{};
    out.probed = true;
    ProbeEncoderSlot(OH_AVCODEC_MIMETYPE_VIDEO_AVC, HARDWARE, true, out.h264_hw);
    ProbeEncoderSlot(OH_AVCODEC_MIMETYPE_VIDEO_AVC, SOFTWARE, false, out.h264_sw);
    ProbeEncoderSlot(OH_AVCODEC_MIMETYPE_VIDEO_HEVC, HARDWARE, true, out.h265_hw);
    ProbeEncoderSlot(OH_AVCODEC_MIMETYPE_VIDEO_HEVC, SOFTWARE, false, out.h265_sw);
    out.h264_openh264 = webrtc::H264Encoder::IsSupported();

    COHAVORA_OHOS_LOGI(
        "OHOS AVCodec encoder probe: h264_hw=%{public}d (%{public}s), h264_sw=%{public}d (%{public}s, pf=%{public}d), openh264=%{public}d, h265_hw=%{public}d (%{public}s), h265_sw=%{public}d (%{public}s, pf=%{public}d)",
        out.h264_hw.available ? 1 : 0, out.h264_hw.name.c_str(),
        out.h264_sw.available ? 1 : 0, out.h264_sw.name.c_str(), out.h264_sw.pixel_format,
        out.h264_openh264 ? 1 : 0,
        out.h265_hw.available ? 1 : 0, out.h265_hw.name.c_str(),
        out.h265_sw.available ? 1 : 0, out.h265_sw.name.c_str(), out.h265_sw.pixel_format);
    return out;
}

const ProbedEncoderNames& CachedEncoderProbe() {
    static const ProbedEncoderNames* const cached = new ProbedEncoderNames(ProbeEncoders());
    return *cached;
}

bool ContainsH264Idr(const uint8_t* data, size_t size) {
    const webrtc::ArrayView<const uint8_t> view(data, size);
    for (const auto& nalu : webrtc::H264::FindNaluIndices(view)) {
        if (nalu.payload_size == 0) continue;
        if (webrtc::H264::ParseNaluType(view[nalu.payload_start_offset]) == webrtc::H264::kIdr) {
            return true;
        }
    }
    return false;
}

bool ContainsH265Idr(const uint8_t* data, size_t size) {
    for (size_t i = 0; i + 4 < size; ++i) {
        size_t sc_len = 0;
        if (data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 1) {
            sc_len = 3;
        } else if (i + 5 < size && data[i] == 0 && data[i + 1] == 0 &&
                   data[i + 2] == 0 && data[i + 3] == 1) {
            sc_len = 4;
        }
        if (sc_len > 0) {
            const uint8_t nal_type = (data[i + sc_len] >> 1) & 0x3F;
            // HEVC IDR_W_RADL(19), IDR_N_LP(20), CRA_NUT(21)
            if (nal_type >= 19 && nal_type <= 21) {
                return true;
            }
            i += sc_len;
        }
    }
    return false;
}

void CopyPlaneRows(uint8_t* dst, int dst_stride, const uint8_t* src, int src_stride, int rows, int width_bytes) {
    for (int r = 0; r < rows; ++r) {
        std::memcpy(dst + r * dst_stride, src + r * src_stride, static_cast<size_t>(width_bytes));
    }
}

// WebRTC can share an encoder queue with other GL users. Restore its binding after each draw.
class EncoderEglBinding {
public:
    explicit EncoderEglBinding(EGLDisplay target) : target_(target) {}
    ~EncoderEglBinding() {
        eglMakeCurrent(previous_ != EGL_NO_DISPLAY ? previous_ : target_, draw_, read_, context_);
    }
private:
    EGLDisplay target_;
    EGLDisplay previous_ = eglGetCurrentDisplay();
    EGLSurface draw_ = eglGetCurrentSurface(EGL_DRAW);
    EGLSurface read_ = eglGetCurrentSurface(EGL_READ);
    EGLContext context_ = eglGetCurrentContext();
};

class EncoderSurface {
public:
    bool Open(OHNativeWindow* window) {
        display_ = AcquireOhosEglDisplay();
        if (display_ == EGL_NO_DISPLAY) return false;
        EncoderEglBinding restore(display_);
        constexpr EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE,
            EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
        EGLConfig cfg{};
        EGLint count = 0;
        if (!eglChooseConfig(display_, attrs, &cfg, 1, &count) || !count) return false;
        constexpr EGLint ctx[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
        context_ = eglCreateContext(display_, cfg, EGL_NO_CONTEXT, ctx);
        if (context_ == EGL_NO_CONTEXT) return false;
        surface_ = eglCreateWindowSurface(display_, cfg, reinterpret_cast<EGLNativeWindowType>(window), nullptr);
        if (surface_ == EGL_NO_SURFACE || !eglMakeCurrent(display_, surface_, surface_, context_)) return false;
        painter_ = OhosNativeFramePainter::Create(display_);
        return painter_ != nullptr;
    }

    bool Draw(lk_native_frame_descriptor& desc, OHNativeWindow* window, int w, int h, int64_t pts) {
        EncoderEglBinding restore(display_);
        if (!eglMakeCurrent(display_, surface_, surface_, context_)) return false;
        // WebRTC carries rotation as encoded-frame metadata.
        desc.rotation_degrees = 0;
        if (!painter_->DrawNativeDescriptor(desc, w, h, false, false)) return false;
        SyncFd fence = painter_->ExportRetirementFence();
        lk_native_sync_token done{};
        done.struct_size = sizeof(done);
        done.sync_kind = LK_NATIVE_SYNC_POSIX_SYNC_FD;
        done.fd = fence.get();
        desc.release_fn(desc.release_owner, done.fd >= 0 ? &done : nullptr);
        desc.release_fn = nullptr;
        return OH_NativeWindow_NativeWindowHandleOpt(window, SET_UI_TIMESTAMP,
                   static_cast<uint64_t>(pts * 1000)) == 0 && eglSwapBuffers(display_, surface_);
    }

    bool DrawCpuFrame(const webrtc::VideoFrame& frame, OHNativeWindow* window, int w, int h, int64_t pts) {
        if (!window || w <= 0 || h <= 0 || !painter_ ||
            display_ == EGL_NO_DISPLAY || context_ == EGL_NO_CONTEXT || surface_ == EGL_NO_SURFACE) {
            return false;
        }
        const auto vfb = frame.video_frame_buffer();
        if (!vfb) return false;
        webrtc::scoped_refptr<webrtc::I420BufferInterface> i420_owned;
        const webrtc::I420BufferInterface* i420 = nullptr;
        if (vfb->type() == webrtc::VideoFrameBuffer::Type::kI420) {
            i420 = vfb->GetI420();
        } else {
            i420_owned = vfb->ToI420();
            i420 = i420_owned.get();
        }
        if (!i420 || i420->width() <= 0 || i420->height() <= 0) return false;

        const uint32_t frame_w = static_cast<uint32_t>(i420->width());
        const uint32_t frame_h = static_cast<uint32_t>(i420->height());
        const uint32_t cw = (frame_w + 1u) / 2u;
        const uint32_t ch = (frame_h + 1u) / 2u;

        cohavora_video_frame_view view{};
        view.struct_size = sizeof(view);
        view.pixel_format = COHAVORA_PIXEL_FORMAT_I420;
        view.width = frame_w;
        view.height = frame_h;
        view.rotation_degrees = 0;
        view.plane_count = 3;
        view.planes[0].data = i420->DataY();
        view.planes[0].stride_bytes = static_cast<uint32_t>(i420->StrideY());
        view.planes[0].width_samples = frame_w;
        view.planes[0].height_samples = frame_h;
        view.planes[0].byte_count = view.planes[0].stride_bytes * frame_h;
        view.planes[1].data = i420->DataU();
        view.planes[1].stride_bytes = static_cast<uint32_t>(i420->StrideU());
        view.planes[1].width_samples = cw;
        view.planes[1].height_samples = ch;
        view.planes[1].byte_count = view.planes[1].stride_bytes * ch;
        view.planes[2].data = i420->DataV();
        view.planes[2].stride_bytes = static_cast<uint32_t>(i420->StrideV());
        view.planes[2].width_samples = cw;
        view.planes[2].height_samples = ch;
        view.planes[2].byte_count = view.planes[2].stride_bytes * ch;

        if (const auto& cs = frame.color_space()) {
            if (cs->matrix() == webrtc::ColorSpace::MatrixID::kBT709) {
                view.color_matrix = LK_RENDER_MATRIX_BT709;
            }
            if (cs->range() == webrtc::ColorSpace::RangeID::kFull) {
                view.color_range = LK_RENDER_RANGE_FULL;
            }
        }

        EncoderEglBinding restore(display_);
        if (!eglMakeCurrent(display_, surface_, surface_, context_)) return false;
        if (!painter_->DrawCpuView(view, w, h, false, false)) return false;
        return OH_NativeWindow_NativeWindowHandleOpt(window, SET_UI_TIMESTAMP,
                   static_cast<uint64_t>(pts * 1000)) == 0 && eglSwapBuffers(display_, surface_);
    }

    void Release() {
        if (display_ == EGL_NO_DISPLAY) {
            painter_.reset();
            return;
        }
        if (painter_) {
            EncoderEglBinding restore(display_);
            if (!eglMakeCurrent(display_, surface_, surface_, context_)) {
                eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            }
            painter_->ReleaseScratchBuffers();
            painter_.reset();
        }
        if (surface_ != EGL_NO_SURFACE) {
            eglDestroySurface(display_, surface_);
            surface_ = EGL_NO_SURFACE;
        }
        if (context_ != EGL_NO_CONTEXT) {
            eglDestroyContext(display_, context_);
            context_ = EGL_NO_CONTEXT;
        }
        ReleaseOhosEglDisplay(display_);
        display_ = EGL_NO_DISPLAY;
    }

    ~EncoderSurface() {
        Release();
    }
private:
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface surface_ = EGL_NO_SURFACE;
    std::unique_ptr<OhosNativeFramePainter> painter_;
};

class OhosAvCodecVideoEncoder final : public webrtc::VideoEncoder {
public:
    OhosAvCodecVideoEncoder(webrtc::VideoCodecType codec_type,
                            std::string codec_name,
                            bool is_hardware,
                            bool allow_sw_fallback = true,
                            int32_t preferred_pixel_format = AV_PIXEL_FORMAT_NV12,
                            bool supports_cbr = true,
                            bool supports_vbr = false)
        : codec_type_(codec_type),
          codec_name_(std::move(codec_name)),
          is_hardware_(is_hardware),
          allow_sw_fallback_(allow_sw_fallback),
          preferred_pixel_format_(preferred_pixel_format),
          supports_cbr_(supports_cbr),
          supports_vbr_(supports_vbr) {}

    ~OhosAvCodecVideoEncoder() override {
        Release();
    }

    int InitEncode(const webrtc::VideoCodec* codec_settings, const Settings& settings) override {
        (void)settings;
        if (!codec_settings || codec_settings->codecType != codec_type_) {
            return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        }
        if (codec_settings->width < 16 || codec_settings->height < 16 ||
            codec_settings->width > 4096 || codec_settings->height > 4096 ||
            (codec_settings->width % 2) != 0 || (codec_settings->height % 2) != 0) {
            return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        }
        if (instance_retired_.load(std::memory_order_acquire)) {
            return FailureReturnCode();
        }

        Release();

        width_ = codec_settings->width;
        height_ = codec_settings->height;
        const uint32_t start_kbps = codec_settings->startBitrate > 0
            ? codec_settings->startBitrate
            : std::max<uint32_t>(500, codec_settings->maxBitrate);
        const uint32_t effective_kbps =
            codec_settings->mode == webrtc::VideoCodecMode::kScreensharing && codec_settings->maxBitrate > 0
                ? std::max(start_kbps, std::min<uint32_t>(codec_settings->maxBitrate, 2500U))
                : start_kbps;
        current_bitrate_bps_ = std::max<uint32_t>(100'000U, effective_kbps * 1000U);
        current_fps_ = std::clamp<uint32_t>(
            codec_settings->maxFramerate > 0 ? codec_settings->maxFramerate : 30U, 1U, 60U);
        codec_mode_ = codec_settings->mode;

        if (!OpenCodec(/*surface_mode=*/false)) {
            Release();
            return FailureReturnCode();
        }

        initialized_ = true;
        first_frame_ = true;
        consecutive_drops_ = 0;
        return WEBRTC_VIDEO_CODEC_OK;
    }

    int32_t RegisterEncodeCompleteCallback(webrtc::EncodedImageCallback* callback) override {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        callback_ = callback;
        return WEBRTC_VIDEO_CODEC_OK;
    }

    int32_t Release() override {
        if (!CloseCodec()) {
            instance_retired_.store(true, std::memory_order_release);
            COHAVORA_OHOS_LOGE("OHOS AVCodec encoder teardown failed; retiring encoder instance");
        }
        initialized_ = false;
        surface_switch_attempted_ = false;
        first_frame_ = true;
        last_was_native_ohos_ = false;
        first_input_ts_us_.reset();
        last_pts_us_ = -1;
        pts_seq_ = 0;
        {
            std::lock_guard<std::mutex> lock(meta_mutex_);
            pending_meta_.clear();
        }
        {
            std::lock_guard<std::mutex> lock(config_mutex_);
            std::vector<uint8_t>().swap(csd_config_);
        }
        return instance_retired_.load(std::memory_order_acquire)
            ? FailureReturnCode()
            : WEBRTC_VIDEO_CODEC_OK;
    }

    int32_t Encode(const webrtc::VideoFrame& frame,
                   const std::vector<webrtc::VideoFrameType>* frame_types) override {
        if (!initialized_) {
            return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
        }
        if (instance_retired_.load(std::memory_order_acquire) ||
            codec_error_.load(std::memory_order_acquire)) {
            return FailureReturnCode();
        }

        const auto buffer = frame.video_frame_buffer();
        if (!buffer) {
            return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        }

        lk_native_frame_descriptor desc{};
        struct ReleaseDescriptor {
            lk_native_frame_descriptor& value;
            ~ReleaseDescriptor() { if (value.release_fn) value.release_fn(value.release_owner, nullptr); }
        } release_descriptor{desc};
        const auto extract = buffer->type() == webrtc::VideoFrameBuffer::Type::kNative
            ? GetNativeVideoFrameExtractor() : NativeVideoFrameExtractorFn{};
        const bool is_native_ohos = extract && extract(frame, &desc) &&
            desc.frame_kind == LK_NATIVE_FRAME_OHOS_NATIVEBUFFER && desc.release_fn;

        if (is_hardware_ && is_native_ohos && !surface_mode_ && !surface_switch_attempted_) {
            surface_switch_attempted_ = true;
            if (!CloseCodec()) {
                instance_retired_.store(true, std::memory_order_release);
                return FailureReturnCode();
            }
            if (!OpenCodec(/*surface_mode=*/true)) {
                // Fall back to CPU buffer mode cleanly if surface mode isn't accepted.
                if (instance_retired_.load(std::memory_order_acquire) || !OpenCodec(/*surface_mode=*/false)) {
                    return FailureReturnCode();
                }
            }
        }

        if (!codec_ || !started_) {
            return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
        }

        bool request_keyframe = first_frame_;
        if (frame_types) {
            for (const auto ft : *frame_types) {
                if (ft == webrtc::VideoFrameType::kVideoFrameKey) {
                    request_keyframe = true;
                    break;
                }
            }
        }
        if (surface_mode_ && !first_frame_ && is_native_ohos != last_was_native_ohos_) {
            request_keyframe = true;
        }
        if (request_keyframe && !first_frame_) {
            OH_AVFormat* param = OH_AVFormat_Create();
            if (param) {
                OH_AVFormat_SetIntValue(param, OH_MD_KEY_REQUEST_I_FRAME, 1);
                OH_VideoEncoder_SetParameter(codec_, param);
                OH_AVFormat_Destroy(param);
            }
        }

        int64_t pts_us = frame.timestamp_us();
        if (!first_input_ts_us_) {
            first_input_ts_us_ = pts_us;
        }
        int64_t rel_us = pts_us - *first_input_ts_us_;
        if (rel_us <= last_pts_us_) {
            rel_us = last_pts_us_ + 1;
        }
        last_pts_us_ = rel_us;

        {
            std::lock_guard<std::mutex> lock(meta_mutex_);
            PendingMeta meta{};
            meta.pts_us = rel_us;
            meta.rtp_timestamp = frame.rtp_timestamp();
            meta.ntp_time_ms = frame.ntp_time_ms();
            meta.render_time_ms = frame.render_time_ms();
            meta.rotation = frame.rotation();
            if (frame.color_space()) {
                meta.color_space = *frame.color_space();
            }
            pending_meta_.push_back(meta);
            if (pending_meta_.size() > kMaxPendingMeta) {
                pending_meta_.pop_front();
            }
        }

        bool pushed = false;
        if (surface_mode_ && surface_) {
            if (is_native_ohos) {
                pushed = surface_->Draw(desc, input_window_, width_, height_, rel_us);
            } else {
                pushed = surface_->DrawCpuFrame(frame, input_window_, width_, height_, rel_us);
            }
        }
        if (!pushed) {
            if (surface_mode_ && (!CloseCodec() || !OpenCodec(false))) {
                return FailureReturnCode();
            }
            pushed = PushToBufferQueue(frame, rel_us);
        }

        if (!pushed) {
            ++consecutive_drops_;
            if (consecutive_drops_ >= kMaxConsecutiveDrops) {
                return WEBRTC_VIDEO_CODEC_ERROR;
            }
            return WEBRTC_VIDEO_CODEC_OK;
        }

        consecutive_drops_ = 0;
        first_frame_ = false;
        last_was_native_ohos_ = is_native_ohos;
        return WEBRTC_VIDEO_CODEC_OK;
    }

    void SetRates(const RateControlParameters& parameters) override {
        if (!initialized_ || !codec_) return;
        const uint32_t sum_bps = parameters.bitrate.get_sum_bps();
        const uint32_t target_bps = sum_bps > 0
            ? std::max<uint32_t>(64'000U, sum_bps)
            : current_bitrate_bps_;
        const uint32_t fps = parameters.framerate_fps > 0.5
            ? std::clamp<uint32_t>(static_cast<uint32_t>(parameters.framerate_fps + 0.5), 1U, 60U)
            : current_fps_;
        if (target_bps == current_bitrate_bps_ && fps == current_fps_) {
            return;
        }
        current_bitrate_bps_ = target_bps;
        current_fps_ = fps;
        const int64_t clamped_bps = ClampEncoderBitrateBps(
            CodecMime(), IsHardwareCodec(), static_cast<int64_t>(target_bps));
        OH_AVFormat* fmt = OH_AVFormat_Create();
        if (fmt) {
            OH_AVFormat_SetLongValue(fmt, OH_MD_KEY_BITRATE, clamped_bps);
            OH_AVFormat_SetDoubleValue(fmt, OH_MD_KEY_FRAME_RATE, static_cast<double>(fps));
            OH_VideoEncoder_SetParameter(codec_, fmt);
            OH_AVFormat_Destroy(fmt);
        }
    }

    EncoderInfo GetEncoderInfo() const override {
        EncoderInfo info;
        info.implementation_name =
            (is_hardware_ ? "ohos_avcodec_hw (" : "ohos_avcodec_sw (") + codec_name_ + ")";
        info.is_hardware_accelerated = is_hardware_;
        info.supports_native_handle = is_hardware_;
        info.has_trusted_rate_controller = false;
        info.scaling_settings = codec_type_ == webrtc::kVideoCodecH264
            ? ScalingSettings(24, 37)
            : ScalingSettings(24, 39);
        info.requested_resolution_alignment = 2;
        if (preferred_pixel_format_ == AV_PIXEL_FORMAT_YUVI420) {
            info.preferred_pixel_formats = {
                webrtc::VideoFrameBuffer::Type::kI420,
                webrtc::VideoFrameBuffer::Type::kNV12,
            };
        } else {
            info.preferred_pixel_formats = {
                webrtc::VideoFrameBuffer::Type::kNV12,
                webrtc::VideoFrameBuffer::Type::kI420,
            };
        }
        return info;
    }

private:
    int32_t FailureReturnCode() const noexcept {
        return (is_hardware_ && allow_sw_fallback_)
            ? WEBRTC_VIDEO_CODEC_FALLBACK_SOFTWARE
            : WEBRTC_VIDEO_CODEC_ERROR;
    }
    struct PendingMeta {
        int64_t pts_us = 0;
        uint32_t rtp_timestamp = 0;
        int64_t ntp_time_ms = 0;
        int64_t render_time_ms = 0;
        webrtc::VideoRotation rotation = webrtc::kVideoRotation_0;
        std::optional<webrtc::ColorSpace> color_space;
    };

    struct FreeInputSlot {
        uint32_t index = 0;
        OH_AVBuffer* buffer = nullptr;
    };

    bool OpenCodec(bool surface_mode) {
        if (TryOpenCodec(surface_mode)) return true;
        if (!CloseCodec()) instance_retired_.store(true, std::memory_order_release);
        return false;
    }

    const char* CodecMime() const noexcept {
        return codec_type_ == webrtc::kVideoCodecH265
            ? OH_AVCODEC_MIMETYPE_VIDEO_HEVC
            : OH_AVCODEC_MIMETYPE_VIDEO_AVC;
    }

    bool IsHardwareCodec() const noexcept {
        return is_hardware_;
    }

    static int64_t ClampEncoderBitrateBps(const char* mime, bool is_hardware, int64_t target_bps) noexcept {
        int64_t clamped = std::max<int64_t>(target_bps, 64000);
        OH_AVCapability* cap = OH_AVCodec_GetCapabilityByCategory(
            mime, true, is_hardware ? HARDWARE : SOFTWARE);
        if (!cap) {
            cap = OH_AVCodec_GetCapability(mime, true);
        }
        if (cap) {
            OH_AVRange range{};
            if (OH_AVCapability_GetEncoderBitrateRange(cap, &range) == AV_ERR_OK &&
                range.maxVal > 0 && range.maxVal >= range.minVal) {
                clamped = std::clamp<int64_t>(
                    clamped, static_cast<int64_t>(range.minVal), static_cast<int64_t>(range.maxVal));
            }
        }
        return clamped;
    }

    static int32_t SelectH264Profile(OH_AVCapability* cap, bool prefer_high) noexcept {
        if (!prefer_high || !cap) {
            return AVC_PROFILE_BASELINE;
        }
        const int32_t* profiles = nullptr;
        uint32_t count = 0;
        if (OH_AVCapability_GetSupportedProfiles(cap, &profiles, &count) == AV_ERR_OK && profiles) {
            for (uint32_t i = 0; i < count; ++i) {
                if (profiles[i] == AVC_PROFILE_HIGH) return AVC_PROFILE_HIGH;
            }
            for (uint32_t i = 0; i < count; ++i) {
                if (profiles[i] == AVC_PROFILE_MAIN) return AVC_PROFILE_MAIN;
            }
        }
        return AVC_PROFILE_BASELINE;
    }

    OH_AVFormat* BuildEncodeFormat(bool surface_mode, bool include_optional_hints) const {
        OH_AVFormat* fmt = OH_AVFormat_Create();
        if (!fmt) return nullptr;
        const char* mime = CodecMime();
        const bool is_hw = IsHardwareCodec();
        OH_AVCapability* cap = OH_AVCodec_GetCapabilityByCategory(mime, true, is_hw ? HARDWARE : SOFTWARE);
        if (!cap) {
            cap = OH_AVCodec_GetCapability(mime, true);
        }
        const int64_t clamped_bps = ClampEncoderBitrateBps(
            mime, is_hw, static_cast<int64_t>(current_bitrate_bps_));
        OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_WIDTH, width_);
        OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_HEIGHT, height_);
        OH_AVFormat_SetIntValue(
            fmt, OH_MD_KEY_PIXEL_FORMAT,
            surface_mode ? AV_PIXEL_FORMAT_SURFACE_FORMAT : preferred_pixel_format_);
        OH_AVFormat_SetDoubleValue(fmt, OH_MD_KEY_FRAME_RATE, static_cast<double>(current_fps_));
        OH_AVFormat_SetLongValue(fmt, OH_MD_KEY_BITRATE, clamped_bps);
        if (supports_cbr_) {
            OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_VIDEO_ENCODE_BITRATE_MODE, BITRATE_MODE_CBR);
        } else if (supports_vbr_) {
            OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_VIDEO_ENCODE_BITRATE_MODE, BITRATE_MODE_VBR);
        }
        OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_I_FRAME_INTERVAL, 2000);
        if (codec_type_ == webrtc::kVideoCodecH264) {
            const bool is_screenshare = codec_mode_ == webrtc::VideoCodecMode::kScreensharing;
            OH_AVFormat_SetIntValue(
                fmt, OH_MD_KEY_PROFILE, SelectH264Profile(cap, is_screenshare));
        } else {
            OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_PROFILE, HEVC_PROFILE_MAIN);
        }
        if (include_optional_hints) {
            if (cap && OH_AVCapability_IsFeatureSupported(cap, VIDEO_LOW_LATENCY)) {
                OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_VIDEO_ENABLE_LOW_LATENCY, 1);
            }
            if (surface_mode) {
                OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_VIDEO_ENCODER_REPEAT_PREVIOUS_FRAME_AFTER, 100);
                OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_VIDEO_ENCODER_REPEAT_PREVIOUS_MAX_COUNT, 10);
                OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_VIDEO_ENCODER_ENABLE_PTS_BASED_RATECONTROL, 1);
            }
            if (APIAVAILABLE(26, 0, 0)) {
                OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_VIDEO_ENCODER_MAX_FRAME_DELAY_COUNT, 1);
                OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_VIDEO_ENCODER_REPEAT_HEADER_BEFORE_SYNC_FRAMES, 1);
            }
            if (APIAVAILABLE(26, 0, 1)) {
                if (codec_mode_ != webrtc::VideoCodecMode::kScreensharing) {
                    OH_AVFormat_SetIntValue(fmt, OH_MD_KEY_VIDEO_ENCODER_WITH_LOWPOWER_CAMERA, 1);
                }
            }
        }
        return fmt;
    }

    bool TryOpenCodec(bool surface_mode) {
        const char* mime = codec_type_ == webrtc::kVideoCodecH265
            ? OH_AVCODEC_MIMETYPE_VIDEO_HEVC
            : OH_AVCODEC_MIMETYPE_VIDEO_AVC;
        OH_AVCodec* codec = !codec_name_.empty()
            ? OH_VideoEncoder_CreateByName(codec_name_.c_str())
            : OH_VideoEncoder_CreateByMime(mime);
        if (!codec) {
            COHAVORA_OHOS_LOGE("OH_VideoEncoder_Create failed for %{public}s", codec_name_.c_str());
            return false;
        }

        codec_ = codec;
        surface_mode_ = surface_mode;
        codec_error_.store(false, std::memory_order_release);

        OH_AVCodecCallback cb{};
        cb.onError = &OnCodecError;
        cb.onStreamChanged = &OnStreamChanged;
        cb.onNeedInputBuffer = &OnNeedInputBuffer;
        cb.onNewOutputBuffer = &OnNewOutputBuffer;
        if (OH_VideoEncoder_RegisterCallback(codec_, cb, this) != AV_ERR_OK) {
            COHAVORA_OHOS_LOGE("OH_VideoEncoder_RegisterCallback failed");
            return false;
        }

        OH_AVFormat* fmt = BuildEncodeFormat(surface_mode, /*include_optional_hints=*/true);
        if (!fmt) return false;
        OH_AVErrCode cfg_res = OH_VideoEncoder_Configure(codec_, fmt);
        OH_AVFormat_Destroy(fmt);
        if (cfg_res != AV_ERR_OK) {
            COHAVORA_OHOS_LOGW(
                "OH_VideoEncoder_Configure(surface=%{public}d, with_hints) failed: %{public}d, retrying baseline",
                surface_mode ? 1 : 0, static_cast<int>(cfg_res));
            OH_AVFormat* base_fmt = BuildEncodeFormat(surface_mode, /*include_optional_hints=*/false);
            if (!base_fmt) return false;
            cfg_res = OH_VideoEncoder_Configure(codec_, base_fmt);
            OH_AVFormat_Destroy(base_fmt);
        }
        if (cfg_res != AV_ERR_OK) {
            COHAVORA_OHOS_LOGE("OH_VideoEncoder_Configure(surface=%{public}d) failed: %{public}d",
                               surface_mode ? 1 : 0, static_cast<int>(cfg_res));
            return false;
        }

        if (surface_mode) {
            if (OH_VideoEncoder_GetSurface(codec_, &input_window_) != AV_ERR_OK || !input_window_) {
                COHAVORA_OHOS_LOGE("OH_VideoEncoder_GetSurface failed");
                return false;
            }
            surface_ = std::make_unique<EncoderSurface>();
            if (OH_NativeWindow_NativeWindowHandleOpt(input_window_, SET_BUFFER_GEOMETRY, width_, height_) != 0 ||
                !surface_->Open(input_window_)) return false;
        } else {
            stride_ = width_;
            slice_height_ = height_;
            if (OH_AVFormat* in_desc = OH_VideoEncoder_GetInputDescription(codec_)) {
                int32_t s = 0;
                int32_t sh = 0;
                if (OH_AVFormat_GetIntValue(in_desc, OH_MD_KEY_VIDEO_STRIDE, &s) && s >= width_) {
                    stride_ = s;
                }
                if (OH_AVFormat_GetIntValue(in_desc, OH_MD_KEY_VIDEO_SLICE_HEIGHT, &sh) && sh >= height_) {
                    slice_height_ = sh;
                }
                OH_AVFormat_Destroy(in_desc);
            }
        }

        if (OH_VideoEncoder_Prepare(codec_) != AV_ERR_OK) {
            COHAVORA_OHOS_LOGE("OH_VideoEncoder_Prepare failed");
            return false;
        }
        if (OH_VideoEncoder_Start(codec_) != AV_ERR_OK) {
            COHAVORA_OHOS_LOGE("OH_VideoEncoder_Start failed");
            return false;
        }
        started_ = true;
        return true;
    }

    bool CloseCodec() {
        bool clean = true;

        if (surface_) {
            surface_->Release();
            surface_.reset();
        }
        if (input_window_) OH_NativeWindow_DestroyNativeWindow(std::exchange(input_window_, nullptr));

        if (codec_) {
            if (started_) {
                if (OH_VideoEncoder_Stop(codec_) != AV_ERR_OK) {
                    clean = false;
                }
                started_ = false;
            }
            if (OH_VideoEncoder_Destroy(codec_) != AV_ERR_OK) {
                clean = false;
            }
            codec_ = nullptr;
        }
        {
            std::lock_guard<std::mutex> lock(input_mutex_);
            free_inputs_.clear();
        }
        input_cv_.notify_all();
        surface_mode_ = false;
        return clean;
    }

    bool PushToBufferQueue(const webrtc::VideoFrame& frame, int64_t pts_us) {
        FreeInputSlot slot{};
        {
            std::unique_lock<std::mutex> lock(input_mutex_);
            if (!input_cv_.wait_for(lock, std::chrono::milliseconds(15), [this] {
                    return !free_inputs_.empty() || !started_ || codec_error_.load(std::memory_order_acquire);
                })) {
                return false;
            }
            if (!started_ || free_inputs_.empty() || codec_error_.load(std::memory_order_acquire)) {
                return false;
            }
            slot = free_inputs_.front();
            free_inputs_.pop_front();
        }
        bool pushed_to_codec = false;
        struct InputSlotReturnGuard {
            OhosAvCodecVideoEncoder* self;
            FreeInputSlot slot;
            bool* committed;
            ~InputSlotReturnGuard() {
                if (!*committed) {
                    std::lock_guard<std::mutex> lock(self->input_mutex_);
                    if (self->started_) {
                        self->free_inputs_.push_front(slot);
                        self->input_cv_.notify_one();
                    }
                }
            }
        } slot_guard{this, slot, &pushed_to_codec};

        if (!slot.buffer) return false;
        uint8_t* dst = OH_AVBuffer_GetAddr(slot.buffer);
        const int32_t cap = OH_AVBuffer_GetCapacity(slot.buffer);
        if (!dst || cap <= 0) return false;

        const int stride = std::max(stride_, width_);
        const int slice_h = std::max(slice_height_, height_);
        const size_t y_plane_bytes = static_cast<size_t>(stride) * static_cast<size_t>(slice_h);
        const auto vfb = frame.video_frame_buffer();
        if (!vfb) return false;

        size_t required = 0;
        if (preferred_pixel_format_ == AV_PIXEL_FORMAT_YUVI420) {
            const int c_stride = (stride + 1) / 2;
            const int c_slice_h = (slice_h + 1) / 2;
            const size_t c_bytes = static_cast<size_t>(c_stride) * static_cast<size_t>(c_slice_h);
            required = y_plane_bytes + 2 * c_bytes;
            if (required > static_cast<size_t>(cap)) return false;

            auto i420 = vfb->ToI420();
            if (!i420) return false;
            if (i420->width() != width_ || i420->height() != height_) {
                auto scaled = webrtc::I420Buffer::Create(width_, height_);
                if (!scaled) return false;
                scaled->ScaleFrom(*i420);
                i420 = scaled;
            }
            if (libyuv::I420Copy(
                    i420->DataY(), i420->StrideY(),
                    i420->DataU(), i420->StrideU(),
                    i420->DataV(), i420->StrideV(),
                    dst, stride,
                    dst + y_plane_bytes, c_stride,
                    dst + y_plane_bytes + c_bytes, c_stride,
                    width_, height_) != 0) {
                return false;
            }
        } else {
            const size_t uv_plane_bytes = static_cast<size_t>(stride) * static_cast<size_t>((height_ + 1) / 2);
            required = y_plane_bytes + uv_plane_bytes;
            if (required > static_cast<size_t>(cap)) {
                return false;
            }
            bool written = false;
            if (preferred_pixel_format_ == AV_PIXEL_FORMAT_NV12 &&
                vfb->type() == webrtc::VideoFrameBuffer::Type::kNV12) {
                const auto* nv12 = vfb->GetNV12();
                if (nv12 && nv12->width() == width_ && nv12->height() == height_) {
                    CopyPlaneRows(dst, stride, nv12->DataY(), nv12->StrideY(), height_, width_);
                    CopyPlaneRows(dst + y_plane_bytes, stride, nv12->DataUV(), nv12->StrideUV(),
                                  (height_ + 1) / 2, width_);
                    written = true;
                }
            }
            if (!written) {
                auto i420 = vfb->ToI420();
                if (!i420) return false;
                if (i420->width() != width_ || i420->height() != height_) {
                    auto scaled = webrtc::I420Buffer::Create(width_, height_);
                    if (!scaled) return false;
                    scaled->ScaleFrom(*i420);
                    i420 = scaled;
                }
                const int rc = preferred_pixel_format_ == AV_PIXEL_FORMAT_NV21
                    ? libyuv::I420ToNV21(
                        i420->DataY(), i420->StrideY(),
                        i420->DataU(), i420->StrideU(),
                        i420->DataV(), i420->StrideV(),
                        dst, stride,
                        dst + y_plane_bytes, stride,
                        width_, height_)
                    : libyuv::I420ToNV12(
                        i420->DataY(), i420->StrideY(),
                        i420->DataU(), i420->StrideU(),
                        i420->DataV(), i420->StrideV(),
                        dst, stride,
                        dst + y_plane_bytes, stride,
                        width_, height_);
                if (rc != 0) {
                    return false;
                }
            }
        }

        OH_AVCodecBufferAttr attr{};
        attr.pts = pts_us;
        attr.offset = 0;
        attr.size = static_cast<int32_t>(required);
        attr.flags = AVCODEC_BUFFER_FLAGS_NONE;
        if (OH_AVBuffer_SetBufferAttr(slot.buffer, &attr) != AV_ERR_OK) {
            return false;
        }
        if (OH_VideoEncoder_PushInputBuffer(codec_, slot.index) == AV_ERR_OK) {
            pushed_to_codec = true;
            return true;
        }
        return false;
    }

    static void OnCodecError(OH_AVCodec*, int32_t errorCode, void* userData) {
        auto* self = static_cast<OhosAvCodecVideoEncoder*>(userData);
        if (!self) return;
        COHAVORA_OHOS_LOGE("OHOS AVCodec encoder error: %{public}d", errorCode);
        self->codec_error_.store(true, std::memory_order_release);
        self->input_cv_.notify_all();
    }

    static void OnStreamChanged(OH_AVCodec*, OH_AVFormat*, void*) {}

    static void OnNeedInputBuffer(OH_AVCodec*, uint32_t index, OH_AVBuffer* buffer, void* userData) {
        auto* self = static_cast<OhosAvCodecVideoEncoder*>(userData);
        if (!self) return;
        {
            std::lock_guard<std::mutex> lock(self->input_mutex_);
            self->free_inputs_.push_back(FreeInputSlot{index, buffer});
        }
        self->input_cv_.notify_one();
    }

    static void OnNewOutputBuffer(OH_AVCodec* codec, uint32_t index, OH_AVBuffer* buffer, void* userData) {
        auto* self = static_cast<OhosAvCodecVideoEncoder*>(userData);
        if (!self) return;
        self->HandleOutput(codec, index, buffer);
    }

    void HandleOutput(OH_AVCodec* codec, uint32_t index, OH_AVBuffer* buffer) {
        if (!buffer) {
            OH_VideoEncoder_FreeOutputBuffer(codec, index);
            return;
        }
        OH_AVCodecBufferAttr attr{};
        if (OH_AVBuffer_GetBufferAttr(buffer, &attr) != AV_ERR_OK || attr.size <= 0) {
            OH_VideoEncoder_FreeOutputBuffer(codec, index);
            return;
        }
        const uint8_t* addr = OH_AVBuffer_GetAddr(buffer);
        if (!addr) {
            OH_VideoEncoder_FreeOutputBuffer(codec, index);
            return;
        }
        const uint8_t* bytes = addr + attr.offset;
        const size_t size = static_cast<size_t>(attr.size);

        if ((attr.flags & AVCODEC_BUFFER_FLAGS_CODEC_DATA) != 0) {
            {
                std::lock_guard<std::mutex> lock(config_mutex_);
                csd_config_.assign(bytes, bytes + size);
            }
            OH_VideoEncoder_FreeOutputBuffer(codec, index);
            return;
        }

        const bool is_sync_flag = (attr.flags & AVCODEC_BUFFER_FLAGS_SYNC_FRAME) != 0;
        const bool is_idr = is_sync_flag ||
            (codec_type_ == webrtc::kVideoCodecH264 ? ContainsH264Idr(bytes, size)
                                                    : ContainsH265Idr(bytes, size));

        std::vector<uint8_t> payload;
        if (is_idr) {
            std::lock_guard<std::mutex> lock(config_mutex_);
            if (!csd_config_.empty() &&
                !(size >= csd_config_.size() &&
                  std::memcmp(bytes, csd_config_.data(), csd_config_.size()) == 0)) {
                payload.reserve(csd_config_.size() + size);
                payload.insert(payload.end(), csd_config_.begin(), csd_config_.end());
                payload.insert(payload.end(), bytes, bytes + size);
            }
        }

        const uint8_t* out_data = payload.empty() ? bytes : payload.data();
        const size_t out_size = payload.empty() ? size : payload.size();

        PendingMeta meta = TakePendingMeta(attr.pts);
        webrtc::EncodedImage encoded;
        encoded.SetEncodedData(webrtc::EncodedImageBuffer::Create(out_data, out_size));
        encoded._encodedWidth = static_cast<uint32_t>(width_);
        encoded._encodedHeight = static_cast<uint32_t>(height_);
        encoded.SetRtpTimestamp(meta.rtp_timestamp);
        encoded.ntp_time_ms_ = meta.ntp_time_ms;
        encoded.capture_time_ms_ = meta.render_time_ms;
        encoded.rotation_ = meta.rotation;
        encoded.SetColorSpace(meta.color_space);
        encoded._frameType = is_idr
            ? webrtc::VideoFrameType::kVideoFrameKey
            : webrtc::VideoFrameType::kVideoFrameDelta;
        encoded.content_type_ = codec_mode_ == webrtc::VideoCodecMode::kScreensharing
            ? webrtc::VideoContentType::SCREENSHARE
            : webrtc::VideoContentType::UNSPECIFIED;

        if (codec_type_ == webrtc::kVideoCodecH264) {
            h264_parser_.ParseBitstream(
                webrtc::ArrayView<const uint8_t>(encoded.data(), encoded.size()));
            encoded.qp_ = h264_parser_.GetLastSliceQp().value_or(-1);
        }

        webrtc::CodecSpecificInfo specific{};
        specific.codecType = codec_type_;
        if (codec_type_ == webrtc::kVideoCodecH264) {
            specific.codecSpecific.H264.packetization_mode =
                webrtc::H264PacketizationMode::NonInterleaved;
            specific.codecSpecific.H264.temporal_idx = webrtc::kNoTemporalIdx;
            specific.codecSpecific.H264.idr_frame = is_idr;
            specific.codecSpecific.H264.base_layer_sync = false;
        }

        webrtc::EncodedImageCallback* cb = nullptr;
        {
            std::lock_guard<std::mutex> lock(callback_mutex_);
            cb = callback_;
        }
        if (cb) {
            cb->OnEncodedImage(encoded, &specific);
        }

        OH_VideoEncoder_FreeOutputBuffer(codec, index);
    }

    PendingMeta TakePendingMeta(int64_t pts_us) {
        std::lock_guard<std::mutex> lock(meta_mutex_);
        if (pending_meta_.empty()) return {};
        auto best = pending_meta_.begin();
        for (auto it = pending_meta_.begin(); it != pending_meta_.end(); ++it) {
            if (it->pts_us == pts_us) {
                PendingMeta found = *it;
                pending_meta_.erase(it);
                return found;
            }
            if (std::llabs(it->pts_us - pts_us) < std::llabs(best->pts_us - pts_us)) {
                best = it;
            }
        }
        PendingMeta found = *best;
        pending_meta_.erase(best);
        return found;
    }

    webrtc::VideoCodecType codec_type_;
    std::string codec_name_;
    bool is_hardware_ = true;
    bool allow_sw_fallback_ = true;
    int32_t preferred_pixel_format_ = AV_PIXEL_FORMAT_NV12;
    bool supports_cbr_ = true;
    bool supports_vbr_ = false;
    OH_AVCodec* codec_ = nullptr;
    OHNativeWindow* input_window_ = nullptr;
    std::unique_ptr<EncoderSurface> surface_;

    int32_t width_ = 0;
    int32_t height_ = 0;
    int32_t stride_ = 0;
    int32_t slice_height_ = 0;
    uint32_t current_bitrate_bps_ = 800'000;
    uint32_t current_fps_ = 30;
    webrtc::VideoCodecMode codec_mode_ = webrtc::VideoCodecMode::kRealtimeVideo;

    bool initialized_ = false;
    bool started_ = false;
    bool surface_mode_ = false;
    bool surface_switch_attempted_ = false;
    bool first_frame_ = true;
    bool last_was_native_ohos_ = false;
    unsigned consecutive_drops_ = 0;
    int64_t pts_seq_ = 0;
    std::optional<int64_t> first_input_ts_us_;
    int64_t last_pts_us_ = -1;
    std::atomic<bool> codec_error_{false};
    std::atomic<bool> instance_retired_{false};

    std::mutex callback_mutex_;
    webrtc::EncodedImageCallback* callback_ = nullptr;
    webrtc::H264BitstreamParser h264_parser_;

    std::mutex input_mutex_;
    std::condition_variable input_cv_;
    std::deque<FreeInputSlot> free_inputs_;

    std::mutex meta_mutex_;
    std::deque<PendingMeta> pending_meta_;

    std::mutex config_mutex_;
    std::vector<uint8_t> csd_config_;
};

std::unique_ptr<webrtc::VideoEncoder> MakeOhosSlotEncoder(
    webrtc::VideoCodecType codec_type,
    const EncoderProbeSlot& slot,
    bool is_hardware,
    bool allow_sw_fallback) {
    return std::make_unique<OhosAvCodecVideoEncoder>(
        codec_type,
        slot.name,
        is_hardware,
        allow_sw_fallback,
        slot.pixel_format,
        slot.supports_cbr,
        slot.supports_vbr);
}

void AppendH264Formats(std::vector<webrtc::SdpVideoFormat>& formats) {
    formats.push_back(webrtc::CreateH264Format(
        webrtc::H264Profile::kProfileConstrainedBaseline,
        webrtc::H264Level::kLevel4, "1", true));
    formats.push_back(webrtc::CreateH264Format(
        webrtc::H264Profile::kProfileBaseline,
        webrtc::H264Level::kLevel4, "1", true));
}

webrtc::SdpVideoFormat BuildH265SrstFormat() {
    auto h265 = webrtc::SdpVideoFormat::H265();
    h265.scalability_modes = {webrtc::ScalabilityMode::kL1T1};
    return h265;
}

} // namespace

VideoEncoderBackendCapability ProbeOhosHardwareEncoderCapability() {
    const auto& p = CachedEncoderProbe();
    return VideoEncoderBackendCapability{p.h264_hw.available, p.h265_hw.available};
}

OhosEncoderCatalog ProbeOhosEncoderCatalog() {
    const auto& p = CachedEncoderProbe();
    OhosEncoderCatalog out{};
    out.h264_hw = p.h264_hw.available;
    out.h264_sw_system = p.h264_sw.available;
    out.h264_sw_openh264 = p.h264_openh264;
    out.h265_hw = p.h265_hw.available;
    out.h265_sw_system = p.h265_sw.available;
    out.vp8_sw = true;
    out.vp9_sw = true;
    out.av1_sw = true;
    out.h264_hw_name = p.h264_hw.name;
    out.h264_sw_system_name = p.h264_sw.name;
    out.h265_hw_name = p.h265_hw.name;
    out.h265_sw_system_name = p.h265_sw.name;
    return out;
}

std::vector<webrtc::SdpVideoFormat> OhosHardwareEncoderFormats() {
    std::vector<webrtc::SdpVideoFormat> formats;
    const auto& p = CachedEncoderProbe();
    if (p.h264_hw.available) {
        AppendH264Formats(formats);
    }
    if (p.h265_hw.available) {
        formats.push_back(BuildH265SrstFormat());
    }
    return formats;
}

std::vector<webrtc::SdpVideoFormat> OhosSoftwareEncoderFormats() {
    std::vector<webrtc::SdpVideoFormat> formats;
    const auto& p = CachedEncoderProbe();
    if (p.h264_sw.available && !p.h264_openh264) {
        AppendH264Formats(formats);
    }
    if (p.h265_sw.available) {
        formats.push_back(BuildH265SrstFormat());
    }
    return formats;
}

std::unique_ptr<webrtc::VideoEncoder> CreateOhosHardwareVideoEncoder(
    const webrtc::Environment& env,
    const webrtc::SdpVideoFormat& format,
    int* out_retirement_failed) {
    if (out_retirement_failed) {
        *out_retirement_failed = 0;
    }

    const auto& p = CachedEncoderProbe();
    const bool allow_sw_fallback = (GetVideoEncoderPreference() != "ohos_avcodec");
    if (format.name == "H264" || format.name == "h264") {
        if (!p.h264_hw.available) return nullptr;
        auto hw = MakeOhosSlotEncoder(webrtc::kVideoCodecH264, p.h264_hw, true, allow_sw_fallback);
        if (!allow_sw_fallback) {
            return hw;
        }
        std::unique_ptr<webrtc::VideoEncoder> sw;
        if (p.h264_openh264) {
            sw = webrtc::CreateH264Encoder(env, webrtc::H264EncoderSettings::Parse(format));
        }
        if (!sw && p.h264_sw.available) {
            sw = MakeOhosSlotEncoder(webrtc::kVideoCodecH264, p.h264_sw, false, false);
        }
        if (sw) {
            return webrtc::CreateVideoEncoderSoftwareFallbackWrapper(
                env, std::move(sw), std::move(hw), /*prefer_temporal_support=*/false);
        }
        return hw;
    }
    if (format.name == "H265" || format.name == "h265") {
        if (!p.h265_hw.available) return nullptr;
        auto hw = MakeOhosSlotEncoder(webrtc::kVideoCodecH265, p.h265_hw, true, allow_sw_fallback);
        if (allow_sw_fallback && p.h265_sw.available) {
            auto sw = MakeOhosSlotEncoder(webrtc::kVideoCodecH265, p.h265_sw, false, false);
            return webrtc::CreateVideoEncoderSoftwareFallbackWrapper(
                env, std::move(sw), std::move(hw), /*prefer_temporal_support=*/false);
        }
        return hw;
    }
    return nullptr;
}

std::unique_ptr<webrtc::VideoEncoder> CreateOhosSoftwareVideoEncoder(
    const webrtc::Environment& /*env*/,
    const webrtc::SdpVideoFormat& format) {
    const auto& p = CachedEncoderProbe();
    if (format.name == "H264" || format.name == "h264") {
        if (!p.h264_sw.available) return nullptr;
        return MakeOhosSlotEncoder(webrtc::kVideoCodecH264, p.h264_sw, false, false);
    }
    if (format.name == "H265" || format.name == "h265") {
        if (!p.h265_sw.available) return nullptr;
        return MakeOhosSlotEncoder(webrtc::kVideoCodecH265, p.h265_sw, false, false);
    }
    return nullptr;
}

void RegisterOhosVideoCodecHooks() {
    PlatformVideoCodecHooks hooks{};
    hooks.backend_name = "ohos_avcodec";
    hooks.supported_encoder_formats = &OhosHardwareEncoderFormats;
    hooks.create_encoder = &CreateOhosHardwareVideoEncoder;
    hooks.supported_software_encoder_formats = &OhosSoftwareEncoderFormats;
    hooks.create_software_encoder = &CreateOhosSoftwareVideoEncoder;
    hooks.supported_decoder_formats = &OhosHardwareDecoderFormats;
    hooks.create_decoder = &CreateOhosHardwareVideoDecoder;
    hooks.query_encoder_capability = &ProbeOhosHardwareEncoderCapability;
    RegisterPlatformVideoCodecHooks(std::move(hooks));
}

} // namespace livekit::ohos
