// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/chat_attachment_core.h"

#include <nlohmann/json.hpp>
#include <openssl/sha.h>

#include <algorithm>
#include <cctype>
#include <tuple>
#include <utility>

namespace cohavora::chat {
namespace {
using Json = nlohmann::json;

constexpr char kBase64Alphabet[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int decodeBase64Char(unsigned char ch) noexcept {
    if (ch >= 'A' && ch <= 'Z') return ch - 'A';
    if (ch >= 'a' && ch <= 'z') return ch - 'a' + 26;
    if (ch >= '0' && ch <= '9') return ch - '0' + 52;
    if (ch == '+') return 62;
    if (ch == '/') return 63;
    return -1;
}

std::string jsonString(const Json &obj, const char *key) {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_string()) return {};
    return it->get<std::string>();
}

std::int64_t jsonInt64(const Json &obj, const char *key, std::int64_t fallback = 0) {
    const auto it = obj.find(key);
    if (it == obj.end()) return fallback;
    if (it->is_number_integer()) return it->get<std::int64_t>();
    if (it->is_number_unsigned()) {
        const auto u = it->get<std::uint64_t>();
        return u <= static_cast<std::uint64_t>(INT64_MAX) ? static_cast<std::int64_t>(u) : fallback;
    }
    if (it->is_number_float()) {
        const double d = it->get<double>();
        if (d >= 0.0 && d <= static_cast<double>(INT64_MAX)) {
            return static_cast<std::int64_t>(d);
        }
    }
    return fallback;
}

std::int32_t jsonInt32(const Json &obj, const char *key, std::int32_t fallback = 0) {
    const std::int64_t v = jsonInt64(obj, key, fallback);
    if (v < INT32_MIN || v > INT32_MAX) return fallback;
    return static_cast<std::int32_t>(v);
}

bool jsonBool(const Json &obj, const char *key, bool fallback = false) {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_boolean()) return fallback;
    return it->get<bool>();
}

std::string trimAscii(std::string_view input) {
    std::size_t start = 0;
    std::size_t end = input.size();
    while (start < end && std::isspace(static_cast<unsigned char>(input[start]))) ++start;
    while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1]))) --end;
    return std::string(input.substr(start, end - start));
}

} // namespace

Sha256Digest ComputeSha256Bytes(const std::uint8_t *data, std::size_t size) noexcept {
    Sha256Digest digest{};
    if (size == 0) {
        const unsigned char empty_byte = 0;
        SHA256(&empty_byte, 0, digest.data());
        return digest;
    }
    if (data != nullptr) {
        SHA256(data, size, digest.data());
    }
    return digest;
}

std::string FormatSha256HexLower(const Sha256Digest &digest) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.resize(digest.size() * 2);
    for (std::size_t i = 0; i < digest.size(); ++i) {
        out[i * 2] = kHex[(digest[i] >> 4) & 0x0f];
        out[i * 2 + 1] = kHex[digest[i] & 0x0f];
    }
    return out;
}

bool ParseSha256HexStrict(std::string_view hex, Sha256Digest &out) noexcept {
    if (hex.size() != out.size() * 2) return false;
    auto nibble = [](char ch) -> int {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < out.size(); ++i) {
        const int hi = nibble(hex[i * 2]);
        const int lo = nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = static_cast<std::uint8_t>((hi << 4) | lo);
    }
    return true;
}

std::string EncodeBase64(const std::uint8_t *data, std::size_t size) {
    if (size == 0 || data == nullptr) return {};
    std::string out;
    out.reserve(((size + 2) / 3) * 4);
    for (std::size_t i = 0; i < size; i += 3) {
        const std::uint32_t b0 = data[i];
        const bool has1 = (i + 1) < size;
        const bool has2 = (i + 2) < size;
        const std::uint32_t b1 = has1 ? data[i + 1] : 0u;
        const std::uint32_t b2 = has2 ? data[i + 2] : 0u;
        const std::uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kBase64Alphabet[(triple >> 18) & 0x3f]);
        out.push_back(kBase64Alphabet[(triple >> 12) & 0x3f]);
        out.push_back(has1 ? kBase64Alphabet[(triple >> 6) & 0x3f] : '=');
        out.push_back(has2 ? kBase64Alphabet[triple & 0x3f] : '=');
    }
    return out;
}

bool DecodeBase64Strict(std::string_view input, std::vector<std::uint8_t> &out) {
    out.clear();
    if (input.empty()) return false;
    if ((input.size() % 4) != 0) return false;

    std::size_t padding = 0;
    if (input[input.size() - 1] == '=') ++padding;
    if (input[input.size() - 2] == '=') ++padding;
    out.reserve((input.size() / 4) * 3 - padding);

    for (std::size_t i = 0; i < input.size(); i += 4) {
        const unsigned char c0 = static_cast<unsigned char>(input[i]);
        const unsigned char c1 = static_cast<unsigned char>(input[i + 1]);
        const unsigned char c2 = static_cast<unsigned char>(input[i + 2]);
        const unsigned char c3 = static_cast<unsigned char>(input[i + 3]);

        const int v0 = decodeBase64Char(c0);
        const int v1 = decodeBase64Char(c1);
        if (v0 < 0 || v1 < 0) return false;

        const bool pad2 = (c2 == '=');
        const bool pad3 = (c3 == '=');
        if ((pad2 || pad3) && (i + 4) != input.size()) return false;
        if (pad2 && !pad3) return false;

        const int v2 = pad2 ? 0 : decodeBase64Char(c2);
        const int v3 = pad3 ? 0 : decodeBase64Char(c3);
        if (v2 < 0 || v3 < 0) return false;

        const std::uint32_t triple =
            (static_cast<std::uint32_t>(v0) << 18) |
            (static_cast<std::uint32_t>(v1) << 12) |
            (static_cast<std::uint32_t>(v2) << 6) |
            static_cast<std::uint32_t>(v3);
        out.push_back(static_cast<std::uint8_t>((triple >> 16) & 0xff));
        if (!pad2) out.push_back(static_cast<std::uint8_t>((triple >> 8) & 0xff));
        if (!pad3) out.push_back(static_cast<std::uint8_t>(triple & 0xff));
    }
    return true;
}

std::string MakeRemoteChatUiId(
    std::string_view sender_identity,
    std::string_view wire_msg_id,
    std::int64_t seq,
    std::uint64_t local_counter) {
    if (!wire_msg_id.empty()) {
        std::string out;
        out.reserve(16 + sender_identity.size() + wire_msg_id.size());
        out.append("remote:");
        out.append(std::to_string(sender_identity.size()));
        out.push_back(':');
        out.append(sender_identity);
        out.push_back(':');
        out.append(wire_msg_id);
        return out;
    }
    std::string out;
    out.reserve(32);
    out.append("recv:");
    out.append(std::to_string(seq));
    out.push_back(':');
    out.append(std::to_string(local_counter));
    return out;
}

namespace {

std::size_t SafeUtf8PrefixLength(std::string_view sv, std::size_t max_bytes) noexcept {
    if (sv.size() <= max_bytes) {
        return sv.size();
    }
    std::size_t cut = max_bytes;
    while (cut > 0 && (static_cast<unsigned char>(sv[cut]) & 0xC0u) == 0x80u) {
        --cut;
    }
    return cut;
}

std::string SanitizeAttachmentBaseName(std::string_view raw_file_name) {
    std::size_t last_sep = std::string_view::npos;
    for (std::size_t i = 0; i < raw_file_name.size(); ++i) {
        if (raw_file_name[i] == '/' || raw_file_name[i] == '\\') {
            last_sep = i;
        }
    }
    const std::string_view base = (last_sep == std::string_view::npos)
        ? raw_file_name
        : raw_file_name.substr(last_sep + 1u);

    std::string cleaned;
    cleaned.reserve(base.size());
    for (char ch : base) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (u <= 0x1Fu || u == 0x7Fu ||
            ch == '<' || ch == '>' || ch == ':' || ch == '"' ||
            ch == '/' || ch == '\\' || ch == '|' || ch == '?' || ch == '*') {
            cleaned.push_back('_');
        } else {
            cleaned.push_back(ch);
        }
    }

    std::size_t start = 0;
    while (start < cleaned.size() && (cleaned[start] == '.' || cleaned[start] == ' ')) {
        ++start;
    }
    std::size_t end = cleaned.size();
    while (end > start && (cleaned[end - 1u] == '.' || cleaned[end - 1u] == ' ')) {
        --end;
    }
    cleaned = cleaned.substr(start, end - start);
    if (cleaned.empty()) {
        return "attachment.bin";
    }

    constexpr std::size_t kMaxSanitizedBytes = 96u;
    if (cleaned.size() > kMaxSanitizedBytes) {
        const std::size_t dot = cleaned.rfind('.');
        if (dot != std::string::npos && dot > 0 && (cleaned.size() - dot) <= 16u) {
            const std::string ext = cleaned.substr(dot);
            const std::size_t stem_budget = kMaxSanitizedBytes - ext.size();
            const std::size_t stem_len = SafeUtf8PrefixLength(
                std::string_view(cleaned).substr(0, dot), stem_budget);
            cleaned = cleaned.substr(0, stem_len) + ext;
        } else {
            cleaned.resize(SafeUtf8PrefixLength(cleaned, kMaxSanitizedBytes));
        }
        if (cleaned.empty()) {
            return "attachment.bin";
        }
    }
    return cleaned;
}

} // namespace

std::string BuildAttachmentCacheFileName(
    std::string_view scope_id,
    std::string_view raw_file_name) {
    const std::string_view effective_scope = scope_id.empty() ? std::string_view("item") : scope_id;
    const Sha256Digest digest = ComputeSha256Bytes(
        reinterpret_cast<const std::uint8_t*>(effective_scope.data()),
        effective_scope.size());
    const std::string hex = FormatSha256HexLower(digest);
    const std::string safe_name = SanitizeAttachmentBaseName(raw_file_name);

    std::string out;
    out.reserve(32u + 1u + safe_name.size());
    out.append(hex.data(), 32u);
    out.push_back('_');
    out.append(safe_name);
    return out;
}

bool CanRemoteRecall(
    std::string_view actor_identity,
    bool entry_is_mine,
    std::string_view entry_sender_identity) noexcept {
    return !entry_is_mine &&
        !actor_identity.empty() &&
        actor_identity == entry_sender_identity;
}

ParsedChatPacket ParseChatPacket(
    std::string_view raw_bytes,
    std::string_view local_identity) {
    ParsedChatPacket out;
    const Json obj = Json::parse(raw_bytes.begin(), raw_bytes.end(), nullptr, false);
    if (obj.is_discarded() || !obj.is_object()) {
        out.kind = ChatPacketKind::PlainText;
        out.text.assign(raw_bytes.data(), raw_bytes.size());
        return out;
    }

    const std::string om_type = trimAscii(jsonString(obj, "om_type"));
    if (om_type.empty()) {
        out.kind = ChatPacketKind::PlainText;
        out.text.assign(raw_bytes.data(), raw_bytes.size());
        return out;
    }

    out.is_private = jsonBool(obj, "private", false);
    out.to_identity = trimAscii(jsonString(obj, "to"));
    if (out.is_private != !out.to_identity.empty() ||
        (out.is_private && out.to_identity != local_identity)) {
        out.kind = ChatPacketKind::Ignore;
        return out;
    }

    if (om_type == "chat_text") {
        out.kind = ChatPacketKind::ChatText;
        out.message_id = trimAscii(jsonString(obj, "msgId"));
        out.text = jsonString(obj, "text");
        out.seq = jsonInt64(obj, "seq", 0);
        return out;
    }
    if (om_type == "chat_recall") {
        out.kind = ChatPacketKind::ChatRecall;
        out.message_id = trimAscii(jsonString(obj, "msgId"));
        if (out.message_id.empty()) out.kind = ChatPacketKind::Ignore;
        return out;
    }
    if (om_type == "media_resume") {
        out.kind = ChatPacketKind::MediaResume;
        out.transfer_id = jsonString(obj, "transferId");
        const auto missing_it = obj.find("missing");
        if (missing_it != obj.end() && missing_it->is_array()) {
            for (const auto &entry : *missing_it) {
                if (entry.is_number_integer()) {
                    const std::int64_t val = entry.get<std::int64_t>();
                    if (val >= 0 && val < kMaxChunks) {
                        out.missing_chunks.push_back(static_cast<std::int32_t>(val));
                    } else {
                        out.missing_chunks.clear();
                        out.kind = ChatPacketKind::Ignore;
                        return out;
                    }
                } else {
                    out.missing_chunks.clear();
                    out.kind = ChatPacketKind::Ignore;
                    return out;
                }
            }
        }
        if (out.transfer_id.empty() || out.transfer_id.size() > 256 ||
            out.missing_chunks.empty() ||
            static_cast<std::int32_t>(out.missing_chunks.size()) > kMaxRecoveryBatch) {
            out.kind = ChatPacketKind::Ignore;
        }
        return out;
    }
    if (om_type == "media_unavailable") {
        out.kind = ChatPacketKind::MediaUnavailable;
        out.transfer_id = jsonString(obj, "transferId");
        if (out.transfer_id.empty() || out.transfer_id.size() > 256) {
            out.kind = ChatPacketKind::Ignore;
        }
        return out;
    }
    if (om_type == "media_start" || om_type == "media_chunk") {
        out.kind = (om_type == "media_chunk") ? ChatPacketKind::MediaChunk : ChatPacketKind::MediaStart;
        out.transfer_id = jsonString(obj, "transferId");
        out.media_type = jsonString(obj, "mediaType");
        out.file_name = jsonString(obj, "fileName");
        out.total_size = jsonInt64(obj, "totalSize", 0);
        out.total_chunks = jsonInt32(obj, "totalChunks", 0);
        out.chunk_index = jsonInt32(obj, "chunkIndex", -1);
        out.chunk_data = jsonString(obj, "chunkData");
        out.seq = jsonInt64(obj, "seq", 0);
        out.resume_version = jsonInt32(obj, "resumeVersion", 0);
        out.file_hash_hex = trimAscii(jsonString(obj, "fileHash"));
        return out;
    }

    out.kind = ChatPacketKind::Ignore;
    return out;
}

std::string BuildChatTextJson(
    std::string_view message_id,
    std::string_view text,
    std::int64_t seq,
    bool is_private,
    std::string_view to_identity) {
    Json obj;
    obj["om_type"] = "chat_text";
    obj["msgId"] = message_id;
    obj["text"] = text;
    obj["seq"] = seq;
    if (is_private && !to_identity.empty()) {
        obj["private"] = true;
        obj["to"] = to_identity;
    }
    return obj.dump(-1, ' ', false, Json::error_handler_t::replace);
}

std::string BuildChatRecallJson(
    std::string_view message_id,
    bool is_private,
    std::string_view to_identity) {
    Json obj;
    obj["om_type"] = "chat_recall";
    obj["msgId"] = message_id;
    if (is_private && !to_identity.empty()) {
        obj["private"] = true;
        obj["to"] = to_identity;
    }
    return obj.dump(-1, ' ', false, Json::error_handler_t::replace);
}

std::string BuildMediaUnavailableJson(std::string_view transfer_id) {
    Json obj;
    obj["om_type"] = "media_unavailable";
    obj["transferId"] = transfer_id;
    return obj.dump(-1, ' ', false, Json::error_handler_t::replace);
}

std::string BuildMediaResumeJson(
    std::string_view transfer_id,
    const std::vector<std::int32_t> &missing_chunks) {
    Json arr = Json::array();
    for (std::int32_t idx : missing_chunks) {
        arr.push_back(idx);
    }
    Json obj;
    obj["om_type"] = "media_resume";
    obj["transferId"] = transfer_id;
    obj["missing"] = std::move(arr);
    return obj.dump(-1, ' ', false, Json::error_handler_t::replace);
}

bool InboundTransferKey::operator<(const InboundTransferKey &other) const noexcept {
    return std::tie(coordinator_session,
                    native_room_generation,
                    participant_incarnation,
                    encryption_revision,
                    wire_transfer_id) <
        std::tie(other.coordinator_session,
                 other.native_room_generation,
                 other.participant_incarnation,
                 other.encryption_revision,
                 other.wire_transfer_id);
}

std::string InboundTransferKey::UiTransferId() const {
    return std::to_string(coordinator_session) + ":" +
        std::to_string(native_room_generation) + ":" +
        std::to_string(participant_incarnation) + ":" +
        std::to_string(encryption_revision) + ":" +
        std::to_string(wire_transfer_id.size()) + ":" +
        wire_transfer_id;
}

std::string InboundAttachmentAssembler::completionKey(
    const ParticipantIdentityKey &sender,
    std::uint64_t encryption_revision,
    std::string_view wire_transfer_id) {
    return std::to_string(sender.native_room_generation) + ":" +
        std::to_string(sender.incarnation) + ":" +
        std::to_string(sender.sid.size()) + ":" + sender.sid + ":" +
        std::to_string(sender.identity.size()) + ":" + sender.identity + ":" +
        std::to_string(encryption_revision) + ":" + std::string(wire_transfer_id);
}

void InboundAttachmentAssembler::rememberTerminal(
    const ParticipantIdentityKey &sender,
    std::uint64_t encryption_revision,
    std::string_view wire_transfer_id,
    std::int64_t now_ms) {
    completed_terminals_[completionKey(sender, encryption_revision, wire_transfer_id)] = {
        sender,
        encryption_revision,
        std::string(wire_transfer_id),
        now_ms + kRecoveryCacheLifetimeMs};
    while (completed_terminals_.size() > kMaxCompletedTerminals) {
        const auto oldest = std::min_element(completed_terminals_.begin(), completed_terminals_.end(),
            [](const auto &a, const auto &b) {
                return a.second.expires_at_ms < b.second.expires_at_ms;
            });
        completed_terminals_.erase(oldest);
    }
}

void InboundAttachmentAssembler::pruneExpiredTerminals(std::int64_t now_ms) {
    for (auto it = completed_terminals_.begin(); it != completed_terminals_.end();) {
        if (it->second.expires_at_ms <= now_ms) {
            it = completed_terminals_.erase(it);
        } else {
            ++it;
        }
    }
}

void InboundAttachmentAssembler::releaseTransferBuffers(InboundTransferState &state) {
    for (auto &[_, chunk] : state.received_chunks) {
        std::string{}.swap(chunk);
    }
    state.received_bytes = 0;
    std::map<std::int32_t, std::string>{}.swap(state.received_chunks);
}

std::size_t InboundAttachmentAssembler::activeIncomingBytes() const noexcept {
    std::size_t total = 0;
    for (const auto &[_, s] : transfers_) {
        total += s.received_bytes;
    }
    return total;
}

std::size_t InboundAttachmentAssembler::peakDecodeAccountedBytes() const noexcept {
    std::size_t total = 0;
    for (const auto &[_, s] : transfers_) {
        total += s.received_bytes;
        if (s.completion_queued && s.total_size > 0) {
            total += static_cast<std::size_t>(s.total_size);
        }
    }
    return total;
}

std::size_t InboundAttachmentAssembler::senderActiveCount(std::string_view sender_identity) const noexcept {
    std::size_t count = 0;
    for (const auto &[_, s] : transfers_) {
        if (s.sender_key.identity == sender_identity) {
            ++count;
        }
    }
    return count;
}

std::size_t InboundAttachmentAssembler::senderActiveBytes(std::string_view sender_identity) const noexcept {
    std::size_t total = 0;
    for (const auto &[_, s] : transfers_) {
        if (s.sender_key.identity == sender_identity) {
            total += s.received_bytes;
        }
    }
    return total;
}

std::optional<InboundTransferKey> InboundAttachmentAssembler::FindActiveKeyByUiId(std::string_view ui_id) const {
    for (const auto &[key, state] : transfers_) {
        if (state.ui_transfer_id == ui_id || key.UiTransferId() == ui_id) {
            return key;
        }
    }
    return std::nullopt;
}

std::vector<InboundAttachmentAssembler::ActiveTransferSummary>
InboundAttachmentAssembler::ActiveTransferSummaries() const {
    std::vector<ActiveTransferSummary> out;
    out.reserve(transfers_.size());
    for (const auto &[key, state] : transfers_) {
        ActiveTransferSummary s;
        s.wire_transfer_id = state.wire_transfer_id.empty() ? key.wire_transfer_id : state.wire_transfer_id;
        s.completion_queued = state.completion_queued;
        s.received_chunks = state.received_chunks.size();
        s.total_chunks = state.total_chunks;
        out.push_back(std::move(s));
    }
    return out;
}

void InboundAttachmentAssembler::BackdateActiveTransfersMs(std::int64_t delta_ms) noexcept {
    for (auto &[key, state] : transfers_) {
        state.last_active_ms -= delta_ms;
    }
}

InboundStepResult InboundAttachmentAssembler::OnMediaPacket(
    std::uint64_t coordinator_session,
    std::uint64_t encryption_revision,
    const ParticipantIdentityKey &sender,
    std::string_view sender_name,
    const ParsedChatPacket &packet,
    std::int64_t now_ms) {
    InboundStepResult result;
    const bool is_chunk = (packet.kind == ChatPacketKind::MediaChunk);
    if (packet.kind != ChatPacketKind::MediaStart && !is_chunk) {
        return result;
    }

    if (packet.transfer_id.empty() || packet.transfer_id.size() > 256 ||
        packet.total_chunks <= 0 || packet.total_chunks > kMaxChunks ||
        packet.total_size <= 0 || packet.total_size > kMaxFileBytes ||
        (packet.media_type != "file" && packet.media_type != "image") ||
        (is_chunk && (packet.chunk_index < 0 || packet.chunk_index >= packet.total_chunks ||
                      packet.chunk_data.empty() || packet.chunk_data.size() > kChunkSizeChars))) {
        return result;
    }
    const std::int64_t expected_b64_chars = ((packet.total_size + 2) / 3) * 4;
    const std::int64_t expected_chunks =
        (expected_b64_chars + static_cast<std::int64_t>(kChunkSizeChars) - 1) /
        static_cast<std::int64_t>(kChunkSizeChars);
    if (packet.total_chunks != expected_chunks) {
        return result;
    }

    // Strict mode: fileHash (64 hex chars SHA-256) is required.
    Sha256Digest parsed_hash{};
    const bool valid_hash = ParseSha256HexStrict(packet.file_hash_hex, parsed_hash);
    if (!valid_hash) {
        const InboundTransferKey transfer_key{
            coordinator_session,
            sender.native_room_generation,
            sender.incarnation,
            encryption_revision,
            packet.transfer_id};
        auto existing = transfers_.find(transfer_key);
        if (existing != transfers_.end()) {
            if (existing->second.sender_key != sender ||
                existing->second.is_private != packet.is_private ||
                existing->second.recipient_identity != packet.to_identity) return result;
            result.status = InboundStatus::Failed;
            result.failure_code = InboundFailureCode::MissingOrInvalidHash;
            result.key = transfer_key;
            result.ui_transfer_id = existing->second.ui_transfer_id;
            result.sender_identity = existing->second.sender_identity;
            result.sender_name = existing->second.sender_name;
            result.media_type = existing->second.media_type;
            result.file_name = existing->second.file_name;
            result.total_size = existing->second.total_size;
            result.had_active_transfer = true;
            rememberTerminal(sender, encryption_revision, packet.transfer_id, now_ms);
            releaseTransferBuffers(existing->second);
            transfers_.erase(existing);
            return result;
        }
        const auto ckey = completionKey(sender, encryption_revision, packet.transfer_id);
        if (const auto term = completed_terminals_.find(ckey); term != completed_terminals_.end()) {
            if (term->second.expires_at_ms > now_ms) {
                return result;
            }
            completed_terminals_.erase(term);
        }
        rememberTerminal(sender, encryption_revision, packet.transfer_id, now_ms);
        result.status = InboundStatus::Failed;
        result.failure_code = InboundFailureCode::MissingOrInvalidHash;
        result.key = transfer_key;
        result.ui_transfer_id = transfer_key.UiTransferId();
        result.sender_identity = sender.identity;
        result.sender_name = std::string(sender_name);
        result.media_type = packet.media_type;
        result.file_name = packet.file_name;
        result.total_size = packet.total_size;
        result.seq = packet.seq > 0 ? packet.seq : (now_ms * 1000);
        result.is_private = packet.is_private;
        result.recipient_identity = packet.to_identity;
        result.had_active_transfer = false;
        return result;
    }

    const std::string ckey = completionKey(sender, encryption_revision, packet.transfer_id);
    if (const auto term = completed_terminals_.find(ckey); term != completed_terminals_.end()) {
        if (term->second.expires_at_ms > now_ms) {
            return result;
        }
        completed_terminals_.erase(term);
    }

    const auto compute_pending_decoded_bytes = [&]() noexcept -> std::size_t {
        std::size_t total = 0;
        for (const auto &[_, s] : transfers_) {
            if (s.completion_queued && s.total_size > 0) {
                total += static_cast<std::size_t>(s.total_size);
            }
        }
        return total;
    };

    const InboundTransferKey transfer_key{
        coordinator_session,
        sender.native_room_generation,
        sender.incarnation,
        encryption_revision,
        packet.transfer_id};
    auto existing = transfers_.find(transfer_key);
    bool started_now = false;
    if (existing == transfers_.end()) {
        const std::size_t active_bytes = activeIncomingBytes();
        const std::size_t pending_decoded = compute_pending_decoded_bytes();
        const std::size_t sender_tasks = senderActiveCount(sender.identity);
        const std::size_t sender_bytes = senderActiveBytes(sender.identity);
        if (transfers_.size() >= kMaxInboundTransfers ||
            active_bytes >= kMaxInboundTotalBytes ||
            active_bytes + pending_decoded >= kMaxInboundDecodePeakBytes ||
            sender_tasks >= kMaxInboundTransfersPerSender ||
            sender_bytes >= kMaxInboundBytesPerSender) {
            return result;
        }
        if (is_chunk) {
            const std::size_t chunk_sz = packet.chunk_data.size();
            if (chunk_sz > kMaxInboundTotalBytes ||
                active_bytes + chunk_sz > kMaxInboundTotalBytes ||
                chunk_sz > kMaxInboundBytesPerSender ||
                sender_bytes + chunk_sz > kMaxInboundBytesPerSender ||
                active_bytes + pending_decoded + chunk_sz > kMaxInboundDecodePeakBytes) {
                return result;
            }
        }
        InboundTransferState state;
        state.ui_transfer_id = transfer_key.UiTransferId();
        state.media_type = packet.media_type;
        state.file_name = packet.file_name;
        state.total_chunks = packet.total_chunks;
        state.total_size = packet.total_size;
        state.seq = packet.seq > 0 ? packet.seq : (now_ms * 1000);
        state.sender_identity = sender.identity;
        state.sender_name = std::string(sender_name);
        state.is_private = packet.is_private;
        state.recipient_identity = packet.to_identity;
        state.sender_key = sender;
        state.wire_transfer_id = packet.transfer_id;
        state.supports_resume = (packet.resume_version == 1);
        state.last_active_ms = now_ms;
        state.expected_sha256 = parsed_hash;
        existing = transfers_.emplace(transfer_key, std::move(state)).first;
        started_now = true;
    }

    auto &transfer = existing->second;
    if (transfer.sender_key != sender ||
        transfer.is_private != packet.is_private ||
        transfer.recipient_identity != packet.to_identity ||
        transfer.total_chunks != packet.total_chunks ||
        transfer.total_size != packet.total_size ||
        transfer.media_type != packet.media_type ||
        transfer.file_name != packet.file_name ||
        transfer.expected_sha256 != parsed_hash) {
        return result;
    }

    result.key = transfer_key;
    result.ui_transfer_id = transfer.ui_transfer_id;
    result.sender_identity = transfer.sender_identity;
    result.sender_name = transfer.sender_name;
    result.media_type = transfer.media_type;
    result.file_name = transfer.file_name;
    result.file_hash_hex = FormatSha256HexLower(transfer.expected_sha256);
    result.total_size = transfer.total_size;
    result.seq = transfer.seq;
    result.is_private = transfer.is_private;
    result.recipient_identity = transfer.recipient_identity;
    result.started_now = started_now;

    if (!is_chunk) {
        result.status = started_now ? InboundStatus::Started : InboundStatus::Ignored;
        result.progress = 0;
        return result;
    }

    if (defer_completion_commit_ && transfer.completion_queued) {
        result.status = InboundStatus::Progress;
        result.progress = 99;
        return result;
    }

    if (const auto existing_chunk = transfer.received_chunks.find(packet.chunk_index);
        existing_chunk != transfer.received_chunks.end()) {
        if (existing_chunk->second != packet.chunk_data) {
            rememberTerminal(transfer.sender_key, transfer_key.encryption_revision,
                transfer_key.wire_transfer_id, now_ms);
            releaseTransferBuffers(transfer);
            transfers_.erase(existing);
            result.status = InboundStatus::Failed;
            result.failure_code = InboundFailureCode::HashMismatch;
            return result;
        }
    } else {
        const std::size_t active_bytes = activeIncomingBytes();
        const std::size_t pending_decoded = compute_pending_decoded_bytes();
        const std::size_t sender_bytes = senderActiveBytes(sender.identity);
        const std::size_t chunk_sz = packet.chunk_data.size();
        if (chunk_sz > kMaxInboundTotalBytes ||
            active_bytes + chunk_sz > kMaxInboundTotalBytes ||
            chunk_sz > kMaxInboundBytesPerSender ||
            sender_bytes + chunk_sz > kMaxInboundBytesPerSender ||
            active_bytes + pending_decoded + chunk_sz > kMaxInboundDecodePeakBytes) {
            if (started_now) {
                releaseTransferBuffers(transfer);
                transfers_.erase(existing);
            }
            return InboundStepResult{};
        }
        auto [inserted_it, inserted] =
            transfer.received_chunks.emplace(packet.chunk_index, packet.chunk_data);
        if (inserted) {
            transfer.received_bytes += inserted_it->second.size();
            transfer.last_active_ms = now_ms;
        }
    }

    if (static_cast<std::int32_t>(transfer.received_chunks.size()) < transfer.total_chunks) {
        result.status = InboundStatus::Progress;
        result.progress = (std::min)(
            99,
            static_cast<std::int32_t>(
                (transfer.received_chunks.size() * 100ULL) /
                static_cast<std::size_t>(transfer.total_chunks)));
        return result;
    }

    // All chunks received: stream-decode base64 strictly (zero full_base64 allocation)
    // within the 96 MiB decode peak budget, and verify byte size + SHA-256 digest.
    for (std::int32_t idx = 0; idx < transfer.total_chunks; ++idx) {
        if (transfer.received_chunks.find(idx) == transfer.received_chunks.end()) {
            result.status = InboundStatus::Progress;
            result.progress = 99;
            return result;
        }
    }

    const std::size_t active_bytes = activeIncomingBytes();
    const std::size_t pending_decoded = compute_pending_decoded_bytes();
    const std::size_t estimated_decoded = (transfer.received_bytes / 4u) * 3u;
    const std::size_t decode_budget_need = (std::max)(
        estimated_decoded,
        transfer.total_size > 0 ? static_cast<std::size_t>(transfer.total_size) : std::size_t{0});
    if (active_bytes + pending_decoded + decode_budget_need > kMaxInboundDecodePeakBytes) {
        result.status = InboundStatus::Progress;
        result.progress = 99;
        return result;
    }

    std::vector<std::uint8_t> decoded;
    bool decoded_ok = (transfer.received_bytes > 0) && ((transfer.received_bytes % 4u) == 0u);
    if (decoded_ok) {
        decoded.reserve(estimated_decoded);
        unsigned char quad[4]{};
        std::size_t qlen = 0;
        bool saw_padding = false;
        for (std::int32_t idx = 0; idx < transfer.total_chunks && decoded_ok; ++idx) {
            const auto &chunk = transfer.received_chunks.at(idx);
            for (const unsigned char ch : chunk) {
                if (saw_padding) {
                    decoded_ok = false;
                    break;
                }
                quad[qlen++] = ch;
                if (qlen == 4u) {
                    const int v0 = decodeBase64Char(quad[0]);
                    const int v1 = decodeBase64Char(quad[1]);
                    const bool pad2 = (quad[2] == '=');
                    const bool pad3 = (quad[3] == '=');
                    if (v0 < 0 || v1 < 0 || (pad2 && !pad3)) {
                        decoded_ok = false;
                        break;
                    }
                    const int v2 = pad2 ? 0 : decodeBase64Char(quad[2]);
                    const int v3 = pad3 ? 0 : decodeBase64Char(quad[3]);
                    if (v2 < 0 || v3 < 0) {
                        decoded_ok = false;
                        break;
                    }
                    if (pad2 || pad3) {
                        saw_padding = true;
                    }
                    const std::uint32_t triple =
                        (static_cast<std::uint32_t>(v0) << 18) |
                        (static_cast<std::uint32_t>(v1) << 12) |
                        (static_cast<std::uint32_t>(v2) << 6) |
                        static_cast<std::uint32_t>(v3);
                    decoded.push_back(static_cast<std::uint8_t>((triple >> 16) & 0xff));
                    if (!pad2) decoded.push_back(static_cast<std::uint8_t>((triple >> 8) & 0xff));
                    if (!pad3) decoded.push_back(static_cast<std::uint8_t>(triple & 0xff));
                    qlen = 0;
                }
            }
        }
        if (qlen != 0) {
            decoded_ok = false;
        }
    }

    if (!decoded_ok) {
        std::vector<std::uint8_t>{}.swap(decoded);
        rememberTerminal(transfer.sender_key, transfer_key.encryption_revision,
            transfer_key.wire_transfer_id, now_ms);
        releaseTransferBuffers(transfer);
        transfers_.erase(existing);
        result.status = InboundStatus::Failed;
        result.failure_code = InboundFailureCode::DecodeError;
        return result;
    }

    if (static_cast<std::int64_t>(decoded.size()) != transfer.total_size) {
        std::vector<std::uint8_t>{}.swap(decoded);
        rememberTerminal(transfer.sender_key, transfer_key.encryption_revision,
            transfer_key.wire_transfer_id, now_ms);
        releaseTransferBuffers(transfer);
        transfers_.erase(existing);
        result.status = InboundStatus::Failed;
        result.failure_code = InboundFailureCode::SizeMismatch;
        return result;
    }

    const Sha256Digest actual_sha256 = ComputeSha256Bytes(decoded.data(), decoded.size());
    if (actual_sha256 != transfer.expected_sha256) {
        std::vector<std::uint8_t>{}.swap(decoded);
        rememberTerminal(transfer.sender_key, transfer_key.encryption_revision,
            transfer_key.wire_transfer_id, now_ms);
        releaseTransferBuffers(transfer);
        transfers_.erase(existing);
        result.status = InboundStatus::Failed;
        result.failure_code = InboundFailureCode::HashMismatch;
        return result;
    }

    if (defer_completion_commit_) {
        transfer.completion_queued = true;
    } else {
        rememberTerminal(transfer.sender_key, transfer_key.encryption_revision,
            transfer_key.wire_transfer_id, now_ms);
        releaseTransferBuffers(transfer);
        transfers_.erase(existing);
    }
    result.status = InboundStatus::Completed;
    result.progress = 100;
    result.completed_bytes = std::move(decoded);
    return result;
}

InboundStepResult InboundAttachmentAssembler::OnMediaUnavailable(
    std::uint64_t coordinator_session,
    std::uint64_t encryption_revision,
    const ParticipantIdentityKey &sender,
    std::string_view wire_transfer_id,
    std::int64_t now_ms) {
    InboundStepResult result;
    const InboundTransferKey transfer_key{
        coordinator_session,
        sender.native_room_generation,
        sender.incarnation,
        encryption_revision,
        std::string(wire_transfer_id)};
    const auto it = transfers_.find(transfer_key);
    if (it == transfers_.end() || it->second.sender_key != sender) return result;

    result.status = InboundStatus::Failed;
    result.failure_code = InboundFailureCode::Unavailable;
    result.key = transfer_key;
    result.ui_transfer_id = it->second.ui_transfer_id;
    result.sender_identity = it->second.sender_identity;
    result.sender_name = it->second.sender_name;
    result.media_type = it->second.media_type;
    result.file_name = it->second.file_name;
    result.total_size = it->second.total_size;
    rememberTerminal(it->second.sender_key, transfer_key.encryption_revision,
        transfer_key.wire_transfer_id, now_ms);
    releaseTransferBuffers(it->second);
    transfers_.erase(it);
    return result;
}

InboundStepResult InboundAttachmentAssembler::CancelTransfer(std::string_view ui_transfer_id, std::int64_t now_ms) {
    InboundStepResult result;
    for (auto it = transfers_.begin(); it != transfers_.end(); ++it) {
        if (it->second.ui_transfer_id == ui_transfer_id || it->first.UiTransferId() == ui_transfer_id) {
            result.status = InboundStatus::Failed;
            result.failure_code = InboundFailureCode::Cancelled;
            result.key = it->first;
            result.ui_transfer_id = it->second.ui_transfer_id;
            result.media_type = it->second.media_type;
            result.file_name = it->second.file_name;
            result.total_size = it->second.total_size;
            rememberTerminal(it->second.sender_key, it->first.encryption_revision,
                it->first.wire_transfer_id, now_ms);
            releaseTransferBuffers(it->second);
            transfers_.erase(it);
            return result;
        }
    }
    return result;
}

std::vector<InboundStepResult> InboundAttachmentAssembler::CancelParticipantTransfers(
    const ParticipantIdentityKey &sender,
    std::int64_t now_ms) {
    std::vector<InboundStepResult> out;
    for (auto it = transfers_.begin(); it != transfers_.end();) {
        if (it->second.sender_key == sender) {
            InboundStepResult item;
            item.status = InboundStatus::Failed;
            item.failure_code = InboundFailureCode::SenderLeft;
            item.key = it->first;
            item.ui_transfer_id = it->second.ui_transfer_id;
            item.media_type = it->second.media_type;
            item.file_name = it->second.file_name;
            item.total_size = it->second.total_size;
            out.push_back(std::move(item));
            rememberTerminal(it->second.sender_key, it->first.encryption_revision,
                it->first.wire_transfer_id, now_ms);
            releaseTransferBuffers(it->second);
            it = transfers_.erase(it);
        } else {
            ++it;
        }
    }
    return out;
}

std::vector<InboundStepResult> InboundAttachmentAssembler::OnEncryptionChanged() {
    std::vector<InboundStepResult> out;
    out.reserve(transfers_.size());
    for (auto &[key, transfer] : transfers_) {
        InboundStepResult item;
        item.status = InboundStatus::Failed;
        item.failure_code = InboundFailureCode::EncryptionChanged;
        item.key = key;
        item.ui_transfer_id = transfer.ui_transfer_id;
        item.media_type = transfer.media_type;
        item.file_name = transfer.file_name;
        item.total_size = transfer.total_size;
        out.push_back(std::move(item));
        releaseTransferBuffers(transfer);
    }
    std::map<InboundTransferKey, InboundTransferState>{}.swap(transfers_);
    std::map<std::string, TerminalEntry>{}.swap(completed_terminals_);
    return out;
}

std::vector<InboundStepResult> InboundAttachmentAssembler::ClearAll() {
    std::vector<InboundStepResult> out;
    out.reserve(transfers_.size());
    for (auto &[key, transfer] : transfers_) {
        InboundStepResult item;
        item.status = InboundStatus::Failed;
        item.failure_code = InboundFailureCode::Cancelled;
        item.key = key;
        item.ui_transfer_id = transfer.ui_transfer_id;
        item.media_type = transfer.media_type;
        item.file_name = transfer.file_name;
        item.total_size = transfer.total_size;
        out.push_back(std::move(item));
        releaseTransferBuffers(transfer);
    }
    std::map<InboundTransferKey, InboundTransferState>{}.swap(transfers_);
    std::map<std::string, TerminalEntry>{}.swap(completed_terminals_);
    return out;
}

std::vector<InboundStepResult> InboundAttachmentAssembler::RestoreParticipantTransfers(
    const ParticipantIdentityKey &old_sender,
    const ParticipantIdentityKey &new_sender,
    std::int64_t now_ms) {
    // Identity can be reused by a different participant after reconnect.
    if (old_sender.sid.empty() || old_sender.sid != new_sender.sid ||
        old_sender.identity.empty() || old_sender.identity != new_sender.identity) return {};
    std::vector<TerminalEntry> restored_terminals;
    for (auto it = completed_terminals_.begin(); it != completed_terminals_.end();) {
        if (it->second.sender_key == old_sender) {
            TerminalEntry t = it->second;
            t.sender_key = new_sender;
            restored_terminals.push_back(std::move(t));
            it = completed_terminals_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto &t : restored_terminals) {
        completed_terminals_[completionKey(t.sender_key, t.encryption_revision, t.wire_transfer_id)] = std::move(t);
    }

    std::vector<InboundTransferKey> keys;
    for (const auto &[key, transfer] : transfers_) {
        if (transfer.sender_key == old_sender) keys.push_back(key);
    }

    std::vector<InboundStepResult> updated;
    updated.reserve(keys.size());
    for (const auto &old_key : keys) {
        auto node = transfers_.extract(old_key);
        if (!node) continue;
        auto &transfer = node.mapped();
        const std::string stable_ui_id = transfer.ui_transfer_id.empty()
            ? old_key.UiTransferId() : transfer.ui_transfer_id;
        transfer.ui_transfer_id = stable_ui_id;
        transfer.sender_key = new_sender;
        transfer.last_active_ms = now_ms;
        transfer.last_recovery_ms = 0;
        transfer.completion_queued = false;

        InboundTransferKey new_key{
            old_key.coordinator_session,
            new_sender.native_room_generation,
            new_sender.incarnation,
            old_key.encryption_revision,
            old_key.wire_transfer_id};
        node.key() = new_key;
        InboundStepResult item;
        item.status = InboundStatus::Started;
        item.key = new_key;
        item.previous_key = old_key;
        item.ui_transfer_id = stable_ui_id;
        item.sender_identity = transfer.sender_identity;
        item.sender_name = transfer.sender_name;
        item.media_type = transfer.media_type;
        item.file_name = transfer.file_name;
        item.file_hash_hex = FormatSha256HexLower(transfer.expected_sha256);
        item.total_size = transfer.total_size;
        item.seq = transfer.seq;
        item.is_private = transfer.is_private;
        item.recipient_identity = transfer.recipient_identity;
        updated.push_back(std::move(item));
        transfers_.insert(std::move(node));
    }
    return updated;
}

void InboundAttachmentAssembler::CommitCompletedTransfer(
    const InboundTransferKey &key,
    std::int64_t now_ms) {
    const auto it = transfers_.find(key);
    if (it == transfers_.end()) return;
    rememberTerminal(it->second.sender_key, key.encryption_revision, key.wire_transfer_id, now_ms);
    releaseTransferBuffers(it->second);
    transfers_.erase(it);
}

void InboundAttachmentAssembler::ResetCompletionQueued(const InboundTransferKey &key) {
    const auto it = transfers_.find(key);
    if (it != transfers_.end()) {
        it->second.completion_queued = false;
    }
}

InboundRecoveryTickResult InboundAttachmentAssembler::TickRecovery(
    std::int64_t now_ms,
    bool force,
    const std::map<std::string, std::string> &active_peer_sids,
    const std::set<std::string> &valid_sender_identities,
    const std::function<bool(const InboundTransferKey &, const ParticipantIdentityKey &)> &is_transfer_active) {
    pruneExpiredTerminals(now_ms);
    InboundRecoveryTickResult out;
    std::vector<InboundTransferKey> failed_keys;

    for (auto &[key, transfer] : transfers_) {
        const auto native = active_peer_sids.find(transfer.sender_key.identity);
        if (force && (transfer.sender_key.sid.empty() || native == active_peer_sids.end() ||
                      native->second != transfer.sender_key.sid)) {
            InboundStepResult fail;
            fail.status = InboundStatus::Failed;
            fail.failure_code = InboundFailureCode::SenderLeft;
            fail.key = key;
            fail.ui_transfer_id = transfer.ui_transfer_id;
            fail.media_type = transfer.media_type;
            fail.file_name = transfer.file_name;
            fail.total_size = transfer.total_size;
            out.failures.push_back(std::move(fail));
            failed_keys.push_back(key);
            continue;
        }
        const bool sender_active = is_transfer_active
            ? is_transfer_active(key, transfer.sender_key)
            : (valid_sender_identities.find(transfer.sender_key.identity) != valid_sender_identities.end());
        if (!sender_active) {
            if (!force && (now_ms - transfer.last_active_ms) >= kRecoveryTimeoutMs) {
                InboundStepResult fail;
                fail.status = InboundStatus::Failed;
                fail.failure_code = InboundFailureCode::Timeout;
                fail.key = key;
                fail.ui_transfer_id = transfer.ui_transfer_id;
                fail.media_type = transfer.media_type;
                fail.file_name = transfer.file_name;
                fail.total_size = transfer.total_size;
                out.failures.push_back(std::move(fail));
                failed_keys.push_back(key);
            }
            continue;
        }
        if (force) transfer.last_active_ms = now_ms;
        if (!force && (now_ms - transfer.last_active_ms) >= kRecoveryTimeoutMs) {
            InboundStepResult fail;
            fail.status = InboundStatus::Failed;
            fail.failure_code = InboundFailureCode::Timeout;
            fail.key = key;
            fail.ui_transfer_id = transfer.ui_transfer_id;
            fail.media_type = transfer.media_type;
            fail.file_name = transfer.file_name;
            fail.total_size = transfer.total_size;
            out.failures.push_back(std::move(fail));
            failed_keys.push_back(key);
            continue;
        }
        if (!transfer.supports_resume) continue;
        if (!force &&
            ((now_ms - transfer.last_active_ms) < kRecoveryIntervalMs ||
             (now_ms - transfer.last_recovery_ms) < kRecoveryIntervalMs)) {
            continue;
        }
        if (transfer.total_chunks <= 0 || transfer.total_chunks > kMaxChunks) continue;

        std::vector<std::int32_t> missing;
        for (std::int32_t idx = 0; idx < transfer.total_chunks &&
             static_cast<std::int32_t>(missing.size()) < kMaxRecoveryBatch; ++idx) {
            if (transfer.received_chunks.count(idx) == 0) {
                missing.push_back(idx);
            }
        }
        if (missing.empty()) {
            missing.push_back(transfer.total_chunks - 1);
        }
        transfer.last_recovery_ms = now_ms;
        out.resume_requests.push_back({
            key,
            transfer.ui_transfer_id,
            transfer.sender_key,
            BuildMediaResumeJson(key.wire_transfer_id, missing)});
    }

    for (const auto &k : failed_keys) {
        const auto it = transfers_.find(k);
        if (it == transfers_.end()) continue;
        rememberTerminal(it->second.sender_key, k.encryption_revision, k.wire_transfer_id, now_ms);
        releaseTransferBuffers(it->second);
        transfers_.erase(it);
    }

    return out;
}

void OutboundAttachmentQueue::releaseTaskBuffers(SendTask &task) {
    std::string{}.swap(task.base64_payload);
}

std::string OutboundAttachmentQueue::buildMediaChunkJson(const SendTask &task, std::int32_t chunk_index) {
    const std::size_t offset = static_cast<std::size_t>(chunk_index) * kChunkSizeChars;
    const std::size_t len = (offset < task.base64_payload.size())
        ? (std::min)(kChunkSizeChars, task.base64_payload.size() - offset)
        : 0;
    Json obj;
    obj["om_type"] = "media_chunk";
    obj["resumeVersion"] = 1;
    obj["transferId"] = task.transfer_id;
    obj["seq"] = task.seq;
    obj["chunkIndex"] = chunk_index;
    obj["totalChunks"] = task.total_chunks;
    obj["mediaType"] = task.media_type;
    obj["fileName"] = task.file_name;
    obj["totalSize"] = task.total_size;
    obj["fileHash"] = FormatSha256HexLower(task.file_sha256);
    obj["chunkData"] = std::string_view(task.base64_payload).substr(offset, len);
    if (!task.recipient_identity.empty()) {
        obj["private"] = true;
        obj["to"] = task.recipient_identity;
    }
    return obj.dump(-1, ' ', false, Json::error_handler_t::replace);
}

OutboundEnqueueResult OutboundAttachmentQueue::Enqueue(
    std::string message_id,
    std::string media_type,
    std::string file_name,
    const std::uint8_t *data,
    std::size_t size,
    std::int64_t seq,
    std::string recipient_identity,
    std::set<std::string> authorized_recipients,
    std::int64_t now_ms) {
    OutboundEnqueueResult res;
    if (size == 0 || data == nullptr || static_cast<std::int64_t>(size) > kMaxFileBytes) {
        res.error_code = "invalid_size";
        return res;
    }
    if (media_type != "image" && media_type != "file") {
        res.error_code = "invalid_media_type";
        return res;
    }

    constexpr std::size_t maxPendingBytes = 64u * 1024u * 1024u;
    std::size_t pendingBytes = ((size + 2) / 3) * 4;
    for (const auto &task : send_queue_) pendingBytes += task.base64_payload.size();
    if (pendingBytes > maxPendingBytes || send_queue_.size() >= 128) {
        res.error_code = "queue_full";
        return res;
    }
    std::string base64 = EncodeBase64(data, size);
    const std::int32_t total_chunks = static_cast<std::int32_t>((base64.size() + kChunkSizeChars - 1) / kChunkSizeChars);
    if (total_chunks <= 0 || total_chunks > kMaxChunks) {
        std::string{}.swap(base64);
        res.error_code = "too_many_chunks";
        return res;
    }

    const Sha256Digest sha256 = ComputeSha256Bytes(data, size);
    const std::string hash_hex = FormatSha256HexLower(sha256);
    const std::string transfer_id = "media_" + std::to_string(now_ms) + "_" + std::to_string(++transfer_counter_);

    Json start_obj;
    start_obj["om_type"] = "media_start";
    start_obj["resumeVersion"] = 1;
    start_obj["transferId"] = transfer_id;
    start_obj["seq"] = seq;
    start_obj["mediaType"] = media_type;
    start_obj["fileName"] = file_name;
    start_obj["totalSize"] = static_cast<std::int64_t>(size);
    start_obj["totalChunks"] = total_chunks;
    start_obj["fileHash"] = hash_hex;
    if (!recipient_identity.empty()) {
        start_obj["private"] = true;
        start_obj["to"] = recipient_identity;
    }

    SendTask task;
    task.message_id = message_id;
    task.media_type = std::move(media_type);
    task.file_name = std::move(file_name);
    task.transfer_id = transfer_id;
    task.total_size = static_cast<std::int64_t>(size);
    task.seq = seq;
    task.current_chunk = 0;
    task.total_chunks = total_chunks;
    task.base64_payload = std::move(base64);
    task.file_sha256 = sha256;
    task.recipient_identity = std::move(recipient_identity);
    if (task.recipient_identity.empty()) {
        task.recipients = std::move(authorized_recipients);
    } else if (authorized_recipients.contains(task.recipient_identity)) {
        task.recipients.insert(task.recipient_identity);
    }
    send_queue_.push_back(std::move(task));

    res.accepted = true;
    res.message_id = std::move(message_id);
    res.transfer_id = transfer_id;
    res.file_hash_hex = hash_hex;
    res.total_chunks = total_chunks;
    res.total_size = static_cast<std::int64_t>(size);
    res.seq = seq;
    res.start_packet_json = start_obj.dump(-1, ' ', false, Json::error_handler_t::replace);
    return res;
}

OutboundSendStep OutboundAttachmentQueue::PollNextPacket(
    std::int64_t now_ms,
    std::uint64_t sctp_buffered_bytes,
    const std::set<std::string> &active_peer_identities) {
    last_poll_was_replay_ = false;
    last_poll_was_primary_ = false;
    last_replay_chunk_index_ = -1;

    OutboundSendStep step;
    if (send_queue_.empty() && replay_queue_.empty()) {
        return step;
    }
    if (sctp_buffered_bytes > kBackpressureWaterlineBytes) {
        step.action = OutboundSendStep::Action::WaitBackpressure;
        return step;
    }

    while (!replay_queue_.empty()) {
        auto &replay = replay_queue_.front();
        if (active_peer_identities.count(replay.recipient_identity) == 0 || replay.chunks.empty()) {
            replay_queue_.pop_front();
            continue;
        }
        const SendTask *source = nullptr;
        if (const auto cached = recovery_cache_.find(replay.transfer_id);
            cached != recovery_cache_.end() && cached->second.expires_at_ms > now_ms) {
            source = &cached->second;
        }
        if (!source) {
            const auto active = std::find_if(send_queue_.begin(), send_queue_.end(),
                [&](const SendTask &t) { return t.transfer_id == replay.transfer_id; });
            if (active != send_queue_.end()) source = &*active;
        }
        if (!source || source->recipients.count(replay.recipient_identity) == 0) {
            replay_queue_.pop_front();
            continue;
        }

        const std::int32_t idx = *replay.chunks.begin();
        last_poll_was_replay_ = true;
        last_replay_chunk_index_ = idx;
        step.action = OutboundSendStep::Action::SendReplayPacket;
        step.transfer_id = source->transfer_id;
        step.message_id = source->message_id;
        step.media_type = source->media_type;
        step.total_size = source->total_size;
        step.destinations = {replay.recipient_identity};
        step.packet_json = buildMediaChunkJson(*source, idx);
        return step;
    }

    if (send_queue_.empty()) return step;
    const auto &task = send_queue_.front();
    if (task.current_chunk >= task.total_chunks) return step;

    last_poll_was_primary_ = true;
    step.action = OutboundSendStep::Action::SendPrimaryPacket;
    step.message_id = task.message_id;
    step.transfer_id = task.transfer_id;
    step.media_type = task.media_type;
    step.total_size = task.total_size;
    step.progress = (task.total_chunks > 0)
        ? static_cast<std::int32_t>(((task.current_chunk + 1) * 100LL) / task.total_chunks)
        : 100;
    step.completed = (task.current_chunk + 1) >= task.total_chunks;
    if (!task.recipient_identity.empty()) {
        step.destinations = {task.recipient_identity};
    }
    step.packet_json = buildMediaChunkJson(task, task.current_chunk);
    return step;
}

void OutboundAttachmentQueue::MarkCurrentPacketSent(std::int64_t now_ms) {
    if (last_poll_was_replay_) {
        last_poll_was_replay_ = false;
        if (!replay_queue_.empty()) {
            replay_queue_.front().chunks.erase(last_replay_chunk_index_);
            if (replay_queue_.front().chunks.empty()) {
                replay_queue_.pop_front();
            }
        }
        last_replay_chunk_index_ = -1;
        return;
    }
    if (!last_poll_was_primary_ || send_queue_.empty()) {
        last_poll_was_primary_ = false;
        return;
    }
    last_poll_was_primary_ = false;
    auto &task = send_queue_.front();
    ++task.current_chunk;
    if (task.current_chunk >= task.total_chunks) {
        SendTask finished = std::move(task);
        send_queue_.pop_front();
        finished.expires_at_ms = now_ms + kRecoveryCacheLifetimeMs;
        const std::string transfer_id = finished.transfer_id;
        recovery_cache_.insert_or_assign(transfer_id, std::move(finished));
        PruneCache(now_ms);
    }
}

OutboundResumeHandleResult OutboundAttachmentQueue::HandleResumeRequest(
    std::string_view sender_identity,
    const ParsedChatPacket &resume_packet,
    std::int64_t now_ms) {
    OutboundResumeHandleResult res;
    if (sender_identity.empty() || resume_packet.kind != ChatPacketKind::MediaResume) {
        return res;
    }
    PruneCache(now_ms);

    const SendTask *source = nullptr;
    if (const auto cached = recovery_cache_.find(resume_packet.transfer_id);
        cached != recovery_cache_.end()) {
        source = &cached->second;
    }
    if (!source) {
        const auto active = std::find_if(send_queue_.begin(), send_queue_.end(),
            [&](const SendTask &t) { return t.transfer_id == resume_packet.transfer_id; });
        if (active != send_queue_.end()) source = &*active;
    }

    if (!source) {
        res.emit_unavailable = true;
        res.destination_identity = std::string(sender_identity);
        res.unavailable_packet_json = BuildMediaUnavailableJson(resume_packet.transfer_id);
        return res;
    }
    if (source->recipients.count(std::string(sender_identity)) == 0) {
        return res;
    }

    std::set<std::int32_t> chunks;
    for (std::int32_t idx : resume_packet.missing_chunks) {
        if (idx < 0 || idx >= source->total_chunks) return res;
        chunks.insert(idx);
    }
    if (chunks.empty()) return res;

    const auto existing = std::find_if(replay_queue_.begin(), replay_queue_.end(),
        [&](const ReplayTask &t) {
            return t.transfer_id == resume_packet.transfer_id &&
                t.recipient_identity == sender_identity;
        });
    if (existing != replay_queue_.end()) {
        for (std::int32_t idx : chunks) {
            if (static_cast<std::int32_t>(existing->chunks.size()) >= kMaxRecoveryBatch) break;
            existing->chunks.insert(idx);
        }
    } else {
        if (replay_queue_.size() >= kMaxReplayQueue) return res;
        replay_queue_.push_back({
            resume_packet.transfer_id,
            std::string(sender_identity),
            std::move(chunks)});
    }
    res.queued_replay = true;
    return res;
}

std::optional<OutboundCancelledItem> OutboundAttachmentQueue::CancelById(std::string_view message_or_transfer_id) {
    if (message_or_transfer_id.empty()) return std::nullopt;
    for (const auto &task : send_queue_) {
        if (task.message_id == message_or_transfer_id || task.transfer_id == message_or_transfer_id) {
            return RecallByTransferId(task.transfer_id);
        }
    }
    return std::nullopt;
}

std::optional<std::string> OutboundAttachmentQueue::ResolveRecallTransferId(
    std::string_view message_id, std::string_view recipient_identity) const {
    if (message_id.empty()) return std::nullopt;
    const auto matches = [&](const SendTask &task) {
        return task.message_id == message_id && task.recipient_identity == recipient_identity;
    };
    for (const auto &task : send_queue_) {
        if (matches(task)) return task.transfer_id;
    }
    for (const auto &[id, task] : recovery_cache_) {
        if (matches(task)) return id;
    }
    return std::nullopt;
}

std::optional<OutboundCancelledItem> OutboundAttachmentQueue::RecallByTransferId(std::string_view transfer_id) {
    if (transfer_id.empty()) return std::nullopt;
    for (auto it = send_queue_.begin(); it != send_queue_.end(); ++it) {
        if (it->transfer_id != transfer_id) continue;
        OutboundCancelledItem item{it->message_id, it->transfer_id, it->media_type, it->total_size};
        if (it == send_queue_.begin()) last_poll_was_primary_ = false;
        send_queue_.erase(it);
        removeReplays(item.transfer_id);
        return item;
    }
    const auto cached = recovery_cache_.find(std::string(transfer_id));
    if (cached == recovery_cache_.end()) return std::nullopt;
    const auto &task = cached->second;
    OutboundCancelledItem item{task.message_id, task.transfer_id, task.media_type, task.total_size};
    recovery_cache_.erase(cached);
    removeReplays(item.transfer_id);
    return item;
}

void OutboundAttachmentQueue::removeReplays(std::string_view transfer_id) {
    if (!replay_queue_.empty() && replay_queue_.front().transfer_id == transfer_id) {
        last_poll_was_replay_ = false;
        last_replay_chunk_index_ = -1;
    }
    std::erase_if(replay_queue_, [&](const ReplayTask &task) { return task.transfer_id == transfer_id; });
}

std::vector<OutboundCancelledItem> OutboundAttachmentQueue::ClearAll() {
    std::vector<OutboundCancelledItem> out;
    out.reserve(send_queue_.size());
    for (auto &task : send_queue_) {
        out.push_back({task.message_id, task.transfer_id, task.media_type, task.total_size});
        releaseTaskBuffers(task);
    }
    std::deque<SendTask>{}.swap(send_queue_);
    for (auto &[_, task] : recovery_cache_) {
        releaseTaskBuffers(task);
    }
    std::map<std::string, SendTask>{}.swap(recovery_cache_);
    std::deque<ReplayTask>{}.swap(replay_queue_);
    last_poll_was_replay_ = false;
    last_poll_was_primary_ = false;
    last_replay_chunk_index_ = -1;
    return out;
}

bool OutboundAttachmentQueue::HasPendingPrimaryCommit(std::string_view transfer_id) const noexcept {
    return last_poll_was_primary_ && !send_queue_.empty() &&
        send_queue_.front().transfer_id == transfer_id;
}

void OutboundAttachmentQueue::ClearPeerReplays(std::string_view recipient_identity) {
    for (auto it = replay_queue_.begin(); it != replay_queue_.end();) {
        if (it->recipient_identity == recipient_identity) {
            if (it == replay_queue_.begin()) {
                last_poll_was_replay_ = false;
                last_replay_chunk_index_ = -1;
            }
            it = replay_queue_.erase(it);
        } else {
            ++it;
        }
    }
}

void OutboundAttachmentQueue::PruneCache(std::int64_t now_ms) {
    std::int64_t bytes = 0;
    for (auto it = recovery_cache_.begin(); it != recovery_cache_.end();) {
        if (it->second.expires_at_ms <= now_ms) {
            removeReplays(it->first);
            releaseTaskBuffers(it->second);
            it = recovery_cache_.erase(it);
        } else {
            bytes += static_cast<std::int64_t>(it->second.base64_payload.size());
            ++it;
        }
    }
    while (bytes > kRecoveryCacheBytes || recovery_cache_.size() > kMaxCacheEntries) {
        const auto oldest = std::min_element(recovery_cache_.begin(), recovery_cache_.end(),
            [](const auto &a, const auto &b) {
                return a.second.expires_at_ms < b.second.expires_at_ms;
            });
        bytes -= static_cast<std::int64_t>(oldest->second.base64_payload.size());
        removeReplays(oldest->first);
        releaseTaskBuffers(oldest->second);
        recovery_cache_.erase(oldest);
    }
}

bool IsDirectOpenBlockedAttachment(std::string_view file_name_or_path) noexcept {
    if (file_name_or_path.empty()) return false;
    std::size_t sep = file_name_or_path.find_last_of("/\\");
    std::string_view base = (sep == std::string_view::npos)
        ? file_name_or_path
        : file_name_or_path.substr(sep + 1u);
    // Strip NTFS Alternate Data Stream suffix (e.g., payload.exe:Zone.Identifier).
    if (const std::size_t colon = base.find(':'); colon != std::string_view::npos) {
        base = base.substr(0, colon);
    }
    while (!base.empty() && (base.back() == ' ' || base.back() == '\t' || base.back() == '.')) {
        base.remove_suffix(1u);
    }
    const std::size_t dot = base.rfind('.');
    if (dot == std::string_view::npos || dot + 1u >= base.size()) {
        return false;
    }
    const std::string_view raw_ext = base.substr(dot + 1u);
    if (raw_ext.empty() || raw_ext.size() > 16u) {
        return false;
    }
    char lower_buf[16]{};
    for (std::size_t i = 0; i < raw_ext.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(raw_ext[i]);
        lower_buf[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
    }
    const std::string_view ext(lower_buf, raw_ext.size());
    static constexpr std::array<std::string_view, 71> kBlockedExts = {
        "exe", "msi", "msp", "mst", "bat", "cmd", "com", "scr", "pif",
        "ps1", "psm1", "psd1", "vbs", "vbe", "js", "jse", "mjs", "cjs",
        "wsf", "wsh", "hta", "cpl", "reg", "lnk", "url", "website", "scf",
        "inf", "ins", "isp", "jar", "jnlp", "apk", "aab", "dex", "hap",
        "app", "command", "workflow", "action", "sh", "bash", "zsh", "csh",
        "ksh", "fish", "desktop", "appimage", "run", "bin", "dmg", "pkg",
        "mpkg", "iso", "img", "vhd", "vhdx", "dll", "so", "dylib", "ocx",
        "sys", "drv", "py", "pyw", "rb", "pl", "php", "lua", "tcl", "chm",
    };
    for (const auto blocked : kBlockedExts) {
        if (ext == blocked) return true;
    }
    return ext == "hlp" || ext == "mht" || ext == "mhtml" || ext == "svg";
}

bool IsAllowedRichTextExternalUrl(std::string_view raw_url) noexcept {
    while (!raw_url.empty() && (raw_url.front() == ' ' || raw_url.front() == '\t')) {
        raw_url.remove_prefix(1u);
    }
    while (!raw_url.empty() && (raw_url.back() == ' ' || raw_url.back() == '\t')) {
        raw_url.remove_suffix(1u);
    }
    if (raw_url.empty() || raw_url.size() > 2048u) {
        return false;
    }
    for (const char ch : raw_url) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (u <= 0x1Fu || u == 0x7Fu) {
            return false;
        }
    }
    const auto starts_ci = [](std::string_view s, std::string_view prefix) noexcept -> bool {
        if (s.size() < prefix.size()) return false;
        for (std::size_t i = 0; i < prefix.size(); ++i) {
            unsigned char a = static_cast<unsigned char>(s[i]);
            unsigned char b = static_cast<unsigned char>(prefix[i]);
            if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b - 'A' + 'a');
            if (a != b) return false;
        }
        return true;
    };
    if (starts_ci(raw_url, "cohavora://")) {
        const std::string_view rest = raw_url.substr(11u);
        return !rest.empty() && rest.front() != '/' && rest.front() != ' ';
    }
    std::string_view rest;
    if (starts_ci(raw_url, "https://")) {
        rest = raw_url.substr(8u);
    } else if (starts_ci(raw_url, "http://")) {
        rest = raw_url.substr(7u);
    } else {
        return false;
    }
    if (rest.empty()) return false;
    const char first = rest.front();
    return first != '/' && first != '\\' && first != '?' && first != '#' && first != ' ';
}

} // namespace cohavora::chat
