// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/meeting_coordinator.h"
#include "src/core/detail/server_control_listener.h"
#include "src/telemetry/diagnostic_pipeline.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QString>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace OpenMeeting {

namespace mc_detail {

void SetStatsSamplingOnStrand(livekit::telemetry::SessionTelemetry &telemetry,
                               const std::shared_ptr<livekit::Room> &room,
                               bool enabled);

inline void EmitTransferTerminal(livekit::diagnostic::Context context,
                                 const QString &mediaType,
                                 livekit::diagnostic::TransferDirection direction,
                                 livekit::diagnostic::Outcome outcome,
                                 std::uint64_t bytes) noexcept {
    livekit::diagnostic::Event event;
    event.kind = livekit::diagnostic::EventKind::TransferTerminal;
    event.thread_role = livekit::diagnostic::ThreadRole::Ui;
    event.context = context;
    event.transfer_kind = mediaType == QStringLiteral("image")
        ? livekit::diagnostic::TransferKind::Image
        : mediaType == QStringLiteral("file")
            ? livekit::diagnostic::TransferKind::File
            : livekit::diagnostic::TransferKind::Unknown;
    event.transfer_direction = direction;
    event.outcome = outcome;
    event.bytes = bytes;
    livekit::diagnostic::EmitBusinessEvent(event);
}

inline QString ResolveParticipantNickname(const livekit::ParticipantStateSnapshot &state) {
    return QString::fromStdString(livekit::ResolveParticipantDisplayName(state));
}

inline QString ResolveParticipantNickname(const std::shared_ptr<livekit::Participant> &p) {
    return p ? ResolveParticipantNickname(p->SnapshotState()) : QString();
}

inline bool IsMicrophoneSource(livekit::TrackSource source) {
    // Older peers can omit the source. An explicitly identified share-audio
    // publication must never change the microphone indicator.
    return source == livekit::TrackSource::Microphone ||
        source == livekit::TrackSource::Unknown;
}

inline void CopyParticipantState(const livekit::ParticipantStateSnapshot &state,
                                 ParticipantInfo *info) {
    if (!info) return;
    info->kind = state.kind;
    info->isEncrypted = state.is_encrypted;
    info->isAgent = livekit::IsRoomAgentParticipant(state);
    const auto agentStateIt = state.attributes.find("lk.agent.state");
    info->agentState = agentStateIt != state.attributes.end()
        ? QString::fromStdString(agentStateIt->second).trimmed()
        : QString();
    info->connectionQuality = state.connection_quality;
    info->connectionQualityScore = state.connection_quality_score;
    info->permissions = state.permission;

    bool audio_paused = false;
    bool video_paused = false;
    for (const auto &publication : state.publications) {
        if (!publication.track ||
            publication.stream_state == livekit::TrackPublication::StreamState::Active) {
            continue;
        }
        if (publication.kind == livekit::TrackKind::Audio &&
            IsMicrophoneSource(publication.source)) {
            audio_paused = true;
        } else if (publication.kind == livekit::TrackKind::Video) {
            video_paused = true;
        }
    }
    info->isAudioStreamPaused = audio_paused;
    info->isVideoStreamPaused = video_paused;
}

inline void CopyParticipantState(const std::shared_ptr<livekit::Participant> &participant,
                                 ParticipantInfo *info) {
    if (participant) CopyParticipantState(participant->SnapshotState(), info);
}

} // namespace mc_detail

class MeetingCoordinator::CoordinatorRoomListener : public livekit::detail::ServerControlListener {
public:
    CoordinatorRoomListener(MeetingCoordinator *c,
                            const std::shared_ptr<MeetingSessionRuntime> &session);

    static void deliverTelemetryOnUiThread(
        MeetingCoordinator* self, uint64_t generation,
        livekit::telemetry::SessionTelemetry::SnapshotPtr current);

    bool ConsumesParticipantEvents() const override;
    void OnServerControlAccepted(const livekit::SenderContext &sender,
                                 const std::vector<uint8_t> &payload) override;

    void OnParticipantEvent(const livekit::ParticipantEvent &event) override;

    void OnConnected() override;

    void OnDisconnected(livekit::RoomDisconnectReason reason,
                        const std::string &detail) override;

    void OnReconnecting() override;

    void OnReconnected() override;
    void OnRoomEos() override;

    void OnRoomMetadataChanged(const livekit::RoomInfo &room,
                               const std::string &oldMetadata,
                               const std::string &newMetadata) override;

    void OnRoomUpdated(const livekit::RoomInfo &room) override;
    void OnRoomSidChanged(const std::string &sid) override;
    void OnRoomMoved(const livekit::RoomInfo &room, const std::string &token) override;
    void OnTokenRefreshed(const std::string &token) override;

    void OnConnectionQualityChanged(std::shared_ptr<livekit::Participant> participant,
                                    livekit::ConnectionQuality quality,
                                    float score) override;

    void OnTrackStreamStateChanged(
        std::shared_ptr<livekit::Participant> participant,
        std::shared_ptr<livekit::TrackPublication> publication,
        livekit::TrackPublication::StreamState state) override;

    void OnParticipantPermissionsChanged(
        const livekit::ParticipantPermission &oldPermission,
        const livekit::ParticipantPermission &newPermission,
        std::shared_ptr<livekit::Participant> participant) override;

    void OnLocalTrackPublished(
        std::shared_ptr<livekit::TrackPublication> publication) override;
    void OnLocalTrackUnpublished(
        std::shared_ptr<livekit::TrackPublication> publication) override;
    void OnTrackSubscriptionFailed(
        const std::string &trackSid,
        livekit::TrackPublication::SubscriptionError error,
        std::shared_ptr<livekit::RemoteParticipant> participant,
        std::shared_ptr<livekit::TrackPublication> publication) override;
    void OnTrackSubscriptionPermissionChanged(
        const livekit::TrackSubscriptionPermission &permission,
        std::shared_ptr<livekit::Participant> participant,
        std::shared_ptr<livekit::TrackPublication> publication) override;

    void OnParticipantConnected(std::shared_ptr<livekit::RemoteParticipant> p) override;

    void OnParticipantMetadataChanged(std::shared_ptr<livekit::Participant> p,
                                      const std::string &old_metadata,
                                      const std::string &new_metadata) override;

    void OnParticipantDisconnected(std::shared_ptr<livekit::RemoteParticipant> p) override;

    void OnTrackSubscribed(std::shared_ptr<livekit::Track> track,
                           std::shared_ptr<livekit::TrackPublication> pub,
                           std::shared_ptr<livekit::RemoteParticipant> p) override;

    void OnTrackUnsubscribed(std::shared_ptr<livekit::Track> track,
                             std::shared_ptr<livekit::TrackPublication> pub,
                             std::shared_ptr<livekit::RemoteParticipant> p) override;

    void OnTrackMuted(std::shared_ptr<livekit::Participant> participant,
                      std::shared_ptr<livekit::TrackPublication> publication,
                      bool muted) override;

    void OnActiveSpeakersChanged(
        const std::vector<std::shared_ptr<livekit::Participant>> &speakers) override;

    void OnDataReceived(const std::vector<uint8_t> &payload,
                        std::shared_ptr<livekit::RemoteParticipant> participant,
                        const std::string &topic) override;

    void OnTextStreamOpened(std::shared_ptr<livekit::TextStreamReader> reader,
                            std::shared_ptr<livekit::Participant> participant) override;

    void OnSipDtmfReceived(uint32_t code,
                           const std::string &digit,
                           std::shared_ptr<livekit::RemoteParticipant> participant) override;

    void OnByteStreamOpened(std::shared_ptr<livekit::ByteStreamReader> reader,
                            std::shared_ptr<livekit::Participant> participant) override;

    void OnParticipantEncryptionStatusChanged(
        std::shared_ptr<livekit::Participant> participant,
        bool isEncrypted) override;

    void OnMediaEncryptionStateChanged(
        const livekit::MediaEncryptionEvent &event) override;

private:
    std::shared_ptr<QtCallbackGate<MeetingCoordinator>> _uiGate;
    std::weak_ptr<MeetingSessionRuntime> _session;
    std::weak_ptr<livekit::Room> _room;
    const uint64_t _generation;
    const quint64 _authGeneration;
    const QString _localUserId;
};

} // namespace OpenMeeting
