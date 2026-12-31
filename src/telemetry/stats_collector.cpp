// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "stats_collector.h"
#include "webrtc_manager.h"
#include "api/stats/rtcstats_objects.h"
#include <cstring>
#include <iostream>
#include <type_traits>
#include <map>

namespace livekit {

namespace {

// The packaged WebRTC task ABI only accepts small trivial captures. The
// registry is non-owning: dropping a queued task cannot keep the waiter or
// its native refs alive. A late task cannot claim a reused pointer address.
template<class Payload>
struct PendingStatsTask {
    using Id = std::uint64_t;
    struct Registry {
        std::mutex mutex;
        Id next = 0;
        std::map<Id, std::weak_ptr<Payload>> entries;
    };
    static Registry& registry() {
        static Registry value;
        return value;
    }
    static Id install(const std::shared_ptr<RtcStatsState>& state, Payload payload) {
        auto& r = registry();
        Id id;
        {
            std::lock_guard lock(r.mutex);
            id = ++r.next;
        }
        std::shared_ptr<Payload> owned(new Payload(std::move(payload)), [id](Payload* ptr) {
            auto& r = registry();
            {
                std::lock_guard lock(r.mutex);
                r.entries.erase(id);
            }
            delete ptr;
        });
        {
            std::lock_guard lock(r.mutex);
            r.entries.emplace(id, owned);
        }
        std::lock_guard lock(state->mutex);
        state->pending_task = std::move(owned);
        return id;
    }
    static std::shared_ptr<Payload> take(Id id) {
        auto& r = registry();
        std::lock_guard lock(r.mutex);
        auto entry = r.entries.extract(id);
        return entry.empty() ? nullptr : entry.mapped().lock();
    }
};

const char* DirectionName(webrtc::RtpTransceiverDirection direction) {
    switch (direction) {
    case webrtc::RtpTransceiverDirection::kSendRecv: return "sendrecv";
    case webrtc::RtpTransceiverDirection::kSendOnly: return "sendonly";
    case webrtc::RtpTransceiverDirection::kRecvOnly: return "recvonly";
    case webrtc::RtpTransceiverDirection::kInactive: return "inactive";
    case webrtc::RtpTransceiverDirection::kStopped: return "stopped";
    }
    return "unknown";
}

std::vector<RtpSenderDiagnostic> CollectSenderDiagnostics(
    webrtc::PeerConnectionInterface& peer) {
    std::vector<RtpSenderDiagnostic> result;
    for (const auto& transceiver : peer.GetTransceivers()) {
        if (!transceiver) continue;
        const auto sender = transceiver->sender();
        if (!sender) continue;
        const auto track = sender->track();
        if (!track) continue;
        RtpSenderDiagnostic item;
        item.track_id = track->id();
        item.kind = track->kind();
        item.track_enabled = track->enabled();
        item.direction = DirectionName(transceiver->direction());
        const auto mid = transceiver->mid();
        item.mid_available = mid.has_value();
        if (mid) item.mid = *mid;
        const auto current_direction = transceiver->current_direction();
        item.current_direction_available = current_direction.has_value();
        if (current_direction) item.current_direction = DirectionName(*current_direction);
        const auto parameters = sender->GetParameters();
        item.encoding_count = parameters.encodings.size();
        for (const auto& encoding : parameters.encodings) {
            if (encoding.active) ++item.active_encoding_count;
        }
        result.push_back(std::move(item));
    }
    return result;
}

AudioSourceStats ParseAudioSourceStats(const webrtc::RTCAudioSourceStats& source) {
    AudioSourceStats item;
    item.id = source.id();
    item.track_identifier_available = source.track_identifier.has_value();
    item.kind_available = source.kind.has_value();
    item.audio_level_available = source.audio_level.has_value();
    item.total_audio_energy_available = source.total_audio_energy.has_value();
    item.total_samples_duration_available = source.total_samples_duration.has_value();
    item.echo_return_loss_available = source.echo_return_loss.has_value();
    item.echo_return_loss_enhancement_available =
        source.echo_return_loss_enhancement.has_value();
    if (item.track_identifier_available) item.track_identifier = *source.track_identifier;
    if (item.kind_available) item.kind = *source.kind;
    if (item.audio_level_available) item.audio_level = *source.audio_level;
    if (item.total_audio_energy_available) {
        item.total_audio_energy = *source.total_audio_energy;
    }
    if (item.total_samples_duration_available) {
        item.total_samples_duration = *source.total_samples_duration;
    }
    if (item.echo_return_loss_available) {
        item.echo_return_loss = *source.echo_return_loss;
    }
    if (item.echo_return_loss_enhancement_available) {
        item.echo_return_loss_enhancement = *source.echo_return_loss_enhancement;
    }
    return item;
}

VideoSourceStats ParseVideoSourceStats(const webrtc::RTCVideoSourceStats& source) {
    VideoSourceStats item;
    item.id = source.id();
    item.track_identifier_available = source.track_identifier.has_value();
    item.kind_available = source.kind.has_value();
    item.width_available = source.width.has_value();
    item.height_available = source.height.has_value();
    item.frames_available = source.frames.has_value();
    item.frames_per_second_available = source.frames_per_second.has_value();
    if (item.track_identifier_available) item.track_identifier = *source.track_identifier;
    if (item.kind_available) item.kind = *source.kind;
    if (item.width_available) item.width = *source.width;
    if (item.height_available) item.height = *source.height;
    if (item.frames_available) item.frames = *source.frames;
    if (item.frames_per_second_available) {
        item.frames_per_second = *source.frames_per_second;
    }
    return item;
}

} // namespace

webrtc::scoped_refptr<RtcStatsCollectorBridge> RtcStatsCollectorBridge::Create(std::shared_ptr<RtcStatsState> state) {
    return webrtc::make_ref_counted<RtcStatsCollectorBridge>(std::move(state));
}

void RtcStatsCollectorBridge::OnStatsDelivered(const webrtc::scoped_refptr<const webrtc::RTCStatsReport>& report) {
    if (!state_) return;

    std::optional<StatsReport> parsed;
    if (report) {
        parsed = ParseRtcStatsReport(*report);
    }

    std::function<void(RtcStatsCollectionResult)> completion;
    RtcStatsLateCompletion late_completion;
    RtcStatsCollectionResult result;
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        if (state_->done) {
            if (state_->timed_out && !state_->late_reported) {
                state_->late_reported = true;
                late_completion = state_->late_completion;
            }
        } else {
            if (parsed) {
                parsed->senders = state_->senders;
                parsed->senders_available = state_->senders_available;
                if (!state_->completion) state_->report = std::move(*parsed);
                state_->status = RtcStatsCollectionStatus::Success;
            } else {
                state_->status = RtcStatsCollectionStatus::Failed;
            }
            state_->done = true;
            result.status = state_->status;
            if (state_->completion) result.report = std::move(parsed);
            completion = std::move(state_->completion);
        }
    }
    state_->cv.notify_all();
    if (completion) {
        completion(std::move(result));
    }
    if (late_completion) {
        late_completion();
    }
}

StatsReport ParseRtcStatsReport(const webrtc::RTCStatsReport& report) {
    StatsReport result;
    result.timestamp_ms = report.timestamp().ms();
    const bool distinct_source_types =
        static_cast<const void*>(webrtc::RTCAudioSourceStats::kType) !=
        static_cast<const void*>(webrtc::RTCVideoSourceStats::kType);

    for (const auto& stats : report) {
        if (stats.type() == webrtc::RTCInboundRtpStreamStats::kType) {
            const auto& inbound = static_cast<const webrtc::RTCInboundRtpStreamStats&>(stats);
            InboundRtpStreamStats item;
            item.id = inbound.id();
            item.kind_available = inbound.kind.has_value();
            item.track_identifier_available = inbound.track_identifier.has_value();
            item.mid_available = inbound.mid.has_value();
            item.frames_decoded_available = inbound.frames_decoded.has_value();
            item.frames_dropped_available = inbound.frames_dropped.has_value();
            item.frame_width_available = inbound.frame_width.has_value();
            item.frame_height_available = inbound.frame_height.has_value();
            item.frames_per_second_available = inbound.frames_per_second.has_value();
            item.codec_id_available = inbound.codec_id.has_value();
            item.frames_received_available = inbound.frames_received.has_value();
            item.decoder_implementation_available =
                inbound.decoder_implementation.has_value();
            item.power_efficient_decoder_available =
                inbound.power_efficient_decoder.has_value();
            item.packets_received_available = inbound.packets_received.has_value();
            item.bytes_received_available = inbound.bytes_received.has_value();
            item.packets_lost_available = inbound.packets_lost.has_value();
            item.jitter_available = inbound.jitter.has_value();
            item.fec_packets_received_available = inbound.fec_packets_received.has_value();
            item.fec_bytes_received_available = inbound.fec_bytes_received.has_value();
            item.fec_packets_discarded_available = inbound.fec_packets_discarded.has_value();
            item.retransmitted_packets_received_available =
                inbound.retransmitted_packets_received.has_value();
            item.retransmitted_bytes_received_available =
                inbound.retransmitted_bytes_received.has_value();
            item.fir_count_available = inbound.fir_count.has_value();
            item.pli_count_available = inbound.pli_count.has_value();
            item.nack_count_available = inbound.nack_count.has_value();
            item.freeze_count_available = inbound.freeze_count.has_value();
            item.total_freezes_duration_available =
                inbound.total_freezes_duration.has_value();
            item.total_decode_time_available = inbound.total_decode_time.has_value();
            item.total_assembly_time = inbound.total_assembly_time;
            item.frames_assembled_from_multiple_packets = inbound.frames_assembled_from_multiple_packets;
            item.total_processing_delay = inbound.total_processing_delay;
            item.total_samples_received_available =
                inbound.total_samples_received.has_value();
            item.concealed_samples_available = inbound.concealed_samples.has_value();
            item.silent_concealed_samples_available =
                inbound.silent_concealed_samples.has_value();
            item.concealment_events_available = inbound.concealment_events.has_value();
            item.inserted_samples_for_deceleration_available =
                inbound.inserted_samples_for_deceleration.has_value();
            item.removed_samples_for_acceleration_available =
                inbound.removed_samples_for_acceleration.has_value();
            item.jitter_buffer_delay_available = inbound.jitter_buffer_delay.has_value();
            item.jitter_buffer_target_delay_available =
                inbound.jitter_buffer_target_delay.has_value();
            item.jitter_buffer_minimum_delay_available =
                inbound.jitter_buffer_minimum_delay.has_value();
            item.jitter_buffer_emitted_count_available =
                inbound.jitter_buffer_emitted_count.has_value();
            item.audio_level_available = inbound.audio_level.has_value();
            if (item.kind_available) item.kind = *inbound.kind;
            if (item.track_identifier_available) item.track_identifier = *inbound.track_identifier;
            if (item.mid_available) item.mid = *inbound.mid;
            if (inbound.ssrc.has_value()) item.ssrc = std::to_string(*inbound.ssrc);
            item.key_frames_decoded = inbound.key_frames_decoded;
            if (inbound.bytes_received.has_value()) item.bytes_received = *inbound.bytes_received;
            if (inbound.packets_received.has_value()) item.packets_received = *inbound.packets_received;
            if (item.fec_packets_received_available) {
                item.fec_packets_received = *inbound.fec_packets_received;
            }
            if (item.fec_bytes_received_available) {
                item.fec_bytes_received = *inbound.fec_bytes_received;
            }
            if (item.fec_packets_discarded_available) {
                item.fec_packets_discarded = *inbound.fec_packets_discarded;
            }
            if (item.retransmitted_packets_received_available) {
                item.retransmitted_packets_received =
                    *inbound.retransmitted_packets_received;
            }
            if (item.retransmitted_bytes_received_available) {
                item.retransmitted_bytes_received =
                    *inbound.retransmitted_bytes_received;
            }
            if (item.fir_count_available) item.fir_count = *inbound.fir_count;
            if (item.pli_count_available) item.pli_count = *inbound.pli_count;
            if (item.nack_count_available) item.nack_count = *inbound.nack_count;
            if (inbound.packets_lost.has_value()) item.packets_lost = *inbound.packets_lost;
            if (inbound.jitter.has_value()) item.jitter = *inbound.jitter;
            if (item.frames_decoded_available) item.frames_decoded = *inbound.frames_decoded;
            if (item.frames_dropped_available) item.frames_dropped = *inbound.frames_dropped;
            if (item.codec_id_available) item.codec_id = *inbound.codec_id;
            if (item.frames_received_available) {
                item.frames_received = *inbound.frames_received;
            }
            if (item.decoder_implementation_available) {
                item.decoder_implementation = *inbound.decoder_implementation;
            }
            if (item.power_efficient_decoder_available) {
                item.power_efficient_decoder = *inbound.power_efficient_decoder;
            }
            if (item.frame_width_available) item.frame_width = *inbound.frame_width;
            if (item.frame_height_available) item.frame_height = *inbound.frame_height;
            if (item.frames_per_second_available) {
                item.frames_per_second = *inbound.frames_per_second;
            }
            if (item.freeze_count_available) item.freeze_count = *inbound.freeze_count;
            if (item.total_freezes_duration_available) {
                item.total_freezes_duration = *inbound.total_freezes_duration;
            }
            if (item.total_decode_time_available) {
                item.total_decode_time = *inbound.total_decode_time;
            }
            if (item.total_samples_received_available) {
                item.total_samples_received = *inbound.total_samples_received;
            }
            if (item.concealed_samples_available) {
                item.concealed_samples = *inbound.concealed_samples;
            }
            if (item.silent_concealed_samples_available) {
                item.silent_concealed_samples = *inbound.silent_concealed_samples;
            }
            if (item.concealment_events_available) {
                item.concealment_events = *inbound.concealment_events;
            }
            if (item.inserted_samples_for_deceleration_available) {
                item.inserted_samples_for_deceleration =
                    *inbound.inserted_samples_for_deceleration;
            }
            if (item.removed_samples_for_acceleration_available) {
                item.removed_samples_for_acceleration =
                    *inbound.removed_samples_for_acceleration;
            }
            if (item.jitter_buffer_delay_available) {
                item.jitter_buffer_delay = *inbound.jitter_buffer_delay;
            }
            if (item.jitter_buffer_target_delay_available) {
                item.jitter_buffer_target_delay = *inbound.jitter_buffer_target_delay;
            }
            if (item.jitter_buffer_minimum_delay_available) {
                item.jitter_buffer_minimum_delay = *inbound.jitter_buffer_minimum_delay;
            }
            if (item.jitter_buffer_emitted_count_available) {
                item.jitter_buffer_emitted_count = *inbound.jitter_buffer_emitted_count;
            }
            if (item.audio_level_available) item.audio_level = *inbound.audio_level;

            result.inbound_rtp.push_back(item);
        } else if (stats.type() == webrtc::RTCOutboundRtpStreamStats::kType) {
            const auto& outbound = static_cast<const webrtc::RTCOutboundRtpStreamStats&>(stats);
            OutboundRtpStreamStats item;
            item.id = outbound.id();
            item.kind_available = outbound.kind.has_value();
            item.bytes_sent_available = outbound.bytes_sent.has_value();
            item.packets_sent_available = outbound.packets_sent.has_value();
            item.frames_encoded_available = outbound.frames_encoded.has_value();
            item.media_source_id_available = outbound.media_source_id.has_value();
            item.mid_available = outbound.mid.has_value();
            item.rid_available = outbound.rid.has_value();
            item.retransmitted_packets_sent_available =
                outbound.retransmitted_packets_sent.has_value();
            item.retransmitted_bytes_sent_available =
                outbound.retransmitted_bytes_sent.has_value();
            item.fir_count_available = outbound.fir_count.has_value();
            item.pli_count_available = outbound.pli_count.has_value();
            item.nack_count_available = outbound.nack_count.has_value();
            item.frame_width_available = outbound.frame_width.has_value();
            item.frame_height_available = outbound.frame_height.has_value();
            item.frames_per_second_available = outbound.frames_per_second.has_value();
            item.quality_limitation_reason_available =
                outbound.quality_limitation_reason.has_value();
            item.quality_limitation_durations_available =
                outbound.quality_limitation_durations.has_value();
            item.quality_limitation_resolution_changes_available =
                outbound.quality_limitation_resolution_changes.has_value();
            item.codec_id_available = outbound.codec_id.has_value();
            item.frames_sent_available = outbound.frames_sent.has_value();
            item.total_encode_time_available = outbound.total_encode_time.has_value();
            item.total_packet_send_delay = outbound.total_packet_send_delay;
            item.encoder_implementation_available =
                outbound.encoder_implementation.has_value();
            item.power_efficient_encoder_available =
                outbound.power_efficient_encoder.has_value();
            item.scalability_mode_available = outbound.scalability_mode.has_value();
            if (item.kind_available) item.kind = *outbound.kind;
            if (outbound.ssrc.has_value()) item.ssrc = std::to_string(*outbound.ssrc);
            if (item.bytes_sent_available) item.bytes_sent = *outbound.bytes_sent;
            if (item.packets_sent_available) item.packets_sent = *outbound.packets_sent;
            if (item.frames_encoded_available) item.frames_encoded = *outbound.frames_encoded;
            item.key_frames_encoded = outbound.key_frames_encoded;
            if (item.media_source_id_available) {
                item.media_source_id = *outbound.media_source_id;
            }
            if (item.mid_available) item.mid = *outbound.mid;
            if (item.rid_available) item.rid = *outbound.rid;
            if (item.retransmitted_packets_sent_available) {
                item.retransmitted_packets_sent = *outbound.retransmitted_packets_sent;
            }
            if (item.retransmitted_bytes_sent_available) {
                item.retransmitted_bytes_sent = *outbound.retransmitted_bytes_sent;
            }
            if (item.fir_count_available) item.fir_count = *outbound.fir_count;
            if (item.pli_count_available) item.pli_count = *outbound.pli_count;
            if (item.nack_count_available) item.nack_count = *outbound.nack_count;
            if (item.frame_width_available) item.frame_width = *outbound.frame_width;
            if (item.frame_height_available) item.frame_height = *outbound.frame_height;
            if (item.frames_per_second_available) {
                item.frames_per_second = *outbound.frames_per_second;
            }
            if (item.quality_limitation_reason_available) {
                item.quality_limitation_reason = *outbound.quality_limitation_reason;
            }
            if (item.quality_limitation_durations_available) {
                item.quality_limitation_durations.insert(
                    outbound.quality_limitation_durations->begin(),
                    outbound.quality_limitation_durations->end());
            }
            if (item.quality_limitation_resolution_changes_available) {
                item.quality_limitation_resolution_changes =
                    *outbound.quality_limitation_resolution_changes;
            }
            if (item.codec_id_available) item.codec_id = *outbound.codec_id;
            if (item.frames_sent_available) item.frames_sent = *outbound.frames_sent;
            if (item.total_encode_time_available) {
                item.total_encode_time = *outbound.total_encode_time;
            }
            if (item.encoder_implementation_available) {
                item.encoder_implementation = *outbound.encoder_implementation;
            }
            if (item.power_efficient_encoder_available) {
                item.power_efficient_encoder = *outbound.power_efficient_encoder;
            }
            if (item.scalability_mode_available) {
                item.scalability_mode = *outbound.scalability_mode;
            }

            result.outbound_rtp.push_back(item);
        } else if (stats.type() == webrtc::RTCRemoteInboundRtpStreamStats::kType) {
            const auto& remote_inbound = static_cast<const webrtc::RTCRemoteInboundRtpStreamStats&>(stats);
            RemoteInboundRtpStreamStats item;
            item.id = remote_inbound.id();
            if (remote_inbound.ssrc.has_value()) item.ssrc = std::to_string(*remote_inbound.ssrc);
            item.local_id_available = remote_inbound.local_id.has_value();
            item.round_trip_time_available = remote_inbound.round_trip_time.has_value();
            item.fraction_lost_available = remote_inbound.fraction_lost.has_value();
            item.total_round_trip_time_available =
                remote_inbound.total_round_trip_time.has_value();
            item.round_trip_time_measurements_available =
                remote_inbound.round_trip_time_measurements.has_value();
            if (item.local_id_available) item.local_id = *remote_inbound.local_id;
            if (item.round_trip_time_available) {
                item.round_trip_time = *remote_inbound.round_trip_time;
            }
            if (item.fraction_lost_available) {
                item.fraction_lost = *remote_inbound.fraction_lost;
            }
            if (item.total_round_trip_time_available) {
                item.total_round_trip_time = *remote_inbound.total_round_trip_time;
            }
            if (item.round_trip_time_measurements_available) {
                item.round_trip_time_measurements =
                    *remote_inbound.round_trip_time_measurements;
            }

            result.remote_inbound_rtp.push_back(item);
        } else if (stats.type() == webrtc::RTCAudioPlayoutStats::kType) {
            const auto& playout =
                static_cast<const webrtc::RTCAudioPlayoutStats&>(stats);
            AudioPlayoutStats item;
            item.id = playout.id();
            item.synthesized_samples_events_available =
                playout.synthesized_samples_events.has_value();
            item.synthesized_samples_duration_available =
                playout.synthesized_samples_duration.has_value();
            item.total_playout_delay_available =
                playout.total_playout_delay.has_value();
            item.total_samples_count_available =
                playout.total_samples_count.has_value();
            if (item.synthesized_samples_events_available) {
                item.synthesized_samples_events = *playout.synthesized_samples_events;
            }
            if (item.synthesized_samples_duration_available) {
                item.synthesized_samples_duration = *playout.synthesized_samples_duration;
            }
            if (item.total_playout_delay_available) {
                item.total_playout_delay = *playout.total_playout_delay;
            }
            if (item.total_samples_count_available) {
                item.total_samples_count = *playout.total_samples_count;
            }
            result.audio_playout.push_back(std::move(item));
        } else if (stats.type() == webrtc::RTCIceCandidatePairStats::kType) {
            const auto& pair = static_cast<const webrtc::RTCIceCandidatePairStats&>(stats);
            CandidatePairStats item;
            item.id = pair.id();
            if (pair.state.has_value()) item.state = *pair.state;
            if (pair.transport_id.has_value()) item.transport_id = *pair.transport_id;
            if (pair.local_candidate_id.has_value()) {
                item.local_candidate_id = *pair.local_candidate_id;
            }
            if (pair.remote_candidate_id.has_value()) {
                item.remote_candidate_id = *pair.remote_candidate_id;
            }
            item.current_round_trip_time_available =
                pair.current_round_trip_time.has_value();
            item.available_outgoing_bitrate_available =
                pair.available_outgoing_bitrate.has_value();
            item.available_incoming_bitrate_available =
                pair.available_incoming_bitrate.has_value();
            item.packets_sent_available = pair.packets_sent.has_value();
            item.packets_received_available = pair.packets_received.has_value();
            item.bytes_sent_available = pair.bytes_sent.has_value();
            item.bytes_received_available = pair.bytes_received.has_value();
            if (item.current_round_trip_time_available) {
                item.current_round_trip_time = *pair.current_round_trip_time;
            }
            if (item.available_outgoing_bitrate_available) {
                item.available_outgoing_bitrate = *pair.available_outgoing_bitrate;
            }
            if (item.available_incoming_bitrate_available) {
                item.available_incoming_bitrate = *pair.available_incoming_bitrate;
            }
            if (item.packets_sent_available) item.packets_sent = *pair.packets_sent;
            if (item.packets_received_available) {
                item.packets_received = *pair.packets_received;
            }
            if (item.bytes_sent_available) item.bytes_sent = *pair.bytes_sent;
            if (item.bytes_received_available) item.bytes_received = *pair.bytes_received;

            result.candidate_pairs.push_back(item);
        } else if (stats.type() == webrtc::RTCLocalIceCandidateStats::kType ||
                   stats.type() == webrtc::RTCRemoteIceCandidateStats::kType) {
            const auto& candidate = static_cast<const webrtc::RTCIceCandidateStats&>(stats);
            IceCandidateStats item;
            item.id = candidate.id();
            item.remote = stats.type() == webrtc::RTCRemoteIceCandidateStats::kType;
            item.network_type_available = candidate.network_type.has_value();
            item.protocol_available = candidate.protocol.has_value();
            item.relay_protocol_available = candidate.relay_protocol.has_value();
            item.candidate_type_available = candidate.candidate_type.has_value();
            item.tcp_type_available = candidate.tcp_type.has_value();
            if (item.network_type_available) item.network_type = *candidate.network_type;
            if (item.protocol_available) item.protocol = *candidate.protocol;
            if (item.relay_protocol_available) item.relay_protocol = *candidate.relay_protocol;
            if (item.candidate_type_available) item.candidate_type = *candidate.candidate_type;
            if (item.tcp_type_available) item.tcp_type = *candidate.tcp_type;
            result.ice_candidates.push_back(std::move(item));
        } else if (stats.type() == webrtc::RTCTransportStats::kType) {
            const auto& transport = static_cast<const webrtc::RTCTransportStats&>(stats);
            TransportStats item;
            item.id = transport.id();
            item.selected_candidate_pair_id_available =
                transport.selected_candidate_pair_id.has_value();
            item.selected_candidate_pair_changes_available =
                transport.selected_candidate_pair_changes.has_value();
            item.dtls_state_available = transport.dtls_state.has_value();
            item.ice_role_available = transport.ice_role.has_value();
            item.ice_state_available = transport.ice_state.has_value();
            item.bytes_sent_available = transport.bytes_sent.has_value();
            item.packets_sent_available = transport.packets_sent.has_value();
            item.bytes_received_available = transport.bytes_received.has_value();
            item.packets_received_available = transport.packets_received.has_value();
            if (item.selected_candidate_pair_id_available) {
                item.selected_candidate_pair_id = *transport.selected_candidate_pair_id;
            }
            if (item.selected_candidate_pair_changes_available) {
                item.selected_candidate_pair_changes =
                    *transport.selected_candidate_pair_changes;
            }
            if (item.dtls_state_available) item.dtls_state = *transport.dtls_state;
            if (item.ice_role_available) item.ice_role = *transport.ice_role;
            if (item.ice_state_available) item.ice_state = *transport.ice_state;
            if (item.bytes_sent_available) item.bytes_sent = *transport.bytes_sent;
            if (item.packets_sent_available) item.packets_sent = *transport.packets_sent;
            if (item.bytes_received_available) {
                item.bytes_received = *transport.bytes_received;
            }
            if (item.packets_received_available) {
                item.packets_received = *transport.packets_received;
            }
            result.transports.push_back(std::move(item));
        } else if (stats.type() == webrtc::RTCCodecStats::kType) {
            const auto& codec = static_cast<const webrtc::RTCCodecStats&>(stats);
            CodecStats item;
            item.id = codec.id();
            item.mime_type_available = codec.mime_type.has_value();
            item.clock_rate_available = codec.clock_rate.has_value();
            item.channels_available = codec.channels.has_value();
            item.payload_type_available = codec.payload_type.has_value();
            if (item.mime_type_available) item.mime_type = *codec.mime_type;
            if (item.clock_rate_available) item.clock_rate = *codec.clock_rate;
            if (item.channels_available) item.channels = *codec.channels;
            if (item.payload_type_available) item.payload_type = *codec.payload_type;
            result.codecs.push_back(std::move(item));
        } else if (stats.type() == webrtc::RTCRemoteOutboundRtpStreamStats::kType) {
            const auto& remote_outbound =
                static_cast<const webrtc::RTCRemoteOutboundRtpStreamStats&>(stats);
            RemoteOutboundRtpStreamStats item;
            item.id = remote_outbound.id();
            item.kind_available = remote_outbound.kind.has_value();
            item.ssrc_available = remote_outbound.ssrc.has_value();
            item.local_id_available = remote_outbound.local_id.has_value();
            item.packets_sent_available = remote_outbound.packets_sent.has_value();
            item.bytes_sent_available = remote_outbound.bytes_sent.has_value();
            item.remote_timestamp_available =
                remote_outbound.remote_timestamp.has_value();
            item.reports_sent_available = remote_outbound.reports_sent.has_value();
            item.round_trip_time_available =
                remote_outbound.round_trip_time.has_value();
            item.total_round_trip_time_available =
                remote_outbound.total_round_trip_time.has_value();
            item.round_trip_time_measurements_available =
                remote_outbound.round_trip_time_measurements.has_value();
            if (item.kind_available) item.kind = *remote_outbound.kind;
            if (item.ssrc_available) item.ssrc = std::to_string(*remote_outbound.ssrc);
            if (item.local_id_available) item.local_id = *remote_outbound.local_id;
            if (item.packets_sent_available) {
                item.packets_sent = *remote_outbound.packets_sent;
            }
            if (item.bytes_sent_available) {
                item.bytes_sent = *remote_outbound.bytes_sent;
            }
            if (item.remote_timestamp_available) {
                item.remote_timestamp = *remote_outbound.remote_timestamp;
            }
            if (item.reports_sent_available) {
                item.reports_sent = *remote_outbound.reports_sent;
            }
            if (item.round_trip_time_available) {
                item.round_trip_time = *remote_outbound.round_trip_time;
            }
            if (item.total_round_trip_time_available) {
                item.total_round_trip_time = *remote_outbound.total_round_trip_time;
            }
            if (item.round_trip_time_measurements_available) {
                item.round_trip_time_measurements =
                    *remote_outbound.round_trip_time_measurements;
            }
            result.remote_outbound_rtp.push_back(std::move(item));
        } else if (distinct_source_types &&
                   stats.type() == webrtc::RTCAudioSourceStats::kType) {
            result.audio_sources.push_back(ParseAudioSourceStats(
                static_cast<const webrtc::RTCAudioSourceStats&>(stats)));
        } else if (distinct_source_types &&
                   stats.type() == webrtc::RTCVideoSourceStats::kType) {
            result.video_sources.push_back(ParseVideoSourceStats(
                static_cast<const webrtc::RTCVideoSourceStats&>(stats)));
        } else if (!distinct_source_types &&
                   (stats.type() == webrtc::RTCMediaSourceStats::kType ||
                    std::strcmp(stats.type(), "media-source") == 0)) {
            const auto& media_source =
                static_cast<const webrtc::RTCMediaSourceStats&>(stats);
            if (media_source.kind.has_value() && *media_source.kind == "audio") {
                result.audio_sources.push_back(ParseAudioSourceStats(
                    static_cast<const webrtc::RTCAudioSourceStats&>(stats)));
            } else if (media_source.kind.has_value() && *media_source.kind == "video") {
                result.video_sources.push_back(ParseVideoSourceStats(
                    static_cast<const webrtc::RTCVideoSourceStats&>(stats)));
            }
        } else if (stats.type() == webrtc::RTCDataChannelStats::kType) {
            const auto& dc = static_cast<const webrtc::RTCDataChannelStats&>(stats);
            DataChannelStats item;
            item.id = dc.id();
            item.label_available = dc.label.has_value();
            item.protocol_available = dc.protocol.has_value();
            item.data_channel_identifier_available =
                dc.data_channel_identifier.has_value();
            item.state_available = dc.state.has_value();
            item.messages_sent_available = dc.messages_sent.has_value();
            item.bytes_sent_available = dc.bytes_sent.has_value();
            item.messages_received_available = dc.messages_received.has_value();
            item.bytes_received_available = dc.bytes_received.has_value();
            if (item.label_available) item.label = *dc.label;
            if (item.protocol_available) item.protocol = *dc.protocol;
            if (item.data_channel_identifier_available) {
                item.data_channel_identifier = *dc.data_channel_identifier;
            }
            if (item.state_available) item.state = *dc.state;
            if (item.messages_sent_available) item.messages_sent = *dc.messages_sent;
            if (item.bytes_sent_available) item.bytes_sent = *dc.bytes_sent;
            if (item.messages_received_available) {
                item.messages_received = *dc.messages_received;
            }
            if (item.bytes_received_available) item.bytes_received = *dc.bytes_received;
            result.data_channels.push_back(std::move(item));
        }
    }

#if defined(COHAVORA_VP8_DECODE_RESOLUTION_US)
    // Source metadata only: an observed zero tick is not a zero-cost frame.
    for (auto& stream : result.inbound_rtp) {
        if (!stream.total_decode_time_available || !stream.codec_id_available ||
            !stream.decoder_implementation_available || stream.decoder_implementation != "libvpx") continue;
        for (const auto& codec : result.codecs) {
            if (codec.id == stream.codec_id && codec.mime_type_available && codec.mime_type == "video/VP8") {
                stream.decode_resolution_us = COHAVORA_VP8_DECODE_RESOLUTION_US;
                break;
            }
        }
    }
#endif
    // The selected relationship is defined by RTCTransportStats. nominated is
    // intentionally ignored because it is not proof that a pair carries media.
    for (const auto& transport : result.transports) {
        if (!transport.selected_candidate_pair_id_available ||
            transport.selected_candidate_pair_id.empty()) {
            continue;
        }
        for (auto& pair : result.candidate_pairs) {
            if (pair.id != transport.selected_candidate_pair_id) continue;
            pair.current_pair = true;
            pair.selected_relationship_available = true;
            if (pair.transport_id.empty()) pair.transport_id = transport.id;
            break;
        }
    }

    return result;
}

bool RequestRtcStats(
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer_connection,
    std::shared_ptr<RtcStatsState> state) {
    auto* signaling = WebRTCManager::Instance().signaling_thread();
    if (!peer_connection || !state || !signaling || signaling->IsQuitting()) {
        return false;
    }

    // The bundled WebRTC and the application's Abseil headers use different
    // AnyInvocable move/dispose operation values. Only a small trivial closure
    // may cross PostTask's ABI boundary: its manager ignores those values.
    struct StatsTaskParams {
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer;
        std::weak_ptr<RtcStatsState> waiter;
    };
    using Pending = PendingStatsTask<StatsTaskParams>;
    const auto id = Pending::install(state, StatsTaskParams{std::move(peer_connection), state});
    auto task = [id] {
        auto owned = Pending::take(id);
        if (!owned) return;
        const auto waiter = owned->waiter.lock();
        if (!waiter) return;
        {
            std::lock_guard lock(waiter->mutex);
            waiter->pending_task.reset();
            if (waiter->done) return;
        }
        std::vector<RtpSenderDiagnostic> senders;
        bool senders_available = false;
        try {
            // All native accesses and temporary ref-counted objects stay on
            // signaling; do not hold the completion mutex across native calls.
            senders = CollectSenderDiagnostics(*owned->peer);
            senders_available = true;
        } catch (...) {
            // Optional diagnostics must not change publication or prevent the
            // existing RTP collection when a sender snapshot cannot be read.
        }
        {
            std::lock_guard lock(waiter->mutex);
            if (waiter->done) return;
            waiter->senders = std::move(senders);
            waiter->senders_available = senders_available;
        }
        auto callback = RtcStatsCollectorBridge::Create(waiter);
        // WebRTC retains the callback until delivery. The task itself owns no
        // callback reference whose destruction could cross the ABI boundary.
        owned->peer->GetStats(callback.get());
    };
    static_assert(std::is_trivially_copyable_v<decltype(task)>);
    static_assert(sizeof(task) <= 2 * sizeof(void*));
    signaling->PostTask(task);
    return true;
}

bool RequestRtcSenderStats(
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer_connection,
    webrtc::scoped_refptr<webrtc::RtpSenderInterface> sender,
    std::shared_ptr<RtcStatsState> state) {
    auto* signaling = WebRTCManager::Instance().signaling_thread();
    if (!peer_connection || !sender || !state || !signaling || signaling->IsQuitting()) {
        return false;
    }

    struct SenderStatsParams {
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer;
        webrtc::scoped_refptr<webrtc::RtpSenderInterface> sender;
        std::weak_ptr<RtcStatsState> waiter;
    };
    using Pending = PendingStatsTask<SenderStatsParams>;
    const auto id = Pending::install(state, SenderStatsParams{
        std::move(peer_connection), std::move(sender), state});
    auto task = [id] {
        auto owned = Pending::take(id);
        if (!owned) return;
        const auto waiter = owned->waiter.lock();
        if (!waiter) return;
        {
            std::lock_guard lock(waiter->mutex);
            waiter->pending_task.reset();
            if (waiter->done) return;
        }
        auto callback = RtcStatsCollectorBridge::Create(waiter);
        owned->peer->GetStats(std::move(owned->sender), std::move(callback));
    };
    static_assert(std::is_trivially_copyable_v<decltype(task)>);
    static_assert(sizeof(task) <= 2 * sizeof(void*));
    signaling->PostTask(task);
    return true;
}

bool RequestRtcReceiverStats(
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer_connection,
    webrtc::scoped_refptr<webrtc::RtpReceiverInterface> receiver,
    std::shared_ptr<RtcStatsState> state) {
    auto* signaling = WebRTCManager::Instance().signaling_thread();
    if (!peer_connection || !receiver || !state || !signaling || signaling->IsQuitting()) {
        return false;
    }

    struct ReceiverStatsParams {
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer;
        webrtc::scoped_refptr<webrtc::RtpReceiverInterface> receiver;
        std::weak_ptr<RtcStatsState> waiter;
    };
    using Pending = PendingStatsTask<ReceiverStatsParams>;
    const auto id = Pending::install(state, ReceiverStatsParams{
        std::move(peer_connection), std::move(receiver), state});
    auto task = [id] {
        auto owned = Pending::take(id);
        if (!owned) return;
        const auto waiter = owned->waiter.lock();
        if (!waiter) return;
        {
            std::lock_guard lock(waiter->mutex);
            waiter->pending_task.reset();
            if (waiter->done) return;
        }
        auto callback = RtcStatsCollectorBridge::Create(waiter);
        owned->peer->GetStats(std::move(owned->receiver), std::move(callback));
    };
    static_assert(std::is_trivially_copyable_v<decltype(task)>);
    static_assert(sizeof(task) <= 2 * sizeof(void*));
    signaling->PostTask(task);
    return true;
}

std::optional<StatsReport> CollectRtcSenderStatsSync(
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer_connection,
    const std::string& track_id,
    std::chrono::milliseconds timeout) {
    auto* signaling = WebRTCManager::Instance().signaling_thread();
    if (!peer_connection || track_id.empty() || !signaling ||
        signaling->IsQuitting() || signaling->IsCurrent()) {
        return std::nullopt;
    }

    auto state = std::make_shared<RtcStatsState>();
    struct LookupParams {
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer;
        std::string track_id;
        std::weak_ptr<RtcStatsState> waiter;
    };
    using Pending = PendingStatsTask<LookupParams>;
    const auto id = Pending::install(state, LookupParams{std::move(peer_connection), track_id, state});
    auto task = [id] {
        auto owned = Pending::take(id);
        if (!owned) return;
        const auto waiter = owned->waiter.lock();
        if (!waiter) return;
        {
            std::lock_guard lock(waiter->mutex);
            waiter->pending_task.reset();
            if (waiter->done) return;
        }
        webrtc::scoped_refptr<webrtc::RtpSenderInterface> matched;
        for (const auto& sender : owned->peer->GetSenders()) {
            if (sender && sender->track() && sender->track()->id() == owned->track_id) {
                matched = sender;
                break;
            }
        }
        if (!matched) {
            {
                std::lock_guard lock(waiter->mutex);
                waiter->done = true;
                waiter->status = RtcStatsCollectionStatus::Rejected;
            }
            waiter->cv.notify_all();
            return;
        }
        auto callback = RtcStatsCollectorBridge::Create(waiter);
        owned->peer->GetStats(std::move(matched), std::move(callback));
    };
    static_assert(std::is_trivially_copyable_v<decltype(task)>);
    static_assert(sizeof(task) <= 2 * sizeof(void*));
    signaling->PostTask(task);

    std::unique_lock<std::mutex> lock(state->mutex);
    if (!state->cv.wait_for(lock, timeout, [&state]() { return state->done; })) {
        state->done = true;
        state->timed_out = true;
        state->status = RtcStatsCollectionStatus::Timeout;
        return std::nullopt;
    }
    if (state->status == RtcStatsCollectionStatus::Success) {
        return state->report;
    }
    return std::nullopt;
}

std::optional<StatsReport> CollectRtcReceiverStatsSync(
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer_connection,
    const std::string& track_id,
    std::chrono::milliseconds timeout) {
    auto* signaling = WebRTCManager::Instance().signaling_thread();
    if (!peer_connection || track_id.empty() || !signaling ||
        signaling->IsQuitting() || signaling->IsCurrent()) {
        return std::nullopt;
    }

    auto state = std::make_shared<RtcStatsState>();
    struct LookupParams {
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer;
        std::string track_id;
        std::weak_ptr<RtcStatsState> waiter;
    };
    using Pending = PendingStatsTask<LookupParams>;
    const auto id = Pending::install(state, LookupParams{std::move(peer_connection), track_id, state});
    auto task = [id] {
        auto owned = Pending::take(id);
        if (!owned) return;
        const auto waiter = owned->waiter.lock();
        if (!waiter) return;
        {
            std::lock_guard lock(waiter->mutex);
            waiter->pending_task.reset();
            if (waiter->done) return;
        }
        webrtc::scoped_refptr<webrtc::RtpReceiverInterface> matched;
        for (const auto& receiver : owned->peer->GetReceivers()) {
            if (receiver && receiver->track() && receiver->track()->id() == owned->track_id) {
                matched = receiver;
                break;
            }
        }
        if (!matched) {
            {
                std::lock_guard lock(waiter->mutex);
                waiter->done = true;
                waiter->status = RtcStatsCollectionStatus::Rejected;
            }
            waiter->cv.notify_all();
            return;
        }
        auto callback = RtcStatsCollectorBridge::Create(waiter);
        owned->peer->GetStats(std::move(matched), std::move(callback));
    };
    static_assert(std::is_trivially_copyable_v<decltype(task)>);
    static_assert(sizeof(task) <= 2 * sizeof(void*));
    signaling->PostTask(task);

    std::unique_lock<std::mutex> lock(state->mutex);
    if (!state->cv.wait_for(lock, timeout, [&state]() { return state->done; })) {
        state->done = true;
        state->timed_out = true;
        state->status = RtcStatsCollectionStatus::Timeout;
        return std::nullopt;
    }
    if (state->status == RtcStatsCollectionStatus::Success) {
        return state->report;
    }
    return std::nullopt;
}

asio::awaitable<RtcStatsCollectionResult> CollectRtcStatsDetailed(
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer_connection,
    asio::any_io_executor executor,
    std::chrono::milliseconds timeout,
    RtcStatsLateCompletion late_completion,
    std::shared_ptr<void> executor_lifetime) {
    if (!peer_connection) {
        co_return RtcStatsCollectionResult{
            RtcStatsCollectionStatus::Rejected, std::nullopt};
    }

    co_return co_await asio::async_initiate<
        decltype(asio::use_awaitable),
        void(RtcStatsCollectionResult)>(
        [peer_connection = std::move(peer_connection), executor, timeout,
         late_completion = std::move(late_completion),
         executor_lifetime = std::move(executor_lifetime)](auto handler) mutable {
            using Handler = decltype(handler);
            struct CompletionOwner {
                // Native delivery may retain this after Room has disconnected.
                // Handler/timer/executor must all die before the context lease.
                std::shared_ptr<void> lifetime;
                asio::any_io_executor executor;
                std::shared_ptr<asio::steady_timer> timer;
                Handler handler;
            };
            auto owner = std::make_shared<CompletionOwner>(CompletionOwner{
                std::move(executor_lifetime), executor,
                std::make_shared<asio::steady_timer>(executor, timeout),
                std::move(handler)});
            auto state = std::make_shared<RtcStatsState>();

            if (late_completion) {
                state->late_completion = std::move(late_completion);
            }
            state->completion = [owner](RtcStatsCollectionResult result) mutable {
                asio::post(owner->executor, [owner, result = std::move(result)]() mutable {
                    std::error_code ignored;
                    owner->timer->cancel(ignored);
                    owner->handler(std::move(result));
                });
            };

            owner->timer->async_wait([state, owner](const std::error_code& error) mutable {
                if (error) {
                    return;
                }
                {
                    std::lock_guard lock(state->mutex);
                    if (state->done) {
                        return;
                    }
                    state->done = true;
                    state->timed_out = true;
                    state->status = RtcStatsCollectionStatus::Timeout;
                    state->completion = {};
                }
                owner->handler(RtcStatsCollectionResult{
                    RtcStatsCollectionStatus::Timeout, std::nullopt});
            });

            if (!RequestRtcStats(std::move(peer_connection), state)) {
                std::function<void(RtcStatsCollectionResult)> completion;
                {
                    std::lock_guard lock(state->mutex);
                    if (!state->done) {
                        state->done = true;
                        state->status = RtcStatsCollectionStatus::Rejected;
                        completion = std::move(state->completion);
                    }
                }
                state->cv.notify_all();
                if (completion) {
                    completion(RtcStatsCollectionResult{
                        RtcStatsCollectionStatus::Rejected, std::nullopt});
                }
            }
        },
        asio::use_awaitable);
}

asio::awaitable<std::optional<StatsReport>> CollectRtcStats(
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> peer_connection,
    asio::any_io_executor executor,
    std::chrono::milliseconds timeout,
    std::shared_ptr<void> executor_lifetime) {
    auto result = co_await CollectRtcStatsDetailed(
        std::move(peer_connection), executor, timeout, {}, std::move(executor_lifetime));
    if (result.status != RtcStatsCollectionStatus::Success) {
        co_return std::nullopt;
    }
    co_return std::move(result.report);
}

} // namespace livekit
