// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "e2e_measurement.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace livekit::telemetry {
namespace {

using Json = nlohmann::json;

constexpr std::string_view kMessageNames[] = {
    "capabilities", "clock_request", "clock_response", "media_probe",
    "media_ack"};

bool Identifier(std::string_view value) {
    return !value.empty() && value.size() <= 128 &&
        std::all_of(value.begin(), value.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') ||
                (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                c == ':' || c == '.';
        });
}

std::string Counter(std::uint64_t value) {
    return std::to_string(value);
}

std::string Timestamp(std::int64_t value) {
    return std::to_string(value);
}

bool ValidMediaIdentity(const E2eMessage& message) {
    return message.protocol_version != 0 && Identifier(message.nonce) &&
        Identifier(message.track_id) && message.probe_id != 0 &&
        message.sequence != 0 &&
        message.sequence <= std::numeric_limits<std::uint32_t>::max();
}

template <typename Integer>
Integer ParseInteger(const Json& value, bool positive) {
    if (!value.is_string()) throw std::invalid_argument("integer_type");
    const auto& text = value.get_ref<const std::string&>();
    if (text.empty() || text.size() > 20) {
        throw std::invalid_argument("integer_size");
    }
    Integer result = 0;
    const auto parsed = std::from_chars(
        text.data(), text.data() + text.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
        (positive && result <= 0) || (!positive && result < 0)) {
        throw std::invalid_argument("integer_value");
    }
    return result;
}

bool ValidCapabilities(const E2eCapabilities& capabilities) {
    if (capabilities.protocol_versions.empty() ||
        capabilities.protocol_versions.size() > 8) {
        return false;
    }
    auto versions = capabilities.protocol_versions;
    if (std::any_of(versions.begin(), versions.end(),
            [](std::uint32_t value) { return value == 0; })) {
        return false;
    }
    std::sort(versions.begin(), versions.end());
    return std::adjacent_find(versions.begin(), versions.end()) == versions.end();
}

Json CapabilitiesJson(const E2eCapabilities& capabilities) {
    Json versions = Json::array();
    for (const auto version : capabilities.protocol_versions) {
        versions.push_back(version);
    }
    return Json{
        {"versions", std::move(versions)},
        {"clockSync", capabilities.clock_sync},
        {"mediaAck", capabilities.media_ack},
        {"frameIdentity", capabilities.frame_identity},
    };
}

std::uint32_t ParseUint32(const Json& value) {
    if (!value.is_number_unsigned() ||
        value.get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max()) {
        throw std::invalid_argument("uint32_range");
    }
    return value.get<std::uint32_t>();
}

std::uint32_t ParseVersion(const Json& value) {
    return ParseUint32(value);
}

E2eCapabilities ParseCapabilities(const Json& value) {
    if (!value.is_object() ||
        !value.at("versions").is_array() ||
        value.at("versions").size() > 8) {
        throw std::invalid_argument("capabilities_shape");
    }
    E2eCapabilities result;
    for (const auto& version : value.at("versions")) {
        result.protocol_versions.push_back(ParseVersion(version));
    }
    result.clock_sync = value.at("clockSync").get<bool>();
    result.media_ack = value.at("mediaAck").get<bool>();
    result.frame_identity = value.at("frameIdentity").get<bool>();
    if (!ValidCapabilities(result)) {
        throw std::invalid_argument("capabilities_value");
    }
    return result;
}

E2eActionResult Action(E2eActionStatus status, std::string reason) {
    E2eActionResult result;
    result.status = status;
    result.reason = std::move(reason);
    return result;
}

void RememberProbe(std::deque<std::uint64_t>& order,
                   std::unordered_set<std::uint64_t>& values,
                   std::uint64_t probe_id,
                   std::size_t capacity) {
    if (probe_id == 0 || values.contains(probe_id)) return;
    order.push_back(probe_id);
    values.insert(probe_id);
    const auto bounded_capacity = std::max<std::size_t>(capacity * 2, 2);
    while (order.size() > bounded_capacity) {
        values.erase(order.front());
        order.pop_front();
    }
}

bool ValidPolicy(const ClockCalibrationPolicy& policy) {
    return policy.maximum_samples >= 2 &&
        policy.minimum_samples >= 2 &&
        policy.minimum_samples <= policy.maximum_samples &&
        policy.minimum_span_us >= 0 &&
        policy.maximum_age_us > 0 &&
        policy.maximum_uncertainty_us > 0 &&
        std::isfinite(policy.maximum_absolute_drift_ppm) &&
        policy.maximum_absolute_drift_ppm > 0.0 &&
        policy.timestamp_resolution_us >= 0;
}

std::int64_t SaturatingCeil(long double value) {
    if (!std::isfinite(value) ||
        value >= static_cast<long double>(std::numeric_limits<std::int64_t>::max())) {
        return std::numeric_limits<std::int64_t>::max();
    }
    if (value <= 0.0L) return 0;
    return static_cast<std::int64_t>(std::ceil(value));
}

std::optional<ClockMappedTime> MapClockInterval(
        const ClockMapping& mapping, long double remote_time_us,
        bool enforce_gate) {
    const long double rate = 1.0L +
        static_cast<long double>(mapping.drift_ppm) / 1'000'000.0L;
    if (!std::isfinite(remote_time_us) || !std::isfinite(rate) || rate <= 0.0L ||
        !std::isfinite(mapping.minimum_rate) || mapping.minimum_rate <= 0.0 ||
        !std::isfinite(mapping.maximum_rate) ||
        mapping.maximum_rate < mapping.minimum_rate ||
        !std::isfinite(mapping.minimum_offset_us) ||
        !std::isfinite(mapping.maximum_offset_us) ||
        mapping.maximum_offset_us < mapping.minimum_offset_us) return std::nullopt;

    const long double reference = mapping.reference_local_us;
    // Quantization plus one microsecond of numerical allowance. This is not
    // a hardware accuracy claim or a bound on future frequency wander.
    const long double margin =
        static_cast<long double>(mapping.timestamp_resolution_us) + 1.0L;
    const long double point = std::round(reference +
        (remote_time_us - reference - mapping.offset_us) / rate);
    long double lower = std::numeric_limits<long double>::infinity();
    long double upper = -std::numeric_limits<long double>::infinity();
    for (const double candidate_rate : {mapping.minimum_rate, mapping.maximum_rate}) {
        for (const double offset : {mapping.minimum_offset_us, mapping.maximum_offset_us}) {
            lower = std::min(lower, reference +
                (remote_time_us - reference - margin - offset) / candidate_rate);
            upper = std::max(upper, reference +
                (remote_time_us - reference + margin - offset) / candidate_rate);
        }
    }
    if (!std::isfinite(point) || !std::isfinite(lower) || !std::isfinite(upper)) {
        return std::nullopt;
    }
    const auto uncertainty = SaturatingCeil(std::max({
        static_cast<long double>(mapping.fit_uncertainty_us),
        point - std::floor(lower), std::ceil(upper) - point}));
    const long double minimum = static_cast<long double>(
        std::numeric_limits<std::int64_t>::min());
    const long double maximum = static_cast<long double>(
        std::numeric_limits<std::int64_t>::max());
    if ((enforce_gate && uncertainty > mapping.maximum_uncertainty_us) ||
        point - uncertainty <= minimum || point + uncertainty >= maximum) {
        return std::nullopt;
    }
    // An asymmetric exchange can pull the least-squares point outside the
    // causal envelope of the *other clock probes*. Keep the original
    // uncertainty gate above. Never use the media ACK or ground truth to
    // choose an estimate, and never tighten the reported uncertainty.
    if (lower > upper) return std::nullopt;
    const auto feasible = std::clamp(point, std::floor(lower), std::ceil(upper));
    if (feasible - uncertainty <= minimum || feasible + uncertainty >= maximum)
        return std::nullopt;
    ClockMappedTime result;
    result.local_time_us = static_cast<std::int64_t>(feasible);
    result.uncertainty_us = uncertainty;
    result.lower_bound_us = result.local_time_us - uncertainty;
    result.upper_bound_us = result.local_time_us + uncertainty;
    return result;
}

} // namespace

std::optional<std::string> EncodeE2eMessage(const E2eMessage& message) {
    const auto kind = static_cast<std::size_t>(message.kind);
    if (kind >= std::size(kMessageNames) ||
        !Identifier(message.session_id) ||
        !Identifier(message.sender_peer_id) ||
        !Identifier(message.destination_peer_id) ||
        message.sequence == 0) {
        return std::nullopt;
    }

    Json value{
        {"wireVersion", kE2eMeasurementWireVersion},
        {"kind", kMessageNames[kind]},
        {"session", message.session_id},
        {"sender", message.sender_peer_id},
        {"destination", message.destination_peer_id},
        {"sequence", Counter(message.sequence)},
    };

    switch (message.kind) {
    case E2eMessageKind::Capabilities:
        if (!ValidCapabilities(message.capabilities)) return std::nullopt;
        value["capabilities"] = CapabilitiesJson(message.capabilities);
        break;
    case E2eMessageKind::ClockRequest:
        if (message.protocol_version == 0 || !Identifier(message.nonce) ||
            message.t0_local_send_us < 0) {
            return std::nullopt;
        }
        value["protocolVersion"] = message.protocol_version;
        value["nonce"] = message.nonce;
        value["t0Us"] = Timestamp(message.t0_local_send_us);
        break;
    case E2eMessageKind::ClockResponse:
        if (message.protocol_version == 0 || !Identifier(message.nonce) ||
            message.t0_local_send_us < 0 ||
            message.t1_remote_receive_us < 0 ||
            message.t2_remote_send_us < message.t1_remote_receive_us) {
            return std::nullopt;
        }
        value["protocolVersion"] = message.protocol_version;
        value["nonce"] = message.nonce;
        value["t0Us"] = Timestamp(message.t0_local_send_us);
        value["t1Us"] = Timestamp(message.t1_remote_receive_us);
        value["t2Us"] = Timestamp(message.t2_remote_send_us);
        break;
    case E2eMessageKind::MediaProbe:
        if (!ValidMediaIdentity(message)) return std::nullopt;
        value["protocolVersion"] = message.protocol_version;
        value["nonce"] = message.nonce;
        value["track"] = message.track_id;
        value["probeId"] = Counter(message.probe_id);
        break;
    case E2eMessageKind::MediaAck:
        if (!ValidMediaIdentity(message) ||
            message.remote_decode_us < 0 ||
            message.remote_render_submit_us < message.remote_decode_us ||
            !Identifier(message.measurement_point) ||
            ((message.remote_frame_width == 0) !=
                (message.remote_frame_height == 0))) {
            return std::nullopt;
        }
        value["protocolVersion"] = message.protocol_version;
        value["nonce"] = message.nonce;
        value["track"] = message.track_id;
        value["probeId"] = Counter(message.probe_id);
        value["decodeUs"] = Timestamp(message.remote_decode_us);
        value["renderSubmitUs"] = Timestamp(message.remote_render_submit_us);
        value["measurementPoint"] = message.measurement_point;
        if (message.remote_frame_width != 0) {
            value["frameWidth"] = message.remote_frame_width;
            value["frameHeight"] = message.remote_frame_height;
        }
        break;
    }

    auto bytes = value.dump();
    if (bytes.size() > kE2eMeasurementMaxWireBytes) return std::nullopt;
    return bytes;
}

std::optional<E2eMessage> DecodeE2eMessage(
        std::string_view topic,
        std::string_view bytes) {
    if (topic != kE2eMeasurementTopic || bytes.empty() ||
        bytes.size() > kE2eMeasurementMaxWireBytes) {
        return std::nullopt;
    }
    try {
        const auto value = Json::parse(bytes, [](int depth, Json::parse_event_t, Json&) {
            if (depth > 8) throw std::invalid_argument("depth");
            return true;
        });
        if (!value.is_object() || !value.at("wireVersion").is_number_unsigned() ||
            value.at("wireVersion") !=
                kE2eMeasurementWireVersion) {
            return std::nullopt;
        }
        const auto name = value.at("kind").get<std::string>();
        const auto found = std::find(
            std::begin(kMessageNames), std::end(kMessageNames), name);
        if (found == std::end(kMessageNames)) return std::nullopt;

        E2eMessage result;
        result.kind = static_cast<E2eMessageKind>(found - std::begin(kMessageNames));
        result.session_id = value.at("session").get<std::string>();
        result.sender_peer_id = value.at("sender").get<std::string>();
        result.destination_peer_id = value.at("destination").get<std::string>();
        result.sequence = ParseInteger<std::uint64_t>(value.at("sequence"), true);
        if (!Identifier(result.session_id) ||
            !Identifier(result.sender_peer_id) ||
            !Identifier(result.destination_peer_id)) {
            return std::nullopt;
        }

        switch (result.kind) {
        case E2eMessageKind::Capabilities:
            result.capabilities = ParseCapabilities(value.at("capabilities"));
            break;
        case E2eMessageKind::ClockRequest:
            result.protocol_version = ParseVersion(value.at("protocolVersion"));
            result.nonce = value.at("nonce").get<std::string>();
            result.t0_local_send_us =
                ParseInteger<std::int64_t>(value.at("t0Us"), false);
            if (result.protocol_version == 0 || !Identifier(result.nonce)) {
                return std::nullopt;
            }
            break;
        case E2eMessageKind::ClockResponse:
            result.protocol_version = ParseVersion(value.at("protocolVersion"));
            result.nonce = value.at("nonce").get<std::string>();
            result.t0_local_send_us =
                ParseInteger<std::int64_t>(value.at("t0Us"), false);
            result.t1_remote_receive_us =
                ParseInteger<std::int64_t>(value.at("t1Us"), false);
            result.t2_remote_send_us =
                ParseInteger<std::int64_t>(value.at("t2Us"), false);
            if (result.protocol_version == 0 || !Identifier(result.nonce) ||
                result.t2_remote_send_us < result.t1_remote_receive_us) {
                return std::nullopt;
            }
            break;
        case E2eMessageKind::MediaProbe:
            result.protocol_version = ParseVersion(value.at("protocolVersion"));
            result.nonce = value.at("nonce").get<std::string>();
            result.track_id = value.at("track").get<std::string>();
            result.probe_id = ParseInteger<std::uint64_t>(
                value.at("probeId"), true);
            if (!ValidMediaIdentity(result)) return std::nullopt;
            break;
        case E2eMessageKind::MediaAck:
            result.protocol_version = ParseVersion(value.at("protocolVersion"));
            result.nonce = value.at("nonce").get<std::string>();
            result.track_id = value.at("track").get<std::string>();
            result.probe_id = ParseInteger<std::uint64_t>(
                value.at("probeId"), true);
            result.remote_decode_us = ParseInteger<std::int64_t>(
                value.at("decodeUs"), false);
            result.remote_render_submit_us = ParseInteger<std::int64_t>(
                value.at("renderSubmitUs"), false);
            result.measurement_point =
                value.at("measurementPoint").get<std::string>();
            if (value.contains("frameWidth") != value.contains("frameHeight")) {
                return std::nullopt;
            }
            if (value.contains("frameWidth")) {
                result.remote_frame_width =
                    ParseUint32(value.at("frameWidth"));
                result.remote_frame_height =
                    ParseUint32(value.at("frameHeight"));
                if (result.remote_frame_width == 0 ||
                    result.remote_frame_height == 0) {
                    return std::nullopt;
                }
            }
            if (!ValidMediaIdentity(result) ||
                result.remote_render_submit_us < result.remote_decode_us ||
                !Identifier(result.measurement_point)) {
                return std::nullopt;
            }
            break;
        }
        return result;
    } catch (...) {
        return std::nullopt;
    }
}

E2eNegotiation NegotiateE2eCapabilities(
        const E2eCapabilities& local,
        const std::optional<E2eCapabilities>& remote) {
    E2eNegotiation result;
    if (!remote) return result;
    if (!ValidCapabilities(local) || !ValidCapabilities(*remote)) {
        result.reason = "invalid_capabilities";
        return result;
    }

    for (const auto local_version : local.protocol_versions) {
        if (std::find(remote->protocol_versions.begin(),
                remote->protocol_versions.end(), local_version) !=
            remote->protocol_versions.end()) {
            result.protocol_version = std::max(
                result.protocol_version, local_version);
        }
    }
    if (result.protocol_version == 0) {
        result.reason = "protocol_version_mismatch";
        return result;
    }
    result.clock_sync = local.clock_sync && remote->clock_sync;
    if (!result.clock_sync) {
        result.reason = "clock_sync_unsupported";
        return result;
    }

    result.media_correlation = local.media_ack && remote->media_ack &&
        local.frame_identity && remote->frame_identity;
    if (result.media_correlation) {
        result.mode = E2eMeasurementMode::MediaCorrelated;
        result.reason = "media_correlation_ready";
    } else {
        result.mode = E2eMeasurementMode::ClockRoundTripOnly;
        result.reason = "media_frame_identity_unavailable";
    }
    return result;
}

ClockCalibrator::ClockCalibrator(ClockCalibrationPolicy policy)
    : policy_(std::move(policy)) {
    if (!ValidPolicy(policy_)) {
        policy_ = ClockCalibrationPolicy{};
    }
}

bool ClockCalibrator::AddExchange(const ClockExchange& exchange) {
    const bool valid = exchange.sequence != 0 &&
        exchange.t0_local_send_us >= 0 &&
        exchange.t3_local_receive_us >= exchange.t0_local_send_us &&
        exchange.t1_remote_receive_us >= 0 &&
        exchange.t2_remote_send_us >= exchange.t1_remote_receive_us &&
        recent_sequence_set_.find(exchange.sequence) == recent_sequence_set_.end();
    if (!valid) {
        ++rejected_samples_;
        return false;
    }

    const auto local_elapsed =
        exchange.t3_local_receive_us - exchange.t0_local_send_us;
    const auto remote_processing =
        exchange.t2_remote_send_us - exchange.t1_remote_receive_us;
    if (remote_processing > local_elapsed) {
        ++rejected_samples_;
        return false;
    }

    const auto round_trip = local_elapsed - remote_processing;
    const long double local_midpoint =
        (static_cast<long double>(exchange.t0_local_send_us) +
            static_cast<long double>(exchange.t3_local_receive_us)) / 2.0L;
    const long double remote_midpoint =
        (static_cast<long double>(exchange.t1_remote_receive_us) +
            static_cast<long double>(exchange.t2_remote_send_us)) / 2.0L;
    Sample sample;
    sample.exchange = exchange;
    sample.sequence = exchange.sequence;
    sample.local_midpoint_us = local_midpoint;
    sample.offset_us = remote_midpoint - local_midpoint;
    sample.round_trip_us = round_trip;
    sample.uncertainty_us = SaturatingCeil(
        std::ceil(static_cast<long double>(round_trip) / 2.0L) +
        policy_.timestamp_resolution_us);

    samples_.push_back(sample);
    std::sort(samples_.begin(), samples_.end(), [](const Sample& a, const Sample& b) {
        return a.local_midpoint_us < b.local_midpoint_us;
    });
    if (samples_.size() > policy_.maximum_samples) samples_.erase(samples_.begin());

    recent_sequences_.push_back(exchange.sequence);
    recent_sequence_set_.insert(exchange.sequence);
    const auto sequence_capacity = policy_.maximum_samples * 2;
    while (recent_sequences_.size() > sequence_capacity) {
        recent_sequence_set_.erase(recent_sequences_.front());
        recent_sequences_.pop_front();
    }
    return true;
}

ClockMapping ClockCalibrator::Evaluate(std::int64_t now_local_us) const {
    ClockMapping result;
    result.maximum_uncertainty_us = policy_.maximum_uncertainty_us;
    result.timestamp_resolution_us = policy_.timestamp_resolution_us;
    result.accepted_samples = samples_.size();
    result.rejected_samples = rejected_samples_;
    if (samples_.empty()) return result;

    const auto& latest = samples_.back();
    const auto latest_elapsed = latest.exchange.t3_local_receive_us -
        latest.exchange.t0_local_send_us;
    result.reference_local_us = latest.exchange.t0_local_send_us +
        latest_elapsed / 2 + latest_elapsed % 2;
    result.calibration_span_us = SaturatingCeil(
        latest.local_midpoint_us - samples_.front().local_midpoint_us);
    if (now_local_us < result.reference_local_us) {
        result.state = ClockCalibrationState::Invalid;
        result.reason = "local_clock_before_reference";
        return result;
    }
    result.age_us = now_local_us - result.reference_local_us;
    result.best_round_trip_us = std::min_element(
        samples_.begin(), samples_.end(), [](const Sample& a, const Sample& b) {
            return a.round_trip_us < b.round_trip_us;
        })->round_trip_us;
    if (samples_.size() < policy_.minimum_samples) return result;
    if (result.age_us > policy_.maximum_age_us) {
        result.state = ClockCalibrationState::Stale;
        result.reason = "clock_mapping_stale";
        return result;
    }
    if (result.calibration_span_us < policy_.minimum_span_us) {
        result.reason = "clock_calibration_span_insufficient";
        return result;
    }

    long double mean_x = 0.0L;
    long double mean_y = 0.0L;
    for (const auto& sample : samples_) {
        mean_x += sample.local_midpoint_us;
        mean_y += sample.offset_us;
    }
    mean_x /= static_cast<long double>(samples_.size());
    mean_y /= static_cast<long double>(samples_.size());

    long double covariance = 0.0L;
    long double variance = 0.0L;
    for (const auto& sample : samples_) {
        const auto dx = sample.local_midpoint_us - mean_x;
        covariance += dx * (sample.offset_us - mean_y);
        variance += dx * dx;
    }
    if (variance <= 0.0L) return result;

    const auto slope = covariance / variance;
    result.drift_ppm = static_cast<double>(slope * 1'000'000.0L);
    result.offset_us = static_cast<double>(
        mean_y + slope * (latest.local_midpoint_us - mean_x));
    if (!std::isfinite(result.drift_ppm) ||
        !std::isfinite(result.offset_us) ||
        std::abs(result.drift_ppm) > policy_.maximum_absolute_drift_ppm) {
        result.state = ClockCalibrationState::Invalid;
        result.reason = "clock_drift_out_of_range";
        return result;
    }

    long double uncertainty = 0.0L;
    for (const auto& sample : samples_) {
        const auto predicted = mean_y + slope * (sample.local_midpoint_us - mean_x);
        uncertainty = std::max(
            uncertainty,
            std::abs(sample.offset_us - predicted) + sample.uncertainty_us);
    }
    result.fit_uncertainty_us = SaturatingCeil(uncertainty);
    result.uncertainty_us = result.fit_uncertainty_us;

    // The causal constraints below bound an affine remote/local clock model.
    // They do not assume network symmetry and do not use the accepted drift
    // policy as a physical prior to narrow the interval.
    const long double margin =
        static_cast<long double>(policy_.timestamp_resolution_us) + 1.0L;
    long double minimum_rate = 0.0L;
    long double maximum_rate = std::numeric_limits<long double>::infinity();
    for (const auto& first : samples_) {
        for (const auto& second : samples_) {
            const long double elapsed = static_cast<long double>(
                first.exchange.t3_local_receive_us -
                second.exchange.t0_local_send_us) + 2.0L * margin;
            const long double remote_elapsed = static_cast<long double>(
                first.exchange.t2_remote_send_us -
                second.exchange.t1_remote_receive_us) - 2.0L * margin;
            if (elapsed > 0.0L) {
                minimum_rate = std::max(minimum_rate, remote_elapsed / elapsed);
            } else if (elapsed < 0.0L) {
                maximum_rate = std::min(maximum_rate, remote_elapsed / elapsed);
            } else if (remote_elapsed > 0.0L) {
                minimum_rate = 1.0L;
                maximum_rate = 0.0L;
            }
        }
    }
    if (minimum_rate > maximum_rate || maximum_rate <= 0.0L) {
        result.state = ClockCalibrationState::Invalid;
        result.reason = "clock_model_inconsistent";
        return result;
    }
    if (!std::isfinite(minimum_rate) || !std::isfinite(maximum_rate) ||
        minimum_rate <= 0.0L) {
        result.state = ClockCalibrationState::Uncertain;
        result.reason = "clock_rate_interval_unbounded";
        return result;
    }
    result.minimum_rate = std::nextafter(static_cast<double>(minimum_rate),
        -std::numeric_limits<double>::infinity());
    result.maximum_rate = std::nextafter(static_cast<double>(maximum_rate),
        std::numeric_limits<double>::infinity());
    long double minimum_offset = -std::numeric_limits<long double>::infinity();
    long double maximum_offset = std::numeric_limits<long double>::infinity();
    for (const auto& sample : samples_) {
        const auto& exchange = sample.exchange;
        const long double local_send = static_cast<long double>(
            exchange.t0_local_send_us - result.reference_local_us) - margin;
        const long double local_receive = static_cast<long double>(
            exchange.t3_local_receive_us - result.reference_local_us) + margin;
        const long double remote_send = static_cast<long double>(
            exchange.t2_remote_send_us - result.reference_local_us) - margin;
        const long double remote_receive = static_cast<long double>(
            exchange.t1_remote_receive_us - result.reference_local_us) + margin;
        minimum_offset = std::max(minimum_offset, std::min(
            remote_send - result.minimum_rate * local_receive,
            remote_send - result.maximum_rate * local_receive));
        maximum_offset = std::min(maximum_offset, std::max(
            remote_receive - result.minimum_rate * local_send,
            remote_receive - result.maximum_rate * local_send));
    }
    if (!std::isfinite(minimum_offset) || !std::isfinite(maximum_offset) ||
        minimum_offset > maximum_offset) {
        result.state = ClockCalibrationState::Invalid;
        result.reason = "clock_model_inconsistent";
        return result;
    }
    result.minimum_offset_us = std::nextafter(static_cast<double>(minimum_offset),
        -std::numeric_limits<double>::infinity());
    result.maximum_offset_us = std::nextafter(static_cast<double>(maximum_offset),
        std::numeric_limits<double>::infinity());
    const long double rate = 1.0L +
        static_cast<long double>(result.drift_ppm) / 1'000'000.0L;
    const long double query_remote = result.reference_local_us +
        static_cast<long double>(result.offset_us) + rate * result.age_us;
    const auto query = MapClockInterval(result, query_remote, false);
    if (!query) {
        result.state = ClockCalibrationState::Invalid;
        result.reason = "clock_interval_arithmetic_out_of_range";
        return result;
    }
    result.uncertainty_us = query->uncertainty_us;
    if (result.uncertainty_us > policy_.maximum_uncertainty_us) {
        result.state = ClockCalibrationState::Uncertain;
        result.reason = "clock_uncertainty_exceeds_limit";
        return result;
    }

    result.state = ClockCalibrationState::Valid;
    result.reason = "clock_mapping_valid";
    return result;
}

void ClockCalibrator::Reset() {
    samples_.clear();
    recent_sequences_.clear();
    recent_sequence_set_.clear();
    rejected_samples_ = 0;
}

std::optional<ClockMappedTime> ClockMapping::RemoteToLocal(
        std::int64_t remote_time_us) const {
    if (state != ClockCalibrationState::Valid || remote_time_us < 0) {
        return std::nullopt;
    }
    return MapClockInterval(*this, remote_time_us, true);
}

E2eMeasurementSession::E2eMeasurementSession(
        E2eMeasurementSessionConfig config)
    : config_(std::move(config)),
      calibrator_(config_.clock_policy) {
    if (!Identifier(config_.session_id) ||
        !Identifier(config_.local_peer_id) ||
        !Identifier(config_.remote_peer_id) ||
        config_.local_peer_id == config_.remote_peer_id ||
        !ValidCapabilities(config_.local_capabilities)) {
        retired_ = true;
    }
    if (config_.maximum_pending_probes == 0 ||
        config_.maximum_pending_probes > 256) {
        config_.maximum_pending_probes = 16;
    }
    if (config_.maximum_pending_media_probes == 0 ||
        config_.maximum_pending_media_probes > 256) {
        config_.maximum_pending_media_probes = 16;
    }
}

E2eMessage E2eMeasurementSession::BuildCapabilities(
        std::uint64_t sequence) const {
    E2eMessage message;
    message.kind = E2eMessageKind::Capabilities;
    message.session_id = config_.session_id;
    message.sender_peer_id = config_.local_peer_id;
    message.destination_peer_id = config_.remote_peer_id;
    message.sequence = sequence;
    message.capabilities = config_.local_capabilities;
    return message;
}

E2eActionResult E2eMeasurementSession::ValidateIncoming(
        const E2eMessage& message,
        E2eMessageKind expected_kind) const {
    if (retired_) return Action(E2eActionStatus::Retired, "measurement_session_retired");
    if (message.kind != expected_kind) {
        return Action(E2eActionStatus::InvalidMessage, "measurement_message_kind_mismatch");
    }
    if (message.session_id != config_.session_id ||
        message.sender_peer_id != config_.remote_peer_id ||
        message.destination_peer_id != config_.local_peer_id) {
        return Action(E2eActionStatus::InvalidContext, "measurement_context_mismatch");
    }
    return Action(E2eActionStatus::Accepted, "measurement_context_valid");
}

E2eActionResult E2eMeasurementSession::AcceptCapabilities(
        const E2eMessage& message) {
    auto validation = ValidateIncoming(message, E2eMessageKind::Capabilities);
    if (!validation.accepted()) return validation;
    negotiation_ = NegotiateE2eCapabilities(
        config_.local_capabilities, message.capabilities);
    if (negotiation_.mode == E2eMeasurementMode::Unsupported) {
        pending_probes_.clear();
        ClearMediaState();
        return Action(E2eActionStatus::Unsupported, negotiation_.reason);
    }
    if (!negotiation_.media_correlation) ClearMediaState();
    return Action(E2eActionStatus::Accepted, negotiation_.reason);
}

void E2eMeasurementSession::MarkPeerUnavailable() {
    negotiation_ = NegotiateE2eCapabilities(
        config_.local_capabilities, std::nullopt);
    pending_probes_.clear();
    ClearMediaState();
    calibrator_.Reset();
}

bool E2eMeasurementSession::ClockReady() const noexcept {
    return negotiation_.clock_sync &&
        negotiation_.mode != E2eMeasurementMode::Unsupported;
}

bool E2eMeasurementSession::MediaReady() const noexcept {
    return negotiation_.mode == E2eMeasurementMode::MediaCorrelated &&
        negotiation_.media_correlation;
}

void E2eMeasurementSession::RememberIncomingProbe(std::uint64_t id) {
    RememberProbe(completed_incoming_media_probes_,
        completed_incoming_media_probe_set_, id, config_.maximum_pending_media_probes);
}

bool E2eMeasurementSession::ClaimRenderToken(
        const std::string& track_id, std::uint64_t token) {
    // Submit has only (track, token). Once issued, a pair cannot be given
    // to a later frame, even after the original probe leaves replay history.
    auto& tokens = last_render_token_by_track_;
    if (auto found = tokens.find(track_id); found != tokens.end()) {
        if (token <= found->second) return false;
        found->second = token;
        return true;
    }
    if (token <= evicted_render_token_floor_) return false;
    tokens.emplace(track_id, token);
    if (tokens.size() > 2 * config_.maximum_pending_media_probes) {
        // All tracked counters are at least the floor. Folding the smallest
        // one into it keeps the bound monotonic and preserves larger counters.
        const auto oldest = std::min_element(tokens.begin(), tokens.end(),
            [](const auto& a, const auto& b) { return a.second < b.second; });
        evicted_render_token_floor_ = oldest->second;
        tokens.erase(oldest);
    }
    return true;
}

template <typename Predicate>
std::size_t E2eMeasurementSession::RetireMediaProbes(Predicate matches) {
    const auto outgoing = std::erase_if(pending_media_probes_, [&](const auto& entry) {
        const auto& [probe_id, probe] = entry;
        if (!matches(probe.track_id, probe.times.marker_send_us)) return false;
        RememberProbe(completed_outgoing_media_probes_,
            completed_outgoing_media_probe_set_, probe_id,
            config_.maximum_pending_media_probes);
        return true;
    });
    const auto incoming = std::erase_if(incoming_media_probes_, [&](const auto& entry) {
        const auto& [probe_id, probe] = entry;
        if (!matches(probe.track_id, probe.local_receive_us)) return false;
        RememberIncomingProbe(probe_id);
        return true;
    });
    return outgoing + incoming;
}

void E2eMeasurementSession::ClearMediaState() {
    RetireMediaProbes([](std::string_view, std::int64_t) { return true; });
}

E2eActionResult E2eMeasurementSession::BeginClockProbe(
        std::string nonce,
        std::uint64_t sequence,
        std::int64_t local_send_us) {
    if (retired_) return Action(E2eActionStatus::Retired, "measurement_session_retired");
    if (!ClockReady()) return Action(E2eActionStatus::NotReady, "clock_sync_not_ready");
    if (!Identifier(nonce) || sequence == 0 || local_send_us < 0) {
        return Action(E2eActionStatus::InvalidMessage, "invalid_clock_probe");
    }
    if (pending_probes_.find(nonce) != pending_probes_.end() ||
        std::any_of(pending_probes_.begin(), pending_probes_.end(),
            [sequence](const auto& entry) {
                return entry.second.sequence == sequence;
            })) {
        return Action(E2eActionStatus::DuplicateOrUnknown, "duplicate_clock_probe");
    }
    if (pending_probes_.size() >= config_.maximum_pending_probes) {
        return Action(E2eActionStatus::CapacityExceeded, "clock_probe_capacity_reached");
    }

    pending_probes_.emplace(nonce, PendingProbe{sequence, local_send_us});
    E2eActionResult result = Action(E2eActionStatus::Accepted, "clock_probe_started");
    E2eMessage request;
    request.kind = E2eMessageKind::ClockRequest;
    request.session_id = config_.session_id;
    request.sender_peer_id = config_.local_peer_id;
    request.destination_peer_id = config_.remote_peer_id;
    request.sequence = sequence;
    request.protocol_version = negotiation_.protocol_version;
    request.nonce = std::move(nonce);
    request.t0_local_send_us = local_send_us;
    result.message = std::move(request);
    return result;
}

E2eActionResult E2eMeasurementSession::AnswerClockProbe(
        const E2eMessage& request,
        std::int64_t local_receive_us,
        std::int64_t local_send_us) const {
    auto validation = ValidateIncoming(request, E2eMessageKind::ClockRequest);
    if (!validation.accepted()) return validation;
    if (!ClockReady()) return Action(E2eActionStatus::NotReady, "clock_sync_not_ready");
    if (request.protocol_version != negotiation_.protocol_version ||
        !Identifier(request.nonce) || request.sequence == 0 ||
        request.t0_local_send_us < 0 || local_receive_us < 0 ||
        local_send_us < local_receive_us) {
        return Action(E2eActionStatus::InvalidMessage, "invalid_clock_request");
    }

    E2eActionResult result = Action(E2eActionStatus::Accepted, "clock_response_ready");
    E2eMessage response;
    response.kind = E2eMessageKind::ClockResponse;
    response.session_id = config_.session_id;
    response.sender_peer_id = config_.local_peer_id;
    response.destination_peer_id = config_.remote_peer_id;
    response.sequence = request.sequence;
    response.protocol_version = negotiation_.protocol_version;
    response.nonce = request.nonce;
    response.t0_local_send_us = request.t0_local_send_us;
    response.t1_remote_receive_us = local_receive_us;
    response.t2_remote_send_us = local_send_us;
    result.message = std::move(response);
    return result;
}

E2eActionResult E2eMeasurementSession::AcceptClockResponse(
        const E2eMessage& response,
        std::int64_t local_receive_us) {
    auto validation = ValidateIncoming(response, E2eMessageKind::ClockResponse);
    if (!validation.accepted()) return validation;
    if (!ClockReady()) return Action(E2eActionStatus::NotReady, "clock_sync_not_ready");
    const auto pending = pending_probes_.find(response.nonce);
    if (pending == pending_probes_.end()) {
        return Action(E2eActionStatus::DuplicateOrUnknown, "unknown_clock_response");
    }
    if (response.protocol_version != negotiation_.protocol_version ||
        response.sequence != pending->second.sequence ||
        response.t0_local_send_us != pending->second.local_send_us ||
        local_receive_us < pending->second.local_send_us) {
        return Action(E2eActionStatus::InvalidMessage, "clock_response_mismatch");
    }
    ClockExchange exchange;
    exchange.sequence = response.sequence;
    exchange.t0_local_send_us = pending->second.local_send_us;
    exchange.t1_remote_receive_us = response.t1_remote_receive_us;
    exchange.t2_remote_send_us = response.t2_remote_send_us;
    exchange.t3_local_receive_us = local_receive_us;
    if (!calibrator_.AddExchange(exchange)) {
        return Action(E2eActionStatus::InvalidMessage, "invalid_clock_exchange");
    }
    pending_probes_.erase(pending);
    return Action(E2eActionStatus::Accepted, "clock_response_accepted");
}

std::size_t E2eMeasurementSession::ExpireClockProbes(
        std::int64_t now_local_us, std::int64_t maximum_age_us) {
    if (now_local_us < 0 || maximum_age_us <= 0) return 0;
    std::size_t expired = 0;
    for (auto it = pending_probes_.begin(); it != pending_probes_.end();) {
        if (now_local_us >= it->second.local_send_us &&
            now_local_us - it->second.local_send_us > maximum_age_us) {
            it = pending_probes_.erase(it);
            ++expired;
        } else {
            ++it;
        }
    }
    return expired;
}

void E2eMeasurementSession::ResetClockCalibration() {
    pending_probes_.clear();
    calibrator_.Reset();
}

E2eActionResult E2eMeasurementSession::BeginMediaProbe(
        std::string track_id,
        std::string nonce,
        std::uint64_t probe_id,
        std::uint64_t sequence,
        E2eMediaProbeTimes times) {
    if (retired_) {
        return Action(E2eActionStatus::Retired, "measurement_session_retired");
    }
    if (!MediaReady()) {
        return Action(E2eActionStatus::NotReady, "media_correlation_not_ready");
    }
    if (!Identifier(track_id) || !Identifier(nonce) || probe_id == 0 ||
        sequence == 0 ||
        sequence > std::numeric_limits<std::uint32_t>::max() ||
        times.publication_start_us < 0 ||
        times.capture_us < times.publication_start_us ||
        times.marker_send_us < times.capture_us) {
        return Action(E2eActionStatus::InvalidMessage, "invalid_media_probe");
    }
    (void)ExpireMediaProbes(times.marker_send_us);
    if (pending_media_probes_.contains(probe_id) ||
        completed_outgoing_media_probe_set_.contains(probe_id) ||
        std::any_of(pending_media_probes_.begin(), pending_media_probes_.end(),
            [&](const auto& entry) {
                return entry.second.sequence == sequence ||
                    entry.second.nonce == nonce;
            })) {
        return Action(E2eActionStatus::DuplicateOrUnknown,
            "duplicate_media_probe");
    }
    if (pending_media_probes_.size() >=
        config_.maximum_pending_media_probes) {
        return Action(E2eActionStatus::CapacityExceeded,
            "media_probe_capacity_reached");
    }

    PendingMediaProbe pending;
    pending.track_id = track_id;
    pending.nonce = nonce;
    pending.sequence = sequence;
    pending.times = times;
    pending_media_probes_.emplace(probe_id, std::move(pending));

    E2eActionResult result = Action(
        E2eActionStatus::Accepted, "media_probe_started");
    E2eMessage announcement;
    announcement.kind = E2eMessageKind::MediaProbe;
    announcement.session_id = config_.session_id;
    announcement.sender_peer_id = config_.local_peer_id;
    announcement.destination_peer_id = config_.remote_peer_id;
    announcement.sequence = sequence;
    announcement.protocol_version = negotiation_.protocol_version;
    announcement.nonce = std::move(nonce);
    announcement.track_id = std::move(track_id);
    announcement.probe_id = probe_id;
    result.message = std::move(announcement);
    return result;
}

E2eActionResult E2eMeasurementSession::AcceptMediaProbe(
        const E2eMessage& announcement) {
    return AcceptMediaProbe(announcement, std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

E2eActionResult E2eMeasurementSession::AcceptMediaProbe(
        const E2eMessage& announcement, std::int64_t local_receive_us) {
    auto validation = ValidateIncoming(
        announcement, E2eMessageKind::MediaProbe);
    if (!validation.accepted()) return validation;
    if (!MediaReady()) {
        return Action(E2eActionStatus::NotReady, "media_correlation_not_ready");
    }
    if (local_receive_us < 0 || !ValidMediaIdentity(announcement) ||
        announcement.protocol_version != negotiation_.protocol_version) {
        return Action(E2eActionStatus::InvalidMessage,
            "invalid_media_probe_announcement");
    }
    (void)ExpireMediaProbes(local_receive_us);
    if (incoming_media_probes_.contains(announcement.probe_id) ||
        completed_incoming_media_probe_set_.contains(announcement.probe_id) ||
        std::any_of(incoming_media_probes_.begin(), incoming_media_probes_.end(),
            [&](const auto& entry) {
                return entry.second.sequence == announcement.sequence ||
                    entry.second.nonce == announcement.nonce;
            })) {
        return Action(E2eActionStatus::DuplicateOrUnknown,
            "duplicate_media_probe_announcement");
    }
    if (incoming_media_probes_.size() >=
        config_.maximum_pending_media_probes) {
        return Action(E2eActionStatus::CapacityExceeded,
            "incoming_media_probe_capacity_reached");
    }

    IncomingMediaProbe pending;
    pending.track_id = announcement.track_id;
    pending.nonce = announcement.nonce;
    pending.sequence = announcement.sequence;
    pending.local_receive_us = local_receive_us;
    incoming_media_probes_.emplace(
        announcement.probe_id, std::move(pending));
    return Action(E2eActionStatus::Accepted,
        "media_probe_announcement_accepted");
}

E2eActionResult E2eMeasurementSession::ObserveDecodedMediaMarker(
        std::string_view track_id,
        const E2eMediaMarker& marker,
        std::int64_t remote_decode_us,
        std::uint64_t render_token) {
    if (retired_) {
        return Action(E2eActionStatus::Retired, "measurement_session_retired");
    }
    if (!MediaReady()) {
        return Action(E2eActionStatus::NotReady, "media_correlation_not_ready");
    }
    if (!Identifier(track_id) || marker.probe_id == 0 ||
        marker.sequence == 0 || remote_decode_us < 0 || render_token == 0) {
        return Action(E2eActionStatus::InvalidMessage,
            "invalid_decoded_media_marker");
    }
    (void)ExpireMediaProbes(remote_decode_us);
    if (completed_incoming_media_probe_set_.contains(marker.probe_id)) {
        return Action(E2eActionStatus::DuplicateOrUnknown,
            "completed_media_marker");
    }
    const auto found = incoming_media_probes_.find(marker.probe_id);
    if (found == incoming_media_probes_.end()) {
        return Action(E2eActionStatus::DuplicateOrUnknown,
            "unknown_media_marker");
    }
    auto& pending = found->second;
    if (pending.track_id != track_id || pending.sequence != marker.sequence) {
        return Action(E2eActionStatus::InvalidMessage,
            "media_marker_context_mismatch");
    }
    if (pending.decoded || !ClaimRenderToken(pending.track_id, render_token)) {
        return Action(E2eActionStatus::DuplicateOrUnknown,
            "duplicate_decoded_media_marker");
    }
    pending.decoded = true;
    pending.remote_decode_us = remote_decode_us;
    pending.render_token = render_token;
    return Action(E2eActionStatus::Accepted,
        "decoded_media_marker_accepted");
}

E2eActionResult E2eMeasurementSession::BuildMediaAckAfterRenderSubmit(
        std::string_view track_id,
        std::uint64_t render_token,
        std::int64_t remote_render_submit_us,
        std::string measurement_point,
        std::uint32_t remote_frame_width,
        std::uint32_t remote_frame_height) {
    if (retired_) {
        return Action(E2eActionStatus::Retired, "measurement_session_retired");
    }
    if (!MediaReady()) {
        return Action(E2eActionStatus::NotReady, "media_correlation_not_ready");
    }
    if (!Identifier(track_id) || render_token == 0 ||
        remote_render_submit_us < 0 || !Identifier(measurement_point) ||
        ((remote_frame_width == 0) != (remote_frame_height == 0))) {
        return Action(E2eActionStatus::InvalidMessage,
            "invalid_render_submit");
    }
    (void)ExpireMediaProbes(remote_render_submit_us);
    const auto found = std::find_if(
        incoming_media_probes_.begin(), incoming_media_probes_.end(),
        [&](const auto& entry) {
            return entry.second.decoded &&
                entry.second.track_id == track_id &&
                entry.second.render_token == render_token;
        });
    if (found == incoming_media_probes_.end()) {
        return Action(E2eActionStatus::DuplicateOrUnknown,
            "render_submit_without_decoded_marker");
    }
    if (remote_render_submit_us < found->second.remote_decode_us) {
        return Action(E2eActionStatus::InvalidMessage,
            "render_submit_precedes_decode");
    }

    E2eMessage acknowledgement;
    acknowledgement.kind = E2eMessageKind::MediaAck;
    acknowledgement.session_id = config_.session_id;
    acknowledgement.sender_peer_id = config_.local_peer_id;
    acknowledgement.destination_peer_id = config_.remote_peer_id;
    acknowledgement.sequence = found->second.sequence;
    acknowledgement.protocol_version = negotiation_.protocol_version;
    acknowledgement.nonce = found->second.nonce;
    acknowledgement.track_id = found->second.track_id;
    acknowledgement.probe_id = found->first;
    acknowledgement.remote_decode_us = found->second.remote_decode_us;
    acknowledgement.remote_render_submit_us = remote_render_submit_us;
    acknowledgement.measurement_point = std::move(measurement_point);
    acknowledgement.remote_frame_width = remote_frame_width;
    acknowledgement.remote_frame_height = remote_frame_height;

    RememberIncomingProbe(found->first);
    incoming_media_probes_.erase(found);
    E2eActionResult result = Action(
        E2eActionStatus::Accepted, "media_ack_ready_after_render_submit");
    result.message = std::move(acknowledgement);
    return result;
}

E2eActionResult E2eMeasurementSession::AcceptMediaAck(
        const E2eMessage& acknowledgement,
        std::int64_t local_receive_us) {
    auto validation = ValidateIncoming(
        acknowledgement, E2eMessageKind::MediaAck);
    if (!validation.accepted()) return validation;
    if (!MediaReady()) {
        return Action(E2eActionStatus::NotReady, "media_correlation_not_ready");
    }
    (void)ExpireMediaProbes(local_receive_us);
    if (completed_outgoing_media_probe_set_.contains(
            acknowledgement.probe_id)) {
        return Action(E2eActionStatus::DuplicateOrUnknown,
            "duplicate_media_ack");
    }
    const auto found = pending_media_probes_.find(acknowledgement.probe_id);
    if (found == pending_media_probes_.end()) {
        return Action(E2eActionStatus::DuplicateOrUnknown,
            "unknown_media_ack");
    }
    const auto& pending = found->second;
    if (!ValidMediaIdentity(acknowledgement) ||
        acknowledgement.protocol_version != negotiation_.protocol_version ||
        acknowledgement.track_id != pending.track_id ||
        acknowledgement.nonce != pending.nonce ||
        acknowledgement.sequence != pending.sequence ||
        acknowledgement.remote_decode_us < 0 ||
        acknowledgement.remote_render_submit_us <
            acknowledgement.remote_decode_us ||
        !Identifier(acknowledgement.measurement_point) ||
        local_receive_us < pending.times.marker_send_us) {
        return Action(E2eActionStatus::InvalidMessage,
            "media_ack_mismatch");
    }

    E2eMediaMeasurement measurement;
    measurement.track_id = pending.track_id;
    measurement.probe_id = acknowledgement.probe_id;
    measurement.sequence = acknowledgement.sequence;
    measurement.ack_round_trip_us =
        local_receive_us - pending.times.marker_send_us;
    measurement.measurement_point = acknowledgement.measurement_point;
    if (acknowledgement.remote_frame_width != 0) {
        measurement.remote_frame_width = acknowledgement.remote_frame_width;
        measurement.remote_frame_height = acknowledgement.remote_frame_height;
    }
    const auto mapping = calibrator_.Evaluate(local_receive_us);
    measurement.clock_state = mapping.state;
    measurement.uncertainty_us = mapping.uncertainty_us;
    measurement.one_way_reason = mapping.reason;
    if (mapping.state == ClockCalibrationState::Valid) {
        const auto decode_local = MapClockInterval(mapping,
            acknowledgement.remote_decode_us, false);
        const auto render_local = MapClockInterval(mapping,
            acknowledgement.remote_render_submit_us, false);
        if (decode_local && render_local) {
            measurement.decode_uncertainty_us = decode_local->uncertainty_us;
            measurement.render_uncertainty_us = render_local->uncertainty_us;
            measurement.uncertainty_us = std::max({mapping.uncertainty_us,
                decode_local->uncertainty_us, render_local->uncertainty_us});
        }
        if (!decode_local || !render_local ||
            measurement.uncertainty_us > mapping.maximum_uncertainty_us) {
            measurement.clock_state = ClockCalibrationState::Uncertain;
            measurement.one_way_reason = "clock_event_uncertainty_exceeds_limit";
        } else if (
            decode_local->local_time_us >= pending.times.publication_start_us &&
            render_local->local_time_us >= pending.times.capture_us &&
            render_local->local_time_us <= local_receive_us) {
            measurement.publication_to_decode_us =
                decode_local->local_time_us - pending.times.publication_start_us;
            measurement.capture_to_render_submit_us =
                render_local->local_time_us - pending.times.capture_us;
            measurement.clock_state = ClockCalibrationState::Valid;
            measurement.one_way_reason = "clock_mapped_media_measurements_valid";
        } else {
            measurement.one_way_reason =
                "mapped_media_time_precedes_local_origin";
        }
    }

    const auto completed_probe_id = found->first;
    pending_media_probes_.erase(found);
    RememberProbe(completed_outgoing_media_probes_,
        completed_outgoing_media_probe_set_, completed_probe_id,
        config_.maximum_pending_media_probes);
    E2eActionResult result = Action(
        E2eActionStatus::Accepted, "media_ack_accepted");
    result.media_measurement = std::move(measurement);
    return result;
}

std::size_t E2eMeasurementSession::ExpireMediaProbes(
        std::int64_t now_local_us, std::int64_t maximum_age_us) {
    if (now_local_us < 0 || maximum_age_us <= 0) return 0;
    const auto limit = std::min(maximum_age_us, kMaximumMediaProbeAgeUs);
    return RetireMediaProbes([&](std::string_view, std::int64_t started) {
        return now_local_us >= started && now_local_us - started > limit;
    });
}

void E2eMeasurementSession::CancelMediaTrack(std::string_view track_id) {
    if (track_id.empty()) return;
    RetireMediaProbes([&](std::string_view track, std::int64_t) { return track == track_id; });
}

ClockMapping E2eMeasurementSession::clock_mapping(
        std::int64_t now_local_us) const {
    if (!ClockReady()) {
        ClockMapping result;
        result.state = ClockCalibrationState::Invalid;
        result.reason = negotiation_.reason;
        return result;
    }
    return calibrator_.Evaluate(now_local_us);
}

const E2eNegotiation& E2eMeasurementSession::negotiation() const noexcept {
    return negotiation_;
}

std::size_t E2eMeasurementSession::pending_probe_count() const noexcept {
    return pending_probes_.size();
}

std::size_t E2eMeasurementSession::pending_media_probe_count() const noexcept {
    return pending_media_probes_.size();
}

std::size_t E2eMeasurementSession::pending_incoming_media_probe_count() const noexcept {
    return incoming_media_probes_.size();
}

void E2eMeasurementSession::Retire() {
    retired_ = true;
    pending_probes_.clear();
    ClearMediaState();
    calibrator_.Reset();
    negotiation_ = {};
    negotiation_.reason = "measurement_session_retired";
}

} // namespace livekit::telemetry
