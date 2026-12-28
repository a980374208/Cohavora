// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/meeting_room_window.h"
#include "src/ui/effects/video_effects_dialog.h"
#include "src/ui/screen_share_presentation_controller.h"
#include "src/ui/detail/meeting_room_helpers.h"
#include "src/ui/app_theme.h"
#include "src/ui/meeting_log_console.h"
#include "src/rtc/webrtc_manager.h"
#include "src/media/audio_device_enumerator.h"
#include "src/telemetry/diagnostic_pipeline.h"
#include "src/telemetry/session_telemetry.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QSignalBlocker>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtWidgets/QApplication>
#include <QtWidgets/QMessageBox>

#include <algorithm>
#include <atomic>
#include <memory>
#include <utility>

namespace MeetingUI {
using detail::ShowMeetingWarning;

namespace {

livekit::ApmConfig BuildApmConfigFromPreferences(const OpenMeeting::MediaPreferences &preferences) {
	livekit::ApmConfig config;
	config.enable_aec = preferences.echoCancellation;
	config.enable_ans = preferences.noiseSuppression &&
		preferences.noiseSuppressionMode != livekit::NoiseSuppressionMode::Off;
	config.enable_agc = preferences.autoGainControl;
	config.ns_mode = config.enable_ans
		? preferences.noiseSuppressionMode
		: livekit::NoiseSuppressionMode::Off;
	config.ai_filter_library_path = preferences.aiNoiseFilterPluginPath.toStdString();
	return config;
}

#ifdef _WIN32
using cohavora::media::DeviceCheckStatus;
using cohavora::media::DeviceCheckStatusName;
using cohavora::media::PrejoinDevice;

QString ResolveCheckEndpoint(
		const QString &preferred, const std::vector<livekit::AudioCaptureDeviceInfo> &devices) {
	const auto id = preferred.toStdString();
	const auto device = std::find_if(devices.begin(), devices.end(), [&](const auto &entry) {
		return id.empty() ? entry.is_default : entry.id == id;
	});
	return device == devices.end() ? QString() : QString::fromStdString(device->id);
}

DeviceCheckStatus RecheckEndpoint(
		const OpenMeeting::SessionManager::DeviceObservation &observation, const QString &endpoint) {
	if (observation.status == DeviceCheckStatus::Unchecked) return DeviceCheckStatus::Unchecked;
	const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now() - observation.observedAt);
	return cohavora::media::EvaluateDeviceCheck(
		observation.status, age.count(), endpoint == observation.endpoint, !endpoint.isEmpty());
}

void RecheckPrejoinDevices(
		const OpenMeeting::SessionManager::DeviceObservations &observations,
		const OpenMeeting::MediaPreferences &preferences, const QString &preferredCameraId,
		bool microphoneFailed, bool cameraFailed) {
	const auto &mic = observations[static_cast<int>(PrejoinDevice::Microphone)];
	const auto &camera = observations[static_cast<int>(PrejoinDevice::Camera)];
	const auto &speaker = observations[static_cast<int>(PrejoinDevice::Speaker)];
	if (mic.status == DeviceCheckStatus::Unchecked && camera.status == DeviceCheckStatus::Unchecked
		&& speaker.status == DeviceCheckStatus::Unchecked) return;
	QString cameraEndpoint;
	if (!cameraFailed && camera.status != DeviceCheckStatus::Unchecked) {
		const auto cameras = livekit::CameraEnumerator::EnumerateVideoDevices();
		const auto preferred = preferredCameraId.toStdString();
		const auto selected = std::find_if(cameras.begin(), cameras.end(), [&](const auto &item) {
			return preferred.empty() ? item.is_default : item.path == preferred || item.name == preferred;
		});
		if (selected != cameras.end()) cameraEndpoint = QString::fromStdString(selected->path);
		else if (preferred.empty() && !cameras.empty()) cameraEndpoint = QString::fromStdString(cameras.front().path);
	}
	const auto micEndpoint = microphoneFailed || mic.status == DeviceCheckStatus::Unchecked ? QString() :
		ResolveCheckEndpoint(preferences.microphoneDeviceId, livekit::AudioDeviceEnumerator::EnumerateInputDevices());
	const auto speakerEndpoint = speaker.status == DeviceCheckStatus::Unchecked ? QString() :
		ResolveCheckEndpoint(preferences.speakerDeviceId, livekit::AudioDeviceEnumerator::EnumerateOutputDevices());
	qInfo().nospace() << "[PrejoinDevices] mic=" << DeviceCheckStatusName(RecheckEndpoint(mic, micEndpoint))
		<< " camera=" << DeviceCheckStatusName(RecheckEndpoint(camera, cameraEndpoint))
		<< " speaker=" << DeviceCheckStatusName(RecheckEndpoint(speaker, speakerEndpoint));
}
#endif

} // namespace

// Only the native worker touches these resources until Qt accepts completion.
// Cancellation is cooperative: an in-flight driver call finishes on its owner
// thread, then queued cleanup releases everything without blocking the window.
struct MeetingRoomWindow::MediaPreparation {
	std::atomic_bool cancelled{false};
	std::atomic_bool microphoneWanted{false};
	std::atomic_bool cameraWanted{false};
	std::atomic<cohavora::media::PrepAttemptState> micPrepState{
		cohavora::media::PrepAttemptState::NotStarted};
	std::atomic<cohavora::media::PrepAttemptState> camPrepState{
		cohavora::media::PrepAttemptState::NotStarted};
	std::shared_ptr<livekit::MicrophoneCapture> microphone;
	std::shared_ptr<livekit::CameraSourceManager> camera;
	bool cameraAvailable = false;
	livekit::CameraStartResult cameraStartResult = livekit::CameraStartResult::InitFailed;
	QString cameraPath;
};

void MeetingRoomWindow::prepareMediaAndJoin(std::function<void()> admission) {
	Q_ASSERT(thread() == QThread::currentThread());
	if (_mediaPreparationStarted || !_sessionRunning || _closeRequested ||
		_closingForSessionInvalidation || !admission) return;
	_mediaPreparationStarted = true;
	setMediaPreparationError({});
	_pendingAdmission = std::move(admission);
	_pendingAudioMuted = _config.audioMuted;
	_pendingVideoEnabled = _config.videoEnabled;
	beginMediaPreparation(!_config.audioMuted, _config.videoEnabled);
}

void MeetingRoomWindow::beginMediaPreparation(bool microphone, bool camera) {
	Q_ASSERT(thread() == QThread::currentThread());
	if (_mediaPreparation || !_sessionRunning || _closeRequested ||
		_closingForSessionInvalidation) return;
	_preparingMedia = true;
	_mediaPreparation = std::make_shared<MediaPreparation>();
	_mediaPreparation->microphoneWanted.store(microphone);
	_mediaPreparation->cameraWanted.store(camera);
	if (_mediaIntentGeneration != 0) {
		if (microphone) {
			_mediaIntent.MarkMicPrepState(
				_mediaIntentGeneration, cohavora::media::PrepAttemptState::NotStarted);
		}
		if (camera) {
			_mediaIntent.MarkCamPrepState(
				_mediaIntentGeneration, cohavora::media::PrepAttemptState::NotStarted);
		}
	}
	_preparationCallbacks = OpenMeeting::QtCallbackGate<MeetingRoomWindow>::Create(this);
	updateMediaPreparationFeedback();
	updateRecoveryStateUi(OpenMeeting::MeetingState::Idle, {});
	const auto preparation = _mediaPreparation;
	const auto callbacks = _preparationCallbacks;
	const auto preferences = _cameraSessionManager
		? _cameraSessionManager->mediaPreferences()
		: OpenMeeting::SessionManager::instance().mediaPreferences();
	const auto preferredCameraId = !_preferredRecoveryCameraPath.isEmpty()
		? _preferredRecoveryCameraPath
		: preferences.cameraDeviceId;
	const auto audioSource = _localAudioSource;
	const auto videoSource = _localVideoSource;
	const bool prepareMicrophone = microphone && !_wasapiCap;
	const bool prepareCamera = camera && !_cameraManager;
	const auto preparationOverride = _mediaPreparationOverride;
#ifdef _WIN32
	const auto observations = (_cameraSessionManager ? *_cameraSessionManager
		: OpenMeeting::SessionManager::instance()).deviceObservations();
#endif
	// This application-owned MTA queue also participates in shutdown draining.
	// WASAPI initializes on its capture thread; DirectShow uses its graph owner.
	// No job reads a QWidget, QPointer or SessionManager.
	const bool accepted = OpenMeeting::SessionShutdownService::Instance().Submit(
		[preparation, callbacks, preferences, preferredCameraId, audioSource, videoSource,
#ifdef _WIN32
		 observations,
#endif
		 prepareMicrophone, prepareCamera, preparationOverride] {
			if (preparation->cancelled.load()) return;
			if (prepareMicrophone) {
				if (!preparation->microphoneWanted.load()) {
					auto expected = cohavora::media::PrepAttemptState::NotStarted;
					preparation->micPrepState.compare_exchange_strong(
						expected, cohavora::media::PrepAttemptState::SkippedByIntent);
				} else {
					preparation->micPrepState.store(cohavora::media::PrepAttemptState::Attempted);
					if (preparationOverride) preparationOverride(true, false);
					else try {
						auto microphone = livekit::MicrophoneCapture::Create();
						preparation->microphone = microphone;
						const auto apmConfig = BuildApmConfigFromPreferences(preferences);
						microphone->EnableApm(apmConfig);
						if (const auto processor = microphone->apm_processor()) {
							processor->ApplyConfig(apmConfig);
						}
						// Set intent before Start: muted entry must not briefly capture unmuted.
						// Keep preparation silent until the Qt owner commits the request.
						microphone->SetMute(true);
						livekit::MicrophoneCaptureConfig config;
						config.type = livekit::AudioCaptureType::Microphone;
						config.device_id = preferences.microphoneDeviceId.toStdString();
						config.target_sample_rate = 48000;
						config.target_channels = 2;
						if (!preparation->cancelled.load() && microphone->Init(config, audioSource)) {
							if (!preparation->cancelled.load()) microphone->Start();
						}
					} catch (...) {
						// Device absence/failure degrades that medium, not admission.
					}
				}
			}
			if (preparation->cancelled.load()) return;
			if (prepareCamera) {
				if (!preparation->cameraWanted.load()) {
					auto expected = cohavora::media::PrepAttemptState::NotStarted;
					preparation->camPrepState.compare_exchange_strong(
						expected, cohavora::media::PrepAttemptState::SkippedByIntent);
				} else {
					preparation->camPrepState.store(cohavora::media::PrepAttemptState::Attempted);
					if (preparationOverride) preparationOverride(false, true);
					else try {
						// One snapshot supplies default selection, saved selection and capabilities.
						const auto devices = livekit::CameraEnumerator::EnumerateVideoDevices();
						if (preparation->cancelled.load()) return;
						auto selected = std::find_if(devices.begin(), devices.end(),
							[](const livekit::CameraDeviceInfo &device) { return device.is_default; });
						if (selected == devices.end()) selected = devices.begin();
						if (!preferredCameraId.isEmpty()) {
							const auto id = preferredCameraId.toStdString();
							const auto saved = std::find_if(devices.begin(), devices.end(),
								[&](const livekit::CameraDeviceInfo &device) {
									return device.path == id || device.name == id;
								});
							if (saved != devices.end()) selected = saved;
						}
						if (selected != devices.end() && !selected->path.empty()) {
							const auto resolutions = livekit::CameraSourceManager::GetSupportedResolutions(*selected);
							const auto requested = std::find_if(resolutions.begin(), resolutions.end(),
								[&](const livekit::CameraResolution &resolution) {
									return resolution.width == preferences.videoCaptureWidth &&
										resolution.height == preferences.videoCaptureHeight;
								});
							const auto resolution = requested != resolutions.end()
								? std::optional<livekit::CameraResolution>(*requested)
								: livekit::CameraSourceManager::SelectDefaultResolution(resolutions);
							livekit::CameraCaptureConfig config;
							config.device_path = selected->path;
							config.output_format = livekit::VideoBufferType::NV12;
							if (resolution) {
								config.width = resolution->width;
								config.height = resolution->height;
								const int fps = requested != resolutions.end() ? preferences.videoCaptureFps : 30;
								config.fps = resolution->max_fps > 0 ? (std::min)(fps, resolution->max_fps) : fps;
							}
							if (preparation->cancelled.load()) return;
							preparation->camera = livekit::CameraSourceManager::Create(videoSource);
							preparation->cameraStartResult = preparation->camera->StartAndWaitForFirstFrame(config);
							preparation->cameraAvailable = preparation->cameraStartResult == livekit::CameraStartResult::Ready;
							if (preparation->cameraAvailable) preparation->cameraPath = QString::fromStdString(selected->path);
						}
					} catch (...) {
						preparation->cameraAvailable = false;
					}
				}
			}
#ifdef _WIN32
			if (!preparation->cancelled.load()) {
				try {
					RecheckPrejoinDevices(observations, preferences, preferredCameraId,
						preparation->micPrepState.load() == cohavora::media::PrepAttemptState::Attempted &&
							(!preparation->microphone || !preparation->microphone->IsRunning()),
						preparation->camPrepState.load() == cohavora::media::PrepAttemptState::Attempted &&
							!preparation->cameraAvailable);
				} catch (...) {
					qWarning() << "[PrejoinDevices] Endpoint recheck failed";
				}
			}
#endif
		}, [callbacks](std::exception_ptr failure) {
			callbacks->Post([failure](MeetingRoomWindow *window) {
				if (failure) {
					const bool hadPendingAdmission = static_cast<bool>(window->_pendingAdmission);
					window->cancelMediaPreparation();
					window->updateRecoveryStateUi(OpenMeeting::MeetingState::Failed,
						QCoreApplication::translate("MeetingUI", "Unable to prepare audio and video devices."));
					if (hadPendingAdmission &&
						!window->_closingForSessionInvalidation &&
						!OpenMeeting::SessionManager::instance().isSessionInvalidating()) {
						window->showDepartureNotice(
							QCoreApplication::translate("MeetingUI", "Media Preparation Failed"),
							QCoreApplication::translate("MeetingUI", "Unable to prepare audio and video devices."),
							QMessageBox::Critical);
					}
					return;
				}
				window->finishMediaPreparation();
			});
		});
	if (!accepted) {
		// No worker ran and no native resources exist when admission is rejected.
		const bool hadPendingAdmission = static_cast<bool>(_pendingAdmission);
		_mediaPreparation.reset();
		cancelMediaPreparation();
		updateRecoveryStateUi(OpenMeeting::MeetingState::Failed,
			QCoreApplication::translate("MeetingUI", "Unable to prepare audio and video devices."));
		if (hadPendingAdmission &&
			!_closingForSessionInvalidation &&
			!OpenMeeting::SessionManager::instance().isSessionInvalidating()) {
			showDepartureNotice(
				QCoreApplication::translate("MeetingUI", "Media Preparation Failed"),
				QCoreApplication::translate("MeetingUI", "Unable to prepare audio and video devices."),
				QMessageBox::Critical);
		}
	}
}

void MeetingRoomWindow::finishMediaPreparation() {
	Q_ASSERT(thread() == QThread::currentThread());
	if (!_mediaPreparation || _mediaPreparation->cancelled.load() ||
		!_sessionRunning || _closeRequested || _closingForSessionInvalidation) return;
	const bool requestedMuted = _pendingAudioMuted.value_or(_config.audioMuted);
	const bool requestedVideo = _pendingVideoEnabled.value_or(_config.videoEnabled);
	auto preparation = std::move(_mediaPreparation);
	// Keep WASAPI's hot-plug listener even when its first device start failed.
	const bool newMicrophone = !requestedMuted && bool(preparation->microphone);
	if (newMicrophone) _wasapiCap = std::move(preparation->microphone);
	if (requestedVideo && preparation->camera && preparation->cameraAvailable) {
		_cameraManager = std::move(preparation->camera);
		_usingRealCamera = true;
		_currentCameraPath = preparation->cameraPath;
	}
	if (!_cameraManager) _usingRealCamera = false;
	syncEffectsDialogPreviewSource();
	if (_bottomBar) {
		const auto fallbackCameraId = _cameraSessionManager
			? _cameraSessionManager->mediaPreferences().cameraDeviceId
			: OpenMeeting::SessionManager::instance().mediaPreferences().cameraDeviceId;
		_bottomBar->setCameraDeviceId(_cameraManager ? _currentCameraPath : fallbackCameraId);
	}
	const auto micPrepState = preparation->micPrepState.load();
	const auto camPrepState = preparation->camPrepState.load();
	const bool micAttempted = micPrepState == cohavora::media::PrepAttemptState::Attempted;
	const bool camAttempted = camPrepState == cohavora::media::PrepAttemptState::Attempted;
	if (_mediaIntentGeneration != 0) {
		if (micPrepState != cohavora::media::PrepAttemptState::NotStarted) {
			_mediaIntent.MarkMicPrepState(_mediaIntentGeneration, micPrepState);
		}
		if (camPrepState != cohavora::media::PrepAttemptState::NotStarted) {
			_mediaIntent.MarkCamPrepState(_mediaIntentGeneration, camPrepState);
		}
	}
	const bool nextMicrophone = !requestedMuted && !_wasapiCap && !micAttempted;
	const bool nextCamera = requestedVideo && !_cameraManager && !camAttempted;
	QString preparationError = _mediaPreparationError;
	if (!requestedMuted && micAttempted &&
		(!_wasapiCap || !_wasapiCap->IsRunning())) {
		preparationError = QCoreApplication::translate("MeetingUI", "Unable to start the microphone. Check the device and system permissions.");
	}
	if (requestedVideo && camAttempted && !_usingRealCamera) {
		if (!preparationError.isEmpty()) preparationError += QLatin1Char('\n');
		preparationError += preparation->cameraStartResult == livekit::CameraStartResult::FirstFrameTimeout
			? QCoreApplication::translate("MeetingUI", "The camera did not produce video within 3 seconds. Check the device and enable the camera to retry.")
			: QCoreApplication::translate("MeetingUI", "Unable to start the camera. Check the device and system permissions.");
	}
	if (preparationError != _mediaPreparationError) setMediaPreparationError(preparationError);
	// Failed cameras and cancelled devices are retired on the cleanup worker.
	if (preparation->microphone || preparation->camera) {
		OpenMeeting::SessionShutdownService::Instance().SubmitCleanup([preparation] {
			if (preparation->microphone) preparation->microphone->Stop();
			if (preparation->camera) preparation->camera->Stop();
		});
	}
	_preparingMedia = false;
	if (newMicrophone) {
		bindMicrophoneCaptureState();
		livekit::WebRTCManager::Instance().SetApmProcessor(_wasapiCap->apm_processor());
	}
	if (_cameraSessionManager) setupAudioPreferencesBinding(*_cameraSessionManager);
	// Availability projection may synchronously emit the previous mute state.
	// Retain the user's current intent before changing coordinator availability.
	const bool audioMuted = requestedMuted || !_wasapiCap || !_wasapiCap->IsRunning();
	const bool videoEnabled = requestedVideo && _usingRealCamera;
	applyMicrophoneAvailability(_wasapiCap && _wasapiCap->IsRunning());
	_config.audioMuted = audioMuted;
	_config.videoEnabled = videoEnabled;
	if (_coordinator) {
		ScopedSystemMediaIntentApply scoped(this);
		_coordinator->setLocalVideoAvailable(_usingRealCamera);
		_coordinator->setLocalAudioMuted(audioMuted);
		_coordinator->setLocalVideoEnabled(videoEnabled);
	}
	if (_mediaIntentGeneration != 0) {
		const auto snap = _mediaIntent.snapshot();
		if (snap.mic_mute_revision > snap.applied_mic_mute_revision) {
			_mediaIntent.OnMicMuteApplied(_mediaIntentGeneration, snap.mic_mute_revision);
		}
		if (snap.cam_mute_revision > snap.applied_cam_mute_revision) {
			_mediaIntent.OnCamMuteApplied(_mediaIntentGeneration, snap.cam_mute_revision);
		}
	}
	if (_wasapiCap) queueMicrophoneMute(audioMuted);
	if (_bottomBar) {
		_bottomBar->setAudioMuted(_config.audioMuted);
		_bottomBar->setVideoEnabled(_config.videoEnabled);
	}
	syncShareToolbarMediaState();
	notifyMeetingCameraPreviewSourceChanged();
	if (_localTile) {
		_localTile->setVideoActive(_config.videoEnabled && _usingRealCamera);
		_localTile->setAudioMuted(_config.audioMuted);
	}
	LogToConsole(LogCategory::Media, "CAPTURE",
		QStringLiteral("devices_prepared microphone=%1 camera=%2").arg(_microphoneAvailable).arg(_usingRealCamera));
	if (nextMicrophone || nextCamera) {
		// Only unattempted work is carried forward. A failed device requires a
		// new explicit request; the worker never retries it in a loop.
		_pendingAudioMuted = nextMicrophone ? std::optional<bool>(false) : std::nullopt;
		_pendingVideoEnabled = nextCamera ? std::optional<bool>(true) : std::nullopt;
		beginMediaPreparation(nextMicrophone, nextCamera);
		return;
	}
	_pendingAudioMuted.reset();
	_pendingVideoEnabled.reset();
	updateMediaPreparationFeedback();
	updateRecoveryStateUi(_pendingAdmission ? OpenMeeting::MeetingState::ConnectingRoom :
		(_coordinator ? _coordinator->state() : OpenMeeting::MeetingState::InMeeting), {});
	auto admission = std::move(_pendingAdmission);
	if (admission) admission();
}

void MeetingRoomWindow::requestLocalMicrophone(bool muted) {
	if (!_sessionRunning || _closeRequested || _closingForSessionInvalidation) return;
	if (muted && _pushToTalkActive) {
		_pushToTalkActive = false;
	}
	if (!muted && _coordinator && !_coordinator->canPublishMicrophone()) {
		if (_pushToTalkActive) {
			_pushToTalkActive = false;
		}
		if (_mediaIntentGeneration != 0) {
			_mediaIntent.OnPermissionDenied(_mediaIntentGeneration, /*is_video=*/false);
		}
		_config.audioMuted = true;
		if (_localRecorderMicMuted) {
			_localRecorderMicMuted->store(true, std::memory_order_release);
		}
		if (_bottomBar) _bottomBar->setAudioMuted(true);
		if (_localTile) _localTile->setAudioMuted(true);
		syncShareToolbarMediaState();
		if (!_applyingSystemMediaIntent) {
			setMediaPreparationError(QCoreApplication::translate(
				"MeetingUI",
				"You do not have permission to unmute your microphone in this meeting."));
			updateRecoveryStateUi(
				_coordinator ? _coordinator->state() : OpenMeeting::MeetingState::InMeeting,
				{});
		}
		return;
	}
	if (!_applyingSystemMediaIntent && !_pushToTalkActive) {
		if (_mediaIntentGeneration == 0) beginMediaIntentSession();
		const auto intentResult = _mediaIntent.SetUserMicDesired(_mediaIntentGeneration, !muted);
		if (!muted && intentResult.accepted && !intentResult.snapshot.mic_effective) {
			if (_bottomBar) _bottomBar->setAudioMuted(_config.audioMuted);
			syncShareToolbarMediaState();
			return;
		}
	}
	setMediaPreparationError({});
	if (_mediaPreparation) {
		_pendingAudioMuted = muted;
		_mediaPreparation->microphoneWanted.store(!muted);
		if (muted) {
			auto expected = cohavora::media::PrepAttemptState::NotStarted;
			if (_mediaPreparation->micPrepState.compare_exchange_strong(
					expected, cohavora::media::PrepAttemptState::SkippedByIntent) &&
				_mediaIntentGeneration != 0) {
				_mediaIntent.MarkMicPrepState(
					_mediaIntentGeneration, cohavora::media::PrepAttemptState::SkippedByIntent);
			}
		}
		if (muted && _coordinator) _coordinator->setLocalAudioMuted(true);
		updateMediaPreparationFeedback();
		return;
	}
	if (!muted && !_wasapiCap) {
		_pendingAudioMuted = false;
		beginMediaPreparation(true, false);
		return;
	}
#ifdef Q_OS_LINUX
    if (!muted) {
        queueMicrophoneMute(false, true);
        return;
    }
#endif
	if (!muted && !_wasapiCap->IsRunning()) {
		setMediaPreparationError(QCoreApplication::translate("MeetingUI", "Unable to start the microphone. Check the device and system permissions."));
	}
	updateMediaPreparationFeedback();
	updateRecoveryStateUi(_coordinator ? _coordinator->state() : OpenMeeting::MeetingState::InMeeting, {});
	if (_coordinator) _coordinator->setLocalAudioMuted(muted);
}

void MeetingRoomWindow::requestLocalCamera(bool enabled) {
	if (!_sessionRunning || _closeRequested || _closingForSessionInvalidation) return;
	if (enabled && _coordinator && !_coordinator->canPublishCamera()) {
		if (_mediaIntentGeneration != 0) {
			_mediaIntent.OnPermissionDenied(_mediaIntentGeneration, /*is_video=*/true);
		}
		_config.videoEnabled = false;
		if (_bottomBar) _bottomBar->setVideoEnabled(false);
		if (_localTile) _localTile->setVideoActive(false);
		syncShareToolbarMediaState();
		if (!_applyingSystemMediaIntent) {
			setMediaPreparationError(QCoreApplication::translate(
				"MeetingUI",
				"You do not have permission to turn on your camera in this meeting."));
			updateRecoveryStateUi(
				_coordinator ? _coordinator->state() : OpenMeeting::MeetingState::InMeeting,
				{});
		}
		return;
	}
	if (!_applyingSystemMediaIntent) {
		if (_mediaIntentGeneration == 0) beginMediaIntentSession();
		const auto camPref = _currentCameraPath.isEmpty()
			? (_preferredRecoveryCameraPath.isEmpty()
				? std::optional<std::string>{}
				: std::optional<std::string>(_preferredRecoveryCameraPath.toStdString()))
			: std::optional<std::string>(_currentCameraPath.toStdString());
		const auto intentResult = _mediaIntent.SetUserCamDesired(
			_mediaIntentGeneration, enabled, camPref);
		if (enabled && intentResult.accepted && !intentResult.snapshot.cam_effective) {
			if (_bottomBar) _bottomBar->setVideoEnabled(_config.videoEnabled);
			syncShareToolbarMediaState();
			return;
		}
	}
	setMediaPreparationError({});
	if (_mediaPreparation) {
		_pendingVideoEnabled = enabled;
		_mediaPreparation->cameraWanted.store(enabled);
		if (!enabled) {
			auto expected = cohavora::media::PrepAttemptState::NotStarted;
			if (_mediaPreparation->camPrepState.compare_exchange_strong(
					expected, cohavora::media::PrepAttemptState::SkippedByIntent) &&
				_mediaIntentGeneration != 0) {
				_mediaIntent.MarkCamPrepState(
					_mediaIntentGeneration, cohavora::media::PrepAttemptState::SkippedByIntent);
			}
		}
		if (!enabled && _coordinator) _coordinator->setLocalVideoEnabled(false);
		updateMediaPreparationFeedback();
		return;
	}
	if (enabled && !_cameraManager) {
		_pendingVideoEnabled = true;
		beginMediaPreparation(false, true);
		return;
	}
	updateMediaPreparationFeedback();
	updateRecoveryStateUi(_coordinator ? _coordinator->state() : OpenMeeting::MeetingState::InMeeting, {});
	if (_coordinator) _coordinator->setLocalVideoEnabled(enabled);
	syncEffectsDialogPreviewSource();
	notifyMeetingCameraPreviewSourceChanged();
	if (_mediaIntentGeneration != 0) {
		const auto snap = _mediaIntent.snapshot();
		if (snap.cam_mute_revision > snap.applied_cam_mute_revision) {
			_mediaIntent.OnCamMuteApplied(_mediaIntentGeneration, snap.cam_mute_revision);
		}
	}
}

void MeetingRoomWindow::setMediaPreparationError(const QString &error) {
	_mediaPreparationError = error;
	if (_mediaPreparationErrorTimer) _mediaPreparationErrorTimer->stop();
	if (!error.isEmpty()) {
		if (!_mediaPreparationErrorTimer) {
			_mediaPreparationErrorTimer = new QTimer(this);
			_mediaPreparationErrorTimer->setSingleShot(true);
			connect(_mediaPreparationErrorTimer, &QTimer::timeout, this, [this] {
				// Retire the shared feedback state so a later UI refresh cannot
				// resurrect the notice. Leave connection/recovery banners intact.
				if (_recoveryBanner && _recoveryBanner->text() == _mediaPreparationError) {
					_recoveryBanner->hide();
				}
				_mediaPreparationError.clear();
				updateMediaPreparationFeedback();
			});
		}
		_mediaPreparationErrorTimer->start(5000);
	}
	updateMediaPreparationFeedback();
}

void MeetingRoomWindow::updateMediaPreparationFeedback() {
	if (_participantsSidebar) {
		_participantsSidebar->setLocalMediaPreparation(
			_pendingAudioMuted, _pendingVideoEnabled, _mediaPreparationError);
	}
}

void MeetingRoomWindow::cancelMediaPreparation() {
	Q_ASSERT(thread() == QThread::currentThread());
	_pendingAdmission = {};
	_preparingMedia = false;
	_pendingAudioMuted.reset();
	_pendingVideoEnabled.reset();
	updateMediaPreparationFeedback();
	if (_preparationCallbacks) _preparationCallbacks->Revoke();
	if (auto preparation = std::move(_mediaPreparation)) {
		preparation->cancelled.store(true);
		// FIFO with preparation: never destroy a device while Start is using it.
		OpenMeeting::SessionShutdownService::Instance().SubmitCleanup(
			[preparation = std::move(preparation)]() mutable {
				if (preparation->microphone) preparation->microphone->Stop();
				if (preparation->camera) preparation->camera->Stop();
				preparation.reset();
			});
	}
}

void MeetingRoomWindow::applyAudioProcessingPreferences(
		const OpenMeeting::MediaPreferences &preferences) {
	const auto targetConfig = BuildApmConfigFromPreferences(preferences);
	if (_wasapiCap) {
		const auto processor = _wasapiCap->apm_processor();
		if (!processor) return;
		const auto current = processor->GetConfig();
		if (current.enable_aec == targetConfig.enable_aec
			&& current.enable_ans == targetConfig.enable_ans
			&& current.enable_agc == targetConfig.enable_agc
			&& current.ns_mode == targetConfig.ns_mode
			&& current.ai_filter_library_path == targetConfig.ai_filter_library_path) {
			return;
		}
		// Keep the capture and render-reference paths on the same APM instance.
		// ApplyConfig serializes changes with audio callbacks internally.
		processor->ApplyConfig(targetConfig);
		const auto status = processor->GetNoiseSuppressionStatus();
		LogToConsole(LogCategory::Media, "AUDIO_NS",
			QStringLiteral("backend=%1 mode=%2")
				.arg(QString::fromLatin1(livekit::ToString(status.active_backend)),
					 QString::fromLatin1(livekit::ToString(status.requested_mode))));
		return;
	}
#ifndef Q_OS_WIN
	auto &manager = livekit::WebRTCManager::Instance();
	manager.ConfigureNativeUplinkAudioProcessing(targetConfig);
	const auto status = manager.GetNativeUplinkNoiseSuppressionStatus();
	LogToConsole(LogCategory::Media, "AUDIO_NS",
		QStringLiteral("backend=%1 mode=%2")
			.arg(QString::fromLatin1(livekit::ToString(status.active_backend)),
				 QString::fromLatin1(livekit::ToString(status.requested_mode))));
#endif
}

std::uint64_t MeetingRoomWindow::beginDeviceSwitchTelemetry(
		DeviceSwitchTelemetry &operation,
		livekit::telemetry::OperationKind kind) {
	if (!operation.operationId.empty()) {
		finishDeviceSwitchTelemetry(
			operation, operation.serial,
			livekit::telemetry::OperationOutcome::Cancelled);
	}
	++operation.serial;
	operation.kind = kind;
	operation.telemetry = _coordinator
		? _coordinator->sessionTelemetry()
		: std::weak_ptr<livekit::telemetry::SessionTelemetry>{};
	if (const auto telemetry = operation.telemetry.lock()) {
		operation.operationId = telemetry->StartOperation(kind);
	}
	return operation.serial;
}

void MeetingRoomWindow::finishDeviceSwitchTelemetry(
		DeviceSwitchTelemetry &operation,
		std::uint64_t serial,
		livekit::telemetry::OperationOutcome outcome) {
	if (serial == 0 || operation.serial != serial) return;
	if (const auto telemetry = operation.telemetry.lock();
		telemetry && !operation.operationId.empty()) {
		telemetry->FinishOperation(operation.operationId, operation.kind, outcome);
	}
	operation.operationId.clear();
	operation.telemetry.reset();
}

void MeetingRoomWindow::cancelDeviceSwitchTelemetry() {
	finishDeviceSwitchTelemetry(
		_cameraSwitchTelemetry, _cameraSwitchTelemetry.serial,
		livekit::telemetry::OperationOutcome::Cancelled);
	finishDeviceSwitchTelemetry(
		_microphoneSwitchTelemetry, _microphoneSwitchTelemetry.serial,
		livekit::telemetry::OperationOutcome::Cancelled);
	finishDeviceSwitchTelemetry(
		_speakerSwitchTelemetry, _speakerSwitchTelemetry.serial,
		livekit::telemetry::OperationOutcome::Cancelled);
	_pendingMicrophoneDeviceGeneration = 0;
}

#ifdef Q_OS_LINUX
void MeetingRoomWindow::requestSpeakerDevice(const QString &deviceId,
		bool fallbackToDefault, std::function<void(bool)> completed) {
	if (!_room || !_sessionRunning || _closeRequested || _closingForSessionInvalidation) return;
	if (!_captureUiCallbacks) {
		_captureUiCallbacks = OpenMeeting::QtCallbackGate<MeetingRoomWindow>::Create(this);
	}
	const auto callbacks = _captureUiCallbacks;
	const auto room = _room;
	const auto intent = _speakerDeviceIntent;
	const auto serial = ++*intent;
	++*_speakerMuteIntent;
	const auto operation = beginDeviceSwitchTelemetry(
		_speakerSwitchTelemetry,
		livekit::telemetry::OperationKind::SpeakerDeviceSwitch);
	_speakerDevicePending = true;
	const auto finish = [weakRoom = std::weak_ptr<livekit::Room>(room), intent, serial, operation,
		completed = std::move(completed)](MeetingRoomWindow *window,
			bool selected, bool available, const QString &selectedId) {
		if (intent->load() != serial || !window->_room || window->_room != weakRoom.lock() || !window->_sessionRunning ||
			window->_closeRequested || window->_closingForSessionInvalidation) return;
		window->_speakerDevicePending = false;
		window->_speakerAvailable = available;
		if (selected && window->_bottomBar) window->_bottomBar->setSpeakerDeviceId(selectedId);
		window->applyEffectiveSpeakerMute();
		window->finishDeviceSwitchTelemetry(window->_speakerSwitchTelemetry, operation,
			selected && available ? livekit::telemetry::OperationOutcome::Success
				: livekit::telemetry::OperationOutcome::Failure);
		if (!selected || !available) {
			LogToConsole(LogCategory::Error, "AUDIO_OUTPUT", "Unable to select speaker output device");
		}
		if (completed) completed(selected && available);
	};
	const bool accepted = OpenMeeting::SessionShutdownService::Instance().Submit(
		[callbacks, intent, serial, room, deviceId, fallbackToDefault, finish] {
			if (intent->load() != serial || !callbacks->active()) return;
			auto &manager = livekit::WebRTCManager::Instance();
			bool selected = false;
			bool available = false;
			QString selectedId = deviceId;
			try {
				selected = manager.SetPlayoutDeviceById(deviceId.toStdString());
				if (intent->load() != serial || !callbacks->active()) return;
				if (!selected && fallbackToDefault && !deviceId.isEmpty()) {
					selected = manager.SetPlayoutDeviceById({});
					selectedId.clear();
				}
				if (intent->load() != serial || !callbacks->active()) return;
				available = manager.EnsurePlayout();
			} catch (...) {
				selected = false;
			}
			callbacks->Post([finish, selected, available, selectedId](MeetingRoomWindow *window) {
				finish(window, selected, available, selectedId);
			});
		});
	if (!accepted) {
		callbacks->Post([finish, deviceId](MeetingRoomWindow *window) {
			finish(window, false, false, deviceId);
		});
	}
}
#else
bool MeetingRoomWindow::selectSpeakerDevice(const QString &deviceId) {
	const auto operation = beginDeviceSwitchTelemetry(
		_speakerSwitchTelemetry,
		livekit::telemetry::OperationKind::SpeakerDeviceSwitch);
	auto &manager = livekit::WebRTCManager::Instance();
	const bool selected = manager.SetPlayoutDeviceById(deviceId.toStdString());
	_speakerAvailable = manager.EnsurePlayout();
	applyEffectiveSpeakerMute();
	if (!selected || !_speakerAvailable) {
		finishDeviceSwitchTelemetry(
			_speakerSwitchTelemetry, operation,
			livekit::telemetry::OperationOutcome::Failure);
		LogToConsole(LogCategory::Error, "AUDIO_OUTPUT", "Unable to select speaker output device");
		return false;
	}
	if (_bottomBar) _bottomBar->setSpeakerDeviceId(deviceId);
	finishDeviceSwitchTelemetry(
		_speakerSwitchTelemetry, operation,
		livekit::telemetry::OperationOutcome::Success);
	return true;
}
#endif

void MeetingRoomWindow::queueMicrophoneMute(bool muted, bool commitRequestedState) {
#ifdef Q_OS_LINUX
    if (_microphoneStateCommit || !_wasapiCap || !_sessionRunning ||
        _closeRequested || _closingForSessionInvalidation) return;
    const auto capture = _wasapiCap;
    if (!commitRequestedState && !_microphoneMutePending &&
        capture->IsMuted() == muted) return;
    if (!_captureUiCallbacks) {
        _captureUiCallbacks = OpenMeeting::QtCallbackGate<MeetingRoomWindow>::Create(this);
    }
    const auto callbacks = _captureUiCallbacks;
    const auto intent = _microphoneMuteIntent;
    const auto serial = ++*intent;
    _microphoneMutePending = true;
    const bool accepted = OpenMeeting::SessionShutdownService::Instance().Submit(
        [capture, callbacks, intent, serial, muted, commitRequestedState] {
            if (intent->load() != serial || !callbacks->active()) return;
            capture->SetMute(muted);
            const bool available = capture->IsRunning();
            callbacks->Post([capture, intent, serial, muted, commitRequestedState, available](MeetingRoomWindow* window) {
                if (intent->load() != serial || window->_wasapiCap != capture ||
                    !window->_sessionRunning || window->_closeRequested || window->_closingForSessionInvalidation) return;
                const QPointer<MeetingRoomWindow> guard(window);
                window->_microphoneMutePending = false;
                window->_microphoneStateCommit = true;
                const bool currentAvailable = available && capture->IsRunning();
                window->applyMicrophoneAvailability(currentAvailable);
                if (!guard) return;
                if (commitRequestedState && window->_coordinator) {
                    window->_coordinator->setLocalAudioMuted(muted || !currentAvailable);
                    if (!guard) return;
                }
                window->_microphoneStateCommit = false;
                if (!muted && !currentAvailable) {
                    window->setMediaPreparationError(QCoreApplication::translate("MeetingUI", "Unable to start the microphone. Check the device and system permissions."));
                }
                window->updateMediaPreparationFeedback();
                if (!guard) return;
                // Admission/host policy may still require mute even after the
                // native device opened. Apply that final intent on the worker.
                if (window->_coordinator && window->_coordinator->isLocalAudioMuted() != capture->IsMuted()) {
                    window->queueMicrophoneMute(window->_coordinator->isLocalAudioMuted());
                }
            });
        });
    if (!accepted) {
        _microphoneMutePending = false;
        applyMicrophoneAvailability(false);
    }
#else
    if (_wasapiCap) _wasapiCap->SetMute(muted);
    if (commitRequestedState && _coordinator) _coordinator->setLocalAudioMuted(muted);
    if (_mediaIntentGeneration != 0) {
        const auto snap = _mediaIntent.snapshot();
        if (snap.mic_mute_revision > snap.applied_mic_mute_revision) {
            _mediaIntent.OnMicMuteApplied(_mediaIntentGeneration, snap.mic_mute_revision);
        }
    }
#endif
}

void MeetingRoomWindow::requestMicrophoneSwitch(const QString &deviceId) {
	// With deferred capture, startup reads the selected device from preferences.
	if (!_wasapiCap) return;
	const auto operation = beginDeviceSwitchTelemetry(
		_microphoneSwitchTelemetry,
		livekit::telemetry::OperationKind::MicrophoneDeviceSwitch);
#ifdef Q_OS_LINUX
    const auto capture = _wasapiCap;
    const auto callbacks = _captureUiCallbacks;
    const auto intent = _microphoneSwitchIntent;
    const auto serial = ++*intent;
    _microphoneSwitchPending = true;
    const bool accepted = OpenMeeting::SessionShutdownService::Instance().Submit(
        [capture, callbacks, intent, serial, operation, id = deviceId.toStdString()] {
            if (intent->load() != serial || !callbacks || !callbacks->active()) return;
            std::uint64_t generation = 0;
            try { generation = capture->SwitchDeviceTracked(id); } catch (...) {}
            const bool available = capture->IsRunning();
            callbacks->Post([capture, intent, serial, operation, generation, available](MeetingRoomWindow* window) {
                if (intent->load() != serial || window->_wasapiCap != capture || !window->_sessionRunning ||
                    window->_closeRequested || window->_closingForSessionInvalidation) return;
                const QPointer<MeetingRoomWindow> guard(window);
                window->_microphoneSwitchPending = false;
                if (!window->_microphoneMutePending) window->applyMicrophoneAvailability(available && capture->IsRunning());
                if (!guard) return;
                window->finishDeviceSwitchTelemetry(window->_microphoneSwitchTelemetry, operation,
                    generation != 0 ? livekit::telemetry::OperationOutcome::Success : livekit::telemetry::OperationOutcome::Failure);
                if (generation == 0) window->setMediaPreparationError(
                    QCoreApplication::translate("MeetingUI", "Unable to switch the microphone. Check the selected device and system permissions."));
            });
        });
    if (!accepted) {
        _microphoneSwitchPending = false;
        finishDeviceSwitchTelemetry(_microphoneSwitchTelemetry, operation, livekit::telemetry::OperationOutcome::Failure);
    }
    return;
#else
	const auto generation = _wasapiCap->SwitchDeviceTracked(deviceId.toStdString());
	if (generation == 0) {
		finishDeviceSwitchTelemetry(
			_microphoneSwitchTelemetry, operation,
			livekit::telemetry::OperationOutcome::Failure);
		return;
	}
	_pendingMicrophoneDeviceGeneration = generation;
	if (_wasapiCap->IsRunning() &&
		_wasapiCap->activeDeviceGeneration() == generation) {
		finishDeviceSwitchTelemetry(
			_microphoneSwitchTelemetry, operation,
			livekit::telemetry::OperationOutcome::Success);
		_pendingMicrophoneDeviceGeneration = 0;
		return;
	}
	QPointer<MeetingRoomWindow> owner(this);
	QTimer::singleShot(5000, this, [owner, operation, generation] {
		if (!owner || owner->_pendingMicrophoneDeviceGeneration != generation) return;
		owner->_pendingMicrophoneDeviceGeneration = 0;
		owner->finishDeviceSwitchTelemetry(
			owner->_microphoneSwitchTelemetry, operation,
			livekit::telemetry::OperationOutcome::Timeout);
	});
#endif
}

void MeetingRoomWindow::applyEffectiveSpeakerMute() {
	const bool effectiveMuted = _speakerRequestedMuted || !_speakerAvailable;
	if (_bottomBar) _bottomBar->setSpeakerMuted(effectiveMuted);
	if (_room) _room->SetAudioOutputMuted(effectiveMuted);
}

#ifdef Q_OS_WIN
void MeetingRoomWindow::observeWindowsSpeakerEndpoint(const QString &preferredDeviceId) {
	if (_speakerEndpointCallbacks) _speakerEndpointCallbacks->Revoke();
	_speakerEndpointObserver.reset();
	_speakerEndpointCallbacks = OpenMeeting::QtCallbackGate<MeetingRoomWindow>::Create(this);
	if (!_speakerEndpointCallbacks) return;
	const auto callbacks = _speakerEndpointCallbacks;
	const std::weak_ptr<livekit::Room> room = _room;
	auto observer = std::make_shared<livekit::WebRTCManager::WindowsPlayoutObserver>(
		[callbacks, room](std::string explicitId, std::wstring defaultId, bool available) {
			callbacks->Post([room, explicitId = std::move(explicitId), defaultId = std::move(defaultId),
				available](MeetingRoomWindow *window) {
				if (!window->_sessionRunning || !window->_room || window->_room != room.lock() ||
					window->_closeRequested || window->_closingForSessionInvalidation) return;
				if (window->_bottomBar) {
					const auto id = explicitId.empty() ? QString::fromStdWString(defaultId)
						: QString::fromStdString(explicitId);
					window->_bottomBar->setEffectiveSpeakerDeviceId(available && !id.isEmpty()
						? std::optional<QString>(id) : std::nullopt);
				}
				if (window->_speakerAvailable != available) {
					window->_speakerAvailable = available;
					window->applyEffectiveSpeakerMute();
				}
			});
		});
	_speakerEndpointObserver = observer;
	if (_bottomBar) _bottomBar->setEffectiveSpeakerDeviceId(std::nullopt);
	auto &manager = livekit::WebRTCManager::Instance();
	manager.ObserveWindowsPlayout(observer);
	manager.ApplyWindowsPlayoutPreferenceOnJoin(preferredDeviceId.toStdString());
}
#endif

void MeetingRoomWindow::setSpeakerOutputMuted(bool muted) {
	_speakerRequestedMuted = muted;
	_speakerStateInitialized = true;
#ifdef Q_OS_LINUX
	const auto intent = _speakerMuteIntent;
	const auto serial = ++*intent;
	// Muting is immediate; an older native readiness completion cannot unmute.
	if (_bottomBar) _bottomBar->setSpeakerMuted(true);
	if (_room) _room->SetAudioOutputMuted(true);
	if (muted || _speakerDevicePending || !_room || !_sessionRunning ||
		_closeRequested || _closingForSessionInvalidation) return;
	if (!_captureUiCallbacks) {
		_captureUiCallbacks = OpenMeeting::QtCallbackGate<MeetingRoomWindow>::Create(this);
	}
	const auto callbacks = _captureUiCallbacks;
	const auto room = _room;
	const bool accepted = OpenMeeting::SessionShutdownService::Instance().Submit(
		[callbacks, intent, serial, room] {
			if (intent->load() != serial || !callbacks->active()) return;
			bool available = false;
			try { available = livekit::WebRTCManager::Instance().EnsurePlayout(); } catch (...) {}
			callbacks->Post([intent, serial, weakRoom = std::weak_ptr<livekit::Room>(room), available](MeetingRoomWindow *window) {
				if (intent->load() != serial || !window->_room || window->_room != weakRoom.lock() || !window->_sessionRunning ||
					window->_closeRequested || window->_closingForSessionInvalidation) return;
				window->_speakerAvailable = available;
				window->applyEffectiveSpeakerMute();
			});
		});
	if (!accepted) _speakerAvailable = false;
#else
	if (!muted) {
		_speakerAvailable = livekit::WebRTCManager::Instance().EnsurePlayout();
	}
	applyEffectiveSpeakerMute();
#endif
}

void MeetingRoomWindow::applyMicrophoneAvailability(bool available) {
	_microphoneAvailable = available;
	if (_coordinator) _coordinator->setLocalAudioAvailable(available);
}

void MeetingRoomWindow::bindMicrophoneCaptureState() {
	const std::weak_ptr<livekit::MicrophoneCapture> capture = _wasapiCap;
	if (!_captureUiCallbacks) {
		_captureUiCallbacks = OpenMeeting::QtCallbackGate<MeetingRoomWindow>::Create(this);
	}
	const auto callbacks = _captureUiCallbacks;
	_wasapiCap->SetCaptureStateCallback([callbacks, capture](bool available) {
		callbacks->Post([capture, available](MeetingRoomWindow *window) mutable {
			if (!window->_sessionRunning || window->_closingForSessionInvalidation) return;
			const auto source = capture.lock();
			if (!source || window->_wasapiCap != source) return;
#ifdef Q_OS_LINUX
            if (window->_microphoneMutePending || window->_microphoneSwitchPending) return;
            // Native notifications can queue across a later command. Project
            // the latest atomic snapshot, never resurrect the older event.
            available = source->IsRunning();
#endif
			window->applyMicrophoneAvailability(available);
		});
	});
	_wasapiCap->SetDeviceFrameCallback([callbacks, capture](std::uint64_t generation) {
		callbacks->Post([capture, generation](MeetingRoomWindow *window) {
			if (!window->_sessionRunning ||
				window->_closingForSessionInvalidation) return;
			const auto source = capture.lock();
			if (!source || window->_wasapiCap != source ||
				window->_pendingMicrophoneDeviceGeneration != generation) return;
			window->_pendingMicrophoneDeviceGeneration = 0;
			window->finishDeviceSwitchTelemetry(
				window->_microphoneSwitchTelemetry,
				window->_microphoneSwitchTelemetry.serial,
				livekit::telemetry::OperationOutcome::Success);
		});
	});
}

void MeetingRoomWindow::setupAudioPreferencesBinding(
		OpenMeeting::SessionManager &sessionManager) {
	applyAudioProcessingPreferences(sessionManager.mediaPreferences());
	if (_sharePresentationController) {
		_sharePresentationController->setPreferences(sessionManager.mediaPreferences());
	}
	syncMainWindowCaptureExclusion();
	syncScreenShareControls();
	scheduleViewportIntent(true);
	if (_audioPreferencesBound) return;
	_audioPreferencesBound = true;
	if (_bottomBar) {
		_bottomBar->setSpeakerDeviceId(sessionManager.mediaPreferences().speakerDeviceId);
		_bottomBar->setMicrophoneDeviceId(sessionManager.mediaPreferences().microphoneDeviceId);
		if (!_cameraManager) {
			_bottomBar->setCameraDeviceId(sessionManager.mediaPreferences().cameraDeviceId);
		}
	}
	connect(&sessionManager, &OpenMeeting::SessionManager::preferencesChanged, this,
		[this, session = QPointer<OpenMeeting::SessionManager>(&sessionManager),
			previousMicrophone = sessionManager.mediaPreferences().microphoneDeviceId,
			previousSpeaker = sessionManager.mediaPreferences().speakerDeviceId,
			confirmedSpeaker = std::make_shared<QString>(sessionManager.mediaPreferences().speakerDeviceId)]
		(const OpenMeeting::MediaPreferences &preferences) mutable {
			// Submit before device-switch branches, which may return on failure.
			// Unchanged video preferences are filtered by viewport deduplication.
			scheduleViewportIntent(true);
			applyAudioProcessingPreferences(preferences);
			if (_sharePresentationController) {
				_sharePresentationController->setPreferences(preferences);
			}
			syncMainWindowCaptureExclusion();
			syncScreenShareControls();
			if (!_cameraManager && _bottomBar) {
				_bottomBar->setCameraDeviceId(preferences.cameraDeviceId);
			}
			if (previousMicrophone != preferences.microphoneDeviceId) {
				previousMicrophone = preferences.microphoneDeviceId;
				if (_bottomBar) _bottomBar->setMicrophoneDeviceId(previousMicrophone);
				requestMicrophoneSwitch(previousMicrophone);
			}
			if (previousSpeaker != preferences.speakerDeviceId) {
				if (_room && _coordinator
					&& _coordinator->state() == OpenMeeting::MeetingState::InMeeting) {
#ifdef Q_OS_LINUX
					requestSpeakerDevice(preferences.speakerDeviceId, false,
						[session, requested = preferences.speakerDeviceId, confirmedSpeaker](bool success) {
							if (!session || session->mediaPreferences().speakerDeviceId != requested) return;
							if (success) {
									*confirmedSpeaker = requested;
								return;
							}
							auto restored = session->mediaPreferences();
							restored.speakerDeviceId = *confirmedSpeaker;
							session->setMediaPreferences(restored);
						});
					previousSpeaker = preferences.speakerDeviceId;
					return;
#else
					if (!selectSpeakerDevice(preferences.speakerDeviceId)) {
						// Restore the previous choice after the current settings commit
						// finishes; never overwrite a newer user selection.
						QMetaObject::invokeMethod(this,
							[session, requested = preferences.speakerDeviceId, previousSpeaker] {
								if (!session || session->mediaPreferences().speakerDeviceId != requested) return;
								auto restored = session->mediaPreferences();
								restored.speakerDeviceId = previousSpeaker;
								session->setMediaPreferences(restored);
							}, Qt::QueuedConnection);
						return;
					}
#endif
				}
				previousSpeaker = preferences.speakerDeviceId;
				*confirmedSpeaker = preferences.speakerDeviceId;
			}
		});
}

void MeetingRoomWindow::applyParticipantNameDisplayPreferences(
		const OpenMeeting::MediaPreferences &preferences) {
	const auto apply = [mode = preferences.participantNameDisplay](VideoTileWidget *tile) {
		if (tile) tile->setNameDisplayMode(mode);
	};
	apply(_localTile);
	apply(_localScreenTile.get());
	for (const auto &[identity, tile] : _remoteTiles) apply(tile.get());
	for (const auto &tile : _remoteTilePool) apply(tile.get());
	for (const auto &[sid, tile] : _remoteScreenTiles) apply(tile.get());
	if (!preferences.showLiveCaptions) {
		clearLiveCaption();
	}
	if (!preferences.pushToTalkWhenMuted && !_pushToTalkOverride.has_value() && _pushToTalkActive) {
		endPushToTalk();
	}
	if (_transcriptSidebar) {
		_transcriptSidebar->setDisplayMode(preferences.liveCaptionDisplayMode);
	}
	if (_meetingTranslator) {
		OpenMeeting::MeetingTranslatorConfig cfg;
		cfg.translateEnabled = preferences.enableTranslationOutput;
		cfg.targetLanguage = preferences.translationTargetLanguage;
		cfg.translationProfileId = preferences.translationProfileId;
		cfg.translationModelOverride = preferences.translationModelOverride;
		cfg.translationSystemPrompt = preferences.translationSystemPrompt;
		cfg.includeLocalMic = preferences.translateLocalMicrophone;
		cfg.maxConcurrentStreamingAsr = preferences.maxConcurrentStreamingAsr;
		cfg.streamingIdleReleaseMs = preferences.streamingIdleReleaseMs;
		_meetingTranslator->updateConfig(cfg);
	}
}

void MeetingRoomWindow::setupCameraCompletionOwner(
		OpenMeeting::SessionManager &sessionManager) {
	Q_ASSERT(thread() == QThread::currentThread());
	Q_ASSERT(sessionManager.thread() == thread());
	_cameraSessionManager = &sessionManager;
	applyParticipantNameDisplayPreferences(sessionManager.mediaPreferences());
	connect(&sessionManager, &OpenMeeting::SessionManager::preferencesChanged, this,
		&MeetingRoomWindow::applyParticipantNameDisplayPreferences);
	if (!_cameraLogEffect) {
		_cameraLogEffect = [](bool error, const QString &tag, const QString &message) {
			LogToConsole(error ? LogCategory::Error : LogCategory::Media, tag, message);
		};
	}
	if (!_cameraWarningEffect) {
		_cameraWarningEffect = [](QWidget *parent, const QString &title, const QString &message) {
			ShowMeetingWarning(parent, "meetingCameraSwitchWarning", "meetingCameraSwitchWarningDismiss", title, message);
		};
	}

	QPointer<MeetingRoomWindow> window(this);
	_cameraCompletionOwner = std::make_unique<CameraSwitchCompletionOwner>(
		this,
		[window](const CameraSwitchCompletionOwner::Ticket &ticket,
		         const QString &devicePath,
		         bool success,
		         const std::string &error) {
			if (window) {
				window->handleCameraSwitchResult(ticket, devicePath, success, error);
			}
		});

	connect(&sessionManager,
	        &OpenMeeting::SessionManager::sessionInvalidated,
	        this,
	        [this](OpenMeeting::SessionInvalidationReason) {
			cancelMediaPreparation();
			invalidateCameraCompletion();
		});
	connect(&sessionManager,
	        &OpenMeeting::SessionManager::sessionInvalidated,
	        this,
	        &MeetingRoomWindow::onSessionInvalidated,
	        Qt::QueuedConnection);
	connect(&sessionManager, &OpenMeeting::SessionManager::loggedOut, this,
		[this, &sessionManager]() {
			cancelMediaPreparation();
			invalidateCameraCompletion();
			if (!sessionManager.isSessionInvalidating())
				onSessionInvalidated(OpenMeeting::SessionInvalidationReason::UserLogout);
		});
}

void MeetingRoomWindow::bindCameraDeviceChanges() {
	Q_ASSERT(_bottomBar != nullptr);
	if (_cameraManager && _currentCameraPath.isEmpty()) {
		_currentCameraPath = QString::fromStdString(_cameraManager->GetActiveDevicePath());
	}
	const auto configuredCameraId = _cameraSessionManager
		? _cameraSessionManager->mediaPreferences().cameraDeviceId
		: QString();
	_bottomBar->setCameraDeviceId(
		!_currentCameraPath.isEmpty() ? _currentCameraPath : configuredCameraId);
	_bottomBar->videoDeviceChanged() | rpl::on_next([this](const QString &devicePath) {
		requestCameraSwitch(devicePath);
	}, lifetime());
}

std::shared_ptr<livekit::VideoSource> MeetingRoomWindow::meetingCameraPreviewSource() const {
	if (_cameraManager && _config.videoEnabled && _coordinator
		&& _coordinator->state() == OpenMeeting::MeetingState::InMeeting) {
		return _localVideoSource;
	}
	return {};
}

void MeetingRoomWindow::notifyMeetingCameraPreviewSourceChanged() {
	const auto current = meetingCameraPreviewSource();
	const void *currentPtr = current.get();
	if (currentPtr == _lastNotifiedCameraPreviewSourcePtr) {
		return;
	}
	_lastNotifiedCameraPreviewSourcePtr = currentPtr;
	emit meetingCameraPreviewSourceChanged();
}

void MeetingRoomWindow::applyMeetingCameraSettings(const QString &devicePath, int width, int height, int fps) {
	if (!meetingCameraPreviewSource() || devicePath.isEmpty() || width <= 0 || height <= 0 || fps <= 0) return;
	auto config = _cameraManager->GetActiveConfig();
	config.device_path = devicePath.toStdString();
	config.width = width;
	config.height = height;
	config.fps = fps;
	requestCameraSwitch(devicePath, std::move(config));
}

void MeetingRoomWindow::requestCameraSwitch(const QString &devicePath,
		std::optional<livekit::CameraCaptureConfig> settingsConfig) {
	Q_ASSERT(thread() == QThread::currentThread());
	if (!_cameraCompletionOwner || !_cameraSessionManager) return;
	if (!_cameraManager) {
		// Selecting a device while capture is deferred must not open hardware.
		if (_cameraSessionManager->isSessionInvalidating()) return;
		auto preferences = _cameraSessionManager->mediaPreferences();
		preferences.cameraDeviceId = devicePath;
		_cameraSessionManager->setMediaPreferences(preferences);
		_currentCameraPath = devicePath;
		_preferredRecoveryCameraPath = devicePath;
		if (_mediaIntentGeneration != 0) {
			_mediaIntent.SetUserCamDesired(
				_mediaIntentGeneration,
				_mediaIntent.snapshot().cam_desired,
				devicePath.toStdString());
		}
		if (_bottomBar) _bottomBar->setCameraDeviceId(_currentCameraPath);
		return;
	}
	if (_cameraSessionManager->isSessionInvalidating()) {
		invalidateCameraCompletion();
		return;
	}

	_currentCameraPath = devicePath;
	_preferredRecoveryCameraPath = devicePath;
	if (_mediaIntentGeneration != 0) {
		_mediaIntent.SetUserCamDesired(
			_mediaIntentGeneration,
			_mediaIntent.snapshot().cam_desired,
			devicePath.toStdString());
	}
	if (_bottomBar) _bottomBar->setCameraDeviceId(_currentCameraPath);
	const auto telemetryOperation = beginDeviceSwitchTelemetry(
		_cameraSwitchTelemetry,
		livekit::telemetry::OperationKind::CameraDeviceSwitch);
	const auto ticket = _cameraCompletionOwner->beginRequest(devicePath);
	if (!ticket) {
		finishDeviceSwitchTelemetry(
			_cameraSwitchTelemetry, telemetryOperation,
			livekit::telemetry::OperationOutcome::Failure);
		return;
	}
	_settingsCameraSwitch = settingsConfig;
	auto manager = _cameraManager;
	auto callback = _cameraCompletionOwner->makeCallback(ticket);
	const auto logEffect = _cameraLogEffect;
	QPointer<MeetingRoomWindow> guard(this);
	if (logEffect) {
		logEffect(false, "CAMERA_SWITCH",
			QStringLiteral("camera_switch_requested device=%1")
				.arg(devicePath.isEmpty() ? QStringLiteral("default") : QStringLiteral("selected")));
	}
	if (!guard || !ticket.isCurrent()) {
		finishDeviceSwitchTelemetry(
			_cameraSwitchTelemetry, telemetryOperation,
			livekit::telemetry::OperationOutcome::Cancelled);
		return;
	}
	if (!guard->_cameraSessionManager
		|| guard->_cameraSessionManager->isSessionInvalidating()) {
		guard->invalidateCameraCompletion();
		return;
	}
	if (settingsConfig) {
		manager->ReconfigureAsync(*settingsConfig, 3000, std::move(callback));
	} else {
		manager->SwitchDeviceAsync(devicePath.toStdString(), 3000, std::move(callback));
	}
}

void MeetingRoomWindow::handleCameraSwitchResult(
		const CameraSwitchCompletionOwner::Ticket &ticket,
		const QString &devicePath,
		bool success,
		const std::string &error) {
	Q_ASSERT(thread() == QThread::currentThread());
	if (!ticket.isCurrent() || !_cameraSessionManager) {
		return;
	}
	if (_cameraSessionManager->isSessionInvalidating()) {
		invalidateCameraCompletion();
		return;
	}

	const auto logEffect = _cameraLogEffect;
	const auto warningEffect = _cameraWarningEffect;
	const auto settingsConfig = std::exchange(_settingsCameraSwitch, std::nullopt);
	QPointer<MeetingRoomWindow> guard(this);
	if (success) {
		finishDeviceSwitchTelemetry(
			_cameraSwitchTelemetry, _cameraSwitchTelemetry.serial,
			livekit::telemetry::OperationOutcome::Success);
		_usingRealCamera = true;
		const auto activePath = _cameraManager
			? QString::fromStdString(_cameraManager->GetActiveDevicePath())
			: QString();
		_currentCameraPath = !activePath.isEmpty() ? activePath : devicePath;
		if (_bottomBar) _bottomBar->setCameraDeviceId(_currentCameraPath);
		if (_coordinator) _coordinator->setLocalVideoAvailable(true);
		if (_localTile) {
			_localTile->setVideoActive(_config.videoEnabled && _usingRealCamera);
		}
		if (!_currentCameraPath.isEmpty()) {
			auto preferences = _cameraSessionManager->mediaPreferences();
			if (preferences.cameraDeviceId != _currentCameraPath) {
				preferences.cameraDeviceId = _currentCameraPath;
				_cameraSessionManager->setMediaPreferences(preferences);
			}
		}
		if (logEffect) {
			logEffect(false, "CAMERA_SWITCH",
				QStringLiteral("camera_switch_succeeded device=%1")
					.arg(devicePath.isEmpty() ? QStringLiteral("default") : QStringLiteral("selected")));
		}
		return;
	}

	const auto activePath = _cameraManager
		? QString::fromStdString(_cameraManager->GetActiveDevicePath())
		: QString();
	_currentCameraPath = activePath;
	if (_bottomBar) _bottomBar->setCameraDeviceId(_currentCameraPath);
	const auto errorText = QString::fromStdString(error);
	finishDeviceSwitchTelemetry(
		_cameraSwitchTelemetry, _cameraSwitchTelemetry.serial,
		errorText.contains(QStringLiteral("timeout"), Qt::CaseInsensitive)
			? livekit::telemetry::OperationOutcome::Timeout
			: livekit::telemetry::OperationOutcome::Failure);
	if (settingsConfig && _cameraManager && !activePath.isEmpty()) {
		auto prefs = _cameraSessionManager->mediaPreferences();
		if (prefs.cameraDeviceId == devicePath && prefs.videoCaptureWidth == settingsConfig->width
			&& prefs.videoCaptureHeight == settingsConfig->height && prefs.videoCaptureFps == settingsConfig->fps) {
			const auto active = _cameraManager->GetActiveConfig();
			prefs.cameraDeviceId = activePath;
			prefs.videoCaptureWidth = active.width;
			prefs.videoCaptureHeight = active.height;
			prefs.videoCaptureFps = active.fps;
			_preferredRecoveryCameraPath = activePath;
			_cameraSessionManager->setMediaPreferences(prefs);
		}
	}
	if (logEffect) {
		logEffect(true, "CAMERA_SWITCH",
			QStringLiteral("camera_switch_failed previous_device_restored"));
	}
	if (!guard || !ticket.isCurrent() || !guard->_cameraSessionManager
		|| guard->_cameraSessionManager->isSessionInvalidating()) {
		return;
	}
	if (warningEffect) {
		warningEffect(
			guard,
			QCoreApplication::translate("MeetingUI", "Camera Switch Failed"),
			QCoreApplication::translate("MeetingUI", "Unable to start the selected camera. Capture continues on the previous device.\nReason: %1")
				.arg(errorText));
	}
}

void MeetingRoomWindow::invalidateCameraCompletion() {
	_settingsCameraSwitch.reset();
	if (_cameraCompletionOwner) {
		_cameraCompletionOwner->invalidate();
	}
	finishDeviceSwitchTelemetry(
		_cameraSwitchTelemetry, _cameraSwitchTelemetry.serial,
		livekit::telemetry::OperationOutcome::Cancelled);
}

void MeetingRoomWindow::retireLocalCapture() {
	Q_ASSERT(thread() == QThread::currentThread());
	_speakerConfiguredRoom.reset();
	_speakerStateInitialized = false;
	_speakerRequestedMuted = true;
#ifdef Q_OS_LINUX
    ++*_microphoneMuteIntent;
    ++*_microphoneSwitchIntent;
    ++*_speakerDeviceIntent;
    ++*_speakerMuteIntent;
    _speakerDevicePending = false;
    _microphoneMutePending = false;
    _microphoneSwitchPending = false;
#endif
	auto microphone = std::move(_wasapiCap);
	auto manager = std::move(_cameraManager);
	auto legacyCapture = std::move(_dshowCap);
	auto audioSource = std::move(_localAudioSource);
	auto videoSource = std::move(_localVideoSource);
	notifyMeetingCameraPreviewSourceChanged();
	if (!microphone && !manager && !legacyCapture && !audioSource && !videoSource) return;
	// The application-owned worker keeps the devices and their output sources
	// alive through Stop, even if the meeting window has already been deleted.
	OpenMeeting::SessionShutdownService::Instance().SubmitCleanup(
		[microphone = std::move(microphone), manager = std::move(manager),
		 legacyCapture = std::move(legacyCapture), audioSource = std::move(audioSource),
		 videoSource = std::move(videoSource)]() mutable {
			// SessionShutdownService runs and releases native owners in an MTA.
			if (microphone) microphone->Stop();
			if (manager) manager->Stop();
			if (legacyCapture) legacyCapture->Stop();
			microphone.reset();
			manager.reset();
			legacyCapture.reset();
			audioSource.reset();
			videoSource.reset();
		});
}

CameraDeviceDiscovery &MeetingRoomWindow::effectiveCameraDiscovery() const {
	return _cameraDiscoveryOverride ? *_cameraDiscoveryOverride : CameraDeviceDiscovery::Instance();
}

void MeetingRoomWindow::beginMediaIntentSession() {
	++_mediaIntentGeneration;
	_mediaIntentShareActive = false;
	const auto preferred = !_preferredRecoveryCameraPath.isEmpty()
		? _preferredRecoveryCameraPath.toStdString()
		: (!_currentCameraPath.isEmpty()
			? _currentCameraPath.toStdString()
			: (_cameraSessionManager
				? _cameraSessionManager->mediaPreferences().cameraDeviceId.toStdString()
				: std::string{}));
	const bool micDesired = _coordinator
		? !_coordinator->isLocalAudioMuted()
		: !_config.audioMuted;
	const bool camDesired = _coordinator
		? _coordinator->isLocalVideoEnabled()
		: _config.videoEnabled;
	_mediaIntent.BeginSession(
		_mediaIntentGeneration,
		cohavora::session::ReconnectMediaPolicy::PreserveIntent,
		micDesired,
		camDesired,
		preferred);
}

void MeetingRoomWindow::retireCameraCaptureAsync() {
	Q_ASSERT(thread() == QThread::currentThread());
	invalidateCameraCompletion();
	auto manager = std::move(_cameraManager);
	auto legacyCapture = std::move(_dshowCap);
	_usingRealCamera = false;
	notifyMeetingCameraPreviewSourceChanged();
	if (!manager && !legacyCapture) {
		return;
	}
	OpenMeeting::SessionShutdownService::Instance().SubmitCleanup(
		[manager = std::move(manager),
		 legacyCapture = std::move(legacyCapture)]() mutable {
			if (manager) manager->Stop();
			if (legacyCapture) legacyCapture->Stop();
			manager.reset();
			legacyCapture.reset();
		});
}

void MeetingRoomWindow::handleCameraDevicesChanged() {
	effectiveCameraDiscovery().invalidate();
	if (!_sessionRunning || _closeRequested || _closingForSessionInvalidation) {
		return;
	}
	if (_mediaIntentGeneration == 0) {
		beginMediaIntentSession();
	}
	if (_hotplugCallbacks) {
		_hotplugCallbacks->Revoke();
	}
	_hotplugCallbacks = OpenMeeting::QtCallbackGate<MeetingRoomWindow>::Create(this);
	const auto gate = _hotplugCallbacks;
	const auto gen = _mediaIntentGeneration;
	_hotplugCameraDiscoveryToken = effectiveCameraDiscovery().request(
		[gate, gen](const CameraDeviceDiscovery::Result &result) {
			if (!result.succeeded || !result.devices) {
				return;
			}
			const auto devices = result.devices;
			gate->Post([gen, devices](MeetingRoomWindow *window) {
				window->applyCameraDevicesHotplugSnapshot(gen, *devices);
			});
		},
		/*forceRefresh=*/true);
}

void MeetingRoomWindow::applyCameraDevicesHotplugSnapshot(
		std::uint64_t generation,
		const CameraDeviceDiscovery::Devices &devices) {
	Q_ASSERT(thread() == QThread::currentThread());
	if (generation != _mediaIntentGeneration ||
		!_sessionRunning || _closeRequested || _closingForSessionInvalidation) {
		return;
	}

	std::vector<std::string> ids;
	ids.reserve(devices.size());
	for (const auto &device : devices) {
		if (!device.path.empty()) {
			ids.push_back(device.path);
		} else if (!device.name.empty()) {
			ids.push_back(device.name);
		}
	}

	const auto activeCameraId = _usingRealCamera ? _currentCameraPath.toStdString() : std::string{};
	const auto tr = _mediaIntent.OnCameraDevicesChanged(generation, ids, activeCameraId);
	if (!tr.accepted) {
		return;
	}
	ScopedSystemMediaIntentApply scoped(this);

	if ((tr.actions & cohavora::media::kMediaActionSuspendCam) != 0) {
		retireCameraCaptureAsync();
		_currentCameraPath.clear();
		if (_bottomBar) _bottomBar->setCameraDeviceId(QString());
		if (_coordinator) {
			_coordinator->setLocalVideoAvailable(false);
			_coordinator->setLocalVideoEnabled(false);
		} else {
			_config.videoEnabled = false;
			if (_bottomBar) _bottomBar->setVideoEnabled(false);
			if (_localTile) _localTile->setVideoActive(false);
			syncShareToolbarMediaState();
			notifyMeetingCameraPreviewSourceChanged();
		}
		LogToConsole(LogCategory::Media, "CAMERA_HOTPLUG_UNPLUGGED",
			QStringLiteral("Active camera removed; remaining=%1").arg(ids.size()));
	}

	if ((tr.actions & cohavora::media::kMediaActionRecoverCamera) != 0 &&
		!tr.snapshot.selected_camera_id.empty()) {
		++_cameraHotplugRecoverCount;
		const auto targetPath = QString::fromStdString(tr.snapshot.selected_camera_id);
		recoverCameraAfterInterruptOrHotplug(targetPath);
		LogToConsole(LogCategory::Media, "CAMERA_HOTPLUG_RECOVERED",
			QStringLiteral("Camera recovery scheduled; cam_desired=%1")
				.arg(tr.snapshot.cam_desired));
	}
}

void MeetingRoomWindow::recoverCameraAfterInterruptOrHotplug(const QString &targetDevicePath) {
	if (!_sessionRunning || _closeRequested || _closingForSessionInvalidation) {
		return;
	}
	if (!targetDevicePath.isEmpty()) {
		_preferredRecoveryCameraPath = targetDevicePath;
		_currentCameraPath = targetDevicePath;
		if (_bottomBar) {
			_bottomBar->setCameraDeviceId(_currentCameraPath);
		}
	}
	if (_cameraManager && _cameraSessionManager) {
		if (_coordinator) _coordinator->setLocalVideoAvailable(true);
		requestCameraSwitch(_currentCameraPath);
		return;
	}
	if (_pushToTalkDirectMute && !_mediaPreparationOverride) {
		_usingRealCamera = true;
		if (_coordinator) {
			_coordinator->setLocalVideoAvailable(true);
			_coordinator->setLocalVideoEnabled(true);
		} else {
			_config.videoEnabled = true;
			if (_bottomBar) _bottomBar->setVideoEnabled(true);
			if (_localTile) _localTile->setVideoActive(true);
			syncShareToolbarMediaState();
			notifyMeetingCameraPreviewSourceChanged();
		}
		return;
	}
	if (!_mediaPreparation) {
		_pendingVideoEnabled = true;
		beginMediaPreparation(false, true);
	}
}


} // namespace MeetingUI
