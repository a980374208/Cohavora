// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/gpu/gles3_effect_renderer.h"

#if defined(__ANDROID__)

#include "render/native_video_frame_contract.h"
#include "src/rtc/android/media_resource_probe.h"

#include <android/hardware_buffer.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>

#include <fcntl.h>
#include <linux/sync_file.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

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

namespace cohavora::plugin {
namespace {

template <typename T>
T LoadEglProc(const char* name) noexcept {
    return reinterpret_cast<T>(eglGetProcAddress(name));
}

bool HasEglExtension(const char* extensions, const char* target) noexcept {
    if (!extensions || !target || target[0] == '\0') {
        return false;
    }
    const size_t len = std::strlen(target);
    const char* cur = extensions;
    while ((cur = std::strstr(cur, target)) != nullptr) {
        const bool start_ok = (cur == extensions) || (cur[-1] == ' ');
        const char next_ch = cur[len];
        const bool end_ok = (next_ch == '\0') || (next_ch == ' ');
        if (start_ok && end_ok) {
            return true;
        }
        cur += len;
    }
    return false;
}

bool WaitFenceFd(int fd, int timeout_ms) noexcept {
    if (fd < 0) {
        return true;
    }
    pollfd pfd{fd, POLLIN, 0};
    int res = 0;
    do {
        res = poll(&pfd, 1, timeout_ms);
    } while (res < 0 && errno == EINTR);
    return res > 0 && (pfd.revents & POLLIN) != 0;
}

class SyncFd {
public:
    explicit SyncFd(int fd = -1) noexcept : fd_(fd) {}
    ~SyncFd() { reset(); }

    SyncFd(SyncFd&& other) noexcept : fd_(other.take()) {}
    SyncFd& operator=(SyncFd&& other) noexcept {
        if (this != &other) {
            reset();
            fd_ = other.take();
        }
        return *this;
    }

    SyncFd(const SyncFd&) = delete;
    SyncFd& operator=(const SyncFd&) = delete;

    [[nodiscard]] int get() const noexcept { return fd_; }
    [[nodiscard]] int take() noexcept { return std::exchange(fd_, -1); }

    void reset(int new_fd = -1) noexcept {
        if (fd_ >= 0) {
            close(fd_);
        }
        fd_ = new_fd;
    }

private:
    int fd_ = -1;
};

struct OutputPool;

struct OutputSlot {
    OutputPool* pool = nullptr;
    uint32_t slot_index = 0;
    AHardwareBuffer* buffer = nullptr;
    EGLImageKHR egl_image = EGL_NO_IMAGE_KHR;
    GLuint fbo = 0;
    GLuint color_attachment = 0;
    bool is_renderbuffer = false;
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t allocation_id = 0;
    uint64_t last_used_seq = 0;
    bool in_use = false;
    SyncFd ready_fd{};
    SyncFd retirement_fd{};
    std::shared_ptr<OutputPool> lease_keepalive;
};

struct OutputPool {
    std::mutex mutex;
    bool retired = false;
    std::array<OutputSlot, kGles3MaxPoolSlots> slots{};
};

void ReleaseBufferOnly(OutputSlot& slot) noexcept {
    slot.ready_fd.reset();
    slot.retirement_fd.reset();
    if (slot.buffer) {
        if (__builtin_available(android 26, *)) {
            AHardwareBuffer_release(slot.buffer);
            ::livekit::android::buffer_refs.release();
        }
        slot.buffer = nullptr;
    }
    slot.width = 0;
    slot.height = 0;
    slot.allocation_id = 0;
}

void ReleaseOutputSlotCallback(void* owner, const lk_native_sync_token* sync) noexcept {
    auto* slot = static_cast<OutputSlot*>(owner);
    if (!slot || !slot->pool) {
        return;
    }
    OutputPool* pool = slot->pool;
    std::shared_ptr<OutputPool> keepalive;
    int wait_fallback_fd = -1;

    {
        std::lock_guard<std::mutex> lock(pool->mutex);
        slot->ready_fd.reset();
        if (sync && sync->struct_size == sizeof(*sync) &&
            sync->sync_kind == LK_NATIVE_SYNC_POSIX_SYNC_FD && sync->fd >= 0) {
            if (slot->retirement_fd.get() < 0) {
                SyncFd dup_fd(fcntl(sync->fd, F_DUPFD_CLOEXEC, 0));
                if (dup_fd.get() >= 0) {
                    slot->retirement_fd = std::move(dup_fd);
                } else {
                    wait_fallback_fd = sync->fd;
                }
            } else {
                sync_merge_data req{};
                req.fd2 = sync->fd;
                req.fence = -1;
                if (ioctl(slot->retirement_fd.get(), SYNC_IOC_MERGE, &req) == 0 && req.fence >= 0) {
                    slot->retirement_fd.reset(req.fence);
                } else {
                    wait_fallback_fd = sync->fd;
                }
            }
        }
        slot->in_use = false;
        keepalive = std::move(slot->lease_keepalive);
        if (pool->retired && wait_fallback_fd < 0) {
            ReleaseBufferOnly(*slot);
        }
    }

    if (wait_fallback_fd >= 0) {
        WaitFenceFd(wait_fallback_fd, -1);
        std::lock_guard<std::mutex> lock(pool->mutex);
        if (pool->retired && !slot->in_use) {
            ReleaseBufferOnly(*slot);
        }
    }
    keepalive.reset();
}

class AndroidGles3SurfaceBridge final : public IGles3SurfaceBridge {
public:
    explicit AndroidGles3SurfaceBridge(EGLDisplay display)
        : display_(display),
          pool_(std::make_shared<OutputPool>()) {
        for (uint32_t i = 0; i < kGles3MaxPoolSlots; ++i) {
            pool_->slots[i].pool = pool_.get();
            pool_->slots[i].slot_index = i;
        }
        native_client_buffer_ =
            LoadEglProc<PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC>("eglGetNativeClientBufferANDROID");
        create_image_ = LoadEglProc<PFNEGLCREATEIMAGEKHRPROC>("eglCreateImageKHR");
        destroy_image_ = LoadEglProc<PFNEGLDESTROYIMAGEKHRPROC>("eglDestroyImageKHR");
        image_target_tex2d_ =
            LoadEglProc<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>("glEGLImageTargetTexture2DOES");
        image_target_rbo_ =
            LoadEglProc<PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC>(
                "glEGLImageTargetRenderbufferStorageOES");

        const char* egl_exts = eglQueryString(display_, EGL_EXTENSIONS);
        const bool has_native_fence =
            HasEglExtension(egl_exts, "EGL_KHR_fence_sync") &&
            HasEglExtension(egl_exts, "EGL_ANDROID_native_fence_sync");
        if (has_native_fence) {
            create_sync_ = LoadEglProc<PFNEGLCREATESYNCKHRPROC>("eglCreateSyncKHR");
            destroy_sync_ = LoadEglProc<PFNEGLDESTROYSYNCKHRPROC>("eglDestroySyncKHR");
            dup_fence_ = LoadEglProc<PFNEGLDUPNATIVEFENCEFDANDROIDPROC>("eglDupNativeFenceFDANDROID");
            get_sync_attrib_ = LoadEglProc<FnGetSyncAttribKhr>("eglGetSyncAttribKHR");
            if (HasEglExtension(egl_exts, "EGL_KHR_wait_sync")) {
                wait_sync_ = LoadEglProc<PFNEGLWAITSYNCKHRPROC>("eglWaitSyncKHR");
            }
        }
    }

    ~AndroidGles3SurfaceBridge() override { ReleaseAll(); }

    const char* PlatformName() const noexcept override { return "android"; }
    lk_native_frame_kind NativeFrameKind() const noexcept override {
        return LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER;
    }

    bool ImportInputFrame(const lk_native_frame_descriptor& desc,
                          Gles3ImportedTexture& out_tex) override {
        if (!livekit::render::ValidateNativeFrameDescriptor(desc) ||
            desc.frame_kind != LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER ||
            !native_client_buffer_ || !create_image_ || !destroy_image_ || !image_target_tex2d_) {
            return false;
        }
        if (!WaitOnReadySync(desc.ready_sync)) {
            return false;
        }

        auto* hb = reinterpret_cast<AHardwareBuffer*>(desc.native_handle);
        if (!hb) {
            return false;
        }

        EGLImageKHR image = EGL_NO_IMAGE_KHR;
        bool cache_hit = false;
        for (auto& entry : input_cache_) {
            if (entry.buffer == hb &&
                (desc.allocation_id == 0 || entry.allocation_id == 0 ||
                 entry.allocation_id == desc.allocation_id)) {
                entry.last_used_seq = ++use_seq_;
                image = entry.image;
                cache_hit = (image != EGL_NO_IMAGE_KHR);
                break;
            }
        }

        if (!cache_hit) {
            const EGLClientBuffer client = native_client_buffer_(hb);
            if (!client) {
                return false;
            }
            const EGLint attrs[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
            image = create_image_(display_, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, client, attrs);
            if (image == EGL_NO_IMAGE_KHR) {
                return false;
            }
            if (input_cache_.size() >= kGles3MaxInputImageCache) {
                auto victim = std::min_element(
                    input_cache_.begin(),
                    input_cache_.end(),
                    [](const InputCacheEntry& a, const InputCacheEntry& b) {
                        return a.last_used_seq < b.last_used_seq;
                    });
                if (victim != input_cache_.end()) {
                    DestroyInputCacheEntry(*victim);
                    input_cache_.erase(victim);
                }
            }
            if (__builtin_available(android 26, *)) {
                AHardwareBuffer_acquire(hb);
                ::livekit::android::buffer_refs.acquire();
            }
            input_cache_.push_back(InputCacheEntry{desc.allocation_id, hb, image, ++use_seq_});
        }

        uint32_t buf_w = desc.width;
        uint32_t buf_h = desc.height;
        float uv_scale_x = 1.0f;
        float uv_scale_y = 1.0f;
        if (__builtin_available(android 26, *)) {
            AHardwareBuffer_Desc hb_desc{};
            AHardwareBuffer_describe(hb, &hb_desc);
            if (hb_desc.width > 0) {
                buf_w = hb_desc.width;
                if (desc.width > 0 && desc.width < hb_desc.width) {
                    uv_scale_x = desc.width > 1
                        ? (static_cast<float>(desc.width) - 0.5f) / static_cast<float>(hb_desc.width)
                        : static_cast<float>(desc.width) / static_cast<float>(hb_desc.width);
                }
            }
            if (hb_desc.height > 0) {
                buf_h = hb_desc.height;
                if (desc.height > 0 && desc.height < hb_desc.height) {
                    uv_scale_y = desc.height > 1
                        ? (static_cast<float>(desc.height) - 0.5f) / static_cast<float>(hb_desc.height)
                        : static_cast<float>(desc.height) / static_cast<float>(hb_desc.height);
                }
            }
        }

        if (oes_texture_ == 0) {
            glGenTextures(1, &oes_texture_);
            if (oes_texture_ == 0) {
                return false;
            }
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_EXTERNAL_OES, oes_texture_);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            last_oes_image_ = EGL_NO_IMAGE_KHR;
        } else {
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_EXTERNAL_OES, oes_texture_);
        }

        if (!cache_hit || last_oes_image_ != image) {
            image_target_tex2d_(GL_TEXTURE_EXTERNAL_OES, image);
            last_oes_image_ = image;
        }

        out_tex.texture_id = oes_texture_;
        out_tex.target = GL_TEXTURE_EXTERNAL_OES;
        out_tex.buffer_width = buf_w;
        out_tex.buffer_height = buf_h;
        out_tex.uv_scale_x = uv_scale_x;
        out_tex.uv_scale_y = uv_scale_y;
        return true;
    }

    bool AcquireOutputTarget(uint32_t width,
                             uint32_t height,
                             uint32_t max_slots,
                             Gles3OutputRenderTarget& out_target) override {
        if (width == 0 || height == 0 || !native_client_buffer_ || !create_image_ ||
            !destroy_image_ || !image_target_tex2d_) {
            return false;
        }
        const uint32_t limit = std::clamp(max_slots, 1u, kGles3MaxPoolSlots);
        int chosen = -1;
        uint64_t best_lru = UINT64_MAX;
        SyncFd pending_retirement;

        {
            std::lock_guard<std::mutex> lock(pool_->mutex);
            if (pool_->retired) {
                return false;
            }
            // Prefer an idle slot already matching (width, height), then an empty slot, then LRU idle slot.
            for (uint32_t i = 0; i < limit; ++i) {
                const OutputSlot& s = pool_->slots[i];
                if (s.in_use) continue;
                if (s.buffer != nullptr && s.width == width && s.height == height) {
                    if (s.last_used_seq < best_lru) {
                        best_lru = s.last_used_seq;
                        chosen = static_cast<int>(i);
                    }
                }
            }
            if (chosen < 0) {
                for (uint32_t i = 0; i < limit; ++i) {
                    const OutputSlot& s = pool_->slots[i];
                    if (!s.in_use && s.buffer == nullptr) {
                        chosen = static_cast<int>(i);
                        break;
                    }
                }
            }
            if (chosen < 0) {
                for (uint32_t i = 0; i < limit; ++i) {
                    const OutputSlot& s = pool_->slots[i];
                    if (!s.in_use && s.last_used_seq < best_lru) {
                        best_lru = s.last_used_seq;
                        chosen = static_cast<int>(i);
                    }
                }
            }
            if (chosen < 0) {
                return false;
            }
            OutputSlot& slot = pool_->slots[static_cast<size_t>(chosen)];
            slot.in_use = true;
            slot.ready_fd.reset();
            pending_retirement = std::move(slot.retirement_fd);
        }

        OutputSlot& slot = pool_->slots[static_cast<size_t>(chosen)];
        if (pending_retirement.get() >= 0) {
            if (!WaitOnSyncFd(std::move(pending_retirement))) {
                std::lock_guard<std::mutex> lock(pool_->mutex);
                slot.in_use = false;
                return false;
            }
        }

        if (slot.buffer == nullptr || slot.width != width || slot.height != height) {
            DestroySlotGlResources(slot);
            {
                std::lock_guard<std::mutex> lock(pool_->mutex);
                ReleaseBufferOnly(slot);
            }
            if (!AllocateOutputSlot(slot, width, height)) {
                std::lock_guard<std::mutex> lock(pool_->mutex);
                slot.in_use = false;
                return false;
            }
        }

        slot.last_used_seq = ++use_seq_;
        out_target.slot_index = slot.slot_index;
        out_target.fbo = slot.fbo;
        out_target.color_attachment = slot.color_attachment;
        out_target.is_renderbuffer = slot.is_renderbuffer;
        out_target.width = slot.width;
        out_target.height = slot.height;
        out_target.allocation_id = slot.allocation_id;
        return true;
    }

    bool FinalizeOutputTarget(const Gles3OutputRenderTarget& target,
                              const lk_native_frame_descriptor& src_template,
                              bool rotation_applied,
                              lk_native_frame_descriptor* out_desc) override {
        if (!out_desc || target.slot_index >= kGles3MaxPoolSlots) {
            return false;
        }
        OutputSlot& slot = pool_->slots[target.slot_index];
        if (!slot.buffer) {
            return false;
        }

        SyncFd ready = ExportFenceInternal();

        {
            std::lock_guard<std::mutex> lock(pool_->mutex);
            if (pool_->retired || !slot.in_use) {
                return false;
            }
            slot.ready_fd = std::move(ready);
            slot.lease_keepalive = pool_;
        }

        lk_native_frame_descriptor desc{};
        desc.struct_size = sizeof(desc);
        desc.frame_kind = LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER;
        desc.path = src_template.path != 0 ? src_template.path : LK_NATIVE_PATH_LOCAL_PREVIEW;
        desc.width = slot.width;
        desc.height = slot.height;
        desc.rotation_degrees = rotation_applied ? 0u : src_template.rotation_degrees;
        desc.color_matrix = src_template.color_matrix;
        desc.color_range = src_template.color_range;
        desc.timestamp_us = src_template.timestamp_us;
        desc.allocation_id = slot.allocation_id;
        desc.native_handle = reinterpret_cast<uintptr_t>(slot.buffer);
        desc.ready_sync.struct_size = sizeof(desc.ready_sync);
        desc.ready_sync.sync_kind =
            slot.ready_fd.get() >= 0 ? LK_NATIVE_SYNC_POSIX_SYNC_FD : LK_NATIVE_SYNC_NONE;
        desc.ready_sync.fd = slot.ready_fd.get();
        desc.release_fn = &ReleaseOutputSlotCallback;
        desc.release_owner = &slot;

        *out_desc = desc;
        return true;
    }

    void CancelOutputTarget(const Gles3OutputRenderTarget& target) noexcept override {
        if (target.slot_index >= kGles3MaxPoolSlots) {
            return;
        }
        OutputSlot& slot = pool_->slots[target.slot_index];
        std::lock_guard<std::mutex> lock(pool_->mutex);
        slot.ready_fd.reset();
        slot.in_use = false;
        slot.lease_keepalive.reset();
    }

    bool ExportSyncToken(lk_native_sync_token* out_token) override {
        if (!out_token) {
            return false;
        }
        SyncFd fd = ExportFenceInternal();
        std::memset(out_token, 0, sizeof(*out_token));
        out_token->struct_size = sizeof(*out_token);
        out_token->sync_kind =
            fd.get() >= 0 ? LK_NATIVE_SYNC_POSIX_SYNC_FD : LK_NATIVE_SYNC_NONE;
        out_token->fd = fd.take(); // Caller owns returned fd when >= 0
        return true;
    }

    EGLSyncKHR CreateEglFenceSync() override {
        if (!create_sync_ || display_ == EGL_NO_DISPLAY) {
            return EGL_NO_SYNC_KHR;
        }
        const EGLint attrs[] = {EGL_NONE};
        return create_sync_(display_, EGL_SYNC_NATIVE_FENCE_ANDROID, attrs);
    }

    void DestroyEglSync(EGLSyncKHR sync) noexcept override {
        if (sync != EGL_NO_SYNC_KHR && destroy_sync_ && display_ != EGL_NO_DISPLAY) {
            destroy_sync_(display_, sync);
        }
    }

    int DupNativeFenceFd(EGLSyncKHR sync) override {
        if (sync == EGL_NO_SYNC_KHR || !dup_fence_ || display_ == EGL_NO_DISPLAY) {
            return -1;
        }
        glFlush();
        return dup_fence_(display_, sync);
    }

    void ReleaseAll() noexcept override {
        for (auto& entry : input_cache_) {
            DestroyInputCacheEntry(entry);
        }
        input_cache_.clear();
        last_oes_image_ = EGL_NO_IMAGE_KHR;
        if (oes_texture_) {
            glDeleteTextures(1, &oes_texture_);
            oes_texture_ = 0;
        }

        for (auto& slot : pool_->slots) {
            DestroySlotGlResources(slot);
        }
        std::lock_guard<std::mutex> lock(pool_->mutex);
        pool_->retired = true;
        for (auto& slot : pool_->slots) {
            if (!slot.in_use) {
                ReleaseBufferOnly(slot);
            }
        }
    }

    uint32_t AllocatedSlotCount() const noexcept override {
        std::lock_guard<std::mutex> lock(pool_->mutex);
        uint32_t count = 0;
        for (const auto& s : pool_->slots) {
            if (s.buffer != nullptr) ++count;
        }
        return count;
    }

    uint32_t InUseSlotCount() const noexcept override {
        std::lock_guard<std::mutex> lock(pool_->mutex);
        uint32_t count = 0;
        for (const auto& s : pool_->slots) {
            if (s.in_use) ++count;
        }
        return count;
    }

    uint64_t CpuFenceFallbackCount() const noexcept override {
        return cpu_fence_fallbacks_.load(std::memory_order_relaxed);
    }

private:
    struct InputCacheEntry {
        uint64_t allocation_id = 0;
        AHardwareBuffer* buffer = nullptr;
        EGLImageKHR image = EGL_NO_IMAGE_KHR;
        uint64_t last_used_seq = 0;
    };

    void DestroyInputCacheEntry(InputCacheEntry& entry) noexcept {
        if (entry.image == last_oes_image_) {
            last_oes_image_ = EGL_NO_IMAGE_KHR;
        }
        if (entry.image != EGL_NO_IMAGE_KHR && destroy_image_ && display_ != EGL_NO_DISPLAY) {
            destroy_image_(display_, entry.image);
        }
        entry.image = EGL_NO_IMAGE_KHR;
        if (entry.buffer) {
            if (__builtin_available(android 26, *)) {
                AHardwareBuffer_release(entry.buffer);
                ::livekit::android::buffer_refs.release();
            }
            entry.buffer = nullptr;
        }
    }

    bool WaitOnReadySync(const lk_native_sync_token& sync) noexcept {
        if (sync.sync_kind == LK_NATIVE_SYNC_NONE) {
            return true;
        }
        if (sync.sync_kind != LK_NATIVE_SYNC_POSIX_SYNC_FD || sync.fd < 0) {
            return false;
        }
        SyncFd borrowed(fcntl(sync.fd, F_DUPFD_CLOEXEC, 0));
        if (borrowed.get() < 0) {
            return false;
        }
        return WaitOnSyncFd(std::move(borrowed));
    }

    bool WaitOnSyncFd(SyncFd fd) noexcept {
        if (fd.get() < 0) {
            return true;
        }
        if (create_sync_ && wait_sync_ && destroy_sync_) {
            const EGLint attrs[] = {EGL_SYNC_NATIVE_FENCE_FD_ANDROID, fd.get(), EGL_NONE};
            const EGLSyncKHR sync =
                create_sync_(display_, EGL_SYNC_NATIVE_FENCE_ANDROID, attrs);
            if (sync != EGL_NO_SYNC_KHR) {
                (void)fd.take(); // EGL takes ownership of the duped fd only after success.
                const bool queued = (wait_sync_(display_, sync, 0) == EGL_TRUE);
                destroy_sync_(display_, sync);
                if (queued) {
                    return true;
                }
                return false;
            }
        }
        return WaitFenceFd(fd.get(), 25);
    }

    SyncFd ExportFenceInternal() noexcept {
        if (create_sync_ && destroy_sync_ && dup_fence_) {
            const EGLint attrs[] = {EGL_NONE};
            const EGLSyncKHR sync = create_sync_(display_, EGL_SYNC_NATIVE_FENCE_ANDROID, attrs);
            if (sync != EGL_NO_SYNC_KHR) {
                glFlush();
                SyncFd result(dup_fence_(display_, sync));
                bool already_signaled = false;
                if (result.get() < 0 && get_sync_attrib_) {
                    EGLint status = 0;
                    if (get_sync_attrib_(display_, sync, EGL_SYNC_STATUS_KHR, &status) == EGL_TRUE &&
                        status == EGL_SIGNALED_KHR) {
                        already_signaled = true;
                    }
                }
                destroy_sync_(display_, sync);
                if (result.get() >= 0 || already_signaled) {
                    return result;
                }
            }
        }
        glFinish();
        cpu_fence_fallbacks_.fetch_add(1, std::memory_order_relaxed);
        return SyncFd{};
    }

    void DestroySlotGlResources(OutputSlot& slot) noexcept {
        if (slot.fbo) {
            glDeleteFramebuffers(1, &slot.fbo);
            slot.fbo = 0;
        }
        if (slot.color_attachment) {
            if (slot.is_renderbuffer) {
                glDeleteRenderbuffers(1, &slot.color_attachment);
            } else {
                glDeleteTextures(1, &slot.color_attachment);
            }
            slot.color_attachment = 0;
        }
        slot.is_renderbuffer = false;
        if (slot.egl_image != EGL_NO_IMAGE_KHR && destroy_image_ && display_ != EGL_NO_DISPLAY) {
            destroy_image_(display_, slot.egl_image);
        }
        slot.egl_image = EGL_NO_IMAGE_KHR;
    }

    bool AllocateOutputSlot(OutputSlot& slot, uint32_t width, uint32_t height) noexcept {
        if (__builtin_available(android 26, *)) {
            AHardwareBuffer_Desc hb_desc{};
            hb_desc.width = width;
            hb_desc.height = height;
            hb_desc.layers = 1;
            hb_desc.format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
            hb_desc.usage = AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER |
                            AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE;

            AHardwareBuffer* hb = nullptr;
            if (AHardwareBuffer_allocate(&hb_desc, &hb) != 0 || !hb) {
                return false;
            }

            ::livekit::android::buffer_refs.acquire();
            const EGLClientBuffer client = native_client_buffer_(hb);
            if (!client) {
                AHardwareBuffer_release(hb);
                ::livekit::android::buffer_refs.release();
                return false;
            }
            const EGLint img_attrs[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
            EGLImageKHR image = create_image_(
                display_, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, client, img_attrs);
            if (image == EGL_NO_IMAGE_KHR) {
                AHardwareBuffer_release(hb);
                ::livekit::android::buffer_refs.release();
                return false;
            }

            GLuint fbo = 0;
            GLuint attach = 0;
            bool is_rbo = false;
            glGenFramebuffers(1, &fbo);
            glGenTextures(1, &attach);
            glBindTexture(GL_TEXTURE_2D, attach);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            image_target_tex2d_(GL_TEXTURE_2D, image);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, attach, 0);

            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                glDeleteTextures(1, &attach);
                attach = 0;
                if (image_target_rbo_) {
                    glGenRenderbuffers(1, &attach);
                    glBindRenderbuffer(GL_RENDERBUFFER, attach);
                    image_target_rbo_(GL_RENDERBUFFER, image);
                    glFramebufferRenderbuffer(
                        GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, attach);
                    is_rbo = true;
                }
                if (!is_rbo || glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                    if (attach) {
                        glDeleteRenderbuffers(1, &attach);
                    }
                    glDeleteFramebuffers(1, &fbo);
                    destroy_image_(display_, image);
                    AHardwareBuffer_release(hb);
                    ::livekit::android::buffer_refs.release();
                    return false;
                }
            }

            uint64_t alloc_id = next_alloc_id_.fetch_add(1, std::memory_order_relaxed);
            if (__builtin_available(android 31, *)) {
                uint64_t buf_id = 0;
                if (AHardwareBuffer_getId(hb, &buf_id) == 0 && buf_id != 0) {
                    alloc_id = buf_id;
                }
            }

            slot.buffer = hb;
            slot.egl_image = image;
            slot.fbo = fbo;
            slot.color_attachment = attach;
            slot.is_renderbuffer = is_rbo;
            slot.width = width;
            slot.height = height;
            slot.allocation_id = alloc_id;
            return true;
        }
        return false;
    }

    EGLDisplay display_ = EGL_NO_DISPLAY;
    std::shared_ptr<OutputPool> pool_;
    std::vector<InputCacheEntry> input_cache_;
    GLuint oes_texture_ = 0;
    EGLImageKHR last_oes_image_ = EGL_NO_IMAGE_KHR;
    uint64_t use_seq_ = 0;
    std::atomic<uint64_t> next_alloc_id_{1};
    std::atomic<uint64_t> cpu_fence_fallbacks_{0};

    PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC native_client_buffer_ = nullptr;
    PFNEGLCREATEIMAGEKHRPROC create_image_ = nullptr;
    PFNEGLDESTROYIMAGEKHRPROC destroy_image_ = nullptr;
    PFNEGLCREATESYNCKHRPROC create_sync_ = nullptr;
    PFNEGLDESTROYSYNCKHRPROC destroy_sync_ = nullptr;
    PFNEGLWAITSYNCKHRPROC wait_sync_ = nullptr;
    PFNEGLDUPNATIVEFENCEFDANDROIDPROC dup_fence_ = nullptr;
    using FnGetSyncAttribKhr = EGLBoolean(EGLAPIENTRYP)(EGLDisplay, EGLSyncKHR, EGLint, EGLint*);
    FnGetSyncAttribKhr get_sync_attrib_ = nullptr;
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC image_target_tex2d_ = nullptr;
    PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC image_target_rbo_ = nullptr;
};

} // namespace

std::unique_ptr<IGles3SurfaceBridge> CreatePlatformGles3SurfaceBridge(EGLDisplay display) {
    if (display == EGL_NO_DISPLAY) {
        return nullptr;
    }
    return std::make_unique<AndroidGles3SurfaceBridge>(display);
}

} // namespace cohavora::plugin

#endif // defined(__ANDROID__)
