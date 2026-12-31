// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "src/telemetry/ui_timing_measurement.h"

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonDocument>
#include <QtCore/QByteArray>
#include <QtCore/QMetaType>
#include <QtCore/QTimer>
#include <QtCore/QVariantMap>

#include <memory>
#include <cstdint>
#include <string>
#include <vector>
#include <deque>
#include <thread>
#include <atomic>
#include <chrono>
#include <mutex>
#include <set>

#include <asio.hpp>
#include "src/core/room.h"
#include "src/e2ee/meeting_encryption.h"
#include "src/core/data_stream.h"
#include "src/core/data_track.h"
#include "src/core/local_audio_track.h"
#include "src/core/local_video_track.h"
#include "src/core/detail/local_publication_requests.h"
#include "src/core/meeting_metadata.h"
#include "src/core/meeting_session_runtime.h"
#include "src/core/meeting_session_owner.h"
#include "src/core/session_shutdown_service.h"
#include "src/core/meeting_session_lifecycle.h"
#include "src/core/meeting_transcript_types.h"
#include "src/core/screen_share_session.h"
#include "src/core/whiteboard/whiteboard_document.h"
#include "src/core/danmaku/danmaku_runtime.h"
#include "src/core/poll/poll_protocol.h"
#include "src/plugin/video/video_effect_controller.h"
#include "src/rtc/video_frame.h"
#include "src/media/microphone_capture.h"
#include "src/media/camera_source_manager.h"
#include "src/net/http_types.h"
#include "src/net/session_manager.h"
#include "src/telemetry/stability_ledger.h"
#include "src/telemetry/top_bar_telemetry_summary.h"
#include "openmeeting_meeting.pb.h"

namespace livekit::danmaku {
class DanmakuSessionController;
class RoomDanmakuListener;
}
namespace livekit::poll {
class PollSessionController;
class RoomPollListener;
}
namespace cohavora::plugin {
class VideoEffectPipeline;
}

namespace OpenMeeting {

QVariantMap ProjectPipelineLatency(
    const livekit::telemetry::Snapshot &snapshot,
    std::chrono::steady_clock::time_point presentedAt);
QVariantMap ProjectTelemetrySnapshot(
    const livekit::telemetry::Snapshot &snapshot);
TopBarTelemetrySummary ProjectTopBarTelemetrySummary(
    const livekit::telemetry::Snapshot &snapshot) noexcept;
livekit::SignalOptions ProductionMeetingSignalOptions(
    bool allowInsecureTransport);
bool FrameTracePacketTrailerEnabledForNextSession() noexcept;
void SetFrameTracePacketTrailerEnabledForNextSession(bool enabled) noexcept;

enum class MeetingState {
    Idle,               // Idle / ready
    Validating,         // Phase 1: Authenticate with business backend (meeting ID, password, admission status)
    FetchingCredentials,// Phase 2: Exchange for LiveKit credentials (URL and Token)
    ConnectingRoom,     // Phase 3: Asynchronously connect to LiveKit room and perform WebRTC negotiation
    StartingLocalMedia, // LiveKit room connected; atomically publishing local audio and video
    InMeeting,          // Joined meeting; signaling channel and A/V ready
    Reconnecting,       // Reconnecting due to network fluctuations
    Leaving,            // Leaving or ending the meeting
    Failed              // Workflow error or join failure
};

struct StartupMediaPublishPlan {
    bool publishAudio = false;
    bool publishVideo = false;
    bool effectiveAudioMuted = true;
    bool effectiveVideoEnabled = false;
};

inline StartupMediaPublishPlan ResolveStartupMediaPublishPlan(
    const livekit::ParticipantPermission &permission,
    bool initialAudioMuted,
    bool initialVideoEnabled) noexcept {
    StartupMediaPublishPlan plan;
    plan.publishAudio = permission.AllowsTrackSource(livekit::TrackSource::Microphone);
    // A disabled camera needs no sender. An enabled but temporarily unavailable
    // device still uses the muted publication and existing recovery path.
    plan.publishVideo = initialVideoEnabled && permission.AllowsTrackSource(livekit::TrackSource::Camera);
    plan.effectiveAudioMuted = plan.publishAudio ? initialAudioMuted : true;
    plan.effectiveVideoEnabled = plan.publishVideo;
    return plan;
}

// Qt/business projection of the authoritative native RoomInfo snapshot.
// Keep protobuf types out of the UI layer.
struct MeetingRoomInfo {
    QString sid;
    QString name;
    QString metadata;
    uint32_t emptyTimeout = 0;
    uint32_t departureTimeout = 0;
    uint32_t maxParticipants = 0;
    int64_t creationTimeMs = 0;
    uint32_t numParticipants = 0;
    uint32_t numPublishers = 0;
    bool activeRecording = false;
};

// Real-time participant attribute entity
struct ParticipantInfo {
    QString identity;
    QString name;
    bool isLocal = false;
    bool isHost = false;
    bool isCoHost = false;
    bool isHandRaised = false;
    livekit::ParticipantKind kind = livekit::ParticipantKind::Standard;
    bool isEncrypted = false;
    bool isAgent = false;
    QString agentState;
    bool isAudioMuted = false;
    bool hasScreenShareAudio = false;
    bool isScreenShareAudioMuted = true;
    bool isScreenShareAudioStreamPaused = false;
    bool isVideoEnabled = false;
    bool hasPublishedScreenShare = false;
    bool hasPublishedCamera = false;
    bool isSpeaking = false;
    float audioLevel = 0.0f;
    bool isAudioStreamPaused = false;
    bool isVideoStreamPaused = false;
    livekit::ConnectionQuality connectionQuality = livekit::ConnectionQuality::Unknown;
    float connectionQualityScore = 0.0f;
    livekit::ParticipantPermission permissions;
    livekit::ParticipantKey participantKey;
    livekit::ParticipantTicket participantTicket;
    uint64_t lastEventSequence = 0;
};

struct RemoteVideoTrackPresentation {
    livekit::TrackKey key;
    livekit::TrackTicket ticket;
    livekit::MediaBindingKey mediaBindingKey;
    livekit::MediaBindingTicket mediaBindingTicket;
    std::shared_ptr<livekit::Track> track;
    // Publication state copied from the accepted native snapshot. Participant
    // aggregates cannot describe camera and screen-share views independently.
    bool muted = false;
    bool paused = false;
};

struct ParticipantPresentation {
    ParticipantInfo participant;
    uint64_t coordinatorSession = 0;
    std::vector<RemoteVideoTrackPresentation> videoTracks;
};

struct ScreenShareAudioOutputsSnapshot {
    uint64_t request_id = 0;
    uint64_t run_id = 0;
    uint64_t audio_epoch = 0;
    std::vector<livekit::SystemAudioOutput> outputs;
};

class MeetingCoordinator : public QObject {
    Q_OBJECT
public:
    static std::shared_ptr<MeetingCoordinator> create(QObject *parent = nullptr);
    explicit MeetingCoordinator(QObject *parent = nullptr);
    ~MeetingCoordinator() override;

    // Current state queries
    MeetingState state() const { return _state; }
    QString stateString() const;
    QString currentMeetingId() const { return _currentMeetingId; }
    QString currentDisplayName() const { return _currentDisplayName; }
    const MeetingDetail &meetingDetail() const { return _meetingDetail; }
    const MeetingRoomInfo &roomInfo() const { return _roomInfo; }
    bool isHost() const;
    bool isCoHost() const;
    bool isHostOrCoHost() const { return isHost() || isCoHost(); }
    bool canModerateParticipant(const QString &targetUserId) const;
    bool canPublishLocalTrackSource(livekit::TrackSource source) const;
    bool isLocalHandRaised() const { return _localHandRaised; }
    bool hasSipParticipants() const;
    static InitialMediaState resolveInitialMediaState(
        const std::string &metadata,
        const MediaPreferences &preferences);

    // Core meeting join workflow
    void joinMeetingAsync(const QString &meetingId,
                          const QString &password,
                          const QString &displayName,
                          const MediaPreferences &prefs,
                          livekit::MeetingEncryptionRequest encryption = {});

    void createAndJoinQuickMeetingAsync(const QString &title,
                                       int durationSeconds,
                                       const MediaPreferences &prefs,
                          livekit::MeetingEncryptionRequest encryption = {});

    // Direct/offline join mode (for testing or explicit LiveKit gateway credentials)
    void connectDirectlyAsync(const QString &url,
                             const QString &token,
                             const QString &meetingId,
                             const QString &displayName,
                             const MediaPreferences &prefs,
                          livekit::MeetingEncryptionRequest encryption = {});

    // A successful result means installation, not verified media decryption.
    void recoverEncryptionKey(std::shared_ptr<livekit::MeetingSecretHandle> secret);
    bool canRecoverEncryptionKey() const;
    void refreshEncryptionMediaStatus();
    bool requiresEncryption() const { return _admissionEncryption.mode == livekit::MeetingEncryptionMode::Required; }

    // Local cleanup starts immediately. End results may outlive this owner;
    // the optional callback must not capture the meeting window.
    void leaveMeetingAsync(bool endMeetingForAll = false, ResultCallback<bool> endResult = {});
    void observePageTiming(std::shared_ptr<livekit::diagnostic::UiTimingMeasurement> sample) { _pageTiming = std::move(sample); }
    auto pageTiming() const { return _pageTiming; }
    auto joinTiming() const { return _joinTiming; }
    void observeJoinTiming(std::shared_ptr<livekit::diagnostic::UiTimingMeasurement> sample) { _joinTiming = std::move(sample); }
    std::shared_ptr<livekit::diagnostic::UiTimingMeasurement> beginLeaveTiming();


    // Local media control
    void setLocalAudioMuted(bool muted);
    void setLocalVideoEnabled(bool enabled);
    void setLocalAudioAvailable(bool available);
    void setLocalVideoAvailable(bool available);
    void localCameraReconfigured(const std::shared_ptr<livekit::VideoSource>& source);
    bool isLocalAudioMuted() const { return _audioMuted; }
    bool isLocalVideoEnabled() const { return _videoEnabled; }
    [[nodiscard]] std::optional<uint64_t> pendingLocalVideoIntent() const {
        if (!_requestedVideoEnabled || !_localVideoAvailable || (_localVideoTrack && !_cameraGeometryDirty) ||
            !_localPublicationRequests.pending(livekit::TrackSource::Camera)) return {};
        return _requestedVideoMuteRevision;
    }
    float localAudioLevel() const { return _localAudioLevel; }

    // Receiver-only remote audio playback gain (0.0..2.0) and global playout mute
    void setRemoteParticipantVolume(const QString &identity, float gain);
    float remoteParticipantVolume(const QString &identity) const;
    void setRemoteParticipantPlayoutMuted(const QString &identity, bool muted);
    bool isRemoteParticipantPlayoutMuted(const QString &identity) const;
    void setRemoteAudioOutputMuted(bool muted);
    bool isRemoteAudioOutputMuted() const noexcept {
        return _remoteAudio->outputMuted.value_or(false);
    }
    bool hasRoomLocalTranscription() const { return _roomHasLocalTranscription; }
    const QVector<MeetingTranscriptItem> &recentTranscripts() const { return _recentTranscripts; }
    QString localAudioTrackSid() const {
        return _localAudioTrack ? QString::fromStdString(_localAudioTrack->sid()) : QString();
    }
    void setIgnoredTranscriptionSenderIdentity(const QString &senderIdentity);
    void ingestLocalTranscriptItem(const MeetingTranscriptItem &item);

    using RemoteAudioFrameCallback = std::function<void(
        const QString &speakerIdentity,
        const QString &speakerName,
        const QString &trackSid,
        const livekit::AudioFrame &frame)>;
    using RemoteAudioObserverId = uint64_t;
    RemoteAudioObserverId addRemoteAudioFrameObserver(
        RemoteAudioFrameCallback callback,
        bool includeScreenShareAudio = false);
    void removeRemoteAudioFrameObserver(RemoteAudioObserverId observerId);
    bool isMeetingReady() const {
        const auto& lifecycle = _sessionLifecycle.snapshot();
        return _sessionRuntime && _sessionRunning && _state == MeetingState::InMeeting &&
            lifecycle.session_generation == _nextSessionGeneration && lifecycle.operational_ready;
    }
    cohavora::session::SessionLifecycleSnapshot sessionLifecycleSnapshot() const {
        return _sessionLifecycle.snapshot();
    }
    static livekit::remote_control::Capabilities remoteControlCapabilities();
    static bool remoteControlAvailable() { return remoteControlCapabilities().canControl(); }
    bool canStartScreenShare() const {
        return isMeetingReady() &&
            livekit::DesktopCaptureSupported() &&
            canPublishLocalTrackSource(livekit::TrackSource::ScreenShareVideo);
    }
    bool canPublishMicrophone() const;
    bool canPublishCamera() const;
    void requestScreenShareSources();
    void startScreenShare(livekit::DesktopSource source, std::optional<int> fps = std::nullopt);
    void startScreenShare(livekit::DesktopSource source, livekit::ScreenShareQuality quality,
                          livekit::ScreenShareAudioOptions audio = {});
    void setScreenShareQuality(livekit::ScreenShareQuality quality);
    Q_INVOKABLE void setScreenSharePaused(bool paused);
    void switchScreenShare(uint64_t expectedRun, livekit::DesktopSource source,
                           livekit::ScreenShareQuality quality = {},
                           livekit::ScreenShareAudioOptions audio = {});
    void startScreenShareAudio(livekit::ScreenShareAudioOptions audio, uint64_t expectedRun,
                              std::optional<uint64_t> expectedAudioEpoch = std::nullopt);
    void setScreenShareAudioMuted(bool muted, uint64_t expectedRun = 0,
                                 std::optional<uint64_t> expectedAudioEpoch = std::nullopt);
    void stopScreenShareAudio(uint64_t expectedRun = 0,
                             std::optional<uint64_t> expectedAudioEpoch = std::nullopt);
    uint64_t requestScreenShareAudioOutputs(uint64_t expectedRun, uint64_t expectedAudioEpoch);
    void stopScreenShare();
    static livekit::SystemAudioCapabilities systemAudioCapabilities() {
#if defined(WEBRTC_LINUX) || defined(WEBRTC_WIN)
        return livekit::QuerySystemAudioCapabilities();
#else
        return {};
#endif
    }
    static bool systemAudioSharingAvailable() {
        return systemAudioCapabilities().available;
    }
    static bool systemAudioSupportsOutputSelection() {
        return systemAudioCapabilities().supports_output_selection;
    }
    const std::vector<livekit::SystemAudioOutput>& screenShareAudioOutputs() const {
        return _screenShare.outputs;
    }
    livekit::ScreenShareSnapshot screenShareSnapshot() const { return _screenShare.snapshot; }
    bool sendShareAnnotation(const livekit::TrackKey &source, const livekit::TrackTicket &ticket,
                             const QByteArray &packet);
    livekit::ScreenShareQualityConstraint evaluateScreenShareCodecCeiling(int fps) const;
    livekit::ScreenShareQualityConstraint evaluateActiveScreenShareCodecCeiling(int fps) const;
    void requestRemoteControl(const QString& identity, const QString& trackSid,
        std::shared_ptr<livekit::remote_control::Lease> frontendLease);
    void respondRemoteControl(const QString& requestId, bool allow);
    void activateRemoteControl(std::string grant);
    void sendRemoteControlInput(livekit::remote_control::Input input, std::string grant, uint64_t inputEpoch);
    void pauseRemoteControl(bool paused, std::string grant);
    void stopRemoteControl();
    bool canSendNonCriticalRemoteInput() const;

    // Monotonic message sequence & local display order generators
    int64_t nextSequenceNumber();
    uint64_t nextChatDisplayOrder();
    QString chatAccountScopeKey() const;

    // In-room signaling channel transmission (DataChannel)
    void sendNotifyData(const openmeeting::meeting::NotifyMeetingData &data, bool reliable = true);
    void sendChatMessage(
        const QString &content,
        const QString &messageId = QString(),
        int64_t seq = 0,
        const QString &recipientIdentity = QString());
    void sendChatMediaMessage(
        const QString &messageId,
        const QString &mediaType,
        const QString &fileName,
        const QByteArray &data,
        int64_t seq = 0,
        const QString &recipientIdentity = QString());
    void sendChatMediaMessage(const QString &mediaType, const QString &fileName, const QByteArray &data) {
        sendChatMediaMessage(QString(), mediaType, fileName, data, 0, QString());
    }
    bool cancelChatMediaMessage(const QString &messageId);
    void cancelChatMediaReceiving(const QString &uiTransferId);
    bool recallChatMessage(const QString &messageId, const QString &recipientIdentity = QString(),
                           const QString &localAttachmentId = QString());
    void requestParticipantMute(const QString &targetUserId, bool isVideo, bool mute);
    void requestParticipantCamera(const QString &targetUserId, bool enable);
    void requestParticipantMicrophone(const QString &targetUserId, bool enable);
    void muteAllParticipants(bool muteMic, bool allowSelfUnmute = true);
    void setLocalHandRaised(bool raised);
    void toggleLocalHandRaised() { setLocalHandRaised(!_localHandRaised); }
    void lowerParticipantHand(const QString &targetUserId);
    void lowerAllHands();
    livekit::Room::PublishDtmfStatus sendSipDtmf(
        uint32_t code,
        const QString &digit,
        const QStringList &destinationIdentities = {});
    void transferHost(const QString &newHostUserId);
    void kickParticipant(const QString &targetUserId, const QString &reason);

    // Participant list accessors
    std::vector<ParticipantInfo> participants() const;
    std::optional<ParticipantInfo> participantInfo(const QString &identity) const;
    std::vector<ParticipantPresentation> participantPresentations() const;
    std::optional<ParticipantPresentation> participantPresentation(const QString &identity) const;
    uint64_t nativeRoomGeneration() const { return _roster.nativeRoomGeneration; }
    uint64_t remoteVideoTracksRevision() const { return _roster.videoTracksRevision; }
    bool isParticipantPresentationCurrent(const ParticipantPresentation &presentation,
        const RemoteVideoTrackPresentation *track = nullptr) const;
    void submitViewportIntent(livekit::ViewportIntent intent);
    void reportVideoRenderSelection(
        livekit::VideoRenderSelectionObservation observation);

    // Underlying LiveKit room and media source accessors
    std::shared_ptr<livekit::Room> room() const { return _room; }
    std::shared_ptr<livekit::AudioSource> localAudioSource() const { return _localAudioSource; }
    std::shared_ptr<livekit::VideoSource> localVideoSource() const { return _localVideoSource; }
    std::weak_ptr<livekit::telemetry::SessionTelemetry> sessionTelemetry() const {
        return _sessionRuntime
            ? std::weak_ptr<livekit::telemetry::SessionTelemetry>(
                _sessionRuntime->telemetry())
            : std::weak_ptr<livekit::telemetry::SessionTelemetry>{};
    }
    livekit::diagnostic::Context diagnosticContext() const;

    // Whiteboard commands are proposals. Only the session-strand authority
    // runtime can turn them into ordered commits.
    void activateWhiteboard();
    bool whiteboardHasContent() const { return _whiteboardHasContent; }
    void submitWhiteboardCommand(const livekit::whiteboard::Command &command);
    void submitWhiteboardImage(const QByteArray &png,
                               const QString &assetId,
                               int width,
                               int height,
                               const QString &pageId,
                               bool replaceCurrent);
    void setWhiteboardLocked(bool locked);
    void setWhiteboardWritersOpen(bool open);

    // Domain A: Media Effects, Plugins & Audio Denoise
    std::shared_ptr<cohavora::plugin::VideoEffectController> videoEffectController() const {
        return _videoEffectController;
    }
    std::shared_ptr<cohavora::plugin::VideoEffectPipeline> videoEffectPipeline() const {
        return _videoEffectPipeline;
    }
    bool setVideoEffectConfigJson(const QString &json, QString *outError = nullptr);
    QString videoEffectConfigJson() const;
    QString videoEffectDiagnosticsJson() const;
    QString listMediaPluginsJson() const;
    QString getMediaPluginSchemaJson(const QString &pluginId, QString *outError = nullptr) const;
    bool setMediaPluginActive(const QString &pluginId, bool active, QString *outError = nullptr);
    bool importChvpack(const QString &path, QString *outPackId = nullptr, QString *outError = nullptr);
    void applyAudioDenoiseMode(livekit::NoiseSuppressionMode mode, const QString &pluginId = {});
    QString audioSourceDiagnosticsSummary() const;

    // Domain C: Danmaku & Poll Session Controls
    void updateDanmakuViewport(const cohavora::danmaku::DanmakuViewport &viewport);
    void sendDanmaku(const cohavora::danmaku::DanmakuSendInput &input);
    void setDanmakuPolicy(bool enabled, bool hostOnly);
    void setDanmakuLocalVisible(bool visible);
    bool danmakuPolicyEnabled() const { return _collaboration.policyEnabled; }
    bool danmakuHostOnly() const { return _collaboration.hostOnly; }

    void createPoll(const QString &createSpecJson);
    void castPollVote(const QString &pollId, const std::vector<std::int32_t> &optionIndices);
    void managePoll(const QString &pollId, cohavora::poll::PollManageAction action);
    void requestPollDetail(const QString &pollId, std::uint32_t offset, quint64 requestId);
    void exportPollSnapshot(
        const QString &pollId,
        cohavora::poll::PollExportFormat format,
        std::function<void(std::optional<QString>)> onDone);
    QString latestPollStateJson() const { return _collaboration.pollState; }
    quint64 latestPollStateRevision() const { return _collaboration.pollRevision; }

    // Modern DataStream writer factory methods
    std::shared_ptr<livekit::TextStreamWriter> createTextStreamWriter(
        const QString &topic = QString(),
        const std::map<std::string, std::string> &attributes = {},
        const QString &streamId = QString(),
        std::optional<size_t> totalSize = std::nullopt,
        const QString &replyToId = QString(),
        const std::vector<std::string> &destinationIdentities = {});

    std::shared_ptr<livekit::ByteStreamWriter> createByteStreamWriter(
        const QString &name,
        const QString &topic = QString(),
        const std::map<std::string, std::string> &attributes = {},
        const QString &streamId = QString(),
        std::optional<size_t> totalSize = std::nullopt,
        const QString &mimeType = "application/octet-stream",
        const std::vector<std::string> &destinationIdentities = {});

    QVariantMap currentTelemetrySnapshotProjection() const;

signals:
    // Direct UI listeners revoke/move capture resources before native teardown.
    void sessionStopping();
    void sessionShutdownFinished();
    void sessionShutdownSlow();
    // State transitions and global notifications
    void stateChanged(MeetingState newState, const QString &detail);
    void encryptionKeyRecoveryFinished(bool installed);
    void encryptionMediaStatusChanged(const livekit::MediaEncryptionStatus& status);
    void participantEncryptionStatusChanged(const QString &identity, bool isEncrypted);
    void e2eeStateChanged(const QString &participantIdentity, const QString &trackSid, livekit::EncryptionState state);
    void errorOccurred(const QString &title, const QString &message);
    // Once per session, when both startup and transport are ready.
    void meetingJoinedSuccessfully(const QString &meetingId);
    // Terminal Room disconnect has revoked the session. Presentation may close
    // while the shutdown service retains and drains the native owners.
    void meetingDisconnected(livekit::RoomDisconnectReason reason);
    void meetingLeft();
    // Disconnected proactively by the LiveKit server (e.g., duplicate entry with the same identity into the same room).
    // The UI consumes only client enums without depending on protobuf protocol details.
    void meetingKickOff(livekit::RoomDisconnectReason reason);

    // Room metadata and settings
    void meetingDetailUpdated(const MeetingDetail &detail);
    void roomInfoUpdated(const MeetingRoomInfo &info);
    void roomMoved(const MeetingRoomInfo &info);
    void roomSidChanged(const QString &roomSid);
    void roomTokenRefreshed();

    // Participant and media track events
    void participantJoined(const QString &identity, const QString &name);
    void participantLeft(const QString &identity);
    void participantDisconnected(const QString &identity, livekit::RoomDisconnectReason reason);
    void participantsUpdated(const std::vector<ParticipantInfo> &participants);
    // Control-plane events: the render session holds the Track subscription itself; the Coordinator
    // neither stores nor converts per-frame video data.
    void remoteVideoTrackAvailable(const QString &identity, std::shared_ptr<livekit::Track> track);
    void remoteVideoTrackUnavailable(const QString &identity, const QString &trackSid);
    void remoteTrackMuted(const QString &identity, bool isVideo, bool muted);
    void participantConnectionQualityChanged(const QString &identity, int quality, float score);
    void participantTrackStreamStateChanged(const QString &identity, const QString &trackSid,
                                            bool isVideo, bool paused);
    void participantPermissionsChanged(const QString &identity,
                                       const livekit::ParticipantPermission &permission);
    void trackSubscriptionPermissionChanged(const QString &participantIdentity,
                                            const QString &participantSid,
                                            const QString &trackSid,
                                            bool allowed);
    void trackSubscriptionFailed(const QString &participantIdentity,
                                 const QString &participantSid,
                                 const QString &trackSid,
                                 livekit::TrackPublication::SubscriptionError error);
    void activeSpeakersChanged(const std::vector<livekit::ActiveSpeakerInfo> &speakers);
    void videoDemandPlanAccepted(livekit::VideoDemandPlan plan);

    // Local media state changes (synchronized with UI bottom bar and video tile)
    void localTrackPublished(const QString &trackSid, const QString &trackName, bool isVideo);
    void localAudioMuteChanged(bool muted);
    void localVideoEnableChanged(bool enabled);
    void localVideoPublicationFailed(quint64 sessionGeneration, quint64 intentRevision);
    void screenShareSourcesReady(const std::vector<livekit::DesktopSource> &sources);
    void screenShareAudioOutputsReady(OpenMeeting::ScreenShareAudioOutputsSnapshot snapshot);
    void screenShareChanged(livekit::ScreenShareSnapshot snapshot);
    void shareAnnotationReceived(const QString &sender, const QByteArray &packet);
    void screenShareAvailabilityChanged(bool available);
    void remoteControlChanged(livekit::remote_control::Projection projection);
    void topBarTelemetryChanged(const OpenMeeting::TopBarTelemetrySummary &summary);
    void telemetrySnapshotChanged(const QVariantMap &snapshot);

    // Business signaling events (unpacked from DataChannel NotifyMeetingData)
    void kickedOff(const QString &reason, int reasonCode);
    void remoteMuteRequested(bool isVideo, bool mute, const QString &operatorId);
    void hostRoleChanged(const QString &newHostUserId, const QString &operatorName);
    void localHandRaisedChanged(bool raised);
    void participantHandRaisedChanged(const QString &identity, bool raised);
    void sipDtmfReceived(const QString &participantIdentity, quint32 code, const QString &digit);
    void chatMessageReceived(const QString &senderIdentity, const QString &senderName, const QString &message, int64_t seq = 0);
    void chatTextEnvelopeReceived(const QString &messageId, const QString &senderIdentity, const QString &senderName,
                                  const QString &message, int64_t seq, bool isPrivate, const QString &recipientIdentity);
    void chatMessageRecalled(const QString &messageId, const QString &senderIdentity, const QString &senderName,
                             bool isPrivate, const QString &recipientIdentity);
    void chatMediaMessageReceived(const QString &senderIdentity, const QString &senderName,
                                  const QString &mediaType, const QString &fileName, const QByteArray &data);
    void chatMessageSendProgress(const QString &messageId, int progress);
    void chatMessageSendSuccess(const QString &messageId);
    void chatMessageSendFailed(const QString &messageId, const QString &error);

    // Receiver-side real-time chunked multimedia transfer events
    void chatMediaReceivingStarted(const QString &transferId, const QString &senderIdentity, const QString &senderName,
                                   const QString &mediaType, const QString &fileName, qint64 totalSize, int64_t seq = 0,
                                   bool isPrivate = false, const QString &recipientIdentity = QString());
    void chatMediaReceivingProgress(const QString &transferId, int progress);
    void chatMediaReceivingCompleted(const QString &transferId, const QString &senderIdentity, const QString &senderName,
                                     const QString &mediaType, const QString &fileName, const QByteArray &data);
    void chatMediaReceivingFailed(const QString &transferId, const QString &reason);

    // Modern DataStream receive signals
    void textStreamReceived(std::shared_ptr<livekit::TextStreamReader> reader, const QString &senderIdentity);
    void byteStreamReceived(std::shared_ptr<livekit::ByteStreamReader> reader, const QString &senderIdentity);
    void dataTrackPublished(const QString &participantIdentity, std::shared_ptr<livekit::RemoteDataTrack> track);
    void dataTrackUnpublished(const QString &participantIdentity, const QString &trackSid);
    void transcriptionReceived(const OpenMeeting::MeetingTranscriptItem &item);
    void localAudioLevelChanged(float level);

    // Immutable UI projection. Snapshot bytes are parsed into a value-only
    // Document on the Qt thread; no runtime or Room lifetime crosses this signal.
    void whiteboardContentChanged(bool hasContent);
    void whiteboardCommandRejected(const QString &commandId);
    void whiteboardProjectionChanged(const QByteArray &snapshot,
                                     quint64 sequence,
                                     int collaborationState,
                                     const QString &authorityIdentity,
                                     const QString &localActor,
                                     bool locked,
                                     bool writersOpen,
                                     bool canEdit,
                                     bool canAdmin,
                                     const QVariantMap &assets,
                                     const QString &status);

    // Domain A & Domain C signals
    void videoEffectConfigChanged(const QString &configJson);
    void mediaPluginCatalogChanged();
    void danmakuItemLaunched(const cohavora::danmaku::DanmakuLaunchedItem &item);
    void danmakuPolicyChanged(bool enabled, bool hostOnly);
    void danmakuSendFeedback(int status, int retryAfterMs);
    void danmakuSentToChat(const QString &messageId, const QString &text);
    void pollStateJsonChanged(const QString &stateJson, quint64 revision);
    void pollAuthorityChanged(const QString &hostIdentity, bool localIsAuthority);
    void pollActionResult(bool ok, const QString &errorCode, const QString &pollId);
    void pollDetailResult(quint64 requestId, bool ok, const QString &pollId,
                          const QString &detailJson, const QString &errorCode);

private:
    struct AdmissionBackend {
        std::function<void(const QString &, const QString &, ResultCallback<bool>)> joinMeeting;
        std::function<void(const QString &, ResultCallback<LiveKitAuthInfo>)> getMeetingToken;
        std::function<void(const QString &, int, ResultCallback<LiveKitAuthInfo>)> createImmediateMeeting;
        std::function<void(const QString &, ResultCallback<bool>)> leaveMeeting;
        std::function<void(const QString &, ResultCallback<bool>)> endMeeting;
        std::function<void(const QString &, const QString &, ResultCallback<bool>, HttpRequestContext)> joinMeetingWithContext;
        std::function<void(const QString &, ResultCallback<LiveKitAuthInfo>, HttpRequestContext)> getMeetingTokenWithContext;
        std::function<void(const QString &, int, ResultCallback<LiveKitAuthInfo>, HttpRequestContext)> createImmediateMeetingWithContext;
        std::function<void(const QString &, ResultCallback<bool>, HttpRequestContext)> leaveMeetingWithContext;
        std::function<void(const QString &, ResultCallback<bool>, HttpRequestContext)> endMeetingWithContext;
        std::function<void(const QString &, const QString &, ResultCallback<bool>, HttpRequestContext)> setMeetingHost;
        std::function<void(const QString &, const QString &, ResultCallback<LiveKitAuthInfo>, HttpRequestContext)> joinMeetingForCredentialsWithContext;
    };
    using RoomStartHook = std::function<void(const QString &, const QString &)>;
    enum class AdmissionStage {
        None,
        Joining,
        FetchingToken,
        Creating,
        ReadyToStart,
        Starting,
        Consumed,
    };

    static AdmissionBackend makeDefaultAdmissionBackend(SessionManager &sessionManager);
    MeetingCoordinator(SessionManager &sessionManager,
                       AdmissionBackend admissionBackend,
                       QObject *parent);
    uint64_t prepareAdmission(AdmissionStage stage,
                              const MediaPreferences &prefs,
                              livekit::MeetingEncryptionRequest &encryption);
    uint64_t beginAdmission(AdmissionStage stage);
    uint64_t invalidateAdmission();
    void notifyBackendLeaveBestEffort(const QString &meetingId,
                                      const HttpRequestContext &context,
                                      uint64_t sessionGeneration);
    void finishLeavingMeeting(bool endedForAll);
    void applyMeetingHost(const QString &userId, const QString &operatorName);
    void applyMeetingCoHostChangeOnUiThread(const QString &userId, bool assigned);
    bool authorizeInboundModerationOnUiThread(
        bool originIsServer,
        const QString &senderIdentity,
        const QString &claimedOperatorId,
        const QString &targetIdentity,
        int actionKind) const;
    void failEncryptionAdmission(const QString &detail);
    void attachAdmissionTelemetry(
        const std::shared_ptr<livekit::telemetry::SessionTelemetry> &telemetry);
    void finishAdmissionTelemetry(
        uint64_t admissionGeneration,
        livekit::telemetry::OperationOutcome outcome);
    void finishStartupTelemetry(livekit::telemetry::OperationOutcome outcome);
    void applyContinuousStatsSamplingPreference(bool enabled);
    void finishActiveStabilitySession();
    HttpRequestContext admissionHttpContext() const;
    void publishDetachedAdmissionTelemetry(
        livekit::telemetry::OperationOutcome outcome,
        std::chrono::steady_clock::time_point finishedAt);
    bool canBeginAdmission() const;
    bool isAdmissionCurrent(uint64_t generation, AdmissionStage stage) const;
    void setState(MeetingState s, const QString &detail = QString());
    void startRoomSession(const QString &url, const QString &token, uint64_t admissionGeneration);
    void stopRoomSession(std::function<void()> completion = {});
    void beginRoomSession(const QString &url, const QString &token, uint64_t admissionGeneration);
    bool startupListenOnly() const {
        const auto& lifecycle = _sessionLifecycle.snapshot();
        return lifecycle.startup_committed && lifecycle.listen_only;
    }
    void finishLocalPublicationOnUiThread(
        uint64_t generation, livekit::TrackSource source, uint64_t requestId,
        const std::shared_ptr<livekit::Track>& published);
    void publishLocalTrackMute(const std::shared_ptr<livekit::Track> &track, bool muted);
    bool publishLocalTrackOnDemand(livekit::TrackSource source,
        std::shared_ptr<livekit::LocalVideoTrack> reuseCamera = {});
    bool cameraGeometryChanged() const;
    bool cameraUnpublishPending() const;
    void unpublishCameraForResize();
    void finishCameraUnpublish(uint64_t generation, uint64_t requestId,
        const std::shared_ptr<livekit::LocalVideoTrack>& camera, bool removed,
        std::weak_ptr<livekit::TrackPublication> uncertain = {});
    void retireLocalTrackOnUiThread(livekit::TrackSource source);
    void applyLocalAudioState();
    void applyLocalVideoState(bool publicationFailed = false);
    bool isLocalTrackCurrentlyPublished(const std::shared_ptr<livekit::Track> &track) const;
    void reconcileLocalPublishedTracksOnUiThread();
    void presentConnectedRoomOnUiThread(uint64_t sessionGeneration);
    void completeRoomStartupOnUiThread(uint64_t sessionGeneration,
                                       std::shared_ptr<livekit::LocalAudioTrack> audioTrack,
                                       std::shared_ptr<livekit::LocalVideoTrack> videoTrack,
                                       bool requestedAudioMuted,
                                       bool requestedVideoEnabled,
                                       const StartupMediaPublishPlan& plan);
    void completeRoomStartupDegradedOnUiThread(uint64_t sessionGeneration,
                                               const QString &title,
                                               const QString &detail);
    bool tryCommitOperationalStateOnUiThread(uint64_t sessionGeneration,
                                             const QString &detail);
    void failRoomStartupOnUiThread(uint64_t sessionGeneration,
                                   const QString &title,
                                   const QString &detail);
    void parseRoomMetadata(const std::string &metadata);
    void handleDuplicateIdentityKickOff(const QString &detail);
    void handleSessionInvalidated(SessionInvalidationReason reason);
    bool applyAccountNotificationOnUiThread(uint64_t sessionGeneration, quint64 authGeneration,
                                           const QString &localUserId,
                                           const livekit::ParticipantEvent &event);
    void enqueueDataReceived(const std::shared_ptr<MeetingSessionRuntime> &session,
                             const std::vector<uint8_t> &data,
                             const livekit::SenderContext &sender);
    static void handleDataReceivedOnSessionStrand(
                                           const std::shared_ptr<QtCallbackGate<MeetingCoordinator>> &gate,
                                           const std::shared_ptr<MeetingSessionRuntime> &session,
                                           const std::vector<uint8_t> &data,
                                           const livekit::SenderContext &sender);
    void configureWhiteboardRuntimeOnUiThread();
    void configureDanmakuAndPollOnUiThread();
    template <typename Enqueue>
    void submitPollAction(const QString &pollId, Enqueue &&enqueue);
    void ensureVideoEffectPipelineAttached();
    void configureRemoteControlRuntimeOnUiThread();
    static void tickRemoteControl(const std::shared_ptr<MeetingSessionRuntime>& session);
    static void enqueueRemoteControlData(const std::shared_ptr<MeetingSessionRuntime>& session,
        const std::vector<uint8_t>& data, const livekit::SenderContext& sender);
    std::weak_ptr<livekit::remote_control::InputBackend> _remoteInput;
    void projectWhiteboardOnUiThread(uint64_t sessionGeneration,
                                     QByteArray snapshot,
                                     quint64 sequence,
                                     int collaborationState,
                                     QString authorityIdentity,
                                     QString localActor,
                                     bool locked,
                                     bool writersOpen,
                                     bool canEdit,
                                     bool canAdmin,
                                     QVariantMap assets,
                                     QString status,
                                     bool hasContent,
                                     QString rejectedCommandId = {});
    void applyParticipantEventOnUiThread(uint64_t coordinatorGeneration,
                                         const livekit::ParticipantEvent &event);
    // Queued Qt callbacks use this immutable token instead of retaining a
    // MeetingSessionRuntime. The runtime owns an ASIO strand, so allowing it
    // to outlive its io_context through a delayed Qt event is unsafe.
    bool isCurrentSessionGenerationOnUiThread(uint64_t sessionGeneration) const;
    void applyScreenShareSnapshotOnUiThread(uint64_t generation, livekit::ScreenShareSnapshot snapshot);
    bool isSenderContextCurrentOnUiThread(const livekit::SenderContext &sender) const;
    static void applyRemoteMediaDemandOnStrand(
        const std::shared_ptr<QtCallbackGate<MeetingCoordinator>> &gate,
        const std::shared_ptr<MeetingSessionRuntime> &session,
        const std::weak_ptr<livekit::Room> &room);
    void replayLatestViewportIntentForCurrentSession();
    void projectAcceptedVideoDemandOnUiThread(
        uint64_t sessionGeneration,
        livekit::VideoDemandPlan plan,
        const livekit::ControlApplyResult &result);

    class CoordinatorRoomListener;
    class ParticipantDataDelivery;
    friend class CoordinatorRoomListener;
    friend class MeetingCoordinatorInspectionAccess;
    std::shared_ptr<livekit::RoomListener> participantEventListenerForInspection(
        const std::shared_ptr<MeetingSessionRuntime> &session, bool retainForOwnedSession = false);

    SessionManager &_sessionManager;
    AdmissionBackend _admissionBackend;
    RoomStartHook _roomStartHook;
    std::function<void(livekit::Room &)> _roomCreatedHookForInspection;
    void cancelEncryptionRecovery();
    std::shared_ptr<livekit::MeetingSecretHandle> _pendingEncryptionRecovery;
    uint64_t _encryptionRecoveryOperation = 0;
    uint64_t _nextEncryptionStatusRequest = 0;
    uint64_t _pendingEncryptionStatusRequest = 0;
    livekit::MeetingEncryptionRequest _admissionEncryption;
    uint64_t _admissionGeneration = 0;
    AdmissionStage _admissionStage = AdmissionStage::None;
    struct AdmissionTelemetryRecord {
        uint64_t generation = 0;
        // Reserve the native identity before admission diagnostics are emitted.
        // generation above remains the independent UI cancellation token.
        uint64_t sessionGeneration = 0;
        std::chrono::steady_clock::time_point startedAt{};
        std::string operationId;
        QString diagnosticOperationId;
        QString anonymousSessionId;
        std::weak_ptr<livekit::telemetry::SessionTelemetry> telemetry;
        std::shared_ptr<livekit::telemetry::StabilityLedger> stabilityLedger;
        std::string stabilitySessionId;
        bool terminal = true;
    };
    AdmissionTelemetryRecord _admissionTelemetry;
    uint64_t _detachedTelemetryRevision = 0;
    livekit::telemetry::SessionTelemetry::SnapshotPtr _latestTelemetrySnapshot;
    QVariantMap _detachedPreRoomTelemetryProjection;
    std::string _startupTelemetryOperationId;
    std::weak_ptr<livekit::telemetry::SessionTelemetry> _startupTelemetry;
    std::shared_ptr<livekit::telemetry::StabilityLedger> _activeStabilityLedger;
    std::string _activeStabilitySessionId;

    MeetingState _state = MeetingState::Idle;
    QString _currentMeetingId;
    QString _currentPassword;
    QString _currentDisplayName;
    MediaPreferences _mediaPrefs;
    MeetingDetail _meetingDetail;
    MeetingRoomInfo _roomInfo;
    // First authoritative business room for this session. Room updates may
    // otherwise overwrite it with an empty room recreated by a stale token.
    QString _businessRoomSid;

    bool _audioMuted = false;
    bool _videoEnabled = true;
    bool _requestedAudioMuted = false;
    bool _requestedVideoEnabled = true;
    bool _localHandRaised = false;
    bool _localAudioAvailable = true;
    bool _localVideoAvailable = true;
    struct ScreenShareUiState {
        livekit::ScreenShareSnapshot snapshot;
        std::vector<livekit::SystemAudioOutput> outputs;
        uint64_t sourceRequest = 0;
        uint64_t audioRequest = 0;
        uint64_t snapshotRevision = 0;
        QTimer *maintenanceTimer = nullptr; // Parent-owned, reused across meetings.

        void cancelDiscovery() {
            ++sourceRequest;
            ++audioRequest;
            outputs.clear();
        }

        void retire() {
            cancelDiscovery();
            ++snapshotRevision;
            snapshot = {};
            if (maintenanceTimer) maintenanceTimer->stop();
        }
    } _screenShare;
    // After the global account session is invalidated, ignore in-flight HTTP join callbacks to prevent
    // an already closed meeting window from recreating the Room or republishing media.
    bool _sessionInvalidated = false;
    bool _hostTransferPending = false;
    bool _endMeetingPending = false;
    bool _isDirectLiveKitConnection = false;
    uint64_t _meetingHostRevision = 0;

    struct RemoteAudioTrackEntry {
        QString speakerIdentity;
        QString speakerName;
        QString trackSid;
        bool isScreenShareAudio = false;
        livekit::MediaBindingKey mediaBindingKey;
        livekit::MediaBindingTicket mediaBindingTicket;
        std::shared_ptr<livekit::Track> track;
        // The entry is the sole strong owner. A callback copied by Track must
        // lose delivery rights immediately when this binding is retired.
        std::shared_ptr<livekit::Track::AudioFrameSubscription> subscription;
    };
    // Qt owner only. Roster mutation completes before any direct signal can
    // reenter the coordinator. Recovery carries keys, never native media leases.
    struct ParticipantRoster {
        struct GenerationChange {
            std::vector<QString> departed;
            std::vector<livekit::ParticipantKey> cancelTransfers;
        };
        std::map<QString, ParticipantInfo> participants;
        std::map<QString, std::map<QString, RemoteVideoTrackPresentation>> videoTracks;
        std::map<QString, RemoteAudioTrackEntry> audioTracks;
        uint64_t videoTracksRevision = 0;
        uint64_t nativeRoomGeneration = 0;

        void resetSession();
        GenerationChange advanceGeneration(uint64_t generation);
        void beginRecovery();
        std::optional<livekit::ParticipantKey> recoveryPeer(const livekit::ParticipantKey& key) const;
        bool acceptEvent(const QString& identity, const livekit::ParticipantEvent& event);
        ParticipantInfo applySnapshot(const QString& identity, const livekit::ParticipantEvent& event,
                                      const MeetingCoordinator& meeting);
        bool isLatest(const livekit::ParticipantKey& key, uint64_t sequence) const;
        bool contains(const QString& identity, const livekit::ParticipantKey& key) const;
        void retireParticipant(const QString& identity, const livekit::ParticipantKey& key);
        bool retireMedia(const QString& identity, const QString& sid, const livekit::ParticipantEvent& event);
        bool installVideo(const QString& identity, const QString& sid, const livekit::ParticipantEvent& event);
        bool isCurrent(const ParticipantInfo& info, const RemoteVideoTrackPresentation* track) const;
        std::optional<ParticipantPresentation> presentation(const ParticipantInfo& info, uint64_t session) const;

    private:
        void clearMembership();
        std::map<QString, uint64_t> eventSequences;
        uint64_t interruptedGeneration = 0;
        std::map<QString, livekit::ParticipantKey> interruptedPeers;
    };
    ParticipantRoster _roster;
    std::optional<livekit::ViewportIntent> _latestViewportIntent;
    livekit::VideoDemandPlan _acceptedVideoDemandPlan;
    struct RemoteAudioSession : std::enable_shared_from_this<RemoteAudioSession> {
        struct Observer {
            RemoteAudioObserverId id;
            bool includeShare;
            RemoteAudioFrameCallback deliver;
            std::atomic<bool> active{true};
        };
        using List = std::vector<std::shared_ptr<Observer>>;
        // Registrations and playout preferences outlive individual tracks.
        // The Qt owner publishes immutable lists. Frame delivery never touches Qt objects.
        std::atomic<std::shared_ptr<const List>> recipients;
        RemoteAudioObserverId nextId = 1;
        std::optional<bool> outputMuted;
        std::map<QString, float> gains;
        std::set<QString> muted;

        RemoteAudioObserverId add(RemoteAudioFrameCallback callback, bool includeShare);
        bool remove(RemoteAudioObserverId id);
        void retire();
        void bind(RemoteAudioTrackEntry& entry) const;
        void refresh(ParticipantRoster& roster) const;
    };
    std::shared_ptr<RemoteAudioSession> _remoteAudio = std::make_shared<RemoteAudioSession>();
    void applyRemoteAudioOverridesToRoom();
    void applyRemoteAudioOverridesForParticipant(const QString &identity);
    void ensureLocalParticipant();
    void updateParticipantListAndNotify();

    // The UI owns dispatch and receipts. File assembly and its sender tickets remain on the strand.
    struct AttachmentTransfers {
        explicit AttachmentTransfers(MeetingCoordinator &owner) : meeting(owner) {}

        MeetingCoordinator &meeting;
        cohavora::chat::OutboundAttachmentQueue outbound;
        std::map<QString, std::pair<InboundTransferKey, bool>> inbound;
        std::map<std::string, livekit::SenderContext> replaySenders;
        struct PrivateRecipient {
            livekit::ParticipantKey key;
            qint64 cacheUntil = 0; // Set when the primary send commits.
        };
        std::map<std::string, PrivateRecipient> privateRecipients;
        QTimer *sendTimer = nullptr;
        bool dispatching = false;

        void initialize();
        void scheduleSend();
        void send(const QString &messageId, const QString &mediaType, const QString &fileName,
                  const QByteArray &data, int64_t seq, const QString &recipientIdentity);
        void dispatchNext();
        bool cancelSend(const QString &messageId);
        void cancelReceive(const QString &uiId);
        void retirePrivate(const std::string &transferId);
        void pruneCache(qint64 now);
        void retirePeer(const livekit::ParticipantKey &key);
        void restorePeer(const livekit::ParticipantKey &key, const livekit::ParticipantTicket &ticket);
        void recover(bool force = false);
        void resume(const cohavora::chat::ParsedChatPacket &packet, const livekit::SenderContext &sender);
        std::vector<cohavora::chat::OutboundCancelledItem> retireOutbound();
        std::vector<QString> retireInbound();
        bool matches(const QString &uiId, const InboundTransferKey &key, bool terminal = false) const;
        static void applyPacketOnStrand(
            const std::shared_ptr<QtCallbackGate<MeetingCoordinator>> &gate,
            const std::shared_ptr<MeetingSessionRuntime> &session,
            const livekit::SenderContext &sender, const cohavora::chat::ParsedChatPacket &packet,
            const QString &id, const QString &name);
        static void postInboundFailureToUi(
            const std::shared_ptr<QtCallbackGate<MeetingCoordinator>> &gate,
            uint64_t generation,
            const InboundTransferKey &key,
            const QString &uiId,
            const QString &mediaType,
            qint64 size,
            const QString &reason);
    };
    AttachmentTransfers _attachments{*this};

    std::atomic<int64_t> _msgSequenceCounter{0};
    uint64_t _chatDisplayOrderCounter{0};
    uint64_t _requestedAudioMuteRevision{0};
    uint64_t _appliedAudioMuteRevision{0};
    uint64_t _requestedVideoMuteRevision{0};
    uint64_t _appliedVideoMuteRevision{0};

    // LiveKit asynchronous communication and media resources
    std::shared_ptr<MeetingSessionOwner> _sessionOwner;
    std::shared_ptr<asio::io_context> _ioContext; // Qt-only alias; lifetime owned by the session.
    std::shared_ptr<QtCallbackGate<MeetingCoordinator>> _uiGate;
    std::shared_ptr<QtCallbackGate<MeetingCoordinator>> _sessionUiGate;
    bool _stopPending = false;
    uint64_t _stopSerial = 0;
    std::function<void()> _stopCompletion; // Latest still-authorized UI intent.
    // The Qt thread owns this pointer. Callback-owned transfer state inside the
    // runtime is accessed only through its ASIO strand.
    std::shared_ptr<MeetingSessionRuntime> _sessionRuntime;
    uint64_t _nextSessionGeneration = 0;
    mutable std::atomic<std::uint32_t> _staleUiCallbackCount{0};
    std::shared_ptr<livekit::Room> _room;
    std::shared_ptr<CoordinatorRoomListener> _roomListener;
    std::atomic<bool> _sessionRunning{false};
    bool _sessionFrameTraceTrailerEnabled = false;
    // Qt-thread owned session state. Startup and transport recovery complete on
    // separate callbacks, so neither may independently clear Reconnecting.
    std::shared_ptr<livekit::diagnostic::UiTimingMeasurement> _pageTiming;
    std::shared_ptr<livekit::diagnostic::UiTimingMeasurement> _joinTiming;
    std::shared_ptr<livekit::diagnostic::UiTimingMeasurement> _leaveTiming;
    uint64_t _joinedNotificationGeneration = 0;
    cohavora::session::MeetingSessionLifecycle _sessionLifecycle;
    QByteArray _whiteboardSnapshot;
    bool _whiteboardHasContent = false;
    quint64 _whiteboardSequence = 0;
    int _whiteboardState = 0;
    QString _whiteboardAuthority;
    QString _whiteboardLocalActor;
    bool _whiteboardLocked = false;
    bool _whiteboardWritersOpen = true;
    bool _whiteboardCanEdit = false;
    bool _whiteboardCanAdmin = false;
    uint64_t _whiteboardProjectionSession = 0;
    // The pointed value is accessed only on this session's strand.
    std::shared_ptr<uint64_t> _whiteboardProjectionRevision;
    QVariantMap _whiteboardAssets;
    QString _whiteboardStatus;

    // Local media sources and tracks
    std::shared_ptr<livekit::LocalAudioTrack> _localAudioTrack;
    std::shared_ptr<livekit::LocalVideoTrack> _localVideoTrack;
    bool _cameraGeometryDirty = false;
    std::weak_ptr<livekit::TrackPublication> _uncertainCameraWithdrawal;
    mc_detail::LocalPublicationRequests _localPublicationRequests;
    std::shared_ptr<livekit::AudioSource> _localAudioSource;
    std::shared_ptr<livekit::VideoSource> _localVideoSource;
    std::shared_ptr<livekit::AudioSource::Subscription> _localAudioLevelSubscription;
    std::atomic<int64_t> _lastLocalAudioLevelEmitNs{0};
    float _localAudioLevel = 0.0f;
    bool _roomHasLocalTranscription = false;
    QVector<MeetingTranscriptItem> _recentTranscripts;
    QString _ignoredTranscriptionSenderIdentity;

    // Domain A: Video Effects & Plugin Host
    std::shared_ptr<cohavora::plugin::VideoEffectController> _videoEffectController;
    std::shared_ptr<cohavora::plugin::VideoEffectPipeline> _videoEffectPipeline;
    bool _lastAppliedNoiseSuppression = true;
    livekit::NoiseSuppressionMode _lastAppliedNoiseSuppressionMode = livekit::NoiseSuppressionMode::AiEnhanced;
    QString _lastAppliedAudioDenoisePluginId;
    QString _lastAppliedAudioDenoiseOptionsJson;

    // Viewport intent outlives a room. Controllers and their projected state do not.
    std::optional<cohavora::danmaku::DanmakuViewport> _danmakuViewport;
    struct CollaborationSession {
        void attach(MeetingSessionRuntime &runtime, livekit::Room &room);
        void retire();

        std::shared_ptr<livekit::danmaku::DanmakuSessionController> danmaku;
        std::shared_ptr<livekit::danmaku::RoomDanmakuListener> danmakuListener;
        std::shared_ptr<livekit::poll::PollSessionController> polls;
        std::shared_ptr<livekit::poll::RoomPollListener> pollListener;
        bool policyEnabled = true;
        bool hostOnly = false;
        QString pollState;
        quint64 pollRevision = 0;
        bool configured = false;
        bool pollHasParticipant = false;
        QString pollRoomSid;
        QString hostIdentity;
        uint64_t pollBinding = 0;
    } _collaboration;
};

std::shared_ptr<livekit::IVideoFrameInterceptor> CreateVideoEffectFrameInterceptor(
    std::shared_ptr<cohavora::plugin::VideoEffectController> controller,
    std::shared_ptr<cohavora::plugin::VideoEffectPipeline> *outPipeline = nullptr);

} // namespace OpenMeeting

Q_DECLARE_METATYPE(livekit::RoomDisconnectReason)
Q_DECLARE_METATYPE(livekit::EncryptionState)
Q_DECLARE_METATYPE(livekit::TrackPublication::SubscriptionError)
Q_DECLARE_METATYPE(OpenMeeting::ScreenShareAudioOutputsSnapshot)
Q_DECLARE_METATYPE(OpenMeeting::MeetingRoomInfo)
Q_DECLARE_METATYPE(livekit::ParticipantPermission)
Q_DECLARE_METATYPE(livekit::remote_control::Projection)
Q_DECLARE_METATYPE(std::shared_ptr<livekit::RemoteDataTrack>)
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
Q_DECLARE_METATYPE(cohavora::danmaku::DanmakuLaunchedItem)
Q_DECLARE_METATYPE(cohavora::danmaku::DanmakuSendInput)
Q_DECLARE_METATYPE(cohavora::poll::PollManageAction)
Q_DECLARE_METATYPE(cohavora::poll::PollExportFormat)
#endif
