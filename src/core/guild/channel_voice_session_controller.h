// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/guild/voice_mute_deafen_policy.h"
#include "src/core/local_meeting_recorder.h"
#include "src/core/meeting_coordinator.h"
#include "src/net/guild_types.h"
#include "src/net/http_types.h"

#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QString>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace OpenMeeting {

template <class T> class QtCallbackGate;
class GuildCatalogController;
class SessionManager;
class UserEventStreamClient;

enum class ChannelVoiceState {
    Disconnected = 0,
    Joining = 1,
    Connected = 2,
    Reconnecting = 3,
    Leaving = 4,
};

// Coordinates a single non-windowed MeetingCoordinator for persistent Oopz voice
// channels: cross-channel switching, dual-icon mic-mute + deafen linkage with
// server state sync, per-user 0%..200% local volume gain persistence & real-time
// push, and screen-share / camera / local-recording forwarding.
class ChannelVoiceSessionController final : public QObject {
    Q_OBJECT
public:
    struct Backend {
        std::function<void(const JoinGuildVoiceRequest &, ResultCallback<JoinGuildVoiceResponse>)> joinVoice;
        std::function<void(const UpdateGuildVoiceStateRequest &, ResultCallback<VoiceMemberState>)> updateVoiceState;
        std::function<void(const QString &, const QString &, ResultCallback<bool>)> leaveVoice;
    };

    ChannelVoiceSessionController(SessionManager &session,
                                  UserEventStreamClient &eventStream,
                                  GuildCatalogController *guildCatalog = nullptr,
                                  QObject *parent = nullptr);
    ChannelVoiceSessionController(SessionManager &session,
                                  UserEventStreamClient &eventStream,
                                  GuildCatalogController *guildCatalog,
                                  Backend backend,
                                  std::shared_ptr<MeetingCoordinator> coordinatorOverride = nullptr,
                                  bool manageHardwareCapture = true,
                                  QObject *parent = nullptr);
    ~ChannelVoiceSessionController() override;

    // Session state
    ChannelVoiceState state() const { return _state; }
    bool isInVoiceChannel() const {
        return _state == ChannelVoiceState::Joining ||
            _state == ChannelVoiceState::Connected ||
            _state == ChannelVoiceState::Reconnecting;
    }
    const QString &activeGuildId() const { return _activeGuildId; }
    const QString &activeChannelId() const { return _activeChannelId; }
    const QString &activeChannelName() const { return _activeChannelName; }
    MeetingCoordinator *coordinator() const { return _coordinator.get(); }

    // Self mute / deafen dual-state policy
    cohavora::guild::VoiceSelfAudioState selfAudioState() const { return _selfAudioState; }
    bool isSelfMuted() const { return _selfAudioState.self_muted; }
    bool isSelfDeafened() const { return _selfAudioState.self_deafened; }
    bool isServerMuted() const { return _serverMuted; }
    bool isEffectiveMicMuted() const {
        return _selfAudioState.self_muted || _selfAudioState.self_deafened || _serverMuted;
    }

    // Join / Switch / Leave voice channel
    bool joinVoiceChannel(const QString &guildId,
                          const QString &channelId,
                          ResultCallback<JoinGuildVoiceResponse> callback = {},
                          const QString &password = {});
    void leaveVoiceChannel(bool notifyServer = true);

    // Linked mute & deafen controls
    void toggleMicMute();
    void toggleDeafen();
    void setSelfAudioState(cohavora::guild::VoiceSelfAudioState nextState);

    // Per-participant 0%..200% local volume & local mute (dirty-checked persistence)
    int participantVolumePercent(const QString &userId) const;
    void setParticipantVolumePercent(const QString &userId, int volumePercent);
    bool isParticipantLocallyMuted(const QString &userId) const;
    void setParticipantLocallyMuted(const QString &userId, bool locallyMuted);

    // Screen sharing & camera forwarding
    bool isScreenSharing() const;
    const QString &screenShareTitle() const { return _screenShareTitle; }
    livekit::ScreenShareSnapshot screenShareSnapshot() const;
    void requestScreenShareSources();
    bool startScreenShare(livekit::DesktopSource source,
                          livekit::ScreenShareQuality quality = {},
                          livekit::ScreenShareAudioOptions audio = {},
                          const QString &shareTitle = {});
    void stopScreenShare();
    void setScreenSharePaused(bool paused);

    bool isCameraEnabled() const { return _cameraEnabled; }
    bool isCameraRequested() const { return _cameraRequested; }
    bool canStartCamera() const;
    bool setCameraEnabled(bool enabled);

    // Local WAV recording forwarding
    bool isLocalRecordingActive() const;
    cohavora::media::LocalRecordingSnapshot localRecordingSnapshot() const;
    bool startLocalRecording(const QString &outputFilePath);
    bool pauseLocalRecording();
    bool resumeLocalRecording();
    cohavora::media::LocalRecordingSnapshot stopLocalRecording();

signals:
    void coordinatorChanged(MeetingCoordinator *coordinator);
    void stateChanged(OpenMeeting::ChannelVoiceState state);
    void activeVoiceChannelChanged(const QString &guildId, const QString &channelId);
    void selfAudioStateChanged(bool selfMuted, bool selfDeafened, bool serverMuted);
    void participantVolumeChanged(const QString &userId, int volumePercent, bool locallyMuted);
    void participantsUpdated(const std::vector<OpenMeeting::ParticipantInfo> &participants);
    void screenShareSourcesReady(const std::vector<livekit::DesktopSource> &sources);
    void screenShareChanged(livekit::ScreenShareSnapshot snapshot);
    void cameraEnabledChanged(bool enabled);
    void cameraRequestChanged();
    void localRecordingStateChanged(int state, const QString &filePath, const QString &error);
    void errorOccurred(const QString &message);

private:
    struct RequestContext {
        quint64 authGeneration = 0;
        quint64 httpRevision = 0;
        QString serverUrl;
        QString userId;
    };

    static Backend defaultBackend(SessionManager &session);
    std::optional<RequestContext> captureContext() const;
    bool isContextCurrent(const RequestContext &ctx) const;
    MeetingCoordinator &ensureCoordinator();
    void bindCoordinatorSignals(MeetingCoordinator &coord);
    void setState(ChannelVoiceState next);
    void applyAudioStateToCoordinatorAndServer(bool syncToServer);
    void syncVoiceStateToServer(std::optional<bool> screenSharingOverride = std::nullopt,
                                std::optional<bool> cameraOnOverride = std::nullopt);
    void applyAllParticipantAudioOverrides();
    void loadPersistedParticipantAudioPrefs();
    void persistParticipantVolumeIfDirty(const QString &userId, int clampedPercent);
    void persistParticipantMuteIfDirty(const QString &userId, bool muted);
    QString settingsScopePrefix() const;

    void startHardwareMicrophoneCapture(uint64_t expectedGen, bool isInitialJoin = true);
    void stopHardwareMicrophoneCapture();
    void applySpeakerDevicePreferenceAsync(const QString &speakerDeviceId,
                                           uint64_t expectedGen,
                                           bool isJoin);
    void refreshCameraPublication();
    void commitCameraEnabled(bool enabled);
    void startHardwareCameraCapture(uint64_t expectedGen);
    void stopHardwareCameraCapture();
    void bindRecorderAudioStreams();
    void unbindRecorderAudioStreams();
    void applyGuildVoiceStateEvent(const QJsonObject &payload);
    void resetForSessionChange();

    SessionManager &_session;
    UserEventStreamClient &_eventStream;
    GuildCatalogController *_guildCatalog = nullptr;
    Backend _backend;
    std::shared_ptr<MeetingCoordinator> _coordinator;
    bool _manageHardwareCapture = true;

    ChannelVoiceState _state = ChannelVoiceState::Disconnected;
    QString _activeGuildId;
    QString _activeChannelId;
    QString _activeChannelName;
    // nullopt while waiting for the join response, 0 for a legacy server.
    std::optional<qint64> _activeJoinedAtMs;
    qint64 _earlyLeftJoinedAtMs = 0;
    QHash<QString, qint64> _earlyPeerLeaves;
    bool _peerLeavesOverflow = false;
    std::optional<VoiceMemberState> _earlySelfState;
    std::shared_ptr<std::atomic<uint64_t>> _voiceGenerationToken =
        std::make_shared<std::atomic<uint64_t>>(0);

    cohavora::guild::VoiceSelfAudioState _selfAudioState{};
    bool _serverMuted = false;
    bool _cameraEnabled = false;
    bool _cameraRequested = false;
    bool _cameraCaptureReady = false;
    std::shared_ptr<QtCallbackGate<ChannelVoiceSessionController>> _cameraStart;
    bool _lastSyncedScreenSharing = false;
    QString _screenShareTitle;

    QHash<QString, int> _participantVolumes;
    QHash<QString, int> _persistedVolumesSnapshot;
    QSet<QString> _locallyMutedParticipants;
    QSet<QString> _persistedMutedSnapshot;
    QString _loadedPrefsScope;
    QString _appliedMicrophoneDeviceId;
    QString _appliedSpeakerDeviceId;
    std::shared_ptr<std::atomic<uint64_t>> _playoutAppliedGeneration =
        std::make_shared<std::atomic<uint64_t>>(0);
    std::shared_ptr<std::atomic<uint64_t>> _micCaptureEpoch =
        std::make_shared<std::atomic<uint64_t>>(0);
    std::shared_ptr<QtCallbackGate<ChannelVoiceSessionController>> _micStart;

    std::shared_ptr<livekit::MicrophoneCapture> _micCapture;
    std::shared_ptr<livekit::CameraSourceManager> _cameraManager;

    std::shared_ptr<cohavora::media::LocalMeetingRecorder> _localRecorder;
    std::shared_ptr<std::atomic<uint64_t>> _recordingEpoch =
        std::make_shared<std::atomic<uint64_t>>(0);
    std::shared_ptr<QtCallbackGate<ChannelVoiceSessionController>> _recorderStateGate;
    std::shared_ptr<std::atomic<bool>> _recorderMicMuted =
        std::make_shared<std::atomic<bool>>(false);
    std::shared_ptr<livekit::AudioSource::Subscription> _recorderLocalMicSub;
    MeetingCoordinator::RemoteAudioObserverId _recorderRemoteObserverId = 0;
};

} // namespace OpenMeeting

Q_DECLARE_METATYPE(OpenMeeting::ChannelVoiceState)
