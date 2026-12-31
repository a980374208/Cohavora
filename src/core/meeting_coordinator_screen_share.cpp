// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/meeting_coordinator.h"
#include "src/core/detail/meeting_coordinator_internal.h"
#include "media/desktop_media_providers.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QPointer>

#include <utility>

namespace OpenMeeting {
using namespace mc_detail;

namespace {

bool SharingInProgress(livekit::ScreenShareState state) {
    using State = livekit::ScreenShareState;
    return state == State::Starting || state == State::Active ||
           state == State::Stopping || state == State::AwaitingPermission;
}

livekit::VideoPublishOptions ScreenPublishOptions(const QString& codec, bool traceFrames) {
    livekit::VideoPublishOptions options;
    options.source = livekit::TrackSource::ScreenShareVideo;
    options.video_codec = OpenMeeting::normalizeVideoCodecPreference(
        codec).toStdString();
    if (traceFrames) {
        livekit::FrameMetadataFeatures feat{};
        feat.frame_id = true;
        options.frame_metadata_features = feat;
    }
    return options;
}

std::vector<livekit::SystemAudioOutput> DiscoverScreenShareAudioOutputs() {
    std::vector<livekit::SystemAudioOutput> outputs;
#if defined(WEBRTC_LINUX) || defined(WEBRTC_WIN)
    const auto caps = livekit::QuerySystemAudioCapabilities();
    if (caps.available && caps.supports_output_selection) {
        try { outputs = livekit::EnumerateSystemAudioOutputs(); } catch (...) {}
    }
#endif
    return outputs;
}

} // namespace

void MeetingCoordinator::applyScreenShareSnapshotOnUiThread(uint64_t generation, livekit::ScreenShareSnapshot snapshot) {
    if (!isCurrentSessionGenerationOnUiThread(generation) ||
        (_state != MeetingState::InMeeting && _state != MeetingState::Reconnecting)) return;
    const auto wasSharing = SharingInProgress(_screenShare.snapshot.state);
    const auto revision = ++_screenShare.snapshotRevision;
    _screenShare.snapshot = snapshot;
    if (SharingInProgress(snapshot.state)) {
        if (_screenShare.maintenanceTimer) _screenShare.maintenanceTimer->stop();
    } else if (wasSharing &&
        (snapshot.state == livekit::ScreenShareState::Idle ||
         snapshot.state == livekit::ScreenShareState::Failed)) {
        if (!_screenShare.maintenanceTimer) {
            _screenShare.maintenanceTimer = new QTimer(this);
            _screenShare.maintenanceTimer->setSingleShot(true);
            connect(_screenShare.maintenanceTimer, &QTimer::timeout, this, [this] {
                if (_state != MeetingState::InMeeting) return;
                if (_screenShare.snapshot.state != livekit::ScreenShareState::Idle &&
                    _screenShare.snapshot.state != livekit::ScreenShareState::Failed) {
                    return;
                }
                SessionShutdownService::Instance().RequestHeapMaintenance();
            });
        }
        _screenShare.maintenanceTimer->start(2000);
    }
    if (snapshot.state == livekit::ScreenShareState::Active && snapshot.applied_quality &&
        snapshot.quality_status == livekit::ScreenShareQualityStatus::Applied) {
        const auto quality = snapshot.requested_quality;
        auto prefs = _sessionManager.mediaPreferences();
        if (prefs.screenShareResolution != static_cast<int>(quality.resolution) || prefs.screenShareFps != quality.fps) {
            prefs.screenShareResolution = static_cast<int>(quality.resolution);
            prefs.screenShareFps = quality.fps;
            _mediaPrefs.screenShareResolution = prefs.screenShareResolution;
            _mediaPrefs.screenShareFps = prefs.screenShareFps;
            QPointer<MeetingCoordinator> owner(this);
            _sessionManager.setMediaPreferences(prefs);
            // Direct preference listeners can close this meeting or deliver a newer snapshot.
            if (!owner || owner->_screenShare.snapshotRevision != revision ||
                !owner->isCurrentSessionGenerationOnUiThread(generation) ||
                (owner->_state != MeetingState::InMeeting && owner->_state != MeetingState::Reconnecting)) return;
        }
    }
    emit screenShareChanged(snapshot);
}

void MeetingCoordinator::requestScreenShareSources() {
    if (!canStartScreenShare()) {
        emit errorOccurred(QCoreApplication::translate("MeetingUI", "Screen Sharing"), QCoreApplication::translate("MeetingUI", "Wait for the connection and local media setup to complete"));
        return;
    }
    const auto request = ++_screenShare.sourceRequest;
    _screenShare.outputs.clear();
    auto session = _sessionRuntime;
    const auto generation = session->generation();
    const bool posted = session->post([gate = _sessionUiGate, session, generation, request] {
        if (!session->acceptsDataOnStrand()) return;
        std::vector<livekit::DesktopSource> sources;
        try { sources = livekit::EnumerateDesktopSources(); } catch (...) {}
        auto deliver = [gate, generation, request, sources = std::move(sources)](
                std::vector<livekit::SystemAudioOutput> outputs) mutable {
            gate->Post([generation, request, sources = std::move(sources), outputs = std::move(outputs)](MeetingCoordinator* self) mutable {
                if (!self->isCurrentSessionGenerationOnUiThread(generation) || request != self->_screenShare.sourceRequest ||
                    self->_state != MeetingState::InMeeting) return;
                self->_screenShare.outputs = std::move(outputs);
                emit self->screenShareSourcesReady(sources);
            });
        };
#ifdef Q_OS_LINUX
        SessionShutdownService::Instance().SubmitCleanup([deliver = std::move(deliver)]() mutable {
            deliver(DiscoverScreenShareAudioOutputs());
        });
#else
        deliver({});
#endif
    });
    if (!posted) {
        ++_screenShare.sourceRequest;
        emit screenShareSourcesReady({});
    }
}

void MeetingCoordinator::startScreenShare(livekit::DesktopSource source, std::optional<int> fps) {
    startScreenShare(std::move(source), livekit::ScreenShareQuality{
        static_cast<livekit::ScreenShareResolution>(_mediaPrefs.screenShareResolution),
        fps.value_or(_mediaPrefs.screenShareFps)});
}

void MeetingCoordinator::startScreenShare(livekit::DesktopSource source, livekit::ScreenShareQuality quality,
                                        livekit::ScreenShareAudioOptions audio) {
    if (!quality.valid()) return;
    if (!canStartScreenShare()) return;
    auto session = _sessionRuntime;
    auto options = ScreenPublishOptions(_mediaPrefs.screenShareVideoCodec, _sessionFrameTraceTrailerEnabled);
    session->post([session, quality, source = std::move(source), options = std::move(options), audio = std::move(audio)] {
        if (!session->acceptsDataOnStrand()) return;
        if (auto share = session->screenShareOnStrand()) {
            share->Start(source, options, quality, audio);
        }
    });
}

livekit::ScreenShareQualityConstraint MeetingCoordinator::evaluateScreenShareCodecCeiling(int fps) const {
    const auto codec = OpenMeeting::normalizeVideoCodecPreference(
        _mediaPrefs.screenShareVideoCodec).toStdString();
    const auto encoder = OpenMeeting::normalizeVideoEncoderPreference(
        _mediaPrefs.videoEncoderPreference).toStdString();
    std::vector<std::string> serverCodecs;
    bool encrypted = false;
    if (_room) {
        serverCodecs = _room->enabled_publish_codecs();
        const auto e2ee = _room->e2ee_manager();
        encrypted = e2ee && e2ee->enabled();
    }
    return livekit::EvaluateScreenShareCodecCeiling(codec, encoder, fps, serverCodecs, encrypted);
}

livekit::ScreenShareQualityConstraint MeetingCoordinator::evaluateActiveScreenShareCodecCeiling(int fps) const {
    const auto& active = _screenShare.snapshot.quality_constraint;
    if (active.reason != livekit::ScreenShareConstraintReason::None) {
        return livekit::RecomputeScreenShareConstraintForFps(active, fps);
    }
    if (!active.codec.empty()) {
        return active;
    }
    return evaluateScreenShareCodecCeiling(fps);
}

uint64_t MeetingCoordinator::requestScreenShareAudioOutputs(uint64_t expectedRun, uint64_t expectedAudioEpoch) {
    if (!_sessionRuntime || !isMeetingReady() || !systemAudioSharingAvailable() ||
        _screenShare.snapshot.state != livekit::ScreenShareState::Active ||
        _screenShare.snapshot.run_id != expectedRun || _screenShare.snapshot.audio_epoch != expectedAudioEpoch) return 0;
    const auto request = ++_screenShare.audioRequest;
    auto session = _sessionRuntime;
    const auto generation = session->generation();
    const bool posted = session->post([gate = _sessionUiGate, session, generation, request, expectedRun, expectedAudioEpoch] {
        if (!session->acceptsDataOnStrand()) return;
        const auto share = session->screenShareOnStrand();
        if (!share) return;
        const auto current = share->snapshot();
        if (current.state != livekit::ScreenShareState::Active ||
            current.run_id != expectedRun || current.audio_epoch != expectedAudioEpoch) return;
        SessionShutdownService::Instance().SubmitCleanup([gate, generation, request, expectedRun, expectedAudioEpoch] {
            ScreenShareAudioOutputsSnapshot snapshot;
            snapshot.request_id = request;
            snapshot.run_id = expectedRun;
            snapshot.audio_epoch = expectedAudioEpoch;
            snapshot.outputs = DiscoverScreenShareAudioOutputs();
            gate->Post([generation, snapshot = std::move(snapshot)](MeetingCoordinator* self) {
                if (!self->isCurrentSessionGenerationOnUiThread(generation) ||
                    snapshot.request_id != self->_screenShare.audioRequest ||
                    self->_state != MeetingState::InMeeting ||
                    self->_screenShare.snapshot.state != livekit::ScreenShareState::Active ||
                    self->_screenShare.snapshot.run_id != snapshot.run_id ||
                    self->_screenShare.snapshot.audio_epoch != snapshot.audio_epoch) return;
                self->_screenShare.outputs = snapshot.outputs;
                emit self->screenShareAudioOutputsReady(snapshot);
            });
        });
    });
    if (!posted) {
        return 0;
    }
    return request;
}

void MeetingCoordinator::startScreenShareAudio(livekit::ScreenShareAudioOptions audio, uint64_t expectedRun,
                                              std::optional<uint64_t> expectedAudioEpoch) {
    if (!_sessionRuntime || !isMeetingReady() || !systemAudioSharingAvailable()) return;
    auto session = _sessionRuntime;
    session->post([session, audio = std::move(audio), expectedRun, expectedAudioEpoch] {
        if (!session->acceptsDataOnStrand()) return;
        if (auto share = session->screenShareOnStrand()) share->StartAudio(audio, expectedRun, expectedAudioEpoch);
    });
}

void MeetingCoordinator::setScreenShareAudioMuted(bool muted, uint64_t expectedRun,
                                                std::optional<uint64_t> expectedAudioEpoch) {
    if (!_sessionRuntime || _state != MeetingState::InMeeting) return;
    auto session = _sessionRuntime;
    session->post([session, muted, expectedRun, expectedAudioEpoch] {
        if (!session->acceptsDataOnStrand()) return;
        if (auto share = session->screenShareOnStrand()) share->SetAudioMuted(muted, expectedRun, expectedAudioEpoch);
    });
}

void MeetingCoordinator::stopScreenShareAudio(uint64_t expectedRun,
                                            std::optional<uint64_t> expectedAudioEpoch) {
    if (!_sessionRuntime || !_sessionRunning) return;
    auto session = _sessionRuntime;
    session->post([session, expectedRun, expectedAudioEpoch] {
        if (auto share = session->screenShareOnStrand()) share->StopAudio(expectedRun, expectedAudioEpoch);
    });
}

void MeetingCoordinator::setScreenShareQuality(livekit::ScreenShareQuality quality) {
    if (!quality.valid() || !_sessionRuntime || _state != MeetingState::InMeeting) return;
    auto session = _sessionRuntime;
    session->post([session, quality] {
        if (!session->acceptsDataOnStrand()) return;
        if (auto share = session->screenShareOnStrand()) share->SetQuality(quality);
    });
}

void MeetingCoordinator::setScreenSharePaused(bool paused) {
    if (!_sessionRuntime || _state != MeetingState::InMeeting) return;
    auto session = _sessionRuntime;
    const auto run = _screenShare.snapshot.run_id;
    if (!run) return;
    session->post([session, paused, run] {
        if (!session->acceptsDataOnStrand()) return;
        if (auto share = session->screenShareOnStrand()) {
            share->SetPaused(paused, run);
            // Revalidate the host surface and retire its native input lease on this strand.
            if (paused) {
                if (auto control = session->remoteControlOnStrand())
                    control->tick(livekit::remote_control::NowMs());
            }
        }
    });
}

void MeetingCoordinator::switchScreenShare(uint64_t expectedRun, livekit::DesktopSource source,
                                             livekit::ScreenShareQuality quality,
                                             livekit::ScreenShareAudioOptions audio) {
    if (!quality.valid()) return;
    if (!canStartScreenShare()) return;
    auto session = _sessionRuntime;
    auto options = ScreenPublishOptions(_mediaPrefs.screenShareVideoCodec, _sessionFrameTraceTrailerEnabled);
    session->post([session, expectedRun, quality, source = std::move(source), options = std::move(options), audio = std::move(audio)] {
        if (!session->acceptsDataOnStrand()) return;
        if (auto share = session->screenShareOnStrand()) {
            share->SwitchSource(expectedRun, source, options, quality, audio);
        }
    });
}

void MeetingCoordinator::stopScreenShare() {
    stopRemoteControl();
    _screenShare.cancelDiscovery();
    if (!_sessionRuntime || !_sessionRunning) return;
    auto session = _sessionRuntime;
    session->post([session] {
        if (auto share = session->screenShareOnStrand()) share->Stop();
    });
}

} // namespace OpenMeeting
