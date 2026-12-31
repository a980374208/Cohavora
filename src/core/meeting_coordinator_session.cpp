// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/detail/meeting_coordinator_internal.h"
#include "src/core/detail/meeting_startup_transaction.h"
#include "src/core/meeting_session_generation.h"
#include "src/core/whiteboard/whiteboard_session_controller.h"
#include "src/media/audio_vad.h"
#include "src/net/service_endpoint_policy.h"
#include "src/plugin/plugin_host.h"
#include "src/plugin/video/video_effect_pipeline.h"
#include "src/plugin/gpu/desktop_gpu_effect_renderer_adapter.h"
#include "src/telemetry/diagnostic_pipeline.h"
#include "src/telemetry/log_redaction.h"
#include "src/telemetry/process_resource_sampler.h"
#include "src/telemetry/stability_ledger.h"
#include "src/telemetry/telemetry_report.h"
#include "src/ui/meeting_log_console.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QMetaMethod>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QThread>
#include <QtCore/QTimer>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <future>
#include <memory>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>

namespace OpenMeeting {
using namespace mc_detail;

namespace {
std::optional<MediaPreferences> ResolveEncryptionMediaPreferences(
        const MediaPreferences& requested, const livekit::MeetingEncryptionRequest& encryption) {
    auto effective = requested;
    if (encryption.mode != livekit::MeetingEncryptionMode::Required) return effective;
    const auto resolve = [](QString& codec) {
        codec = codec.trimmed().toLower();
        return codec == QStringLiteral("auto") ||
            codec == QStringLiteral("vp8") || codec == QStringLiteral("h264");
    };
    if (!resolve(effective.cameraVideoCodec) || !resolve(effective.screenShareVideoCodec)) return std::nullopt;
    return effective;
}
} // namespace

uint64_t MeetingCoordinator::prepareAdmission(
        AdmissionStage stage,
        const MediaPreferences &prefs,
        livekit::MeetingEncryptionRequest &encryption) {
    try { encryption.Validate(); }
    catch (const livekit::EncryptionRequestException&) {
        encryption.Revoke();
        failEncryptionAdmission(
            QCoreApplication::translate("MeetingUI", "A valid encryption key is required. Enter the key again."));
        return 0;
    }
    const auto effectivePrefs = ResolveEncryptionMediaPreferences(prefs, encryption);
    if (!effectivePrefs) {
        encryption.Revoke();
        failEncryptionAdmission(
            QCoreApplication::translate("MeetingUI", "Encrypted meetings support VP8 and H264. Select a supported camera and screen-sharing codec in Settings."));
        return 0;
    }
    const QPointer<MeetingCoordinator> owner(this);
    const auto generation = beginAdmission(stage);
    if (!owner || !generation || !owner->isAdmissionCurrent(generation, stage)) return 0;

    _admissionEncryption = std::move(encryption);
    _mediaPrefs = *effectivePrefs;
    _requestedAudioMuted = !_mediaPrefs.enableMicrophone;
    _requestedVideoEnabled = _mediaPrefs.enableVideo;
    ++_requestedAudioMuteRevision;
    ++_requestedVideoMuteRevision;
    _appliedAudioMuteRevision = _requestedAudioMuteRevision;
    _appliedVideoMuteRevision = _requestedVideoMuteRevision;
    _audioMuted = _requestedAudioMuted || !_localAudioAvailable;
    _videoEnabled = _requestedVideoEnabled && _localVideoAvailable;
    _localHandRaised = false;
    return generation;
}

void MeetingCoordinator::startRoomSession(const QString &url,
                                          const QString &token,
                                          uint64_t admissionGeneration) {
    if (!isAdmissionCurrent(admissionGeneration, AdmissionStage::ReadyToStart)) {
        qInfo() << "[Coordinator] Refuse to start room after session invalidation.";
        return;
    }
    _admissionStage = AdmissionStage::Starting;
    if (!_sessionOwner && !_sessionRuntime && !_sessionRunning && !_stopPending) {
        // A fresh window has already bound capture to these sources. There is
        // no previous session to retire; keep that binding for initial publish.
        beginRoomSession(url, token, admissionGeneration);
        return;
    }
    QPointer<MeetingCoordinator> owner(this);
    stopRoomSession([owner, url, token, admissionGeneration] {
        if (owner) owner->beginRoomSession(url, token, admissionGeneration);
    });
}

void MeetingCoordinator::CoordinatorRoomListener::deliverTelemetryOnUiThread(
    MeetingCoordinator* self, uint64_t generation,
    livekit::telemetry::SessionTelemetry::SnapshotPtr current) {
    if (!current || !self->isCurrentSessionGenerationOnUiThread(generation)) return;
    self->_detachedPreRoomTelemetryProjection.clear();
    self->_latestTelemetrySnapshot = current;
    const QPointer<MeetingCoordinator> owner(self);
    emit owner->topBarTelemetryChanged(ProjectTopBarTelemetrySummary(*current));
    // A direct receiver may destroy the coordinator, leave, or deliver a newer
    // snapshot on this same generation before the full projection is requested.
    if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation) ||
        owner->_latestTelemetrySnapshot != current) return;
    static const QMetaMethod kFullSnapshotSignal =
        QMetaMethod::fromSignal(&MeetingCoordinator::telemetrySnapshotChanged);
    if (owner->isSignalConnected(kFullSnapshotSignal)) {
        emit owner->telemetrySnapshotChanged(ProjectTelemetrySnapshot(*current));
    }
}

void MeetingCoordinator::beginRoomSession(const QString &url,
                                          const QString &token,
                                          uint64_t admissionGeneration) {
    QPointer<MeetingCoordinator> owner(this);
    if (!owner || !owner->isAdmissionCurrent(admissionGeneration, AdmissionStage::Starting)) {
        return;
    }

    owner->setState(MeetingState::ConnectingRoom, QCoreApplication::translate("MeetingUI", "Establishing a WebRTC connection..."));
    if (!owner || !owner->isAdmissionCurrent(admissionGeneration, AdmissionStage::Starting)) {
        return;
    }
    owner->_admissionStage = AdmissionStage::Consumed;
    livekit::diagnostic::Event stageEvent;
    stageEvent.kind = livekit::diagnostic::EventKind::AdmissionStageChanged;
    stageEvent.thread_role = livekit::diagnostic::ThreadRole::Ui;
    stageEvent.context.operation_id.Assign(
        owner->_admissionTelemetry.diagnosticOperationId.toStdString());
    stageEvent.context.anonymous_session_id.Assign(
        owner->_admissionTelemetry.anonymousSessionId.toStdString());
    stageEvent.stage = livekit::diagnostic::Stage::ConnectingRoom;
    livekit::diagnostic::EmitBusinessEvent(stageEvent);
    owner->_businessRoomSid.clear();
    auto roomStartHook = owner->_roomStartHook;
    if (roomStartHook) {
        roomStartHook(url, token);
        return;
    }

    _sessionRunning = true;
    _sessionUiGate = QtCallbackGate<MeetingCoordinator>::Create(this);
    _sessionOwner = std::make_shared<MeetingSessionOwner>();
    _ioContext = _sessionOwner->context;
    _sessionRuntime = std::make_shared<MeetingSessionRuntime>(
        *_ioContext,
        (_nextSessionGeneration = _admissionTelemetry.sessionGeneration
            ? _admissionTelemetry.sessionGeneration : NextMeetingSessionGeneration()),
        _sessionManager.userId(), _ioContext,
        _admissionTelemetry.anonymousSessionId.toStdString());
    _sessionOwner->runtime = _sessionRuntime;
    {
        cohavora::session::SessionStartConfig lifecycleConfig;
        lifecycleConfig.session_generation = _sessionRuntime->generation();
        lifecycleConfig.startup_mode = cohavora::session::StartupMode::BatchAllOrNothing;
        lifecycleConfig.reconnect_policy = cohavora::session::ReconnectMediaPolicy::PreserveIntent;
        lifecycleConfig.encryption_required =
            (_admissionEncryption.mode == livekit::MeetingEncryptionMode::Required);
        lifecycleConfig.audio_requirement = cohavora::session::TrackStartupRequirement::Optional;
        lifecycleConfig.video_requirement = cohavora::session::TrackStartupRequirement::Optional;
        _sessionLifecycle.BeginSession(lifecycleConfig);
    }
    if (auto board = _sessionRuntime->whiteboardController()) {
        const auto generation = _sessionRuntime->generation();
        board->SetCommandRejectedCallback(
            [gate = _sessionUiGate, generation](const std::string& commandId) {
                gate->Post([generation, id = QString::fromStdString(commandId)](MeetingCoordinator *self) {
                    if (self->isCurrentSessionGenerationOnUiThread(generation))
                        emit self->whiteboardCommandRejected(id);
                });
            });
    }

    _room = livekit::Room::Create(_ioContext->get_executor(), _ioContext);
    _sessionOwner->room = _room;
    if (const auto hook = _roomCreatedHookForInspection) {
        const auto room = _room;
        hook(*room);
        if (!owner || owner->_room != room || !owner->_sessionRunning) return;
    }
    applyRemoteAudioOverridesToRoom();
    livekit::diagnostic::Context roomDiagnosticContext;
    roomDiagnosticContext.anonymous_session_id.Assign(
        _admissionTelemetry.anonymousSessionId.toStdString());
    roomDiagnosticContext.parent_operation_id.Assign(
        _admissionTelemetry.diagnosticOperationId.toStdString());
    roomDiagnosticContext.session_generation = _nextSessionGeneration;
    roomDiagnosticContext.has_session_generation = true;
    _room->SetDiagnosticContext(roomDiagnosticContext);
    configureRemoteControlRuntimeOnUiThread();
    // Queue the snapshot sink before Admission/Startup can post their first
    // drain. The same strand then persists revision 1 instead of starting at 2.
    {
        auto session = _sessionRuntime;
        const auto generation = session->generation();
        const auto diagnosticSessionId =
            _admissionTelemetry.anonymousSessionId.toStdString();
        session->post([gate = _sessionUiGate, session, generation, diagnosticSessionId] {
            auto telemetry = session->telemetry();
            // The history worker still receives every revision. Only the Qt
            // projection is conflated, with one pending delivery per session.
            using SnapshotPtr = livekit::telemetry::SessionTelemetry::SnapshotPtr;
            auto latest = std::make_shared<std::atomic<SnapshotPtr>>();
            telemetry->SetSnapshotCallbackOnStrand(
                [gate, generation, diagnosticSessionId, latest](
                    livekit::telemetry::SessionTelemetry::SnapshotPtr snapshot) {
                    if (const auto store =
                            livekit::telemetry::InstalledTelemetryHistoryStore()) {
                        const auto ledger =
                            livekit::telemetry::InstalledStabilityLedger();
                        const bool accepted = store->SubmitSnapshot(
                            snapshot, ledger ? ledger->Summary()
                                             : livekit::telemetry::StabilitySummary{},
                            diagnosticSessionId);
                        if (!accepted && snapshot->session_complete) {
                            auto event = livekit::diagnostic::Event::Issue(
                                livekit::diagnostic::IssueCode::FinalSnapshotNotQueued);
                            event.thread_role = livekit::diagnostic::ThreadRole::Session;
                            event.context.session_generation = generation;
                            event.context.has_session_generation = true;
                            livekit::diagnostic::EmitBusinessEvent(event);
                        }
                    }
                    if (latest->exchange(std::move(snapshot))) return;
                    if (!gate->Post([generation, latest](MeetingCoordinator* self) {
                        CoordinatorRoomListener::deliverTelemetryOnUiThread(
                            self, generation, latest->exchange(nullptr));
                    })) latest->store(nullptr);
                });
        });
    }
    attachAdmissionTelemetry(_sessionRuntime->telemetry());
    _startupTelemetry = _sessionRuntime->telemetry();
    _startupTelemetryOperationId = _sessionRuntime->telemetry()->StartOperation(
        livekit::telemetry::OperationKind::Startup);
    _room->SetSessionTelemetry(_sessionRuntime->telemetry());
    _room->SetRemoteMediaRecoveryHandler(
        [weak_session = std::weak_ptr<MeetingSessionRuntime>(_sessionRuntime),
         weak_room = std::weak_ptr<livekit::Room>(_room)](
            const livekit::RemoteMediaRecoveryRequest& request) {
            const auto session = weak_session.lock();
            if (!session) return;
            session->post([session, weak_room, request] {
                const auto recovery_session =
                    std::weak_ptr<MeetingSessionRuntime>(session);
                session->requestRemoteMediaRecoveryOnStrand(
                    request,
                    [weak_room, recovery_session](livekit::RemoteMediaPlan plan) {
                        if (const auto room = weak_room.lock()) {
                            const auto result = room->ApplyRemoteMediaPlan(plan);
                            if (result.accepted) {
                                if (const auto current = recovery_session.lock()) {
                                    current->recordAcceptedVideoDemandOnStrand(
                                        current->videoDemandPlanOnStrand(),
                                        result.native_room_generation);
                                }
                            }
                        }
                    });
            });
        });
    {
        auto session = _sessionRuntime;
        auto room = _room;
        const auto generation = session->generation();
        const bool continuousStatsEnabled =
            _sessionManager.mediaPreferences().enableContinuousStatsSampling;
        session->post([gate = _sessionUiGate, session, room, generation, continuousStatsEnabled] {
            if (!gate->active()) return;
            auto telemetry = session->telemetry();
            if (continuousStatsEnabled) {
                mc_detail::SetStatsSamplingOnStrand(*telemetry, room, true);
            }
            auto process_resource_sampler =
                std::make_shared<livekit::telemetry::ProcessResourceSampler>();
            telemetry->StartRuntimeSamplingOnStrand(
                [process_resource_sampler] {
                    return process_resource_sampler->Sample();
                },
                [gate, weak_telemetry =
                           std::weak_ptr<livekit::telemetry::SessionTelemetry>(telemetry)](
                    std::uint64_t telemetry_generation,
                    std::uint64_t probe_id,
                    livekit::telemetry::SessionTelemetry::Clock::time_point) {
                    gate->Post([weak_telemetry, telemetry_generation, probe_id](MeetingCoordinator* self) {
                            if (!self->isCurrentSessionGenerationOnUiThread(
                                    telemetry_generation)) {
                                return;
                            }
                            if (const auto current = weak_telemetry.lock()) {
                                current->CompleteUiLagProbe(
                                    telemetry_generation, probe_id);
                            }
                        });
                });
            auto shareBackend = livekit::ScreenShareSession::ForRoom(room);
            shareBackend.dispatch_cleanup = [](std::function<void()> job) {
                SessionShutdownService::Instance().SubmitCleanup(std::move(job));
            };
            session->screenShareOnStrand() = std::make_shared<livekit::ScreenShareSession>(
                session->strand(), std::move(shareBackend),
                [gate, generation](livekit::ScreenShareSnapshot snapshot) {
                    gate->Post([generation, snapshot](MeetingCoordinator* self) {
                        self->applyScreenShareSnapshotOnUiThread(generation, snapshot);
                    });
                }, session->executorLifetime());
        });
    }
    _room->SetLogHandler([](const std::string &cat, const std::string &tag, const std::string &msg) {
        MeetingUI::LogCategory c = MeetingUI::LogCategory::General;
        if (cat == "WEBRTC") c = MeetingUI::LogCategory::WebRTC;
        else if (cat == "SIGNAL") c = MeetingUI::LogCategory::Signal;
        else if (cat == "TRACK") c = MeetingUI::LogCategory::Track;
        else if (cat == "ERROR") c = MeetingUI::LogCategory::Error;
        else if (cat == "MEDIA") c = MeetingUI::LogCategory::Media;
        MeetingUI::LogToConsole(c, QString::fromStdString(tag), QString::fromStdString(msg));
    });

    _roomListener = std::make_shared<CoordinatorRoomListener>(this, _sessionRuntime);
    _sessionOwner->listener = _roomListener;
    _room->AddListener(_roomListener);

    _collaboration.attach(*_sessionRuntime, *_room);
    replayLatestViewportIntentForCurrentSession();

    // Ensure local audio and video sources are ready (reuse existing instances to avoid recreating them and breaking device capture bindings)
    if (!_localAudioSource) {
        _localAudioSource = std::make_shared<livekit::AudioSource>(48000, 2);
    }
    if (_localAudioSource) {
        const auto &curPrefs = _sessionManager.mediaPreferences();
        const auto nsMode = curPrefs.noiseSuppression
            ? curPrefs.noiseSuppressionMode
            : livekit::NoiseSuppressionMode::Off;
        const std::string nsOptions = curPrefs.audioDenoiseOptionsJson.trimmed().isEmpty()
            ? std::string("{}")
            : curPrefs.audioDenoiseOptionsJson.trimmed().toStdString();
        _lastAppliedNoiseSuppression = curPrefs.noiseSuppression;
        _lastAppliedNoiseSuppressionMode = curPrefs.noiseSuppressionMode;
        _lastAppliedAudioDenoisePluginId = curPrefs.audioDenoisePluginId;
        _lastAppliedAudioDenoiseOptionsJson = curPrefs.audioDenoiseOptionsJson;
        _localAudioSource->ConfigureNoiseSuppression(
            nsMode,
            curPrefs.audioDenoisePluginId.toStdString(),
            nsOptions,
            _admissionEncryption.mode == livekit::MeetingEncryptionMode::Required);
    }
    _roomHasLocalTranscription = false;
    _recentTranscripts.clear();
    _localAudioLevel = 0.0f;
    _lastLocalAudioLevelEmitNs.store(0, std::memory_order_release);
    if (_localAudioLevelSubscription) {
        _localAudioLevelSubscription->disconnect();
        _localAudioLevelSubscription.reset();
    }
#ifdef _WIN32
    {
        auto gate = _sessionUiGate;
        const auto sessionGeneration = _sessionRuntime ? _sessionRuntime->generation() : 0;
        auto *lastNsPtr = &_lastLocalAudioLevelEmitNs;
        _localAudioLevelSubscription = _localAudioSource->subscribe(
            [gate, sessionGeneration, lastNsPtr](const livekit::AudioFrame &frame) {
                if (!gate || !gate->active() || sessionGeneration == 0) return;
                const auto nowNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
                auto prevNs = lastNsPtr->load(std::memory_order_relaxed);
                constexpr int64_t kIntervalNs = 33LL * 1000LL * 1000LL;
                if (prevNs != 0 && nowNs - prevNs < kIntervalNs) return;
                if (!lastNsPtr->compare_exchange_strong(
                        prevNs, nowNs, std::memory_order_acq_rel, std::memory_order_relaxed)) {
                    return;
                }
                const auto &pcm = frame.data();
                const float rms = livekit::AudioVad::CalculateRmsPcm16(pcm.data(), pcm.size());
                const float level = livekit::AudioVad::RmsToAudioLevel(rms);
                gate->Post([sessionGeneration, level](MeetingCoordinator *self) {
                    if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration)) return;
                    const float effective = self->_audioMuted ? 0.0f : level;
                    self->_localAudioLevel = effective;
                    emit self->localAudioLevelChanged(effective);
                });
            });
    }
#endif
    if (!_localVideoSource) {
        _localVideoSource = std::make_shared<livekit::VideoSource>(1280, 720);
    }
    ensureVideoEffectPipelineAttached();
    if (_videoEffectPipeline) {
        const bool e2eeReq = (_admissionEncryption.mode == livekit::MeetingEncryptionMode::Required);
        _videoEffectPipeline->SetE2eeRequired(e2eeReq);
        if (e2eeReq && _videoEffectController) {
            const auto cfg = _videoEffectController->GetConfig();
            if (cfg.external_plugin.active && !cfg.external_plugin.active_plugin_id.empty()) {
                bool isSigned = false;
                for (const auto &entry : cohavora::plugin::PluginHost::Instance().ListCatalog()) {
                    if (entry.plugin_id == cfg.external_plugin.active_plugin_id) {
                        isSigned = entry.is_builtin || entry.is_signed_verified;
                        break;
                    }
                }
                if (!isSigned) {
                    std::string err;
                    _videoEffectController->SetActiveExternalPlugin(
                        cfg.external_plugin.active_plugin_id, false, true, false, &err);
                    emit videoEffectConfigChanged(QString::fromStdString(_videoEffectController->GetConfigJson()));
                    if (!owner || owner->_admissionGeneration != admissionGeneration ||
                        !owner->_sessionRunning || !owner->_sessionOwner) return;
                }
            }
        }
    }

    const auto sessionGeneration = _sessionRuntime->generation();
    const auto gate = _sessionUiGate;
    _localPublicationRequests.clear();
    _cameraGeometryDirty = false;
    _uncertainCameraWithdrawal.reset();
    _appliedAudioMuteRevision = _requestedAudioMuteRevision;
    _appliedVideoMuteRevision = _requestedVideoMuteRevision;
    _sessionFrameTraceTrailerEnabled = FrameTracePacketTrailerEnabledForNextSession();
    try {
        MeetingStartupTransaction::Request request;
        request.url = url.toStdString();
        request.token = token.toStdString();
        request.audioSource = _localAudioSource;
        request.videoSource = _localVideoSource;
        request.preferences = _mediaPrefs;
        request.encryption = _admissionEncryption;
        request.audioMuted = _requestedAudioMuted;
        request.videoEnabled = _requestedVideoEnabled;
        request.audioAvailable = _localAudioAvailable;
        request.videoAvailable = _localVideoAvailable;
        request.allowInsecureTransport = isDebugHttpTransportEnabled();
        request.enableFrameTraceTrailer = _sessionFrameTraceTrailerEnabled;

        MeetingStartupTransaction::Delivery delivery;
        delivery.active = [gate] { return gate->active(); };
        delivery.connected = [gate, sessionGeneration] {
            return gate->Post([sessionGeneration](MeetingCoordinator* self) {
                self->presentConnectedRoomOnUiThread(sessionGeneration);
            });
        };
        delivery.published = [gate, sessionGeneration](MeetingStartupTransaction::Published result) {
            gate->Post([sessionGeneration, result = std::move(result)](MeetingCoordinator* self) {
                self->completeRoomStartupOnUiThread(
                    sessionGeneration, result.audio.lock(), result.video.lock(),
                    result.requestedAudioMuted, result.requestedVideoEnabled, result.plan);
            });
        };
        delivery.failed = [gate, sessionGeneration](QString title, QString detail) {
            gate->Post([sessionGeneration, title, detail](MeetingCoordinator* self) {
                self->failRoomStartupOnUiThread(sessionGeneration, title, detail);
            });
        };
        MeetingStartupTransaction::start(*_sessionOwner, std::move(request), std::move(delivery));
    } catch (...) {
        const QString diagnostic = QString::fromStdString(
            livekit::secure_log::ExceptionSummary("meeting_startup_thread"));
        auto event = livekit::diagnostic::Event::Issue(
            livekit::diagnostic::IssueCode::SessionHandlerFailed);
        event.thread_role = livekit::diagnostic::ThreadRole::Ui;
        livekit::diagnostic::EmitBusinessEvent(event);
        MeetingUI::LogToConsole(MeetingUI::LogCategory::Error, "STARTUP_THREAD", diagnostic);
        if (!owner) return;
        owner->failRoomStartupOnUiThread(
            sessionGeneration,
            QCoreApplication::translate("MeetingUI", "Room Connection Failed"),
            QCoreApplication::translate("MeetingUI", "Unable to start the meeting connection worker. Please try again."));
        return;
    }
}

void MeetingCoordinator::presentConnectedRoomOnUiThread(uint64_t sessionGeneration) {
    if (!isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
        _state != MeetingState::ConnectingRoom) return;
    const auto result = _sessionLifecycle.OnRoomConnected(sessionGeneration, _roster.nativeRoomGeneration);
    if (!result.accepted || !(result.actions & cohavora::session::kActionPresentRoom)) return;
    // Remote video can be shown while the batch is pending. Join notification
    // and operations that require local media wait for operational readiness.
    setState(MeetingState::InMeeting,
             QCoreApplication::translate("MeetingUI", "Connected to the meeting room. Starting local audio and video..."));
}

void MeetingCoordinator::completeRoomStartupOnUiThread(
    uint64_t sessionGeneration,
    std::shared_ptr<livekit::LocalAudioTrack> audioTrack,
    std::shared_ptr<livekit::LocalVideoTrack> videoTrack,
    bool requestedAudioMuted,
    bool requestedVideoEnabled,
    const StartupMediaPublishPlan& plan) {
    if (!isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
        _state == MeetingState::Leaving || _state == MeetingState::Idle || _state == MeetingState::Failed) {
        return;
    }
    const bool recovering = _sessionLifecycle.snapshot().phase == cohavora::session::SessionPhase::Reconnecting;
    const auto lifecycleResult = _sessionLifecycle.OnBatchMediaPublished(sessionGeneration);
    if (!lifecycleResult.accepted) {
        if (lifecycleResult.actions & cohavora::session::kActionCleanupLateTrack) {
            // Match the exact publication on the strand, never a successor's SID.
            if (audioTrack && audioTrack != _localAudioTrack) publishLocalTrackMute(audioTrack, true);
            if (videoTrack && videoTrack != _localVideoTrack) publishLocalTrackMute(videoTrack, true);
        }
        return;
    }

    QPointer<MeetingCoordinator> owner(this);
    const bool audioIntentUnchanged = _requestedAudioMuteRevision == _appliedAudioMuteRevision &&
        _requestedAudioMuted == requestedAudioMuted;
    const bool videoIntentUnchanged = _requestedVideoMuteRevision == _appliedVideoMuteRevision &&
        _requestedVideoEnabled == requestedVideoEnabled;
    if (audioIntentUnchanged) {
        _requestedAudioMuted = plan.effectiveAudioMuted;
        if (_requestedAudioMuted != requestedAudioMuted) {
            ++_requestedAudioMuteRevision;
        }
    }
    if (videoIntentUnchanged) {
        _requestedVideoEnabled = plan.effectiveVideoEnabled;
        if (_requestedVideoEnabled != requestedVideoEnabled) {
            ++_requestedVideoMuteRevision;
        }
    }
    // Room may have withdrawn a publication while its weak delivery was queued.
    // A still-live wrapper or a reused SID is not proof of current ownership.
    const bool liveAudio = plan.publishAudio && isLocalTrackCurrentlyPublished(audioTrack);
    const bool liveVideo = plan.publishVideo && isLocalTrackCurrentlyPublished(videoTrack);
    const bool pending = lifecycleResult.snapshot.reconnect_pending;
    if (!pending) {
        // Normal withdrawals follow OnLocalTrackUnpublished. During a room
        // replacement preserve intent until the recovered permissions are known.
        if ((!canPublishLocalTrackSource(livekit::TrackSource::Microphone) ||
             (!recovering && plan.publishAudio && !liveAudio && audioIntentUnchanged)) &&
            !std::exchange(_requestedAudioMuted, true)) ++_requestedAudioMuteRevision;
        if ((!canPublishLocalTrackSource(livekit::TrackSource::Camera) ||
             (!recovering && plan.publishVideo && !liveVideo && videoIntentUnchanged)) &&
            std::exchange(_requestedVideoEnabled, false)) ++_requestedVideoMuteRevision;
        if (!liveAudio) audioTrack.reset();
        if (!liveVideo) videoTrack.reset();
    }
    _audioMuted = !liveAudio || _requestedAudioMuted || !_localAudioAvailable;
    _videoEnabled = liveVideo && _requestedVideoEnabled && _localVideoAvailable;
    _localAudioTrack = std::move(audioTrack);
    _localVideoTrack = std::move(videoTrack);
    // AddTrack carries the initial state. A device failure or user action may
    // have changed it while publication was pending; send the final state too.
    publishLocalTrackMute(_localAudioTrack, _audioMuted);
    publishLocalTrackMute(_localVideoTrack, !_videoEnabled);
    if (_joinTiming) {
        _joinTiming->Media(!requestedAudioMuted, requestedVideoEnabled,
            _localAudioAvailable && liveAudio, _localVideoAvailable && liveVideo);
        _joinTiming->businessOutcome =
            (!requestedAudioMuted && (!_localAudioAvailable || !liveAudio)) ||
            (requestedVideoEnabled && (!_localVideoAvailable || !liveVideo))
            ? livekit::diagnostic::Outcome::DegradedSuccess : livekit::diagnostic::Outcome::Success;
    }
    ensureLocalParticipant();
    for (auto &[_, participant] : _roster.participants) {
        if (!participant.isLocal) continue;
        participant.isAudioMuted = _audioMuted;
        participant.isVideoEnabled = _videoEnabled;
        break;
    }
    if (!tryCommitOperationalStateOnUiThread(
            sessionGeneration, QCoreApplication::translate("MeetingUI", "Local audio and video are ready. Connected to the meeting room."))) {
        return;
    }
    // If transport recovered before the batch, OnReconnected could not yet
    // reconcile these requests. Later recovery uses the normal reconnect path.
    if (isMeetingReady() && _room && _room->local_participant()) {
        if (!_localAudioTrack && !_requestedAudioMuted && _localAudioAvailable)
            publishLocalTrackOnDemand(livekit::TrackSource::Microphone);
        if (!_localVideoTrack && _requestedVideoEnabled && _localVideoAvailable &&
            !publishLocalTrackOnDemand(livekit::TrackSource::Camera)) {
            applyLocalVideoState(true);
            if (!owner || !owner->isCurrentSessionGenerationOnUiThread(sessionGeneration)) return;
        }
    }
    configureDanmakuAndPollOnUiThread();
    updateParticipantListAndNotify();
    if (!owner || !owner->isCurrentSessionGenerationOnUiThread(sessionGeneration)) {
        return;
    }
    emit owner->localAudioMuteChanged(owner->_audioMuted);
    if (!owner || !owner->isCurrentSessionGenerationOnUiThread(sessionGeneration)) {
        return;
    }
    emit owner->localVideoEnableChanged(owner->_videoEnabled);
}

void MeetingCoordinator::completeRoomStartupDegradedOnUiThread(
    uint64_t sessionGeneration,
    const QString &title,
    const QString &detail) {
    QPointer<MeetingCoordinator> owner(this);
    retireLocalTrackOnUiThread(livekit::TrackSource::Microphone);
    retireLocalTrackOnUiThread(livekit::TrackSource::Camera);
    _localPublicationRequests.clear();
    _cameraGeometryDirty = false;
    _uncertainCameraWithdrawal.reset();
    _audioMuted = true;
    _videoEnabled = false;
    ensureLocalParticipant();
    for (auto &[_, participant] : _roster.participants) {
        if (!participant.isLocal) continue;
        participant.isAudioMuted = true;
        participant.isVideoEnabled = false;
        break;
    }
    if (_joinTiming) _joinTiming->businessOutcome = livekit::diagnostic::Outcome::DegradedSuccess;
    if (!tryCommitOperationalStateOnUiThread(
            sessionGeneration, QCoreApplication::translate("MeetingUI", "Local media is unavailable. Switched to receive-only mode."))) {
        return;
    }
    configureDanmakuAndPollOnUiThread();

    updateParticipantListAndNotify();
    if (!owner || !owner->isCurrentSessionGenerationOnUiThread(sessionGeneration)) {
        return;
    }
    emit owner->localAudioMuteChanged(true);
    if (!owner || !owner->isCurrentSessionGenerationOnUiThread(sessionGeneration)) {
        return;
    }
    emit owner->localVideoEnableChanged(false);
    if (!owner || !owner->isCurrentSessionGenerationOnUiThread(sessionGeneration)) {
        return;
    }
    emit owner->errorOccurred(
        title, QCoreApplication::translate("MeetingUI", "%1 (automatically switched to receive-only mode)").arg(detail));
}

bool MeetingCoordinator::tryCommitOperationalStateOnUiThread(
    uint64_t sessionGeneration,
    const QString &detail) {
    if (!isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
        _state == MeetingState::Leaving || _state == MeetingState::Idle) {
        return false;
    }
    const auto snapshot = _sessionLifecycle.snapshot();
    if (snapshot.session_generation != sessionGeneration) return false;
    if (!snapshot.operational_ready) {
        return true;
    }

    QPointer<MeetingCoordinator> owner(this);
    const auto current = [&] {
        return owner && owner->isCurrentSessionGenerationOnUiThread(sessionGeneration) &&
            owner->isMeetingReady();
    };
    setState(MeetingState::InMeeting, detail);
    if (!current()) return false;
    if (owner->_joinedNotificationGeneration != sessionGeneration) {
        owner->_joinedNotificationGeneration = sessionGeneration;
        const auto outcome = snapshot.startup_outcome == cohavora::session::StartupOutcome::Committed
            ? livekit::telemetry::OperationOutcome::Success
            : livekit::telemetry::OperationOutcome::DegradedSuccess;
        owner->finishStartupTelemetry(outcome);
        owner->finishAdmissionTelemetry(owner->_admissionGeneration, outcome);
        if (owner->_joinTiming) owner->_joinTiming->businessReady = true;
        const QString meetingId = owner->_currentMeetingId;
        emit owner->meetingJoinedSuccessfully(meetingId);
        if (!current()) return false;
    }
    // InMeeting may already expose remote media while local publication is
    // pending. Publish command readiness even when the state enum is unchanged.
    emit owner->screenShareAvailabilityChanged(owner->canStartScreenShare());
    return current();
}

void MeetingCoordinator::failRoomStartupOnUiThread(
    uint64_t sessionGeneration,
    const QString &title,
    const QString &detail) {
    if (!isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
        _state == MeetingState::Leaving || _state == MeetingState::Idle || _state == MeetingState::Failed) {
        return;
    }

    const auto result = _sessionLifecycle.snapshot().phase == cohavora::session::SessionPhase::ConnectingRoom
        ? _sessionLifecycle.OnConnectFailed(sessionGeneration)
        : _sessionLifecycle.OnBatchMediaFailed(sessionGeneration);
    if (!result.accepted) return;
    if (result.actions & cohavora::session::kActionNotifyDegraded) {
        completeRoomStartupDegradedOnUiThread(sessionGeneration, title,
            QCoreApplication::translate("MeetingUI", "Local audio and video could not be started"));
        return;
    }
    if (!(result.actions & cohavora::session::kActionRollbackRoom)) return;

    finishStartupTelemetry(livekit::telemetry::OperationOutcome::Failure);
    finishAdmissionTelemetry(
        _admissionGeneration, livekit::telemetry::OperationOutcome::Failure);

    // A failed startup retires the entire Room, including any partial publication.
    QPointer<MeetingCoordinator> owner(this);
    const auto admission = _admissionGeneration;
    const QString meetingId = _currentMeetingId;
    const auto leaveContext = admissionHttpContext();
    setState(MeetingState::Leaving, QCoreApplication::translate("MeetingUI", "Local media startup failed. Rolling back the room session..."));
    if (!owner || owner->_admissionGeneration != admission ||
        !owner->isCurrentSessionGenerationOnUiThread(sessionGeneration)) return;
    owner->notifyBackendLeaveBestEffort(meetingId, leaveContext, sessionGeneration);
    if (!owner || owner->_admissionGeneration != admission ||
        !owner->isCurrentSessionGenerationOnUiThread(sessionGeneration)) return;
    stopRoomSession([owner, admission, sessionGeneration, title, detail] {
        if (!owner || owner->_admissionGeneration != admission || owner->_sessionInvalidated ||
            owner->_nextSessionGeneration != sessionGeneration ||
            owner->_sessionLifecycle.snapshot().phase != cohavora::session::SessionPhase::Failed) return;
        owner->setState(MeetingState::Failed, detail);
        if (owner && owner->_admissionGeneration == admission && owner->_state == MeetingState::Failed)
            emit owner->errorOccurred(title, detail);
    });
}

std::shared_ptr<livekit::diagnostic::UiTimingMeasurement> MeetingCoordinator::beginLeaveTiming() {
    using namespace livekit::diagnostic;
    if (_leaveTiming && !_leaveTiming->terminal()) return _leaveTiming;
    _leaveTiming = std::make_shared<UiTimingMeasurement>(TimingMetric::LeaveComplete, TimingScene::Meeting);
    _leaveTiming->Bind(diagnosticContext());
    return _leaveTiming;
}

namespace {

// This job owns a detached generation. It can drain after the coordinator is
// destroyed. SessionShutdownService retains the whole job if a barrier fails.
struct SessionRetirement final {
    std::shared_ptr<MeetingSessionOwner> resources;
    std::shared_ptr<livekit::VideoSource> retiredVideoSource;
    std::shared_ptr<cohavora::plugin::VideoEffectPipeline> retiredEffectPipeline;
    std::shared_ptr<livekit::telemetry::StabilityLedger> stability;
    std::string stabilityId;

    bool needsWorker() const {
        return resources || (stability && !stabilityId.empty()) ||
            (retiredVideoSource && retiredVideoSource->HasInFlightInterceptor()) ||
            (retiredEffectPipeline && retiredEffectPipeline->NeedsAsyncShutdown());
    }

    void operator()() const {
        if (!resources) {
            stopLocalMedia();
            finishStabilitySession();
            return;
        }

        const auto runtime = resources->runtime;
        // Thread creation can fail after initialization was posted. Only then
        // is the cleanup worker the sole runner for this pre-connect context.
        // Its barriers need no network or UI callback. Never block waiting
        // for a nonexistent runner if a barrier cannot make progress.
        const auto awaitBarrier = [&](auto& future) {
            if (!resources->thread.joinable()) {
                while (future.wait_for(std::chrono::seconds::zero()) != std::future_status::ready) {
                    if (resources->context->poll_one() == 0) {
                        throw std::runtime_error("Unstarted session shutdown barrier stalled");
                    }
                }
            }
            return future.get();
        };
        auto quiesced = std::make_shared<std::promise<livekit::ScreenShareCaptureResources>>();
        auto captureReady = quiesced->get_future();
        asio::post(runtime->strand(), [runtime, quiesced] {
            try {
                runtime->stopAcceptingDataOnStrand();
                runtime->remoteControlTimerOnStrand().cancel();
                if (auto control = std::exchange(runtime->remoteControlOnStrand(), {})) control->stop();
                runtime->stopVideoDemandOnStrand();
                livekit::ScreenShareCaptureResources capture;
                if (auto share = std::exchange(runtime->screenShareOnStrand(), {}))
                    capture = share->TakeCapturesForShutdown();
                if (auto board = runtime->whiteboardController()) board->RetireOnStrand();
                runtime->inboundAssemblerOnStrand().ClearAll();
                runtime->inboundTransferTicketsOnStrand().clear();
                runtime->inboundTextDedupOnStrand().clearAndShrink();
                quiesced->set_value(std::move(capture));
            } catch (...) {
                quiesced->set_exception(std::current_exception());
            }
        });
        auto captures = awaitBarrier(captureReady);
        if (captures.desktop) captures.desktop->Stop();
        if (captures.system_audio) captures.system_audio->Stop();
        captures.desktop.reset();
        captures.system_audio.reset();
        stopLocalMedia();
        if (resources->room) {
            if (resources->listener) resources->room->RemoveListener(resources->listener);
            resources->room->Retire();
        }
        // Complete the stability ledger before the final history snapshot.
        finishStabilitySession();
        auto stopped = std::make_shared<std::promise<void>>();
        auto stoppedFuture = stopped->get_future();
        asio::post(runtime->strand(), [runtime, stopped] {
            try {
                runtime->stopTelemetryOnStrand([stopped] { stopped->set_value(); });
            } catch (...) {
                stopped->set_exception(std::current_exception());
            }
        });
        awaitBarrier(stoppedFuture);
        resources->work->reset();
        // Natural drain also completes cancelled startup/share coroutines.
        if (resources->thread.joinable()) {
            resources->thread.join();
        } else {
            resources->context->poll();
            if (!resources->context->stopped()) {
                throw std::runtime_error("Unstarted session still owns asynchronous work");
            }
        }
        resources->retiredMedia.clear();
        resources->listener.reset();
        resources->runtime.reset();
        resources->room.reset();
        resources->work.reset();
        // External retired Room/runtime/telemetry owners retain their lease.
    }

private:
    void stopLocalMedia() const {
        if (retiredVideoSource) {
            retiredVideoSource->ClearFrameInterceptor();
            retiredVideoSource->SwapOnStop();
        }
        if (retiredEffectPipeline) {
            retiredEffectPipeline->SetE2eeRequired(false);
            retiredEffectPipeline->Stop();
        }
    }

    void finishStabilitySession() const {
        if (stability && !stabilityId.empty()) {
            stability->FinishSession(stabilityId, livekit::telemetry::StabilitySessionTerminal::Stopped);
        }
    }
};

} // namespace

void MeetingCoordinator::stopRoomSession(std::function<void()> completion) {
    stopRemoteControl();
    cancelEncryptionRecovery();
    Q_ASSERT(QThread::currentThread() == thread());
    if (completion) _stopCompletion = std::move(completion);
    if (_stopPending) return;
    const auto generation = _nextSessionGeneration;
    finishStartupTelemetry(livekit::telemetry::OperationOutcome::Cancelled);
    // Transport can disconnect while a committed batch still awaits recovery.
    // A replacement admission may already own a different reserved generation.
    if (_sessionRuntime && _sessionRuntime->generation() == generation &&
        _admissionTelemetry.sessionGeneration == generation && !_admissionTelemetry.terminal) {
        finishAdmissionTelemetry(_admissionGeneration, livekit::telemetry::OperationOutcome::Cancelled);
    }
    _screenShare.retire();
    _sessionLifecycle.OnCancelOrLeave(_nextSessionGeneration);
    _sessionFrameTraceTrailerEnabled = false;
    const bool wasRunning = _sessionRunning.exchange(false, std::memory_order_acq_rel);
    _sessionUiGate->Revoke();
    _localPublicationRequests.clear();
    _cameraGeometryDirty = false;
    _uncertainCameraWithdrawal.reset();
    if (_sessionRuntime) _sessionRuntime->revokeCallbacks();

    auto resources = std::move(_sessionOwner);
    const auto serial = ++_stopSerial;
    std::vector<QString> failedOutbound;
    auto failedInbound = _attachments.retireInbound();
    const auto cancelledOutbound = _attachments.retireOutbound();
    for (const auto& task : cancelledOutbound) {
        EmitTransferTerminal(diagnosticContext(), QString::fromStdString(task.media_type),
            livekit::diagnostic::TransferDirection::Send,
            livekit::diagnostic::Outcome::Cancelled,
            static_cast<std::uint64_t>((std::max)(std::int64_t{0}, task.total_size)));
        if (!task.message_id.empty()) {
            failedOutbound.push_back(QString::fromStdString(task.message_id));
        }
    }
    for (std::size_t i = 0; i < failedInbound.size(); ++i) {
        EmitTransferTerminal(diagnosticContext(), {},
            livekit::diagnostic::TransferDirection::Receive,
            livekit::diagnostic::Outcome::Cancelled, 0);
    }

    SessionRetirement retirement{
        std::move(resources),
        _localVideoSource,
        std::move(_videoEffectPipeline),
        std::move(_activeStabilityLedger),
        std::exchange(_activeStabilitySessionId, {}),
    };
    if (retirement.retiredVideoSource) {
        // Revoke admission now. The worker drains callbacks before freeing buffers.
        retirement.retiredVideoSource->DisableFrameInterceptor();
    }
    _videoEffectPipeline = std::make_shared<cohavora::plugin::VideoEffectPipeline>(_videoEffectController);
    _videoEffectPipeline->SetRenderer(std::make_shared<cohavora::plugin::DesktopGpuEffectRendererAdapter>());

    const bool hasHeavyCleanup = retirement.needsWorker();
    if (!hasHeavyCleanup) {
        retirement();
        retirement.retiredVideoSource.reset();
        retirement.retiredEffectPipeline.reset();
    }

    _stopPending = hasHeavyCleanup;
    if (retirement.resources) {
        retirement.resources->retiredMedia = {
            std::move(_localAudioTrack), std::move(_localVideoTrack),
            std::move(_localAudioSource), std::move(_localVideoSource)};
        for (const auto& [_, tracks] : _roster.videoTracks)
            for (const auto& [trackId, presentation] : tracks)
                retirement.resources->retiredMedia.push_back(presentation.track);
        for (const auto& [_, audio] : _roster.audioTracks)
            retirement.resources->retiredMedia.push_back(audio.track);
    }
    _roomListener.reset();
    _collaboration.retire();
    if (_localAudioLevelSubscription) {
        _localAudioLevelSubscription->disconnect();
        _localAudioLevelSubscription.reset();
    }
    _localAudioLevel = 0.0f;
    const bool wasHandRaised = std::exchange(_localHandRaised, false);
    _roomHasLocalTranscription = false;
    _recentTranscripts.clear();
    _ignoredTranscriptionSenderIdentity.clear();
    _roster.resetSession();
    _room.reset();
    _sessionRuntime.reset();
    _ioContext.reset();
    _localAudioTrack.reset();
    _localVideoTrack.reset();
    _localAudioSource.reset();
    _localVideoSource.reset();
    _acceptedVideoDemandPlan = {};
    _whiteboardSnapshot.clear();
    _whiteboardSequence = 0;
    _whiteboardState = static_cast<int>(livekit::whiteboard::CollaborationState::Retired);
    _whiteboardAuthority.clear();
    _whiteboardLocalActor.clear();
    _whiteboardLocked = false;
    _whiteboardWritersOpen = true;
    _whiteboardCanEdit = false;
    _whiteboardCanAdmin = false;
    _whiteboardAssets.clear();
    _whiteboardStatus.clear();
    const bool hadWhiteboard = std::exchange(_whiteboardHasContent, false);

    // Revoke UI producers before enqueuing native shutdown. Their managed
    // capture retirement jobs precede this session's cleanup on the same worker.
    QPointer<MeetingCoordinator> owner(this);
    const auto gate = _uiGate;
    const auto leaveTiming = _leaveTiming;
    // Direct listeners may delete the coordinator. Finish detaching this
    // generation before notifying them and retire only the captured owners.
    const auto canNotify = [&] {
        return owner && gate->active() && owner->_stopSerial == serial &&
            owner->_nextSessionGeneration == generation && !owner->_sessionRunning;
    };
    if (wasHandRaised && canNotify()) emit owner->localHandRaisedChanged(false);
    if (hadWhiteboard && canNotify()) emit owner->whiteboardContentChanged(false);
    if (retirement.resources && canNotify()) emit owner->sessionStopping();

    auto deliver = [serial, generation, hadSession = wasRunning || bool(retirement.resources),
                    failedOutbound = std::move(failedOutbound),
                    failedInbound = std::move(failedInbound)](MeetingCoordinator* self) {
            QPointer<MeetingCoordinator> owner(self);
            const auto current = [&] {
                return owner && owner->_stopSerial == serial &&
                    owner->_nextSessionGeneration == generation && !owner->_sessionRunning;
            };
            if (!current()) return;
            self->_stopPending = false;
            auto continuation = std::move(self->_stopCompletion);
            for (const auto& id : failedOutbound) {
                emit owner->chatMessageSendFailed(id, QCoreApplication::translate("MeetingUI", "Meeting Left"));
                if (!current()) return;
            }
            for (const auto& id : failedInbound) {
                emit owner->chatMediaReceivingFailed(id, QCoreApplication::translate("MeetingUI", "You have left the meeting"));
                if (!current()) return;
            }
            if (current()) {
                self->_sessionLifecycle.CompleteTeardown(generation);
            }
            if (hadSession) emit owner->sessionShutdownFinished();
            if (current() && continuation) continuation();
    };
    auto finish = [gate, deliver] {
        gate->Post(deliver);
    };

    if (canNotify() && owner->_stopPending) {
        QTimer::singleShot(500, owner, [owner, serial, generation] {
            if (!owner || !owner->_stopPending || owner->_stopSerial != serial ||
                owner->_nextSessionGeneration != generation || owner->_sessionRunning) return;
            qInfo() << "[Coordinator] Session cleanup is still draining.";
            emit owner->sessionShutdownSlow();
        });
    }
    auto failed = [gate, serial, generation](std::exception_ptr failure) {
        if (!failure) return;
        gate->Post([serial, generation](MeetingCoordinator* self) {
            if (self->_stopSerial != serial || self->_nextSessionGeneration != generation ||
                self->_sessionRunning) return;
            // The service retains failed native owners and keeps drain pending.
            // Do not report Idle or admit a replacement over unsafe resources.
            emit self->errorOccurred(
                QCoreApplication::translate("MeetingUI", "Meeting Shutdown Failed"),
                QCoreApplication::translate("MeetingUI", "Media cleanup failed. The session remains closed while its resources are retained."));
        });
    };
    auto completed = [finish, failed, leaveTiming, owner](std::exception_ptr failure) {
        if (failure) failed(failure);
        else finish();
        if (leaveTiming) {
            // Enqueue after the normal SessionStopped continuation. If its UI
            // owner was already deleted, the drained native shutdown itself is
            // the value-only closing terminal; never retain a retired owner.
            QMetaObject::invokeMethod(QCoreApplication::instance(), [leaveTiming, failure, owner] {
                if (failure) leaveTiming->Finish(livekit::diagnostic::Outcome::Failure);
                else if (!owner) {
                    leaveTiming->businessOutcome = livekit::diagnostic::Outcome::Success;
                    leaveTiming->businessReady = true;
                }
            }, Qt::QueuedConnection);
        }
    };

    if (retirement.resources) {
        SessionShutdownService::Instance().SubmitSessionCleanup(std::move(retirement), completed);
    } else if (hasHeavyCleanup) {
        SessionShutdownService::Instance().SubmitCleanup(std::move(retirement), completed);
    } else if (owner && gate->active()) {
        // Admission-only sessions have no native work to await.
        deliver(owner);
    }
}

void MeetingCoordinator::retireLocalTrackOnUiThread(livekit::TrackSource source) {
    // The Room owns publication teardown. Detach the coordinator's lease first,
    // and release it on the same cleanup worker used for session retirement.
    std::shared_ptr<livekit::Track> retired;
    if (source == livekit::TrackSource::Microphone) retired = std::move(_localAudioTrack);
    if (source == livekit::TrackSource::Camera) retired = std::move(_localVideoTrack);
    if (retired) {
        SessionShutdownService::Instance().SubmitCleanup(
            [retired = std::move(retired)]() mutable { retired.reset(); });
    }
}

void MeetingCoordinator::publishLocalTrackMute(
    const std::shared_ptr<livekit::Track> &track, bool muted) {
    const bool isAudio = (track && track == _localAudioTrack);
    const bool isVideo = (track && track == _localVideoTrack);
    if (!track || !_sessionRuntime || !_sessionRunning || !_room) return;
    auto session = _sessionRuntime;
    auto room = _room;
    auto local = room->local_participant();
    if (!local) return;
    const uint64_t generation = _nextSessionGeneration;
    const uint64_t revision = isAudio
        ? _requestedAudioMuteRevision
        : (isVideo ? _requestedVideoMuteRevision : 0);
    session->post([gate = _sessionUiGate, session, room, local, track, muted,
                                       generation, isAudio, isVideo, revision] {
        if (!session->acceptsDataOnStrand() || room->local_participant() != local) return;
        // Resolve the SID from the live publication, never from a track CID or
        // a retired session. SetMuted applies native state and informs the SFU.
        bool applied = false;
        for (const auto &[sid, publication] : local->tracks()) {
            if (!sid.empty() && publication && publication->track() == track) {
                local->SetMuted(sid, muted);
                applied = true;
                break;
            }
        }
        if (applied && revision != 0 && gate) {
            gate->Post([generation, isAudio, isVideo, revision, target = std::weak_ptr(track)](MeetingCoordinator *self) {
                if (!self->isCurrentSessionGenerationOnUiThread(generation)) return;
                const auto current = target.lock();
                if (!current) return;
                if (isAudio && current == self->_localAudioTrack && revision == self->_requestedAudioMuteRevision)
                    self->_appliedAudioMuteRevision = revision;
                if (isVideo && current == self->_localVideoTrack && revision == self->_requestedVideoMuteRevision)
                    self->_appliedVideoMuteRevision = revision;
            });
        }
    });
}

void MeetingCoordinator::finishLocalPublicationOnUiThread(
    uint64_t generation, livekit::TrackSource source, uint64_t requestId,
    const std::shared_ptr<livekit::Track>& published) {
    Q_ASSERT(QThread::currentThread() == thread());
    if (!isCurrentSessionGenerationOnUiThread(generation)) return;
    const auto request = _localPublicationRequests.take(generation, source, requestId);
    if (!request) return;
    const bool audio = source == livekit::TrackSource::Microphone;
    // A replacement may already own this source. No result is entitled to
    // mutate that track, even if the server reassigned the same SID.
    if (audio ? bool(_localAudioTrack) : bool(_localVideoTrack)) return;
    const auto& lifecycle = _sessionLifecycle.snapshot();
    if (!lifecycle.startup_committed || lifecycle.listen_only) return;
    const bool recovering = lifecycle.reconnect_pending;
    const bool adopted = published && (recovering || isLocalTrackCurrentlyPublished(published));
    if (adopted) {
        if (audio) _localAudioTrack = std::static_pointer_cast<livekit::LocalAudioTrack>(published);
        else _localVideoTrack = std::static_pointer_cast<livekit::LocalVideoTrack>(published);
    }
    // Room recovery can replace the LocalParticipant. Revalidate membership
    // and reapply the latest user intent when transport readiness is restored.
    if (recovering || !isMeetingReady()) return;
    if (audio) {
        const bool rollback = !canPublishLocalTrackSource(source) ||
            (!adopted && request->intentRevision == _requestedAudioMuteRevision);
        if (rollback && !_requestedAudioMuted) {
            _requestedAudioMuted = true;
            ++_requestedAudioMuteRevision;
        }
        applyLocalAudioState();
    } else {
        applyLocalVideoState(!adopted && request->intentRevision == _requestedVideoMuteRevision);
    }
}

void MeetingCoordinator::unpublishCameraForResize() {
    const auto session = _sessionRuntime;
    const auto camera = _localVideoTrack;
    if (!session || !camera) return;
    const auto generation = session->generation();
    const auto id = _localPublicationRequests.begin(
        generation, livekit::TrackSource::Camera, _requestedVideoMuteRevision);
    if (!id) return;
    // Keep the coordinator lease until the unpublish receipt. Session stop
    // can then retire it through the normal media teardown even mid-handoff.
    const auto finish = [gate = _sessionUiGate, generation, id = *id, weak = std::weak_ptr(camera)](
            bool removed, std::weak_ptr<livekit::TrackPublication> uncertain = {}) {
        gate->Post([generation, id, weak, removed, uncertain](MeetingCoordinator* self) {
            self->finishCameraUnpublish(generation, id, weak.lock(), removed, uncertain);
        });
    };
    try {
        // Reserve the request before lookup. Even a concurrent withdrawal now
        // has one queued terminal receipt after the UI sees the pending intent.
        const auto local = _room->local_participant();
        std::string sid;
        std::shared_ptr<livekit::TrackPublication> publication;
        if (local) for (const auto &[key, item] : local->tracks()) {
            if (!key.empty() && item && item->track() == camera) {
                sid = key;
                publication = item;
                break;
            }
        }
        if (!publication) {
            finish(false);
            return;
        }
        asio::co_spawn(session->strand(),
            [gate = _sessionUiGate, session, room = _room, native = _room->session_generation(),
             camera, local, sid, publication, finish]() -> asio::awaitable<void> {
                session->assertOnStrand();
                if (!gate->active() || !session->acceptsDataOnStrand()) co_return;
                bool removed = false;
                try {
                    if (room->session_generation() == native && room->local_participant() == local &&
                        local->get_publication(sid) == publication && publication->track() == camera &&
                        local->permission().AllowsTrackSource(livekit::TrackSource::Camera)) {
                        camera->set_muted(true);
                        removed = (co_await local->UnpublishTrackAsync(sid)) == publication;
                    }
                } catch (const livekit::OperationError& error) {
                    MeetingUI::LogToConsole(MeetingUI::LogCategory::Error, "PUBLISH",
                        QString::fromStdString(livekit::secure_log::ExceptionSummary("camera_resize_unpublish")));
                    // The signaling task may still remove the sender after
                    // its deadline even if the publication remains mapped.
                    if (error.code() == livekit::OperationErrorCode::StateUncertain ||
                        error.code() == livekit::OperationErrorCode::TrackUnpublishTimeout) {
                        finish(false, publication);
                        co_return;
                    }
                } catch (...) {
                    MeetingUI::LogToConsole(MeetingUI::LogCategory::Error, "PUBLISH",
                        QString::fromStdString(livekit::secure_log::ExceptionSummary("camera_resize_unpublish")));
                }
                finish(removed);
            }, asio::detached);
    } catch (...) {
        finish(false);
    }
}

void MeetingCoordinator::finishCameraUnpublish(uint64_t generation, uint64_t requestId,
        const std::shared_ptr<livekit::LocalVideoTrack>& camera, bool removed,
        std::weak_ptr<livekit::TrackPublication> uncertain) {
    Q_ASSERT(QThread::currentThread() == thread());
    if (!isCurrentSessionGenerationOnUiThread(generation)) return;
    constexpr auto source = livekit::TrackSource::Camera;
    const auto request = _localPublicationRequests.take(generation, source, requestId);
    if (!request || !camera || camera != _localVideoTrack) return;
    if (!uncertain.expired()) _uncertainCameraWithdrawal = std::move(uncertain);
    if (!isMeetingReady()) return;
    // Reconnect may already have republished this same track. A failed
    // withdrawal cannot authorize a second sender or cancel a newer intent.
    const bool detached = removed && !isLocalTrackCurrentlyPublished(camera);
    if (detached && _requestedVideoEnabled &&
        _localVideoAvailable && _localVideoSource == camera->source()) {
        _localVideoTrack.reset();
        try {
            if (publishLocalTrackOnDemand(source, camera)) return;
        } catch (...) {
            MeetingUI::LogToConsole(MeetingUI::LogCategory::Error, "PUBLISH",
                QString::fromStdString(livekit::secure_log::ExceptionSummary("camera_resize_publish")));
        }
        _localVideoTrack = camera;
        retireLocalTrackOnUiThread(source);
        applyLocalVideoState(true);
        return;
    }
    applyLocalVideoState(!detached && request->intentRevision == _requestedVideoMuteRevision);
}

bool MeetingCoordinator::publishLocalTrackOnDemand(livekit::TrackSource source,
        std::shared_ptr<livekit::LocalVideoTrack> reuseCamera) {
    const bool audio = source == livekit::TrackSource::Microphone;
    if ((!audio && source != livekit::TrackSource::Camera) ||
        !isMeetingReady() || startupListenOnly() || !_room || !canPublishLocalTrackSource(source)) return false;
    if (_localPublicationRequests.pending(source) ||
        (audio ? bool(_localAudioTrack) : bool(_localVideoTrack))) return true;
    if (audio) {
        if (!_localAudioSource) _localAudioSource = std::make_shared<livekit::AudioSource>(48000, 2);
    } else {
        if (!_localVideoSource) _localVideoSource = std::make_shared<livekit::VideoSource>(1280, 720);
        ensureVideoEffectPipelineAttached();
    }

    const auto session = _sessionRuntime;
    const auto generation = session->generation();
    const auto revision = audio ? _requestedAudioMuteRevision : _requestedVideoMuteRevision;
    const auto id = _localPublicationRequests.begin(generation, source, revision);
    if (!id) return false;
    const auto finish = [gate = _sessionUiGate, generation, source, id = *id](std::weak_ptr<livekit::Track> track) {
        gate->Post([generation, source, id, track = std::move(track)](MeetingCoordinator* self) {
            self->finishLocalPublicationOnUiThread(generation, source, id, track.lock());
        });
    };

    try {
        asio::co_spawn(session->strand(),
            [gate = _sessionUiGate, session, room = _room, source, audio, finish,
             audioSource = audio ? _localAudioSource : nullptr,
             videoSource = audio ? nullptr : _localVideoSource, reuseCamera = std::move(reuseCamera),
             preferences = _mediaPrefs,
             enableFrameTraceTrailer = _sessionFrameTraceTrailerEnabled]() -> asio::awaitable<void> {
                session->assertOnStrand();
                if (!gate->active() || !session->acceptsDataOnStrand()) co_return;
                std::weak_ptr<livekit::Track> result;
                try {
                    const auto local = room->local_participant();
                    if (!local || !local->permission().AllowsTrackSource(source)) {
                        MeetingUI::LogToConsole(MeetingUI::LogCategory::Error, "PUBLISH",
                                                QStringLiteral("on_demand_publish_permission_denied"));
                    } else {
                        std::shared_ptr<livekit::Track> track;
                        if (audio) {
                            track = CreateCoordinatorLocalAudioTrack(audioSource, preferences);
                        } else if (reuseCamera) {
                            // Unpublish retired the sender/transceiver, not the
                            // capture source or RTC track. Recompute from the
                            // original request without adding another sink.
                            reuseCamera->set_publish_options(reuseCamera->requested_publish_options());
                            track = reuseCamera;
                        } else {
                            track = CreateCoordinatorLocalVideoTrack(videoSource,
                                normalizeVideoCodecPreference(preferences.cameraVideoCodec).toStdString(),
                                enableFrameTraceTrailer);
                        }
                        // Publication can outlive its user request. Only the UI owner
                        // can authorize unmute after adopting the exact live track.
                        track->set_muted(true);
                        if (!gate->active() || !session->acceptsDataOnStrand()) co_return;
                        co_await local->PublishTrackAsync(track);
                        result = track;
                    }
                } catch (...) {
                    MeetingUI::LogToConsole(MeetingUI::LogCategory::Error, "PUBLISH",
                        QString::fromStdString(livekit::secure_log::ExceptionSummary("on_demand_publish")));
                }
                finish(std::move(result));
            }, asio::detached);
    } catch (...) {
        (void)_localPublicationRequests.take(generation, source, *id);
        throw;
    }
    return true;
}

} // namespace OpenMeeting
