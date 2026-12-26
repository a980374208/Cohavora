// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "native_image_reader.h"
#include "kernel_c/kernel_c_internal.h"
#include "media_resource_probe.h"
#include "render/native_video_frame_contract.h"
#include "rtc/video_frame.h"
#include "rtc/video_source.h"
#include "api/make_ref_counted.h"
#include "api/video/i420_buffer.h"
#include "api/video/video_frame.h"
#include "api/video/video_frame_buffer.h"
#include "api/video/video_rotation.h"
#include "libyuv/convert.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <android/hardware_buffer.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <jni.h>
#include <linux/sync_file.h>
#include <media/NdkImageReader.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <functional>
#include <mutex>
#include <new>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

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

#ifndef GL_TEXTURE_EXTERNAL_OES
#define GL_TEXTURE_EXTERNAL_OES 0x8D65
#endif
#ifndef EGL_IMAGE_PRESERVED_KHR
#define EGL_IMAGE_PRESERVED_KHR 0x30D2
#endif
#ifndef EGL_NATIVE_BUFFER_ANDROID
#define EGL_NATIVE_BUFFER_ANDROID 0x3140
#endif
#ifndef EGL_SYNC_NATIVE_FENCE_ANDROID
#define EGL_SYNC_NATIVE_FENCE_ANDROID 0x3144
#endif
#ifndef EGL_SYNC_NATIVE_FENCE_FD_ANDROID
#define EGL_SYNC_NATIVE_FENCE_FD_ANDROID 0x3145
#endif
#ifndef EGL_SYNC_STATUS_KHR
#define EGL_SYNC_STATUS_KHR 0x30F1
#endif
#ifndef EGL_SIGNALED_KHR
#define EGL_SIGNALED_KHR 0x30F2
#endif
#ifndef WINDOW_FORMAT_RGBA_8888
#define WINDOW_FORMAT_RGBA_8888 1
#endif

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

class AndroidNativeVideoBuffer;

std::mutex& LiveBufferRegistryMutex() {
    static auto* m = new std::mutex();
    return *m;
}

std::unordered_set<const webrtc::VideoFrameBuffer*>& LiveBufferRegistry() {
    static auto* set = new std::unordered_set<const webrtc::VideoFrameBuffer*>();
    return *set;
}

void RegisterLiveNativeBuffer(const webrtc::VideoFrameBuffer* ptr) {
    std::lock_guard<std::mutex> lock(LiveBufferRegistryMutex());
    LiveBufferRegistry().insert(ptr);
}

void UnregisterLiveNativeBuffer(const webrtc::VideoFrameBuffer* ptr) {
    std::lock_guard<std::mutex> lock(LiveBufferRegistryMutex());
    LiveBufferRegistry().erase(ptr);
}

bool IsRegisteredLiveNativeBuffer(const webrtc::VideoFrameBuffer* ptr) {
    if (!ptr) return false;
    std::lock_guard<std::mutex> lock(LiveBufferRegistryMutex());
    return LiveBufferRegistry().count(ptr) > 0;
}

void MergeSyncFd(std::mutex& mu, SyncFd& dst, int fd) noexcept {
    if (fd < 0) return;
    std::unique_lock<std::mutex> lock(mu);
    if (dst.get() < 0) {
        SyncFd dup_fd(fcntl(fd, F_DUPFD_CLOEXEC, 0));
        if (dup_fd.get() >= 0) {
            dst = std::move(dup_fd);
            return;
        }
    } else {
        sync_merge_data request{};
        request.fd2 = fd;
        request.fence = -1;
        if (ioctl(dst.get(), SYNC_IOC_MERGE, &request) == 0 && request.fence >= 0) {
            dst = SyncFd(request.fence);
            return;
        }
    }
    lock.unlock();
    WaitFence(fd, -1);
}

using FnAHardwareBufferLockPlanes = int (*)(AHardwareBuffer*,
                                            uint64_t,
                                            int32_t,
                                            const ARect*,
                                            AHardwareBuffer_Planes*);

FnAHardwareBufferLockPlanes ResolveLockPlanes() noexcept {
    static FnAHardwareBufferLockPlanes fn = reinterpret_cast<FnAHardwareBufferLockPlanes>(
        dlsym(RTLD_DEFAULT, "AHardwareBuffer_lockPlanes"));
    return fn;
}

std::once_flag& NativeHooksOnce() {
    static std::once_flag flag;
    return flag;
}

void RegisterAndroidNativeVideoFrameHooks();

using ListenerInstallerFn = std::function<bool(std::function<void()>)>;

std::mutex& WindowInstallerMapMutex() {
    static auto* m = new std::mutex();
    return *m;
}

std::unordered_map<ANativeWindow*, ListenerInstallerFn>& WindowInstallerMap() {
    static auto* map = new std::unordered_map<ANativeWindow*, ListenerInstallerFn>();
    return *map;
}

} // namespace

struct NativeImageReader::State {
    ~State();
    static void OnImageAvailable(void* context, AImageReader* /*reader*/) {
        auto* self = static_cast<State*>(context);
        if (!self) return;
        std::function<void()> cb;
        {
            std::lock_guard<std::mutex> lock(self->mutex);
            if (self->retired) return;
            cb = self->on_image_available;
        }
        if (cb) cb();
    }
    mutable std::mutex mutex;
    AImageReader* reader = nullptr;
    ANativeWindow* window = nullptr;
    lk_native_frame_budget_contract budget{};
    lk_native_frame_path path = LK_NATIVE_PATH_LOCAL_PREVIEW;
    uint64_t frame_bytes = 0;
    bool retired = false;
    std::function<void()> on_image_available;
    AImageReader_ImageListener image_listener{};
    Stats stats;
};

NativeImageReader::State::~State() {
    if (window) {
        std::lock_guard<std::mutex> lock(WindowInstallerMapMutex());
        WindowInstallerMap().erase(window);
    }
    if (reader) {
        if (__builtin_available(android 26, *)) {
            AImageReader_setImageListener(reader, nullptr);
            AImageReader_delete(reader);
        }
        reader = nullptr;
    }
    if (window) reader_windows.release();
}

NativeImageReader::Frame::Frame(std::shared_ptr<State> state, void* image, SyncFd ready,
                               lk_native_frame_descriptor descriptor) noexcept
    : state_(std::move(state)), image_(image), ready_(std::move(ready)),
      descriptor_(descriptor) {
    descriptor_.release_owner = this;
    image_leases.acquire();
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
        format != AIMAGE_FORMAT_YUV_420_888 || !WaitFence(ready_.get(), 50)) {
        return nullptr;
    }
    int32_t img_w = 0, img_h = 0;
    AImageCropRect crop{};
    if (AImage_getWidth(image, &img_w) != AMEDIA_OK ||
        AImage_getHeight(image, &img_h) != AMEDIA_OK ||
        AImage_getCropRect(image, &crop) != AMEDIA_OK ||
        crop.left < 0 || crop.top < 0 ||
        crop.right <= crop.left || crop.bottom <= crop.top ||
        crop.right > img_w || crop.bottom > img_h ||
        (crop.left & 1) != 0 || (crop.top & 1) != 0) {
        return nullptr;
    }
    const int width = crop.right - crop.left;
    const int height = crop.bottom - crop.top;

    uint8_t* planes[3]{};
    int32_t rows[3]{}, pixels[3]{}, lengths[3]{};
    bool planes_ok = true;
    media_status_t last_plane_status = AMEDIA_OK;
    for (int i = 0; i < 3; ++i) {
        media_status_t st = AImage_getPlaneData(image, i, &planes[i], &lengths[i]);
        if (st != AMEDIA_OK ||
            AImage_getPlaneRowStride(image, i, &rows[i]) != AMEDIA_OK ||
            AImage_getPlanePixelStride(image, i, &pixels[i]) != AMEDIA_OK || !planes[i]) {
            last_plane_status = st;
            planes_ok = false;
            break;
        }
    }
    if (!planes_ok) {
        if (__builtin_available(android 26, *)) {
            AHardwareBuffer* hb = nullptr;
            if (AImage_getHardwareBuffer(image, &hb) == AMEDIA_OK && hb) {
                AHardwareBuffer_Desc hb_desc{};
                AHardwareBuffer_describe(hb, &hb_desc);
                if (hb_desc.format == AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420) {
                    if (auto lock_planes = ResolveLockPlanes()) {
                        AHardwareBuffer_Planes hb_planes{};
                        if (lock_planes(hb, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN, -1, nullptr, &hb_planes) == 0 &&
                            hb_planes.planeCount >= 3 &&
                            hb_planes.planes[0].data && hb_planes.planes[1].data && hb_planes.planes[2].data &&
                            hb_planes.planes[0].pixelStride == 1 &&
                            hb_planes.planes[1].pixelStride == hb_planes.planes[2].pixelStride) {
                            auto out = webrtc::I420Buffer::Create(width, height);
                            const int64_t off0 = int64_t(crop.top) * hb_planes.planes[0].rowStride + crop.left;
                            const int64_t off1 = int64_t(crop.top / 2) * hb_planes.planes[1].rowStride +
                                int64_t(crop.left / 2) * hb_planes.planes[1].pixelStride;
                            const int64_t off2 = int64_t(crop.top / 2) * hb_planes.planes[2].rowStride +
                                int64_t(crop.left / 2) * hb_planes.planes[2].pixelStride;
                            const int rc = libyuv::Android420ToI420(
                                static_cast<const uint8_t*>(hb_planes.planes[0].data) + off0,
                                static_cast<int>(hb_planes.planes[0].rowStride),
                                static_cast<const uint8_t*>(hb_planes.planes[1].data) + off1,
                                static_cast<int>(hb_planes.planes[1].rowStride),
                                static_cast<const uint8_t*>(hb_planes.planes[2].data) + off2,
                                static_cast<int>(hb_planes.planes[2].rowStride),
                                static_cast<int>(hb_planes.planes[1].pixelStride),
                                out->MutableDataY(), out->StrideY(),
                                out->MutableDataU(), out->StrideU(),
                                out->MutableDataV(), out->StrideV(),
                                width, height);
                            AHardwareBuffer_unlock(hb, nullptr);
                            if (rc == 0) return out;
                        } else {
                            AHardwareBuffer_unlock(hb, nullptr);
                        }
                    }
                }
            }
        }
        static std::atomic<uint64_t> warn_count{0};
        const uint64_t count = warn_count.fetch_add(1, std::memory_order_relaxed);
        if (count < 3 || (count % 300) == 0) {
            __android_log_print(
                ANDROID_LOG_WARN,
                "NativeImageReader",
                "CopyToI420 plane access failed (status=%d, fmt=%d, size=%dx%d, count=%llu)",
                static_cast<int>(last_plane_status),
                format,
                img_w,
                img_h,
                static_cast<unsigned long long>(count + 1));
        }
        return nullptr;
    }
    if (pixels[0] != 1 || pixels[1] != pixels[2]) {
        return nullptr;
    }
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
    image_leases.release();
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
    std::call_once(NativeHooksOnce(), RegisterAndroidNativeVideoFrameHooks);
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
        if (state->window) {
            reader_windows.acquire();
            std::weak_ptr<State> weak_state = state;
            ListenerInstallerFn installer = [weak_state](std::function<void()> cb) -> bool {
                auto locked_state = weak_state.lock();
                if (!locked_state) return false;
                std::lock_guard<std::mutex> lock(locked_state->mutex);
                if (locked_state->retired || !locked_state->reader) return false;
                locked_state->on_image_available = std::move(cb);
                locked_state->image_listener.context = locked_state.get();
                locked_state->image_listener.onImageAvailable = &State::OnImageAvailable;
                if (__builtin_available(android 26, *)) {
                    return AImageReader_setImageListener(
                               locked_state->reader, &locked_state->image_listener) == AMEDIA_OK;
                }
                return false;
            };
            std::lock_guard<std::mutex> lock(WindowInstallerMapMutex());
            WindowInstallerMap()[state->window] = std::move(installer);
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
        for (unsigned i = 0; i < 8; ++i) {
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
    state_->on_image_available = nullptr;
    if (state_->reader) {
        if (__builtin_available(android 26, *)) {
            AImageReader_setImageListener(state_->reader, nullptr);
        }
    }
}
NativeImageReader::Stats NativeImageReader::stats() const noexcept {
    std::lock_guard lock(state_->mutex);
    return state_->stats;
}

namespace {

class AndroidNativeVideoBuffer : public webrtc::VideoFrameBuffer {
public:
    explicit AndroidNativeVideoBuffer(std::shared_ptr<NativeImageReader::Frame> owned_frame)
        : owned_frame_(std::move(owned_frame)),
          desc_(owned_frame_ ? owned_frame_->descriptor() : lk_native_frame_descriptor{}),
          is_external_(false) {
        RegisterLiveNativeBuffer(this);
    }

    AndroidNativeVideoBuffer(const lk_native_frame_descriptor& ext_desc, SyncFd ready)
        : desc_(ext_desc),
          external_hb_(reinterpret_cast<AHardwareBuffer*>(ext_desc.native_handle)),
          external_ready_(std::move(ready)),
          is_external_(true) {
        desc_.ready_sync.fd = external_ready_.get();
        desc_.ready_sync.sync_kind =
            external_ready_.get() >= 0 ? LK_NATIVE_SYNC_POSIX_SYNC_FD : LK_NATIVE_SYNC_NONE;
        if (external_hb_) {
            if (__builtin_available(android 26, *)) {
                AHardwareBuffer_acquire(external_hb_);
                buffer_refs.acquire();
            }
        }
        RegisterLiveNativeBuffer(this);
    }

    ~AndroidNativeVideoBuffer() override {
        UnregisterLiveNativeBuffer(this);
        if (owned_frame_) {
            if (external_retirement_.get() >= 0) {
                lk_native_sync_token tok{};
                tok.struct_size = sizeof(tok);
                tok.sync_kind = LK_NATIVE_SYNC_POSIX_SYNC_FD;
                tok.fd = external_retirement_.get();
                owned_frame_->AccumulateRetirementFence(&tok);
                external_retirement_ = SyncFd{};
            }
            owned_frame_.reset();
            return;
        }
        if (desc_.release_fn) {
            lk_native_sync_token tok{};
            const lk_native_sync_token* tok_ptr = nullptr;
            if (external_retirement_.get() >= 0) {
                tok.struct_size = sizeof(tok);
                tok.sync_kind = LK_NATIVE_SYNC_POSIX_SYNC_FD;
                tok.fd = external_retirement_.get();
                tok_ptr = &tok;
            }
            desc_.release_fn(desc_.release_owner, tok_ptr);
        }
        external_ready_ = SyncFd{};
        external_retirement_ = SyncFd{};
        if (external_hb_) {
            if (__builtin_available(android 26, *)) {
                AHardwareBuffer_release(external_hb_);
                buffer_refs.release();
            }
            external_hb_ = nullptr;
        }
    }

    Type type() const override { return Type::kNative; }
    int width() const override { return static_cast<int>(desc_.width); }
    int height() const override { return static_cast<int>(desc_.height); }

    webrtc::scoped_refptr<webrtc::I420BufferInterface> ToI420() override {
        if (owned_frame_) {
            return owned_frame_->CopyToI420();
        }
        if (!external_hb_ || desc_.width == 0 || desc_.height == 0) {
            return nullptr;
        }
        if (!WaitFence(external_ready_.get(), 20)) {
            return nullptr;
        }
        if (__builtin_available(android 26, *)) {
            AHardwareBuffer_Desc hb_desc{};
            AHardwareBuffer_describe(external_hb_, &hb_desc);
            const int w = static_cast<int>(desc_.width);
            const int h = static_cast<int>(desc_.height);
            if (hb_desc.format == AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM ||
                hb_desc.format == AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM) {
                void* vaddr = nullptr;
                if (AHardwareBuffer_lock(external_hb_,
                                         AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN,
                                         -1,
                                         nullptr,
                                         &vaddr) != 0 ||
                    !vaddr) {
                    return nullptr;
                }
                auto out = webrtc::I420Buffer::Create(w, h);
                const int rc = libyuv::ABGRToI420(
                    static_cast<const uint8_t*>(vaddr),
                    static_cast<int>(hb_desc.stride) * 4,
                    out->MutableDataY(), out->StrideY(),
                    out->MutableDataU(), out->StrideU(),
                    out->MutableDataV(), out->StrideV(),
                    w, h);
                AHardwareBuffer_unlock(external_hb_, nullptr);
                return rc == 0 ? out : nullptr;
            }
            if (hb_desc.format == AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420) {
                if (auto lock_planes = ResolveLockPlanes()) {
                    AHardwareBuffer_Planes planes{};
                    if (lock_planes(external_hb_,
                                    AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN,
                                    -1,
                                    nullptr,
                                    &planes) == 0 &&
                        planes.planeCount >= 3 &&
                        planes.planes[0].data &&
                        planes.planes[1].data &&
                        planes.planes[2].data) {
                        auto out = webrtc::I420Buffer::Create(w, h);
                        const int rc = libyuv::Android420ToI420(
                            static_cast<const uint8_t*>(planes.planes[0].data),
                            static_cast<int>(planes.planes[0].rowStride),
                            static_cast<const uint8_t*>(planes.planes[1].data),
                            static_cast<int>(planes.planes[1].rowStride),
                            static_cast<const uint8_t*>(planes.planes[2].data),
                            static_cast<int>(planes.planes[2].rowStride),
                            static_cast<int>(planes.planes[1].pixelStride),
                            out->MutableDataY(), out->StrideY(),
                            out->MutableDataU(), out->StrideU(),
                            out->MutableDataV(), out->StrideV(),
                            w, h);
                        AHardwareBuffer_unlock(external_hb_, nullptr);
                        return rc == 0 ? out : nullptr;
                    }
                }
            }
        }
        return nullptr;
    }

    void AccumulateRetirement(const lk_native_sync_token* sync) noexcept {
        if (!sync || sync->struct_size != sizeof(*sync) ||
            sync->sync_kind != LK_NATIVE_SYNC_POSIX_SYNC_FD || sync->fd < 0) {
            return;
        }
        if (owned_frame_) {
            owned_frame_->AccumulateRetirementFence(sync);
        } else {
            MergeSyncFd(retirement_mutex_, external_retirement_, sync->fd);
        }
    }

    bool ExtractDescriptor(int64_t timestamp_us,
                           webrtc::VideoRotation rotation,
                           lk_native_frame_descriptor* out_desc) {
        if (!out_desc || desc_.native_handle == 0 || desc_.width == 0 || desc_.height == 0) {
            return false;
        }
        struct Lease {
            webrtc::scoped_refptr<AndroidNativeVideoBuffer> self;
        };
        auto* lease = new (std::nothrow) Lease{webrtc::scoped_refptr<AndroidNativeVideoBuffer>(this)};
        if (!lease) return false;
        *out_desc = desc_;
        out_desc->timestamp_us = timestamp_us != 0 ? timestamp_us : desc_.timestamp_us;
        if (!is_external_ || rotation != webrtc::kVideoRotation_0) {
            out_desc->rotation_degrees = static_cast<uint32_t>(rotation);
        }
        out_desc->release_owner = lease;
        out_desc->release_fn = [](void* owner, const lk_native_sync_token* sync) noexcept {
            auto* l = static_cast<Lease*>(owner);
            if (!l) return;
            if (l->self) {
                l->self->AccumulateRetirement(sync);
            }
            delete l;
        };
        return true;
    }

private:
    std::shared_ptr<NativeImageReader::Frame> owned_frame_;
    lk_native_frame_descriptor desc_{};
    AHardwareBuffer* external_hb_ = nullptr;
    SyncFd external_ready_;
    std::mutex retirement_mutex_;
    SyncFd external_retirement_;
    bool is_external_ = false;
};

void RegisterAndroidNativeVideoFrameHooks() {
    RegisterNativeVideoBufferFactory(
        LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER,
        [](const lk_native_frame_descriptor& desc)
            -> webrtc::scoped_refptr<webrtc::VideoFrameBuffer> {
            if (desc.struct_size != sizeof(lk_native_frame_descriptor) ||
                desc.frame_kind != LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER ||
                desc.native_handle == 0 ||
                desc.width == 0 || desc.height == 0) {
                return nullptr;
            }
            SyncFd ready;
            if (desc.ready_sync.sync_kind == LK_NATIVE_SYNC_POSIX_SYNC_FD &&
                desc.ready_sync.fd >= 0) {
                ready = SyncFd(fcntl(desc.ready_sync.fd, F_DUPFD_CLOEXEC, 0));
            }
            return webrtc::make_ref_counted<AndroidNativeVideoBuffer>(desc, std::move(ready));
        });

    auto prev_extractor = GetNativeVideoFrameExtractor();
    RegisterNativeVideoFrameExtractor(
        [prev_extractor](const webrtc::VideoFrame& frame,
                         lk_native_frame_descriptor* out_desc) -> bool {
            if (!out_desc) return false;
            auto buf = frame.video_frame_buffer();
            if (buf && IsRegisteredLiveNativeBuffer(buf.get())) {
                auto* native_buf = static_cast<AndroidNativeVideoBuffer*>(buf.get());
                return native_buf->ExtractDescriptor(
                    frame.timestamp_us(), frame.rotation(), out_desc);
            }
            return prev_extractor ? prev_extractor(frame, out_desc) : false;
        });
}

livekit::VideoRotation ToLiveKitRotation(int deg) noexcept {
    const int norm = ((deg % 360) + 360) % 360;
    switch (norm) {
        case 90: return livekit::VideoRotation::VIDEO_ROTATION_90;
        case 180: return livekit::VideoRotation::VIDEO_ROTATION_180;
        case 270: return livekit::VideoRotation::VIDEO_ROTATION_270;
        default: return livekit::VideoRotation::VIDEO_ROTATION_0;
    }
}

webrtc::VideoRotation ToWebRtcRotation(int deg) noexcept {
    const int norm = ((deg % 360) + 360) % 360;
    switch (norm) {
        case 90: return webrtc::kVideoRotation_90;
        case 180: return webrtc::kVideoRotation_180;
        case 270: return webrtc::kVideoRotation_270;
        default: return webrtc::kVideoRotation_0;
    }
}

using FnEglGetNativeClientBufferAndroid = EGLClientBuffer(EGLAPIENTRYP)(const AHardwareBuffer*);
using FnEglCreateImageKhr = EGLImageKHR(EGLAPIENTRYP)(EGLDisplay, EGLContext, EGLenum, EGLClientBuffer, const EGLint*);
using FnEglDestroyImageKhr = EGLBoolean(EGLAPIENTRYP)(EGLDisplay, EGLImageKHR);
using FnEglCreateSyncKhr = EGLSyncKHR(EGLAPIENTRYP)(EGLDisplay, EGLenum, const EGLint*);
using FnEglDestroySyncKhr = EGLBoolean(EGLAPIENTRYP)(EGLDisplay, EGLSyncKHR);
using FnEglWaitSyncKhr = EGLBoolean(EGLAPIENTRYP)(EGLDisplay, EGLSyncKHR, EGLint);
using FnEglDupNativeFenceFdAndroid = EGLint(EGLAPIENTRYP)(EGLDisplay, EGLSyncKHR);
using FnEglGetSyncAttribKhr = EGLBoolean(EGLAPIENTRYP)(EGLDisplay, EGLSyncKHR, EGLint, EGLint*);
using FnGlEglImageTargetTexture2DOes = void(GL_APIENTRYP)(GLenum, GLeglImageOES);

struct CameraGlRenderer {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLConfig config = nullptr;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface pbuffer = EGL_NO_SURFACE;
    ANativeWindow* window = nullptr;
    EGLSurface window_surface = EGL_NO_SURFACE;
    int configured_w = 0;
    int configured_h = 0;

    GLuint oes_program = 0;
    GLint oes_pos_loc = -1;
    GLint oes_uv_loc = -1;
    GLint oes_tex_loc = -1;
    GLuint oes_tex = 0;

    GLuint yuv_program = 0;
    GLint yuv_pos_loc = -1;
    GLint yuv_uv_loc = -1;
    GLint yuv_tex_y_loc = -1;
    GLint yuv_tex_u_loc = -1;
    GLint yuv_tex_v_loc = -1;
    GLuint yuv_tex[3] = {0, 0, 0};

    std::vector<uint8_t> upload_scratch;

    FnEglGetNativeClientBufferAndroid get_native_client_buffer = nullptr;
    FnEglCreateImageKhr create_image = nullptr;
    FnEglDestroyImageKhr destroy_image = nullptr;
    FnEglCreateSyncKhr create_sync = nullptr;
    FnEglDestroySyncKhr destroy_sync = nullptr;
    FnEglWaitSyncKhr wait_sync = nullptr;
    FnEglDupNativeFenceFdAndroid dup_fence = nullptr;
    FnEglGetSyncAttribKhr get_sync_attrib = nullptr;
    FnGlEglImageTargetTexture2DOes image_target_tex_2d = nullptr;

    static GLuint CompileShader(GLenum kind, const char* src) noexcept {
        GLuint sh = glCreateShader(kind);
        if (!sh) return 0;
        glShaderSource(sh, 1, &src, nullptr);
        glCompileShader(sh);
        GLint ok = 0;
        glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            glDeleteShader(sh);
            return 0;
        }
        return sh;
    }

    static GLuint LinkProgram(const char* vsrc, const char* fsrc) noexcept {
        GLuint vs = CompileShader(GL_VERTEX_SHADER, vsrc);
        GLuint fs = CompileShader(GL_FRAGMENT_SHADER, fsrc);
        GLuint prog = 0;
        if (vs && fs) {
            prog = glCreateProgram();
            if (prog) {
                glAttachShader(prog, vs);
                glAttachShader(prog, fs);
                glLinkProgram(prog);
                GLint ok = 0;
                glGetProgramiv(prog, GL_LINK_STATUS, &ok);
                if (!ok) {
                    glDeleteProgram(prog);
                    prog = 0;
                }
            }
        }
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return prog;
    }

    bool EnsureInitialized() noexcept {
        if (context != EGL_NO_CONTEXT) return true;
        display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr)) {
            display = EGL_NO_DISPLAY;
            return false;
        }
        const EGLint cfg_attrs[] = {
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
            EGL_RED_SIZE, 8,
            EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8,
            EGL_ALPHA_SIZE, 8,
            EGL_NONE
        };
        EGLint num_cfg = 0;
        if (!eglChooseConfig(display, cfg_attrs, &config, 1, &num_cfg) || num_cfg < 1) {
            Shutdown();
            return false;
        }
        const EGLint ctx_attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
        context = eglCreateContext(display, config, EGL_NO_CONTEXT, ctx_attrs);
        if (context == EGL_NO_CONTEXT) {
            Shutdown();
            return false;
        }
        const EGLint pb_attrs[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
        pbuffer = eglCreatePbufferSurface(display, config, pb_attrs);
        if (pbuffer == EGL_NO_SURFACE ||
            !eglMakeCurrent(display, pbuffer, pbuffer, context)) {
            Shutdown();
            return false;
        }

        get_native_client_buffer = reinterpret_cast<FnEglGetNativeClientBufferAndroid>(
            eglGetProcAddress("eglGetNativeClientBufferANDROID"));
        create_image = reinterpret_cast<FnEglCreateImageKhr>(
            eglGetProcAddress("eglCreateImageKHR"));
        destroy_image = reinterpret_cast<FnEglDestroyImageKhr>(
            eglGetProcAddress("eglDestroyImageKHR"));
        create_sync = reinterpret_cast<FnEglCreateSyncKhr>(
            eglGetProcAddress("eglCreateSyncKHR"));
        destroy_sync = reinterpret_cast<FnEglDestroySyncKhr>(
            eglGetProcAddress("eglDestroySyncKHR"));
        wait_sync = reinterpret_cast<FnEglWaitSyncKhr>(
            eglGetProcAddress("eglWaitSyncKHR"));
        dup_fence = reinterpret_cast<FnEglDupNativeFenceFdAndroid>(
            eglGetProcAddress("eglDupNativeFenceFDANDROID"));
        get_sync_attrib = reinterpret_cast<FnEglGetSyncAttribKhr>(
            eglGetProcAddress("eglGetSyncAttribKHR"));
        image_target_tex_2d = reinterpret_cast<FnGlEglImageTargetTexture2DOes>(
            eglGetProcAddress("glEGLImageTargetTexture2DOES"));

        static constexpr const char* kVertSrc =
            "attribute vec2 aPos;\n"
            "attribute vec2 aUv;\n"
            "varying vec2 vUv;\n"
            "void main() {\n"
            "  gl_Position = vec4(aPos, 0.0, 1.0);\n"
            "  vUv = aUv;\n"
            "}\n";

        static constexpr const char* kOesFragSrc =
            "#extension GL_OES_EGL_image_external : require\n"
            "precision mediump float;\n"
            "uniform samplerExternalOES sTex;\n"
            "varying vec2 vUv;\n"
            "void main() {\n"
            "  gl_FragColor = vec4(texture2D(sTex, vUv).rgb, 1.0);\n"
            "}\n";

        static constexpr const char* kYuvFragSrc =
            "precision mediump float;\n"
            "uniform sampler2D sY;\n"
            "uniform sampler2D sU;\n"
            "uniform sampler2D sV;\n"
            "varying vec2 vUv;\n"
            "void main() {\n"
            "  float y = texture2D(sY, vUv).r - 0.0625;\n"
            "  float u = texture2D(sU, vUv).r - 0.5;\n"
            "  float v = texture2D(sV, vUv).r - 0.5;\n"
            "  float r = clamp(1.164 * y + 1.596 * v, 0.0, 1.0);\n"
            "  float g = clamp(1.164 * y - 0.391 * u - 0.813 * v, 0.0, 1.0);\n"
            "  float b = clamp(1.164 * y + 2.018 * u, 0.0, 1.0);\n"
            "  gl_FragColor = vec4(r, g, b, 1.0);\n"
            "}\n";

        oes_program = LinkProgram(kVertSrc, kOesFragSrc);
        if (oes_program) {
            oes_pos_loc = glGetAttribLocation(oes_program, "aPos");
            oes_uv_loc = glGetAttribLocation(oes_program, "aUv");
            oes_tex_loc = glGetUniformLocation(oes_program, "sTex");
            glGenTextures(1, &oes_tex);
            glBindTexture(GL_TEXTURE_EXTERNAL_OES, oes_tex);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }

        yuv_program = LinkProgram(kVertSrc, kYuvFragSrc);
        if (yuv_program) {
            yuv_pos_loc = glGetAttribLocation(yuv_program, "aPos");
            yuv_uv_loc = glGetAttribLocation(yuv_program, "aUv");
            yuv_tex_y_loc = glGetUniformLocation(yuv_program, "sY");
            yuv_tex_u_loc = glGetUniformLocation(yuv_program, "sU");
            yuv_tex_v_loc = glGetUniformLocation(yuv_program, "sV");
            glGenTextures(3, yuv_tex);
            for (GLuint tex : yuv_tex) {
                glBindTexture(GL_TEXTURE_2D, tex);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            }
        }
        return oes_program != 0 || yuv_program != 0;
    }

    void DetachWindow() noexcept {
        if (display != EGL_NO_DISPLAY && context != EGL_NO_CONTEXT && pbuffer != EGL_NO_SURFACE) {
            eglMakeCurrent(display, pbuffer, pbuffer, context);
        } else if (display != EGL_NO_DISPLAY) {
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        }
        if (display != EGL_NO_DISPLAY && window_surface != EGL_NO_SURFACE) {
            eglDestroySurface(display, window_surface);
        }
        window_surface = EGL_NO_SURFACE;
        if (window) {
            ANativeWindow_release(window);
            window = nullptr;
        }
        configured_w = 0;
        configured_h = 0;
    }

    void AttachWindow(ANativeWindow* new_window) noexcept {
        if (window == new_window) return;
        DetachWindow();
        if (!new_window || !EnsureInitialized()) {
            if (new_window) ANativeWindow_release(new_window);
            return;
        }
        window = new_window; // Takes caller's acquired reference.
        window_surface = eglCreateWindowSurface(display, config, window, nullptr);
        if (window_surface == EGL_NO_SURFACE) {
            DetachWindow();
        }
    }

    static void BuildQuad(int gl_rot_deg,
                          bool mirror_x,
                          float uv_scale_x,
                          float uv_scale_y,
                          GLfloat out_pos[8],
                          GLfloat out_uvs[8]) noexcept {
        const int norm_rot = ((gl_rot_deg % 360) + 360) % 360;
        static constexpr float kCorners[4][2] = {
            {-1.0f, -1.0f},
            { 1.0f, -1.0f},
            {-1.0f,  1.0f},
            { 1.0f,  1.0f}
        };
        for (int i = 0; i < 4; ++i) {
            out_pos[i * 2] = kCorners[i][0];
            out_pos[i * 2 + 1] = kCorners[i][1];
            float x = kCorners[i][0];
            const float y = kCorners[i][1];
            if (mirror_x) x = -x;
            const float u = (x + 1.0f) * 0.5f;
            const float v = (1.0f - y) * 0.5f;
            float ru = u;
            float rv = v;
            if (norm_rot == 90) {
                ru = v;
                rv = 1.0f - u;
            } else if (norm_rot == 180) {
                ru = 1.0f - u;
                rv = 1.0f - v;
            } else if (norm_rot == 270) {
                ru = 1.0f - v;
                rv = u;
            }
            out_uvs[i * 2] = ru * uv_scale_x;
            out_uvs[i * 2 + 1] = rv * uv_scale_y;
        }
    }

    bool PrepareSurfaceForFrame(int frame_w,
                                int frame_h,
                                int gl_rot_deg,
                                int expected_upright_w,
                                int expected_upright_h,
                                int& out_w,
                                int& out_h) noexcept {
        if (!window || window_surface == EGL_NO_SURFACE || frame_w <= 0 || frame_h <= 0) {
            return false;
        }
        const int norm_rot = ((gl_rot_deg % 360) + 360) % 360;
        const bool swaps = (norm_rot == 90 || norm_rot == 270);
        const int content_w = swaps ? frame_h : frame_w;
        const int content_h = swaps ? frame_w : frame_h;
        int buf_w = content_w;
        int buf_h = content_h;
        int vp_x = 0;
        int vp_y = 0;
        if (expected_upright_w > 0 && expected_upright_h > 0) {
            const float content_aspect = static_cast<float>(content_w) / static_cast<float>(content_h);
            const float exp_aspect = static_cast<float>(expected_upright_w) / static_cast<float>(expected_upright_h);
            if (std::fabs(content_aspect - exp_aspect) > 0.02f) {
                if (content_aspect > exp_aspect) {
                    buf_h = std::max(content_h, (static_cast<int>(std::lround(content_w / exp_aspect)) + 1) & ~1);
                    vp_y = (buf_h - content_h) / 2;
                } else {
                    buf_w = std::max(content_w, (static_cast<int>(std::lround(content_h * exp_aspect)) + 1) & ~1);
                    vp_x = (buf_w - content_w) / 2;
                }
            }
        }
        out_w = buf_w;
        out_h = buf_h;
        if (configured_w != buf_w || configured_h != buf_h) {
            ANativeWindow_setBuffersGeometry(window, buf_w, buf_h, WINDOW_FORMAT_RGBA_8888);
            configured_w = buf_w;
            configured_h = buf_h;
        }
        if (eglMakeCurrent(display, window_surface, window_surface, context) != EGL_TRUE) {
            DetachWindow();
            return false;
        }
        glViewport(0, 0, buf_w, buf_h);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glViewport(vp_x, vp_y, content_w, content_h);
        return true;
    }

    SyncFd ExportRetirementSync() noexcept {
        if (display != EGL_NO_DISPLAY && create_sync && destroy_sync && dup_fence) {
            const EGLint attrs[] = {EGL_NONE};
            EGLSyncKHR sync = create_sync(display, EGL_SYNC_NATIVE_FENCE_ANDROID, attrs);
            if (sync != EGL_NO_SYNC_KHR) {
                glFlush();
                SyncFd fd(dup_fence(display, sync));
                bool signaled = false;
                if (fd.get() < 0 && get_sync_attrib) {
                    EGLint status = 0;
                    if (get_sync_attrib(display, sync, EGL_SYNC_STATUS_KHR, &status) == EGL_TRUE &&
                        status == EGL_SIGNALED_KHR) {
                        signaled = true;
                    }
                }
                destroy_sync(display, sync);
                if (fd.get() >= 0 || signaled) {
                    return fd;
                }
            }
        }
        glFinish();
        return SyncFd{};
    }

    bool DrawNativeDescriptor(const lk_native_frame_descriptor& desc,
                              int gl_rot_deg,
                              bool mirror_x,
                              int expected_upright_w,
                              int expected_upright_h,
                              bool* out_released) noexcept {
        if (out_released) *out_released = false;
        if (!oes_program || !oes_tex || !get_native_client_buffer ||
            !create_image || !destroy_image || !image_target_tex_2d) {
            return false;
        }
        auto* hb = reinterpret_cast<AHardwareBuffer*>(desc.native_handle);
        if (!hb) return false;
        int out_w = 0;
        int out_h = 0;
        if (!PrepareSurfaceForFrame(static_cast<int>(desc.width),
                                    static_cast<int>(desc.height),
                                    gl_rot_deg,
                                    expected_upright_w,
                                    expected_upright_h,
                                    out_w,
                                    out_h)) {
            return false;
        }

        float uv_scale_x = 1.0f;
        float uv_scale_y = 1.0f;
        if (__builtin_available(android 26, *)) {
            AHardwareBuffer_Desc hb_desc{};
            AHardwareBuffer_describe(hb, &hb_desc);
            if (hb_desc.width > 0 && desc.width <= hb_desc.width) {
                uv_scale_x = static_cast<float>(desc.width) / static_cast<float>(hb_desc.width);
            }
            if (hb_desc.height > 0 && desc.height <= hb_desc.height) {
                uv_scale_y = static_cast<float>(desc.height) / static_cast<float>(hb_desc.height);
            }
        }

        if (desc.ready_sync.sync_kind == LK_NATIVE_SYNC_POSIX_SYNC_FD && desc.ready_sync.fd >= 0) {
            bool gpu_waited = false;
            if (create_sync && destroy_sync && wait_sync) {
                int dup_fd = fcntl(desc.ready_sync.fd, F_DUPFD_CLOEXEC, 0);
                if (dup_fd >= 0) {
                    const EGLint sync_attrs[] = {
                        EGL_SYNC_NATIVE_FENCE_FD_ANDROID, dup_fd,
                        EGL_NONE
                    };
                    EGLSyncKHR wait_s = create_sync(display, EGL_SYNC_NATIVE_FENCE_ANDROID, sync_attrs);
                    if (wait_s != EGL_NO_SYNC_KHR) {
                        gpu_waited = (wait_sync(display, wait_s, 0) == EGL_TRUE);
                        destroy_sync(display, wait_s);
                    } else {
                        close(dup_fd);
                    }
                }
            }
            if (!gpu_waited) {
                WaitFence(desc.ready_sync.fd, 15);
            }
        }

        EGLClientBuffer client = get_native_client_buffer(hb);
        if (!client) return false;
        const EGLint img_attrs[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
        EGLImageKHR image = create_image(
            display, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, client, img_attrs);
        if (image == EGL_NO_IMAGE_KHR) return false;

        GLfloat pos[8]{};
        GLfloat uvs[8]{};
        BuildQuad(gl_rot_deg, mirror_x, uv_scale_x, uv_scale_y, pos, uvs);

        glUseProgram(oes_program);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, oes_tex);
        image_target_tex_2d(GL_TEXTURE_EXTERNAL_OES, static_cast<GLeglImageOES>(image));
        glUniform1i(oes_tex_loc, 0);

        glEnableVertexAttribArray(static_cast<GLuint>(oes_pos_loc));
        glVertexAttribPointer(static_cast<GLuint>(oes_pos_loc), 2, GL_FLOAT, GL_FALSE, 0, pos);
        glEnableVertexAttribArray(static_cast<GLuint>(oes_uv_loc));
        glVertexAttribPointer(static_cast<GLuint>(oes_uv_loc), 2, GL_FLOAT, GL_FALSE, 0, uvs);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDisableVertexAttribArray(static_cast<GLuint>(oes_pos_loc));
        glDisableVertexAttribArray(static_cast<GLuint>(oes_uv_loc));

        SyncFd ret_fd = ExportRetirementSync();
        if (desc.release_fn) {
            lk_native_sync_token tok{};
            if (ret_fd.get() >= 0) {
                tok.struct_size = sizeof(tok);
                tok.sync_kind = LK_NATIVE_SYNC_POSIX_SYNC_FD;
                tok.fd = ret_fd.get();
                desc.release_fn(desc.release_owner, &tok);
            } else {
                desc.release_fn(desc.release_owner, nullptr);
            }
            if (out_released) *out_released = true;
        }

        const bool swapped = (eglSwapBuffers(display, window_surface) == EGL_TRUE);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, 0);
        destroy_image(display, image);
        if (!swapped) {
            DetachWindow();
            return false;
        }
        return true;
    }

    void UploadPlane(GLuint tex, const uint8_t* data, int w, int h, int stride) {
        glBindTexture(GL_TEXTURE_2D, tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        if (stride == w) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, w, h, 0,
                         GL_LUMINANCE, GL_UNSIGNED_BYTE, data);
        } else {
            const size_t needed = static_cast<size_t>(w) * static_cast<size_t>(h);
            if (upload_scratch.size() < needed) {
                upload_scratch.resize(needed);
            }
            for (int r = 0; r < h; ++r) {
                std::memcpy(upload_scratch.data() + static_cast<size_t>(r) * w,
                            data + static_cast<size_t>(r) * stride,
                            static_cast<size_t>(w));
            }
            glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, w, h, 0,
                         GL_LUMINANCE, GL_UNSIGNED_BYTE, upload_scratch.data());
        }
    }

    bool DrawI420Planes(int w,
                        int h,
                        const uint8_t* y,
                        int sy,
                        const uint8_t* u,
                        int su,
                        const uint8_t* v,
                        int sv,
                        int gl_rot_deg,
                        bool mirror_x,
                        int expected_upright_w = 0,
                        int expected_upright_h = 0) noexcept {
        if (!yuv_program || w <= 0 || h <= 0 || !y || !u || !v) return false;
        int out_w = 0;
        int out_h = 0;
        if (!PrepareSurfaceForFrame(w, h, gl_rot_deg, expected_upright_w, expected_upright_h, out_w, out_h)) {
            return false;
        }
        const int cw = (w + 1) / 2;
        const int ch = (h + 1) / 2;
        glUseProgram(yuv_program);
        glActiveTexture(GL_TEXTURE0);
        UploadPlane(yuv_tex[0], y, w, h, sy);
        glUniform1i(yuv_tex_y_loc, 0);

        glActiveTexture(GL_TEXTURE1);
        UploadPlane(yuv_tex[1], u, cw, ch, su);
        glUniform1i(yuv_tex_u_loc, 1);

        glActiveTexture(GL_TEXTURE2);
        UploadPlane(yuv_tex[2], v, cw, ch, sv);
        glUniform1i(yuv_tex_v_loc, 2);

        GLfloat pos[8]{};
        GLfloat uvs[8]{};
        BuildQuad(gl_rot_deg, mirror_x, 1.0f, 1.0f, pos, uvs);
        glEnableVertexAttribArray(static_cast<GLuint>(yuv_pos_loc));
        glVertexAttribPointer(static_cast<GLuint>(yuv_pos_loc), 2, GL_FLOAT, GL_FALSE, 0, pos);
        glEnableVertexAttribArray(static_cast<GLuint>(yuv_uv_loc));
        glVertexAttribPointer(static_cast<GLuint>(yuv_uv_loc), 2, GL_FLOAT, GL_FALSE, 0, uvs);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDisableVertexAttribArray(static_cast<GLuint>(yuv_pos_loc));
        glDisableVertexAttribArray(static_cast<GLuint>(yuv_uv_loc));
        if (eglSwapBuffers(display, window_surface) != EGL_TRUE) {
            DetachWindow();
            return false;
        }
        return true;
    }

    bool DrawI420(const webrtc::I420BufferInterface& i420,
                  int gl_rot_deg,
                  bool mirror_x,
                  int expected_upright_w = 0,
                  int expected_upright_h = 0) noexcept {
        return DrawI420Planes(
            i420.width(), i420.height(),
            i420.DataY(), i420.StrideY(),
            i420.DataU(), i420.StrideU(),
            i420.DataV(), i420.StrideV(),
            gl_rot_deg, mirror_x,
            expected_upright_w, expected_upright_h);
    }

    void Shutdown() noexcept {
        DetachWindow();
        if (display != EGL_NO_DISPLAY) {
            if (context != EGL_NO_CONTEXT && pbuffer != EGL_NO_SURFACE &&
                eglMakeCurrent(display, pbuffer, pbuffer, context) == EGL_TRUE) {
                if (oes_tex) { glDeleteTextures(1, &oes_tex); oes_tex = 0; }
                if (oes_program) { glDeleteProgram(oes_program); oes_program = 0; }
                if (yuv_tex[0] || yuv_tex[1] || yuv_tex[2]) {
                    glDeleteTextures(3, yuv_tex);
                    yuv_tex[0] = yuv_tex[1] = yuv_tex[2] = 0;
                }
                if (yuv_program) { glDeleteProgram(yuv_program); yuv_program = 0; }
            }
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            if (pbuffer != EGL_NO_SURFACE) {
                eglDestroySurface(display, pbuffer);
                pbuffer = EGL_NO_SURFACE;
            }
            if (context != EGL_NO_CONTEXT) {
                eglDestroyContext(display, context);
                context = EGL_NO_CONTEXT;
            }
            eglTerminate(display);
            display = EGL_NO_DISPLAY;
        }
    }
};

class CameraNativeSession {
public:
    static std::unique_ptr<CameraNativeSession> Create(
        std::shared_ptr<livekit::VideoSource> source, int width, int height) {
        if (!source || width <= 0 || height <= 0 || width > 4096 || height > 4096) {
            return nullptr;
        }
        AImageReader* reader = nullptr;
        if (AImageReader_new(width, height, AIMAGE_FORMAT_YUV_420_888, 4, &reader) != AMEDIA_OK ||
            !reader) {
            __android_log_print(
                ANDROID_LOG_WARN,
                "CameraNativeSession",
                "AImageReader_new(%dx%d, YUV_420_888) failed",
                width,
                height);
            return nullptr;
        }
        ANativeWindow* window = nullptr;
        if (AImageReader_getWindow(reader, &window) != AMEDIA_OK || !window) {
            AImageReader_delete(reader);
            return nullptr;
        }

        auto session = std::unique_ptr<CameraNativeSession>(
            new CameraNativeSession(std::move(source), reader, window, width, height));
        if (!session->Start()) {
            return nullptr;
        }
        return session;
    }

    ~CameraNativeSession() { Destroy(); }

    ANativeWindow* InputWindow() const noexcept {
        return input_window_;
    }

    int HeldCount() const noexcept {
        return held_count_.load(std::memory_order_relaxed);
    }

    void SetTransform(int sensor_orientation_deg,
                      int expected_frame_rotation_deg,
                      bool front_camera) noexcept {
        std::lock_guard<std::mutex> lock(render_mutex_);
        sensor_orientation_deg_ = sensor_orientation_deg;
        expected_frame_rotation_deg_ = expected_frame_rotation_deg;
        front_camera_ = front_camera;
    }

    void SetPreviewSurface(ANativeWindow* new_window) {
        std::unique_lock<std::mutex> lock(render_mutex_);
        if (stopping_.load(std::memory_order_acquire)) {
            if (new_window) ANativeWindow_release(new_window);
            return;
        }
        if (pending_window_) {
            ANativeWindow_release(pending_window_);
            pending_window_ = nullptr;
        }
        pending_window_ = new_window; // Takes caller's ref.
        window_dirty_ = true;
        const uint64_t target_gen = ++window_gen_;
        if (!new_window) {
            has_pending_frame_ = false;
            pending_frame_ = PendingFrame{};
        }
        render_cv_.notify_one();
        // Wait for the GL render thread to detach/release the old ANativeWindow
        // so TextureView/SurfaceView teardown never races EGLSwapBuffers.
        window_cv_.wait(lock, [this, target_gen]() {
            return applied_window_gen_ >= target_gen ||
                   stopping_.load(std::memory_order_acquire);
        });
    }

    void Destroy() {
        if (stopping_.exchange(true, std::memory_order_acq_rel)) {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(reader_mutex_);
            if (reader_) {
                AImageReader_setImageListener(reader_, nullptr);
            }
        }
        if (preview_sub_) {
            preview_sub_->disconnect();
            preview_sub_.reset();
        }
        {
            std::lock_guard<std::mutex> lock(render_mutex_);
            has_pending_frame_ = false;
            pending_frame_ = PendingFrame{};
            if (pending_window_) {
                ANativeWindow_release(pending_window_);
                pending_window_ = nullptr;
            }
            window_dirty_ = true;
            ++window_gen_;
        }
        render_cv_.notify_all();
        window_cv_.notify_all();
        if (render_thread_.joinable()) {
            render_thread_.join();
        }
        {
            std::lock_guard<std::mutex> lock(reader_mutex_);
            if (reader_) {
                AImageReader_delete(reader_);
                reader_ = nullptr;
            }
            input_window_ = nullptr;
        }
    }

private:
    struct PendingFrame {
        livekit::VideoFrame frame;
        int64_t timestamp_us = 0;
        int actual_rotation_deg = 0;
        int sensor_orientation_deg = 270;
        int expected_frame_rotation_deg = 270;
        bool front_camera = true;
    };

    static void OnImageAvailableStatic(void* context, AImageReader* /*reader*/) {
        auto* self = static_cast<CameraNativeSession*>(context);
        if (self) {
            self->OnCameraImageAvailable();
        }
    }

    CameraNativeSession(std::shared_ptr<livekit::VideoSource> source,
                        AImageReader* reader,
                        ANativeWindow* input_window,
                        int session_width,
                        int session_height)
        : video_source_(std::move(source)),
          reader_(reader),
          input_window_(input_window),
          session_width_(session_width),
          session_height_(session_height) {}

    bool Start() {
        render_thread_ = std::thread([this]() { RenderLoop(); });

        preview_sub_ = video_source_->subscribe(
            [this](const livekit::VideoFrame& frame,
                   const livekit::VideoCaptureOptions& options) {
                if (stopping_.load(std::memory_order_acquire)) return;
                std::lock_guard<std::mutex> lock(render_mutex_);
                if (stopping_.load(std::memory_order_acquire) || !has_active_or_pending_window_) {
                    return;
                }
                pending_frame_.frame = frame;
                pending_frame_.timestamp_us = options.timestamp_us;
                pending_frame_.actual_rotation_deg = static_cast<int>(options.rotation);
                pending_frame_.sensor_orientation_deg = sensor_orientation_deg_;
                pending_frame_.expected_frame_rotation_deg = expected_frame_rotation_deg_;
                pending_frame_.front_camera = front_camera_;
                has_pending_frame_ = true;
                render_cv_.notify_one();
            });

        std::lock_guard<std::mutex> lock(reader_mutex_);
        if (!reader_) return false;
        image_listener_.context = this;
        image_listener_.onImageAvailable = &CameraNativeSession::OnImageAvailableStatic;
        if (AImageReader_setImageListener(reader_, &image_listener_) != AMEDIA_OK) {
            __android_log_print(
                ANDROID_LOG_WARN,
                "CameraNativeSession",
                "AImageReader_setImageListener failed");
            return false;
        }
        return true;
    }

    void LogCaptureFailure(const char* reason, int detail) {
        const uint64_t count = failed_frames_.fetch_add(1, std::memory_order_relaxed);
        if (count < 3 || (count % 300) == 0) {
            __android_log_print(
                ANDROID_LOG_WARN,
                "CameraNativeSession",
                "Capture drop: %s (detail=%d, count=%llu)",
                reason,
                detail,
                static_cast<unsigned long long>(count + 1));
        }
    }

    void OnCameraImageAvailable() {
        if (stopping_.load(std::memory_order_acquire) || !video_source_) {
            return;
        }
        livekit::VideoFrame out_frame;
        int64_t timestamp_us = 0;
        bool frame_ready = false;
        {
            std::lock_guard<std::mutex> lock(reader_mutex_);
            if (stopping_.load(std::memory_order_acquire) || !reader_) {
                return;
            }
            AImage* image = nullptr;
            const media_status_t acq_rc = AImageReader_acquireLatestImage(reader_, &image);
            if (acq_rc != AMEDIA_OK || !image) {
                if (acq_rc != AMEDIA_IMGREADER_NO_BUFFER_AVAILABLE) {
                    LogCaptureFailure("acquireLatestImage", static_cast<int>(acq_rc));
                }
                return;
            }
            held_count_.fetch_add(1, std::memory_order_relaxed);

            int32_t format = 0;
            int32_t img_w = 0;
            int32_t img_h = 0;
            int64_t ts_ns = 0;
            AImageCropRect crop{};
            uint8_t* planes[3]{};
            int32_t rows[3]{};
            int32_t pixels[3]{};
            int32_t lengths[3]{};
            bool valid = (AImage_getFormat(image, &format) == AMEDIA_OK &&
                          format == AIMAGE_FORMAT_YUV_420_888 &&
                          AImage_getWidth(image, &img_w) == AMEDIA_OK &&
                          AImage_getHeight(image, &img_h) == AMEDIA_OK &&
                          AImage_getCropRect(image, &crop) == AMEDIA_OK &&
                          AImage_getTimestamp(image, &ts_ns) == AMEDIA_OK);
            if (valid) {
                for (int i = 0; i < 3; ++i) {
                    if (AImage_getPlaneData(image, i, &planes[i], &lengths[i]) != AMEDIA_OK ||
                        AImage_getPlaneRowStride(image, i, &rows[i]) != AMEDIA_OK ||
                        AImage_getPlanePixelStride(image, i, &pixels[i]) != AMEDIA_OK ||
                        !planes[i]) {
                        valid = false;
                        break;
                    }
                }
            }

            if (valid &&
                crop.left >= 0 && crop.top >= 0 &&
                crop.right > crop.left && crop.bottom > crop.top &&
                crop.right <= img_w && crop.bottom <= img_h &&
                (crop.left & 1) == 0 && (crop.top & 1) == 0 &&
                pixels[0] == 1 && pixels[1] == pixels[2] && pixels[1] > 0) {
                const int out_w = (crop.right - crop.left) & ~1;
                const int out_h = (crop.bottom - crop.top) & ~1;
                const int64_t plane_offsets[3] = {
                    int64_t(crop.top) * rows[0] + int64_t(crop.left) * pixels[0],
                    int64_t(crop.top / 2) * rows[1] + int64_t(crop.left / 2) * pixels[1],
                    int64_t(crop.top / 2) * rows[2] + int64_t(crop.left / 2) * pixels[2],
                };
                bool bounds_ok = out_w > 0 && out_h > 0;
                for (int i = 0; i < 3 && bounds_ok; ++i) {
                    const int pw = i ? (out_w + 1) / 2 : out_w;
                    const int ph = i ? (out_h + 1) / 2 : out_h;
                    if (pw <= 0 || ph <= 0 || pixels[i] <= 0 || rows[i] <= 0 ||
                        plane_offsets[i] < 0 ||
                        plane_offsets[i] + int64_t(ph - 1) * rows[i] +
                            int64_t(pw - 1) * pixels[i] + 1 > lengths[i]) {
                        bounds_ok = false;
                    }
                }
                if (bounds_ok) {
                    out_frame = livekit::VideoFrame::createUninit(
                        out_w, out_h, livekit::VideoBufferType::I420);
                    uint8_t* dst = out_frame.data();
                    if (dst) {
                        const int cw = (out_w + 1) / 2;
                        const int ch = (out_h + 1) / 2;
                        const size_t y_bytes = static_cast<size_t>(out_w) * static_cast<size_t>(out_h);
                        const size_t uv_bytes = static_cast<size_t>(cw) * static_cast<size_t>(ch);
                        uint8_t* dst_y = dst;
                        uint8_t* dst_u = dst_y + y_bytes;
                        uint8_t* dst_v = dst_u + uv_bytes;
                        if (libyuv::Android420ToI420(
                                planes[0] + plane_offsets[0], rows[0],
                                planes[1] + plane_offsets[1], rows[1],
                                planes[2] + plane_offsets[2], rows[2],
                                pixels[1],
                                dst_y, out_w,
                                dst_u, cw,
                                dst_v, cw,
                                out_w, out_h) == 0) {
                            timestamp_us = ts_ns / 1000;
                            frame_ready = true;
                            const uint64_t ok_count =
                                captured_frames_.fetch_add(1, std::memory_order_relaxed);
                            if (ok_count == 0) {
                                __android_log_print(
                                    ANDROID_LOG_INFO,
                                    "CameraNativeSession",
                                    "First I420 frame captured %dx%d rowStrides=(%d,%d,%d) pixelStrides=(%d,%d,%d)",
                                    out_w,
                                    out_h,
                                    rows[0], rows[1], rows[2],
                                    pixels[0], pixels[1], pixels[2]);
                            }
                        } else {
                            LogCaptureFailure("Android420ToI420", out_w);
                        }
                    }
                } else {
                    LogCaptureFailure("bounds_check", out_w);
                }
            } else {
                LogCaptureFailure("plane_metadata", format);
            }

            AImage_delete(image);
            held_count_.fetch_sub(1, std::memory_order_relaxed);
        }

        if (!frame_ready || stopping_.load(std::memory_order_acquire)) {
            return;
        }
        int expected_rot = 0;
        {
            std::lock_guard<std::mutex> lock(render_mutex_);
            expected_rot = expected_frame_rotation_deg_;
        }
        video_source_->captureFrame(out_frame, timestamp_us, ToLiveKitRotation(expected_rot));
    }

    void RenderLoop() {
        CameraGlRenderer gl;
        while (true) {
            PendingFrame work;
            bool has_work = false;
            ANativeWindow* next_window = nullptr;
            bool apply_window = false;
            uint64_t target_gen = 0;
            {
                std::unique_lock<std::mutex> lock(render_mutex_);
                render_cv_.wait(lock, [this]() {
                    return stopping_.load(std::memory_order_acquire) ||
                           window_dirty_ ||
                           has_pending_frame_;
                });
                if (stopping_.load(std::memory_order_acquire)) {
                    break;
                }
                if (window_dirty_) {
                    next_window = std::exchange(pending_window_, nullptr);
                    window_dirty_ = false;
                    apply_window = true;
                    target_gen = window_gen_;
                    has_active_or_pending_window_ = (next_window != nullptr);
                }
                if (has_pending_frame_) {
                    work = std::move(pending_frame_);
                    pending_frame_ = PendingFrame{};
                    has_pending_frame_ = false;
                    has_work = true;
                }
            }

            if (apply_window) {
                gl.AttachWindow(next_window);
                std::lock_guard<std::mutex> lock(render_mutex_);
                applied_window_gen_ = target_gen;
                has_active_or_pending_window_ = (gl.window != nullptr) || (pending_window_ != nullptr);
                window_cv_.notify_all();
            }

            if (has_work && gl.window != nullptr) {
                const int baked_rot =
                    (work.expected_frame_rotation_deg - work.actual_rotation_deg + 360) % 360;
                const int gl_rot = (work.sensor_orientation_deg - baked_rot + 360) % 360;
                const bool mirror_x = work.front_camera;
                const bool exp_swaps = (((work.sensor_orientation_deg % 180) + 180) % 180) == 90;
                const int exp_upright_w = exp_swaps ? session_height_ : session_width_;
                const int exp_upright_h = exp_swaps ? session_width_ : session_height_;

                bool rendered = false;
                if (work.frame.hasNativeBuffer()) {
                    auto extractor = livekit::GetNativeVideoFrameExtractor();
                    if (extractor) {
                        auto rtc_frame = webrtc::VideoFrame::Builder()
                            .set_video_frame_buffer(work.frame.videoFrameBuffer())
                            .set_timestamp_us(work.timestamp_us)
                            .set_rotation(ToWebRtcRotation(work.actual_rotation_deg))
                            .build();
                        lk_native_frame_descriptor desc{};
                        desc.struct_size = sizeof(desc);
                        if (extractor(rtc_frame, &desc)) {
                            if (desc.frame_kind == LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER) {
                                bool released = false;
                                rendered = gl.DrawNativeDescriptor(
                                    desc, gl_rot, mirror_x, exp_upright_w, exp_upright_h, &released);
                                if (!released && desc.release_fn) {
                                    desc.release_fn(desc.release_owner, nullptr);
                                }
                            } else if (desc.release_fn) {
                                desc.release_fn(desc.release_owner, nullptr);
                            }
                        }
                    }
                    if (!rendered && gl.window != nullptr && work.frame.videoFrameBuffer()) {
                        auto i420 = work.frame.videoFrameBuffer()->ToI420();
                        if (i420) {
                            rendered = gl.DrawI420(*i420, gl_rot, mirror_x, exp_upright_w, exp_upright_h);
                        }
                    }
                } else if (work.frame.width() > 0 && work.frame.height() > 0) {
                    livekit::VideoFrame i420_frame =
                        work.frame.type() == livekit::VideoBufferType::I420
                            ? work.frame
                            : work.frame.convert(livekit::VideoBufferType::I420);
                    const auto planes = i420_frame.planeInfos();
                    if (planes.size() >= 3 && planes[0].data_ptr && planes[1].data_ptr && planes[2].data_ptr) {
                        gl.DrawI420Planes(
                            i420_frame.width(),
                            i420_frame.height(),
                            reinterpret_cast<const uint8_t*>(planes[0].data_ptr),
                            static_cast<int>(planes[0].stride),
                            reinterpret_cast<const uint8_t*>(planes[1].data_ptr),
                            static_cast<int>(planes[1].stride),
                            reinterpret_cast<const uint8_t*>(planes[2].data_ptr),
                            static_cast<int>(planes[2].stride),
                            gl_rot,
                            mirror_x,
                            exp_upright_w,
                            exp_upright_h);
                    }
                }
            }
        }
        gl.Shutdown();
    }

    std::shared_ptr<livekit::VideoSource> video_source_;
    std::mutex reader_mutex_;
    AImageReader* reader_ = nullptr;
    ANativeWindow* input_window_ = nullptr;
    AImageReader_ImageListener image_listener_{};
    std::shared_ptr<livekit::VideoSource::Subscription> preview_sub_;
    std::atomic<bool> stopping_{false};
    std::atomic<int> held_count_{0};
    std::atomic<uint64_t> captured_frames_{0};
    std::atomic<uint64_t> failed_frames_{0};

    std::mutex render_mutex_;
    std::condition_variable render_cv_;
    std::condition_variable window_cv_;
    ANativeWindow* pending_window_ = nullptr;
    bool window_dirty_ = false;
    bool has_active_or_pending_window_ = false;
    uint64_t window_gen_ = 0;
    uint64_t applied_window_gen_ = 0;

    int sensor_orientation_deg_ = 270;
    int expected_frame_rotation_deg_ = 270;
    int session_width_ = 0;
    int session_height_ = 0;
    bool front_camera_ = true;
    bool has_pending_frame_ = false;
    PendingFrame pending_frame_;

    std::thread render_thread_;
};

} // namespace
} // namespace livekit::android

namespace livekit::android {

intptr_t CreateCameraNativeSessionFromVideoSourceHandle(
    intptr_t video_source_handle, int width, int height) {
    auto source = cohavora::kernel_c_detail::ExtractNativeVideoSourceFromOpaqueHandle(
        video_source_handle);
    if (!source || width <= 0 || height <= 0) {
        return 0;
    }
    auto session = CameraNativeSession::Create(std::move(source), width, height);
    return reinterpret_cast<intptr_t>(session.release());
}

ANativeWindow* GetCameraNativeSessionInputWindow(intptr_t session_handle) {
    auto* session = reinterpret_cast<CameraNativeSession*>(session_handle);
    return session ? session->InputWindow() : nullptr;
}

void SetCameraNativeSessionPreviewWindow(intptr_t session_handle, ANativeWindow* window) {
    auto* session = reinterpret_cast<CameraNativeSession*>(session_handle);
    if (!session) return;
    session->SetPreviewSurface(window);
}

void SetCameraNativeSessionTransform(
    intptr_t session_handle,
    int sensor_orientation_deg,
    int expected_frame_rotation_deg,
    bool front_camera) {
    auto* session = reinterpret_cast<CameraNativeSession*>(session_handle);
    if (!session) return;
    session->SetTransform(
        sensor_orientation_deg, expected_frame_rotation_deg, front_camera);
}

void DestroyCameraNativeSession(intptr_t session_handle) {
    auto* session = reinterpret_cast<CameraNativeSession*>(session_handle);
    delete session;
}

int GetCameraNativeSessionHeldCount(intptr_t session_handle) {
    auto* session = reinterpret_cast<CameraNativeSession*>(session_handle);
    return session ? session->HeldCount() : 0;
}

} // namespace livekit::android
