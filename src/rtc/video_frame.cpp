// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "video_frame.h"
#include "libyuv/convert.h"
#include "libyuv/convert_argb.h"
#include "libyuv/convert_from.h"
#include "libyuv/convert_from_argb.h"
#include "libyuv/planar_functions.h"
#include "rtc_base/ref_counted_object.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace livekit {

namespace {
std::atomic<NativeNv12FrameMapperFn> g_native_nv12_mapper{nullptr};

std::mutex& NativeVideoBufferFactoryMutex() {
    static auto* const mutex = new std::mutex();
    return *mutex;
}

std::unordered_map<std::uint32_t, NativeVideoBufferFactoryFn>&
NativeVideoBufferFactories() {
    static auto* const factories =
        new std::unordered_map<std::uint32_t, NativeVideoBufferFactoryFn>();
    return *factories;
}

std::mutex& NativeVideoFrameExtractorMutex() {
    static auto* const mutex = new std::mutex();
    return *mutex;
}

NativeVideoFrameExtractorFn& StoredNativeVideoFrameExtractor() {
    static auto* const extractor = new NativeVideoFrameExtractorFn();
    return *extractor;
}

std::atomic<bool> g_has_native_video_frame_extractor{false};
} // namespace

void RegisterNativeNv12FrameMapper(NativeNv12FrameMapperFn mapper) noexcept {
    g_native_nv12_mapper.store(mapper, std::memory_order_release);
}

NativeNv12FrameMapperFn GetNativeNv12FrameMapper() noexcept {
    return g_native_nv12_mapper.load(std::memory_order_acquire);
}

void RegisterNativeVideoBufferFactory(
    std::uint32_t frame_kind, NativeVideoBufferFactoryFn factory) {
    std::lock_guard<std::mutex> lock(NativeVideoBufferFactoryMutex());
    auto& factories = NativeVideoBufferFactories();
    if (!factory) {
        factories.erase(frame_kind);
    } else {
        factories[frame_kind] = std::move(factory);
    }
}

NativeVideoBufferFactoryFn GetNativeVideoBufferFactory(
    std::uint32_t frame_kind) {
    std::lock_guard<std::mutex> lock(NativeVideoBufferFactoryMutex());
    const auto& factories = NativeVideoBufferFactories();
    const auto it = factories.find(frame_kind);
    return it != factories.end() ? it->second : NativeVideoBufferFactoryFn{};
}

void RegisterNativeVideoFrameExtractor(NativeVideoFrameExtractorFn extractor) {
    std::lock_guard<std::mutex> lock(NativeVideoFrameExtractorMutex());
    StoredNativeVideoFrameExtractor() = std::move(extractor);
    g_has_native_video_frame_extractor.store(
        static_cast<bool>(StoredNativeVideoFrameExtractor()),
        std::memory_order_release);
}

NativeVideoFrameExtractorFn GetNativeVideoFrameExtractor() {
    std::lock_guard<std::mutex> lock(NativeVideoFrameExtractorMutex());
    return StoredNativeVideoFrameExtractor();
}

bool HasNativeVideoFrameExtractor() noexcept {
    return g_has_native_video_frame_extractor.load(std::memory_order_acquire);
}

static std::size_t CalculateBufferSize(int width, int height, VideoBufferType type) {
    if (width <= 0 || height <= 0) return 0;
    const std::size_t w = static_cast<std::size_t>(width);
    const std::size_t h = static_cast<std::size_t>(height);
    const std::size_t cw = (w + 1) / 2;
    const std::size_t ch = (h + 1) / 2;
    switch (type) {
        case VideoBufferType::RGBA:
        case VideoBufferType::ABGR:
        case VideoBufferType::ARGB:
        case VideoBufferType::BGRA:
            return w * h * 4;
        case VideoBufferType::RGB24:
            return w * h * 3;
        case VideoBufferType::I420:
            return w * h + 2 * cw * ch;
        case VideoBufferType::I420A:
            return 2 * w * h + 2 * cw * ch;
        case VideoBufferType::I422:
            return w * h + 2 * cw * h;
        case VideoBufferType::I444:
            return w * h * 3;
        case VideoBufferType::I010:
            return (w * h + 2 * cw * ch) * 2;
        case VideoBufferType::NV12:
            return w * h + cw * ch * 2;
        default:
            return 0;
    }
}

namespace {

bool HasExclusiveNV12Ref(const webrtc::scoped_refptr<webrtc::NV12Buffer>& buffer) noexcept {
    if (!buffer) return false;
    return static_cast<const webrtc::RefCountedObject<webrtc::NV12Buffer>*>(
               buffer.get())
        ->HasOneRef();
}

} // namespace

VideoFrame::VideoFrame()
    : width_(0), height_(0), type_(VideoBufferType::RGBA), size_(0) {}

VideoFrame::VideoFrame(int width, int height, VideoBufferType type, std::vector<std::uint8_t> data)
    : width_(width), height_(height), type_(type), size_(data.size()) {
    std::size_t expected = CalculateBufferSize(width, height, type);
    if (size_ != expected) {
        throw std::invalid_argument("VideoFrame data size does not match expected size for given format and dimensions");
    }
    if (size_ == 0) {
        return;
    }
    if (type_ == VideoBufferType::NV12) {
        nv12_buffer_ = webrtc::NV12Buffer::Create(width_, height_);
        std::memcpy(nv12_buffer_->MutableDataY(), data.data(), size_);
    } else {
        shared_data_ = std::make_shared<std::vector<std::uint8_t>>(std::move(data));
    }
}

VideoFrame::VideoFrame(webrtc::scoped_refptr<webrtc::NV12Buffer> nv12_buffer)
    : width_(nv12_buffer ? nv12_buffer->width() : 0),
      height_(nv12_buffer ? nv12_buffer->height() : 0),
      type_(VideoBufferType::NV12),
      size_(CalculateBufferSize(width_, height_, VideoBufferType::NV12)),
      nv12_buffer_(std::move(nv12_buffer)) {}

VideoFrame VideoFrame::fromPooledNV12(webrtc::scoped_refptr<webrtc::NV12Buffer> buffer) {
    VideoFrame frame(std::move(buffer));
    frame.immutable_nv12_ = frame.nv12_buffer_ != nullptr;
    return frame;
}

VideoFrame::VideoFrame(webrtc::scoped_refptr<webrtc::VideoFrameBuffer> native_buffer,
                       VideoBufferType reported_type)
    : width_(native_buffer ? native_buffer->width() : 0),
      height_(native_buffer ? native_buffer->height() : 0),
      type_(reported_type),
      size_(CalculateBufferSize(width_, height_, reported_type)),
      native_buffer_(std::move(native_buffer)),
      native_cache_(native_buffer_ ? std::make_shared<NativeMapCache>() : nullptr) {}

VideoFrame VideoFrame::create(int width, int height, VideoBufferType type) {
    VideoFrame frame = createUninit(width, height, type);
    if (frame.nv12_buffer_) {
        frame.nv12_buffer_->InitializeData();
    } else if (frame.shared_data_ && !frame.shared_data_->empty()) {
        std::memset(frame.shared_data_->data(), 0, frame.shared_data_->size());
    }
    return frame;
}

VideoFrame VideoFrame::createUninit(int width, int height, VideoBufferType type) {
    std::size_t size = CalculateBufferSize(width, height, type);
    if (size == 0) {
        return VideoFrame();
    }
    if (type == VideoBufferType::NV12) {
        return VideoFrame(webrtc::NV12Buffer::Create(width, height));
    }
    VideoFrame frame;
    frame.width_ = width;
    frame.height_ = height;
    frame.type_ = type;
    frame.size_ = size;
    frame.shared_data_ = std::make_shared<std::vector<std::uint8_t>>(size);
    return frame;
}

webrtc::scoped_refptr<const webrtc::NV12BufferInterface> VideoFrame::readOnlyNV12() const {
    if (nv12_buffer_) return nv12_buffer_;
    if (!native_buffer_) return nullptr;
    if (auto mapper = GetNativeNv12FrameMapper()) {
        if (auto mapped = mapper(native_buffer_.get())) {
            return mapped;
        }
    }
    // Foreign mapped buffers may require final release on their owner thread.
    // The screen worker copies those before handing any pixels to the renderer.
    return nullptr;
}

std::uint8_t* VideoFrame::overwriteNV12() {
    if (native_buffer_ || !nv12_buffer_) return nullptr;
    immutable_nv12_ = false;
    if (!HasExclusiveNV12Ref(nv12_buffer_))
        nv12_buffer_ = webrtc::NV12Buffer::Create(width_, height_);
    return nv12_buffer_->MutableDataY();
}

std::uint8_t* VideoFrame::data() noexcept {
    immutable_nv12_ = false;
    if (native_buffer_ && type_ == VideoBufferType::I420) {
        if (!static_cast<const VideoFrame*>(this)->data()) return nullptr;
        shared_data_ = native_cache_->packed_i420;
        native_buffer_ = nullptr;
        native_cache_.reset();
    }
    if (!nv12_buffer_ && !shared_data_ && native_buffer_) {
        if (native_cache_) {
            (void)static_cast<const VideoFrame*>(this)->data();
            std::lock_guard<std::mutex> lock(native_cache_->mutex);
            if (native_cache_->nv12_buffer) {
                auto copy = webrtc::NV12Buffer::Create(width_, height_);
                libyuv::NV12Copy(
                    native_cache_->nv12_buffer->DataY(), native_cache_->nv12_buffer->StrideY(),
                    native_cache_->nv12_buffer->DataUV(), native_cache_->nv12_buffer->StrideUV(),
                    copy->MutableDataY(), copy->StrideY(),
                    copy->MutableDataUV(), copy->StrideUV(),
                    width_, height_);
                nv12_buffer_ = std::move(copy);
                type_ = VideoBufferType::NV12;
                size_ = CalculateBufferSize(width_, height_, type_);
                native_buffer_ = nullptr;
                native_cache_.reset();
                return nv12_buffer_->MutableDataY();
            }
        }
        return nullptr;
    }
    if (nv12_buffer_) {
        if (!HasExclusiveNV12Ref(nv12_buffer_)) {
            auto copy = webrtc::NV12Buffer::Create(width_, height_);
            libyuv::NV12Copy(
                nv12_buffer_->DataY(), nv12_buffer_->StrideY(),
                nv12_buffer_->DataUV(), nv12_buffer_->StrideUV(),
                copy->MutableDataY(), copy->StrideY(),
                copy->MutableDataUV(), copy->StrideUV(),
                width_, height_);
            nv12_buffer_ = std::move(copy);
        }
        // A writable mapping makes the owned CPU pixels authoritative for this copy.
        if (native_buffer_) {
            type_ = VideoBufferType::NV12;
            size_ = CalculateBufferSize(width_, height_, type_);
            native_buffer_ = nullptr;
            native_cache_.reset();
        }
        return nv12_buffer_->MutableDataY();
    }
    if (shared_data_) {
        if (shared_data_.use_count() > 1) {
            shared_data_ = std::make_shared<std::vector<std::uint8_t>>(*shared_data_);
        }
        return shared_data_->data();
    }
    return nullptr;
}

const std::uint8_t* VideoFrame::data() const noexcept {
    if (nv12_buffer_) {
        return nv12_buffer_->DataY();
    }
    if (shared_data_) {
        return shared_data_->data();
    }
    if (native_buffer_ && native_cache_) {
        std::lock_guard<std::mutex> lock(native_cache_->mutex);
        if (type_ == VideoBufferType::I420) {
            if (!native_cache_->packed_i420) {
                auto planes = native_buffer_->ToI420();
                if (!planes) return nullptr;
                auto packed = std::make_shared<std::vector<std::uint8_t>>(size_);
                const int cw = (width_ + 1) / 2;
                auto* y = packed->data();
                auto* u = y + static_cast<std::size_t>(width_) * height_;
                auto* v = u + static_cast<std::size_t>(cw) * ((height_ + 1) / 2);
                if (libyuv::I420Copy(planes->DataY(), planes->StrideY(),
                                     planes->DataU(), planes->StrideU(),
                                     planes->DataV(), planes->StrideV(),
                                     y, width_, u, cw, v, cw, width_, height_) != 0) return nullptr;
                native_cache_->packed_i420 = std::move(packed);
            }
            return native_cache_->packed_i420->data();
        }
        if (native_cache_->nv12_buffer) {
            return native_cache_->nv12_buffer->DataY();
        }
        if (auto mapper = GetNativeNv12FrameMapper()) {
            auto mapped = mapper(native_buffer_.get());
            if (mapped) {
                auto copy = webrtc::NV12Buffer::Create(width_, height_);
                libyuv::NV12Copy(
                    mapped->DataY(), mapped->StrideY(),
                    mapped->DataUV(), mapped->StrideUV(),
                    copy->MutableDataY(), copy->StrideY(),
                    copy->MutableDataUV(), copy->StrideUV(),
                    width_, height_);
                native_cache_->nv12_buffer = std::move(copy);
                return native_cache_->nv12_buffer->DataY();
            }
        }
        if (native_buffer_->type() == webrtc::VideoFrameBuffer::Type::kNV12) {
            const auto* nv12 = native_buffer_->GetNV12();
            if (nv12) {
                auto copy = webrtc::NV12Buffer::Create(width_, height_);
                libyuv::NV12Copy(
                    nv12->DataY(), nv12->StrideY(),
                    nv12->DataUV(), nv12->StrideUV(),
                    copy->MutableDataY(), copy->StrideY(),
                    copy->MutableDataUV(), copy->StrideUV(),
                    width_, height_);
                native_cache_->nv12_buffer = std::move(copy);
                return native_cache_->nv12_buffer->DataY();
            }
        }
        native_cache_->mapped_i420 = native_buffer_->ToI420();
        if (native_cache_->mapped_i420) {
            native_cache_->nv12_buffer = webrtc::NV12Buffer::Copy(*native_cache_->mapped_i420);
            return native_cache_->nv12_buffer ? native_cache_->nv12_buffer->DataY() : nullptr;
        }
    }
    return nullptr;
}

std::vector<VideoPlaneInfo> VideoFrame::planeInfos() const {
    std::vector<VideoPlaneInfo> planes;
    const std::uint8_t* raw = data();
    if (!raw || size_ == 0 || width_ <= 0 || height_ <= 0) return planes;

    const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(raw);
    const std::uint32_t w = static_cast<std::uint32_t>(width_);
    const std::uint32_t h = static_cast<std::uint32_t>(height_);
    const std::uint32_t cw = (w + 1) / 2;
    const std::uint32_t ch = (h + 1) / 2;

    if (type_ == VideoBufferType::RGBA || type_ == VideoBufferType::BGRA ||
        type_ == VideoBufferType::ARGB || type_ == VideoBufferType::ABGR) {
        planes.push_back({base, w * 4, static_cast<std::uint32_t>(size_)});
    } else if (type_ == VideoBufferType::RGB24) {
        planes.push_back({base, w * 3, static_cast<std::uint32_t>(size_)});
    } else if (type_ == VideoBufferType::I420) {
        const std::uint32_t y_size = w * h;
        const std::uint32_t uv_size = cw * ch;
        planes.push_back({base, w, y_size});
        planes.push_back({base + y_size, cw, uv_size});
        planes.push_back({base + y_size + uv_size, cw, uv_size});
    } else if (type_ == VideoBufferType::I420A) {
        const std::uint32_t y_size = w * h;
        const std::uint32_t uv_size = cw * ch;
        planes.push_back({base, w, y_size});
        planes.push_back({base + y_size, cw, uv_size});
        planes.push_back({base + y_size + uv_size, cw, uv_size});
        planes.push_back({base + y_size + uv_size * 2, w, y_size});
    } else if (type_ == VideoBufferType::I422) {
        const std::uint32_t y_size = w * h;
        const std::uint32_t uv_size = cw * h;
        planes.push_back({base, w, y_size});
        planes.push_back({base + y_size, cw, uv_size});
        planes.push_back({base + y_size + uv_size, cw, uv_size});
    } else if (type_ == VideoBufferType::I444) {
        const std::uint32_t plane_size = w * h;
        planes.push_back({base, w, plane_size});
        planes.push_back({base + plane_size, w, plane_size});
        planes.push_back({base + plane_size * 2, w, plane_size});
    } else if (type_ == VideoBufferType::I010) {
        const std::uint32_t y_stride = w * 2;
        const std::uint32_t y_size = y_stride * h;
        const std::uint32_t uv_stride = cw * 2;
        const std::uint32_t uv_size = uv_stride * ch;
        planes.push_back({base, y_stride, y_size});
        planes.push_back({base + y_size, uv_stride, uv_size});
        planes.push_back({base + y_size + uv_size, uv_stride, uv_size});
    } else if (type_ == VideoBufferType::NV12) {
        webrtc::scoped_refptr<webrtc::NV12Buffer> active_nv12 = nv12_buffer_;
        if (!active_nv12 && native_cache_) {
            std::lock_guard<std::mutex> lock(native_cache_->mutex);
            active_nv12 = native_cache_->nv12_buffer;
        }
        std::uint32_t y_stride = active_nv12
            ? static_cast<std::uint32_t>(active_nv12->StrideY())
            : w;
        std::uint32_t y_size = y_stride * h;
        std::uint32_t uv_stride = active_nv12
            ? static_cast<std::uint32_t>(active_nv12->StrideUV())
            : (cw * 2);
        std::uint32_t uv_size = uv_stride * ch;
        std::uintptr_t uv_base = active_nv12
            ? reinterpret_cast<std::uintptr_t>(active_nv12->DataUV())
            : (base + y_size);

        planes.push_back({base, y_stride, y_size});
        planes.push_back({uv_base, uv_stride, uv_size});
    }
    return planes;
}

namespace {

bool HasAlphaFormat(VideoBufferType type) noexcept {
    return type == VideoBufferType::RGBA ||
           type == VideoBufferType::ABGR ||
           type == VideoBufferType::ARGB ||
           type == VideoBufferType::BGRA ||
           type == VideoBufferType::I420A;
}

bool IsPackedRgbFormat(VideoBufferType type) noexcept {
    return type == VideoBufferType::RGBA ||
           type == VideoBufferType::ABGR ||
           type == VideoBufferType::ARGB ||
           type == VideoBufferType::BGRA ||
           type == VideoBufferType::RGB24;
}

void FlipPlaneRowsInPlace(std::uint8_t* base, std::size_t stride, int rows, std::size_t row_bytes) {
    if (!base || rows <= 1 || stride == 0 || row_bytes == 0) return;
    std::vector<std::uint8_t> tmp(row_bytes);
    for (int y = 0; y < rows / 2; ++y) {
        std::uint8_t* top = base + static_cast<std::size_t>(y) * stride;
        std::uint8_t* bottom = base + static_cast<std::size_t>(rows - 1 - y) * stride;
        std::memcpy(tmp.data(), top, row_bytes);
        std::memcpy(top, bottom, row_bytes);
        std::memcpy(bottom, tmp.data(), row_bytes);
    }
}

void FlipVideoFrameVertically(VideoFrame& frame) {
    const int w = frame.width();
    const int h = frame.height();
    if (w <= 0 || h <= 1) return;
    const int cw = (w + 1) / 2;
    const int ch = (h + 1) / 2;
    // Materialize mutable writable memory first before querying plane pointers.
    if (!frame.data()) return;
    auto planes = frame.planeInfos();
    switch (frame.type()) {
        case VideoBufferType::RGBA:
        case VideoBufferType::ABGR:
        case VideoBufferType::ARGB:
        case VideoBufferType::BGRA:
            if (!planes.empty()) {
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), planes[0].stride, h, static_cast<std::size_t>(w) * 4);
            }
            break;
        case VideoBufferType::RGB24:
            if (!planes.empty()) {
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), planes[0].stride, h, static_cast<std::size_t>(w) * 3);
            }
            break;
        case VideoBufferType::I420:
            if (planes.size() >= 3) {
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), planes[0].stride, h, static_cast<std::size_t>(w));
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[1].data_ptr), planes[1].stride, ch, static_cast<std::size_t>(cw));
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[2].data_ptr), planes[2].stride, ch, static_cast<std::size_t>(cw));
            }
            break;
        case VideoBufferType::I420A:
            if (planes.size() >= 4) {
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), planes[0].stride, h, static_cast<std::size_t>(w));
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[1].data_ptr), planes[1].stride, ch, static_cast<std::size_t>(cw));
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[2].data_ptr), planes[2].stride, ch, static_cast<std::size_t>(cw));
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[3].data_ptr), planes[3].stride, h, static_cast<std::size_t>(w));
            }
            break;
        case VideoBufferType::I422:
            if (planes.size() >= 3) {
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), planes[0].stride, h, static_cast<std::size_t>(w));
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[1].data_ptr), planes[1].stride, h, static_cast<std::size_t>(cw));
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[2].data_ptr), planes[2].stride, h, static_cast<std::size_t>(cw));
            }
            break;
        case VideoBufferType::I444:
            if (planes.size() >= 3) {
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), planes[0].stride, h, static_cast<std::size_t>(w));
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[1].data_ptr), planes[1].stride, h, static_cast<std::size_t>(w));
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[2].data_ptr), planes[2].stride, h, static_cast<std::size_t>(w));
            }
            break;
        case VideoBufferType::I010:
            if (planes.size() >= 3) {
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), planes[0].stride, h, static_cast<std::size_t>(w) * 2);
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[1].data_ptr), planes[1].stride, ch, static_cast<std::size_t>(cw) * 2);
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[2].data_ptr), planes[2].stride, ch, static_cast<std::size_t>(cw) * 2);
            }
            break;
        case VideoBufferType::NV12:
            if (planes.size() >= 2) {
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), planes[0].stride, h, static_cast<std::size_t>(w));
                FlipPlaneRowsInPlace(reinterpret_cast<std::uint8_t*>(planes[1].data_ptr), planes[1].stride, ch, static_cast<std::size_t>(cw) * 2);
            }
            break;
    }
}

void ConvertToLibyuvArgb(
    const VideoFrame& src,
    std::vector<std::uint8_t>& dst_argb,
    int width,
    int height) {
    dst_argb.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    const int dst_stride = width * 4;
    if (src.hasNativeBuffer()) {
        if (auto nv12 = src.readOnlyNV12()) {
            if (libyuv::NV12ToARGB(
                    nv12->DataY(), nv12->StrideY(),
                    nv12->DataUV(), nv12->StrideUV(),
                    dst_argb.data(), dst_stride, width, height) != 0) {
                throw std::runtime_error("libyuv::NV12ToARGB failed");
            }
            return;
        }
        auto i420 = src.videoFrameBuffer() ? src.videoFrameBuffer()->ToI420() : nullptr;
        if (!i420) {
            throw std::runtime_error("Failed to map native VideoFrame buffer");
        }
        if (libyuv::I420ToARGB(
                i420->DataY(), i420->StrideY(),
                i420->DataU(), i420->StrideU(),
                i420->DataV(), i420->StrideV(),
                dst_argb.data(), dst_stride, width, height) != 0) {
            throw std::runtime_error("libyuv::I420ToARGB failed");
        }
        return;
    }

    const auto planes = src.planeInfos();
    int rc = -1;
    switch (src.type()) {
        case VideoBufferType::BGRA:
            rc = libyuv::ARGBCopy(
                reinterpret_cast<const std::uint8_t*>(planes[0].data_ptr),
                static_cast<int>(planes[0].stride),
                dst_argb.data(), dst_stride, width, height);
            break;
        case VideoBufferType::RGBA:
            rc = libyuv::ABGRToARGB(
                reinterpret_cast<const std::uint8_t*>(planes[0].data_ptr),
                static_cast<int>(planes[0].stride),
                dst_argb.data(), dst_stride, width, height);
            break;
        case VideoBufferType::ARGB:
            rc = libyuv::BGRAToARGB(
                reinterpret_cast<const std::uint8_t*>(planes[0].data_ptr),
                static_cast<int>(planes[0].stride),
                dst_argb.data(), dst_stride, width, height);
            break;
        case VideoBufferType::ABGR:
            rc = libyuv::RGBAToARGB(
                reinterpret_cast<const std::uint8_t*>(planes[0].data_ptr),
                static_cast<int>(planes[0].stride),
                dst_argb.data(), dst_stride, width, height);
            break;
        case VideoBufferType::RGB24:
            rc = libyuv::RAWToARGB(
                reinterpret_cast<const std::uint8_t*>(planes[0].data_ptr),
                static_cast<int>(planes[0].stride),
                dst_argb.data(), dst_stride, width, height);
            break;
        case VideoBufferType::I420A:
            rc = libyuv::I420AlphaToARGB(
                reinterpret_cast<const std::uint8_t*>(planes[0].data_ptr), static_cast<int>(planes[0].stride),
                reinterpret_cast<const std::uint8_t*>(planes[1].data_ptr), static_cast<int>(planes[1].stride),
                reinterpret_cast<const std::uint8_t*>(planes[2].data_ptr), static_cast<int>(planes[2].stride),
                reinterpret_cast<const std::uint8_t*>(planes[3].data_ptr), static_cast<int>(planes[3].stride),
                dst_argb.data(), dst_stride, width, height, 0);
            break;
        case VideoBufferType::I420:
            rc = libyuv::I420ToARGB(
                reinterpret_cast<const std::uint8_t*>(planes[0].data_ptr), static_cast<int>(planes[0].stride),
                reinterpret_cast<const std::uint8_t*>(planes[1].data_ptr), static_cast<int>(planes[1].stride),
                reinterpret_cast<const std::uint8_t*>(planes[2].data_ptr), static_cast<int>(planes[2].stride),
                dst_argb.data(), dst_stride, width, height);
            break;
        case VideoBufferType::I422:
            rc = libyuv::I422ToARGB(
                reinterpret_cast<const std::uint8_t*>(planes[0].data_ptr), static_cast<int>(planes[0].stride),
                reinterpret_cast<const std::uint8_t*>(planes[1].data_ptr), static_cast<int>(planes[1].stride),
                reinterpret_cast<const std::uint8_t*>(planes[2].data_ptr), static_cast<int>(planes[2].stride),
                dst_argb.data(), dst_stride, width, height);
            break;
        case VideoBufferType::I444:
            rc = libyuv::I444ToARGB(
                reinterpret_cast<const std::uint8_t*>(planes[0].data_ptr), static_cast<int>(planes[0].stride),
                reinterpret_cast<const std::uint8_t*>(planes[1].data_ptr), static_cast<int>(planes[1].stride),
                reinterpret_cast<const std::uint8_t*>(planes[2].data_ptr), static_cast<int>(planes[2].stride),
                dst_argb.data(), dst_stride, width, height);
            break;
        case VideoBufferType::I010:
            rc = libyuv::I010ToARGB(
                reinterpret_cast<const std::uint16_t*>(planes[0].data_ptr), static_cast<int>(planes[0].stride / 2),
                reinterpret_cast<const std::uint16_t*>(planes[1].data_ptr), static_cast<int>(planes[1].stride / 2),
                reinterpret_cast<const std::uint16_t*>(planes[2].data_ptr), static_cast<int>(planes[2].stride / 2),
                dst_argb.data(), dst_stride, width, height);
            break;
        case VideoBufferType::NV12:
            rc = libyuv::NV12ToARGB(
                reinterpret_cast<const std::uint8_t*>(planes[0].data_ptr), static_cast<int>(planes[0].stride),
                reinterpret_cast<const std::uint8_t*>(planes[1].data_ptr), static_cast<int>(planes[1].stride),
                dst_argb.data(), dst_stride, width, height);
            break;
    }
    if (rc != 0) {
        throw std::runtime_error("VideoFrame::convert failed converting source to ARGB");
    }
}

void ConvertFromLibyuvArgb(
    const std::uint8_t* src_argb,
    int src_stride,
    VideoFrame& dst) {
    const int width = dst.width();
    const int height = dst.height();
    dst.data();
    const auto planes = dst.planeInfos();
    int rc = -1;
    switch (dst.type()) {
        case VideoBufferType::BGRA:
            rc = libyuv::ARGBCopy(
                src_argb, src_stride,
                reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), static_cast<int>(planes[0].stride),
                width, height);
            break;
        case VideoBufferType::RGBA:
            rc = libyuv::ARGBToABGR(
                src_argb, src_stride,
                reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), static_cast<int>(planes[0].stride),
                width, height);
            break;
        case VideoBufferType::ARGB:
            rc = libyuv::ARGBToBGRA(
                src_argb, src_stride,
                reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), static_cast<int>(planes[0].stride),
                width, height);
            break;
        case VideoBufferType::ABGR:
            rc = libyuv::ARGBToRGBA(
                src_argb, src_stride,
                reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), static_cast<int>(planes[0].stride),
                width, height);
            break;
        case VideoBufferType::RGB24:
            rc = libyuv::ARGBToRAW(
                src_argb, src_stride,
                reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), static_cast<int>(planes[0].stride),
                width, height);
            break;
        case VideoBufferType::I420A:
            rc = libyuv::ARGBToI420Alpha(
                src_argb, src_stride,
                reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), static_cast<int>(planes[0].stride),
                reinterpret_cast<std::uint8_t*>(planes[1].data_ptr), static_cast<int>(planes[1].stride),
                reinterpret_cast<std::uint8_t*>(planes[2].data_ptr), static_cast<int>(planes[2].stride),
                reinterpret_cast<std::uint8_t*>(planes[3].data_ptr), static_cast<int>(planes[3].stride),
                width, height);
            break;
        case VideoBufferType::I422:
            rc = libyuv::ARGBToI422(
                src_argb, src_stride,
                reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), static_cast<int>(planes[0].stride),
                reinterpret_cast<std::uint8_t*>(planes[1].data_ptr), static_cast<int>(planes[1].stride),
                reinterpret_cast<std::uint8_t*>(planes[2].data_ptr), static_cast<int>(planes[2].stride),
                width, height);
            break;
        case VideoBufferType::I444:
            rc = libyuv::ARGBToI444(
                src_argb, src_stride,
                reinterpret_cast<std::uint8_t*>(planes[0].data_ptr), static_cast<int>(planes[0].stride),
                reinterpret_cast<std::uint8_t*>(planes[1].data_ptr), static_cast<int>(planes[1].stride),
                reinterpret_cast<std::uint8_t*>(planes[2].data_ptr), static_cast<int>(planes[2].stride),
                width, height);
            break;
        default:
            break;
    }
    if (rc != 0) {
        throw std::runtime_error("VideoFrame::convert failed converting ARGB to target format");
    }
}

VideoFrame ConvertToI420Internal(const VideoFrame& src) {
    const int width = src.width();
    const int height = src.height();
    if (src.hasNativeBuffer()) {
        if (auto nv12 = src.readOnlyNV12()) {
            VideoFrame out = VideoFrame::createUninit(width, height, VideoBufferType::I420);
            const auto dst_planes = out.planeInfos();
            if (libyuv::NV12ToI420(
                    nv12->DataY(), nv12->StrideY(),
                    nv12->DataUV(), nv12->StrideUV(),
                    reinterpret_cast<std::uint8_t*>(dst_planes[0].data_ptr), static_cast<int>(dst_planes[0].stride),
                    reinterpret_cast<std::uint8_t*>(dst_planes[1].data_ptr), static_cast<int>(dst_planes[1].stride),
                    reinterpret_cast<std::uint8_t*>(dst_planes[2].data_ptr), static_cast<int>(dst_planes[2].stride),
                    width, height) != 0) {
                throw std::runtime_error("libyuv::NV12ToI420 failed");
            }
            return out;
        }
        auto i420 = src.videoFrameBuffer() ? src.videoFrameBuffer()->ToI420() : nullptr;
        if (!i420) {
            throw std::runtime_error("Failed to map native buffer to I420");
        }
        VideoFrame out = VideoFrame::createUninit(width, height, VideoBufferType::I420);
        const auto dst_planes = out.planeInfos();
        libyuv::I420Copy(
            i420->DataY(), i420->StrideY(),
            i420->DataU(), i420->StrideU(),
            i420->DataV(), i420->StrideV(),
            reinterpret_cast<std::uint8_t*>(dst_planes[0].data_ptr), static_cast<int>(dst_planes[0].stride),
            reinterpret_cast<std::uint8_t*>(dst_planes[1].data_ptr), static_cast<int>(dst_planes[1].stride),
            reinterpret_cast<std::uint8_t*>(dst_planes[2].data_ptr), static_cast<int>(dst_planes[2].stride),
            width, height);
        return out;
    }

    VideoFrame out = VideoFrame::createUninit(width, height, VideoBufferType::I420);
    const auto sp = src.planeInfos();
    const auto dp = out.planeInfos();
    auto* dy = reinterpret_cast<std::uint8_t*>(dp[0].data_ptr);
    auto* du = reinterpret_cast<std::uint8_t*>(dp[1].data_ptr);
    auto* dv = reinterpret_cast<std::uint8_t*>(dp[2].data_ptr);
    const int dsy = static_cast<int>(dp[0].stride);
    const int dsu = static_cast<int>(dp[1].stride);
    const int dsv = static_cast<int>(dp[2].stride);

    int rc = -1;
    switch (src.type()) {
        case VideoBufferType::RGBA:
            rc = libyuv::ABGRToI420(reinterpret_cast<const std::uint8_t*>(sp[0].data_ptr), static_cast<int>(sp[0].stride), dy, dsy, du, dsu, dv, dsv, width, height);
            break;
        case VideoBufferType::BGRA:
            rc = libyuv::ARGBToI420(reinterpret_cast<const std::uint8_t*>(sp[0].data_ptr), static_cast<int>(sp[0].stride), dy, dsy, du, dsu, dv, dsv, width, height);
            break;
        case VideoBufferType::ARGB:
            rc = libyuv::BGRAToI420(reinterpret_cast<const std::uint8_t*>(sp[0].data_ptr), static_cast<int>(sp[0].stride), dy, dsy, du, dsu, dv, dsv, width, height);
            break;
        case VideoBufferType::ABGR:
            rc = libyuv::RGBAToI420(reinterpret_cast<const std::uint8_t*>(sp[0].data_ptr), static_cast<int>(sp[0].stride), dy, dsy, du, dsu, dv, dsv, width, height);
            break;
        case VideoBufferType::RGB24:
            rc = libyuv::RAWToI420(reinterpret_cast<const std::uint8_t*>(sp[0].data_ptr), static_cast<int>(sp[0].stride), dy, dsy, du, dsu, dv, dsv, width, height);
            break;
        case VideoBufferType::I420:
        case VideoBufferType::I420A:
            rc = libyuv::I420Copy(
                reinterpret_cast<const std::uint8_t*>(sp[0].data_ptr), static_cast<int>(sp[0].stride),
                reinterpret_cast<const std::uint8_t*>(sp[1].data_ptr), static_cast<int>(sp[1].stride),
                reinterpret_cast<const std::uint8_t*>(sp[2].data_ptr), static_cast<int>(sp[2].stride),
                dy, dsy, du, dsu, dv, dsv, width, height);
            break;
        case VideoBufferType::I422:
            rc = libyuv::I422ToI420(
                reinterpret_cast<const std::uint8_t*>(sp[0].data_ptr), static_cast<int>(sp[0].stride),
                reinterpret_cast<const std::uint8_t*>(sp[1].data_ptr), static_cast<int>(sp[1].stride),
                reinterpret_cast<const std::uint8_t*>(sp[2].data_ptr), static_cast<int>(sp[2].stride),
                dy, dsy, du, dsu, dv, dsv, width, height);
            break;
        case VideoBufferType::I444:
            rc = libyuv::I444ToI420(
                reinterpret_cast<const std::uint8_t*>(sp[0].data_ptr), static_cast<int>(sp[0].stride),
                reinterpret_cast<const std::uint8_t*>(sp[1].data_ptr), static_cast<int>(sp[1].stride),
                reinterpret_cast<const std::uint8_t*>(sp[2].data_ptr), static_cast<int>(sp[2].stride),
                dy, dsy, du, dsu, dv, dsv, width, height);
            break;
        case VideoBufferType::I010:
            rc = libyuv::I010ToI420(
                reinterpret_cast<const std::uint16_t*>(sp[0].data_ptr), static_cast<int>(sp[0].stride / 2),
                reinterpret_cast<const std::uint16_t*>(sp[1].data_ptr), static_cast<int>(sp[1].stride / 2),
                reinterpret_cast<const std::uint16_t*>(sp[2].data_ptr), static_cast<int>(sp[2].stride / 2),
                dy, dsy, du, dsu, dv, dsv, width, height);
            break;
        case VideoBufferType::NV12:
            rc = libyuv::NV12ToI420(
                reinterpret_cast<const std::uint8_t*>(sp[0].data_ptr), static_cast<int>(sp[0].stride),
                reinterpret_cast<const std::uint8_t*>(sp[1].data_ptr), static_cast<int>(sp[1].stride),
                dy, dsy, du, dsu, dv, dsv, width, height);
            break;
    }
    if (rc != 0) {
        throw std::runtime_error("VideoFrame::convert failed converting source to I420");
    }
    return out;
}

VideoFrame ConvertFromI420Internal(const VideoFrame& i420_src, VideoBufferType dst_type) {
    const int width = i420_src.width();
    const int height = i420_src.height();
    if (dst_type == VideoBufferType::I420) {
        return i420_src;
    }
    VideoFrame out = VideoFrame::createUninit(width, height, dst_type);
    out.data();
    const auto sp = i420_src.planeInfos();
    const auto dp = out.planeInfos();
    const auto* sy = reinterpret_cast<const std::uint8_t*>(sp[0].data_ptr);
    const auto* su = reinterpret_cast<const std::uint8_t*>(sp[1].data_ptr);
    const auto* sv = reinterpret_cast<const std::uint8_t*>(sp[2].data_ptr);
    const int ssy = static_cast<int>(sp[0].stride);
    const int ssu = static_cast<int>(sp[1].stride);
    const int ssv = static_cast<int>(sp[2].stride);

    int rc = -1;
    switch (dst_type) {
        case VideoBufferType::RGBA:
            rc = libyuv::I420ToABGR(sy, ssy, su, ssu, sv, ssv, reinterpret_cast<std::uint8_t*>(dp[0].data_ptr), static_cast<int>(dp[0].stride), width, height);
            break;
        case VideoBufferType::BGRA:
            rc = libyuv::I420ToARGB(sy, ssy, su, ssu, sv, ssv, reinterpret_cast<std::uint8_t*>(dp[0].data_ptr), static_cast<int>(dp[0].stride), width, height);
            break;
        case VideoBufferType::ARGB:
            rc = libyuv::I420ToBGRA(sy, ssy, su, ssu, sv, ssv, reinterpret_cast<std::uint8_t*>(dp[0].data_ptr), static_cast<int>(dp[0].stride), width, height);
            break;
        case VideoBufferType::ABGR:
            rc = libyuv::I420ToRGBA(sy, ssy, su, ssu, sv, ssv, reinterpret_cast<std::uint8_t*>(dp[0].data_ptr), static_cast<int>(dp[0].stride), width, height);
            break;
        case VideoBufferType::RGB24:
            rc = libyuv::I420ToRAW(sy, ssy, su, ssu, sv, ssv, reinterpret_cast<std::uint8_t*>(dp[0].data_ptr), static_cast<int>(dp[0].stride), width, height);
            break;
        case VideoBufferType::I420A:
            rc = libyuv::I420Copy(
                sy, ssy, su, ssu, sv, ssv,
                reinterpret_cast<std::uint8_t*>(dp[0].data_ptr), static_cast<int>(dp[0].stride),
                reinterpret_cast<std::uint8_t*>(dp[1].data_ptr), static_cast<int>(dp[1].stride),
                reinterpret_cast<std::uint8_t*>(dp[2].data_ptr), static_cast<int>(dp[2].stride),
                width, height);
            if (rc == 0) {
                std::memset(reinterpret_cast<std::uint8_t*>(dp[3].data_ptr), 255, dp[3].size);
            }
            break;
        case VideoBufferType::I422:
            rc = libyuv::I420ToI422(
                sy, ssy, su, ssu, sv, ssv,
                reinterpret_cast<std::uint8_t*>(dp[0].data_ptr), static_cast<int>(dp[0].stride),
                reinterpret_cast<std::uint8_t*>(dp[1].data_ptr), static_cast<int>(dp[1].stride),
                reinterpret_cast<std::uint8_t*>(dp[2].data_ptr), static_cast<int>(dp[2].stride),
                width, height);
            break;
        case VideoBufferType::I444:
            rc = libyuv::I420ToI444(
                sy, ssy, su, ssu, sv, ssv,
                reinterpret_cast<std::uint8_t*>(dp[0].data_ptr), static_cast<int>(dp[0].stride),
                reinterpret_cast<std::uint8_t*>(dp[1].data_ptr), static_cast<int>(dp[1].stride),
                reinterpret_cast<std::uint8_t*>(dp[2].data_ptr), static_cast<int>(dp[2].stride),
                width, height);
            break;
        case VideoBufferType::I010:
            rc = libyuv::I420ToI010(
                sy, ssy, su, ssu, sv, ssv,
                reinterpret_cast<std::uint16_t*>(dp[0].data_ptr), static_cast<int>(dp[0].stride / 2),
                reinterpret_cast<std::uint16_t*>(dp[1].data_ptr), static_cast<int>(dp[1].stride / 2),
                reinterpret_cast<std::uint16_t*>(dp[2].data_ptr), static_cast<int>(dp[2].stride / 2),
                width, height);
            break;
        case VideoBufferType::NV12:
            rc = libyuv::I420ToNV12(
                sy, ssy, su, ssu, sv, ssv,
                reinterpret_cast<std::uint8_t*>(dp[0].data_ptr), static_cast<int>(dp[0].stride),
                reinterpret_cast<std::uint8_t*>(dp[1].data_ptr), static_cast<int>(dp[1].stride),
                width, height);
            break;
        case VideoBufferType::I420:
            rc = 0;
            break;
    }
    if (rc != 0) {
        throw std::runtime_error("VideoFrame::convert failed converting I420 to target format");
    }
    return out;
}

} // namespace

VideoFrame VideoFrame::convert(VideoBufferType dst, bool flip_y) const {
    if (width_ <= 0 || height_ <= 0) {
        throw std::invalid_argument("Cannot convert an empty VideoFrame");
    }

    VideoFrame result;
    if (type_ == dst && !hasNativeBuffer()) {
        result = VideoFrame::createUninit(width_, height_, dst);
        if (nv12_buffer_ && result.nv12_buffer_) {
            libyuv::NV12Copy(
                nv12_buffer_->DataY(), nv12_buffer_->StrideY(),
                nv12_buffer_->DataUV(), nv12_buffer_->StrideUV(),
                result.nv12_buffer_->MutableDataY(), result.nv12_buffer_->StrideY(),
                result.nv12_buffer_->MutableDataUV(), result.nv12_buffer_->StrideUV(),
                width_, height_);
        } else if (shared_data_ && result.shared_data_) {
            std::memcpy(result.shared_data_->data(), shared_data_->data(), size_);
        }
    } else if ((IsPackedRgbFormat(type_) || type_ == VideoBufferType::I420A ||
                type_ == VideoBufferType::I422 || type_ == VideoBufferType::I444) &&
               (IsPackedRgbFormat(dst) || dst == VideoBufferType::I420A ||
                dst == VideoBufferType::I422 || dst == VideoBufferType::I444)) {
        std::vector<std::uint8_t> argb;
        ConvertToLibyuvArgb(*this, argb, width_, height_);
        result = VideoFrame::createUninit(width_, height_, dst);
        ConvertFromLibyuvArgb(argb.data(), width_ * 4, result);
    } else if (dst == VideoBufferType::NV12 && !hasNativeBuffer() &&
               (type_ == VideoBufferType::BGRA || type_ == VideoBufferType::RGBA)) {
        const auto sp = planeInfos();
        result = VideoFrame::createUninit(width_, height_, VideoBufferType::NV12);
        const int rc = (type_ == VideoBufferType::BGRA)
            ? libyuv::ARGBToNV12(
                  reinterpret_cast<const std::uint8_t*>(sp[0].data_ptr), static_cast<int>(sp[0].stride),
                  result.nv12_buffer_->MutableDataY(), result.nv12_buffer_->StrideY(),
                  result.nv12_buffer_->MutableDataUV(), result.nv12_buffer_->StrideUV(),
                  width_, height_)
            : libyuv::ABGRToNV12(
                  reinterpret_cast<const std::uint8_t*>(sp[0].data_ptr), static_cast<int>(sp[0].stride),
                  result.nv12_buffer_->MutableDataY(), result.nv12_buffer_->StrideY(),
                  result.nv12_buffer_->MutableDataUV(), result.nv12_buffer_->StrideUV(),
                  width_, height_);
        if (rc != 0) {
            throw std::runtime_error("VideoFrame::convert packed->NV12 failed");
        }
    } else {
        VideoFrame i420 = (type_ == VideoBufferType::I420 && !hasNativeBuffer())
            ? *this
            : ConvertToI420Internal(*this);
        result = ConvertFromI420Internal(i420, dst);
    }

    if (flip_y) {
        FlipVideoFrameVertically(result);
    }
    return result;
}

} // namespace livekit
