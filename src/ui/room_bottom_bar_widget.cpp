// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/room_bottom_bar_widget.h"
#include "src/ui/detail/meeting_room_helpers.h"
#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"
#include "src/ui/visual_mode.h"
#include "src/ui/share_popup_privacy.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QTimer>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QtGui/QActionGroup>
#else
#include <QtWidgets/QActionGroup>
#endif
#include <QtGui/QContextMenuEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPalette>
#include <QtGui/QShowEvent>
#include <QtWidgets/QAccessibleWidget>
#include <QtWidgets/QApplication>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMenu>
#include <QtWidgets/QToolTip>

#include <algorithm>
#include <cmath>

namespace MeetingUI {
using ColorRole = AppTheme::ColorRole;
using detail::ShowMeetingWarning;
using detail::themeColor;

class BottomBarChromeCanvas final : public QWidget {
public:
	explicit BottomBarChromeCanvas(RoomBottomBarWidget *owner)
		: QWidget(owner), owner_(owner) {
		setObjectName(QStringLiteral("RoomBottomBarChromeCanvas"));
		setAttribute(Qt::WA_TransparentForMouseEvents, true);
		setAttribute(Qt::WA_NoSystemBackground, true);
		setFocusPolicy(Qt::NoFocus);
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		Q_UNUSED(e);
		if (!owner_) return;
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setRenderHint(QPainter::TextAntialiasing);
		owner_->paintChrome(p);
	}

private:
	RoomBottomBarWidget *owner_ = nullptr;
};

namespace {

class BottomBarUiaProxyButton final : public QPushButton {
public:
	explicit BottomBarUiaProxyButton(QWidget *parent)
		: QPushButton(parent) {
		setFlat(true);
		setAutoDefault(false);
		setFocusPolicy(Qt::TabFocus);
		setAttribute(Qt::WA_TransparentForMouseEvents, true);
		setAttribute(Qt::WA_NoSystemBackground, true);
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		Q_UNUSED(e);
		if (!hasFocus()) return;
		QPainter painter(this);
		Style::Primitives::drawFocusRing(painter, QRectF(rect()).adjusted(1, 1, -1, -1),
			9.0, themeColor(ColorRole::Accent));
	}
};

class BottomBarAccessibleDecoration final : public QAccessibleWidget {
public:
	explicit BottomBarAccessibleDecoration(QWidget *widget)
		: QAccessibleWidget(widget, QAccessible::NoRole) {}
	int childCount() const override { return 0; }
	QAccessibleInterface *child(int) const override { return nullptr; }
	int indexOfChild(const QAccessibleInterface *) const override { return -1; }
	QAccessibleInterface *childAt(int, int) const override { return nullptr; }
	QRect rect() const override { return {}; }
	QAccessible::State state() const override {
		QAccessible::State s;
		s.invisible = true;
		return s;
	}
};

void focusToolbarMenu(QMenu *menu) {
	if (!menu || !menu->isVisible()) return;
	for (auto *action : menu->actions()) {
		if (action->isEnabled() && !action->isSeparator()) {
			menu->setActiveAction(action);
			return;
		}
	}
}

QAccessibleInterface *bottomBarDecorationFactory(const QString &, QObject *object) {
	if (auto *canvas = dynamic_cast<BottomBarChromeCanvas *>(object)) {
		return new BottomBarAccessibleDecoration(canvas);
	}
	return nullptr;
}

void ensureBottomBarAccessibleFactory() {
	static const bool installed = [] {
		QAccessible::installFactory(bottomBarDecorationFactory);
		return true;
	}();
	Q_UNUSED(installed);
}

// The popup owns only a cancellable subscription, never a native driver job.
// Even cached results are queued so no action is populated before popup().
template <typename Discovery, typename Apply>
void loadDeviceMenu(QMenu *menu, Discovery &discovery, Apply apply) {
    auto gate = OpenMeeting::QtCallbackGate<QMenu>::Create(menu);
    auto request = std::make_shared<typename Discovery::Request>();
    QObject::connect(menu, &QMenu::aboutToHide, menu, [gate, request] {
        gate->Revoke();
        request->reset();
    });
    QTimer::singleShot(0, menu, [&discovery, gate, request, apply = std::move(apply)] {
        if (!gate->active()) return;
        *request = discovery.request([gate, apply](const auto &result) {
            gate->Post([apply, result](QMenu *target) {
                // Discovery replaces the loading rows. Keep the selected command
                // or endpoint, never the former ordinal of the action.
                const auto *active = target->activeAction();
                const auto id = active ? active->data() : QVariant();
                const auto text = active ? active->text() : QString();
                const QPointer<QMenu> guard(target);
                apply(*target, result);
                if (!guard || !guard->isVisible() || text.isEmpty()) return;
                for (auto *action : guard->actions()) {
                    if (!action->isEnabled() || action->isSeparator()) continue;
                    if (id.isValid() ? action->data() == id : !action->data().isValid() && action->text() == text) {
                        guard->setActiveAction(action);
                        break;
                    }
                }
            });
        });
    });
}

#if COHAVORA_SHOW_CONSOLE_BUTTON
template <typename OnTrigger>
void populateSimulateScenarioActions(QMenu *targetMenu, QObject *receiver, OnTrigger &&onTrigger) {
	if (!targetMenu) return;
	struct ScenarioEntry {
		QString name;
		livekit::SimulateScenarioType type;
	};
	const std::vector<ScenarioEntry> entries = {
		{ QCoreApplication::translate("MeetingUI", "Signal reconnect"), livekit::SimulateScenarioType::SignalReconnect },
		{ QCoreApplication::translate("MeetingUI", "Full reconnect"), livekit::SimulateScenarioType::FullReconnect },
		{ QCoreApplication::translate("MeetingUI", "Speaker update"), livekit::SimulateScenarioType::SpeakerUpdate },
		{ QCoreApplication::translate("MeetingUI", "Node failure"), livekit::SimulateScenarioType::NodeFailure },
		{ QCoreApplication::translate("MeetingUI", "Server migration"), livekit::SimulateScenarioType::Migration },
		{ QCoreApplication::translate("MeetingUI", "Server disconnect"), livekit::SimulateScenarioType::ServerLeave },
		{ QCoreApplication::translate("MeetingUI", "Switch ICE candidate"), livekit::SimulateScenarioType::SwitchCandidate },
		{ QCoreApplication::translate("MeetingUI", "Rotate E2EE key"), livekit::SimulateScenarioType::E2eeKeyRatchet },
		{ QCoreApplication::translate("MeetingUI", "Update participant name"), livekit::SimulateScenarioType::ParticipantName },
		{ QCoreApplication::translate("MeetingUI", "Update participant metadata"), livekit::SimulateScenarioType::ParticipantMetadata },
		{ QCoreApplication::translate("MeetingUI", "Clear simulation"), livekit::SimulateScenarioType::Clear }
	};
	for (const auto &entry : entries) {
		QAction *act = targetMenu->addAction(entry.name);
		QObject::connect(act, &QAction::triggered, receiver, [onTrigger, type = entry.type] {
			onTrigger(type);
		});
	}
}
#endif

constexpr int kBottomBarHeight = 72;
constexpr int kBottomBarPadding = 12;
constexpr int kBottomBarGap = 6;
constexpr int kBottomBarEndWidth = 88;
constexpr int kBottomBarPreferredToolWidth = 76;

QString formatRecordingDuration(int totalSeconds) {
    const int safeSeconds = std::max(0, totalSeconds);
    const int hours = safeSeconds / 3600;
    const int mins = (safeSeconds % 3600) / 60;
    const int secs = safeSeconds % 60;
    if (hours > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(hours, 2, 10, QLatin1Char('0'))
            .arg(mins, 2, 10, QLatin1Char('0'))
            .arg(secs, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2")
        .arg(mins, 2, 10, QLatin1Char('0'))
        .arg(secs, 2, 10, QLatin1Char('0'));
}

} // namespace

RoomBottomBarWidget::RoomBottomBarWidget(QWidget *parent)
	: Ui::RpWidget(parent) {
	ensureBottomBarAccessibleFactory();
	Style::setSurfaceRole(*this, Style::SurfaceRole::Toolbar);
	AppTheme::observeChanges(*this, [this] {
		updateDanmakuInputStyle();
		update();
	});
	setMinimumHeight(kBottomBarHeight);
	setMouseTracking(true);
	setAttribute(Qt::WA_OpaquePaintEvent, false);
	_chromeCanvas = new BottomBarChromeCanvas(this);

	const auto accessibleTool = [this](const char *id, const QString &name) {
		auto *button = new BottomBarUiaProxyButton(this);
		button->setObjectName(QString::fromLatin1(id));
		button->setAccessibleName(name);
		button->installEventFilter(this);
		return button;
	};
	_uiaParticipants = accessibleTool("meetingParticipants", QCoreApplication::translate("MeetingUI", "Participants"));
	_uiaChat = accessibleTool("meetingChat", QCoreApplication::translate("MeetingUI", "Chat"));
	_uiaTranscript = accessibleTool("meetingTranscript", QCoreApplication::translate("MeetingUI", "Transcript"));
	_uiaWhiteboard = accessibleTool("meetingWhiteboard", QCoreApplication::translate("MeetingUI", "Whiteboard"));
	_uiaPoll = accessibleTool("meetingPoll", QCoreApplication::translate("MeetingUI", "Polls"));
	_uiaPoll->hide();
	_danmakuInput = new QLineEdit(this);
	_danmakuInput->setObjectName(QStringLiteral("meetingDanmakuInput"));
	_danmakuInput->setAccessibleName(QCoreApplication::translate("MeetingUI", "Send Danmaku"));
	_danmakuInput->setMaxLength(80);
	_danmakuInput->setFrame(true);
	Style::setSurfaceRole(*_danmakuInput, Style::SurfaceRole::InputField);
	Style::setSizeVariant(*_danmakuInput, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_danmakuInput, Style::TypographyRole::Caption);
	{
		QFont inputFont(QStringLiteral("Microsoft YaHei"));
		inputFont.setPixelSize(12);
		_danmakuInput->setFont(inputFont);
	}
	connect(_danmakuInput, &QLineEdit::returnPressed, this, [this] { submitInlineDanmaku(); });
	connect(_danmakuInput, &QLineEdit::textChanged, this, [this] { update(); });
	updateDanmakuInputStyle();
	updateDanmakuInputState();

	_uiaDanmaku = accessibleTool("meetingDanmaku", QCoreApplication::translate("MeetingUI", "Send Danmaku"));
	_uiaDanmakuVisibility = accessibleTool(
		"meetingDanmakuVisibility",
		_danmakuVisible
			? QCoreApplication::translate("MeetingUI", "Hide Danmaku")
			: QCoreApplication::translate("MeetingUI", "Show Danmaku"));
	_uiaDanmakuVisibility->setCheckable(true);
	_uiaDanmakuVisibility->setChecked(_danmakuVisible);
	_uiaEffects = accessibleTool("meetingEffects", QCoreApplication::translate("MeetingUI", "Beauty & Video Effects"));
	_uiaEffects->hide();
	_uiaCopilot = accessibleTool("meetingCopilot", QCoreApplication::translate("MeetingUI", "Copilot"));
	_uiaAudio = accessibleTool("meetingMicrophone", QCoreApplication::translate("MeetingUI", "Microphone"));
	_uiaSpeaker = accessibleTool("meetingSpeaker", QCoreApplication::translate("MeetingUI", "Speaker"));
	_uiaVideo = accessibleTool("meetingCamera", QCoreApplication::translate("MeetingUI", "Camera"));
	_uiaShare = accessibleTool("meetingShareScreen", QCoreApplication::translate("MeetingUI", "Share Screen"));
	_uiaInvite = accessibleTool("meetingInvite", QCoreApplication::translate("MeetingUI", "Invite"));
	_uiaMore = accessibleTool("meetingMore", QCoreApplication::translate("MeetingUI", "More"));
	_uiaEnd = accessibleTool("meetingLeave", QCoreApplication::translate("MeetingUI", "Leave Meeting"));
	QWidget *previous = _danmakuInput;
	for (auto *button : {_uiaDanmaku, _uiaDanmakuVisibility, _uiaAudio, _uiaSpeaker, _uiaVideo,
			_uiaShare, _uiaWhiteboard, _uiaInvite, _uiaMore, _uiaParticipants, _uiaChat,
			_uiaTranscript, _uiaCopilot, _uiaEnd}) {
		QWidget::setTabOrder(previous, button);
		previous = button;
	}
	for (auto *button : {_uiaAudio, _uiaSpeaker, _uiaVideo, _uiaDanmaku}) {
		button->setAccessibleDescription(
			QCoreApplication::translate("MeetingUI", "More actions") + QStringLiteral(" (Shift+F10)"));
	}
	for (auto *button : {_uiaAudio, _uiaSpeaker, _uiaVideo, _uiaShare}) button->setCheckable(true);
	_uiaAudio->setChecked(!_audioMuted);
	_uiaSpeaker->setChecked(!_speakerMuted);
	_uiaVideo->setChecked(_videoEnabled);
	connect(_uiaInvite, &QPushButton::clicked, this, [this] { _inviteStream.fire({}); });
	connect(_uiaMore, &QPushButton::clicked, this, [this] {
		if (!moreControlEnabled()) return;
		const QPointer<RoomBottomBarWidget> self(this);
		showMoreMenu(_uiaMore->mapToGlobal(QPoint(0, -10)));
		if (self) focusToolbarMenu(_deviceMenu);
	});
	connect(_uiaParticipants, &QPushButton::clicked, this, [this] { _participantsStream.fire({}); });
	connect(_uiaChat, &QPushButton::clicked, this, [this] { _chatStream.fire({}); });
	connect(_uiaTranscript, &QPushButton::clicked, this, [this] { _transcriptStream.fire({}); });
	connect(_uiaWhiteboard, &QPushButton::clicked, this, [this] { _whiteboardStream.fire({}); });
	connect(_uiaPoll, &QPushButton::clicked, this, [this] { _pollStream.fire({}); });
	connect(_uiaDanmaku, &QPushButton::clicked, this, [this] { submitInlineDanmaku(); });
	connect(_uiaDanmakuVisibility, &QPushButton::toggled, this, [this](bool visible) {
		if (visible == _danmakuVisible) {
			return;
		}
		_danmakuVisibilityStream.fire(static_cast<bool>(visible));
	});
	connect(_uiaEffects, &QPushButton::clicked, this, [this] { _effectsStream.fire({}); });
	connect(_uiaCopilot, &QPushButton::clicked, this, [this] { _copilotStream.fire({}); });
	// Qt 5's accessibility Toggle action calls QAbstractButton::toggle(),
	// which emits toggled but not clicked. Commit the same business action for
	// UIA and ordinary activation. State projection updates the model first,
	// so its setChecked() notification must not submit another action.
	const auto bindToggle = [this](QPushButton *button, ToggleIntent &intent, auto projected, auto apply) {
		connect(button, &QPushButton::toggled, this, [this, button, &intent, projected, apply](bool checked) {
			// Returning to the projected state also cancels an earlier press.
			const auto revision = ++intent.revision;
			intent.pending = checked != projected();
			if (!intent.pending) return;
			// UIA enters synchronously through COM. Delay device and dialog work.
			QMetaObject::invokeMethod(this, [button, &intent, revision, checked, projected, apply] {
				if (revision != intent.revision) return;
				intent.pending = false;
				if (button->isChecked() != checked || !button->isEnabled()) return;
				if (checked != projected()) apply();
			}, Qt::QueuedConnection);
		});
	};
	bindToggle(_uiaAudio, _audioIntent, [this] { return !_audioMuted; }, [this] { toggleAudio(); });
	bindToggle(_uiaSpeaker, _speakerIntent, [this] { return !_speakerMuted; }, [this] { toggleSpeaker(); });
	bindToggle(_uiaVideo, _videoIntent, [this] { return _videoEnabled; }, [this] { toggleVideo(); });
	bindToggle(_uiaShare, _shareIntent, [this] { return canStopScreenShare(); }, [this] {
		if (screenShareControlEnabled()) _shareScreenStream.fire({});
	});
	connect(_uiaEnd, &QPushButton::clicked, this, [this] { _endMeetingStream.fire({}); });
}

void RoomBottomBarWidget::setAudioMuted(bool muted) {
	cancelDeviceAction(DeviceKind::Microphone);
	const bool changed = _audioMuted != muted;
	_audioMuted = muted;
	_uiaAudio->setEnabled(!_inRecovery);
	_audioIntent.project(_uiaAudio, !muted, changed);
	_uiaAudio->setAccessibleName(QCoreApplication::translate("MeetingUI", muted ? "Unmute" : "Mute"));
	update();
}

void RoomBottomBarWidget::setSpeakerMuted(bool muted) {
	cancelDeviceAction(DeviceKind::Speaker);
	const bool changed = _speakerMuted != muted;
	_speakerMuted = muted;
	_uiaSpeaker->setEnabled(!_inRecovery);
	_speakerIntent.project(_uiaSpeaker, !muted, changed);
	_uiaSpeaker->setAccessibleName(QCoreApplication::translate("MeetingUI", muted ? "Enable Speaker" : "Speaker"));
	update();
	if (changed) retireDeviceMenu("meetingSpeakerDeviceMenu");
}

void RoomBottomBarWidget::setVideoEnabled(bool enabled) {
	cancelDeviceAction(DeviceKind::Camera);
	const bool changed = _videoEnabled != enabled;
	_videoEnabled = enabled;
	_uiaVideo->setEnabled(!_inRecovery);
	_videoIntent.project(_uiaVideo, enabled, changed);
	_uiaVideo->setAccessibleName(QCoreApplication::translate("MeetingUI", enabled ? "Stop Video" : "Start Video"));
	update();
	if (changed) retireDeviceMenu("meetingCameraDeviceMenu");
}

void RoomBottomBarWidget::setScreenShareState(livekit::ScreenShareState state) {
	setScreenShareRunState(state, 0);
}

void RoomBottomBarWidget::setScreenShareRunState(livekit::ScreenShareState state, quint64 runId) {
	const bool wasStoppable = canStopScreenShare();
	const bool stateChanged = _screenShareState != state;
	const bool runChanged = _screenShareRunId != runId;
	_screenShareState = state;
	_screenShareRunId = runId;
	// A stop survives e.g. Starting -> Active only for the same known run.
	const bool sameStop = runId && wasStoppable && canStopScreenShare();
	_shareIntent.project(_uiaShare, canStopScreenShare(), runChanged || (stateChanged && !sameStop));
	_uiaShare->setAccessibleName(QCoreApplication::translate("MeetingUI",
		canStopScreenShare() ? "Stop Sharing" : "Share Screen"));
	_uiaShare->setEnabled(screenShareControlEnabled());
	update();
}

void RoomBottomBarWidget::setScreenShareAvailable(bool available) {
	_screenShareAvailable = available;
	if (!screenShareControlEnabled()) _shareIntent.project(_uiaShare, canStopScreenShare(), true);
#ifndef Q_OS_WIN
    _uiaShare->setToolTip(QCoreApplication::translate("MeetingUI", available
        ? "Choose a screen or window in the system picker. Video only."
        : "Screen sharing is unavailable in this desktop session."));
#endif
	_uiaShare->setEnabled(screenShareControlEnabled());
	update();
}

void RoomBottomBarWidget::setWhiteboardHasContent(bool hasContent) {
	if (_whiteboardHasContent == hasContent) return;
	_whiteboardHasContent = hasContent;
	update();
}

void RoomBottomBarWidget::cancelDeviceAction(DeviceKind kind) {
    auto &pending = _pendingDeviceActions[static_cast<std::size_t>(kind)];
    if (pending.callbacks) pending.callbacks->Revoke();
    pending = {};
}

void RoomBottomBarWidget::requestDeviceEnable(DeviceKind kind) {
    if (_inRecovery) return;
    auto &pending = _pendingDeviceActions[static_cast<std::size_t>(kind)];
    if (pending.callbacks) return;
    auto gate = OpenMeeting::QtCallbackGate<RoomBottomBarWidget>::Create(this);
    pending.callbacks = gate;
    if (kind == DeviceKind::Microphone) {
        _uiaAudio->setChecked(!_audioMuted);
        _uiaAudio->setEnabled(false);
    } else if (kind == DeviceKind::Speaker) {
        _uiaSpeaker->setChecked(!_speakerMuted);
        _uiaSpeaker->setEnabled(false);
    } else if (kind == DeviceKind::Camera) {
        _uiaVideo->setChecked(_videoEnabled);
        _uiaVideo->setEnabled(false);
    }
    const auto complete = [gate, kind](bool available) {
        gate->Post([kind, available](RoomBottomBarWidget *bar) {
            bar->cancelDeviceAction(kind);
            if (bar->_inRecovery) return;
            if (kind == DeviceKind::Microphone) bar->_uiaAudio->setEnabled(true);
            if (kind == DeviceKind::Speaker) bar->_uiaSpeaker->setEnabled(true);
            if (kind == DeviceKind::Camera) bar->_uiaVideo->setEnabled(true);
            if (!available) {
                const bool camera = kind == DeviceKind::Camera;
                const bool speaker = kind == DeviceKind::Speaker;
                ShowMeetingWarning(bar,
                    camera ? "meetingCameraUnavailable" : speaker ? "meetingSpeakerUnavailable" : "meetingMicrophoneUnavailable",
                    camera ? "meetingCameraUnavailableDismiss" : speaker ? "meetingSpeakerUnavailableDismiss" : "meetingMicrophoneUnavailableDismiss",
                    QCoreApplication::translate("MeetingUI", camera ? "Camera Unavailable" : speaker ? "Speaker Unavailable" : "Microphone Unavailable"),
                    QCoreApplication::translate("MeetingUI", camera ? "No camera device is available. Video cannot be enabled." : speaker ?
                        "No speaker output device is available. The speaker cannot be enabled." :
                        "No microphone input device is available. The microphone cannot be enabled."));
                return;
            }
            if (kind == DeviceKind::Camera) {
                bar->setVideoEnabled(true);
                bar->_toggleVideoStream.fire_copy(true);
            } else if (kind == DeviceKind::Microphone) {
                bar->setAudioMuted(false);
                bar->_toggleAudioStream.fire_copy(false);
            } else {
                bar->setSpeakerMuted(false);
                bar->_toggleSpeakerStream.fire_copy(false);
            }
        });
    };
    if (kind == DeviceKind::Camera) {
        auto &discovery = _cameraDiscovery ? *_cameraDiscovery : CameraDeviceDiscovery::Instance();
        pending.subscription = discovery.request([complete](const auto &result) {
            complete(result.succeeded && std::any_of(result.devices->begin(), result.devices->end(),
                [](const auto &device) { return !device.path.empty(); }));
        });
    } else {
        auto &discovery = kind == DeviceKind::Speaker
            ? (_speakerDiscovery ? *_speakerDiscovery : SpeakerDeviceDiscovery())
            : (_microphoneDiscovery ? *_microphoneDiscovery : MicrophoneDeviceDiscovery());
        pending.subscription = discovery.request([complete](const auto &result) {
            complete(result.succeeded && std::any_of(result.devices->begin(), result.devices->end(),
                [](const auto &device) { return !device.id.empty(); }));
        });
    }
}

void RoomBottomBarWidget::toggleAudio() {
    if (_inRecovery) { _uiaAudio->setChecked(!_audioMuted); return; }
    if (_audioMuted) { requestDeviceEnable(DeviceKind::Microphone); return; }
    setAudioMuted(true);
    _toggleAudioStream.fire_copy(true);
}

void RoomBottomBarWidget::toggleVideo() {
    if (_inRecovery) { _uiaVideo->setChecked(_videoEnabled); return; }
    if (!_videoEnabled) { requestDeviceEnable(DeviceKind::Camera); return; }
    setVideoEnabled(false);
    _toggleVideoStream.fire_copy(false);
}

void RoomBottomBarWidget::toggleSpeaker() {
    if (_inRecovery) { _uiaSpeaker->setChecked(!_speakerMuted); return; }
    if (_speakerMuted) { requestDeviceEnable(DeviceKind::Speaker); return; }
    setSpeakerMuted(true);
    _toggleSpeakerStream.fire_copy(true);
}

void RoomBottomBarWidget::cancelQueuedToggles(bool keepShareStop) {
	_audioIntent.project(_uiaAudio, !_audioMuted, true);
	_speakerIntent.project(_uiaSpeaker, !_speakerMuted, true);
	_videoIntent.project(_uiaVideo, _videoEnabled, true);
	_shareIntent.project(_uiaShare, canStopScreenShare(), !(keepShareStop && canStopScreenShare()));
}

void RoomBottomBarWidget::hideEvent(QHideEvent *event) {
    cancelQueuedToggles();
    for (auto kind : {DeviceKind::Microphone, DeviceKind::Speaker, DeviceKind::Camera}) cancelDeviceAction(kind);
    retireDeviceMenu();
    if (_uiaAudio) _uiaAudio->setEnabled(!_inRecovery);
    if (_uiaSpeaker) _uiaSpeaker->setEnabled(!_inRecovery);
    if (_uiaVideo) _uiaVideo->setEnabled(!_inRecovery);
    Ui::RpWidget::hideEvent(event);
}

void RoomBottomBarWidget::setParticipantCount(int count) {
	_participantCount = count;
	update();
}

void RoomBottomBarWidget::setRaisedHandCount(int count) {
	if (_raisedHandCount != count) {
		_raisedHandCount = count;
		update();
	}
}

void RoomBottomBarWidget::setChatUnreadCount(int count) {
	_chatUnreadCount = count;
	update();
}

void RoomBottomBarWidget::setTranscriptActive(bool active) {
	if (_transcriptActive != active) {
		_transcriptActive = active;
		update();
	}
}

void RoomBottomBarWidget::setActiveSidebar(int sidebarId) {
	if (_activeSidebarId != sidebarId) {
		_activeSidebarId = sidebarId;
		update();
	}
}

void RoomBottomBarWidget::setLocalRecordingState(
		cohavora::media::LocalRecordingState state,
		int elapsedSeconds) {
	const int clampedSeconds = std::max(0, elapsedSeconds);
	if (_localRecordingState == state && _localRecordingElapsedSeconds == clampedSeconds) {
		return;
	}
	_localRecordingState = state;
	_localRecordingElapsedSeconds = clampedSeconds;
	_uiaMore->setEnabled(moreControlEnabled());
	update();
}

void RoomBottomBarWidget::setLocalRecordingAvailable(bool available) {
	if (_localRecordingAvailable == available) {
		return;
	}
	_localRecordingAvailable = available;
	update();
}

void RoomBottomBarWidget::setHandRaised(bool raised) {
	if (_handRaised == raised) {
		return;
	}
	_handRaised = raised;
	update();
	retireDeviceMenu("meetingMoreMenu");
}

void RoomBottomBarWidget::setE2eeActive(bool active) {
	if (_e2eeActive == active) {
		return;
	}
	_e2eeActive = active;
	update();
}

void RoomBottomBarWidget::setPollUnvotedCount(int count) {
	const int normalized = std::max(0, count);
	if (_pollUnvotedCount == normalized) {
		return;
	}
	_pollUnvotedCount = normalized;
	update();
}

void RoomBottomBarWidget::setDanmakuVisible(bool visible) {
	if (_danmakuVisible == visible) {
		return;
	}
	_danmakuVisible = visible;
	if (_uiaDanmakuVisibility) {
		const QSignalBlocker blocker(_uiaDanmakuVisibility);
		_uiaDanmakuVisibility->setChecked(visible);
		_uiaDanmakuVisibility->setAccessibleName(visible
			? QCoreApplication::translate("MeetingUI", "Hide Danmaku")
			: QCoreApplication::translate("MeetingUI", "Show Danmaku"));
	}
	update();
}

void RoomBottomBarWidget::setDanmakuComposerOpen(bool open) {
	if (_danmakuComposerOpen == open) {
		return;
	}
	_danmakuComposerOpen = open;
	update();
}

void RoomBottomBarWidget::setDanmakuPolicyState(bool enabled, bool hostOnly) {
	if (_danmakuPolicyEnabled == enabled && _danmakuHostOnly == hostOnly) {
		return;
	}
	_danmakuPolicyEnabled = enabled;
	_danmakuHostOnly = hostOnly;
	updateDanmakuInputState();
	update();
}

void RoomBottomBarWidget::setDanmakuLocalAuthority(bool isAuthority) {
	if (_danmakuLocalIsAuthority == isAuthority) {
		return;
	}
	_danmakuLocalIsAuthority = isAuthority;
	updateDanmakuInputState();
	update();
}

void RoomBottomBarWidget::showDanmakuHint(const QString &hint) {
	if (hint.trimmed().isEmpty()) {
		return;
	}
	QWidget *anchor = _danmakuInput ? static_cast<QWidget *>(_danmakuInput) : static_cast<QWidget *>(this);
	const QPoint pos = anchor->mapToGlobal(QPoint(anchor->width() / 2, -6));
	QToolTip::showText(pos, hint, anchor, anchor->rect(), 2500);
}

bool RoomBottomBarWidget::canSendInlineDanmaku() const {
	return !_inRecovery && _danmakuPolicyEnabled && (!_danmakuHostOnly || _danmakuLocalIsAuthority);
}

void RoomBottomBarWidget::updateDanmakuInputState() {
	const bool enabled = canSendInlineDanmaku();
	if (_danmakuInput) {
		_danmakuInput->setEnabled(enabled);
		if (!_danmakuPolicyEnabled) {
			_danmakuInput->setPlaceholderText(
				QCoreApplication::translate("MeetingUI", "Danmaku disabled by host"));
		} else if (_danmakuHostOnly && !_danmakuLocalIsAuthority) {
			_danmakuInput->setPlaceholderText(
				QCoreApplication::translate("MeetingUI", "Host Only"));
		} else {
			_danmakuInput->setPlaceholderText(
				QCoreApplication::translate("MeetingUI", "Send Danmaku"));
		}
	}
	if (_uiaDanmaku) {
		_uiaDanmaku->setEnabled(enabled);
	}
}

void RoomBottomBarWidget::updateDanmakuInputStyle() {
	if (!_danmakuInput) {
		return;
	}
	QPalette pal = _danmakuInput->palette();
	pal.setColor(QPalette::Base, themeColor(ColorRole::SurfaceAlt));
	pal.setColor(QPalette::Window, themeColor(ColorRole::SurfaceAlt));
	pal.setColor(QPalette::Text, themeColor(ColorRole::Text));
	pal.setColor(QPalette::Disabled, QPalette::Text, themeColor(ColorRole::TextMuted));
	pal.setColor(QPalette::PlaceholderText, themeColor(ColorRole::TextSecondary));
	_danmakuInput->setPalette(pal);
	if (auto *s = _danmakuInput->style()) {
		s->unpolish(_danmakuInput);
		s->polish(_danmakuInput);
	}
	_danmakuInput->update();
}

void RoomBottomBarWidget::submitInlineDanmaku() {
	if (!canSendInlineDanmaku()) {
		if (!_danmakuPolicyEnabled) {
			showDanmakuHint(QCoreApplication::translate("MeetingUI", "Danmaku is disabled by host"));
		} else if (_danmakuHostOnly && !_danmakuLocalIsAuthority) {
			showDanmakuHint(QCoreApplication::translate("MeetingUI", "Only host can send danmaku"));
		}
		return;
	}
	if (!_danmakuInput) {
		_danmakuStream.fire({});
		return;
	}
	const QString trimmed = _danmakuInput->text().trimmed();
	if (trimmed.isEmpty()) {
		_danmakuInput->setFocus(Qt::OtherFocusReason);
		return;
	}
	_danmakuInput->clear();
	_danmakuSendStream.fire(QString(trimmed));
}

void RoomBottomBarWidget::setEffectsActive(bool active) {
	if (_effectsActive == active) {
		return;
	}
	_effectsActive = active;
	update();
}

void RoomBottomBarWidget::setInRecovery(bool inRecovery) {
	if (_inRecovery == inRecovery) return;
	_inRecovery = inRecovery;
	cancelQueuedToggles(/*keepShareStop=*/true);
	retireDeviceMenu();
    if (inRecovery) {
        for (auto kind : {DeviceKind::Microphone, DeviceKind::Speaker, DeviceKind::Camera}) cancelDeviceAction(kind);
    }
	for (auto *button : {_uiaParticipants, _uiaChat, _uiaTranscript, _uiaWhiteboard, _uiaPoll, _uiaDanmaku,
			_uiaDanmakuVisibility, _uiaEffects, _uiaCopilot, _uiaAudio, _uiaSpeaker, _uiaVideo, _uiaInvite})
		button->setEnabled(!inRecovery);
	_uiaMore->setEnabled(moreControlEnabled());
	_uiaShare->setEnabled(screenShareControlEnabled());
	updateDanmakuInputState();
	update();
}

int RoomBottomBarWidget::heightForWidth(int width) const {
	Q_UNUSED(width);
	return kBottomBarHeight;
}

void RoomBottomBarWidget::resizeEvent(QResizeEvent *e) {
	Q_UNUSED(e);
	const int w = width();
	const int h = height();

	// 5 floating pill island docks (Danmaku / Media / Collaboration / Sidebars / Leave) blended with Stage background
	_toolItems = {
		// Group 0: Danmaku (Input + Send PaperPlane + Show/Hide Eye)
		{ 15, QCoreApplication::translate("MeetingUI", "Send Danmaku"), QCoreApplication::translate("MeetingUI", "Send Danmaku"), QRect(), false },
		{ 12, QCoreApplication::translate("MeetingUI", "Send Danmaku"), QCoreApplication::translate("MeetingUI", "Send Danmaku"), QRect(), false },
		{ 13, QCoreApplication::translate("MeetingUI", "Show Danmaku"), QCoreApplication::translate("MeetingUI", "Hide Danmaku"), QRect(), false },
		// Group 1: Media
		{ 1, QCoreApplication::translate("MeetingUI", "Unmute"), QCoreApplication::translate("MeetingUI", "Mute"), QRect(), true },
		{ 11, QCoreApplication::translate("MeetingUI", "Enable Speaker"), QCoreApplication::translate("MeetingUI", "Speaker"), QRect(), true },
		{ 2, QCoreApplication::translate("MeetingUI", "Start Video"), QCoreApplication::translate("MeetingUI", "Stop Video"), QRect(), true },
		// Group 2: Collaboration
		{ 3, QCoreApplication::translate("MeetingUI", "Share Screen"), QCoreApplication::translate("MeetingUI", "Share Screen"), QRect(), false },
		{ 7, QCoreApplication::translate("MeetingUI", "Whiteboard"), QCoreApplication::translate("MeetingUI", "Whiteboard"), QRect(), false },
		{ 4, QCoreApplication::translate("MeetingUI", "Invite"), QCoreApplication::translate("MeetingUI", "Invite"), QRect(), false },
		{ 10, QCoreApplication::translate("MeetingUI", "More"), QCoreApplication::translate("MeetingUI", "More"), QRect(), false },
		// Group 3: Sidebars
		{ 5, QCoreApplication::translate("MeetingUI", "Participants (%1)").arg(_participantCount), QCoreApplication::translate("MeetingUI", "Participants (%1)").arg(_participantCount), QRect(), false },
		{ 6, QCoreApplication::translate("MeetingUI", "Chat"), QCoreApplication::translate("MeetingUI", "Chat"), QRect(), false },
		{ 9, QCoreApplication::translate("MeetingUI", "Transcript"), QCoreApplication::translate("MeetingUI", "Transcript"), QRect(), false },
		{ 8, QCoreApplication::translate("MeetingUI", "Copilot"), QCoreApplication::translate("MeetingUI", "Copilot"), QRect(), false },
	};

	constexpr int dockH = 46;
	constexpr int btnH = 34;
	constexpr int groupPad = 6;
	constexpr int itemGap = 4;
	constexpr int groupGap = 10;
	const int dockY = (h - dockH) / 2;
	const int btnY = dockY + (dockH - btnH) / 2;

	const auto widthForItem = [](int id, bool compact) -> int {
		switch (id) {
		case 15: return compact ? 96 : 148;
		case 12: return 34;
		case 13: return 34;
		case 1: return compact ? 52 : 88;
		case 11: return compact ? 42 : 48;
		case 2: return compact ? 52 : 88;
		case 3: return compact ? 44 : 84;
		case 7: return compact ? 38 : 68;
		case 14: return 38;
		case 4: return compact ? 38 : 64;
		case 10: return 32;
		case 5: return compact ? 50 : 60;
		case 6: return 38;
		case 9: return 38;
		case 8: return compact ? 46 : 62;
		default: return 40;
		}
	};

	const auto computeTotal = [&](bool compact) -> int {
		int sum = 0;
		for (const auto &it : _toolItems) sum += widthForItem(it.id, compact);
		sum += std::max(0, static_cast<int>(_toolItems.size()) - 4) * itemGap + 4 * (groupPad * 2);
		sum += (compact ? 56 : 86);
		sum += 4 * groupGap;
		return sum;
	};

	_compactDockLabels = (w - 24) < computeTotal(false);
	const int desiredTotal = computeTotal(_compactDockLabels);
	const int availW = std::max(240, w - 24);
	const qreal scale = desiredTotal > availW ? (static_cast<qreal>(availW) / desiredTotal) : 1.0;

	const auto scaledW = [scale](int v) { return std::max(26, static_cast<int>(std::round(v * scale))); };
	const int scaledGap = std::max(2, static_cast<int>(std::round(itemGap * scale)));
	const int scaledGroupGap = std::max(4, static_cast<int>(std::round(groupGap * scale)));
	const int scaledPad = std::max(4, static_cast<int>(std::round(groupPad * scale)));

	constexpr std::array<std::pair<size_t, size_t>, 4> groupRanges = {{
		{ 0, 3 }, { 3, 6 }, { 6, 10 }, { 10, 14 }
	}};
	std::array<int, 4> groupWidths{};
	int totalW = 0;
	for (size_t g = 0; g < 4; ++g) {
		int gw = scaledPad * 2;
		for (size_t i = groupRanges[g].first; i < groupRanges[g].second; ++i) {
			gw += scaledW(widthForItem(_toolItems[i].id, _compactDockLabels));
			if (i + 1 < groupRanges[g].second) gw += scaledGap;
		}
		groupWidths[g] = gw;
		totalW += gw;
	}
	const int endW = scaledW(_compactDockLabels ? 56 : 86);
	totalW += endW + 4 * scaledGroupGap;

	int cursorX = std::max(12, (w - totalW) / 2);
	for (size_t g = 0; g < 4; ++g) {
		_dockGroupRects[g] = QRect(cursorX, dockY, groupWidths[g], dockH);
		int ix = cursorX + scaledPad;
		for (size_t i = groupRanges[g].first; i < groupRanges[g].second; ++i) {
			const int iw = scaledW(widthForItem(_toolItems[i].id, _compactDockLabels));
			_toolItems[i].rect = QRect(ix, btnY, iw, btnH);
			switch (_toolItems[i].id) {
			case 15: if (_danmakuInput) _danmakuInput->setGeometry(_toolItems[i].rect); break;
			case 12: _uiaDanmaku->setGeometry(_toolItems[i].rect); break;
			case 13: _uiaDanmakuVisibility->setGeometry(_toolItems[i].rect); break;
			case 1: _uiaAudio->setGeometry(_toolItems[i].rect); break;
			case 11: _uiaSpeaker->setGeometry(_toolItems[i].rect); break;
			case 2: _uiaVideo->setGeometry(_toolItems[i].rect); break;
			case 3: _uiaShare->setGeometry(_toolItems[i].rect); break;
			case 4: _uiaInvite->setGeometry(_toolItems[i].rect); break;
			case 10: _uiaMore->setGeometry(_toolItems[i].rect); break;
			case 5: _uiaParticipants->setGeometry(_toolItems[i].rect); break;
			case 6: _uiaChat->setGeometry(_toolItems[i].rect); break;
			case 9: _uiaTranscript->setGeometry(_toolItems[i].rect); break;
			case 7: _uiaWhiteboard->setGeometry(_toolItems[i].rect); break;
			case 14: _uiaEffects->setGeometry(_toolItems[i].rect); break;
			case 8: _uiaCopilot->setGeometry(_toolItems[i].rect); break;
			default: break;
			}
			ix += iw + scaledGap;
		}
		cursorX += groupWidths[g] + scaledGroupGap;
	}

	_endMeetingRect = QRect(cursorX, dockY, endW, dockH);
	_uiaEnd->setGeometry(_endMeetingRect);
	syncChromeLayer();
}

void RoomBottomBarWidget::showEvent(QShowEvent *e) {
	Ui::RpWidget::showEvent(e);
	syncChromeLayer();
}

void RoomBottomBarWidget::syncChromeLayer() {
	if (!_chromeCanvas) return;
	_chromeCanvas->setGeometry(rect());
	_chromeCanvas->lower();
	if (auto *bg = findChild<QWidget *>(QStringLiteral("cohavoraEffectBackground"), Qt::FindDirectChildrenOnly)) {
		bg->lower();
	}
	_chromeCanvas->update();
}

void RoomBottomBarWidget::paintEvent(QPaintEvent *e) {
	Q_UNUSED(e);
	const bool roomFxOn = AppTheme::inMeetingVisualEffectsEnabled()
		&& AppTheme::visualMode() != AppTheme::VisualMode::Simple;
	if (roomFxOn) {
		if (const auto *bg = findChild<QWidget *>(
				QStringLiteral("cohavoraEffectBackground"), Qt::FindDirectChildrenOnly);
			bg && bg->isVisible()) {
			return;
		}
	}
	QPainter p(this);
	p.fillRect(rect(), themeColor(ColorRole::Stage));
}

void RoomBottomBarWidget::paintChrome(QPainter &p) const {
	// Leave the bar background fully transparent so ambient effects show through;
	// frosted glass is painted only on the floating pill clusters below.
	const bool isDark = AppTheme::effectiveTheme() == AppTheme::Theme::Dark;
	const auto gp = Style::resolveGlassPalette();
	const bool roomFxOn = AppTheme::inMeetingVisualEffectsEnabled()
		&& AppTheme::visualMode() != AppTheme::VisualMode::Simple;
	bool hasBg = false;
	if (roomFxOn) {
		if (const auto *bg = findChild<QWidget *>(
				QStringLiteral("cohavoraEffectBackground"), Qt::FindDirectChildrenOnly);
			bg && bg->isVisible()) {
			hasBg = true;
		}
	}
	const bool glassFx = roomFxOn && hasBg;

	// Draw floating pill island containers
	const QColor islandShadow(0, 0, 0, isDark ? 45 : 18);
	for (const auto &gr : _dockGroupRects) {
		if (gr.isEmpty()) continue;
		p.save();
		p.setPen(Qt::NoPen);
		p.setBrush(islandShadow);
		p.drawRoundedRect(gr.translated(0, 2), 15, 15);
		Style::Primitives::drawGlassSurface(
			p, QRectF(gr), 15.0, gp.toolbar, gp.border, gp.highlightInner);
		p.restore();
	}

	QFont labelFont(QStringLiteral("Microsoft YaHei"));
	labelFont.setPixelSize(12);
	labelFont.setBold(false);

	// 3. Draw tool items inside each pill
	for (const auto &item : _toolItems) {
		const QRect r = item.rect;
		if (item.id == 15 || r.isEmpty()) continue;
		const bool available = item.id == 3
			? screenShareControlEnabled()
			: (item.id == 10
				? moreControlEnabled()
				: (item.id == 12 ? canSendInlineDanmaku() : !_inRecovery));
		const bool hovered = available && (_hoveredId == item.id);

		p.save();
		if (!available) {
			p.setOpacity(0.42);
		}

		QColor fill = Qt::transparent;
		QColor border = Qt::transparent;
		QColor fg = themeColor(ColorRole::TextSecondary);
		ColorRole iconRole = ColorRole::TextSecondary;
		QString shortLabel;
		bool boldLabel = false;

		if (item.id == 12) {
			const bool hasDraft = _danmakuInput && !_danmakuInput->text().trimmed().isEmpty();
			if (available && hasDraft) {
				fill = themeColor(hovered ? ColorRole::AccentHover : ColorRole::Accent);
				fg = themeColor(ColorRole::OnAccent);
				iconRole = ColorRole::OnAccent;
			} else if (_danmakuComposerOpen) {
				fill = themeColor(ColorRole::AccentSoft);
				fg = themeColor(ColorRole::Accent);
				iconRole = ColorRole::Accent;
			} else if (hovered) {
				fill = themeColor(ColorRole::Hover);
				fg = themeColor(ColorRole::Text);
				iconRole = ColorRole::Text;
			}
		} else if (item.id == 13) {
			if (_danmakuVisible) {
				fill = themeColor(ColorRole::AccentSoft);
				fg = themeColor(ColorRole::Accent);
				iconRole = ColorRole::Accent;
			} else if (hovered) {
				fill = themeColor(ColorRole::Hover);
				fg = themeColor(ColorRole::Text);
				iconRole = ColorRole::Text;
			}
		} else if (item.id == 1) {
			if (_audioMuted) {
				fill = themeColor(ColorRole::Danger, hovered ? 52 : 34);
				border = themeColor(ColorRole::Danger, 95);
				fg = themeColor(ColorRole::Danger);
				iconRole = ColorRole::Danger;
			} else {
				if (glassFx) {
					fill = themeColor(ColorRole::SurfaceAlt, hovered ? 150 : 95);
					border = hovered ? gp.border : gp.borderSubtle;
				} else {
					fill = themeColor(hovered ? ColorRole::Hover : ColorRole::SurfaceAlt);
				}
				fg = themeColor(ColorRole::Text);
				iconRole = ColorRole::Text;
			}
			if (!_compactDockLabels) {
				shortLabel = _audioMuted
					? QCoreApplication::translate("MeetingUI", "Muted")
					: QCoreApplication::translate("MeetingUI", "Mute");
				boldLabel = true;
			}
		} else if (item.id == 11) {
			if (_speakerMuted) {
				fill = themeColor(ColorRole::Danger, hovered ? 52 : 34);
				fg = themeColor(ColorRole::Danger);
				iconRole = ColorRole::Danger;
			} else if (hovered) {
				fill = themeColor(ColorRole::Hover);
				fg = themeColor(ColorRole::Text);
				iconRole = ColorRole::Text;
			}
		} else if (item.id == 2) {
			if (!_videoEnabled) {
				fill = themeColor(ColorRole::Danger, hovered ? 52 : 34);
				border = themeColor(ColorRole::Danger, 95);
				fg = themeColor(ColorRole::Danger);
				iconRole = ColorRole::Danger;
			} else {
				if (glassFx) {
					fill = themeColor(ColorRole::SurfaceAlt, hovered ? 150 : 95);
					border = hovered ? gp.border : gp.borderSubtle;
				} else {
					fill = themeColor(hovered ? ColorRole::Hover : ColorRole::SurfaceAlt);
				}
				fg = themeColor(ColorRole::Text);
				iconRole = ColorRole::Text;
			}
			if (!_compactDockLabels) {
				shortLabel = _videoEnabled
					? QCoreApplication::translate("MeetingUI", "Video")
					: QCoreApplication::translate("MeetingUI", "Off");
				boldLabel = true;
			}
		} else if (item.id == 3) {
			using State = livekit::ScreenShareState;
			const bool active = _screenShareState == State::Active ||
				_screenShareState == State::Starting ||
				_screenShareState == State::AwaitingPermission;
			if (active) {
				fill = themeColor(hovered ? ColorRole::AccentHover : ColorRole::Accent);
				fg = themeColor(ColorRole::OnAccent);
				iconRole = ColorRole::OnAccent;
			} else {
				fill = themeColor(hovered ? ColorRole::Accent : ColorRole::AccentSoft);
				fg = themeColor(hovered ? ColorRole::OnAccent : ColorRole::Accent);
				iconRole = hovered ? ColorRole::OnAccent : ColorRole::Accent;
			}
			if (!_compactDockLabels) {
				if (_screenShareState == State::Active) shortLabel = QCoreApplication::translate("MeetingUI", "Stop");
				else if (_screenShareState == State::Starting || _screenShareState == State::AwaitingPermission)
					shortLabel = QCoreApplication::translate("MeetingUI", "Cancel");
				else if (_screenShareState == State::Stopping) shortLabel = QCoreApplication::translate("MeetingUI", "Stopping");
				else if (_screenShareState == State::StopFailed) shortLabel = QCoreApplication::translate("MeetingUI", "Retry");
				else shortLabel = QCoreApplication::translate("MeetingUI", "Share");
				boldLabel = true;
			}
		} else if (item.id == 7) {
			if (_whiteboardHasContent) {
				fill = themeColor(ColorRole::AccentSoft);
				fg = themeColor(ColorRole::Accent);
				iconRole = ColorRole::Accent;
			} else if (hovered) {
				fill = themeColor(ColorRole::Hover);
				fg = themeColor(ColorRole::Text);
				iconRole = ColorRole::Text;
			}
			if (!_compactDockLabels) shortLabel = QCoreApplication::translate("MeetingUI", "Board");
		} else if (item.id == 14) {
			const bool active = (_activeSidebarId == 14) || _effectsActive;
			if (active) {
				fill = themeColor(ColorRole::AccentSoft);
				fg = themeColor(ColorRole::Accent);
				iconRole = ColorRole::Accent;
			} else if (hovered) {
				fill = themeColor(ColorRole::Hover);
				fg = themeColor(ColorRole::Text);
				iconRole = ColorRole::Text;
			}
		} else if (item.id == 4) {
			if (hovered) {
				fill = themeColor(ColorRole::Hover);
				fg = themeColor(ColorRole::Text);
				iconRole = ColorRole::Text;
			}
			if (!_compactDockLabels) shortLabel = QCoreApplication::translate("MeetingUI", "Invite");
		} else if (item.id == 10) {
			using RecState = cohavora::media::LocalRecordingState;
			if (_localRecordingState == RecState::Recording) {
				fill = themeColor(ColorRole::Danger, hovered ? 52 : 34);
				border = themeColor(ColorRole::Danger, 95);
				fg = themeColor(ColorRole::Danger);
				iconRole = ColorRole::Danger;
			} else if (_localRecordingState == RecState::Paused) {
				fill = themeColor(ColorRole::Warning, hovered ? 52 : 34);
				border = themeColor(ColorRole::Warning, 95);
				fg = themeColor(ColorRole::Warning);
				iconRole = ColorRole::Warning;
			} else if (hovered) {
				fill = themeColor(ColorRole::Hover);
				fg = themeColor(ColorRole::Text);
				iconRole = ColorRole::Text;
			}
		} else if (item.id == 5) {
			const bool active = (_activeSidebarId == 5);
			if (active) {
				fill = themeColor(ColorRole::AccentSoft);
				fg = themeColor(ColorRole::Accent);
				iconRole = ColorRole::Accent;
			} else if (hovered) {
				fill = themeColor(ColorRole::Hover);
				fg = themeColor(ColorRole::Text);
				iconRole = ColorRole::Text;
			}
			shortLabel = QString::number(_participantCount);
			boldLabel = active;
		} else if (item.id == 6) {
			const bool active = (_activeSidebarId == 6);
			if (active) {
				fill = themeColor(ColorRole::AccentSoft);
				fg = themeColor(ColorRole::Accent);
				iconRole = ColorRole::Accent;
			} else if (hovered) {
				fill = themeColor(ColorRole::Hover);
				fg = themeColor(ColorRole::Text);
				iconRole = ColorRole::Text;
			}
		} else if (item.id == 9) {
			const bool active = (_activeSidebarId == 9);
			if (active || _transcriptActive) {
				fill = themeColor(ColorRole::AccentSoft);
				fg = themeColor(ColorRole::Accent);
				iconRole = ColorRole::Accent;
			} else if (hovered) {
				fill = themeColor(ColorRole::Hover);
				fg = themeColor(ColorRole::Text);
				iconRole = ColorRole::Text;
			}
		} else if (item.id == 8) {
			const bool active = (_activeSidebarId == 8);
			if (active) {
				fill = themeColor(hovered ? ColorRole::AccentHover : ColorRole::Accent);
				fg = themeColor(ColorRole::OnAccent);
				iconRole = ColorRole::OnAccent;
			} else {
				fill = themeColor(ColorRole::AccentSoft);
				border = hovered ? themeColor(ColorRole::Accent) : Qt::transparent;
				fg = themeColor(ColorRole::Accent);
				iconRole = ColorRole::Accent;
			}
			shortLabel = QStringLiteral("AI");
			boldLabel = true;
		}

		if (fill.alpha() > 0 || border.alpha() > 0) {
			p.setPen(border.alpha() > 0 ? QPen(border, 1.0) : Qt::NoPen);
			p.setBrush(fill);
			p.drawRoundedRect(r, 10, 10);
		}

		const int arrowW = item.hasDropdown ? 14 : 0;
		const QRect contentRect = r.adjusted(4, 0, -(4 + arrowW), 0);
		constexpr int iconSize = 15;
		QFont f = labelFont;
		f.setBold(boldLabel);
		p.setFont(f);
		const int textW = shortLabel.isEmpty() ? 0 : QFontMetrics(f).horizontalAdvance(shortLabel);
		const int gap = shortLabel.isEmpty() ? 0 : 5;
		const int totalContentW = iconSize + gap + textW;
		const int startX = contentRect.left() + std::max(0, (contentRect.width() - totalContentW) / 2);
		const QRect iconRect(startX, contentRect.center().y() - iconSize / 2, iconSize, iconSize);

		if (item.id == 12) {
			AppTheme::icon(AppTheme::Icon::PaperPlane, iconRole).paint(&p, iconRect);
		} else if (item.id == 13) {
			AppTheme::icon(_danmakuVisible ? AppTheme::Icon::Eye : AppTheme::Icon::EyeOff, iconRole)
				.paint(&p, iconRect);
		} else if (item.id == 1) {
			AppTheme::icon(_audioMuted ? AppTheme::Icon::MicrophoneOff : AppTheme::Icon::Microphone, iconRole)
				.paint(&p, iconRect);
		} else if (item.id == 11) {
			AppTheme::icon(AppTheme::Icon::Audio, iconRole).paint(&p, iconRect);
			if (_speakerMuted) {
				p.setPen(QPen(fg, 1.7, Qt::SolidLine, Qt::RoundCap));
				p.drawLine(iconRect.topLeft() + QPoint(1, 1), iconRect.bottomRight() - QPoint(1, 1));
			}
		} else if (item.id == 2) {
			AppTheme::icon(_videoEnabled ? AppTheme::Icon::Video : AppTheme::Icon::VideoOff, iconRole)
				.paint(&p, iconRect);
		} else if (item.id == 3) {
			AppTheme::icon(AppTheme::Icon::ScreenShare, iconRole).paint(&p, iconRect);
		} else if (item.id == 7) {
			p.setPen(QPen(fg, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(iconRect.adjusted(1, 2, -1, -3), 2, 2);
			p.drawLine(iconRect.left() + 4, iconRect.center().y() + 1, iconRect.center().x(), iconRect.center().y() - 2);
			p.drawLine(iconRect.center().x(), iconRect.center().y() - 2, iconRect.right() - 4, iconRect.center().y() + 1);
		} else if (item.id == 14) {
			p.setPen(QPen(fg, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			p.drawLine(iconRect.bottomLeft() + QPoint(2, -2), iconRect.topRight() + QPoint(-3, 3));
			p.drawLine(iconRect.left() + 4, iconRect.top() + 2, iconRect.left() + 4, iconRect.top() + 6);
			p.drawLine(iconRect.left() + 2, iconRect.top() + 4, iconRect.left() + 6, iconRect.top() + 4);
		} else if (item.id == 4) {
			p.setPen(QPen(fg, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			p.setBrush(Qt::NoBrush);
			p.drawEllipse(QPointF(iconRect.left() + 5.5, iconRect.top() + 4.5), 2.5, 2.5);
			p.drawArc(QRectF(iconRect.left() + 1.5, iconRect.top() + 8.5, 8.0, 6.0), 0, 180 * 16);
			p.drawLine(QPointF(iconRect.right() - 3.0, iconRect.top() + 4.5), QPointF(iconRect.right() - 3.0, iconRect.top() + 9.5));
			p.drawLine(QPointF(iconRect.right() - 5.5, iconRect.top() + 7.0), QPointF(iconRect.right() - 0.5, iconRect.top() + 7.0));
		} else if (item.id == 5) {
			p.setPen(QPen(fg, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			p.setBrush(Qt::NoBrush);
			p.drawEllipse(QPointF(iconRect.left() + 5.5, iconRect.top() + 4.5), 2.5, 2.5);
			p.drawArc(QRectF(iconRect.left() + 1.0, iconRect.top() + 8.5, 9.0, 6.5), 0, 180 * 16);
			p.drawEllipse(QPointF(iconRect.right() - 4.0, iconRect.top() + 5.0), 2.0, 2.0);
			p.drawArc(QRectF(iconRect.right() - 7.5, iconRect.top() + 9.0, 6.5, 5.5), 0, 140 * 16);
		} else if (item.id == 6) {
			AppTheme::icon(AppTheme::Icon::ChatMode, iconRole).paint(&p, iconRect);
		} else if (item.id == 9) {
			p.setPen(QPen(fg, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(iconRect.adjusted(2, 1, -2, -1), 2, 2);
			p.drawLine(iconRect.left() + 4, iconRect.top() + 5, iconRect.right() - 4, iconRect.top() + 5);
			p.drawLine(iconRect.left() + 4, iconRect.center().y(), iconRect.right() - 4, iconRect.center().y());
			p.drawLine(iconRect.left() + 4, iconRect.bottom() - 4, iconRect.right() - 6, iconRect.bottom() - 4);
			if (_transcriptActive) {
				p.save();
				p.setPen(Qt::NoPen);
				p.setBrush(themeColor(ColorRole::Success));
				p.drawEllipse(QRect(r.right() - 10, r.top() + 5, 6, 6));
				p.restore();
			}
		} else if (item.id == 8) {
			AppTheme::icon(AppTheme::Icon::Sparkle, iconRole).paint(&p, iconRect);
		} else if (item.id == 10) {
			AppTheme::icon(AppTheme::Icon::MoreHorizontal, iconRole).paint(&p, iconRect);
			if (isLocalRecordingActive()) {
				p.save();
				p.setPen(Qt::NoPen);
				p.setBrush(themeColor(
					_localRecordingState == cohavora::media::LocalRecordingState::Recording
						? ColorRole::Danger
						: ColorRole::Warning));
				p.drawEllipse(QRect(r.right() - 10, r.top() + 5, 6, 6));
				p.restore();
			} else if (_pollUnvotedCount > 0) {
				p.save();
				p.setPen(Qt::NoPen);
				p.setBrush(themeColor(ColorRole::Danger));
				const QRect badge(r.right() - 12, r.top() + 2, 12, 12);
				p.drawEllipse(badge);
				QFont bf(QStringLiteral("Microsoft YaHei"));
				bf.setPixelSize(9);
				bf.setBold(true);
				p.setFont(bf);
				p.setPen(themeColor(ColorRole::OnAccent));
				p.drawText(badge, Qt::AlignCenter, _pollUnvotedCount > 9 ? QStringLiteral("9+") : QString::number(_pollUnvotedCount));
				p.restore();
			}
		}

		const int badgeCount = item.id == 5 ? _raisedHandCount : item.id == 6 ? _chatUnreadCount : 0;
		if (badgeCount > 0) {
			p.save();
			p.setPen(Qt::NoPen);
			p.setBrush(themeColor(item.id == 5 ? ColorRole::Warning : ColorRole::Danger));
			const QRect badge(r.right() - 14, r.top() + 3, 12, 12);
			p.drawEllipse(badge);
			QFont badgeFont(QStringLiteral("Microsoft YaHei"));
			badgeFont.setPixelSize(9);
			badgeFont.setBold(true);
			p.setFont(badgeFont);
			p.setPen(item.id == 5 ? QColor(17, 24, 39) : themeColor(ColorRole::OnAccent));
			p.drawText(badge, Qt::AlignCenter, badgeCount > 9 ? QStringLiteral("9+") : QString::number(badgeCount));
			p.restore();
		}

		if (!shortLabel.isEmpty()) {
			p.setPen(fg);
			const QRect textRect(iconRect.right() + gap, contentRect.top(),
				std::max(0, contentRect.right() - iconRect.right() - gap + 1), contentRect.height());
			const QString visible = QFontMetrics(f).elidedText(shortLabel, Qt::ElideRight, textRect.width());
			p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, visible);
		}

		if (item.hasDropdown) {
			p.setPen(QPen(fg, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			const int ax = r.right() - 9;
			const int ay = r.center().y();
			p.drawLine(ax - 3, ay - 1, ax, ay + 2);
			p.drawLine(ax, ay + 2, ax + 3, ay - 1);
		}

		p.restore();
	}

	// 4. Island 4: Standalone solid red leave pill button
	if (!_endMeetingRect.isEmpty()) {
		p.save();
		p.setPen(Qt::NoPen);
		p.setBrush(islandShadow);
		p.drawRoundedRect(_endMeetingRect.translated(0, 2), 15, 15);

		const bool isDark = AppTheme::effectiveTheme() == AppTheme::Theme::Dark;
		QColor dangerBg = isDark ? QColor(220, 38, 48) : themeColor(ColorRole::Danger);
		if (_endHovered) {
			dangerBg = isDark
				? QColor(235, 58, 68)
				: dangerBg.darker(110);
		}
		p.setBrush(dangerBg);
		p.drawRoundedRect(_endMeetingRect, 15, 15);

		const QColor onDanger(255, 255, 255);
		const QString leaveLabel = _compactDockLabels ? QString() : QCoreApplication::translate("MeetingUI", "Leave");
		QFont endFont(QStringLiteral("Microsoft YaHei"));
		endFont.setPixelSize(12);
		endFont.setBold(true);
		p.setFont(endFont);
		const int iconW = 14;
		const int textW = leaveLabel.isEmpty() ? 0 : QFontMetrics(endFont).horizontalAdvance(leaveLabel);
		const int gap = leaveLabel.isEmpty() ? 0 : 6;
		const int startX = _endMeetingRect.left() + std::max(6, (_endMeetingRect.width() - (iconW + gap + textW)) / 2);
		const int cy = _endMeetingRect.center().y();

		p.setPen(QPen(onDanger, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.setBrush(Qt::NoBrush);
		p.drawLine(startX + 4, cy - 6, startX + 10, cy - 6);
		p.drawLine(startX + 10, cy - 6, startX + 10, cy + 6);
		p.drawLine(startX + 10, cy + 6, startX + 4, cy + 6);
		p.drawLine(startX, cy, startX + 7, cy);
		p.drawLine(startX + 4, cy - 3, startX + 7, cy);
		p.drawLine(startX + 4, cy + 3, startX + 7, cy);

		if (!leaveLabel.isEmpty()) {
			p.setPen(onDanger);
			p.drawText(QRect(startX + iconW + gap, _endMeetingRect.top(),
				std::max(0, _endMeetingRect.right() - (startX + iconW + gap) - 4), _endMeetingRect.height()),
				Qt::AlignVCenter | Qt::AlignLeft, leaveLabel);
		}
		p.restore();
	}
}

void RoomBottomBarWidget::setDeviceMenuCaptureExclusion(bool exclude) {
    if (_excludeDeviceMenus == exclude) return;
    _excludeDeviceMenus = exclude;
    retireDeviceMenu();
}

void RoomBottomBarWidget::retireDeviceMenu(const char *name) {
    if (!_deviceMenu || (name && _deviceMenu->objectName() != QLatin1String(name))) return;
    const auto menu = _deviceMenu;
    _deviceMenu.clear();
    if (menu->isVisible()) menu->close();
}

QMenu *RoomBottomBarWidget::createDeviceMenu(const char *name) {
    retireDeviceMenu();
    auto *menu = new QMenu(this);
    menu->setObjectName(QString::fromLatin1(name));
    if (!prepareSharePopup(*menu, _excludeDeviceMenus)) {
        menu->deleteLater();
        return nullptr;
    }
    _deviceMenu = menu;
    menu->installEventFilter(this);
    AppTheme::styleMenu(
        *menu,
        AppTheme::effectiveTheme() == AppTheme::Theme::Dark
            ? AppTheme::Tone::Dark
            : AppTheme::Tone::Light);
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    return menu;
}

void RoomBottomBarWidget::showAudioDeviceMenu(const QPoint &globalPos) {
    showAudioEndpointMenu(globalPos, false);
}

void RoomBottomBarWidget::showSpeakerDeviceMenu(const QPoint &globalPos) {
    showAudioEndpointMenu(globalPos, true);
}

#ifdef Q_OS_WIN
void RoomBottomBarWidget::setEffectiveSpeakerDeviceId(std::optional<QString> deviceId) {
    if (_effectiveSpeakerId == deviceId) return;
    _effectiveSpeakerId = std::move(deviceId);
    (_speakerDiscovery ? *_speakerDiscovery : SpeakerDeviceDiscovery()).invalidate();
    retireDeviceMenu("meetingSpeakerDeviceMenu");
}
#endif

void RoomBottomBarWidget::showAudioEndpointMenu(const QPoint &globalPos, bool speaker) {
    if (_inRecovery) return;
    auto *menu = createDeviceMenu(speaker ? "meetingSpeakerDeviceMenu" : "meetingMicrophoneDeviceMenu");
    if (!menu) return;
    const auto populate = [this, speaker](QMenu &target, const AudioDeviceDiscovery::Result *result) {
        target.clear();
        target.addAction(QCoreApplication::translate("MeetingUI", speaker ?
            "🔊 Select Speaker (Output)" : "🎤 Select Microphone (Input)"))->setEnabled(false);
        auto *group = new QActionGroup(&target);
        const auto add = [&](const QString &title, const QString &id) {
            auto *action = target.addAction(title);
            action->setData(id);
            action->setCheckable(true);
#ifdef Q_OS_WIN
            action->setChecked(speaker ? (_effectiveSpeakerId &&
                id.compare(*_effectiveSpeakerId, Qt::CaseInsensitive) == 0) : id == _currentMicId);
#else
            action->setChecked(id == (speaker ? _currentSpeakerId : _currentMicId));
#endif
            group->addAction(action);
            connect(action, &QAction::triggered, this, [this, speaker, id] {
                if (_inRecovery) return;
                if (speaker) _speakerDeviceStream.fire_copy(id);
                else _micDeviceStream.fire_copy(id);
            });
        };
        add(QCoreApplication::translate("MeetingUI", "System Default"), QString());
        if (result && result->succeeded) {
            for (const auto &device : *result->devices) {
                if (device.id.empty()) continue; // The ADM default uses the existing empty-ID entry.
                auto title = QString::fromStdString(device.name);
                if (device.is_default) title += QCoreApplication::translate("MeetingUI", " (System Default)");
                add(title, QString::fromStdString(device.id));
            }
        } else {
            target.addAction(QCoreApplication::translate("MeetingUI", result ?
                "Failed to list audio devices" : "Loading audio devices..."))->setEnabled(false);
        }
        if (speaker) {
            target.addSeparator();
            auto *toggle = target.addAction(QCoreApplication::translate("MeetingUI", _speakerMuted ?
                "🔊 Enable Speaker Output" : "🔇 Mute Speaker Output"));
            toggle->setObjectName(QStringLiteral("meetingToggleSpeakerAction"));
            connect(toggle, &QAction::triggered, this, [this, owner = QPointer<QMenu>(&target), muted = _speakerMuted] {
                if (owner && owner == _deviceMenu && !_inRecovery && muted == _speakerMuted) toggleSpeaker();
            });
        }
    };
    populate(*menu, nullptr);
    auto &discovery = speaker ? (_speakerDiscovery ? *_speakerDiscovery : SpeakerDeviceDiscovery())
        : (_microphoneDiscovery ? *_microphoneDiscovery : MicrophoneDeviceDiscovery());
    loadDeviceMenu(menu, discovery, [populate](QMenu &target, const auto &result) { populate(target, &result); });
    menu->popup(globalPos);
}

void RoomBottomBarWidget::showVideoDeviceMenu(const QPoint &globalPos) {
    if (_inRecovery) return;
    auto *menu = createDeviceMenu("meetingCameraDeviceMenu");
    if (!menu) return;
    const auto populate = [this](QMenu &target, const CameraDeviceDiscovery::Result *result) {
        target.clear();
        target.addAction(QCoreApplication::translate("MeetingUI", "📷 Select Camera"))->setEnabled(false);
        if (result && result->succeeded) {
            const auto &devices = *result->devices;
            auto defaultDevice = std::find_if(devices.begin(), devices.end(),
                [](const auto &device) { return device.is_default; });
            if (defaultDevice == devices.end()) defaultDevice = devices.begin();
            const auto deviceIdFor = [](const livekit::CameraDeviceInfo &device) {
                auto id = QString::fromStdString(device.path);
                if (id.isEmpty()) id = QString::fromStdString(device.name);
                return id;
            };
            auto checkedDevice = devices.end();
            if (!_currentCameraPath.isEmpty()) {
                checkedDevice = std::find_if(devices.begin(), devices.end(),
                    [&](const auto &device) { return deviceIdFor(device) == _currentCameraPath; });
                if (checkedDevice == devices.end()) {
                    checkedDevice = std::find_if(devices.begin(), devices.end(),
                        [&](const auto &device) {
                            return QString::fromStdString(device.name) == _currentCameraPath;
                        });
                }
            }
            if (checkedDevice == devices.end()) checkedDevice = defaultDevice;
            auto *group = new QActionGroup(&target);
            for (const auto &device : devices) {
                const bool isDefault = &device == &*defaultDevice;
                const auto id = deviceIdFor(device);
                auto title = QString::fromStdString(device.name);
                if (isDefault) title += QCoreApplication::translate("MeetingUI", " (System Default)");
                auto *action = target.addAction(title);
                action->setData(id);
                action->setCheckable(true);
                action->setChecked(&device == &*checkedDevice);
                group->addAction(action);
                connect(action, &QAction::triggered, this, [this, id] {
                    if (_inRecovery) return;
                    _currentCameraPath = id;
                    _videoDeviceStream.fire_copy(id);
                });
            }
            if (devices.empty()) target.addAction(QCoreApplication::translate("MeetingUI", "No camera available"))->setEnabled(false);
        } else {
            target.addAction(QCoreApplication::translate("MeetingUI", result ?
                "Failed to list cameras" : "Loading cameras..."))->setEnabled(false);
        }
        target.addSeparator();
        auto *toggle = target.addAction(QCoreApplication::translate("MeetingUI", _videoEnabled ?
            "🚫 Stop Camera Video" : "📷 Start Camera Video"));
        toggle->setObjectName(QStringLiteral("meetingToggleCameraAction"));
        connect(toggle, &QAction::triggered, this, [this, owner = QPointer<QMenu>(&target), enabled = _videoEnabled] {
            if (owner && owner == _deviceMenu && !_inRecovery && enabled == _videoEnabled) toggleVideo();
        });
    };
    populate(*menu, nullptr);
    auto &discovery = _cameraDiscovery ? *_cameraDiscovery : CameraDeviceDiscovery::Instance();
    loadDeviceMenu(menu, discovery, [populate](QMenu &target, const auto &result) { populate(target, &result); });
    menu->popup(globalPos);
}

void RoomBottomBarWidget::mouseMoveEvent(QMouseEvent *e) {
	const QPoint pos = e->pos();
	int nextId = -1;
	QString tip;

	if (!_inRecovery || canStopScreenShare() || isLocalRecordingActive()) {
		for (const auto &item : _toolItems) {
			if (item.id == 15) continue;
			const bool itemEnabled = item.id == 3
				? screenShareControlEnabled()
				: (item.id == 10
					? moreControlEnabled()
					: (item.id == 12 ? canSendInlineDanmaku() : !_inRecovery));
			if (itemEnabled && item.rect.contains(pos)) {
				nextId = item.id;
				switch (item.id) {
				case 12: tip = QCoreApplication::translate("MeetingUI", "Send Danmaku"); break;
				case 13: tip = _danmakuVisible ? QCoreApplication::translate("MeetingUI", "Hide Danmaku") : QCoreApplication::translate("MeetingUI", "Show Danmaku"); break;
				case 1: tip = _audioMuted ? QCoreApplication::translate("MeetingUI", "Unmute") : QCoreApplication::translate("MeetingUI", "Mute"); break;
				case 11: tip = _speakerMuted ? QCoreApplication::translate("MeetingUI", "Enable Speaker") : QCoreApplication::translate("MeetingUI", "Speaker"); break;
				case 2: tip = _videoEnabled ? QCoreApplication::translate("MeetingUI", "Stop Video") : QCoreApplication::translate("MeetingUI", "Start Video"); break;
				case 3: tip = canStopScreenShare() ? QCoreApplication::translate("MeetingUI", "Stop Sharing") : QCoreApplication::translate("MeetingUI", "Share Screen"); break;
				case 4: tip = QCoreApplication::translate("MeetingUI", "Invite"); break;
				case 5: tip = QCoreApplication::translate("MeetingUI", "Participants (%1)").arg(_participantCount); break;
				case 6: tip = QCoreApplication::translate("MeetingUI", "Chat"); break;
				case 7: tip = QCoreApplication::translate("MeetingUI", "Whiteboard"); break;
				case 8: tip = QCoreApplication::translate("MeetingUI", "AI Copilot"); break;
				case 9: tip = QCoreApplication::translate("MeetingUI", "Transcript & Minutes"); break;
				case 10:
					if (_localRecordingState == cohavora::media::LocalRecordingState::Recording) {
						tip = QCoreApplication::translate("MeetingUI", "More - Local Recording (%1)")
							.arg(formatRecordingDuration(_localRecordingElapsedSeconds));
					} else if (_localRecordingState == cohavora::media::LocalRecordingState::Paused) {
						tip = QCoreApplication::translate("MeetingUI", "More - Local Recording Paused (%1)")
							.arg(formatRecordingDuration(_localRecordingElapsedSeconds));
					} else if (_pollUnvotedCount > 0) {
						tip = QStringLiteral("%1 - %2").arg(
							QCoreApplication::translate("MeetingUI", "More"),
							QCoreApplication::translate("MeetingUI", "Polls (%1)").arg(_pollUnvotedCount));
					} else {
						tip = QCoreApplication::translate("MeetingUI", "More");
					}
					break;
				default: break;
				}
				break;
			}
		}
	}

	const bool nextEnd = _endMeetingRect.contains(pos);
	if (nextEnd) {
		tip = QCoreApplication::translate("MeetingUI", "Leave Meeting");
	}
	setCursor((nextId >= 0 || nextEnd) ? Qt::PointingHandCursor : Qt::ArrowCursor);
	if (toolTip() != tip) {
		setToolTip(tip);
	}

	if (nextId != _hoveredId || nextEnd != _endHovered) {
		_hoveredId = nextId;
		_endHovered = nextEnd;
		update();
	}
}

bool RoomBottomBarWidget::eventFilter(QObject *watched, QEvent *event) {
	const auto *key = event->type() == QEvent::KeyPress ? static_cast<QKeyEvent *>(event) : nullptr;
	const bool plain = key && (key->modifiers() == Qt::NoModifier || key->modifiers() == Qt::KeypadModifier);
	const bool enter = plain && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter);
	const bool menuKey = (plain && key->key() == Qt::Key_Menu) ||
		(key && key->modifiers() == Qt::ShiftModifier && key->key() == Qt::Key_F10) ||
		(event->type() == QEvent::ContextMenu &&
			static_cast<QContextMenuEvent *>(event)->reason() == QContextMenuEvent::Keyboard);
	if (key && key->isAutoRepeat() && (enter || menuKey || (plain && key->key() == Qt::Key_Space)))
		return true;
	auto *button = dynamic_cast<BottomBarUiaProxyButton *>(watched);
	if (!button || !button->isEnabled()) return Ui::RpWidget::eventFilter(watched, event);
	const bool devices = button == _uiaSpeaker || button == _uiaVideo || button == _uiaAudio;
	const bool dropdown = menuKey || (plain && key->key() == Qt::Key_Down);
	if (enter || (dropdown && button == _uiaMore)) {
		button->click();
		return true;
	}
	if (menuKey && button == _uiaDanmaku) {
		_danmakuStream.fire({});
		return true;
	}
	if (!dropdown || !devices) return Ui::RpWidget::eventFilter(watched, event);
	if (_deviceMenu && _deviceMenu->isVisible()) return true;
	const auto anchor = button->mapToGlobal(QPoint(0, -10));
	const QPointer<RoomBottomBarWidget> self(this);
	if (button == _uiaAudio) showAudioDeviceMenu(anchor);
	else if (button == _uiaSpeaker) showSpeakerDeviceMenu(anchor);
	else showVideoDeviceMenu(anchor);
	if (self) focusToolbarMenu(_deviceMenu);
	return true;
}

void RoomBottomBarWidget::mousePressEvent(QMouseEvent *e) {
	if (_inRecovery) {
		// Capture and local recording can always be stopped, including while transport
		// recovery disables other operations. Network unpublish converges after recovery.
		if (e->button() == Qt::LeftButton && canStopScreenShare()) {
			for (const auto &item : _toolItems) {
				if (item.id == 3 && item.rect.contains(e->pos())) {
					_shareScreenStream.fire({});
					return;
				}
			}
		}
		if (e->button() == Qt::LeftButton && isLocalRecordingActive()) {
			for (const auto &item : _toolItems) {
				if (item.id == 10 && item.rect.contains(e->pos())) {
					showMoreMenu(mapToGlobal(QPoint(item.rect.left(), item.rect.top() - 10)));
					return;
				}
			}
		}
		if (e->button() == Qt::LeftButton && _endMeetingRect.contains(e->pos())) {
			_endMeetingStream.fire({});
		}
		return;
	}

	if (e->button() == Qt::RightButton) {
		for (const auto &item : _toolItems) {
			if (item.id != 15 && item.rect.contains(e->pos())) {
				if (item.id == 12) {
					_danmakuStream.fire({});
					return;
				} else if (item.id == 1) {
					showAudioDeviceMenu(mapToGlobal(QPoint(item.rect.left(), item.rect.top() - 10)));
					return;
				} else if (item.id == 11) {
					showSpeakerDeviceMenu(mapToGlobal(QPoint(item.rect.left(), item.rect.top() - 10)));
					return;
				} else if (item.id == 2) {
					showVideoDeviceMenu(mapToGlobal(QPoint(item.rect.left(), item.rect.top() - 10)));
					return;
				}
			}
		}
	}

	if (e->button() == Qt::LeftButton) {
		if (_endMeetingRect.contains(e->pos())) {
			_endMeetingStream.fire({});
			return;
		}

		for (const auto &item : _toolItems) {
			if (item.id != 15 && item.rect.contains(e->pos())) {
				switch (item.id) {
				case 12:
					submitInlineDanmaku();
					break;
				case 13:
					_danmakuVisibilityStream.fire(static_cast<bool>(!_danmakuVisible));
					break;
				case 1: {
					// If the right-side dropdown triangle area (16px wide) was clicked
					if (e->pos().x() > item.rect.right() - 16) {
						showAudioDeviceMenu(mapToGlobal(QPoint(item.rect.left(), item.rect.top() - 10)));
						break;
					}
					toggleAudio();
					break;
				}
				case 11: {
					// If the right-side dropdown triangle area (16px wide) was clicked
					if (e->pos().x() > item.rect.right() - 16) {
						showSpeakerDeviceMenu(mapToGlobal(QPoint(item.rect.left(), item.rect.top() - 10)));
						break;
					}
					toggleSpeaker();
					break;
				}
				case 2: {
					// If the right-side dropdown triangle area (16px wide) was clicked
					if (e->pos().x() > item.rect.right() - 16) {
						showVideoDeviceMenu(mapToGlobal(QPoint(item.rect.left(), item.rect.top() - 10)));
						break;
					}
					toggleVideo();
					break;
				}
				case 3:
					if (screenShareControlEnabled()) _shareScreenStream.fire({});
					break;
				case 4:
					_inviteStream.fire({});
					break;
				case 5:
					_participantsStream.fire({});
					break;
				case 6:
					_chatStream.fire({});
					break;
				case 9:
					_transcriptStream.fire({});
					break;
				case 7:
					_whiteboardStream.fire({});
					break;
				case 14:
					_effectsStream.fire({});
					break;
				case 8:
					_copilotStream.fire({});
					break;
				case 10:
					showMoreMenu(mapToGlobal(QPoint(item.rect.left(), item.rect.top() - 10)));
					break;
				}
				break;
			}
		}
	}
}

void RoomBottomBarWidget::showMoreMenu(const QPoint &globalPos) {
	auto *menu = createDeviceMenu("meetingMoreMenu");
	if (!menu) return;

	QAction *handAct = menu->addAction(_handRaised
		? QCoreApplication::translate("MeetingUI", "Lower Hand")
		: QCoreApplication::translate("MeetingUI", "Raise Hand"));
	handAct->setObjectName(QStringLiteral("meetingToggleHandAction"));
	handAct->setEnabled(!_inRecovery);
	connect(handAct, &QAction::triggered, this, [this, owner = QPointer<QMenu>(menu), raised = _handRaised] {
		if (_inRecovery || !owner || owner != _deviceMenu || raised != _handRaised) return;
		_toggleHandStream.fire({});
	});

	QAction *pollAct = menu->addAction(_pollUnvotedCount > 0
		? QCoreApplication::translate("MeetingUI", "Polls (%1)").arg(_pollUnvotedCount)
		: QCoreApplication::translate("MeetingUI", "Polls"));
	pollAct->setObjectName(QStringLiteral("meetingPollAction"));
	pollAct->setEnabled(!_inRecovery);
	connect(pollAct, &QAction::triggered, this, [this] {
		if (_inRecovery) return;
		_pollStream.fire({});
	});

	QAction *effectsAct = menu->addAction(_effectsActive
		? QCoreApplication::translate("MeetingUI", "Beauty & Video Effects (On)...")
		: QCoreApplication::translate("MeetingUI", "Beauty & Video Effects..."));
	effectsAct->setObjectName(QStringLiteral("meetingEffectsAction"));
	effectsAct->setEnabled(!_inRecovery);
	connect(effectsAct, &QAction::triggered, this, [this] {
		if (_inRecovery) return;
		_effectsStream.fire({});
	});

	QAction *dtmfAct = menu->addAction(_e2eeActive
		? QCoreApplication::translate("MeetingUI", "Keypad (DTMF) - Unavailable in E2EE")
		: QCoreApplication::translate("MeetingUI", "Keypad (DTMF)..."));
	dtmfAct->setObjectName(QStringLiteral("meetingDtmfKeypadAction"));
	dtmfAct->setEnabled(!_inRecovery && !_e2eeActive);
	connect(dtmfAct, &QAction::triggered, this, [this] {
		if (_inRecovery || _e2eeActive) return;
		_dtmfKeypadStream.fire({});
	});

	menu->addSeparator();

	using RecState = cohavora::media::LocalRecordingState;
	QString recHeaderText = QCoreApplication::translate("MeetingUI", "Local Recording");
	if (_localRecordingState == RecState::Recording) {
		recHeaderText = QCoreApplication::translate("MeetingUI", "Local Recording (%1)")
			.arg(formatRecordingDuration(_localRecordingElapsedSeconds));
	} else if (_localRecordingState == RecState::Paused) {
		recHeaderText = QCoreApplication::translate("MeetingUI", "Local Recording Paused (%1)")
			.arg(formatRecordingDuration(_localRecordingElapsedSeconds));
	}
	QAction *recHeader = menu->addAction(recHeaderText);
	recHeader->setEnabled(false);

	if (_localRecordingState == RecState::Recording) {
		QAction *pauseAct = menu->addAction(
			QCoreApplication::translate("MeetingUI", "Pause Local Recording"));
		pauseAct->setObjectName(QStringLiteral("meetingPauseLocalRecording"));
		connect(pauseAct, &QAction::triggered, this, [this] {
			_pauseLocalRecordingStream.fire({});
		});
		QAction *stopAct = menu->addAction(
			QCoreApplication::translate("MeetingUI", "Stop Local Recording"));
		stopAct->setObjectName(QStringLiteral("meetingStopLocalRecording"));
		connect(stopAct, &QAction::triggered, this, [this] {
			_stopLocalRecordingStream.fire({});
		});
	} else if (_localRecordingState == RecState::Paused) {
		QAction *resumeAct = menu->addAction(
			QCoreApplication::translate("MeetingUI", "Resume Local Recording"));
		resumeAct->setObjectName(QStringLiteral("meetingResumeLocalRecording"));
		connect(resumeAct, &QAction::triggered, this, [this] {
			_resumeLocalRecordingStream.fire({});
		});
		QAction *stopAct = menu->addAction(
			QCoreApplication::translate("MeetingUI", "Stop Local Recording"));
		stopAct->setObjectName(QStringLiteral("meetingStopLocalRecording"));
		connect(stopAct, &QAction::triggered, this, [this] {
			_stopLocalRecordingStream.fire({});
		});
	} else {
		QAction *startAct = menu->addAction(
			QCoreApplication::translate("MeetingUI", "Start Local Recording"));
		startAct->setObjectName(QStringLiteral("meetingStartLocalRecording"));
		startAct->setEnabled(_localRecordingAvailable && !_inRecovery);
		connect(startAct, &QAction::triggered, this, [this] {
			if (!_localRecordingAvailable || _inRecovery) return;
			_startLocalRecordingStream.fire({});
		});
	}

	menu->addSeparator();
	QAction *diagAct = menu->addAction(
		QCoreApplication::translate("MeetingUI", "Diagnostic Logs..."));
	diagAct->setObjectName(QStringLiteral("meetingDiagnosticLogsAction"));
	connect(diagAct, &QAction::triggered, this, [this] {
		_openLogConsoleStream.fire({});
	});

#if COHAVORA_SHOW_CONSOLE_BUTTON
	if (!_inRecovery) {
		menu->addSeparator();
		auto *simMenu = menu->addMenu(
			QCoreApplication::translate("MeetingUI", "Simulate Scenario"));
		AppTheme::styleMenu(
			*simMenu,
			AppTheme::effectiveTheme() == AppTheme::Theme::Dark
				? AppTheme::Tone::Dark
				: AppTheme::Tone::Light);
		populateSimulateScenarioActions(simMenu, this, [this](livekit::SimulateScenarioType type) {
			_simulateScenarioStream.fire_copy(type);
		});
	}
#endif

	menu->popup(globalPos);
}

#if COHAVORA_SHOW_CONSOLE_BUTTON
void RoomBottomBarWidget::showSimulateScenarioMenu(const QPoint &globalPos) {
	if (auto *existing = findChild<QMenu *>(QStringLiteral("bottomSimulateScenarioMenu"))) {
		existing->close();
	}
	auto *menu = new QMenu(this);
	menu->setObjectName(QStringLiteral("bottomSimulateScenarioMenu"));
	menu->setAttribute(Qt::WA_DeleteOnClose);
	AppTheme::styleMenu(
		*menu,
		AppTheme::effectiveTheme() == AppTheme::Theme::Dark
			? AppTheme::Tone::Dark
			: AppTheme::Tone::Light);

	QAction *header = menu->addAction(QCoreApplication::translate("MeetingUI", "Simulate Scenario"));
	header->setEnabled(false);
	menu->addSeparator();
	populateSimulateScenarioActions(menu, this, [this](livekit::SimulateScenarioType type) {
		_simulateScenarioStream.fire_copy(type);
	});
	if (!prepareSharePopup(*menu, _excludeDeviceMenus)) {
		menu->deleteLater();
		return;
	}
	connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
	menu->popup(globalPos);
}
#else
void RoomBottomBarWidget::showSimulateScenarioMenu(const QPoint &globalPos) {
	Q_UNUSED(globalPos);
}
#endif

void RoomBottomBarWidget::leaveEventHook(QEvent *e) {
	_hoveredId = -1;
	_endHovered = false;
	update();
	Ui::RpWidget::leaveEventHook(e);
}

} // namespace MeetingUI
