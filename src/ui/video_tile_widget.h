// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "ui/widgets/rp_window.h"
#include "ui/effects/animations.h"
#include "src/core/room.h"
#include "src/net/session_manager.h"
#include "src/render/video_render_frame.h"
#include "src/ui/audio_visualizer_widget.h"

#include <QtGui/QFont>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtGui/QPolygonF>
#include <QtCore/QJsonObject>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSlider>
#include <QtWidgets/QWidget>

#include <mutex>
#include <map>
#include <optional>
#include <vector>

class ParticipantWindowInspectionAccess;

namespace MeetingUI {

// ----------------------------------------------------
// VideoTileWidget: Single video / avatar rendering tile widget
// ----------------------------------------------------
class VideoTileWidget : public Ui::RpWidget {
	Q_OBJECT
public:
	explicit VideoTileWidget(const QString &displayName, bool isLocal, QWidget *parent = nullptr,
		bool isScreenShare = false);
	~VideoTileWidget() override;

	void setDisplayName(const QString &name);
	QString displayName() const { return _displayName; }
	bool applyShareAnnotation(const QString &sender, const QJsonObject &packet);
	void clearShareAnnotations();
	bool hasVisibleShareInk() const noexcept;
	void paintShareAnnotations(QPainter &p, const QRectF &content);
	QImage shareAnnotationDecoration(const QSize &pixels, const QRectF &content);
	void releaseShareAnnotationDecoration() { _detachedShareInk = {}; }
	void setNameDisplayMode(OpenMeeting::ParticipantNameDisplayMode mode);
	void resetForReuse(const QString &displayName, float remoteVolume = 1.0f, bool locallyMuted = false);

	bool isLocal() const { return _isLocal; }
	bool isScreenShare() const noexcept { return _isScreenShare; }
	bool isVideoActive() const { return _isVideoActive; }
	void setVideoActive(bool active);

	bool isAudioMuted() const { return _isAudioMuted; }
	void setAudioMuted(bool muted);
	void setHandRaised(bool raised);
	void setConnectionQuality(livekit::ConnectionQuality quality);
	void setVideoStreamPaused(bool paused);
	bool isVideoStreamPaused() const { return _isVideoStreamPaused; }
	void setVideoSubscriptionError(livekit::TrackPublication::SubscriptionError error);
	livekit::TrackPublication::SubscriptionError videoSubscriptionError() const {
		return _videoSubscriptionError;
	}

	void setSpeaking(bool speaking, float level = 0.0f);
	bool isSpeaking() const { return _isSpeaking; }
	float audioLevel() const { return _audioLevel; }

	void setFrame(
		const QImage &image,
		livekit::render::VideoRenderFrame::Ptr renderFrame = {});
	QRectF remoteControlContentRect();
	void setRemoteInputEnabled(bool enabled);

	// Per-remote-participant volume and mute management
	float remoteVolume() const { return _remoteVolume; }
	bool isLocallyMuted() const { return _isLocallyMuted; }

	// Pin state and identity
	void setPinned(bool pinned);
	bool isPinned() const { return _isPinned; }

	QString identity() const { return _identity; }
	void setIdentity(const QString &id) { _identity = id; }
	QString renderKey() const { return _renderKey.isEmpty() ? _identity : _renderKey; }
	void setRenderKey(const QString &key) { _renderKey = key; }

	// PIP mini-window interaction
	void setPipMode(bool pip);
	bool isPipMode() const { return _isPip; }

	// DX11 hardware acceleration support
	void setHardwareCanvasMode(bool enabled);
	bool isHardwareCanvasMode() const { return _useHardwareCanvas; }
	// UI-thread-only decoration cache. Video pixels never pass through this image.
	QImage hardwareDecoration(const QSize &pixels, bool hasFrame, bool hovered, const QRectF &content = {});
	void paintOnExternalSurface(QPainter &p, const QRect &targetRect, bool hovered);
	void setExternalCpuSurfaceState(bool active, bool visible, bool minimized, const QSize &logicalSize);
	bool isOnExternalSurface() const { return _externalSurfaceActive; }
	QRect pinButtonRect() const;
	// Tile-local visible part; the full widget size still owns video fitting.
	void setLayoutClip(const QRect &visible);
	QRect layoutClipRect() const { return _layoutClip.value_or(rect()); }

signals:
	void tileDoubleClicked();
	void tileClicked();
	void pinToggled(bool pinned);
    void moreRequested();
	void remoteVolumeChanged(float volume);
	void remoteLocalMuteToggled(bool muted);
	void presentationChanged();

protected:
	void paintEvent(QPaintEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	void showEvent(QShowEvent *e) override;
	void hideEvent(QHideEvent *e) override;
	void changeEvent(QEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseDoubleClickEvent(QMouseEvent *e) override;
	void enterEventHook(QEnterEvent *e) override;
	void leaveEventHook(QEvent *e) override;

private:
	friend class ::ParticipantWindowInspectionAccess;
	std::optional<QRect> _layoutClip;
	struct NameTagPresentation {
		QRect rect;
		QFont font;
		QString text;
		bool compact = false;
	};
	NameTagPresentation bottomNameTag(const QRect &r) const;
	bool nameVisible(bool hovered) const;
	void drawAvatarPlaceholder(QPainter &p, const QRect &r, bool showName);
	void drawVideoFrame(QPainter &p, const QRect &r);
	void drawBottomNameTag(QPainter &p, const QRect &r);
	void drawNetworkQualityBadge(QPainter &p, const QRect &r);
	void drawVideoPlaceholder(QPainter &p, const QRect &r);
	void paintCard(QPainter &p, bool decorationOnly, bool hasFrame, bool hovered);

	struct ShareInk {
		QString id;
		QString tool;
		QString text;
		QColor color;
		double width = 3;
		QPolygonF points;
	};
	struct ShareInkAuthor {
		quint64 revision = 0;
		quint64 laserRevision = 0;
		std::vector<ShareInk> strokes;
		std::optional<QPointF> laser;
	};
	std::map<QString, ShareInkAuthor> _shareInk;
	QImage _detachedShareInk;
	QRectF _detachedShareInkRect;
	void invalidatePresentation();
	void markPresentationDirty();
	void setupVolumeControls();
	void ensureVolumePopup();
	void ensureVisualizer();
	void updateRenderExpectation();

	QString _identity;
	QString _renderKey;
	bool _isScreenShare = false;
	QString _displayName;
	OpenMeeting::ParticipantNameDisplayMode _nameDisplayMode = OpenMeeting::ParticipantNameDisplayMode::Auto;
	bool _isLocal = false;
	bool _isVideoActive = false;
	bool _isAudioMuted = false;
	bool _isVideoStreamPaused = false;
	livekit::TrackPublication::SubscriptionError _videoSubscriptionError =
		livekit::TrackPublication::SubscriptionError::None;
	bool _handRaised = false;
	livekit::ConnectionQuality _connectionQuality = livekit::ConnectionQuality::Unknown;
	bool _isSpeaking = false;
	bool _isPinned = false;
	float _audioLevel = 0.0f;
	bool _isPip = false;
	bool _useHardwareCanvas = true;

	// Per-remote-participant volume control
	float _remoteVolume = 1.0f;
	bool _isLocallyMuted = false;
	QPushButton *_volBtn = nullptr;
	QPushButton *_pinBtn = nullptr;
	QWidget *_volPopup = nullptr;
	QSlider *_volSlider = nullptr;
	QLabel *_volLabel = nullptr;
	QPushButton *_muteRemoteBtn = nullptr;

	// Multi-bar audio waveform visualizer widget
	AudioVisualizerWidget *_visualizer = nullptr;

	QImage _currentFrame;
	QImage _scaledPaintFrame;
	qint64 _scaledPaintCacheKey = 0;
	QSize _scaledPaintTargetSize;
	livekit::render::RenderFrameMetadata::Ptr _currentRenderFrame;
	std::mutex _frameMutex;
	bool _remoteInputEnabled = false;
	bool _hasLoggedFirstPaint = false;
	QImage _hardwareDecoration;
	bool _decorationDirty = true;
	QSize _decorationLogicalSize;
	QRectF _decorationContent;
	bool _decorationHasFrame = false;
	bool _decorationHovered = false;
	quint64 _decorationThemeRevision = 0;
	bool _externalSurfaceActive = false;
	bool _externalSurfaceVisible = false;
	bool _externalSurfaceMinimized = false;
	QSize _externalLogicalSize;

	Ui::Animations::Simple _speakerGlowAnim;
	double _speakerGlowProgress = 0.0;
	Ui::Animations::Simple _firstFrameAnim;
	double _firstFrameAlpha = 1.0;
	bool _hasReceivedFirstFrame = false;
};

} // namespace MeetingUI
