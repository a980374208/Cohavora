// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "qt_cpu_video_renderer.h"

#include <algorithm>
#include <cmath>

#include "libyuv/convert_argb.h"
#include "libyuv/rotate_argb.h"
#include "libyuv/scale.h"
#include <QtGui/QTransform>

namespace livekit::render {
namespace {

const libyuv::YuvConstants* SelectYuvConstants(const RenderColorSpace& color_space) {
    const auto matrix = color_space.matrix == RenderColorMatrix::Unspecified
        ? RenderColorMatrix::Bt601
        : color_space.matrix;
    const bool full_range = color_space.range == RenderColorRange::Full;

    switch (matrix) {
    case RenderColorMatrix::Bt709:
        return full_range ? &libyuv::kYuvF709Constants : &libyuv::kYuvH709Constants;
    case RenderColorMatrix::Bt2020:
        return full_range ? &libyuv::kYuvV2020Constants : &libyuv::kYuv2020Constants;
    case RenderColorMatrix::Bt601:
    case RenderColorMatrix::Unspecified:
    default:
        return full_range ? &libyuv::kYuvJPEGConstants : &libyuv::kYuvI601Constants;
    }
}

bool ComputeSmallTileScaleSize(int src_w,
                               int src_h,
                               uint32_t rotation_degrees,
                               QSize target_hint,
                               int& dst_w,
                               int& dst_h) noexcept {
    if (target_hint.width() <= 0 || target_hint.height() <= 0 || src_w < 64 || src_h < 64) {
        return false;
    }
    const bool swap_dims = (rotation_degrees == 90u || rotation_degrees == 270u);
    const int tw = swap_dims ? target_hint.height() : target_hint.width();
    const int th = swap_dims ? target_hint.width() : target_hint.height();
    if (tw <= 0 || th <= 0 || src_w < (tw * 3) / 2 || src_h < (th * 3) / 2) {
        return false;
    }
    const double scale = std::min(double(tw) / double(src_w), double(th) / double(src_h));
    if (scale >= 0.75 || scale <= 0.0) {
        return false;
    }
    int w = std::clamp(int(std::lround(src_w * scale)), 2, src_w);
    int h = std::clamp(int(std::lround(src_h * scale)), 2, src_h);
    w = std::min(src_w, (w + 1) & ~1);
    h = std::min(src_h, (h + 1) & ~1);
    if (w < 2 || h < 2 || (w == src_w && h == src_h)) {
        return false;
    }
    dst_w = w;
    dst_h = h;
    return true;
}

QImage RotateImageFast(QImage image, uint32_t rotation_degrees) {
    if (image.isNull() || rotation_degrees == 0u) {
        return image;
    }
    libyuv::RotationMode mode = libyuv::kRotate0;
    int dst_w = image.width();
    int dst_h = image.height();
    switch (rotation_degrees) {
    case 90u:
        mode = libyuv::kRotate90;
        dst_w = image.height();
        dst_h = image.width();
        break;
    case 180u:
        mode = libyuv::kRotate180;
        break;
    case 270u:
        mode = libyuv::kRotate270;
        dst_w = image.height();
        dst_h = image.width();
        break;
    default:
        return image.transformed(QTransform().rotate(static_cast<int>(rotation_degrees)));
    }
    if (image.format() == QImage::Format_ARGB32 || image.format() == QImage::Format_RGBA8888) {
        QImage rotated(dst_w, dst_h, image.format());
        if (rotated.isNull()) {
            return {};
        }
        if (libyuv::ARGBRotate(image.constBits(), image.bytesPerLine(),
                               rotated.bits(), rotated.bytesPerLine(),
                               image.width(), image.height(), mode) == 0) {
            return rotated;
        }
    }
    return image.transformed(QTransform().rotate(static_cast<int>(rotation_degrees)));
}

QImage ConvertI420Planes(const uint8_t* src_y, int stride_y,
                         const uint8_t* src_u, int stride_u,
                         const uint8_t* src_v, int stride_v,
                         int width, int height,
                         uint32_t rotation_degrees,
                         const RenderColorSpace& color_space,
                         QSize target_hint,
                         std::vector<uint8_t>* scale_scratch) {
    if (width <= 0 || height <= 0 || !src_y || !src_u || !src_v) {
        return {};
    }
    const auto* yuv_constants = SelectYuvConstants(color_space);
    int dst_w = 0;
    int dst_h = 0;
    if (ComputeSmallTileScaleSize(width, height, rotation_degrees, target_hint, dst_w, dst_h)) {
        const int cw = (dst_w + 1) / 2;
        const int ch = (dst_h + 1) / 2;
        const size_t y_bytes = size_t(dst_w) * size_t(dst_h);
        const size_t uv_bytes = size_t(cw) * size_t(ch);
        std::vector<uint8_t> local_scratch;
        auto& buf = scale_scratch ? *scale_scratch : local_scratch;
        buf.resize(y_bytes + uv_bytes * 2u);
        uint8_t* dy = buf.data();
        uint8_t* du = dy + y_bytes;
        uint8_t* dv = du + uv_bytes;
        if (libyuv::I420Scale(src_y, stride_y, src_u, stride_u, src_v, stride_v,
                              width, height,
                              dy, dst_w, du, cw, dv, cw, dst_w, dst_h,
                              libyuv::kFilterBox) == 0) {
            QImage image(dst_w, dst_h, QImage::Format_ARGB32);
            if (image.isNull()) return {};
            if (libyuv::I420ToARGBMatrix(dy, dst_w, du, cw, dv, cw,
                                         image.bits(), image.bytesPerLine(),
                                         yuv_constants, dst_w, dst_h) != 0) {
                return {};
            }
            return RotateImageFast(std::move(image), rotation_degrees);
        }
    }

    // libyuv ARGB is byte-order BGRA on little-endian Windows, which matches
    // Qt's Format_ARGB32 storage contract.
    QImage image(width, height, QImage::Format_ARGB32);
    if (image.isNull()) {
        return image;
    }
    const int result = libyuv::I420ToARGBMatrix(src_y, stride_y,
                                                src_u, stride_u,
                                                src_v, stride_v,
                                                image.bits(), image.bytesPerLine(),
                                                yuv_constants, width, height);
    if (result != 0) return {};
    return RotateImageFast(std::move(image), rotation_degrees);
}

QImage ConvertNv12Planes(const uint8_t* src_y, int stride_y,
                         const uint8_t* src_uv, int stride_uv,
                         int width, int height,
                         uint32_t rotation_degrees,
                         const RenderColorSpace& color_space,
                         QSize target_hint,
                         std::vector<uint8_t>* scale_scratch) {
    if (width <= 0 || height <= 0 || !src_y || !src_uv) {
        return {};
    }
    const auto* yuv_constants = SelectYuvConstants(color_space);
    int dst_w = 0;
    int dst_h = 0;
    if (ComputeSmallTileScaleSize(width, height, rotation_degrees, target_hint, dst_w, dst_h)) {
        const int cw = (dst_w + 1) / 2;
        const int ch = (dst_h + 1) / 2;
        const int uv_stride = cw * 2;
        const size_t y_bytes = size_t(dst_w) * size_t(dst_h);
        const size_t uv_bytes = size_t(uv_stride) * size_t(ch);
        std::vector<uint8_t> local_scratch;
        auto& buf = scale_scratch ? *scale_scratch : local_scratch;
        buf.resize(y_bytes + uv_bytes);
        uint8_t* dy = buf.data();
        uint8_t* duv = dy + y_bytes;
        if (libyuv::NV12Scale(src_y, stride_y, src_uv, stride_uv,
                              width, height,
                              dy, dst_w, duv, uv_stride, dst_w, dst_h,
                              libyuv::kFilterBox) == 0) {
            QImage image(dst_w, dst_h, QImage::Format_ARGB32);
            if (image.isNull()) return {};
            if (libyuv::NV12ToARGBMatrix(dy, dst_w, duv, uv_stride,
                                         image.bits(), image.bytesPerLine(),
                                         yuv_constants, dst_w, dst_h) != 0) {
                return {};
            }
            return RotateImageFast(std::move(image), rotation_degrees);
        }
    }

    QImage image(width, height, QImage::Format_ARGB32);
    if (image.isNull()) {
        return image;
    }
    if (libyuv::NV12ToARGBMatrix(src_y, stride_y, src_uv, stride_uv,
                                 image.bits(), image.bytesPerLine(),
                                 yuv_constants, width, height) != 0) {
        return {};
    }
    return RotateImageFast(std::move(image), rotation_degrees);
}

} // namespace

QImage QtCpuVideoRenderer::Convert(const OwnedI420Frame& frame) const {
    return Convert(frame, QSize{}, nullptr);
}

QImage QtCpuVideoRenderer::Convert(const OwnedI420Frame& frame,
                                   QSize target_hint,
                                   std::vector<uint8_t>* scale_scratch) const {
    return ConvertI420Planes(frame.data_y(), frame.stride_y(),
                             frame.data_u(), frame.stride_u(),
                             frame.data_v(), frame.stride_v(),
                             frame.width(), frame.height(),
                             static_cast<uint32_t>(frame.rotation()),
                             frame.color_space(), target_hint, scale_scratch);
}

QImage QtCpuVideoRenderer::Convert(const VideoRenderFrame& frame) const {
    return Convert(frame, QSize{}, nullptr);
}

QImage QtCpuVideoRenderer::Convert(const VideoRenderFrame& frame,
                                   QSize target_hint,
                                   std::vector<uint8_t>* scale_scratch) const {
    if (frame.nativePreview()) return {};
    if (frame.i420Owner()) return Convert(*frame.i420Owner(), target_hint, scale_scratch);
    const auto& v = frame.view();
    if (v.format == LK_RENDER_RGBA8) {
        QImage image = QImage(v.planes[0].data, int(v.width), int(v.height),
            int(v.planes[0].stride_bytes), QImage::Format_RGBA8888).copy();
        return RotateImageFast(std::move(image), v.rotation_degrees);
    }
    if (v.format == LK_RENDER_I420) {
        return ConvertI420Planes(v.planes[0].data, int(v.planes[0].stride_bytes),
                                 v.planes[1].data, int(v.planes[1].stride_bytes),
                                 v.planes[2].data, int(v.planes[2].stride_bytes),
                                 int(v.width), int(v.height),
                                 v.rotation_degrees, frame.colorSpace(),
                                 target_hint, scale_scratch);
    }
    if (v.format == LK_RENDER_NV12) {
        return ConvertNv12Planes(v.planes[0].data, int(v.planes[0].stride_bytes),
                                 v.planes[1].data, int(v.planes[1].stride_bytes),
                                 int(v.width), int(v.height),
                                 v.rotation_degrees, frame.colorSpace(),
                                 target_hint, scale_scratch);
    }
    return {};
}

} // namespace livekit::render
