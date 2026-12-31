// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "telemetry/pipeline_latency.h"

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
#include <unordered_map>
#include <optional>
#include <chrono>

namespace livekit {

/// @brief Base WebRTC Stats data structure
struct RtcStatsData {
    std::string id;
    std::int64_t timestamp_ms{0};
};

/// @brief Downstream/received RTP media stream statistics (Inbound RTP)
struct InboundRtpStreamStats {
    std::string id;
    std::string kind; // "audio" or "video"
    std::string track_identifier;
    std::string mid;
    std::string ssrc;
    std::uint64_t bytes_received{0};
    std::uint64_t packets_received{0};
    std::int64_t packets_lost{0};
    double jitter{0.0};
    std::uint32_t frames_decoded{0};
    std::uint32_t frames_dropped{0};
    std::uint32_t frame_width{0};
    std::uint32_t frame_height{0};
    double frames_per_second{0.0};
    std::string codec_id;
    std::uint32_t frames_received{0};
    std::string decoder_implementation;
    bool power_efficient_decoder{false};

    // NET-07 cumulative counters. A missing native field remains distinct
    // from a measured zero; window deltas are computed by SessionTelemetry.
    std::uint64_t fec_packets_received{0};
    std::uint64_t fec_bytes_received{0};
    std::uint64_t fec_packets_discarded{0};
    std::uint64_t retransmitted_packets_received{0};
    std::uint64_t retransmitted_bytes_received{0};
    std::uint32_t fir_count{0};
    std::uint32_t pli_count{0};
    std::uint32_t nack_count{0};
    bool packets_received_available{false};
    bool bytes_received_available{false};
    bool packets_lost_available{false};
    bool jitter_available{false};
    bool fec_packets_received_available{false};
    bool fec_bytes_received_available{false};
    bool fec_packets_discarded_available{false};
    bool retransmitted_packets_received_available{false};
    bool retransmitted_bytes_received_available{false};
    bool fir_count_available{false};
    bool pli_count_available{false};
    bool nack_count_available{false};

    // A missing native member is not a measured zero.
    bool kind_available{false};
    bool track_identifier_available{false};
    bool mid_available{false};
    bool frames_decoded_available{false};
    bool frames_dropped_available{false};
    bool frame_width_available{false};
    bool frame_height_available{false};
    bool frames_per_second_available{false};
    bool codec_id_available{false};
    bool frames_received_available{false};
    bool decoder_implementation_available{false};
    bool power_efficient_decoder_available{false};
    std::uint32_t freeze_count{0};
    double total_freezes_duration{0.0};
    double total_decode_time{0.0};
    std::optional<double> total_assembly_time;
    std::optional<std::uint32_t> frames_assembled_from_multiple_packets;
    std::optional<double> total_processing_delay;
    bool freeze_count_available{false};
    bool total_freezes_duration_available{false};
    bool total_decode_time_available{false};

    // Audio-only cumulative counters. Consumers must take deltas per stats ID
    // before calculating ratios or average jitter-buffer delay.
    std::uint64_t total_samples_received{0};
    std::uint64_t concealed_samples{0};
    std::uint64_t silent_concealed_samples{0};
    std::uint64_t concealment_events{0};
    std::uint64_t inserted_samples_for_deceleration{0};
    std::uint64_t removed_samples_for_acceleration{0};
    double jitter_buffer_delay{0.0};
    double jitter_buffer_target_delay{0.0};
    double jitter_buffer_minimum_delay{0.0};
    std::uint64_t jitter_buffer_emitted_count{0};
    double audio_level{0.0};
    bool total_samples_received_available{false};
    bool concealed_samples_available{false};
    bool silent_concealed_samples_available{false};
    bool concealment_events_available{false};
    bool inserted_samples_for_deceleration_available{false};
    bool removed_samples_for_acceleration_available{false};
    bool jitter_buffer_delay_available{false};
    bool jitter_buffer_target_delay_available{false};
    bool jitter_buffer_minimum_delay_available{false};
    bool jitter_buffer_emitted_count_available{false};
    bool audio_level_available{false};
    // Native cumulative time remains seconds; this is not a precision upgrade.
    std::uint32_t decode_resolution_us = 0;
    std::optional<std::uint32_t> key_frames_decoded;
};

struct AudioPlayoutStats {
    std::string id;
    std::uint64_t synthesized_samples_events{0};
    double synthesized_samples_duration{0.0};
    double total_playout_delay{0.0};
    std::uint64_t total_samples_count{0};
    bool synthesized_samples_events_available{false};
    bool synthesized_samples_duration_available{false};
    bool total_playout_delay_available{false};
    bool total_samples_count_available{false};
};

/// @brief Upstream/sent RTP media stream statistics (Outbound RTP)
struct OutboundRtpStreamStats {
    std::string id;
    std::string kind; // "audio" or "video"
    std::string ssrc;
    std::uint64_t bytes_sent{0};
    std::uint64_t packets_sent{0};
    std::uint32_t frames_encoded{0};
    double frames_per_second{0.0};
    std::string codec_id;
    std::uint32_t frames_sent{0};
    double total_encode_time{0.0};
    std::optional<double> total_packet_send_delay;
    std::string encoder_implementation;
    bool power_efficient_encoder{false};
    std::string scalability_mode;

    // NET-07 and VID-07 cumulative/native values. The reason and duration
    // labels are WebRTC-defined categories, not application root-cause claims.
    std::uint64_t retransmitted_packets_sent{0};
    std::uint64_t retransmitted_bytes_sent{0};
    std::uint32_t fir_count{0};
    std::uint32_t pli_count{0};
    std::uint32_t nack_count{0};
    std::uint32_t frame_width{0};
    std::uint32_t frame_height{0};
    std::string quality_limitation_reason;
    std::unordered_map<std::string, double> quality_limitation_durations;
    std::uint32_t quality_limitation_resolution_changes{0};
    bool retransmitted_packets_sent_available{false};
    bool retransmitted_bytes_sent_available{false};
    bool fir_count_available{false};
    bool pli_count_available{false};
    bool nack_count_available{false};
    bool frame_width_available{false};
    bool frame_height_available{false};
    bool frames_per_second_available{false};
    bool quality_limitation_reason_available{false};
    bool quality_limitation_durations_available{false};
    bool quality_limitation_resolution_changes_available{false};
    bool codec_id_available{false};
    bool frames_sent_available{false};
    bool total_encode_time_available{false};
    bool encoder_implementation_available{false};
    bool power_efficient_encoder_available{false};
    bool scalability_mode_available{false};

    // Preserve the numeric defaults for existing consumers, but diagnostic
    // consumers must check availability before interpreting a value as zero.
    bool kind_available{false};
    bool bytes_sent_available{false};
    bool packets_sent_available{false};
    bool frames_encoded_available{false};
    std::string media_source_id;
    bool media_source_id_available{false};
    std::string mid;
    std::string rid;
    bool mid_available{false};
    bool rid_available{false};
    std::optional<std::uint32_t> key_frames_encoded;
};

/// @brief RTCP feedback statistics from remote receiver (Remote Inbound RTP)
struct RemoteInboundRtpStreamStats {
    std::string id;
    std::string ssrc;
    std::string local_id;
    double round_trip_time{0.0}; // RTT in seconds
    double fraction_lost{0.0};   // Packet loss fraction (0.0 - 1.0)
    double total_round_trip_time{0.0};
    std::uint64_t round_trip_time_measurements{0};
    bool local_id_available{false};
    bool round_trip_time_available{false};
    bool fraction_lost_available{false};
    bool total_round_trip_time_available{false};
    bool round_trip_time_measurements_available{false};
};

/// @brief RTCP SR sender statistics from remote sender (Remote Outbound RTP)
struct RemoteOutboundRtpStreamStats {
    std::string id;
    std::string kind;
    bool kind_available{false};
    std::string ssrc;
    bool ssrc_available{false};
    std::string local_id;
    bool local_id_available{false};
    std::uint64_t packets_sent{0};
    bool packets_sent_available{false};
    std::uint64_t bytes_sent{0};
    bool bytes_sent_available{false};
    double remote_timestamp{0.0};
    bool remote_timestamp_available{false};
    std::uint64_t reports_sent{0};
    bool reports_sent_available{false};
    double round_trip_time{0.0};
    bool round_trip_time_available{false};
    double total_round_trip_time{0.0};
    bool total_round_trip_time_available{false};
    std::uint64_t round_trip_time_measurements{0};
    bool round_trip_time_measurements_available{false};
};

/// @brief Audio capture/source statistics including optional 3A echo metrics
struct AudioSourceStats {
    std::string id;
    std::string track_identifier;
    bool track_identifier_available{false};
    std::string kind;
    bool kind_available{false};
    double audio_level{0.0};
    bool audio_level_available{false};
    double total_audio_energy{0.0};
    bool total_audio_energy_available{false};
    double total_samples_duration{0.0};
    bool total_samples_duration_available{false};
    double echo_return_loss{0.0};
    bool echo_return_loss_available{false};
    double echo_return_loss_enhancement{0.0};
    bool echo_return_loss_enhancement_available{false};
};

/// @brief Video capture/source resolution and frame rate statistics
struct VideoSourceStats {
    std::string id;
    std::string track_identifier;
    bool track_identifier_available{false};
    std::string kind;
    bool kind_available{false};
    std::uint32_t width{0};
    bool width_available{false};
    std::uint32_t height{0};
    bool height_available{false};
    std::uint32_t frames{0};
    bool frames_available{false};
    double frames_per_second{0.0};
    bool frames_per_second_available{false};
};

/// @brief WebRTC DataChannel cumulative throughput and state statistics
struct DataChannelStats {
    std::string id;
    std::string label;
    bool label_available{false};
    std::string protocol;
    bool protocol_available{false};
    std::int32_t data_channel_identifier{0};
    bool data_channel_identifier_available{false};
    std::string state;
    bool state_available{false};
    std::uint32_t messages_sent{0};
    bool messages_sent_available{false};
    std::uint64_t bytes_sent{0};
    bool bytes_sent_available{false};
    std::uint32_t messages_received{0};
    bool messages_received_available{false};
    std::uint64_t bytes_received{0};
    bool bytes_received_available{false};
};

/// @brief ICE candidate pair and network connection quality statistics (Candidate Pair)
struct CandidatePairStats {
    std::string id;
    std::string state;
    std::string transport_id;
    std::string local_candidate_id;
    std::string remote_candidate_id;
    bool current_pair{false};
    bool selected_relationship_available{false};
    double current_round_trip_time{0.0}; // RTT in seconds
    double available_outgoing_bitrate{0.0}; // Estimated available outgoing bitrate (bps)
    double available_incoming_bitrate{0.0}; // Estimated available incoming bitrate (bps)
    std::uint64_t packets_sent{0};
    std::uint64_t packets_received{0};
    std::uint64_t bytes_sent{0};
    std::uint64_t bytes_received{0};
    bool current_round_trip_time_available{false};
    bool available_outgoing_bitrate_available{false};
    bool available_incoming_bitrate_available{false};
    bool packets_sent_available{false};
    bool packets_received_available{false};
    bool bytes_sent_available{false};
    bool bytes_received_available{false};
};

struct IceCandidateStats {
    std::string id;
    bool remote{false};
    std::string network_type;
    std::string protocol;
    std::string relay_protocol;
    std::string candidate_type;
    std::string tcp_type;
    bool network_type_available{false};
    bool protocol_available{false};
    bool relay_protocol_available{false};
    bool candidate_type_available{false};
    bool tcp_type_available{false};
};

struct TransportStats {
    std::string id;
    std::string selected_candidate_pair_id;
    std::string dtls_state;
    std::string ice_role;
    std::string ice_state;
    std::uint64_t bytes_sent{0};
    std::uint64_t packets_sent{0};
    std::uint64_t bytes_received{0};
    std::uint64_t packets_received{0};
    std::uint32_t selected_candidate_pair_changes{0};
    bool selected_candidate_pair_id_available{false};
    bool selected_candidate_pair_changes_available{false};
    bool dtls_state_available{false};
    bool ice_role_available{false};
    bool ice_state_available{false};
    bool bytes_sent_available{false};
    bool packets_sent_available{false};
    bool bytes_received_available{false};
    bool packets_received_available{false};
};

struct CodecStats {
    std::string id;
    std::string mime_type;
    std::uint32_t clock_rate{0};
    std::uint32_t channels{0};
    std::uint32_t payload_type{0};
    bool mime_type_available{false};
    bool clock_rate_available{false};
    bool channels_available{false};
    bool payload_type_available{false};
};

// Plain-data sender state captured on WebRTC's signaling thread. No native
// track, transceiver or sender reference crosses into the room executor.
struct RtpSenderDiagnostic {
    std::string track_id;
    std::string kind;
    std::string mid;
    std::string direction;
    std::string current_direction;
    bool mid_available{false};
    bool current_direction_available{false};
    bool track_enabled{false};
    // An empty encoding list means the encoder state is not yet available.
    std::size_t encoding_count{0};
    std::size_t active_encoding_count{0};
};

/// @brief Aggregated WebRTC Stats report
struct StatsReport {
    enum class PeerRole { Unknown, Publisher, Subscriber, Shared };

    std::int64_t timestamp_ms{0};
    std::vector<InboundRtpStreamStats> inbound_rtp;
    std::vector<OutboundRtpStreamStats> outbound_rtp;
    std::vector<RemoteInboundRtpStreamStats> remote_inbound_rtp;
    std::vector<CandidatePairStats> candidate_pairs;
    std::vector<IceCandidateStats> ice_candidates;
    std::vector<TransportStats> transports;
    std::vector<CodecStats> codecs;
    std::vector<AudioPlayoutStats> audio_playout;
    std::vector<AudioSourceStats> audio_sources;
    std::vector<VideoSourceStats> video_sources;
    std::vector<DataChannelStats> data_channels;
    std::vector<RemoteOutboundRtpStreamStats> remote_outbound_rtp;
    std::vector<RtpSenderDiagnostic> senders;
    bool senders_available{false};
    PeerRole peer_role{PeerRole::Unknown};

    // A room report may contain only one successful peer even on dual-PC sessions.
    [[nodiscard]] std::string PeerKey(std::size_t fallback_index) const {
        switch (peer_role) {
        case PeerRole::Publisher: return "pub";
        case PeerRole::Subscriber: return "sub";
        case PeerRole::Shared: return "shared";
        case PeerRole::Unknown: return std::to_string(fallback_index);
        }
        return std::to_string(fallback_index);
    }
};

/// @brief LiveKit room-level summary statistics snapshot (RoomStatsReport)
struct RoomStatsReport {
    std::int64_t timestamp_ms{0};
    double publisher_rtt_ms{0.0};
    double subscriber_rtt_ms{0.0};
    std::uint64_t total_bytes_sent{0};
    std::uint64_t total_bytes_received{0};
    double available_outgoing_bitrate{0.0};
    std::vector<StatsReport> reports;
    // Counts physical PeerConnection instances, not publisher/subscriber
    // logical roles. In Single-PC mode publisher and subscriber count once.
    std::uint32_t actual_peer_connection_count{0};
    std::uint32_t successful_peer_connection_count{0};
    std::uint32_t timed_out_peer_connection_count{0};
    std::uint32_t rejected_peer_connection_count{0};
    double audio_playout_ms{-1.0};
    telemetry::PipelineWindowPtr pipeline_latency;
    bool pipeline_reused = false;
    bool superseded = false;
};

} // namespace livekit
