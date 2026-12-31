// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "api/video/video_frame.h"
#include "src/plugin/video/video_effect_pipeline.h"
#include "src/rtc/video_frame.h"
#include "src/rtc/video_source.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <utility>

namespace cohavora::media {

inline livekit::VideoRotation DegreesToLiveKitRotation(uint32_t deg) noexcept {
    switch (deg % 360u) {
    case 90u:
        return livekit::VideoRotation::VIDEO_ROTATION_90;
    case 180u:
        return livekit::VideoRotation::VIDEO_ROTATION_180;
    case 270u:
        return livekit::VideoRotation::VIDEO_ROTATION_270;
    default:
        return livekit::VideoRotation::VIDEO_ROTATION_0;
    }
}

// Unified cross-platform video effect frame interceptor shared by desktop
// MeetingCoordinator and C/JNI/NAPI/ObjC++ hosts (fixes divergent fallback #18).
class SharedVideoEffectFrameInterceptor final : public livekit::IVideoFrameInterceptor {
public:
    explicit SharedVideoEffectFrameInterceptor(
        std::shared_ptr<cohavora::plugin::VideoEffectPipeline> pipeline,
        std::shared_ptr<cohavora::plugin::IVideoEffectRenderer> renderer = nullptr)
        : pipeline_(std::move(pipeline)), renderer_(std::move(renderer)) {}

    ~SharedVideoEffectFrameInterceptor() override {
        OnSourceStopped();
    }

    void SetE2eeRequired(bool required) noexcept {
        if (pipeline_) {
            pipeline_->SetE2eeRequired(required);
        }
    }

    void OnE2eeRequiredChanged(bool required) noexcept override {
        SetE2eeRequired(required);
    }

    std::shared_ptr<cohavora::plugin::VideoEffectPipeline> pipeline() const noexcept {
        return pipeline_;
    }

    bool InterceptFrame(const livekit::VideoFrame& in_frame,
                        const livekit::VideoCaptureOptions& in_options,
                        livekit::VideoFrame& out_frame,
                        livekit::VideoCaptureOptions& out_options) override {
        if (!pipeline_) return false;
        auto lease = pipeline_->TryAcquireFrameLease();
        if (!lease || (!pipeline_->ShouldProcess() && !pipeline_->IsPrivacyShieldRequired())) {
            return false;
        }
        if (in_frame.width() <= 0 || in_frame.height() <= 0) {
            return false;
        }

        bool attempted_native = false;
        if (in_frame.hasNativeBuffer() && livekit::HasNativeVideoFrameExtractor()) {
            if (auto native_buf = in_frame.videoFrameBuffer()) {
                webrtc::VideoRotation rtc_rotation = webrtc::kVideoRotation_0;
                switch (in_options.rotation) {
                case livekit::VideoRotation::VIDEO_ROTATION_90:
                    rtc_rotation = webrtc::kVideoRotation_90;
                    break;
                case livekit::VideoRotation::VIDEO_ROTATION_180:
                    rtc_rotation = webrtc::kVideoRotation_180;
                    break;
                case livekit::VideoRotation::VIDEO_ROTATION_270:
                    rtc_rotation = webrtc::kVideoRotation_270;
                    break;
                case livekit::VideoRotation::VIDEO_ROTATION_0:
                default:
                    rtc_rotation = webrtc::kVideoRotation_0;
                    break;
                }
                webrtc::VideoFrame rtc_tmp = webrtc::VideoFrame::Builder()
                                                 .set_video_frame_buffer(native_buf)
                                                 .set_timestamp_us(in_options.timestamp_us)
                                                 .set_rotation(rtc_rotation)
                                                 .build();
                lk_native_frame_descriptor in_desc{};
                in_desc.struct_size = sizeof(in_desc);
                if (auto extractor = livekit::GetNativeVideoFrameExtractor();
                    extractor && extractor(rtc_tmp, &in_desc)) {
                    bool handled = false;
                    if (pipeline_->CanProcessNativeFrame(in_desc.frame_kind)) {
                        attempted_native = true;
                        lk_native_frame_descriptor out_desc{};
                        out_desc.struct_size = sizeof(out_desc);
                        if (pipeline_->ProcessNativeFrame(in_desc, out_desc)) {
                            if (auto factory = livekit::GetNativeVideoBufferFactory(out_desc.frame_kind)) {
                                if (auto out_buf = factory(out_desc)) {
                                    out_frame = livekit::VideoFrame(
                                        std::move(out_buf), livekit::VideoBufferType::NV12);
                                    out_options = in_options;
                                    out_options.rotation = DegreesToLiveKitRotation(out_desc.rotation_degrees);
                                    handled = true;
                                }
                            }
                            if (!handled && out_desc.release_fn) {
                                out_desc.release_fn(out_desc.release_owner, nullptr);
                            }
                        }
                    }
                    if (in_desc.release_fn) {
                        in_desc.release_fn(in_desc.release_owner, nullptr);
                    }
                    if (handled) {
                        return true;
                    }
                }
            }
        }

        if (attempted_native && !pipeline_->options().enable_cpu_fallback) {
            const auto controller = pipeline_->Controller();
            if (!controller || !controller->GetConfig().RequiresPortraitSegmentation()) {
                return false;
            }
        }

        livekit::VideoFrame converted;
        const livekit::VideoFrame* cpu_src = &in_frame;
        if (in_frame.hasNativeBuffer() ||
            (in_frame.type() != livekit::VideoBufferType::I420 &&
             in_frame.type() != livekit::VideoBufferType::NV12 &&
             in_frame.type() != livekit::VideoBufferType::RGBA)) {
            converted = in_frame.convert(livekit::VideoBufferType::I420);
            cpu_src = &converted;
        }

        const auto planes = cpu_src->planeInfos();
        const uint32_t w = static_cast<uint32_t>(cpu_src->width());
        const uint32_t h = static_cast<uint32_t>(cpu_src->height());
        if (w == 0 || h == 0 || planes.empty()) {
            return false;
        }

        cohavora_video_cpu_frame_v1 cpu_in{};
        cpu_in.struct_size = sizeof(cpu_in);
        cpu_in.width = w;
        cpu_in.height = h;
        cpu_in.rotation_degrees = static_cast<uint32_t>(in_options.rotation);
        cpu_in.timestamp_us = in_options.timestamp_us;

        if (cpu_src->type() == livekit::VideoBufferType::I420 && planes.size() >= 3) {
            cpu_in.format_cap = COHAVORA_VIDEO_EFFECT_CAP_CPU_I420;
            cpu_in.plane_count = 3;
            const uint32_t cw = (w + 1u) / 2u;
            const uint32_t ch = (h + 1u) / 2u;
            cpu_in.planes[0] = {reinterpret_cast<uint8_t*>(planes[0].data_ptr), planes[0].stride, w, h, 0};
            cpu_in.planes[1] = {reinterpret_cast<uint8_t*>(planes[1].data_ptr), planes[1].stride, cw, ch, 0};
            cpu_in.planes[2] = {reinterpret_cast<uint8_t*>(planes[2].data_ptr), planes[2].stride, cw, ch, 0};
        } else if (cpu_src->type() == livekit::VideoBufferType::NV12 && planes.size() >= 2) {
            cpu_in.format_cap = COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12;
            cpu_in.plane_count = 2;
            const uint32_t cw = (w + 1u) / 2u;
            const uint32_t ch = (h + 1u) / 2u;
            cpu_in.planes[0] = {reinterpret_cast<uint8_t*>(planes[0].data_ptr), planes[0].stride, w, h, 0};
            cpu_in.planes[1] = {reinterpret_cast<uint8_t*>(planes[1].data_ptr), planes[1].stride, cw, ch, 0};
        } else if (cpu_src->type() == livekit::VideoBufferType::RGBA && planes.size() >= 1) {
            cpu_in.format_cap = COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA;
            cpu_in.plane_count = 1;
            cpu_in.planes[0] = {reinterpret_cast<uint8_t*>(planes[0].data_ptr), planes[0].stride, w, h, 0};
        } else {
            return false;
        }

        if (!in_frame.hasNativeBuffer() && pipeline_->CanProcessCpuToNative()) {
            const bool has_native_factory =
                static_cast<bool>(livekit::GetNativeVideoBufferFactory(LK_NATIVE_FRAME_DX11_SHARED_NV12)) ||
                static_cast<bool>(livekit::GetNativeVideoBufferFactory(LK_NATIVE_FRAME_METAL_CVPIXELBUFFER)) ||
                static_cast<bool>(livekit::GetNativeVideoBufferFactory(LK_NATIVE_FRAME_LINUX_DMABUF)) ||
                static_cast<bool>(livekit::GetNativeVideoBufferFactory(LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER)) ||
                static_cast<bool>(livekit::GetNativeVideoBufferFactory(LK_NATIVE_FRAME_OHOS_NATIVEBUFFER));
            if (has_native_factory) {
                lk_native_frame_descriptor out_desc{};
                out_desc.struct_size = sizeof(out_desc);
                if (pipeline_->ProcessCpuToNativeFrame(cpu_in, out_desc)) {
                    if (auto factory = livekit::GetNativeVideoBufferFactory(out_desc.frame_kind)) {
                        if (auto out_buf = factory(out_desc)) {
                            out_frame = livekit::VideoFrame(
                                std::move(out_buf), livekit::VideoBufferType::NV12);
                            out_options = in_options;
                            out_options.rotation = DegreesToLiveKitRotation(out_desc.rotation_degrees);
                            return true;
                        }
                    }
                    if (out_desc.release_fn) {
                        out_desc.release_fn(out_desc.release_owner, nullptr);
                    }
                }
            }
        }

        cohavora_video_cpu_frame_v1 cpu_out{};
        if (!pipeline_->ProcessCpuFrame(cpu_in, cpu_out)) {
            return false;
        }
        if (cpu_out.struct_size != sizeof(cohavora_video_cpu_frame_v1) ||
            cpu_out.width == 0 || cpu_out.height == 0 ||
            cpu_out.width > 16384u || cpu_out.height > 16384u) {
            return false;
        }

        livekit::VideoBufferType out_type = livekit::VideoBufferType::I420;
        uint32_t expected_planes = 0;
        if (cpu_out.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420) {
            out_type = livekit::VideoBufferType::I420;
            expected_planes = 3u;
        } else if (cpu_out.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12) {
            out_type = livekit::VideoBufferType::NV12;
            expected_planes = 2u;
        } else if (cpu_out.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA) {
            out_type = livekit::VideoBufferType::RGBA;
            expected_planes = 1u;
        } else {
            return false;
        }
        if (cpu_out.plane_count != expected_planes) {
            return false;
        }

        const uint32_t ow = cpu_out.width;
        const uint32_t oh = cpu_out.height;
        const uint32_t ocw = (ow + 1u) / 2u;
        const uint32_t och = (oh + 1u) / 2u;
        for (uint32_t i = 0; i < expected_planes; ++i) {
            const auto& sp = cpu_out.planes[i];
            if (!sp.data) {
                return false;
            }
            uint32_t plane_w = ow;
            uint32_t rows = oh;
            uint64_t row_bytes = ow;
            if (out_type == livekit::VideoBufferType::RGBA) {
                row_bytes = uint64_t{ow} * 4u;
            } else if (out_type == livekit::VideoBufferType::NV12 && i == 1u) {
                plane_w = ocw;
                rows = och;
                row_bytes = uint64_t{ocw} * 2u;
            } else if (out_type == livekit::VideoBufferType::I420 && i > 0u) {
                plane_w = ocw;
                rows = och;
                row_bytes = ocw;
            }
            if (rows == 0 || sp.stride_bytes < row_bytes ||
                (sp.width_samples != 0 && sp.width_samples < plane_w) ||
                (sp.height_samples != 0 && sp.height_samples < rows)) {
                return false;
            }
        }

        livekit::VideoFrame dst = livekit::VideoFrame::createUninit(
            static_cast<int>(cpu_out.width), static_cast<int>(cpu_out.height), out_type);
        dst.data();
        const auto dst_planes = dst.planeInfos();
        if (dst.width() != static_cast<int>(ow) ||
            dst.height() != static_cast<int>(oh) ||
            dst_planes.size() != cpu_out.plane_count) {
            return false;
        }

        for (uint32_t i = 0; i < cpu_out.plane_count; ++i) {
            uint32_t rows = oh;
            uint64_t row_bytes = ow;
            if (out_type == livekit::VideoBufferType::RGBA) {
                row_bytes = uint64_t{ow} * 4u;
            } else if (out_type == livekit::VideoBufferType::NV12 && i == 1u) {
                rows = och;
                row_bytes = uint64_t{ocw} * 2u;
            } else if (out_type == livekit::VideoBufferType::I420 && i > 0u) {
                rows = och;
                row_bytes = ocw;
            }
            if (!dst_planes[i].data_ptr ||
                dst_planes[i].stride < row_bytes ||
                dst_planes[i].size < (uint64_t{rows - 1u} * dst_planes[i].stride + row_bytes)) {
                return false;
            }
            uint8_t* dst_ptr = reinterpret_cast<uint8_t*>(dst_planes[i].data_ptr);
            const uint8_t* src_ptr = cpu_out.planes[i].data;
            for (uint32_t y = 0; y < rows; ++y) {
                std::memcpy(
                    dst_ptr + size_t{y} * dst_planes[i].stride,
                    src_ptr + size_t{y} * cpu_out.planes[i].stride_bytes,
                    static_cast<size_t>(row_bytes));
            }
        }

        out_frame = std::move(dst);
        out_options = in_options;
        out_options.rotation = DegreesToLiveKitRotation(cpu_out.rotation_degrees);
        return true;
    }

    void OnSourceStopped() noexcept override {
        if (pipeline_) {
            pipeline_->Stop();
        } else if (renderer_) {
            renderer_->ReleaseResources();
        }
    }

private:
    std::shared_ptr<cohavora::plugin::VideoEffectPipeline> pipeline_;
    std::shared_ptr<cohavora::plugin::IVideoEffectRenderer> renderer_;
};

} // namespace cohavora::media
