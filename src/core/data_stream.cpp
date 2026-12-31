// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "data_stream.h"
#include "operation.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <exception>
#include <limits>
#include <random>
#include <stdexcept>
#include <sstream>
#include <string_view>
#include <iomanip>

namespace livekit {

namespace {

std::string GenerateStreamId(const std::string& prefix = "st_") {
    static thread_local std::mt19937_64 rng(std::random_device{}());
    std::uniform_int_distribution<uint64_t> dist;
    uint64_t val = dist(rng);
    std::ostringstream oss;
    oss << prefix << std::hex << std::setfill('0') << std::setw(16) << val;
    return oss.str();
}

int64_t CurrentTimestampMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

proto::DataStream::Header MakeTextContentHeader(const std::string& reply_to_id) {
    proto::DataStream::Header header;
    auto* text = header.mutable_text_header();
    text->set_operation_type(proto::DataStream::OperationType::DataStream_OperationType_CREATE);
    if (!reply_to_id.empty()) {
        text->set_reply_to_stream_id(reply_to_id);
    }
    return header;
}

proto::DataStream::Header MakeByteContentHeader(const std::string& name) {
    proto::DataStream::Header header;
    auto* bytes = header.mutable_byte_header();
    if (!name.empty()) {
        bytes->set_name(name);
    }
    return header;
}

bool IsUtf8Continuation(unsigned char byte) {
    return (byte & 0xc0) == 0x80;
}

bool IsValidUtf8(std::string_view text) {
    size_t offset = 0;
    while (offset < text.size()) {
        const auto first = static_cast<unsigned char>(text[offset]);
        if (first <= 0x7f) {
            ++offset;
            continue;
        }

        size_t length = 0;
        unsigned char second_min = 0x80;
        unsigned char second_max = 0xbf;
        if (first >= 0xc2 && first <= 0xdf) {
            length = 2;
        } else if (first >= 0xe0 && first <= 0xef) {
            length = 3;
            if (first == 0xe0) second_min = 0xa0;
            if (first == 0xed) second_max = 0x9f;
        } else if (first >= 0xf0 && first <= 0xf4) {
            length = 4;
            if (first == 0xf0) second_min = 0x90;
            if (first == 0xf4) second_max = 0x8f;
        } else {
            return false;
        }

        if (length > text.size() - offset) return false;
        const auto second = static_cast<unsigned char>(text[offset + 1]);
        if (second < second_min || second > second_max) return false;
        for (size_t index = 2; index < length; ++index) {
            if (!IsUtf8Continuation(
                    static_cast<unsigned char>(text[offset + index]))) {
                return false;
            }
        }
        offset += length;
    }
    return true;
}

size_t Utf8AwareChunkSize(std::string_view text, size_t offset) {
    size_t size = std::min(text.size() - offset, kStreamChunkSize);
    if (offset + size == text.size()) return size;

    size_t boundary = offset + size;
    while (boundary > offset && IsUtf8Continuation(
                                    static_cast<unsigned char>(text[boundary]))) {
        --boundary;
    }
    return boundary == offset ? size : boundary - offset;
}

} // namespace

// =========================================================================
// Reader Budget Implementation
// =========================================================================

DataStreamReaderBudget::DataStreamReaderBudget()
    : DataStreamReaderBudget(Limits{}) {}

DataStreamReaderBudget::DataStreamReaderBudget(Limits limits)
    : limits_(limits) {}

bool DataStreamReaderBudget::TryAcquireReader() {
    std::lock_guard lock(mutex_);
    if (active_readers_ >= limits_.max_active_readers) return false;
    ++active_readers_;
    return true;
}

void DataStreamReaderBudget::ReleaseReader() {
    std::lock_guard lock(mutex_);
    if (active_readers_ > 0) --active_readers_;
}

bool DataStreamReaderBudget::TryReserveLocked(size_t &pool, size_t bytes) {
    if (bytes > limits_.max_buffered_bytes - buffered_bytes_ - assembly_bytes_) return false;
    pool += bytes;
    return true;
}

bool DataStreamReaderBudget::TryReserveBuffered(size_t bytes) {
    std::lock_guard lock(mutex_);
    return TryReserveLocked(buffered_bytes_, bytes);
}

bool DataStreamReaderBudget::TryReserveAssembly(size_t bytes) {
    std::lock_guard lock(mutex_);
    return TryReserveLocked(assembly_bytes_, bytes);
}

void DataStreamReaderBudget::ReleaseAssembly(size_t bytes) {
    std::lock_guard lock(mutex_);
    assembly_bytes_ -= std::min(bytes, assembly_bytes_);
}

size_t DataStreamReaderBudget::retained_bytes() const {
    std::lock_guard lock(mutex_);
    return buffered_bytes_ + assembly_bytes_;
}

void DataStreamReaderBudget::ReleaseBuffered(size_t bytes) {
    std::lock_guard lock(mutex_);
    buffered_bytes_ = bytes <= buffered_bytes_ ? buffered_bytes_ - bytes : 0;
}

size_t DataStreamReaderBudget::active_readers() const {
    std::lock_guard lock(mutex_);
    return active_readers_;
}

size_t DataStreamReaderBudget::buffered_bytes() const {
    std::lock_guard lock(mutex_);
    return buffered_bytes_;
}

// =========================================================================
// TextStreamReader Implementation
// =========================================================================

TextStreamReader::TextStreamReader(TextStreamInfo info)
    : TextStreamReader(
          std::move(info), std::make_shared<DataStreamReaderBudget>()) {}

TextStreamReader::TextStreamReader(
    TextStreamInfo info,
    std::shared_ptr<DataStreamReaderBudget> budget)
    : info_(std::move(info)),
      budget_(budget ? std::move(budget)
                     : std::make_shared<DataStreamReaderBudget>()) {
    admitted_ = budget_->TryAcquireReader();
    active_registered_ = admitted_;
    if (!admitted_) {
        closed_ = true;
        failed_ = true;
        close_reason_ = kDataStreamActiveReaderLimitExceeded;
    }
}

TextStreamReader::~TextStreamReader() {
    std::lock_guard lock(mutex_);
    closed_ = true;
    ReleaseActiveLocked();
    budget_->ReleaseBuffered(buffered_bytes_);
    buffered_bytes_ = 0;
    queued_chunks_ = 0;
    queue_.clear();
    cv_.notify_all();
}

bool TextStreamReader::ReadNext(std::string& out) {
    std::unique_lock lock(mutex_);
    cv_.wait(lock, [this]() {
        return !queue_.empty() || closed_;
    });

    if (!queue_.empty()) {
        const auto bytes = queue_.front().size();
        out = std::move(queue_.front());
        queue_.pop_front();
        buffered_bytes_ -= bytes;
        --queued_chunks_;
        budget_->ReleaseBuffered(bytes);
        return true;
    }

    return false;
}

std::string TextStreamReader::ReadAll() {
    std::string result;
    size_t accounted_result_bytes = 0;
    while (true) {
        std::string chunk;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this]() {
                return !queue_.empty() || closed_;
            });
            if (queue_.empty()) break;
            chunk = std::move(queue_.front());
            queue_.pop_front();
            buffered_bytes_ -= chunk.size();
            --queued_chunks_;
        }

        const auto limit = budget_->limits().max_read_all_bytes;
        if (chunk.size() > limit - std::min(result.size(), limit)) {
            MarkReadAllLimitExceeded();
            budget_->ReleaseBuffered(accounted_result_bytes + chunk.size());
            throw std::length_error(kDataStreamReadAllLimitExceeded);
        }
        try {
            result.append(chunk);
        } catch (...) {
            OnStreamError("data stream allocation failed");
            budget_->ReleaseBuffered(accounted_result_bytes + chunk.size());
            throw;
        }
        accounted_result_bytes += chunk.size();
    }
    bool failed = false;
    std::string failure_reason;
    {
        std::lock_guard lock(mutex_);
        failed = failed_;
        failure_reason = close_reason_;
    }
    budget_->ReleaseBuffered(accounted_result_bytes);
    if (failed) throw std::runtime_error(failure_reason);
    return result;
}

bool TextStreamReader::HasAvailableChunk() const {
    std::lock_guard lock(mutex_);
    return !queue_.empty();
}

size_t TextStreamReader::buffered_bytes() const {
    std::lock_guard lock(mutex_);
    return buffered_bytes_;
}

bool TextStreamReader::is_closed() const {
    std::lock_guard lock(mutex_);
    return closed_;
}

bool TextStreamReader::is_failed() const {
    std::lock_guard lock(mutex_);
    return failed_;
}

std::string TextStreamReader::close_reason() const {
    std::lock_guard lock(mutex_);
    return close_reason_;
}

void TextStreamReader::OnChunkUpdate(const std::string& text) {
    (void)TryOnChunkUpdate(text);
}

bool TextStreamReader::TryOnChunkUpdate(const std::string& text) {
    std::lock_guard lock(mutex_);
    return TryOnChunkUpdateLocked(next_chunk_index_, text);
}

bool TextStreamReader::TryOnChunkUpdate(uint64_t chunk_index,
                                        const std::string& text) {
    std::lock_guard lock(mutex_);
    return TryOnChunkUpdateLocked(chunk_index, text);
}

bool TextStreamReader::TryOnChunkUpdateLocked(
    uint64_t chunk_index,
    const std::string& text) {
    if (closed_) return false;
    if (chunk_index != next_chunk_index_) {
        FailLocked(kDataStreamChunkSequenceMismatch);
        return false;
    }
    if (!IsValidUtf8(text)) {
        FailLocked(kDataStreamInvalidUtf8);
        return false;
    }
    if (text.empty()) {
        ++next_chunk_index_;
        return true;
    }

    const auto& limits = budget_->limits();
    if (text.size() > std::numeric_limits<size_t>::max() - received_bytes_ ||
        (info_.total_length.has_value() &&
         (received_bytes_ > *info_.total_length ||
          text.size() > *info_.total_length - received_bytes_))) {
        FailLocked(kDataStreamDeclaredLengthExceeded);
        return false;
    }
    if (queued_chunks_ >= limits.max_queued_chunks_per_reader) {
        FailLocked(kDataStreamChunkLimitExceeded);
        return false;
    }
    if (text.size() > limits.max_buffered_bytes_per_reader -
                          std::min(buffered_bytes_,
                                   limits.max_buffered_bytes_per_reader) ||
        !budget_->TryReserveBuffered(text.size())) {
        FailLocked(kDataStreamBufferLimitExceeded);
        return false;
    }
    try {
        queue_.push_back(text);
    } catch (...) {
        budget_->ReleaseBuffered(text.size());
        FailLocked("data stream allocation failed");
        return false;
    }
    buffered_bytes_ += text.size();
    received_bytes_ += text.size();
    ++queued_chunks_;
    ++next_chunk_index_;
    cv_.notify_one();
    return true;
}

void TextStreamReader::OnStreamClose(const std::string& reason, const std::map<std::string, std::string>& trailer_attrs) {
    std::lock_guard lock(mutex_);
    if (closed_) return;
    for (const auto& [k, v] : trailer_attrs) {
        info_.attributes[k] = v;
    }
    if (info_.total_length.has_value() &&
        received_bytes_ != *info_.total_length) {
        FailLocked(kDataStreamLengthMismatch);
        return;
    }
    if (!reason.empty()) {
        FailLocked(reason);
        return;
    }
    closed_ = true;
    close_reason_.clear();
    ReleaseActiveLocked();
    cv_.notify_all();
}

void TextStreamReader::OnStreamError(const std::string& reason) {
    std::lock_guard lock(mutex_);
    FailLocked(reason);
}

void TextStreamReader::ReleaseActiveLocked() {
    if (!active_registered_) return;
    active_registered_ = false;
    budget_->ReleaseReader();
}

void TextStreamReader::FailLocked(const std::string& reason) {
    if (closed_) return;
    closed_ = true;
    failed_ = true;
    close_reason_ = reason;
    ReleaseActiveLocked();
    cv_.notify_all();
}

void TextStreamReader::MarkReadAllLimitExceeded() {
    std::lock_guard lock(mutex_);
    if (failed_) return;
    closed_ = true;
    failed_ = true;
    close_reason_ = kDataStreamReadAllLimitExceeded;
    ReleaseActiveLocked();
    cv_.notify_all();
}

// =========================================================================
// ByteStreamReader Implementation
// =========================================================================

ByteStreamReader::ByteStreamReader(ByteStreamInfo info)
    : ByteStreamReader(
          std::move(info), std::make_shared<DataStreamReaderBudget>()) {}

ByteStreamReader::ByteStreamReader(
    ByteStreamInfo info,
    std::shared_ptr<DataStreamReaderBudget> budget)
    : info_(std::move(info)),
      budget_(budget ? std::move(budget)
                     : std::make_shared<DataStreamReaderBudget>()) {
    admitted_ = budget_->TryAcquireReader();
    active_registered_ = admitted_;
    if (!admitted_) {
        closed_ = true;
        failed_ = true;
        close_reason_ = kDataStreamActiveReaderLimitExceeded;
    }
}

ByteStreamReader::~ByteStreamReader() {
    std::lock_guard lock(mutex_);
    closed_ = true;
    ReleaseActiveLocked();
    budget_->ReleaseBuffered(buffered_bytes_);
    buffered_bytes_ = 0;
    queued_chunks_ = 0;
    queue_.clear();
    cv_.notify_all();
}

bool ByteStreamReader::ReadNext(std::vector<uint8_t>& out) {
    std::unique_lock lock(mutex_);
    cv_.wait(lock, [this]() {
        return !queue_.empty() || closed_;
    });

    if (!queue_.empty()) {
        const auto bytes = queue_.front().size();
        out = std::move(queue_.front());
        queue_.pop_front();
        buffered_bytes_ -= bytes;
        --queued_chunks_;
        budget_->ReleaseBuffered(bytes);
        return true;
    }

    return false;
}

std::vector<uint8_t> ByteStreamReader::ReadAll() {
    std::vector<uint8_t> result;
    size_t accounted_result_bytes = 0;
    while (true) {
        std::vector<uint8_t> chunk;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this]() {
                return !queue_.empty() || closed_;
            });
            if (queue_.empty()) break;
            chunk = std::move(queue_.front());
            queue_.pop_front();
            buffered_bytes_ -= chunk.size();
            --queued_chunks_;
        }

        const auto limit = budget_->limits().max_read_all_bytes;
        if (chunk.size() > limit - std::min(result.size(), limit)) {
            MarkReadAllLimitExceeded();
            budget_->ReleaseBuffered(accounted_result_bytes + chunk.size());
            throw std::length_error(kDataStreamReadAllLimitExceeded);
        }
        try {
            result.insert(result.end(), chunk.begin(), chunk.end());
        } catch (...) {
            OnStreamError("data stream allocation failed");
            budget_->ReleaseBuffered(accounted_result_bytes + chunk.size());
            throw;
        }
        accounted_result_bytes += chunk.size();
    }
    bool failed = false;
    std::string failure_reason;
    {
        std::lock_guard lock(mutex_);
        failed = failed_;
        failure_reason = close_reason_;
    }
    budget_->ReleaseBuffered(accounted_result_bytes);
    if (failed) throw std::runtime_error(failure_reason);
    return result;
}

bool ByteStreamReader::HasAvailableChunk() const {
    std::lock_guard lock(mutex_);
    return !queue_.empty();
}

size_t ByteStreamReader::buffered_bytes() const {
    std::lock_guard lock(mutex_);
    return buffered_bytes_;
}

size_t ByteStreamReader::received_bytes() const {
    std::lock_guard lock(mutex_);
    return received_bytes_;
}

bool ByteStreamReader::is_closed() const {
    std::lock_guard lock(mutex_);
    return closed_;
}

bool ByteStreamReader::is_failed() const {
    std::lock_guard lock(mutex_);
    return failed_;
}

std::string ByteStreamReader::close_reason() const {
    std::lock_guard lock(mutex_);
    return close_reason_;
}

void ByteStreamReader::OnChunkUpdate(const uint8_t* data, size_t size) {
    (void)TryOnChunkUpdate(data, size);
}

bool ByteStreamReader::TryOnChunkUpdate(const uint8_t* data, size_t size) {
    std::lock_guard lock(mutex_);
    return TryOnChunkUpdateLocked(next_chunk_index_, data, size);
}

bool ByteStreamReader::TryOnChunkUpdate(uint64_t chunk_index,
                                        const uint8_t* data,
                                        size_t size) {
    std::lock_guard lock(mutex_);
    return TryOnChunkUpdateLocked(chunk_index, data, size);
}

bool ByteStreamReader::TryOnChunkUpdateLocked(
    uint64_t chunk_index,
    const uint8_t* data,
    size_t size) {
    if (closed_) return false;
    if (chunk_index != next_chunk_index_) {
        FailLocked(kDataStreamChunkSequenceMismatch);
        return false;
    }
    if (!data || size == 0) {
        ++next_chunk_index_;
        return true;
    }

    const auto& limits = budget_->limits();
    if (size > std::numeric_limits<size_t>::max() - received_bytes_ ||
        (info_.total_length.has_value() &&
         (received_bytes_ > *info_.total_length ||
          size > *info_.total_length - received_bytes_))) {
        FailLocked(kDataStreamDeclaredLengthExceeded);
        return false;
    }
    if (queued_chunks_ >= limits.max_queued_chunks_per_reader) {
        FailLocked(kDataStreamChunkLimitExceeded);
        return false;
    }
    if (size > limits.max_buffered_bytes_per_reader -
                   std::min(buffered_bytes_,
                            limits.max_buffered_bytes_per_reader) ||
        !budget_->TryReserveBuffered(size)) {
        FailLocked(kDataStreamBufferLimitExceeded);
        return false;
    }
    try {
        queue_.emplace_back(data, data + size);
    } catch (...) {
        budget_->ReleaseBuffered(size);
        FailLocked("data stream allocation failed");
        return false;
    }
    buffered_bytes_ += size;
    received_bytes_ += size;
    ++queued_chunks_;
    ++next_chunk_index_;
    cv_.notify_one();
    return true;
}

void ByteStreamReader::OnStreamClose(const std::string& reason, const std::map<std::string, std::string>& trailer_attrs) {
    std::lock_guard lock(mutex_);
    if (closed_) return;
    for (const auto& [k, v] : trailer_attrs) {
        info_.attributes[k] = v;
    }
    if (info_.total_length.has_value() &&
        received_bytes_ != *info_.total_length) {
        FailLocked(kDataStreamLengthMismatch);
        return;
    }
    if (!reason.empty()) {
        FailLocked(reason);
        return;
    }
    closed_ = true;
    close_reason_.clear();
    ReleaseActiveLocked();
    cv_.notify_all();
}

void ByteStreamReader::OnStreamError(const std::string& reason) {
    std::lock_guard lock(mutex_);
    FailLocked(reason);
}

void ByteStreamReader::ReleaseActiveLocked() {
    if (!active_registered_) return;
    active_registered_ = false;
    budget_->ReleaseReader();
}

void ByteStreamReader::FailLocked(const std::string& reason) {
    if (closed_) return;
    closed_ = true;
    failed_ = true;
    close_reason_ = reason;
    ReleaseActiveLocked();
    cv_.notify_all();
}

void ByteStreamReader::MarkReadAllLimitExceeded() {
    std::lock_guard lock(mutex_);
    if (failed_) return;
    closed_ = true;
    failed_ = true;
    close_reason_ = kDataStreamReadAllLimitExceeded;
    ReleaseActiveLocked();
    cv_.notify_all();
}

// =========================================================================
// BaseStreamWriter Implementation
// =========================================================================

BaseStreamWriter::BaseStreamWriter(StreamPacketPublisher publisher,
                                   std::string topic,
                                   std::map<std::string, std::string> attributes,
                                   std::string stream_id,
                                   std::optional<std::size_t> total_size,
                                   std::string mime_type,
                                   std::vector<std::string> destination_identities,
                                   std::string sender_identity,
                                   proto::DataStream::Header content_header)
    : publisher_(std::move(publisher)),
      stream_id_(stream_id.empty() ? GenerateStreamId() : std::move(stream_id)),
      mime_type_(std::move(mime_type)),
      topic_(std::move(topic)),
      timestamp_ms_(CurrentTimestampMs()),
      total_size_(total_size),
      attributes_(std::move(attributes)),
      destination_identities_(std::move(destination_identities)),
      sender_identity_(std::move(sender_identity)),
      header_(std::move(content_header)) {
    header_.set_stream_id(stream_id_);
    header_.set_timestamp(timestamp_ms_);
    header_.set_topic(topic_);
    header_.set_mime_type(mime_type_);
    if (total_size_.has_value()) {
        header_.set_total_length(static_cast<uint64_t>(total_size_.value()));
    }
    for (const auto& [key, value] : attributes_) {
        (*header_.mutable_attributes())[key] = value;
    }
}

BaseStreamWriter::~BaseStreamWriter() noexcept {
    if (state_.load(std::memory_order_acquire) != State::Open) return;
    try {
        Close();
    } catch (const std::exception&) {
        // Destruction cannot return an error. Explicit Write/Close/Cancel keep
        // propagating it; this diagnostic must not allocate or throw instead.
        std::fputs("Stream writer finalization failed during destruction (exception).\n", stderr);
        std::fflush(stderr);
    } catch (...) {
        std::fputs("Stream writer finalization failed during destruction (unknown exception).\n", stderr);
        std::fflush(stderr);
    }
}

void BaseStreamWriter::EnsureOpenOrRethrowLocked() {
    if (state_.load(std::memory_order_relaxed) != State::Failed) return;
    std::rethrow_exception(first_failure_);
}

[[noreturn]] void BaseStreamWriter::FailLocked(std::exception_ptr error) {
    if (state_.load(std::memory_order_relaxed) != State::Failed) {
        first_failure_ = std::move(error);
        state_.store(State::Failed, std::memory_order_release);
    }
    std::rethrow_exception(first_failure_);
}

void BaseStreamWriter::PublishPacket(const proto::DataPacket& packet,
                                     const char* stage) {
    if (!publisher_) {
        FailLocked(std::make_exception_ptr(OperationError(
            OperationKind::SendData,
            OperationErrorCode::DataChannelUnavailable,
            stage,
            "stream publisher is unavailable")));
    }

    bool accepted = false;
    try {
        proto::DataPacket routed_packet = packet;
        for (const auto& identity : destination_identities_) {
            routed_packet.add_destination_identities(identity);
        }
        accepted = publisher_(routed_packet, true);
    } catch (...) {
        FailLocked(std::current_exception());
    }
    if (!accepted) {
        FailLocked(std::make_exception_ptr(OperationError(
            OperationKind::SendData,
            OperationErrorCode::DataChannelRejected,
            stage,
            "stream packet was rejected")));
    }
}

void BaseStreamWriter::EnsureHeaderSent() {
    if (header_sent_) return;

    proto::DataPacket packet;
    *packet.mutable_stream_header() = header_;

    PublishPacket(packet, "header");
    header_sent_ = true;
}

void BaseStreamWriter::SendChunk(const uint8_t* data, size_t size) {
    EnsureHeaderSent();

    proto::DataPacket packet;
    auto* chunk = packet.mutable_stream_chunk();
    chunk->set_stream_id(stream_id_);
    chunk->set_chunk_index(next_chunk_index_);
    if (data && size > 0) {
        chunk->set_content(data, size);
    }

    PublishPacket(packet, "chunk");
    ++next_chunk_index_;
}

void BaseStreamWriter::SendTrailer(const std::string& reason, const std::map<std::string, std::string>& attributes) {
    EnsureHeaderSent();

    proto::DataPacket packet;
    auto* trailer = packet.mutable_stream_trailer();
    trailer->set_stream_id(stream_id_);
    if (!reason.empty()) {
        trailer->set_reason(reason);
    }
    for (const auto& [k, v] : attributes) {
        (*trailer->mutable_attributes())[k] = v;
    }

    PublishPacket(packet, "trailer");
}

void BaseStreamWriter::Close(const std::string& reason, const std::map<std::string, std::string>& attributes) {
    std::lock_guard lock(write_mutex_);
    EnsureOpenOrRethrowLocked();
    if (state_.load(std::memory_order_relaxed) == State::Closed) return;
    SendTrailer(reason, attributes);
    state_.store(State::Closed, std::memory_order_release);
}

void BaseStreamWriter::Cancel(const std::string& reason) {
    Close(reason.empty() ? "cancelled" : reason);
}

// =========================================================================
// TextStreamWriter Implementation
// =========================================================================

TextStreamWriter::TextStreamWriter(StreamPacketPublisher publisher,
                                   std::string topic,
                                   std::map<std::string, std::string> attributes,
                                   std::string stream_id,
                                   std::optional<std::size_t> total_size,
                                   std::string reply_to_id,
                                   std::vector<std::string> destination_identities,
                                   std::string sender_identity)
    : BaseStreamWriter(std::move(publisher), std::move(topic), std::move(attributes),
                       std::move(stream_id), total_size, "text/plain",
                       std::move(destination_identities), std::move(sender_identity),
                       MakeTextContentHeader(reply_to_id)) {
    info_.stream_id = stream_id_;
    info_.topic = topic_;
    info_.mime_type = mime_type_;
    info_.timestamp = timestamp_ms_;
    info_.total_length = total_size_;
    info_.attributes = attributes_;
    info_.reply_to_stream_id = std::move(reply_to_id);
    info_.sender_identity = sender_identity_;
}

void TextStreamWriter::Write(const std::string& text) {
    std::lock_guard lock(write_mutex_);
    EnsureOpenOrRethrowLocked();
    if (state_.load(std::memory_order_relaxed) == State::Closed || text.empty()) return;

    size_t offset = 0;
    const size_t len = text.size();
    while (offset < len) {
        const size_t chunk_size = Utf8AwareChunkSize(text, offset);
        SendChunk(reinterpret_cast<const uint8_t*>(text.data() + offset), chunk_size);
        offset += chunk_size;
    }
}

// =========================================================================
// ByteStreamWriter Implementation
// =========================================================================

ByteStreamWriter::ByteStreamWriter(StreamPacketPublisher publisher,
                                   std::string name,
                                   std::string topic,
                                   std::map<std::string, std::string> attributes,
                                   std::string stream_id,
                                   std::optional<std::size_t> total_size,
                                   std::string mime_type,
                                   std::vector<std::string> destination_identities,
                                   std::string sender_identity)
    : BaseStreamWriter(std::move(publisher), std::move(topic), std::move(attributes),
                       std::move(stream_id), total_size, std::move(mime_type),
                       std::move(destination_identities), std::move(sender_identity),
                       MakeByteContentHeader(name)) {
    info_.stream_id = stream_id_;
    info_.name = std::move(name);
    info_.topic = topic_;
    info_.mime_type = mime_type_;
    info_.timestamp = timestamp_ms_;
    info_.total_length = total_size_;
    info_.attributes = attributes_;
    info_.sender_identity = sender_identity_;
}

void ByteStreamWriter::Write(const std::vector<uint8_t>& data) {
    Write(data.data(), data.size());
}

void ByteStreamWriter::Write(const uint8_t* data, size_t size) {
    std::lock_guard lock(write_mutex_);
    EnsureOpenOrRethrowLocked();
    if (state_.load(std::memory_order_relaxed) == State::Closed || !data || size == 0) return;

    size_t offset = 0;
    while (offset < size) {
        const size_t chunk_size = std::min(size - offset, kStreamChunkSize);
        SendChunk(data + offset, chunk_size);
        offset += chunk_size;
    }
}

} // namespace livekit
