// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/poll/poll_protocol.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::poll {

inline constexpr std::int64_t kStateCoalesceWindowMs = 150;
inline constexpr std::int64_t kDiscoverThrottleMs = 2000;
inline constexpr std::size_t kIdempotencySlotCount = 256;

struct PollRuntimeConfig {
    std::string room_sid;
    std::string local_identity;
    std::string host_identity;
    bool local_is_host = false;
    bool local_is_cohost = false;
};

struct PollAuthorityTransition {
    bool local_is_authority = false;
    std::uint64_t authority_epoch = 0;
    // Set when the previous primary host hands off authoritative ledger to the new host.
    std::optional<std::string> handover_manage_rpc_json;
};

struct PollActionResult {
    bool ok = false;
    std::string error_code;
    std::string poll_id;
    std::uint64_t revision = 0;
    bool idempotent_replay = false;
    std::vector<std::int32_t> my_options;
};

struct PollTickResult {
    bool state_changed = false;
    std::optional<std::string> broadcast_state_json;
};

// Fixed-capacity 256-slot contiguous open-addressing ring for cast idempotency.
class VoteIdempotencyRing final {
public:
    static constexpr std::size_t kSlotCount = kIdempotencySlotCount;

    [[nodiscard]] bool find(
        std::string_view poll_id,
        std::string_view voter_identity,
        std::string_view req_id,
        std::uint64_t& out_revision,
        std::vector<std::int32_t>& out_options) const;

    void record(
        std::string_view poll_id,
        std::string_view voter_identity,
        std::string_view req_id,
        std::uint64_t revision,
        const std::vector<std::int32_t>& options);

    void clear() noexcept;
    void clearAndShrink() noexcept;

private:
    struct Slot {
        bool occupied = false;
        std::array<std::uint8_t, 32> key_digest{};
        std::uint64_t revision = 0;
        std::vector<std::int32_t> options;
        std::uint64_t insert_order = 0;
    };

    std::vector<Slot> slots_;
    std::uint64_t order_ = 0;
};

class PollRuntime final {
public:
    explicit PollRuntime(PollRuntimeConfig config = {});

    PollAuthorityTransition configure(PollRuntimeConfig config, std::int64_t now_ms);
    PollAuthorityTransition setAuthority(
        std::string new_host_identity,
        bool local_is_cohost,
        std::int64_t now_ms);

    [[nodiscard]] bool localIsPrimaryHost() const noexcept { return config_.local_is_host; }
    // The public replica has no private ballots. Keep the primary RPC endpoint
    // available for handover, but do not mutate or republish this replica.
    [[nodiscard]] bool handoverPending() const noexcept {
        return config_.local_is_host && !previous_host_identity_.empty();
    }
    [[nodiscard]] bool localIsAuthority() const noexcept {
        return !handoverPending() && (config_.local_is_host || config_.local_is_cohost);
    }
    [[nodiscard]] const std::string& hostIdentity() const noexcept { return config_.host_identity; }
    [[nodiscard]] std::uint64_t authorityEpoch() const noexcept { return authority_epoch_; }
    [[nodiscard]] std::uint64_t roomRevision() const noexcept { return room_rev_; }
    [[nodiscard]] std::size_t pollCount() const noexcept { return polls_.size(); }

    PollActionResult createPoll(
        PollCreateSpec spec,
        std::string_view caller_identity,
        bool caller_is_authority,
        std::int64_t now_ms);

    PollActionResult castVote(
        std::string_view poll_id,
        const std::vector<std::int32_t>& option_indices,
        std::string_view req_id,
        std::string_view caller_identity,
        std::int64_t now_ms);

    PollActionResult managePoll(
        std::string_view poll_id,
        PollManageAction action,
        std::string_view caller_identity,
        bool caller_is_authority,
        std::int64_t now_ms);

    // RPC handlers executed on the primary authority (host).
    std::string handleCastRpc(std::string_view caller_identity, std::string_view raw_json, std::int64_t now_ms);
    std::string handleManageRpc(
        std::string_view caller_identity,
        bool caller_is_cohost,
        std::string_view raw_json,
        std::int64_t now_ms);
    std::optional<std::string> handleSyncRpc(
        std::string_view caller_identity,
        bool caller_is_cohost,
        std::string_view raw_json,
        std::int64_t now_ms);

    // Topic handlers.
    [[nodiscard]] std::optional<std::string> buildDiscoverPacket(std::int64_t now_ms);
    [[nodiscard]] std::optional<std::string> onInboundDiscover(
        std::string_view sender_identity,
        std::string_view raw_json,
        std::int64_t now_ms);
    bool onInboundState(std::string_view sender_identity, std::string_view raw_json, std::int64_t now_ms);

    // Replica helper: record local user's confirmed cast / sync response.
    void applyLocalCastResponse(const PollCastRpcResponse& resp);
    void applySyncResponse(const PollSyncRpcResponse& resp);

    // Handover snapshot helpers (also invoked automatically via setAuthority / handleManageRpc).
    [[nodiscard]] std::optional<std::string> exportHandoverSnapshotJson() const;
    bool applyHandoverSnapshot(
        std::string_view sender_identity,
        std::string_view raw_handover_json,
        std::int64_t now_ms);

    // Periodic tick for deadline closure and 150ms coalesced state broadcast.
    PollTickResult tick(std::int64_t now_ms);

    // Local UI projection JSON (applies local role visibility rules and attaches my_options).
    [[nodiscard]] std::string buildLocalStateJson() const;

    // Raw broadcast state JSON (redacts HostOnlyUntilPublished if not Published, strips anonymous).
    [[nodiscard]] std::optional<std::string> buildStateBroadcastJson() const;

    // Cross-platform safe export (JSON or RFC 4180 CSV with formula-injection neutralization).
    [[nodiscard]] std::optional<std::string> exportPollSnapshot(
        std::string_view poll_id,
        PollExportFormat format) const;

    // Read-only view lookup for tests & diagnostics.
    [[nodiscard]] std::optional<PollView> getPollViewForLocal(std::string_view poll_id) const;

    void retire() noexcept;

private:
    struct PollEntry {
        std::string poll_id;
        std::uint64_t revision = 1;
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
        std::string creator_identity;

        std::vector<std::string> option_texts;
        std::vector<std::int32_t> option_counts;
        std::int32_t total_voters = 0;
        std::int32_t total_votes = 0;

        // Authoritative ledgers (empty on replicas):
        // - anonymous == true: stores ONLY irreversible SHA-256(room_sid:voter) tokens.
        // - anonymous == false: stores voter_identity + chosen options.
        std::vector<PollHandoverAnonEntry> anon_votes;
        std::vector<PollHandoverNamedEntry> named_votes;

        // Replica sample voters per option (empty when anonymous == true).
        std::vector<std::vector<std::string>> replica_sample_voters;
    };

    struct LocalVoteEntry {
        std::string poll_id;
        std::vector<std::int32_t> options;
        std::uint64_t revision = 0;
    };

    PollEntry* findPoll(std::string_view poll_id) noexcept;
    const PollEntry* findPoll(std::string_view poll_id) const noexcept;
    std::vector<std::int32_t> lookupVoterOptions(
        const PollEntry& entry,
        std::string_view voter_identity) const;
    std::vector<std::int32_t> lookupLocalOptions(std::string_view poll_id) const;
    void setLocalOptions(std::string_view poll_id, std::vector<std::int32_t> options,
                         std::uint64_t revision);
    void replacePublicPolls(const std::vector<PollView>& views);
    void removeLocalOptions(std::string_view poll_id);
    bool evictOldestFinishedPoll();
    bool expireDeadlines(std::int64_t now_ms);

    PollView makeBroadcastView(const PollEntry& entry) const;
    PollView makeViewForViewer(
        const PollEntry& entry,
        std::string_view viewer_identity,
        bool viewer_is_authority) const;

    PollRuntimeConfig config_;
    bool retired_ = false;
    std::string previous_host_identity_;
    std::string suspended_host_identity_;
    std::string pending_handover_json_;
    std::int64_t pending_handover_until_ms_ = 0;
    std::uint64_t authority_epoch_ = 0;
    std::uint64_t room_rev_ = 0;
    std::uint64_t next_poll_seq_ = 0;
    bool state_dirty_ = false;
    bool immediate_broadcast_ = false;
    std::int64_t last_state_broadcast_ms_ = -1;
    std::int64_t last_discover_sent_ms_ = -1;
    std::int64_t last_discover_reply_ms_ = -1;

    std::vector<PollEntry> polls_;
    std::vector<LocalVoteEntry> local_my_votes_;
    VoteIdempotencyRing idempotency_ring_;
};

} // namespace cohavora::poll
