// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::poll {

inline constexpr std::string_view kTopicState = "cohavora.poll.v1.state";
inline constexpr std::string_view kTopicDiscover = "cohavora.poll.v1.discover";
inline constexpr std::string_view kRpcCast = "cohavora.poll.v1.cast";
inline constexpr std::string_view kRpcManage = "cohavora.poll.v1.manage";
inline constexpr std::string_view kRpcSync = "cohavora.poll.v1.sync";

inline constexpr std::int32_t kProtocolVersion = 1;
inline constexpr std::size_t kMaxStatePacketBytes = 14 * 1024;   // 14336 B
inline constexpr std::size_t kMaxDiscoverPacketBytes = 256;
inline constexpr std::size_t kMaxCastRpcBytes = 4 * 1024;        // 4096 B
inline constexpr std::size_t kMaxManageRpcBytes = 8 * 1024;      // 8192 B
inline constexpr std::size_t kMaxSyncRpcBytes = 15 * 1024;       // 15360 B
inline constexpr std::size_t kMaxHandoverSnapshotBytes = 64 * 1024;

inline constexpr std::size_t kMaxPollsPerRoom = 32;
inline constexpr std::size_t kMinTitleCodepoints = 1;
inline constexpr std::size_t kMaxTitleCodepoints = 200;
inline constexpr std::size_t kMinOptions = 2;
inline constexpr std::size_t kMaxOptions = 10;
inline constexpr std::size_t kMinOptionCodepoints = 1;
inline constexpr std::size_t kMaxOptionCodepoints = 100;
inline constexpr std::int32_t kMinDurationSec = 30;
inline constexpr std::int32_t kMaxDurationSec = 3600;
inline constexpr std::size_t kMaxInlineVotersPerOption = 8;
inline constexpr std::size_t kMaxDetailVotersPerPage = 200;

enum class PollStatus : std::int32_t {
    Open = 0,
    Closed = 1,
    Published = 2,
    Cancelled = 3,
    Archived = 4,
};

enum class PollChoiceMode : std::int32_t {
    SingleChoice = 0,
    MultipleChoice = 1,
};

enum class PollResultVisibility : std::int32_t {
    LivePublic = 0,
    AfterVote = 1,
    HostOnlyUntilPublished = 2,
};

enum class PollManageAction : std::int32_t {
    Close = 0,
    Publish = 1,
    Unpublish = 2,
    Cancel = 3,
    Archive = 4,
};

enum class PollExportFormat : std::int32_t {
    Json = 0,
    Csv = 1,
};

struct PollCreateSpec {
    std::string title;
    std::vector<std::string> options;
    PollChoiceMode choice_mode = PollChoiceMode::SingleChoice;
    std::int32_t min_choices = 1;
    std::int32_t max_choices = 1;
    bool anonymous = false;
    bool allow_change_vote = false;
    PollResultVisibility visibility = PollResultVisibility::LivePublic;
    std::int32_t duration_sec = 0; // 0 = manual close, else 30..3600
    bool publish_on_close = false;
};

struct PollOptionView {
    std::int32_t index = 0;
    std::string text;
    std::int32_t count = 0;
    double percentage = 0.0;
    std::vector<std::string> voters; // always empty when anonymous or !counts_visible
};

struct PollView {
    std::string poll_id;
    std::uint64_t revision = 0;
    std::string title;
    PollStatus status = PollStatus::Open;
    PollChoiceMode choice_mode = PollChoiceMode::SingleChoice;
    std::int32_t min_choices = 1;
    std::int32_t max_choices = 1;
    bool anonymous = false;
    bool allow_change_vote = false;
    PollResultVisibility visibility = PollResultVisibility::LivePublic;
    bool publish_on_close = false;
    std::int64_t created_at_ms = 0;
    std::int64_t deadline_ms = 0;
    std::string creator_identity; // empty when anonymous
    std::int32_t total_voters = 0;
    std::int32_t total_votes = 0;
    bool counts_visible = true;
    std::vector<std::int32_t> my_options;
    std::vector<PollOptionView> options;
};

struct PollCastRpcRequest {
    std::int32_t version = kProtocolVersion;
    std::string poll_id;
    std::vector<std::int32_t> option_indices;
    std::string req_id;
};

struct PollCastRpcResponse {
    bool ok = false;
    std::string error_code;
    std::string poll_id;
    std::uint64_t revision = 0;
    std::vector<std::int32_t> my_options;
};

struct PollManageRpcRequest {
    std::int32_t version = kProtocolVersion;
    std::string action; // "create", "close", "publish", "unpublish", "cancel", "archive", "handover_snapshot"
    std::string poll_id;
    std::optional<PollCreateSpec> create_spec;
    std::string handover_json;
};

struct PollManageRpcResponse {
    bool ok = false;
    std::string error_code;
    std::string poll_id;
    std::uint64_t revision = 0;
};

struct PollSyncRpcRequest {
    std::int32_t version = kProtocolVersion;
    std::uint64_t known_rev = 0;
    std::string detail_poll_id;
    std::uint32_t detail_offset = 0;
};

struct PollStatePacket {
    std::int32_t version = kProtocolVersion;
    std::uint64_t authority_epoch = 0;
    std::uint64_t room_rev = 0;
    std::vector<PollView> polls;
};

struct PollSyncRpcResponse {
    bool ok = false;
    std::string error_code;
    std::uint64_t authority_epoch = 0;
    std::uint64_t room_rev = 0;
    std::vector<PollView> polls;
    // Key-value pairs of (poll_id, my_options) for the calling participant only.
    std::vector<std::pair<std::string, std::vector<std::int32_t>>> my_votes;
    std::string detail_poll_id;
    std::uint32_t detail_total_voters = 0;
    bool detail_has_more = false;
    std::uint32_t detail_next_offset = 0;
    std::vector<std::vector<std::string>> detail_option_voters;
};

struct PollHandoverAnonEntry {
    std::array<std::uint8_t, 32> voter_token{};
    std::vector<std::int32_t> options;
};

struct PollHandoverNamedEntry {
    std::string voter_identity;
    std::vector<std::int32_t> options;
};

struct PollHandoverPollRecord {
    PollView view;
    std::vector<PollHandoverAnonEntry> anon_votes;
    std::vector<PollHandoverNamedEntry> named_votes;
};

struct PollHandoverSnapshot {
    std::int32_t version = kProtocolVersion;
    std::uint64_t authority_epoch = 0;
    std::uint64_t room_rev = 0;
    std::uint64_t next_poll_seq = 0;
    std::vector<PollHandoverPollRecord> polls;
};

// Strict UTF-8 validation & Bidi/control stripping for poll titles and options.
[[nodiscard]] std::optional<std::string> SanitizePollText(
    std::string_view raw,
    std::size_t min_codepoints,
    std::size_t max_codepoints);

// Validates and normalizes a PollCreateSpec against all parameter bounds.
[[nodiscard]] bool ValidateAndNormalizeCreateSpec(
    PollCreateSpec& spec,
    std::string* out_error = nullptr);

// Irreversible anonymous voter token: SHA-256(room_sid + ":" + voter_identity) via OpenSSL EVP.
[[nodiscard]] std::array<std::uint8_t, 32> ComputeAnonymousVoterTokenBytes(
    std::string_view room_sid,
    std::string_view voter_identity) noexcept;

[[nodiscard]] std::string ComputeAnonymousVoterTokenHex(
    std::string_view room_sid,
    std::string_view voter_identity);

[[nodiscard]] std::string FormatSha256HexLower(
    const std::array<std::uint8_t, 32>& digest);

[[nodiscard]] bool ParseSha256HexStrict(
    std::string_view hex,
    std::array<std::uint8_t, 32>& out) noexcept;

// Formula-injection neutralization: prefixes '\'' before leading '=', '+', '-', '@', '\t', '\r'.
[[nodiscard]] std::string NeutralizeCsvFormula(std::string_view cell);

// Neutralizes formula prefixes and applies RFC 4180 CSV cell quoting.
[[nodiscard]] std::string EscapeCsvCell(std::string_view cell);

// Cross-platform safe JSON or RFC 4180 CSV snapshot export.
// Physically strips all identity fields when view.anonymous == true.
[[nodiscard]] std::string ExportPollSnapshot(
    const PollView& view,
    PollExportFormat format);

[[nodiscard]] std::string_view PollStatusToString(PollStatus status) noexcept;
[[nodiscard]] std::optional<PollStatus> PollStatusFromString(std::string_view s) noexcept;
[[nodiscard]] std::string_view PollManageActionToWire(PollManageAction action) noexcept;
[[nodiscard]] std::optional<PollManageAction> PollManageActionFromWire(std::string_view s) noexcept;

[[nodiscard]] std::optional<PollCreateSpec> ParsePollCreateSpecJson(
    std::string_view raw_json,
    std::string* out_error = nullptr);
[[nodiscard]] std::string EncodePollCreateSpecJson(const PollCreateSpec& spec);

[[nodiscard]] std::optional<std::string> EncodeCastRpcRequest(const PollCastRpcRequest& req);
[[nodiscard]] std::optional<PollCastRpcRequest> DecodeCastRpcRequest(std::string_view raw_json);
[[nodiscard]] std::optional<PollCastRpcRequest> DecodeCastRpcRequest(std::string_view raw_json, bool& unsupported);
[[nodiscard]] std::string EncodeCastRpcResponse(const PollCastRpcResponse& resp);
[[nodiscard]] std::optional<PollCastRpcResponse> DecodeCastRpcResponse(std::string_view raw_json);

[[nodiscard]] std::optional<std::string> EncodeManageRpcRequest(const PollManageRpcRequest& req);
[[nodiscard]] std::optional<PollManageRpcRequest> DecodeManageRpcRequest(std::string_view raw_json);
[[nodiscard]] std::optional<PollManageRpcRequest> DecodeManageRpcRequest(std::string_view raw_json, bool& unsupported);
[[nodiscard]] std::string EncodeManageRpcResponse(const PollManageRpcResponse& resp);
[[nodiscard]] std::optional<PollManageRpcResponse> DecodeManageRpcResponse(std::string_view raw_json);

[[nodiscard]] std::optional<std::string> EncodeSyncRpcRequest(const PollSyncRpcRequest& req);
[[nodiscard]] std::optional<PollSyncRpcRequest> DecodeSyncRpcRequest(std::string_view raw_json);
[[nodiscard]] std::optional<PollSyncRpcRequest> DecodeSyncRpcRequest(std::string_view raw_json, bool& unsupported);
[[nodiscard]] std::optional<std::string> EncodeSyncRpcResponse(const PollSyncRpcResponse& resp);
[[nodiscard]] std::optional<PollSyncRpcResponse> DecodeSyncRpcResponse(std::string_view raw_json);

[[nodiscard]] std::optional<std::string> EncodeStateTopicPacket(const PollStatePacket& pkt);
[[nodiscard]] std::optional<PollStatePacket> DecodeStateTopicPacket(std::string_view raw_json);

[[nodiscard]] std::string EncodeDiscoverPacket();
[[nodiscard]] bool DecodeDiscoverPacket(std::string_view raw_json);

[[nodiscard]] std::optional<std::string> EncodeHandoverSnapshotJson(const PollHandoverSnapshot& snap);
[[nodiscard]] std::optional<PollHandoverSnapshot> DecodeHandoverSnapshotJson(std::string_view raw_json);

} // namespace cohavora::poll
