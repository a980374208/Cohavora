// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "participant.h"
#include "local_audio_track.h"
#include "local_video_track.h"
#include "remote_track_publication.h"
#include "video_source.h"
#include "livekit_rtc.pb.h"
#include "telemetry/diagnostic_pipeline.h"
#include <nlohmann/json.hpp>
#include <openssl/rand.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <sstream>
#include <random>

namespace livekit {

namespace {
void EmitParticipantIssue(diagnostic::ParticipantIssueReason reason) noexcept {
    diagnostic::Event event;
    event.kind = diagnostic::EventKind::ParticipantIssue;
    event.thread_role = diagnostic::ThreadRole::Session;
    event.participant_issue_reason = reason;
    diagnostic::EmitBusinessEvent(event);
}
} // namespace

std::string ResolveParticipantDisplayName(const ParticipantStateSnapshot& state) {
    const auto usable = [](std::string_view value) -> std::string {
        const auto first = value.find_first_not_of(" \t\r\n");
        if (first == std::string_view::npos) return {};
        value = value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
        if (value == "participant-name" || value.starts_with("pa_") ||
            value.find('\0') != std::string_view::npos) return {};
        return std::string(value);
    };
    if (!state.metadata.empty()) {
        const auto metadata = nlohmann::json::parse(state.metadata, nullptr, false);
        if (metadata.is_object()) {
            const auto read_name = [&usable](const auto& object) -> std::string {
                for (const auto* key : {"nickname", "name"}) {
                    const auto entry = object.find(key);
                    if (entry == object.end() || !entry->is_string()) continue;
                    auto name = usable(entry->template get_ref<const std::string&>());
                    if (!name.empty()) return name;
                }
                return {};
            };
            const auto user = metadata.find("userInfo");
            if (user != metadata.end() && user->is_object()) {
                auto name = read_name(*user);
                if (!name.empty()) return name;
            }
            auto name = read_name(metadata);
            if (!name.empty()) return name;
        }
    }
    auto name = usable(state.name);
    return name.empty() ? state.identity : name;
}

Participant::Participant(const Participant& other) {
    std::lock_guard<std::mutex> lock(other.state_mutex_);
    sid_ = other.sid_;
    identity_ = other.identity_;
    name_ = other.name_;
    metadata_ = other.metadata_;
    kind_ = other.kind_;
    client_protocol_ = other.client_protocol_;
    disconnect_reason_ = other.disconnect_reason_;
    is_encrypted_ = other.is_encrypted_;
    speaking_ = other.speaking_;
    audio_level_ = other.audio_level_;
    connection_quality_ = other.connection_quality_;
    connection_quality_score_ = other.connection_quality_score_;
    tracks_ = other.tracks_;
    attributes_ = other.attributes_;
    permission_ = other.permission_;
}

Participant& Participant::operator=(const Participant& other) {
    if (this == &other) return *this;

    std::string sid;
    std::string identity;
    std::string name;
    std::string metadata;
    ParticipantKind kind = ParticipantKind::Standard;
    int32_t client_protocol = 0;
    RoomDisconnectReason disconnect_reason = RoomDisconnectReason::Unknown;
    bool is_encrypted = false;
    bool speaking = false;
    float audio_level = 0.0f;
    ConnectionQuality connection_quality = ConnectionQuality::Unknown;
    float connection_quality_score = 0.0f;
    std::map<std::string, std::shared_ptr<TrackPublication>> tracks;
    std::map<std::string, std::string> attributes;
    ParticipantPermission permission;
    {
        std::lock_guard<std::mutex> lock(other.state_mutex_);
        sid = other.sid_;
        identity = other.identity_;
        name = other.name_;
        metadata = other.metadata_;
        kind = other.kind_;
        client_protocol = other.client_protocol_;
        disconnect_reason = other.disconnect_reason_;
        is_encrypted = other.is_encrypted_;
        speaking = other.speaking_;
        audio_level = other.audio_level_;
        connection_quality = other.connection_quality_;
        connection_quality_score = other.connection_quality_score_;
        tracks = other.tracks_;
        attributes = other.attributes_;
        permission = other.permission_;
    }
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        sid_ = std::move(sid);
        identity_ = std::move(identity);
        name_ = std::move(name);
        metadata_ = std::move(metadata);
        kind_ = kind;
        client_protocol_ = client_protocol;
        disconnect_reason_ = disconnect_reason;
        is_encrypted_ = is_encrypted;
        speaking_ = speaking;
        audio_level_ = audio_level;
        connection_quality_ = connection_quality;
        connection_quality_score_ = connection_quality_score;
        tracks_ = std::move(tracks);
        attributes_ = std::move(attributes);
        permission_ = permission;
    }
    return *this;
}

std::string Participant::sid() const { std::lock_guard<std::mutex> lock(state_mutex_); return sid_; }
std::string Participant::identity() const { std::lock_guard<std::mutex> lock(state_mutex_); return identity_; }
std::string Participant::name() const { std::lock_guard<std::mutex> lock(state_mutex_); return name_; }
std::string Participant::metadata() const { std::lock_guard<std::mutex> lock(state_mutex_); return metadata_; }
ParticipantKind Participant::kind() const { std::lock_guard<std::mutex> lock(state_mutex_); return kind_; }
int32_t Participant::client_protocol() const { std::lock_guard<std::mutex> lock(state_mutex_); return client_protocol_; }
bool Participant::is_speaking() const { std::lock_guard<std::mutex> lock(state_mutex_); return speaking_; }
float Participant::audio_level() const { std::lock_guard<std::mutex> lock(state_mutex_); return audio_level_; }
ConnectionQuality Participant::connection_quality() const { std::lock_guard<std::mutex> lock(state_mutex_); return connection_quality_; }
float Participant::connection_quality_score() const { std::lock_guard<std::mutex> lock(state_mutex_); return connection_quality_score_; }
RoomDisconnectReason Participant::disconnect_reason() const { std::lock_guard<std::mutex> lock(state_mutex_); return disconnect_reason_; }
bool Participant::is_encrypted() const { std::lock_guard<std::mutex> lock(state_mutex_); return is_encrypted_; }

void Participant::set_name(const std::string& name) { std::lock_guard<std::mutex> lock(state_mutex_); name_ = name; }
void Participant::set_metadata(const std::string& metadata) { std::lock_guard<std::mutex> lock(state_mutex_); metadata_ = metadata; }
void Participant::set_kind(ParticipantKind kind) { std::lock_guard<std::mutex> lock(state_mutex_); kind_ = kind; }
void Participant::set_client_protocol(int32_t protocol) { std::lock_guard<std::mutex> lock(state_mutex_); client_protocol_ = protocol; }
void Participant::set_sid(const std::string& sid) { std::lock_guard<std::mutex> lock(state_mutex_); sid_ = sid; }
void Participant::set_speaking(bool speaking) { std::lock_guard<std::mutex> lock(state_mutex_); speaking_ = speaking; }
void Participant::set_audio_level(float level) { std::lock_guard<std::mutex> lock(state_mutex_); audio_level_ = level; }
void Participant::set_connection_quality(ConnectionQuality quality, float score) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    connection_quality_ = quality;
    connection_quality_score_ = score;
}
void Participant::set_disconnect_reason(RoomDisconnectReason reason) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    disconnect_reason_ = reason;
}
void Participant::set_is_encrypted(bool encrypted) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    is_encrypted_ = encrypted;
}

std::map<std::string, std::string> Participant::attributes() const { std::lock_guard<std::mutex> lock(state_mutex_); return attributes_; }
std::string Participant::get_attribute(const std::string& key) const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    const auto it = attributes_.find(key);
    return it != attributes_.end() ? it->second : std::string();
}
void Participant::set_attributes(const std::map<std::string, std::string>& attrs) { std::lock_guard<std::mutex> lock(state_mutex_); attributes_ = attrs; }
void Participant::set_attribute(const std::string& key, const std::string& val) { std::lock_guard<std::mutex> lock(state_mutex_); attributes_[key] = val; }
ParticipantPermission Participant::permission() const { std::lock_guard<std::mutex> lock(state_mutex_); return permission_; }
void Participant::set_permission(const ParticipantPermission& perm) { std::lock_guard<std::mutex> lock(state_mutex_); permission_ = perm; }
std::map<std::string, std::shared_ptr<TrackPublication>> Participant::tracks() const { std::lock_guard<std::mutex> lock(state_mutex_); return tracks_; }
Participant::TrackPublicationSubscription Participant::subscribeTrackPublications(
    TrackPublicationCallback callback) {
    if (!callback) return {};
    auto reg = track_pub_registry_;
    std::lock_guard<std::mutex> lock(reg->mutex);
    const uint64_t id = reg->next_id++;
    reg->callbacks.emplace(id, std::move(callback));
    return TrackPublicationSubscription(reg, id);
}

void Participant::NotifyTrackPublicationReady(
    const std::shared_ptr<TrackPublication>& pub,
    const std::shared_ptr<Track>& track) {
    if (!pub || !track) return;
    std::vector<TrackPublicationCallback> cbs;
    if (auto reg = track_pub_registry_) {
        std::lock_guard<std::mutex> lock(reg->mutex);
        cbs.reserve(reg->callbacks.size());
        for (const auto& [id, cb] : reg->callbacks) {
            (void)id;
            if (cb) cbs.push_back(cb);
        }
    }
    for (const auto& cb : cbs) {
        cb(pub, track);
    }
}

void Participant::add_publication(std::shared_ptr<TrackPublication> pub) {
    if (!pub) return;
    const auto publication_sid = pub->sid();
    std::shared_ptr<TrackPublication> stored = pub;
    std::weak_ptr<TrackPublicationRegistry> weak_reg = track_pub_registry_;
    std::weak_ptr<TrackPublication> weak_pub = stored;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        tracks_[publication_sid] = stored;
    }
    stored->addTrackAttachedObserver(
        [weak_reg, weak_pub](const std::shared_ptr<Track>& attached) {
            auto reg = weak_reg.lock();
            auto locked_pub = weak_pub.lock();
            if (!reg || !locked_pub || !attached) return;
            std::vector<TrackPublicationCallback> cbs;
            {
                std::lock_guard<std::mutex> lock(reg->mutex);
                cbs.reserve(reg->callbacks.size());
                for (const auto& [id, cb] : reg->callbacks) {
                    (void)id;
                    if (cb) cbs.push_back(cb);
                }
            }
            for (const auto& cb : cbs) {
                cb(locked_pub, attached);
            }
        });
}
std::shared_ptr<TrackPublication> Participant::get_publication(const std::string& sid) {
    return static_cast<const Participant&>(*this).get_publication(sid);
}
std::shared_ptr<TrackPublication> Participant::get_publication(const std::string& sid) const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    const auto it = tracks_.find(sid);
    return it != tracks_.end() ? it->second : nullptr;
}
void Participant::remove_publication(const std::string& sid) { std::lock_guard<std::mutex> lock(state_mutex_); tracks_.erase(sid); }

ParticipantStateSnapshot Participant::SnapshotState() const {
    ParticipantStateSnapshot snapshot;
    std::lock_guard<std::mutex> lock(state_mutex_);
    snapshot.sid = sid_;
    snapshot.identity = identity_;
    snapshot.name = name_;
    snapshot.metadata = metadata_;
    snapshot.kind = kind_;
    snapshot.disconnect_reason = disconnect_reason_;
    snapshot.is_encrypted = is_encrypted_;
    snapshot.speaking = speaking_;
    snapshot.audio_level = audio_level_;
    snapshot.connection_quality = connection_quality_;
    snapshot.connection_quality_score = connection_quality_score_;
    snapshot.attributes = attributes_;
    snapshot.permission = permission_;
    snapshot.publications.reserve(tracks_.size());
    for (const auto& [sid, publication] : tracks_) {
        if (publication) snapshot.publications.push_back(publication->SnapshotState());
    }
    return snapshot;
}

std::shared_ptr<RemoteTrackPublication> RemoteParticipant::get_remote_publication(
    const std::string& sid) const {
    return std::dynamic_pointer_cast<RemoteTrackPublication>(get_publication(sid));
}

std::map<std::string, std::shared_ptr<RemoteDataTrack>> RemoteParticipant::data_tracks() const {
    std::lock_guard<std::mutex> lock(data_tracks_mutex_);
    return data_tracks_;
}

std::shared_ptr<RemoteDataTrack> RemoteParticipant::get_data_track(const std::string& sid) const {
    std::lock_guard<std::mutex> lock(data_tracks_mutex_);
    const auto it = data_tracks_.find(sid);
    return it != data_tracks_.end() ? it->second : nullptr;
}

void RemoteParticipant::add_data_track(std::shared_ptr<RemoteDataTrack> track) {
    if (!track || track->sid().empty()) return;
    std::lock_guard<std::mutex> lock(data_tracks_mutex_);
    data_tracks_[track->sid()] = std::move(track);
}

void RemoteParticipant::remove_data_track(const std::string& sid) {
    std::lock_guard<std::mutex> lock(data_tracks_mutex_);
    data_tracks_.erase(sid);
}

static std::string GenerateUuid() {
    std::array<unsigned char, 16> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1) {
        thread_local std::mt19937_64 gen([] {
            std::random_device rd;
            std::seed_seq seq{
                rd(), rd(), rd(), rd(),
                static_cast<unsigned>(
                    std::chrono::steady_clock::now().time_since_epoch().count())};
            return std::mt19937_64(seq);
        }());
        std::uniform_int_distribution<uint64_t> dis;
        const uint64_t hi = dis(gen);
        const uint64_t lo = dis(gen);
        for (size_t i = 0; i < 8; ++i) {
            bytes[i] = static_cast<unsigned char>((hi >> (i * 8)) & 0xFFu);
            bytes[8 + i] = static_cast<unsigned char>((lo >> (i * 8)) & 0xFFu);
        }
    }
    static constexpr char kHexDigits[] = "0123456789abcdef";
    std::string out(32, '\0');
    for (size_t i = 0; i < bytes.size(); ++i) {
        out[i * 2] = kHexDigits[(bytes[i] >> 4) & 0x0Fu];
        out[i * 2 + 1] = kHexDigits[bytes[i] & 0x0Fu];
    }
    return out;
}

static int64_t CurrentEpochMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

static proto::SignalRequest BuildAddTrackRequest(const std::shared_ptr<Track>& track,
                                                 const std::string& identity,
                                                 const VideoPublishOptions* video_options,
                                                 const AudioPublishPolicy* audio_policy) {
    proto::SignalRequest req;
    auto* add_track = req.mutable_add_track();
    add_track->set_cid(track->name()); 
    add_track->set_name(track->name());
    add_track->set_muted(track->muted());
    std::string stream_id = "livekit_stream_" + (identity.empty() ? "local" : identity);
    
    if (track->kind() == TrackKind::Audio) {
        add_track->set_type(proto::TrackType::AUDIO);
        if (track->source() == TrackSource::ScreenShareAudio) {
            add_track->set_source(proto::TrackSource::SCREEN_SHARE_AUDIO);
        } else {
            add_track->set_source(proto::TrackSource::MICROPHONE);
        }
        const auto audio = std::dynamic_pointer_cast<LocalAudioTrack>(track);
        const auto policy = audio_policy
            ? *audio_policy
            : audio ? audio->requested_publish_policy() : AudioPublishPolicy{};
        if (!policy.stream.empty()) {
            stream_id = policy.stream;
        }
        add_track->set_stream(stream_id);
        add_track->set_disable_dtx(!policy.dtx);
        add_track->set_disable_red(!policy.red);
        if (!policy.dtx) {
            add_track->add_audio_features(proto::AudioTrackFeature::TF_NO_DTX);
        }
    } else if (track->kind() == TrackKind::Video) {
        add_track->set_type(proto::TrackType::VIDEO);
        if (track->source() == TrackSource::ScreenShareVideo) {
            add_track->set_source(proto::TrackSource::SCREEN_SHARE);
        } else {
            add_track->set_source(proto::TrackSource::CAMERA);
        }
        const auto vid_for_stream = std::dynamic_pointer_cast<LocalVideoTrack>(track);
        if (video_options && !video_options->stream.empty()) {
            stream_id = video_options->stream;
        } else if (vid_for_stream && !vid_for_stream->publish_options().stream.empty()) {
            stream_id = vid_for_stream->publish_options().stream;
        }
        add_track->set_stream(stream_id);
        int w = 1280;
        int h = 720;
        auto vid_track = std::dynamic_pointer_cast<LocalVideoTrack>(track);
        if (vid_track && vid_track->source()) {
            const auto dimensions = vid_track->source()->dimensions();
            if (dimensions.first > 0 && dimensions.second > 0) {
                w = dimensions.first; h = dimensions.second;
            }
            if (const auto profile = vid_track->screen_share_profile()) {
                w = profile->width; h = profile->height;
            }
        }
        if (vid_track) {
            auto pub_opts = video_options
                ? *video_options : vid_track->publish_options();
            if (pub_opts.simulcast && !pub_opts.layers.empty()) {
                w = pub_opts.layers[0].width;
                h = pub_opts.layers[0].height;
            }
        }
        add_track->set_width(w);
        add_track->set_height(h);

        if (vid_track) {
            auto pub_opts = video_options
                ? *video_options : vid_track->publish_options();

            // GAP-03: Set BackupCodecPolicy
            proto::BackupCodecPolicy proto_policy = proto::BackupCodecPolicy::PREFER_REGRESSION;
            if (pub_opts.backup_codec_policy == BackupCodecPolicy::Simulcast) {
                proto_policy = proto::BackupCodecPolicy::SIMULCAST;
            } else if (pub_opts.backup_codec_policy == BackupCodecPolicy::Regression) {
                proto_policy = proto::BackupCodecPolicy::REGRESSION;
            }
            add_track->set_backup_codec_policy(proto_policy);

            const bool has_svc = std::any_of(
                pub_opts.simulcast_codecs.begin(),
                pub_opts.simulcast_codecs.end(),
                [](const SimulcastCodecSpec& spec) {
                    return !spec.scalability_mode.empty();
                });
            if ((pub_opts.simulcast || has_svc) &&
                !pub_opts.simulcast_codecs.empty()) {
                for (size_t c_idx = 0; c_idx < pub_opts.simulcast_codecs.size(); ++c_idx) {
                    const auto& spec = pub_opts.simulcast_codecs[c_idx];
                    auto* sim_codec = add_track->add_simulcast_codecs();
                    sim_codec->set_codec(spec.codec);
                    std::string codec_cid = spec.cid.empty()
                        ? (c_idx == 0
                            ? add_track->cid()
                            : add_track->cid() + "_backup" +
                                (c_idx == 1 ? std::string{} : "_" + std::to_string(c_idx)))
                        : spec.cid;
                    sim_codec->set_cid(codec_cid);
                    const int svc_spatial_layers =
                        LocalVideoTrack::SpatialLayersFromScalabilityMode(
                            spec.scalability_mode);
                    sim_codec->set_video_layer_mode(svc_spatial_layers > 1
                        ? proto::VideoLayer::MULTIPLE_SPATIAL_LAYERS_PER_STREAM
                        : proto::VideoLayer::ONE_SPATIAL_LAYER_PER_STREAM);

                    // Order layers ascending (q:0, h:1, f:2)
                    std::vector<VideoLayerSetting> ordered_layers =
                        LocalVideoTrack::ComputeSignalLayers(spec);
                    if (c_idx == 0 && svc_spatial_layers > 1 && !ordered_layers.empty()) {
                        add_track->set_width(ordered_layers.back().width);
                        add_track->set_height(ordered_layers.back().height);
                    }
                    if (svc_spatial_layers <= 1) {
                        std::sort(ordered_layers.begin(), ordered_layers.end(), [](const VideoLayerSetting& a, const VideoLayerSetting& b) {
                            auto get_idx = [](const std::string& r) {
                                if (r == "q") return 0;
                                if (r == "h") return 1;
                                return 2;
                            };
                            return get_idx(a.rid) < get_idx(b.rid);
                        });
                    }

                    for (size_t layer_index = 0;
                         layer_index < ordered_layers.size(); ++layer_index) {
                        const auto& layer_setting = ordered_layers[layer_index];
                        auto* sim_layer = sim_codec->add_layers();

                        proto::VideoQuality q = proto::VideoQuality::HIGH;
                        int spatial_idx = 2;
                        if (svc_spatial_layers > 1) {
                            spatial_idx = static_cast<int>(layer_index);
                            q = layer_index == 0
                                ? proto::VideoQuality::LOW
                                : layer_index + 1 == ordered_layers.size()
                                    ? proto::VideoQuality::HIGH
                                    : proto::VideoQuality::MEDIUM;
                        } else if (layer_setting.rid == "q") {
                            q = proto::VideoQuality::LOW;
                            spatial_idx = 0;
                        } else if (layer_setting.rid == "h") {
                            q = proto::VideoQuality::MEDIUM;
                            spatial_idx = 1;
                        } else {
                            q = proto::VideoQuality::HIGH;
                            spatial_idx = 2;
                        }

                        sim_layer->set_quality(q);
                        sim_layer->set_width(layer_setting.width);
                        sim_layer->set_height(layer_setting.height);
                        sim_layer->set_bitrate(layer_setting.max_bitrate_bps);
                        sim_layer->set_rid(layer_setting.rid);
                        sim_layer->set_spatial_layer(spatial_idx);

                        // Populate top-level layers for the primary codec
                        if (c_idx == 0) {
                            auto* layer = add_track->add_layers();
                            layer->set_quality(q);
                            layer->set_width(layer_setting.width);
                            layer->set_height(layer_setting.height);
                            layer->set_bitrate(layer_setting.max_bitrate_bps);
                            layer->set_rid(layer_setting.rid);
                            layer->set_spatial_layer(spatial_idx);
                        }
                    }
                }
            } else if (pub_opts.simulcast && !pub_opts.layers.empty()) {
                auto* sim_codec = add_track->add_simulcast_codecs();
                sim_codec->set_codec(pub_opts.video_codec);
                sim_codec->set_cid(add_track->cid());
                sim_codec->set_video_layer_mode(proto::VideoLayer::ONE_SPATIAL_LAYER_PER_STREAM);

                // Order layers for AddTrackRequest Protobuf payload by spatial_layer ascending (q:0, h:1, f:2)
                std::vector<VideoLayerSetting> ordered_layers = pub_opts.layers;
                std::sort(ordered_layers.begin(), ordered_layers.end(), [](const VideoLayerSetting& a, const VideoLayerSetting& b) {
                    auto get_idx = [](const std::string& r) {
                        if (r == "q") return 0;
                        if (r == "h") return 1;
                        return 2;
                    };
                    return get_idx(a.rid) < get_idx(b.rid);
                });

                for (const auto& layer_setting : ordered_layers) {
                    auto* layer = add_track->add_layers();
                    auto* sim_layer = sim_codec->add_layers();

                    proto::VideoQuality q = proto::VideoQuality::HIGH;
                    int spatial_idx = 2;
                    if (layer_setting.rid == "q") {
                        q = proto::VideoQuality::LOW;
                        spatial_idx = 0;
                    } else if (layer_setting.rid == "h") {
                        q = proto::VideoQuality::MEDIUM;
                        spatial_idx = 1;
                    } else {
                        q = proto::VideoQuality::HIGH;
                        spatial_idx = 2;
                    }

                    layer->set_quality(q);
                    layer->set_width(layer_setting.width);
                    layer->set_height(layer_setting.height);
                    layer->set_bitrate(layer_setting.max_bitrate_bps);
                    layer->set_rid(layer_setting.rid);
                    layer->set_spatial_layer(spatial_idx);

                    sim_layer->set_quality(q);
                    sim_layer->set_width(layer_setting.width);
                    sim_layer->set_height(layer_setting.height);
                    sim_layer->set_bitrate(layer_setting.max_bitrate_bps);
                    sim_layer->set_rid(layer_setting.rid);
                    sim_layer->set_spatial_layer(spatial_idx);
                }
            } else {
                auto* layer = add_track->add_layers();
                layer->set_quality(proto::VideoQuality::HIGH);
                layer->set_width(w);
                layer->set_height(h);
                layer->set_bitrate(2500000);
            }
            if (pub_opts.frame_metadata_features) {
                if (pub_opts.frame_metadata_features->user_timestamp) {
                    add_track->add_packet_trailer_features(proto::PacketTrailerFeature::PTF_USER_TIMESTAMP);
                }
                if (pub_opts.frame_metadata_features->frame_id) {
                    add_track->add_packet_trailer_features(proto::PacketTrailerFeature::PTF_FRAME_ID);
                }
            }
        }
    }

    return req;
}

proto::SignalRequest LocalParticipant::BuildTrackPublishRequest(
    const std::shared_ptr<Track>& track,
    const VideoPublishOptions* video_options,
    const AudioPublishPolicy* audio_policy) const {
    return BuildAddTrackRequest(
        track, identity(), video_options, audio_policy);
}

void LocalParticipant::PublishTrack(std::shared_ptr<Track> track) {
    if (!track) return;
    if (async_publish_track_handler_) {
        throw OperationError(OperationKind::PublishTrack,
                             OperationErrorCode::InvalidState,
                             "legacy_publish",
                             "Room participants must use PublishTrackAsync");
    }
    if (!permission().AllowsTrackSource(track->source())) {
        EmitParticipantIssue(diagnostic::ParticipantIssueReason::PublishTrackDenied);
        return;
    }

    auto req = BuildTrackPublishRequest(track);
    auto pub = std::make_shared<TrackPublication>(track, track->name(), track->name());
    add_publication(pub);

    if (publish_track_handler_) {
        publish_track_handler_(track);
    }

    if (send_handler_) {
        send_handler_(req);
    }
}

asio::awaitable<std::shared_ptr<TrackPublication>> LocalParticipant::PublishTrackAsync(
    std::shared_ptr<Track> track) {
    if (!track) {
        throw OperationError(OperationKind::PublishTrack,
                             OperationErrorCode::InvalidState,
                             "validate",
                             "track is null");
    }
    if (!permission().AllowsTrackSource(track->source())) {
        throw OperationError(OperationKind::PublishTrack,
                             OperationErrorCode::PermissionDenied,
                             "validate_permission",
                             "participant is not allowed to publish track source");
    }
    if (!async_publish_track_handler_) {
        throw OperationError(OperationKind::PublishTrack,
                             OperationErrorCode::InvalidState,
                             "validate_session",
                             "participant is not attached to an active Room");
    }

    auto req = BuildTrackPublishRequest(track);
    co_return co_await async_publish_track_handler_(std::move(track), req);
}

asio::awaitable<std::vector<std::shared_ptr<TrackPublication>>> LocalParticipant::PublishTracksBatchAsync(
    std::vector<std::shared_ptr<Track>> tracks) {
    if (tracks.empty()) {
        co_return std::vector<std::shared_ptr<TrackPublication>>{};
    }
    for (const auto& track : tracks) {
        if (!track) {
            throw OperationError(OperationKind::PublishTrack,
                                 OperationErrorCode::InvalidState,
                                 "validate",
                                 "track is null");
        }
    }
    const auto perm = permission();
    for (const auto& track : tracks) {
        if (!perm.AllowsTrackSource(track->source())) {
            throw OperationError(OperationKind::PublishTrack,
                                 OperationErrorCode::PermissionDenied,
                                 "validate_permission",
                                 "participant is not allowed to publish track source");
        }
    }
    if (!async_publish_tracks_batch_handler_) {
        // Fallback to sequential publishing if batch handler is not attached
        std::vector<std::shared_ptr<TrackPublication>> publications;
        publications.reserve(tracks.size());
        for (auto& track : tracks) {
            publications.push_back(co_await PublishTrackAsync(std::move(track)));
        }
        co_return publications;
    }

    std::vector<BatchTrackItem> items;
    items.reserve(tracks.size());
    for (auto& track : tracks) {
        auto req = std::make_shared<proto::SignalRequest>(
            BuildTrackPublishRequest(track));
        items.push_back({std::move(track), std::move(req)});
    }
    co_return co_await async_publish_tracks_batch_handler_(std::move(items));
}

asio::awaitable<std::shared_ptr<TrackPublication>> LocalParticipant::UnpublishTrackAsync(
    std::string track_sid) {
    if (track_sid.empty()) {
        throw OperationError(OperationKind::UnpublishTrack,
                             OperationErrorCode::InvalidState,
                             "validate",
                             "track SID is empty");
    }
    if (!async_unpublish_track_handler_) {
        throw OperationError(OperationKind::UnpublishTrack,
                             OperationErrorCode::InvalidState,
                             "validate_session",
                             "participant is not attached to an active Room");
    }
    co_return co_await async_unpublish_track_handler_(std::move(track_sid));
}

void LocalParticipant::SetMuted(const std::string& track_sid, bool muted) {
    std::string actual_sid = track_sid;
    std::vector<std::shared_ptr<Track>> target_tracks;
    if (actual_sid.empty()) {
        const auto publications = tracks();
        for (const auto& [sid, pub] : publications) {
            const auto track = pub ? pub->track() : nullptr;
            if (track) {
                target_tracks.push_back(track);
                if (!sid.empty() && sid.find("TR_") == 0) {
                    actual_sid = sid;
                    break;
                }
            }
        }
    } else {
        auto pub = get_publication(actual_sid);
        if (auto track = pub ? pub->track() : nullptr) {
            target_tracks.push_back(std::move(track));
        }
    }

    for (const auto& track : target_tracks) track->set_muted(muted);

    if (actual_sid.empty()) {
        return;
    }

    proto::SignalRequest req;
    auto* mute_req = req.mutable_mute();
    mute_req->set_sid(actual_sid);
    mute_req->set_muted(muted);

    if (send_handler_) {
        send_handler_(req);
    }
}

void LocalParticipant::PublishData(const std::vector<uint8_t>& payload, bool reliable,
                                    const std::vector<std::string>& destination_identities, const std::string& topic) {
    if (!permission().can_publish_data) {
        EmitParticipantIssue(diagnostic::ParticipantIssueReason::PublishDataDenied);
        return;
    }
    if (publish_data_handler_) {
        publish_data_handler_(payload, reliable, destination_identities, topic);
    } else {
        EmitParticipantIssue(diagnostic::ParticipantIssueReason::PublishDataHandlerMissing);
    }
}

std::optional<std::string> NormalizeSipDtmfDigit(uint32_t code, std::string_view digit) {
    static constexpr const char* kRfc4733Digits = "0123456789*#ABCD";
    if (code > 15u) {
        return std::nullopt;
    }
    const char expected = kRfc4733Digits[code];
    if (!digit.empty()) {
        if (digit.size() != 1) {
            return std::nullopt;
        }
        const unsigned char raw = static_cast<unsigned char>(digit[0]);
        const char upper = static_cast<char>(std::toupper(raw));
        if (upper != expected) {
            return std::nullopt;
        }
    }
    return std::string(1, expected);
}

bool LocalParticipant::PublishDtmf(uint32_t code,
                                   const std::string& digit,
                                   const std::vector<std::string>& destination_identities) {
    if (!NormalizeSipDtmfDigit(code, digit)) {
        return false;
    }
    if (!permission().can_publish_data) {
        EmitParticipantIssue(diagnostic::ParticipantIssueReason::PublishDataDenied);
        return false;
    }
    if (publish_dtmf_handler_) {
        return publish_dtmf_handler_(code, digit, destination_identities);
    }
    EmitParticipantIssue(diagnostic::ParticipantIssueReason::PublishDataHandlerMissing);
    return false;
}

asio::awaitable<bool> LocalParticipant::PublishDtmfAsync(
    uint32_t code,
    std::string digit,
    std::vector<std::string> destination_identities) {
    if (!NormalizeSipDtmfDigit(code, digit)) {
        co_return false;
    }
    if (!permission().can_publish_data) {
        EmitParticipantIssue(diagnostic::ParticipantIssueReason::PublishDataDenied);
        co_return false;
    }
    AsyncPublishDtmfHandler handler = async_publish_dtmf_handler_;
    if (!handler) {
        EmitParticipantIssue(diagnostic::ParticipantIssueReason::PublishDataHandlerMissing);
        co_return false;
    }
    co_return co_await handler(code, std::move(digit), std::move(destination_identities));
}

asio::awaitable<DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>>
LocalParticipant::PublishDataTrackAsync(DataTrackPublishOptions options) {
    if (options.name.empty()) {
        co_return DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>::Failure({
            PublishDataTrackErrorCode::InvalidName,
            "Data track name must not be empty",
        });
    }
    if (!permission().can_publish_data) {
        EmitParticipantIssue(diagnostic::ParticipantIssueReason::PublishDataDenied);
        co_return DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>::Failure({
            PublishDataTrackErrorCode::NotAllowed,
            "Participant is not allowed to publish data",
        });
    }
    AsyncPublishDataTrackHandler handler = async_publish_data_track_handler_;
    if (!handler) {
        co_return DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>::Failure({
            PublishDataTrackErrorCode::Disconnected,
            "Participant is not attached to an active Room",
        });
    }
    co_return co_await handler(std::move(options));
}

asio::awaitable<DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>>
LocalParticipant::PublishDataTrackAsync(std::string name) {
    DataTrackPublishOptions options;
    options.name = std::move(name);
    co_return co_await PublishDataTrackAsync(std::move(options));
}

DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>
LocalParticipant::PublishDataTrack(const DataTrackPublishOptions& options) {
    if (options.name.empty()) {
        return DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>::Failure({
            PublishDataTrackErrorCode::InvalidName,
            "Data track name must not be empty",
        });
    }
    if (!permission().can_publish_data) {
        EmitParticipantIssue(diagnostic::ParticipantIssueReason::PublishDataDenied);
        return DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>::Failure({
            PublishDataTrackErrorCode::NotAllowed,
            "Participant is not allowed to publish data",
        });
    }
    if (!publish_data_track_sync_handler_) {
        return DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>::Failure({
            PublishDataTrackErrorCode::Disconnected,
            "Participant is not attached to an active Room",
        });
    }
    return publish_data_track_sync_handler_(options);
}

DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>
LocalParticipant::PublishDataTrack(const std::string& name) {
    DataTrackPublishOptions options;
    options.name = name;
    return PublishDataTrack(options);
}

void LocalParticipant::UnpublishDataTrack(const std::shared_ptr<LocalDataTrack>& track) {
    if (track) {
        track->UnpublishDataTrack();
    }
}

bool LocalParticipant::DefineSchema(const DataTrackSchemaId& id, const std::string& definition) {
    DefineDataTrackSchemaHandler handler = define_data_track_schema_handler_;
    if (!handler) {
        return false;
    }
    return handler(id, definition);
}

asio::awaitable<std::optional<std::string>> LocalParticipant::GetSchemaAsync(
    DataTrackSchemaId id,
    std::string participant_identity) {
    AsyncGetDataTrackSchemaHandler handler = async_get_data_track_schema_handler_;
    if (!handler) {
        co_return std::nullopt;
    }
    co_return co_await handler(std::move(id), std::move(participant_identity));
}

std::optional<std::string> LocalParticipant::GetSchema(
    const DataTrackSchemaId& id,
    const std::string& participant_identity) {
    GetDataTrackSchemaSyncHandler handler = get_data_track_schema_sync_handler_;
    if (!handler) {
        return std::nullopt;
    }
    return handler(id, participant_identity);
}

void LocalParticipant::SendMetadataUpdateSignal(
    const std::string& metadata,
    const std::string& name,
    const std::map<std::string, std::string>& attributes) {
    if (!send_handler_) return;
    proto::SignalRequest req;
    auto* update_meta = req.mutable_update_metadata();
    update_meta->set_metadata(metadata);
    update_meta->set_name(name);
    auto* pb_attrs = update_meta->mutable_attributes();
    for (const auto& kv : attributes) {
        (*pb_attrs)[kv.first] = kv.second;
    }
    send_handler_(req);
}

void LocalParticipant::SetAttributes(const std::map<std::string, std::string>& attributes) {
    std::string metadata;
    std::string name;
    std::map<std::string, std::string> merged_attributes;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (!permission_.can_update_metadata) {
            EmitParticipantIssue(diagnostic::ParticipantIssueReason::UpdateMetadataDenied);
            return;
        }
        for (const auto& kv : attributes) attributes_[kv.first] = kv.second;
        metadata = metadata_;
        name = name_;
        merged_attributes = attributes_;
    }

    SendMetadataUpdateSignal(metadata, name, merged_attributes);
}

void LocalParticipant::SetAttribute(const std::string& key, const std::string& value) {
    SetAttributes({{key, value}});
}

void LocalParticipant::SetMetadata(const std::string& metadata) {
    std::string name;
    std::map<std::string, std::string> attrs;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (!permission_.can_update_metadata) {
            EmitParticipantIssue(diagnostic::ParticipantIssueReason::UpdateMetadataDenied);
            return;
        }
        metadata_ = metadata;
        name = name_;
        attrs = attributes_;
    }

    SendMetadataUpdateSignal(metadata, name, attrs);
}

void LocalParticipant::SetName(const std::string& name) {
    std::string metadata;
    std::map<std::string, std::string> attrs;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (!permission_.can_update_metadata) {
            EmitParticipantIssue(diagnostic::ParticipantIssueReason::UpdateMetadataDenied);
            return;
        }
        name_ = name;
        metadata = metadata_;
        attrs = attributes_;
    }

    SendMetadataUpdateSignal(metadata, name, attrs);
}

void LocalParticipant::setTrackSubscriptionPermissions(
    bool allow_all_participants,
    const std::vector<ParticipantTrackPermission>& participant_permissions) {
    proto::SignalRequest req;
    auto* sp = req.mutable_subscription_permission();
    sp->set_all_participants(allow_all_participants);
    for (const auto& perm : participant_permissions) {
        if (perm.participant_identity.empty() && perm.participant_sid.empty()) {
            throw std::invalid_argument(
                "ParticipantTrackPermission requires participant_identity or participant_sid");
        }
        auto* tp = sp->add_track_permissions();
        if (!perm.participant_sid.empty()) {
            tp->set_participant_sid(perm.participant_sid);
        }
        if (!perm.participant_identity.empty()) {
            tp->set_participant_identity(perm.participant_identity);
        }
        tp->set_all_tracks(perm.allow_all);
        for (const auto& track_sid : perm.allowed_track_sids) {
            if (!track_sid.empty()) {
                tp->add_track_sids(track_sid);
            }
        }
    }
    if (send_handler_) {
        send_handler_(req);
    }
}

ChatMessage LocalParticipant::SendChatMessage(const std::string& text, const std::vector<std::string>& destination_identities) {
    ChatMessage msg;
    msg.id = "chat_" + GenerateUuid();
    msg.timestamp = CurrentEpochMs();
    msg.message = text;
    msg.sender_identity = identity();
    msg.destination_identities = destination_identities;

    std::string encoded = msg.Encode();
    std::vector<uint8_t> payload(encoded.begin(), encoded.end());

    PublishData(payload, /*reliable=*/true, destination_identities, /*topic=*/"lk.chat");
    return msg;
}

ChatMessage LocalParticipant::EditChatMessage(const std::string& edit_text, const std::string& original_message_id) {
    ChatMessage msg;
    msg.id = original_message_id;
    msg.timestamp = CurrentEpochMs(); // May preserve original timestamp
    msg.edit_timestamp = CurrentEpochMs();
    msg.message = edit_text;
    msg.sender_identity = identity();

    std::string encoded = msg.Encode();
    std::vector<uint8_t> payload(encoded.begin(), encoded.end());

    PublishData(payload, /*reliable=*/true, {}, /*topic=*/"lk.chat");
    return msg;
}

void LocalParticipant::registerRpcMethod(const std::string& method_name, RpcHandler handler) {
    std::lock_guard<std::mutex> lock(rpc_mutex_);
    rpc_handlers_[method_name] = std::move(handler);
}

void LocalParticipant::unregisterRpcMethod(const std::string& method_name) {
    std::lock_guard<std::mutex> lock(rpc_mutex_);
    rpc_handlers_.erase(method_name);
}

RpcHandler LocalParticipant::getRpcHandler(const std::string& method_name) {
    std::lock_guard<std::mutex> lock(rpc_mutex_);
    auto it = rpc_handlers_.find(method_name);
    if (it != rpc_handlers_.end()) {
        return it->second;
    }
    return nullptr;
}

asio::awaitable<std::string> LocalParticipant::performRpc(const std::string& destination_identity,
                                                        const std::string& method,
                                                        const std::string& payload,
                                                        double response_timeout_sec) {
    if (!send_rpc_handler_) {
        throw RpcError(RpcErrorCode::NETWORK_ERROR, "RPC send handler is not configured");
    }

    RpcPacket packet;
    packet.type = RpcPacketType::Request;
    packet.request_id = "rpc_" + GenerateUuid();
    packet.method = method;
    packet.payload = payload;
    packet.caller_identity = identity();
    packet.destination_identity = destination_identity;
    packet.timeout_sec = response_timeout_sec;
    if (payload.size() > RpcPacket::kMaxPayloadBytes) {
        packet.wire_format = RpcWireFormat::StreamV2;
        packet.version = 2;
    }

    co_return co_await send_rpc_handler_(packet);
}

std::shared_ptr<TextStreamWriter> LocalParticipant::StreamText(
    const std::string& topic,
    const std::map<std::string, std::string>& attributes,
    const std::string& stream_id,
    std::optional<std::size_t> total_size,
    const std::string& reply_to_id,
    const std::vector<std::string>& destination_identities) {
    if (!create_text_stream_writer_handler_) {
        throw OperationError(OperationKind::SendData,
                             OperationErrorCode::SessionInvalid,
                             "stream_writer",
                             "local participant is not attached to a room");
    }
    auto writer = create_text_stream_writer_handler_(
        topic, attributes, stream_id, total_size, reply_to_id, destination_identities);
    if (!writer) {
        throw OperationError(OperationKind::SendData,
                             OperationErrorCode::SessionInvalid,
                             "stream_writer",
                             "local participant is not attached to a room");
    }
    return writer;
}

TextStreamInfo LocalParticipant::SendText(
    const std::string& text,
    const std::string& topic,
    const std::map<std::string, std::string>& attributes,
    const std::vector<std::string>& destination_identities) {
    auto writer = StreamText(
        topic, attributes, /*stream_id=*/"", text.size(), /*reply_to_id=*/"", destination_identities);
    if (!text.empty()) {
        writer->Write(text);
    }
    writer->Close();
    return writer->info();
}

std::shared_ptr<ByteStreamWriter> LocalParticipant::StreamBytes(
    const std::string& name,
    const std::string& topic,
    const std::map<std::string, std::string>& attributes,
    const std::string& stream_id,
    std::optional<std::size_t> total_size,
    const std::string& mime_type,
    const std::vector<std::string>& destination_identities) {
    if (!create_byte_stream_writer_handler_) {
        throw OperationError(OperationKind::SendData,
                             OperationErrorCode::SessionInvalid,
                             "stream_writer",
                             "local participant is not attached to a room");
    }
    auto writer = create_byte_stream_writer_handler_(
        name, topic, attributes, stream_id, total_size, mime_type, destination_identities);
    if (!writer) {
        throw OperationError(OperationKind::SendData,
                             OperationErrorCode::SessionInvalid,
                             "stream_writer",
                             "local participant is not attached to a room");
    }
    return writer;
}

ByteStreamInfo LocalParticipant::SendBytes(
    const std::vector<uint8_t>& data,
    const std::string& name,
    const std::string& topic,
    const std::map<std::string, std::string>& attributes,
    const std::string& mime_type,
    const std::vector<std::string>& destination_identities) {
    auto writer = StreamBytes(
        name, topic, attributes, /*stream_id=*/"", data.size(), mime_type, destination_identities);
    if (!data.empty()) {
        writer->Write(data);
    }
    writer->Close();
    return writer->info();
}

} // namespace livekit
