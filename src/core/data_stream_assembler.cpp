// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "data_stream_assembler.h"
#include "data_stream.h"

#include <limits>
#include <utility>

namespace livekit {

IncomingDataStreamAssembler::IncomingDataStreamAssembler()
    : IncomingDataStreamAssembler(Limits{}) {}

IncomingDataStreamAssembler::IncomingDataStreamAssembler(Limits limits)
    : IncomingDataStreamAssembler(limits, nullptr) {}

IncomingDataStreamAssembler::IncomingDataStreamAssembler(
    Limits limits, std::shared_ptr<DataStreamReaderBudget> budget)
    : limits_(limits), budget_(std::move(budget)) {}

IncomingDataStreamAssembler::~IncomingDataStreamAssembler() {
    if (budget_ && buffered_bytes_) budget_->ReleaseAssembly(buffered_bytes_);
}

bool IncomingDataStreamAssembler::Begin(
    std::string stream_id,
    std::string topic,
    uint64_t total_length,
    std::string sender_identity,
    std::string sender_sid,
    TimePoint now) {
    if (stream_id.empty() || total_length == 0 ||
        total_length > limits_.max_stream_size ||
        total_length > std::numeric_limits<size_t>::max()) {
        return false;
    }

    std::lock_guard lock(mutex_);
    MaybePurgeExpiredLocked(now);

    if (auto existing = streams_.find(stream_id); existing != streams_.end()) {
        EraseLocked(existing);
    }
    if (streams_.size() >= limits_.max_streams) {
        return false;
    }

    StreamState stream;
    stream.topic = std::move(topic);
    stream.total_length = static_cast<size_t>(total_length);
    stream.sender_identity = std::move(sender_identity);
    stream.sender_sid = std::move(sender_sid);
    stream.last_activity_at = now;
    streams_.emplace(std::move(stream_id), std::move(stream));
    return true;
}

std::optional<AssembledDataStream> IncomingDataStreamAssembler::AddChunk(
    const std::string& stream_id,
    uint64_t chunk_index,
    std::span<const uint8_t> content,
    TimePoint now) {
    std::lock_guard lock(mutex_);
    MaybePurgeExpiredLocked(now);

    auto it = streams_.find(stream_id);
    if (it == streams_.end()) {
        return std::nullopt;
    }

    auto& stream = it->second;
    if (now - stream.last_activity_at >= limits_.stream_ttl) {
        EraseLocked(it);
        return std::nullopt;
    }
    if (stream.chunks.contains(chunk_index)) {
        return std::nullopt;
    }
    if (chunk_index >= limits_.max_chunks_per_stream ||
        stream.chunks.size() >= limits_.max_chunks_per_stream ||
        content.size() > stream.total_length - stream.received_bytes ||
        content.size() > limits_.max_buffered_bytes - buffered_bytes_) {
        EraseLocked(it);
        return std::nullopt;
    }

    if (budget_ && !budget_->TryReserveAssembly(content.size())) {
        EraseLocked(it);
        return std::nullopt;
    }
    try {
        stream.chunks.emplace(
            chunk_index,
            std::vector<uint8_t>(content.begin(), content.end()));
    } catch (...) {
        if (budget_) budget_->ReleaseAssembly(content.size());
        throw;
    }
    stream.received_bytes += content.size();
    buffered_bytes_ += content.size();
    stream.last_activity_at = now;

    if (!IsCompleteLocked(stream)) {
        if (stream.received_bytes == stream.total_length) {
            EraseLocked(it);
        }
        return std::nullopt;
    }
    return AssembleAndEraseLocked(it);
}

std::optional<AssembledDataStream> IncomingDataStreamAssembler::Finish(
    const std::string& stream_id,
    TimePoint now) {
    std::lock_guard lock(mutex_);
    MaybePurgeExpiredLocked(now);

    auto it = streams_.find(stream_id);
    if (it == streams_.end()) {
        return std::nullopt;
    }
    if (!IsCompleteLocked(it->second)) {
        EraseLocked(it);
        return std::nullopt;
    }
    return AssembleAndEraseLocked(it);
}

size_t IncomingDataStreamAssembler::PurgeExpired(TimePoint now) {
    std::lock_guard lock(mutex_);
    return PurgeExpiredLocked(now);
}

bool IncomingDataStreamAssembler::Contains(
    const std::string& stream_id) const {
    std::lock_guard lock(mutex_);
    return streams_.contains(stream_id);
}

bool IncomingDataStreamAssembler::Discard(const std::string& stream_id) {
    std::lock_guard lock(mutex_);
    auto it = streams_.find(stream_id);
    if (it == streams_.end()) return false;
    EraseLocked(it);
    return true;
}

size_t IncomingDataStreamAssembler::active_streams() const {
    std::lock_guard lock(mutex_);
    return streams_.size();
}

size_t IncomingDataStreamAssembler::buffered_bytes() const {
    std::lock_guard lock(mutex_);
    return buffered_bytes_;
}

void IncomingDataStreamAssembler::MaybePurgeExpiredLocked(TimePoint now) {
    if (next_cleanup_ == TimePoint{} || now >= next_cleanup_) {
        PurgeExpiredLocked(now);
    }
}

size_t IncomingDataStreamAssembler::PurgeExpiredLocked(TimePoint now) {
    size_t removed = 0;
    for (auto it = streams_.begin(); it != streams_.end();) {
        if (now - it->second.last_activity_at >= limits_.stream_ttl) {
            auto expired = it++;
            EraseLocked(expired);
            ++removed;
        } else {
            ++it;
        }
    }
    next_cleanup_ = now + limits_.cleanup_interval;
    return removed;
}

bool IncomingDataStreamAssembler::IsCompleteLocked(const StreamState& stream) const {
    if (stream.received_bytes != stream.total_length || stream.chunks.empty()) {
        return false;
    }

    uint64_t expected_index = 0;
    for (const auto& [index, chunk] : stream.chunks) {
        if (index != expected_index) {
            return false;
        }
        ++expected_index;
    }
    return true;
}

std::optional<AssembledDataStream>
IncomingDataStreamAssembler::AssembleAndEraseLocked(StreamMap::iterator it) {
    AssembledDataStream result;
    result.payload.reserve(it->second.total_length);
    for (auto& [index, chunk] : it->second.chunks) {
        result.payload.insert(result.payload.end(), chunk.begin(), chunk.end());
    }
    result.topic = std::move(it->second.topic);
    result.sender_identity = std::move(it->second.sender_identity);
    result.sender_sid = std::move(it->second.sender_sid);
    EraseLocked(it);
    return result;
}

void IncomingDataStreamAssembler::EraseLocked(StreamMap::iterator it) {
    const auto bytes = it->second.received_bytes;
    streams_.erase(it);
    buffered_bytes_ -= bytes;
    if (budget_) budget_->ReleaseAssembly(bytes);
}

} // namespace livekit
