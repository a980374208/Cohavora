// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "ui/widgets/rp_window.h"
#include "src/core/room.h"
#include "src/core/video_demand_types.h"
#include "src/telemetry/top_bar_telemetry_summary.h"

#include <QtCore/QVariantMap>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QToolButton>

class ParticipantWindowInspectionAccess;

namespace MeetingUI {

enum class VideoViewMode {
	Auto,       // Auto-select based on participant count
	Grid,       // Side-by-side grid layout
	Pip,        // Picture-in-picture floating window
	Speaker     // Active speaker spotlight
};

// ----------------------------------------------------
// RoomTopBarWidget: Top status bar and tool buttons
// ----------------------------------------------------
class RoomTopBarWidget : public Ui::RpWidget {
	Q_OBJECT
public:
	explicit RoomTopBarWidget(QWidget *parent = nullptr);
	~RoomTopBarWidget() override = default;
	int heightForWidth(int width) const override;
	bool isWindowDragArea(const QPoint &position) const;

	void updateDuration(int seconds);
	void setRaisedHandCount(int count);
	void showRaisedHandsNotice(const QString &name, int count);
	void setActiveSpeaker(const QString &speakerName);
	void setMeetingId(const QString &meetingId);
	void setTelemetrySummary(const OpenMeeting::TopBarTelemetrySummary &summary);
	void setTelemetrySnapshot(const QVariantMap &snapshot);
	void setLocalConnectionQuality(livekit::ConnectionQuality quality);
	void setLayoutSelection(VideoViewMode mode, livekit::SpeakerLayout speakerLayout);
	void setVideoPageState(bool visible, uint32_t page, uint32_t count);
	void setEncrypted(bool encrypted);
	void setAgentStatus(
		bool online,
		const QString &state = QString(),
		const QString &agentName = QString(),
		int agentCount = 0,
		bool localTranslatorActive = false,
		bool localAgentRoleActive = false);
	void setMaximized(bool maximized);
	QToolButton *layoutButton() const { return _layoutButton; }
	QToolButton *videoPageButton() const { return _videoPageButton; }

	rpl::producer<VideoViewMode> viewModeChanged() const { return _viewModeStream.events(); }
	rpl::producer<> consoleClicked() const { return _consoleStream.events(); }
	rpl::producer<> minimizeClicked() const { return _minStream.events(); }
	rpl::producer<> maximizeClicked() const { return _maxStream.events(); }
	rpl::producer<> closeClicked() const { return _closeStream.events(); }
	rpl::producer<livekit::SimulateScenarioType> simulateScenarioRequested() const { return _simulateScenarioStream.events(); }

	void showSimulateScenarioMenu(const QPoint &globalPos);

signals:
	void telemetryDetailsRequested();
	void raisedHandsRequested();
	void layoutMenuRequested();
	void videoPageJumpRequested(QWidget *anchor);
	void videoPageStepRequested(int delta);
	void agentMenuRequested(const QPoint &globalPos);
	// Native child HWNDs (such as ModuleVideoCanvas) may prevent the top-level
	// WM_NCHITTEST path from reaching this QWidget. Blank title-bar presses
	// therefore request a system drag explicitly as a reliable fallback.
	void windowDragRequested();

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;
	bool eventHook(QEvent *event) override;
	void showEvent(QShowEvent *e) override;
	void paintEvent(QPaintEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;

private:
	void paintChrome(QPainter &p) const;
	void syncChromeLayer();
	void copyMeetingId();
	void updateWindowActionNames();
	friend class ::ParticipantWindowInspectionAccess;
	friend class TopBarChromeCanvas;
	enum class HoverBtn {
		None, Quality, Layout, Console, Simulate, Min, Max, Close
	};

	HoverBtn _hoverBtn = HoverBtn::None;
	int _durationSeconds = 0;
	QString _speakerName;
	QString _meetingId;
	struct SignalVisualState {
		int bars = 0;
		int colorRole = 0;
		bool operator==(const SignalVisualState &) const = default;
	};
	SignalVisualState resolvedSignalVisual() const;
	OpenMeeting::TopBarTelemetrySummary _telemetrySummary;
	livekit::ConnectionQuality _localConnectionQuality = livekit::ConnectionQuality::Unknown;
	QVariantMap _telemetrySnapshot;
	QString buildQualityTooltipText() const;
	bool _copiedAnim = false;
	bool _encrypted = false;
	bool _agentOnline = false;
	bool _localTranslatorActive = false;
	bool _localAgentRoleActive = false;
	QString _agentState;
	QString _agentName;
	int _agentCount = 0;
	bool _maximized = false;
	VideoViewMode _currentViewMode = VideoViewMode::Grid;

	QString agentBadgeText() const;
	QString agentTooltipText() const;

	QRect _layoutRect;
	QToolButton *_layoutButton = nullptr;
	QRect _videoPageRect;
	QToolButton *_videoPageButton = nullptr;
	bool _videoPageVisible = false;
	uint32_t _videoPageIndex = 0;
	uint32_t _videoPageCount = 1;
	QRect _infoPillRect;
	QRect _agentPillRect;
	QPushButton *_raisedHandsButton = nullptr;
	int _raisedHandCount = 0;
	QRect _qualityRect;
	QPushButton *_agentButton = nullptr;
	QPushButton *_uiaTelemetry = nullptr;
	QPushButton *_uiaMeetingId = nullptr;
	QPushButton *_uiaMinimize = nullptr;
	QPushButton *_uiaMaximize = nullptr;
	QPushButton *_uiaClose = nullptr;
	QRect _consoleRect;
	QPushButton *_uiaConsole = nullptr;
	QPushButton *_uiaSimulate = nullptr;
	QRect _simulateRect;
	QRect _minRect;
	QRect _maxRect;
	QRect _closeRect;
	QRect _speakerCapsuleRect;
	QRect _meetingIdRect;
	QWidget *_chromeCanvas = nullptr;

	rpl::event_stream<VideoViewMode> _viewModeStream;
	rpl::event_stream<> _consoleStream;
	rpl::event_stream<> _minStream;
	rpl::event_stream<> _maxStream;
	rpl::event_stream<> _closeStream;
	rpl::event_stream<livekit::SimulateScenarioType> _simulateScenarioStream;
};

} // namespace MeetingUI
