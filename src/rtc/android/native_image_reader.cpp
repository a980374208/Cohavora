// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "native_image_reader.h"
#include "render/native_video_frame_contract.h"
#include "api/video/i420_buffer.h"
#include "libyuv/convert.h"

#include <android/hardware_buffer.h>
#include <fcntl.h>
#include <linux/sync_file.h>
#include <media/NdkImageReader.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <mutex>
#include <new>
#include <utility>

namespace livekit::android {

SyncFd::~SyncFd() { if (fd_ >= 0) close(fd_); }
SyncFd::SyncFd(SyncFd&& other) noexcept : fd_(other.take()) {}
SyncFd& SyncFd::operator=(SyncFd&& other) noexcept {
    if (this != &other) {
        if (fd_ >= 0) close(fd_);
        fd_ = other.take();
    }
    return *this;
}
int SyncFd::take() noexcept { return std::exchange(fd_, -1); }

namespace {
std::atomic<uint64_t> next_lease{1};
std::atomic<unsigned> remote_held{0};
std::atomic<uint64_t> remote_bytes{0};

bool WaitFence(int fd, int timeout_ms) noexcept {
    if (fd < 0) return true;
    pollfd fence{fd, POLLIN, 0};
    int result;
    do { result = poll(&fence, 1, timeout_ms); } while (result < 0 && errno == EINTR);
    return result > 0 && (fence.revents & POLLIN);
}

bool ReserveRemote(uint64_t bytes, const lk_native_frame_budget_contract& budget) noexcept {
    const auto count = remote_held.fetch_add(1, std::memory_order_relaxed);
    if (count >= budget.max_concurrent_leases) {
        remote_held.fetch_sub(1, std::memory_order_relaxed);
        return false;
    }
    const auto previously_held = remote_bytes.fetch_add(bytes, std::memory_order_relaxed);
    if (previously_held > budget.max_global_retained_bytes - bytes) {
        remote_bytes.fetch_sub(bytes, std::memory_order_relaxed);
        remote_held.fetch_sub(1, std::memory_order_relaxed);
        return false;
    }
    return true;
}
} // namespace

struct NativeImageReader::State {
    ~State() { if (reader) AImageReader_delete(reader); }
    mutable std::mutex mutex;
    AImageReader* reader = nullptr;
    ANativeWindow* window = nullptr;
    lk_native_frame_budget_contract budget{};
    lk_native_frame_path path = LK_NATIVE_PATH_LOCAL_PREVIEW;
    uint64_t frame_bytes = 0;
    bool retired = false;
    Stats stats;
};

NativeImageReader::Frame::Frame(std::shared_ptr<State> state, void* image, SyncFd ready,
                               lk_native_frame_descriptor descriptor) noexcept
    : state_(std::move(state)), image_(image), ready_(std::move(ready)),
      descriptor_(descriptor) {
    descriptor_.release_owner = this;
    descriptor_.release_fn = &ReleaseDescriptor;
}

NativeImageReader::Frame::~Frame() { Release(std::move(retirement_)); }

void NativeImageReader::Frame::ReleaseDescriptor(void* owner,
                                                 const lk_native_sync_token* sync) noexcept {
    auto* frame = static_cast<Frame*>(owner);
    frame->AccumulateRetirementFence(sync);
}

void NativeImageReader::Frame::AccumulateRetirementFence(const lk_native_sync_token* sync) noexcept {
    if (!sync || sync->struct_size != sizeof(*sync) ||
        sync->sync_kind != LK_NATIVE_SYNC_POSIX_SYNC_FD || sync->fd < 0) return;
    std::unique_lock lock(retirement_mutex_);
    if (retirement_.get() < 0) {
        SyncFd duplicate(fcntl(sync->fd, F_DUPFD_CLOEXEC, 0));
        if (duplicate.get() >= 0) {
            retirement_ = std::move(duplicate);
            return;
        }
    } else {
        sync_merge_data request{};
        request.fd2 = sync->fd;
        request.fence = -1;
        if (ioctl(retirement_.get(), SYNC_IOC_MERGE, &request) == 0 && request.fence >= 0) {
            retirement_ = SyncFd(request.fence);
            return;
        }
    }
    lock.unlock();
    // A failed duplicate or merge cannot discard GPU work covered by the
    // caller's still-live fence. This is the exceptional release path.
    WaitFence(sync->fd, -1);
}

webrtc::scoped_refptr<webrtc::I420BufferInterface> NativeImageReader::Frame::CopyToI420() const {
    auto* image = static_cast<AImage*>(image_);
    int32_t format = 0;
    if (!image || AImage_getFormat(image, &format) != AMEDIA_OK ||
        format != AIMAGE_FORMAT_YUV_420_888 || !WaitFence(ready_.get(), 10)) return nullptr;
    uint8_t* planes[3]{};
    int32_t rows[3]{}, pixels[3]{}, lengths[3]{};
    for (int i = 0; i < 3; ++i) {
        if (AImage_getPlaneData(image, i, &planes[i], &lengths[i]) != AMEDIA_OK ||
            AImage_getPlaneRowStride(image, i, &rows[i]) != AMEDIA_OK ||
            AImage_getPlanePixelStride(image, i, &pixels[i]) != AMEDIA_OK || !planes[i]) return nullptr;
    }
    int32_t img_w = 0, img_h = 0;
    AImageCropRect crop{};
    if (AImage_getWidth(image, &img_w) != AMEDIA_OK ||
        AImage_getHeight(image, &img_h) != AMEDIA_OK ||
        AImage_getCropRect(image, &crop) != AMEDIA_OK ||
        crop.left < 0 || crop.top < 0 ||
        crop.right <= crop.left || crop.bottom <= crop.top ||
        crop.right > img_w || crop.bottom > img_h ||
        (crop.left & 1) != 0 || (crop.top & 1) != 0 ||
        pixels[0] != 1 || pixels[1] != pixels[2]) {
        return nullptr;
    }
    const int width = crop.right - crop.left;
    const int height = crop.bottom - crop.top;
    const int64_t plane_offsets[3] = {
        int64_t(crop.top) * rows[0] + int64_t(crop.left) * pixels[0],
        int64_t(crop.top / 2) * rows[1] + int64_t(crop.left / 2) * pixels[1],
        int64_t(crop.top / 2) * rows[2] + int64_t(crop.left / 2) * pixels[2],
    };
    for (int i = 0; i < 3; ++i) {
        const int w = i ? (width + 1) / 2 : width;
        const int h = i ? (height + 1) / 2 : height;
        if (w <= 0 || h <= 0 || pixels[i] <= 0 || rows[i] <= 0 ||
            plane_offsets[i] < 0 ||
            plane_offsets[i] + int64_t(h - 1) * rows[i] + int64_t(w - 1) * pixels[i] + 1 > lengths[i]) {
            return nullptr;
        }
    }
    auto out = webrtc::I420Buffer::Create(width, height);
    if (libyuv::Android420ToI420(
            planes[0] + plane_offsets[0], rows[0],
            planes[1] + plane_offsets[1], rows[1],
            planes[2] + plane_offsets[2], rows[2],
            pixels[1],
            out->MutableDataY(), out->StrideY(), out->MutableDataU(), out->StrideU(),
            out->MutableDataV(), out->StrideV(), width, height) != 0) return nullptr;
    return out;
}

void NativeImageReader::Frame::Release(SyncFd retirement) noexcept {
    auto* image = static_cast<AImage*>(std::exchange(image_, nullptr));
    if (!image) return;
    const bool fenced = retirement.get() >= 0;
    // A dropped, unconsumed image still has an acquire fence. Return that
    // fence to BufferQueue so the producer cannot overwrite an unfinished write.
    if (__builtin_available(android 26, *)) {
        AImage_deleteAsync(image, fenced ? retirement.take() : ready_.take());
    }
    ready_ = SyncFd{};
    std::lock_guard lock(state_->mutex);
    ++state_->stats.released;
    if (fenced) ++state_->stats.releases_with_fence;
    --state_->stats.held;
    if (state_->path == LK_NATIVE_PATH_REMOTE_DECODE) {
        remote_bytes.fetch_sub(state_->frame_bytes, std::memory_order_relaxed);
        remote_held.fetch_sub(1, std::memory_order_relaxed);
    }
    descriptor_ = {};
}

bool NativeImageReader::Available() noexcept {
    if (__builtin_available(android 26, *)) return true;
    return false;
}

std::unique_ptr<NativeImageReader> NativeImageReader::Create(int width, int height,
                                                            lk_native_frame_path path,
                                                            bool cpu_readable) {
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096 ||
        path < LK_NATIVE_PATH_LOCAL_PREVIEW || path > LK_NATIVE_PATH_REMOTE_DECODE) {
        return {};
    }
    if (__builtin_available(android 26, *)) {
        auto state = std::make_shared<State>();
        state->path = path;
        state->budget = render::NativeFrameBudgetForPath(path);
        // PRIVATE format is opaque. Charge a conservative RGBA budget.
        state->frame_bytes = uint64_t(width) * height * 4;
        const int slots = static_cast<int>(state->budget.max_retained_per_binding + 2);
        const auto format = cpu_readable ? AIMAGE_FORMAT_YUV_420_888 : AIMAGE_FORMAT_PRIVATE;
        const uint64_t usage = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
            (cpu_readable ? AHARDWAREBUFFER_USAGE_CPU_READ_RARELY : 0);
        if (AImageReader_newWithUsage(width, height, format, usage, slots, &state->reader) != AMEDIA_OK ||
            AImageReader_getWindow(state->reader, &state->window) != AMEDIA_OK) {
            return {};
        }
        return std::unique_ptr<NativeImageReader>(new NativeImageReader(std::move(state)));
    }
    return {};
}

NativeImageReader::NativeImageReader(std::shared_ptr<State> state) noexcept
    : state_(std::move(state)) {}
NativeImageReader::~NativeImageReader() { Retire(); }
ANativeWindow* NativeImageReader::window() const noexcept { return state_->window; }

std::unique_ptr<NativeImageReader::Frame> NativeImageReader::AcquireLatest() {
    std::lock_guard lock(state_->mutex);
    if (state_->retired) return {};
    auto& stats = state_->stats;
    if (stats.held >= state_->budget.max_retained_per_binding) {
        ++stats.capacity_rejected;
        return {};
    }
    if (__builtin_available(android 26, *)) {
        AImage* raw = nullptr;
        int ready_fd = -1;
        if (AImageReader_acquireNextImageAsync(state_->reader, &raw, &ready_fd) != AMEDIA_OK)
            return {};
        SyncFd ready(ready_fd);
        // Keep each acquire fence paired with its image while dropping stale
        // frames. Some platform versions overwrite the out fence during
        // acquireLatestImageAsync's internal drain.
        for (unsigned i = 0; i < 3; ++i) {
            AImage* next = nullptr;
            int next_fd = -1;
            if (AImageReader_acquireNextImageAsync(state_->reader, &next, &next_fd) != AMEDIA_OK)
                break;
            AImage_deleteAsync(raw, ready.take());
            raw = next;
            ready = SyncFd(next_fd);
        }
        AHardwareBuffer* buffer = nullptr;
        int32_t width = 0, height = 0;
        int64_t timestamp = 0;
        if (AImage_getHardwareBuffer(raw, &buffer) != AMEDIA_OK || !buffer ||
            AImage_getWidth(raw, &width) != AMEDIA_OK ||
            AImage_getHeight(raw, &height) != AMEDIA_OK ||
            AImage_getTimestamp(raw, &timestamp) != AMEDIA_OK) {
            AImage_deleteAsync(raw, ready.take());
            return {};
        }
        AImageCropRect crop{};
        if (AImage_getCropRect(raw, &crop) == AMEDIA_OK &&
            crop.left >= 0 && crop.top >= 0 &&
            crop.right > crop.left && crop.bottom > crop.top &&
            crop.right <= width && crop.bottom <= height) {
            width = crop.right - crop.left;
            height = crop.bottom - crop.top;
        }
        if (state_->path == LK_NATIVE_PATH_REMOTE_DECODE &&
            !ReserveRemote(state_->frame_bytes, state_->budget)) {
            AImage_deleteAsync(raw, ready.take());
            ++stats.capacity_rejected;
            return {};
        }
        lk_native_frame_descriptor desc{};
        desc.struct_size = sizeof(desc);
        desc.frame_kind = LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER;
        desc.path = state_->path;
        desc.width = static_cast<uint32_t>(width);
        desc.height = static_cast<uint32_t>(height);
        desc.timestamp_us = timestamp / 1000;
        desc.allocation_id = next_lease.fetch_add(1, std::memory_order_relaxed);
        if (__builtin_available(android 31, *)) {
            uint64_t buffer_id = 0;
            if (AHardwareBuffer_getId(buffer, &buffer_id) == 0) desc.allocation_id = buffer_id;
        }
        desc.native_handle = reinterpret_cast<uintptr_t>(buffer);
        desc.ready_sync.struct_size = sizeof(desc.ready_sync);
        desc.ready_sync.sync_kind = ready.get() >= 0 ? LK_NATIVE_SYNC_POSIX_SYNC_FD : LK_NATIVE_SYNC_NONE;
        desc.ready_sync.fd = ready.get();
        auto* frame = new (std::nothrow) Frame(state_, raw, std::move(ready), desc);
        if (!frame) {
            AImage_deleteAsync(raw, ready.take());
            if (state_->path == LK_NATIVE_PATH_REMOTE_DECODE) {
                remote_bytes.fetch_sub(state_->frame_bytes, std::memory_order_relaxed);
                remote_held.fetch_sub(1, std::memory_order_relaxed);
            }
            return {};
        }
        ++stats.acquired;
        stats.peak = std::max(stats.peak, ++stats.held);
        return std::unique_ptr<Frame>(frame);
    }
    return {};
}

void NativeImageReader::Retire() noexcept {
    std::lock_guard lock(state_->mutex);
    state_->retired = true;
}
NativeImageReader::Stats NativeImageReader::stats() const noexcept {
    std::lock_guard lock(state_->mutex);
    return state_->stats;
}
} // namespace livekit::android
