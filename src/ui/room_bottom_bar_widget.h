// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "ui/widgets/rp_window.h"
#include "src/core/local_meeting_recorder.h"
#include "src/core/room.h"
#include "src/core/screen_share_session.h"
#include "src/core/session_shutdown_service.h"
#include "src/ui/audio_device_discovery.h"
#include "src/ui/camera_device_discovery.h"

#include <QtCore/QPointer>
#include <QtWidgets/QMenu>
#include <QtWidgets/QPushButton>

#include <array>
#include <memory>
#include <optional>
#include <vector>

class QLineEdit;
class CameraOwnerInspectionAccess;
class ParticipantWindowInspectionAccess;

namespace MeetingUI {

// ----------------------------------------------------
// RoomBottomBarWidget: Bottom meeting control bar
// ----------------------------------------------------
class RoomBottomBarWidget : public Ui::RpWidget {
	Q_OBJECT
public:
	explicit RoomBottomBarWidget(QWidget *parent = nullptr);
	~RoomBottomBarWidget() override = default;
	int heightForWidth(int width) const override;

	void setAudioMuted(bool muted);
	bool isAudioMuted() const { return _audioMuted; }

	void setSpeakerMuted(bool muted);
	bool isSpeakerMuted() const { return _speakerMuted; }
	void setSpeakerDeviceId(const QString &deviceId) { _currentSpeakerId = deviceId; }
#ifdef Q_OS_WIN
	void setEffectiveSpeakerDeviceId(std::optional<QString> deviceId);
#endif
	void setMicrophoneDeviceId(const QString &deviceId) { _currentMicId = deviceId; }
	void setCameraDeviceId(const QString &deviceId) { _currentCameraPath = deviceId; }

	void setVideoEnabled(bool enabled);
	bool isVideoEnabled() const { return _videoEnabled; }
	void setScreenShareState(livekit::ScreenShareState state);
	void setScreenShareRunState(livekit::ScreenShareState state, quint64 runId);
	void setScreenShareAvailable(bool available);
	void setWhiteboardHasContent(bool hasContent);

	void setParticipantCount(int count);
	void setRaisedHandCount(int count);
	void setChatUnreadCount(int count);
	int chatUnreadCount() const { return _chatUnreadCount; }
	void setTranscriptActive(bool active);
	void setActiveSidebar(int sidebarId);
	void setLocalRecordingState(cohavora::media::LocalRecordingState state, int elapsedSeconds = 0);
	void setLocalRecordingAvailable(bool available);
	void setHandRaised(bool raised);
	void setE2eeActive(bool active);
	void setPollUnvotedCount(int count);
	int pollUnvotedCount() const { return _pollUnvotedCount; }
	void setDanmakuVisible(bool visible);
	bool isDanmakuVisible() const { return _danmakuVisible; }
	void setDanmakuComposerOpen(bool open);
	void setDanmakuPolicyState(bool enabled, bool hostOnly);
	void setDanmakuLocalAuthority(bool isAuthority);
	void showDanmakuHint(const QString &hint);
	void setEffectsActive(bool active);

	// Event streams
	rpl::producer<bool> toggleAudioRequested() const { return _toggleAudioStream.events(); }
	rpl::producer<bool> toggleSpeakerRequested() const { return _toggleSpeakerStream.events(); }
	rpl::producer<bool> toggleVideoRequested() const { return _toggleVideoStream.events(); }
	rpl::producer<> shareScreenClicked() const { return _shareScreenStream.events(); }
	rpl::producer<> inviteClicked() const { return _inviteStream.events(); }
	rpl::producer<> participantsClicked() const { return _participantsStream.events(); }
	rpl::producer<> chatClicked() const { return _chatStream.events(); }
	rpl::producer<> transcriptClicked() const { return _transcriptStream.events(); }
	rpl::producer<> whiteboardClicked() const { return _whiteboardStream.events(); }
	rpl::producer<> pollClicked() const { return _pollStream.events(); }
	rpl::producer<> danmakuClicked() const { return _danmakuStream.events(); }
	rpl::producer<QString> danmakuSendRequested() const { return _danmakuSendStream.events(); }
	rpl::producer<bool> danmakuVisibilityToggled() const { return _danmakuVisibilityStream.events(); }
	rpl::producer<> effectsClicked() const { return _effectsStream.events(); }
	rpl::producer<> copilotClicked() const { return _copilotStream.events(); }
	rpl::producer<> endMeetingClicked() const { return _endMeetingStream.events(); }
	rpl::producer<> toggleHandRequested() const { return _toggleHandStream.events(); }
	rpl::producer<> dtmfKeypadRequested() const { return _dtmfKeypadStream.events(); }
	rpl::producer<> openLogConsoleRequested() const { return _openLogConsoleStream.events(); }
	rpl::producer<QString> microphoneDeviceChanged() const { return _micDeviceStream.events(); }
	rpl::producer<QString> speakerDeviceChanged() const { return _speakerDeviceStream.events(); }
	rpl::producer<QString> videoDeviceChanged() const { return _videoDeviceStream.events(); }
	rpl::producer<livekit::SimulateScenarioType> simulateScenarioRequested() const { return _simulateScenarioStream.events(); }
	rpl::producer<> startLocalRecordingRequested() const { return _startLocalRecordingStream.events(); }
	rpl::producer<> pauseLocalRecordingRequested() const { return _pauseLocalRecordingStream.events(); }
	rpl::producer<> resumeLocalRecordingRequested() const { return _resumeLocalRecordingStream.events(); }
	rpl::producer<> stopLocalRecordingRequested() const { return _stopLocalRecordingStream.events(); }

	void setDeviceMenuCaptureExclusion(bool exclude);
	void showAudioDeviceMenu(const QPoint &globalPos);
	void showSpeakerDeviceMenu(const QPoint &globalPos);
	void showVideoDeviceMenu(const QPoint &globalPos);
	void showMoreMenu(const QPoint &globalPos);
	void showSimulateScenarioMenu(const QPoint &globalPos);

	void setInRecovery(bool inRecovery);
	bool inRecovery() const { return _inRecovery; }

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;
	void showEvent(QShowEvent *e) override;
	void paintEvent(QPaintEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;
	void hideEvent(QHideEvent *e) override;

private:
	void paintChrome(QPainter &p) const;
	void syncChromeLayer();
	friend class BottomBarChromeCanvas;
	friend class ::CameraOwnerInspectionAccess;
	friend class ::ParticipantWindowInspectionAccess;
	enum class DeviceKind { Microphone, Speaker, Camera };
	struct PendingDeviceAction {
		std::shared_ptr<void> subscription;
		std::shared_ptr<OpenMeeting::QtCallbackGate<RoomBottomBarWidget>> callbacks;
	};
	std::array<PendingDeviceAction, 3> _pendingDeviceActions;
	struct ToggleIntent {
		quint64 revision = 0;
		bool pending = false;
		void project(QPushButton *button, bool checked, bool invalidate) {
			if (invalidate) {
				++revision;
				pending = false;
			}
			// A repeated snapshot must not look like a second press cancelling the first.
			if (!pending) button->setChecked(checked);
		}
	};
	ToggleIntent _audioIntent, _speakerIntent, _videoIntent, _shareIntent;
	void cancelQueuedToggles(bool keepShareStop = false);
	CameraDeviceDiscovery *_cameraDiscovery = nullptr;
	AudioDeviceDiscovery *_microphoneDiscovery = nullptr;
	AudioDeviceDiscovery *_speakerDiscovery = nullptr;
	QPointer<QMenu> _deviceMenu;
	bool _excludeDeviceMenus = false;
	void cancelDeviceAction(DeviceKind kind);
	void requestDeviceEnable(DeviceKind kind);
	QMenu *createDeviceMenu(const char *name);
	void retireDeviceMenu(const char *name = nullptr);
	void showAudioEndpointMenu(const QPoint &globalPos, bool speaker);
	void toggleAudio();
	void toggleVideo();
	void toggleSpeaker();
	bool canSendInlineDanmaku() const;
	void updateDanmakuInputState();
	void updateDanmakuInputStyle();
	void submitInlineDanmaku();
	bool canStopScreenShare() const {
		using State = livekit::ScreenShareState;
		return _screenShareState == State::AwaitingPermission ||
			_screenShareState == State::Starting || _screenShareState == State::Active ||
			_screenShareState == State::StopFailed;
	}
	bool screenShareControlEnabled() const {
		return (!_inRecovery && _screenShareAvailable) || canStopScreenShare();
	}
	bool isLocalRecordingActive() const {
		using State = cohavora::media::LocalRecordingState;
		return _localRecordingState == State::Recording ||
			_localRecordingState == State::Paused;
	}
	bool moreControlEnabled() const {
		return !_inRecovery || isLocalRecordingActive();
	}

	struct ToolItem {
		int id;
		QString title;
		QString activeTitle;
		QRect rect;
		bool hasDropdown = false;
	};

	int _hoveredId = -1;
	bool _audioMuted = false;
	bool _speakerMuted = false;
	bool _videoEnabled = true;
	livekit::ScreenShareState _screenShareState = livekit::ScreenShareState::Idle;
	quint64 _screenShareRunId = 0;
	bool _screenShareAvailable = true;
	int _participantCount = 1;
	int _raisedHandCount = 0;
	int _chatUnreadCount = 0;
	int _pollUnvotedCount = 0;
	bool _danmakuVisible = true;
	bool _danmakuComposerOpen = false;
	bool _danmakuPolicyEnabled = true;
	bool _danmakuHostOnly = false;
	bool _danmakuLocalIsAuthority = false;
	bool _effectsActive = false;
	bool _transcriptActive = false;
	bool _whiteboardHasContent = false;
	int _activeSidebarId = 0;
	bool _compactDockLabels = false;
	std::array<QRect, 4> _dockGroupRects{};
	QWidget *_chromeCanvas = nullptr;

	QPushButton *_uiaParticipants = nullptr;
	QPushButton *_uiaChat = nullptr;
	QPushButton *_uiaTranscript = nullptr;
	QPushButton *_uiaWhiteboard = nullptr;
	QPushButton *_uiaPoll = nullptr;
	QPushButton *_uiaDanmaku = nullptr;
	QPushButton *_uiaDanmakuVisibility = nullptr;
	QLineEdit *_danmakuInput = nullptr;
	QPushButton *_uiaEffects = nullptr;
	QPushButton *_uiaCopilot = nullptr;
	QPushButton *_uiaAudio = nullptr;
	QPushButton *_uiaSpeaker = nullptr;
	QPushButton *_uiaVideo = nullptr;
	QPushButton *_uiaShare = nullptr;
	QPushButton *_uiaInvite = nullptr;
	QPushButton *_uiaMore = nullptr;
	QPushButton *_uiaEnd = nullptr;

	std::vector<ToolItem> _toolItems;
	QRect _endMeetingRect;
	bool _endHovered = false;

	QString _currentMicId;
	QString _currentSpeakerId;
#ifdef Q_OS_WIN
	std::optional<QString> _effectiveSpeakerId;
#endif

	rpl::event_stream<bool> _toggleAudioStream;
	rpl::event_stream<bool> _toggleSpeakerStream;
	rpl::event_stream<bool> _toggleVideoStream;
	rpl::event_stream<> _shareScreenStream;
	rpl::event_stream<> _inviteStream;
	rpl::event_stream<> _participantsStream;
	rpl::event_stream<> _chatStream;
	rpl::event_stream<> _transcriptStream;
	rpl::event_stream<> _whiteboardStream;
	rpl::event_stream<> _pollStream;
	rpl::event_stream<> _danmakuStream;
	rpl::event_stream<QString> _danmakuSendStream;
	rpl::event_stream<bool> _danmakuVisibilityStream;
	rpl::event_stream<> _effectsStream;
	rpl::event_stream<> _copilotStream;
	rpl::event_stream<> _endMeetingStream;
	rpl::event_stream<> _toggleHandStream;
	rpl::event_stream<> _dtmfKeypadStream;
	rpl::event_stream<> _openLogConsoleStream;
	rpl::event_stream<QString> _micDeviceStream;
	rpl::event_stream<QString> _speakerDeviceStream;
	rpl::event_stream<QString> _videoDeviceStream;
	rpl::event_stream<livekit::SimulateScenarioType> _simulateScenarioStream;
	rpl::event_stream<> _startLocalRecordingStream;
	rpl::event_stream<> _pauseLocalRecordingStream;
	rpl::event_stream<> _resumeLocalRecordingStream;
	rpl::event_stream<> _stopLocalRecordingStream;
	QString _currentCameraPath;
	cohavora::media::LocalRecordingState _localRecordingState =
		cohavora::media::LocalRecordingState::Idle;
	int _localRecordingElapsedSeconds = 0;
	bool _localRecordingAvailable = false;
	bool _handRaised = false;
	bool _e2eeActive = false;
	bool _inRecovery = false;
};

} // namespace MeetingUI
