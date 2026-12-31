// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "render/native_preview_mailbox.h"
#include <functional>
#include <utility>

namespace livekit::render {

// One local camera binding, owned/consumed by the UI. Capture only locks weak
// mailbox state and replaces one immutable frame. No Qt or GPU on capture threads.
class LocalVideoRenderInput final {
public:
    LocalVideoRenderInput() = default;
    LocalVideoRenderInput(const LocalVideoRenderInput&) = delete;
    LocalVideoRenderInput& operator=(const LocalVideoRenderInput&) = delete;
    ~LocalVideoRenderInput() { Detach(); }
    void SetReadyCallback(std::function<void()> callback) {
        ready_callback_ = std::move(callback);
        if (state_) state_->SetReadyCallback(ready_callback_);
    }
    void SetTarget(NativePreviewMailbox::Target target) {
        target_ = target;
        if (state_) state_->SetTarget(target);
    }
    void Attach(const std::shared_ptr<VideoSource>& source) {
        if (source && source_.lock() == source && state_) return;
        Detach();
        if (!source) return;
        state_ = std::make_shared<NativePreviewMailbox>(target_);
        state_->SetReadyCallback(ready_callback_);
        source_ = source;
        std::weak_ptr<NativePreviewMailbox> weak = state_;
        subscription_ = source->subscribe([weak](const VideoFrame& frame, const VideoCaptureOptions& options) {
            auto state = weak.lock();
            if (!state) return;
            if (frame.hasNativeBuffer() &&
                frame.videoFrameBuffer()->type() == webrtc::VideoFrameBuffer::Type::kNative) {
                state->Submit([frame, options](NativePreviewMailbox::Target target) {
                    return PrepareNativeCapture(frame, options, target);
                });
            } else {
                // Mutable software inputs must still be copied before capture returns.
                state->StoreReady(VideoRenderFrame::FromCapture(frame, options));
            }
        });
    }
    VideoRenderFrame::Ptr TakeLatest() {
        return state_ ? state_->Take() : nullptr;
    }
    void CommitLatestCapture() {
        if (state_) state_->CommitLatestCapture();
    }
    void Detach() {
        // Invalidating the mailbox precedes disconnect's in-flight barrier.
        auto state = std::move(state_);
        if (state) state->Retire();
        subscription_.reset();
        source_.reset();
    }
private:
    static VideoRenderFrame::Ptr PrepareNativeCapture(const VideoFrame&, const VideoCaptureOptions&,
                                                      NativePreviewMailbox::Target);
    NativePreviewMailbox::Target target_ = NativePreviewMailbox::Target::Cpu;
    std::shared_ptr<NativePreviewMailbox> state_;
    std::weak_ptr<VideoSource> source_;
    std::shared_ptr<VideoSource::Subscription> subscription_;
    std::function<void()> ready_callback_;
};

} // namespace livekit::render
