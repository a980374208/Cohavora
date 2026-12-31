// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/app_theme.h"
#include <QtCore/QCoreApplication>
#include "src/ui/camera_preview_widget.h"

#include "src/core/session_shutdown_service.h"
#include "src/plugin/video/video_effect_controller.h"
#include "src/plugin/video/video_effect_pipeline.h"
#include "src/ui/effects/video_effects_dialog.h"

#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPaintEvent>
#include <QtWidgets/QApplication>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;
constexpr auto kFirstFrameTimeoutMs = 5000;

CameraPreviewWidget::CameraPreviewWidget(QWidget *parent)
	: QWidget(parent)
	, _source(std::make_shared<livekit::VideoSource>(1280, 720))
	, _camera(livekit::CameraSourceManager::Create(_source)) {
	setMinimumHeight(220);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	_renderTimer.setInterval(33);
	connect(&_renderTimer, &QTimer::timeout, this, &CameraPreviewWidget::renderLatestFrame);
	setStatus(QCoreApplication::translate("MeetingUI", "Select a camera to preview video"), false);
}

CameraPreviewWidget::~CameraPreviewWidget() {
	stopPreviewInternal(false);
}

QSize CameraPreviewWidget::sizeHint() const {
	return {640, 360};
}

void CameraPreviewWidget::setVideoEffectController(
		std::shared_ptr<cohavora::plugin::VideoEffectController> controller) {
	_effectController = std::move(controller);
	_effectPipeline.reset();
	if (!_source) {
		return;
	}
	if (!_effectController) {
		_source->ClearFrameInterceptor();
		return;
	}
	auto interceptor = createDesktopVideoEffectFrameInterceptor(
		_effectController, &_effectPipeline);
	if (interceptor) {
		_source->SetFrameInterceptor(std::move(interceptor));
		syncVideoEffectsBackground();
	} else {
		_source->ClearFrameInterceptor();
	}
}

void CameraPreviewWidget::syncVideoEffectsBackground() {
	if (_effectPipeline && _effectController) {
		syncVideoEffectPipelineBackground(_effectPipeline.get(), _effectController->GetConfig());
	}
}

bool CameraPreviewWidget::isCapturing() const noexcept {
	return _camera && _camera->IsRunning();
}

void CameraPreviewWidget::followMeetingCamera(const std::shared_ptr<livekit::VideoSource> &source) {
	if (_meetingSource.lock() == source && _renderTimer.isActive()) return;
	stopPreview();
	_meetingSource = source;
	_input.Attach(source);
	setStatus(QCoreApplication::translate("MeetingUI", "Starting camera preview..."), false);
	_renderTimer.start();
}

void CameraPreviewWidget::startPreview(
		const QString &deviceId,
		int width,
		int height,
		int fps) {
	if (!_source) {
		_source = std::make_shared<livekit::VideoSource>(1280, 720);
	}
	if (!_camera) {
		_camera = livekit::CameraSourceManager::Create(_source);
	}
	if (!_camera || deviceId.isEmpty() || width <= 0 || height <= 0 || fps <= 0) {
		stopPreview();
		setStatus(QCoreApplication::translate("MeetingUI", "No camera or supported resolution available"), true);
		return;
	}

	_meetingSource.reset();
	if (_effectController && !_effectPipeline) setVideoEffectController(_effectController);
	// A hot switch reuses VideoSource. Retire the previous preview's pending
	// conversions before accepting frames during the new probe.
	_input.Detach();
	_input.Attach(_source);
	livekit::CameraCaptureConfig config;
	config.device_path = deviceId.toStdString();
	config.width = width;
	config.height = height;
	config.fps = fps;
	config.output_format = livekit::VideoBufferType::NV12;
	const auto generation = ++_previewGeneration;
	_previewDeviceId = deviceId;
	_renderTimer.stop();
	_firstFrameWait.invalidate();
	_frame = {};
	setStatus(QCoreApplication::translate("MeetingUI", "Starting camera preview..."), false);

	if (!_camera->IsRunning()) {
		if (_camera->Start(config)) {
			_firstFrameWait.start();
			_renderTimer.start();
		} else {
			stopPreview();
			setStatus(QCoreApplication::translate("MeetingUI", "Unable to open the camera. Another application may be using it."), true);
		}
		return;
	}

	QPointer<CameraPreviewWidget> guard(this);
	_camera->ReconfigureAsync(config, 3000,
		[guard, generation](bool success, const std::string &error) {
			QMetaObject::invokeMethod(qApp, [guard, generation, success, error] {
				if (!guard || guard->_previewGeneration != generation) return;
				if (success) {
					guard->_input.CommitLatestCapture();
					guard->_firstFrameWait.start();
					guard->_renderTimer.start();
				} else {
					guard->stopPreview();
					guard->setStatus(
						QCoreApplication::translate("MeetingUI", "Failed to switch camera preview: %1")
							.arg(QString::fromStdString(error)),
						true);
				}
			}, Qt::QueuedConnection);
		});
}

void CameraPreviewWidget::stopPreview() {
	stopPreviewInternal(true);
}

void CameraPreviewWidget::stopPreviewInternal(bool recreateIdleCapture) {
	++_previewGeneration;
	_renderTimer.stop();
	_firstFrameWait.invalidate();
	_input.Detach();
	_meetingSource.reset();
	_frame = {};

	const bool activeCapture = _camera &&
		(_camera->IsRunning() || _camera->GetSwitchState() != livekit::CameraSwitchState::Idle);
	if (activeCapture) {
		struct RetiringCapture {
			std::shared_ptr<livekit::CameraSourceManager> camera;
			std::shared_ptr<livekit::VideoSource> source;
			std::shared_ptr<cohavora::plugin::VideoEffectPipeline> pipeline;
			void stopNow() {
				if (camera) camera->Stop();
				if (source) source->ClearFrameInterceptor();
				pipeline.reset();
				camera.reset();
				source.reset();
			}
		};
		auto retiring = std::make_shared<RetiringCapture>(RetiringCapture{
			std::move(_camera),
			std::move(_source),
			std::move(_effectPipeline),
		});
		if (recreateIdleCapture) {
			_source = std::make_shared<livekit::VideoSource>(1280, 720);
			_camera = livekit::CameraSourceManager::Create(_source);
		}
		if (!QCoreApplication::instance() ||
			!OpenMeeting::SessionShutdownService::Instance().Submit([retiring] { retiring->stopNow(); })) {
			retiring->stopNow();
		}
	} else {
		// Retire only the private capture binding; the meeting source owns its effects.
		if (_effectPipeline && _source) {
			_source->ClearFrameInterceptor();
			_effectPipeline.reset();
		}
		if (!recreateIdleCapture) {
			_camera.reset();
			_source.reset();
		}
	}
	if (recreateIdleCapture) {
		update();
	}
}

void CameraPreviewWidget::setMirrored(bool mirrored) {
	if (_mirrored == mirrored) return;
	_mirrored = mirrored;
	update();
}

void CameraPreviewWidget::renderLatestFrame() {
	auto frame = _input.TakeLatest();
	auto image = frame ? _renderer.Convert(*frame) : QImage();
	if (image.isNull()) {
		if (_firstFrameWait.isValid() && _firstFrameWait.hasExpired(kFirstFrameTimeoutMs)) {
			stopPreview();
			setStatus(QCoreApplication::translate("MeetingUI", "Camera preview did not receive a frame."), true);
		}
		return;
	}
	const bool firstFrame = _firstFrameWait.isValid();
	_firstFrameWait.invalidate();
	_frame = std::move(image);
	if (!_status.isEmpty()) setStatus(QString(), false);
	update();
	if (firstFrame) emit firstFrameRendered(_previewDeviceId);
}

void CameraPreviewWidget::setStatus(const QString &message, bool error) {
	_status = message;
	_statusIsError = error;
	emit previewStateChanged(message, error);
	update();
}

void CameraPreviewWidget::paintEvent(QPaintEvent *event) {
	Q_UNUSED(event);
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
	QPainterPath clip;
	clip.addRoundedRect(QRectF(rect()), 8.0, 8.0);
	painter.setClipPath(clip);
	painter.fillRect(rect(), Theme::color(Theme::ColorRole::Letterbox));
	if (!_frame.isNull()) {
		const auto target = _frame.size().scaled(size(), Qt::KeepAspectRatio);
		const QRect area((width() - target.width()) / 2,
			(height() - target.height()) / 2, target.width(), target.height());
		if (_mirrored) {
			painter.save();
			painter.translate(area.left() + area.right(), 0);
			painter.scale(-1.0, 1.0);
			painter.drawImage(QRect(area.left(), area.top(), area.width(), area.height()), _frame);
			painter.restore();
		} else {
			painter.drawImage(area, _frame);
		}
	}
	if (!_status.isEmpty()) {
		painter.setPen(_statusIsError ? Theme::color(Theme::ColorRole::Danger) : Theme::color(Theme::ColorRole::Text));
		painter.drawText(rect().adjusted(24, 24, -24, -24),
			Qt::AlignCenter | Qt::TextWordWrap, _status);
	}
}

} // namespace MeetingUI
