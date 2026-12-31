// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace livekit::telemetry::frame_trace {

inline constexpr std::size_t kMaxSnapshotJsonBytes = 128u * 1024u;
inline constexpr std::size_t kMaxPeers = 64u;
inline constexpr std::size_t kMaxTracks = 32u;
inline constexpr std::int64_t kMaxLatencyAbsUs = 3'600'000'000LL;

inline constexpr std::array<const char*, 16> kStageKeys = {
    "rtcPreprocessUs",
    "encoderWaitUs",
    "encodeUs",
    "encodeToTrailerUs",
    "trailerToFirstRtpUs",
    "networkOneWayUs",
    "rxSpanUs",
    "lastRtpToTrailerUs",
    "trailerToDecodeUs",
    "decodeUs",
    "decodeDeliveryUs",
    "renderQueueUs",
    "rxTrailerToSubmitUs",
    "submitToDisplayUs",
    "e2eCaptureToSubmitUs",
    "e2eCaptureToDisplayUs",
};

inline constexpr std::array<const char*, 11> kCounterKeys = {
    "txSentBatches",
    "txSentFrames",
    "txDroppedCaptureOverwrite",
    "txDroppedCapacity",
    "txBudgetDropped",
    "rxTrailersSeen",
    "rxMatched",
    "rxMissingTrailer",
    "rxMissingTx",
    "rxExpired",
    "recorderDropped",
};

inline constexpr std::array<const char*, 8> kPresentationStatusNames = {
    "pending",
    "confirmed",
    "superseded",
    "disjoint",
    "occluded",
    "timeout",
    "unsupported",
    "reset",
};

inline constexpr std::array<const char*, 6> kUnavailableStageNames = {
    "camera_sensor",
    "nic_egress_pacer",
    "sfu_split",
    "jitter_buffer_exclusive",
    "gpu_execution",
    "display_photons",
};

inline bool IsSafeOpaqueSid(std::string_view value) noexcept {
    if (value.empty() || value.size() > 64u) {
        return false;
    }
    for (unsigned char c : value) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

inline std::optional<std::string_view> AllowlistMode(std::string_view v) noexcept {
    if (v == "off") return std::string_view{"off"};
    if (v == "normal") return std::string_view{"normal"};
    if (v == "diagnostic") return std::string_view{"diagnostic"};
    return std::nullopt;
}

inline std::string_view AllowlistTrailerGate(std::string_view v) noexcept {
    constexpr std::array<std::string_view, 7> kAllowed = {
        "disabled",
        "open",
        "open_sfu_verified",
        "blocked_no_local_trailer",
        "blocked_no_track_frame_id",
        "blocked_no_capable_peer",
        "blocked_mixed_client",
    };
    for (const auto item : kAllowed) {
        if (v == item) {
            return item;
        }
    }
    return "disabled";
}

inline std::string_view AllowlistClockState(std::string_view v) noexcept {
    constexpr std::array<std::string_view, 5> kAllowed = {
        "warming_up",
        "valid",
        "uncertain",
        "stale",
        "invalid",
    };
    for (const auto item : kAllowed) {
        if (v == item) {
            return item;
        }
    }
    return "invalid";
}

inline std::string_view AllowlistPresentationStatus(std::string_view v) noexcept {
    for (const auto* item : kPresentationStatusNames) {
        if (v == item) {
            return item;
        }
    }
    return "unsupported";
}

inline std::string_view AllowlistPresentationSource(std::string_view v) noexcept {
    constexpr std::array<std::string_view, 5> kAllowed = {
        "none",
        "dxgi_frame_statistics",
        "wayland_presentation_time",
        "metal_presented_time",
        "external_native",
    };
    for (const auto item : kAllowed) {
        if (v == item) {
            return item;
        }
    }
    return "none";
}

inline std::string_view DefaultStageKind(std::string_view stage_key) noexcept {
    if (stage_key == "submitToDisplayUs") {
        return "estimated_native_presentation";
    }
    if (stage_key == "networkOneWayUs" ||
        stage_key == "e2eCaptureToSubmitUs" ||
        stage_key == "e2eCaptureToDisplayUs") {
        return "estimated";
    }
    return "measured";
}

inline std::string_view AllowlistStageKind(
        std::string_view v, std::string_view stage_key) noexcept {
    if (v == "measured") return "measured";
    if (v == "estimated") return "estimated";
    if (v == "estimated_native_presentation") return "estimated_native_presentation";
    return DefaultStageKind(stage_key);
}

inline std::uint64_t ReadUnsigned(
        const nlohmann::json& obj,
        const char* key,
        std::uint64_t def = 0,
        std::uint64_t max_val = (std::numeric_limits<std::uint64_t>::max)()) noexcept {
    if (!obj.is_object()) {
        return def;
    }
    const auto it = obj.find(key);
    if (it == obj.end() || it->is_boolean() || it->is_null()) {
        return def;
    }
    std::uint64_t parsed = def;
    if (it->is_number_unsigned()) {
        parsed = it->get<std::uint64_t>();
    } else if (it->is_number_integer()) {
        const auto signed_val = it->get<std::int64_t>();
        if (signed_val < 0) {
            return def;
        }
        parsed = static_cast<std::uint64_t>(signed_val);
    } else {
        return def;
    }
    return (std::min)(parsed, max_val);
}

inline bool ReadBool(
        const nlohmann::json& obj, const char* key, bool def = false) noexcept {
    if (!obj.is_object()) {
        return def;
    }
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_boolean()) {
        return def;
    }
    return it->get<bool>();
}

inline std::optional<std::int64_t> ReadSignedOpt(
        const nlohmann::json& obj, const char* key) noexcept {
    if (!obj.is_object()) {
        return std::nullopt;
    }
    const auto it = obj.find(key);
    if (it == obj.end() || it->is_boolean() || it->is_null()) {
        return std::nullopt;
    }
    std::int64_t val = 0;
    if (it->is_number_integer()) {
        val = it->get<std::int64_t>();
    } else if (it->is_number_unsigned()) {
        const auto u = it->get<std::uint64_t>();
        if (u > static_cast<std::uint64_t>(kMaxLatencyAbsUs)) {
            return std::nullopt;
        }
        val = static_cast<std::int64_t>(u);
    } else {
        return std::nullopt;
    }
    if (val < -kMaxLatencyAbsUs || val > kMaxLatencyAbsUs) {
        return std::nullopt;
    }
    return val;
}

inline std::string ReadStringField(
        const nlohmann::json& obj, const char* key) {
    if (!obj.is_object()) {
        return {};
    }
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_string()) {
        return {};
    }
    return it->get<std::string>();
}

// All non-track fields are bounded (including at most 64 validated peer SIDs).
// Drop whole records from the lowest priority end, never bytes from a JSON string.
inline std::string SerializeBoundedSnapshot(
        nlohmann::json& out, const std::vector<std::string>& ordered_tracks) {
    auto& tracks = out.at("tracks");
    const auto total = (std::max)(ReadUnsigned(out, "tracksTotal"),
                                  static_cast<std::uint64_t>(tracks.size()));
    out["tracksTotal"] = total;
    std::size_t kept = ordered_tracks.size();
    for (;;) {
        out["tracksOmitted"] = total - tracks.size();
        auto bytes = out.dump();
        if (bytes.size() <= kMaxSnapshotJsonBytes) {
            return bytes;
        }
        if (kept == 0) {
            return {};
        }
        tracks.erase(ordered_tracks[--kept]);
    }
}

/// Reconstructs a strictly positive-schema sanitized FrameTrace JSON object.
/// Returns nullptr if `raw` is empty, oversized, malformed, or omits/corrupts `mode`.
inline nlohmann::json SanitizeFrameTraceSnapshotJson(std::string_view raw) {
    if (raw.empty() || raw.size() > kMaxSnapshotJsonBytes) {
        return nullptr;
    }
    const nlohmann::json parsed = nlohmann::json::parse(raw, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
        return nullptr;
    }

    if (const auto vit = parsed.find("version"); vit != parsed.end()) {
        if (vit->is_boolean() || !(vit->is_number_unsigned() || vit->is_number_integer())) {
            return nullptr;
        }
        const auto ver = ReadUnsigned(parsed, "version", 0u);
        if (ver != 1u) {
            return nullptr;
        }
    }

    const auto mode_str = ReadStringField(parsed, "mode");
    const auto mode_ok = AllowlistMode(mode_str);
    if (!mode_ok) {
        return nullptr;
    }

    nlohmann::json out = nlohmann::json::object();
    out["version"] = 1u;
    out["mode"] = std::string(*mode_ok);
    out["diagnosticRemainingMs"] = ReadUnsigned(parsed, "diagnosticRemainingMs", 0u, 86'400'000u);
    out["trailerGate"] = std::string(AllowlistTrailerGate(ReadStringField(parsed, "trailerGate")));

    nlohmann::json counters = nlohmann::json::object();
    const nlohmann::json empty_obj = nlohmann::json::object();
    const auto counters_it = parsed.find("counters");
    const nlohmann::json& raw_counters =
        (counters_it != parsed.end() && counters_it->is_object()) ? *counters_it : empty_obj;
    for (const auto* key : kCounterKeys) {
        counters[key] = ReadUnsigned(raw_counters, key, 0u);
    }
    out["counters"] = std::move(counters);

    auto peer_count = ReadUnsigned(parsed, "peersTotal");
    nlohmann::json peers_out = nlohmann::json::object();
    if (const auto peers_it = parsed.find("peers");
        peers_it != parsed.end() && peers_it->is_object()) {
        std::vector<std::string> sids;
        sids.reserve((std::min)(peers_it->size(), kMaxPeers));
        for (auto it = peers_it->begin(); it != peers_it->end(); ++it) {
            if (IsSafeOpaqueSid(it.key()) && it.value().is_object()) {
                sids.push_back(it.key());
            }
        }
        peer_count = (std::max)(peer_count, static_cast<std::uint64_t>(sids.size()));
        std::sort(sids.begin(), sids.end());
        if (sids.size() > kMaxPeers) {
            sids.resize(kMaxPeers);
        }
        for (const auto& sid : sids) {
            const auto& p = peers_it->at(sid);
            peers_out[sid] = {
                {"capKnown", ReadBool(p, "capKnown", false)},
                {"ft", ReadBool(p, "ft", false)},
                {"rx", ReadBool(p, "rx", false)},
                {"clk", ReadBool(p, "clk", false)},
                {"pres", ReadBool(p, "pres", false)},
                {"clockState", std::string(AllowlistClockState(ReadStringField(p, "clockState")))},
                {"clockUncertaintyUs", ReadUnsigned(p, "clockUncertaintyUs", 0u, static_cast<std::uint64_t>(kMaxLatencyAbsUs))},
                {"acceptedClockSamples", ReadUnsigned(p, "acceptedClockSamples", 0u)},
            };
        }
    }
    out["peersTotal"] = peer_count;
    out["peersOmitted"] = peer_count - peers_out.size();
    out["peers"] = std::move(peers_out);

    auto track_count = ReadUnsigned(parsed, "tracksTotal");
    nlohmann::json tracks_out = nlohmann::json::object();
    if (const auto tracks_it = parsed.find("tracks");
        tracks_it != parsed.end() && tracks_it->is_object()) {
        std::vector<std::string> sids;
        sids.reserve((std::min)(tracks_it->size(), kMaxTracks));
        for (auto it = tracks_it->begin(); it != tracks_it->end(); ++it) {
            if (IsSafeOpaqueSid(it.key()) && it.value().is_object()) {
                sids.push_back(it.key());
            }
        }
        track_count = (std::max)(track_count, static_cast<std::uint64_t>(sids.size()));
        if (sids.size() > kMaxTracks) {
            const auto priority = [&](const auto& sid) {
                const auto& track = tracks_it->at(sid);
                return ReadBool(track, "tracked") ? 2 : ReadBool(track, "active") ? 1 : 0;
            };
            std::stable_sort(sids.begin(), sids.end(), [&](const auto& a, const auto& b) {
                return priority(a) > priority(b);
            });
            sids.resize(kMaxTracks);
        }
        for (const auto& sid : sids) {
            const auto& t = tracks_it->at(sid);
            auto psid = ReadStringField(t, "participantSid");
            if (!IsSafeOpaqueSid(psid)) {
                psid.clear();
            }

            nlohmann::json pres_counts = nlohmann::json::object();
            const auto pc_it = t.find("presentationCounts");
            const nlohmann::json& raw_pc =
                (pc_it != t.end() && pc_it->is_object()) ? *pc_it : empty_obj;
            for (const auto* status_name : kPresentationStatusNames) {
                pres_counts[status_name] = ReadUnsigned(raw_pc, status_name, 0u);
            }

            nlohmann::json stages_out = nlohmann::json::object();
            const auto st_it = t.find("stages");
            const nlohmann::json& raw_stages =
                (st_it != t.end() && st_it->is_object()) ? *st_it : empty_obj;
            for (const auto* stage_key : kStageKeys) {
                const auto s_it = raw_stages.find(stage_key);
                if (s_it != raw_stages.end() && s_it->is_object()) {
                    const auto& st = *s_it;
                    const auto kind = std::string(
                        AllowlistStageKind(ReadStringField(st, "kind"), stage_key));
                    const auto n = ReadUnsigned(st, "n", 0u);
                    const auto p50 = ReadSignedOpt(st, "p50Us");
                    const auto p95 = ReadSignedOpt(st, "p95Us");
                    const auto p99 = ReadSignedOpt(st, "p99Us");
                    if (n > 0u && (p50 || p95 || p99)) {
                        stages_out[stage_key] = {
                            {"kind", kind},
                            {"n", n},
                            {"p50Us", p50 ? nlohmann::json(*p50) : nlohmann::json(nullptr)},
                            {"p95Us", p95 ? nlohmann::json(*p95) : nlohmann::json(nullptr)},
                            {"p99Us", p99 ? nlohmann::json(*p99) : nlohmann::json(nullptr)},
                        };
                    } else {
                        stages_out[stage_key] = {
                            {"kind", kind},
                            {"n", 0u},
                            {"p50Us", nullptr},
                            {"p95Us", nullptr},
                            {"p99Us", nullptr},
                        };
                    }
                } else {
                    stages_out[stage_key] = {
                        {"kind", std::string(DefaultStageKind(stage_key))},
                        {"n", 0u},
                        {"p50Us", nullptr},
                        {"p95Us", nullptr},
                        {"p99Us", nullptr},
                    };
                }
            }

            nlohmann::json latest_out = nullptr;
            if (const auto lf_it = t.find("latestFrame");
                lf_it != t.end() && lf_it->is_object()) {
                const auto& lf = *lf_it;
                const auto opt_num = [](const std::optional<std::int64_t>& v) {
                    return v ? nlohmann::json(*v) : nlohmann::json(nullptr);
                };
                latest_out = {
                    {"frameId", ReadUnsigned(lf, "frameId", 0u)},
                    {"clockState", std::string(AllowlistClockState(ReadStringField(lf, "clockState")))},
                    {"clockUncertaintyUs", ReadUnsigned(lf, "clockUncertaintyUs", 0u, static_cast<std::uint64_t>(kMaxLatencyAbsUs))},
                    {"e2eUncertaintyUs", ReadUnsigned(lf, "e2eUncertaintyUs", 0u, static_cast<std::uint64_t>(kMaxLatencyAbsUs))},
                    {"networkUncertaintyUs", ReadUnsigned(lf, "networkUncertaintyUs", 0u, static_cast<std::uint64_t>(kMaxLatencyAbsUs))},
                    {"presentationStatus", std::string(AllowlistPresentationStatus(ReadStringField(lf, "presentationStatus")))},
                    {"presentationSource", std::string(AllowlistPresentationSource(ReadStringField(lf, "presentationSource")))},
                    {"presentId", ReadUnsigned(lf, "presentId", 0u)},
                    {"rxPkts", ReadUnsigned(lf, "rxPkts", 0u)},
                    {"txPkts", ReadUnsigned(lf, "txPkts", 0u)},
                    {"e2eCaptureToSubmitUs", opt_num(ReadSignedOpt(lf, "e2eCaptureToSubmitUs"))},
                    {"e2eCaptureToDisplayUs", opt_num(ReadSignedOpt(lf, "e2eCaptureToDisplayUs"))},
                    {"submitToDisplayUs", opt_num(ReadSignedOpt(lf, "submitToDisplayUs"))},
                    {"networkOneWayUs", opt_num(ReadSignedOpt(lf, "networkOneWayUs"))},
                };
            }

            tracks_out[sid] = {
                {"participantSid", std::move(psid)},
                {"tracked", ReadBool(t, "tracked", false)},
                {"active", ReadBool(t, "active", ReadBool(t, "tracked"))},
                {"trailerStripped", ReadBool(t, "trailerStripped", false)},
                {"rxTrailersMatched", ReadUnsigned(t, "rxTrailersMatched", 0u)},
                {"completedCount", ReadUnsigned(t, "completedCount", 0u)},
                {"presentationCounts", std::move(pres_counts)},
                {"stages", std::move(stages_out)},
                {"latestFrame", std::move(latest_out)},
            };
        }
    }
    out["tracksTotal"] = track_count;
    out["tracksOmitted"] = track_count - tracks_out.size();
    out["tracks"] = std::move(tracks_out);

    nlohmann::json unavailable_out = nlohmann::json::array();
    if (const auto ua_it = parsed.find("unavailableStages");
        ua_it != parsed.end() && ua_it->is_array()) {
        for (const auto* canonical : kUnavailableStageNames) {
            const bool found = std::any_of(
                ua_it->begin(), ua_it->end(),
                [&](const nlohmann::json& item) {
                    return item.is_string() && item.get<std::string>() == canonical;
                });
            if (found) {
                unavailable_out.push_back(canonical);
            }
        }
    } else {
        for (const auto* canonical : kUnavailableStageNames) {
            unavailable_out.push_back(canonical);
        }
    }
    out["unavailableStages"] = std::move(unavailable_out);
    return out;
}

inline bool IsFrameTraceSnapshotIdle(const nlohmann::json& sanitized) noexcept {
    if (!sanitized.is_object()) {
        return true;
    }
    if (ReadStringField(sanitized, "mode") != "off") {
        return false;
    }
    if (const auto tracks_it = sanitized.find("tracks");
        tracks_it != sanitized.end() && tracks_it->is_object() && !tracks_it->empty()) {
        return false;
    }
    if (const auto peers_it = sanitized.find("peers");
        peers_it != sanitized.end() && peers_it->is_object() && !peers_it->empty()) {
        return false;
    }
    if (const auto counters_it = sanitized.find("counters");
        counters_it != sanitized.end() && counters_it->is_object()) {
        for (const auto* key : kCounterKeys) {
            if (ReadUnsigned(*counters_it, key, 0u) != 0u) {
                return false;
            }
        }
    }
    return true;
}

} // namespace livekit::telemetry::frame_trace
