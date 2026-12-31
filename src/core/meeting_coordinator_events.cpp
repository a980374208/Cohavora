// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <QtCore/QCoreApplication>
#include "src/core/detail/meeting_coordinator_internal.h"
#include "src/ui/meeting_log_console.h"
#include "src/telemetry/log_redaction.h"
#include "src/core/whiteboard/whiteboard_protocol.h"
#include "src/core/remote_control/share_annotation.h"
#include "src/core/whiteboard/whiteboard_session_controller.h"
#include "src/core/detail/meeting_participant_data.h"

#include <QtCore/QDateTime>
#include <QtCore/QPointer>
#include <QtCore/QThread>

#include <set>
#include <utility>

namespace OpenMeeting {
using namespace mc_detail;

bool MeetingCoordinator::sendShareAnnotation(const livekit::TrackKey &source,
        const livekit::TrackTicket &ticket, const QByteArray &packet) {
    if (!_sessionRuntime || !_room || _state != MeetingState::InMeeting ||
        packet.isEmpty() || packet.size() > cohavora::annotation::MaxPacketBytes ||
        !livekit::IsTrackTicketActive(ticket, source)) return false;
    const auto data = std::vector<uint8_t>(packet.begin(), packet.end());
    return _sessionRuntime->post([session = _sessionRuntime, room = std::weak_ptr<livekit::Room>(_room),
            source, ticket, data] {
        const auto current = room.lock();
        if (!current || !session->acceptsDataOnStrand() ||
            !livekit::IsTrackTicketActive(ticket, source)) return;
        current->PublishData(data, true, {}, std::string(cohavora::annotation::Topic));
    });
}

namespace {
MeetingRoomInfo ToMeetingRoomInfo(const livekit::RoomInfo &info) {
    MeetingRoomInfo result;
    result.sid = QString::fromStdString(info.sid);
    result.name = QString::fromStdString(info.name);
    result.metadata = QString::fromStdString(info.metadata);
    result.emptyTimeout = info.empty_timeout;
    result.departureTimeout = info.departure_timeout;
    result.maxParticipants = info.max_participants;
    result.creationTimeMs = info.creation_time_ms;
    result.numParticipants = info.num_participants;
    result.numPublishers = info.num_publishers;
    result.activeRecording = info.active_recording;
    return result;
}

QString ParticipantKeyToken(const livekit::ParticipantKey &key) {
    return QString::number(key.native_room_generation) + QLatin1Char(':') +
        QString::number(key.incarnation) + QLatin1Char(':') +
        QString::number(static_cast<qulonglong>(key.sid.size())) + QLatin1Char(':') +
        QString::fromStdString(key.sid) + QLatin1Char(':') +
        QString::fromStdString(key.identity);
}
} // namespace

// ----------------------------------------------------
// CoordinatorRoomListener: LiveKit event listener and bridge
// ----------------------------------------------------
MeetingCoordinator::CoordinatorRoomListener::CoordinatorRoomListener(MeetingCoordinator *c,
                        const std::shared_ptr<MeetingSessionRuntime> &session)
    : _uiGate(c->_sessionUiGate),
      _session(session),
      _room(c->_room),
      _generation(session ? session->generation() : 0),
      _authGeneration(c->_sessionManager.authGeneration()),
      _localUserId(session ? session->localUserId() : QString()) {}

bool MeetingCoordinator::CoordinatorRoomListener::ConsumesParticipantEvents() const { return true; }

void MeetingCoordinator::CoordinatorRoomListener::OnServerControlAccepted(
        const livekit::SenderContext &sender, const std::vector<uint8_t> &payload) {
    if (sender.origin != livekit::SenderOrigin::Server) return;
    openmeeting::meeting::NotifyMeetingData notify;
    if (!notify.ParseFromArray(payload.data(), static_cast<int>(payload.size())) ||
        !notify.has_kickoffmeetingdata()) return;
    const auto &kick = notify.kickoffmeetingdata();
    if (!kick.has_reasoncode() && kick.reason().empty()) return;

    // Reuse the Qt gate and its target/auth/session checks. A later queued copy
    // sees the retired authentication generation or Leaving/Idle session state
    // and cannot invalidate or trigger leave twice.
    livekit::ParticipantEvent event;
    event.kind = livekit::ParticipantEventKind::DataReceived;
    event.sender = sender;
    event.data = payload;
    event.topic = "system";
    OnParticipantEvent(event);
}

void MeetingCoordinator::CoordinatorRoomListener::OnParticipantEvent(const livekit::ParticipantEvent &event) {
    if (!_uiGate || !_uiGate->active() || _generation == 0) return;
    if (livekit::PublicationCatalog::Consumes(event.kind)) {
        auto session = _session.lock();
        if (!session || !session->enqueuePublicationCatalogEvent(
                session, event,
                [gate = _uiGate,
                 weakSession = std::weak_ptr<MeetingSessionRuntime>(session),
                 room = _room] {
                    if (auto current = weakSession.lock()) {
                        MeetingCoordinator::applyRemoteMediaDemandOnStrand(
                            gate, current, room);
                    }
                })) {
            return;
        }
    }
    if (event.kind == livekit::ParticipantEventKind::ActiveSpeakers) {
        auto session = _session.lock();
        if (!session || !session->post([gate = _uiGate, session,
                                        room = _room,
                                        speakers = event.speakers] {
                if (session->updateActiveSpeakersOnStrand(speakers)) {
                    MeetingCoordinator::applyRemoteMediaDemandOnStrand(
                        gate, session, room);
                }
            })) {
            return;
        }
    }
    if (event.kind == livekit::ParticipantEventKind::DataReceived &&
        event.topic == livekit::remote_control::Topic) {
        MeetingCoordinator::enqueueRemoteControlData(_session.lock(),event.data,event.sender);
        return;
    }
    if (event.kind == livekit::ParticipantEventKind::DataReceived &&
        livekit::whiteboard::isWhiteboardTopic(event.topic)) {
        if (auto session = _session.lock()) {
            if (auto board = session->whiteboardController()) {
                std::string payload(
                    reinterpret_cast<const char*>(event.data.data()), event.data.size());
                board->OnDataReceived(event.topic, std::move(payload), event.sender);
            }
        }
        return;
    }
    if (event.kind == livekit::ParticipantEventKind::Upsert) {
        if (auto session = _session.lock()) {
            if (auto board = session->whiteboardController()) {
                board->OnParticipantUpsert(event.participant.key, event.participant.ticket);
            }
        }
    } else if (event.kind == livekit::ParticipantEventKind::Departure) {
        if (auto session = _session.lock()) {
            if (auto board = session->whiteboardController()) {
                board->OnParticipantDeparture(event.participant.key);
            }
        }
    }
    const auto generation = _generation;
    const auto authGeneration = _authGeneration;
    const auto localUserId = _localUserId;
    _uiGate->Post([generation, authGeneration, localUserId, event](MeetingCoordinator* coordinator) {
        if (coordinator->applyAccountNotificationOnUiThread(generation, authGeneration, localUserId, event)) return;
        coordinator->applyParticipantEventOnUiThread(generation, event);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnConnected() {
    if (!_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    _uiGate->Post([generation](MeetingCoordinator* coordinator) {
        QPointer<MeetingCoordinator> owner(coordinator);
        if (!owner->isCurrentSessionGenerationOnUiThread(generation)) return;
        const auto nativeGeneration = owner->_roster.nativeRoomGeneration;

        // ConnectAsync only establishes the Room transport.  The startup
        // transaction publishes required local tracks before it reports a
        // successful meeting join.
        // Read the unified native Room snapshot. Both JoinResponse and subsequent RoomUpdate
        // events are committed here so the UI never reads stale protobuf copies.
        if (owner->_room) {
            owner->applyRemoteAudioOverridesToRoom();
            const auto native_room_info = owner->_room->room_info();
            const auto info = ToMeetingRoomInfo(native_room_info);
            owner->_roomInfo = info;
            emit owner->roomInfoUpdated(info);
            if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation) ||
                owner->_roster.nativeRoomGeneration != nativeGeneration) return;
            owner->parseRoomMetadata(native_room_info.metadata);

        }
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnDisconnected(livekit::RoomDisconnectReason reason,
                    const std::string &detail) {
    if (auto session = _session.lock()) {
        if (auto board = session->whiteboardController()) {
            board->OnTransportReady(false);
        }
        session->post([session] {
            if (auto share = session->screenShareOnStrand()) share->SetTransportReady(false);
            if (auto control = session->remoteControlOnStrand()) control->stop();
        });
    }
    if (!_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    const QString qDetail = detail.empty()
        ? QCoreApplication::translate("MeetingUI", "No additional disconnect details")
        : QString::fromStdString(livekit::secure_log::OpaqueSummary("room_disconnect"));
    // Do not capture the listener itself: DuplicateIdentity handling frees _roomListener,
    // so capturing `this` would risk a dangling pointer while the callback executes.
    _uiGate->Post([generation, reason, qDetail](MeetingCoordinator* coordinator) {
        QPointer<MeetingCoordinator> owner(coordinator);
        if (!owner->isCurrentSessionGenerationOnUiThread(generation)) return;
        const auto nativeGeneration = owner->_roster.nativeRoomGeneration;
        const auto current = [&] {
            return owner && owner->isCurrentSessionGenerationOnUiThread(generation) &&
                owner->_roster.nativeRoomGeneration == nativeGeneration;
        };
        MeetingUI::LogToConsole(
            MeetingUI::LogCategory::Connection,
            "DISCONNECTED",
            QCoreApplication::translate("MeetingUI", "Disconnected from the LiveKit room: reason=%1, detail=%2")
                .arg(QString::fromLatin1(livekit::ToString(reason)), qDetail));
        if (!current()) return;
        if (reason == livekit::RoomDisconnectReason::DuplicateIdentity) {
            owner->handleDuplicateIdentityKickOff(QString());
            return;
        }
        if (owner->_state != MeetingState::Leaving) {
            owner->_sessionLifecycle.OnDisconnected(generation);
            owner->_screenShare.retire();
            emit owner->screenShareChanged({});
            if (!current()) return;
            const auto admissionGeneration = owner->_admissionGeneration;
            owner->setState(MeetingState::Leaving, qDetail);
            if (!current()) return;
            if (reason != livekit::RoomDisconnectReason::UserLeave) {
                owner->notifyBackendLeaveBestEffort(
                    owner->_currentMeetingId, owner->admissionHttpContext(), generation);
            }
            if (!current()) return;
            auto disconnectedEmitted = std::make_shared<bool>(false);
            // A server disconnect retires the native session too. Publish
            // the terminal UI state only after its managed cleanup joins.
            owner->stopRoomSession([owner, generation, admissionGeneration, qDetail, reason, disconnectedEmitted] {
                const auto stillStopped = [&] {
                    return owner && owner->_nextSessionGeneration == generation &&
                        owner->_admissionGeneration == admissionGeneration &&
                        !owner->_sessionRunning.load(std::memory_order_acquire) &&
                        !owner->_sessionInvalidated;
                };
                if (!stillStopped() || owner->_state != MeetingState::Leaving) return;
                owner->setState(MeetingState::Idle, qDetail);
                if (!stillStopped() || owner->_state != MeetingState::Idle) return;
                if (!std::exchange(*disconnectedEmitted, true)) {
                    emit owner->meetingDisconnected(reason);
                }
                if (!stillStopped() || owner->_state != MeetingState::Idle) return;
                emit owner->meetingLeft();
            });
            if (owner && owner->_nextSessionGeneration == generation &&
                owner->_admissionGeneration == admissionGeneration &&
                !owner->_sessionRunning.load(std::memory_order_acquire) &&
                !owner->_sessionInvalidated &&
                (owner->_state == MeetingState::Leaving || owner->_state == MeetingState::Idle) &&
                !std::exchange(*disconnectedEmitted, true)) {
                // Window lifetime must not depend on a native join. Keep
                // meetingLeft as the fully drained business terminal.
                emit owner->meetingDisconnected(reason);
            }
        }
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnReconnecting() {
    if (auto session = _session.lock()) {
        if (auto board = session->whiteboardController()) {
            board->OnTransportReady(false);
        }
        session->post([session] {
            if (auto share = session->screenShareOnStrand()) share->SetTransportReady(false);
            if (auto control = session->remoteControlOnStrand()) control->stop();
        });
    }
    if (!_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    _uiGate->Post([generation](MeetingCoordinator* coordinator) {
        QPointer<MeetingCoordinator> owner(coordinator);
        if (!owner->isCurrentSessionGenerationOnUiThread(generation) ||
            owner->_state == MeetingState::Leaving ||
            owner->_state == MeetingState::Idle) {
            return;
        }
        {
            const auto snap = owner->_sessionLifecycle.snapshot();
            if (snap.session_generation == generation &&
                snap.phase == cohavora::session::SessionPhase::Reconnecting &&
                snap.reconnect_pending) {
                return;
            }
        }
        const auto nativeGeneration = owner->_roster.nativeRoomGeneration;
        MeetingUI::LogToConsole(MeetingUI::LogCategory::Connection, "RECONNECTING",
                                QCoreApplication::translate("MeetingUI", "Network interrupted. Restoring the audio/video connection."));
        if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation) ||
            owner->_roster.nativeRoomGeneration != nativeGeneration ||
            owner->_state == MeetingState::Leaving || owner->_state == MeetingState::Idle) return;
        const auto tr = owner->_sessionLifecycle.OnReconnecting(generation);
        if (!tr.accepted) {
            return;
        }
        owner->_localPublicationRequests.revokeRollbacks();
        owner->_screenShare.cancelDiscovery();
        owner->_roster.beginRecovery();
        owner->setState(MeetingState::Reconnecting,
                              QCoreApplication::translate("MeetingUI", "Network interrupted. Reconnecting..."));
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnReconnected() {
    if (auto session = _session.lock()) {
        if (auto board = session->whiteboardController()) {
            board->OnTransportReady(true);
        }
        session->post([session] {
            if (auto share = session->screenShareOnStrand()) share->SetTransportReady(true);
        });
    }
    if (!_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    _uiGate->Post([generation](MeetingCoordinator* coordinator) {
        QPointer<MeetingCoordinator> owner(coordinator);
        if (!owner->isCurrentSessionGenerationOnUiThread(generation) ||
            owner->_state == MeetingState::Leaving ||
            owner->_state == MeetingState::Idle) {
            return;
        }
        const auto nativeGeneration = owner->_roster.nativeRoomGeneration;
        if (owner->_room && !owner->_businessRoomSid.isEmpty()) {
            const auto info = owner->_room->room_info();
            if (!info.sid.empty() && QString::fromStdString(info.sid) != owner->_businessRoomSid &&
                info.metadata.empty()) {
                // DeleteRoom can race transport recovery: an old token
                // creates a fresh, metadata-free SFU room with the same
                // name. It is not the admitted business meeting.
                owner->finishLeavingMeeting(false);
                if (owner && owner->_nextSessionGeneration == generation &&
                    !owner->_sessionRunning.load(std::memory_order_acquire) &&
                    !owner->_sessionInvalidated &&
                    (owner->_state == MeetingState::Leaving || owner->_state == MeetingState::Idle)) {
                    emit owner->meetingDisconnected(livekit::RoomDisconnectReason::RoomDeleted);
                }
                return;
            }
        }
        const auto tr = owner->_sessionLifecycle.OnReconnected(generation, nativeGeneration);
        if (!tr.accepted) {
            return;
        }
        owner->applyRemoteAudioOverridesToRoom();
        owner->_attachments.recover(true);
        if (!owner->tryCommitOperationalStateOnUiThread(
                generation, QCoreApplication::translate("MeetingUI", "Audio/video connection restored"))) {
            return;
        }
        if (!tr.snapshot.startup_committed) {
            MeetingUI::LogToConsole(
                MeetingUI::LogCategory::Connection,
                "RECONNECTED_DURING_STARTUP",
                QCoreApplication::translate("MeetingUI", "Connection restored. Waiting for local media startup to complete."));
            return;
        }
        if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation) ||
            owner->_roster.nativeRoomGeneration != nativeGeneration ||
            owner->_state != MeetingState::InMeeting) return;
        owner->reconcileLocalPublishedTracksOnUiThread();
        if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation) ||
            owner->_roster.nativeRoomGeneration != nativeGeneration ||
            owner->_state != MeetingState::InMeeting) return;
        emit owner->screenShareAvailabilityChanged(owner->canStartScreenShare());
        if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation) ||
            owner->_roster.nativeRoomGeneration != nativeGeneration ||
            owner->_state != MeetingState::InMeeting) return;
        MeetingUI::LogToConsole(MeetingUI::LogCategory::Connection, "RECONNECTED",
                                QCoreApplication::translate("MeetingUI", "Audio/video connection restored. Waiting for state projection to restore remote tracks."));
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnRoomEos() {
    // Retirement shutdown is owned by SessionShutdownService/stopRoomSession.
}

void MeetingCoordinator::CoordinatorRoomListener::OnRoomMetadataChanged(const livekit::RoomInfo &room,
                           const std::string &oldMetadata,
                           const std::string &newMetadata) {
    if (!_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    const QString metadata = QString::fromStdString(newMetadata);
    _uiGate->Post([generation, metadata](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        coordinator->parseRoomMetadata(metadata.toStdString());
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnRoomUpdated(const livekit::RoomInfo &room) {
    if (!_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    const MeetingRoomInfo info = ToMeetingRoomInfo(room);
    _uiGate->Post([generation, info](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        coordinator->_roomInfo = info;
        emit coordinator->roomInfoUpdated(info);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnRoomSidChanged(const std::string &sid) {
    if (!_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    const QString roomSid = QString::fromStdString(sid);
    _uiGate->Post([generation, roomSid](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        coordinator->_roomInfo.sid = roomSid;
        if (!roomSid.isEmpty()) {
            coordinator->_businessRoomSid = roomSid;
        }
        emit coordinator->roomSidChanged(roomSid);
        if (!roomSid.isEmpty()) {
            coordinator->configureWhiteboardRuntimeOnUiThread();
        }
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnRoomMoved(
    const livekit::RoomInfo &room, const std::string &token) {
    (void)token;
    if (!_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    const MeetingRoomInfo info = ToMeetingRoomInfo(room);
    _uiGate->Post([generation, info](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        coordinator->_roomInfo = info;
        if (!info.sid.isEmpty()) {
            coordinator->_businessRoomSid = info.sid;
        }
        emit coordinator->roomMoved(info);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnTokenRefreshed(const std::string &token) {
    (void)token;
    if (!_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    _uiGate->Post([generation](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        MeetingUI::LogToConsole(
            MeetingUI::LogCategory::Connection,
            QStringLiteral("TOKEN_REFRESHED"),
            QStringLiteral("refreshed"));
        emit coordinator->roomTokenRefreshed();
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnConnectionQualityChanged(std::shared_ptr<livekit::Participant> participant,
                                livekit::ConnectionQuality quality,
                                float score) {
    if (!participant || (!_uiGate || !_uiGate->active()) || _generation == 0) return;
    const auto generation = _generation;
    const QString identity = QString::fromStdString(participant->identity());
    _uiGate->Post([generation, identity, quality, score](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        QPointer<MeetingCoordinator> owner(coordinator);
        const auto it = coordinator->_roster.participants.find(identity);
        if (it == coordinator->_roster.participants.end()) return;
        if (it->second.connectionQuality == quality &&
            it->second.connectionQualityScore == score) {
            return;
        }
        it->second.connectionQuality = quality;
        it->second.connectionQualityScore = score;
        coordinator->updateParticipantListAndNotify();
        if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation)) return;
        emit owner->participantConnectionQualityChanged(
            identity, static_cast<int>(quality), score);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnTrackStreamStateChanged(
    std::shared_ptr<livekit::Participant> participant,
    std::shared_ptr<livekit::TrackPublication> publication,
    livekit::TrackPublication::StreamState state) {
    if (!participant || !publication || !publication->track() ||
        (!_uiGate || !_uiGate->active()) || _generation == 0) {
        return;
    }
    const auto generation = _generation;
    const QString identity = QString::fromStdString(participant->identity());
    const QString trackSid = QString::fromStdString(publication->sid());
    const bool isVideo = publication->track()->kind() == livekit::TrackKind::Video;
    const bool paused = state != livekit::TrackPublication::StreamState::Active;

    // A participant may have multiple tracks of the same kind. Snapshot
    // their aggregate paused state on the native callback thread so the
    // Qt projection remains correct when one of them resumes.
    bool audioPaused = false;
    bool videoPaused = false;
    for (const auto &[sid, candidate] : participant->tracks()) {
        if (!candidate || !candidate->track() ||
            candidate->stream_state() == livekit::TrackPublication::StreamState::Active) {
            continue;
        }
        if (candidate->track()->kind() == livekit::TrackKind::Audio &&
            IsMicrophoneSource(candidate->track()->source())) {
            audioPaused = true;
        } else if (candidate->track()->kind() == livekit::TrackKind::Video) {
            videoPaused = true;
        }
    }

    _uiGate->Post([generation, identity, trackSid, isVideo, paused,
                               audioPaused, videoPaused](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        QPointer<MeetingCoordinator> owner(coordinator);
        const auto it = coordinator->_roster.participants.find(identity);
        if (it == coordinator->_roster.participants.end()) return;
        const bool aggregate_changed =
            it->second.isAudioStreamPaused != audioPaused ||
            it->second.isVideoStreamPaused != videoPaused;
        if (aggregate_changed) {
            it->second.isAudioStreamPaused = audioPaused;
            it->second.isVideoStreamPaused = videoPaused;
            coordinator->updateParticipantListAndNotify();
        }
        if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation)) return;
        // A second track of the same kind can change state while the
        // participant-level aggregate remains paused. Preserve that
        // track-level event for consumers such as a per-track renderer.
        emit owner->participantTrackStreamStateChanged(
            identity, trackSid, isVideo, paused);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnParticipantPermissionsChanged(
    const livekit::ParticipantPermission &oldPermission,
    const livekit::ParticipantPermission &newPermission,
    std::shared_ptr<livekit::Participant> participant) {
    if (!participant || (!_uiGate || !_uiGate->active()) || _generation == 0) return;
    const auto generation = _generation;
    const QString identity = QString::fromStdString(participant->identity());
    _uiGate->Post([generation, identity, newPermission](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        QPointer<MeetingCoordinator> owner(coordinator);
        const auto it = coordinator->_roster.participants.find(identity);
        if (it == coordinator->_roster.participants.end()) return;
        const bool isLocal = it->second.isLocal;
        it->second.permissions = newPermission;
        coordinator->updateParticipantListAndNotify();
        if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation)) return;
        emit owner->participantPermissionsChanged(identity, newPermission);
        if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation)) return;
        if (isLocal) {
            emit owner->screenShareAvailabilityChanged(owner->canStartScreenShare());
            if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation)) return;
            if (!newPermission.AllowsTrackSource(livekit::TrackSource::ScreenShareVideo) &&
                owner->_screenShare.snapshot.state != livekit::ScreenShareState::Idle) {
                owner->stopScreenShare();
                if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation)) return;
            }
            if (!newPermission.AllowsTrackSource(livekit::TrackSource::Microphone) &&
                !owner->_audioMuted) {
                owner->setLocalAudioMuted(true);
                if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation)) return;
            }
            if (!newPermission.AllowsTrackSource(livekit::TrackSource::Camera) &&
                (owner->_videoEnabled || owner->_requestedVideoEnabled) && !owner->canPublishCamera()) {
                if (owner->isMeetingReady()) owner->applyLocalVideoState(true);
                else if (owner->_videoEnabled) owner->setLocalVideoEnabled(false);
            }
        }
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnLocalTrackPublished(
    std::shared_ptr<livekit::TrackPublication> publication) {
    if (!publication || !_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    const auto snapshot = publication->SnapshotState();
    const QString trackSid = QString::fromStdString(snapshot.sid);
    const QString trackName = QString::fromStdString(snapshot.name);
    const bool isVideo = snapshot.kind == livekit::TrackKind::Video;
    _uiGate->Post([generation, trackSid, trackName, isVideo](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        emit coordinator->localTrackPublished(trackSid, trackName, isVideo);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnLocalTrackUnpublished(
    std::shared_ptr<livekit::TrackPublication> publication) {
    if (!publication || !_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    const auto snapshot = publication->SnapshotState();
    if (!snapshot.track || snapshot.source == livekit::TrackSource::ScreenShareVideo ||
        snapshot.source == livekit::TrackSource::ScreenShareAudio) return;
    _uiGate->Post([generation, unpublished = std::weak_ptr(snapshot.track)](
        MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        QPointer<MeetingCoordinator> owner(coordinator);
        // SID and source can both be reused. Reconnect can even republish the
        // same object before this queued callback reaches the coordinator.
        const bool matchesAudio = coordinator->_localAudioTrack &&
            coordinator->_localAudioTrack == unpublished.lock() &&
            !coordinator->isLocalTrackCurrentlyPublished(coordinator->_localAudioTrack);
        if (matchesAudio) {
            if (coordinator->_sessionLifecycle.snapshot().reconnect_pending) return;
            coordinator->retireLocalTrackOnUiThread(livekit::TrackSource::Microphone);
            if (!coordinator->_requestedAudioMuted) {
                coordinator->_requestedAudioMuted = true;
                ++coordinator->_requestedAudioMuteRevision;
            }
            if (!coordinator->_audioMuted) {
                coordinator->_audioMuted = true;
                for (auto &[id, p] : coordinator->_roster.participants) {
                    if (p.isLocal) {
                        p.isAudioMuted = true;
                        break;
                    }
                }
                coordinator->updateParticipantListAndNotify();
                if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation)) return;
                coordinator->_lastLocalAudioLevelEmitNs = 0;
                if (std::exchange(coordinator->_localAudioLevel, 0.0f) != 0.0f) {
                    emit owner->localAudioLevelChanged(0.0f);
                    if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation)) return;
                }
                if (owner->_audioMuted) {
                    emit owner->localAudioMuteChanged(true);
                }
            }
            return;
        }

        // A committed camera resize still owns the intent. Its exact receipt
        // decides whether this track may be published again.
        const bool matchesVideo = !coordinator->cameraUnpublishPending() && coordinator->_localVideoTrack &&
            coordinator->_localVideoTrack == unpublished.lock() &&
            !coordinator->isLocalTrackCurrentlyPublished(coordinator->_localVideoTrack);
        if (matchesVideo) {
            if (coordinator->_sessionLifecycle.snapshot().reconnect_pending) return;
            coordinator->retireLocalTrackOnUiThread(livekit::TrackSource::Camera);
            if (coordinator->_requestedVideoEnabled) {
                coordinator->_requestedVideoEnabled = false;
                ++coordinator->_requestedVideoMuteRevision;
            }
            if (coordinator->_videoEnabled) {
                coordinator->_videoEnabled = false;
                for (auto &[id, p] : coordinator->_roster.participants) {
                    if (p.isLocal) {
                        p.isVideoEnabled = false;
                        break;
                    }
                }
                coordinator->updateParticipantListAndNotify();
                if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation)) return;
                if (!owner->_videoEnabled) {
                    emit owner->localVideoEnableChanged(false);
                }
            }
        }
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnParticipantEncryptionStatusChanged(
    std::shared_ptr<livekit::Participant> participant,
    bool isEncrypted) {
    if (!participant || !_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    const std::string rawIdentity = !participant->identity().empty()
        ? participant->identity()
        : participant->sid();
    const QString identity = QString::fromStdString(rawIdentity);
    _uiGate->Post([generation, identity, isEncrypted](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        QPointer<MeetingCoordinator> owner(coordinator);
        const auto it = coordinator->_roster.participants.find(identity);
        if (it != coordinator->_roster.participants.end() && it->second.isEncrypted != isEncrypted) {
            it->second.isEncrypted = isEncrypted;
            coordinator->updateParticipantListAndNotify();
        }
        if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation)) return;
        emit owner->participantEncryptionStatusChanged(identity, isEncrypted);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnMediaEncryptionStateChanged(
    const livekit::MediaEncryptionEvent &event) {
    if (!_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    const QString participantIdentity = QString::fromStdString(event.participant_identity);
    const QString trackId = QString::fromStdString(
        event.receiving ? event.track_sid : event.native_track_id);
    const auto state = event.state;
    const uint64_t nativeGen = event.generation;
    _uiGate->Post([generation, participantIdentity, trackId, state, nativeGen](
        MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        if (nativeGen != 0 && coordinator->_roster.nativeRoomGeneration != 0 &&
            coordinator->_roster.nativeRoomGeneration != nativeGen) {
            return;
        }
        QPointer<MeetingCoordinator> owner(coordinator);
        coordinator->refreshEncryptionMediaStatus();
        if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation)) return;
        emit owner->e2eeStateChanged(participantIdentity, trackId, state);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnTrackSubscriptionFailed(
    const std::string &trackSid,
    livekit::TrackPublication::SubscriptionError error,
    std::shared_ptr<livekit::RemoteParticipant> participant,
    std::shared_ptr<livekit::TrackPublication> publication) {
    (void)publication;
    if (!_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    const QString identity = participant
        ? QString::fromStdString(participant->identity())
        : QString();
    const QString participantSid = participant
        ? QString::fromStdString(participant->sid())
        : QString();
    const QString qTrackSid = QString::fromStdString(trackSid);
    _uiGate->Post([generation, identity, participantSid, qTrackSid, error](
        MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        emit coordinator->trackSubscriptionFailed(
            identity, participantSid, qTrackSid, error);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnTrackSubscriptionPermissionChanged(
    const livekit::TrackSubscriptionPermission &permission,
    std::shared_ptr<livekit::Participant> participant,
    std::shared_ptr<livekit::TrackPublication> publication) {
    if (!_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    const QString identity = participant
        ? QString::fromStdString(participant->identity())
        : QString();
    const QString participantSid = QString::fromStdString(permission.participant_sid);
    const QString trackSid = QString::fromStdString(permission.track_sid);
    const bool allowed = permission.allowed;
    _uiGate->Post([generation, identity, participantSid, trackSid, allowed](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        emit coordinator->trackSubscriptionPermissionChanged(
            identity, participantSid, trackSid, allowed);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnParticipantConnected(std::shared_ptr<livekit::RemoteParticipant> p) {
    if (!p || (!_uiGate || !_uiGate->active()) || _generation == 0) return;
    const auto generation = _generation;
    QString id = QString::fromStdString(p->identity());
    QString realNick = ResolveParticipantNickname(p);
    _uiGate->Post([generation, id, realNick, p](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation) ||
            coordinator->_roster.nativeRoomGeneration) return;
        ParticipantInfo info;
        info.identity = id;
        info.name = realNick;
        info.isLocal = false;
        info.isHost = coordinator->_meetingDetail.isHostUser(id);
        info.isCoHost = coordinator->_meetingDetail.isCoHostUser(id);
        info.isAudioMuted = true;
        info.isVideoEnabled = false;
        CopyParticipantState(p, &info);
        if (!coordinator->_ignoredTranscriptionSenderIdentity.isEmpty() &&
            id == coordinator->_ignoredTranscriptionSenderIdentity) {
            info.isAgent = true;
        }
        coordinator->_roster.participants[id] = info;
        coordinator->updateParticipantListAndNotify();
        if (!info.isAgent) {
            MeetingUI::LogToConsole(MeetingUI::LogCategory::Participant, "REMOTE_JOIN", QCoreApplication::translate("MeetingUI", "Participant joined: %1 (display name: %2)").arg(id).arg(realNick));
            emit coordinator->participantJoined(id, realNick);
        }
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnParticipantMetadataChanged(std::shared_ptr<livekit::Participant> p,
                                  const std::string &old_metadata,
                                  const std::string &new_metadata) {
    if (!p || (!_uiGate || !_uiGate->active()) || _generation == 0) return;
    const auto generation = _generation;
    QString id = QString::fromStdString(p->identity());
    QString realNick = ResolveParticipantNickname(p);
    _uiGate->Post([generation, id, realNick](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation) ||
            coordinator->_roster.nativeRoomGeneration) return;
        MeetingUI::LogToConsole(MeetingUI::LogCategory::Participant, "METADATA_CHANGED",
                                QCoreApplication::translate("MeetingUI", "Participant [%1] metadata updated. Display name: %2").arg(id).arg(realNick));
        auto it = coordinator->_roster.participants.find(id);
        if (it != coordinator->_roster.participants.end()) {
            if (!it->second.isLocal) {
                it->second.name = realNick;
            }
            const bool isAgent = it->second.isAgent ||
                (!coordinator->_ignoredTranscriptionSenderIdentity.isEmpty() &&
                 id == coordinator->_ignoredTranscriptionSenderIdentity);
            coordinator->updateParticipantListAndNotify();
            if (!isAgent) {
                emit coordinator->participantJoined(id, realNick);
            }
        }
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnParticipantDisconnected(std::shared_ptr<livekit::RemoteParticipant> p) {
    if (!p || (!_uiGate || !_uiGate->active()) || _generation == 0) return;
    const auto generation = _generation;
    QString id = QString::fromStdString(p->identity());
    _uiGate->Post([generation, id](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation) ||
            coordinator->_roster.nativeRoomGeneration) return;
        const auto it = coordinator->_roster.participants.find(id);
        const bool wasAgent = (it != coordinator->_roster.participants.end() && it->second.isAgent) ||
            (!coordinator->_ignoredTranscriptionSenderIdentity.isEmpty() &&
             id == coordinator->_ignoredTranscriptionSenderIdentity);
        coordinator->_roster.participants.erase(id);
        coordinator->updateParticipantListAndNotify();
        if (!wasAgent) {
            MeetingUI::LogToConsole(MeetingUI::LogCategory::Participant, "REMOTE_LEFT", QCoreApplication::translate("MeetingUI", "Participant left: %1").arg(id));
            emit coordinator->participantLeft(id);
        }
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnTrackSubscribed(std::shared_ptr<livekit::Track> track,
                       std::shared_ptr<livekit::TrackPublication> pub,
                       std::shared_ptr<livekit::RemoteParticipant> p) {
    if (!track || !p || (!_uiGate || !_uiGate->active()) || _generation == 0) return;
    const auto generation = _generation;
    std::string identity = p->identity();

    if (track->kind() == livekit::TrackKind::Video) {
        _uiGate->Post([generation, track, identity](MeetingCoordinator* coordinator) {
            if (!coordinator->isCurrentSessionGenerationOnUiThread(generation) ||
                coordinator->_roster.nativeRoomGeneration) return;
            emit coordinator->remoteVideoTrackAvailable(QString::fromStdString(identity), track);
        });
    } else if (track->kind() == livekit::TrackKind::Audio) {
        _uiGate->Post([generation, identity](MeetingCoordinator* coordinator) {
            if (!coordinator->isCurrentSessionGenerationOnUiThread(generation) ||
                coordinator->_roster.nativeRoomGeneration) return;
            coordinator->applyRemoteAudioOverridesForParticipant(QString::fromStdString(identity));
        });
    }
}

void MeetingCoordinator::CoordinatorRoomListener::OnTrackUnsubscribed(std::shared_ptr<livekit::Track> track,
                         std::shared_ptr<livekit::TrackPublication> pub,
                         std::shared_ptr<livekit::RemoteParticipant> p) {
    if (!track || !p || (!_uiGate || !_uiGate->active()) || _generation == 0) return;
    const auto generation = _generation;
    QString id = QString::fromStdString(p->identity());
    bool isVideo = (track->kind() == livekit::TrackKind::Video);
    const bool isMicrophone = track->kind() == livekit::TrackKind::Audio &&
        IsMicrophoneSource(track->source());
    const std::string track_sid = track->sid();
    _uiGate->Post([generation, id, isVideo, isMicrophone, track_sid](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation) ||
            coordinator->_roster.nativeRoomGeneration) return;
        if (isVideo) {
            emit coordinator->remoteVideoTrackUnavailable(id, QString::fromStdString(track_sid));
        }
        auto it = coordinator->_roster.participants.find(id);
        if (it != coordinator->_roster.participants.end()) {
            if (isVideo) {
                it->second.isVideoEnabled = false;
            } else if (isMicrophone) {
                it->second.isAudioMuted = true;
            }
            coordinator->updateParticipantListAndNotify();
        }
        if (isVideo || isMicrophone)
            emit coordinator->remoteTrackMuted(id, isVideo, true);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnTrackMuted(std::shared_ptr<livekit::Participant> participant,
                  std::shared_ptr<livekit::TrackPublication> publication,
                  bool muted) {
    if (!participant || !publication || !publication->track() || (!_uiGate || !_uiGate->active()) || _generation == 0) return;
    const auto generation = _generation;
    QString id = QString::fromStdString(participant->identity());
    bool isVideo = (publication->track()->kind() == livekit::TrackKind::Video);
    const bool isMicrophone = publication->track()->kind() == livekit::TrackKind::Audio &&
        IsMicrophoneSource(publication->track()->source());
    _uiGate->Post([generation, id, isVideo, isMicrophone, muted](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation) ||
            coordinator->_roster.nativeRoomGeneration) return;
        auto it = coordinator->_roster.participants.find(id);
        if (it != coordinator->_roster.participants.end()) {
            if (isVideo) {
                it->second.isVideoEnabled = !muted;
            } else if (isMicrophone) {
                it->second.isAudioMuted = muted;
            }
            coordinator->updateParticipantListAndNotify();
        }
        if (isVideo || isMicrophone)
            emit coordinator->remoteTrackMuted(id, isVideo, muted);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnActiveSpeakersChanged(const std::vector<std::shared_ptr<livekit::Participant>> &speakers) {
    (void)speakers;
}

void MeetingCoordinator::CoordinatorRoomListener::OnDataReceived(const std::vector<uint8_t> &payload,
                    std::shared_ptr<livekit::RemoteParticipant> participant,
                    const std::string &topic) {
    auto session = _session.lock();
    if (!_uiGate || !_uiGate->active() || !session) return;
    (void)payload;
    (void)participant;
}

void MeetingCoordinator::CoordinatorRoomListener::OnTextStreamOpened(std::shared_ptr<livekit::TextStreamReader> reader,
                        std::shared_ptr<livekit::Participant> participant) {
    auto session = _session.lock();
    if (!_uiGate || !_uiGate->active() || !session || !reader) return;
    const auto generation = _generation;
    QString pId = participant ? QString::fromStdString(participant->identity()) : QString();
    _uiGate->Post([generation, reader, pId](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        emit coordinator->textStreamReceived(reader, pId);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnSipDtmfReceived(
        uint32_t code,
        const std::string &digit,
        std::shared_ptr<livekit::RemoteParticipant> participant) {
    if (!_uiGate || !_uiGate->active() || _generation == 0) return;
    const auto generation = _generation;
    const QString senderId = participant
        ? QString::fromStdString(participant->identity())
        : QString();
    const QString digitText = QString::fromStdString(digit);
    _uiGate->Post([generation, senderId, code, digitText](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        emit coordinator->sipDtmfReceived(senderId, static_cast<quint32>(code), digitText);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::OnByteStreamOpened(std::shared_ptr<livekit::ByteStreamReader> reader,
                        std::shared_ptr<livekit::Participant> participant) {
    auto session = _session.lock();
    if (!_uiGate || !_uiGate->active() || !session || !reader) return;
    const auto generation = _generation;
    QString pId = participant ? QString::fromStdString(participant->identity()) : QString();
    _uiGate->Post([generation, reader, pId](MeetingCoordinator* coordinator) {
        if (!coordinator->isCurrentSessionGenerationOnUiThread(generation)) return;
        emit coordinator->byteStreamReceived(reader, pId);
    });
}

bool MeetingCoordinator::applyAccountNotificationOnUiThread(uint64_t sessionGeneration, quint64 authGeneration,
        const QString &localUserId, const livekit::ParticipantEvent &event) {
    Q_ASSERT(QThread::currentThread() == thread());
    if (event.kind != livekit::ParticipantEventKind::DataReceived ||
        event.sender.origin != livekit::SenderOrigin::Server ||
        (!event.topic.empty() && event.topic != "system")) return false;
    openmeeting::meeting::NotifyMeetingData notify;
    if (!notify.ParseFromArray(event.data.data(), static_cast<int>(event.data.size())) ||
        !notify.has_kickoffmeetingdata()) return false;
    const auto &kick = notify.kickoffmeetingdata();
    const bool hasReasonCode = kick.has_reasoncode();
    if (hasReasonCode &&
        kick.reasoncode() == openmeeting::meeting::KickOffReason::DuplicatedLogin) {
        // Account state belongs to this Qt owner. Do not send an accepted account
        // notification through Qt -> strand -> Qt: the server sends RemoveParticipant
        // immediately after it, which can retire the room before that round trip ends.
        if (!isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
            _sessionManager.authGeneration() != authGeneration || !_sessionManager.isLoggedIn() ||
            _sessionManager.userId() != localUserId ||
            QString::fromStdString(kick.userid()) != localUserId) return true;
        QPointer<MeetingCoordinator> owner(this);
        MeetingUI::LogToConsole(MeetingUI::LogCategory::Connection, "DUPLICATED_LOGIN",
            "[Coordinator] Apply trusted server duplicated-login event");
        if (!owner || !owner->isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
            owner->_sessionManager.authGeneration() != authGeneration) return true;
        owner->_sessionManager.invalidateSession(SessionInvalidationReason::DuplicatedLogin);
        return true;
    }

    if (!hasReasonCode && kick.reason().empty()) {
        return false;
    }
    if (QString::fromStdString(kick.userid()) != localUserId) {
        return true;
    }
    if (!isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
        !isSenderContextCurrentOnUiThread(event.sender) ||
        _state == MeetingState::Leaving ||
        _state == MeetingState::Idle) {
        return true;
    }
    QPointer<MeetingCoordinator> owner(this);
    const QString reason = QString::fromStdString(kick.reason());
    const QString safeReason = reason.isEmpty()
        ? QCoreApplication::translate("MeetingUI", "No additional details")
        : QString::fromStdString(livekit::secure_log::OpaqueSummary("kick_reason"));
    const int code = hasReasonCode ? static_cast<int>(kick.reasoncode()) : -1;
    MeetingUI::LogToConsole(
        MeetingUI::LogCategory::Participant,
        "KICK_OFF",
        QCoreApplication::translate("MeetingUI", "Removal signal received: %1 (code: %2)")
            .arg(safeReason)
            .arg(code));
    if (!owner || !owner->isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
        !owner->isSenderContextCurrentOnUiThread(event.sender) ||
        owner->_state == MeetingState::Leaving ||
        owner->_state == MeetingState::Idle) {
        return true;
    }
    emit owner->kickedOff(reason, code);
    if (!owner || !owner->isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
        !owner->isSenderContextCurrentOnUiThread(event.sender) ||
        owner->_state == MeetingState::Leaving ||
        owner->_state == MeetingState::Idle) {
        return true;
    }
    owner->leaveMeetingAsync(false);
    return true;
}

std::shared_ptr<livekit::RoomListener> MeetingCoordinator::participantEventListenerForInspection(
    const std::shared_ptr<MeetingSessionRuntime> &session, bool retainForOwnedSession) {
    auto listener = std::make_shared<CoordinatorRoomListener>(this, session);
    if (retainForOwnedSession) _roomListener = listener;
    return listener;
}

void MeetingCoordinator::ParticipantRoster::clearMembership() {
    participants.clear();
    eventSequences.clear();
    audioTracks.clear();
    if (!videoTracks.empty()) {
        videoTracks.clear();
        ++videoTracksRevision;
    }
}

void MeetingCoordinator::ParticipantRoster::resetSession() {
    clearMembership();
    nativeRoomGeneration = 0;
    interruptedGeneration = 0;
    interruptedPeers.clear();
}

void MeetingCoordinator::ParticipantRoster::beginRecovery() {
    interruptedGeneration = nativeRoomGeneration;
    interruptedPeers.clear();
    for (const auto& [identity, info] : participants) {
        if (!info.isLocal && info.participantKey.native_room_generation == interruptedGeneration)
            interruptedPeers.emplace(identity, info.participantKey);
    }
}

MeetingCoordinator::ParticipantRoster::GenerationChange
MeetingCoordinator::ParticipantRoster::advanceGeneration(uint64_t generation) {
    GenerationChange change;
    if (generation <= nativeRoomGeneration) return change;
    for (const auto& [identity, info] : participants) {
        if (!info.isLocal && !info.isAgent) change.departed.push_back(identity);
        const auto peer = interruptedPeers.find(identity);
        if (!interruptedGeneration || generation <= interruptedGeneration ||
            peer == interruptedPeers.end() || peer->second != info.participantKey) {
            change.cancelTransfers.push_back(info.participantKey);
        }
    }
    nativeRoomGeneration = generation;
    clearMembership();
    return change;
}

std::optional<livekit::ParticipantKey> MeetingCoordinator::ParticipantRoster::recoveryPeer(
    const livekit::ParticipantKey& key) const {
    if (!interruptedGeneration || key.native_room_generation <= interruptedGeneration ||
        key.native_room_generation != nativeRoomGeneration || key.sid.empty() || key.identity.empty())
        return std::nullopt;
    const auto identity = QString::fromStdString(key.identity);
    const auto previous = interruptedPeers.find(identity);
    if (previous == interruptedPeers.end() || previous->second.sid != key.sid || !contains(identity, key))
        return std::nullopt;
    return previous->second;
}

bool MeetingCoordinator::ParticipantRoster::acceptEvent(
    const QString& identity, const livekit::ParticipantEvent& event) {
    using Kind = livekit::ParticipantEventKind;
    const auto& key = event.participant.key;
    if (!key.incarnation)
        return event.kind != Kind::TrackAvailable && event.kind != Kind::TrackUnavailable &&
            event.kind != Kind::DataTrackUnpublished && event.kind != Kind::Departure;
    if (event.kind == Kind::TrackUnavailable || event.kind == Kind::DataTrackUnpublished ||
        event.kind == Kind::TrackAvailable) {
        if (!contains(identity, key)) return false;
    }
    if (event.kind == Kind::TrackAvailable || event.kind == Kind::TrackUnavailable) {
        if (event.track_key.participant != key ||
            (event.media_binding_key.serial && event.media_binding_key.track != event.track_key)) return false;
    }
    if (event.kind == Kind::TrackAvailable &&
        (!livekit::IsTrackTicketActive(event.track_ticket, event.track_key) ||
         !livekit::IsMediaBindingTicketActive(event.media_binding_ticket, event.media_binding_key) ||
         !event.publication.track)) return false;
    const auto peer = participants.find(identity);
    if (event.kind != Kind::Departure && peer != participants.end() &&
        peer->second.participantKey != key &&
        peer->second.participantKey.incarnation >= key.incarnation) return false;
    auto& last = eventSequences[ParticipantKeyToken(key)];
    if (event.event_sequence <= last) return false;
    last = event.event_sequence;
    return true;
}

bool MeetingCoordinator::ParticipantRoster::isLatest(
    const livekit::ParticipantKey& key, uint64_t sequence) const {
    const auto last = eventSequences.find(ParticipantKeyToken(key));
    return last != eventSequences.end() && last->second == sequence;
}

bool MeetingCoordinator::ParticipantRoster::contains(
    const QString& identity, const livekit::ParticipantKey& key) const {
    const auto current = participants.find(identity);
    return current != participants.end() && current->second.participantKey == key;
}

void MeetingCoordinator::ParticipantRoster::retireParticipant(
    const QString& identity, const livekit::ParticipantKey& key) {
    eventSequences.erase(ParticipantKeyToken(key));
    if (const auto peer = interruptedPeers.find(identity);
        peer != interruptedPeers.end() && peer->second == key) interruptedPeers.erase(peer);
    if (!contains(identity, key)) return;
    participants.erase(identity);
    std::erase_if(audioTracks, [&](const auto& item) { return item.second.speakerIdentity == identity; });
    if (videoTracks.erase(identity)) ++videoTracksRevision;
}

bool MeetingCoordinator::ParticipantRoster::retireMedia(
    const QString& identity, const QString& sid, const livekit::ParticipantEvent& event) {
    // Room can retire a publication after clearing its binding. A serial-less
    // cleanup must never unlink the live replacement of an earlier binding.
    const auto matches = [&](const auto& current) {
        const auto& binding = current.mediaBindingKey;
        if (!binding.serial) return event.publication.track && current.track == event.publication.track;
        if (binding.track != event.track_key) return false;
        if (event.media_binding_key.serial) return binding == event.media_binding_key;
        return !livekit::IsMediaBindingTicketActive(current.mediaBindingTicket, binding);
    };
    if (const auto audio = audioTracks.find(sid);
        audio != audioTracks.end() && audio->second.speakerIdentity == identity && matches(audio->second))
        audioTracks.erase(audio);
    const auto peer = videoTracks.find(identity);
    if (peer == videoTracks.end()) return false;
    const auto current = peer->second.find(sid);
    if (current == peer->second.end() || current->second.key != event.track_key ||
        !matches(current->second)) return false;
    peer->second.erase(current);
    if (peer->second.empty()) videoTracks.erase(peer);
    ++videoTracksRevision;
    return true;
}

bool MeetingCoordinator::ParticipantRoster::installVideo(
    const QString& identity, const QString& sid, const livekit::ParticipantEvent& event) {
    auto& tracks = videoTracks[identity];
    if (const auto current = tracks.find(sid);
        current != tracks.end() && current->second.key == event.track_key &&
        current->second.mediaBindingKey == event.media_binding_key &&
        current->second.track == event.publication.track) return false;
    tracks[sid] = {event.track_key, event.track_ticket, event.media_binding_key,
                   event.media_binding_ticket, event.publication.track, event.publication.muted,
                   event.publication.stream_state != livekit::TrackPublication::StreamState::Active};
    ++videoTracksRevision;
    return true;
}

ParticipantInfo MeetingCoordinator::ParticipantRoster::applySnapshot(
    const QString& identity, const livekit::ParticipantEvent& event, const MeetingCoordinator& meeting) {
    const auto& key = event.participant.key;
    ParticipantInfo info;
    if (const auto current = participants.find(identity);
        current != participants.end()) {
        info = current->second;
    }
    info.identity = identity;
    info.name = ResolveParticipantNickname(event.participant.state);
    info.isLocal = event.participant.is_local;
    info.isHost = meeting._meetingDetail.isHostUser(identity);
    info.isCoHost = meeting._meetingDetail.isCoHostUser(identity);
    if (info.isLocal) info.isHandRaised = meeting._localHandRaised;
    info.isAudioMuted = info.isLocal ? meeting._audioMuted : true;
    info.hasScreenShareAudio = false;
    info.isScreenShareAudioMuted = true;
    info.isScreenShareAudioStreamPaused = false;
    info.isVideoEnabled = info.isLocal ? meeting._videoEnabled : false;
    info.hasPublishedScreenShare = false;
    info.hasPublishedCamera = false;
    info.isSpeaking = event.participant.state.speaking;
    info.audioLevel = event.participant.state.audio_level;
    info.participantKey = key;
    info.participantTicket = event.participant.ticket;
    info.lastEventSequence = event.event_sequence;
    CopyParticipantState(event.participant.state, &info);
    if (!meeting._ignoredTranscriptionSenderIdentity.isEmpty() &&
        identity == meeting._ignoredTranscriptionSenderIdentity) {
        info.isAgent = true;
    }
    // Local effective state includes device readiness and newer UI intent.
    // An older publication snapshot must not re-enable a failed device.
    for (const auto &publication : event.participant.state.publications) {
        if (publication.kind == livekit::TrackKind::Audio) {
            if (!info.isLocal && IsMicrophoneSource(publication.source))
                info.isAudioMuted = info.isAudioMuted && publication.muted;
            if (publication.source == livekit::TrackSource::ScreenShareAudio) {
                info.hasScreenShareAudio = true;
                info.isScreenShareAudioMuted = info.isScreenShareAudioMuted && publication.muted;
                info.isScreenShareAudioStreamPaused = info.isScreenShareAudioStreamPaused ||
                    publication.stream_state != livekit::TrackPublication::StreamState::Active;
            }
        } else if (publication.kind == livekit::TrackKind::Video) {
            if (!info.isLocal && !publication.sid.empty() && !publication.muted) {
                if (publication.source == livekit::TrackSource::ScreenShareVideo) {
                    info.hasPublishedScreenShare = true;
                } else if (publication.source == livekit::TrackSource::Camera) {
                    info.hasPublishedCamera = true;
                }
            }
            if (publication.track) {
                if (!info.isLocal) info.isVideoEnabled = info.isVideoEnabled || !publication.muted;
                const auto participantTracks = videoTracks.find(identity);
                if (participantTracks != videoTracks.end()) {
                    const auto video = participantTracks->second.find(QString::fromStdString(publication.sid));
                    if (video != participantTracks->second.end() &&
                        video->second.key.participant == key && video->second.track == publication.track) {
                        const bool paused = publication.stream_state != livekit::TrackPublication::StreamState::Active;
                        if (video->second.muted != publication.muted || video->second.paused != paused) {
                            video->second.muted = publication.muted;
                            video->second.paused = paused;
                            ++videoTracksRevision;
                        }
                    }
                }
            }
        }
    }
    participants[identity] = info;
    return info;
}

void MeetingCoordinator::applyParticipantEventOnUiThread(
    uint64_t coordinatorGeneration,
    const livekit::ParticipantEvent &event) {
    Q_ASSERT(QThread::currentThread() == thread());
    if (!isCurrentSessionGenerationOnUiThread(coordinatorGeneration)) return;
    // Every signal below may synchronously destroy the receiver or deliver a
    // replacement roster. Establish the weak owner before the first effect.
    QPointer<MeetingCoordinator> owner(this);
    const auto eventRoomGeneration = event.participant.key.native_room_generation;
    if (event.native_room_generation && event.native_room_generation < _roster.nativeRoomGeneration) return;
    if (eventRoomGeneration && event.native_room_generation &&
        eventRoomGeneration != event.native_room_generation) return;
    if (event.kind == livekit::ParticipantEventKind::DataReceived ||
        event.kind == livekit::ParticipantEventKind::TextStreamOpened ||
        event.kind == livekit::ParticipantEventKind::ByteStreamOpened) {
        ParticipantDataDelivery(*this, coordinatorGeneration, event).deliver();
        return;
    }
    auto sessionStillCurrent = [&]() {
        return owner &&
            owner->isCurrentSessionGenerationOnUiThread(coordinatorGeneration) &&
            (eventRoomGeneration == 0 ||
             owner->_roster.nativeRoomGeneration == eventRoomGeneration);
    };

    const bool participantCleanup =
        event.kind == livekit::ParticipantEventKind::Departure;
    const bool trackCleanup =
        event.kind == livekit::ParticipantEventKind::TrackUnavailable ||
        event.kind == livekit::ParticipantEventKind::DataTrackUnpublished;
    const bool requiresParticipantTicket =
        event.kind != livekit::ParticipantEventKind::ActiveSpeakers &&
        event.kind != livekit::ParticipantEventKind::TranscriptionReceived &&
        !participantCleanup &&
        !trackCleanup;

    if (requiresParticipantTicket &&
        !livekit::IsParticipantTicketActive(
            event.participant.ticket, event.participant.key)) {
        return;
    }

    if (!participantCleanup && !trackCleanup &&
        event.participant.key.native_room_generation != 0) {
        if (_roster.nativeRoomGeneration != 0 &&
            eventRoomGeneration < _roster.nativeRoomGeneration) {
            return;
        }
        if (_roster.nativeRoomGeneration == 0 ||
            eventRoomGeneration > _roster.nativeRoomGeneration) {
            const auto change = _roster.advanceGeneration(eventRoomGeneration);
            for (const auto& retired : change.cancelTransfers)
                _attachments.retirePeer(retired);
            updateParticipantListAndNotify();
            if (!sessionStillCurrent()) return;
            for (const auto &identity : change.departed) {
                // A reentrant roster may already have installed its successor.
                if (owner->_roster.participants.find(identity) != owner->_roster.participants.end()) continue;
                emit participantLeft(identity);
                if (!sessionStillCurrent()) return;
            }
        }
    }

    const auto key = event.participant.key;
    const QString identity = QString::fromStdString(
        key.identity.empty() ? key.sid : key.identity);
    if (!_roster.acceptEvent(identity, event)) return;

    auto participantStillCurrent = [&]() {
        return sessionStillCurrent() && owner->_roster.contains(identity, key);
    };
    auto valueStillCurrent = [&]() {
        if (!sessionStillCurrent() ||
            !livekit::IsParticipantTicketActive(event.participant.ticket, key)) return false;
        return owner->_roster.isLatest(key, event.event_sequence);
    };

    if (event.kind == livekit::ParticipantEventKind::Departure) {
        // Resource cancellation belongs to the retired key and must be queued
        // before any UI effect can replace the session or delete this owner.
        _attachments.retirePeer(key);
        if (!participantStillCurrent()) {
            _roster.retireParticipant(identity, key);
            return;
        }
        std::vector<QString> trackSids;
        const auto tracks = _roster.videoTracks.find(identity);
        if (tracks != _roster.videoTracks.end()) {
            for (const auto &[sid, value] : tracks->second) {
                if (value.key.participant == key) trackSids.push_back(sid);
            }
        }
        if (participantStillCurrent()) {
            const auto existing = _roster.participants.find(identity);
            const bool wasAgent = (existing != _roster.participants.end() && existing->second.isAgent) ||
                (!_ignoredTranscriptionSenderIdentity.isEmpty() &&
                 identity == _ignoredTranscriptionSenderIdentity);
            _roster.retireParticipant(identity, key);
            updateParticipantListAndNotify();
            if (!sessionStillCurrent()) return;
            for (const auto &trackSid : trackSids) {
                if (owner->_roster.participants.find(identity) != owner->_roster.participants.end()) return;
                emit remoteVideoTrackUnavailable(identity, trackSid);
                if (!sessionStillCurrent()) return;
            }
            if (owner->_roster.participants.find(identity) != owner->_roster.participants.end()) return;
            if (!wasAgent) {
                emit participantLeft(identity);
            }
            if (!wasAgent && sessionStillCurrent() &&
                owner->_roster.participants.find(identity) == owner->_roster.participants.end()) {
                emit participantDisconnected(identity, event.participant.state.disconnect_reason);
            }
        }
        return;
    }

    if (event.kind == livekit::ParticipantEventKind::ActiveSpeakers) {
        for (auto &[id, participant] : _roster.participants) {
            participant.isSpeaking = false;
            participant.audioLevel = 0.0f;
        }
        std::vector<livekit::ActiveSpeakerInfo> accepted;
        for (const auto &speaker : event.speakers) {
            if (!livekit::IsParticipantTicketActive(speaker.ticket, speaker.key)) continue;
            const QString speakerIdentity = QString::fromStdString(
                speaker.key.identity.empty() ? speaker.key.sid : speaker.key.identity);
            const auto it = _roster.participants.find(speakerIdentity);
            if (it == _roster.participants.end() ||
                it->second.participantKey != speaker.key) {
                continue;
            }
            it->second.isSpeaking = speaker.speaking;
            it->second.audioLevel = speaker.audio_level;
            if (it->second.isLocal && !_localAudioLevelSubscription) {
                const float lvl = std::clamp(speaker.audio_level, 0.0f, 1.0f);
                if (std::abs(_localAudioLevel - lvl) > 0.005f) {
                    _localAudioLevel = lvl;
                    emit localAudioLevelChanged(lvl);
                    if (!sessionStillCurrent()) return;
                }
            }
            accepted.push_back(speaker);
        }
        updateParticipantListAndNotify();
        if (!sessionStillCurrent()) return;
        accepted.erase(std::remove_if(accepted.begin(), accepted.end(), [&](const auto &speaker) {
            if (!livekit::IsParticipantTicketActive(speaker.ticket, speaker.key)) return true;
            const QString id = QString::fromStdString(
                speaker.key.identity.empty() ? speaker.key.sid : speaker.key.identity);
            const auto current = owner->_roster.participants.find(id);
            return current == owner->_roster.participants.end() ||
                current->second.participantKey != speaker.key;
        }), accepted.end());
        emit activeSpeakersChanged(accepted);
        return;
    }

    if (event.kind == livekit::ParticipantEventKind::TranscriptionReceived) {
        if (!event.sender.encryptionCurrent()) return;
        const bool serverOrigin = event.sender.origin == livekit::SenderOrigin::Server;
        const bool resolvedOrigin = event.sender.origin == livekit::SenderOrigin::Unresolved;
        if (!serverOrigin && !resolvedOrigin &&
            !livekit::IsParticipantTicketActive(
                event.sender.ticket, event.sender.key)) {
            return;
        }
        if (!event.transcription.has_value() || event.transcription->segments.empty()) {
            return;
        }
        constexpr int kMaxStoredMeetingTranscripts = 120;
        const auto &tr = *event.transcription;
        const QString senderId = QString::fromStdString(tr.sender_identity);
        if (!_ignoredTranscriptionSenderIdentity.isEmpty() &&
            senderId == _ignoredTranscriptionSenderIdentity) {
            return;
        }
        const QString speakerIdentity = QString::fromStdString(
            !tr.transcribed_participant_identity.empty()
                ? tr.transcribed_participant_identity
                : tr.sender_identity);
        QString speakerName = speakerIdentity;
        bool isLocalSpeaker = (!speakerIdentity.isEmpty() && speakerIdentity == _sessionManager.userId());
        if (const auto pit = _roster.participants.find(speakerIdentity); pit != _roster.participants.end()) {
            isLocalSpeaker = pit->second.isLocal;
            if (!pit->second.name.trimmed().isEmpty()) {
                speakerName = pit->second.name.trimmed();
            }
        } else if (speakerIdentity.isEmpty() && !senderId.isEmpty()) {
            speakerName = senderId;
        }
        if (speakerName.isEmpty()) {
            speakerName = QCoreApplication::translate("MeetingUI", "Participant");
        }

        const QString trackSid = QString::fromStdString(tr.track_sid);
        const auto segments = tr.segments;
        for (const auto &seg : segments) {
            if (!sessionStillCurrent()) return;
            MeetingTranscriptItem item;
            item.segmentId = QString::fromStdString(seg.id);
            item.senderIdentity = senderId;
            item.speakerIdentity = speakerIdentity;
            item.speakerName = speakerName;
            item.trackSid = trackSid;
            item.text = QString::fromStdString(seg.text);
            item.sourceText = QString::fromStdString(seg.source_text);
            item.sourceLanguage = QString::fromStdString(seg.source_language);
            item.language = QString::fromStdString(seg.language);
            item.timestampMs = seg.last_received_time_ms > 0
                ? static_cast<qint64>(seg.last_received_time_ms)
                : QDateTime::currentMSecsSinceEpoch();
            item.isFinal = seg.is_final;
            item.isLocalSpeaker = isLocalSpeaker;
            item.isAgentGenerated = tr.generated;
            item.isTranslated = seg.is_translated;

            if (!item.text.trimmed().isEmpty()) {
                if (item.isLocalSpeaker) {
                    _roomHasLocalTranscription = true;
                }
                int existingIdx = -1;
                if (!item.segmentId.isEmpty()) {
                    for (int idx = _recentTranscripts.size() - 1; idx >= 0; --idx) {
                        const auto &existing = _recentTranscripts.at(idx);
                        if (existing.segmentId == item.segmentId &&
                            existing.speakerIdentity == item.speakerIdentity) {
                            existingIdx = idx;
                            break;
                        }
                    }
                }
                if (existingIdx >= 0) {
                    _recentTranscripts[existingIdx] = item;
                } else {
                    _recentTranscripts.push_back(item);
                    while (_recentTranscripts.size() > kMaxStoredMeetingTranscripts) {
                        _recentTranscripts.removeFirst();
                    }
                }
            }
            emit transcriptionReceived(item);
            if (!sessionStillCurrent()) return;
        }
        return;
    }

    if (event.kind == livekit::ParticipantEventKind::TrackUnavailable) {
        const QString trackSid = QString::fromStdString(event.track_key.publication_sid);
        if (!_roster.retireMedia(identity, trackSid, event)) return;
        emit remoteVideoTrackUnavailable(identity, trackSid);
        return;
    }

    if (event.kind == livekit::ParticipantEventKind::DataTrackUnpublished) {
        if (!participantStillCurrent()) return;
        const QString trackSid = QString::fromStdString(event.data_track_sid);
        if (!identity.isEmpty() && !trackSid.isEmpty()) {
            emit dataTrackUnpublished(identity, trackSid);
        }
        return;
    }

    if (!livekit::IsParticipantTicketActive(
            event.participant.ticket, key)) {
        return;
    }

    if (event.kind == livekit::ParticipantEventKind::DataTrackPublished) {
        if (!identity.isEmpty() && event.data_track) {
            emit dataTrackPublished(identity, event.data_track);
        }
        return;
    }

    if (event.kind == livekit::ParticipantEventKind::Upsert ||
        event.kind == livekit::ParticipantEventKind::ConnectionQuality ||
        event.kind == livekit::ParticipantEventKind::TrackMuted ||
        event.kind == livekit::ParticipantEventKind::TrackStreamState ||
        event.kind == livekit::ParticipantEventKind::TrackSubscriptionPermission ||
        event.kind == livekit::ParticipantEventKind::TrackSubscriptionError) {
        const auto existing = _roster.participants.find(identity);
        const bool replacing = existing != _roster.participants.end() &&
            existing->second.participantKey != key;
        const bool prevWasAgent = (existing != _roster.participants.end() && !replacing)
            ? existing->second.isAgent : false;
        const bool replacedWasAgent = replacing && existing->second.isAgent;
        const bool isNew = existing == _roster.participants.end() || replacing;
        if (replacing) {
            const auto oldKey = existing->second.participantKey;
            _roster.retireParticipant(identity, oldKey);
            _attachments.retirePeer(oldKey);
            updateParticipantListAndNotify();
            if (!valueStillCurrent() || owner->_roster.participants.find(identity) != owner->_roster.participants.end()) return;
            if (!replacedWasAgent) {
                emit participantLeft(identity);
                if (!valueStillCurrent() || owner->_roster.participants.find(identity) != owner->_roster.participants.end()) return;
            }
        }

        const auto info = _roster.applySnapshot(identity, event, *this);
        if (!info.isLocal && !isNew && (event.kind == livekit::ParticipantEventKind::Upsert || prevWasAgent != info.isAgent)) {
            const auto name = info.name.trimmed().isEmpty() ? identity : info.name.trimmed();
            for (auto& [_, entry] : _roster.audioTracks) {
                if (entry.mediaBindingKey.track.participant != key) continue;
                if (info.isAgent || entry.speakerName != name || prevWasAgent) {
                    entry.subscription.reset();
                    entry.speakerName = name;
                    if (!info.isAgent) _remoteAudio->bind(entry);
                }
            }
        }
        if (!info.isLocal)
            _attachments.restorePeer(key, event.participant.ticket);
        updateParticipantListAndNotify();
        if (!valueStillCurrent() || !participantStillCurrent()) return;

        if (info.isAgent) {
            if (!isNew && !prevWasAgent) {
                emit participantLeft(identity);
                if (!valueStillCurrent() || !participantStillCurrent()) return;
            }
        } else if ((isNew && !info.isLocal) || (!isNew && prevWasAgent)) {
            emit participantJoined(identity, info.name);
            if (!valueStillCurrent() || !participantStillCurrent()) return;
        }

        if (event.kind == livekit::ParticipantEventKind::ConnectionQuality) {
            emit participantConnectionQualityChanged(
                identity,
                static_cast<int>(info.connectionQuality),
                info.connectionQualityScore);
        } else if (event.kind == livekit::ParticipantEventKind::TrackMuted &&
                   (event.publication.kind == livekit::TrackKind::Video ||
                    (event.publication.kind == livekit::TrackKind::Audio &&
                     IsMicrophoneSource(event.publication.source)))) {
            emit remoteTrackMuted(
                identity,
                event.publication.kind == livekit::TrackKind::Video,
                event.publication.muted);
        } else if (event.kind == livekit::ParticipantEventKind::TrackStreamState) {
            emit participantTrackStreamStateChanged(
                identity,
                QString::fromStdString(event.track_key.publication_sid),
                event.publication.kind == livekit::TrackKind::Video,
                event.publication.stream_state !=
                    livekit::TrackPublication::StreamState::Active);
        } else if (event.kind == livekit::ParticipantEventKind::TrackSubscriptionPermission) {
            emit trackSubscriptionPermissionChanged(
                identity,
                QString::fromStdString(key.sid),
                QString::fromStdString(event.track_key.publication_sid),
                event.publication.subscription_allowed);
        } else if (event.kind == livekit::ParticipantEventKind::TrackSubscriptionError) {
            if (event.publication.subscription_error !=
                livekit::TrackPublication::SubscriptionError::None) {
                emit trackSubscriptionFailed(
                    identity,
                    QString::fromStdString(key.sid),
                    QString::fromStdString(event.track_key.publication_sid),
                    event.publication.subscription_error);
            }
        }
    }

    if (event.kind == livekit::ParticipantEventKind::TrackAvailable) {
        if (!participantStillCurrent()) return;
        const QString trackSid = QString::fromStdString(
            event.track_key.publication_sid);
        if (event.publication.kind == livekit::TrackKind::Audio) {
            if (!event.participant.is_local) {
                applyRemoteAudioOverridesForParticipant(identity);
            }
            const bool isMic = IsMicrophoneSource(event.publication.source);
            const bool isShareAudio = (event.publication.source == livekit::TrackSource::ScreenShareAudio);
            if (!event.participant.is_local && (isMic || isShareAudio)) {
                const auto pit = _roster.participants.find(identity);
                const bool isAgent = (pit != _roster.participants.end() && pit->second.isAgent);
                QString speakerName = identity;
                if (pit != _roster.participants.end() && !pit->second.name.trimmed().isEmpty()) {
                    speakerName = pit->second.name.trimmed();
                }
                auto &entry = _roster.audioTracks[trackSid];
                entry.subscription.reset();
                entry.speakerIdentity = identity;
                entry.speakerName = speakerName;
                entry.trackSid = trackSid;
                entry.mediaBindingKey = event.media_binding_key;
                entry.mediaBindingTicket = event.media_binding_ticket;
                entry.isScreenShareAudio = isShareAudio;
                entry.track = event.publication.track;
                if (!isAgent) _remoteAudio->bind(entry);
            }
            return;
        }
        if (event.publication.kind != livekit::TrackKind::Video) {
            return;
        }
        if (!_roster.installVideo(identity, trackSid, event)) return;
        emit remoteVideoTrackAvailable(identity, event.publication.track);
    }
}

} // namespace OpenMeeting
