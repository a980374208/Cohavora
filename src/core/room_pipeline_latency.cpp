// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "room.h"

#include "local_video_track.h"
#include "rtc/rtc_video_source.h"
#include "telemetry/session_telemetry.h"
#include "telemetry/stats.h"

#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>

namespace livekit {
namespace {
using Clock = std::chrono::steady_clock;
using Json = nlohmann::json;
using telemetry::PipelineLatencyRow;

constexpr auto kSampleInterval = std::chrono::milliseconds(1800);
constexpr auto kPublisherLifetime = std::chrono::seconds(6);
constexpr std::size_t kMaxPacketBytes = 1024;
constexpr double kMaxMetricMs = 10'000;

double Metric(double value) {
    return std::isfinite(value) && value >= 0 && value <= kMaxMetricMs ? value : -1.0;
}

double WireMetric(const Json& value) {
    if (!value.is_number()) return -1.0;
    return Metric(value.get<double>());
}

struct WindowAverage {
    double seconds = 0;
    uint64_t count = 0;

    double Ms() const {
        return count ? Metric(seconds * 1000 / static_cast<double>(count)) : -1.0;
    }
};

bool TrackSidValid(const std::string& sid) {
    return !sid.empty() && sid.size() <= 64 &&
        std::all_of(sid.begin(), sid.end(), [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-';
        });
}

} // namespace

std::string telemetry::PipelineLatencyJson(const std::vector<PipelineLatencyRow>& rows, double audio_playout_ms) {
    auto result = Json::array();
    if (rows.empty() && audio_playout_ms >= 0.0) {
        result.push_back({{"kind", "room_audio"}, {"audioPlayoutMs", audio_playout_ms}});
    }
    for (const auto& r : rows) {
        result.push_back({{"trackSid", r.track_sid}, {"local", r.local},
            {"captureMs", r.capture_ms}, {"encodeMs", r.encode_ms},
            {"sendQueueMs", r.send_queue_ms}, {"linkRttMs", r.link_rtt_ms},
            {"networkRttEstimateMs", r.estimated_network_ms},
            {"assemblyMs", r.assembly_ms}, {"jitterBufferMs", r.jitter_buffer_ms},
            {"decodeMs", r.decode_ms}, {"renderMs", r.render_ms},
            {"renderDrawMs", r.render_draw_ms}, {"audioPlayoutMs", r.audio_playout_ms}});
    }
    return result.dump();
}

std::string Room::PipelineLatencySnapshotJson() const {
    std::lock_guard room_lock(room_mutex_);
    std::lock_guard stats_lock(pipeline_latency_mutex_);
    if (connection_state_ != ConnectionState::Connected || pipeline_latency_generation_ != session_generation_.load(std::memory_order_acquire) ||
        Clock::now() - pipeline_sample_at_ > kPublisherLifetime) {
        return "[]";
    }
    return telemetry::PipelineLatencyJson(pipeline_rows_, pipeline_audio_playout_ms_);
}

void Room::ReceivePipelineLatency(std::shared_ptr<RemoteParticipant> sender,
                                 const std::vector<uint8_t>& payload, uint64_t generation) {
    if (!sender || payload.empty() || payload.size() > kMaxPacketBytes) return;
    const auto packet = Json::parse(payload.begin(), payload.end(), nullptr, false);
    if (!packet.is_array() || packet.size() != 6 || !packet[0].is_string() ||
        !packet[1].is_number_unsigned()) return;
    const auto sid = packet[0].get<std::string>();
    if (!TrackSidValid(sid)) return;
    const auto sequence = packet[1].get<uint64_t>();
    PipelineLatencyRow row;
    row.track_sid = sid;
    row.capture_ms = WireMetric(packet[2]);
    row.encode_ms = WireMetric(packet[3]);
    row.send_queue_ms = WireMetric(packet[4]);
    row.link_rtt_ms = WireMetric(packet[5]);

    std::lock_guard room_lock(room_mutex_);
    if (!IsNativeGenerationCurrentLocked(generation) ||
        connection_state_ != ConnectionState::Connected) return;
    const auto sender_sid = sender->sid();
    const auto current = remote_participants_.find(sender_sid);
    if (current == remote_participants_.end() || current->second != sender) return;
    const auto publication = sender->get_publication(sid);
    if (!publication || publication->SnapshotState().kind != TrackKind::Video) return;

    std::lock_guard stats_lock(pipeline_latency_mutex_);
    if (pipeline_latency_generation_ != generation) return;
    const auto now = Clock::now();
    const auto existing = pipeline_publishers_.find(sid);
    if (existing != pipeline_publishers_.end() && existing->second.participant_sid == sender_sid &&
        sequence <= existing->second.sequence) {
        return;
    }
    std::erase_if(pipeline_publishers_, [now](const auto& item) {
        return now - item.second.received_at > kPublisherLifetime;
    });
    if (pipeline_publishers_.size() < telemetry::kMaxPipelineTracks || pipeline_publishers_.contains(sid)) {
        pipeline_publishers_.insert_or_assign(sid, PublisherLatency{row, sender_sid, sequence, now});
    }
}

void Room::InvalidatePipelineSamplingLocked() {
    std::lock_guard stats_lock(pipeline_latency_mutex_);
    pipeline_not_before_ = Clock::now();
    pipeline_sample_at_ = {};
    pipeline_peer_coverage_ = 0;
    pipeline_baselines_.clear();
    pipeline_publishers_.clear();
    pipeline_rows_.clear();
    pipeline_audio_playout_ms_ = -1.0;
}

bool Room::SamplePipelineLatency(RoomStatsReport& report, uint64_t generation, Clock::time_point requested_at) {
    if (report.reports.empty()) return false;
    struct Binding {
        std::string sid;
        std::string rtc_id;
        std::string participant_sid;
        uint64_t serial = 0;
        webrtc::scoped_refptr<RtcVideoSource> capture;
        std::shared_ptr<telemetry::RenderActivityProbe> render;
    };
    std::vector<Binding> bindings;
    std::vector<std::vector<uint8_t>> packets;
    std::shared_ptr<LocalParticipant> sender;
    {
        std::lock_guard room_lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation) ||
            connection_state_ != ConnectionState::Connected) return false;
        std::lock_guard stats_lock(pipeline_latency_mutex_);
        if (requested_at <= pipeline_not_before_ || Clock::now() - requested_at > kPublisherLifetime) return false;
        sender = local_participant_;
        if (sender) {
            for (const auto& [sid, publication] : sender->tracks()) {
                if (bindings.size() >= telemetry::kMaxPipelineTracks) break;
                const auto video = std::dynamic_pointer_cast<LocalVideoTrack>(publication->track());
                if (!video || video->muted() || !TrackSidValid(sid)) continue;
                const auto rtc = video->rtc_track();
                if (rtc) bindings.push_back({sid, rtc->id(), {}, 0, video->rtc_source(), {}});
            }
        }
        for (const auto& binding : remote_track_sinks_) {
            if (bindings.size() >= telemetry::kMaxPipelineTracks) break;
            if (!binding.render_telemetry_probe ||
                !binding.media_binding->active.load(std::memory_order_acquire) ||
                !TrackSidValid(binding.track_key.publication_sid)) continue;
            bindings.push_back({binding.track_key.publication_sid, binding.rtc_track_id,
                binding.track_key.participant.sid, binding.binding_serial, {},
                binding.render_telemetry_probe});
        }

        if (pipeline_latency_generation_ != generation) {
            pipeline_latency_generation_ = generation;
            pipeline_sample_at_ = {};
            pipeline_peer_coverage_ = 0;
            pipeline_baselines_.clear();
            pipeline_publishers_.clear();
            pipeline_rows_.clear();
            pipeline_audio_playout_ms_ = -1.0;
        }
        if (requested_at <= pipeline_sample_at_) return false;
        unsigned peer_coverage = 0;
        for (const auto& stats : report.reports) {
            peer_coverage |= 1u << static_cast<unsigned>(stats.peer_role);
        }
        if (peer_coverage == pipeline_peer_coverage_ &&
            requested_at - pipeline_sample_at_ < kSampleInterval) {
            report.audio_playout_ms = pipeline_audio_playout_ms_;
            return true;
        }
        const auto now = Clock::now();
        const bool window_valid = requested_at - pipeline_sample_at_ <= kPublisherLifetime;
        pipeline_sample_at_ = requested_at;
        pipeline_peer_coverage_ = peer_coverage;
        pipeline_rows_.clear();
        decltype(pipeline_baselines_) next_baselines;

        const auto accumulate = [&](const std::string& key, const PipelineCounters& current,
                                    std::array<WindowAverage, 6>& sums) {
            const auto previous = pipeline_baselines_.find(key);
            if (window_valid && previous != pipeline_baselines_.end()) {
                for (std::size_t i = 0; i < current.size(); ++i) {
                    const auto& a = previous->second[i];
                    const auto& b = current[i];
                    if (std::isfinite(a.total) && std::isfinite(b.total) &&
                        a.total >= 0 && b.total >= a.total && b.count > a.count) {
                        sums[i].seconds += b.total - a.total;
                        sums[i].count += b.count - a.count;
                    }
                }
            }
            if (next_baselines.size() < telemetry::kMaxPipelineTracks * 8)
                next_baselines.emplace(key, current);
        };

        WindowAverage playout;
        for (std::size_t pc = 0; pc < report.reports.size(); ++pc) {
            const auto& stats = report.reports[pc];
            const auto key = "audio/" + stats.PeerKey(pc) + "/";
            for (const auto& stream : stats.audio_playout) {
                if (!stream.total_playout_delay_available || !stream.total_samples_count_available) continue;
                PipelineCounters counters{};
                counters[0] = {stream.total_playout_delay, stream.total_samples_count};
                std::array<WindowAverage, 6> sums{};
                accumulate(key + stream.id, counters, sums);
                playout.seconds += sums[0].seconds;
                playout.count += sums[0].count;
            }
        }
        pipeline_audio_playout_ms_ = playout.Ms();
        report.audio_playout_ms = pipeline_audio_playout_ms_;

        for (const auto& binding : bindings) {
            PipelineLatencyRow row;
            row.track_sid = binding.sid;
            row.local = !binding.render;
            const auto rtt = row.local ? report.publisher_rtt_ms : report.subscriber_rtt_ms;
            row.link_rtt_ms = rtt > 0 ? Metric(rtt) : -1.0;
            row.audio_playout_ms = pipeline_audio_playout_ms_;
            const auto prefix = binding.sid + "/" + std::to_string(binding.serial) + "/";
            std::array<WindowAverage, 6> sums{};
            for (std::size_t pc = 0; pc < report.reports.size(); ++pc) {
                const auto& stats = report.reports[pc];
                const auto key = prefix + stats.PeerKey(pc) + "/";
                if (row.local) {
                    for (const auto& stream : stats.outbound_rtp) {
                        if (stream.kind != "video") continue;
                        const bool source_matches = stream.media_source_id_available &&
                            std::any_of(stats.video_sources.begin(), stats.video_sources.end(), [&](const auto& source) {
                                return source.id == stream.media_source_id && source.track_identifier_available &&
                                    source.track_identifier == binding.rtc_id;
                            });
                        const bool mid_matches = stream.mid_available &&
                            std::any_of(stats.senders.begin(), stats.senders.end(), [&](const auto& rtc_sender) {
                                return rtc_sender.mid_available && rtc_sender.mid == stream.mid &&
                                    rtc_sender.track_id == binding.rtc_id;
                            });
                        if (!source_matches && !mid_matches) continue;
                        PipelineCounters counters{};
                        if (stream.total_encode_time_available && stream.frames_encoded_available)
                            counters[0] = {stream.total_encode_time, stream.frames_encoded};
                        if (stream.total_packet_send_delay && stream.packets_sent_available)
                            counters[1] = {*stream.total_packet_send_delay, stream.packets_sent};
                        if (stream.packets_sent_available) counters[5] = {0.0, stream.packets_sent};
                        accumulate(key + stream.id, counters, sums);
                    }
                } else {
                    for (const auto& stream : stats.inbound_rtp) {
                        if (stream.kind != "video" || !stream.track_identifier_available ||
                            stream.track_identifier != binding.rtc_id) continue;
                        PipelineCounters counters{};
                        if (stream.total_assembly_time && stream.frames_assembled_from_multiple_packets)
                            counters[2] = {*stream.total_assembly_time, *stream.frames_assembled_from_multiple_packets};
                        if (stream.jitter_buffer_delay_available && stream.jitter_buffer_emitted_count_available)
                            counters[3] = {stream.jitter_buffer_delay, stream.jitter_buffer_emitted_count};
                        if (stream.total_decode_time_available && stream.frames_decoded_available)
                            counters[4] = {stream.total_decode_time, stream.frames_decoded};
                        accumulate(key + stream.id, counters, sums);
                    }
                }
            }

            if (row.local) {
                if (binding.capture) {
                    const auto ms = binding.capture->TakeCapturePreprocessMs();
                    if (window_valid) row.capture_ms = ms;
                }
                row.encode_ms = sums[0].Ms();
                row.send_queue_ms = sums[1].Ms();
                if (sums[5].count && sender && sender->permission().can_publish_data) {
                    const auto sequence = std::chrono::duration_cast<std::chrono::milliseconds>(
                        now.time_since_epoch()).count();
                    const auto wire = Json::array({binding.sid, static_cast<uint64_t>(sequence),
                        row.capture_ms, row.encode_ms, row.send_queue_ms, row.link_rtt_ms}).dump();
                    packets.emplace_back(wire.begin(), wire.end());
                }
            } else {
                const auto render_ms = binding.render->pipeline_submit.TakeMs();
                const auto draw_ms = binding.render->pipeline_draw.TakeMs();
                if (window_valid) {
                    row.render_ms = render_ms;
                    row.render_draw_ms = draw_ms;
                }
                row.assembly_ms = sums[2].Ms();
                row.jitter_buffer_ms = sums[3].Ms();
                row.decode_ms = sums[4].Ms();
                const auto entry = pipeline_publishers_.find(binding.sid);
                if (entry != pipeline_publishers_.end() &&
                    entry->second.participant_sid == binding.participant_sid &&
                    now - entry->second.received_at <= kPublisherLifetime) {
                    const auto& remote = entry->second.row;
                    row.capture_ms = remote.capture_ms;
                    row.encode_ms = remote.encode_ms;
                    row.send_queue_ms = remote.send_queue_ms;
                    if (row.link_rtt_ms >= 0 && remote.link_rtt_ms >= 0)
                        row.estimated_network_ms = (row.link_rtt_ms + remote.link_rtt_ms) / 2;
                }
            }
            pipeline_rows_.push_back(std::move(row));
        }
        pipeline_baselines_ = std::move(next_baselines);
    }
    // PublishData takes the Room lock and applies the existing data encryption
    // policy and generation gate, so dispatch only after both locks are released.
    for (const auto& packet : packets) {
        PublishData(packet, false, {}, telemetry::kPipelinePublisherTopic, generation, sender.get());
    }
    return true;
}

} // namespace livekit
