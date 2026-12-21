// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>
#include <string>
#include <optional>
#ifndef LK_RENDER_MODULE_BUILD
#include <functional>
#include <mutex>
#include "api/scoped_refptr.h"
#include "api/video/nv12_buffer.h"
#include "api/video/video_frame_buffer.h"
#include "render/api/render_native_frame_contract.h"
#endif

#ifndef LK_RENDER_MODULE_BUILD
namespace webrtc {
class VideoFrame;
}
#endif

namespace livekit {

enum class VideoBufferType {
    RGBA = 0,
    ABGR,
    ARGB,
    BGRA,
    RGB24,
    I420,
    I420A,
    I422,
    I444,
    I010,
    NV12
};

struct VideoPlaneInfo {
    std::uintptr_t data_ptr{0};
    std::uint32_t stride{0};
    std::uint32_t size{0};
};

class VideoFrame {
public:
    VideoFrame();
    VideoFrame(int width, int height, VideoBufferType type, std::vector<std::uint8_t> data);
#ifndef LK_RENDER_MODULE_BUILD
    explicit VideoFrame(webrtc::scoped_refptr<webrtc::NV12Buffer> nv12_buffer);
    // The producer may recycle these pixels only after all readers release them.
    static VideoFrame fromPooledNV12(webrtc::scoped_refptr<webrtc::NV12Buffer> buffer);
    bool canRetainNV12() const noexcept { return immutable_nv12_; }
    explicit VideoFrame(webrtc::scoped_refptr<webrtc::VideoFrameBuffer> native_buffer,
                        VideoBufferType reported_type = VideoBufferType::NV12);
#endif
    virtual ~VideoFrame() = default;

    static VideoFrame create(int width, int height, VideoBufferType type);
    static VideoFrame createUninit(int width, int height, VideoBufferType type);

    int width() const noexcept { return width_; }
    int height() const noexcept { return height_; }
    VideoBufferType type() const noexcept { return type_; }
    bool isRepeatFrame() const noexcept { return is_repeat_frame_; }
    void setIsRepeatFrame(bool repeat) noexcept { is_repeat_frame_ = repeat; }

    std::uint8_t* data() noexcept;
    const std::uint8_t* data() const noexcept;
    std::size_t dataSize() const noexcept { return size_; }

#ifndef LK_RENDER_MODULE_BUILD
    webrtc::scoped_refptr<const webrtc::NV12BufferInterface> readOnlyNV12() const;
    // For producers about to overwrite every pixel in a CPU NV12 frame.
    std::uint8_t* overwriteNV12();
    webrtc::scoped_refptr<webrtc::NV12BufferInterface> nv12Buffer() const noexcept {
        return nv12_buffer_;
    }

    webrtc::scoped_refptr<webrtc::VideoFrameBuffer> videoFrameBuffer() const noexcept {
        if (native_buffer_) return native_buffer_;
        return nv12_buffer_;
    }

    bool hasNativeBuffer() const noexcept {
        return static_cast<bool>(native_buffer_);
    }
#endif

    std::vector<VideoPlaneInfo> planeInfos() const;

#ifndef LK_RENDER_MODULE_BUILD
    VideoFrame convert(VideoBufferType dst, bool flip_y = false) const;
#endif

private:
    int width_{0};
    int height_{0};
    VideoBufferType type_{VideoBufferType::RGBA};
    std::size_t size_{0};
#ifndef LK_RENDER_MODULE_BUILD
    struct NativeMapCache {
        std::mutex mutex;
        std::shared_ptr<std::vector<std::uint8_t>> packed_i420;
        webrtc::scoped_refptr<webrtc::NV12Buffer> nv12_buffer;
        webrtc::scoped_refptr<webrtc::I420BufferInterface> mapped_i420;
    };
    webrtc::scoped_refptr<webrtc::VideoFrameBuffer> native_buffer_;
    webrtc::scoped_refptr<webrtc::NV12Buffer> nv12_buffer_;
    mutable std::shared_ptr<NativeMapCache> native_cache_;
    bool immutable_nv12_ = false;
#endif
    std::shared_ptr<std::vector<std::uint8_t>> shared_data_;
    bool is_repeat_frame_{false};
};

#ifndef LK_RENDER_MODULE_BUILD
using NativeNv12FrameMapperFn =
    webrtc::scoped_refptr<webrtc::NV12BufferInterface> (*)(
        const webrtc::VideoFrameBuffer* buffer);
void RegisterNativeNv12FrameMapper(NativeNv12FrameMapperFn mapper) noexcept;
NativeNv12FrameMapperFn GetNativeNv12FrameMapper() noexcept;

using NativeVideoBufferFactoryFn =
    std::function<webrtc::scoped_refptr<webrtc::VideoFrameBuffer>(
        const lk_native_frame_descriptor& descriptor)>;
void RegisterNativeVideoBufferFactory(
    std::uint32_t frame_kind, NativeVideoBufferFactoryFn factory);
NativeVideoBufferFactoryFn GetNativeVideoBufferFactory(
    std::uint32_t frame_kind);

using NativeVideoFrameExtractorFn =
    std::function<bool(const webrtc::VideoFrame& frame,
                       lk_native_frame_descriptor* out_descriptor)>;
void RegisterNativeVideoFrameExtractor(NativeVideoFrameExtractorFn extractor);
NativeVideoFrameExtractorFn GetNativeVideoFrameExtractor();
bool HasNativeVideoFrameExtractor() noexcept;
#endif

} // namespace livekit
