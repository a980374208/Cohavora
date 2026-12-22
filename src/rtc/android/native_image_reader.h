// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "render/api/render_native_frame_contract.h"

#include <cstdint>
#include <memory>
#include <mutex>

struct ANativeWindow;
namespace webrtc { class I420BufferInterface; template <class T> class scoped_refptr; }

namespace livekit::android {

// Owns a sync_file fd. -1 means the producing operation is already complete.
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
private:
    int fd_;
};

class NativeImageReader {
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
        // Borrowed by a single owner until Release or destruction. If GPU work
        // has been submitted, return a fence covering every consumer before
        // dropping the lease. A fence-free release requires completed GPU work.
        const lk_native_frame_descriptor& descriptor() const noexcept { return descriptor_; }
        void Release(SyncFd retirement) noexcept;
        // Shared leases collect every consumer's borrowed fence before the last
        // reference returns the image to the producer.
        void AccumulateRetirementFence(const lk_native_sync_token* sync) noexcept;
        webrtc::scoped_refptr<webrtc::I420BufferInterface> CopyToI420() const;
    private:
        friend class NativeImageReader;
        Frame(std::shared_ptr<State> state, void* image, SyncFd ready,
              lk_native_frame_descriptor descriptor) noexcept;
        static void ReleaseDescriptor(void* owner, const lk_native_sync_token* sync) noexcept;
        std::shared_ptr<State> state_;
        void* image_;
        SyncFd ready_;
        std::mutex retirement_mutex_;
        SyncFd retirement_;
        lk_native_frame_descriptor descriptor_;
    };

    static bool Available() noexcept;
    static std::unique_ptr<NativeImageReader> Create(int width, int height,
                                                     lk_native_frame_path path,
                                                     bool cpu_readable = false);
    ~NativeImageReader();
    ANativeWindow* window() const noexcept;
    std::unique_ptr<Frame> AcquireLatest();
    // Prevent further acquisition. Outstanding frames keep the reader alive.
    void Retire() noexcept;
    Stats stats() const noexcept;

private:
    explicit NativeImageReader(std::shared_ptr<State> state) noexcept;
    std::shared_ptr<State> state_;
};

intptr_t CreateCameraNativeSessionFromVideoSourceHandle(
    intptr_t video_source_handle, int width, int height);
ANativeWindow* GetCameraNativeSessionInputWindow(intptr_t session_handle);
void SetCameraNativeSessionPreviewWindow(intptr_t session_handle, ANativeWindow* window);
void SetCameraNativeSessionTransform(
    intptr_t session_handle,
    int sensor_orientation_deg,
    int expected_frame_rotation_deg,
    bool front_camera);
void DestroyCameraNativeSession(intptr_t session_handle);
int GetCameraNativeSessionHeldCount(intptr_t session_handle);

} // namespace livekit::android
