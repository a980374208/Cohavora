// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "render/api/render_native_frame_contract.h"
#include "api/scoped_refptr.h"
#include "api/video/video_frame_buffer.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

typedef struct NativeWindow OHNativeWindow;
typedef struct OH_NativeBuffer OH_NativeBuffer;

namespace webrtc {
class I420BufferInterface;
class VideoFrame;
} // namespace webrtc

namespace livekit::ohos {

// Owns a POSIX sync_file fd. -1 means producing work is already complete.
class SyncFd {
public:
    explicit SyncFd(int fd = -1) noexcept : fd_(fd) {}
    ~SyncFd();
    SyncFd(SyncFd&& other) noexcept;
    SyncFd& operator=(SyncFd&& other) noexcept;
    SyncFd(const SyncFd&) = delete;
    SyncFd& operator=(const SyncFd&) = delete;

    int get() const noexcept { return fd_; }
    int take() noexcept;
    bool Wait(int timeout_ms) const noexcept;

private:
    int fd_ = -1;
};

class OhosNativeImageReader {
    struct State;

public:
    struct Stats {
        uint64_t acquired = 0;
        uint64_t released = 0;
        uint64_t releases_with_fence = 0;
        uint64_t capacity_rejected = 0;
        unsigned held = 0;
        unsigned peak = 0;
    };

    class Frame {
    public:
        Frame(const Frame&) = delete;
        Frame& operator=(const Frame&) = delete;
        ~Frame();

        const lk_native_frame_descriptor& descriptor() const noexcept { return descriptor_; }
        void Release(SyncFd retirement) noexcept;
        void AccumulateRetirementFence(const lk_native_sync_token* sync) noexcept;
        webrtc::scoped_refptr<webrtc::I420BufferInterface> CopyToI420() const;

    private:
        friend class OhosNativeImageReader;
        Frame(std::shared_ptr<State> state,
              void* native_window_buffer,
              OH_NativeBuffer* native_buffer,
              SyncFd ready,
              lk_native_frame_descriptor descriptor) noexcept;

        std::shared_ptr<State> state_;
        void* nw_buffer_ = nullptr; // OHNativeWindowBuffer*
        OH_NativeBuffer* native_buffer_ = nullptr;
        SyncFd ready_;
        std::mutex retirement_mutex_;
        SyncFd retirement_;
        lk_native_frame_descriptor descriptor_{};
    };

    static bool Available() noexcept;
    static std::unique_ptr<OhosNativeImageReader> Create(
        int width,
        int height,
        lk_native_frame_path path,
        bool cpu_readable = false);

    ~OhosNativeImageReader();
    OhosNativeImageReader(const OhosNativeImageReader&) = delete;
    OhosNativeImageReader& operator=(const OhosNativeImageReader&) = delete;

    OHNativeWindow* window() const noexcept;
    uint64_t surface_id() const noexcept;
    void StartFrameDelivery(std::function<void(std::shared_ptr<Frame>)> deliver);
    std::unique_ptr<Frame> AcquireLatest();
    std::unique_ptr<Frame> AcquireLatestBlocking(int timeout_ms);
    void Retire() noexcept;
    Stats stats() const noexcept;

private:
    explicit OhosNativeImageReader(std::shared_ptr<State> state) noexcept;
    std::unique_ptr<Frame> AcquireLatestLocked();
    std::thread delivery_;
    std::shared_ptr<State> state_;
};

// Wraps an OH_NativeBuffer lease or external native descriptor inside WebRTC's VideoFrameBuffer.
class OhosNativeVideoBuffer : public webrtc::VideoFrameBuffer {
public:
    static webrtc::scoped_refptr<OhosNativeVideoBuffer> WrapReaderFrame(
        std::shared_ptr<OhosNativeImageReader::Frame> lease);

    ~OhosNativeVideoBuffer() override;

    Type type() const override { return Type::kNative; }
    int width() const override { return static_cast<int>(descriptor_.width); }
    int height() const override { return static_cast<int>(descriptor_.height); }
    std::string storage_representation() const override { return "cohavora-ohos-nb"; }

    webrtc::scoped_refptr<webrtc::I420BufferInterface> ToI420() override;

    bool ExportDescriptor(lk_native_frame_descriptor* out_desc) const;
    OH_NativeBuffer* native_buffer() const noexcept;

protected:
    explicit OhosNativeVideoBuffer(std::shared_ptr<OhosNativeImageReader::Frame> lease);

private:
    static void ReleaseSharedLease(void* owner, const lk_native_sync_token* sync) noexcept;

    std::shared_ptr<OhosNativeImageReader::Frame> lease_;
    lk_native_frame_descriptor descriptor_{};
    std::mutex mutex_;
    webrtc::scoped_refptr<webrtc::I420BufferInterface> i420_cache_;
};

// Registers LK_NATIVE_FRAME_OHOS_NATIVEBUFFER factory & extractor hooks with livekit::VideoFrame.
void RegisterOhosNativeVideoFrameHooks();

} // namespace livekit::ohos
