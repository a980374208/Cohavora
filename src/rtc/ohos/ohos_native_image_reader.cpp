// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "ohos_native_image_reader.h"

#include "ohos_log.h"
#include "render/api/render_backend_api.h"
#include "render/native_video_frame_contract.h"
#include "rtc/video_frame.h"

#include "api/make_ref_counted.h"
#include "api/video/i420_buffer.h"
#include "api/video/video_frame.h"
#include "libyuv/convert.h"
#include "libyuv/planar_functions.h"

#include <info/application_target_sdk_version.h>
#include <native_buffer/buffer_common.h>
#include <native_buffer/native_buffer.h>
#include <native_fence/native_fence.h>
#include <native_image/native_image.h>
#include <native_window/external_window.h>
#include <qos/qos.h>

#include <errno.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#if __has_include(<linux/sync_file.h>)
#include <linux/sync_file.h>
#else
struct sync_merge_data {
    char name[32];
    __s32 fd2;
    __s32 fence;
    __u32 flags;
    __u32 pad;
};
#ifndef SYNC_IOC_MAGIC
#define SYNC_IOC_MAGIC '>'
#endif
#ifndef SYNC_IOC_MERGE
#define SYNC_IOC_MERGE _IOWR(SYNC_IOC_MAGIC, 3, struct sync_merge_data)
#endif
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <new>
#include <utility>

namespace livekit::ohos {

SyncFd::~SyncFd() {
    if (OH_NativeFence_IsValid(fd_)) {
        OH_NativeFence_Close(fd_);
    }
}

SyncFd::SyncFd(SyncFd&& other) noexcept : fd_(other.take()) {}

SyncFd& SyncFd::operator=(SyncFd&& other) noexcept {
    if (this != &other) {
        if (OH_NativeFence_IsValid(fd_)) {
            OH_NativeFence_Close(fd_);
        }
        fd_ = other.take();
    }
    return *this;
}

int SyncFd::take() noexcept {
    return std::exchange(fd_, -1);
}

static bool WaitFenceFd(int fd, int timeout_ms) noexcept {
    if (!OH_NativeFence_IsValid(fd)) return true;
    if (timeout_ms < 0) {
        return OH_NativeFence_WaitForever(fd);
    }
    return OH_NativeFence_Wait(fd, static_cast<uint32_t>(timeout_ms));
}

bool SyncFd::Wait(int timeout_ms) const noexcept {
    return WaitFenceFd(fd_, timeout_ms);
}

namespace {

std::atomic<uint64_t> g_next_lease{1};
std::atomic<unsigned> g_remote_held{0};
std::atomic<uint64_t> g_remote_bytes{0};

bool ReserveRemote(uint64_t bytes, const lk_native_frame_budget_contract& budget) noexcept {
    const auto prev_held = g_remote_held.fetch_add(1, std::memory_order_relaxed);
    if (prev_held >= budget.max_concurrent_leases) {
        g_remote_held.fetch_sub(1, std::memory_order_relaxed);
        return false;
    }
    const auto prev_bytes = g_remote_bytes.fetch_add(bytes, std::memory_order_relaxed);
    if (prev_bytes > budget.max_global_retained_bytes ||
        prev_bytes > budget.max_global_retained_bytes - bytes) {
        g_remote_bytes.fetch_sub(bytes, std::memory_order_relaxed);
        g_remote_held.fetch_sub(1, std::memory_order_relaxed);
        return false;
    }
    return true;
}

struct SharedFrameLeaseHolder {
    std::shared_ptr<OhosNativeImageReader::Frame> frame;
};

struct MappedBufferGuard {
    OH_NativeBuffer* nb = nullptr;
    bool mapped = false;
    ~MappedBufferGuard() {
        if (mapped && nb) {
            OH_NativeBuffer_Unmap(nb);
        }
    }
};

void MergeOrWaitFence(std::mutex& mtx, SyncFd& current, const lk_native_sync_token* sync) noexcept {
    if (!sync || sync->struct_size != sizeof(*sync) ||
        sync->sync_kind != LK_NATIVE_SYNC_POSIX_SYNC_FD || sync->fd < 0) {
        return;
    }
    std::unique_lock<std::mutex> lock(mtx);
    if (current.get() < 0) {
        SyncFd dup_fd(fcntl(sync->fd, F_DUPFD_CLOEXEC, 0));
        if (dup_fd.get() >= 0) {
            current = std::move(dup_fd);
            return;
        }
    } else {
        sync_merge_data req{};
        req.fd2 = sync->fd;
        req.fence = -1;
        if (ioctl(current.get(), SYNC_IOC_MERGE, &req) == 0 && req.fence >= 0) {
            current = SyncFd(req.fence);
            return;
        }
    }
    lock.unlock();
    WaitFenceFd(sync->fd, -1);
}

webrtc::scoped_refptr<webrtc::I420BufferInterface> ConvertNativeBufferToI420(
    OH_NativeBuffer* nb,
    int fallback_width,
    int fallback_height,
    int ready_fd = -1) {
    if (!nb) return nullptr;
    OH_NativeBuffer_Config cfg{};
    OH_NativeBuffer_GetConfig(nb, &cfg);
    const int width = cfg.width > 0 ? cfg.width : fallback_width;
    const int height = cfg.height > 0 ? cfg.height : fallback_height;
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096) {
        return nullptr;
    }

    static std::atomic<bool> s_logged_i420_ok{false};
    static std::atomic<uint64_t> s_conv_fail_count{0};
    auto log_i420_ok = [&](const char* path_tag) {
        if (!s_logged_i420_ok.exchange(true, std::memory_order_acq_rel)) {
            COHAVORA_OHOS_LOGI(
                "ConvertNativeBufferToI420 first ok via %{public}s (%{public}dx%{public}d, fmt=%{public}d, usage=0x%{public}x, stride=%{public}d)",
                path_tag, width, height, cfg.format, cfg.usage, cfg.stride);
        }
    };
    auto log_conv_fail = [&](const char* reason, int32_t code1, int32_t code2) {
        const uint64_t n = s_conv_fail_count.fetch_add(1, std::memory_order_relaxed);
        if ((n % 60ULL) == 0ULL) {
            COHAVORA_OHOS_LOGW(
                "ConvertNativeBufferToI420 %{public}s (count=%{public}llu, w=%{public}d, h=%{public}d, fmt=%{public}d, usage=0x%{public}x, c1=%{public}d, c2=%{public}d)",
                reason, static_cast<unsigned long long>(n + 1ULL),
                width, height, cfg.format, cfg.usage, code1, code2);
        }
    };

    struct MappedBufferGuard {
        OH_NativeBuffer* nb = nullptr;
        bool mapped = false;
        ~MappedBufferGuard() {
            if (mapped && nb) {
                OH_NativeBuffer_Unmap(nb);
            }
        }
    } map_guard{nb, false};

    void* base = nullptr;
    if (APIAVAILABLE(23, 0, 0)) {
        if (ready_fd >= 0 &&
            (cfg.format == NATIVEBUFFER_PIXEL_FMT_RGBA_8888 ||
             cfg.format == NATIVEBUFFER_PIXEL_FMT_BGRA_8888)) {
            const int dup_fd = fcntl(ready_fd, F_DUPFD_CLOEXEC, 0);
            if (dup_fd >= 0) {
                if (OH_NativeBuffer_MapWaitFence(nb, dup_fd, &base) == 0 && base != nullptr) {
                    map_guard.mapped = true;
                    const int stride_bytes = cfg.stride > 0 ? cfg.stride : width * 4;
                    auto out = webrtc::I420Buffer::Create(width, height);
                    if (out) {
                        const int rc = cfg.format == NATIVEBUFFER_PIXEL_FMT_RGBA_8888
                            ? libyuv::ABGRToI420(
                                static_cast<const uint8_t*>(base), stride_bytes,
                                out->MutableDataY(), out->StrideY(),
                                out->MutableDataU(), out->StrideU(),
                                out->MutableDataV(), out->StrideV(),
                                width, height)
                            : libyuv::ARGBToI420(
                                static_cast<const uint8_t*>(base), stride_bytes,
                                out->MutableDataY(), out->StrideY(),
                                out->MutableDataU(), out->StrideU(),
                                out->MutableDataV(), out->StrideV(),
                                width, height);
                        if (rc == 0) {
                            log_i420_ok("MapWaitFence_RGBA");
                            return out;
                        }
                        log_conv_fail("MapWaitFence_RGBA_libyuv_failed", rc, stride_bytes);
                    }
                    return nullptr;
                }
                OH_NativeFence_Close(dup_fd);
            }
        }
    }

    if (!WaitFenceFd(ready_fd, 10)) {
        log_conv_fail("WaitFenceFd_timeout", ready_fd, 0);
        return nullptr;
    }

    OH_NativeBuffer_Planes planes{};
    const int32_t map_planes_res = OH_NativeBuffer_MapPlanes(nb, &base, &planes);
    if (map_planes_res == 0 && base != nullptr && planes.planeCount >= 1) {
        map_guard.mapped = true;
        const auto* bytes = static_cast<const uint8_t*>(base);
        auto out = webrtc::I420Buffer::Create(width, height);
        if (!out) return nullptr;

        if ((cfg.format == NATIVEBUFFER_PIXEL_FMT_YCBCR_420_SP ||
             cfg.format == NATIVEBUFFER_PIXEL_FMT_YCRCB_420_SP) &&
            planes.planeCount >= 2) {
            const auto& p0 = planes.planes[0];
            const auto& p1 = planes.planes[1];
            if (p0.rowStride < static_cast<uint32_t>(width) ||
                p1.rowStride < static_cast<uint32_t>((width + 1) & ~1)) {
                log_conv_fail("MapPlanes_YUV420SP_bad_stride", static_cast<int32_t>(p0.rowStride), static_cast<int32_t>(p1.rowStride));
                return nullptr;
            }
            const uint8_t* y_ptr = bytes + p0.offset;
            const uint8_t* uv_ptr = bytes + p1.offset;
            const int rc = cfg.format == NATIVEBUFFER_PIXEL_FMT_YCBCR_420_SP
                ? libyuv::NV12ToI420(
                    y_ptr, static_cast<int>(p0.rowStride),
                    uv_ptr, static_cast<int>(p1.rowStride),
                    out->MutableDataY(), out->StrideY(),
                    out->MutableDataU(), out->StrideU(),
                    out->MutableDataV(), out->StrideV(),
                    width, height)
                : libyuv::NV21ToI420(
                    y_ptr, static_cast<int>(p0.rowStride),
                    uv_ptr, static_cast<int>(p1.rowStride),
                    out->MutableDataY(), out->StrideY(),
                    out->MutableDataU(), out->StrideU(),
                    out->MutableDataV(), out->StrideV(),
                    width, height);
            if (rc == 0) {
                log_i420_ok("MapPlanes_YUV420SP");
                return out;
            }
            log_conv_fail("MapPlanes_YUV420SP_libyuv_failed", rc, static_cast<int32_t>(planes.planeCount));
            return nullptr;
        }

        if ((cfg.format == NATIVEBUFFER_PIXEL_FMT_YCBCR_420_P ||
             cfg.format == NATIVEBUFFER_PIXEL_FMT_YCRCB_420_P) &&
            planes.planeCount >= 3) {
            const auto& py = planes.planes[0];
            const auto& pu = cfg.format == NATIVEBUFFER_PIXEL_FMT_YCBCR_420_P
                ? planes.planes[1] : planes.planes[2];
            const auto& pv = cfg.format == NATIVEBUFFER_PIXEL_FMT_YCBCR_420_P
                ? planes.planes[2] : planes.planes[1];
            const int cw = (width + 1) / 2;
            if (py.rowStride < static_cast<uint32_t>(width) ||
                pu.rowStride < static_cast<uint32_t>(cw) ||
                pv.rowStride < static_cast<uint32_t>(cw)) {
                log_conv_fail("MapPlanes_I420_bad_stride", static_cast<int32_t>(py.rowStride), static_cast<int32_t>(pu.rowStride));
                return nullptr;
            }
            const int rc = libyuv::I420Copy(
                bytes + py.offset, static_cast<int>(py.rowStride),
                bytes + pu.offset, static_cast<int>(pu.rowStride),
                bytes + pv.offset, static_cast<int>(pv.rowStride),
                out->MutableDataY(), out->StrideY(),
                out->MutableDataU(), out->StrideU(),
                out->MutableDataV(), out->StrideV(),
                width, height);
            if (rc == 0) {
                log_i420_ok("MapPlanes_I420");
                return out;
            }
            log_conv_fail("MapPlanes_I420_libyuv_failed", rc, static_cast<int32_t>(planes.planeCount));
            return nullptr;
        }
    }

    if (!map_guard.mapped) {
        const int32_t map_res = OH_NativeBuffer_Map(nb, &base);
        if (map_res != 0 || !base) {
            static std::atomic<uint64_t> s_map_fail_count{0};
            const uint64_t n = s_map_fail_count.fetch_add(1, std::memory_order_relaxed);
            if ((n % 120ULL) == 0ULL) {
                COHAVORA_OHOS_LOGW(
                    "ConvertNativeBufferToI420 map failed (count=%{public}llu, w=%{public}d, h=%{public}d, fmt=%{public}d, usage=%{public}d, map_planes=%{public}d, map=%{public}d)",
                    static_cast<unsigned long long>(n + 1ULL),
                    width,
                    height,
                    cfg.format,
                    cfg.usage,
                    map_planes_res,
                    map_res);
            }
            return nullptr;
        }
        map_guard.mapped = true;
    }

    const auto* bytes = static_cast<const uint8_t*>(base);
    auto out = webrtc::I420Buffer::Create(width, height);
    if (!out) return nullptr;
    const int row_stride = cfg.stride > 0 ? cfg.stride : width;

    if (cfg.format == NATIVEBUFFER_PIXEL_FMT_RGBA_8888 ||
        cfg.format == NATIVEBUFFER_PIXEL_FMT_RGBX_8888) {
        const int src_stride = cfg.stride >= width * 4 ? cfg.stride : width * 4;
        if (libyuv::ABGRToI420(bytes, src_stride,
                               out->MutableDataY(), out->StrideY(),
                               out->MutableDataU(), out->StrideU(),
                               out->MutableDataV(), out->StrideV(),
                               width, height) == 0) {
            log_i420_ok("Map_RGBA");
            return out;
        }
        log_conv_fail("Map_RGBA_libyuv_failed", src_stride, cfg.format);
        return nullptr;
    }
    if (cfg.format == NATIVEBUFFER_PIXEL_FMT_BGRA_8888 ||
        cfg.format == NATIVEBUFFER_PIXEL_FMT_BGRX_8888) {
        const int src_stride = cfg.stride >= width * 4 ? cfg.stride : width * 4;
        if (libyuv::ARGBToI420(bytes, src_stride,
                               out->MutableDataY(), out->StrideY(),
                               out->MutableDataU(), out->StrideU(),
                               out->MutableDataV(), out->StrideV(),
                               width, height) == 0) {
            log_i420_ok("Map_BGRA");
            return out;
        }
        log_conv_fail("Map_BGRA_libyuv_failed", src_stride, cfg.format);
        return nullptr;
    }
    if (cfg.format == NATIVEBUFFER_PIXEL_FMT_YCRCB_420_SP) {
        const uint8_t* vu = bytes + static_cast<size_t>(row_stride) * height;
        if (libyuv::NV21ToI420(bytes, row_stride, vu, row_stride,
                               out->MutableDataY(), out->StrideY(),
                               out->MutableDataU(), out->StrideU(),
                               out->MutableDataV(), out->StrideV(),
                               width, height) == 0) {
            log_i420_ok("Map_NV21");
            return out;
        }
        log_conv_fail("Map_NV21_libyuv_failed", row_stride, cfg.format);
        return nullptr;
    }
    // Default NV12 fallback for standard hardware decoder buffers.
    const uint8_t* uv = bytes + static_cast<size_t>(row_stride) * height;
    if (libyuv::NV12ToI420(bytes, row_stride, uv, row_stride,
                           out->MutableDataY(), out->StrideY(),
                           out->MutableDataU(), out->StrideU(),
                           out->MutableDataV(), out->StrideV(),
                           width, height) == 0) {
        log_i420_ok("Map_NV12_fallback");
        return out;
    }
    log_conv_fail("Map_NV12_libyuv_failed", row_stride, cfg.format);
    return nullptr;
}

} // namespace

struct OhosNativeImageReader::State {
    ~State() {
        if (window) {
            (void)OH_NativeWindow_CleanCache(window);
        }
        if (image) {
            if (!listener_unset.exchange(true, std::memory_order_acq_rel)) {
                OH_NativeImage_UnsetOnFrameAvailableListener(image);
            }
            OH_NativeImage_Destroy(&image);
            image = nullptr;
        }
        window = nullptr;
    }

    static void OnFrameCallback(void* context) {
        auto* self = static_cast<State*>(context);
        if (!self) return;
        uint64_t seq = 0;
        {
            std::lock_guard lock(self->signal_mutex);
            seq = ++self->frame_seq;
        }
        if (seq == 1) {
            self->logged_first_cb_.store(true, std::memory_order_release);
            COHAVORA_OHOS_LOGI(
                "OhosNativeImageReader OnFrameCallback seq=%{public}llu surfaceId=%{public}llu path=%{public}d",
                static_cast<unsigned long long>(seq),
                static_cast<unsigned long long>(self->surface_id),
                static_cast<int>(self->path));
        }
        self->frame_cv.notify_all();
    }

    mutable std::mutex mutex; // Serializes all queue acquire/release operations.
    std::mutex signal_mutex;
    std::condition_variable frame_cv;
    OH_NativeImage* image = nullptr;
    OHNativeWindow* window = nullptr;
    uint64_t surface_id = 0;
    uint64_t frame_seq = 0;
    lk_native_frame_budget_contract budget{};
    lk_native_frame_path path = LK_NATIVE_PATH_LOCAL_PREVIEW;
    uint64_t frame_bytes = 0;
    std::atomic<bool> retired{false};
    std::atomic<bool> listener_unset{false};
    std::atomic<bool> logged_first_cb_{false};
    std::atomic<bool> logged_first_acq_{false};
    std::atomic<uint64_t> acq_fail_count_{0};
    std::atomic<uint64_t> cap_reject_count_{0};
    Stats stats{};
};

OhosNativeImageReader::Frame::Frame(std::shared_ptr<State> state,
                                    void* native_window_buffer,
                                    OH_NativeBuffer* native_buffer,
                                    SyncFd ready,
                                    lk_native_frame_descriptor descriptor) noexcept
    : state_(std::move(state)),
      nw_buffer_(native_window_buffer),
      native_buffer_(native_buffer),
      ready_(std::move(ready)),
      descriptor_(descriptor) {}

OhosNativeImageReader::Frame::~Frame() {
    Release(std::move(retirement_));
}

void OhosNativeImageReader::Frame::AccumulateRetirementFence(
    const lk_native_sync_token* sync) noexcept {
    MergeOrWaitFence(retirement_mutex_, retirement_, sync);
}

void OhosNativeImageReader::Frame::Release(SyncFd retirement) noexcept {
    auto* nw_buf = static_cast<OHNativeWindowBuffer*>(std::exchange(nw_buffer_, nullptr));
    auto* nb = std::exchange(native_buffer_, nullptr);
    if (!nw_buf && !nb) return;

    std::lock_guard queue_lock(state_->mutex);
    const bool fenced = retirement.get() >= 0;
    if (nb) {
        OH_NativeBuffer_Unreference(nb);
    }
    if (nw_buf) {
        const int fence_to_return = fenced ? retirement.take() : ready_.take();
        if (state_ && state_->image) {
            const int32_t rc = OH_NativeImage_ReleaseNativeWindowBuffer(state_->image, nw_buf, fence_to_return);
            if (rc != 0) {
                COHAVORA_OHOS_LOGW(
                    "OH_NativeImage_ReleaseNativeWindowBuffer failed rc=%{public}d fence_fd=%{public}d",
                    rc, fence_to_return);
            }
        } else if (OH_NativeFence_IsValid(fence_to_return)) {
            OH_NativeFence_Close(fence_to_return);
        }
        OH_NativeWindow_NativeObjectUnreference(nw_buf);
    }
    ready_ = SyncFd{};

    if (state_) {
        ++state_->stats.released;
        if (fenced) {
            ++state_->stats.releases_with_fence;
        }
        if (state_->stats.held > 0) {
            --state_->stats.held;
        }
        if (state_->path == LK_NATIVE_PATH_REMOTE_DECODE) {
            g_remote_bytes.fetch_sub(state_->frame_bytes, std::memory_order_relaxed);
            g_remote_held.fetch_sub(1, std::memory_order_relaxed);
        }
    }
    descriptor_ = {};
}

webrtc::scoped_refptr<webrtc::I420BufferInterface> OhosNativeImageReader::Frame::CopyToI420() const {
    if (!native_buffer_) return nullptr;
    return ConvertNativeBufferToI420(
        native_buffer_,
        static_cast<int>(descriptor_.width),
        static_cast<int>(descriptor_.height),
        ready_.get());
}

bool OhosNativeImageReader::Available() noexcept {
    return true;
}

std::unique_ptr<OhosNativeImageReader> OhosNativeImageReader::Create(
    int width,
    int height,
    lk_native_frame_path path,
    bool cpu_readable) {
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096 ||
        path < LK_NATIVE_PATH_LOCAL_PREVIEW || path > LK_NATIVE_PATH_REMOTE_DECODE) {
        return {};
    }

    auto state = std::make_shared<State>();
    state->path = path;
    state->budget = render::NativeFrameBudgetForPath(path);
    state->frame_bytes = static_cast<uint64_t>(width) * static_cast<uint64_t>(height) * 4ULL;

    state->image = OH_ConsumerSurface_Create();
    if (!state->image) {
        COHAVORA_OHOS_LOGE("OH_ConsumerSurface_Create failed");
        return {};
    }

    uint64_t usage = NATIVEBUFFER_USAGE_HW_TEXTURE | NATIVEBUFFER_USAGE_MEM_DMA;
    if (cpu_readable) {
        usage |= NATIVEBUFFER_USAGE_CPU_READ;
    }
    OH_ConsumerSurface_SetDefaultUsage(state->image, usage);
    OH_ConsumerSurface_SetDefaultSize(state->image, width, height);

    state->window = OH_NativeImage_AcquireNativeWindow(state->image);
    if (!state->window) {
        COHAVORA_OHOS_LOGE("OH_NativeImage_AcquireNativeWindow failed");
        return {};
    }

    uint64_t sid = 0;
    const int32_t sid_res = OH_NativeImage_GetSurfaceId(state->image, &sid);
    if (sid_res == 0) {
        state->surface_id = sid;
    } else {
        COHAVORA_OHOS_LOGW("OH_NativeImage_GetSurfaceId returned %{public}d", sid_res);
    }

    OH_NativeWindow_NativeWindowHandleOpt(state->window, SET_BUFFER_GEOMETRY, width, height);

    OH_OnFrameAvailableListener listener{};
    listener.context = state.get();
    listener.onFrameAvailable = &State::OnFrameCallback;
    const int32_t listen_res = OH_NativeImage_SetOnFrameAvailableListener(state->image, listener);
    if (listen_res != 0) {
        COHAVORA_OHOS_LOGW("OH_NativeImage_SetOnFrameAvailableListener returned %{public}d", listen_res);
        return {};
    }

    return std::unique_ptr<OhosNativeImageReader>(new OhosNativeImageReader(std::move(state)));
}

OhosNativeImageReader::OhosNativeImageReader(std::shared_ptr<State> state) noexcept
    : state_(std::move(state)) {}

OhosNativeImageReader::~OhosNativeImageReader() {
    Retire();
}

OHNativeWindow* OhosNativeImageReader::window() const noexcept {
    return state_ ? state_->window : nullptr;
}

uint64_t OhosNativeImageReader::surface_id() const noexcept {
    return state_ ? state_->surface_id : 0;
}

void OhosNativeImageReader::StartFrameDelivery(std::function<void(std::shared_ptr<Frame>)> deliver) {
    delivery_ = std::thread([this, deliver = std::move(deliver)] {
        OH_QoS_SetThreadQoS(QOS_USER_INTERACTIVE);
        uint64_t seen = 0;
        for (;;) {
            {
                std::unique_lock lock(state_->signal_mutex);
                state_->frame_cv.wait(lock, [&] { return state_->retired || state_->frame_seq != seen; });
                if (state_->retired) return;
                seen = state_->frame_seq;
            }
            if (auto frame = AcquireLatest()) deliver(std::move(frame));
        }
    });
}

std::unique_ptr<OhosNativeImageReader::Frame> OhosNativeImageReader::AcquireLatest() {
    if (!state_ || !state_->image) return {};
    std::lock_guard<std::mutex> lock(state_->mutex);
    return AcquireLatestLocked();
}

std::unique_ptr<OhosNativeImageReader::Frame> OhosNativeImageReader::AcquireLatestBlocking(
    int timeout_ms) {
    if (!state_ || !state_->image) return {};
    std::unique_lock lock(state_->signal_mutex);
    const uint64_t seen = state_->frame_seq;
    lock.unlock();
    if (auto frame = AcquireLatest()) return frame;
    lock.lock();
    state_->frame_cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
        [&] { return state_->retired || state_->frame_seq != seen; });
    lock.unlock();
    return AcquireLatest();
}

std::unique_ptr<OhosNativeImageReader::Frame> OhosNativeImageReader::AcquireLatestLocked() {
    if (!state_ || !state_->image || state_->retired) return {};

    auto& stats = state_->stats;
    if (stats.held >= state_->budget.max_retained_per_binding) {
        ++stats.capacity_rejected;
        const uint64_t rej_n = state_->cap_reject_count_.fetch_add(1, std::memory_order_relaxed);
        if ((rej_n % 60ULL) == 0ULL) {
            COHAVORA_OHOS_LOGW(
                "OhosNativeImageReader capacity_rejected (path=%{public}d, held=%{public}u, max=%{public}u, count=%{public}llu)",
                static_cast<int>(state_->path),
                static_cast<unsigned>(stats.held),
                static_cast<unsigned>(state_->budget.max_retained_per_binding),
                static_cast<unsigned long long>(rej_n + 1ULL));
        }
        return {};
    }

    OHNativeWindowBuffer* raw_nw = nullptr;
    int ready_fd = -1;
    if (APIAVAILABLE(22, 0, 0)) {
        const int32_t acq_rc = OH_NativeImage_AcquireLatestNativeWindowBuffer(state_->image, &raw_nw, &ready_fd);
        if (acq_rc != 0 || !raw_nw) {
            const uint64_t fn = state_->acq_fail_count_.fetch_add(1, std::memory_order_relaxed);
            if (fn < 5ULL || (fn % 120ULL) == 0ULL) {
                COHAVORA_OHOS_LOGW(
                    "OhosNativeImageReader acquire(latest) failed rc=%{public}d raw_nw=%{public}d count=%{public}llu",
                    acq_rc, raw_nw ? 1 : 0, static_cast<unsigned long long>(fn + 1ULL));
            }
            return {};
        }
        OH_NativeWindow_NativeObjectReference(raw_nw);
    } else {
        const int32_t acq_rc = OH_NativeImage_AcquireNativeWindowBuffer(state_->image, &raw_nw, &ready_fd);
        if (acq_rc != 0 || !raw_nw) {
            const uint64_t fn = state_->acq_fail_count_.fetch_add(1, std::memory_order_relaxed);
            if (fn < 5ULL || (fn % 120ULL) == 0ULL) {
                COHAVORA_OHOS_LOGW(
                    "OhosNativeImageReader acquire failed rc=%{public}d raw_nw=%{public}d count=%{public}llu",
                    acq_rc, raw_nw ? 1 : 0, static_cast<unsigned long long>(fn + 1ULL));
            }
            return {};
        }
        OH_NativeWindow_NativeObjectReference(raw_nw);
        SyncFd drain_ready(ready_fd);
        // Drain any stale queued images while preserving the matching ready fence.
        for (unsigned i = 0; i < 3; ++i) {
            OHNativeWindowBuffer* next_nw = nullptr;
            int next_fd = -1;
            if (OH_NativeImage_AcquireNativeWindowBuffer(state_->image, &next_nw, &next_fd) != 0 || !next_nw) {
                break;
            }
            OH_NativeWindow_NativeObjectReference(next_nw);
            OH_NativeImage_ReleaseNativeWindowBuffer(state_->image, raw_nw, drain_ready.take());
            OH_NativeWindow_NativeObjectUnreference(raw_nw);
            raw_nw = next_nw;
            drain_ready = SyncFd(next_fd);
        }
        ready_fd = drain_ready.take();
    }
    SyncFd ready(ready_fd);

    OH_NativeBuffer* nb = nullptr;
    const int32_t nb_rc = OH_NativeBuffer_FromNativeWindowBuffer(raw_nw, &nb);
    if (nb_rc != 0 || !nb) {
        const uint64_t fn = state_->acq_fail_count_.fetch_add(1, std::memory_order_relaxed);
        if (fn < 5ULL) {
            COHAVORA_OHOS_LOGW("OH_NativeBuffer_FromNativeWindowBuffer failed rc=%{public}d nb=%{public}d",
                               nb_rc, nb ? 1 : 0);
        }
        OH_NativeImage_ReleaseNativeWindowBuffer(state_->image, raw_nw, ready.take());
        OH_NativeWindow_NativeObjectUnreference(raw_nw);
        return {};
    }
    OH_NativeBuffer_Reference(nb);

    OH_NativeBuffer_Config cfg{};
    OH_NativeBuffer_GetConfig(nb, &cfg);
    if (cfg.width <= 0 || cfg.height <= 0) {
        OH_NativeBuffer_Unreference(nb);
        OH_NativeImage_ReleaseNativeWindowBuffer(state_->image, raw_nw, ready.take());
        OH_NativeWindow_NativeObjectUnreference(raw_nw);
        return {};
    }

    if (state_->path == LK_NATIVE_PATH_REMOTE_DECODE &&
        !ReserveRemote(state_->frame_bytes, state_->budget)) {
        ++stats.capacity_rejected;
        OH_NativeBuffer_Unreference(nb);
        OH_NativeImage_ReleaseNativeWindowBuffer(state_->image, raw_nw, ready.take());
        OH_NativeWindow_NativeObjectUnreference(raw_nw);
        return {};
    }

    lk_native_frame_descriptor desc{};
    desc.struct_size = sizeof(desc);
    desc.frame_kind = LK_NATIVE_FRAME_OHOS_NATIVEBUFFER;
    desc.path = state_->path;
    desc.width = static_cast<uint32_t>(cfg.width);
    desc.height = static_cast<uint32_t>(cfg.height);
    desc.color_matrix = LK_RENDER_MATRIX_UNSPECIFIED;
    desc.color_range = LK_RENDER_RANGE_UNSPECIFIED;
    OH_NativeBuffer_ColorSpace cs = OH_COLORSPACE_NONE;
    if (OH_NativeBuffer_GetColorSpace(nb, &cs) == 0) {
        switch (cs) {
            case OH_COLORSPACE_BT709_FULL:
                desc.color_matrix = LK_RENDER_MATRIX_BT709;
                desc.color_range = LK_RENDER_RANGE_FULL;
                break;
            case OH_COLORSPACE_BT709_LIMIT:
            case OH_COLORSPACE_LINEAR_BT709:
                desc.color_matrix = LK_RENDER_MATRIX_BT709;
                desc.color_range = LK_RENDER_RANGE_LIMITED;
                break;
            case OH_COLORSPACE_BT601_EBU_FULL:
            case OH_COLORSPACE_BT601_SMPTE_C_FULL:
            case OH_COLORSPACE_SRGB_FULL:
            case OH_COLORSPACE_DISPLAY_SRGB:
                desc.color_matrix = LK_RENDER_MATRIX_BT601;
                desc.color_range = LK_RENDER_RANGE_FULL;
                break;
            case OH_COLORSPACE_BT601_EBU_LIMIT:
            case OH_COLORSPACE_BT601_SMPTE_C_LIMIT:
            case OH_COLORSPACE_SRGB_LIMIT:
                desc.color_matrix = LK_RENDER_MATRIX_BT601;
                desc.color_range = LK_RENDER_RANGE_LIMITED;
                break;
            case OH_COLORSPACE_BT2020_HLG_FULL:
            case OH_COLORSPACE_BT2020_PQ_FULL:
            case OH_COLORSPACE_DISPLAY_BT2020_SRGB:
            case OH_COLORSPACE_DISPLAY_BT2020_HLG:
            case OH_COLORSPACE_DISPLAY_BT2020_PQ:
                desc.color_matrix = LK_RENDER_MATRIX_BT2020_NCL;
                desc.color_range = LK_RENDER_RANGE_FULL;
                break;
            case OH_COLORSPACE_BT2020_HLG_LIMIT:
            case OH_COLORSPACE_BT2020_PQ_LIMIT:
                desc.color_matrix = LK_RENDER_MATRIX_BT2020_NCL;
                desc.color_range = LK_RENDER_RANGE_LIMITED;
                break;
            default:
                break;
        }
    }
    desc.timestamp_us = OH_NativeImage_GetTimestamp(state_->image) / 1000;
    const uint32_t seq = OH_NativeBuffer_GetSeqNum(nb);
    desc.allocation_id = seq != 0 ? static_cast<uint64_t>(seq)
                                  : g_next_lease.fetch_add(1, std::memory_order_relaxed);
    desc.native_handle = reinterpret_cast<uintptr_t>(nb);
    desc.ready_sync.struct_size = sizeof(desc.ready_sync);
    desc.ready_sync.sync_kind = ready.get() >= 0 ? LK_NATIVE_SYNC_POSIX_SYNC_FD : LK_NATIVE_SYNC_NONE;
    desc.ready_sync.fd = ready.get();

    auto* frame = new (std::nothrow) Frame(state_, raw_nw, nb, std::move(ready), desc);
    if (!frame) {
        OH_NativeBuffer_Unreference(nb);
        OH_NativeImage_ReleaseNativeWindowBuffer(state_->image, raw_nw, ready.take());
        OH_NativeWindow_NativeObjectUnreference(raw_nw);
        if (state_->path == LK_NATIVE_PATH_REMOTE_DECODE) {
            g_remote_bytes.fetch_sub(state_->frame_bytes, std::memory_order_relaxed);
            g_remote_held.fetch_sub(1, std::memory_order_relaxed);
        }
        return {};
    }

    ++stats.acquired;
    stats.peak = std::max(stats.peak, ++stats.held);
    if (stats.acquired == 1) {
        state_->logged_first_acq_.store(true, std::memory_order_release);
        COHAVORA_OHOS_LOGI(
            "OhosNativeImageReader acquired #%{public}llu (held=%{public}u, %{public}dx%{public}d fmt=%{public}d usage=0x%{public}x stride=%{public}d ready_fd=%{public}d)",
            static_cast<unsigned long long>(stats.acquired),
            static_cast<unsigned>(stats.held),
            cfg.width, cfg.height, cfg.format, cfg.usage, cfg.stride, desc.ready_sync.fd);
    }
    return std::unique_ptr<Frame>(frame);
}

void OhosNativeImageReader::Retire() noexcept {
    if (!state_) return;
    if (state_->image && !state_->listener_unset.exchange(true, std::memory_order_acq_rel)) {
        OH_NativeImage_UnsetOnFrameAvailableListener(state_->image);
    }
    {
        std::lock_guard lock(state_->signal_mutex);
        state_->retired = true;
    }
    state_->frame_cv.notify_all();
    if (delivery_.joinable()) delivery_.join();
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        if (state_->image) {
            for (int drained = 0; drained < 32; ++drained) {
                OHNativeWindowBuffer* raw_nw = nullptr;
                int ready_fd = -1;
                if (OH_NativeImage_AcquireNativeWindowBuffer(state_->image, &raw_nw, &ready_fd) != 0 || !raw_nw) {
                    break;
                }
                OH_NativeWindow_NativeObjectReference(raw_nw);
                const int32_t rc = OH_NativeImage_ReleaseNativeWindowBuffer(state_->image, raw_nw, ready_fd);
                if (rc != 0) {
                    COHAVORA_OHOS_LOGW(
                        "OhosNativeImageReader::Retire drain release failed rc=%{public}d ready_fd=%{public}d",
                        rc, ready_fd);
                    if (OH_NativeFence_IsValid(ready_fd)) {
                        OH_NativeFence_Close(ready_fd);
                    }
                }
                OH_NativeWindow_NativeObjectUnreference(raw_nw);
            }
        }
        if (state_->window) {
            (void)OH_NativeWindow_CleanCache(state_->window);
        }
        if (APIAVAILABLE(23, 0, 0)) {
            if (state_->image) {
                OH_NativeImage_Release(state_->image);
            }
        }
    }
}

OhosNativeImageReader::Stats OhosNativeImageReader::stats() const noexcept {
    if (!state_) return {};
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->stats;
}

// =========================================================================
// OhosNativeVideoBuffer
// =========================================================================

OhosNativeVideoBuffer::OhosNativeVideoBuffer(std::shared_ptr<OhosNativeImageReader::Frame> lease)
    : lease_(std::move(lease)) {
    if (lease_) {
        descriptor_ = lease_->descriptor();
        descriptor_.release_fn = nullptr;
        descriptor_.release_owner = nullptr;
    }
}

OhosNativeVideoBuffer::~OhosNativeVideoBuffer() = default;

namespace {
class RetainedExternalDescriptorBuffer : public webrtc::VideoFrameBuffer {
public:
    RetainedExternalDescriptorBuffer(const lk_native_frame_descriptor& desc, SyncFd ready)
        : desc_(desc),
          buffer_(reinterpret_cast<OH_NativeBuffer*>(desc.native_handle)), ready_(std::move(ready)) {
        if (buffer_) {
            OH_NativeBuffer_Reference(buffer_);
        }
        if (desc.ready_sync.sync_kind == LK_NATIVE_SYNC_POSIX_SYNC_FD && desc.ready_sync.fd >= 0) {
            desc_.ready_sync.fd = ready_.get();
        }
    }

    ~RetainedExternalDescriptorBuffer() override {
        if (buffer_) {
            OH_NativeBuffer_Unreference(buffer_);
            buffer_ = nullptr;
        }
        if (desc_.release_fn) {
            std::lock_guard<std::mutex> lock(sync_mutex_);
            lk_native_sync_token tok{};
            const lk_native_sync_token* tok_ptr = nullptr;
            if (retirement_.get() >= 0) {
                tok.struct_size = sizeof(tok);
                tok.sync_kind = LK_NATIVE_SYNC_POSIX_SYNC_FD;
                tok.fd = retirement_.get();
                tok_ptr = &tok;
            }
            desc_.release_fn(desc_.release_owner, tok_ptr);
        }
    }

    Type type() const override { return Type::kNative; }
    int width() const override { return static_cast<int>(desc_.width); }
    int height() const override { return static_cast<int>(desc_.height); }
    std::string storage_representation() const override { return "cohavora-ohos-nb-ext"; }

    webrtc::scoped_refptr<webrtc::I420BufferInterface> ToI420() override {
        std::lock_guard<std::mutex> lock(i420_mutex_);
        if (!i420_cache_ && buffer_) {
            i420_cache_ = ConvertNativeBufferToI420(
                buffer_, static_cast<int>(desc_.width), static_cast<int>(desc_.height), ready_.get());
        }
        return i420_cache_;
    }

    OH_NativeBuffer* native_buffer() const noexcept { return buffer_; }
    const lk_native_frame_descriptor& descriptor() const noexcept { return desc_; }

    void AccumulateSync(const lk_native_sync_token* sync) noexcept {
        MergeOrWaitFence(sync_mutex_, retirement_, sync);
    }

private:
    lk_native_frame_descriptor desc_{};
    OH_NativeBuffer* buffer_ = nullptr;
    SyncFd ready_;
    std::mutex sync_mutex_;
    SyncFd retirement_;
    std::mutex i420_mutex_;
    webrtc::scoped_refptr<webrtc::I420BufferInterface> i420_cache_;
};

struct ExternalLeaseHolder {
    webrtc::scoped_refptr<RetainedExternalDescriptorBuffer> buf;
};

void ReleaseExternalHolder(void* owner, const lk_native_sync_token* sync) noexcept {
    auto* holder = static_cast<ExternalLeaseHolder*>(owner);
    if (!holder) return;
    if (holder->buf) {
        holder->buf->AccumulateSync(sync);
    }
    delete holder;
}
} // namespace

webrtc::scoped_refptr<OhosNativeVideoBuffer> OhosNativeVideoBuffer::WrapReaderFrame(
    std::shared_ptr<OhosNativeImageReader::Frame> lease) {
    if (!lease || lease->descriptor().native_handle == 0) return nullptr;
    return webrtc::make_ref_counted<OhosNativeVideoBuffer>(std::move(lease));
}

webrtc::scoped_refptr<webrtc::I420BufferInterface> OhosNativeVideoBuffer::ToI420() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!i420_cache_ && lease_) {
        i420_cache_ = lease_->CopyToI420();
    }
    return i420_cache_;
}

OH_NativeBuffer* OhosNativeVideoBuffer::native_buffer() const noexcept {
    if (lease_) {
        return reinterpret_cast<OH_NativeBuffer*>(lease_->descriptor().native_handle);
    }
    return nullptr;
}

void OhosNativeVideoBuffer::ReleaseSharedLease(
    void* owner,
    const lk_native_sync_token* sync) noexcept {
    auto* holder = static_cast<SharedFrameLeaseHolder*>(owner);
    if (!holder) return;
    if (holder->frame) {
        holder->frame->AccumulateRetirementFence(sync);
    }
    delete holder;
}

bool OhosNativeVideoBuffer::ExportDescriptor(lk_native_frame_descriptor* out_desc) const {
    if (!out_desc || !lease_) return false;
    auto descriptor = lease_->descriptor();
    descriptor.release_fn = &ReleaseSharedLease;
    if (!render::ValidateNativeFrameDescriptor(descriptor)) return false;
    auto* holder = new (std::nothrow) SharedFrameLeaseHolder{lease_};
    if (!holder) return false;
    descriptor.release_owner = holder;
    *out_desc = descriptor;
    return true;
}

void RegisterOhosNativeVideoFrameHooks() {
    RegisterNativeVideoBufferFactory(
        LK_NATIVE_FRAME_OHOS_NATIVEBUFFER,
        [](const lk_native_frame_descriptor& desc) -> webrtc::scoped_refptr<webrtc::VideoFrameBuffer> {
            if (!render::ValidateNativeFrameDescriptor(desc) ||
                desc.frame_kind != LK_NATIVE_FRAME_OHOS_NATIVEBUFFER ||
                desc.native_handle == 0) {
                return nullptr;
            }
            SyncFd ready;
            if (desc.ready_sync.sync_kind == LK_NATIVE_SYNC_POSIX_SYNC_FD) {
                ready = SyncFd(fcntl(desc.ready_sync.fd, F_DUPFD_CLOEXEC, 0));
                if (ready.get() < 0) {
                    desc.release_fn(desc.release_owner, nullptr);
                    return nullptr;
                }
            }
            return webrtc::make_ref_counted<RetainedExternalDescriptorBuffer>(desc, std::move(ready));
        });

    RegisterNativeVideoFrameExtractor(
        [](const webrtc::VideoFrame& frame, lk_native_frame_descriptor* out_desc) -> bool {
            if (!out_desc) return false;
            auto vfb = frame.video_frame_buffer();
            if (!vfb || vfb->type() != webrtc::VideoFrameBuffer::Type::kNative) {
                return false;
            }
            if (vfb->storage_representation() == "cohavora-ohos-nb") {
                auto* nb_buf = static_cast<OhosNativeVideoBuffer*>(vfb.get());
                return nb_buf->ExportDescriptor(out_desc);
            }
            if (vfb->storage_representation() == "cohavora-ohos-nb-ext") {
                auto* ext_buf = static_cast<RetainedExternalDescriptorBuffer*>(vfb.get());
                auto descriptor = ext_buf->descriptor();
                if (!render::ValidateNativeFrameDescriptor(descriptor)) return false;
                auto* holder = new (std::nothrow) ExternalLeaseHolder{
                    webrtc::scoped_refptr<RetainedExternalDescriptorBuffer>(ext_buf)};
                if (!holder) return false;
                descriptor.release_owner = holder;
                descriptor.release_fn = &ReleaseExternalHolder;
                *out_desc = descriptor;
                return true;
            }
            return false;
        });
}

} // namespace livekit::ohos
