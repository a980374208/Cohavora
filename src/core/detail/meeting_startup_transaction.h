// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/meeting_coordinator.h"
#include "src/kernel/kernel_runtime.h"
#include "src/rtc/webrtc_manager.h"
#include "src/telemetry/diagnostic_pipeline.h"
#include "src/telemetry/log_redaction.h"
#include "src/ui/meeting_log_console.h"

#include <QtCore/QCoreApplication>

#include <functional>
#include <memory>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace OpenMeeting::mc_detail {

inline std::shared_ptr<livekit::LocalAudioTrack> CreateCoordinatorLocalAudioTrack(
    const std::shared_ptr<livekit::AudioSource> &audioSource,
    const MediaPreferences &nativeAudioPreferences) {
#ifdef _WIN32
    (void)nativeAudioPreferences;
    auto audioTrack = livekit::LocalAudioTrack::createLocalAudioTrack("simple_audio", audioSource);
#else
    (void)audioSource;
    auto audioTrack = livekit::LocalAudioTrack::createLocalAudioTrack("simple_audio", {});
    auto &manager = livekit::WebRTCManager::Instance();
    auto rtcRuntime = manager.factory() ? livekit::KernelRuntime::Acquire() : nullptr;
    const auto factory = manager.factory();
    auto *signaling = manager.signaling_thread();
    if (!rtcRuntime || !factory || !signaling) throw std::runtime_error("native_audio_factory_unavailable");
    audioTrack->RetainRtcRuntime(std::move(rtcRuntime));
    livekit::ApmConfig apmConfig;
    apmConfig.enable_aec = nativeAudioPreferences.echoCancellation;
    apmConfig.enable_ans = nativeAudioPreferences.noiseSuppression;
    apmConfig.enable_agc = nativeAudioPreferences.autoGainControl;
    apmConfig.ns_mode = nativeAudioPreferences.noiseSuppression
        ? nativeAudioPreferences.noiseSuppressionMode
        : livekit::NoiseSuppressionMode::Off;
    apmConfig.ai_filter_module_id = nativeAudioPreferences.audioDenoisePluginId.toStdString();
    apmConfig.ai_filter_options_json =
        nativeAudioPreferences.audioDenoiseOptionsJson.trimmed().isEmpty()
            ? std::string("{}")
            : nativeAudioPreferences.audioDenoiseOptionsJson.trimmed().toStdString();
    apmConfig.ai_filter_library_path = nativeAudioPreferences.aiNoiseFilterPluginPath.toStdString();
    manager.ConfigureNativeUplinkAudioProcessing(apmConfig);
    signaling->BlockingCall([&] {
        webrtc::AudioOptions options;
        options.echo_cancellation = nativeAudioPreferences.echoCancellation;
        options.noise_suppression = nativeAudioPreferences.noiseSuppression;
        options.auto_gain_control = nativeAudioPreferences.autoGainControl;
        const auto source = factory->CreateAudioSource(options);
        audioTrack->set_rtc_track(factory->CreateAudioTrack("simple_audio", source.get()));
    });
    manager.ConfigureNativeUplinkAudioProcessing(apmConfig);
#endif
    audioTrack->set_source(livekit::TrackSource::Microphone);
    return audioTrack;
}

inline std::shared_ptr<livekit::LocalVideoTrack> CreateCoordinatorLocalVideoTrack(
    const std::shared_ptr<livekit::VideoSource> &videoSource,
    const std::string &cameraVideoCodec,
    bool enableFrameTraceTrailer) {
    livekit::VideoPublishOptions vopts;
    vopts.video_codec = cameraVideoCodec;
    if (enableFrameTraceTrailer) {
        livekit::FrameMetadataFeatures feat{};
        feat.frame_id = true;
        vopts.frame_metadata_features = feat;
    }
    return livekit::LocalVideoTrack::createLocalVideoTrack(
        "camera_video", videoSource, livekit::TrackSource::Camera, vopts);
}

// A single startup runs on the session strand. Only the UI lifecycle can
// commit or roll back. No callback keeps the UI owner or a publication alive.
class MeetingStartupTransaction final {
public:
    struct Request {
        std::string url;
        std::string token;
        std::shared_ptr<livekit::AudioSource> audioSource;
        std::shared_ptr<livekit::VideoSource> videoSource;
        MediaPreferences preferences;
        livekit::MeetingEncryptionRequest encryption;
        bool audioMuted = true;
        bool videoEnabled = false;
        bool audioAvailable = false;
        bool videoAvailable = false;
        bool allowInsecureTransport = false;
        bool enableFrameTraceTrailer = false;
    };

    struct Published {
        std::weak_ptr<livekit::LocalAudioTrack> audio;
        std::weak_ptr<livekit::LocalVideoTrack> video;
        bool requestedAudioMuted;
        bool requestedVideoEnabled;
        StartupMediaPublishPlan plan;
    };

    struct Delivery {
        std::function<bool()> active;
        std::function<bool()> connected;
        std::function<void(Published)> published;
        std::function<void(QString, QString)> failed;
    };

    static void start(MeetingSessionOwner& owner, Request request, Delivery delivery) {
        owner.thread = std::thread([
            context = owner.context, session = owner.runtime, room = owner.room,
            request = std::move(request), delivery = std::move(delivery)]() mutable {
            try {
                const auto executor = session->strand();
                asio::co_spawn(executor,
                    execute(std::move(session), std::move(room), std::move(request), delivery),
                    asio::detached);
            } catch (...) {
                // The owner has a joinable runner now. Keep it alive to drain
                // retirement barriers even if the startup post itself failed.
                if (delivery.active()) reportFailure(delivery, false);
            }
            // A throwing handler cannot strand the shutdown barriers. ASIO
            // permits run() to resume after an exception without restart().
            for (;;) {
                try {
                    context->run();
                    break;
                } catch (...) {
                    auto event = livekit::diagnostic::Event::Issue(
                        livekit::diagnostic::IssueCode::SessionHandlerFailed);
                    event.thread_role = livekit::diagnostic::ThreadRole::Session;
                    livekit::diagnostic::EmitBusinessEvent(event);
                }
            }
        });
    }

    // Pass all inputs by value into the coroutine frame. Nothing borrows the
    // launching thread's stack across connect or batch publication.
    static asio::awaitable<void> execute(
        std::shared_ptr<MeetingSessionRuntime> session,
        std::shared_ptr<livekit::Room> room, Request request, Delivery delivery) {
        session->assertOnStrand();
        const auto cancelled = [&] {
            return !delivery.active() || !session->acceptsDataOnStrand();
        };
        bool mediaBegan = false;
        try {
            if (cancelled()) co_return;
            if (request.url.empty() || request.token.empty()) {
                throw std::runtime_error(QCoreApplication::translate(
                    "MeetingUI", "The LiveKit URL or access token is empty").toStdString());
            }
            auto opts = ProductionMeetingSignalOptions(request.allowInsecureTransport);
            if (request.enableFrameTraceTrailer) opts.enable_packet_trailer = true;
            request.encryption.Validate();
            if (request.encryption.mode == livekit::MeetingEncryptionMode::Required) {
                auto provider = request.encryption.secret->ConsumeProvider();
                room->EnableE2ee({livekit::EncryptionType::GCM, std::move(provider)});
            }
            if (cancelled()) co_return;
            co_await room->ConnectAsync(request.url, request.token, opts);
            if (cancelled()) co_return;
            mediaBegan = true;
            // Queue transport readiness before any media setup can fail.
            if (!delivery.connected() || cancelled()) co_return;
            const auto initialMedia = resolveMedia(*room, request);
            if (cancelled()) co_return;
            const auto local = room->local_participant();
            if (!local) {
                throw std::runtime_error(QCoreApplication::translate(
                    "MeetingUI", "The LiveKit room connected without creating a local participant").toStdString());
            }
            const auto plan = ResolveStartupMediaPublishPlan(
                local->permission(), !initialMedia.microphoneEnabled, initialMedia.videoEnabled);
            std::shared_ptr<livekit::LocalAudioTrack> audio;
            std::shared_ptr<livekit::LocalVideoTrack> video;
            std::vector<std::shared_ptr<livekit::Track>> tracks;
            if (plan.publishAudio) {
                audio = CreateCoordinatorLocalAudioTrack(request.audioSource, request.preferences);
                audio->set_muted(plan.effectiveAudioMuted || !request.audioAvailable);
                tracks.push_back(audio);
            }
            if (cancelled()) co_return;
            if (plan.publishVideo) {
                video = CreateCoordinatorLocalVideoTrack(request.videoSource,
                    normalizeVideoCodecPreference(request.preferences.cameraVideoCodec).toStdString(),
                    request.enableFrameTraceTrailer);
                video->set_muted(!plan.effectiveVideoEnabled || !request.videoAvailable);
                tracks.push_back(video);
            }
            if (cancelled()) co_return;
            if (!tracks.empty()) {
                auto pubs = co_await local->PublishTracksBatchAsync(std::move(tracks));
                if (cancelled()) co_return;
                MeetingUI::LogToConsole(MeetingUI::LogCategory::Track, "PUBLISH",
                    QCoreApplication::translate("MeetingUI", "Local audio/video published (%1 tracks, a single combined SDP negotiation)").arg(pubs.size()));
            } else {
                MeetingUI::LogToConsole(MeetingUI::LogCategory::Track, "PUBLISH",
                    QStringLiteral("Local media publishing skipped (no initial tracks)"));
            }
            if (!cancelled()) {
                delivery.published({audio, video, request.audioMuted, request.videoEnabled, plan});
            }
        } catch (...) {
            if (!cancelled()) reportFailure(delivery, mediaBegan);
        }
    }

private:
    static InitialMediaState resolveMedia(const livekit::Room& room, const Request& request) {
        MediaPreferences requestedPreferences;
        requestedPreferences.enableMicrophone = !request.audioMuted;
        requestedPreferences.enableVideo = request.videoEnabled;
        const auto initialMedia = MeetingCoordinator::resolveInitialMediaState(
            room.room_info().metadata, requestedPreferences);
        MeetingUI::LogToConsole(
            MeetingUI::LogCategory::Media,
            "INITIAL_MEDIA_POLICY",
            QString("metadata=%1 valid=%2 microphone=%3 camera=%4")
                .arg(initialMedia.hasOpenMeetingDetail ? QStringLiteral("openmeeting")
                                                      : QStringLiteral("none"))
                .arg(initialMedia.metadataValid ? QStringLiteral("true")
                                                : QStringLiteral("false"))
                .arg(initialMedia.microphoneEnabled ? QStringLiteral("enabled")
                                                    : QStringLiteral("disabled"))
                .arg(initialMedia.videoEnabled ? QStringLiteral("enabled")
                                               : QStringLiteral("disabled")));
        return initialMedia;
    }

    static void reportFailure(const Delivery& delivery, bool mediaBegan) {
        const QString diagnostic = QString::fromStdString(
            livekit::secure_log::ExceptionSummary("meeting_startup"));
        const QString err = mediaBegan
            ? QCoreApplication::translate("MeetingUI", "Local audio and video could not be started. Please leave the meeting and try joining again.")
            : diagnostic;
        const QString title = mediaBegan
            ? QCoreApplication::translate("MeetingUI", "Local Media Startup Failed")
            : QCoreApplication::translate("MeetingUI", "Room Connection Failed");
        MeetingUI::LogToConsole(MeetingUI::LogCategory::Error, "STARTUP_TRANSACTION",
                                QString("%1: %2").arg(title, diagnostic));
        // Logging may synchronously retire this delivery.
        if (delivery.active()) delivery.failed(title, err);
    }
};

} // namespace OpenMeeting::mc_detail
