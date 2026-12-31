// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::chat {

inline constexpr std::size_t kChunkSizeChars = 10 * 1024;
inline constexpr std::int32_t kMaxChunks = 2048;
inline constexpr std::int64_t kMaxFileBytes = 15LL * 1024 * 1024;
inline constexpr std::int64_t kRecoveryCacheLifetimeMs = 10LL * 60 * 1000;
inline constexpr std::int64_t kRecoveryTimeoutMs = 60LL * 1000;
inline constexpr std::int64_t kRecoveryIntervalMs = 5LL * 1000;
inline constexpr std::int64_t kRecoveryCacheBytes = 128LL * 1024 * 1024;
inline constexpr std::int32_t kMaxRecoveryBatch = 64;
inline constexpr std::size_t kMaxInboundTransfers = 64;
inline constexpr std::size_t kMaxInboundTotalBytes = 64u * 1024u * 1024u;
inline constexpr std::size_t kMaxInboundTransfersPerSender = 4;
inline constexpr std::size_t kMaxInboundBytesPerSender = 24u * 1024u * 1024u;
inline constexpr std::size_t kMaxInboundDecodePeakBytes = 96u * 1024u * 1024u;
inline constexpr std::size_t kMaxCompletedTerminals = 1024;
inline constexpr std::size_t kMaxReplayQueue = 128;
inline constexpr std::size_t kMaxCacheEntries = 128;
inline constexpr std::uint64_t kBackpressureWaterlineBytes = 64ULL * 1024;

using Sha256Digest = std::array<std::uint8_t, 32>;

[[nodiscard]] Sha256Digest ComputeSha256Bytes(const std::uint8_t *data, std::size_t size) noexcept;
[[nodiscard]] std::string FormatSha256HexLower(const Sha256Digest &digest);
[[nodiscard]] bool ParseSha256HexStrict(std::string_view hex, Sha256Digest &out) noexcept;

[[nodiscard]] std::string EncodeBase64(const std::uint8_t *data, std::size_t size);
[[nodiscard]] bool DecodeBase64Strict(std::string_view input, std::vector<std::uint8_t> &out);

[[nodiscard]] std::string MakeRemoteChatUiId(
    std::string_view sender_identity,
    std::string_view wire_msg_id,
    std::int64_t seq = 0,
    std::uint64_t local_counter = 0);

[[nodiscard]] bool CanRemoteRecall(
    std::string_view actor_identity,
    bool entry_is_mine,
    std::string_view entry_sender_identity) noexcept;

[[nodiscard]] std::string BuildAttachmentCacheFileName(
    std::string_view scope_id,
    std::string_view raw_file_name);

[[nodiscard]] bool IsDirectOpenBlockedAttachment(std::string_view file_name_or_path) noexcept;
[[nodiscard]] bool IsAllowedRichTextExternalUrl(std::string_view raw_url) noexcept;

enum class ChatPacketKind : std::int32_t {
    PlainText = 0,
    ChatText = 1,
    ChatRecall = 2,
    MediaStart = 3,
    MediaChunk = 4,
    MediaResume = 5,
    MediaUnavailable = 6,
    Ignore = 7,
};

struct ParsedChatPacket {
    ChatPacketKind kind = ChatPacketKind::Ignore;
    bool is_private = false;
    std::string to_identity;
    std::string message_id;
    std::string text;
    std::int64_t seq = 0;

    std::string transfer_id;
    std::string media_type;
    std::string file_name;
    std::int64_t total_size = 0;
    std::int32_t total_chunks = 0;
    std::int32_t chunk_index = -1;
    std::string chunk_data;
    std::int32_t resume_version = 0;
    std::string file_hash_hex;
    std::vector<std::int32_t> missing_chunks;
};

[[nodiscard]] ParsedChatPacket ParseChatPacket(
    std::string_view raw_bytes,
    std::string_view local_identity);

[[nodiscard]] std::string BuildChatTextJson(
    std::string_view message_id,
    std::string_view text,
    std::int64_t seq,
    bool is_private = false,
    std::string_view to_identity = {});

[[nodiscard]] std::string BuildChatRecallJson(
    std::string_view message_id,
    bool is_private = false,
    std::string_view to_identity = {});

[[nodiscard]] std::string BuildMediaUnavailableJson(std::string_view transfer_id);

[[nodiscard]] std::string BuildMediaResumeJson(
    std::string_view transfer_id,
    const std::vector<std::int32_t> &missing_chunks);

struct ParticipantIdentityKey {
    std::uint64_t native_room_generation = 0;
    std::uint64_t incarnation = 0;
    std::string sid;
    std::string identity;

    bool operator==(const ParticipantIdentityKey &other) const noexcept {
        return native_room_generation == other.native_room_generation &&
            incarnation == other.incarnation &&
            sid == other.sid &&
            identity == other.identity;
    }
    bool operator!=(const ParticipantIdentityKey &other) const noexcept { return !(*this == other); }
};

struct InboundTransferKey {
    std::uint64_t coordinator_session = 0;
    std::uint64_t native_room_generation = 0;
    std::uint64_t participant_incarnation = 0;
    std::uint64_t encryption_revision = 0;
    std::string wire_transfer_id;

    bool operator<(const InboundTransferKey &other) const noexcept;
    [[nodiscard]] std::string UiTransferId() const;
};

enum class InboundStatus : std::int32_t {
    Ignored = 0,
    Started = 1,
    Progress = 2,
    Completed = 3,
    Failed = 4,
};

enum class InboundFailureCode : std::int32_t {
    None = 0,
    InvalidPacket = 1,
    MissingOrInvalidHash = 2,
    HashMismatch = 3,
    SizeMismatch = 4,
    Unavailable = 5,
    Timeout = 6,
    SenderLeft = 7,
    Cancelled = 8,
    EncryptionChanged = 9,
    DecodeError = 10,
};

struct InboundStepResult {
    InboundStatus status = InboundStatus::Ignored;
    InboundFailureCode failure_code = InboundFailureCode::None;
    InboundTransferKey key;
    InboundTransferKey previous_key;
    std::string ui_transfer_id;
    std::string sender_identity;
    std::string sender_name;
    std::string media_type;
    std::string file_name;
    std::string file_hash_hex;
    std::int64_t total_size = 0;
    std::int64_t seq = 0;
    std::int32_t progress = 0;
    bool is_private = false;
    std::string recipient_identity;
    bool started_now = false;
    bool had_active_transfer = true;
    std::vector<std::uint8_t> completed_bytes;
};

struct InboundResumeDispatch {
    InboundTransferKey key;
    std::string ui_transfer_id;
    ParticipantIdentityKey sender_key;
    std::string request_json;
};

struct InboundRecoveryTickResult {
    std::vector<InboundStepResult> failures;
    std::vector<InboundResumeDispatch> resume_requests;
};

/**
 * Pure C++ inbound chunked attachment assembler, deduplicator, timeout/recovery tracker,
 * and strict SHA-256 verifier. Single owner per session strand.
 */
class InboundAttachmentAssembler final {
public:
    [[nodiscard]] std::size_t activeCount() const noexcept { return transfers_.size(); }
    [[nodiscard]] std::size_t terminalCount() const noexcept { return completed_terminals_.size(); }
    [[nodiscard]] std::size_t activeIncomingBytes() const noexcept;
    [[nodiscard]] std::size_t peakDecodeAccountedBytes() const noexcept;
    [[nodiscard]] std::size_t senderActiveCount(std::string_view sender_identity) const noexcept;
    [[nodiscard]] std::size_t senderActiveBytes(std::string_view sender_identity) const noexcept;
    void SetDeferCompletionCommit(bool defer) noexcept { defer_completion_commit_ = defer; }

    InboundStepResult OnMediaPacket(
        std::uint64_t coordinator_session,
        std::uint64_t encryption_revision,
        const ParticipantIdentityKey &sender,
        std::string_view sender_name,
        const ParsedChatPacket &packet,
        std::int64_t now_ms);

    InboundStepResult OnMediaUnavailable(
        std::uint64_t coordinator_session,
        std::uint64_t encryption_revision,
        const ParticipantIdentityKey &sender,
        std::string_view wire_transfer_id,
        std::int64_t now_ms);

    InboundStepResult CancelTransfer(std::string_view ui_transfer_id, std::int64_t now_ms);
    std::vector<InboundStepResult> CancelParticipantTransfers(
        const ParticipantIdentityKey &sender,
        std::int64_t now_ms);
    std::vector<InboundStepResult> OnEncryptionChanged();
    std::vector<InboundStepResult> ClearAll();

    std::vector<InboundStepResult> RestoreParticipantTransfers(
        const ParticipantIdentityKey &old_sender,
        const ParticipantIdentityKey &new_sender,
        std::int64_t now_ms);

    void CommitCompletedTransfer(const InboundTransferKey &key, std::int64_t now_ms);
    void ResetCompletionQueued(const InboundTransferKey &key);

    InboundRecoveryTickResult TickRecovery(
        std::int64_t now_ms,
        bool force,
        const std::map<std::string, std::string> &active_peer_sids,
        const std::set<std::string> &valid_sender_identities,
        const std::function<bool(const InboundTransferKey &, const ParticipantIdentityKey &)> &is_transfer_active = {});

    [[nodiscard]] std::optional<InboundTransferKey> FindActiveKeyByUiId(std::string_view ui_id) const;

    struct ActiveTransferSummary {
        std::string wire_transfer_id;
        bool completion_queued = false;
        std::size_t received_chunks = 0;
        std::int32_t total_chunks = 0;
    };
    [[nodiscard]] std::vector<ActiveTransferSummary> ActiveTransferSummaries() const;
    void BackdateActiveTransfersMs(std::int64_t delta_ms) noexcept;

private:
    struct InboundTransferState {
        std::string ui_transfer_id;
        std::string media_type;
        std::string file_name;
        std::int32_t total_chunks = 0;
        std::int64_t total_size = 0;
        std::int64_t seq = 0;
        std::int64_t last_active_ms = 0;
        std::int64_t last_recovery_ms = 0;
        bool supports_resume = false;
        bool completion_queued = false;
        std::string sender_identity;
        std::string sender_name;
        bool is_private = false;
        std::string recipient_identity;
        ParticipantIdentityKey sender_key;
        std::string wire_transfer_id;
        Sha256Digest expected_sha256{};
        std::size_t received_bytes = 0;
        std::map<std::int32_t, std::string> received_chunks;
    };

    struct TerminalEntry {
        ParticipantIdentityKey sender_key;
        std::uint64_t encryption_revision = 0;
        std::string wire_transfer_id;
        std::int64_t expires_at_ms = 0;
    };

    static std::string completionKey(
        const ParticipantIdentityKey &sender,
        std::uint64_t encryption_revision,
        std::string_view wire_transfer_id);

    void rememberTerminal(
        const ParticipantIdentityKey &sender,
        std::uint64_t encryption_revision,
        std::string_view wire_transfer_id,
        std::int64_t now_ms);

    void pruneExpiredTerminals(std::int64_t now_ms);
    static void releaseTransferBuffers(InboundTransferState &state);

    bool defer_completion_commit_ = false;
    std::map<InboundTransferKey, InboundTransferState> transfers_;
    std::map<std::string, TerminalEntry> completed_terminals_;
};

struct OutboundEnqueueResult {
    bool accepted = false;
    std::string error_code;
    std::string message_id;
    std::string transfer_id;
    std::string file_hash_hex;
    std::int32_t total_chunks = 0;
    std::int64_t total_size = 0;
    std::int64_t seq = 0;
    std::string start_packet_json;
};

struct OutboundSendStep {
    enum class Action : std::int32_t {
        Idle = 0,
        WaitBackpressure = 1,
        SendReplayPacket = 2,
        SendPrimaryPacket = 3,
    };
    Action action = Action::Idle;
    std::string message_id;
    std::string transfer_id;
    std::string media_type;
    std::int64_t total_size = 0;
    std::int32_t progress = 0;
    bool completed = false;
    std::vector<std::string> destinations;
    std::string packet_json;
};

struct OutboundCancelledItem {
    std::string message_id;
    std::string transfer_id;
    std::string media_type;
    std::int64_t total_size = 0;
};

struct OutboundResumeHandleResult {
    bool queued_replay = false;
    bool emit_unavailable = false;
    std::string unavailable_packet_json;
    std::string destination_identity;
};

/**
 * Pure C++ outbound attachment sender queue, replay handler, recovery cache (128 MiB / 10 min),
 * SCTP backpressure arbitrator, and cancellation controller.
 */
class OutboundAttachmentQueue final {
public:
    [[nodiscard]] bool empty() const noexcept { return send_queue_.empty() && replay_queue_.empty(); }
    [[nodiscard]] std::size_t pendingCount() const noexcept { return send_queue_.size(); }
    [[nodiscard]] std::size_t cacheCount() const noexcept { return recovery_cache_.size(); }
    [[nodiscard]] std::size_t replayCount() const noexcept { return replay_queue_.size(); }
    [[nodiscard]] bool HasPendingPrimaryCommit(std::string_view transfer_id) const noexcept;
    void ClearPeerReplays(std::string_view recipient_identity);

    OutboundEnqueueResult Enqueue(
        std::string message_id,
        std::string media_type,
        std::string file_name,
        const std::uint8_t *data,
        std::size_t size,
        std::int64_t seq,
        std::string recipient_identity,
        std::set<std::string> authorized_recipients,
        std::int64_t now_ms);

    OutboundSendStep PollNextPacket(
        std::int64_t now_ms,
        std::uint64_t sctp_buffered_bytes,
        const std::set<std::string> &active_peer_identities);

    void MarkCurrentPacketSent(std::int64_t now_ms);

    OutboundResumeHandleResult HandleResumeRequest(
        std::string_view sender_identity,
        const ParsedChatPacket &resume_packet,
        std::int64_t now_ms);

    std::optional<OutboundCancelledItem> CancelById(std::string_view message_or_transfer_id);
    // An authorized recall targets one immutable send attempt, including its recovery cache.
    std::optional<OutboundCancelledItem> RecallByTransferId(std::string_view transfer_id);
    [[nodiscard]] std::optional<std::string> ResolveRecallTransferId(
        std::string_view message_id, std::string_view recipient_identity) const;
    std::vector<OutboundCancelledItem> ClearAll();
    void PruneCache(std::int64_t now_ms);

private:
    struct SendTask {
        std::string message_id;
        std::string media_type;
        std::string file_name;
        std::string transfer_id;
        std::int64_t total_size = 0;
        std::int64_t seq = 0;
        std::int32_t current_chunk = 0;
        std::int32_t total_chunks = 0;
        std::string base64_payload;
        Sha256Digest file_sha256{};
        std::string recipient_identity;
        std::set<std::string> recipients;
        std::int64_t expires_at_ms = 0;
    };

    struct ReplayTask {
        std::string transfer_id;
        std::string recipient_identity;
        std::set<std::int32_t> chunks;
    };

    [[nodiscard]] static std::string buildMediaChunkJson(const SendTask &task, std::int32_t chunk_index);
    static void releaseTaskBuffers(SendTask &task);
    void removeReplays(std::string_view transfer_id);

    std::uint64_t transfer_counter_ = 0;
    std::deque<SendTask> send_queue_;
    std::map<std::string, SendTask> recovery_cache_;
    std::deque<ReplayTask> replay_queue_;

    // Track last polled item so MarkCurrentPacketSent commits progress deterministically after Send().
    bool last_poll_was_replay_ = false;
    std::int32_t last_replay_chunk_index_ = -1;
    bool last_poll_was_primary_ = false;
};

} // namespace cohavora::chat
