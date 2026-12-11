// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/gpu/gles3_effect_renderer.h"

#if defined(__OHOS__) || defined(WEBRTC_OHOS)

#include "render/native_video_frame_contract.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <native_buffer/native_buffer.h>
#include <native_fence/native_fence.h>
#include <native_window/external_window.h>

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
#include <array>
#include <atomic>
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
#ifndef EGL_NATIVE_BUFFER_OHOS
#define EGL_NATIVE_BUFFER_OHOS 0x34E1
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

bool ContainsAsciiCaseInsensitive(const char* haystack, const char* needle) noexcept {
    if (!haystack || !needle || needle[0] == '\0') {
        return false;
    }
    const size_t nlen = std::strlen(needle);
    for (const char* p = haystack; *p != '\0'; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0') {
            char a = p[i];
            char b = needle[i];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
            if (a != b) break;
            ++i;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

bool WaitFenceFd(int fd, int timeout_ms) noexcept {
    if (!OH_NativeFence_IsValid(fd)) {
        return true;
    }
    if (timeout_ms < 0) {
        return OH_NativeFence_WaitForever(fd);
    }
    return OH_NativeFence_Wait(fd, static_cast<uint32_t>(timeout_ms));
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
        if (OH_NativeFence_IsValid(fd_)) {
            OH_NativeFence_Close(fd_);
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
    OH_NativeBuffer* nb = nullptr;
    OHNativeWindowBuffer* nw_buf = nullptr;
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
    if (slot.nw_buf) {
        OH_NativeWindow_DestroyNativeWindowBuffer(slot.nw_buf);
        slot.nw_buf = nullptr;
    }
    if (slot.nb) {
        OH_NativeBuffer_Unreference(slot.nb);
        slot.nb = nullptr;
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
            sync->sync_kind == LK_NATIVE_SYNC_POSIX_SYNC_FD &&
            OH_NativeFence_IsValid(sync->fd)) {
            if (!OH_NativeFence_IsValid(slot->retirement_fd.get())) {
                SyncFd dup_fd(fcntl(sync->fd, F_DUPFD_CLOEXEC, 0));
                if (OH_NativeFence_IsValid(dup_fd.get())) {
                    slot->retirement_fd = std::move(dup_fd);
                } else {
                    wait_fallback_fd = sync->fd;
                }
            } else {
                sync_merge_data req{};
                req.fd2 = sync->fd;
                req.fence = -1;
                if (ioctl(slot->retirement_fd.get(), SYNC_IOC_MERGE, &req) == 0 &&
                    OH_NativeFence_IsValid(req.fence)) {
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

class OhosGles3SurfaceBridge final : public IGles3SurfaceBridge {
public:
    explicit OhosGles3SurfaceBridge(EGLDisplay display)
        : display_(display),
          pool_(std::make_shared<OutputPool>()) {
        for (uint32_t i = 0; i < kGles3MaxPoolSlots; ++i) {
            pool_->slots[i].pool = pool_.get();
            pool_->slots[i].slot_index = i;
        }
        native_client_buffer_ohos_ =
            LoadEglProc<FnGetNativeClientBufferOhos>("eglGetNativeClientBufferOHOS");
        create_image_ = LoadEglProc<PFNEGLCREATEIMAGEKHRPROC>("eglCreateImageKHR");
        destroy_image_ = LoadEglProc<PFNEGLDESTROYIMAGEKHRPROC>("eglDestroyImageKHR");
        image_target_tex2d_ =
            LoadEglProc<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>("glEGLImageTargetTexture2DOES");
        image_target_rbo_ =
            LoadEglProc<PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC>(
                "glEGLImageTargetRenderbufferStorageOES");

        const char* egl_exts = eglQueryString(display_, EGL_EXTENSIONS);
        const char* gl_renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        const bool is_emulator = ContainsAsciiCaseInsensitive(gl_renderer, "DGLES") ||
                                 ContainsAsciiCaseInsensitive(gl_renderer, "SwiftShader") ||
                                 ContainsAsciiCaseInsensitive(gl_renderer, "Emulator");
        const bool has_native_fence =
            !is_emulator &&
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

    ~OhosGles3SurfaceBridge() override { ReleaseAll(); }

    const char* PlatformName() const noexcept override { return "ohos"; }
    lk_native_frame_kind NativeFrameKind() const noexcept override {
        return LK_NATIVE_FRAME_OHOS_NATIVEBUFFER;
    }

    bool ImportInputFrame(const lk_native_frame_descriptor& desc,
                          Gles3ImportedTexture& out_tex) override {
        if (!livekit::render::ValidateNativeFrameDescriptor(desc) ||
            desc.frame_kind != LK_NATIVE_FRAME_OHOS_NATIVEBUFFER ||
            !create_image_ || !destroy_image_ || !image_target_tex2d_) {
            return false;
        }
        if (!WaitOnReadySync(desc.ready_sync)) {
            return false;
        }

        auto* nb = reinterpret_cast<OH_NativeBuffer*>(desc.native_handle);
        if (!nb) {
            return false;
        }

        EGLImageKHR image = EGL_NO_IMAGE_KHR;
        bool cache_hit = false;
        for (auto& entry : input_cache_) {
            if (entry.nb == nb &&
                (desc.allocation_id == 0 || entry.allocation_id == 0 ||
                 entry.allocation_id == desc.allocation_id)) {
                entry.last_used_seq = ++use_seq_;
                image = entry.image;
                cache_hit = (image != EGL_NO_IMAGE_KHR);
                break;
            }
        }

        if (!cache_hit) {
            OHNativeWindowBuffer* nw_buf = nullptr;
            EGLClientBuffer client = nullptr;
            if (native_client_buffer_ohos_) {
                client = native_client_buffer_ohos_(nb);
            }
            if (!client) {
                nw_buf = OH_NativeWindow_CreateNativeWindowBufferFromNativeBuffer(nb);
                client = reinterpret_cast<EGLClientBuffer>(nw_buf);
            }
            if (!client) {
                return false;
            }

            const EGLint attrs[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
            image = create_image_(display_, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_OHOS, client, attrs);
            if (image == EGL_NO_IMAGE_KHR) {
                if (nw_buf) {
                    OH_NativeWindow_DestroyNativeWindowBuffer(nw_buf);
                }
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
            OH_NativeBuffer_Reference(nb);
            input_cache_.push_back(
                InputCacheEntry{desc.allocation_id, nb, nw_buf, image, ++use_seq_});
        }

        OH_NativeBuffer_Config nb_cfg{};
        OH_NativeBuffer_GetConfig(nb, &nb_cfg);
        uint32_t buf_w = nb_cfg.width > 0 ? static_cast<uint32_t>(nb_cfg.width) : desc.width;
        uint32_t buf_h = nb_cfg.height > 0 ? static_cast<uint32_t>(nb_cfg.height) : desc.height;
        float uv_scale_x = 1.0f;
        float uv_scale_y = 1.0f;
        if (nb_cfg.width > 0 && desc.width > 0 && desc.width < static_cast<uint32_t>(nb_cfg.width)) {
            uv_scale_x = desc.width > 1
                ? (static_cast<float>(desc.width) - 0.5f) / static_cast<float>(nb_cfg.width)
                : static_cast<float>(desc.width) / static_cast<float>(nb_cfg.width);
        }
        if (nb_cfg.height > 0 && desc.height > 0 && desc.height < static_cast<uint32_t>(nb_cfg.height)) {
            uv_scale_y = desc.height > 1
                ? (static_cast<float>(desc.height) - 0.5f) / static_cast<float>(nb_cfg.height)
                : static_cast<float>(desc.height) / static_cast<float>(nb_cfg.height);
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
        if (width == 0 || height == 0 || !create_image_ || !destroy_image_ || !image_target_tex2d_) {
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
            for (uint32_t i = 0; i < limit; ++i) {
                const OutputSlot& s = pool_->slots[i];
                if (s.in_use) continue;
                if (s.nb != nullptr && s.width == width && s.height == height) {
                    if (s.last_used_seq < best_lru) {
                        best_lru = s.last_used_seq;
                        chosen = static_cast<int>(i);
                    }
                }
            }
            if (chosen < 0) {
                for (uint32_t i = 0; i < limit; ++i) {
                    const OutputSlot& s = pool_->slots[i];
                    if (!s.in_use && s.nb == nullptr) {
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
        if (OH_NativeFence_IsValid(pending_retirement.get())) {
            if (!WaitOnSyncFd(std::move(pending_retirement))) {
                std::lock_guard<std::mutex> lock(pool_->mutex);
                slot.in_use = false;
                return false;
            }
        }

        if (slot.nb == nullptr || slot.width != width || slot.height != height) {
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
        if (!slot.nb) {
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
        desc.frame_kind = LK_NATIVE_FRAME_OHOS_NATIVEBUFFER;
        desc.path = src_template.path != 0 ? src_template.path : LK_NATIVE_PATH_LOCAL_PREVIEW;
        desc.width = slot.width;
        desc.height = slot.height;
        desc.rotation_degrees = rotation_applied ? 0u : src_template.rotation_degrees;
        desc.color_matrix = src_template.color_matrix;
        desc.color_range = src_template.color_range;
        desc.timestamp_us = src_template.timestamp_us;
        desc.allocation_id = slot.allocation_id;
        desc.native_handle = reinterpret_cast<uintptr_t>(slot.nb);
        desc.ready_sync.struct_size = sizeof(desc.ready_sync);
        desc.ready_sync.sync_kind =
            OH_NativeFence_IsValid(slot.ready_fd.get())
                ? LK_NATIVE_SYNC_POSIX_SYNC_FD
                : LK_NATIVE_SYNC_NONE;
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
            OH_NativeFence_IsValid(fd.get()) ? LK_NATIVE_SYNC_POSIX_SYNC_FD : LK_NATIVE_SYNC_NONE;
        out_token->fd = fd.take();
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
            if (s.nb != nullptr) ++count;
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
        OH_NativeBuffer* nb = nullptr;
        OHNativeWindowBuffer* nw_buf = nullptr;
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
        if (entry.nw_buf) {
            OH_NativeWindow_DestroyNativeWindowBuffer(entry.nw_buf);
            entry.nw_buf = nullptr;
        }
        if (entry.nb) {
            OH_NativeBuffer_Unreference(entry.nb);
            entry.nb = nullptr;
        }
    }

    bool WaitOnReadySync(const lk_native_sync_token& sync) noexcept {
        if (sync.sync_kind == LK_NATIVE_SYNC_NONE) {
            return true;
        }
        if (sync.sync_kind != LK_NATIVE_SYNC_POSIX_SYNC_FD || !OH_NativeFence_IsValid(sync.fd)) {
            return false;
        }
        SyncFd borrowed(fcntl(sync.fd, F_DUPFD_CLOEXEC, 0));
        if (!OH_NativeFence_IsValid(borrowed.get())) {
            return false;
        }
        return WaitOnSyncFd(std::move(borrowed));
    }

    bool WaitOnSyncFd(SyncFd fd) noexcept {
        if (!OH_NativeFence_IsValid(fd.get())) {
            return true;
        }
        if (create_sync_ && wait_sync_ && destroy_sync_) {
            const EGLint attrs[] = {EGL_SYNC_NATIVE_FENCE_FD_ANDROID, fd.get(), EGL_NONE};
            const EGLSyncKHR sync =
                create_sync_(display_, EGL_SYNC_NATIVE_FENCE_ANDROID, attrs);
            if (sync != EGL_NO_SYNC_KHR) {
                (void)fd.take(); // EGL takes ownership of duped fd only after success.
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
                if (!OH_NativeFence_IsValid(result.get()) && get_sync_attrib_) {
                    EGLint status = 0;
                    if (get_sync_attrib_(display_, sync, EGL_SYNC_STATUS_KHR, &status) == EGL_TRUE &&
                        status == EGL_SIGNALED_KHR) {
                        already_signaled = true;
                    }
                }
                destroy_sync_(display_, sync);
                if (OH_NativeFence_IsValid(result.get()) || already_signaled) {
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
        OH_NativeBuffer_Config cfg{};
        cfg.width = static_cast<int32_t>(width);
        cfg.height = static_cast<int32_t>(height);
        cfg.format = NATIVEBUFFER_PIXEL_FMT_RGBA_8888;
        cfg.usage = static_cast<int32_t>(
            NATIVEBUFFER_USAGE_HW_RENDER |
            NATIVEBUFFER_USAGE_HW_TEXTURE |
            NATIVEBUFFER_USAGE_MEM_DMA);

        OH_NativeBuffer* nb = OH_NativeBuffer_Alloc(&cfg);
        if (!nb) {
            // Emulator / software GPU fallback without DMA flag
            cfg.usage = static_cast<int32_t>(
                NATIVEBUFFER_USAGE_HW_RENDER | NATIVEBUFFER_USAGE_HW_TEXTURE);
            nb = OH_NativeBuffer_Alloc(&cfg);
            if (!nb) {
                return false;
            }
        }

        OHNativeWindowBuffer* nw_buf = nullptr;
        EGLClientBuffer client = nullptr;
        if (native_client_buffer_ohos_) {
            client = native_client_buffer_ohos_(nb);
        }
        if (!client) {
            nw_buf = OH_NativeWindow_CreateNativeWindowBufferFromNativeBuffer(nb);
            client = reinterpret_cast<EGLClientBuffer>(nw_buf);
        }
        if (!client) {
            OH_NativeBuffer_Unreference(nb);
            return false;
        }

        const EGLint img_attrs[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
        EGLImageKHR image = create_image_(
            display_, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_OHOS, client, img_attrs);
        if (image == EGL_NO_IMAGE_KHR) {
            if (nw_buf) {
                OH_NativeWindow_DestroyNativeWindowBuffer(nw_buf);
            }
            OH_NativeBuffer_Unreference(nb);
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
                if (nw_buf) {
                    OH_NativeWindow_DestroyNativeWindowBuffer(nw_buf);
                }
                OH_NativeBuffer_Unreference(nb);
                return false;
            }
        }

        const uint32_t seq = OH_NativeBuffer_GetSeqNum(nb);
        const uint64_t alloc_id =
            (seq != 0) ? static_cast<uint64_t>(seq)
                       : next_alloc_id_.fetch_add(1, std::memory_order_relaxed);

        slot.nb = nb;
        slot.nw_buf = nw_buf;
        slot.egl_image = image;
        slot.fbo = fbo;
        slot.color_attachment = attach;
        slot.is_renderbuffer = is_rbo;
        slot.width = width;
        slot.height = height;
        slot.allocation_id = alloc_id;
        return true;
    }

    EGLDisplay display_ = EGL_NO_DISPLAY;
    std::shared_ptr<OutputPool> pool_;
    std::vector<InputCacheEntry> input_cache_;
    GLuint oes_texture_ = 0;
    EGLImageKHR last_oes_image_ = EGL_NO_IMAGE_KHR;
    uint64_t use_seq_ = 0;
    std::atomic<uint64_t> next_alloc_id_{1};
    std::atomic<uint64_t> cpu_fence_fallbacks_{0};

    using FnGetNativeClientBufferOhos = EGLClientBuffer(EGLAPIENTRYP)(const struct OH_NativeBuffer*);
    FnGetNativeClientBufferOhos native_client_buffer_ohos_ = nullptr;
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
    return std::make_unique<OhosGles3SurfaceBridge>(display);
}

} // namespace cohavora::plugin

#endif // defined(__OHOS__) || defined(WEBRTC_OHOS)
