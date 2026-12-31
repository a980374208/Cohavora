// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "room.h"

#include "local_video_track.h"
#include "rtc/rtc_video_source.h"
#include "telemetry/session_telemetry.h"
#include "telemetry/stats.h"
#include "telemetry/frame_trace_controller.h"
#include "telemetry/pipeline_latency_metrics.h"

#include <algorithm>
#include <array>
#include <asio/steady_timer.hpp>
#include <cmath>
#include <nlohmann/json.hpp>

namespace livekit {
namespace {
using Clock = std::chrono::steady_clock;
using Json = nlohmann::json;
using namespace telemetry::pipeline;
using telemetry::PipelineLatencyRow;
using telemetry::kPipelineLifetime;

constexpr std::size_t kMaxPacketBytes = 1024;

double WireMetric(const Json& value) {
    if (!value.is_number()) return -1.0;
    return Metric(value.get<double>());
}

// Length-prefix externally supplied strings so delimiters cannot alias a
// different stream. Changes of dimensions, RID or codec start a new layer.
std::string Part(const std::string& value) {
    return std::to_string(value.size()) + ":" + value;
}

template<class Stream>
std::string StreamKey(const Stream& stream) {
    std::string key = Part(stream.id) + Part(stream.ssrc) + Part(stream.mid) + Part(stream.codec_id);
    if constexpr (requires { stream.rid; }) key += Part(stream.rid) + Part(stream.scalability_mode);
    return key + (stream.frame_width_available ? std::to_string(stream.frame_width) : "?") + "x" +
           (stream.frame_height_available ? std::to_string(stream.frame_height) : "?");
}

bool TrackSidValid(const std::string& sid) {
    return !sid.empty() && sid.size() <= 64 &&
        std::all_of(sid.begin(), sid.end(), [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-';
        });
}

} // namespace

std::string telemetry::PipelineLatencyJson(const PipelineLatencyWindow& window) {
    return pipeline::ProjectRows(window).dump();
}

std::string Room::PipelineLatencyStructuredJson() const {
    telemetry::PipelineWindowPtr window;
    {
        std::lock_guard room_lock(room_mutex_);
        std::lock_guard stats_lock(pipeline_latency_mutex_);
        if (!pipeline_window_ || connection_state_ != ConnectionState::Connected ||
            pipeline_latency_generation_ != session_generation_.load(std::memory_order_acquire) ||
            Clock::now() - pipeline_sample_at_ > kPipelineLifetime) return "[]";
        window = pipeline_window_;
    }
    const auto now = Clock::now();
    telemetry::PipelineLatencyWindow copy = *window;
    for (auto& row : copy.rows) {
        if (row.local || row.remote_age_ms < 0 || now <= copy.sampled_at) continue;
        const auto total_age = (now - copy.sampled_at) + std::chrono::milliseconds(row.remote_age_ms);
        if (total_age <= kPipelineLifetime) continue;
        for (auto stage : {Stage::Capture, Stage::Encode, Stage::SendQueue, Stage::NetworkEstimate}) {
            if (row[stage].ms >= 0.0 || row[stage].reason == Reason::RemoteWindowUnknown ||
                row[stage].reason == Reason::Ok) {
                row[stage] = {-1.0, 0, Reason::Expired, row[stage].resolution_us};
            }
        }
    }
    return ProjectRows(copy).dump();
}

std::unordered_map<uint64_t, Room::PipelineDisplayInfo>
Room::PipelineDisplayNames(uint64_t generation) const {
    std::unordered_map<uint64_t, PipelineDisplayInfo> names;
    std::lock_guard room_lock(room_mutex_);
    std::lock_guard stats_lock(pipeline_latency_mutex_);
    if (!pipeline_window_ || pipeline_latency_generation_ != generation ||
        !IsNativeGenerationCurrentLocked(generation) || connection_state_ != ConnectionState::Connected ||
        Clock::now() - pipeline_sample_at_ > kPipelineLifetime) return names;
    const auto& rows = pipeline_window_->rows;
    for (size_t i = 0; i < rows.size() && i < pipeline_sids_.size(); ++i) {
        const auto& sid = pipeline_sids_[i];
        const auto& row = rows[i];
        if (row.local) {
            if (local_participant_) {
                if (auto pub = local_participant_->get_publication(sid))
                    names.emplace(row.track_index, PipelineDisplayInfo{{}, pub->SnapshotState().source});
            }
            continue;
        }
        for (const auto& sink : remote_track_sinks_) {
            if (sink.track_key.publication_sid != sid) continue;
            const auto it = remote_participants_.find(sink.track_key.participant.sid);
            if (it == remote_participants_.end()) continue;
            const auto& participant = it->second;
            if (auto pub = participant->get_publication(sid)) {
                auto name = participant->name();
                if (name.empty()) name = participant->identity();
                names.emplace(row.track_index, PipelineDisplayInfo{std::move(name), pub->SnapshotState().source});
            }
            break;
        }
    }
    return names;
}

void Room::ReceivePipelineLatency(std::shared_ptr<RemoteParticipant> sender,
                                 const std::vector<uint8_t>& payload, uint64_t generation) {
    if (!sender || payload.empty() || payload.size() > kMaxPacketBytes) return;
    const auto packet = Json::parse(payload.begin(), payload.end(), nullptr, false);
    if (!packet.is_array() || packet.size() < 6 || !packet[0].is_string() ||
        !packet[1].is_number_unsigned()) return;
    const auto sid = packet[0].get<std::string>();
    if (!TrackSidValid(sid)) return;
    const auto sequence = packet[1].get<uint64_t>();
    const std::array<double, 4> values{WireMetric(packet[2]), WireMetric(packet[3]),
                                       WireMetric(packet[4]), WireMetric(packet[5])};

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
        return now - item.second.received_at > kPipelineLifetime;
    });
    if (pipeline_publishers_.size() < telemetry::kMaxPipelineTracks || pipeline_publishers_.contains(sid)) {
        pipeline_publishers_.insert_or_assign(sid, PublisherLatency{values, sender_sid, sequence, now});
    }
}

void Room::ResetPipelineSampling() {
    std::lock_guard room_lock(room_mutex_);
    InvalidatePipelineSamplingLocked();
}

void Room::InvalidatePipelineSamplingLocked() {
    std::lock_guard stats_lock(pipeline_latency_mutex_);
    pipeline_not_before_ = Clock::now();
    pipeline_sample_at_ = {};
    pipeline_peer_coverage_ = 0;
    pipeline_baselines_.clear();
    pipeline_publishers_.clear();
    pipeline_tracks_.clear();
    pipeline_sids_.clear();
    pipeline_window_.reset();
    ResetFrameTraceForReconnectLocked();
}

bool Room::SamplePipelineLatency(RoomStatsReport& report, uint64_t generation, Clock::time_point requested_at) {
    report.pipeline_latency.reset();
    report.pipeline_reused = false;
    report.audio_playout_ms = -1;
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
        if (requested_at <= pipeline_not_before_ || Clock::now() - requested_at > kPipelineLifetime) return false;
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
            pipeline_tracks_.clear();
            pipeline_window_.reset();
            pipeline_origin_at_ = requested_at;
            if (auto owner = session_telemetry_.lock()) pipeline_origin_at_ = owner->session_started_at();
        }
        if (requested_at <= pipeline_sample_at_) return false;
        unsigned peer_coverage = 0;
        for (const auto& stats : report.reports) {
            peer_coverage |= 1u << static_cast<unsigned>(stats.peer_role);
        }
        if (pipeline_window_ && Reuse(peer_coverage, pipeline_peer_coverage_, requested_at - pipeline_sample_at_)) {
            report.pipeline_latency = pipeline_window_;
            report.pipeline_reused = true;
            report.audio_playout_ms = pipeline_window_->audio_playout.ms;
            return true;
        }
        const auto now = Clock::now();
        const bool window_valid = pipeline_window_ && Fresh(requested_at - pipeline_sample_at_);
        const bool frame_window_valid = pipeline_window_ && Fresh(now - pipeline_window_->sampled_at);
        auto window = std::make_shared<telemetry::PipelineLatencyWindow>();
        window->room_generation = generation;
        window->revision = ++pipeline_revision_;
        window->sampled_at = now;
        const auto relative_us = [&](Clock::time_point time) {
            return std::chrono::duration_cast<std::chrono::microseconds>(time - pipeline_origin_at_).count();
        };
        window->end_us = relative_us(now);
        window->start_us = pipeline_window_ ? pipeline_window_->end_us : window->end_us;
        window->request_end_us = relative_us(requested_at);
        window->request_start_us = pipeline_window_ ? pipeline_window_->request_end_us : window->request_end_us;
        window->rows.reserve(bindings.size());
        pipeline_sample_at_ = requested_at;
        pipeline_peer_coverage_ = peer_coverage;
        pipeline_sids_.clear();
        decltype(pipeline_tracks_) next_tracks;
        decltype(pipeline_baselines_) next_baselines;

        const auto accumulate = [&](const std::string& key, const PipelineCounters& current,
                                    std::array<WindowAverage, 6>& sums) {
            const auto previous = pipeline_baselines_.find(key);
            if (next_baselines.size() >= telemetry::kMaxPipelineTracks * 8 ||
                !next_baselines.emplace(key, current).second) return;
            for (std::size_t i = 0; i < current.size(); ++i) {
                sums[i].Add(previous == pipeline_baselines_.end() ? nullptr : &previous->second[i],
                            current[i], window_valid);
            }
        };

        std::array<WindowAverage, 6> audio{};
        for (std::size_t pc = 0; pc < report.reports.size(); ++pc) {
            const auto& stats = report.reports[pc];
            const auto key = "audio/" + stats.PeerKey(pc) + "/";
            for (const auto& stream : stats.audio_playout) {
                if (!stream.total_playout_delay_available || !stream.total_samples_count_available) continue;
                PipelineCounters counters{};
                counters[0] = {stream.total_playout_delay, stream.total_samples_count};
                accumulate(key + stream.id, counters, audio);
            }
        }
        window->audio_playout = audio[0].Result();
        report.audio_playout_ms = window->audio_playout.ms;

        for (const auto& binding : bindings) {
            PipelineLatencyRow row;
            row.local = !binding.render;
            const auto rtt = row.local ? report.publisher_rtt_ms : report.subscriber_rtt_ms;
            // The legacy summary defaults to zero when no pair reported RTT.
            const bool zero_rtt_reported = rtt == 0 && std::any_of(report.reports.begin(), report.reports.end(),
                [&](const auto& stats) {
                    using Role = StatsReport::PeerRole;
                    if (stats.peer_role != Role::Shared &&
                        stats.peer_role != (row.local ? Role::Publisher : Role::Subscriber)) return false;
                    return std::any_of(stats.candidate_pairs.begin(), stats.candidate_pairs.end(), [](const auto& pair) {
                        return pair.current_pair && pair.current_round_trip_time_available &&
                               pair.current_round_trip_time == 0;
                    });
                });
            if ((rtt > 0 || zero_rtt_reported) && Metric(rtt) >= 0) row[Stage::LinkRtt] = {rtt, 0, Reason::Ok};
            const auto prefix = std::string(row.local ? "out/" : "in/") + Part(binding.sid) +
                Part(binding.rtc_id) + Part(binding.participant_sid) + std::to_string(binding.serial) + "/";
            const auto last = pipeline_tracks_.find(prefix);
            const bool seen = last != pipeline_tracks_.end();
            row.track_index = seen ? last->second : ++pipeline_next_track_;
            next_tracks.emplace(prefix, row.track_index);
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
                        accumulate(key + StreamKey(stream), counters, sums);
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
                            counters[4] = {stream.total_decode_time, stream.frames_decoded, stream.decode_resolution_us};
                        accumulate(key + StreamKey(stream), counters, sums);
                    }
                }
            }

            if (row.local) {
                if (binding.capture) {
                    row[Stage::Capture] = Frames(binding.capture->TakeCapturePreprocess(), seen, frame_window_valid);
                    row.capture_overwritten_total = binding.capture->CaptureOverwrittenFrames();
                }
                row[Stage::Encode] = sums[0].Result();
                row[Stage::SendQueue] = sums[1].Result();
                for (auto stage : {Stage::NetworkEstimate, Stage::Assembly, Stage::JitterBuffer,
                                   Stage::Decode, Stage::Submit, Stage::Draw})
                    row[stage].reason = Reason::NotApplicable;
                if (sums[5].count && sender && sender->permission().can_publish_data) {
                    const auto sequence = std::chrono::duration_cast<std::chrono::milliseconds>(
                        now.time_since_epoch()).count();
                    const auto wire = Json::array({binding.sid, static_cast<uint64_t>(sequence),
                        row[Stage::Capture].ms, row[Stage::Encode].ms, row[Stage::SendQueue].ms,
                        row[Stage::LinkRtt].ms}).dump();
                    if (wire.size() <= kMaxPacketBytes) packets.emplace_back(wire.begin(), wire.end());
                }
            } else {
                row[Stage::Submit] = Frames(binding.render->pipeline_submit.Take(), seen, frame_window_valid);
                row[Stage::Draw] = Frames(binding.render->pipeline_draw.Take(), seen, frame_window_valid, true);
                row[Stage::Assembly] = sums[2].Result();
                row[Stage::JitterBuffer] = sums[3].Result();
                row[Stage::Decode] = sums[4].Result();
                const auto entry = pipeline_publishers_.find(binding.sid);
                if (entry != pipeline_publishers_.end() &&
                    entry->second.participant_sid == binding.participant_sid) {
                    const auto age = now - entry->second.received_at;
                    row.remote_age_ms = std::chrono::duration_cast<std::chrono::milliseconds>(age).count();
                    const auto& values = entry->second.metrics;
                    for (auto stage : {Stage::Capture, Stage::Encode, Stage::SendQueue, Stage::NetworkEstimate}) {
                        if (!Fresh(age)) {
                            row[stage].reason = Reason::Expired;
                            continue;
                        }
                        const bool estimate = stage == Stage::NetworkEstimate;
                        const double value = values[estimate ? 3 : static_cast<std::size_t>(stage)];
                        if (value < 0 || (estimate && row[Stage::LinkRtt].ms < 0)) continue;
                        row[stage] = {estimate ? (value + row[Stage::LinkRtt].ms) / 2 : value,
                                      0, Reason::RemoteWindowUnknown};
                    }
                }
            }
            pipeline_sids_.push_back(binding.sid);
            window->rows.push_back(std::move(row));
        }
        pipeline_tracks_ = std::move(next_tracks);
        pipeline_window_ = std::move(window);
        report.pipeline_latency = pipeline_window_;
        pipeline_baselines_ = std::move(next_baselines);
    }
    // PublishData takes the Room lock and applies the existing data encryption
    // policy and generation gate, so dispatch only after both locks are released.
    for (const auto& packet : packets) {
        PublishData(packet, false, {}, telemetry::kPipelinePublisherTopic, generation, sender.get());
    }
    return true;
}

struct Room::FrameTraceState {
    mutable std::mutex mutex;
    telemetry::FrameTraceEngine engine;
    std::shared_ptr<asio::steady_timer> timer;
    telemetry::SampledRecorderHub::LeaseHandle lease;
    std::unordered_map<std::string, std::uint8_t> track_salts;
    std::unordered_map<std::string, webrtc::scoped_refptr<RtcVideoSource>> active_sources;
    std::uint64_t active_generation = 0;
    std::shared_ptr<std::atomic<bool>> active_flag;

    static std::optional<telemetry::FrameTraceRemoteTrackInfo> RemoteTrack(const auto& binding) {
        const auto& sid = binding.track_key.publication_sid;
        const auto& owner = binding.track_key.participant.sid;
        if (!binding.media_binding || !binding.media_binding->active.load(std::memory_order_acquire) ||
            !binding.telemetry_probe || binding.audio_telemetry_probe ||
            !telemetry::IsValidFrameTraceTrackSid(sid) || owner.empty()) {
            return std::nullopt;
        }
        return telemetry::FrameTraceRemoteTrackInfo{
            sid, owner, static_cast<std::uint32_t>(binding.binding_serial),
            binding.telemetry_probe->on_frame_count.load(std::memory_order_relaxed)};
    }

    // Called synchronously with the Room lock held, before the first topology tick if needed.
    static std::optional<telemetry::FrameTraceRemoteTrackInfo> LookupLocked(
            const Room& room, const std::string& sid) {
        std::optional<telemetry::FrameTraceRemoteTrackInfo> result;
        for (const auto& binding : room.remote_track_sinks_) {
            if (binding.track_key.publication_sid != sid) continue;
            auto track = RemoteTrack(binding);
            if (!track) continue;
            const auto owner = room.remote_participants_.find(track->participant_sid);
            if (result || owner == room.remote_participants_.end() || !owner->second) {
                return std::nullopt;
            }
            result = std::move(track);
        }
        return result;
    }
};

namespace {

void DisableAutoSampleSources(
        const std::vector<webrtc::scoped_refptr<RtcVideoSource>>& sources) noexcept {
    for (const auto& src : sources) {
        if (src) {
            src->SetAutoSampleTraceIntervalUs(0, 0);
        }
    }
}

struct FrameTraceCleanup {
    std::shared_ptr<void> lease;
    std::vector<webrtc::scoped_refptr<RtcVideoSource>> sources;
};

void CancelTimerLocked(std::shared_ptr<asio::steady_timer>& timer) noexcept {
    if (timer) {
        std::error_code ec;
        timer->cancel(ec);
        timer.reset();
    }
}

} // namespace

bool Room::SetFrameTraceConfig(const telemetry::FrameTraceConfig& config) {
    std::shared_ptr<void> cleanup_lease;
    std::vector<webrtc::scoped_refptr<RtcVideoSource>> sources_to_clear;
    std::uint64_t lease_id_to_clear = 0;
    {
        std::lock_guard room_lock(room_mutex_);
        if (retired_.load(std::memory_order_acquire)) {
            return false;
        }
        if (!frame_trace_) {
            if (config.mode == telemetry::FrameTraceMode::Off) {
                return true;
            }
            frame_trace_ = std::make_shared<FrameTraceState>();
            frame_trace_->active_flag = frame_trace_active_;
        }
        auto state = frame_trace_;
        const auto now_us = telemetry::sampled::Now();
        std::lock_guard state_lock(state->mutex);
        state->engine.Configure(config, now_us);
        if (config.mode == telemetry::FrameTraceMode::Off) {
            CancelTimerLocked(state->timer);
            state->active_generation = 0;
            if (state->active_flag) {
                state->active_flag->store(false, std::memory_order_release);
            }
            cleanup_lease = std::move(state->lease.token);
            state->lease = {};
            for (const auto& [_, src] : state->active_sources) {
                if (src) sources_to_clear.push_back(src);
            }
            state->active_sources.clear();
            state->track_salts.clear();
        } else if (connection_state_ == ConnectionState::Connected) {
            const auto gen = session_generation_.load(std::memory_order_acquire);
            state->active_generation = gen;
            state->engine.SetConnection(true, gen, now_us);
            if (state->active_flag) {
                state->active_flag->store(true, std::memory_order_release);
            }
            lease_id_to_clear = state->lease.id;
            ScheduleFrameTraceTickLocked(state, gen, std::chrono::milliseconds(0));
        } else {
            CancelTimerLocked(state->timer);
            state->active_generation = 0;
            if (state->active_flag) {
                state->active_flag->store(false, std::memory_order_release);
            }
            cleanup_lease = std::move(state->lease.token);
            state->lease = {};
            for (const auto& [_, src] : state->active_sources) {
                if (src) sources_to_clear.push_back(src);
            }
            state->active_sources.clear();
            state->track_salts.clear();
        }
    }
    DisableAutoSampleSources(sources_to_clear);
    if (lease_id_to_clear != 0 && !cleanup_lease) {
        telemetry::SampledRecorderHub::Default().SetTrackedRxSsrcs(lease_id_to_clear, {});
    }
    cleanup_lease.reset();
    return true;
}

std::string Room::FrameTraceSnapshotJson() const {
    std::shared_ptr<FrameTraceState> state;
    {
        std::lock_guard room_lock(room_mutex_);
        state = frame_trace_;
    }
    const auto now_us = telemetry::sampled::Now();
    if (!state) {
        return telemetry::FrameTraceEngine().SnapshotJson(now_us);
    }
    std::lock_guard state_lock(state->mutex);
    return state->engine.SnapshotJson(now_us);
}

bool Room::ReportFramePresentation(const telemetry::FramePresentationReport& report) {
    if (!frame_trace_active_->load(std::memory_order_acquire) || report.frame_id == 0) {
        return false;
    }
    std::lock_guard room_lock(room_mutex_);
    if (connection_state_ != ConnectionState::Connected || !frame_trace_) {
        return false;
    }
    std::lock_guard state_lock(frame_trace_->mutex);
    if (!IsNativeGenerationCurrentLocked(frame_trace_->active_generation)) {
        return false;
    }
    return frame_trace_->engine.RecordExternalPresentation(report, telemetry::sampled::Now(),
        [this](const std::string& sid) { return FrameTraceState::LookupLocked(*this, sid); });
}

void Room::OnFrameTraceSessionConnectedLocked(uint64_t generation) {
    if (!frame_trace_) {
        return;
    }
    auto state = frame_trace_;
    std::lock_guard state_lock(state->mutex);
    if (state->engine.mode() == telemetry::FrameTraceMode::Off) {
        return;
    }
    const auto now_us = telemetry::sampled::Now();
    state->engine.ResetSession(now_us);
    state->engine.SetConnection(true, generation, now_us);
    state->active_generation = generation;
    if (state->active_flag) {
        state->active_flag->store(true, std::memory_order_release);
    }
    ScheduleFrameTraceTickLocked(state, generation, std::chrono::milliseconds(0));
}

void Room::ResetFrameTraceForReconnectLocked() {
    if (!frame_trace_) {
        return;
    }
    auto state = frame_trace_;
    std::lock_guard state_lock(state->mutex);
    CancelTimerLocked(state->timer);
    state->track_salts.clear();
    state->active_generation = 0;
    if (state->active_flag) {
        state->active_flag->store(false, std::memory_order_release);
    }
    for (const auto& [_, src] : state->active_sources) {
        if (src) src->SetAutoSampleTraceIntervalUs(0, 0);
    }
    if (state->engine.mode() != telemetry::FrameTraceMode::Off) {
        state->engine.ResetSession(telemetry::sampled::Now());
    }
}

std::shared_ptr<void> Room::DetachFrameTraceSessionLocked(bool stop_mode) {
    if (!frame_trace_) {
        return {};
    }
    auto state = frame_trace_;
    std::lock_guard state_lock(state->mutex);
    CancelTimerLocked(state->timer);
    state->track_salts.clear();
    state->active_generation = 0;
    if (state->active_flag) {
        state->active_flag->store(false, std::memory_order_release);
    }
    std::vector<webrtc::scoped_refptr<RtcVideoSource>> sources_to_release;
    sources_to_release.reserve(state->active_sources.size());
    for (const auto& [_, src] : state->active_sources) {
        if (src) {
            src->SetAutoSampleTraceIntervalUs(0, 0);
            sources_to_release.push_back(src);
        }
    }
    state->active_sources.clear();
    const auto now_us = telemetry::sampled::Now();
    if (stop_mode) {
        state->engine.Configure(telemetry::FrameTraceConfig{}, now_us);
    } else if (state->engine.mode() != telemetry::FrameTraceMode::Off) {
        state->engine.ResetSession(now_us);
    }
    auto cleanup = std::move(state->lease.token);
    state->lease = {};
    if (sources_to_release.empty()) {
        return cleanup;
    }
    return std::make_shared<FrameTraceCleanup>(
        FrameTraceCleanup{std::move(cleanup), std::move(sources_to_release)});
}

void Room::OnFrameTraceParticipantDisconnected(const std::string& participant_sid) {
    if (participant_sid.empty()) {
        return;
    }
    std::shared_ptr<FrameTraceState> state;
    {
        std::lock_guard room_lock(room_mutex_);
        state = frame_trace_;
    }
    if (!state) {
        return;
    }
    std::lock_guard state_lock(state->mutex);
    if (state->engine.mode() != telemetry::FrameTraceMode::Off) {
        state->engine.OnParticipantDisconnected(participant_sid);
    }
}

void Room::ScheduleFrameTraceTickLocked(
        const std::shared_ptr<FrameTraceState>& state,
        uint64_t generation,
        std::chrono::milliseconds delay) {
    if (!state) {
        return;
    }
    if (!state->timer) {
        state->timer = std::make_shared<asio::steady_timer>(executor_);
    } else {
        std::error_code ignored;
        state->timer->cancel(ignored);
    }
    auto timer = state->timer;
    timer->expires_after(delay);
    std::weak_ptr<Room> weak_room = weak_from_this();
    std::weak_ptr<FrameTraceState> weak_state = state;
    timer->async_wait([weak_room, weak_state, generation](const std::error_code& ec) {
        if (ec) {
            return;
        }
        if (auto room = weak_room.lock()) {
            room->RunFrameTraceTick(weak_state, generation);
        }
    });
}

void Room::RunFrameTraceTick(std::weak_ptr<FrameTraceState> weak_state, uint64_t generation) {
    auto state = weak_state.lock();
    if (!state) {
        return;
    }

    bool need_acquire = false;
    {
        std::lock_guard state_lock(state->mutex);
        need_acquire = (state->engine.mode() != telemetry::FrameTraceMode::Off && !state->lease.token);
    }
    if (need_acquire) {
        auto acquired = telemetry::SampledRecorderHub::Default().Acquire(
            [weak_state](const std::vector<telemetry::sampled::Event>& events,
                         std::uint64_t dropped,
                         bool shared_recorder) {
                if (auto owner = weak_state.lock()) {
                    std::lock_guard state_lock(owner->mutex);
                    owner->engine.IngestEvents(
                        events, dropped, telemetry::sampled::Now(), shared_recorder);
                }
            });
        std::shared_ptr<void> drop_token;
        {
            std::lock_guard room_lock(room_mutex_);
            std::lock_guard state_lock(state->mutex);
            if (IsNativeGenerationCurrentLocked(generation) &&
                connection_state_ == ConnectionState::Connected &&
                state->active_generation == generation &&
                state->engine.mode() != telemetry::FrameTraceMode::Off &&
                !state->lease.token) {
                state->lease = std::move(acquired);
                state->engine.SetStartEpoch(state->lease.start_epoch);
            } else {
                drop_token = std::move(acquired.token);
            }
        }
        drop_token.reset();
    }

    telemetry::SampledRecorderHub::Default().DrainAndDispatch();

    struct SourceSampleSetting {
        webrtc::scoped_refptr<RtcVideoSource> source;
        std::int64_t interval_us = 0;
        std::uint8_t salt = 0;
    };
    std::vector<SourceSampleSetting> sample_updates;
    std::vector<telemetry::FrameTraceOutgoingPacket> outgoing;
    std::vector<std::uint32_t> desired_ssrcs;
    std::uint64_t lease_id = 0;
    bool diagnostic_expired = false;
    std::shared_ptr<void> cleanup_lease;
    std::shared_ptr<LocalParticipant> sender;
    std::unordered_map<std::string, webrtc::scoped_refptr<RtcVideoSource>> retired_sources;

    {
        std::lock_guard room_lock(room_mutex_);
        std::lock_guard state_lock(state->mutex);
        if (!IsNativeGenerationCurrentLocked(generation) ||
            connection_state_ != ConnectionState::Connected ||
            state->active_generation != generation ||
            state->engine.mode() == telemetry::FrameTraceMode::Off) {
            CancelTimerLocked(state->timer);
            cleanup_lease = std::move(state->lease.token);
            state->lease = {};
            retired_sources = std::move(state->active_sources);
            state->track_salts.clear();
        } else {
            telemetry::FrameTraceTopology topo;
            topo.session_enable_packet_trailer = session_enable_packet_trailer_;
            topo.connected = true;
            topo.generation = generation;

            std::unordered_map<std::string, webrtc::scoped_refptr<RtcVideoSource>> current_sources;
            std::unordered_map<std::string, std::uint8_t> current_salts;
            sender = local_participant_;
            if (sender) {
                std::array<bool, 256> used_salts{};
                for (const auto& [_, salt] : state->track_salts) {
                    used_salts[salt] = true;
                }
                for (const auto& [sid, pub] : sender->tracks()) {
                    if (!pub || !telemetry::IsValidFrameTraceTrackSid(sid)) {
                        continue;
                    }
                    const auto snap = pub->SnapshotState();
                    const auto video = std::dynamic_pointer_cast<LocalVideoTrack>(snap.track);
                    if (!video) {
                        continue;
                    }
                    auto salt_it = state->track_salts.find(sid);
                    std::uint8_t salt = 0;
                    if (salt_it != state->track_salts.end()) {
                        salt = salt_it->second;
                    } else {
                        // The allocator wraps after 255. Leave sampling disabled on exhaustion.
                        for (unsigned attempt = 0; attempt < 255; ++attempt) {
                            const auto candidate = telemetry::AllocateFrameTraceSalt();
                            if (!used_salts[candidate]) {
                                salt = candidate;
                                used_salts[salt] = true;
                                break;
                            }
                        }
                    }
                    if (salt != 0) {
                        current_salts.emplace(sid, salt);
                    }
                    const auto opts = video->publish_options();
                    const bool has_frame_id = opts.frame_metadata_features && opts.frame_metadata_features->frame_id;
                    const bool muted = snap.muted || video->muted();
                    topo.local_tracks.push_back(telemetry::FrameTraceLocalTrackInfo{
                        sid, salt, has_frame_id, muted});
                    if (const auto src = video->rtc_source()) {
                        current_sources.emplace(sid, src);
                    }
                }
            }

            for (const auto& [psid, rp] : remote_participants_) {
                if (!rp || psid.empty()) {
                    continue;
                }
                topo.remote_peers.push_back(telemetry::FrameTraceRemotePeerInfo{psid, rp->identity()});
            }
            for (const auto& binding : remote_track_sinks_) {
                if (auto track = FrameTraceState::RemoteTrack(binding)) {
                    topo.remote_tracks.push_back(std::move(*track));
                }
            }

            const auto now_us = telemetry::sampled::Now();
            state->engine.UpdateTopology(topo, now_us);

            for (const auto& [sid, old_src] : state->active_sources) {
                const auto cur_it = current_sources.find(sid);
                if (old_src && (cur_it == current_sources.end() || cur_it->second != old_src)) {
                    sample_updates.push_back(SourceSampleSetting{old_src, 0, 0});
                }
            }
            for (const auto& [sid, src] : current_sources) {
                const auto interval_us = state->engine.AutoSampleIntervalUsForTrack(sid);
                const auto salt = current_salts.find(sid);
                sample_updates.push_back(SourceSampleSetting{
                    src, interval_us, salt == current_salts.end() ? std::uint8_t{0} : salt->second});
            }
            retired_sources = std::move(state->active_sources);
            state->active_sources = std::move(current_sources);
            state->track_salts = std::move(current_salts);

            auto tick = state->engine.Tick(now_us);
            outgoing = std::move(tick.outgoing);
            diagnostic_expired = tick.diagnostic_expired;
            if (diagnostic_expired) {
                CancelTimerLocked(state->timer);
                state->active_generation = 0;
                state->track_salts.clear();
                if (state->active_flag) {
                    state->active_flag->store(false, std::memory_order_release);
                }
                cleanup_lease = std::move(state->lease.token);
                state->lease = {};
                for (const auto& [_, src] : state->active_sources) {
                    if (src) sample_updates.push_back(SourceSampleSetting{src, 0, 0});
                }
                state->active_sources.clear();
            } else {
                desired_ssrcs = state->engine.DesiredTrackedRxSsrcs();
                lease_id = state->lease.id;
                ScheduleFrameTraceTickLocked(state, generation, std::chrono::milliseconds(250));
            }
        }
    }

    for (const auto& upd : sample_updates) {
        if (upd.source) {
            upd.source->SetAutoSampleTraceIntervalUs(upd.interval_us, upd.salt);
        }
    }
    if (lease_id != 0 && !diagnostic_expired && !cleanup_lease) {
        telemetry::SampledRecorderHub::Default().SetTrackedRxSsrcs(lease_id, desired_ssrcs);
    }
    cleanup_lease.reset();

    if (sender && sender->permission().can_publish_data) {
        for (const auto& pkt : outgoing) {
            PublishData(
                pkt.bytes, false, pkt.destination_identities,
                std::string(telemetry::kFrameTraceTopic), generation, sender.get());
        }
    }
}

void Room::ReceiveFrameTrace(
        std::shared_ptr<RemoteParticipant> sender,
        const std::vector<uint8_t>& payload,
        uint64_t generation) {
    const auto recv_us = telemetry::sampled::Now();
    if (!sender || payload.empty() || payload.size() > telemetry::kMaxFrameTraceWireBytes) {
        return;
    }
    std::optional<telemetry::FrameTraceOutgoingPacket> reply;
    std::shared_ptr<LocalParticipant> local;
    {
        std::lock_guard room_lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation) ||
            connection_state_ != ConnectionState::Connected ||
            !frame_trace_) {
            return;
        }
        const auto sender_sid = sender->sid();
        const auto found = remote_participants_.find(sender_sid);
        if (found == remote_participants_.end() || found->second != sender) {
            return;
        }
        local = local_participant_;
        auto state = frame_trace_;
        std::lock_guard state_lock(state->mutex);
        reply = state->engine.OnIncomingMessage(
            sender_sid,
            sender->identity(),
            std::string_view(reinterpret_cast<const char*>(payload.data()), payload.size()),
            recv_us,
            [] { return telemetry::sampled::Now(); },
            [this](const std::string& sid) { return FrameTraceState::LookupLocked(*this, sid); });
    }
    if (reply && local && local->permission().can_publish_data) {
        PublishData(
            reply->bytes, false, reply->destination_identities,
            std::string(telemetry::kFrameTraceTopic), generation, local.get());
    }
}

} // namespace livekit
