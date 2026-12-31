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

std::optional<livekit::CameraResolution> AutomaticCameraMode(
		const std::shared_ptr<const CameraDeviceDiscovery::Devices> &devices, const std::string &path) {
	if (!devices) return std::nullopt;
	// Use the preparation policy, but never fall back to another camera.
	const auto selected = std::find_if(devices->begin(), devices->end(), [&](const auto &device) {
		return device.path == path || (device.path.empty() && device.name == path);
	});
	if (selected == devices->end()) return std::nullopt;
	return livekit::CameraSourceManager::SelectDefaultResolution(
		livekit::CameraSourceManager::GetSupportedResolutions(*selected));
}

livekit::CameraCaptureConfig CameraPreferenceForPath(
		const OpenMeeting::MediaPreferences &prefs, const std::string &path) {
	livekit::CameraCaptureConfig result;
	result.device_path = path;
	result.width = prefs.videoCaptureWidth;
	result.height = prefs.videoCaptureHeight;
	result.fps = result.width && result.height ? prefs.videoCaptureFps : 0;
	return result;
}

bool MatchesCameraPreference(const OpenMeeting::MediaPreferences &prefs,
		const livekit::CameraCaptureConfig &requested) {
	return prefs.cameraDeviceId.toStdString() == requested.device_path &&
		prefs.videoCaptureWidth == requested.width && prefs.videoCaptureHeight == requested.height &&
		(!requested.width || prefs.videoCaptureFps == requested.fps);
}

bool SameCameraMode(const livekit::CameraCaptureConfig &a, const livekit::CameraCaptureConfig &b) {
	return a.device_path == b.device_path && a.width == b.width && a.height == b.height && a.fps == b.fps;
}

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

namespace detail {

// During preparation the queue owns these handles. Qt takes only the devices
// it accepts. A cancelled preparation and a detached live device then follow
// the same FIFO retirement path, after any driver calls already in flight.
struct CaptureResources {
	std::shared_ptr<livekit::MicrophoneCapture> microphone;
	std::shared_ptr<livekit::CameraSourceManager> camera;
	std::shared_ptr<livekit::AudioSource> audioSource;
	std::shared_ptr<livekit::VideoSource> videoSource;

	static void retire(std::shared_ptr<CaptureResources> resources) {
		OpenMeeting::SessionShutdownService::Instance().SubmitCleanup(
			[resources = std::move(resources)] {
				std::exception_ptr failure;
				const auto stop = [&failure](auto &device) {
					if (!device) return;
					try {
						device->Stop();
						device.reset();
					} catch (...) {
						if (!failure) failure = std::current_exception();
					}
				};
				stop(resources->microphone);
				stop(resources->camera);
				// The shutdown service retains failed owners and their output
				// sources. A failure must not prevent stopping the other device.
				if (failure) std::rethrow_exception(failure);
				resources->audioSource.reset();
				resources->videoSource.reset();
			});
	}
};

} // namespace detail

// Only the native worker touches these resources until Qt accepts completion.
// Cancellation is cooperative: an in-flight driver call finishes on its owner
// thread, then queued cleanup releases everything without blocking the window.
struct MeetingRoomWindow::MediaPreparation : detail::CaptureResources {
	std::atomic_bool cancelled{false};
	std::atomic_bool microphoneWanted{false};
	std::atomic_bool cameraWanted{false};
	std::atomic<cohavora::media::PrepAttemptState> micPrepState{
		cohavora::media::PrepAttemptState::NotStarted};
	std::atomic<cohavora::media::PrepAttemptState> camPrepState{
		cohavora::media::PrepAttemptState::NotStarted};
	QString microphoneDeviceId;
	livekit::CameraCaptureConfig cameraPreference;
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
	preparation->microphoneDeviceId = preferences.microphoneDeviceId;
	preparation->cameraPreference = CameraPreferenceForPath(preferences, preferredCameraId.toStdString());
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
							if (!preparation->microphoneWanted.load()) {
								preparation->micPrepState.store(cohavora::media::PrepAttemptState::SkippedByIntent);
							} else if (!preparation->cancelled.load()) {
								preparation->microphone = std::move(microphone);
								preparation->microphone->Start();
							}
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
					if (preparationOverride) {
						preparation->camera = preparationOverride(false, true);
						if (preparation->camera && preparation->camera->IsRunning()) {
							preparation->cameraStartResult = livekit::CameraStartResult::Ready;
							preparation->cameraAvailable = true;
							preparation->cameraPath = QString::fromStdString(preparation->camera->GetActiveDevicePath());
						}
					} else try {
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
							if (!preparation->cameraWanted.load()) {
								preparation->camPrepState.store(cohavora::media::PrepAttemptState::SkippedByIntent);
								return;
							}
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
				if (failure) window->failMediaPreparation();
				else window->finishMediaPreparation();
			});
		});
	if (!accepted) {
		// No worker ran and no native resources exist when admission is rejected.
		_mediaPreparation.reset();
		failMediaPreparation();
	}
}

void MeetingRoomWindow::failMediaPreparation() {
	const bool admission = bool(_pendingAdmission);
	// A follow-up preparation may already have handed one device to the
	// window. Roll back that device too, without leaving an unrelated room.
	if (admission) stopLiveKitSession(false);
	else cancelMediaPreparation();
	const auto message = QCoreApplication::translate("MeetingUI", "Unable to prepare audio and video devices.");
	updateRecoveryStateUi(OpenMeeting::MeetingState::Failed, message);
	if (admission && !_closingForSessionInvalidation &&
		!OpenMeeting::SessionManager::instance().isSessionInvalidating()) {
		showDepartureNotice(
			QCoreApplication::translate("MeetingUI", "Media Preparation Failed"), message, QMessageBox::Critical);
	}
}

void MeetingRoomWindow::finishMediaPreparation() {
	Q_ASSERT(thread() == QThread::currentThread());
	if (!_mediaPreparation || _mediaPreparation->cancelled.load() ||
		!_sessionRunning || _closeRequested || _closingForSessionInvalidation) return;
	const bool requestedMuted = _pendingAudioMuted.value_or(_config.audioMuted);
	// Permissions may have changed while the device worker was running.
	// Leave a refused capture with the preparation for asynchronous disposal.
	const bool cameraDenied = cameraControlActive() && _coordinator &&
		_coordinator->isMeetingReady() && !_coordinator->canPublishCamera();
	const bool requestedVideo = cameraControlActive() && !cameraDenied;
	if (cameraDenied) {
		updatePendingCamera(false);
		if (_mediaIntentGeneration) _mediaIntent.OnPermissionDenied(_mediaIntentGeneration, true);
		if (_cameraManager) retireCameraCaptureAsync();
	}
	auto preparation = std::move(_mediaPreparation);
	const auto preferences = (_cameraSessionManager ? *_cameraSessionManager
		: OpenMeeting::SessionManager::instance()).mediaPreferences();
	const auto preferredCameraId = !_preferredRecoveryCameraPath.isEmpty()
		? _preferredRecoveryCameraPath : preferences.cameraDeviceId;
	const auto micPrepState = preparation->microphoneDeviceId == preferences.microphoneDeviceId
		? preparation->micPrepState.load() : cohavora::media::PrepAttemptState::SkippedByIntent;
	const auto camPrepState = SameCameraMode(preparation->cameraPreference,
			CameraPreferenceForPath(preferences, preferredCameraId.toStdString()))
		? preparation->camPrepState.load() : cohavora::media::PrepAttemptState::SkippedByIntent;
	const bool micAttempted = micPrepState == cohavora::media::PrepAttemptState::Attempted;
	const bool camAttempted = camPrepState == cohavora::media::PrepAttemptState::Attempted;
	// Keep WASAPI's hot-plug listener even when its first device start failed.
	const bool newMicrophone = !requestedMuted && micAttempted && !_wasapiCap && bool(preparation->microphone);
	if (newMicrophone) _wasapiCap = std::move(preparation->microphone);
	if (requestedVideo && camAttempted && !_cameraManager && preparation->camera && preparation->cameraAvailable) {
		adoptPreparedCamera(std::move(preparation->camera), preparation->cameraPath);
	}
	const auto cameraStartResult = preparation->cameraStartResult;
	if (preparation->microphone || preparation->camera) {
		detail::CaptureResources::retire(std::move(preparation));
	}
	if (!_cameraManager) _usingRealCamera = false;
	syncEffectsDialogPreviewSource();
	if (_bottomBar) {
		_bottomBar->setCameraDeviceId(_cameraManager ? _currentCameraPath : preferredCameraId);
	}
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
		preparationError += cameraStartResult == livekit::CameraStartResult::FirstFrameTimeout
			? QCoreApplication::translate("MeetingUI", "The camera did not produce video within 3 seconds. Check the device and enable the camera to retry.")
			: QCoreApplication::translate("MeetingUI", "Unable to start the camera. Check the device and system permissions.");
	}
	if (preparationError != _mediaPreparationError) setMediaPreparationError(preparationError);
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
	const bool keepPublication = !_pendingVideoEnabled && _coordinator &&
		_coordinator->pendingLocalVideoIntent().has_value();
	applyMicrophoneAvailability(_wasapiCap && _wasapiCap->IsRunning());
	_config.audioMuted = audioMuted;
	if (!keepPublication) _config.videoEnabled = videoEnabled;
	QPointer<MeetingRoomWindow> guard(this);
	if (const auto coordinator = _coordinator) {
		ScopedSystemMediaIntentApply scoped(this);
		coordinator->setLocalVideoAvailable(_usingRealCamera);
		if (!guard || !_sessionRunning || _mediaPreparation) return;
		coordinator->setLocalAudioMuted(audioMuted);
		if (!guard || !_sessionRunning || _mediaPreparation) return;
		// Finishing microphone-only work must not supersede a camera
		// publication whose effective state is still off.
		if (!keepPublication) {
			coordinator->setLocalVideoEnabled(videoEnabled && _usingRealCamera);
		}
		if (!guard || !_sessionRunning || _mediaPreparation) return;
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
	if (_wasapiCap) queueMicrophoneMute(_config.audioMuted);
	if (_bottomBar) {
		_bottomBar->setAudioMuted(_config.audioMuted);
		_bottomBar->setVideoEnabled(cameraControlActive());
	}
	syncShareToolbarMediaState();
	notifyMeetingCameraPreviewSourceChanged();
	if (!guard || !_sessionRunning || _mediaPreparation) return;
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

void MeetingRoomWindow::updatePendingMicrophone(bool muted) {
	if (!_mediaPreparation) return;
	_pendingAudioMuted = muted;
	_mediaPreparation->microphoneWanted.store(!muted);
	auto expected = cohavora::media::PrepAttemptState::NotStarted;
	if (muted && _mediaPreparation->micPrepState.compare_exchange_strong(
			expected, cohavora::media::PrepAttemptState::SkippedByIntent) && _mediaIntentGeneration != 0) {
		_mediaIntent.MarkMicPrepState(_mediaIntentGeneration, cohavora::media::PrepAttemptState::SkippedByIntent);
	}
}

void MeetingRoomWindow::updatePendingCamera(bool enabled) {
	if (!_mediaPreparation) return;
	_pendingVideoEnabled = enabled;
	_mediaPreparation->cameraWanted.store(enabled);
	auto expected = cohavora::media::PrepAttemptState::NotStarted;
	if (!enabled && _mediaPreparation->camPrepState.compare_exchange_strong(
			expected, cohavora::media::PrepAttemptState::SkippedByIntent) && _mediaIntentGeneration != 0) {
		_mediaIntent.MarkCamPrepState(_mediaIntentGeneration, cohavora::media::PrepAttemptState::SkippedByIntent);
	}
}

void MeetingRoomWindow::requestLocalMicrophone(bool muted) {
	if (!_sessionRunning || _closeRequested || _closingForSessionInvalidation) return;
	if (muted && _pushToTalkActive) {
		_pushToTalkActive = false;
	}
	if (!muted && _coordinator && !_coordinator->canPublishMicrophone()) {
		updatePendingMicrophone(true);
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
		updatePendingMicrophone(muted);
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

std::optional<bool> MeetingRoomWindow::pendingCameraControl() const {
	if (_mediaPreparation && _pendingVideoEnabled) return _pendingVideoEnabled;
	if (_coordinator && _coordinator->pendingLocalVideoIntent()) return true;
	return {};
}

bool MeetingRoomWindow::cameraControlActive() const {
	return pendingCameraControl().value_or(_config.videoEnabled);
}

void MeetingRoomWindow::bindLocalCameraControls() {
	_bottomBar->toggleVideoRequested() | rpl::on_next([this](bool enabled) {
		requestLocalCamera(enabled);
		LogToConsole(LogCategory::Media, "VIDEO", enabled ? QCoreApplication::translate("MeetingUI", "User requested to enable local video") : QCoreApplication::translate("MeetingUI", "User disabled local video"));
	}, lifetime());
	const auto showCameraFailure = [this](bool permissionDenied) {
		const QPointer<MeetingRoomWindow> guard(this);
		setMediaPreparationError(permissionDenied
			? QCoreApplication::translate("MeetingUI", "You do not have permission to turn on your camera in this meeting.")
			: QCoreApplication::translate("MeetingUI", "Unable to start the camera. Check the device and system permissions."));
		if (guard && !_closeRequested && !_closingForSessionInvalidation && _sessionRunning &&
			_coordinator && _coordinator->isMeetingReady() && !_mediaPreparationError.isEmpty()) {
			updateRecoveryStateUi(_coordinator->state());
		}
	};
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::localVideoPublicationFailed,
		this, [this, showCameraFailure](quint64 generation, quint64 revision) {
			if (!_sessionRunning || _closeRequested || _closingForSessionInvalidation ||
				!_coordinator || !_coordinator->isMeetingReady() ||
				_coordinator->sessionLifecycleSnapshot().session_generation != generation ||
				_cameraPublicationRevision != revision || !_cameraManager ||
				_localVideoSource != _coordinator->localVideoSource()) return;
			// Hand off this manager now. The subsequent effective-state
			// projection can notify preview subscribers and re-enter the UI.
			if (_mediaIntentGeneration) _mediaIntent.SetUserCamDesired(_mediaIntentGeneration, false);
			retireCameraCaptureAsync();
			const QPointer<MeetingRoomWindow> guard(this);
			showCameraFailure(!_coordinator->canPublishCamera());
			if (guard) syncEffectsDialogPreviewSource();
		});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::localVideoEnableChanged,
		this, [this, showCameraFailure](bool enabled) {
			if ((_room || _mediaIntent.snapshot().active_interrupts != 0) &&
				_coordinator->isLocalVideoEnabled() != enabled) return;
			const auto pending = _coordinator->pendingLocalVideoIntent();
			// A synchronous permission veto can precede the first pending
			// projection. A plain disabled projection alone is never a veto.
			if (!enabled && !pending && _cameraManager && _sessionRunning &&
				_coordinator->isMeetingReady() && !_coordinator->canPublishCamera() &&
				_localVideoSource == _coordinator->localVideoSource()) {
				updatePendingCamera(false);
				if (_mediaIntentGeneration) _mediaIntent.OnPermissionDenied(_mediaIntentGeneration, true);
				retireCameraCaptureAsync();
				const QPointer<MeetingRoomWindow> alive(this);
				showCameraFailure(true);
				if (!alive) return;
				syncEffectsDialogPreviewSource();
				if (!alive) return;
			}
			const auto previousRevision = _cameraPublicationRevision;
			_cameraPublicationRevision = (_cameraManager && _usingRealCamera &&
				_localVideoSource == _coordinator->localVideoSource()) ? pending : std::nullopt;
			_config.videoEnabled = enabled;
			const QPointer<MeetingRoomWindow> guard(this);
			_bottomBar->setVideoEnabled(cameraControlActive());
			if (!guard) return;
			_localTile->setVideoActive(enabled && _usingRealCamera);
			updateMediaPreparationFeedback();
			syncShareToolbarMediaState();
			updateVideoLayout();
			if (!guard) return;
			if (!pending && !_applyingSystemMediaIntent && !_mediaPreparation && _mediaIntentGeneration != 0 &&
				_mediaIntent.snapshot().active_interrupts == 0 && _mediaIntent.snapshot().cam_desired != enabled) {
				const auto camPref = _currentCameraPath.isEmpty()
					? std::optional<std::string>{}
					: std::optional<std::string>(_currentCameraPath.toStdString());
				_mediaIntent.SetUserCamDesired(_mediaIntentGeneration, enabled, camPref);
			}
			if (_deferredCameraSelection && _cameraPublicationRevision != _deferredCameraSelection->revision) {
				// First publication can own a live capture before a preview
				// exists. Consume the last edit only on that intent's success.
				auto selection = std::exchange(_deferredCameraSelection, std::nullopt);
				if (enabled && !pending && previousRevision == selection->revision &&
					_sessionRunning && !_closeRequested && !_closingForSessionInvalidation &&
					_coordinator && _coordinator->isMeetingReady() && _coordinator->isLocalVideoEnabled() &&
					_coordinator->canPublishCamera() && _cameraManager && _usingRealCamera &&
					_coordinator->sessionLifecycleSnapshot().session_generation == selection->session &&
					_localVideoSource == _coordinator->localVideoSource() &&
					_localVideoSource == _cameraManager->GetOutputSource() &&
					_cameraSessionManager && !_cameraSessionManager->isSessionInvalidating() &&
					MatchesCameraPreference(_cameraSessionManager->mediaPreferences(), selection->preference)) {
					const auto path = QString::fromStdString(selection->preference.device_path);
					requestCameraSwitch(path, std::move(selection->preference));
					if (!guard) return;
				}
			}
			notifyMeetingCameraPreviewSourceChanged();
		});
}

void MeetingRoomWindow::requestLocalCamera(bool enabled) {
	if (!_sessionRunning || _closeRequested || _closingForSessionInvalidation) return;
	if (enabled && _coordinator && !_coordinator->canPublishCamera()) {
		updatePendingCamera(false);
		if (_cameraManager) retireCameraCaptureAsync();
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
		notifyMeetingCameraPreviewSourceChanged();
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
			if (_bottomBar) _bottomBar->setVideoEnabled(cameraControlActive());
			syncShareToolbarMediaState();
			return;
		}
	}
	setMediaPreparationError({});
	if (!enabled) {
		cancelCameraDiscovery();
		if (_cameraManager) retireCameraCaptureAsync();
	}
	if (_mediaPreparation) {
		updatePendingCamera(enabled);
		updateMediaPreparationFeedback();
		if (!enabled) {
			QPointer<MeetingRoomWindow> guard(this);
			if (const auto coordinator = _coordinator) coordinator->setLocalVideoEnabled(false);
			if (guard) guard->notifyMeetingCameraPreviewSourceChanged();
		}
		return;
	}
	if (enabled && !_cameraManager) {
		_pendingVideoEnabled = true;
		beginMediaPreparation(false, true);
		return;
	}
	updateMediaPreparationFeedback();
	updateRecoveryStateUi(_coordinator ? _coordinator->state() : OpenMeeting::MeetingState::InMeeting, {});
	if (_mediaIntentGeneration != 0) {
		const auto snap = _mediaIntent.snapshot();
		if (snap.cam_mute_revision > snap.applied_cam_mute_revision) {
			_mediaIntent.OnCamMuteApplied(_mediaIntentGeneration, snap.cam_mute_revision);
		}
	}
	// A direct preview subscriber may close the room or start a new request.
	// Commit this request before either the coordinator or the window notifies.
	QPointer<MeetingRoomWindow> guard(this);
	if (const auto coordinator = _coordinator) coordinator->setLocalVideoEnabled(enabled);
	if (guard) guard->syncEffectsDialogPreviewSource();
	if (guard) guard->notifyMeetingCameraPreviewSourceChanged();
}

void MeetingRoomWindow::setMediaPreparationError(const QString &error) {
	if (error.isEmpty() && !_mediaPreparationError.isEmpty() && _recoveryBanner &&
		_recoveryBanner->text() == _mediaPreparationError) {
		_recoveryBanner->hide();
	}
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
			_pendingAudioMuted, pendingCameraControl(), _mediaPreparationError);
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
		detail::CaptureResources::retire(std::move(preparation));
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
	if (_coordinator) {
		ScopedSystemMediaIntentApply scoped(this);
		_coordinator->setLocalAudioAvailable(available);
	}
}

void MeetingRoomWindow::bindMicrophoneCaptureState() {
	const std::weak_ptr<livekit::MicrophoneCapture> capture = _wasapiCap;
	if (!_captureUiCallbacks) {
		_captureUiCallbacks = OpenMeeting::QtCallbackGate<MeetingRoomWindow>::Create(this);
	}
	const auto callbacks = _captureUiCallbacks;
	_wasapiCap->SetCaptureStateCallback([callbacks, capture](bool) {
		callbacks->Post([capture](MeetingRoomWindow *window) {
			if (!window->_sessionRunning || window->_closeRequested || window->_closingForSessionInvalidation) return;
			const auto source = capture.lock();
			if (!source || window->_wasapiCap != source) return;
#ifdef Q_OS_LINUX
            if (window->_microphoneMutePending || window->_microphoneSwitchPending) return;
#endif
			// Several endpoint changes may have completed before Qt dispatches.
			window->applyMicrophoneAvailability(source->IsRunning());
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
	if (_cameraManager) {
		const auto active = _cameraManager->GetActiveConfig();
		_committedCameraSettings = CameraSettingsCommit{
			CameraPreferenceForPath(sessionManager.mediaPreferences(), active.device_path), active };
	}
	applyParticipantNameDisplayPreferences(sessionManager.mediaPreferences());
	connect(&sessionManager, &OpenMeeting::SessionManager::preferencesChanged, this,
		&MeetingRoomWindow::applyParticipantNameDisplayPreferences);
	connect(&sessionManager, &OpenMeeting::SessionManager::preferencesChanged, this,
		[this, cameraId = sessionManager.mediaPreferences().cameraDeviceId]
		(const OpenMeeting::MediaPreferences &preferences) mutable {
			// Do not open a superseded endpoint when the worker is still queued.
			// If the driver has already started, finishMediaPreparation compares
			// the original selection before transferring either device.
			if (_mediaPreparation && _mediaPreparation->microphoneDeviceId != preferences.microphoneDeviceId) {
				_mediaPreparation->microphoneWanted.store(false);
			}
			if (!_cameraManager) {
				if (cameraId != preferences.cameraDeviceId) {
					_preferredRecoveryCameraPath = preferences.cameraDeviceId;
				}
				const auto path = _preferredRecoveryCameraPath.isEmpty()
					? preferences.cameraDeviceId : _preferredRecoveryCameraPath;
				if (_mediaPreparation && !SameCameraMode(_mediaPreparation->cameraPreference,
						CameraPreferenceForPath(preferences, path.toStdString()))) {
					_mediaPreparation->cameraWanted.store(false);
				}
			}
			cameraId = preferences.cameraDeviceId;
		});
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

	renewCameraCompletionOwner();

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

void MeetingRoomWindow::renewCameraCompletionOwner() {
	_cameraCompletionOwner = std::make_unique<CameraSwitchCompletionOwner>(
		this, [window = QPointer<MeetingRoomWindow>(this)](
				const CameraSwitchCompletionOwner::Ticket &ticket,
				const QString &devicePath, bool success, const std::string &error) {
			if (window) window->handleCameraSwitchResult(ticket, devicePath, success, error);
		});
}

void MeetingRoomWindow::adoptPreparedCamera(
		std::shared_ptr<livekit::CameraSourceManager> camera, const QString &path) {
	Q_ASSERT(camera && !_cameraManager);
	// invalidate() permanently closes the previous manager's ticket issuer.
	// Session preference and logout subscriptions remain window-scoped.
	renewCameraCompletionOwner();
	_cameraPublicationRevision.reset();
	_deferredCameraSelection.reset();
	_cameraManager = std::move(camera);
	if (_cameraSessionManager) {
		_committedCameraSettings = CameraSettingsCommit{
			CameraPreferenceForPath(_cameraSessionManager->mediaPreferences(), path.toStdString()),
			_cameraManager->GetActiveConfig() };
	}
	_usingRealCamera = true;
	_currentCameraPath = path;
	if (_hotplugCameraDiscoveryToken) handleCameraDevicesChanged();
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
	// A sender handoff does not stop the already attached preview. Keep
	// first enable and a genuinely detached camera on their original paths.
	if (_cameraManager && _coordinator && _coordinator->state() == OpenMeeting::MeetingState::InMeeting &&
		(_config.videoEnabled || (_lastNotifiedCameraPreviewSourcePtr == _localVideoSource.get() &&
			_coordinator->pendingLocalVideoIntent() && _localVideoSource == _coordinator->localVideoSource()))) {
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
	if (devicePath.isEmpty()) return;
	const bool automatic = width == 0 && height == 0 && fps >= 0;
	if (!automatic && (width <= 0 || height <= 0 || fps <= 0)) return;
	livekit::CameraCaptureConfig config;
	config.device_path = devicePath.toStdString();
	config.width = width;
	config.height = height;
	config.fps = automatic ? 0 : fps;
	if (!meetingCameraPreviewSource()) {
		if (_cameraManager && _usingRealCamera && _sessionRunning && !_closeRequested &&
			!_closingForSessionInvalidation && _coordinator && _coordinator->isMeetingReady() &&
			_coordinator->canPublishCamera() && _localVideoSource &&
			_localVideoSource == _cameraManager->GetOutputSource() &&
			_localVideoSource == _coordinator->localVideoSource()) {
			if (const auto pending = _coordinator->pendingLocalVideoIntent()) {
				_deferredCameraSelection = DeferredCameraSelection{
					_coordinator->sessionLifecycleSnapshot().session_generation, *pending, std::move(config) };
			}
		}
		return;
	}
	requestCameraSwitch(devicePath, std::move(config));
}

void MeetingRoomWindow::requestCameraSwitch(const QString &devicePath,
		std::optional<livekit::CameraCaptureConfig> settingsConfig) {
	Q_ASSERT(thread() == QThread::currentThread());
	if (!_cameraCompletionOwner || !_cameraSessionManager || _closeRequested || _closingForSessionInvalidation) return;
	_deferredCameraSelection.reset();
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

	_preferredRecoveryCameraPath = devicePath;
	if (_mediaIntentGeneration != 0) {
		_mediaIntent.SetUserCamDesired(
			_mediaIntentGeneration,
			_mediaIntent.snapshot().cam_desired,
			devicePath.toStdString());
	}
	// Hotplug compares against the committed path until the first frame wins.
	if (_bottomBar) _bottomBar->setCameraDeviceId(devicePath);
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
	_settingsCameraDiscovery.reset();
	_settingsCameraSwitch = settingsConfig;
	_pendingCameraSwitch = ticket;
	auto callback = _cameraCompletionOwner->makeCallback(ticket);
	const auto logEffect = _cameraLogEffect;
	QPointer<MeetingRoomWindow> guard(this);
	// A successful switch can reuse both manager and VideoSource. Advance
	// the intent before dispatch so an older publication cannot retire it.
	if (_coordinator && _cameraPublicationRevision &&
		_coordinator->pendingLocalVideoIntent() == _cameraPublicationRevision) {
		_coordinator->setLocalVideoEnabled(true);
		if (!guard || !ticket.isCurrent()) return;
	}
	if (logEffect) {
		logEffect(false, "CAMERA_SWITCH",
			QStringLiteral("camera_switch_requested device=%1")
				.arg(devicePath.isEmpty() ? QStringLiteral("default") : QStringLiteral("selected")));
	}
	if (!guard) return;
	if (!ticket.isCurrent()) {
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
	// The manager delivers the result asynchronously, but its probe Init,
	// Start and exclusive-device Stop can all block the caller. Serialize
	// these calls with preparation and retirement, never with the UI thread.
	const auto dispatch = [ticket, callback, settingsConfig, path = devicePath.toStdString()](
			const std::shared_ptr<livekit::CameraSourceManager> &manager,
			std::shared_ptr<const CameraDeviceDiscovery::Devices> devices = {}) {
		const bool accepted = OpenMeeting::SessionShutdownService::Instance().Submit(
			[manager, ticket, callback, settingsConfig, path, devices = std::move(devices)] {
				if (!ticket.isCurrent()) return;
				try {
					if (settingsConfig) {
						auto target = manager->GetActiveConfig();
						if (!settingsConfig->width) {
							const auto mode = AutomaticCameraMode(devices, path);
							if (!mode) {
								// A superseded probe may still be waiting for a first
								// frame. Cancel it before reporting the retained mode.
								if (ticket.isCurrent() && manager->GetSwitchState() == livekit::CameraSwitchState::Probing) {
									manager->ReconfigureAsync(target, 3000, [callback](bool, const std::string &) {
										callback(false, "Camera mode unavailable");
									});
								} else {
									callback(false, "Camera mode unavailable");
								}
								return;
							}
							target.width = mode->width;
							target.height = mode->height;
							target.fps = mode->max_fps > 0 ? (std::min)(30, mode->max_fps) : 30;
						} else {
							target.width = settingsConfig->width;
							target.height = settingsConfig->height;
							target.fps = settingsConfig->fps;
						}
						target.device_path = path;
						if (ticket.isCurrent()) manager->ReconfigureAsync(target, 3000, callback);
					} else {
						manager->SwitchDeviceAsync(path, 3000, callback);
					}
				} catch (...) {
					callback(false, "Camera switch failed");
				}
			});
		if (!accepted) callback(false, "Camera switch unavailable");
	};
	if (!settingsConfig || settingsConfig->width) {
		dispatch(_cameraManager);
		return;
	}
	if (!_captureUiCallbacks) {
		_captureUiCallbacks = OpenMeeting::QtCallbackGate<MeetingRoomWindow>::Create(this);
	}
	_settingsCameraDiscovery = effectiveCameraDiscovery().request(
		[gate = _captureUiCallbacks, ticket, dispatch, callback](const CameraDeviceDiscovery::Result &result) {
			const auto devices = result.succeeded && !result.cancelled ? result.devices : nullptr;
			gate->Post([ticket, dispatch, callback, devices](MeetingRoomWindow *window) {
				if (!ticket.isCurrent()) return;
				window->_settingsCameraDiscovery.reset();
				if (!window->meetingCameraPreviewSource() || window->_closeRequested ||
					window->_closingForSessionInvalidation || !window->_cameraSessionManager ||
					window->_cameraSessionManager->isSessionInvalidating() ||
					(window->_coordinator->isMeetingReady() && !window->_coordinator->canPublishCamera())) {
					callback(false, "Camera switch unavailable");
					return;
				}
				dispatch(window->_cameraManager, devices);
			});
		});
}

void MeetingRoomWindow::handleCameraSwitchResult(
		const CameraSwitchCompletionOwner::Ticket &ticket,
		const QString &devicePath,
		bool success,
		const std::string &error) {
	Q_ASSERT(thread() == QThread::currentThread());
	if (!ticket.isCurrent() || !_cameraManager || !_cameraSessionManager ||
		_closeRequested || _closingForSessionInvalidation) {
		return;
	}
	if (_cameraSessionManager->isSessionInvalidating()) {
		invalidateCameraCompletion();
		return;
	}

	_pendingCameraSwitch = {};
	_settingsCameraDiscovery.reset();
	if (_hotplugCameraDiscoveryToken) handleCameraDevicesChanged();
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
		auto preference = settingsConfig ? *settingsConfig : CameraPreferenceForPath(
			_cameraSessionManager->mediaPreferences(), _currentCameraPath.toStdString());
		preference.device_path = _currentCameraPath.toStdString();
		_committedCameraSettings = CameraSettingsCommit{ std::move(preference), _cameraManager->GetActiveConfig() };
		_preferredRecoveryCameraPath = _currentCameraPath;
		if (_bottomBar) _bottomBar->setCameraDeviceId(_currentCameraPath);
		if (_coordinator) {
			ScopedSystemMediaIntentApply scoped(this);
			_coordinator->localCameraReconfigured(_cameraManager->GetOutputSource());
			if (!guard || !ticket.isCurrent()) return;
			_coordinator->setLocalVideoAvailable(true);
			if (!guard || !ticket.isCurrent()) return;
		}
		if (_localTile) {
			_localTile->setVideoActive(_config.videoEnabled && _usingRealCamera);
		}
		if (!_currentCameraPath.isEmpty()) {
			auto preferences = _cameraSessionManager->mediaPreferences();
			if (preferences.cameraDeviceId != _currentCameraPath &&
				(!settingsConfig || MatchesCameraPreference(preferences, *settingsConfig))) {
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
	_preferredRecoveryCameraPath = activePath;
	if (_mediaIntentGeneration && !activePath.isEmpty() && activePath != devicePath &&
		_mediaIntent.snapshot().selected_camera_id == devicePath.toStdString()) {
		_mediaIntent.SetUserCamDesired(_mediaIntentGeneration,
			_mediaIntent.snapshot().cam_desired, activePath.toStdString());
	}
	if (_bottomBar) _bottomBar->setCameraDeviceId(_currentCameraPath);
	const auto errorText = QString::fromStdString(error);
	finishDeviceSwitchTelemetry(
		_cameraSwitchTelemetry, _cameraSwitchTelemetry.serial,
		errorText.contains(QStringLiteral("timeout"), Qt::CaseInsensitive)
			? livekit::telemetry::OperationOutcome::Timeout
			: livekit::telemetry::OperationOutcome::Failure);
	if (_cameraManager && !activePath.isEmpty()) {
		// An earlier probe may have delivered its first frame while this
		// request was enumerating. Its stale callback cannot commit the UI,
		// but its capture is now active even if the device path is unchanged.
		const auto active = _cameraManager->GetActiveConfig();
		if (!_committedCameraSettings || !SameCameraMode(_committedCameraSettings->active, active)) {
			_committedCameraSettings = CameraSettingsCommit{ active, active };
			if (_coordinator) {
				ScopedSystemMediaIntentApply scoped(this);
				_coordinator->localCameraReconfigured(_cameraManager->GetOutputSource());
				if (!guard || !ticket.isCurrent() || !_cameraSessionManager ||
					_cameraSessionManager->isSessionInvalidating()) return;
			}
		}
		auto prefs = _cameraSessionManager->mediaPreferences();
		if (settingsConfig && MatchesCameraPreference(prefs, *settingsConfig)) {
			const auto &retained = _committedCameraSettings->preference;
			prefs.cameraDeviceId = activePath;
			prefs.videoCaptureWidth = retained.width;
			prefs.videoCaptureHeight = retained.height;
			prefs.videoCaptureFps = retained.fps;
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
	_cameraPublicationRevision.reset();
	_deferredCameraSelection.reset();
	_settingsCameraDiscovery.reset();
	_committedCameraSettings.reset();
	_settingsCameraSwitch.reset();
	_pendingCameraSwitch = {};
	if (_cameraCompletionOwner) {
		_cameraCompletionOwner->invalidate();
	}
	finishDeviceSwitchTelemetry(
		_cameraSwitchTelemetry, _cameraSwitchTelemetry.serial,
		livekit::telemetry::OperationOutcome::Cancelled);
}

void MeetingRoomWindow::retireLocalCapture() {
	Q_ASSERT(thread() == QThread::currentThread());
	cancelCameraDiscovery();
	invalidateCameraCompletion();
	_pendingMicrophoneDeviceGeneration = 0;
	_microphoneAvailable = false;
	_usingRealCamera = false;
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
	if (!_wasapiCap && !_cameraManager && !_localAudioSource && !_localVideoSource) return;
	auto resources = std::make_shared<detail::CaptureResources>();
	resources->microphone = std::move(_wasapiCap);
	resources->camera = std::move(_cameraManager);
	resources->audioSource = std::move(_localAudioSource);
	resources->videoSource = std::move(_localVideoSource);
	if (const auto &microphone = resources->microphone) {
#ifdef Q_OS_WIN
		microphone->SetMute(true);
#endif
		microphone->SetCaptureStateCallback({});
		microphone->SetDeviceFrameCallback({});
		auto &manager = livekit::WebRTCManager::Instance();
		const auto processor = microphone->apm_processor();
		if (processor && manager.apm_processor() == processor) manager.SetApmProcessor(nullptr);
	}
	// Leaving can synchronously project more coordinator state. Clear the
	// preview first so those projections cannot call a subscriber that deletes
	// the room while stopLiveKitSession or closeEvent is still on the stack.
	const bool hadPreview = std::exchange(_lastNotifiedCameraPreviewSourcePtr, nullptr) != nullptr;
	detail::CaptureResources::retire(std::move(resources));
	if (hadPreview) {
		QMetaObject::invokeMethod(this, [this] {
			if (_sessionRunning || _mediaIntentGeneration != 0 || _cameraManager ||
				_localVideoSource || _lastNotifiedCameraPreviewSourcePtr) return;
			emit meetingCameraPreviewSourceChanged();
		}, Qt::QueuedConnection);
	}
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
	cancelCameraDiscovery();
	invalidateCameraCompletion();
	_usingRealCamera = false;
	if (_cameraManager) {
		auto resources = std::make_shared<detail::CaptureResources>();
		resources->camera = std::move(_cameraManager);
		resources->videoSource = _localVideoSource;
		detail::CaptureResources::retire(std::move(resources));
	}
	// The caller notifies after committing its pending and effective state.
}

void MeetingRoomWindow::cancelCameraDiscovery() {
	if (_hotplugCallbacks) _hotplugCallbacks->Revoke();
	_hotplugCallbacks.reset();
	_hotplugCameraDiscoveryToken.reset();
}

void MeetingRoomWindow::handleCameraDevicesChanged() {
	effectiveCameraDiscovery().invalidate();
	if (!_sessionRunning || _closeRequested || _closingForSessionInvalidation) {
		return;
	}
	if (_mediaIntentGeneration == 0) {
		beginMediaIntentSession();
	}
	cancelCameraDiscovery();
	_hotplugCallbacks = OpenMeeting::QtCallbackGate<MeetingRoomWindow>::Create(this);
	const auto gate = _hotplugCallbacks;
	const auto gen = _mediaIntentGeneration;
	_hotplugCameraDiscoveryToken = effectiveCameraDiscovery().request(
		[gate, gen](const CameraDeviceDiscovery::Result &result) {
			const auto devices = result.succeeded ? result.devices : nullptr;
			gate->Post([gen, devices](MeetingRoomWindow *window) {
				// A snapshot taken during handoff can refer to either camera.
				// Leave the subscription pending so the commit requests a fresh
				// scan, even if this delivery beats the driver completion.
				if (window->_pendingCameraSwitch.isCurrent() ||
					(!window->_cameraManager && window->_mediaPreparation &&
					 window->_pendingVideoEnabled.value_or(window->_config.videoEnabled))) return;
				window->cancelCameraDiscovery();
				if (devices) window->applyCameraDevicesHotplugSnapshot(gen, *devices);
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
		updatePendingCamera(false);
		retireCameraCaptureAsync();
		_currentCameraPath.clear();
		if (_bottomBar) _bottomBar->setCameraDeviceId(QString());
		const QPointer<MeetingRoomWindow> guard(this);
		if (const auto coordinator = _coordinator) {
			coordinator->setLocalVideoAvailable(false);
			if (!guard || !_sessionRunning || _mediaIntent.snapshot().cam_mute_revision != tr.snapshot.cam_mute_revision) return;
			coordinator->setLocalVideoEnabled(false);
		} else {
			_config.videoEnabled = false;
			if (_bottomBar) _bottomBar->setVideoEnabled(false);
			if (_localTile) _localTile->setVideoActive(false);
			syncShareToolbarMediaState();
			notifyMeetingCameraPreviewSourceChanged();
		}
		if (!guard || !_sessionRunning || _mediaIntent.snapshot().cam_mute_revision != tr.snapshot.cam_mute_revision) return;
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
	if (_mediaPreparation) {
		updatePendingCamera(true);
		updateMediaPreparationFeedback();
		return;
	}
	_pendingVideoEnabled = true;
	beginMediaPreparation(false, true);
}


} // namespace MeetingUI
