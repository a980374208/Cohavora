// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/app_theme.h"
#include <QtCore/QCoreApplication>
#include "src/ui/camera_preview_widget.h"

#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtGui/QPainter>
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
	_input.Attach(_source);
	_renderTimer.setInterval(33);
	connect(&_renderTimer, &QTimer::timeout, this, &CameraPreviewWidget::renderLatestFrame);
	setStatus(QCoreApplication::translate("MeetingUI", "Select a camera to preview video"), false);
}

CameraPreviewWidget::~CameraPreviewWidget() {
	stopPreview();
}

QSize CameraPreviewWidget::sizeHint() const {
	return {640, 360};
}

void CameraPreviewWidget::startPreview(
		const QString &deviceId,
		int width,
		int height,
		int fps) {
	if (!_camera || deviceId.isEmpty() || width <= 0 || height <= 0 || fps <= 0) {
		stopPreview();
		setStatus(QCoreApplication::translate("MeetingUI", "No camera or supported resolution available"), true);
		return;
	}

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
	_input.TakeLatest();
	setStatus(QCoreApplication::translate("MeetingUI", "Starting camera preview..."), false);

	if (!_camera->IsRunning()) {
		if (_camera->Start(config)) {
			_firstFrameWait.start();
			_renderTimer.start();
		} else {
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
					guard->_input.TakeLatest();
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
	++_previewGeneration;
	_renderTimer.stop();
	_firstFrameWait.invalidate();
	if (_camera) _camera->Stop();
	_input.TakeLatest();
	_frame = {};
	update();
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
	painter.setRenderHint(QPainter::SmoothPixmapTransform);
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
