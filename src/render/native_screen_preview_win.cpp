// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "native_screen_preview_win.h"
#include "api/video/color_space.h"
#include "api/video/video_frame.h"

namespace livekit::render {
namespace {
void CALLBACK ReleasePreview(PTP_CALLBACK_INSTANCE, void* preview, PTP_WORK) {
    delete static_cast<NativeScreenPreview*>(preview);
}

uint32_t MapRtcRotationDegrees(webrtc::VideoRotation rot) noexcept {
    switch (rot) {
    case webrtc::kVideoRotation_90: return 90;
    case webrtc::kVideoRotation_180: return 180;
    case webrtc::kVideoRotation_270: return 270;
    case webrtc::kVideoRotation_0:
    default: return 0;
    }
}

void MapRtcColorSpaceToAbi(
    const std::optional<webrtc::ColorSpace>& color_space,
    uint32_t* out_matrix,
    uint32_t* out_range) noexcept {
    uint32_t matrix = LK_RENDER_MATRIX_BT709;
    uint32_t range = LK_RENDER_RANGE_LIMITED;
    if (color_space) {
        switch (color_space->matrix()) {
        case webrtc::ColorSpace::MatrixID::kBT709:
            matrix = LK_RENDER_MATRIX_BT709;
            break;
        case webrtc::ColorSpace::MatrixID::kBT2020_NCL:
        case webrtc::ColorSpace::MatrixID::kBT2020_CL:
            matrix = LK_RENDER_MATRIX_BT2020_NCL;
            break;
        case webrtc::ColorSpace::MatrixID::kFCC:
        case webrtc::ColorSpace::MatrixID::kBT470BG:
        case webrtc::ColorSpace::MatrixID::kSMPTE170M:
        case webrtc::ColorSpace::MatrixID::kSMPTE240M:
            matrix = LK_RENDER_MATRIX_BT601;
            break;
        default:
            break;
        }
        switch (color_space->range()) {
        case webrtc::ColorSpace::RangeID::kLimited:
            range = LK_RENDER_RANGE_LIMITED;
            break;
        case webrtc::ColorSpace::RangeID::kFull:
            range = LK_RENDER_RANGE_FULL;
            break;
        default:
            break;
        }
    }
    if (out_matrix) *out_matrix = matrix;
    if (out_range) *out_range = range;
}
}
VideoRenderFrame::Ptr NativeScreenPreview::Create(const VideoFrame& frame) {
    const auto input = frame.videoFrameBuffer();
    const auto* native = D3d11Nv12FrameBuffer::FromVideoFrameBuffer(input.get());
    lk_render_dx11_texture_view view{};
    if (!native || !native->PreparePreview(view)) return {};
    view.rotation_degrees = 0;
    view.color_matrix = LK_RENDER_MATRIX_BT709;
    view.color_range = LK_RENDER_RANGE_LIMITED;
    auto result = std::shared_ptr<VideoRenderFrame>(new VideoRenderFrame);
    auto preview = std::unique_ptr<NativeScreenPreview>(new NativeScreenPreview(
        webrtc::scoped_refptr<const D3d11Nv12FrameBuffer>(native), view));
    // The last scene can outlive its window, Room and shutdown dispatcher.
    // Reserve cleanup on this worker before handing the texture to another thread.
    auto* work = CreateThreadpoolWork(ReleasePreview, preview.get(), nullptr);
    if (!work) return {};
    result->native_preview_.reset(preview.release(), [work](const NativeScreenPreview*) noexcept {
        SubmitThreadpoolWork(work);
        CloseThreadpoolWork(work);
    });
    auto& v = result->view_;
    v.struct_size = sizeof(v);
    v.width = view.width;
    v.height = view.height;
    v.format = LK_RENDER_NV12;
    v.color_matrix = view.color_matrix;
    v.color_range = view.color_range;
    return result;
}

VideoRenderFrame::Ptr NativeScreenPreview::CreateFromRtcFrame(
    const webrtc::VideoFrame& frame,
    const RenderFrameMetadata& metadata) {
    const auto input = frame.video_frame_buffer();
    const auto* native = D3d11Nv12FrameBuffer::FromVideoFrameBuffer(input.get());
    lk_render_dx11_texture_view view{};
    if (!native || !native->PreparePreview(view)) return {};
    const uint32_t rotation_deg = MapRtcRotationDegrees(frame.rotation());
    uint32_t color_matrix = LK_RENDER_MATRIX_BT709;
    uint32_t color_range = LK_RENDER_RANGE_LIMITED;
    MapRtcColorSpaceToAbi(frame.color_space(), &color_matrix, &color_range);
    view.rotation_degrees = rotation_deg;
    view.color_matrix = color_matrix;
    view.color_range = color_range;
    auto result = std::shared_ptr<VideoRenderFrame>(new VideoRenderFrame);
    auto preview = std::unique_ptr<NativeScreenPreview>(new NativeScreenPreview(
        webrtc::scoped_refptr<const D3d11Nv12FrameBuffer>(native), view));
    auto* work = CreateThreadpoolWork(ReleasePreview, preview.get(), nullptr);
    if (!work) return {};
    result->native_preview_.reset(preview.release(), [work](const NativeScreenPreview*) noexcept {
        SubmitThreadpoolWork(work);
        CloseThreadpoolWork(work);
    });
    if (metadata.valid()) {
        result->presentation_ = std::make_shared<const RenderFrameMetadata>(metadata);
    }
    auto& v = result->view_;
    v.struct_size = sizeof(v);
    v.width = view.width;
    v.height = view.height;
    v.rotation_degrees = rotation_deg;
    v.timestamp_us = frame.timestamp_us();
    v.format = LK_RENDER_NV12;
    v.color_matrix = color_matrix;
    v.color_range = color_range;
    return result;
}

VideoRenderFrame::Ptr NativeScreenPreview::ReadPixels() const {
    VideoCaptureOptions opts{};
    opts.rotation = static_cast<VideoRotation>(view_.rotation_degrees);
    const auto matrix = view_.color_matrix != LK_RENDER_MATRIX_UNSPECIFIED
        ? static_cast<RenderColorMatrix>(view_.color_matrix)
        : RenderColorMatrix::Bt709;
    const auto range = view_.color_range != LK_RENDER_RANGE_UNSPECIFIED
        ? static_cast<RenderColorRange>(view_.color_range)
        : RenderColorRange::Limited;
    return VideoRenderFrame::FromNV12(buffer_->ToNV12(), opts, {matrix, range});
}
} // namespace livekit::render
