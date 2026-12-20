// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/video_tile_widget.h"
#include "src/ui/detail/meeting_room_helpers.h"
#include "src/ui/meeting_log_console.h"
#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"
#include "src/core/video_layout_geometry.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QJsonArray>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtWidgets/QApplication>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QStyle>
#include <QtWidgets/QToolTip>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <atomic>
#include <cmath>

namespace MeetingUI {
using ColorRole = AppTheme::ColorRole;
using detail::themeColor;

namespace {

class VideoVolumePopupWidget final : public QWidget {
public:
	explicit VideoVolumePopupWidget(QWidget *parent = nullptr)
		: QWidget(parent) {
		Style::setSurfaceRole(*this, Style::SurfaceRole::Popup);
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, true);
		const auto gp = Style::resolveGlassPalette();
		Style::Primitives::drawGlassSurface(
			p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 9.0,
			gp.popup, gp.border, gp.highlightInner);
	}
};

} // namespace

// ----------------------------------------------------
// VideoTileWidget implementation
// ----------------------------------------------------

VideoTileWidget::VideoTileWidget(const QString &displayName, bool isLocal, QWidget *parent, bool isScreenShare)
	: Ui::RpWidget(parent)
	, _displayName(displayName)
	, _isLocal(isLocal) {
	_isScreenShare = isScreenShare;
	setMouseTracking(true);
	setToolTip(QStringLiteral("<qt>%1</qt>").arg(_displayName.toHtmlEscaped()));
	setAttribute(Qt::WA_OpaquePaintEvent, false);

	AppTheme::observeChanges(*this, [this] {
		if (_visualizer) _visualizer->setBarColor(themeColor(ColorRole::Success));
		invalidatePresentation();
	});
}

void VideoTileWidget::ensureVisualizer() {
	if (_visualizer) return;
	_visualizer = new AudioVisualizerWidget(this, 7);
	_visualizer->setBarColor(themeColor(ColorRole::Success));
	_visualizer->hide();
	const int w = width();
	const int h = height();
	const auto tag = bottomNameTag(rect());
	const int visualizerWidth = tag.compact ? std::min(60, std::max(0, w - 12)) : 90;
	const int visualizerHeight = tag.compact ? 14 : 24;
	const int visualizerY = tag.compact && !tag.rect.isEmpty()
		? std::max(0, tag.rect.y() - visualizerHeight - 3) : h - 36;
	_visualizer->setGeometry((w - visualizerWidth) / 2, visualizerY, visualizerWidth, visualizerHeight);
}

void VideoTileWidget::setupVolumeControls() {
	if (_pinBtn) return;
	_pinBtn = new QPushButton(QStringLiteral("…"), this);
	_pinBtn->setFixedSize(28, 28);
	_pinBtn->setToolTip(tr("More actions"));
	Style::setControlRole(*_pinBtn, _isPinned ? Style::ControlRole::Primary : Style::ControlRole::IconButton);
	Style::setSizeVariant(*_pinBtn, Style::SizeVariant::Compact);
	_pinBtn->setGeometry(pinButtonRect());
	_pinBtn->hide();

	connect(_pinBtn, &QPushButton::clicked, [this] {
		emit moreRequested();
	});

	if (_isLocal || _isScreenShare) return;

	_volBtn = new QPushButton(_isLocallyMuted ? QString::fromUtf8("🔇") : QString::fromUtf8("🔊"), this);
	_volBtn->setFixedSize(28, 28);
	_volBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Adjust this participant's volume"));
	Style::setControlRole(*_volBtn, Style::ControlRole::IconButton);
	Style::setSizeVariant(*_volBtn, Style::SizeVariant::Compact);
	_volBtn->move(width() - 70, 10);
	_volBtn->hide();

	connect(_volBtn, &QPushButton::clicked, [this] {
		ensureVolumePopup();
		if (!_volPopup) return;
		if (_volPopup->isVisible()) {
			_volPopup->hide();
		} else {
			_volPopup->move(std::max(0, width() - _volPopup->width() - 10), 42);
			_volPopup->show();
			_volPopup->raise();
		}
	});
}

void VideoTileWidget::ensureVolumePopup() {
	if (_volPopup || _isLocal || _isScreenShare) return;

	_volPopup = new VideoVolumePopupWidget(this);
	auto *volumeLayout = new QHBoxLayout(_volPopup);
	volumeLayout->setContentsMargins(8, 8, 8, 8);
	volumeLayout->setSpacing(6);
	_volPopup->hide();

	_muteRemoteBtn = new QPushButton(_isLocallyMuted ? QString::fromUtf8("🔇") : QString::fromUtf8("🔊"), _volPopup);
	_muteRemoteBtn->setFixedSize(26, 26);
	volumeLayout->addWidget(_muteRemoteBtn);
	Style::setControlRole(*_muteRemoteBtn, Style::ControlRole::IconButton);
	Style::setSizeVariant(*_muteRemoteBtn, Style::SizeVariant::Compact);
	Style::setSemanticState(*_muteRemoteBtn,
		_isLocallyMuted ? Style::SemanticState::Danger : Style::SemanticState::Normal);

	_volSlider = new QSlider(Qt::Horizontal, _volPopup);
	_volSlider->setRange(0, 200);
	const int initialVolume = std::clamp(static_cast<int>(_remoteVolume * 100.0f + 0.5f), 0, 200);
	_volSlider->setValue(initialVolume);
	_volSlider->setMinimumWidth(100);
	Style::setSizeVariant(*_volSlider, Style::SizeVariant::Compact);
	volumeLayout->addWidget(_volSlider, 1);

	_volLabel = new QLabel(QString("%1%").arg(initialVolume), _volPopup);
	Style::setTypographyRole(*_volLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_volLabel, Style::SemanticState::Muted);
	volumeLayout->addWidget(_volLabel);
	_volPopup->adjustSize();
	_volPopup->move(std::max(0, width() - _volPopup->width() - 10), 42);

	connect(_muteRemoteBtn, &QPushButton::clicked, [this] {
		_isLocallyMuted = !_isLocallyMuted;
		_muteRemoteBtn->setText(_isLocallyMuted ? QString::fromUtf8("🔇") : QString::fromUtf8("🔊"));
		Style::setSemanticState(*_muteRemoteBtn,
			_isLocallyMuted ? Style::SemanticState::Danger : Style::SemanticState::Normal);
		if (_volBtn) _volBtn->setText(_isLocallyMuted ? QString::fromUtf8("🔇") : QString::fromUtf8("🔊"));
		remoteLocalMuteToggled(_isLocallyMuted);
	});

	connect(_volSlider, &QSlider::valueChanged, [this](int value) {
		_remoteVolume = static_cast<float>(value) / 100.0f;
		_volLabel->setText(QString("%1%").arg(value));
		if (_isLocallyMuted && value > 0) {
			_isLocallyMuted = false;
			_muteRemoteBtn->setText(QString::fromUtf8("🔊"));
			Style::setSemanticState(*_muteRemoteBtn, Style::SemanticState::Normal);
			if (_volBtn) _volBtn->setText(QString::fromUtf8("🔊"));
			remoteLocalMuteToggled(false);
		}
		remoteVolumeChanged(_remoteVolume);
	});
}

void VideoTileWidget::enterEventHook(QEnterEvent *e) {
	if (!_useHardwareCanvas) {
		setupVolumeControls();
		if (_pinBtn) _pinBtn->show();
		if (_volBtn) _volBtn->show();
	}
	Ui::RpWidget::enterEventHook(e);
	invalidatePresentation();
}

void VideoTileWidget::leaveEventHook(QEvent *e) {
	if (_pinBtn) _pinBtn->hide();
	if (_volBtn && (!_volPopup || !_volPopup->isVisible())) {
		_volBtn->hide();
	}
	Ui::RpWidget::leaveEventHook(e);
	invalidatePresentation();
}

void VideoTileWidget::resizeEvent(QResizeEvent *e) {
	Ui::RpWidget::resizeEvent(e);
	const int w = width();
	const int h = height();

	if (_pinBtn) {
		_pinBtn->setGeometry(pinButtonRect());
	}
	if (_volBtn) {
		_volBtn->move(w - 70, 10);
	}
	if (_volPopup) {
		_volPopup->move(std::max(0, w - _volPopup->width() - 10), 42);
	}
	if (_visualizer) {
		const auto tag = bottomNameTag(rect());
		const int visualizerWidth = tag.compact ? std::min(60, std::max(0, w - 12)) : 90;
		const int visualizerHeight = tag.compact ? 14 : 24;
		const int visualizerY = tag.compact && !tag.rect.isEmpty()
			? std::max(0, tag.rect.y() - visualizerHeight - 3) : h - 36;
		_visualizer->setGeometry((w - visualizerWidth) / 2, visualizerY, visualizerWidth, visualizerHeight);
		_visualizer->raise();
	}
}

void VideoTileWidget::setDisplayName(const QString &name) {
	if (_displayName == name) return;
	if (QToolTip::text() == toolTip()) QToolTip::hideText();
	_displayName = name;
	setToolTip(QStringLiteral("<qt>%1</qt>").arg(_displayName.toHtmlEscaped()));
	invalidatePresentation();
}

void VideoTileWidget::setNameDisplayMode(OpenMeeting::ParticipantNameDisplayMode mode) {
	if (_nameDisplayMode == mode) return;
	_nameDisplayMode = mode;
	invalidatePresentation();
}

void VideoTileWidget::resetForReuse(const QString &displayName, float remoteVolume, bool locallyMuted) {
	if (QToolTip::text() == toolTip()) QToolTip::hideText();
	_displayName = displayName;
	setToolTip(QStringLiteral("<qt>%1</qt>").arg(_displayName.toHtmlEscaped()));
	_identity.clear();
	_renderKey.clear();
	_layoutClip.reset();
	clearMask();
	setFrame({});
	_isVideoActive = false;
	_isAudioMuted = false;
	_isVideoStreamPaused = false;
	_videoSubscriptionError = livekit::TrackPublication::SubscriptionError::None;
	_handRaised = false;
	_shareInk.clear();
	_detachedShareInk = {};
	_detachedShareInkRect = {};
	_connectionQuality = livekit::ConnectionQuality::Unknown;
	_isSpeaking = false;
	_audioLevel = 0.0f;
	_speakerGlowAnim.stop();
	_speakerGlowProgress = 0.0;
	_firstFrameAnim.stop();
	_firstFrameAlpha = 1.0;
	_hasReceivedFirstFrame = false;
	_isPip = false;
	_remoteInputEnabled = false;
	_hasLoggedFirstPaint = false;
	_remoteVolume = remoteVolume;
	_isLocallyMuted = locallyMuted;
	if (_isPinned) {
		_isPinned = false;
		if (_pinBtn) {
			Style::setControlRole(*_pinBtn, Style::ControlRole::IconButton);
		}
	}
	if (_pinBtn) _pinBtn->hide();
	if (_volBtn) {
		_volBtn->setText(_isLocallyMuted ? QString::fromUtf8("🔇") : QString::fromUtf8("🔊"));
		_volBtn->hide();
	}
	if (_volPopup) {
		_volPopup->hide();
		if (_muteRemoteBtn) {
			_muteRemoteBtn->setText(_isLocallyMuted ? QString::fromUtf8("🔇") : QString::fromUtf8("🔊"));
			Style::setSemanticState(*_muteRemoteBtn,
				_isLocallyMuted ? Style::SemanticState::Danger : Style::SemanticState::Normal);
		}
		if (_volSlider) {
			QSignalBlocker blocker(_volSlider);
			const int vol = std::clamp(static_cast<int>(_remoteVolume * 100.0f + 0.5f), 0, 200);
			_volSlider->setValue(vol);
			if (_volLabel) _volLabel->setText(QString("%1%").arg(vol));
		}
	}
	if (_visualizer) {
		_visualizer->setActive(false);
		_visualizer->hide();
	}
	_hardwareDecoration = {};
	_scaledPaintFrame = {};
	_scaledPaintCacheKey = 0;
	_scaledPaintTargetSize = {};
	_decorationDirty = true;
	_externalSurfaceActive = false;
	_externalSurfaceVisible = false;
	_externalSurfaceMinimized = false;
	_externalLogicalSize = {};
	updateRenderExpectation();
}

bool VideoTileWidget::nameVisible(bool hovered) const {
	switch (_nameDisplayMode) {
	case OpenMeeting::ParticipantNameDisplayMode::Always:
		return true;
	case OpenMeeting::ParticipantNameDisplayMode::OnHover:
		return hovered;
	default: {
		// The threshold follows the tile's logical size, independent of display DPI.
		const QSize logical = (_externalSurfaceActive && !_externalLogicalSize.isEmpty())
			? _externalLogicalSize : size();
		return hovered || qint64(logical.width()) * logical.height() > 250000;
	}
	}
}

void VideoTileWidget::setVideoActive(bool active) {
	if (_isVideoActive == active) return;
	_isVideoActive = active;
	_firstFrameAnim.stop();
	_hasReceivedFirstFrame = false;
	_firstFrameAlpha = active ? 0.0 : 1.0;
	livekit::render::RenderFrameMetadata::Ptr retired;
	if (!active) {
		{
			std::lock_guard<std::mutex> lock(_frameMutex);
			_currentFrame = QImage();
			retired = std::exchange(_currentRenderFrame, {});
		}
		_scaledPaintFrame = {};
		_scaledPaintCacheKey = 0;
		_scaledPaintTargetSize = {};
		if (retired) {
			retired->SetRenderExpected(
				false, livekit::render::RenderExpectationReason::BindingEnded);
		}
	}
	updateRenderExpectation();
	invalidatePresentation();
}

void VideoTileWidget::setAudioMuted(bool muted) {
	if (_isAudioMuted == muted) return;
	_isAudioMuted = muted;
	if (muted) {
		_isSpeaking = false;
		_audioLevel = 0.0f;
		_speakerGlowAnim.stop();
		_speakerGlowProgress = 0.0;
		if (_visualizer) {
			_visualizer->setActive(false);
			_visualizer->hide();
		}
	}
	invalidatePresentation();
}

void VideoTileWidget::setHandRaised(bool raised) {
	if (_handRaised == raised) return;
	_handRaised = raised;
	invalidatePresentation();
}

void VideoTileWidget::setConnectionQuality(livekit::ConnectionQuality quality) {
	if (_connectionQuality == quality) return;
	_connectionQuality = quality;
	invalidatePresentation();
}

void VideoTileWidget::setVideoStreamPaused(bool paused) {
	if (_isVideoStreamPaused == paused) return;
	_isVideoStreamPaused = paused;
	updateRenderExpectation();
	invalidatePresentation();
}

void VideoTileWidget::setVideoSubscriptionError(
		livekit::TrackPublication::SubscriptionError error) {
	if (_videoSubscriptionError == error) return;
	_videoSubscriptionError = error;
	if (error != livekit::TrackPublication::SubscriptionError::None) setFrame({});
	updateRenderExpectation();
	invalidatePresentation();
}

VideoTileWidget::~VideoTileWidget() {
	livekit::render::RenderFrameMetadata::Ptr retired;
	{
		std::lock_guard<std::mutex> lock(_frameMutex);
		retired = std::exchange(_currentRenderFrame, {});
	}
	if (retired) {
		retired->SetRenderExpected(
			false, livekit::render::RenderExpectationReason::BindingEnded);
	}
}

void VideoTileWidget::setSpeaking(bool speaking, float level) {
	if (_isSpeaking == speaking && _audioLevel == level) return;
	const bool speakingChanged = (_isSpeaking != speaking);
	_isSpeaking = speaking;
	_audioLevel = level;
	if (speakingChanged) {
		const double target = (_isSpeaking && !_isAudioMuted) ? 1.0 : 0.0;
		if (AppTheme::animationsEnabled() && isVisible()) {
			_speakerGlowAnim.start([this, target] {
				_speakerGlowProgress = _speakerGlowAnim.value(target);
				markPresentationDirty();
			}, _speakerGlowProgress, target, 140, anim::easeOutCubic);
		} else {
			_speakerGlowAnim.stop();
			_speakerGlowProgress = target;
		}
	}
	if (speaking && !_useHardwareCanvas) {
		ensureVisualizer();
	}
	if (_visualizer) {
		const bool showVisualizer = speaking && !_useHardwareCanvas;
		_visualizer->setActive(showVisualizer);
		if (showVisualizer) {
			_visualizer->setAudioLevel(level);
			_visualizer->show();
			_visualizer->raise();
		} else {
			_visualizer->hide();
		}
	}
	markPresentationDirty();
}

void VideoTileWidget::invalidatePresentation() {
	_hardwareDecoration = {};
	_decorationDirty = true;
	if (!_useHardwareCanvas) update();
	emit presentationChanged();
}

void VideoTileWidget::markPresentationDirty() {
	_decorationDirty = true;
	if (!_useHardwareCanvas) update();
	emit presentationChanged();
}

void VideoTileWidget::setPinned(bool pinned) {
	if (_isPinned == pinned) return;
	_isPinned = pinned;
	if (_pinBtn) {
		Style::setControlRole(*_pinBtn, pinned ? Style::ControlRole::Primary : Style::ControlRole::IconButton);
		_pinBtn->setVisible(underMouse() && !_useHardwareCanvas);
	}
	invalidatePresentation();
}

void VideoTileWidget::setPipMode(bool pip) {
	if (_isPip == pip) return;
	_isPip = pip;
	invalidatePresentation();
}

void VideoTileWidget::setLayoutClip(const QRect &visible) {
	const auto clipped = visible.intersected(rect());
	_layoutClip = clipped == rect() ? std::nullopt : std::optional(clipped);
	if (!_useHardwareCanvas && _layoutClip && !clipped.isEmpty()) setMask(QRegion(clipped));
	else clearMask();
}

QRect VideoTileWidget::pinButtonRect() const {
	return QRect(width() - 36, 10, 28, 28);
}

QImage VideoTileWidget::hardwareDecoration(const QSize &pixels, bool hasFrame, bool hovered, const QRectF &content) {
	if (pixels.isEmpty() || size().isEmpty()) return {};
	const auto themeRevision = AppTheme::revision();
	if (!_decorationDirty && !_hardwareDecoration.isNull() && _hardwareDecoration.size() == pixels &&
		_decorationLogicalSize == size() && _decorationHasFrame == hasFrame &&
		_decorationHovered == hovered && _decorationThemeRevision == themeRevision &&
		_decorationContent == content) return _hardwareDecoration;
	if (_hardwareDecoration.isNull() || _hardwareDecoration.size() != pixels ||
		_hardwareDecoration.format() != QImage::Format_RGBA8888_Premultiplied ||
		!_hardwareDecoration.isDetached()) {
		_hardwareDecoration = QImage(pixels, QImage::Format_RGBA8888_Premultiplied);
	} else {
		std::atomic_thread_fence(std::memory_order_acquire);
	}
	_hardwareDecoration.fill(Qt::transparent);
	_decorationDirty = false;
	_decorationLogicalSize = size();
	_decorationContent = content;
	_decorationHasFrame = hasFrame;
	_decorationHovered = hovered;
	_decorationThemeRevision = themeRevision;
	QPainter painter(&_hardwareDecoration);
	painter.scale(double(pixels.width()) / width(), double(pixels.height()) / height());
	paintCard(painter, true, hasFrame, hovered);
	if (hasFrame && !content.isEmpty() && hasVisibleShareInk()) paintShareAnnotations(painter, content);
	painter.end();
	return _hardwareDecoration;
}

void VideoTileWidget::paintOnExternalSurface(QPainter &p, const QRect &targetRect, bool hovered) {
	if (targetRect.isEmpty()) return;
	if (size() != targetRect.size()) {
		resize(targetRect.size());
	}
	p.save();
	p.translate(targetRect.topLeft());
	p.setClipRect(QRect(QPoint(0, 0), targetRect.size()), Qt::IntersectClip);
	paintCard(p, false, false, hovered);
	p.restore();
}

void VideoTileWidget::setExternalCpuSurfaceState(
		bool active, bool visible, bool minimized, const QSize &logicalSize) {
	if (_externalSurfaceActive == active &&
		_externalSurfaceVisible == visible &&
		_externalSurfaceMinimized == minimized &&
		_externalLogicalSize == logicalSize) {
		return;
	}
	_externalSurfaceActive = active;
	_externalSurfaceVisible = visible;
	_externalSurfaceMinimized = minimized;
	_externalLogicalSize = logicalSize;
	updateRenderExpectation();
}

void VideoTileWidget::setHardwareCanvasMode(bool enabled) {
	if (_useHardwareCanvas == enabled) return;
	_useHardwareCanvas = enabled;
	if (enabled) {
		if (_pinBtn) _pinBtn->hide();
		if (_volBtn) _volBtn->hide();
		if (_volPopup) _volPopup->hide();
		if (_visualizer) {
			_visualizer->setActive(false);
			_visualizer->hide();
		}
		_scaledPaintFrame = {};
		_scaledPaintCacheKey = 0;
		_scaledPaintTargetSize = {};
		clearMask();
	} else {
		_hardwareDecoration = {};
		_decorationDirty = true;
		if (_layoutClip && !_layoutClip->isEmpty()) {
			setMask(QRegion(*_layoutClip));
		}
	}
	updateRenderExpectation();
	if (!enabled) update();
}

void VideoTileWidget::setFrame(
		const QImage &image,
		livekit::render::VideoRenderFrame::Ptr renderFrame) {
	livekit::render::RenderFrameMetadata::Ptr retired;
	livekit::render::RenderFrameMetadata::Ptr current;
	{
		std::lock_guard<std::mutex> lock(_frameMutex);
		_currentFrame = image;
		retired = std::exchange(_currentRenderFrame, renderFrame ? renderFrame->presentationMetadata() : nullptr);
		current = _currentRenderFrame;
	}
	if (retired && retired != current &&
		(!current || !retired->same_binding_as(*current))) {
		retired->SetRenderExpected(
			false, livekit::render::RenderExpectationReason::BindingEnded);
	}
	if (!image.isNull() && _isVideoActive && !_hasReceivedFirstFrame) {
		_hasReceivedFirstFrame = true;
		if (AppTheme::animationsEnabled() && isVisible() && !_useHardwareCanvas) {
			_firstFrameAlpha = 0.0;
			_firstFrameAnim.start([this] {
				_firstFrameAlpha = _firstFrameAnim.value(1.0);
				update();
			}, 0.0, 1.0, 140, anim::easeOutCubic);
		} else {
			_firstFrameAnim.stop();
			_firstFrameAlpha = 1.0;
		}
	}
	updateRenderExpectation();
	update();
}

void VideoTileWidget::updateRenderExpectation() {
	livekit::render::RenderFrameMetadata::Ptr frame;
	{
		std::lock_guard<std::mutex> lock(_frameMutex);
		frame = _currentRenderFrame;
	}
	if (!frame) return;
	const bool minimized = _externalSurfaceActive
		? _externalSurfaceMinimized
		: (window() && window()->isMinimized());
	const QSize effectiveSize = _externalSurfaceActive ? _externalLogicalSize : size();
	const bool surfaceVisible = _externalSurfaceActive ? _externalSurfaceVisible : isVisible();
	const bool expected = !_useHardwareCanvas && _isVideoActive &&
		_videoSubscriptionError == livekit::TrackPublication::SubscriptionError::None &&
		!_isVideoStreamPaused && surfaceVisible && !minimized &&
		effectiveSize.width() > 0 && effectiveSize.height() > 0;
	frame->SetRenderExpected(
		expected,
		expected ? livekit::render::RenderExpectationReason::SurfaceVisible
			: minimized ? livekit::render::RenderExpectationReason::WindowMinimized
				: _isVideoStreamPaused
					? livekit::render::RenderExpectationReason::StreamPaused
					: livekit::render::RenderExpectationReason::SurfaceHidden);
}

void VideoTileWidget::showEvent(QShowEvent *e) {
	Ui::RpWidget::showEvent(e);
	updateRenderExpectation();
}

void VideoTileWidget::hideEvent(QHideEvent *e) {
	_speakerGlowAnim.stop();
	_firstFrameAnim.stop();
	_speakerGlowProgress = (_isSpeaking && !_isAudioMuted) ? 1.0 : 0.0;
	_firstFrameAlpha = 1.0;
	_scaledPaintFrame = {};
	_scaledPaintCacheKey = 0;
	_scaledPaintTargetSize = {};
	Ui::RpWidget::hideEvent(e);
	updateRenderExpectation();
}

void VideoTileWidget::changeEvent(QEvent *e) {
	Ui::RpWidget::changeEvent(e);
	if (e->type() == QEvent::WindowStateChange ||
		e->type() == QEvent::ParentChange) {
		updateRenderExpectation();
	}
}

void VideoTileWidget::paintEvent(QPaintEvent *e) {
	QPainter p(this);
	paintCard(p, false, false, underMouse());
}

void VideoTileWidget::paintCard(QPainter &p, bool decorationOnly, bool hasFrame, bool hovered) {
	p.setRenderHint(QPainter::Antialiasing);
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	p.setRenderHint(QPainter::TextAntialiasing);

	const QRect r = rect();
	const bool showName = nameVisible(hovered);

	if (_isPip && !decorationOnly) {
		QPainterPath path;
		path.addRoundedRect(r.adjusted(2, 2, -2, -2), 10, 10);
		p.setClipPath(path);
		p.fillPath(path, themeColor(ColorRole::Tile));
	}

	if (_videoSubscriptionError != livekit::TrackPublication::SubscriptionError::None) {
		drawVideoPlaceholder(p, r);
	} else if (_isVideoActive) {
		if (!decorationOnly) {
			if (_firstFrameAlpha < 0.999) {
				drawAvatarPlaceholder(p, r, showName);
				if (_hasReceivedFirstFrame && _firstFrameAlpha > 0.001) {
					p.save();
					p.setOpacity(_firstFrameAlpha);
					drawVideoFrame(p, r);
					p.restore();
				}
			} else {
				drawVideoFrame(p, r);
			}
		} else if (_isVideoStreamPaused || !hasFrame) drawVideoPlaceholder(p, r);
	} else {
		drawAvatarPlaceholder(p, r, showName);
	}
	if (!decorationOnly && _isScreenShare && _isVideoActive && !_isVideoStreamPaused && hasVisibleShareInk()) {
		const auto content = remoteControlContentRect();
		if (!content.isEmpty()) paintShareAnnotations(p, content);
	}

	if (_remoteInputEnabled && !decorationOnly) return;
	if (showName) drawBottomNameTag(p, r);
	drawNetworkQualityBadge(p, r);
	if (_handRaised && r.width() >= 80) {
		p.save();
		QFont font = p.font();
		font.setPixelSize(10);
		font.setBold(true);
		p.setFont(font);
		const auto text = QCoreApplication::translate("MeetingUI", "Hand raised");
		const int width = std::min(r.width() - 24, QFontMetrics(font).horizontalAdvance(text) + 12);
		const QRect badge(r.left() + 8, r.top() + 8, width, 18);
		p.setPen(Qt::NoPen);
		p.setBrush(themeColor(ColorRole::Warning));
		p.drawRoundedRect(badge, 8, 8);
		p.setPen(QColor(17, 24, 39));
		p.drawText(badge, Qt::AlignCenter, QFontMetrics(font).elidedText(text, Qt::ElideRight, width - 6));
		p.restore();
	}
	if (decorationOnly && hovered) {
		p.save();
		const auto button = pinButtonRect();
		p.setPen(Qt::NoPen);
		p.setBrush(_isPinned ? themeColor(ColorRole::Accent) : themeColor(ColorRole::Surface, 235));
		p.drawRoundedRect(button, 14, 14);
		p.setPen(themeColor(_isPinned ? ColorRole::OnAccent : ColorRole::Text));
		QFont moreFont(QStringLiteral("Segoe UI Emoji"));
		moreFont.setPixelSize(13);
		p.setFont(moreFont);
		p.drawText(button, Qt::AlignCenter, QStringLiteral("…"));
		p.restore();
	}

	// Base border in picture-in-picture mode
	if (_isPip) {
		p.setClipping(false);
		p.setPen(QPen(_isSpeaking ? themeColor(ColorRole::Success) : themeColor(ColorRole::TextMuted), _isSpeaking ? 3.0 : 2.0));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(r.adjusted(1, 1, -1, -1), 10, 10);
	}

	// Speaking: draw dual-layer green breathing glow ring (Active Speaker Halo)
	const double glow = _speakerGlowAnim.animating()
		? std::clamp(_speakerGlowProgress, 0.0, 1.0)
		: ((_isSpeaking && !_isAudioMuted) ? 1.0 : 0.0);
	if (glow > 0.01) {
		p.save();
		p.setClipping(false);
		p.setBrush(Qt::NoBrush);

		const int alpha = static_cast<int>(
			(60 + 150 * std::clamp(_audioLevel * 4.0f, 0.1f, 1.0f)) * glow);
		QPen outerGlow(themeColor(ColorRole::Success, alpha / 3), 6.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
		p.setPen(outerGlow);
		p.drawRoundedRect(r.adjusted(3, 3, -3, -3), _isPip ? 10 : 8, _isPip ? 10 : 8);

		QPen innerFocus(themeColor(ColorRole::Success, alpha), 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
		p.setPen(innerFocus);
		p.drawRoundedRect(r.adjusted(1, 1, -1, -1), _isPip ? 10 : 8, _isPip ? 10 : 8);

		p.restore();
	}
}

bool VideoTileWidget::applyShareAnnotation(const QString &sender, const QJsonObject &packet) {
	const auto revVal = packet.value(QStringLiteral("revision"));
	const qint64 revision = revVal.isDouble() ? static_cast<qint64>(revVal.toDouble()) : 0;
	const auto action = packet.value(QStringLiteral("action")).toString();
	const bool isLaser = action == QStringLiteral("laser");
	auto it = _shareInk.find(sender);
	if (revision <= 0 || (it != _shareInk.end() &&
		quint64(revision) <= (isLaser ? it->second.laserRevision : it->second.revision))) return false;
	if (it == _shareInk.end() && _shareInk.size() >= 16) return false;
	const auto point = [](const QJsonValue &value) -> std::optional<QPointF> {
		const auto a = value.toArray();
		if (a.size() != 2) return {};
		const auto x = a[0].toDouble(-1), y = a[1].toDouble(-1);
		if (x < 0 || x > 1 || y < 0 || y > 1) return {};
		return QPointF(x, y);
	};
	ShareInk stroke;
	std::optional<QPointF> laser;
	if (action == QStringLiteral("add")) {
		const auto wire = packet.value(QStringLiteral("stroke")).toObject();
		stroke.id = wire.value(QStringLiteral("id")).toString();
		stroke.tool = wire.value(QStringLiteral("tool")).toString();
		stroke.text = wire.value(QStringLiteral("text")).toString().left(512);
		const auto colorVal = wire.value(QStringLiteral("color"));
		stroke.color = QColor::fromRgba(QRgb(colorVal.isDouble() ? static_cast<quint32>(colorVal.toDouble()) : 0xffe11d48u));
		stroke.width = std::clamp(wire.value(QStringLiteral("width")).toDouble(3.5), 1.0, 32.0);
		const auto points = wire.value(QStringLiteral("points")).toArray();
		if (stroke.id.isEmpty() || stroke.id.size() > 128 || points.size() > 512) return false;
		for (const auto &value : points) {
			const auto p = point(value);
			if (!p) return false;
			stroke.points << *p;
		}
		if (stroke.points.isEmpty()) {
			const auto start = point(wire.value(QStringLiteral("start")));
			const auto end = point(wire.value(QStringLiteral("end")));
			if (!start) return false;
			stroke.points << *start << end.value_or(*start);
		}
	} else if (action == QStringLiteral("laser")) {
		const auto value = packet.value(QStringLiteral("laser"));
		laser = point(value);
		if (!value.isUndefined() && !value.isNull() && !laser) return false;
	} else if (action != QStringLiteral("undo") && action != QStringLiteral("clear")) {
		return false;
	}
	auto &ink = _shareInk[sender];
	(isLaser ? ink.laserRevision : ink.revision) = quint64(revision);
	if (action == QStringLiteral("add")) {
		const auto duplicate = std::any_of(ink.strokes.begin(), ink.strokes.end(),
			[&](const ShareInk &old) { return old.id == stroke.id; });
		if (!duplicate && ink.strokes.size() < 128) ink.strokes.push_back(std::move(stroke));
	} else if (action == QStringLiteral("undo")) {
		if (!ink.strokes.empty()) ink.strokes.pop_back();
	} else if (action == QStringLiteral("clear")) {
		ink.strokes.clear();
		ink.laser.reset();
	} else {
		ink.laser = laser;
	}
	_decorationDirty = true;
	_detachedShareInk = {};
	update();
	return true;
}

void VideoTileWidget::clearShareAnnotations() {
	if (_shareInk.empty()) return;
	_shareInk.clear();
	_decorationDirty = true;
	_detachedShareInk = {};
	update();
}

bool VideoTileWidget::hasVisibleShareInk() const noexcept {
	for (const auto &[_, ink] : _shareInk) {
		if (!ink.strokes.empty() || ink.laser.has_value()) {
			return true;
		}
	}
	return false;
}

QImage VideoTileWidget::shareAnnotationDecoration(const QSize &pixels, const QRectF &content) {
	if (!hasVisibleShareInk() || pixels.isEmpty() || content.isEmpty()) return {};
	if (_detachedShareInk.size() != pixels || _detachedShareInkRect != content) {
		_detachedShareInk = QImage(pixels, QImage::Format_RGBA8888_Premultiplied);
		_detachedShareInk.fill(Qt::transparent);
		_detachedShareInkRect = content;
		QPainter p(&_detachedShareInk);
		p.setRenderHint(QPainter::Antialiasing);
		paintShareAnnotations(p, content);
	}
	return _detachedShareInk;
}

void VideoTileWidget::paintShareAnnotations(QPainter &p, const QRectF &content) {
	const auto map = [&](QPointF pt) {
		return QPointF(content.left() + pt.x() * content.width(),
			content.top() + pt.y() * content.height());
	};
	p.save();
	p.setClipRect(content, Qt::IntersectClip);
	for (const auto &[sender, ink] : _shareInk) {
		for (const auto &stroke : ink.strokes) {
			p.setPen(QPen(stroke.color, stroke.width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			p.setBrush(Qt::NoBrush);
			const auto start = map(stroke.points.front());
			const auto end = map(stroke.points.back());
			const auto box = QRectF(start, end).normalized();
			if (stroke.tool == QStringLiteral("Text")) p.drawText(start, stroke.text);
			else if (stroke.tool == QStringLiteral("Rectangle")) p.drawRect(box);
			else if (stroke.tool == QStringLiteral("Ellipse")) p.drawEllipse(box);
			else if (stroke.points.size() == 1) p.drawPoint(start);
			else {
				QPainterPath line(start);
				for (qsizetype i = 1; i < stroke.points.size(); ++i) line.lineTo(map(stroke.points[i]));
				p.drawPath(line);
			}
		}
		if (ink.laser) {
			p.setPen(Qt::NoPen);
			p.setBrush(QColor(240, 45, 55));
			p.drawEllipse(map(*ink.laser), 5, 5);
		}
	}
	p.restore();
}

static std::pair<QColor, QColor> GenerateAvatarGradient(const QString &str) {
	uint32_t hash = 5381;
	QByteArray ba = str.toUtf8();
	for (char c : ba) {
		hash = ((hash << 5) + hash) + static_cast<uint8_t>(c);
	}
	static const std::vector<std::pair<QColor, QColor>> gradients = {
		{ QColor(0x3a, 0x7b, 0xd5), QColor(0x3a, 0x60, 0x73) }, // Sea Blue
		{ QColor(0x6a, 0x11, 0xcb), QColor(0x25, 0x75, 0xfc) }, // Purple-Blue
		{ QColor(0x11, 0x99, 0x8e), QColor(0x38, 0xef, 0x7d) }, // Emerald Green
		{ QColor(0xf1, 0x27, 0x11), QColor(0xf5, 0xaf, 0x19) }, // Sunset Amber
		{ QColor(0x8e, 0x2d, 0xe2), QColor(0x4a, 0x00, 0xe0) }, // Royal Purple
		{ QColor(0x00, 0xb4, 0xd8), QColor(0x00, 0x77, 0xb6) }, // Ocean Cyan
		{ QColor(0xe0, 0x56, 0xfd), QColor(0x68, 0x6d, 0xe0) }, // Magenta
		{ QColor(0xeb, 0x3b, 0x5a), QColor(0xfa, 0x82, 0x31) }, // Coral
	};
	return gradients[hash % gradients.size()];
}

void VideoTileWidget::drawAvatarPlaceholder(QPainter &p, const QRect &r, bool showName) {
	p.fillRect(r, themeColor(ColorRole::Tile));

	const int cx = r.center().x();
	const int cy = r.center().y();
	const int minDim = std::min(r.width(), r.height());
	const auto nameTag = bottomNameTag(r);
	const int outerRadius = nameTag.compact
		? std::clamp(minDim * 22 / 100, 8, 36)
		: std::clamp(minDim * 22 / 100, 28, 54);
	const int avatarY = nameTag.compact && !nameTag.rect.isEmpty()
		? r.y() + std::max(0, nameTag.rect.y() - r.y() - 6) / 2
		: cy - 14;

	// While speaking: draw expanding audio-level ripple rings around the avatar
	if (_isSpeaking && !_isAudioMuted) {
		p.save();
		const int auraRadius = outerRadius + static_cast<int>(std::clamp(_audioLevel, 0.1f, 1.0f) * 14.0f);
		p.setPen(QPen(themeColor(ColorRole::Success, 100), 2.0));
		p.setBrush(themeColor(ColorRole::Success, 35));
		p.drawEllipse(QPoint(cx, avatarY), auraRadius, auraRadius);
		p.restore();
	}

	// Circular avatar with hash-derived color gradient
	p.save();
	auto [col1, col2] = GenerateAvatarGradient(_displayName.isEmpty() ? _identity : _displayName);
	QLinearGradient grad(cx - outerRadius, avatarY - outerRadius, cx + outerRadius, avatarY + outerRadius);
	grad.setColorAt(0.0, col1);
	grad.setColorAt(1.0, col2);

	p.setPen(Qt::NoPen);
	p.setBrush(grad);
	p.drawEllipse(QPoint(cx, avatarY), outerRadius, outerRadius);

	QString initial = _displayName.isEmpty() ? (_identity.isEmpty() ? "U" : _identity.left(1)) : _displayName.left(1);
	if (!_displayName.isEmpty()) {
		QString clean = _displayName;
		clean.remove(QCoreApplication::translate("MeetingUI", " (Me)"));
		clean.remove(" (Host)");
		if (!clean.isEmpty()) {
			initial = clean.left(1).toUpper();
		}
	}
	QFont avatarFont("Microsoft YaHei", outerRadius * 8 / 10, QFont::Bold);
	p.setFont(avatarFont);
	p.setPen(Qt::white);
	QRect avatarRect(cx - outerRadius, avatarY - outerRadius, outerRadius * 2, outerRadius * 2);
	p.drawText(avatarRect, Qt::AlignCenter, initial);
	p.restore();
	// Small avatar and video cards share the compact bottom tag.
	if (nameTag.compact || !showName) return;

	// Display name and microphone indicator
	QFont font("Microsoft YaHei", std::clamp(minDim * 6 / 100, 9, 12), QFont::Bold);
	p.setFont(font);
	QFontMetrics fm(font);
	const auto label = fm.elidedText(_displayName, Qt::ElideRight, std::max(0, r.width() - 40));
	const int textW = fm.horizontalAdvance(label);
	const int totalW = textW + 24;
	const int startX = cx - totalW / 2;
	const int nameY = cy + outerRadius + 6;

	const int micX = startX + 6;
	const int micY = nameY + 6;
	p.setPen(QPen(_isAudioMuted ? themeColor(ColorRole::Danger) : themeColor(ColorRole::Success), 1.5, Qt::SolidLine, Qt::RoundCap));
	p.drawRoundedRect(QRect(micX - 3, micY - 5, 6, 8), 3, 3);
	p.drawLine(micX, micY + 3, micX, micY + 6);
	p.drawLine(micX - 4, micY + 6, micX + 4, micY + 6);
	if (_isAudioMuted) {
		p.drawLine(micX - 5, micY - 6, micX + 5, micY + 7);
	}

	p.setPen(themeColor(ColorRole::Text));
	p.drawText(QRect(startX + 18, nameY - 2, textW + 10, 20), Qt::AlignLeft | Qt::AlignVCenter, label);
}

void VideoTileWidget::drawNetworkQualityBadge(QPainter &p, const QRect &r) {
	p.save();
	const int bx = r.x() + 10;
	const int by = r.y() + 12;
	int bars = 0;
	QColor color = themeColor(ColorRole::TextMuted);
	switch (_connectionQuality) {
	case livekit::ConnectionQuality::Excellent:
		bars = 3;
		color = themeColor(ColorRole::Success);
		break;
	case livekit::ConnectionQuality::Good:
		bars = 2;
		color = themeColor(ColorRole::Success);
		break;
	case livekit::ConnectionQuality::Poor:
		bars = 1;
		color = themeColor(ColorRole::Warning);
		break;
	case livekit::ConnectionQuality::Lost:
		bars = 1;
		color = themeColor(ColorRole::Danger);
		break;
	case livekit::ConnectionQuality::Unknown:
		break;
	}

	p.setPen(Qt::NoPen);
	p.setBrush(color);
	if (bars >= 1) p.drawRect(bx, by + 6, 2, 4);
	if (bars >= 2) p.drawRect(bx + 4, by + 3, 2, 7);
	if (bars >= 3) p.drawRect(bx + 8, by, 2, 10);

	if (_isVideoStreamPaused) {
		const QRect pausedRect(bx + 16, by - 3, 54, 16);
		p.setBrush(themeColor(ColorRole::Warning, 220));
		p.drawRoundedRect(pausedRect, 5, 5);
		p.setPen(themeColor(ColorRole::OnAccent));
		QFont pausedFont(QStringLiteral("Microsoft YaHei"));
		pausedFont.setPixelSize(11);
		pausedFont.setWeight(QFont::DemiBold);
		p.setFont(pausedFont);
		p.drawText(pausedRect, Qt::AlignCenter, QCoreApplication::translate("MeetingUI", "Paused: Network"));
	}

	if (_isPinned) {
		QFont pinFont(QStringLiteral("Segoe UI Emoji"));
		pinFont.setPixelSize(13);
		p.setFont(pinFont);
		p.setPen(themeColor(ColorRole::Text));
		const int pinOffset = _isVideoStreamPaused ? 74 : 16;
		p.drawText(QRect(bx + pinOffset, by - 2, 16, 16), Qt::AlignCenter, QString::fromUtf8("📌"));
	}
	p.restore();
}

void VideoTileWidget::drawVideoPlaceholder(QPainter &p, const QRect &r) {
	using Error = livekit::TrackPublication::SubscriptionError;
	p.fillRect(r, themeColor(ColorRole::Tile));
	p.setPen(_isVideoStreamPaused || _videoSubscriptionError != Error::None
		? themeColor(ColorRole::Warning) : themeColor(ColorRole::TextMuted));
	QFont phFont(QStringLiteral("Microsoft YaHei"));
	phFont.setPixelSize(16);
	p.setFont(phFont);
	QString label;
	switch (_videoSubscriptionError) {
	case Error::CodecUnsupported:
		label = QCoreApplication::translate("MeetingUI", "Cannot receive this video format");
		break;
	case Error::TrackNotFound:
		label = QCoreApplication::translate("MeetingUI", "Video is no longer available");
		break;
	case Error::Unknown:
		label = QCoreApplication::translate("MeetingUI", "Video subscription failed");
		break;
	case Error::None:
		label = _isVideoStreamPaused
			? QCoreApplication::translate("MeetingUI", "Video paused due to network congestion")
			: QCoreApplication::translate("MeetingUI", "Waiting for video...");
		break;
	}
	p.drawText(r.adjusted(12, 0, -12, 0), Qt::AlignCenter,
		p.fontMetrics().elidedText(label, Qt::ElideRight, std::max(0, r.width() - 24)));
}

void VideoTileWidget::setRemoteInputEnabled(bool enabled) {
    _remoteInputEnabled = enabled;
    if (_pinBtn) _pinBtn->setVisible(underMouse());
    update();
}
QRectF VideoTileWidget::remoteControlContentRect() {
    std::lock_guard<std::mutex> lock(_frameMutex);
    if (!_isVideoActive || _isVideoStreamPaused || _currentFrame.isNull()) return {};
    const auto fitted = _currentFrame.size().scaled(size(),Qt::KeepAspectRatio);
    return QRectF((width()-fitted.width())/2,(height()-fitted.height())/2,fitted.width(),fitted.height());
}

void VideoTileWidget::drawVideoFrame(QPainter &p, const QRect &r) {

	QImage frameCopy;
	livekit::render::RenderFrameMetadata::Ptr renderFrame;
	{
		std::lock_guard<std::mutex> lock(_frameMutex);
		frameCopy = _currentFrame;
		renderFrame = _currentRenderFrame;
	}

	if (_isVideoStreamPaused || frameCopy.isNull()) {
		drawVideoPlaceholder(p, r);
		return;
	}

	if (!_hasLoggedFirstPaint) {
		_hasLoggedFirstPaint = true;
		LogToConsole(LogCategory::WebRTC, "PAINT_FRAME", QStringLiteral("first_frame image=%1x%2 viewport=%3x%4")
			.arg(frameCopy.width()).arg(frameCopy.height()).arg(r.width()).arg(r.height()));
	}

	const auto paintStartedAt = std::chrono::steady_clock::now();
	p.fillRect(r, themeColor(ColorRole::Letterbox));

	const QSize fittedLogical = frameCopy.size().scaled(r.size(), Qt::KeepAspectRatio);
	if (fittedLogical.isEmpty()) {
		return;
	}
	const QRect destRect(
		r.x() + (r.width() - fittedLogical.width()) / 2,
		r.y() + (r.height() - fittedLogical.height()) / 2,
		fittedLogical.width(),
		fittedLogical.height());
	const qreal dpr = (p.device() && p.device()->devicePixelRatioF() > 0.0)
		? p.device()->devicePixelRatioF()
		: std::max(1.0, devicePixelRatioF());
	const QSize targetPhysical(
		std::max(1, qRound(fittedLogical.width() * dpr)),
		std::max(1, qRound(fittedLogical.height() * dpr)));

	// Frames already within 1.5x of physical target (matching QtCpuVideoRenderer's
	// 1.5x libyuv pre-downscale handoff, or upscaled small streams) draw directly
	// via QPainter without a second UI-thread SmoothTransformation or extra QImage
	// buffer; large un-prescaled frames (e.g. screen share) cache a physical-DPI
	// SmoothTransformation downscale across hover/annotation repaints.
	if (frameCopy.width() <= (targetPhysical.width() * 3) / 2 &&
		frameCopy.height() <= (targetPhysical.height() * 3) / 2) {
		if (!_scaledPaintFrame.isNull()) {
			_scaledPaintFrame = {};
			_scaledPaintCacheKey = 0;
			_scaledPaintTargetSize = {};
		}
		p.drawImage(destRect, frameCopy);
	} else {
		const qint64 sourceKey = frameCopy.cacheKey();
		if (_scaledPaintFrame.isNull() || _scaledPaintCacheKey != sourceKey ||
			_scaledPaintTargetSize != targetPhysical) {
			_scaledPaintFrame = frameCopy.scaled(
				targetPhysical, Qt::KeepAspectRatio, Qt::SmoothTransformation);
			_scaledPaintCacheKey = sourceKey;
			_scaledPaintTargetSize = targetPhysical;
		}
		p.drawImage(destRect, _scaledPaintFrame);
	}
	if (renderFrame && p.isActive()) {
		renderFrame->NotifyRenderStage(
			"qt_cpu_paint",
			std::chrono::duration_cast<std::chrono::microseconds>(
				std::chrono::steady_clock::now() - paintStartedAt));
		renderFrame->NotifyRendered("qt_cpu_paint");
	}
}

VideoTileWidget::NameTagPresentation VideoTileWidget::bottomNameTag(const QRect &r) const {
	NameTagPresentation result;
	result.compact = r.width() < 320 || r.height() < 180;
	result.font = QFont(QStringLiteral("Microsoft YaHei"));
	result.font.setPixelSize(result.compact ? 12 : 13);
	const QFontMetrics fm(result.font);
	const int margin = result.compact ? (r.width() < 200 ? 4 : 6) : 12;
	const int height = std::max(result.compact ? 18 : 24, fm.height() + 2);
	const int padding = result.compact ? 22 : 30;
	const int available = std::max(0, r.width() - margin * 2);
	const int maximum = result.compact ? std::min(available, r.width() * 65 / 100) : available;
	if (maximum < padding || r.height() < height + margin * 2) return result;
	result.text = fm.elidedText(_displayName, Qt::ElideRight, maximum - padding);
	const int width = std::min(maximum, fm.horizontalAdvance(result.text) + padding);
	result.rect = QRect(r.x() + margin, r.y() + r.height() - margin - height, width, height);
	return result;
}

void VideoTileWidget::drawBottomNameTag(QPainter &p, const QRect &r) {
	const auto tag = bottomNameTag(r);
	if (tag.rect.isEmpty() || (!_isVideoActive && !tag.compact &&
		_videoSubscriptionError == livekit::TrackPublication::SubscriptionError::None)) return;
	const auto &tagRect = tag.rect;
	const bool darkTheme = themeColor(ColorRole::Text).lightness() > 128;
	p.save();
	p.setFont(tag.font);
	p.setPen(Qt::NoPen);
	// Reuse the theme's dark/bright pair so the translucent compact badge has
	// consistent contrast over video in Light, Dark, Teal and System themes.
	p.setBrush(tag.compact
		? themeColor(darkTheme ? ColorRole::Surface : ColorRole::Text, 180)
		: themeColor(ColorRole::Surface, 235));
	p.drawRoundedRect(tagRect, tag.compact ? 4 : 6, tag.compact ? 4 : 6);

	const int micX = tagRect.x() + (tag.compact ? 8 : 10);
	const int micY = tagRect.center().y();
	auto micColor = themeColor(_isAudioMuted ? ColorRole::Danger : ColorRole::Success);
	if (tag.compact && !darkTheme) micColor = micColor.lighter(170);
	p.setPen(QPen(micColor, tag.compact ? 1.2 : 1.4, Qt::SolidLine, Qt::RoundCap));
	const int micHalfWidth = tag.compact ? 2 : 3;
	p.drawRoundedRect(_isScreenShare
		? QRect(micX - (tag.compact ? 4 : 5), micY - 4, tag.compact ? 8 : 10, tag.compact ? 6 : 7)
		: QRect(micX - micHalfWidth, micY - 4, micHalfWidth * 2, tag.compact ? 6 : 7), 2, 2);
	p.drawLine(micX, micY + 2, micX, micY + 5);
	p.drawLine(micX - micHalfWidth, micY + 5, micX + micHalfWidth, micY + 5);
	if (_isAudioMuted && !_isScreenShare) {
		p.drawLine(micX - micHalfWidth - 1, micY - 5, micX + micHalfWidth + 1, micY + 5);
	}

	p.setPen(themeColor(tag.compact && !darkTheme ? ColorRole::Surface : ColorRole::Text));
	const int textOffset = tag.compact ? 17 : 20;
	p.drawText(tagRect.adjusted(textOffset, 0, -5, 0), Qt::AlignVCenter | Qt::AlignLeft, tag.text);
	p.restore();
}

void VideoTileWidget::mousePressEvent(QMouseEvent *e) {
	if (e->button() == Qt::LeftButton) {
		emit tileClicked();
	}
	Ui::RpWidget::mousePressEvent(e);
}

void VideoTileWidget::mouseDoubleClickEvent(QMouseEvent *e) {
	if (e->button() == Qt::LeftButton) {
		emit tileDoubleClicked();
	}
	Ui::RpWidget::mouseDoubleClickEvent(e);
}

// ----------------------------------------------------
// RoomTopBarWidget implementation
// ----------------------------------------------------


} // namespace MeetingUI
