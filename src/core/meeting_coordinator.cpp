// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <QtCore/QCoreApplication>
#include "src/core/meeting_coordinator.h"
#include "src/core/detail/meeting_coordinator_internal.h"
#include "src/net/service_endpoint_policy.h"
#include "src/ui/meeting_log_console.h"
#include "src/telemetry/log_redaction.h"
#include "src/telemetry/stability_ledger.h"
#include "src/telemetry/telemetry_report.h"
#include "src/core/meeting_session_generation.h"
#include "src/telemetry/diagnostic_pipeline.h"
#include "src/core/whiteboard/whiteboard_protocol.h"
#include "src/core/whiteboard/whiteboard_session_controller.h"
#include "src/core/moderation/meeting_moderation_codec.h"
#include "src/core/detail/meeting_participant_policy.h"
#include "src/core/detail/meeting_video_effect_diagnostics.h"
#include "src/plugin/plugin_host.h"
#include "src/plugin/plugin_safe_mode.h"
#include "src/media/video_effect_frame_interceptor.h"
#include "src/plugin/builtin/builtin_video_effect_assets.h"
#include "src/plugin/pack/model_pack_manager.h"
#include "src/plugin/video/video_effect_pipeline.h"
#include "src/plugin/gpu/desktop_gpu_effect_renderer_adapter.h"
#include "api/video/video_frame.h"
#include "media/desktop_media_providers.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QJsonArray>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QStandardPaths>
#include <QtCore/QThread>
#include <QtCore/QThreadPool>
#include <QtCore/QUuid>
#include <QtCore/qscopeguard.h>

#include <algorithm>
#include <exception>
#include <mutex>
#include <set>
#include <stdexcept>
#include <utility>

namespace OpenMeeting {
using namespace mc_detail;

namespace {
livekit::diagnostic::ErrorLayer DiagnosticLayer(HttpFailureLayer layer) noexcept {
    using Target = livekit::diagnostic::ErrorLayer;
    switch (layer) {
    case HttpFailureLayer::Policy: return Target::Policy;
    case HttpFailureLayer::Http: return Target::Http;
    case HttpFailureLayer::Network: return Target::Network;
    case HttpFailureLayer::Business: return Target::Business;
    case HttpFailureLayer::Parse: return Target::Parse;
    default: return Target::None;
    }
}

using CoordinatorVideoEffectInterceptor = cohavora::media::SharedVideoEffectFrameInterceptor;

std::atomic<bool> g_frameTracePacketTrailerNextSession{false};

}

bool FrameTracePacketTrailerEnabledForNextSession() noexcept {
    return g_frameTracePacketTrailerNextSession.load(std::memory_order_acquire);
}

void SetFrameTracePacketTrailerEnabledForNextSession(bool enabled) noexcept {
    g_frameTracePacketTrailerNextSession.store(enabled, std::memory_order_release);
}

livekit::SignalOptions ProductionMeetingSignalOptions(
        bool allowInsecureTransport) {
    livekit::SignalOptions options;
    options.auto_subscribe = false;
    options.adaptive_stream = true;
    // Protect WAN/proxy sessions against >10s transient signaling/ICE stalls.
    options.connect_timeout = std::chrono::seconds(15);
    options.reconnect_timeout = std::chrono::seconds(15);
    options.timeouts.peer_connection = std::chrono::seconds(25);
    options.timeouts.negotiation = std::chrono::seconds(25);
    options.timeouts.publish = std::chrono::seconds(25);
    options.timeouts.reconnect_attempt = std::chrono::seconds(35);
    options.timeouts.reconnect_total = std::chrono::seconds(90);
    // Recover from transient pre-upgrade proxy/WAN socket drops when endpoint validation holds.
    options.initial_connect_retries = 2;
    options.allow_insecure_transport = allowInsecureTransport;
    return options;
}

InitialMediaState MeetingCoordinator::resolveInitialMediaState(
        const std::string &metadata,
        const MediaPreferences &preferences) {
    return mc_detail::ResolveInitialMediaState(metadata, preferences);
}

// ----------------------------------------------------
// MeetingCoordinator implementation
// ----------------------------------------------------

std::shared_ptr<MeetingCoordinator> MeetingCoordinator::create(QObject *parent) {
    return std::make_shared<MeetingCoordinator>(parent);
}

MeetingCoordinator::MeetingCoordinator(QObject *parent)
    : MeetingCoordinator(SessionManager::instance(),
                         makeDefaultAdmissionBackend(SessionManager::instance()),
                         parent) {
}

MeetingCoordinator::AdmissionBackend MeetingCoordinator::makeDefaultAdmissionBackend(
    SessionManager &sessionManager) {
    AdmissionBackend backend;
    backend.joinMeeting = [&sessionManager](const QString &meetingId,
                                            const QString &password,
                                            ResultCallback<bool> callback) {
        sessionManager.httpClient().joinMeeting(meetingId, password, std::move(callback));
    };
    backend.getMeetingToken = [&sessionManager](const QString &meetingId,
                                                ResultCallback<LiveKitAuthInfo> callback) {
        sessionManager.httpClient().getMeetingToken(meetingId, std::move(callback));
    };
    backend.createImmediateMeeting = [&sessionManager](const QString &title,
                                                       int durationSeconds,
                                                       ResultCallback<LiveKitAuthInfo> callback) {
        sessionManager.httpClient().createImmediateMeeting(title, durationSeconds, std::move(callback));
    };
    backend.leaveMeeting = [&sessionManager](const QString &meetingId,
                                             ResultCallback<bool> callback) {
        if (sessionManager.isLocalOnlyGuestSession()) {
            if (callback) callback(true, true, {});
            return;
        }
        sessionManager.httpClient().leaveMeeting(meetingId, std::move(callback));
    };
    backend.endMeeting = [&sessionManager](const QString &meetingId,
                                           ResultCallback<bool> callback) {
        sessionManager.httpClient().endMeeting(meetingId, std::move(callback));
    };
    backend.joinMeetingWithContext = [&sessionManager](const QString &meetingId,
        const QString &password, ResultCallback<bool> callback, HttpRequestContext context) {
        sessionManager.httpClient().joinMeeting(meetingId, password,
            std::move(callback), std::move(context));
    };
    backend.getMeetingTokenWithContext = [&sessionManager](const QString &meetingId,
        ResultCallback<LiveKitAuthInfo> callback, HttpRequestContext context) {
        sessionManager.httpClient().getMeetingToken(meetingId,
            std::move(callback), std::move(context));
    };
    backend.createImmediateMeetingWithContext = [&sessionManager](const QString &title,
        int durationSeconds, ResultCallback<LiveKitAuthInfo> callback, HttpRequestContext context) {
        sessionManager.httpClient().createImmediateMeeting(title, durationSeconds,
            std::move(callback), std::move(context));
    };
    backend.leaveMeetingWithContext = [&sessionManager](const QString &meetingId,
        ResultCallback<bool> callback, HttpRequestContext context) {
        if (sessionManager.isLocalOnlyGuestSession()) {
            if (callback) callback(true, true, {});
            return;
        }
        sessionManager.httpClient().leaveMeeting(meetingId,
            std::move(callback), std::move(context));
    };
    backend.endMeetingWithContext = [&sessionManager](const QString &meetingId,
        ResultCallback<bool> callback, HttpRequestContext context) {
        sessionManager.httpClient().endMeeting(meetingId,
            std::move(callback), std::move(context));
    };
    backend.setMeetingHost = [&sessionManager](const QString &meetingId,
        const QString &hostUserId, ResultCallback<bool> callback, HttpRequestContext context) {
        sessionManager.httpClient().setMeetingHost(meetingId, hostUserId,
            std::move(callback), std::move(context));
    };
    backend.joinMeetingForCredentialsWithContext = [&sessionManager](const QString &meetingId,
        const QString &password, ResultCallback<LiveKitAuthInfo> callback, HttpRequestContext context) {
        sessionManager.httpClient().joinMeetingWithCredentials(meetingId, password,
            std::move(callback), std::move(context));
    };
    return backend;
}

MeetingCoordinator::MeetingCoordinator(SessionManager &sessionManager,
                                       AdmissionBackend admissionBackend,
                                       QObject *parent)
    : QObject(parent)
    , _sessionManager(sessionManager)
    , _admissionBackend(std::move(admissionBackend)) {
    livekit::RegisterDesktopMediaProviders();
    _uiGate = QtCallbackGate<MeetingCoordinator>::Create(this);
    _sessionUiGate = QtCallbackGate<MeetingCoordinator>::Create(this);
    (void)SessionShutdownService::Instance();
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
    (void)SessionShutdownService::Instance().Submit([] {
        (void)livekit::QuerySystemAudioCapabilities();
    });
#endif
    qRegisterMetaType<livekit::RoomDisconnectReason>("livekit::RoomDisconnectReason");
    qRegisterMetaType<livekit::EncryptionState>("livekit::EncryptionState");
    qRegisterMetaType<livekit::TrackPublication::SubscriptionError>("livekit::TrackPublication::SubscriptionError");
    qRegisterMetaType<MeetingRoomInfo>("OpenMeeting::MeetingRoomInfo");
    qRegisterMetaType<MeetingTranscriptItem>("OpenMeeting::MeetingTranscriptItem");
    qRegisterMetaType<ScreenShareAudioOutputsSnapshot>("OpenMeeting::ScreenShareAudioOutputsSnapshot");
    qRegisterMetaType<livekit::ParticipantPermission>("livekit::ParticipantPermission");
    qRegisterMetaType<std::shared_ptr<livekit::TextStreamReader>>("std::shared_ptr<livekit::TextStreamReader>");
    qRegisterMetaType<std::shared_ptr<livekit::ByteStreamReader>>("std::shared_ptr<livekit::ByteStreamReader>");
    qRegisterMetaType<std::shared_ptr<livekit::RemoteDataTrack>>("std::shared_ptr<livekit::RemoteDataTrack>");
    qRegisterMetaType<cohavora::danmaku::DanmakuLaunchedItem>("cohavora::danmaku::DanmakuLaunchedItem");
    qRegisterMetaType<cohavora::danmaku::DanmakuSendInput>("cohavora::danmaku::DanmakuSendInput");
    qRegisterMetaType<cohavora::poll::PollManageAction>("cohavora::poll::PollManageAction");
    qRegisterMetaType<cohavora::poll::PollExportFormat>("cohavora::poll::PollExportFormat");

    cohavora::plugin::PluginHost::Instance().RegisterBuiltinPlugins();
    const std::string resolvedModelPacksDir =
        cohavora::plugin::ResolveVisionModelPacksDirectory(
            (QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
             + QStringLiteral("/model_packs")).toStdString());
    const QString modelPacksDir = QString::fromStdString(resolvedModelPacksDir);
    cohavora::plugin::ConfigureVisionPackEnvironmentForDirectory(resolvedModelPacksDir);
    if (QDir(modelPacksDir).exists()) {
        const std::string dirStr = modelPacksDir.toStdString();
        const QPointer<MeetingCoordinator> weakSelf(this);
        QThreadPool::globalInstance()->start([weakSelf, dirStr]() {
            (void)cohavora::plugin::ModelPackManager::Instance().RegisterPackDirectory(dirStr, false);
            if (weakSelf) {
                QMetaObject::invokeMethod(
                    weakSelf,
                    [weakSelf]() {
                        if (weakSelf) {
                            emit weakSelf->mediaPluginCatalogChanged();
                        }
                    },
                    Qt::QueuedConnection);
            }
        });
    }
    _videoEffectController = std::make_shared<cohavora::plugin::VideoEffectController>();
    const auto &initPrefs = _sessionManager.mediaPreferences();
    if (!initPrefs.videoEffectConfigJson.trimmed().isEmpty()) {
        std::string err;
        (void)_videoEffectController->SetConfigJson(
            initPrefs.videoEffectConfigJson.toStdString(), &err);
        auto migrated = _videoEffectController->GetConfig();
        bool changed = false;
        if (migrated.beauty.enabled && migrated.beauty.IsIdentity()) {
            migrated.beauty.enabled = false;
            changed = true;
        }
        if (migrated.reshape.enabled && migrated.reshape.IsIdentity()) {
            migrated.reshape.enabled = false;
            changed = true;
        }
        if (changed) {
            _videoEffectController->SetConfig(migrated);
        }
    }
    _videoEffectPipeline = std::make_shared<cohavora::plugin::VideoEffectPipeline>(_videoEffectController);
    _videoEffectPipeline->SetRenderer(std::make_shared<cohavora::plugin::DesktopGpuEffectRendererAdapter>());

    _localAudioSource = std::make_shared<livekit::AudioSource>(48000, 2);
    _lastAppliedNoiseSuppression = initPrefs.noiseSuppression;
    _lastAppliedNoiseSuppressionMode = initPrefs.noiseSuppressionMode;
    _lastAppliedAudioDenoisePluginId = initPrefs.audioDenoisePluginId;
    _lastAppliedAudioDenoiseOptionsJson = initPrefs.audioDenoiseOptionsJson;
    _localVideoSource = std::make_shared<livekit::VideoSource>(1280, 720);
    ensureVideoEffectPipelineAttached();

    _attachments.initialize();

    // Global account state is adjudicated uniformly by SessionManager. Do not emit meetingLeft here
    // so MeetingRoomWindow does not continue calling business HTTP APIs via the normal leave flow.
    connect(&_sessionManager, &SessionManager::sessionInvalidated,
            this, [this](SessionInvalidationReason reason) {
                handleSessionInvalidated(reason);
            }, Qt::QueuedConnection);
    connect(&_sessionManager, &SessionManager::preferencesChanged,
            this, [this](const MediaPreferences &prefs) {
                applyContinuousStatsSamplingPreference(prefs.enableContinuousStatsSampling);
                if (prefs.noiseSuppression != _lastAppliedNoiseSuppression ||
                    prefs.noiseSuppressionMode != _lastAppliedNoiseSuppressionMode ||
                    prefs.audioDenoisePluginId != _lastAppliedAudioDenoisePluginId ||
                    prefs.audioDenoiseOptionsJson != _lastAppliedAudioDenoiseOptionsJson) {
                    _lastAppliedNoiseSuppression = prefs.noiseSuppression;
                    _lastAppliedNoiseSuppressionMode = prefs.noiseSuppressionMode;
                    _lastAppliedAudioDenoisePluginId = prefs.audioDenoisePluginId;
                    _lastAppliedAudioDenoiseOptionsJson = prefs.audioDenoiseOptionsJson;
                    if (_localAudioSource) {
                        const auto nsMode = prefs.noiseSuppression
                            ? prefs.noiseSuppressionMode
                            : livekit::NoiseSuppressionMode::Off;
                        const std::string nsOptions = prefs.audioDenoiseOptionsJson.trimmed().isEmpty()
                            ? std::string("{}")
                            : prefs.audioDenoiseOptionsJson.trimmed().toStdString();
                        _localAudioSource->ConfigureNoiseSuppression(
                            nsMode,
                            prefs.audioDenoisePluginId.trimmed().toStdString(),
                            nsOptions,
                            requiresEncryption());
                    }
                }
            });
    connect(&_sessionManager, &SessionManager::loggedOut, this, [this]() {
        if (!_sessionManager.isSessionInvalidating())
            handleSessionInvalidated(SessionInvalidationReason::UserLogout);
    });
}

MeetingCoordinator::~MeetingCoordinator() {
    _uiGate->Revoke();
    _sessionUiGate->Revoke();
    _remoteAudio->retire();
    invalidateAdmission();
    stopRoomSession();
}

QString MeetingCoordinator::stateString() const {
    switch (_state) {
        case MeetingState::Idle: return QCoreApplication::translate("MeetingUI", "Not Ready / Idle");
        case MeetingState::Validating: return QCoreApplication::translate("MeetingUI", "Checking Access");
        case MeetingState::FetchingCredentials: return QCoreApplication::translate("MeetingUI", "Fetching Credentials");
        case MeetingState::ConnectingRoom: return QCoreApplication::translate("MeetingUI", "Connecting to Room");
        case MeetingState::StartingLocalMedia: return QCoreApplication::translate("MeetingUI", "Starting Local Media");
        case MeetingState::InMeeting: return QCoreApplication::translate("MeetingUI", "In Meeting");
        case MeetingState::Reconnecting: return QCoreApplication::translate("MeetingUI", "Reconnecting");
        case MeetingState::Leaving: return QCoreApplication::translate("MeetingUI", "Leaving and Cleaning Up");
        case MeetingState::Failed: return QCoreApplication::translate("MeetingUI", "Operation Failed");
    }
    return QCoreApplication::translate("MeetingUI", "Unknown State");
}

bool MeetingCoordinator::isHost() const {
    QString myUserId = _sessionManager.userId();
    if (myUserId.isEmpty()) return false;
    return myUserId == _meetingDetail.effectiveHostUserId();
}

bool MeetingCoordinator::isCoHost() const {
    QString myUserId = _sessionManager.userId();
    if (myUserId.isEmpty()) return false;
    return _meetingDetail.isCoHostUser(myUserId);
}

bool MeetingCoordinator::canModerateParticipant(const QString &targetUserId) const {
    return mc_detail::CanModerateParticipant(_meetingDetail, _sessionManager.userId(), targetUserId);
}

bool MeetingCoordinator::canPublishLocalTrackSource(livekit::TrackSource source) const {
    const auto local = _room ? _room->local_participant() : nullptr;
    if (!local) return true;
    if (!local->permission().AllowsTrackSource(source)) {
        return false;
    }
    for (const auto &[_, info] : _roster.participants) {
        if (info.isLocal) {
            if (!info.permissions.AllowsTrackSource(source)) {
                return false;
            }
            break;
        }
    }
    return mc_detail::MetadataAllowsPublication(
        _meetingDetail, _currentMeetingId, _sessionManager.userId(), source);
}

bool MeetingCoordinator::canPublishMicrophone() const {
    return canPublishLocalTrackSource(livekit::TrackSource::Microphone);
}

bool MeetingCoordinator::canPublishCamera() const {
    return canPublishLocalTrackSource(livekit::TrackSource::Camera);
}

bool MeetingCoordinator::authorizeInboundModerationOnUiThread(
    bool originIsServer,
    const QString &senderIdentity,
    const QString &claimedOperatorId,
    const QString &targetIdentity,
    int actionKind) const {
    return mc_detail::AuthorizeMeetingAction(_meetingDetail, originIsServer,
        senderIdentity, claimedOperatorId, targetIdentity, actionKind);
}

uint64_t MeetingCoordinator::beginAdmission(AdmissionStage stage) {
    if (!_admissionTelemetry.terminal) {
        const QPointer<MeetingCoordinator> owner(this);
        const auto previous = _admissionGeneration;
        finishAdmissionTelemetry(
            _admissionTelemetry.generation,
            livekit::telemetry::OperationOutcome::Cancelled);
        if (!owner || owner->_admissionGeneration != previous) return 0;
    }
    ++_admissionGeneration;
    _admissionStage = stage;
    _latestTelemetrySnapshot.reset();
    _detachedPreRoomTelemetryProjection.clear();
    _admissionTelemetry = AdmissionTelemetryRecord{};
    _admissionTelemetry.generation = _admissionGeneration;
    _admissionTelemetry.sessionGeneration = NextMeetingSessionGeneration();
    _admissionTelemetry.diagnosticOperationId =
        QUuid::createUuid().toString(QUuid::Id128);
    _admissionTelemetry.anonymousSessionId =
        QUuid::createUuid().toString(QUuid::Id128);
    {
        auto context = diagnosticContext();
        context.session_generation = _admissionTelemetry.sessionGeneration;
        context.has_session_generation = true;
        context.parent_operation_id.Assign(_admissionTelemetry.diagnosticOperationId.toStdString());
        if (_joinTiming) _joinTiming->Bind(context);
        if (_pageTiming) _pageTiming->Bind(context);
    }
    _admissionTelemetry.startedAt = std::chrono::steady_clock::now();
    _admissionTelemetry.terminal = false;
    _admissionTelemetry.stabilityLedger =
        livekit::telemetry::InstalledStabilityLedger();
    if (_admissionTelemetry.stabilityLedger) {
        _admissionTelemetry.stabilitySessionId =
            _admissionTelemetry.stabilityLedger->BeginSession(
                _admissionTelemetry.anonymousSessionId.toStdString());
    }
    livekit::diagnostic::Event event;
    event.kind = livekit::diagnostic::EventKind::AdmissionStarted;
    event.thread_role = livekit::diagnostic::ThreadRole::Ui;
    event.context.operation_id.Assign(
        _admissionTelemetry.diagnosticOperationId.toStdString());
    event.context.anonymous_session_id.Assign(
        _admissionTelemetry.anonymousSessionId.toStdString());
    event.context.session_generation = _admissionTelemetry.sessionGeneration;
    event.context.has_session_generation = true;
    event.stage = stage == AdmissionStage::Joining
        ? livekit::diagnostic::Stage::Joining
        : stage == AdmissionStage::Creating
            ? livekit::diagnostic::Stage::Creating
            : livekit::diagnostic::Stage::StartingRoom;
    const auto generation = _admissionGeneration;
    livekit::diagnostic::EmitBusinessEvent(event);
    return generation;
}

HttpRequestContext MeetingCoordinator::admissionHttpContext() const {
    return {_admissionTelemetry.anonymousSessionId,
            _admissionTelemetry.diagnosticOperationId,
            _admissionEncryption.mode == livekit::MeetingEncryptionMode::Required};
}

livekit::diagnostic::Context MeetingCoordinator::diagnosticContext() const {
    livekit::diagnostic::Context context;
    context.anonymous_session_id.Assign(
        _admissionTelemetry.anonymousSessionId.toStdString());
    if (_nextSessionGeneration != 0) {
        context.session_generation = _nextSessionGeneration;
        context.has_session_generation = true;
    }
    return context;
}

uint64_t MeetingCoordinator::invalidateAdmission() {
    _hostTransferPending = false;
    _endMeetingPending = false;
    cancelEncryptionRecovery();
    _admissionEncryption.Revoke();
    if (!_admissionTelemetry.terminal) {
        const QPointer<MeetingCoordinator> owner(this);
        const auto previous = _admissionGeneration;
        finishAdmissionTelemetry(
            _admissionTelemetry.generation,
            livekit::telemetry::OperationOutcome::Cancelled);
        if (!owner || owner->_admissionGeneration != previous) return 0;
    }
    ++_admissionGeneration;
    _admissionStage = AdmissionStage::None;
    return _admissionGeneration;
}

bool MeetingCoordinator::canBeginAdmission() const {
    return _admissionStage == AdmissionStage::None ||
           _admissionStage == AdmissionStage::Consumed;
}

bool MeetingCoordinator::isAdmissionCurrent(uint64_t generation,
                                            AdmissionStage stage) const {
    return !_sessionInvalidated && !_sessionManager.isSessionInvalidating() &&
           _admissionGeneration == generation &&
           _admissionStage == stage;
}

void MeetingCoordinator::setState(MeetingState s, const QString &detail) {
    if (_state != s) {
        if (s != MeetingState::InMeeting) stopRemoteControl();
        if (s != MeetingState::InMeeting) cancelEncryptionRecovery();
        _state = s;
        emit stateChanged(_state, detail);
    }
}

void MeetingCoordinator::failEncryptionAdmission(const QString &detail) {
    const QPointer<MeetingCoordinator> owner(this);
    const auto generation = _admissionGeneration;
    const auto authGeneration = _sessionManager.authGeneration();
    // The meeting window only handles startup errors after a Failed state.
    // A preflight rejection must therefore retire its connecting presentation
    // before delivering the actionable reason, even though no Room was started.
    setState(MeetingState::Failed, detail);
    if (!owner || owner->_admissionGeneration != generation ||
        owner->_sessionManager.authGeneration() != authGeneration ||
        owner->_state != MeetingState::Failed || owner->_sessionInvalidated ||
        owner->_sessionManager.isSessionInvalidating()) return;
    emit owner->errorOccurred(QCoreApplication::translate("MeetingUI", "Encryption Error"), detail);
}

void MeetingCoordinator::joinMeetingAsync(const QString &meetingId,
                                         const QString &password,
                                         const QString &displayName,
                                         const MediaPreferences &prefs,
                                         livekit::MeetingEncryptionRequest encryption) {
    const QPointer<MeetingCoordinator> encryptionOwner(this);
    const auto secretCleanup = qScopeGuard([&, encryptionOwner] {
        if (!encryptionOwner || encryption.secret != encryptionOwner->_admissionEncryption.secret)
            encryption.Revoke();
    });
    if (_sessionInvalidated || _sessionManager.isSessionInvalidating()) {
        qInfo() << "[Coordinator] Ignore join request after session invalidation.";
        return;
    }
    if ((_state != MeetingState::Idle && _state != MeetingState::Failed) ||
        !canBeginAdmission()) {
        emit errorOccurred(QCoreApplication::translate("MeetingUI", "Join Error"), QCoreApplication::translate("MeetingUI", "A meeting operation is already in progress. Do not join again."));
        return;
    }

    const QString requestedMeetingId = meetingId;
    const QString requestedPassword = password;
    const QString requestedDisplayName = displayName;
    const uint64_t generation = prepareAdmission(AdmissionStage::Joining, prefs, encryption);
    if (!generation) return;
    _isDirectLiveKitConnection = false;
    QPointer<MeetingCoordinator> owner(this);

    _currentMeetingId = requestedMeetingId;
    _currentPassword = requestedPassword;
    _currentDisplayName = requestedDisplayName.isEmpty() ? _sessionManager.nickname() : requestedDisplayName;

    _roster.participants.clear();
    ensureLocalParticipant();
    updateParticipantListAndNotify();
    if (!owner || !owner->isAdmissionCurrent(generation, AdmissionStage::Joining)) {
        return;
    }

    owner->setState(MeetingState::Validating, QCoreApplication::translate("MeetingUI", "Checking meeting access..."));
    if (!owner || !owner->isAdmissionCurrent(generation, AdmissionStage::Joining)) {
        return;
    }

    auto handleJoinFailure = [owner, generation](const HttpError &err) {
        const QString detail = err.message;
        const QString message = detail.isEmpty()
            ? QCoreApplication::translate("MeetingUI", "The meeting does not exist or the password is incorrect") : detail;
        owner->_admissionStage = AdmissionStage::None;
        owner->finishAdmissionTelemetry(
            generation, livekit::telemetry::OperationOutcome::Failure);
        if (!owner || owner->_admissionGeneration != generation) return;
        owner->setState(MeetingState::Failed, detail);
        if (!owner || owner->_admissionGeneration != generation ||
            owner->_admissionStage != AdmissionStage::None) {
            return;
        }
        emit owner->errorOccurred(QCoreApplication::translate("MeetingUI", "Meeting Authentication Failed"), message);
    };

    auto completeWithCredentials = [owner, generation](const LiveKitAuthInfo &auth) {
        if (!owner->_sessionManager.applyRoomEncryptionPolicy(auth.e2eeRequired, owner->_admissionEncryption)) {
            const QString leaveMeetingId = !auth.meetingId.isEmpty()
                ? auth.meetingId
                : owner->_currentMeetingId;
            owner->notifyBackendLeaveBestEffort(
                leaveMeetingId, owner->admissionHttpContext(), owner->_nextSessionGeneration);
            if (!owner || owner->_admissionGeneration != generation) return;
            owner->_admissionStage = AdmissionStage::None;
            owner->finishAdmissionTelemetry(generation, livekit::telemetry::OperationOutcome::Failure);
            if (!owner || owner->_admissionGeneration != generation) return;
            owner->setState(MeetingState::Failed, QCoreApplication::translate("MeetingUI",
                "Unable to confirm encryption policy or obtain the required meeting key."));
            return;
        }
        // Phase 3: Start LiveKit room connection and media publishing
        const QString url = auth.url;
        const QString token = auth.token;
        owner->_admissionStage = AdmissionStage::ReadyToStart;
        owner->startRoomSession(url, token, generation);
    };

    auto fetchFallbackToken = [owner, generation, requestedMeetingId, completeWithCredentials]() {
        // Phase 2: Exchange for LiveKit access token and gateway URL when join_meeting omits inline credentials
        owner->_admissionStage = AdmissionStage::FetchingToken;
        livekit::diagnostic::Event stageEvent;
        stageEvent.kind = livekit::diagnostic::EventKind::AdmissionStageChanged;
        stageEvent.thread_role = livekit::diagnostic::ThreadRole::Ui;
        stageEvent.context.operation_id.Assign(
            owner->_admissionTelemetry.diagnosticOperationId.toStdString());
        stageEvent.context.anonymous_session_id.Assign(
            owner->_admissionTelemetry.anonymousSessionId.toStdString());
        stageEvent.stage = livekit::diagnostic::Stage::FetchingToken;
        livekit::diagnostic::EmitBusinessEvent(stageEvent);
        owner->setState(MeetingState::FetchingCredentials,
                        QCoreApplication::translate("MeetingUI", "Requesting an audio/video session token..."));
        if (!owner || !owner->isAdmissionCurrent(generation, AdmissionStage::FetchingToken)) {
            return;
        }
        const HttpRequestContext rollbackContext = owner->admissionHttpContext();
        ResultCallback<LiveKitAuthInfo> tokenReceived =
            [owner, generation, requestedMeetingId, rollbackContext, completeWithCredentials](
                bool tokenOk,
                const LiveKitAuthInfo &auth,
                const HttpError &tokenErr) {
            if (!owner) {
                return;
            }
            if (!owner->isAdmissionCurrent(generation, AdmissionStage::FetchingToken)) {
                const QString lateMeetingId = !auth.meetingId.trimmed().isEmpty()
                    ? auth.meetingId.trimmed()
                    : requestedMeetingId.trimmed();
                const bool sameActive = !lateMeetingId.isEmpty() &&
                    owner->_currentMeetingId.trimmed() == lateMeetingId &&
                    (owner->_admissionStage != AdmissionStage::None ||
                     (owner->_state != MeetingState::Idle &&
                      owner->_state != MeetingState::Failed &&
                      owner->_state != MeetingState::Leaving));
                if (tokenOk && !lateMeetingId.isEmpty() && !sameActive) {
                    owner->notifyBackendLeaveBestEffort(
                        lateMeetingId, rollbackContext, owner->_nextSessionGeneration);
                }
                return;
            }
            if (!tokenOk || auth.url.isEmpty() || auth.token.isEmpty()) {
                const QString detail = tokenErr.message;
                const QString message = detail.isEmpty()
                    ? QCoreApplication::translate("MeetingUI", "Unable to obtain LiveKit room credentials") : detail;
                owner->_admissionStage = AdmissionStage::None;
                owner->finishAdmissionTelemetry(
                    generation, livekit::telemetry::OperationOutcome::Failure);
                if (!owner || owner->_admissionGeneration != generation) return;
                owner->setState(MeetingState::Failed, detail);
                if (!owner || owner->_admissionGeneration != generation ||
                    owner->_admissionStage != AdmissionStage::None) {
                    return;
                }
                emit owner->errorOccurred(QCoreApplication::translate("MeetingUI", "Unable to Obtain Credentials"), message);
                return;
            }
            completeWithCredentials(auth);
        };
        if (owner->_admissionBackend.getMeetingTokenWithContext)
            owner->_admissionBackend.getMeetingTokenWithContext(
                requestedMeetingId, std::move(tokenReceived), owner->admissionHttpContext());
        else
            owner->_admissionBackend.getMeetingToken(
                requestedMeetingId, std::move(tokenReceived));
    };

    // Phase 1: Authenticate password and meeting validity with the backend (consuming inline LiveKit credentials when present)
    const HttpRequestContext joinRollbackContext = owner->admissionHttpContext();
    if (owner->_admissionBackend.joinMeetingForCredentialsWithContext) {
        ResultCallback<LiveKitAuthInfo> joinedWithCredentials =
            [owner, generation, requestedMeetingId, joinRollbackContext, handleJoinFailure, completeWithCredentials, fetchFallbackToken](
                bool ok, const LiveKitAuthInfo &auth, const HttpError &err) {
            if (!owner) {
                return;
            }
            if (!owner->isAdmissionCurrent(generation, AdmissionStage::Joining)) {
                const QString lateMeetingId = !auth.meetingId.trimmed().isEmpty()
                    ? auth.meetingId.trimmed()
                    : requestedMeetingId.trimmed();
                const bool sameActive = !lateMeetingId.isEmpty() &&
                    owner->_currentMeetingId.trimmed() == lateMeetingId &&
                    (owner->_admissionStage != AdmissionStage::None ||
                     (owner->_state != MeetingState::Idle &&
                      owner->_state != MeetingState::Failed &&
                      owner->_state != MeetingState::Leaving));
                if (ok && !lateMeetingId.isEmpty() && !sameActive) {
                    owner->notifyBackendLeaveBestEffort(
                        lateMeetingId, joinRollbackContext, owner->_nextSessionGeneration);
                }
                return;
            }
            if (!ok) {
                handleJoinFailure(err);
                return;
            }
            if (!auth.url.isEmpty() && !auth.token.isEmpty()) {
                completeWithCredentials(auth);
                return;
            }
            fetchFallbackToken();
        };
        owner->_admissionBackend.joinMeetingForCredentialsWithContext(requestedMeetingId,
            requestedPassword, std::move(joinedWithCredentials), owner->admissionHttpContext());
        return;
    }

    ResultCallback<bool> joined =
                [owner, generation, requestedMeetingId, joinRollbackContext, handleJoinFailure, fetchFallbackToken](bool ok, bool, const HttpError &err) {
        if (!owner) {
            return;
        }
        if (!owner->isAdmissionCurrent(generation, AdmissionStage::Joining)) {
            const QString lateMeetingId = requestedMeetingId.trimmed();
            const bool sameActive = !lateMeetingId.isEmpty() &&
                owner->_currentMeetingId.trimmed() == lateMeetingId &&
                (owner->_admissionStage != AdmissionStage::None ||
                 (owner->_state != MeetingState::Idle &&
                  owner->_state != MeetingState::Failed &&
                  owner->_state != MeetingState::Leaving));
            if (ok && !lateMeetingId.isEmpty() && !sameActive) {
                owner->notifyBackendLeaveBestEffort(
                    lateMeetingId, joinRollbackContext, owner->_nextSessionGeneration);
            }
            return;
        }
        if (!ok) {
            handleJoinFailure(err);
            return;
        }
        fetchFallbackToken();
    };
    if (owner->_admissionBackend.joinMeetingWithContext)
        owner->_admissionBackend.joinMeetingWithContext(requestedMeetingId,
            requestedPassword, std::move(joined), owner->admissionHttpContext());
    else
        owner->_admissionBackend.joinMeeting(requestedMeetingId,
            requestedPassword, std::move(joined));
}

void MeetingCoordinator::createAndJoinQuickMeetingAsync(const QString &title,
                                                       int durationSeconds,
                                                       const MediaPreferences &prefs,
                                         livekit::MeetingEncryptionRequest encryption) {
    const QPointer<MeetingCoordinator> encryptionOwner(this);
    const auto secretCleanup = qScopeGuard([&, encryptionOwner] {
        if (!encryptionOwner || encryption.secret != encryptionOwner->_admissionEncryption.secret)
            encryption.Revoke();
    });
    if (_sessionInvalidated || _sessionManager.isSessionInvalidating()) {
        qInfo() << "[Coordinator] Ignore quick-meeting request after session invalidation.";
        return;
    }
    if ((_state != MeetingState::Idle && _state != MeetingState::Failed) ||
        !canBeginAdmission()) {
        emit errorOccurred(QCoreApplication::translate("MeetingUI", "Create Error"), QCoreApplication::translate("MeetingUI", "A meeting operation is already active"));
        return;
    }

    const QString requestedTitle = title;
    const int requestedDurationSeconds = durationSeconds;
    const uint64_t generation = prepareAdmission(AdmissionStage::Creating, prefs, encryption);
    if (!generation) return;
    _isDirectLiveKitConnection = false;
    QPointer<MeetingCoordinator> owner(this);

    _currentDisplayName = _sessionManager.nickname();

    _roster.participants.clear();
    ensureLocalParticipant();
    updateParticipantListAndNotify();
    if (!owner || !owner->isAdmissionCurrent(generation, AdmissionStage::Creating)) {
        return;
    }

    owner->setState(MeetingState::Validating, QCoreApplication::translate("MeetingUI", "Creating an instant meeting..."));
    if (!owner || !owner->isAdmissionCurrent(generation, AdmissionStage::Creating)) {
        return;
    }

    const HttpRequestContext createRollbackContext = owner->admissionHttpContext();
    ResultCallback<LiveKitAuthInfo> created =
                  [owner, generation, requestedTitle, createRollbackContext](bool ok,
                                                      const LiveKitAuthInfo &auth,
                                                      const HttpError &err) {
        if (!owner) {
            return;
        }
        if (!owner->isAdmissionCurrent(generation, AdmissionStage::Creating)) {
            const QString lateMeetingId = auth.meetingId.trimmed();
            const bool sameActive = !lateMeetingId.isEmpty() &&
                owner->_currentMeetingId.trimmed() == lateMeetingId &&
                (owner->_admissionStage != AdmissionStage::None ||
                 (owner->_state != MeetingState::Idle &&
                  owner->_state != MeetingState::Failed &&
                  owner->_state != MeetingState::Leaving));
            if (ok && !lateMeetingId.isEmpty() && !sameActive) {
                owner->notifyBackendLeaveBestEffort(
                    lateMeetingId, createRollbackContext, owner->_nextSessionGeneration);
            }
            return;
        }
        if (!ok || auth.url.isEmpty() || auth.token.isEmpty()) {
            const QString detail = err.message;
            const QString message = detail.isEmpty()
                ? QCoreApplication::translate("MeetingUI", "The server could not allocate a meeting room") : detail;
            owner->_admissionStage = AdmissionStage::None;
            owner->finishAdmissionTelemetry(
                generation, livekit::telemetry::OperationOutcome::Failure);
            if (!owner || owner->_admissionGeneration != generation) return;
            owner->setState(MeetingState::Failed, detail);
            if (!owner || owner->_admissionGeneration != generation ||
                owner->_admissionStage != AdmissionStage::None) {
                return;
            }
            emit owner->errorOccurred(QCoreApplication::translate("MeetingUI", "Unable to Create Instant Meeting"), message);
            return;
        }

        if (!owner->_sessionManager.applyRoomEncryptionPolicy(auth.e2eeRequired, owner->_admissionEncryption)) {
            owner->notifyBackendLeaveBestEffort(
                auth.meetingId, owner->admissionHttpContext(), owner->_nextSessionGeneration);
            if (!owner || owner->_admissionGeneration != generation) return;
            owner->_admissionStage = AdmissionStage::None;
            owner->finishAdmissionTelemetry(generation, livekit::telemetry::OperationOutcome::Failure);
            if (!owner || owner->_admissionGeneration != generation) return;
            owner->setState(MeetingState::Failed, QCoreApplication::translate("MeetingUI",
                "Unable to confirm encryption policy or obtain the required meeting key."));
            return;
        }
        const QString meetingId = auth.meetingId;
        const QString url = auth.url;
        const QString token = auth.token;
        const QString userId = owner->_sessionManager.userId();
        owner->_admissionStage = AdmissionStage::ReadyToStart;
        owner->_currentMeetingId = meetingId;
        owner->_meetingDetail.meetingId = meetingId;
        owner->_meetingDetail.meetingName = requestedTitle;
        owner->_meetingDetail.hostUserId = userId;
        owner->_meetingDetail.creatorUserId = userId;
        const MeetingDetail detailSnapshot = owner->_meetingDetail;
        emit owner->meetingDetailUpdated(detailSnapshot);
        if (!owner || !owner->isAdmissionCurrent(generation, AdmissionStage::ReadyToStart)) {
            return;
        }

        MeetingUI::LogToConsole(MeetingUI::LogCategory::General, "MEETING_ID",
            QCoreApplication::translate("MeetingUI", "Instant meeting created! Meeting ID: %1 (others can join using this 9-digit ID)").arg(meetingId));

        owner->startRoomSession(url, token, generation);
    };
    if (owner->_admissionBackend.createImmediateMeetingWithContext)
        owner->_admissionBackend.createImmediateMeetingWithContext(
            requestedTitle, requestedDurationSeconds, std::move(created),
            owner->admissionHttpContext());
    else
        owner->_admissionBackend.createImmediateMeeting(
            requestedTitle, requestedDurationSeconds, std::move(created));
}

void MeetingCoordinator::connectDirectlyAsync(const QString &url,
                                             const QString &token,
                                             const QString &meetingId,
                                             const QString &displayName,
                                             const MediaPreferences &prefs,
                                         livekit::MeetingEncryptionRequest encryption) {
    const QPointer<MeetingCoordinator> encryptionOwner(this);
    const auto secretCleanup = qScopeGuard([&, encryptionOwner] {
        if (!encryptionOwner || encryption.secret != encryptionOwner->_admissionEncryption.secret)
            encryption.Revoke();
    });
    if (!invalidateAdmission()) return;
    if (_sessionInvalidated || _sessionManager.isSessionInvalidating()) {
        qInfo() << "[Coordinator] Ignore direct-connect request after session invalidation.";
        return;
    }
    const QString requestedUrl = url;
    const QString requestedToken = token;
    const uint64_t generation = prepareAdmission(AdmissionStage::ReadyToStart, prefs, encryption);
    if (!generation) return;
    _isDirectLiveKitConnection = true;
    QPointer<MeetingCoordinator> owner(this);
    _currentMeetingId = meetingId;
    _currentDisplayName = displayName;

    _roster.participants.clear();
    ensureLocalParticipant();
    updateParticipantListAndNotify();
    if (!owner || !owner->isAdmissionCurrent(generation, AdmissionStage::ReadyToStart)) {
        return;
    }

    owner->startRoomSession(requestedUrl, requestedToken, generation);
}

bool MeetingCoordinator::canRecoverEncryptionKey() const {
    return !_sessionInvalidated && !_sessionManager.isSessionInvalidating() &&
        _state == MeetingState::InMeeting && _sessionRunning && _sessionRuntime &&
        _room && _roster.nativeRoomGeneration != 0 &&
        _admissionEncryption.mode == livekit::MeetingEncryptionMode::Required &&
        !_pendingEncryptionRecovery;
}

void MeetingCoordinator::cancelEncryptionRecovery() {
    _pendingEncryptionStatusRequest = 0;
    ++_encryptionRecoveryOperation;
    if (auto pending = std::exchange(_pendingEncryptionRecovery, {})) pending->Revoke();
}

void MeetingCoordinator::refreshEncryptionMediaStatus() {
    Q_ASSERT(QThread::currentThread() == thread());
    if (_pendingEncryptionStatusRequest || !canRecoverEncryptionKey()) return;
    const auto request = ++_nextEncryptionStatusRequest;
    _pendingEncryptionStatusRequest = request;
    const auto operation = _encryptionRecoveryOperation;
    const auto nativeGeneration = _roster.nativeRoomGeneration;
    const auto session = _sessionRuntime;
    const auto generation = session->generation();
    const bool queued = session->post([gate = _sessionUiGate, session, room = _room,
        request, operation, generation, nativeGeneration] {
        session->assertOnStrand();
        std::optional<livekit::MediaEncryptionStatus> status;
        if (session->acceptsDataOnStrand()) status = room->ReadMediaEncryptionStatus(nativeGeneration);
        gate->Post([request, operation, generation, nativeGeneration, status = std::move(status)](
            MeetingCoordinator* self) {
            if (self->_pendingEncryptionStatusRequest != request) return;
            self->_pendingEncryptionStatusRequest = 0;
            if (!status || !self->isCurrentSessionGenerationOnUiThread(generation) ||
                self->_roster.nativeRoomGeneration != nativeGeneration ||
                self->_encryptionRecoveryOperation != operation ||
                self->_state != MeetingState::InMeeting) return;
            emit self->encryptionMediaStatusChanged(*status);
        });
    });
    if (!queued) _pendingEncryptionStatusRequest = 0;
}

void MeetingCoordinator::recoverEncryptionKey(std::shared_ptr<livekit::MeetingSecretHandle> secret) {
    Q_ASSERT(QThread::currentThread() == thread());
    // A duplicate alias must not revoke the already queued operation.
    if (secret && secret == _pendingEncryptionRecovery) return;
    if (!secret || !secret->available() || _state != MeetingState::InMeeting ||
        !_sessionRunning || !_sessionRuntime || !_room || !_roster.nativeRoomGeneration ||
        _sessionInvalidated || _sessionManager.isSessionInvalidating() ||
        _admissionEncryption.mode != livekit::MeetingEncryptionMode::Required) {
        if (secret) secret->Revoke();
        emit encryptionKeyRecoveryFinished(false);
        return;
    }
    cancelEncryptionRecovery();
    _pendingEncryptionRecovery = secret;
    const auto operation = _encryptionRecoveryOperation;
    // Stop UI-owned chunk production before the strand installs a new key.
    // No fragment from an already started transfer may be sent under that key.
    const auto cancelledTransfers = _attachments.retireOutbound();
    QPointer<MeetingCoordinator> recoveryOwner(this);
    for (const auto& task : cancelledTransfers) {
        EmitTransferTerminal(diagnosticContext(), QString::fromStdString(task.media_type),
            livekit::diagnostic::TransferDirection::Send,
            livekit::diagnostic::Outcome::Cancelled,
            static_cast<std::uint64_t>((std::max)(std::int64_t{0}, task.total_size)));
        emit chatMessageSendFailed(
            QString::fromStdString(task.message_id),
            tr("Encryption changed; send the file again"));
        if (!recoveryOwner || _encryptionRecoveryOperation != operation ||
            _pendingEncryptionRecovery != secret || !_sessionRuntime) return;
    }
    const auto nativeGeneration = _roster.nativeRoomGeneration;
    const auto session = _sessionRuntime;
    const auto generation = session->generation();
    const auto room = _room;
    const bool queued = session->post([gate = _sessionUiGate, session, room,
        secret, operation, generation, nativeGeneration] {
        session->assertOnStrand();
        bool installed = false;
        if (session->acceptsDataOnStrand() && secret->available()) {
            try { installed = room->RecoverE2eeSharedKey(secret, nativeGeneration); }
            catch (...) { secret->Revoke(); }
        } else secret->Revoke();
        if (installed) {
            if (auto control = session->remoteControlOnStrand()) control->stop();
            session->inboundAssemblerOnStrand().OnEncryptionChanged();
            session->inboundTransferTicketsOnStrand().clear();
            session->inboundTextDedupOnStrand().clearAndShrink();
            if (auto board = session->whiteboardController())
                board->OnEncryptionChanged();
        }
        gate->Post([operation, generation, nativeGeneration, installed](MeetingCoordinator* self) {
            if (!self->isCurrentSessionGenerationOnUiThread(generation) ||
                self->_roster.nativeRoomGeneration != nativeGeneration ||
                self->_encryptionRecoveryOperation != operation ||
                self->_state != MeetingState::InMeeting) return;
            self->_pendingEncryptionRecovery.reset();
            QPointer<MeetingCoordinator> owner(self);
            const auto cancelledInbound = installed ? self->_attachments.retireInbound() : std::vector<QString>{};
            for (const auto& id : cancelledInbound) {
                emit self->chatMediaReceivingFailed(id, tr("Encryption changed; request the file again"));
                if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation) ||
                    owner->_roster.nativeRoomGeneration != nativeGeneration ||
                    owner->_encryptionRecoveryOperation != operation ||
                    owner->_state != MeetingState::InMeeting) return;
            }
            emit self->encryptionKeyRecoveryFinished(installed);
        });
    });
    if (!queued) {
        cancelEncryptionRecovery();
        emit encryptionKeyRecoveryFinished(false);
    }
}

void MeetingCoordinator::leaveMeetingAsync(bool endMeetingForAll, ResultCallback<bool> endResult) {
    if (!endMeetingForAll) {
        finishLeavingMeeting(false);
        return;
    }
    // The server transaction outlives local departure. Its result belongs to
    // the requesting account, not the Room/window that is being retired.
    if (_endMeetingPending || _hostTransferPending || _isDirectLiveKitConnection ||
        _sessionManager.isLocalOnlyGuestSession() || !isHost() ||
        (_state != MeetingState::InMeeting && _state != MeetingState::Reconnecting) ||
        _currentMeetingId.isEmpty() || !_sessionManager.isLoggedIn()) {
        if (endResult && !_sessionInvalidated && _sessionManager.isLoggedIn())
            endResult(false, false, {});
        return;
    }
    _endMeetingPending = true;
    QPointer<SessionManager> session(&_sessionManager);
    const auto authGeneration = _sessionManager.authGeneration();
    const auto generation = _admissionGeneration;
    const auto sessionGeneration = _nextSessionGeneration;
    const auto meetingId = _currentMeetingId;
    const auto context = admissionHttpContext();
    QPointer<MeetingCoordinator> owner(this);
    auto completed = [owner, session, authGeneration, sessionGeneration, meetingId, context,
                      delivered = std::make_shared<bool>(false), endResult = std::move(endResult)](
        bool ok, bool result, const HttpError &error) {
        if (std::exchange(*delivered, true)) return;
        livekit::diagnostic::Event event;
        event.kind = livekit::diagnostic::EventKind::MeetingBackendNotificationCompleted;
        event.thread_role = livekit::diagnostic::ThreadRole::Ui;
        event.context.anonymous_session_id.Assign(context.anonymousSessionId.toStdString());
        event.context.request_id.Assign(error.requestId.toStdString());
        event.route = livekit::diagnostic::Route::EndMeeting;
        event.outcome = ok ? livekit::diagnostic::Outcome::Success : livekit::diagnostic::Outcome::Failure;
        event.error_layer = DiagnosticLayer(error.failureLayer);
        event.http_status = error.httpStatus;
        event.network_error = error.networkError;
        event.business_code = error.businessCode;
        if (!ok) event.error_code = livekit::diagnostic::ErrorCode::Unknown;
        livekit::diagnostic::EmitBusinessEvent(event);
        if (!session || !session->isLoggedIn() || session->isSessionInvalidating() ||
            session->authGeneration() != authGeneration) return;
        if (endResult) {
            endResult(ok, result, error);
        } else if (!ok && owner && owner->_nextSessionGeneration == sessionGeneration &&
                   owner->_currentMeetingId == meetingId) {
            emit owner->errorOccurred(QCoreApplication::translate("MeetingUI", "End Meeting"),
                QCoreApplication::translate("MeetingUI", "Could not end the meeting. Please try again."));
        }
    };
    // A synchronous result can replace or delete this coordinator too.
    const auto contextualRequest = _admissionBackend.endMeetingWithContext;
    const auto request = _admissionBackend.endMeeting;
    if (contextualRequest)
        contextualRequest(meetingId, std::move(completed), context);
    else
        request(meetingId, std::move(completed));
    if (owner && owner->_admissionGeneration == generation &&
        owner->_nextSessionGeneration == sessionGeneration) owner->finishLeavingMeeting(true);
}

void MeetingCoordinator::notifyBackendLeaveBestEffort(
    const QString &meetingId,
    const HttpRequestContext &context,
    uint64_t sessionGeneration) {
    if (_isDirectLiveKitConnection || _sessionManager.isLocalOnlyGuestSession() ||
        meetingId.isEmpty() || _sessionInvalidated ||
        !_sessionManager.isLoggedIn() || _sessionManager.isSessionInvalidating()) {
        return;
    }
    auto notified = [context, sessionGeneration](bool ok, bool, const HttpError &error) {
        livekit::diagnostic::Event event;
        event.kind = livekit::diagnostic::EventKind::MeetingBackendNotificationCompleted;
        event.thread_role = livekit::diagnostic::ThreadRole::Ui;
        event.context.anonymous_session_id.Assign(context.anonymousSessionId.toStdString());
        event.context.parent_operation_id.Assign(context.parentOperationId.toStdString());
        event.context.request_id.Assign(error.requestId.toStdString());
        event.context.session_generation = sessionGeneration;
        event.context.has_session_generation = true;
        event.route = livekit::diagnostic::Route::LeaveMeeting;
        event.outcome = ok ? livekit::diagnostic::Outcome::Success
                           : livekit::diagnostic::Outcome::Failure;
        event.error_layer = DiagnosticLayer(error.failureLayer);
        event.http_status = error.httpStatus;
        event.network_error = error.networkError;
        event.business_code = error.businessCode;
        if (!ok) event.error_code = livekit::diagnostic::ErrorCode::Unknown;
        livekit::diagnostic::EmitBusinessEvent(event);
    };
    if (_admissionBackend.leaveMeetingWithContext) {
        _admissionBackend.leaveMeetingWithContext(meetingId, std::move(notified), context);
    } else if (_admissionBackend.leaveMeeting) {
        _admissionBackend.leaveMeeting(meetingId, std::move(notified));
    }
}

void MeetingCoordinator::finishLeavingMeeting(bool endedForAll) {
    // DeleteRoom can deliver OnDisconnected before the HTTP end response.
    // Preserve the admission generation owned by that cleanup continuation;
    // a second leave must not revoke its eventual Idle/meetingLeft delivery.
    if (_state == MeetingState::Leaving) return;
    const auto leaveContext = admissionHttpContext();
    const auto leavingGeneration = _nextSessionGeneration;
    if (!invalidateAdmission()) return;
    if (_state == MeetingState::Idle || _state == MeetingState::Leaving) {
        return;
    }

    const bool wasDirectLiveKit = std::exchange(_isDirectLiveKitConnection, false);
    const QString meetingId = _currentMeetingId;
    const bool notifyBackend = !wasDirectLiveKit && !_sessionManager.isLocalOnlyGuestSession() &&
        !endedForAll && !meetingId.isEmpty() && _sessionManager.isLoggedIn();
    const bool shouldEndMeeting = endedForAll;
    auto backendRequest = shouldEndMeeting
        ? _admissionBackend.endMeeting : _admissionBackend.leaveMeeting;
    QPointer<MeetingCoordinator> owner(this);

    livekit::diagnostic::Event requested;
    requested.kind = livekit::diagnostic::EventKind::MeetingLeaveRequested;
    requested.thread_role = livekit::diagnostic::ThreadRole::Ui;
    requested.context.anonymous_session_id.Assign(
        leaveContext.anonymousSessionId.toStdString());
    requested.context.parent_operation_id.Assign(
        leaveContext.parentOperationId.toStdString());
    requested.context.session_generation = leavingGeneration;
    requested.context.has_session_generation = true;
    requested.route = shouldEndMeeting
        ? livekit::diagnostic::Route::EndMeeting
        : livekit::diagnostic::Route::LeaveMeeting;
    livekit::diagnostic::EmitBusinessEvent(requested);

    setState(MeetingState::Leaving, QCoreApplication::translate("MeetingUI", "Leaving the meeting safely..."));
    if (!owner || owner->_state != MeetingState::Leaving ||
        owner->_admissionStage != AdmissionStage::None || owner->_sessionInvalidated) {
        return;
    }
    if (notifyBackend) {
        auto notified = [leaveContext, leavingGeneration, shouldEndMeeting](
            bool ok, bool, const HttpError &error) {
            livekit::diagnostic::Event event;
            event.kind = livekit::diagnostic::EventKind::MeetingBackendNotificationCompleted;
            event.thread_role = livekit::diagnostic::ThreadRole::Ui;
            event.context.anonymous_session_id.Assign(
                leaveContext.anonymousSessionId.toStdString());
            event.context.parent_operation_id.Assign(
                leaveContext.parentOperationId.toStdString());
            event.context.request_id.Assign(error.requestId.toStdString());
            event.context.session_generation = leavingGeneration;
            event.context.has_session_generation = true;
            event.route = shouldEndMeeting
                ? livekit::diagnostic::Route::EndMeeting
                : livekit::diagnostic::Route::LeaveMeeting;
            event.outcome = ok ? livekit::diagnostic::Outcome::Success
                               : livekit::diagnostic::Outcome::Failure;
            event.error_layer = DiagnosticLayer(error.failureLayer);
            event.http_status = error.httpStatus;
            event.network_error = error.networkError;
            event.business_code = error.businessCode;
            if (!ok) event.error_code = livekit::diagnostic::ErrorCode::Unknown;
            livekit::diagnostic::EmitBusinessEvent(event);
        };
        auto contextualRequest = shouldEndMeeting
            ? _admissionBackend.endMeetingWithContext
            : _admissionBackend.leaveMeetingWithContext;
        if (contextualRequest)
            contextualRequest(meetingId, std::move(notified), leaveContext);
        else
            backendRequest(meetingId, std::move(notified));
        if (!owner || owner->_state != MeetingState::Leaving ||
            owner->_admissionStage != AdmissionStage::None || owner->_sessionInvalidated) {
            return;
        }
    }

    owner->stopRoomSession([owner, leaveContext, leavingGeneration] {
    if (!owner || owner->_state != MeetingState::Leaving ||
        owner->_admissionStage != AdmissionStage::None || owner->_sessionInvalidated) {
        return;
    }

    owner->setState(MeetingState::Idle, QCoreApplication::translate("MeetingUI", "Left Meeting"));
    if (!owner || owner->_state != MeetingState::Idle ||
        owner->_admissionStage != AdmissionStage::None || owner->_sessionInvalidated) {
        return;
    }
    livekit::diagnostic::Event stopped;
    stopped.kind = livekit::diagnostic::EventKind::SessionStopped;
    stopped.thread_role = livekit::diagnostic::ThreadRole::Ui;
    stopped.context.anonymous_session_id.Assign(
        leaveContext.anonymousSessionId.toStdString());
    stopped.context.session_generation = leavingGeneration;
    stopped.context.has_session_generation = true;
    stopped.outcome = livekit::diagnostic::Outcome::Success;
    livekit::diagnostic::EmitBusinessEvent(stopped);
    if (owner->_leaveTiming) {
        owner->_leaveTiming->businessReady = true;
        owner->_leaveTiming->businessOutcome = livekit::diagnostic::Outcome::Success;
    }
    emit owner->meetingLeft();
    });
}

void MeetingCoordinator::handleDuplicateIdentityKickOff(const QString &detail) {
    const uint64_t generation = invalidateAdmission();
    if (!generation) return;
    if (_state == MeetingState::Leaving || _state == MeetingState::Idle) {
        return;
    }
    QPointer<MeetingCoordinator> owner(this);
    const auto sessionGeneration = _nextSessionGeneration;

    const QString message = detail.isEmpty()
        ? QCoreApplication::translate("MeetingUI", "This account joined the meeting on another device")
        : QString::fromStdString(
            livekit::secure_log::SanitizeForOutput(detail.toStdString()));
    MeetingUI::LogToConsole(MeetingUI::LogCategory::Connection,
                            "DUPLICATE_IDENTITY",
                            QString("[Coordinator] Meeting kicked off by server: %1").arg(message));
    // Logging can replace the session or destroy its QObject. Admission
    // invalidation alone must not suppress cleanup of the original resources.
    if (!owner || owner->_nextSessionGeneration != sessionGeneration) return;

    // Room was already disconnected by the server LEAVE flow; stop the Coordinator's
    // io thread and media resources here. Do not emit meetingLeft, or the UI will close before the prompt.
    owner->stopRoomSession([owner, generation, message] {
    if (!owner || owner->_admissionGeneration != generation ||
        owner->_admissionStage != AdmissionStage::None) {
        return;
    }
    owner->setState(MeetingState::Idle, message);
    if (!owner || owner->_admissionGeneration != generation ||
        owner->_admissionStage != AdmissionStage::None || owner->_state != MeetingState::Idle) {
        return;
    }
    emit owner->meetingKickOff(livekit::RoomDisconnectReason::DuplicateIdentity);
    });
}

void MeetingCoordinator::handleSessionInvalidated(SessionInvalidationReason reason) {
    if (!invalidateAdmission()) return;
    if (_sessionInvalidated) {
        return;
    }
    _sessionInvalidated = true;

    QPointer<MeetingCoordinator> owner(this);
    MeetingUI::LogToConsole(
        MeetingUI::LogCategory::Connection,
        "SESSION_INVALIDATED",
        QString("[Coordinator] Stop room for invalidated account session, reason=%1")
            .arg(static_cast<int>(reason)));

    if (!owner) return;

    if (_state == MeetingState::Idle && !_sessionOwner && !_sessionRunning && !_stopPending) {
        return;
    }

    if (_state != MeetingState::Leaving) {
        setState(MeetingState::Leaving, QCoreApplication::translate("MeetingUI", "Account session expired. Stopping the meeting..."));
    }
    if (!owner) {
        return;
    }
    owner->stopRoomSession([owner] {
    if (!owner || !owner->_sessionInvalidated) {
        return;
    }
    owner->setState(MeetingState::Idle, QCoreApplication::translate("MeetingUI", "Account session expired"));
    });
}

uint64_t MeetingCoordinator::nextChatDisplayOrder() {
    return ++_chatDisplayOrderCounter;
}

void MeetingCoordinator::setLocalAudioAvailable(bool available) {
    if (_localAudioAvailable == available) return;
    _localAudioAvailable = available;
    _localPublicationRequests.revokeRollback(livekit::TrackSource::Microphone);
    applyLocalAudioState();
}

void MeetingCoordinator::setLocalVideoAvailable(bool available) {
    if (_localVideoAvailable == available) return;
    _localVideoAvailable = available;
    _localPublicationRequests.revokeRollback(livekit::TrackSource::Camera);
    applyLocalVideoState();
}

void MeetingCoordinator::localCameraReconfigured(const std::shared_ptr<livekit::VideoSource>& source) {
    Q_ASSERT(thread() == QThread::currentThread());
    if (!source || source != _localVideoSource || !source->captured_frame_count()) return;
    // The capture owner has committed a first frame. A settings choice alone
    // cannot tell us the dimensions the driver actually delivered.
    if (!isMeetingReady() || _localPublicationRequests.pending(livekit::TrackSource::Camera)) {
        _cameraGeometryDirty = true;
        return;
    }
    _cameraGeometryDirty = cameraGeometryChanged();
    if (_cameraGeometryDirty && _localVideoAvailable && _requestedVideoEnabled) {
        applyLocalVideoState();
    }
}

bool MeetingCoordinator::cameraGeometryChanged() const {
    if (!_localVideoTrack || !_localVideoSource || _localVideoTrack->source() != _localVideoSource)
        return false;
    // A failed SDP exchange can leave the publication mapped after its
    // sender is gone. Only that publication needs the Room withdrawal retry.
    if (const auto uncertain = _uncertainCameraWithdrawal.lock()) {
        const auto local = _room ? _room->local_participant() : nullptr;
        if (local && local->get_publication(uncertain->sid()) == uncertain &&
            uncertain->track() == _localVideoTrack) return true;
    }
    const auto [width, height] = _localVideoSource->dimensions();
    const auto committed = _localVideoTrack->committed_camera_dimensions();
    if (committed.first && committed.second) return committed != std::pair{width, height};
    // Signaling-only participants may not have a native sender snapshot.
    const auto options = _localVideoTrack->publish_options();
    // The original camera encoding is full-size even for single-stream/SVC.
    // Do not compare with receiver requests or a negotiated hardware ceiling.
    return width > 0 && height > 0 && !options.layers.empty() &&
        (options.layers.front().width != width || options.layers.front().height != height);
}

bool MeetingCoordinator::cameraUnpublishPending() const {
    return _cameraGeometryDirty && _localVideoTrack &&
        _localPublicationRequests.pending(livekit::TrackSource::Camera);
}

void MeetingCoordinator::setLocalAudioMuted(bool muted) {
    if (!muted && _state == MeetingState::InMeeting &&
        !canPublishLocalTrackSource(livekit::TrackSource::Microphone)) {
        muted = true;
    }
    ++_requestedAudioMuteRevision;
    _requestedAudioMuted = muted;
    applyLocalAudioState();
}

bool MeetingCoordinator::isLocalTrackCurrentlyPublished(
    const std::shared_ptr<livekit::Track> &track) const {
    if (!track || !_room) return false;
    const auto local = _room->local_participant();
    if (!local) return false;
    // Track::sid can be rewritten by a concurrent room handoff. Use the
    // participant's synchronized publication snapshot and exact track object.
    for (const auto &[sid, pub] : local->tracks()) {
        if (!sid.empty() && pub && pub->track() == track) {
            return true;
        }
    }
    return false;
}

void MeetingCoordinator::reconcileLocalPublishedTracksOnUiThread() {
    QPointer<MeetingCoordinator> owner(this);
    const auto generation = _nextSessionGeneration;
    if (!isMeetingReady() || startupListenOnly()) return;

    const bool needsAudio = !_requestedAudioMuted && _localAudioAvailable;
    if (_localAudioTrack || (needsAudio && _audioMuted)) {
        if (!canPublishLocalTrackSource(livekit::TrackSource::Microphone)) {
            if (!std::exchange(_requestedAudioMuted, true)) ++_requestedAudioMuteRevision;
        }
        applyLocalAudioState();
        if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation) || !owner->isMeetingReady()) return;
    }
    const bool needsVideo = _requestedVideoEnabled && _localVideoAvailable;
    if (_localVideoTrack || (needsVideo && !_videoEnabled)) {
        applyLocalVideoState();
    }
}

void MeetingCoordinator::applyLocalAudioState() {
    if (_localAudioTrack && isMeetingReady() && _room && !isLocalTrackCurrentlyPublished(_localAudioTrack)) {
        retireLocalTrackOnUiThread(livekit::TrackSource::Microphone);
    }
    bool muted = _requestedAudioMuted || startupListenOnly() || !_localAudioAvailable ||
        (!_localAudioTrack && _sessionLifecycle.snapshot().reconnect_pending);
    if (!muted && !_localAudioTrack && _room && isMeetingReady()) {
        if (canPublishLocalTrackSource(livekit::TrackSource::Microphone)) {
            publishLocalTrackOnDemand(livekit::TrackSource::Microphone);
        }
        muted = true;
    }
    QPointer<MeetingCoordinator> owner(this);
    const auto generation = _nextSessionGeneration;
    _audioMuted = muted;
    publishLocalTrackMute(_localAudioTrack, muted);
    for (auto &[id, p] : _roster.participants) {
        if (p.isLocal) {
            p.isAudioMuted = muted;
            break;
        }
    }
    updateParticipantListAndNotify();
    if (muted && owner && owner->_nextSessionGeneration == generation) {
        _lastLocalAudioLevelEmitNs = 0;
        if (std::exchange(_localAudioLevel, 0.0f) != 0.0f) {
            emit owner->localAudioLevelChanged(0.0f);
        }
    }
    if (owner && owner->_nextSessionGeneration == generation && owner->_audioMuted == muted) {
        emit owner->localAudioMuteChanged(muted);
    }
}

void MeetingCoordinator::setLocalVideoEnabled(bool enabled) {
    if (enabled && _state == MeetingState::InMeeting && !isMeetingReady() &&
        !canPublishLocalTrackSource(livekit::TrackSource::Camera)) {
        enabled = false;
    }
    ++_requestedVideoMuteRevision;
    _requestedVideoEnabled = enabled;
    applyLocalVideoState();
}

void MeetingCoordinator::applyLocalVideoState(bool publicationFailed) {
    bool unpublishing = cameraUnpublishPending();
    if (!unpublishing && _localVideoTrack && isMeetingReady() && _room &&
        !isLocalTrackCurrentlyPublished(_localVideoTrack)) {
        retireLocalTrackOnUiThread(livekit::TrackSource::Camera);
    }
    bool enabled = !unpublishing && _requestedVideoEnabled && !startupListenOnly() && _localVideoAvailable &&
        (_localVideoTrack || !_sessionLifecycle.snapshot().reconnect_pending);
    // A failed transport attempt can only reject its own revision. Current
    // permissions, however, govern the latest intent even after a switch.
    if (_requestedVideoEnabled && isMeetingReady() && !publicationFailed) {
        if (enabled && !_localVideoTrack && _room) {
            // Use the decision at admission. A second unsignalled permission
            // check could otherwise leave an intent without a pending slot.
            publicationFailed = !publishLocalTrackOnDemand(livekit::TrackSource::Camera);
            enabled = false;
        } else {
            publicationFailed = !canPublishCamera();
            if (enabled && !publicationFailed && _cameraGeometryDirty && _room) {
                _cameraGeometryDirty = cameraGeometryChanged();
                if (_cameraGeometryDirty) {
                    unpublishCameraForResize();
                    unpublishing = cameraUnpublishPending();
                    publicationFailed = !unpublishing;
                    enabled = false;
                }
            }
        }
    }
    if (_requestedVideoEnabled && publicationFailed) {
        const auto generation = _nextSessionGeneration;
        const auto rejected = _requestedVideoMuteRevision;
        enabled = false;
        _requestedVideoEnabled = false;
        const auto revision = ++_requestedVideoMuteRevision;
        const QPointer<MeetingCoordinator> owner(this);
        emit localVideoPublicationFailed(generation, rejected);
        if (!owner || !isCurrentSessionGenerationOnUiThread(generation) ||
            revision != _requestedVideoMuteRevision || !isMeetingReady()) return;
    }
    QPointer<MeetingCoordinator> owner(this);
    const auto generation = _nextSessionGeneration;
    _videoEnabled = enabled;
    if (!unpublishing) publishLocalTrackMute(_localVideoTrack, !enabled);
    for (auto &[id, p] : _roster.participants) {
        if (p.isLocal) {
            p.isVideoEnabled = enabled;
            break;
        }
    }
    updateParticipantListAndNotify();
    if (owner && owner->_nextSessionGeneration == generation && owner->_videoEnabled == enabled) {
        emit owner->localVideoEnableChanged(enabled);
    }
}

void MeetingCoordinator::requestParticipantMute(const QString &targetUserId, bool isVideo, bool mute) {
    if (!canModerateParticipant(targetUserId)) return;
    openmeeting::meeting::NotifyMeetingData notify;
    notify.set_operatoruserid(_sessionManager.userId().toStdString());

    auto *streamOp = notify.mutable_streamoperatedata();
    auto *op = streamOp->add_operation();
    op->set_userid(targetUserId.toStdString());
    if (isVideo) {
        op->mutable_cameraonentry()->set_value(!mute);
    } else {
        op->mutable_microphoneonentry()->set_value(!mute);
    }

    sendNotifyData(notify, true);
}

void MeetingCoordinator::requestParticipantCamera(const QString &targetUserId, bool enable) {
    requestParticipantMute(targetUserId, true, !enable);
}

void MeetingCoordinator::requestParticipantMicrophone(const QString &targetUserId, bool enable) {
    requestParticipantMute(targetUserId, false, !enable);
}

void MeetingCoordinator::muteAllParticipants(bool muteMic, bool /*allowSelfUnmute*/) {
    if (!_room || _state != MeetingState::InMeeting || !isHostOrCoHost()) return;
    openmeeting::meeting::NotifyMeetingData notify;
    notify.set_operatoruserid(_sessionManager.userId().toStdString());

    auto *streamOp = notify.mutable_streamoperatedata();
    for (const auto &[uid, info] : _roster.participants) {
        if (!info.isLocal && !info.isAgent && canModerateParticipant(uid)) {
            auto *op = streamOp->add_operation();
            op->set_userid(uid.toStdString());
            op->mutable_microphoneonentry()->set_value(!muteMic);
        }
    }
    if (streamOp->operation_size() == 0) return;

    sendNotifyData(notify, true);
}

void MeetingCoordinator::transferHost(const QString &newHostUserId) {
    if (!_room || _state != MeetingState::InMeeting || !isHost() ||
        _hostTransferPending || _endMeetingPending || newHostUserId.isEmpty() ||
        _currentMeetingId.isEmpty() || !_sessionManager.isLoggedIn() || _sessionInvalidated ||
        newHostUserId == _meetingDetail.effectiveHostUserId() ||
        !_admissionBackend.setMeetingHost) return;
    if (_whiteboardProjectionSession == _nextSessionGeneration && _whiteboardProjectionRevision &&
        (!_whiteboardCanAdmin || _whiteboardAuthority != _meetingDetail.effectiveHostUserId())) {
        emit errorOccurred(QCoreApplication::translate("MeetingUI", "Transfer Host"),
            QCoreApplication::translate("MeetingUI", "Host permissions are synchronizing. Please try again shortly."));
        return;
    }
    _hostTransferPending = true;
    const auto generation = _admissionGeneration;
    const auto sessionGeneration = _nextSessionGeneration;
    const auto oldHost = _meetingDetail.effectiveHostUserId();
    const auto hostRevision = _meetingHostRevision;
    const auto nickname = _sessionManager.nickname();
    QPointer<MeetingCoordinator> owner(this);
    _admissionBackend.setMeetingHost(_currentMeetingId, newHostUserId,
        [owner, generation, sessionGeneration, oldHost, hostRevision, newHostUserId, nickname](
            bool ok, bool, const HttpError &) {
            if (!owner || owner->_admissionGeneration != generation ||
                owner->_nextSessionGeneration != sessionGeneration ||
                !owner->_hostTransferPending || owner->_sessionInvalidated) return;
            owner->_hostTransferPending = false;
            if (!ok) {
                emit owner->errorOccurred(QCoreApplication::translate("MeetingUI", "Transfer Host"),
                    QCoreApplication::translate("MeetingUI", "Could not transfer host. Please try again."));
                return;
            }
            // Metadata can arrive before HTTP completion, including a later
            // transfer. Never overwrite a newer authoritative host.
            if (owner->_meetingHostRevision == hostRevision &&
                owner->_meetingDetail.effectiveHostUserId() == oldHost)
                owner->applyMeetingHost(newHostUserId, nickname);
        }, admissionHttpContext());
}

void MeetingCoordinator::applyMeetingHost(const QString &userId, const QString &operatorName) {
    if (userId.isEmpty() || userId == _meetingDetail.effectiveHostUserId()) return;
    ++_meetingHostRevision;
    _whiteboardCanAdmin = _whiteboardCanEdit = false;
    _meetingDetail.hostUserId = userId;
    _meetingDetail.coHostUserIds.removeAll(userId);
    for (auto &[id, participant] : _roster.participants) {
        participant.isHost = (id == userId);
        participant.isCoHost = _meetingDetail.isCoHostUser(id);
    }
    configureWhiteboardRuntimeOnUiThread();
    QPointer<MeetingCoordinator> owner(this);
    const auto generation = _admissionGeneration;
    const auto hostRevision = _meetingHostRevision;
    updateParticipantListAndNotify();
    if (!owner || owner->_admissionGeneration != generation ||
        owner->_meetingHostRevision != hostRevision) return;
    const auto detail = owner->_meetingDetail;
    emit owner->meetingDetailUpdated(detail);
    if (!owner || owner->_admissionGeneration != generation ||
        owner->_meetingHostRevision != hostRevision) return;
    emit owner->screenShareAvailabilityChanged(owner->canStartScreenShare());
    if (!owner || owner->_admissionGeneration != generation ||
        owner->_meetingHostRevision != hostRevision) return;
    emit owner->hostRoleChanged(userId, operatorName);
}

void MeetingCoordinator::applyMeetingCoHostChangeOnUiThread(const QString &userId, bool assigned) {
    const QString clean = userId.trimmed();
    if (clean.isEmpty()) return;
    bool changed = false;
    if (assigned) {
        if (clean != _meetingDetail.effectiveHostUserId() && !_meetingDetail.coHostUserIds.contains(clean)) {
            _meetingDetail.coHostUserIds.push_back(clean);
            changed = true;
        }
    } else {
        if (_meetingDetail.coHostUserIds.removeAll(clean) > 0) {
            changed = true;
        }
    }
    if (!changed) return;
    for (auto &[id, participant] : _roster.participants) {
        participant.isHost = _meetingDetail.isHostUser(id);
        participant.isCoHost = _meetingDetail.isCoHostUser(id);
    }
    QPointer<MeetingCoordinator> owner(this);
    const auto generation = _admissionGeneration;
    updateParticipantListAndNotify();
    if (!owner || owner->_admissionGeneration != generation) return;
    const auto detail = owner->_meetingDetail;
    emit owner->meetingDetailUpdated(detail);
    if (!owner || owner->_admissionGeneration != generation) return;
    emit owner->screenShareAvailabilityChanged(owner->canStartScreenShare());
}

void MeetingCoordinator::kickParticipant(const QString &targetUserId, const QString &reason) {
    if (!canModerateParticipant(targetUserId)) return;
    if (!_currentMeetingId.isEmpty() && _sessionManager.isLoggedIn()) {
        if (_state != MeetingState::InMeeting || _sessionInvalidated || targetUserId.isEmpty()) return;
        const auto admissionGeneration = _admissionGeneration;
        const auto sessionGeneration = _nextSessionGeneration;
        QPointer<MeetingCoordinator> owner(this);
        _sessionManager.httpClient().removeMeetingParticipant(_currentMeetingId, targetUserId,
            [owner, admissionGeneration, sessionGeneration](bool ok, bool, const HttpError &) {
                if (ok || !owner || owner->_sessionInvalidated ||
                    owner->_admissionGeneration != admissionGeneration ||
                    owner->_nextSessionGeneration != sessionGeneration) return;
                emit owner->errorOccurred(QCoreApplication::translate("MeetingUI", "Remove from Meeting"),
                    QCoreApplication::translate("MeetingUI", "Could not remove participant. Please try again."));
            }, admissionHttpContext());
        return;
    }

    openmeeting::meeting::NotifyMeetingData notify;
    notify.set_operatoruserid(SessionManager::instance().userId().toStdString());

    auto *kick = notify.mutable_kickoffmeetingdata();
    kick->set_userid(targetUserId.toStdString());
    kick->set_reason(reason.toStdString());
    kick->set_reasoncode(openmeeting::meeting::KickOffReason::Logout);

    sendNotifyData(notify, true);
}

bool MeetingCoordinator::hasSipParticipants() const {
    for (const auto &[_, info] : _roster.participants) {
        if (info.kind == livekit::ParticipantKind::Sip) {
            return true;
        }
    }
    return false;
}

void MeetingCoordinator::setLocalHandRaised(bool raised) {
    if (!isMeetingReady() || !_sessionRuntime || !_room) return;
    QString localId = _sessionManager.userId();
    if (localId.isEmpty() && _room->local_participant()) {
        localId = QString::fromStdString(_room->local_participant()->identity());
    }
    if (localId.isEmpty()) return;

    const bool changed = (_localHandRaised != raised);
    _localHandRaised = raised;
    if (const auto it = _roster.participants.find(localId); it != _roster.participants.end()) {
        it->second.isHandRaised = raised;
    }
    updateParticipantListAndNotify();
    if (changed) {
        emit localHandRaisedChanged(raised);
    }
    emit participantHandRaisedChanged(localId, raised);

    const std::string controlJson = cohavora::moderation::EncodeHandControlJson(raised);
    cohavora::moderation::ModerationJsonPacket modPkt;
    modPkt.command = raised
        ? cohavora::moderation::ModerationJsonCommand::RaiseHand
        : cohavora::moderation::ModerationJsonCommand::LowerHand;
    modPkt.sender_identity = localId.toStdString();
    modPkt.target_identity = modPkt.sender_identity;
    modPkt.value_bool = raised;
    modPkt.timestamp_ms = QDateTime::currentMSecsSinceEpoch();
    const auto modJson = cohavora::moderation::EncodeModerationJson(modPkt);

    auto controlBytes = std::vector<uint8_t>(controlJson.begin(), controlJson.end());
    std::vector<uint8_t> modBytes;
    if (modJson) {
        modBytes.assign(modJson->begin(), modJson->end());
    }
    _sessionRuntime->post([session = _sessionRuntime,
                           room = std::weak_ptr<livekit::Room>(_room),
                           controlBytes = std::move(controlBytes),
                           modBytes = std::move(modBytes)] {
        const auto current = room.lock();
        if (!current || !session->acceptsDataOnStrand()) return;
        current->PublishData(
            controlBytes, true, {}, std::string(cohavora::moderation::TopicHandControl));
        if (!modBytes.empty()) {
            current->PublishData(
                modBytes, true, {}, std::string(cohavora::moderation::TopicModerationJson));
        }
    });
}

void MeetingCoordinator::lowerParticipantHand(const QString &targetUserId) {
    const QString target = targetUserId.trimmed();
    if (target.isEmpty() || !isMeetingReady() || !_sessionRuntime || !_room) return;
    QString localId = _sessionManager.userId();
    if (localId.isEmpty() && _room->local_participant()) {
        localId = QString::fromStdString(_room->local_participant()->identity());
    }
    if (target == localId) {
        setLocalHandRaised(false);
        return;
    }
    if (!isHost()) return;

    if (const auto it = _roster.participants.find(target); it != _roster.participants.end()) {
        it->second.isHandRaised = false;
    }
    updateParticipantListAndNotify();
    emit participantHandRaisedChanged(target, false);

    cohavora::moderation::ModerationJsonPacket modPkt;
    modPkt.command = cohavora::moderation::ModerationJsonCommand::LowerHand;
    modPkt.sender_identity = localId.toStdString();
    modPkt.target_identity = target.toStdString();
    modPkt.value_bool = false;
    modPkt.timestamp_ms = QDateTime::currentMSecsSinceEpoch();
    const auto modJson = cohavora::moderation::EncodeModerationJson(modPkt);
    if (!modJson) return;
    auto modBytes = std::vector<uint8_t>(modJson->begin(), modJson->end());
    _sessionRuntime->post([session = _sessionRuntime,
                           room = std::weak_ptr<livekit::Room>(_room),
                           modBytes = std::move(modBytes)] {
        const auto current = room.lock();
        if (!current || !session->acceptsDataOnStrand()) return;
        current->PublishData(
            modBytes, true, {}, std::string(cohavora::moderation::TopicModerationJson));
    });
}

void MeetingCoordinator::lowerAllHands() {
    if (!isMeetingReady() || !_sessionRuntime || !_room || !isHost()) return;
    QString localId = _sessionManager.userId();
    if (localId.isEmpty() && _room->local_participant()) {
        localId = QString::fromStdString(_room->local_participant()->identity());
    }

    QStringList changedIds;
    for (auto &[id, info] : _roster.participants) {
        if (info.isHandRaised) {
            info.isHandRaised = false;
            changedIds.push_back(id);
        }
    }
    const bool localWasRaised = std::exchange(_localHandRaised, false);
    if (!changedIds.isEmpty() || localWasRaised) {
        updateParticipantListAndNotify();
    }
    if (localWasRaised) {
        emit localHandRaisedChanged(false);
    }
    for (const auto &id : changedIds) {
        emit participantHandRaisedChanged(id, false);
    }

    cohavora::moderation::ModerationJsonPacket modPkt;
    modPkt.command = cohavora::moderation::ModerationJsonCommand::LowerHand;
    modPkt.sender_identity = localId.toStdString();
    modPkt.target_identity.clear();
    modPkt.value_bool = false;
    modPkt.timestamp_ms = QDateTime::currentMSecsSinceEpoch();
    const auto modJson = cohavora::moderation::EncodeModerationJson(modPkt);
    if (!modJson) return;
    auto modBytes = std::vector<uint8_t>(modJson->begin(), modJson->end());
    std::vector<uint8_t> localLowerBytes;
    if (localWasRaised) {
        const std::string ctrlJson = cohavora::moderation::EncodeHandControlJson(false);
        localLowerBytes.assign(ctrlJson.begin(), ctrlJson.end());
    }
    _sessionRuntime->post([session = _sessionRuntime,
                           room = std::weak_ptr<livekit::Room>(_room),
                           modBytes = std::move(modBytes),
                           localLowerBytes = std::move(localLowerBytes)] {
        const auto current = room.lock();
        if (!current || !session->acceptsDataOnStrand()) return;
        current->PublishData(
            modBytes, true, {}, std::string(cohavora::moderation::TopicModerationJson));
        if (!localLowerBytes.empty()) {
            current->PublishData(
                localLowerBytes, true, {}, std::string(cohavora::moderation::TopicHandControl));
        }
    });
}

livekit::Room::PublishDtmfStatus MeetingCoordinator::sendSipDtmf(
        uint32_t code,
        const QString &digit,
        const QStringList &destinationIdentities) {
    if (!isMeetingReady() || !_room) {
        return livekit::Room::PublishDtmfStatus::Unavailable;
    }
    std::vector<std::string> dests;
    dests.reserve(static_cast<size_t>(destinationIdentities.size()));
    for (const auto &id : destinationIdentities) {
        const QString trimmed = id.trimmed();
        if (!trimmed.isEmpty()) {
            dests.push_back(trimmed.toStdString());
        }
    }
    return _room->PublishDtmfDetailed(code, digit.toStdString(), dests);
}

void MeetingCoordinator::ensureLocalParticipant() {
    QString myId = _sessionManager.userId();
    if (myId.isEmpty() && _room && _room->local_participant()) {
        myId = QString::fromStdString(_room->local_participant()->identity());
    }
    if (myId.isEmpty()) {
        myId = _currentDisplayName.isEmpty() ? QString("local_user") : _currentDisplayName;
    }

    ParticipantInfo localInfo;
    localInfo.identity = myId;
    QString resolvedNick;
    if (_room && _room->local_participant()) {
        resolvedNick = ResolveParticipantNickname(_room->local_participant());
    }
    if (!resolvedNick.isEmpty() && resolvedNick != myId) {
        localInfo.name = resolvedNick;
    } else if (!_currentDisplayName.isEmpty()) {
        localInfo.name = _currentDisplayName;
    } else if (!_sessionManager.nickname().isEmpty()) {
        localInfo.name = _sessionManager.nickname();
    } else {
        localInfo.name = myId;
    }
    localInfo.isLocal = true;
    localInfo.isHost = isHost();
    localInfo.isCoHost = isCoHost();
    localInfo.isHandRaised = _localHandRaised;
    localInfo.isAudioMuted = _audioMuted;
    localInfo.isVideoEnabled = _videoEnabled;
    if (_room && _room->local_participant()) {
        CopyParticipantState(_room->local_participant(), &localInfo);
    }

    // Clear any pre-existing local entry to avoid duplicates
    for (auto it = _roster.participants.begin(); it != _roster.participants.end();) {
        if (it->second.isLocal) {
            it = _roster.participants.erase(it);
        } else {
            ++it;
        }
    }
    _roster.participants[myId] = localInfo;
}

std::vector<ParticipantInfo> MeetingCoordinator::participants() const {
    std::vector<ParticipantInfo> list;
    list.reserve(_roster.participants.size());
    for (const auto &[_, info] : _roster.participants) {
        list.push_back(info);
    }
    return list;
}

std::optional<ParticipantInfo> MeetingCoordinator::participantInfo(const QString &identity) const {
    const auto it = _roster.participants.find(identity);
    if (it == _roster.participants.end()) return std::nullopt;
    return it->second;
}

std::vector<ParticipantPresentation> MeetingCoordinator::participantPresentations() const {
    Q_ASSERT(QThread::currentThread() == thread());
    std::vector<ParticipantPresentation> result;
    if (_state == MeetingState::Idle || _state == MeetingState::Leaving || _state == MeetingState::Failed ||
        !isCurrentSessionGenerationOnUiThread(_nextSessionGeneration)) return result;
    result.reserve(_roster.participants.size());
    for (const auto &[identity, info] : _roster.participants) {
        if (auto current = _roster.presentation(info, _nextSessionGeneration))
            result.push_back(std::move(*current));
    }
    return result;
}

std::optional<ParticipantPresentation> MeetingCoordinator::participantPresentation(const QString &identity) const {
    Q_ASSERT(QThread::currentThread() == thread());
    const auto it = _roster.participants.find(identity);
    if (it == _roster.participants.end() || _state == MeetingState::Idle ||
        _state == MeetingState::Leaving || _state == MeetingState::Failed ||
        !isCurrentSessionGenerationOnUiThread(_nextSessionGeneration)) return std::nullopt;
    return _roster.presentation(it->second, _nextSessionGeneration);
}

std::optional<ParticipantPresentation> MeetingCoordinator::ParticipantRoster::presentation(
    const ParticipantInfo& info, uint64_t session) const {
    if (info.isAgent || !isCurrent(info, nullptr)) return std::nullopt;
    ParticipantPresentation result;
    result.participant = info;
    result.coordinatorSession = session;
    if (const auto found = videoTracks.find(info.identity); found != videoTracks.end()) {
        for (const auto& [sid, track] : found->second)
            if (isCurrent(info, &track)) result.videoTracks.push_back(track);
    }
    return result;
}

void MeetingCoordinator::submitViewportIntent(livekit::ViewportIntent intent) {
    Q_ASSERT(QThread::currentThread() == thread());
    _latestViewportIntent = std::move(intent);
    replayLatestViewportIntentForCurrentSession();
}

void MeetingCoordinator::replayLatestViewportIntentForCurrentSession() {
    Q_ASSERT(QThread::currentThread() == thread());
    if (!_latestViewportIntent) return;
    auto session = _sessionRuntime;
    auto room = std::weak_ptr<livekit::Room>(_room);
    auto gate = _sessionUiGate;
    if (!session || !gate || !_sessionRunning.load(std::memory_order_acquire)) return;
    auto intent = *_latestViewportIntent;
    intent.coordinator_session = session->generation();
    intent.catalog_revision = 0;
    session->post([gate, session, room, intent = std::move(intent)]() mutable {
        if (!gate->active() || !session->acceptsDataOnStrand()) return;
        intent.catalog_revision =
            session->publicationCatalogOnStrand().catalog_revision;
        (void)session->updateViewportIntentOnStrand(intent);
        MeetingCoordinator::applyRemoteMediaDemandOnStrand(
            gate, session, room);
    });
}

void MeetingCoordinator::reportVideoRenderSelection(
        livekit::VideoRenderSelectionObservation observation) {
    Q_ASSERT(QThread::currentThread() == thread());
    auto session = _sessionRuntime;
    if (!session || !_sessionRunning.load(std::memory_order_acquire) ||
        observation.coordinator_session != session->generation()) {
        return;
    }
    observation.native_room_generation = _roster.nativeRoomGeneration;
    session->post([session, observation = std::move(observation)]() mutable {
        (void)session->recordVideoRenderSelectionOnStrand(
            std::move(observation));
    });
}

void MeetingCoordinator::applyRemoteMediaDemandOnStrand(
        const std::shared_ptr<QtCallbackGate<MeetingCoordinator>> &gate,
        const std::shared_ptr<MeetingSessionRuntime> &session,
        const std::weak_ptr<livekit::Room> &room) {
    if (!gate || !gate->active() || !session ||
        !session->acceptsDataOnStrand()) {
        return;
    }
    session->syncPendingCatalogBeforeDemandOnStrand();
    if (!session->hasViewportIntentOnStrand()) return;
    const auto nativeGeneration =
        session->publicationCatalogOnStrand().native_room_generation;
    if (nativeGeneration == 0) return;
    auto demand = session->reconcileVideoDemandOnStrand();
    // A second reconciliation could cross a decode deadline between the
    // accepted UI revision and the settings submitted to Room.
    auto media = livekit::BuildRemoteMediaPlan(
        session->generation(), session->publicationCatalogOnStrand(), demand);
    session->scheduleVideoDemandReconcileOnStrand(
        [gate, weakSession = std::weak_ptr<MeetingSessionRuntime>(session), room] {
            if (auto current = weakSession.lock()) {
                MeetingCoordinator::applyRemoteMediaDemandOnStrand(
                    gate, current, room);
            }
        });
    const auto currentRoom = room.lock();
    if (!currentRoom) return;
    const auto result = currentRoom->ApplyRemoteMediaPlan(media);
    if (!result.accepted) return;
    session->recordAcceptedVideoDemandOnStrand(
        demand, result.native_room_generation);
    const auto generation = session->generation();
    gate->Post([generation, demand = std::move(demand), result](
                   MeetingCoordinator *self) mutable {
        self->projectAcceptedVideoDemandOnUiThread(
            generation, std::move(demand), result);
    });
}

void MeetingCoordinator::projectAcceptedVideoDemandOnUiThread(
        uint64_t sessionGeneration,
        livekit::VideoDemandPlan plan,
        const livekit::ControlApplyResult &result) {
    Q_ASSERT(QThread::currentThread() == thread());
    if (!isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
        !result.accepted || result.coordinator_session != sessionGeneration ||
        plan.coordinator_session != sessionGeneration ||
        result.catalog_revision != plan.catalog_revision ||
        result.policy_revision != plan.policy_revision) {
        return;
    }
    if (_acceptedVideoDemandPlan.coordinator_session == sessionGeneration &&
        plan.policy_revision < _acceptedVideoDemandPlan.policy_revision) {
        return;
    }
    _acceptedVideoDemandPlan = plan;
    emit videoDemandPlanAccepted(std::move(plan));
}

bool MeetingCoordinator::isParticipantPresentationCurrent(
    const ParticipantPresentation &presentation,
    const RemoteVideoTrackPresentation *track) const {
    Q_ASSERT(QThread::currentThread() == thread());
    return isCurrentSessionGenerationOnUiThread(presentation.coordinatorSession) &&
        _state != MeetingState::Idle && _state != MeetingState::Leaving && _state != MeetingState::Failed &&
        _roster.isCurrent(presentation.participant, track);
}

bool MeetingCoordinator::ParticipantRoster::isCurrent(
    const ParticipantInfo& info, const RemoteVideoTrackPresentation* track) const {
    if (info.participantKey.native_room_generation != nativeRoomGeneration ||
        !livekit::IsParticipantTicketActive(info.participantTicket, info.participantKey)) return false;
    const auto current = participants.find(info.identity);
    if (current == participants.end() || current->second.participantKey != info.participantKey ||
        current->second.lastEventSequence != info.lastEventSequence) return false;
    if (!track) return true;
    if (!track->track || track->key.participant != info.participantKey ||
        !livekit::IsTrackTicketActive(track->ticket, track->key) ||
        !livekit::IsMediaBindingTicketActive(
            track->mediaBindingTicket, track->mediaBindingKey)) return false;
    const auto tracks = videoTracks.find(info.identity);
    if (tracks == videoTracks.end()) return false;
    const auto currentTrack = tracks->second.find(QString::fromStdString(track->key.publication_sid));
    return currentTrack != tracks->second.end() && currentTrack->second.key == track->key &&
        currentTrack->second.mediaBindingKey == track->mediaBindingKey &&
        currentTrack->second.track == track->track;
}

void MeetingCoordinator::updateParticipantListAndNotify() {
    auto list = participants();
    emit participantsUpdated(list);
}

void MeetingCoordinator::parseRoomMetadata(const std::string &metadata) {
    QPointer<MeetingCoordinator> owner(this);
    const auto sessionGeneration = _nextSessionGeneration;
    const auto nativeGeneration = _roster.nativeRoomGeneration;
    const auto current = [&] {
        return owner && owner->isCurrentSessionGenerationOnUiThread(sessionGeneration) &&
            owner->_roster.nativeRoomGeneration == nativeGeneration;
    };
    if (metadata.empty()) {
        ++_meetingHostRevision;
        _whiteboardCanAdmin = _whiteboardCanEdit = false;
        _meetingDetail = MeetingDetail{};
        for (auto &[identity, participant] : _roster.participants) {
            participant.isHost = false;
            participant.isCoHost = false;
        }
        updateParticipantListAndNotify();
        if (!current()) return;
        const auto detail = owner->_meetingDetail;
        emit owner->meetingDetailUpdated(detail);
        if (!current()) return;
        emit owner->screenShareAvailabilityChanged(owner->canStartScreenShare());
        return;
    }
    const auto parsed = ParseOpenMeetingMetadata(metadata);
    if (parsed.state != OpenMeetingMetadataState::Valid) return;
    if (_businessRoomSid.isEmpty() && parsed.detail.meetingId == _currentMeetingId) {
        _businessRoomSid = _roomInfo.sid;
    }
    const auto previousHost = _meetingDetail.effectiveHostUserId();
    _meetingDetail = parsed.detail;
    if (previousHost != _meetingDetail.effectiveHostUserId()) {
        ++_meetingHostRevision;
        _whiteboardCanAdmin = _whiteboardCanEdit = false;
    }

    for (auto &[identity, participant] : _roster.participants) {
        participant.isHost = _meetingDetail.isHostUser(identity);
        participant.isCoHost = _meetingDetail.isCoHostUser(identity);
    }

    updateParticipantListAndNotify();
    if (!current()) return;
    const auto updatedDetail = owner->_meetingDetail;
    emit owner->meetingDetailUpdated(updatedDetail);
    if (!current()) return;
    emit owner->screenShareAvailabilityChanged(owner->canStartScreenShare());
    if (owner && owner->isCurrentSessionGenerationOnUiThread(sessionGeneration)) {
        if (!owner->canPublishLocalTrackSource(livekit::TrackSource::ScreenShareVideo) &&
            owner->_screenShare.snapshot.state != livekit::ScreenShareState::Idle) {
            owner->stopScreenShare();
        }
        owner->configureWhiteboardRuntimeOnUiThread();
    }
    if (current() && !previousHost.isEmpty() &&
        previousHost != owner->_meetingDetail.effectiveHostUserId()) {
        emit owner->hostRoleChanged(owner->_meetingDetail.effectiveHostUserId(), {});
    }
}

bool MeetingCoordinator::isCurrentSessionGenerationOnUiThread(uint64_t sessionGeneration) const {
    const bool current = sessionGeneration != 0 &&
        _sessionRunning.load(std::memory_order_acquire) &&
        _sessionRuntime &&
        _nextSessionGeneration == sessionGeneration &&
        _sessionRuntime->generation() == sessionGeneration;
    if (!current && sessionGeneration != 0) {
        const auto count = _staleUiCallbackCount.fetch_add(
            1, std::memory_order_relaxed) + 1;
        if (count == 1 || count % 64 == 0) {
            livekit::diagnostic::Event event;
            event.kind = livekit::diagnostic::EventKind::CallbackRejectedSummary;
            event.thread_role = livekit::diagnostic::ThreadRole::Ui;
            event.context.session_generation = sessionGeneration;
            event.context.has_session_generation = true;
            event.current_generation = _nextSessionGeneration;
            event.signal_message_count = count;
            livekit::diagnostic::EmitBusinessEvent(event);
        }
    }
    return current;
}

bool MeetingCoordinator::isSenderContextCurrentOnUiThread(
    const livekit::SenderContext &sender) const {
    if (!sender.encryptionCurrent()) return false;
    if (sender.origin == livekit::SenderOrigin::Server) return true;
    if (sender.origin == livekit::SenderOrigin::Unresolved ||
        (!sender.transport_sid.empty() && sender.transport_sid != sender.key.sid) ||
        (!sender.transport_identity.empty() && sender.transport_identity != sender.key.identity) ||
        (sender.key.native_room_generation && _roster.nativeRoomGeneration &&
         sender.key.native_room_generation != _roster.nativeRoomGeneration) ||
        !livekit::IsParticipantTicketActive(sender.ticket, sender.key)) {
        return false;
    }
    if (sender.origin == livekit::SenderOrigin::Local) return true;
    const QString identity = QString::fromStdString(
        sender.key.identity.empty() ? sender.key.sid : sender.key.identity);
    const auto participant = _roster.participants.find(identity);
    return participant != _roster.participants.end() &&
        participant->second.participantKey == sender.key &&
        participant->second.participantTicket.lock() == sender.ticket.lock();
}

std::shared_ptr<livekit::TextStreamWriter> MeetingCoordinator::createTextStreamWriter(
    const QString &topic,
    const std::map<std::string, std::string> &attributes,
    const QString &streamId,
    std::optional<size_t> totalSize,
    const QString &replyToId,
    const std::vector<std::string> &destinationIdentities) {
    if (!_room) return nullptr;
    return _room->CreateTextStreamWriter(
        topic.toStdString(), attributes, streamId.toStdString(),
        totalSize, replyToId.toStdString(), destinationIdentities);
}

std::shared_ptr<livekit::ByteStreamWriter> MeetingCoordinator::createByteStreamWriter(
    const QString &name,
    const QString &topic,
    const std::map<std::string, std::string> &attributes,
    const QString &streamId,
    std::optional<size_t> totalSize,
    const QString &mimeType,
    const std::vector<std::string> &destinationIdentities) {
    if (!_room) return nullptr;
    return _room->CreateByteStreamWriter(
        name.toStdString(), topic.toStdString(), attributes, streamId.toStdString(),
        totalSize, mimeType.toStdString(), destinationIdentities);
}

void MeetingCoordinator::setIgnoredTranscriptionSenderIdentity(const QString &senderIdentity) {
    _ignoredTranscriptionSenderIdentity = senderIdentity.trimmed();
    if (_ignoredTranscriptionSenderIdentity.isEmpty()) {
        return;
    }
    auto it = _roster.participants.find(_ignoredTranscriptionSenderIdentity);
    if (it != _roster.participants.end() && !it->second.isAgent) {
        it->second.isAgent = true;
        _remoteAudio->refresh(_roster);
        const QString agentIdentity = it->first;
        const auto key = it->second.participantKey;
        QPointer<MeetingCoordinator> owner(this);
        updateParticipantListAndNotify();
        if (!owner || !owner->_roster.contains(agentIdentity, key)) return;
        const auto current = owner->_roster.participants.find(agentIdentity);
        if (current != owner->_roster.participants.end() && current->second.isAgent)
            emit owner->participantLeft(agentIdentity);
    }
}

void MeetingCoordinator::ingestLocalTranscriptItem(const MeetingTranscriptItem &item) {
    constexpr int kMaxStoredMeetingTranscripts = 120;
    if (item.text.trimmed().isEmpty()) {
        return;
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
    emit transcriptionReceived(item);
}

void MeetingCoordinator::ensureVideoEffectPipelineAttached() {
    if (!_localVideoSource || !_videoEffectPipeline) {
        return;
    }
    if (!_localVideoSource->HasFrameInterceptor()) {
        auto renderer = std::make_shared<cohavora::plugin::DesktopGpuEffectRendererAdapter>();
        _videoEffectPipeline->SetRenderer(renderer);
        _localVideoSource->SetFrameInterceptor(
            std::make_shared<CoordinatorVideoEffectInterceptor>(_videoEffectPipeline, renderer));
    }
}

std::shared_ptr<livekit::IVideoFrameInterceptor> CreateVideoEffectFrameInterceptor(
        std::shared_ptr<cohavora::plugin::VideoEffectController> controller,
        std::shared_ptr<cohavora::plugin::VideoEffectPipeline> *outPipeline) {
    if (outPipeline) {
        outPipeline->reset();
    }
    if (!controller) {
        return nullptr;
    }
    auto pipeline = std::make_shared<cohavora::plugin::VideoEffectPipeline>(std::move(controller));
    auto renderer = std::make_shared<cohavora::plugin::DesktopGpuEffectRendererAdapter>();
    pipeline->SetRenderer(renderer);
    if (outPipeline) {
        *outPipeline = pipeline;
    }
    return std::make_shared<CoordinatorVideoEffectInterceptor>(std::move(pipeline), std::move(renderer));
}

bool MeetingCoordinator::setVideoEffectConfigJson(const QString &json, QString *outError) {
    if (!_videoEffectController) {
        if (outError) *outError = QStringLiteral("video_effect_controller_unavailable");
        return false;
    }
    cohavora::plugin::VideoEffectController probe;
    probe.SetConfig(_videoEffectController->GetConfig());
    std::string err;
    if (!probe.SetConfigJson(json.toStdString(), &err)) {
        if (outError) *outError = QString::fromStdString(err);
        return false;
    }
    const auto candidate = probe.GetConfig();
    if (candidate.IsExternalPluginActive() ||
        (candidate.virtual_background.mode == cohavora::plugin::VirtualBackgroundMode::Plugin &&
         !candidate.external_plugin.active_plugin_id.empty())) {
        auto &host = cohavora::plugin::PluginHost::Instance();
        host.RegisterBuiltinPlugins();
        const bool e2eeReq = requiresEncryption();
        const std::string &pid = candidate.external_plugin.active_plugin_id;
        bool isBuiltin = false;
        bool isSigned = false;
        for (const auto &entry : host.ListCatalog()) {
            if (entry.plugin_id == pid) {
                isBuiltin = entry.is_builtin;
                isSigned = entry.is_signed_verified;
                break;
            }
        }
        const auto admission = cohavora::plugin::PluginSafeMode::Instance().CheckAdmission(
            pid, isBuiltin, isSigned, e2eeReq);
        if (admission != COHAVORA_PLUGIN_OK) {
            if (outError) {
                *outError = (admission == COHAVORA_PLUGIN_E2EE_BLOCKED)
                    ? QStringLiteral("e2ee_blocked_unsigned_plugin")
                    : QStringLiteral("plugin_activation_failed");
            }
            return false;
        }
        if (candidate.IsExternalPluginActive() && host.FindVideoProcessor(pid) != nullptr) {
            const auto rc = host.SetPluginActive(pid, true, e2eeReq);
            if (rc != COHAVORA_PLUGIN_OK) {
                if (outError) {
                    *outError = (rc == COHAVORA_PLUGIN_E2EE_BLOCKED)
                        ? QStringLiteral("e2ee_blocked_unsigned_plugin")
                        : QStringLiteral("plugin_activation_failed");
                }
                return false;
            }
        }
    }
    if (!_videoEffectController->SetConfigJson(json.toStdString(), &err)) {
        if (outError) *outError = QString::fromStdString(err);
        return false;
    }
    const QString canonical = QString::fromStdString(_videoEffectController->GetConfigJson());
    _sessionManager.setVideoEffectConfigJson(canonical);
    emit videoEffectConfigChanged(canonical);
    return true;
}

QString MeetingCoordinator::videoEffectConfigJson() const {
    return _videoEffectController
        ? QString::fromStdString(_videoEffectController->GetConfigJson())
        : QStringLiteral("{}");
}

QString MeetingCoordinator::videoEffectDiagnosticsJson() const {
    Q_ASSERT(QThread::currentThread() == thread());
    cohavora::plugin::VideoEffectPipelineDiagnostics diag{};
    if (_videoEffectPipeline) {
        diag = _videoEffectPipeline->GetDiagnostics();
    }
    return VideoEffectDiagnosticsJson(diag);
}

QString MeetingCoordinator::listMediaPluginsJson() const {
    auto &host = cohavora::plugin::PluginHost::Instance();
    host.RegisterBuiltinPlugins();
    return QString::fromStdString(host.ListCatalogJson());
}

QString MeetingCoordinator::getMediaPluginSchemaJson(const QString &pluginId, QString *outError) const {
    const std::string pid = pluginId.trimmed().toStdString();
    if (pid == "builtin.video_effect" && _videoEffectController) {
        return QString::fromStdString(_videoEffectController->ExportPropertiesSchemaJson());
    }
    std::string schema;
    const auto rc = cohavora::plugin::PluginHost::Instance().GetSchemaJson(pid, schema);
    if (rc != COHAVORA_PLUGIN_OK) {
        if (outError) *outError = QStringLiteral("schema_unavailable");
        return {};
    }
    return QString::fromStdString(schema);
}

bool MeetingCoordinator::setMediaPluginActive(const QString &pluginId, bool active, QString *outError) {
    auto &host = cohavora::plugin::PluginHost::Instance();
    host.RegisterBuiltinPlugins();
    const bool e2eeReq = requiresEncryption();
    const std::string pid = pluginId.trimmed().toStdString();
    const auto rc = host.SetPluginActive(pid, active, e2eeReq);
    if (rc != COHAVORA_PLUGIN_OK) {
        if (outError) {
            *outError = (rc == COHAVORA_PLUGIN_E2EE_BLOCKED)
                ? QStringLiteral("e2ee_blocked_unsigned_plugin")
                : QStringLiteral("plugin_activation_failed");
        }
        return false;
    }
    if (host.FindVideoProcessor(pid) != nullptr && _videoEffectController) {
        bool isSigned = false;
        for (const auto &entry : host.ListCatalog()) {
            if (entry.plugin_id == pid) {
                isSigned = entry.is_builtin || entry.is_signed_verified;
                break;
            }
        }
        std::string err;
        _videoEffectController->SetActiveExternalPlugin(pid, active, e2eeReq, isSigned, &err);
        const QString canonical = QString::fromStdString(_videoEffectController->GetConfigJson());
        _sessionManager.setVideoEffectConfigJson(canonical);
        emit videoEffectConfigChanged(canonical);
    }
    emit mediaPluginCatalogChanged();
    return true;
}

bool MeetingCoordinator::importChvpack(const QString &path, QString *outPackId, QString *outError) {
    cohavora::plugin::PluginHost::Instance().RegisterBuiltinPlugins();
    std::string packId;
    std::string errCode;
    const bool e2eeReq = requiresEncryption();
    const auto rc = cohavora::plugin::ModelPackManager::Instance().ImportPack(
        path.toStdString(), e2eeReq, &packId, &errCode);
    if (rc != COHAVORA_PLUGIN_OK) {
        if (outError) {
            *outError = errCode.empty()
                ? (rc == COHAVORA_PLUGIN_E2EE_BLOCKED
                    ? QStringLiteral("e2ee_blocked_unsigned_pack")
                    : QStringLiteral("import_failed"))
                : QString::fromStdString(errCode);
        }
        return false;
    }
    if (outPackId) {
        *outPackId = QString::fromStdString(packId);
    }
    emit mediaPluginCatalogChanged();
    return true;
}

void MeetingCoordinator::applyAudioDenoiseMode(livekit::NoiseSuppressionMode mode, const QString &pluginId) {
    _sessionManager.setAudioDenoiseSelection(mode, pluginId);
    const auto &curPrefs = _sessionManager.mediaPreferences();
    const std::string nsOptions = curPrefs.audioDenoiseOptionsJson.trimmed().isEmpty()
        ? std::string("{}")
        : curPrefs.audioDenoiseOptionsJson.trimmed().toStdString();
    _lastAppliedNoiseSuppression = curPrefs.noiseSuppression;
    _lastAppliedNoiseSuppressionMode = curPrefs.noiseSuppressionMode;
    _lastAppliedAudioDenoisePluginId = curPrefs.audioDenoisePluginId;
    _lastAppliedAudioDenoiseOptionsJson = curPrefs.audioDenoiseOptionsJson;
    if (_localAudioSource) {
        _localAudioSource->ConfigureNoiseSuppression(
            mode,
            pluginId.trimmed().toStdString(),
            nsOptions,
            requiresEncryption());
    }
}

QString MeetingCoordinator::audioSourceDiagnosticsSummary() const {
    if (!_localAudioSource) {
        return {};
    }
    const auto snap = _localAudioSource->GetDiagnosticsSnapshot();
    const auto directive = _localAudioSource->GetPlatform3aDirective();
    return QCoreApplication::translate(
        "MeetingUI",
        "Backend: %1 路 Frames: %2 (bypassed %3) 路 P50/P99/Max: %4/%5/%6 us 路 3A: AEC=%7 OS_NS=%8")
        .arg(QString::fromLatin1(livekit::ToString(snap.ns_status.active_backend)))
        .arg(snap.frames_processed)
        .arg(snap.frames_bypassed)
        .arg(snap.frame_time_p50_us)
        .arg(snap.frame_time_p99_us)
        .arg(snap.frame_time_max_us)
        .arg(directive.keep_platform_aec ? QStringLiteral("on") : QStringLiteral("off"))
        .arg(directive.disable_platform_ns ? QStringLiteral("off") : QStringLiteral("on"));
}

} // namespace OpenMeeting
