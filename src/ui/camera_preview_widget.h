// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/media/camera_source_manager.h"
#include "src/render/local_video_render_input.h"
#include "src/render/qt_cpu_video_renderer.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QTimer>
#include <QtGui/QImage>
#include <QtWidgets/QWidget>

#include <cstdint>
#include <memory>

namespace cohavora::plugin {
class VideoEffectController;
class VideoEffectPipeline;
} // namespace cohavora::plugin

namespace MeetingUI {

class CameraPreviewWidget final : public QWidget {
	Q_OBJECT

public:
	explicit CameraPreviewWidget(QWidget *parent = nullptr);
	~CameraPreviewWidget() override;

	QSize sizeHint() const override;

	void setVideoEffectController(std::shared_ptr<cohavora::plugin::VideoEffectController> controller);
	void syncVideoEffectsBackground();
	[[nodiscard]] std::shared_ptr<livekit::VideoSource> videoSource() const noexcept { return _source; }
	[[nodiscard]] std::shared_ptr<cohavora::plugin::VideoEffectPipeline> videoEffectPipeline() const noexcept {
		return _effectPipeline;
	}
	[[nodiscard]] bool isCapturing() const noexcept;
	void followMeetingCamera(const std::shared_ptr<livekit::VideoSource> &source);

public slots:
	void startPreview(const QString &deviceId, int width, int height, int fps);
	void stopPreview();
	void setMirrored(bool mirrored);

signals:
	void previewStateChanged(const QString &message, bool error);
	void firstFrameRendered(const QString &deviceId);

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	void stopPreviewInternal(bool recreateIdleCapture);
	void renderLatestFrame();
	void setStatus(const QString &message, bool error);

	std::shared_ptr<livekit::VideoSource> _source;
	std::shared_ptr<livekit::CameraSourceManager> _camera;
	std::shared_ptr<cohavora::plugin::VideoEffectController> _effectController;
	std::shared_ptr<cohavora::plugin::VideoEffectPipeline> _effectPipeline;
	livekit::render::LocalVideoRenderInput _input;
	std::weak_ptr<livekit::VideoSource> _meetingSource;
	livekit::render::QtCpuVideoRenderer _renderer;
	QTimer _renderTimer;
	QElapsedTimer _firstFrameWait;
	std::uint64_t _previewGeneration = 0;
	QString _previewDeviceId;
	QImage _frame;
	QString _status;
	bool _statusIsError = false;
	bool _mirrored = false;
};

} // namespace MeetingUI
