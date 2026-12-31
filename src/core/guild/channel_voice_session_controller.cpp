// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/guild/channel_voice_session_controller.h"

#include "src/core/account_scope.h"
#include "src/core/guild/guild_catalog_controller.h"
#include "src/core/guild/participant_audio_gain.h"
#include "src/core/session_shutdown_service.h"
#include "src/net/server_error_messages.h"
#include "src/net/session_manager.h"
#include "src/net/user_event_stream_client.h"
#include "src/platform/qt_path.h"
#include "src/rtc/webrtc_manager.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QSettings>

#include <algorithm>
#include <utility>

namespace OpenMeeting {
namespace {

livekit::ApmConfig buildVoiceApmConfig(const MediaPreferences &prefs) {
    livekit::ApmConfig cfg;
    cfg.enable_aec = prefs.echoCancellation;
    cfg.enable_ans = prefs.noiseSuppression &&
        prefs.noiseSuppressionMode != livekit::NoiseSuppressionMode::Off;
    cfg.enable_agc = prefs.autoGainControl;
    cfg.ns_mode = cfg.enable_ans
        ? prefs.noiseSuppressionMode
        : livekit::NoiseSuppressionMode::Off;
    cfg.ai_filter_library_path = prefs.aiNoiseFilterPluginPath.toStdString();
    cfg.ai_filter_module_id = prefs.audioDenoisePluginId.toStdString();
    cfg.ai_filter_options_json = prefs.audioDenoiseOptionsJson.trimmed().isEmpty()
        ? std::string("{}")
        : prefs.audioDenoiseOptionsJson.trimmed().toStdString();
    return cfg;
}

} // namespace

ChannelVoiceSessionController::Backend ChannelVoiceSessionController::defaultBackend(
    SessionManager &session) {
    Backend b;
    b.joinVoice = [&session](const JoinGuildVoiceRequest &req,
                             ResultCallback<JoinGuildVoiceResponse> cb) {
        session.httpClient().joinGuildVoice(req, std::move(cb));
    };
    b.updateVoiceState = [&session](const UpdateGuildVoiceStateRequest &req,
                                    ResultCallback<VoiceMemberState> cb) {
        session.httpClient().updateGuildVoiceState(req, std::move(cb));
    };
    b.leaveVoice = [&session](const QString &guildId,
                              const QString &channelId,
                              ResultCallback<bool> cb) {
        session.httpClient().leaveGuildVoice(guildId, channelId, std::move(cb));
    };
    return b;
}

ChannelVoiceSessionController::ChannelVoiceSessionController(
    SessionManager &session,
    UserEventStreamClient &eventStream,
    GuildCatalogController *guildCatalog,
    QObject *parent)
    : ChannelVoiceSessionController(
          session,
          eventStream,
          guildCatalog,
          defaultBackend(session),
          nullptr,
          /*manageHardwareCapture=*/true,
          parent) {}

ChannelVoiceSessionController::ChannelVoiceSessionController(
    SessionManager &session,
    UserEventStreamClient &eventStream,
    GuildCatalogController *guildCatalog,
    Backend backend,
    std::shared_ptr<MeetingCoordinator> coordinatorOverride,
    bool manageHardwareCapture,
    QObject *parent)
    : QObject(parent)
    , _session(session)
    , _eventStream(eventStream)
    , _guildCatalog(guildCatalog)
    , _backend(std::move(backend))
    , _coordinator(std::move(coordinatorOverride))
    , _manageHardwareCapture(manageHardwareCapture) {
    qRegisterMetaType<ChannelVoiceState>();
    _appliedMicrophoneDeviceId = _session.mediaPreferences().microphoneDeviceId;
    _appliedSpeakerDeviceId = _session.mediaPreferences().speakerDeviceId;

    if (_coordinator) {
        bindCoordinatorSignals(*_coordinator);
    }

    connect(&_session, &SessionManager::authenticationReset, this, [this](quint64) {
        resetForSessionChange();
    });
    connect(&_session, &SessionManager::loggedOut, this, [this] {
        resetForSessionChange();
    });
    connect(&_session, &SessionManager::sessionInvalidated, this, [this](SessionInvalidationReason) {
        resetForSessionChange();
    });
    connect(&_session, &SessionManager::loggedIn, this, [this](const UserInfo &) {
        loadPersistedParticipantAudioPrefs();
    });
    connect(&_session, &SessionManager::preferencesChanged,
            this, [this](const MediaPreferences &prefs) {
                const bool speakerChanged = (prefs.speakerDeviceId != _appliedSpeakerDeviceId);
                const bool micChanged = (prefs.microphoneDeviceId != _appliedMicrophoneDeviceId);
                if (!speakerChanged && !micChanged) {
                    return;
                }
                if (speakerChanged) {
                    _appliedSpeakerDeviceId = prefs.speakerDeviceId;
                    if (_manageHardwareCapture && isInVoiceChannel()) {
                        applySpeakerDevicePreferenceAsync(
                            prefs.speakerDeviceId,
                            _voiceGenerationToken->load(std::memory_order_acquire),
                            /*isJoin=*/false);
                    }
                }
                if (micChanged) {
                    _appliedMicrophoneDeviceId = prefs.microphoneDeviceId;
                    if (_manageHardwareCapture && isInVoiceChannel() &&
                        _coordinator && _coordinator->localAudioSource() != nullptr) {
                        const uint64_t gen =
                            _voiceGenerationToken->load(std::memory_order_acquire);
                        stopHardwareMicrophoneCapture();
                        startHardwareMicrophoneCapture(gen, /*isInitialJoin=*/false);
                    }
                }
            });
    connect(&_eventStream, &UserEventStreamClient::guildVoiceStateUpdated,
            this, &ChannelVoiceSessionController::applyGuildVoiceStateEvent);

    if (_session.isLoggedIn()) {
        loadPersistedParticipantAudioPrefs();
    }
}

ChannelVoiceSessionController::~ChannelVoiceSessionController() {
    _voiceGenerationToken->fetch_add(1, std::memory_order_acq_rel);
    _recordingEpoch->fetch_add(1, std::memory_order_acq_rel);
    if (const auto recGate = std::exchange(_recorderStateGate, {})) {
        recGate->Revoke();
    }
    unbindRecorderAudioStreams();
    if (_localRecorder) {
        _localRecorder->SetStateCallback({});
        if (_localRecorder->is_active()) {
            _localRecorder->Stop();
        }
    }
    stopHardwareCameraCapture();
    stopHardwareMicrophoneCapture();
    if (_coordinator) {
        _coordinator->leaveMeetingAsync(false);
    }
}

std::optional<ChannelVoiceSessionController::RequestContext>
ChannelVoiceSessionController::captureContext() const {
    if (!_session.isLoggedIn() || _session.isLocalOnlyGuestSession()) {
        return std::nullopt;
    }
    RequestContext ctx;
    ctx.authGeneration = _session.authGeneration();
    ctx.httpRevision = _session.httpClient().authRevision();
    ctx.serverUrl = _session.serverBaseUrl();
    ctx.userId = _session.userId();
    return ctx;
}

bool ChannelVoiceSessionController::isContextCurrent(const RequestContext &ctx) const {
    return _session.isLoggedIn() &&
        _session.authGeneration() == ctx.authGeneration &&
        _session.httpClient().authRevision() == ctx.httpRevision &&
        _session.serverBaseUrl() == ctx.serverUrl &&
        _session.userId() == ctx.userId;
}

MeetingCoordinator &ChannelVoiceSessionController::ensureCoordinator() {
    if (!_coordinator) {
        _coordinator = MeetingCoordinator::create();
        bindCoordinatorSignals(*_coordinator);
        emit coordinatorChanged(_coordinator.get());
    }
    return *_coordinator;
}

void ChannelVoiceSessionController::bindCoordinatorSignals(MeetingCoordinator &coord) {
    connect(&coord, &MeetingCoordinator::stateChanged,
            this, [this](MeetingState st, const QString &detail) {
                if (_activeGuildId.isEmpty() || _activeChannelId.isEmpty()) {
                    return;
                }
                const uint64_t currentGen =
                    _voiceGenerationToken->load(std::memory_order_acquire);
                switch (st) {
                case MeetingState::ConnectingRoom:
                case MeetingState::StartingLocalMedia:
                    setState(ChannelVoiceState::Joining);
                    if (_coordinator && _coordinator->localAudioSource() != nullptr &&
                        !_micCapture && _state != ChannelVoiceState::Disconnected) {
                        startHardwareMicrophoneCapture(currentGen);
                    }
                    break;
                case MeetingState::InMeeting:
                    setState(ChannelVoiceState::Connected);
                    if (_coordinator && _coordinator->localAudioSource() != nullptr &&
                        !_micCapture && _state != ChannelVoiceState::Disconnected) {
                        startHardwareMicrophoneCapture(currentGen, /*isInitialJoin=*/true);
                    }
                    if (_manageHardwareCapture &&
                        _playoutAppliedGeneration->load(std::memory_order_acquire) < currentGen) {
                        const QString speakerId = _session.mediaPreferences().speakerDeviceId;
                        _appliedSpeakerDeviceId = speakerId;
                        applySpeakerDevicePreferenceAsync(speakerId, currentGen, /*isJoin=*/true);
                    }
                    applyAudioStateToCoordinatorAndServer(/*syncToServer=*/false);
                    applyAllParticipantAudioOverrides();
                    if (_localRecorder && _localRecorder->is_active()) {
                        bindRecorderAudioStreams();
                    }
                    break;
                case MeetingState::Reconnecting:
                    setState(ChannelVoiceState::Reconnecting);
                    break;
                case MeetingState::Failed:
                    if (!detail.isEmpty()) {
                        emit errorOccurred(detail);
                    }
                    leaveVoiceChannel(/*notifyServer=*/true);
                    break;
                case MeetingState::Idle:
                    if (_state == ChannelVoiceState::Leaving) {
                        setState(ChannelVoiceState::Disconnected);
                    }
                    break;
                default:
                    break;
                }
            });

    connect(&coord, &MeetingCoordinator::meetingJoinedSuccessfully,
            this, &ChannelVoiceSessionController::cameraRequestChanged);
    connect(&coord, &MeetingCoordinator::participantPermissionsChanged,
            this, [this] { emit cameraRequestChanged(); });
    connect(&coord, &MeetingCoordinator::localVideoEnableChanged, this, [this](bool) {
        // Direct delivery can reenter after a channel switch. Read the
        // current owner and intent instead of replaying the old argument.
        if (_cameraRequested && isInVoiceChannel()) refreshCameraPublication();
    });

    connect(&coord, &MeetingCoordinator::participantsUpdated,
            this, [this](const std::vector<ParticipantInfo> &list) {
                emit participantsUpdated(list);
            });

    connect(&coord, &MeetingCoordinator::screenShareSourcesReady,
            this, [this](const std::vector<livekit::DesktopSource> &sources) {
                emit screenShareSourcesReady(sources);
            });

    connect(&coord, &MeetingCoordinator::screenShareChanged,
            this, [this](livekit::ScreenShareSnapshot snap) {
                const bool activeNow = (snap.state == livekit::ScreenShareState::Active);
                if (activeNow != _lastSyncedScreenSharing) {
                    _lastSyncedScreenSharing = activeNow;
                    if (!activeNow) {
                        _screenShareTitle.clear();
                    }
                    if (isInVoiceChannel()) {
                        syncVoiceStateToServer(activeNow, std::nullopt);
                    }
                }
                emit screenShareChanged(std::move(snap));
            });

    connect(&coord, &MeetingCoordinator::meetingKickOff,
            this, [this](livekit::RoomDisconnectReason) {
                leaveVoiceChannel(/*notifyServer=*/false);
            });
}

void ChannelVoiceSessionController::setState(ChannelVoiceState next) {
    if (_state == next) return;
    _state = next;
    emit stateChanged(_state);
}

QString ChannelVoiceSessionController::settingsScopePrefix() const {
    const std::string scope = cohavora::account::ServiceAccountScope(
        _session.serverBaseUrl().toUtf8().toStdString(),
        _session.userId().toUtf8().toStdString());
    return QStringLiteral("channelVoice/%1").arg(
        scope.empty() ? QStringLiteral("default") : QString::fromStdString(scope));
}

void ChannelVoiceSessionController::loadPersistedParticipantAudioPrefs() {
    const QString scope = settingsScopePrefix();
    if (_loadedPrefsScope == scope) {
        return;
    }
    _loadedPrefsScope = scope;
    _participantVolumes.clear();
    _persistedVolumesSnapshot.clear();
    _locallyMutedParticipants.clear();
    _persistedMutedSnapshot.clear();

    QSettings settings(
        QSettings::defaultFormat(), QSettings::UserScope,
        QStringLiteral("Cohavora"), QStringLiteral("Cohavora"));
    settings.setFallbacksEnabled(false);

    settings.beginGroup(scope + QStringLiteral("/volumes"));
    for (const QString &uid : settings.childKeys()) {
        const int clamped = cohavora::guild::ClampParticipantVolumePercent(
            settings.value(uid, 100).toInt());
        if (clamped != cohavora::guild::kDefaultParticipantVolumePercent) {
            _participantVolumes.insert(uid, clamped);
            _persistedVolumesSnapshot.insert(uid, clamped);
        }
    }
    settings.endGroup();

    settings.beginGroup(scope + QStringLiteral("/muted"));
    for (const QString &uid : settings.childKeys()) {
        if (settings.value(uid, false).toBool()) {
            _locallyMutedParticipants.insert(uid);
            _persistedMutedSnapshot.insert(uid);
        }
    }
    settings.endGroup();
}

void ChannelVoiceSessionController::persistParticipantVolumeIfDirty(
    const QString &userId,
    int clampedPercent) {
    const int prevPersisted = _persistedVolumesSnapshot.value(
        userId, cohavora::guild::kDefaultParticipantVolumePercent);
    if (prevPersisted == clampedPercent) {
        return;
    }
    QSettings settings(
        QSettings::defaultFormat(), QSettings::UserScope,
        QStringLiteral("Cohavora"), QStringLiteral("Cohavora"));
    settings.setFallbacksEnabled(false);
    const QString key = settingsScopePrefix() + QStringLiteral("/volumes/") + userId;
    if (clampedPercent == cohavora::guild::kDefaultParticipantVolumePercent) {
        settings.remove(key);
        _persistedVolumesSnapshot.remove(userId);
    } else {
        settings.setValue(key, clampedPercent);
        _persistedVolumesSnapshot.insert(userId, clampedPercent);
    }
}

void ChannelVoiceSessionController::persistParticipantMuteIfDirty(
    const QString &userId,
    bool muted) {
    const bool prevMuted = _persistedMutedSnapshot.contains(userId);
    if (prevMuted == muted) {
        return;
    }
    QSettings settings(
        QSettings::defaultFormat(), QSettings::UserScope,
        QStringLiteral("Cohavora"), QStringLiteral("Cohavora"));
    settings.setFallbacksEnabled(false);
    const QString key = settingsScopePrefix() + QStringLiteral("/muted/") + userId;
    if (!muted) {
        settings.remove(key);
        _persistedMutedSnapshot.remove(userId);
    } else {
        settings.setValue(key, true);
        _persistedMutedSnapshot.insert(userId);
    }
}

bool ChannelVoiceSessionController::joinVoiceChannel(
    const QString &guildId,
    const QString &channelId,
    ResultCallback<JoinGuildVoiceResponse> callback,
    const QString &password) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.joinVoice || guildId.isEmpty() || channelId.isEmpty()) {
        return false;
    }
    if (_activeGuildId == guildId && _activeChannelId == channelId && isInVoiceChannel()) {
        return true;
    }

    loadPersistedParticipantAudioPrefs();

    const QPointer<ChannelVoiceSessionController> self(this);
    const QString prevGuildId = _activeGuildId;
    const QString prevChannelId = _activeChannelId;
    const bool wasEnabled = _cameraEnabled;
    const bool wasRequested = _cameraRequested;
    if (!prevGuildId.isEmpty() && !prevChannelId.isEmpty()) {
        unbindRecorderAudioStreams();
        if (_localRecorder && _localRecorder->is_active()) {
            _localRecorder->Stop();
        }
        if (_cameraRequested || _cameraEnabled || _cameraManager) {
            _cameraRequested = false;
            _cameraEnabled = false;
            stopHardwareCameraCapture();
        }
        stopHardwareMicrophoneCapture();
        if (_coordinator) {
            if (isScreenSharing()) {
                _coordinator->stopScreenShare();
            }
            _coordinator->leaveMeetingAsync(false);
        }
        _lastSyncedScreenSharing = false;
        _screenShareTitle.clear();
        if (_backend.leaveVoice) {
            _backend.leaveVoice(prevGuildId, prevChannelId, nullptr);
        }
    }

    const uint64_t expectedGen =
        _voiceGenerationToken->fetch_add(1, std::memory_order_acq_rel) + 1;
    const auto genToken = _voiceGenerationToken;
    _activeGuildId = guildId;
    _activeChannelId = channelId;
    _activeJoinedAtMs.reset();
    _earlyLeftJoinedAtMs = 0;
    _earlyPeerLeaves.clear();
    _peerLeavesOverflow = false;
    _earlySelfState.reset();
    _activeChannelName.clear();
    if (_guildCatalog) {
        if (const auto ch = _guildCatalog->findChannel(guildId, channelId)) {
            _activeChannelName = ch->name;
        }
    }
    _serverMuted = false;
    setState(ChannelVoiceState::Joining);
    if (!self || genToken->load(std::memory_order_acquire) != expectedGen) return false;
    if (wasEnabled) emit cameraEnabledChanged(false);
    else if (wasRequested) emit cameraRequestChanged();
    if (!self || genToken->load(std::memory_order_acquire) != expectedGen) return false;
    emit activeVoiceChannelChanged(_activeGuildId, _activeChannelId);
    if (!self || genToken->load(std::memory_order_acquire) != expectedGen) return false;

    JoinGuildVoiceRequest req;
    req.guildId = guildId;
    req.channelId = channelId;
    req.selfMuted = _selfAudioState.self_muted;
    req.selfDeafened = _selfAudioState.self_deafened;
    req.password = password;

    _backend.joinVoice(req, [self, ctx = *ctx, genToken, expectedGen, guildId, channelId, callback](
                                bool ok,
                                const JoinGuildVoiceResponse &resp,
                                const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx) ||
            genToken->load(std::memory_order_acquire) != expectedGen) {
            return;
        }
        if (!ok || resp.livekitUrl.trimmed().isEmpty() || resp.token.trimmed().isEmpty()) {
            const QString msg = ok
                ? QStringLiteral("Voice channel credentials missing LiveKit URL or token.")
                : localizedServerErrorMessage(err);
            self->stopHardwareMicrophoneCapture();
            if (self->_coordinator) {
                self->_coordinator->leaveMeetingAsync(false);
            }
            self->_earlyPeerLeaves.clear();
            self->_peerLeavesOverflow = false;
            self->_earlySelfState.reset();
            self->_activeGuildId.clear();
            self->_activeChannelId.clear();
            self->_activeChannelName.clear();
            self->setState(ChannelVoiceState::Disconnected);
            emit self->activeVoiceChannelChanged(QString(), QString());
            emit self->errorOccurred(msg);
            if (callback) callback(false, JoinGuildVoiceResponse{}, err);
            return;
        }

        const VoiceMemberState *selfVoiceState = nullptr;
        for (const auto &vs : resp.voiceStates) {
            if (vs.userId == ctx.userId) {
                selfVoiceState = &vs;
                break;
            }
        }
        if (!selfVoiceState && !resp.voiceState.userId.isEmpty() &&
            (resp.voiceState.userId == ctx.userId || resp.voiceStates.empty())) {
            selfVoiceState = &resp.voiceState;
        }

        self->_activeJoinedAtMs = selfVoiceState ? selfVoiceState->joinedAtMs : 0;
        if (self->_earlyLeftJoinedAtMs > 0 && self->_activeJoinedAtMs == self->_earlyLeftJoinedAtMs) {
            self->leaveVoiceChannel(/*notifyServer=*/false);
            if (callback) callback(false, JoinGuildVoiceResponse{}, err);
            return;
        }
        self->_earlyLeftJoinedAtMs = 0;
        const auto departed = std::exchange(self->_earlyPeerLeaves, {});
        const bool overflow = std::exchange(self->_peerLeavesOverflow, false);
        const auto early = std::exchange(self->_earlySelfState, std::nullopt);
        if (early && early->joinedAtMs == self->_activeJoinedAtMs) selfVoiceState = &*early;
        self->_serverMuted = selfVoiceState
            ? selfVoiceState->serverMuted
            : resp.voiceState.serverMuted;
        if (self->_guildCatalog) {
            if (overflow) {
                if (selfVoiceState) self->_guildCatalog->applyOptimisticVoiceState(*selfVoiceState, false);
            } else if (!resp.voiceStates.empty()) {
                auto states = resp.voiceStates;
                for (auto &v : states) {
                    if (v.userId == ctx.userId && selfVoiceState) v.serverMuted = selfVoiceState->serverMuted;
                }
                std::erase_if(states, [&](const VoiceMemberState &v) {
                    const auto left = departed.value(v.userId);
                    return left > 0 && v.joinedAtMs <= left;
                });
                self->_guildCatalog->applyChannelVoiceStatesSnapshot(guildId, channelId, states);
            } else if (selfVoiceState) {
                self->_guildCatalog->applyOptimisticVoiceState(*selfVoiceState, /*leftChannel=*/false);
            }
        }
        if (!self || genToken->load(std::memory_order_acquire) != expectedGen) return;
        emit self->selfAudioStateChanged(
            self->_selfAudioState.self_muted,
            self->_selfAudioState.self_deafened,
            self->_serverMuted);
        if (!self || genToken->load(std::memory_order_acquire) != expectedGen) return;

        MeetingCoordinator &coord = self->ensureCoordinator();

        MediaPreferences voicePrefs = self->_session.mediaPreferences();
        voicePrefs.enableMicrophone = !self->isEffectiveMicMuted();
        voicePrefs.enableVideo = false; // Pure voice entry: zero video/GPU surface allocation
        coord.setRemoteAudioOutputMuted(self->_selfAudioState.self_deafened);
        self->applyAllParticipantAudioOverrides();

        const QString roomId = !resp.roomName.isEmpty()
            ? resp.roomName
            : (guildId + QLatin1Char(':') + channelId);
        coord.connectDirectlyAsync(
            resp.livekitUrl,
            resp.token,
            roomId,
            self->_session.nickname(),
            voicePrefs);

        if (self->_state != ChannelVoiceState::Disconnected &&
            self->_coordinator &&
            self->_coordinator->localAudioSource() != nullptr &&
            !self->_micCapture) {
            self->startHardwareMicrophoneCapture(expectedGen);
        }

        if (callback) callback(true, resp, err);
    });
    return true;
}

void ChannelVoiceSessionController::leaveVoiceChannel(bool notifyServer) {
    const QPointer<ChannelVoiceSessionController> self(this);
    const auto genToken = _voiceGenerationToken;
    const auto generation = genToken->fetch_add(1, std::memory_order_acq_rel) + 1;
    const bool wasEnabled = _cameraEnabled;
    const bool wasRequested = _cameraRequested;
    const QString prevGuildId = std::exchange(_activeGuildId, QString());
    const QString prevChannelId = std::exchange(_activeChannelId, QString());
    const auto previousJoin = _activeJoinedAtMs;
    _activeJoinedAtMs.reset();
    _earlyLeftJoinedAtMs = 0;
    _earlyPeerLeaves.clear();
    _peerLeavesOverflow = false;
    _earlySelfState.reset();
    _activeChannelName.clear();
    _serverMuted = false;
    _lastSyncedScreenSharing = false;
    _screenShareTitle.clear();

    unbindRecorderAudioStreams();
    if (_localRecorder && _localRecorder->is_active()) {
        _localRecorder->Stop();
    }
    if (_cameraRequested || _cameraEnabled || _cameraManager) {
        _cameraRequested = false;
        _cameraEnabled = false;
        stopHardwareCameraCapture();
    }
    stopHardwareMicrophoneCapture();

    if (_coordinator) {
        if (isScreenSharing()) {
            _coordinator->stopScreenShare();
        }
        _coordinator->leaveMeetingAsync(false);
    }

    if (!prevGuildId.isEmpty() && _guildCatalog && !_session.userId().isEmpty()) {
        VoiceMemberState leftState;
        leftState.guildId = prevGuildId;
        leftState.channelId = prevChannelId;
        leftState.userId = _session.userId();
        const auto current = _guildCatalog->findVoiceMemberState(prevGuildId, leftState.userId);
        if (!current || (current->channelId == prevChannelId &&
                (current->joinedAtMs <= 0 || current->joinedAtMs == previousJoin))) {
            _guildCatalog->applyOptimisticVoiceState(leftState, /*leftChannel=*/true);
        }
    }
    if (notifyServer && !prevGuildId.isEmpty() && _backend.leaveVoice &&
        _session.isLoggedIn() && !_session.isLocalOnlyGuestSession()) {
        _backend.leaveVoice(prevGuildId, prevChannelId, nullptr);
    }

    setState(ChannelVoiceState::Disconnected);
    if (!self || genToken->load(std::memory_order_acquire) != generation) return;
    if (wasEnabled) emit cameraEnabledChanged(false);
    else if (wasRequested) emit cameraRequestChanged();
    if (!self || genToken->load(std::memory_order_acquire) != generation) return;
    if (!prevGuildId.isEmpty() || !prevChannelId.isEmpty()) {
        emit activeVoiceChannelChanged(QString(), QString());
    }
}

void ChannelVoiceSessionController::toggleMicMute() {
    setSelfAudioState(cohavora::guild::ToggleVoiceMicMute(_selfAudioState));
}

void ChannelVoiceSessionController::toggleDeafen() {
    setSelfAudioState(cohavora::guild::ToggleVoiceDeafen(_selfAudioState));
}

void ChannelVoiceSessionController::setSelfAudioState(
    cohavora::guild::VoiceSelfAudioState nextState) {
    if (_selfAudioState == nextState) {
        return;
    }
    _selfAudioState = nextState;
    applyAudioStateToCoordinatorAndServer(/*syncToServer=*/true);
    emit selfAudioStateChanged(
        _selfAudioState.self_muted,
        _selfAudioState.self_deafened,
        _serverMuted);
}

void ChannelVoiceSessionController::applyAudioStateToCoordinatorAndServer(bool syncToServer) {
    const bool effectiveMuted = isEffectiveMicMuted();
    _recorderMicMuted->store(effectiveMuted, std::memory_order_release);
    if (_micCapture) {
        _micCapture->SetMute(effectiveMuted);
    }
    if (_coordinator) {
        _coordinator->setLocalAudioMuted(effectiveMuted);
        _coordinator->setRemoteAudioOutputMuted(_selfAudioState.self_deafened);
    }
    if (_guildCatalog && !_activeGuildId.isEmpty() && !_activeChannelId.isEmpty() &&
        !_session.userId().isEmpty()) {
        VoiceMemberState st;
        if (const auto existing = _guildCatalog->findVoiceMemberState(_activeGuildId, _session.userId())) {
            st = *existing;
        } else {
            st.guildId = _activeGuildId;
            st.channelId = _activeChannelId;
            st.userId = _session.userId();
            st.nickname = _session.nickname();
        }
        st.joinedAtMs = _activeJoinedAtMs.value_or(0);
        st.channelId = _activeChannelId;
        st.selfMuted = _selfAudioState.self_muted;
        st.selfDeafened = _selfAudioState.self_deafened;
        st.serverMuted = _serverMuted;
        st.screenSharing = isScreenSharing();
        st.shareTitle = _screenShareTitle;
        st.cameraOn = _cameraEnabled;
        _guildCatalog->applyOptimisticVoiceState(st, /*leftChannel=*/false);
    }
    if (syncToServer && isInVoiceChannel()) {
        syncVoiceStateToServer();
    }
}

void ChannelVoiceSessionController::syncVoiceStateToServer(
    std::optional<bool> screenSharingOverride,
    std::optional<bool> cameraOnOverride) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.updateVoiceState || _activeGuildId.isEmpty() || _activeChannelId.isEmpty()) {
        return;
    }
    UpdateGuildVoiceStateRequest req;
    req.guildId = _activeGuildId;
    req.channelId = _activeChannelId;
    req.selfMuted = _selfAudioState.self_muted;
    req.selfDeafened = _selfAudioState.self_deafened;
    req.screenSharing = screenSharingOverride.value_or(isScreenSharing());
    req.shareTitle = _screenShareTitle;
    req.cameraOn = cameraOnOverride.value_or(_cameraEnabled);
    _backend.updateVoiceState(req, nullptr);
}

int ChannelVoiceSessionController::participantVolumePercent(const QString &userId) const {
    return _participantVolumes.value(
        userId.trimmed(), cohavora::guild::kDefaultParticipantVolumePercent);
}

void ChannelVoiceSessionController::setParticipantVolumePercent(
    const QString &userId,
    int volumePercent) {
    const QString cleanId = userId.trimmed();
    if (cleanId.isEmpty()) return;
    loadPersistedParticipantAudioPrefs();

    const int clamped = cohavora::guild::ClampParticipantVolumePercent(volumePercent);
    const int current = _participantVolumes.value(
        cleanId, cohavora::guild::kDefaultParticipantVolumePercent);
    if (current != clamped) {
        if (clamped == cohavora::guild::kDefaultParticipantVolumePercent) {
            _participantVolumes.remove(cleanId);
        } else {
            _participantVolumes.insert(cleanId, clamped);
        }
    }
    persistParticipantVolumeIfDirty(cleanId, clamped);

    if (_coordinator) {
        const float gain = cohavora::guild::ParticipantVolumePercentToLinearGain(clamped);
        _coordinator->setRemoteParticipantVolume(cleanId, gain);
    }
    if (current != clamped) {
        emit participantVolumeChanged(cleanId, clamped, isParticipantLocallyMuted(cleanId));
    }
}

bool ChannelVoiceSessionController::isParticipantLocallyMuted(const QString &userId) const {
    return _locallyMutedParticipants.contains(userId.trimmed());
}

void ChannelVoiceSessionController::setParticipantLocallyMuted(
    const QString &userId,
    bool locallyMuted) {
    const QString cleanId = userId.trimmed();
    if (cleanId.isEmpty()) return;
    loadPersistedParticipantAudioPrefs();

    const bool wasMuted = _locallyMutedParticipants.contains(cleanId);
    if (locallyMuted) {
        _locallyMutedParticipants.insert(cleanId);
    } else {
        _locallyMutedParticipants.remove(cleanId);
    }
    persistParticipantMuteIfDirty(cleanId, locallyMuted);

    if (_coordinator) {
        _coordinator->setRemoteParticipantPlayoutMuted(cleanId, locallyMuted);
    }
    if (wasMuted != locallyMuted) {
        emit participantVolumeChanged(cleanId, participantVolumePercent(cleanId), locallyMuted);
    }
}

void ChannelVoiceSessionController::applyAllParticipantAudioOverrides() {
    if (!_coordinator) return;
    _coordinator->setRemoteAudioOutputMuted(_selfAudioState.self_deafened);
    for (auto it = _participantVolumes.cbegin(); it != _participantVolumes.cend(); ++it) {
        const float gain = cohavora::guild::ParticipantVolumePercentToLinearGain(it.value());
        _coordinator->setRemoteParticipantVolume(it.key(), gain);
    }
    for (const QString &mutedUid : _locallyMutedParticipants) {
        _coordinator->setRemoteParticipantPlayoutMuted(mutedUid, true);
    }
}

void ChannelVoiceSessionController::startHardwareMicrophoneCapture(
    uint64_t expectedGen,
    bool isInitialJoin) {
    if (!_manageHardwareCapture || _micCapture || !_coordinator) {
        if (_micCapture) {
            _micCapture->SetMute(isEffectiveMicMuted());
        }
        return;
    }
    const auto audioSource = _coordinator->localAudioSource();
    if (!audioSource) return;

    if (const auto oldGate = std::exchange(_micStart, {})) {
        oldGate->Revoke();
    }
    const uint64_t expectedMicEpoch =
        _micCaptureEpoch->fetch_add(1, std::memory_order_acq_rel) + 1;
    auto gate = QtCallbackGate<ChannelVoiceSessionController>::Create(this);
    if (!gate) return;

    auto mic = livekit::MicrophoneCapture::Create();
    if (!mic) return;
    _micCapture = mic;
    _micStart = gate;
    const MediaPreferences prefs = _session.mediaPreferences();
    _appliedMicrophoneDeviceId = prefs.microphoneDeviceId;
    if (isInitialJoin) {
        _appliedSpeakerDeviceId = prefs.speakerDeviceId;
    }
    const bool startMuted = isEffectiveMicMuted();
    mic->SetMute(startMuted);

    const auto genToken = _voiceGenerationToken;
    const auto micEpochToken = _micCaptureEpoch;
    const auto playoutAppliedGen = _playoutAppliedGeneration;
    const bool queued = SessionShutdownService::Instance().Submit(
        [mic, prefs, audioSource, startMuted, isInitialJoin,
         genToken, expectedGen, micEpochToken, expectedMicEpoch, playoutAppliedGen, gate] {
            const auto isCurrent = [&]() noexcept {
                return genToken->load(std::memory_order_acquire) == expectedGen &&
                    micEpochToken->load(std::memory_order_acquire) == expectedMicEpoch &&
                    gate->active();
            };
            if (!isCurrent()) return;
            try {
                if (isInitialJoin) {
                    uint64_t prevPlayoutGen = playoutAppliedGen->load(std::memory_order_acquire);
                    while (prevPlayoutGen < expectedGen &&
                           !playoutAppliedGen->compare_exchange_weak(
                               prevPlayoutGen,
                               expectedGen,
                               std::memory_order_acq_rel,
                               std::memory_order_acquire)) {
                    }
                    if (prevPlayoutGen < expectedGen) {
                        auto &manager = livekit::WebRTCManager::Instance();
                        const std::string speakerId = prefs.speakerDeviceId.toStdString();
#if defined(_WIN32)
                        manager.ApplyWindowsPlayoutPreferenceOnJoin(speakerId);
#else
                        if (!manager.SetPlayoutDeviceById(speakerId) && !speakerId.empty()) {
                            (void)manager.SetPlayoutDeviceById({});
                        }
                        (void)manager.EnsurePlayout();
#endif
                    }
                }
                if (!isCurrent()) return;
                const auto apmCfg = buildVoiceApmConfig(prefs);
                mic->EnableApm(apmCfg);
                if (const auto proc = mic->apm_processor()) {
                    proc->ApplyConfig(apmCfg);
                }
                mic->SetMute(startMuted);
                if (!isCurrent()) return;
                livekit::MicrophoneCaptureConfig cfg;
                cfg.type = livekit::AudioCaptureType::Microphone;
                cfg.device_id = prefs.microphoneDeviceId.toStdString();
                cfg.target_sample_rate = 48000;
                cfg.target_channels = 2;
                if (mic->Init(cfg, audioSource)) {
                    if (!isCurrent()) {
                        mic->Stop();
                        return;
                    }
                    mic->Start();
                    if (!isCurrent()) {
                        mic->Stop();
                        return;
                    }
                    gate->Post([genToken, expectedGen, micEpochToken, expectedMicEpoch, mic](
                                   ChannelVoiceSessionController *self) {
                        if (genToken->load(std::memory_order_acquire) != expectedGen ||
                            micEpochToken->load(std::memory_order_acquire) != expectedMicEpoch ||
                            self->_micCapture != mic) {
                            return;
                        }
                        mic->SetMute(self->isEffectiveMicMuted());
                    });
                }
            } catch (...) {
            }
        });
    if (!queued) {
        gate->Revoke();
        _micStart.reset();
        _micCapture.reset();
    }
}

void ChannelVoiceSessionController::stopHardwareMicrophoneCapture() {
    _micCaptureEpoch->fetch_add(1, std::memory_order_acq_rel);
    if (const auto gate = std::exchange(_micStart, {})) {
        gate->Revoke();
    }
    if (!_micCapture) return;
    auto retiring = std::exchange(_micCapture, nullptr);
    SessionShutdownService::Instance().SubmitCleanup([cap = std::move(retiring)] {
        if (cap) cap->Stop();
    });
}

void ChannelVoiceSessionController::applySpeakerDevicePreferenceAsync(
    const QString &speakerDeviceId,
    uint64_t expectedGen,
    bool isJoin) {
    if (!_manageHardwareCapture) return;
    const auto genToken = _voiceGenerationToken;
    const auto playoutAppliedGen = _playoutAppliedGeneration;
    const std::string targetId = speakerDeviceId.toStdString();
    SessionShutdownService::Instance().SubmitCleanup(
        [targetId, genToken, expectedGen, playoutAppliedGen, isJoin] {
            if (genToken->load(std::memory_order_acquire) != expectedGen) return;
            try {
                auto &manager = livekit::WebRTCManager::Instance();
                if (isJoin) {
                    uint64_t prevPlayoutGen = playoutAppliedGen->load(std::memory_order_acquire);
                    while (prevPlayoutGen < expectedGen &&
                           !playoutAppliedGen->compare_exchange_weak(
                               prevPlayoutGen,
                               expectedGen,
                               std::memory_order_acq_rel,
                               std::memory_order_acquire)) {
                    }
                    if (prevPlayoutGen >= expectedGen) {
                        return;
                    }
#if defined(_WIN32)
                    manager.ApplyWindowsPlayoutPreferenceOnJoin(targetId);
                    return;
#endif
                } else {
                    uint64_t prevPlayoutGen = playoutAppliedGen->load(std::memory_order_acquire);
                    while (prevPlayoutGen < expectedGen &&
                           !playoutAppliedGen->compare_exchange_weak(
                               prevPlayoutGen,
                               expectedGen,
                               std::memory_order_acq_rel,
                               std::memory_order_acquire)) {
                    }
                }
                if (!manager.SetPlayoutDeviceById(targetId) && !targetId.empty()) {
                    (void)manager.SetPlayoutDeviceById({});
                }
                (void)manager.EnsurePlayout();
            } catch (...) {
            }
        });
}

void ChannelVoiceSessionController::startHardwareCameraCapture(uint64_t expectedGen) {
    if (!_manageHardwareCapture || _cameraManager || !_coordinator) return;
    const auto videoSource = _coordinator->localVideoSource();
    if (!videoSource) { setCameraEnabled(false); return; }

    auto camMgr = livekit::CameraSourceManager::Create(videoSource);
    if (!camMgr) { setCameraEnabled(false); return; }
    _cameraManager = camMgr;
    const MediaPreferences prefs = _session.mediaPreferences();
    const auto genToken = _voiceGenerationToken;
    _cameraStart = QtCallbackGate<ChannelVoiceSessionController>::Create(this);
    const bool queued = _cameraStart && SessionShutdownService::Instance().Submit(
        [camMgr, prefs, genToken, expectedGen, gate = _cameraStart] {
        bool started = false;
        if (genToken->load(std::memory_order_acquire) != expectedGen) return;
        try {
            livekit::CameraCaptureConfig cfg;
            cfg.device_path = prefs.cameraDeviceId.toStdString();
            cfg.width = prefs.videoCaptureWidth > 0 ? prefs.videoCaptureWidth : 1280;
            cfg.height = prefs.videoCaptureHeight > 0 ? prefs.videoCaptureHeight : 720;
            cfg.fps = prefs.videoCaptureFps > 0 ? prefs.videoCaptureFps : 30;
            if (genToken->load(std::memory_order_acquire) != expectedGen) return;
            if (!gate->active()) return;
            started = camMgr->Start(cfg);
        } catch (...) {
            started = false;
        }
        // Stop jobs use the same serial queue. Never let a completed old
        // start acknowledge a replacement camera, even within one channel.
        gate->Post([genToken, expectedGen, started](ChannelVoiceSessionController *self) {
            if (genToken->load(std::memory_order_acquire) != expectedGen ||
                !self->_cameraRequested || !self->_cameraManager) return;
            if (!started) {
                self->setCameraEnabled(false);
                return;
            }
            self->_cameraCaptureReady = true;
            self->refreshCameraPublication();
        });
    });
    if (!queued) setCameraEnabled(false);
}

void ChannelVoiceSessionController::stopHardwareCameraCapture() {
    _cameraCaptureReady = false;
    if (const auto gate = std::exchange(_cameraStart, {})) gate->Revoke();
    if (!_cameraManager) return;
    auto retiring = std::exchange(_cameraManager, nullptr);
    SessionShutdownService::Instance().SubmitCleanup([cam = std::move(retiring)] {
        if (cam) cam->Stop();
    });
}

bool ChannelVoiceSessionController::isScreenSharing() const {
    return _coordinator &&
        _coordinator->screenShareSnapshot().state == livekit::ScreenShareState::Active;
}

livekit::ScreenShareSnapshot ChannelVoiceSessionController::screenShareSnapshot() const {
    return _coordinator ? _coordinator->screenShareSnapshot() : livekit::ScreenShareSnapshot{};
}

void ChannelVoiceSessionController::requestScreenShareSources() {
    if (_coordinator) {
        _coordinator->requestScreenShareSources();
    }
}

bool ChannelVoiceSessionController::startScreenShare(
    livekit::DesktopSource source,
    livekit::ScreenShareQuality quality,
    livekit::ScreenShareAudioOptions audio,
    const QString &shareTitle) {
    if (!_coordinator || !_coordinator->canStartScreenShare()) {
        return false;
    }
    _screenShareTitle = shareTitle.trimmed().isEmpty()
        ? QString::fromStdString(source.title)
        : shareTitle.trimmed();
    _coordinator->startScreenShare(std::move(source), quality, std::move(audio));
    return true;
}

void ChannelVoiceSessionController::stopScreenShare() {
    _screenShareTitle.clear();
    if (_coordinator) {
        _coordinator->stopScreenShare();
    }
}

void ChannelVoiceSessionController::setScreenSharePaused(bool paused) {
    if (_coordinator) {
        _coordinator->setScreenSharePaused(paused);
    }
}

void ChannelVoiceSessionController::commitCameraEnabled(bool enabled) {
    if (std::exchange(_cameraEnabled, enabled) == enabled) return;
    const auto generation = _voiceGenerationToken->load(std::memory_order_acquire);
    const QPointer<ChannelVoiceSessionController> self(this);
    syncVoiceStateToServer(std::nullopt, enabled);
    if (self && _voiceGenerationToken->load(std::memory_order_acquire) == generation &&
        _cameraEnabled == enabled) emit cameraEnabledChanged(enabled);
}

void ChannelVoiceSessionController::refreshCameraPublication() {
    if (!_cameraRequested || !_coordinator || !isInVoiceChannel()) return;
    if (_coordinator->pendingLocalVideoIntent()) return;
    if (!_coordinator->isLocalVideoEnabled()) {
        if (_state == ChannelVoiceState::Reconnecting && _coordinator->canPublishCamera()) return;
        _cameraRequested = false;
        stopHardwareCameraCapture();
        if (_cameraEnabled) commitCameraEnabled(false);
        else emit cameraRequestChanged();
        return;
    }
    if (!_manageHardwareCapture || _cameraCaptureReady) commitCameraEnabled(true);
    else if (!_cameraManager) startHardwareCameraCapture(_voiceGenerationToken->load(std::memory_order_acquire));
}

bool ChannelVoiceSessionController::canStartCamera() const {
    return _state == ChannelVoiceState::Connected && !_activeChannelId.isEmpty() &&
        _coordinator && _coordinator->isMeetingReady() && _coordinator->canPublishCamera();
}

bool ChannelVoiceSessionController::setCameraEnabled(bool enabled) {
    if (!isInVoiceChannel() || !_coordinator) return false;
    if (_cameraRequested == enabled) return true;
    if (enabled && !canStartCamera()) return false;
    const auto generation = _voiceGenerationToken->load(std::memory_order_acquire);
    const QPointer<ChannelVoiceSessionController> self(this);
    _cameraRequested = enabled;
    if (!enabled) stopHardwareCameraCapture();
    const auto coordinator = _coordinator;
    coordinator->setLocalVideoEnabled(enabled);
    if (!self || _voiceGenerationToken->load(std::memory_order_acquire) != generation ||
        coordinator != _coordinator || _cameraRequested != enabled) return false;
    if (!enabled && _cameraEnabled) commitCameraEnabled(false);
    else if (!_cameraEnabled) emit cameraRequestChanged();
    return true;
}

bool ChannelVoiceSessionController::isLocalRecordingActive() const {
    return _localRecorder && _localRecorder->is_active();
}

cohavora::media::LocalRecordingSnapshot ChannelVoiceSessionController::localRecordingSnapshot() const {
    return _localRecorder ? _localRecorder->Snapshot() : cohavora::media::LocalRecordingSnapshot{};
}

bool ChannelVoiceSessionController::startLocalRecording(const QString &outputFilePath) {
    if (!isInVoiceChannel() || outputFilePath.trimmed().isEmpty()) {
        return false;
    }
    unbindRecorderAudioStreams();
    if (const auto oldGate = std::exchange(_recorderStateGate, {})) {
        oldGate->Revoke();
    }
    _recordingEpoch->fetch_add(1, std::memory_order_acq_rel);
    if (!_localRecorder) {
        _localRecorder = std::make_shared<cohavora::media::LocalMeetingRecorder>();
    } else if (_localRecorder->is_active()) {
        _localRecorder->SetStateCallback({});
        _localRecorder->Stop();
    }

    auto gate = QtCallbackGate<ChannelVoiceSessionController>::Create(this);
    if (!gate) {
        return false;
    }
    const uint64_t expectedRecEpoch =
        _recordingEpoch->fetch_add(1, std::memory_order_acq_rel) + 1;
    const auto recEpochToken = _recordingEpoch;
    _recorderStateGate = gate;
    _localRecorder->SetStateCallback(
        [gate, recEpochToken, expectedRecEpoch](
            const cohavora::media::LocalRecordingSnapshot &snap) {
            if (!gate->active() ||
                recEpochToken->load(std::memory_order_acquire) != expectedRecEpoch) {
                return;
            }
            const int st = static_cast<int>(snap.state);
            const QString file = cohavora::platform::QStringFromPath(snap.file_path);
            const QString err = QString::fromStdString(snap.last_error);
            gate->Post([recEpochToken, expectedRecEpoch, st, file, err](
                           ChannelVoiceSessionController *self) {
                if (recEpochToken->load(std::memory_order_acquire) != expectedRecEpoch) {
                    return;
                }
                emit self->localRecordingStateChanged(st, file, err);
            });
        });

    if (!_localRecorder->Start(cohavora::platform::PathFromQString(outputFilePath.trimmed()))) {
        gate->Revoke();
        _recorderStateGate.reset();
        _localRecorder->SetStateCallback({});
        return false;
    }
    bindRecorderAudioStreams();
    return true;
}

bool ChannelVoiceSessionController::pauseLocalRecording() {
    return _localRecorder && _localRecorder->Pause();
}

bool ChannelVoiceSessionController::resumeLocalRecording() {
    return _localRecorder && _localRecorder->Resume();
}

cohavora::media::LocalRecordingSnapshot ChannelVoiceSessionController::stopLocalRecording() {
    unbindRecorderAudioStreams();
    if (!_localRecorder) {
        return {};
    }
    return _localRecorder->Stop();
}

void ChannelVoiceSessionController::bindRecorderAudioStreams() {
    unbindRecorderAudioStreams();
    if (!_localRecorder || !_localRecorder->is_active() || !_coordinator) {
        return;
    }
    _recorderMicMuted->store(isEffectiveMicMuted(), std::memory_order_release);
    if (const auto localAudio = _coordinator->localAudioSource()) {
        auto weakRec = std::weak_ptr<cohavora::media::LocalMeetingRecorder>(_localRecorder);
        auto micMutedFlag = _recorderMicMuted;
        _recorderLocalMicSub = localAudio->subscribe(
            [weakRec, micMutedFlag](const livekit::AudioFrame &frame) {
                if (micMutedFlag && micMutedFlag->load(std::memory_order_acquire)) return;
                const auto rec = weakRec.lock();
                if (!rec) return;
                const int sr = frame.sampleRate();
                const int ch = frame.numChannels();
                const int spc = frame.samplesPerChannel();
                if (sr <= 0 || ch <= 0 || spc <= 0) return;
                const size_t needed = static_cast<size_t>(spc) * static_cast<size_t>(ch);
                if (frame.data().size() < needed) return;
                rec->FeedLocalPcm(frame.data().data(), static_cast<size_t>(spc), sr, ch);
            });
    }
    auto weakRec = std::weak_ptr<cohavora::media::LocalMeetingRecorder>(_localRecorder);
    _recorderRemoteObserverId = _coordinator->addRemoteAudioFrameObserver(
        [weakRec](const QString &speakerIdentity,
                  const QString &,
                  const QString &trackSid,
                  const livekit::AudioFrame &frame) {
            const auto rec = weakRec.lock();
            if (!rec) return;
            const int sr = frame.sampleRate();
            const int ch = frame.numChannels();
            const int spc = frame.samplesPerChannel();
            if (sr <= 0 || ch <= 0 || spc <= 0) return;
            const size_t needed = static_cast<size_t>(spc) * static_cast<size_t>(ch);
            if (frame.data().size() < needed) return;
            const std::string key = !trackSid.isEmpty()
                ? trackSid.toStdString()
                : speakerIdentity.toStdString();
            rec->FeedRemotePcm(key, frame.data().data(), static_cast<size_t>(spc), sr, ch);
        },
        /*includeScreenShareAudio=*/true);
}

void ChannelVoiceSessionController::unbindRecorderAudioStreams() {
    if (_recorderLocalMicSub) {
        _recorderLocalMicSub->disconnect();
        _recorderLocalMicSub.reset();
    }
    if (_recorderRemoteObserverId != 0) {
        const auto id = std::exchange(_recorderRemoteObserverId, 0);
        if (_coordinator) {
            _coordinator->removeRemoteAudioFrameObserver(id);
        }
    }
}

void ChannelVoiceSessionController::applyGuildVoiceStateEvent(const QJsonObject &payload) {
    if (!isInVoiceChannel() || _session.userId().isEmpty()) {
        return;
    }
    const VoiceMemberState st = parseSingleVoiceStateResponse(payload);
    if (st.guildId != _activeGuildId || st.userId.isEmpty()) {
        return;
    }
    const bool left = payload.value(QStringLiteral("left")).toBool(false) || st.channelId.isEmpty();
    if (st.userId != _session.userId()) {
        if (!_activeJoinedAtMs && left && st.joinedAtMs > 0 && st.joinedAtMs > _earlyPeerLeaves.value(st.userId)) {
            if (_earlyPeerLeaves.size() < 512 || _earlyPeerLeaves.contains(st.userId)) {
                _earlyPeerLeaves.insert(st.userId, st.joinedAtMs);
            } else {
                _peerLeavesOverflow = true;
            }
        }
        return;
    }
    if (!st.channelId.isEmpty() && st.channelId != _activeChannelId) return;
    if (!_activeJoinedAtMs) {
        if (!left && st.joinedAtMs > 0 && (!_earlySelfState || st.joinedAtMs >= _earlySelfState->joinedAtMs)) {
            _earlySelfState = st;
        }
        // An old leave can arrive after the next join starts but before its reply.
        if (left && st.joinedAtMs > _earlyLeftJoinedAtMs) _earlyLeftJoinedAtMs = st.joinedAtMs;
        return;
    }
    if (*_activeJoinedAtMs > 0 && st.joinedAtMs != *_activeJoinedAtMs) return;
    if (left) {
        leaveVoiceChannel(/*notifyServer=*/false);
        return;
    }
    if (*_activeJoinedAtMs == 0 && st.joinedAtMs > 0) _activeJoinedAtMs = st.joinedAtMs;
    if (_serverMuted != st.serverMuted) {
        _serverMuted = st.serverMuted;
        applyAudioStateToCoordinatorAndServer(/*syncToServer=*/false);
        emit selfAudioStateChanged(
            _selfAudioState.self_muted,
            _selfAudioState.self_deafened,
            _serverMuted);
    }
}

void ChannelVoiceSessionController::resetForSessionChange() {
    _recordingEpoch->fetch_add(1, std::memory_order_acq_rel);
    if (const auto recGate = std::exchange(_recorderStateGate, {})) {
        recGate->Revoke();
    }
    if (_localRecorder) {
        _localRecorder->SetStateCallback({});
    }
    leaveVoiceChannel(/*notifyServer=*/false);
    stopHardwareMicrophoneCapture();
    if (_coordinator) {
        _coordinator->disconnect(this);
        _coordinator->leaveMeetingAsync(false);
        _coordinator.reset();
        emit coordinatorChanged(nullptr);
    }
    _loadedPrefsScope.clear();
    decltype(_participantVolumes){}.swap(_participantVolumes);
    decltype(_persistedVolumesSnapshot){}.swap(_persistedVolumesSnapshot);
    decltype(_locallyMutedParticipants){}.swap(_locallyMutedParticipants);
    decltype(_persistedMutedSnapshot){}.swap(_persistedMutedSnapshot);
}

} // namespace OpenMeeting
