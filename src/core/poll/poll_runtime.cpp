// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/poll/poll_runtime.h"

#include <nlohmann/json.hpp>
#include <openssl/evp.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <utility>

namespace cohavora::poll {
namespace {

using Json = nlohmann::json;

std::array<std::uint8_t, 32> Sha256OfThreeParts(
    std::string_view p1,
    std::string_view p2,
    std::string_view p3) noexcept {
    std::array<std::uint8_t, 32> digest{};
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (!ctx) {
        return digest;
    }
    if (EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr) == 1) {
        auto update = [&](std::string_view s) {
            const auto len = static_cast<std::uint32_t>(s.size());
            EVP_DigestUpdate(ctx, &len, sizeof(len));
            if (!s.empty()) {
                EVP_DigestUpdate(ctx, s.data(), s.size());
            }
        };
        update(p1);
        update(p2);
        update(p3);
        unsigned int out_len = 0;
        EVP_DigestFinal_ex(ctx, digest.data(), &out_len);
    }
    EVP_MD_CTX_free(ctx);
    return digest;
}

std::string MakePollId(std::uint64_t seq) {
    char buf[32];
    const int n = std::snprintf(buf, sizeof(buf), "poll_%llu", static_cast<unsigned long long>(seq));
    if (n <= 0) return "poll_0";
    return std::string(buf, static_cast<std::size_t>(n));
}

bool ValidateAndCanonicalizeChoiceIndices(
    const std::vector<std::int32_t>& raw_indices,
    PollChoiceMode mode,
    std::int32_t min_choices,
    std::int32_t max_choices,
    std::int32_t option_count,
    std::vector<std::int32_t>& out_sorted) {
    out_sorted.clear();
    if (raw_indices.empty()) {
        return false;
    }
    out_sorted = raw_indices;
    std::sort(out_sorted.begin(), out_sorted.end());
    for (std::size_t i = 0; i < out_sorted.size(); ++i) {
        if (out_sorted[i] < 0 || out_sorted[i] >= option_count) {
            return false;
        }
        if (i > 0 && out_sorted[i] == out_sorted[i - 1]) {
            return false;
        }
    }
    const auto chosen = static_cast<std::int32_t>(out_sorted.size());
    if (mode == PollChoiceMode::SingleChoice) {
        return chosen == 1;
    }
    return chosen >= min_choices && chosen <= max_choices;
}

double ComputePercentage(std::int32_t count, std::int32_t denominator) noexcept {
    if (denominator <= 0 || count <= 0) {
        return 0.0;
    }
    return std::round((static_cast<double>(count) * 100.0 / static_cast<double>(denominator)) * 10.0) / 10.0;
}

} // namespace

bool VoteIdempotencyRing::find(
    std::string_view poll_id,
    std::string_view voter_identity,
    std::string_view req_id,
    std::uint64_t& out_revision,
    std::vector<std::int32_t>& out_options) const {
    if (req_id.empty() || slots_.empty()) {
        return false;
    }
    const auto key = Sha256OfThreeParts(poll_id, voter_identity, req_id);
    std::uint64_t h = 0;
    std::memcpy(&h, key.data(), sizeof(h));
    const std::size_t start = static_cast<std::size_t>(h & (kSlotCount - 1));

    for (std::size_t step = 0; step < kSlotCount; ++step) {
        const std::size_t idx = (start + step) & (kSlotCount - 1);
        const Slot& slot = slots_[idx];
        if (!slot.occupied) {
            return false;
        }
        if (slot.key_digest == key) {
            out_revision = slot.revision;
            out_options = slot.options;
            return true;
        }
    }
    return false;
}

void VoteIdempotencyRing::record(
    std::string_view poll_id,
    std::string_view voter_identity,
    std::string_view req_id,
    std::uint64_t revision,
    const std::vector<std::int32_t>& options) {
    if (req_id.empty()) {
        return;
    }
    if (slots_.empty()) {
        slots_.resize(kSlotCount);
    }
    const auto key = Sha256OfThreeParts(poll_id, voter_identity, req_id);
    std::uint64_t h = 0;
    std::memcpy(&h, key.data(), sizeof(h));
    const std::size_t start = static_cast<std::size_t>(h & (kSlotCount - 1));

    std::size_t oldest_idx = start;
    std::uint64_t oldest_order = UINT64_MAX;

    for (std::size_t step = 0; step < kSlotCount; ++step) {
        const std::size_t idx = (start + step) & (kSlotCount - 1);
        Slot& slot = slots_[idx];
        if (!slot.occupied || slot.key_digest == key) {
            slot.occupied = true;
            slot.key_digest = key;
            slot.revision = revision;
            slot.options = options;
            slot.insert_order = ++order_;
            return;
        }
        if (slot.insert_order < oldest_order) {
            oldest_order = slot.insert_order;
            oldest_idx = idx;
        }
    }

    Slot& target = slots_[oldest_idx];
    target.occupied = true;
    target.key_digest = key;
    target.revision = revision;
    target.options = options;
    target.insert_order = ++order_;
}

void VoteIdempotencyRing::clear() noexcept {
    for (auto& slot : slots_) {
        slot.occupied = false;
        slot.options.clear();
    }
    order_ = 0;
}

void VoteIdempotencyRing::clearAndShrink() noexcept {
    std::vector<Slot>{}.swap(slots_);
    order_ = 0;
}

PollRuntime::PollRuntime(PollRuntimeConfig config)
    : config_(std::move(config)) {}

PollAuthorityTransition PollRuntime::configure(PollRuntimeConfig config, std::int64_t now_ms) {
    if (retired_ || config_.room_sid != config.room_sid || config_.local_identity != config.local_identity) {
        *this = PollRuntime(std::move(config));
        return {localIsAuthority(), authority_epoch_, std::nullopt};
    }
    if (config.local_is_host && config.host_identity.empty()) config.host_identity = config.local_identity;
    return setAuthority(std::move(config.host_identity), config.local_is_cohost, now_ms);
}

PollAuthorityTransition PollRuntime::setAuthority(
    std::string new_host_identity,
    bool local_is_cohost,
    std::int64_t now_ms) {
    PollAuthorityTransition transition;
    if (retired_) {
        return transition;
    }

    // An empty owner is a gap in authority announcements, not a fresh room.
    if (new_host_identity.empty()) {
        if (!config_.host_identity.empty()) suspended_host_identity_ = std::move(config_.host_identity);
        config_.host_identity.clear();
        config_.local_is_host = false;
        config_.local_is_cohost = local_is_cohost;
        return {localIsAuthority(), authority_epoch_, std::nullopt};
    }
    const std::string old_host = config_.host_identity.empty() ? suspended_host_identity_ : config_.host_identity;
    suspended_host_identity_.clear();
    const bool was_primary_host = config_.local_is_host ||
        (!old_host.empty() && old_host == config_.local_identity);

    if (was_primary_host && previous_host_identity_.empty() && new_host_identity != config_.local_identity) {
        (void)expireDeadlines(now_ms);
        if (const auto snap_json = exportHandoverSnapshotJson(); snap_json.has_value()) {
            PollManageRpcRequest req;
            req.version = kProtocolVersion;
            req.action = "handover_snapshot";
            req.handover_json = *snap_json;
            transition.handover_manage_rpc_json = EncodeManageRpcRequest(req);
        }
    }

    if (old_host != new_host_identity) {
        previous_host_identity_ = new_host_identity == config_.local_identity ? old_host : std::string{};
    }
    config_.host_identity = std::move(new_host_identity);
    config_.local_is_host =
        !config_.host_identity.empty() && config_.host_identity == config_.local_identity;
    config_.local_is_cohost = local_is_cohost;

    if (!was_primary_host && config_.local_is_host) {
        ++authority_epoch_;
        ++room_rev_;
        state_dirty_ = true;
        immediate_broadcast_ = true;
    }
    if (handoverPending() && !pending_handover_json_.empty() && now_ms <= pending_handover_until_ms_) {
        (void)applyHandoverSnapshot(previous_host_identity_, pending_handover_json_, now_ms);
    }
    if (old_host != config_.host_identity || config_.local_is_host) {
        pending_handover_json_.clear();
    }

    transition.local_is_authority = localIsAuthority();
    transition.authority_epoch = authority_epoch_;
    return transition;
}

PollRuntime::PollEntry* PollRuntime::findPoll(std::string_view poll_id) noexcept {
    for (auto& p : polls_) {
        if (p.poll_id == poll_id) {
            return &p;
        }
    }
    return nullptr;
}

const PollRuntime::PollEntry* PollRuntime::findPoll(std::string_view poll_id) const noexcept {
    for (const auto& p : polls_) {
        if (p.poll_id == poll_id) {
            return &p;
        }
    }
    return nullptr;
}

std::vector<std::int32_t> PollRuntime::lookupVoterOptions(
    const PollEntry& entry,
    std::string_view voter_identity) const {
    if (voter_identity.empty()) {
        return {};
    }
    if (entry.anonymous) {
        const auto token = ComputeAnonymousVoterTokenBytes(config_.room_sid, voter_identity);
        for (const auto& av : entry.anon_votes) {
            if (av.voter_token == token) {
                return av.options;
            }
        }
        return {};
    }
    for (const auto& nv : entry.named_votes) {
        if (nv.voter_identity == voter_identity) {
            return nv.options;
        }
    }
    return {};
}

std::vector<std::int32_t> PollRuntime::lookupLocalOptions(std::string_view poll_id) const {
    for (const auto& item : local_my_votes_) {
        if (item.poll_id == poll_id) {
            return item.options;
        }
    }
    return {};
}

void PollRuntime::setLocalOptions(std::string_view poll_id, std::vector<std::int32_t> options,
                                  std::uint64_t revision) {
    for (auto& item : local_my_votes_) {
        if (item.poll_id == poll_id) {
            // A public update can be ahead because somebody else voted.
            if (revision < item.revision) return;
            item.revision = revision;
            item.options = std::move(options);
            return;
        }
    }
    local_my_votes_.push_back(LocalVoteEntry{std::string(poll_id), std::move(options), revision});
}

void PollRuntime::removeLocalOptions(std::string_view poll_id) {
    std::erase_if(local_my_votes_, [poll_id](const LocalVoteEntry& e) {
        return e.poll_id == poll_id;
    });
}

bool PollRuntime::evictOldestFinishedPoll() {
    auto it = std::find_if(polls_.begin(), polls_.end(), [](const PollEntry& e) {
        return e.status == PollStatus::Archived;
    });
    if (it == polls_.end()) {
        it = std::find_if(polls_.begin(), polls_.end(), [](const PollEntry& e) {
            return e.status == PollStatus::Closed ||
                   e.status == PollStatus::Published ||
                   e.status == PollStatus::Cancelled;
        });
    }
    if (it == polls_.end()) {
        return false;
    }
    removeLocalOptions(it->poll_id);
    polls_.erase(it);
    return true;
}

bool PollRuntime::expireDeadlines(std::int64_t now_ms) {
    bool changed = false;
    for (auto& p : polls_) {
        if (p.status == PollStatus::Open && p.deadline_ms > 0 && now_ms >= p.deadline_ms) {
            p.status = p.publish_on_close ? PollStatus::Published : PollStatus::Closed;
            ++p.revision;
            ++room_rev_;
            state_dirty_ = true;
            immediate_broadcast_ = true;
            changed = true;
        }
    }
    return changed;
}

PollActionResult PollRuntime::createPoll(
    PollCreateSpec spec,
    std::string_view caller_identity,
    bool caller_is_authority,
    std::int64_t now_ms) {
    PollActionResult res;
    if (retired_) {
        res.error_code = "retired";
        return res;
    }
    if (handoverPending()) {
        res.error_code = "handover_pending";
        return res;
    }
    if (!caller_is_authority || caller_identity.empty()) {
        res.error_code = "unauthorized";
        return res;
    }
    std::string spec_err;
    if (!ValidateAndNormalizeCreateSpec(spec, &spec_err)) {
        res.error_code = spec_err.empty() ? "invalid_spec" : spec_err;
        return res;
    }

    (void)expireDeadlines(now_ms);

    if (polls_.size() >= kMaxPollsPerRoom && !evictOldestFinishedPoll()) {
        res.error_code = "room_poll_limit_reached";
        return res;
    }

    PollEntry entry;
    entry.poll_id = MakePollId(++next_poll_seq_);
    entry.revision = 1;
    entry.title = std::move(spec.title);
    entry.status = PollStatus::Open;
    entry.choice_mode = spec.choice_mode;
    entry.min_choices = spec.min_choices;
    entry.max_choices = spec.max_choices;
    entry.anonymous = spec.anonymous;
    entry.allow_change_vote = spec.allow_change_vote;
    entry.visibility = spec.visibility;
    entry.publish_on_close = spec.publish_on_close;
    entry.created_at_ms = now_ms;
    entry.deadline_ms = spec.duration_sec > 0
        ? (now_ms + static_cast<std::int64_t>(spec.duration_sec) * 1000LL)
        : 0;
    // Physical privacy isolation: do not store creator identity on anonymous polls.
    if (!entry.anonymous) {
        entry.creator_identity = std::string(caller_identity);
    }
    entry.option_texts = std::move(spec.options);
    entry.option_counts.assign(entry.option_texts.size(), 0);

    res.ok = true;
    res.poll_id = entry.poll_id;
    res.revision = entry.revision;

    polls_.push_back(std::move(entry));
    ++room_rev_;
    state_dirty_ = true;
    immediate_broadcast_ = true;
    return res;
}

PollActionResult PollRuntime::castVote(
    std::string_view poll_id,
    const std::vector<std::int32_t>& option_indices,
    std::string_view req_id,
    std::string_view caller_identity,
    std::int64_t now_ms) {
    PollActionResult res;
    res.poll_id = std::string(poll_id);
    if (retired_) {
        res.error_code = "retired";
        return res;
    }
    if (handoverPending()) {
        res.error_code = "handover_pending";
        return res;
    }
    if (caller_identity.empty() || poll_id.empty()) {
        res.error_code = "invalid_argument";
        return res;
    }

    (void)expireDeadlines(now_ms);

    PollEntry* entry = findPoll(poll_id);
    if (!entry) {
        res.error_code = "poll_not_found";
        return res;
    }

    std::uint64_t cached_rev = 0;
    std::vector<std::int32_t> cached_opts;
    if (!req_id.empty() &&
        idempotency_ring_.find(poll_id, caller_identity, req_id, cached_rev, cached_opts)) {
        res.ok = true;
        res.revision = cached_rev;
        res.idempotent_replay = true;
        res.my_options = lookupVoterOptions(*entry, caller_identity);
        if (res.my_options.empty()) {
            res.my_options = std::move(cached_opts);
        }
        return res;
    }

    if (entry->status != PollStatus::Open) {
        res.error_code = "poll_not_open";
        res.revision = entry->revision;
        return res;
    }

    std::vector<std::int32_t> canonical_options;
    if (!ValidateAndCanonicalizeChoiceIndices(
            option_indices,
            entry->choice_mode,
            entry->min_choices,
            entry->max_choices,
            static_cast<std::int32_t>(entry->option_texts.size()),
            canonical_options)) {
        res.error_code = "invalid_option_selection";
        return res;
    }

    if (entry->anonymous) {
        // Physical privacy isolation: immediately hash voter identity into irreversible
        // SHA-256(room_sid + ":" + voter_identity); never store caller_identity string.
        const auto token = ComputeAnonymousVoterTokenBytes(config_.room_sid, caller_identity);
        auto it = std::find_if(entry->anon_votes.begin(), entry->anon_votes.end(),
                               [&](const PollHandoverAnonEntry& e) {
                                   return e.voter_token == token;
                               });
        if (it != entry->anon_votes.end()) {
            if (!entry->allow_change_vote) {
                res.error_code = "already_voted";
                res.revision = entry->revision;
                return res;
            }
            for (const auto old_idx : it->options) {
                if (old_idx >= 0 && static_cast<std::size_t>(old_idx) < entry->option_counts.size()) {
                    --entry->option_counts[static_cast<std::size_t>(old_idx)];
                    --entry->total_votes;
                }
            }
            it->options = canonical_options;
        } else {
            entry->anon_votes.push_back(PollHandoverAnonEntry{token, canonical_options});
            ++entry->total_voters;
        }
    } else {
        auto it = std::find_if(entry->named_votes.begin(), entry->named_votes.end(),
                               [&](const PollHandoverNamedEntry& e) {
                                   return e.voter_identity == caller_identity;
                               });
        if (it != entry->named_votes.end()) {
            if (!entry->allow_change_vote) {
                res.error_code = "already_voted";
                res.revision = entry->revision;
                return res;
            }
            for (const auto old_idx : it->options) {
                if (old_idx >= 0 && static_cast<std::size_t>(old_idx) < entry->option_counts.size()) {
                    --entry->option_counts[static_cast<std::size_t>(old_idx)];
                    --entry->total_votes;
                }
            }
            it->options = canonical_options;
        } else {
            entry->named_votes.push_back(
                PollHandoverNamedEntry{std::string(caller_identity), canonical_options});
            ++entry->total_voters;
        }
    }

    for (const auto new_idx : canonical_options) {
        ++entry->option_counts[static_cast<std::size_t>(new_idx)];
        ++entry->total_votes;
    }

    ++entry->revision;
    ++room_rev_;
    state_dirty_ = true;

    if (!req_id.empty()) {
        idempotency_ring_.record(poll_id, caller_identity, req_id, entry->revision, canonical_options);
    }
    if (!config_.local_identity.empty() && caller_identity == config_.local_identity) {
        setLocalOptions(poll_id, canonical_options, entry->revision);
    }

    res.ok = true;
    res.revision = entry->revision;
    res.my_options = std::move(canonical_options);
    return res;
}

PollActionResult PollRuntime::managePoll(
    std::string_view poll_id,
    PollManageAction action,
    std::string_view caller_identity,
    bool caller_is_authority,
    std::int64_t now_ms) {
    PollActionResult res;
    res.poll_id = std::string(poll_id);
    if (retired_) {
        res.error_code = "retired";
        return res;
    }
    if (handoverPending()) {
        res.error_code = "handover_pending";
        return res;
    }
    if (!caller_is_authority || caller_identity.empty()) {
        res.error_code = "unauthorized";
        return res;
    }

    (void)expireDeadlines(now_ms);

    PollEntry* entry = findPoll(poll_id);
    if (!entry) {
        res.error_code = "poll_not_found";
        return res;
    }

    bool valid = false;
    switch (action) {
    case PollManageAction::Close:
        if (entry->status == PollStatus::Open) {
            entry->status = entry->publish_on_close ? PollStatus::Published : PollStatus::Closed;
            valid = true;
        }
        break;
    case PollManageAction::Publish:
        if (entry->status == PollStatus::Closed || entry->status == PollStatus::Open) {
            entry->status = PollStatus::Published;
            valid = true;
        }
        break;
    case PollManageAction::Unpublish:
        if (entry->status == PollStatus::Published) {
            entry->status = PollStatus::Closed;
            valid = true;
        }
        break;
    case PollManageAction::Cancel:
        if (entry->status == PollStatus::Open) {
            entry->status = PollStatus::Cancelled;
            valid = true;
        }
        break;
    case PollManageAction::Archive:
        if (entry->status == PollStatus::Closed ||
            entry->status == PollStatus::Published ||
            entry->status == PollStatus::Cancelled) {
            entry->status = PollStatus::Archived;
            valid = true;
        }
        break;
    }

    if (!valid) {
        res.error_code = "invalid_state_transition";
        res.revision = entry->revision;
        return res;
    }

    ++entry->revision;
    ++room_rev_;
    state_dirty_ = true;
    immediate_broadcast_ = true;

    res.ok = true;
    res.revision = entry->revision;
    return res;
}

std::string PollRuntime::handleCastRpc(
    std::string_view caller_identity,
    std::string_view raw_json,
    std::int64_t now_ms) {
    PollCastRpcResponse resp;
    if (!config_.local_is_host) {
        resp.error_code = "not_authority";
        return EncodeCastRpcResponse(resp);
    }
    bool unsupported = false;
    const auto req = DecodeCastRpcRequest(raw_json, unsupported);
    if (!req.has_value()) {
        resp.error_code = unsupported ? "unsupported" : "invalid_request";
        return EncodeCastRpcResponse(resp);
    }
    const PollActionResult res =
        castVote(req->poll_id, req->option_indices, req->req_id, caller_identity, now_ms);
    resp.ok = res.ok;
    resp.error_code = res.error_code;
    resp.poll_id = res.poll_id;
    resp.revision = res.revision;
    resp.my_options = res.my_options;
    return EncodeCastRpcResponse(resp);
}

std::string PollRuntime::handleManageRpc(
    std::string_view caller_identity,
    bool caller_is_cohost,
    std::string_view raw_json,
    std::int64_t now_ms) {
    PollManageRpcResponse resp;
    bool unsupported = false;
    auto req = DecodeManageRpcRequest(raw_json, unsupported);
    if (!req.has_value()) {
        resp.error_code = unsupported ? "unsupported" : "invalid_request";
        return EncodeManageRpcResponse(resp);
    }

    if (req->action == "handover_snapshot") {
        if (retired_ || req->handover_json.empty()) {
            resp.error_code = "unauthorized";
            return EncodeManageRpcResponse(resp);
        }
        if (!config_.local_is_host) {
            const bool awaitingWhileSuspended = config_.host_identity.empty() &&
                suspended_host_identity_ == config_.local_identity && !previous_host_identity_.empty();
            const auto &expected = awaitingWhileSuspended ? previous_host_identity_
                : (config_.host_identity.empty() ? suspended_host_identity_ : config_.host_identity);
            if (caller_identity.empty() || caller_identity != expected) {
                resp.error_code = "unauthorized";
                return EncodeManageRpcResponse(resp);
            }
            if (!DecodeHandoverSnapshotJson(req->handover_json).has_value()) {
                resp.error_code = "invalid_handover";
                return EncodeManageRpcResponse(resp);
            }
            // Peers can receive the snapshot before the host-change notification.
            pending_handover_json_ = std::move(req->handover_json);
            pending_handover_until_ms_ = now_ms + 10'000;
            resp.ok = true;
            resp.revision = room_rev_;
            return EncodeManageRpcResponse(resp);
        }
        if (!applyHandoverSnapshot(caller_identity, req->handover_json, now_ms)) {
            resp.error_code = "invalid_handover";
            return EncodeManageRpcResponse(resp);
        }
        resp.ok = true;
        resp.revision = room_rev_;
        return EncodeManageRpcResponse(resp);
    }

    if (!config_.local_is_host) {
        resp.error_code = "not_authority";
        return EncodeManageRpcResponse(resp);
    }

    const bool caller_authorized =
        (!config_.local_identity.empty() && caller_identity == config_.local_identity) ||
        caller_is_cohost;
    if (!caller_authorized) {
        resp.error_code = "unauthorized";
        return EncodeManageRpcResponse(resp);
    }

    if (req->action == "create") {
        if (!req->create_spec.has_value()) {
            resp.error_code = "missing_spec";
            return EncodeManageRpcResponse(resp);
        }
        const PollActionResult res = createPoll(*req->create_spec, caller_identity, true, now_ms);
        resp.ok = res.ok;
        resp.error_code = res.error_code;
        resp.poll_id = res.poll_id;
        resp.revision = res.revision;
        return EncodeManageRpcResponse(resp);
    }

    const auto action_opt = PollManageActionFromWire(req->action);
    if (!action_opt.has_value()) {
        resp.error_code = "unknown_action";
        return EncodeManageRpcResponse(resp);
    }

    const PollActionResult res = managePoll(req->poll_id, *action_opt, caller_identity, true, now_ms);
    resp.ok = res.ok;
    resp.error_code = res.error_code;
    resp.poll_id = res.poll_id;
    resp.revision = res.revision;
    return EncodeManageRpcResponse(resp);
}

std::optional<std::string> PollRuntime::handleSyncRpc(
    std::string_view caller_identity,
    bool caller_is_cohost,
    std::string_view raw_json,
    std::int64_t now_ms) {
    if (handoverPending()) return std::nullopt;
    if (retired_ || !config_.local_is_host || caller_identity.empty()) {
        return std::nullopt;
    }
    bool unsupported = false;
    const auto req = DecodeSyncRpcRequest(raw_json, unsupported);
    if (!req.has_value()) {
        PollSyncRpcResponse err;
        err.ok = false;
        err.error_code = unsupported ? "unsupported" : "invalid_request";
        return EncodeSyncRpcResponse(err);
    }

    (void)expireDeadlines(now_ms);

    const bool viewer_is_authority =
        (!config_.local_identity.empty() && caller_identity == config_.local_identity) ||
        caller_is_cohost;

    PollSyncRpcResponse resp;
    resp.ok = true;
    resp.authority_epoch = authority_epoch_;
    resp.room_rev = room_rev_;

    if (!req->detail_poll_id.empty()) {
        if (const PollEntry* target = findPoll(req->detail_poll_id)) {
            const auto viewer_opts = lookupVoterOptions(*target, caller_identity);
            const bool counts_visible =
                viewer_is_authority ||
                target->status == PollStatus::Published ||
                (target->visibility == PollResultVisibility::LivePublic) ||
                (target->visibility == PollResultVisibility::AfterVote && !viewer_opts.empty());

            // Physical privacy isolation: anonymous polls NEVER emit voter identities.
            if (!target->anonymous && counts_visible && req->detail_offset <= target->named_votes.size()) {
                resp.detail_poll_id = target->poll_id;
                resp.detail_total_voters = static_cast<std::uint32_t>(target->named_votes.size());
                const auto start = static_cast<std::size_t>(req->detail_offset);
                const auto fill_detail = [&](std::size_t end) {
                    resp.detail_has_more = end < target->named_votes.size();
                    resp.detail_option_voters.assign(target->option_texts.size(), {});
                    for (std::size_t i = start; i < end; ++i) {
                        const auto& vote = target->named_votes[i];
                        for (const auto opt : vote.options) {
                            if (opt >= 0 &&
                                static_cast<std::size_t>(opt) < resp.detail_option_voters.size()) {
                                resp.detail_option_voters[static_cast<std::size_t>(opt)]
                                    .push_back(vote.voter_identity);
                            }
                        }
                    }
                };
                auto count = (std::min)(kMaxDetailVotersPerPage, target->named_votes.size() - start);
                // Keep each voter's selections together when reducing the page to fit the RPC limit.
                for (;;) {
                    fill_detail(start + count);
                    resp.detail_next_offset = static_cast<std::uint32_t>(start + count);
                    if (auto encoded = EncodeSyncRpcResponse(resp)) return encoded;
                    if (count <= 1) return std::nullopt;
                    count /= 2;
                }
            }
        }
        resp.ok = false;
        resp.error_code = "detail_unavailable";
        return EncodeSyncRpcResponse(resp);
    }

    for (const auto& entry : polls_) {
        resp.polls.push_back(makeViewForViewer(entry, caller_identity, viewer_is_authority));
        auto my_opts = lookupVoterOptions(entry, caller_identity);
        if (!my_opts.empty()) {
            resp.my_votes.emplace_back(entry.poll_id, std::move(my_opts));
        }
    }

    auto encoded = EncodeSyncRpcResponse(resp);
    if (encoded.has_value()) {
        return encoded;
    }

    // Keep poll state synchronization within the wire limit by dropping inline samples.
    for (auto& p : resp.polls) {
        for (auto& o : p.options) {
            o.voters.clear();
        }
    }
    return EncodeSyncRpcResponse(resp);
}

std::optional<std::string> PollRuntime::buildDiscoverPacket(std::int64_t now_ms) {
    if (retired_ || config_.local_is_host) {
        return std::nullopt;
    }
    if (last_discover_sent_ms_ >= 0 && now_ms - last_discover_sent_ms_ < kDiscoverThrottleMs) {
        return std::nullopt;
    }
    last_discover_sent_ms_ = now_ms;
    return EncodeDiscoverPacket();
}

std::optional<std::string> PollRuntime::onInboundDiscover(
    std::string_view sender_identity,
    std::string_view raw_json,
    std::int64_t now_ms) {
    if (handoverPending()) return std::nullopt;
    if (retired_ || !config_.local_is_host || sender_identity.empty()) {
        return std::nullopt;
    }
    if (!DecodeDiscoverPacket(raw_json)) {
        return std::nullopt;
    }
    if (last_discover_reply_ms_ >= 0 && now_ms - last_discover_reply_ms_ < 200) {
        return std::nullopt;
    }
    last_discover_reply_ms_ = now_ms;
    (void)expireDeadlines(now_ms);
    return buildStateBroadcastJson();
}

bool PollRuntime::onInboundState(
    std::string_view sender_identity,
    std::string_view raw_json,
    std::int64_t /*now_ms*/) {
    if (retired_ || config_.local_is_host || sender_identity.empty()) {
        return false;
    }
    if (sender_identity != config_.host_identity) {
        return false;
    }
    const auto pkt = DecodeStateTopicPacket(raw_json);
    if (!pkt.has_value()) {
        return false;
    }

    const bool newer =
        (room_rev_ == 0 && authority_epoch_ == 0 && polls_.empty()) ||
        (pkt->authority_epoch > authority_epoch_) ||
        (pkt->authority_epoch == authority_epoch_ && pkt->room_rev > room_rev_);
    if (!newer) {
        return false;
    }

    authority_epoch_ = pkt->authority_epoch;
    room_rev_ = pkt->room_rev;
    replacePublicPolls(pkt->polls);
    return true;
}

void PollRuntime::replacePublicPolls(const std::vector<PollView>& views) {
    polls_.clear();
    polls_.reserve(views.size());

    for (const auto& pv : views) {
        PollEntry entry;
        entry.poll_id = pv.poll_id;
        entry.revision = pv.revision;
        entry.title = pv.title;
        entry.status = pv.status;
        entry.choice_mode = pv.choice_mode;
        entry.min_choices = pv.min_choices;
        entry.max_choices = pv.max_choices;
        entry.anonymous = pv.anonymous;
        entry.allow_change_vote = pv.allow_change_vote;
        entry.visibility = pv.visibility;
        entry.publish_on_close = pv.publish_on_close;
        entry.created_at_ms = pv.created_at_ms;
        entry.deadline_ms = pv.deadline_ms;
        if (!pv.anonymous) {
            entry.creator_identity = pv.creator_identity;
        }
        entry.total_voters = pv.total_voters;
        entry.total_votes = pv.counts_visible ? pv.total_votes : 0;

        entry.option_texts.reserve(pv.options.size());
        entry.option_counts.reserve(pv.options.size());
        entry.replica_sample_voters.resize(pv.options.size());
        for (std::size_t i = 0; i < pv.options.size(); ++i) {
            entry.option_texts.push_back(pv.options[i].text);
            entry.option_counts.push_back(pv.counts_visible ? pv.options[i].count : 0);
            if (!pv.anonymous && pv.counts_visible) {
                entry.replica_sample_voters[i] = pv.options[i].voters;
            }
        }
        polls_.push_back(std::move(entry));
    }
    std::erase_if(local_my_votes_, [this](const LocalVoteEntry& vote) {
        return !findPoll(vote.poll_id);
    });
}

void PollRuntime::applyLocalCastResponse(const PollCastRpcResponse& resp) {
    if (retired_ || config_.local_is_host || !resp.ok || !findPoll(resp.poll_id)) {
        return;
    }
    setLocalOptions(resp.poll_id, resp.my_options, resp.revision);
}

void PollRuntime::applySyncResponse(const PollSyncRpcResponse& resp) {
    if (retired_ || config_.local_is_host || !resp.ok) {
        return;
    }
    if (resp.authority_epoch < authority_epoch_) {
        return;
    }
    if (resp.authority_epoch == authority_epoch_ && resp.room_rev < room_rev_) {
        return;
    }
    authority_epoch_ = resp.authority_epoch;
    room_rev_ = resp.room_rev;
    replacePublicPolls(resp.polls);

    // A sync describes this member at each poll's revision, even when the
    // public broadcast for that room revision has already arrived.
    for (const auto& poll : polls_) {
        const auto mine = std::find_if(resp.my_votes.begin(), resp.my_votes.end(),
            [&](const auto& vote) { return vote.first == poll.poll_id; });
        setLocalOptions(poll.poll_id, mine == resp.my_votes.end() ? std::vector<std::int32_t>{} : mine->second,
                        poll.revision);
    }
}

std::optional<std::string> PollRuntime::exportHandoverSnapshotJson() const {
    if (handoverPending()) return std::nullopt;
    PollHandoverSnapshot snap;
    snap.version = kProtocolVersion;
    snap.authority_epoch = authority_epoch_;
    snap.room_rev = room_rev_;
    snap.next_poll_seq = next_poll_seq_;

    for (const auto& entry : polls_) {
        PollHandoverPollRecord rec;
        rec.view = makeViewForViewer(entry, config_.local_identity, true);
        if (entry.anonymous) {
            rec.anon_votes = entry.anon_votes;
            rec.view.creator_identity.clear();
        } else {
            rec.named_votes = entry.named_votes;
        }
        snap.polls.push_back(std::move(rec));
    }
    return EncodeHandoverSnapshotJson(snap);
}

bool PollRuntime::applyHandoverSnapshot(
    std::string_view sender_identity,
    std::string_view raw_handover_json,
    std::int64_t now_ms) {
    if (retired_ || !config_.local_is_host || sender_identity.empty()) {
        return false;
    }
    if (sender_identity != previous_host_identity_) {
        return false;
    }

    const auto snap = DecodeHandoverSnapshotJson(raw_handover_json);
    if (!snap.has_value() ||
        snap->authority_epoch == (std::numeric_limits<std::uint64_t>::max)() ||
        snap->room_rev == (std::numeric_limits<std::uint64_t>::max)() ||
        snap->authority_epoch + 1 < authority_epoch_ ||
        (snap->authority_epoch + 1 == authority_epoch_ && snap->room_rev + 1 < room_rev_)) {
        return false;
    }

    polls_.clear();
    previous_host_identity_.clear();
    polls_.reserve(snap->polls.size());
    next_poll_seq_ = (std::max)(next_poll_seq_, snap->next_poll_seq);
    authority_epoch_ = (std::max)(authority_epoch_, snap->authority_epoch + 1);
    room_rev_ = (std::max)(room_rev_, snap->room_rev) + 1;

    for (const auto& rec : snap->polls) {
        PollEntry entry;
        entry.poll_id = rec.view.poll_id;
        entry.revision = rec.view.revision;
        entry.title = rec.view.title;
        entry.status = rec.view.status;
        entry.choice_mode = rec.view.choice_mode;
        entry.min_choices = rec.view.min_choices;
        entry.max_choices = rec.view.max_choices;
        entry.anonymous = rec.view.anonymous;
        entry.allow_change_vote = rec.view.allow_change_vote;
        entry.visibility = rec.view.visibility;
        entry.publish_on_close = rec.view.publish_on_close;
        entry.created_at_ms = rec.view.created_at_ms;
        entry.deadline_ms = rec.view.deadline_ms;
        if (!rec.view.anonymous) {
            entry.creator_identity = rec.view.creator_identity;
        }
        entry.option_texts.reserve(rec.view.options.size());
        entry.option_counts.assign(rec.view.options.size(), 0);
        for (const auto& o : rec.view.options) {
            entry.option_texts.push_back(o.text);
        }

        if (entry.anonymous) {
            // Recompute counts from the irreversible SHA-256(room_sid:voter) token ledger.
            entry.anon_votes = rec.anon_votes;
            entry.total_voters = static_cast<std::int32_t>(entry.anon_votes.size());
            for (const auto& av : entry.anon_votes) {
                for (const auto idx : av.options) {
                    if (idx >= 0 && static_cast<std::size_t>(idx) < entry.option_counts.size()) {
                        ++entry.option_counts[static_cast<std::size_t>(idx)];
                        ++entry.total_votes;
                    }
                }
            }
        } else {
            entry.named_votes = rec.named_votes;
            entry.total_voters = static_cast<std::int32_t>(entry.named_votes.size());
            for (const auto& nv : entry.named_votes) {
                for (const auto idx : nv.options) {
                    if (idx >= 0 && static_cast<std::size_t>(idx) < entry.option_counts.size()) {
                        ++entry.option_counts[static_cast<std::size_t>(idx)];
                        ++entry.total_votes;
                    }
                }
            }
        }
        polls_.push_back(std::move(entry));
    }

    (void)expireDeadlines(now_ms);
    state_dirty_ = true;
    immediate_broadcast_ = true;
    return true;
}

PollTickResult PollRuntime::tick(std::int64_t now_ms) {
    PollTickResult result;
    if (retired_ || handoverPending()) {
        return result;
    }

    if (config_.local_is_host) {
        (void)expireDeadlines(now_ms);
        if (state_dirty_) {
            const bool window_elapsed =
                last_state_broadcast_ms_ < 0 ||
                (now_ms - last_state_broadcast_ms_ >= kStateCoalesceWindowMs);
            if (immediate_broadcast_ || window_elapsed) {
                result.broadcast_state_json = buildStateBroadcastJson();
                result.state_changed = true;
                state_dirty_ = false;
                immediate_broadcast_ = false;
                last_state_broadcast_ms_ = now_ms;
            }
        }
    }
    return result;
}

PollView PollRuntime::makeBroadcastView(const PollEntry& entry) const {
    PollView view;
    view.poll_id = entry.poll_id;
    view.revision = entry.revision;
    view.title = entry.title;
    view.status = entry.status;
    view.choice_mode = entry.choice_mode;
    view.min_choices = entry.min_choices;
    view.max_choices = entry.max_choices;
    view.anonymous = entry.anonymous;
    view.allow_change_vote = entry.allow_change_vote;
    view.visibility = entry.visibility;
    view.publish_on_close = entry.publish_on_close;
    view.created_at_ms = entry.created_at_ms;
    view.deadline_ms = entry.deadline_ms;
    if (!entry.anonymous) {
        view.creator_identity = entry.creator_identity;
    }
    view.total_voters = entry.total_voters;

    // Network-level redaction: HostOnlyUntilPublished NEVER emits counts in room broadcast
    // until status == Published.
    const bool counts_visible =
        (entry.visibility != PollResultVisibility::HostOnlyUntilPublished) ||
        (entry.status == PollStatus::Published);
    view.counts_visible = counts_visible;
    view.total_votes = counts_visible ? entry.total_votes : 0;

    view.options.resize(entry.option_texts.size());
    for (std::size_t i = 0; i < entry.option_texts.size(); ++i) {
        PollOptionView& ov = view.options[i];
        ov.index = static_cast<std::int32_t>(i);
        ov.text = entry.option_texts[i];
        if (counts_visible) {
            ov.count = entry.option_counts[i];
            ov.percentage = ComputePercentage(ov.count, entry.total_voters);
        }
    }

    if (counts_visible && !entry.anonymous) {
        if (!entry.named_votes.empty()) {
            for (const auto& nv : entry.named_votes) {
                for (const auto idx : nv.options) {
                    if (idx >= 0 && static_cast<std::size_t>(idx) < view.options.size()) {
                        auto& voters = view.options[static_cast<std::size_t>(idx)].voters;
                        if (voters.size() < kMaxInlineVotersPerOption) {
                            voters.push_back(nv.voter_identity);
                        }
                    }
                }
            }
        } else if (entry.replica_sample_voters.size() == view.options.size()) {
            for (std::size_t i = 0; i < view.options.size(); ++i) {
                view.options[i].voters = entry.replica_sample_voters[i];
            }
        }
    }
    return view;
}

PollView PollRuntime::makeViewForViewer(
    const PollEntry& entry,
    std::string_view viewer_identity,
    bool viewer_is_authority) const {
    PollView view;
    view.poll_id = entry.poll_id;
    view.revision = entry.revision;
    view.title = entry.title;
    view.status = entry.status;
    view.choice_mode = entry.choice_mode;
    view.min_choices = entry.min_choices;
    view.max_choices = entry.max_choices;
    view.anonymous = entry.anonymous;
    view.allow_change_vote = entry.allow_change_vote;
    view.visibility = entry.visibility;
    view.publish_on_close = entry.publish_on_close;
    view.created_at_ms = entry.created_at_ms;
    view.deadline_ms = entry.deadline_ms;
    if (!entry.anonymous) {
        view.creator_identity = entry.creator_identity;
    }
    view.total_voters = entry.total_voters;

    if (!viewer_identity.empty()) {
        if (config_.local_is_host && !handoverPending()) {
            view.my_options = lookupVoterOptions(entry, viewer_identity);
        } else if (viewer_identity == config_.local_identity) {
            view.my_options = lookupLocalOptions(entry.poll_id);
        }
    }

    bool counts_visible = false;
    if (viewer_is_authority) {
        counts_visible = true;
    } else if (entry.status == PollStatus::Published) {
        counts_visible = true;
    } else if (entry.visibility == PollResultVisibility::LivePublic) {
        counts_visible = true;
    } else if (entry.visibility == PollResultVisibility::AfterVote) {
        counts_visible = !view.my_options.empty();
    } else { // HostOnlyUntilPublished
        counts_visible = false;
    }

    view.counts_visible = counts_visible;
    view.total_votes = counts_visible ? entry.total_votes : 0;

    view.options.resize(entry.option_texts.size());
    for (std::size_t i = 0; i < entry.option_texts.size(); ++i) {
        PollOptionView& ov = view.options[i];
        ov.index = static_cast<std::int32_t>(i);
        ov.text = entry.option_texts[i];
        if (counts_visible) {
            ov.count = entry.option_counts[i];
            ov.percentage = ComputePercentage(ov.count, entry.total_voters);
        }
    }

    if (counts_visible && !entry.anonymous) {
        if (!entry.named_votes.empty()) {
            for (const auto& nv : entry.named_votes) {
                for (const auto idx : nv.options) {
                    if (idx >= 0 && static_cast<std::size_t>(idx) < view.options.size()) {
                        view.options[static_cast<std::size_t>(idx)].voters.push_back(nv.voter_identity);
                    }
                }
            }
        } else if (entry.replica_sample_voters.size() == view.options.size()) {
            for (std::size_t i = 0; i < view.options.size(); ++i) {
                view.options[i].voters = entry.replica_sample_voters[i];
            }
        }
    }
    return view;
}

std::optional<std::string> PollRuntime::buildStateBroadcastJson() const {
    if (handoverPending()) return std::nullopt;
    PollStatePacket pkt;
    pkt.version = kProtocolVersion;
    pkt.authority_epoch = authority_epoch_;
    pkt.room_rev = room_rev_;
    pkt.polls.reserve(polls_.size());
    for (const auto& entry : polls_) {
        pkt.polls.push_back(makeBroadcastView(entry));
    }
    return EncodeStateTopicPacket(pkt);
}

std::string PollRuntime::buildLocalStateJson() const {
    Json obj = Json::object();
    obj["v"] = kProtocolVersion;
    obj["epoch"] = authority_epoch_;
    obj["room_rev"] = room_rev_;
    obj["local_is_host"] = config_.local_is_host && !handoverPending();
    obj["handover_pending"] = handoverPending();
    obj["local_is_authority"] = localIsAuthority();

    Json arr = Json::array();
    for (const auto& entry : polls_) {
        const PollView view = makeViewForViewer(entry, config_.local_identity, localIsAuthority());
        Json p = Json::object();
        p["poll_id"] = view.poll_id;
        p["rev"] = view.revision;
        p["title"] = view.title;
        p["status"] = PollStatusToString(view.status);
        p["status_code"] = static_cast<std::int32_t>(view.status);
        p["choice_mode"] = static_cast<std::int32_t>(view.choice_mode);
        p["min_choices"] = view.min_choices;
        p["max_choices"] = view.max_choices;
        p["anonymous"] = view.anonymous;
        p["allow_change_vote"] = view.allow_change_vote;
        p["visibility"] = static_cast<std::int32_t>(view.visibility);
        p["publish_on_close"] = view.publish_on_close;
        p["created_at_ms"] = view.created_at_ms;
        p["deadline_ms"] = view.deadline_ms;
        if (!view.anonymous && !view.creator_identity.empty()) {
            p["creator_identity"] = view.creator_identity;
        }
        p["total_voters"] = view.total_voters;
        p["total_votes"] = view.total_votes;
        p["counts_visible"] = view.counts_visible;
        p["has_voted"] = !view.my_options.empty();
        p["my_options"] = view.my_options;

        Json opts = Json::array();
        for (const auto& ov : view.options) {
            Json o = Json::object();
            o["index"] = ov.index;
            o["text"] = ov.text;
            o["count"] = ov.count;
            o["percentage"] = ov.percentage;
            if (!view.anonymous && view.counts_visible) {
                o["voters"] = ov.voters;
            }
            opts.push_back(std::move(o));
        }
        p["options"] = std::move(opts);
        arr.push_back(std::move(p));
    }
    obj["polls"] = std::move(arr);
    return obj.dump();
}

std::optional<std::string> PollRuntime::exportPollSnapshot(
    std::string_view poll_id,
    PollExportFormat format) const {
    const PollEntry* entry = findPoll(poll_id);
    if (!entry) {
        return std::nullopt;
    }
    const PollView view = makeViewForViewer(*entry, config_.local_identity, localIsAuthority());
    return ExportPollSnapshot(view, format);
}

std::optional<PollView> PollRuntime::getPollViewForLocal(std::string_view poll_id) const {
    const PollEntry* entry = findPoll(poll_id);
    if (!entry) {
        return std::nullopt;
    }
    return makeViewForViewer(*entry, config_.local_identity, localIsAuthority());
}

void PollRuntime::retire() noexcept {
    pending_handover_json_.clear();
    retired_ = true;
    std::vector<PollEntry>{}.swap(polls_);
    std::vector<LocalVoteEntry>{}.swap(local_my_votes_);
    idempotency_ring_.clearAndShrink();
}

} // namespace cohavora::poll
