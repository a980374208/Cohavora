// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "data_track.h"

#include <algorithm>

namespace livekit {

// =========================================================================
// DataTrackSendQueue
// =========================================================================

DataTrackSendQueue::DataTrackSendQueue(size_t capacity)
    : capacity_(std::max<size_t>(1, capacity)),
      ring_(capacity_) {}

std::optional<DataTrackSendQueue::FramePackets> DataTrackSendQueue::Push(FramePackets packets) {
    if (packets.empty()) {
        return std::nullopt;
    }
    std::lock_guard lock(mutex_);
    std::optional<FramePackets> evicted;
    if (count_ >= capacity_) {
        evicted = std::move(ring_[head_]);
        ring_[head_].clear();
        head_ = (head_ + 1) % capacity_;
        --count_;
    }
    const size_t tail = (head_ + count_) % capacity_;
    ring_[tail] = std::move(packets);
    ++count_;
    return evicted;
}

std::optional<DataTrackSendQueue::FramePackets> DataTrackSendQueue::TryPop() {
    std::lock_guard lock(mutex_);
    if (count_ == 0) {
        return std::nullopt;
    }
    FramePackets front = std::move(ring_[head_]);
    ring_[head_].clear();
    head_ = (head_ + 1) % capacity_;
    --count_;
    return front;
}

size_t DataTrackSendQueue::Size() const {
    std::lock_guard lock(mutex_);
    return count_;
}

bool DataTrackSendQueue::Empty() const {
    std::lock_guard lock(mutex_);
    return count_ == 0;
}

void DataTrackSendQueue::Clear() {
    std::lock_guard lock(mutex_);
    for (size_t i = 0; i < count_; ++i) {
        ring_[(head_ + i) % capacity_].clear();
    }
    head_ = 0;
    count_ = 0;
}

// =========================================================================
// LocalDataTrack
// =========================================================================

LocalDataTrack::LocalDataTrack(DataTrackInfo info,
                               TryPushHandler try_push_handler,
                               UnpublishHandler unpublish_handler)
    : pub_handle_(info.pub_handle),
      name_(info.name),
      uses_e2ee_(info.uses_e2ee),
      info_(std::move(info)),
      try_push_handler_(std::move(try_push_handler)),
      unpublish_handler_(std::move(unpublish_handler)) {}

LocalDataTrack::~LocalDataTrack() {
    UnpublishDataTrack();
}

DataTrackInfo LocalDataTrack::info() const {
    std::lock_guard lock(state_mutex_);
    return info_;
}

std::string LocalDataTrack::sid() const {
    std::lock_guard lock(state_mutex_);
    return info_.sid;
}

bool LocalDataTrack::IsPublished() const noexcept {
    return published_.load(std::memory_order_acquire);
}

bool LocalDataTrack::IsRepublishing() const noexcept {
    return republishing_.load(std::memory_order_acquire);
}

void LocalDataTrack::SetRepublishing(bool republishing) noexcept {
    republishing_.store(republishing, std::memory_order_release);
}

void LocalDataTrack::UpdateSidFromReconnect(const std::string& new_sid) {
    std::lock_guard lock(state_mutex_);
    info_.sid = new_sid;
}

void LocalDataTrack::RebindHandlersInternal(TryPushHandler try_push_handler,
                                          UnpublishHandler unpublish_handler) {
    std::lock_guard lock(state_mutex_);
    if (!IsPublished()) {
        return;
    }
    try_push_handler_ = std::move(try_push_handler);
    unpublish_handler_ = std::move(unpublish_handler);
}

void LocalDataTrack::MarkUnpublishedInternal() noexcept {
    published_.store(false, std::memory_order_release);
    std::lock_guard lock(state_mutex_);
    try_push_handler_ = nullptr;
    unpublish_handler_ = nullptr;
}

DataTrackResult<void, LocalDataTrackTryPushError> LocalDataTrack::TryPush(
    const DataTrackFrame& frame) {
    if (!IsPublished()) {
        return DataTrackResult<void, LocalDataTrackTryPushError>::Failure({
            LocalDataTrackTryPushErrorCode::TrackUnpublished,
            "LocalDataTrack is no longer published",
        });
    }
    if (IsRepublishing()) {
        return DataTrackResult<void, LocalDataTrackTryPushError>::Failure({
            LocalDataTrackTryPushErrorCode::QueueFull,
            "LocalDataTrack is republishing during reconnect",
        });
    }
    if (frame.payload.empty()) {
        return DataTrackResult<void, LocalDataTrackTryPushError>::Success();
    }

    TryPushHandler handler;
    {
        std::lock_guard lock(state_mutex_);
        handler = try_push_handler_;
    }
    if (!handler) {
        return DataTrackResult<void, LocalDataTrackTryPushError>::Failure({
            LocalDataTrackTryPushErrorCode::TrackUnpublished,
            "LocalDataTrack is no longer published",
        });
    }
    return handler(frame);
}

DataTrackResult<void, LocalDataTrackTryPushError> LocalDataTrack::TryPush(
    std::vector<uint8_t>&& payload,
    std::optional<uint64_t> user_timestamp) {
    DataTrackFrame frame(std::move(payload), user_timestamp);
    return TryPush(frame);
}

DataTrackResult<void, LocalDataTrackTryPushError> LocalDataTrack::TryPush(
    const uint8_t* data,
    size_t size,
    std::optional<uint64_t> user_timestamp) {
    if (size == 0) {
        DataTrackFrame empty;
        empty.user_timestamp = user_timestamp;
        return TryPush(empty);
    }
    if (!data) {
        return DataTrackResult<void, LocalDataTrackTryPushError>::Failure({
            LocalDataTrackTryPushErrorCode::Internal,
            "LocalDataTrack::TryPush: payload pointer is null",
        });
    }
    DataTrackFrame frame;
    frame.payload.assign(data, data + size);
    frame.user_timestamp = user_timestamp;
    return TryPush(frame);
}

void LocalDataTrack::UnpublishDataTrack() {
    if (!published_.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    UnpublishHandler handler;
    {
        std::lock_guard lock(state_mutex_);
        try_push_handler_ = nullptr;
        handler = std::move(unpublish_handler_);
    }
    if (handler) {
        handler();
    }
}

// =========================================================================
// DataTrackStream
// =========================================================================

DataTrackStream::DataTrackStream(size_t buffer_size, CloseHandler on_close)
    : buffer_size_(std::max<size_t>(1, buffer_size)),
      ring_(buffer_size_),
      on_close_(std::move(on_close)) {}

DataTrackStream::~DataTrackStream() {
    Close();
}

bool DataTrackStream::Read(DataTrackFrame& out) {
    std::unique_lock lock(mutex_);
    cv_.wait(lock, [this]() {
        return closed_ || count_ != 0 || eof_;
    });
    if (closed_) {
        return false;
    }
    if (count_ != 0) {
        out = std::move(ring_[head_]);
        ring_[head_] = {};
        head_ = (head_ + 1) % buffer_size_;
        --count_;
        return true;
    }
    return false;
}

bool DataTrackStream::TryRead(DataTrackFrame& out) {
    std::lock_guard lock(mutex_);
    if (closed_ || count_ == 0) {
        return false;
    }
    out = std::move(ring_[head_]);
    ring_[head_] = {};
    head_ = (head_ + 1) % buffer_size_;
    --count_;
    return true;
}

void DataTrackStream::SetFrameCallback(FrameCallback callback) {
    std::lock_guard lock(mutex_);
    frame_callback_ = std::move(callback);
}

void DataTrackStream::SetEosCallback(EosCallback callback) {
    std::optional<SubscribeDataTrackError> ready_err;
    EosCallback immediate_cb;
    {
        std::lock_guard lock(mutex_);
        if (closed_) {
            return;
        }
        if (eof_) {
            immediate_cb = std::move(callback);
            ready_err = terminal_error_;
            eos_callback_ = nullptr;
        } else {
            eos_callback_ = std::move(callback);
        }
    }
    if (immediate_cb) {
        immediate_cb(std::move(ready_err));
    }
}

std::optional<SubscribeDataTrackError> DataTrackStream::TerminalError() const {
    std::lock_guard lock(mutex_);
    return terminal_error_;
}

bool DataTrackStream::IsClosed() const noexcept {
    std::lock_guard lock(mutex_);
    return closed_;
}

bool DataTrackStream::IsEos() const noexcept {
    std::lock_guard lock(mutex_);
    return eof_;
}

size_t DataTrackStream::BufferedCount() const {
    std::lock_guard lock(mutex_);
    return count_;
}

void DataTrackStream::Close() {
    CloseHandler close_handler;
    {
        std::lock_guard lock(mutex_);
        if (closed_) {
            return;
        }
        closed_ = true;
        if (!eof_) {
            terminal_error_.reset();
        }
        for (size_t i = 0; i < count_; ++i) {
            ring_[(head_ + i) % buffer_size_] = {};
        }
        head_ = 0;
        count_ = 0;
        frame_callback_ = nullptr;
        eos_callback_ = nullptr;
        close_handler = std::move(on_close_);
    }
    cv_.notify_all();
    if (close_handler) {
        close_handler();
    }
}

void DataTrackStream::PushFrame(DataTrackFrame frame) {
    FrameCallback callback;
    DataTrackFrame cb_copy;
    {
        std::unique_lock lock(mutex_);
        if (closed_ || eof_) {
            return;
        }
        callback = frame_callback_;
        if (count_ >= buffer_size_) {
            ring_[head_] = {};
            head_ = (head_ + 1) % buffer_size_;
            --count_;
        }
        const size_t tail = (head_ + count_) % buffer_size_;
        ring_[tail] = std::move(frame);
        ++count_;
        if (callback) {
            cb_copy = ring_[tail];
        }
    }
    cv_.notify_one();
    if (callback) {
        callback(cb_copy);
    }
}

void DataTrackStream::PushEos(std::optional<SubscribeDataTrackError> error) {
    EosCallback eos_cb;
    std::optional<SubscribeDataTrackError> cb_err;
    {
        std::lock_guard lock(mutex_);
        if (closed_ || eof_) {
            return;
        }
        eof_ = true;
        terminal_error_ = std::move(error);
        cb_err = terminal_error_;
        eos_cb = std::move(eos_callback_);
    }
    cv_.notify_all();
    if (eos_cb) {
        eos_cb(std::move(cb_err));
    }
}

void DataTrackStream::SetCloseHandler(CloseHandler on_close) {
    bool already_closed = false;
    {
        std::lock_guard lock(mutex_);
        already_closed = closed_;
        if (!already_closed) {
            on_close_ = std::move(on_close);
        }
    }
    if (already_closed && on_close) {
        on_close();
    }
}

// =========================================================================
// RemoteDataTrack
// =========================================================================

RemoteDataTrack::RemoteDataTrack(DataTrackInfo info,
                                 std::string publisher_identity,
                                 SubscribeAsyncHandler subscribe_async_handler,
                                 SubscribeSyncHandler subscribe_sync_handler,
                                 PipelineOptionsHandler pipeline_options_handler)
    : info_(std::move(info)),
      publisher_identity_(std::move(publisher_identity)),
      subscribe_async_handler_(std::move(subscribe_async_handler)),
      subscribe_sync_handler_(std::move(subscribe_sync_handler)),
      pipeline_options_handler_(std::move(pipeline_options_handler)) {}

void RemoteDataTrack::SetPipelineOptions(const DataTrackPipelineOptions& options) {
    PipelineOptionsHandler handler;
    {
        std::lock_guard lock(handlers_mutex_);
        handler = pipeline_options_handler_;
    }
    if (handler) {
        handler(options);
    }
}

asio::awaitable<DataTrackResult<std::shared_ptr<DataTrackStream>, SubscribeDataTrackError>>
RemoteDataTrack::SubscribeAsync(DataTrackSubscribeOptions options) {
    if (!IsPublished()) {
        co_return DataTrackResult<std::shared_ptr<DataTrackStream>, SubscribeDataTrackError>::Failure({
            SubscribeDataTrackErrorCode::Unpublished,
            "RemoteDataTrack is no longer published",
        });
    }
    SubscribeAsyncHandler handler;
    {
        std::lock_guard lock(handlers_mutex_);
        handler = subscribe_async_handler_;
    }
    if (!handler) {
        co_return DataTrackResult<std::shared_ptr<DataTrackStream>, SubscribeDataTrackError>::Failure({
            SubscribeDataTrackErrorCode::Disconnected,
            "RemoteDataTrack is detached from active session",
        });
    }
    co_return co_await handler(std::move(options));
}

DataTrackResult<std::shared_ptr<DataTrackStream>, SubscribeDataTrackError>
RemoteDataTrack::Subscribe(const DataTrackSubscribeOptions& options) {
    if (!IsPublished()) {
        return DataTrackResult<std::shared_ptr<DataTrackStream>, SubscribeDataTrackError>::Failure({
            SubscribeDataTrackErrorCode::Unpublished,
            "RemoteDataTrack is no longer published",
        });
    }
    SubscribeSyncHandler handler;
    {
        std::lock_guard lock(handlers_mutex_);
        handler = subscribe_sync_handler_;
    }
    if (!handler) {
        return DataTrackResult<std::shared_ptr<DataTrackStream>, SubscribeDataTrackError>::Failure({
            SubscribeDataTrackErrorCode::Disconnected,
            "RemoteDataTrack is detached from active session",
        });
    }
    return handler(options);
}

void RemoteDataTrack::MarkUnpublishedInternal() noexcept {
    published_.store(false, std::memory_order_release);
    std::lock_guard lock(handlers_mutex_);
    subscribe_async_handler_ = nullptr;
    subscribe_sync_handler_ = nullptr;
    pipeline_options_handler_ = nullptr;
}

} // namespace livekit
