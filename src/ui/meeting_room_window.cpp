// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/qt_path.h"
#include "floating_member_list_window.h"
#include "src/ui/screen_share_presentation_controller.h"
#include "src/ui/screen_share_toolbar_window.h"
#include "src/platform/share_overlay_support.h"
#include "shared_screen_window.h"
#include "src/ui/meeting_encryption_panel.h"
#include "telemetry_live_dialog.h"
#include "src/core/session_shutdown_service.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QRandomGenerator>
#include <QtCore/QThread>
#include <QtGui/QGuiApplication>
#include <QtWidgets/QMenu>
#include "src/core/meeting_chat_store.h"
#include "src/ui/meeting_chat_model.h"
#include "src/core/meeting_transcript_store.h"
#include "src/ui/meeting_transcript_model.h"
#include "src/ui/meeting_room_window.h"
#include "src/ui/detail/meeting_room_video_canvas_binding.h"
#include "src/ui/meeting_layout_controls.h"
#include "src/core/video_layout_geometry.h"
#include "src/ui/ui_timing_observer.h"
#include "src/ui/screen_share_quality_controls.h"
#include "src/ui/remote_control_ui.h"
#include "src/ui/whiteboard/accessible_combo_box.h"
#include "src/ui/app_theme.h"
#include "src/ui/effect_background.h"
#include "src/ui/share_popup_privacy.h"
#include "src/ui/app_icons.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"
#include "src/ui/window/app_dialog.h"
#include "src/core/call_invite_controller.h"
#include "src/core/contact_catalog_controller.h"
#include "src/core/presence_watch_controller.h"
#include "src/ui/contacts/contact_picker_dialog.h"
#include "src/ui/whiteboard/annotation_overlay_window.h"
#include "src/ui/whiteboard/whiteboard_panel.h"
#include "src/ui/danmaku/danmaku_overlay_widget.h"
#include "src/ui/danmaku/danmaku_composer_bar.h"
#include "src/core/danmaku/danmaku_protocol.h"
#include "src/ui/poll/meeting_poll_panel_widget.h"
#include "src/ui/poll/poll_result_banner_widget.h"
#include "src/ui/effects/video_effects_dialog.h"
#include "src/ui/effects/video_effects_panel_widget.h"
#include "src/ui/frameless_dialog_frame.h"
#include "src/plugin/pack/model_pack_manager.h"
#include "src/plugin/plugin_host.h"
#include "src/ui/meeting_log_console.h"
#include "src/net/service_endpoint_policy.h"
#include "src/ui/telemetry_dialogs.h"
#include "src/ui/system_tray_controller.h"
#include "src/telemetry/telemetry_report.h"
#include "src/telemetry/diagnostic_pipeline.h"
#include <QtGui/QKeyEvent>
#include <QtGui/QMoveEvent>
#include <QtGui/QPalette>
#include <QtGui/QScreen>
#include <QtGui/QTextDocument>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QDateTimeEdit>
#include <QtWidgets/QDialog>
#include <QtWidgets/QFileDialog>
#include "directory_icon_provider.h"
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QApplication>
#include <QtWidgets/QInputDialog>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QProgressDialog>
#include <QtWidgets/QScrollArea>
#include "src/ui/native_child_geometry.h"
#include <QtWidgets/QStyle>
#include <QtWidgets/QFrame>
#include <QtWidgets/QTabWidget>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QToolTip>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonArray>
#include <QtCore/QDir>
#include <QtCore/QStandardPaths>
#include <ctime>
#include <QtCore/QJsonObject>
#include <QtCore/QUuid>
#include "src/core/remote_control/share_annotation.h"
#include "src/platform/os_network_monitor.h"
#include "src/platform/uia_window_cleanup.h"
#include <QtGui/QIcon>
#include <QtGui/QPainterPath>
#include <QtGui/QFont>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QClipboard>
#include <QtGui/QCursor>
#include <QtGui/QWindow>
#include <QtCore/QDateTime>
#include <QtCore/QDebug>
#include <QtCore/QEasingCurve>
#include <QtCore/QElapsedTimer>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QSettings>
#include <QtCore/QSignalBlocker>
#include <QtCore/QThread>
#include <QtCore/QThreadPool>
#include <QtCore/QVariantAnimation>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>
#include <set>

#if defined(__linux__) && defined(__GLIBC__)
#include <malloc.h>
#endif

#ifdef Q_OS_LINUX
#include "src/platform/memory_trim.h"
#include "src/ui/linux_window_frame.h"
#endif

#if defined(Q_OS_WIN)
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#endif

#include "src/ui/detail/meeting_room_helpers.h"

namespace MeetingUI {
using ColorRole = AppTheme::ColorRole;
using detail::ShowMeetingWarning;
using detail::themeColor;

namespace {

#if defined(__linux__) && defined(__GLIBC__)
void SchedulePostRoomAllocatorTrim() {
	static std::atomic<uint64_t> s_trimGeneration{0};
	if (QCoreApplication::closingDown() || !qApp) {
		return;
	}
	const uint64_t gen = s_trimGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
	const auto schedulePass = [gen](int delayMs) {
		QTimer::singleShot(delayMs, qApp, [gen]() {
			if (QCoreApplication::closingDown() ||
				s_trimGeneration.load(std::memory_order_acquire) != gen) {
				return;
			}
			for (QWidget *w : QApplication::topLevelWidgets()) {
				if (qobject_cast<MeetingRoomWindow *>(w)) {
					return;
				}
			}
			// The executable installs a separate allocator hook for mimalloc.
			// TrimProcessHeap's no-hook fallback already trims glibc.
			if (const auto hook = cohavora::platform::ProcessHeapTrimHook().load(std::memory_order_acquire)) {
				hook();
			}
			::malloc_trim(0);
		});
	};
	schedulePass(1500);
	schedulePass(4500);
}
#endif

class RecoveryBannerLabel final : public QLabel {
public:
	explicit RecoveryBannerLabel(QWidget *parent = nullptr)
		: QLabel(parent) {}

	void setSpinning(bool spinning) {
		if (_spinning == spinning) {
			return;
		}
		_spinning = spinning;
		setContentsMargins(_spinning ? 26 : 0, 0, 0, 0);
		if (!_spinning) {
			if (_timer) _timer->stop();
			update();
			return;
		}
		_clock.restart();
		if (AppTheme::animationsEnabled()) {
			if (!_timer) {
				_timer = new QTimer(this);
				_timer->setInterval(33);
				connect(_timer, &QTimer::timeout, this, [this] {
					if (!isVisible() || !_spinning) {
						_timer->stop();
						return;
					}
					update(QRect(10, 0, 24, height()));
				});
			}
			if (!_timer->isActive()) _timer->start();
		}
		update();
	}

protected:
	void hideEvent(QHideEvent *event) override {
		if (_timer) _timer->stop();
		QLabel::hideEvent(event);
	}

	void paintEvent(QPaintEvent *event) override {
		{
			QPainter bg(this);
			bg.setRenderHint(QPainter::Antialiasing, true);
			const auto gp = Style::resolveGlassPalette();
			const auto sem = Style::semanticState(*this);
			QColor accent = AppTheme::color(AppTheme::ColorRole::Border);
			QColor fill = gp.popup;
			if (sem == Style::SemanticState::Warning) {
				accent = AppTheme::color(AppTheme::ColorRole::Warning);
				fill = Style::withOpacity(accent, 0.14);
			} else if (sem == Style::SemanticState::Success) {
				accent = AppTheme::color(AppTheme::ColorRole::Success);
				fill = Style::withOpacity(accent, 0.14);
			} else if (sem == Style::SemanticState::Danger) {
				accent = AppTheme::color(AppTheme::ColorRole::Danger);
				fill = Style::withOpacity(accent, 0.14);
			}
			Style::Primitives::drawGlassSurface(
				bg, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8.0,
				fill, accent, gp.highlightInner);
		}
		QLabel::paintEvent(event);
		if (!_spinning) {
			return;
		}
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, true);
		const int cy = height() / 2;
		const QRectF arcRect(12.0, cy - 7.0, 14.0, 14.0);
		QColor baseCol = palette().color(QPalette::WindowText);
		baseCol.setAlpha(60);
		p.setPen(QPen(baseCol, 2.0, Qt::SolidLine, Qt::RoundCap));
		p.drawEllipse(arcRect);
		const int angle = AppTheme::animationsEnabled()
			? -static_cast<int>((_clock.elapsed() * 360 / 900) % 360)
			: -45;
		p.setPen(QPen(palette().color(QPalette::WindowText), 2.0, Qt::SolidLine, Qt::RoundCap));
		p.drawArc(arcRect, angle * 16, 100 * 16);
	}

private:
	bool _spinning = false;
	QTimer *_timer = nullptr;
	QElapsedTimer _clock;
};

class RoomStageBannerLabel final : public QLabel {
public:
	explicit RoomStageBannerLabel(Style::SurfaceRole role, QWidget *parent = nullptr)
		: QLabel(parent), role_(role) {
		Style::setSurfaceRole(*this, role);
		Style::setTypographyRole(*this, Style::TypographyRole::Caption);
	}

protected:
	void paintEvent(QPaintEvent *event) override {
		{
			QPainter p(this);
			p.setRenderHint(QPainter::Antialiasing, true);
			const auto gp = Style::resolveGlassPalette();
			const auto sem = Style::semanticState(*this);
			QColor fill = (role_ == Style::SurfaceRole::Popup) ? gp.popup : gp.banner;
			QColor border = gp.border;
			if (sem == Style::SemanticState::Success) {
				border = AppTheme::color(AppTheme::ColorRole::Success);
				fill = Style::withOpacity(border, 0.15);
			} else if (sem == Style::SemanticState::Warning) {
				border = AppTheme::color(AppTheme::ColorRole::Warning);
				fill = Style::withOpacity(border, 0.15);
			} else if (sem == Style::SemanticState::Danger) {
				border = AppTheme::color(AppTheme::ColorRole::Danger);
				fill = Style::withOpacity(border, 0.15);
			} else if (sem == Style::SemanticState::Accent) {
				fill = AppTheme::color(AppTheme::ColorRole::AccentSoft);
				border = AppTheme::color(AppTheme::ColorRole::Accent);
			}
			const qreal radius = (role_ == Style::SurfaceRole::Popup) ? 8.0 : 0.0;
			Style::Primitives::drawGlassSurface(
				p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius,
				fill, border, gp.highlightInner);
		}
		QLabel::paintEvent(event);
	}

private:
	Style::SurfaceRole role_;
};

void setRecoveryBannerSpinning(QLabel *banner, bool spinning) {
	if (auto *r = dynamic_cast<RecoveryBannerLabel *>(banner)) {
		r->setSpinning(spinning);
	}
}

QSize bannerSize(QLabel &label, int availableWidth, int preferredWidth) {
 label.setWordWrap(true);
 label.ensurePolished();
 const int width = std::max(1, std::min(availableWidth - 32,
     std::max(preferredWidth, label.sizeHint().width())));
 return QSize(width, std::max(32, label.heightForWidth(width)));
}


constexpr int kVideoPagerHeight = 34;
#if defined(Q_OS_WIN)
constexpr int kNativeVerticalFramePixels = 1;
#endif

QSize screenShareSourcePixelSize(const livekit::DesktopSource &source) {
    if (source.kind == livekit::DesktopSourceKind::Screen) {
        if (const auto binding = livekit::ResolveScreenBinding(source, 1, "share-resolution-menu"))
            return QSize(binding->physical_width, binding->physical_height);
    }
#if defined(Q_OS_WIN)
    else {
        const auto window = reinterpret_cast<HWND>(source.id);
        RECT bounds{};
        if (!IsWindow(window)) return {};
        if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))) ||
            bounds.right <= bounds.left || bounds.bottom <= bounds.top)
            GetWindowRect(window, &bounds);
        if (bounds.right > bounds.left && bounds.bottom > bounds.top)
            return QSize(bounds.right - bounds.left, bounds.bottom - bounds.top);
    }
#endif
    return {};
}

bool SameViewportIntentContent(const livekit::ViewportIntent &left,
		const livekit::ViewportIntent &right) {
	const auto sameKey = [](const auto &a, const auto &b) {
		return a.has_value() == b.has_value() && (!a || *a == *b);
	};
	return left.mode == right.mode && left.page == right.page &&
		left.resolution_match == right.resolution_match &&
		left.page_size == right.page_size &&
		left.speaker_layout == right.speaker_layout &&
		left.speaking_only == right.speaking_only &&
		left.local_participant_present == right.local_participant_present &&
		left.local_screen_share_present == right.local_screen_share_present &&
		sameKey(left.page_anchor, right.page_anchor) &&
		sameKey(left.pinned, right.pinned) &&
		left.pinned_local == right.pinned_local &&
		sameKey(left.selected_share, right.selected_share) &&
		left.stage_content == right.stage_content &&
		left.stage_rect.x == right.stage_rect.x &&
		left.stage_rect.y == right.stage_rect.y &&
		left.stage_rect.width == right.stage_rect.width &&
		left.stage_rect.height == right.stage_rect.height &&
		left.paging_bar_height == right.paging_bar_height &&
		left.device_pixel_ratio == right.device_pixel_ratio &&
		left.remote_video_enabled == right.remote_video_enabled &&
        left.window_visible == right.window_visible &&
		left.minimized == right.minimized && left.detached_share == right.detached_share &&
		left.floating_strip == right.floating_strip;
}

bool isChatSenderPlaceholderName(const QString &name) {
	const auto normalized = name.trimmed().toCaseFolded();
	return normalized.isEmpty()
		|| normalized.startsWith(QStringLiteral("pa_"))
		|| normalized == QStringLiteral("participant-name")
		|| normalized == QStringLiteral("participant_name")
		|| normalized == QStringLiteral("participant name");
}

OpenMeeting::RemoteChatSender currentChatSender(
		const std::shared_ptr<OpenMeeting::MeetingCoordinator> &coordinator,
		const QString &identity) {
	if (!coordinator || identity.isEmpty()) return {};
	const auto info = coordinator->participantInfo(identity);
	if (!info || info->isLocal || info->identity != identity) return {};
	const auto &key = info->participantKey;
	if (key.native_room_generation != coordinator->nativeRoomGeneration() ||
		key.identity != identity.toStdString() ||
		!livekit::IsParticipantTicketActive(info->participantTicket, key)) return {};
	return {coordinator->diagnosticContext().session_generation, key.native_room_generation,
		key.incarnation, QString::fromStdString(key.sid), identity};
}

QString resolveParticipantDisplayName(
	const std::shared_ptr<OpenMeeting::MeetingCoordinator> &coordinator,
	const QString &senderIdentity,
	const QString &senderName) {
	QString displayName = senderName.trimmed();
	const auto needsParticipantLookup = isChatSenderPlaceholderName(displayName);
	if (needsParticipantLookup) {
		displayName = senderIdentity;
	}
	if (coordinator && (needsParticipantLookup || displayName == senderIdentity)) {
		if (const auto info = coordinator->participantInfo(senderIdentity)) {
			const auto participantName = info->name.trimmed();
			if (!isChatSenderPlaceholderName(participantName)) {
				displayName = participantName;
			}
		} else if (!senderName.isEmpty() && senderName != senderIdentity) {
			if (const auto byName = coordinator->participantInfo(senderName)) {
				const auto participantName = byName->name.trimmed();
				if (!isChatSenderPlaceholderName(participantName)) {
					displayName = participantName;
				}
			}
		}
	}
	return displayName.isEmpty() ? QCoreApplication::translate("MeetingUI", "Participants") : displayName;
}

} // namespace

// ----------------------------------------------------
// MeetingRoomWindow implementation
// ----------------------------------------------------


MeetingRoomWindow::MeetingRoomWindow(const Config &config,
                                     std::shared_ptr<OpenMeeting::MeetingCoordinator> coordinator,
                                     QWidget *parent)
	: Ui::RpWidget(parent)
	, _config(config)
	, _coordinator(std::move(coordinator)) {
	closeStandaloneNotices();
	setObjectName("MeetingRoomWindow");
	AppTheme::markStyleMigrated(*this);
	Style::setSurfaceRole(*this, Style::SurfaceRole::WindowRoot);
	AppTheme::setTone(*this, AppTheme::Tone::Dark);
	AppTheme::observeChanges(*this, [this] {
		syncPerimeterSurfaceHosts();
		if (_topBar) _topBar->update();
		if (_encryptionPanel) _encryptionPanel->update();
		if (_bottomBar) _bottomBar->update();
		update();
		if (_stageContainer) _stageContainer->update();
	});
	if (!_coordinator) {
		_coordinator = OpenMeeting::MeetingCoordinator::create(this);
	}
	_agentCoordinator = _config.agentCoordinator;
	if (!_agentCoordinator) {
		_agentCoordinator = std::make_shared<OpenMeeting::AgentCoordinator>(
			OpenMeeting::SessionManager::instance());
	}
	_agentCoordinator->attachMeeting(_coordinator.get());
	setupMeetingTranslationServices();
	setupCameraCompletionOwner(OpenMeeting::SessionManager::instance());
	setWindowTitle(QCoreApplication::translate("MeetingUI", "Cohavora Meeting Room - %1").arg(config.displayName));
	resize(1120, 720);
	setMinimumSize(850, 560);
	if (!parent) {
		AppTheme::centerOnScreen(*this);
	}
	setMouseTracking(true);

	// Keep Qt's native frame bookkeeping consistent with the resizable HWND.
	// WM_NCCALCSIZE removes the native title bar while retaining its resize frame.
	setWindowFlags(Qt::Window | Qt::WindowSystemMenuHint | Qt::WindowMinMaxButtonsHint);
#ifdef Q_OS_LINUX
	setWindowFlag(Qt::FramelessWindowHint, true);
	installLinuxWindowFrame(*this, {
		.xcbClientShadow = true,
		.captionHitTest = [this](QPoint position) {
			return _topBar && _topBar->geometry().contains(position) &&
				_topBar->isWindowDragArea(_topBar->mapFrom(this, position));
		},
	});
#endif

	_persistVideoLayoutPreferences = true;
	_persistChatHistory = true;
	const QSettings preferences;
	const auto savedLayout = preferences.value(QStringLiteral("meeting/videoLayout"), QStringLiteral("grid")).toString();
	const auto savedCapacity = preferences.value(QStringLiteral("meeting/gridCapacity"), 9).toUInt();
	_videoPageSize = savedCapacity == 25 || savedCapacity == 49 ? savedCapacity : 9;
	_speakingOnly = preferences.value(QStringLiteral("meeting/speakingOnly"), false).toBool();
	const std::array<QString, 5> speakerLayouts = {QStringLiteral("right"), QStringLiteral("top"),
		QStringLiteral("top-left"), QStringLiteral("bottom-left"), QStringLiteral("floating")};
	for (size_t i = 0; i < speakerLayouts.size(); ++i) {
		if (savedLayout == speakerLayouts[i]) {
			_viewMode = VideoViewMode::Speaker;
			_speakerLayout = static_cast<livekit::SpeakerLayout>(i);
			break;
		}
	}
	_savedVideoLayout = _viewMode == VideoViewMode::Grid
		? QStringLiteral("grid") : speakerLayouts[static_cast<size_t>(_speakerLayout)];
	_savedGridCapacity = _videoPageSize;
	_savedSpeakingOnly = _speakingOnly;
	_hasSavedVideoLayoutPreferences = true;
	_preparingMedia = true;
	initLayout();
	if (auto sample = _coordinator->pageTiming())
		new FirstPaintTimingObserver(_bottomBar, sample);
	if (auto sample = _coordinator->joinTiming()) {
		connect(this, &QObject::destroyed, QCoreApplication::instance(), [sample] {
            sample->Finish(livekit::diagnostic::Outcome::Cancelled);
        });
		QPointer<MeetingRoomWindow> window(this);
		ObserveTimingBoundary(sample, [window] {
            return window && window->isVisible() && window->_coordinator &&
                window->_coordinator->state() == OpenMeeting::MeetingState::InMeeting &&
                window->_coordinator->isMeetingReady();
        });
	}
	setupCoordinatorBindings();
	_coordinator->setLocalAudioMuted(_config.audioMuted);
	_coordinator->setLocalVideoEnabled(_config.videoEnabled);
	_videoRenderUiGate = OpenMeeting::QtCallbackGate<MeetingRoomWindow>::Create(this);
	_remoteRenderCoalesceTimer = new QTimer(this);
	_remoteRenderCoalesceTimer->setSingleShot(true);
	_remoteRenderCoalesceTimer->setTimerType(Qt::PreciseTimer);
	connect(_remoteRenderCoalesceTimer, &QTimer::timeout, this, &MeetingRoomWindow::onRemoteRenderTick);
	_remoteRenderSession = std::make_unique<livekit::render::VideoRenderSession>(
		[this](const std::string &identity, const QImage &image,
		       livekit::render::VideoRenderFrame::Ptr frame) {
			receiveRenderedVideoFrame(
				image, QString::fromStdString(identity), std::move(frame));
		});
	_remoteRenderSession->SetFrameReadyNotification(makeVideoRenderReadyNotifier());
	_remoteRenderTimer = new QTimer(this);
	_remoteRenderTimer->setTimerType(Qt::PreciseTimer);
	connect(_remoteRenderTimer, &QTimer::timeout, this, &MeetingRoomWindow::onRemoteRenderTick);
	_remoteRenderTimer->start(100);

	// 3. Reuse Coordinator's local audio and video sources to ensure device capture connects through to WebRTC send channels
	bindLocalMediaSources();

	const auto captureUiCallbacks = _captureUiCallbacks;
	struct LocalSpeakingThrottleState {
		std::mutex mutex;
		bool lastSpeaking = false;
		float lastLevel = 0.0f;
		std::chrono::steady_clock::time_point lastPost{};
	};
	auto speakingThrottle = std::make_shared<LocalSpeakingThrottleState>();
	_localAudioSource->addSink([captureUiCallbacks, speakingThrottle](const livekit::AudioFrame &frame) {
		if (!captureUiCallbacks->active()) return;
		const auto &samples = frame.data();
		if (!samples.empty()) {
			double sum = 0.0;
			for (size_t i = 0; i < samples.size(); ++i) {
				sum += static_cast<double>(samples[i]) * samples[i];
			}
			double rms = std::sqrt(sum / static_cast<double>(samples.size()));
			float level = static_cast<float>(std::clamp(rms / 2200.0, 0.0, 1.0));
			bool speaking = (level > 0.02f);
			const auto now = std::chrono::steady_clock::now();
			{
				std::lock_guard<std::mutex> lock(speakingThrottle->mutex);
				const bool stateChanged = (speaking != speakingThrottle->lastSpeaking);
				const bool levelStepReady = speaking &&
					(now - speakingThrottle->lastPost >= std::chrono::milliseconds(50)) &&
					(std::abs(level - speakingThrottle->lastLevel) >= 0.03f);
				if (!stateChanged && !levelStepReady) {
					return;
				}
				speakingThrottle->lastSpeaking = speaking;
				speakingThrottle->lastLevel = speaking ? level : 0.0f;
				speakingThrottle->lastPost = now;
			}
			captureUiCallbacks->Post([speaking, level](MeetingRoomWindow *window) {
				if (window->_sessionRunning.load(std::memory_order_acquire) &&
					window->_localTile && !window->_config.audioMuted) {
					window->_localTile->setSpeaking(speaking, level);
				}
			});
		}
	});


	_localTile->setVideoActive(false);
	_localTile->setAudioMuted(_config.audioMuted);
	updateVideoLayout();

	setupSharePresentationController();
	attachCoordinatorSession();
	setupDesktopShellHooks(true);
	scheduleViewportIntent(true);

	updateRecoveryStateUi(_pendingAdmission ? OpenMeeting::MeetingState::Idle :
		(_coordinator ? _coordinator->state() : OpenMeeting::MeetingState::InMeeting), {});
}

MeetingRoomWindow::MeetingRoomWindow(
		ParticipantWindowInjectionTag,
		const Config &config,
		std::shared_ptr<OpenMeeting::MeetingCoordinator> coordinator,
		bool fullLayoutForChatPrivacy,
		QWidget *parent)
:	Ui::RpWidget(parent),
	_coordinator(std::move(coordinator)),
	_config(config) {
	// Isolated presentation fixture: the bindings, tile operations and CPU
	// renderer are production paths; no device capture or account singleton.
	setObjectName("MeetingRoomWindowParticipantFixture");
	AppTheme::markStyleMigrated(*this);
	Style::setSurfaceRole(*this, Style::SurfaceRole::WindowRoot);
	AppTheme::setTone(*this, AppTheme::Tone::Dark);
	AppTheme::observeChanges(*this, [this] {
		syncPerimeterSurfaceHosts();
		if (_topBar) _topBar->update();
		if (_encryptionPanel) _encryptionPanel->update();
		if (_bottomBar) _bottomBar->update();
		update();
		if (_stageContainer) _stageContainer->update();
	});
	if (fullLayoutForChatPrivacy) {
		initLayout();
	} else {
		_topBar = new RoomTopBarWidget(this);
		_stageContainer = new QWidget(this);
		Style::setSurfaceRole(*_stageContainer, Style::SurfaceRole::MediaCanvasExcluded);
		_bottomBar = new RoomBottomBarWidget(this);
		_localTile = new VideoTileWidget(_config.displayName, true, _stageContainer);
		_localTile->setIdentity("local");
		bindTileInteractions(_localTile);
		_localTile->setAudioMuted(true);
		_localTile->setVideoActive(false);
		_inviteHintBanner = new QLabel(_stageContainer);
		_recoveryBanner = new RecoveryBannerLabel(_stageContainer);
		_recoveryBanner->hide();
		setupInvitationBinding();
		setupWhiteboardBinding();
		setupVideoPagingControls();
		setupLiveCaptionBanner();
	}
	_remoteRenderSession = std::make_unique<livekit::render::VideoRenderSession>(
		[this](const std::string &identity, const QImage &image,
		       livekit::render::VideoRenderFrame::Ptr frame) {
			receiveRenderedVideoFrame(
				image, QString::fromStdString(identity), std::move(frame));
		});
	_remoteRenderSession->UseQtCpuBackend();
	resize(1120, 720);
	_stageContainer->setGeometry(0, 56, 1120, 588);
	bindLocalMediaSources();
	setupCoordinatorBindings();
	_sharePresentationEnabled = false;
	setupSharePresentationController();
	attachCoordinatorSession();
	setupDesktopShellHooks(false);
	scheduleViewportIntent(true);
}

MeetingRoomWindow::MeetingRoomWindow(
		CameraOwnerInjectionTag,
		const Config &config,
		std::shared_ptr<livekit::CameraSourceManager> cameraManager,
		OpenMeeting::SessionManager &sessionManager,
		QWidget *parent)
:	Ui::RpWidget(parent),
	_config(config),
	_cameraManager(std::move(cameraManager)) {
	setObjectName("MeetingRoomWindowCameraOwnerFixture");
	AppTheme::markStyleMigrated(*this);
	Style::setSurfaceRole(*this, Style::SurfaceRole::WindowRoot);
	AppTheme::setTone(*this, AppTheme::Tone::Dark);
	AppTheme::observeChanges(*this, [this] {
		syncPerimeterSurfaceHosts();
		if (_topBar) _topBar->update();
		if (_encryptionPanel) _encryptionPanel->update();
		if (_bottomBar) _bottomBar->update();
		update();
		if (_stageContainer) _stageContainer->update();
	});
	_topBar = new RoomTopBarWidget(this);
	_stageContainer = new QWidget(this);
	Style::setSurfaceRole(*_stageContainer, Style::SurfaceRole::MediaCanvasExcluded);
	_bottomBar = new RoomBottomBarWidget(this);
	_localTile = new VideoTileWidget(
		QCoreApplication::translate("MeetingUI", "%1 (Me)").arg(_config.displayName),
		true,
		_stageContainer);
	_localTile->setIdentity("local");
	_localTile->setVideoActive(_config.videoEnabled);
	setupCameraCompletionOwner(sessionManager);
	bindCameraDeviceChanges();
}

MeetingRoomWindow::~MeetingRoomWindow() {
	if (_videoCanvasBinding) _videoCanvasBinding->revoke();
	MeetingUI::Platform::DisconnectUiaForWidgetTree(this);
	_osNetworkMonitor.reset();
	endPushToTalk();
	if (_screenLockMonitor) {
		_screenLockMonitor->stop();
	}
	if (_systemPowerMonitor) {
		_systemPowerMonitor->stop();
	}
	if (_cameraDeviceMonitor) {
		_cameraDeviceMonitor->stop();
	}
	cancelCameraDiscovery();
	if (_mediaIntentGeneration != 0) {
		_mediaIntent.EndSession(_mediaIntentGeneration);
		_mediaIntentGeneration = 0;
	}
	if (_appEventFilterInstalled && qApp) {
		qApp->removeEventFilter(this);
		_appEventFilterInstalled = false;
	}
	if (_sharePresentationController) {
		_sharePresentationController->shutdown(false);
	}
	_screenShareActive = false;
	syncMainWindowCaptureExclusion();
	retireVideoEffectsDialog(true);
	retirePollStandaloneWindow(true);
	retirePerimeterSurfaceHosts();
	if (_agentCoordinator && _coordinator &&
		_agentCoordinator->attachedMeeting() == _coordinator.get()) {
		_agentCoordinator->attachMeeting(nullptr);
	}
    _remoteControlUi.reset();
	if (_videoPagingControls) {
		_videoPagingControls->retire();
	}
	if (_danmakuOverlay) {
		_danmakuOverlay->retire(true);
		_danmakuOverlay.clear();
	}
	if (_nativeResizeFilterInstalled && qApp) qApp->removeNativeEventFilter(this);
	dismissDepartureNotice();
	invalidateCameraCompletion();
	stopLiveKitSession();
	_localRecorder.reset();
	MeetingUI::Platform::ScheduleUiaIdleCleanup();
#if defined(__linux__) && defined(__GLIBC__)
	SchedulePostRoomAllocatorTrim();
#endif
}

void MeetingRoomWindow::showEvent(QShowEvent *e) {
	Ui::RpWidget::showEvent(e);
	_logicalWindowVisible = true;
	updateChatUnread();
	updateStageGeometry();
	syncPerimeterSurfaceHosts();
	syncPerimeterMediaLoadFreeze();
	setupNativeWindow();
	tryActivateGpuBackend();
	scheduleViewportIntent(true);
	updateVideoLayout();
}

void MeetingRoomWindow::hideEvent(QHideEvent *e) {
	_logicalWindowVisible = false;
	if (_sidebarSlideAnim) _sidebarSlideAnim->stop();
	_recoveryBannerHiding = false;
	if (_recoveryBannerAnim) _recoveryBannerAnim->stop();
	if (_layoutPopup) _layoutPopup->hide();
	if (_videoPagingControls) _videoPagingControls->setOverlayActive(false);
	if (_danmakuOverlay) _danmakuOverlay->syncGeometry();
	retirePerimeterSurfaceHosts();
	scheduleViewportIntent(true);
	updateVideoLayout();
	Ui::RpWidget::hideEvent(e);
}

void MeetingRoomWindow::moveEvent(QMoveEvent *e) {
	Ui::RpWidget::moveEvent(e);
	syncPerimeterSurfaceOrigins();
	if (_videoPagingControls && _videoPagingControls->isFloatingOverlay()) {
		_videoPagingControls->syncOverlayGeometry();
	}
}

void MeetingRoomWindow::changeEvent(QEvent *e) {
	Ui::RpWidget::changeEvent(e);
	if (e && e->type() == QEvent::WindowStateChange) {
		if (_topBar) {
			_topBar->setMaximized(isMaximized() || isFullScreen());
		}
		if (_sharePresentationController) {
			_sharePresentationController->onMainWindowStateChanged();
		}
		updateChatUnread();
		updateStageGeometry();
		scheduleViewportIntent(true);
		updateVideoLayout();
	} else if (e && e->type() == QEvent::LanguageChange) {
		if (_topBar) _topBar->update();
		if (_bottomBar) _bottomBar->update();
		const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
			? AppTheme::Tone::Dark
			: AppTheme::Tone::Light;
		if (_danmakuComposer) _danmakuComposer->setTone(tone);
		if (_pollPanel) _pollPanel->setTone(tone);
		update();
	}
}

bool MeetingRoomWindow::hasActiveOwnedModalOrPopup() const {
	const auto isOwnedByRoom = [this](const QWidget *candidate) {
		for (const QWidget *cur = candidate; cur; cur = cur->parentWidget()) {
			if (cur == this) return true;
		}
		return false;
	};
	if (const QWidget *popup = QApplication::activePopupWidget(); popup && isOwnedByRoom(popup)) {
		return true;
	}
	if (const QWidget *modal = QApplication::activeModalWidget(); modal && modal != this && isOwnedByRoom(modal)) {
		return true;
	}
	for (const QMenu *menu : findChildren<QMenu *>()) {
		if (menu && menu->isVisible()) return true;
	}
	for (const QDialog *dlg : findChildren<QDialog *>()) {
		if (!dlg || dlg == _effectsDialog.data() || dlg == _pollStandaloneWindow.data()) continue;
		if (dlg->isVisible() && dlg->isModal()) return true;
	}
	return false;
}

void MeetingRoomWindow::dismissOwnedPopupsAndModals() {
	const auto isOwnedByRoom = [this](const QWidget *candidate) {
		for (const QWidget *cur = candidate; cur; cur = cur->parentWidget()) {
			if (cur == this) return true;
		}
		return false;
	};
	QList<QPointer<QMenu>> menus;
	for (QMenu *menu : findChildren<QMenu *>()) {
		if (menu) menus.append(QPointer<QMenu>(menu));
	}
	if (auto *popupMenu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
		if (isOwnedByRoom(popupMenu) && !menus.contains(popupMenu)) {
			menus.append(QPointer<QMenu>(popupMenu));
		}
	}
	for (const auto &menu : menus) {
		if (menu && menu->isVisible()) {
			menu->close();
		}
	}

	QList<QPointer<QDialog>> dialogs;
	for (QDialog *dlg : findChildren<QDialog *>()) {
		if (!dlg || dlg == _effectsDialog.data() || dlg == _pollStandaloneWindow.data()) continue;
		dialogs.append(QPointer<QDialog>(dlg));
	}
	for (QWidget *top : QApplication::topLevelWidgets()) {
		auto *dlg = qobject_cast<QDialog *>(top);
		if (!dlg || dlg == _effectsDialog.data() || dlg == _pollStandaloneWindow.data()) continue;
		if (isOwnedByRoom(dlg) && !dialogs.contains(dlg)) {
			dialogs.append(QPointer<QDialog>(dlg));
		}
	}
	for (const auto &dlg : dialogs) {
		if (dlg && (dlg->isVisible() || dlg->isModal())) {
			dlg->reject();
		}
	}
}

void MeetingRoomWindow::scheduleDeferredSelfDelete(int delayMs) {
	if (_deferredSelfDeletePending) return;
	auto *app = QCoreApplication::instance();
	if (!app) return;
	_deferredSelfDeletePending = true;
	QPointer<MeetingRoomWindow> self(this);
	QTimer::singleShot(delayMs, app, [self] {
		if (!self) return;
		self->_deferredSelfDeletePending = false;
		if (QThread::currentThread()->loopLevel() > 1 || self->hasActiveOwnedModalOrPopup()) {
			self->dismissOwnedPopupsAndModals();
			self->scheduleDeferredSelfDelete(10);
			return;
		}
		// A filtered DeferredDelete leaves Qt's internal deleteLater flag set,
		// so a subsequent deleteLater() can be silently dropped; delete directly
		// on this fresh top-level GUI turn once no nested loop or child modal remains.
		delete self.data();
	});
}

bool MeetingRoomWindow::eventHook(QEvent *e) {
	if (e && e->type() == QEvent::DeferredDelete &&
		(QThread::currentThread()->loopLevel() > 1 || hasActiveOwnedModalOrPopup())) {
		dismissOwnedPopupsAndModals();
		scheduleDeferredSelfDelete(0);
		return true;
	}
	return Ui::RpWidget::eventHook(e);
}

void MeetingRoomWindow::closeEvent(QCloseEvent *e) {
	if (e && e->spontaneous() && requiresLeaveConfirmationOnClose()) {
		e->ignore();
		handleEndMeetingClicked();
		return;
	}
	dismissDepartureNotice();
	retirePerimeterSurfaceHosts();
	if (!_closeRequested) {
		_closeRequested = true;
		const bool requestLeave = !_closingForSessionInvalidation &&
			!OpenMeeting::SessionManager::instance().isSessionInvalidating();
		stopLiveKitSession(requestLeave);
	}
	if (QThread::currentThread()->loopLevel() > 1 || hasActiveOwnedModalOrPopup()) {
		dismissOwnedPopupsAndModals();
		if (testAttribute(Qt::WA_DeleteOnClose)) {
			setAttribute(Qt::WA_DeleteOnClose, false);
			scheduleDeferredSelfDelete(0);
		}
	}
	Ui::RpWidget::closeEvent(e);
}

void MeetingRoomWindow::setupNativeWindow() {
#if defined(Q_OS_WIN)
	_handle = reinterpret_cast<HWND>(winId());
	if (!_handle) return;
	if (!_nativeResizeFilterInstalled) {
		qApp->installNativeEventFilter(this);
		_nativeResizeFilterInstalled = true;
	}
	// Qt owns the fullscreen HWND style and monitor geometry. Reinstalling a
	// resize frame during restore can turn its delayed native state back normal.
	if (isFullScreen()) return;

	const LONG_PTR style = GetWindowLongPtr(_handle, GWL_STYLE);
	// Windows 10 can paint a native caption even with our thin NCCALCSIZE
	// inset. Keep the resize frame, but let only the Qt top bar own the caption.
	const LONG_PTR decoratedStyle =
		(style & ~LONG_PTR(WS_CAPTION)) | WS_THICKFRAME | WS_SYSMENU |
		WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CLIPCHILDREN;
	if (style != decoratedStyle) {
		SetWindowLongPtr(_handle, GWL_STYLE, decoratedStyle);
	}

	MARGINS margins = { 1, 1, 1, 1 };
	DwmExtendFrameIntoClientArea(_handle, &margins);

	DWORD preference = 2; // DWMWCP_ROUND
	DwmSetWindowAttribute(_handle, 33, &preference, sizeof(preference));

	if (style != decoratedStyle) {
		SetWindowPos(_handle, nullptr, 0, 0, 0, 0,
			SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	}
#endif
	syncMainWindowCaptureExclusion();
}

void MeetingRoomWindow::initLayout() {
	_topBar = new RoomTopBarWidget(this);
	connect(_topBar, &RoomTopBarWidget::windowDragRequested, this, [this]() {
		if (isFullScreen()) {
			return;
		}
		if (auto *handle = windowHandle()) {
			handle->startSystemMove();
		}
	});
	const QString mId = effectiveMeetingId();
	if (!mId.isEmpty()) {
		_topBar->setMeetingId(mId);
		setWindowTitle(QCoreApplication::translate("MeetingUI", "Cohavora - Meeting ID: %1").arg(mId));
	}
	_stageContainer = new QWidget(this);
	Style::setSurfaceRole(*_stageContainer, Style::SurfaceRole::MediaCanvasExcluded);
	if ((_videoCanvas = livekit::render::CreateVideoCanvas(_stageContainer, &_renderDiagnostics))) {
		Style::setSurfaceRole(*_videoCanvas, Style::SurfaceRole::MediaCanvasExcluded);
		_videoCanvas->setGeometry(_stageContainer->rect());
		_videoCanvas->hide();
		setupVideoCanvasInteractions();
	} else {
		LogToConsole(LogCategory::WebRTC, "RENDER",
			QCoreApplication::translate("MeetingUI", "Qt CPU video backend: ") + livekit::render::RenderDiagnosticsSafeSummary(_renderDiagnostics));
	}
	_bottomBar = new RoomBottomBarWidget(this);

	_participantsSidebar = new OpenMeeting::ParticipantsSidebarWidget(_coordinator, this);
	_participantsSidebar->hide();
	connect(_participantsSidebar, &OpenMeeting::ParticipantsSidebarWidget::localMicrophoneRequested,
		this, &MeetingRoomWindow::requestLocalMicrophone);
	connect(_participantsSidebar, &OpenMeeting::ParticipantsSidebarWidget::localCameraRequested,
		this, &MeetingRoomWindow::requestLocalCamera);
	connect(_participantsSidebar, &OpenMeeting::ParticipantsSidebarWidget::closeRequested, this, [this]() {
		switchSidebar(ActiveSidebar::None);
	});

	_chatSidebar = new OpenMeeting::MeetingChatSidebarWidget(this);
	_chatSidebar->setMeetingInfo(mId, windowTitle());
	_chatSidebar->hide();
	_chatSaveTimer = new QTimer(this);
	_chatSaveTimer->setSingleShot(true);
	connect(_chatSaveTimer, &QTimer::timeout, this, &MeetingRoomWindow::flushPersistedMeetingChat);
	loadPersistedMeetingChat();
	connect(_chatSidebar, &OpenMeeting::MeetingChatSidebarWidget::closeRequested, this, [this]() {
		switchSidebar(ActiveSidebar::None);
	});
	_transcriptSidebar = new OpenMeeting::MeetingTranscriptSidebarWidget(this);
	_transcriptSidebar->setMeetingInfo(mId, windowTitle());
	{
		const auto &prefs = _cameraSessionManager
			? _cameraSessionManager->mediaPreferences()
			: OpenMeeting::SessionManager::instance().mediaPreferences();
		_transcriptSidebar->setDisplayMode(prefs.liveCaptionDisplayMode);
	}
	_transcriptSidebar->hide();
	_minutesService = new OpenMeeting::MeetingMinutesService(_agentCoordinator.get(), nullptr, this);
	_transcriptSaveTimer = new QTimer(this);
	_transcriptSaveTimer->setSingleShot(true);
	connect(_transcriptSaveTimer, &QTimer::timeout,
		this, [this] { flushPersistedMeetingTranscript(); });
	loadPersistedMeetingTranscript();
	connect(_transcriptSidebar, &OpenMeeting::MeetingTranscriptSidebarWidget::closeRequested, this, [this]() {
		if (_activeSidebar == ActiveSidebar::Transcript) {
			switchSidebar(ActiveSidebar::None);
		}
	});
	connect(_transcriptSidebar, &OpenMeeting::MeetingTranscriptSidebarWidget::toggleTranscriptionRequested,
		this, [this]() {
			if (_meetingTranslator && _meetingTranslator->isRunning()) {
				stopLocalMeetingTranslation();
			} else {
				startLocalMeetingTranslation(true);
			}
		});
	connect(_transcriptSidebar, &OpenMeeting::MeetingTranscriptSidebarWidget::generateMinutesRequested,
		this, [this]() {
			if (!_minutesService || !_transcriptSidebar || !_transcriptSidebar->model()) {
				return;
			}
			const auto &entries = _transcriptSidebar->model()->entries();
			if (entries.isEmpty()) {
				return;
			}
			const bool roomEncrypted = _room && _room->e2ee_manager() &&
				_room->e2ee_manager()->enabled() &&
				_room->e2ee_manager()->encryption_type() != livekit::EncryptionType::NONE;
			const bool encrypted = roomEncrypted || (_coordinator && _coordinator->requiresEncryption());
			_transcriptSidebar->switchToMinutesTab();
			_minutesService->generateMinutes(
				effectiveMeetingId(),
				windowTitle(),
				entries,
				collectTranscriptParticipantNames(),
				encrypted
					? OpenMeeting::MinutesEncryptionPolicy::Encrypted
					: OpenMeeting::MinutesEncryptionPolicy::Unencrypted,
				true);
		});
	connect(_transcriptSidebar, &OpenMeeting::MeetingTranscriptSidebarWidget::archiveDirty,
		this, &MeetingRoomWindow::scheduleTranscriptSave);
	connect(_transcriptSidebar, &OpenMeeting::MeetingTranscriptSidebarWidget::minutesEdited,
		this, [this](const OpenMeeting::MeetingMinutesDocument &) {
			_minutesSavePending = true;
			flushPersistedMeetingTranscript();
		});
	connect(_minutesService, &OpenMeeting::MeetingMinutesService::generatingChanged,
		this, [this](bool generating) {
			if (_transcriptSidebar) {
				_transcriptSidebar->setMinutesGenerating(generating);
			}
		});
	connect(_minutesService, &OpenMeeting::MeetingMinutesService::minutesGenerated,
		this, [this](const OpenMeeting::MeetingMinutesDocument &doc) {
			if (_transcriptSidebar) {
				_transcriptSidebar->setMinutesDocument(doc);
				_minutesSavePending = true;
				if (_transcriptSidebar->model()) {
					_lastMinutesTranscriptCount = _transcriptSidebar->model()->entries().size();
				}
			}
			flushPersistedMeetingTranscript();
		});
	connect(_minutesService, &OpenMeeting::MeetingMinutesService::generationFailed,
		this, [this](const QString &safeError) {
			if (_transcriptSidebar) {
				_transcriptSidebar->showMinutesError(safeError);
			}
		});
	_copilotSidebar = new OpenMeeting::CopilotSidebarWidget(_agentCoordinator.get(), this);
	_copilotSidebar->setInnerLeftEdgeShadowEnabled(true);
	_copilotSidebar->hide();
	connect(_copilotSidebar, &OpenMeeting::CopilotSidebarWidget::closeRequested, this, [this]() {
		if (_activeSidebar == ActiveSidebar::Copilot) {
			switchSidebar(ActiveSidebar::None);
		}
	});
	connect(_copilotSidebar, &OpenMeeting::CopilotSidebarWidget::expandToggleRequested, this, [this]() {
		_copilotExpanded = !_copilotExpanded;
		if (_copilotSidebar) {
			_copilotSidebar->setExpanded(_copilotExpanded);
		}
		if (_activeSidebar == ActiveSidebar::Copilot) {
			QResizeEvent ev(size(), size());
			resizeEvent(&ev);
		}
	});
	connect(_copilotSidebar, &OpenMeeting::CopilotSidebarWidget::openSettingsRequested, this, [this]() {
		openCopilotSettingsDialog();
	});
	connect(_copilotSidebar, &OpenMeeting::CopilotSidebarWidget::openSettingsPageRequested, this, [this](int pageIndex, int subTabIndex) {
		if (_config.openSettingsPage) {
			_config.openSettingsPage(pageIndex, subTabIndex, shareOverlayDialogParent());
		} else {
			openCopilotSettingsDialog();
		}
	});
	connect(_chatSidebar, &OpenMeeting::MeetingChatSidebarWidget::messageSent, this, [this](const QString &text) {
		const QString recipientId = _chatSidebar ? _chatSidebar->currentRecipientIdentity() : QString();
		const QString recipientName = _chatSidebar ? _chatSidebar->currentRecipientName() : QString();
		QString msgId = QString("msg_%1_%2").arg(QDateTime::currentMSecsSinceEpoch()).arg(QRandomGenerator::global()->bounded(1000));
		int64_t seq = _coordinator ? _coordinator->nextSequenceNumber() : (QDateTime::currentMSecsSinceEpoch() * 1000);
		OpenMeeting::ChatMessageItem item;
		item.id = msgId;
		item.senderIdentity = "local";
		item.senderName = QCoreApplication::translate("MeetingUI", "%1 (Me)").arg(_config.displayName);
		item.text = text;
		item.timestamp = QDateTime::currentMSecsSinceEpoch();
		item.seq = seq;
		item.displayOrder = _coordinator ? _coordinator->nextChatDisplayOrder() : 0;
		item.isMine = true;
		item.status = OpenMeeting::MessageSendStatus::Sending;
		item.isPrivate = !recipientId.isEmpty();
		item.recipientIdentity = recipientId;
		item.recipientName = recipientName;
		_chatSidebar->appendMessage(item);

		if (_coordinator) {
			_coordinator->sendChatMessage(text, msgId, seq, recipientId);
		}
		if (!item.isPrivate && _agentCoordinator) {
			_agentCoordinator->recordMeetingChatMessage(item.senderName, text, true);
		}
		LogToConsole(LogCategory::Participant, "CHAT_TEXT_SENT",
			QStringLiteral("bytes=%1").arg(text.toUtf8().size()));
	});

	connect(_chatSidebar, &OpenMeeting::MeetingChatSidebarWidget::imageSent, this, [this](const QString &fileName, const QByteArray &data) {
		const QString recipientId = _chatSidebar ? _chatSidebar->currentRecipientIdentity() : QString();
		const QString recipientName = _chatSidebar ? _chatSidebar->currentRecipientName() : QString();
		QString msgId = QString("img_%1_%2").arg(QDateTime::currentMSecsSinceEpoch()).arg(QRandomGenerator::global()->bounded(1000));
		int64_t seq = _coordinator ? _coordinator->nextSequenceNumber() : (QDateTime::currentMSecsSinceEpoch() * 1000);
		OpenMeeting::ChatMessageItem item;
		item.id = msgId;
		item.senderIdentity = "local";
		item.senderName = QCoreApplication::translate("MeetingUI", "%1 (Me)").arg(_config.displayName);
		item.type = OpenMeeting::ChatMessageType::Image;
		item.fileName = fileName;
		item.fileSize = data.size();
		item.fileData = data;
		item.localFilePath = _chatSidebar ? _chatSidebar->takePendingLocalFilePath() : QString();
		item.timestamp = QDateTime::currentMSecsSinceEpoch();
		item.seq = seq;
		item.displayOrder = _coordinator ? _coordinator->nextChatDisplayOrder() : 0;
		item.isMine = true;
		item.status = OpenMeeting::MessageSendStatus::Sending;
		item.progress = 0;
		item.isPrivate = !recipientId.isEmpty();
		item.recipientIdentity = recipientId;
		item.recipientName = recipientName;
		_chatSidebar->appendMessage(item);

		if (_coordinator) {
			_coordinator->sendChatMediaMessage(msgId, "image", fileName, data, seq, recipientId);
		}
		LogToConsole(LogCategory::Participant, "CHAT_IMAGE_SENT",
			QStringLiteral("bytes=%1").arg(data.size()));
	});

	connect(_chatSidebar, &OpenMeeting::MeetingChatSidebarWidget::fileSent, this, [this](const QString &fileName, const QByteArray &data) {
		const QString recipientId = _chatSidebar ? _chatSidebar->currentRecipientIdentity() : QString();
		const QString recipientName = _chatSidebar ? _chatSidebar->currentRecipientName() : QString();
		QString msgId = QString("file_%1_%2").arg(QDateTime::currentMSecsSinceEpoch()).arg(QRandomGenerator::global()->bounded(1000));
		int64_t seq = _coordinator ? _coordinator->nextSequenceNumber() : (QDateTime::currentMSecsSinceEpoch() * 1000);
		OpenMeeting::ChatMessageItem item;
		item.id = msgId;
		item.senderIdentity = "local";
		item.senderName = QCoreApplication::translate("MeetingUI", "%1 (Me)").arg(_config.displayName);
		item.type = OpenMeeting::ChatMessageType::File;
		item.fileName = fileName;
		item.fileSize = data.size();
		item.fileData = data;
		item.localFilePath = _chatSidebar ? _chatSidebar->takePendingLocalFilePath() : QString();
		item.timestamp = QDateTime::currentMSecsSinceEpoch();
		item.seq = seq;
		item.displayOrder = _coordinator ? _coordinator->nextChatDisplayOrder() : 0;
		item.isMine = true;
		item.status = OpenMeeting::MessageSendStatus::Sending;
		item.progress = 0;
		item.isPrivate = !recipientId.isEmpty();
		item.recipientIdentity = recipientId;
		item.recipientName = recipientName;
		_chatSidebar->appendMessage(item);

		if (_coordinator) {
			_coordinator->sendChatMediaMessage(msgId, "file", fileName, data, seq, recipientId);
		}
		LogToConsole(LogCategory::Participant, "CHAT_FILE_SENT",
			QStringLiteral("bytes=%1").arg(data.size()));
	});

	connect(_chatSidebar, &OpenMeeting::MeetingChatSidebarWidget::retryRequested, this, [this](const QString &msgId) {
		if (!_coordinator || !_chatSidebar) return;
		auto msg = _chatSidebar->findMessage(msgId);
		if (msg.id.isEmpty()) return;

		_chatSidebar->updateMessageStatus(msgId, OpenMeeting::MessageSendStatus::Sending, 0);

		if (msg.type == OpenMeeting::ChatMessageType::Text) {
			_coordinator->sendChatMessage(msg.text, msgId, msg.seq, msg.recipientIdentity);
		} else if (msg.type == OpenMeeting::ChatMessageType::Image ||
				   msg.type == OpenMeeting::ChatMessageType::File) {
			QByteArray payload = msg.fileData;
			if (payload.isEmpty() && !msg.localFilePath.isEmpty() && QFileInfo::exists(msg.localFilePath)) {
				QFile srcFile(msg.localFilePath);
				if (srcFile.open(QIODevice::ReadOnly)) {
					payload = srcFile.readAll();
				}
			}
			const char *kind = (msg.type == OpenMeeting::ChatMessageType::Image) ? "image" : "file";
			_coordinator->sendChatMediaMessage(msgId, kind, msg.fileName, payload, msg.seq, msg.recipientIdentity);
		}
	});

	connect(_chatSidebar, &OpenMeeting::MeetingChatSidebarWidget::recallRequested, this, [this](const QString &msgId, const QString &recipientIdentity) {
		if (!_chatSidebar) return;
		const auto item = _chatSidebar->findMessage(msgId);
		const bool attachment = item.type != OpenMeeting::ChatMessageType::Text;
		if (item.id.isEmpty() || !item.isMine || item.isRecalled || (attachment && item.seq <= 0) ||
			item.isPrivate != !recipientIdentity.isEmpty() || item.recipientIdentity != recipientIdentity) {
			return;
		}
		const auto wireId = attachment ? OpenMeeting::RemoteChatOrigin::attachmentWireId(item.seq) : msgId;
		const auto coordinator = _coordinator;
		const QPointer<MeetingRoomWindow> guard(this);
		const bool sent = coordinator && coordinator->recallChatMessage(
			wireId, recipientIdentity, attachment ? msgId : QString());
		if (!guard) return;
		if (!sent) {
			QToolTip::showText(QCursor::pos(), QCoreApplication::translate("MeetingUI", "Could not send recall. Try again."), this);
			return;
		}
		if (_chatSidebar) {
			_chatSidebar->markMessageRecalled(msgId, QStringLiteral("local"), _config.displayName, true);
		}
		if (guard) scheduleChatSave();
	});

	_localTile = new VideoTileWidget(QCoreApplication::translate("MeetingUI", "%1 (Me)").arg(_config.displayName), true, _stageContainer);
	_localTile->setIdentity("local");
	_localTile->show();

	bindTileInteractions(_localTile);

	_bottomBar->setAudioMuted(_config.audioMuted);
	_bottomBar->setVideoEnabled(_config.videoEnabled);
	_bottomBar->setParticipantCount(1);
	if (_localRecorderMicMuted) {
		_localRecorderMicMuted->store(_config.audioMuted, std::memory_order_release);
	}

	_localTile->setAudioMuted(_config.audioMuted);
	_localTile->setVideoActive(_config.videoEnabled);

	_localRecordingBanner = new RoomStageBannerLabel(Style::SurfaceRole::Banner, this);
	_localRecordingBanner->setObjectName(QStringLiteral("meetingLocalRecordingBanner"));
	_localRecordingBanner->setAlignment(Qt::AlignCenter);
	_localRecordingBanner->setWordWrap(true);
	_localRecordingBanner->setTextFormat(Qt::PlainText);
	_localRecordingBanner->hide();

	_localRecordingToastTimer = new QTimer(this);
	_localRecordingToastTimer->setSingleShot(true);
	connect(_localRecordingToastTimer, &QTimer::timeout, this, [this]() {
		_localRecordingToastActive = false;
		if (_localRecorder && _localRecorder->is_active()) {
			syncLocalRecordingUi();
		} else {
			hideLocalRecordingBanner();
		}
	});

	_inviteHintBanner = new RoomStageBannerLabel(Style::SurfaceRole::Popup, _stageContainer);
	_inviteHintBanner->setText(QCoreApplication::translate("MeetingUI", "Waiting for more participants..."));
	_inviteHintBanner->setAlignment(Qt::AlignCenter);
	Style::setSemanticState(*_inviteHintBanner, Style::SemanticState::Muted);
	MeetingUI::AppTheme::setStyleVariant(*_inviteHintBanner, "meeting-room-window-invitehintbanner");

	_recoveryBanner = new RecoveryBannerLabel(_stageContainer);
	Style::setSurfaceRole(*_recoveryBanner, Style::SurfaceRole::Popup);
	Style::setTypographyRole(*_recoveryBanner, Style::TypographyRole::Caption);
	_recoveryBanner->setAlignment(Qt::AlignCenter);
	_recoveryBanner->hide();
	setupVideoPagingControls();
	setupLiveCaptionBanner();
	setupDanmakuAndPollUi();
	setupEffectsPanelUi();

	_recoveryBannerFadeTimer = new QTimer(this);
	_recoveryBannerFadeTimer->setSingleShot(true);
	connect(_recoveryBannerFadeTimer, &QTimer::timeout, this, [this]() {
		if (!_recoveryBanner) return;
		if (isVisible() && !_recoveryBanner->isHidden() && AppTheme::animationsEnabled()) {
			ensureRecoveryBannerAnim();
			_recoveryBannerHiding = true;
			_recoveryBannerAnim->stop();
			_recoveryBannerAnim->setStartValue(_recoveryBanner->y());
			_recoveryBannerAnim->setEndValue(-std::max(36, _recoveryBanner->height()));
			_recoveryBannerAnim->start();
		} else {
			_recoveryBannerHiding = false;
			if (_recoveryBannerAnim) _recoveryBannerAnim->stop();
			_recoveryBanner->hide();
			renderOsNetworkHint();
		}
	});
	_osNetworkHintTimer = new QTimer(this);
	_osNetworkHintTimer->setSingleShot(true);
	connect(_osNetworkHintTimer, &QTimer::timeout, this, [this] {
		_osNetworkHint = cohavora::network::PathHint::None;
		renderOsNetworkHint();
	});

	_meetingTimer = new QTimer(this);
	connect(_meetingTimer, &QTimer::timeout, this, &MeetingRoomWindow::onTimerTick);
	_meetingTimer->start(1000);

	_topBar->minimizeClicked() | rpl::on_next([this] { showMinimized(); }, lifetime());
	_topBar->maximizeClicked() | rpl::on_next([this] {
		if (isMaximized()) showNormal();
		else showMaximized();
	}, lifetime());
	_topBar->closeClicked() | rpl::on_next([this] { handleEndMeetingClicked(); }, lifetime());
	_topBar->viewModeChanged() | rpl::on_next([this](VideoViewMode m) {
		_viewMode = m;
		_videoPage = 0;
		scheduleViewportIntent(true);
	}, lifetime());
#if COHAVORA_SHOW_CONSOLE_BUTTON
	_topBar->consoleClicked() | rpl::on_next([this] {
		MeetingLogConsoleWindow::Instance().show();
		MeetingLogConsoleWindow::Instance().raise();
		MeetingLogConsoleWindow::Instance().activateWindow();
	}, lifetime());

	auto handleSimulate = [this](livekit::SimulateScenarioType type) {
        if (type == livekit::SimulateScenarioType::E2eeKeyRatchet && _room) {
            const auto manager = _room->e2ee_manager();
            if (manager && manager->enabled() && manager->encryption_type() != livekit::EncryptionType::NONE) {
                LogToConsole(LogCategory::General, "E2EE",
                    QCoreApplication::translate("MeetingUI", "Debug key rotation is unavailable in an encrypted meeting."));
                return;
            }
        }
		if (_room) {
			_room->SimulateScenario(type);
		}
		QString name;
		switch (type) {
		case livekit::SimulateScenarioType::SignalReconnect: name = "signalReconnect"; break;
		case livekit::SimulateScenarioType::FullReconnect: name = "fullReconnect"; break;
		case livekit::SimulateScenarioType::SpeakerUpdate: name = "speakerUpdate"; break;
		case livekit::SimulateScenarioType::NodeFailure: name = "nodeFailure"; break;
		case livekit::SimulateScenarioType::Migration: name = "migration"; break;
		case livekit::SimulateScenarioType::ServerLeave: name = "serverLeave"; break;
		case livekit::SimulateScenarioType::SwitchCandidate: name = "switchCandidate"; break;
		case livekit::SimulateScenarioType::E2eeKeyRatchet: name = "e2eeKeyRatchet"; break;
		case livekit::SimulateScenarioType::ParticipantName: name = "participantName"; break;
		case livekit::SimulateScenarioType::ParticipantMetadata: name = "participantMetadata"; break;
		case livekit::SimulateScenarioType::Clear: name = "clear"; break;
		}
		LogToConsole(LogCategory::General, "SIMULATE", QCoreApplication::translate("MeetingUI", "Scenario simulation triggered: %1").arg(name));
	};

	_topBar->simulateScenarioRequested() | rpl::on_next(handleSimulate, lifetime());
	_bottomBar->simulateScenarioRequested() | rpl::on_next(handleSimulate, lifetime());
#endif
	_bottomBar->openLogConsoleRequested() | rpl::on_next([this] {
		MeetingLogConsoleWindow::Instance().show();
		MeetingLogConsoleWindow::Instance().raise();
		MeetingLogConsoleWindow::Instance().activateWindow();
	}, lifetime());
	_bottomBar->toggleHandRequested() | rpl::on_next([this] {
		if (_coordinator) {
			_coordinator->toggleLocalHandRaised();
		}
	}, lifetime());
	_bottomBar->dtmfKeypadRequested() | rpl::on_next([this] {
		showSipDtmfKeypad();
	}, lifetime());
	_bottomBar->startLocalRecordingRequested() | rpl::on_next([this] {
		startLocalMeetingRecording();
	}, lifetime());
	_bottomBar->pauseLocalRecordingRequested() | rpl::on_next([this] {
		pauseLocalMeetingRecording();
	}, lifetime());
	_bottomBar->resumeLocalRecordingRequested() | rpl::on_next([this] {
		resumeLocalMeetingRecording();
	}, lifetime());
	_bottomBar->stopLocalRecordingRequested() | rpl::on_next([this] {
		stopLocalMeetingRecording(true);
	}, lifetime());

	_bottomBar->toggleAudioRequested() | rpl::on_next([this](bool muted) {
		requestLocalMicrophone(muted);
		LogToConsole(LogCategory::Media, "AUDIO", muted ? QCoreApplication::translate("MeetingUI", "User muted the microphone") : QCoreApplication::translate("MeetingUI", "User requested to enable the microphone"));
	}, lifetime());

	_bottomBar->toggleSpeakerRequested() | rpl::on_next([this](bool muted) {
		setSpeakerOutputMuted(muted);
		LogToConsole(LogCategory::Media, "SPEAKER", muted ? QCoreApplication::translate("MeetingUI", "User muted speaker output") : QCoreApplication::translate("MeetingUI", "User requested to enable speaker output"));
	}, lifetime());

	setupInvitationBinding();

	setupWhiteboardBinding();

	_bottomBar->participantsClicked() | rpl::on_next([this] {
		switchSidebar(ActiveSidebar::Participants);
	}, lifetime());

	_bottomBar->chatClicked() | rpl::on_next([this] {
		switchSidebar(ActiveSidebar::Chat);
	}, lifetime());
	_bottomBar->transcriptClicked() | rpl::on_next([this] {
		switchSidebar(ActiveSidebar::Transcript);
	}, lifetime());
	_bottomBar->copilotClicked() | rpl::on_next([this] {
		switchSidebar(ActiveSidebar::Copilot);
	}, lifetime());
	_bottomBar->pollClicked() | rpl::on_next([this] {
		if (_pollDetached && _pollStandaloneWindow) {
			if (_pollStandaloneWindow->isVisible()) {
				embedPollPanelFromWindow(false);
			} else {
				_pollStandaloneWindow->show();
				_pollStandaloneWindow->raise();
				_pollStandaloneWindow->activateWindow();
				if (_bottomBar) _bottomBar->setActiveSidebar(12);
			}
			return;
		}
		switchSidebar(ActiveSidebar::Polls);
	}, lifetime());
	_bottomBar->danmakuClicked() | rpl::on_next([this] {
		toggleDanmakuComposer();
	}, lifetime());
	_bottomBar->danmakuSendRequested() | rpl::on_next([this](const QString &rawText) {
		if (!_coordinator) {
			return;
		}
		const QByteArray utf8 = rawText.toUtf8();
		const auto sanitized = cohavora::danmaku::SanitizeDanmakuText(
			std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
		if (!sanitized.ok) {
			if (_bottomBar) {
				_bottomBar->showDanmakuHint(
					QCoreApplication::translate("MeetingUI", "Message must be 1 to 80 characters"));
			}
			return;
		}
		QFont measureFont = QGuiApplication::font();
		measureFont.setPixelSize(14);
		const QFontMetrics fm(measureFont);
		const QString cleanQt = QString::fromUtf8(
			sanitized.text.data(), static_cast<int>(sanitized.text.size()));
		cohavora::danmaku::DanmakuSendInput input;
		input.style = cohavora::danmaku::DanmakuStyle::Scroll;
		input.color_index = 0;
		input.size_tier = cohavora::danmaku::DanmakuSizeTier::Normal;
		input.text = sanitized.text;
		input.measured_width_px = static_cast<float>(fm.horizontalAdvance(cleanQt) + 24);
		_coordinator->sendDanmaku(input);
	}, lifetime());
	_bottomBar->danmakuVisibilityToggled() | rpl::on_next([this](bool visible) {
		if (_danmakuOverlay) {
			_danmakuOverlay->setLocalVisible(visible);
		}
		if (_danmakuComposer) {
			_danmakuComposer->setLocalVisible(visible);
		}
		if (_bottomBar) {
			_bottomBar->setDanmakuVisible(visible);
		}
		if (_coordinator) {
			_coordinator->setDanmakuLocalVisible(visible);
		}
	}, lifetime());
	_bottomBar->effectsClicked() | rpl::on_next([this] {
		showVideoEffectsDialog();
	}, lifetime());

	if (_coordinator) {
		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::participantJoined,
			this, [this](const QString &identity, const QString &) {
			if (_chatSidebar && _chatSidebar->model()) {
				_chatSidebar->model()->restoreRemoteSender(currentChatSender(_coordinator, identity));
			}
		});

		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::chatTextEnvelopeReceived,
			this, [this](const QString &msgId, const QString &senderIdentity, const QString &senderName,
						 const QString &text, int64_t seq, bool isPrivate, const QString &recipientIdentity) {
			markChatEnvelopeHandled(senderIdentity, seq, text);
			const auto dispName = resolveParticipantDisplayName(
				_coordinator, senderIdentity, senderName);

			OpenMeeting::ChatMessageItem item;
			const uint64_t displayOrder = _coordinator ? _coordinator->nextChatDisplayOrder() : 0;
			item.id = QString::fromStdString(cohavora::chat::MakeRemoteChatUiId(
				senderIdentity.toStdString(),
				msgId.toStdString(),
				seq,
				displayOrder));
			item.senderIdentity = senderIdentity;
			item.senderName = dispName;
			item.text = text;
			item.timestamp = QDateTime::currentMSecsSinceEpoch();
			item.seq = seq;
			item.displayOrder = displayOrder;
			item.isMine = false;
			item.isPrivate = isPrivate;
			item.recipientIdentity = recipientIdentity;
			if (isPrivate && !recipientIdentity.isEmpty()) {
				item.recipientName = QCoreApplication::translate("MeetingUI", "%1 (Me)").arg(_config.displayName);
			}

			if (_chatSidebar) {
				_chatSidebar->appendMessage(item, {currentChatSender(_coordinator, senderIdentity), msgId});
			}

			updateChatUnread(true);
			scheduleChatSave();
			dispatchIncomingChatNotification(dispName, text, isPrivate);

			LogToConsole(LogCategory::Participant, "CHAT_TEXT_RECEIVED",
				QStringLiteral("bytes=%1").arg(text.toUtf8().size()));
		});

		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::chatMessageReceived,
			this, [this](const QString &senderIdentity, const QString &senderName, const QString &text, int64_t seq) {
			const QString dedupKey = senderIdentity + QLatin1Char(':') + QString::number(seq) + QLatin1Char(':') + QString::number(qHash(text));
			if (_recentChatEnvelopeKeys.removeAll(dedupKey) > 0) {
				return;
			}
			const auto dispName = resolveParticipantDisplayName(
				_coordinator, senderIdentity, senderName);

			OpenMeeting::ChatMessageItem item;
			const uint64_t displayOrder = _coordinator ? _coordinator->nextChatDisplayOrder() : 0;
			item.id = QString::fromStdString(cohavora::chat::MakeRemoteChatUiId(
				senderIdentity.toStdString(),
				std::string_view{},
				seq,
				displayOrder));
			item.senderIdentity = senderIdentity;
			item.senderName = dispName;
			item.text = text;
			item.timestamp = QDateTime::currentMSecsSinceEpoch();
			item.seq = seq;
			item.displayOrder = displayOrder;
			item.isMine = false;

			if (_chatSidebar) {
				_chatSidebar->appendMessage(item);
			}

			updateChatUnread(true);
			scheduleChatSave();
			dispatchIncomingChatNotification(dispName, text, false);

			LogToConsole(LogCategory::Participant, "CHAT_TEXT_RECEIVED",
				QStringLiteral("bytes=%1").arg(text.toUtf8().size()));
		});

		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::chatMessageRecalled,
			this, [this](const QString &msgId, const QString &senderIdentity, const QString &senderName,
						 bool isPrivate, const QString &recipientIdentity) {
			const auto coordinator = _coordinator;
			if (!_chatSidebar || !coordinator) return;
			const auto sender = currentChatSender(coordinator, senderIdentity);
			if (!sender.valid()) return;
			const auto dispName = resolveParticipantDisplayName(
				coordinator, senderIdentity, senderName);
			const QPointer<MeetingRoomWindow> guard(this);
			const auto result = _chatSidebar->markRemoteRecalled(
				{sender, msgId}, isPrivate, recipientIdentity, dispName);
			if (!result.updated) return;
			if (guard) scheduleChatSave();
			// Cancellation can synchronously notify failure. Commit the recall first.
			if (!result.receivingTransferId.isEmpty() &&
				coordinator->diagnosticContext().session_generation == sender.session) {
				coordinator->cancelChatMediaReceiving(result.receivingTransferId);
			}
		});

		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::chatMediaReceivingStarted,
			this, [this](const QString &transferId, const QString &senderIdentity, const QString &senderName,
						 const QString &mediaType, const QString &fileName, qint64 totalSize, int64_t seq,
						 bool isPrivate, const QString &recipientIdentity) {
			const auto dispName = resolveParticipantDisplayName(
				_coordinator, senderIdentity, senderName);
			const QString recipientName = (isPrivate && !recipientIdentity.isEmpty())
				? QCoreApplication::translate("MeetingUI", "%1 (Me)").arg(_config.displayName)
				: QString();

			if (_chatSidebar) {
				_chatSidebar->startReceivingMedia(
					transferId, senderIdentity, dispName, mediaType, fileName, totalSize, seq,
					isPrivate, recipientIdentity, recipientName,
					_coordinator ? _coordinator->nextChatDisplayOrder() : 0,
					currentChatSender(_coordinator, senderIdentity));
			}

			updateChatUnread(true);
			dispatchIncomingChatNotification(
				dispName,
				QCoreApplication::translate("MeetingUI", "Sent an attachment: %1").arg(fileName),
				isPrivate);

			LogToConsole(LogCategory::Participant, "CHAT_MEDIA_RECEIVING",
				QStringLiteral("type=%1 bytes=%2")
					.arg(mediaType == QStringLiteral("image") ? QStringLiteral("image") : QStringLiteral("file"))
					.arg(totalSize));
		});

		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::chatMediaReceivingProgress,
			this, [this](const QString &transferId, int progress) {
			if (_chatSidebar) {
				_chatSidebar->updateReceivingProgress(transferId, progress);
			}
		});

		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::chatMediaReceivingCompleted,
			this, [this](const QString &transferId, const QString &senderIdentity, const QString &senderName,
						 const QString &mediaType, const QString &fileName, const QByteArray &data) {
			if (_chatSidebar) {
				_chatSidebar->completeReceivingMedia(transferId, mediaType, fileName, data);
			}
			scheduleChatSave();

			LogToConsole(LogCategory::Participant, "CHAT_MEDIA_RECEIVED",
				QStringLiteral("type=%1 bytes=%2")
					.arg(mediaType == QStringLiteral("image") ? QStringLiteral("image") : QStringLiteral("file"))
					.arg(data.size()));
		});

		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::chatMediaReceivingFailed,
			this, [this](const QString &transferId, const QString &reason) {
			if (_chatSidebar) {
				_chatSidebar->failReceivingMedia(transferId, reason);
			}
			LogToConsole(LogCategory::Participant, "CHAT_MEDIA_FAILED",
				QStringLiteral("transfer_interrupted"));
		});

		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::chatMessageSendProgress,
			this, [this](const QString &messageId, int progress) {
			if (_chatSidebar) {
				_chatSidebar->updateMessageStatus(messageId, OpenMeeting::MessageSendStatus::Sending, progress);
			}
		});

		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::chatMessageSendSuccess,
			this, [this](const QString &messageId) {
			if (_chatSidebar) {
				_chatSidebar->updateMessageStatus(messageId, OpenMeeting::MessageSendStatus::Sent, 100);
			}
			scheduleChatSave();
		});

		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::chatMessageSendFailed,
			this, [this](const QString &messageId, const QString &error) {
			if (_chatSidebar) {
				_chatSidebar->updateMessageStatus(messageId, OpenMeeting::MessageSendStatus::Failed, 0, error);
			}
		});
	}

	_bottomBar->endMeetingClicked() | rpl::on_next([this] {
		handleEndMeetingClicked();
	}, lifetime());

	_bottomBar->microphoneDeviceChanged() | rpl::on_next([this](const QString &devId) {
		auto &session = OpenMeeting::SessionManager::instance();
		auto preferences = session.mediaPreferences();
		if (preferences.microphoneDeviceId == devId) {
			requestMicrophoneSwitch(devId);
		} else {
			preferences.microphoneDeviceId = devId;
			session.setMediaPreferences(preferences);
		}
	}, lifetime());

	_bottomBar->speakerDeviceChanged() | rpl::on_next([this](const QString &deviceId) {
		auto &session = OpenMeeting::SessionManager::instance();
		auto preferences = session.mediaPreferences();
		if (preferences.speakerDeviceId == deviceId) {
#ifdef Q_OS_LINUX
			requestSpeakerDevice(deviceId);
#else
			selectSpeakerDevice(deviceId);
#endif
		} else {
			preferences.speakerDeviceId = deviceId;
			session.setMediaPreferences(preferences);
		}
	}, lifetime());

	bindCameraDeviceChanges();
}

void MeetingRoomWindow::onTimerTick() {
	_elapsedSeconds++;
	_topBar->updateDuration(_elapsedSeconds);
	const bool encrypted = _room && _room->e2ee_manager() &&
		_room->e2ee_manager()->enabled() &&
		_room->e2ee_manager()->encryption_type() != livekit::EncryptionType::NONE;
	const bool e2eeActive = encrypted || (_coordinator && _coordinator->requiresEncryption());
	_topBar->setEncrypted(encrypted);
	_bottomBar->setE2eeActive(e2eeActive);
	if (_sharePresentationController) _sharePresentationController->setEncrypted(encrypted);
	if (_localRecorder && _localRecorder->is_active()) {
		syncLocalRecordingUi();
	}
}

std::function<void()> MeetingRoomWindow::makeVideoRenderReadyNotifier() {
	if (!_videoRenderUiGate) {
		_videoRenderUiGate = OpenMeeting::QtCallbackGate<MeetingRoomWindow>::Create(this);
	}
	const auto gate = _videoRenderUiGate;
	const auto queued = _remoteRenderPullQueued;
	return [gate, queued]() {
		if (!gate || !gate->active() || !queued) return;
		if (!queued->exchange(true, std::memory_order_acq_rel)) {
			if (!gate->Post([queued](MeetingRoomWindow *window) {
				queued->store(false, std::memory_order_release);
				window->onProactiveRemoteRenderWake();
			})) {
				queued->store(false, std::memory_order_release);
			}
		}
	};
}

void MeetingRoomWindow::scheduleRemoteRenderPull() {
	onProactiveRemoteRenderWake();
}

void MeetingRoomWindow::onProactiveRemoteRenderWake() {
	const bool remoteVisible = _remoteRenderSession &&
		(isVideoStageVisible() || isSharedScreenVisible() || isFloatingListVisible());
	const bool screenPreviewActive = _localScreenPreview && localScreenPreviewVisible();
	if (!remoteVisible && !screenPreviewActive) {
		return;
	}
	int activeTiles = 0;
	if (_localTile && _localTile->isVideoActive() && !_localTile->isVideoStreamPaused()) {
		++activeTiles;
	}
	for (const auto &[_, tile] : _remoteTiles) {
		if (tile && tile->isVideoActive() && !tile->isVideoStreamPaused()) {
			++activeTiles;
		}
	}
	for (const auto &[_, tile] : _remoteScreenTiles) {
		if (tile && tile->isVideoActive() && !tile->isVideoStreamPaused()) {
			++activeTiles;
		}
	}
	if (_localScreenTile && _localScreenTile->isVideoActive() && !_localScreenTile->isVideoStreamPaused()) {
		++activeTiles;
	}
	const QScreen *activeScreen = screen();
	const qreal rawHz = (activeScreen && std::isfinite(activeScreen->refreshRate()) && activeScreen->refreshRate() >= 24.0)
		? activeScreen->refreshRate()
		: 60.0;
	const qreal clampedHz = std::clamp<qreal>(rawHz, 24.0, 240.0);
	const int vsyncMs = std::clamp(static_cast<int>(std::lround(1000.0 / clampedHz)), 4, 42);
	int minIntervalMs = vsyncMs;
	if (activeTiles <= 2) {
		minIntervalMs = std::min(8, vsyncMs);
	} else if (activeTiles <= 8) {
		minIntervalMs = vsyncMs;
	} else if (activeTiles <= 24) {
		minIntervalMs = std::max(vsyncMs, 33);
	} else {
		minIntervalMs = std::max(vsyncMs, 50);
	}
	const auto minProactivePullInterval = std::chrono::milliseconds(minIntervalMs);
	const auto now = std::chrono::steady_clock::now();
	if (_lastRemoteRenderPullSteady != std::chrono::steady_clock::time_point{} &&
		now > _lastRemoteRenderPullSteady &&
		(now - _lastRemoteRenderPullSteady) < minProactivePullInterval) {
		if (_remoteRenderCoalesceTimer && !_remoteRenderCoalesceTimer->isActive()) {
			const auto remainingUs = std::chrono::duration_cast<std::chrono::microseconds>(
				minProactivePullInterval - (now - _lastRemoteRenderPullSteady)).count();
			const int delayMs = std::max(1, static_cast<int>((remainingUs + 999) / 1000));
			_remoteRenderCoalesceTimer->start(delayMs);
		}
		return;
	}
	if (_remoteRenderCoalesceTimer && _remoteRenderCoalesceTimer->isActive()) {
		_remoteRenderCoalesceTimer->stop();
	}
	onRemoteRenderTick();
}

void MeetingRoomWindow::onRemoteRenderTick() {
	_lastRemoteRenderPullSteady = std::chrono::steady_clock::now();
	if (_remoteRenderCoalesceTimer && _remoteRenderCoalesceTimer->isActive()) {
		_remoteRenderCoalesceTimer->stop();
	}
	if (_remoteRenderSession && (isVideoStageVisible() || isSharedScreenVisible() || isFloatingListVisible())) {
		_remoteRenderSession->RenderLatestFrames();
		const auto nowMs = QDateTime::currentMSecsSinceEpoch();
		if (nowMs - _lastRenderTelemetrySampleMs >= 1000) {
			_lastRenderTelemetrySampleMs = nowMs;
			if (const auto telemetry = _coordinator
					? _coordinator->sessionTelemetry().lock() : nullptr) {
				const auto statistics = _remoteRenderSession->statistics();
				if (_videoCanvas) _renderDiagnostics = _videoCanvas->renderDiagnostics();
				livekit::telemetry::RenderPipelineSample sample;
				sample.router_submitted = statistics.router.submitted;
				sample.router_replaced_before_render =
					statistics.router.replaced_before_render;
				sample.router_rejected_generation =
					statistics.router.rejected_generation;
				sample.router_rejected_binding =
					statistics.router.rejected_binding;
				sample.router_dropped_invalid = statistics.router.dropped_invalid;
				sample.router_dropped_capacity = statistics.router.dropped_capacity;
				sample.delivered_to_gpu = statistics.delivered_to_gpu;
				sample.delivered_to_qt_cpu = statistics.delivered_to_qt_cpu;
				sample.qt_cpu_conversion_failures =
					statistics.qt_cpu_conversion_failures;
				sample.rejected_track_attachments =
					statistics.rejected_track_attachments;
				sample.attached_track_count = statistics.attached_track_count;
				sample.requested_backend = livekit::render::RenderBackendName(
					_renderDiagnostics.requested_backend).toStdString();
				sample.actual_backend = livekit::render::RenderBackendName(
					_renderDiagnostics.actual_backend).toStdString();
				sample.gpu_failure = livekit::render::RenderGpuFailureName(
					_renderDiagnostics.gpu_failure).toStdString();
				sample.fallback_reason = livekit::render::RenderFallbackReasonName(
					_renderDiagnostics.fallback_reason).toStdString();
				telemetry->RecordRenderPipelineSample(std::move(sample));
			}
		}
	}
	if (_localScreenPreview && localScreenPreviewVisible()) {
		using PreviewTarget = livekit::render::VideoRenderRouter::PreviewTarget;
		const auto key = _localScreenTile->renderKey();
		bool dx11 = _videoCanvas && _videoCanvas->usesDx11();
		if (isDetachedShareFrame(key)) dx11 = _sharedWindow->usesDx11();
		else if (_floatingStripRenderKeys.count(key)) dx11 = _floatingListWindow && _floatingListWindow->usesDx11();
		const bool native = dx11 && _usingGpuBackend.load(std::memory_order_acquire);
		auto frame = _localScreenPreview->TakePreview("screen", _localScreenPreview->generation(),
			native ? PreviewTarget::Dx11 : PreviewTarget::Cpu);
		if (!frame) return;
		_localScreenTile->setVideoActive(true);
		if (_remoteRenderSession) _remoteRenderSession->RenderFrame(key.toStdString(), std::move(frame));
	} else {
		updateLocalScreenPreviewDemand();
	}
}

void MeetingRoomWindow::setScreenShareFloatingPresentationEnabled(bool enabled) {
	_sharePresentationEnabled = enabled;
	if (_sharePresentationController) {
		_sharePresentationController->setEnabled(enabled);
	}
}

QWidget *MeetingRoomWindow::shareOverlayDialogParent() const {
	if (_sharePresentationController) {
		if (auto *preferred = _sharePresentationController->preferredDialogParent()) {
			return preferred;
		}
		if (_sharePresentationController->isFloatingModeActive() || isMinimized()) {
			return nullptr;
		}
	}
	return const_cast<MeetingRoomWindow *>(this);
}

void MeetingRoomWindow::dockSidebarFromFloatingPanel(int sidebarId) {
	auto dockOne = [this](QWidget *panel) {
		if (!panel) return;
		panel->hide();
		if (panel->parentWidget() != this) {
			panel->setParent(this);
		}
	};
	if (sidebarId == 1) dockOne(_participantsSidebar);
	else if (sidebarId == 2) dockOne(_chatSidebar);
	else if (sidebarId == 3) dockOne(_copilotSidebar);
	else if (sidebarId == 4) dockOne(_transcriptSidebar);
	else if (sidebarId == 12) {
		if (_pollPanel) {
			_pollPanel->setWindowModeToggleVisible(true);
			_pollPanel->setEmbeddedMode(true);
		}
		dockOne(_pollPanel);
	}
	_activeSidebar = ActiveSidebar::None;
	if (_bottomBar) _bottomBar->setActiveSidebar(0);
	if (isVisible() && !isMinimized()) {
		QResizeEvent ev(size(), size());
		resizeEvent(&ev);
	}
}

void MeetingRoomWindow::syncShareToolbarMediaState() {
	if (!_sharePresentationController) return;
	const bool available = _bottomBar && !_bottomBar->inRecovery();
	const bool sharedAudio = available && _coordinator && _coordinator->isMeetingReady() &&
		_coordinator->systemAudioSharingAvailable();
	_sharePresentationController->setMediaState(_config.audioMuted, cameraControlActive(), available, sharedAudio);
}

void MeetingRoomWindow::setupSharePresentationController() {
	if (_sharePresentationController) return;
	ScreenSharePresentationController::HostHooks hooks;
	hooks.mainWindow = this;
	hooks.onFloatingModeChanged = [this] {
		syncFloatingListWindowVisibility();
		syncScreenShareControls();
		scheduleViewportIntent(true);
		updateVideoLayout();
	};
	hooks.onToolbarGeometryChanged = [this](const QRect &toolbarRect) {
		if (!_annotationOverlay) return;
		int yOffset = 12;
		if (toolbarRect.isValid()) {
			QScreen *targetScreen = _sharePresentationController
				? _sharePresentationController->sharedTargetScreen()
				: screen();
			if (targetScreen) {
				const int relBottom = toolbarRect.bottom() - targetScreen->geometry().top();
				if (relBottom >= 0 && relBottom < 200) {
					yOffset = std::max(12, relBottom + 10);
				}
			}
		}
		_annotationOverlay->setTopBarOffset(yOffset);
	};
	hooks.onDockSidebarBackToMain = [this](int sidebarId) {
		dockSidebarFromFloatingPanel(sidebarId);
	};
	hooks.onAudioToggle = [this] {
		if (_bottomBar && !_bottomBar->inRecovery()) requestLocalMicrophone(!_config.audioMuted);
	};
	hooks.onAudioDeviceMenu = [this](const QPoint &globalPos) {
		if (_bottomBar) _bottomBar->showAudioDeviceMenu(globalPos);
	};
	hooks.onSpeakerDeviceMenu = [this](const QPoint &globalPos) {
		if (_bottomBar) _bottomBar->showSpeakerDeviceMenu(globalPos);
	};
	hooks.onVideoToggle = [this] {
		if (_bottomBar && !_bottomBar->inRecovery()) requestLocalCamera(!cameraControlActive());
	};
	hooks.onVideoDeviceMenu = [this](const QPoint &globalPos) {
		if (_bottomBar) _bottomBar->showVideoDeviceMenu(globalPos);
	};
	hooks.onPauseToggled = [this](bool paused) {
		if (_mediaIntentGeneration != 0 && _mediaIntent.snapshot().share_active) {
			_mediaIntent.SetUserSharePaused(_mediaIntentGeneration, paused);
		}
		if (_coordinator) _coordinator->setScreenSharePaused(paused);
	};
	hooks.onSwitchShare = [this] {
		showScreenSharePicker(true);
	};
	hooks.onAnnotateToggled = [this](bool active) {
		if (active) openAnnotationOverlay();
		else closeAnnotationOverlay();
	};
	hooks.onParticipantsRequested = [this] {
		switchSidebar(ActiveSidebar::Participants);
	};
	hooks.onChatRequested = [this] {
		switchSidebar(ActiveSidebar::Chat);
	};
	hooks.onCopilotRequested = [this] {
		switchSidebar(ActiveSidebar::Copilot);
	};
	hooks.onSystemAudioRequested = [this] {
		if (!_coordinator) return;
		const auto snap = _coordinator->screenShareSnapshot();
		using AudioState = livekit::ScreenShareAudioState;
		if (snap.state == livekit::ScreenShareState::Active &&
			(snap.audio_state == AudioState::Disabled || snap.audio_state == AudioState::Failed)) {
			openScreenShareAudioPicker(snap.run_id, snap.audio_epoch);
		} else {
			showScreenShareAudioMenu(
				(_screenAudioButton && _screenAudioButton->isVisible())
					? _screenAudioButton->mapToGlobal(QPoint(0, _screenAudioButton->height()))
					: QCursor::pos(),
				shareOverlayDialogParent());
		}
	};
	hooks.onShareQualityRequested = [this] {
		openScreenShareQualityDialog();
	};
	hooks.onStopRemoteControl = [this] {
		if (_remoteControlUi) _remoteControlUi->stop();
	};
	hooks.onStopShare = [this] {
		if (_coordinator) _coordinator->stopScreenShare();
	};
	hooks.onOpenShareSettings = [this] {
		if (_config.openSettingsPage) {
			_config.openSettingsPage(0, 0, shareOverlayDialogParent());
		}
	};

	_sharePresentationController = std::make_unique<ScreenSharePresentationController>(std::move(hooks), this);
	_sharePresentationController->setEnabled(_sharePresentationEnabled);
	const auto &prefs = _cameraSessionManager
		? _cameraSessionManager->mediaPreferences()
		: OpenMeeting::SessionManager::instance().mediaPreferences();
	_sharePresentationController->setPreferences(prefs);
	syncShareToolbarMediaState();
	_sharePresentationController->setParticipantCount(_participantCount);
}

QString MeetingRoomWindow::effectiveMeetingId() const {
	const auto configured = _config.meetingId.trimmed();
	// Before admission the reused coordinator can still name the previous room.
	if (_preparingMedia && !_mediaPreparation && !configured.isEmpty() && _coordinator &&
		_coordinator->state() == OpenMeeting::MeetingState::Idle) return configured;
	const auto current = _coordinator ? _coordinator->currentMeetingId().trimmed() : QString();
	return current.isEmpty() ? configured : current;
}

QString MeetingRoomWindow::chatAccountScopeKey() const {
	if (_coordinator) {
		return _coordinator->chatAccountScopeKey();
	}
	return QStringLiteral("anonymous");
}

void MeetingRoomWindow::loadPersistedMeetingChat() {
	if (!_persistChatHistory || _chatPersistenceLoaded || !_chatSidebar) return;
	const QString mId = effectiveMeetingId();
	if (mId.isEmpty()) return;
	_chatSidebar->setMeetingInfo(mId, windowTitle());
	const QString scope = chatAccountScopeKey();
	const bool roomEncrypted = _room && _room->e2ee_manager() &&
		_room->e2ee_manager()->enabled() &&
		_room->e2ee_manager()->encryption_type() != livekit::EncryptionType::NONE;
	const bool meetingEncrypted = roomEncrypted || (_coordinator && _coordinator->requiresEncryption());
	const bool allowEncryptedPersistence = (_cameraSessionManager
		? _cameraSessionManager->meetingSecurityPreferences()
		: OpenMeeting::SessionManager::instance().meetingSecurityPreferences()).persistEncryptedMeetingHistory;
	OpenMeeting::MeetingChatStore store;
	std::optional<bool> savedE2ee;
	bool wasPlaintext = false;
	const auto saved = store.loadMessages(scope, mId, &_chatPersistenceLoaded, &savedE2ee, &wasPlaintext);
	const std::optional<bool> effectiveE2ee = (meetingEncrypted || savedE2ee == true)
		? std::optional<bool>(true)
		: (savedE2ee == false ? std::optional<bool>(false) : std::nullopt);
	if (effectiveE2ee == true && !allowEncryptedPersistence) {
		store.deleteHistory(scope, mId);
		return;
	}
	if (!effectiveE2ee.has_value() && !allowEncryptedPersistence) {
		if (!saved.isEmpty()) {
			_chatPersistenceLoaded = false;
		}
		return;
	}
	if (effectiveE2ee == true && wasPlaintext && _chatPersistenceLoaded && !saved.isEmpty()) {
		store.saveMessages(scope, mId, saved, true);
	}
	if (!saved.isEmpty()) {
		_chatSidebar->setPersistedMessages(saved);
	}
}

void MeetingRoomWindow::scheduleChatSave() {
	if (!_persistChatHistory || !_chatSaveTimer) return;
	_chatSaveTimer->start(300);
}

void MeetingRoomWindow::flushPersistedMeetingChat() {
	if (_chatSaveTimer && _chatSaveTimer->isActive()) {
		_chatSaveTimer->stop();
	}
	if (!_persistChatHistory || !_chatSidebar) return;
	const QString mId = effectiveMeetingId();
	if (mId.isEmpty()) return;
	const auto all = _chatSidebar->allMessages();
	if (all.isEmpty()) return;
	const QString scope = chatAccountScopeKey();
	const bool roomEncrypted = _room && _room->e2ee_manager() &&
		_room->e2ee_manager()->enabled() &&
		_room->e2ee_manager()->encryption_type() != livekit::EncryptionType::NONE;
	const bool meetingEncrypted = roomEncrypted || (_coordinator && _coordinator->requiresEncryption());
	const bool allowEncryptedPersistence = (_cameraSessionManager
		? _cameraSessionManager->meetingSecurityPreferences()
		: OpenMeeting::SessionManager::instance().meetingSecurityPreferences()).persistEncryptedMeetingHistory;
	OpenMeeting::MeetingChatStore store;
	if (meetingEncrypted && !allowEncryptedPersistence) {
		store.deleteHistory(scope, mId);
		return;
	}
	if (!_chatPersistenceLoaded) {
		QToolTip::showText(QCursor::pos(), QCoreApplication::translate("MeetingUI", "Could not save meeting history."), this);
		return;
	}
	bool existingWritable = false;
	std::optional<bool> savedE2ee;
	(void)store.loadMessages(scope, mId, &existingWritable, &savedE2ee);
	std::optional<bool> e2eeFlag;
	if (meetingEncrypted || savedE2ee == true) {
		e2eeFlag = true;
	} else if (_room || (_coordinator && _coordinator->state() != OpenMeeting::MeetingState::Idle)) {
		e2eeFlag = false;
	} else {
		e2eeFlag = savedE2ee;
	}
	if (e2eeFlag == true && !allowEncryptedPersistence) {
		store.deleteHistory(scope, mId);
		return;
	}
	if (!e2eeFlag.has_value() && !allowEncryptedPersistence) {
		return;
	}
	if (!existingWritable || !store.saveMessages(scope, mId, all, e2eeFlag)) {
		QToolTip::showText(QCursor::pos(), QCoreApplication::translate("MeetingUI", "Could not save meeting history."), this);
	}
}

void MeetingRoomWindow::loadPersistedMeetingTranscript() {
	if (!_persistChatHistory || _transcriptPersistenceLoaded || !_transcriptSidebar) return;
	const QString mId = effectiveMeetingId();
	if (mId.isEmpty()) return;
	_transcriptSidebar->setMeetingInfo(mId, windowTitle());
	const QString scope = chatAccountScopeKey();
	const bool roomEncrypted = _room && _room->e2ee_manager() &&
		_room->e2ee_manager()->enabled() &&
		_room->e2ee_manager()->encryption_type() != livekit::EncryptionType::NONE;
	const bool meetingEncrypted = roomEncrypted || (_coordinator && _coordinator->requiresEncryption());
	const bool allowEncryptedPersistence = (_cameraSessionManager
		? _cameraSessionManager->meetingSecurityPreferences()
		: OpenMeeting::SessionManager::instance().meetingSecurityPreferences()).persistEncryptedMeetingHistory;
	OpenMeeting::MeetingTranscriptStore store;
	bool wasPlaintext = false;
	auto archive = store.loadArchive(scope, mId, &_transcriptPersistenceLoaded, &wasPlaintext);
	const std::optional<bool> effectiveE2ee = (meetingEncrypted || archive.e2eeRequired == true)
		? std::optional<bool>(true)
		: (archive.e2eeRequired == false ? std::optional<bool>(false) : std::nullopt);
	if (effectiveE2ee == true && !allowEncryptedPersistence) {
		store.deleteArchive(scope, mId);
		return;
	}
	if (!effectiveE2ee.has_value() && !allowEncryptedPersistence) {
		if (!archive.isEmpty()) {
			_transcriptPersistenceLoaded = false;
		}
		return;
	}
	if (effectiveE2ee == true && wasPlaintext && _transcriptPersistenceLoaded && !archive.isEmpty()) {
		archive.e2eeRequired = true;
		store.saveArchive(scope, mId, archive);
	}
	if (!archive.isEmpty()) {
		_transcriptSidebar->setPersistedArchive(archive);
		_lastMinutesTranscriptCount = archive.entries.size();
	}
}

void MeetingRoomWindow::scheduleTranscriptSave() {
	if (!_persistChatHistory || !_transcriptSaveTimer) return;
	_transcriptSaveTimer->start(500);
}

void MeetingRoomWindow::flushPersistedMeetingTranscript(bool refreshMinutes) {
	if (_transcriptSaveTimer && _transcriptSaveTimer->isActive()) {
		_transcriptSaveTimer->stop();
	}
	if (!_persistChatHistory || !_transcriptSidebar) return;
	const QString mId = effectiveMeetingId();
	if (mId.isEmpty()) return;
	auto archive = _transcriptSidebar->buildArchiveSnapshot();
	if (archive.isEmpty()) return;
	archive.meetingId = mId;
	if (archive.meetingTitle.trimmed().isEmpty()) {
		archive.meetingTitle = windowTitle();
	}
	OpenMeeting::MeetingTranscriptStore store;
	const QString scope = chatAccountScopeKey();
	const bool roomEncrypted = _room && _room->e2ee_manager() &&
		_room->e2ee_manager()->enabled() &&
		_room->e2ee_manager()->encryption_type() != livekit::EncryptionType::NONE;
	const bool coordinatorEncrypted = _coordinator && _coordinator->requiresEncryption();
	const bool allowEncryptedPersistence = (_cameraSessionManager
		? _cameraSessionManager->meetingSecurityPreferences()
		: OpenMeeting::SessionManager::instance().meetingSecurityPreferences()).persistEncryptedMeetingHistory;
	if ((roomEncrypted || coordinatorEncrypted) && !allowEncryptedPersistence) {
		if (refreshMinutes && !archive.entries.isEmpty() && archive.minutes.isEmpty()) {
			archive.minutes = OpenMeeting::MeetingMinutesService::buildExtractiveMinutes(
				mId, windowTitle(), archive.entries, collectTranscriptParticipantNames());
			_transcriptSidebar->setMinutesDocument(archive.minutes);
			_lastMinutesTranscriptCount = archive.entries.size();
		}
		store.deleteArchive(scope, mId);
		_minutesSavePending = false;
		return;
	}
	bool writable = _transcriptPersistenceLoaded;
	if (writable) {
		const auto existing = store.loadArchive(scope, mId, &writable);
		if (roomEncrypted || coordinatorEncrypted || existing.e2eeRequired.value_or(false)) {
			archive.e2eeRequired = true;
		} else if (_room || (_coordinator && _coordinator->state() != OpenMeeting::MeetingState::Idle)) {
			archive.e2eeRequired = false;
		} else {
			archive.e2eeRequired = existing.e2eeRequired;
		}
		if (archive.e2eeRequired == true && !allowEncryptedPersistence) {
			store.deleteArchive(scope, mId);
			_minutesSavePending = false;
			return;
		}
		if (!archive.e2eeRequired.has_value() && !allowEncryptedPersistence) {
			_minutesSavePending = false;
			return;
		}
		// The detail dialog can save newer minutes while this room is open.
		if (writable && !_minutesSavePending) {
			archive.minutes = existing.minutes;
			const auto &minutes = archive.minutes;
			if (refreshMinutes && !archive.entries.isEmpty() && (minutes.isEmpty() ||
					(!minutes.isAiGenerated && minutes.rawMarkdown.trimmed().isEmpty() &&
					 archive.entries.size() > _lastMinutesTranscriptCount))) {
				archive.minutes = OpenMeeting::MeetingMinutesService::buildExtractiveMinutes(
					mId, windowTitle(), archive.entries, collectTranscriptParticipantNames());
				_transcriptSidebar->setMinutesDocument(archive.minutes);
				_lastMinutesTranscriptCount = archive.entries.size();
				_minutesSavePending = true;
			}
		}
	}
	if (!writable || !store.saveArchive(scope, mId, archive)) {
		QToolTip::showText(QCursor::pos(), QCoreApplication::translate("MeetingUI", "Could not save meeting history."), this);
	} else {
		_minutesSavePending = false;
	}
}

QStringList MeetingRoomWindow::collectTranscriptParticipantNames() const {
	QStringList names;
	if (!_config.displayName.trimmed().isEmpty()) {
		names.push_back(_config.displayName.trimmed());
	}
	if (_coordinator) {
		for (const auto &p : _coordinator->participants()) {
			if (p.isAgent) continue;
			const QString n = p.name.trimmed().isEmpty() ? p.identity.trimmed() : p.name.trimmed();
			if (!n.isEmpty() && !names.contains(n, Qt::CaseInsensitive)) {
				names.push_back(n);
			}
		}
	}
	return names;
}

bool MeetingRoomWindow::markChatEnvelopeHandled(
	const QString &senderIdentity, int64_t seq, const QString &text) {
	const QString key = senderIdentity + QLatin1Char(':') + QString::number(seq) + QLatin1Char(':') + QString::number(qHash(text));
	_recentChatEnvelopeKeys.push_back(key);
	while (_recentChatEnvelopeKeys.size() > 64) {
		_recentChatEnvelopeKeys.pop_front();
	}
	return true;
}

void MeetingRoomWindow::updateChatUnread(bool messageReceived) {
	if (!_bottomBar) return;
	const bool visible = _chatSidebar && _chatSidebar->isVisible() &&
		!_chatSidebar->window()->isMinimized();
	if (!visible && !messageReceived) return;
	const int unread = visible ? 0 : _bottomBar->chatUnreadCount() + 1;
	if (unread == _bottomBar->chatUnreadCount()) return;
	_bottomBar->setChatUnreadCount(unread);
	if (_sharePresentationController) _sharePresentationController->setChatUnreadCount(unread);
}

void MeetingRoomWindow::switchSidebar(ActiveSidebar target) {
	if (_sharePresentationController && _sharePresentationController->isFloatingModeActive()) {
		if (target == ActiveSidebar::None) {
			_sharePresentationController->closeFloatingToolPanel(true);
			return;
		}
		int id = 0;
		QWidget *panel = nullptr;
		QString title;
		if (target == ActiveSidebar::Participants) {
			id = 1;
			panel = _participantsSidebar;
			title = QCoreApplication::translate("MeetingUI", "Participants");
		} else if (target == ActiveSidebar::Chat) {
			id = 2;
			panel = _chatSidebar;
			title = QCoreApplication::translate("MeetingUI", "Chat");
		} else if (target == ActiveSidebar::Transcript) {
			id = 4;
			panel = _transcriptSidebar;
			title = QCoreApplication::translate("MeetingUI", "Transcript & Minutes");
		} else if (target == ActiveSidebar::Copilot) {
			id = 3;
			panel = _copilotSidebar;
			title = QCoreApplication::translate("MeetingUI", "AI Copilot");
		} else if (target == ActiveSidebar::Polls) {
			if (_pollDetached) {
				embedPollPanelFromWindow(false);
			}
			if (_pollPanel) {
				_pollPanel->setWindowModeToggleVisible(false);
			}
			id = 12;
			panel = _pollPanel;
			title = QCoreApplication::translate("MeetingUI", "Polls");
		}
		if (panel && id != 0) {
			if (panel == _participantsSidebar && _participantsSurfaceHost) {
				_participantsSurfaceHost->retire();
				_participantsSurfaceHost->deleteLater();
				_participantsSurfaceHost.clear();
			} else if (panel == _chatSidebar && _chatSurfaceHost) {
				_chatSurfaceHost->retire();
				_chatSurfaceHost->deleteLater();
				_chatSurfaceHost.clear();
			} else if (panel == _transcriptSidebar && _transcriptSurfaceHost) {
				_transcriptSurfaceHost->retire();
				_transcriptSurfaceHost->deleteLater();
				_transcriptSurfaceHost.clear();
			} else if (panel == _copilotSidebar && _copilotSurfaceHost) {
				_copilotSurfaceHost->retire();
				_copilotSurfaceHost->deleteLater();
				_copilotSurfaceHost.clear();
			} else if (panel == _pollPanel && _pollSurfaceHost) {
				_pollSurfaceHost->retire();
				_pollSurfaceHost->deleteLater();
				_pollSurfaceHost.clear();
			}
			_sharePresentationController->toggleFloatingToolPanel(id, panel, title, this);
			syncPerimeterSurfaceHosts();
			updateChatUnread();
			if (_sharePresentationController->floatingToolPanelSidebarId() == 3 && _copilotSidebar) {
				_copilotSidebar->focusInput();
			}
		}
		return;
	}

	if (_activeSidebar == target) {
		_activeSidebar = ActiveSidebar::None;
	} else {
		_activeSidebar = target;
	}
	_animateNextSidebarOpen = (_activeSidebar != ActiveSidebar::None)
		&& isVisible() && AppTheme::animationsEnabled();

	if (_bottomBar) {
		int sidebarId = 0;
		if (_activeSidebar == ActiveSidebar::Participants) sidebarId = 5;
		else if (_activeSidebar == ActiveSidebar::Chat) sidebarId = 6;
		else if (_activeSidebar == ActiveSidebar::Transcript) sidebarId = 9;
		else if (_activeSidebar == ActiveSidebar::Copilot) sidebarId = 8;
		else if (_activeSidebar == ActiveSidebar::Polls) sidebarId = 12;
		else if (_pollDetached && _pollStandaloneWindow && _pollStandaloneWindow->isVisible()) sidebarId = 12;
		_bottomBar->setActiveSidebar(sidebarId);
	}

	QResizeEvent ev(size(), size());
	resizeEvent(&ev);
	updateChatUnread();
	if (_activeSidebar == ActiveSidebar::Copilot && _copilotSidebar) {
		_copilotSidebar->focusInput();
	}
}

void MeetingRoomWindow::openCopilotSettingsDialog() {
	if (_config.openCopilotSettings) {
		_config.openCopilotSettings(shareOverlayDialogParent());
	}
}

void MeetingRoomWindow::showSipDtmfKeypad() {
	if (!_coordinator) return;
	if (_dtmfDialog) {
		_dtmfDialog->syncRoomState();
		_dtmfDialog->show();
		_dtmfDialog->raise();
		_dtmfDialog->activateWindow();
		return;
	}
	auto *dialog = new SipDtmfKeypadDialog(_coordinator, shareOverlayDialogParent());
	dialog->setAttribute(Qt::WA_DeleteOnClose, true);
	_dtmfDialog = dialog;
	dialog->show();
	dialog->raise();
	dialog->activateWindow();
}

void MeetingRoomWindow::ensureRecoveryBannerAnim() {
	if (_recoveryBannerAnim) return;
	_recoveryBannerAnim = new QVariantAnimation(this);
	_recoveryBannerAnim->setDuration(150);
	_recoveryBannerAnim->setEasingCurve(QEasingCurve::OutCubic);
	connect(_recoveryBannerAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
		if (!_recoveryBanner || _recoveryBanner->isHidden() || !isVisible()) {
			_recoveryBannerHiding = false;
			_recoveryBannerAnim->stop();
			return;
		}
		_recoveryBanner->move(_recoveryBanner->x(), v.toInt());
	});
	connect(_recoveryBannerAnim, &QVariantAnimation::finished, this, [this] {
		if (!_recoveryBannerHiding) return;
		_recoveryBannerHiding = false;
		if (_recoveryBanner) {
			_recoveryBanner->hide();
		}
		renderOsNetworkHint();
	});
}

void MeetingRoomWindow::updateRecoveryStateUi(OpenMeeting::MeetingState state, const QString &detail) {
	// Local media preparation also uses this banner without changing the room state.
	const auto meetingState = _coordinator ? _coordinator->state() : state;
	const bool inRoom = meetingState == OpenMeeting::MeetingState::InMeeting ||
		meetingState == OpenMeeting::MeetingState::Reconnecting;
	if (!inRoom || _closeRequested) {
		_osNetworkMonitor.reset();
		_osNetworkHint = cohavora::network::PathHint::None;
		if (_osNetworkHintTimer) _osNetworkHintTimer->stop();
	}
	else if (_coordinator && _coordinator->room() && _osNetworkHintTimer && !_osNetworkMonitor) {
		_osNetworkMonitor = Platform::ObserveDefaultNetworkPath([this](auto hint) {
			_osNetworkHint = hint;
			_osNetworkHintTimer->stop();
			if (hint != cohavora::network::PathHint::Missing) _osNetworkHintTimer->start(3000);
			renderOsNetworkHint();
		});
	}
	if (meetingState == OpenMeeting::MeetingState::Reconnecting) {
		setAnnotationInteractionEnabled(false);
	} else if (meetingState == OpenMeeting::MeetingState::InMeeting) {
		setAnnotationInteractionEnabled(true);
	} else {
		closeAnnotationOverlay();
	}
	if (!_recoveryBanner) return;
	_showingOsNetworkHint = false;

	const int stageW = _stageContainer ? _stageContainer->width() : width();
	const bool wasHidden = _recoveryBanner->isHidden();

	if (_preparingMedia) {
		if (state == OpenMeeting::MeetingState::Reconnecting) {
			_wasReconnecting = true;
		}
		if (_recoveryBannerFadeTimer) _recoveryBannerFadeTimer->stop();
		setRecoveryBannerSpinning(_recoveryBanner, true);
		Style::setSemanticState(*_recoveryBanner, Style::SemanticState::Normal);
		MeetingUI::AppTheme::setStyleVariant(*_recoveryBanner, "meeting-room-window-recoverybanner");
		_recoveryBanner->setText(QCoreApplication::translate("MeetingUI", "Preparing audio and video devices..."));
		_recoveryBanner->show();
		_recoveryBanner->raise();
		if (_bottomBar) _bottomBar->setInRecovery(true);
	} else switch (state) {
	case OpenMeeting::MeetingState::Validating:
	case OpenMeeting::MeetingState::ConnectingRoom:
	case OpenMeeting::MeetingState::StartingLocalMedia: {
		if (_recoveryBannerFadeTimer) _recoveryBannerFadeTimer->stop();
		setRecoveryBannerSpinning(_recoveryBanner, true);
		Style::setSemanticState(*_recoveryBanner, Style::SemanticState::Normal);
		MeetingUI::AppTheme::setStyleVariant(*_recoveryBanner, "meeting-room-window-recoverybanner");
		_recoveryBanner->setText(QCoreApplication::translate("MeetingUI", "Connecting to the meeting..."));
		_recoveryBanner->show();
		_recoveryBanner->raise();
		if (_bottomBar) _bottomBar->setInRecovery(true);
		break;
	}
	case OpenMeeting::MeetingState::Reconnecting: {
		if (_recoveryBannerFadeTimer) _recoveryBannerFadeTimer->stop();
		setRecoveryBannerSpinning(_recoveryBanner, true);
		_wasReconnecting = true;
		Style::setSemanticState(*_recoveryBanner, Style::SemanticState::Warning);
		MeetingUI::AppTheme::setStyleVariant(*_recoveryBanner, "meeting-room-window-recoverybanner-2");
		_recoveryBanner->setText(QCoreApplication::translate("MeetingUI", "Connection interrupted. Reconnecting to the meeting..."));
		_recoveryBanner->show();
		_recoveryBanner->raise();
		if (_bottomBar) _bottomBar->setInRecovery(true);
		break;
	}
	case OpenMeeting::MeetingState::InMeeting: {
		if (_bottomBar) _bottomBar->setInRecovery(false);
		setRecoveryBannerSpinning(_recoveryBanner, false);
		if (!_mediaPreparationError.isEmpty()) {
			if (_recoveryBannerFadeTimer) _recoveryBannerFadeTimer->stop();
			Style::setSemanticState(*_recoveryBanner, Style::SemanticState::Danger);
			MeetingUI::AppTheme::setStyleVariant(*_recoveryBanner, "meeting-room-window-recoverybanner-4");
			_recoveryBanner->setText(_mediaPreparationError);
			_recoveryBanner->show();
			_recoveryBanner->raise();
		} else if (_wasReconnecting) {
			_wasReconnecting = false;
			Style::setSemanticState(*_recoveryBanner, Style::SemanticState::Success);
			MeetingUI::AppTheme::setStyleVariant(*_recoveryBanner, "meeting-room-window-recoverybanner-3");
			_recoveryBanner->setText(QCoreApplication::translate("MeetingUI", "Meeting connection restored"));
			_recoveryBanner->show();
			_recoveryBanner->raise();
			if (_recoveryBannerFadeTimer) {
				_recoveryBannerFadeTimer->start(1500);
			}
		} else {
			if (_recoveryBannerFadeTimer) _recoveryBannerFadeTimer->stop();
			_recoveryBanner->hide();
		}
		break;
	}
	case OpenMeeting::MeetingState::Failed: {
		if (_bottomBar) _bottomBar->setInRecovery(false);
		setRecoveryBannerSpinning(_recoveryBanner, false);
		_wasReconnecting = false;
		if (_recoveryBannerFadeTimer) _recoveryBannerFadeTimer->stop();
		Style::setSemanticState(*_recoveryBanner, Style::SemanticState::Danger);
		MeetingUI::AppTheme::setStyleVariant(*_recoveryBanner, "meeting-room-window-recoverybanner-4");
		_recoveryBanner->setText(QCoreApplication::translate("MeetingUI", "Meeting connection failed: %1").arg(detail.isEmpty() ? QCoreApplication::translate("MeetingUI", "Network or authentication error") : detail));
		_recoveryBanner->show();
		_recoveryBanner->raise();
		break;
	}
	case OpenMeeting::MeetingState::Idle:
	default: {
		if (_bottomBar) _bottomBar->setInRecovery(false);
		setRecoveryBannerSpinning(_recoveryBanner, false);
		_wasReconnecting = false;
		if (_recoveryBannerFadeTimer) _recoveryBannerFadeTimer->stop();
		_recoveryBanner->hide();
		break;
	}
	}
	syncShareToolbarMediaState();
	if (_bottomBar) {
		const bool canRecord = !_preparingMedia && !_closeRequested &&
			state == OpenMeeting::MeetingState::InMeeting;
		_bottomBar->setLocalRecordingAvailable(canRecord);
	}
	if (_recoveryBanner->isHidden()) {
		_recoveryBannerHiding = false;
		if (_recoveryBannerAnim) _recoveryBannerAnim->stop();
	} else {
		const auto size = bannerSize(*_recoveryBanner, stageW, 420);
		const int targetX = (stageW - size.width()) / 2;
		if (wasHidden && isVisible() && AppTheme::animationsEnabled()) {
			ensureRecoveryBannerAnim();
			_recoveryBannerHiding = false;
			_recoveryBannerAnim->stop();
			const int startY = -std::min(36, size.height());
			_recoveryBanner->setGeometry(QRect(QPoint(targetX, startY), size));
			_recoveryBannerAnim->setStartValue(startY);
			_recoveryBannerAnim->setEndValue(16);
			_recoveryBannerAnim->start();
		} else {
			if (_recoveryBannerHiding) {
				_recoveryBannerHiding = false;
				if (_recoveryBannerAnim) _recoveryBannerAnim->stop();
			}
			const int bannerY = (_recoveryBannerAnim && _recoveryBannerAnim->state() == QAbstractAnimation::Running)
				? _recoveryBannerAnim->currentValue().toInt()
				: 16;
			_recoveryBanner->setGeometry(QRect(QPoint(targetX, bannerY), size));
		}
	}
	if (_videoCanvas) _videoCanvas->setStageOverlay(_recoveryBanner);
	renderOsNetworkHint();
}

void MeetingRoomWindow::renderOsNetworkHint() {
	using cohavora::network::PathHint;
	if (!_recoveryBanner || !_coordinator || _closeRequested || _preparingMedia ||
		_coordinator->state() != OpenMeeting::MeetingState::InMeeting) return;
	if (!_recoveryBanner->isHidden() && !_showingOsNetworkHint) return;
	QString text;
	switch (_osNetworkHint) {
	case PathHint::Missing:
		text = QCoreApplication::translate("MeetingUI", "No default system network detected.");
		break;
	case PathHint::Changed:
		text = QCoreApplication::translate("MeetingUI", "The system network changed.");
		break;
	case PathHint::AvailableAgain:
		text = QCoreApplication::translate("MeetingUI", "A system network is available again.");
		break;
	case PathHint::None:
		if (_showingOsNetworkHint) {
			_recoveryBannerHiding = false;
			if (_recoveryBannerAnim) _recoveryBannerAnim->stop();
			_recoveryBanner->hide();
		}
		_showingOsNetworkHint = false;
		return;
	}
	_showingOsNetworkHint = true;
	_recoveryBannerHiding = false;
	if (_recoveryBannerAnim) _recoveryBannerAnim->stop();
	setRecoveryBannerSpinning(_recoveryBanner, false);
	Style::setSemanticState(*_recoveryBanner, Style::SemanticState::Warning);
	MeetingUI::AppTheme::setStyleVariant(*_recoveryBanner, "meeting-room-window-recoverybanner");
	_recoveryBanner->setText(text);
	const int stageW = _stageContainer ? _stageContainer->width() : width();
	const auto size = bannerSize(*_recoveryBanner, stageW, 420);
	_recoveryBanner->setGeometry(QRect(QPoint((stageW - size.width()) / 2, 16), size));
	_recoveryBanner->show();
	_recoveryBanner->raise();
	if (_videoCanvas) _videoCanvas->setStageOverlay(_recoveryBanner);
}

bool MeetingRoomWindow::handleRemoteAnnotationGesture(QObject *watched, QEvent *event) {
	const auto cancel = [this] {
		_remoteAnnotationTarget.reset();
		_remoteAnnotationPoints.clear();
	};
	if (!_coordinator || _coordinator->state() != OpenMeeting::MeetingState::InMeeting ||
		_closeRequested || (_remoteControlUi && _remoteControlUi->active()) ||
		event->type() == QEvent::ApplicationDeactivate ||
		(event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape)) {
		cancel();
		return false;
	}
	const auto type = event->type();
	if (type != QEvent::MouseButtonPress && type != QEvent::MouseMove && type != QEvent::MouseButtonRelease)
		return false;
	auto *tile = remoteVideoTile(*_remoteAnnotationTarget);
	if (!tile) { cancel(); return false; }
	const bool gpu = watched == _videoCanvas && _videoCanvas && _videoCanvas->isVisible();
	if (!gpu && watched != tile) return false;
	auto *mouse = static_cast<QMouseEvent *>(event);
	const auto area = gpu ? _videoCanvas->videoContentRect(tile->renderKey().toStdString()) :
		tile->remoteControlContentRect();
	if (type == QEvent::MouseButtonPress) {
		if (mouse->button() != Qt::LeftButton || !area.contains(mouse->localPos())) {
			cancel();
			return false;
		}
		_remoteAnnotationPoints.clear();
	} else if (_remoteAnnotationPoints.empty()) {
		return false;
	}
	if (area.isEmpty()) { cancel(); return false; }
	const auto position = mouse->localPos();
	if (_remoteAnnotationPoints.size() < 512) {
		_remoteAnnotationPoints.emplace_back(
			std::clamp((position.x() - area.left()) / area.width(), 0.0, 1.0),
			std::clamp((position.y() - area.top()) / area.height(), 0.0, 1.0));
	}
	if (type == QEvent::MouseButtonRelease && mouse->button() == Qt::LeftButton) {
		publishRemoteAnnotation(*_remoteAnnotationTarget, QStringLiteral("add"));
		cancel();
	}
	return true;
}

void MeetingRoomWindow::publishRemoteAnnotation(const livekit::TrackKey &key, const QString &action) {
	if (!_coordinator || (_remoteControlUi && _remoteControlUi->active())) return;
	const auto sid = QString::fromStdString(key.publication_sid);
	const auto binding = _remoteVideoBindings.find(sid);
	auto *tile = remoteVideoTile(key);
	if (!tile || binding == _remoteVideoBindings.end() || binding->second.key != key ||
		!binding->second.screen || binding->second.muted || binding->second.paused) return;
	const auto local = (_cameraSessionManager ? *_cameraSessionManager :
		OpenMeeting::SessionManager::instance()).userId();
	if (local.isEmpty()) return;
	QJsonObject packet{
		{QStringLiteral("action"), action},
		{QStringLiteral("shareOwner"), QString::fromStdString(key.participant.identity)},
		{QStringLiteral("shareTrackSid"), sid},
		{QStringLiteral("revision"), qint64(++_remoteAnnotationRevision)},
		{QStringLiteral("inVideo"), false},
	};
	if (action == QStringLiteral("add")) {
		QJsonArray points;
		for (const auto &pt : _remoteAnnotationPoints) points.append(QJsonArray{pt.x(), pt.y()});
		packet.insert(QStringLiteral("stroke"), QJsonObject{
			{QStringLiteral("id"), QUuid::createUuid().toString(QUuid::WithoutBraces)},
			{QStringLiteral("tool"), QStringLiteral("Pen")},
			{QStringLiteral("width"), 3.5},
			{QStringLiteral("color"), qint64(0xffe11d48)},
			{QStringLiteral("points"), points},
		});
	}
	if (!_coordinator->sendShareAnnotation(key, binding->second.ticket,
			QJsonDocument(packet).toJson(QJsonDocument::Compact))) return;
	if (tile->applyShareAnnotation(local, packet)) {
		if (_videoCanvas) _videoCanvas->updateTilePresentation(tile->renderKey().toStdString(), true);
		if (_sharedWindow && isDetachedShareFrame(sid)) _sharedWindow->refreshAnnotations();
	}
}

bool MeetingRoomWindow::eventFilter(QObject *watched, QEvent *event) {
	if (_remoteAnnotationTarget && handleRemoteAnnotationGesture(watched, event)) return true;
	if (watched == _encryptionPanel &&
		(event->type() == QEvent::Show || event->type() == QEvent::Hide)) {
		QResizeEvent layoutEvent(size(), size());
		resizeEvent(&layoutEvent);
	}
	const auto type = event->type();
	const auto isStage = [this](const QWidget *widget) {
		return widget && (widget == this || widget == _stageContainer ||
			(widget->parentWidget() == _stageContainer &&
			 (widget == _videoCanvas || qobject_cast<const VideoTileWidget *>(widget))));
	};
	if (type == QEvent::MouseButtonPress && watched != this && _stageContainer && !_stageContainer->hasFocus()) {
		// GPU surfaces forward clicks with sendEvent(), bypassing native click focus.
		// Leave embedded controls and the tile's own click handler in charge of their actions.
		const auto *mouse = static_cast<QMouseEvent *>(event);
		auto *target = qobject_cast<QWidget *>(watched);
		if (mouse->button() == Qt::LeftButton && isStage(target) && !target->childAt(mouse->pos())) {
			QPointer<QWidget> guard(target);
			_stageContainer->setFocus(Qt::MouseFocusReason);
			return !guard;
		}
	} else if (_pushToTalkActive && (type == QEvent::FocusOut || type == QEvent::FocusIn)) {
		// A previously unfocused stage can transfer focus without a widget FocusOut.
		const auto *widget = qobject_cast<QWidget *>(watched);
		if ((widget && widget->window() == this) || (type == QEvent::FocusOut && watched == windowHandle())) {
			endPushToTalk();
		}
	} else if (type == QEvent::ApplicationDeactivate ||
		(watched == this && (type == QEvent::WindowDeactivate || type == QEvent::Hide || type == QEvent::Close))) {
		endPushToTalk();
	} else if (type == QEvent::KeyPress || type == QEvent::KeyRelease) {
		const auto *keyEvent = static_cast<QKeyEvent *>(event);
		if (keyEvent->key() == Qt::Key_Space) {
			const auto *target = qobject_cast<QWidget *>(watched);
			const bool inThisWindow = target && target->window() == this;
			// Only an accepted Space press owns this window's temporary unmute.
			// Its release must still settle it after focus or modifiers changed.
			if (_pushToTalkActive) {
				const bool consume = inThisWindow || watched == windowHandle();
				if (type == QEvent::KeyRelease && !keyEvent->isAutoRepeat()) {
					endPushToTalk();
				}
				return consume;
			}
			if (inThisWindow && type == QEvent::KeyPress && !keyEvent->isAutoRepeat() &&
				keyEvent->modifiers() == Qt::NoModifier && _sessionRunning && !_closeRequested &&
				!_closingForSessionInvalidation && _config.audioMuted) {
				// Check focus as well as the receiver: ignored keys bubble up from controls.
				const auto *focused = QApplication::focusWidget();
				if (isStage(target) && (!focused || isStage(focused)) && isPushToTalkEnabled()) {
					beginPushToTalk();
					return true;
				}
			}
		}
	}
	return Ui::RpWidget::eventFilter(watched, event);
}

void MeetingRoomWindow::setupDesktopShellHooks(bool startOsLockMonitor) {
	// Tab reaches one stable stage instead of each participant's transient video tile.
	_stageContainer->setFocusPolicy(Qt::StrongFocus);
	_stageContainer->setAccessibleName(QCoreApplication::translate("MeetingUI", "Video"));
	if (focusPolicy() == Qt::NoFocus) setFocusPolicy(Qt::ClickFocus);
	if (!_appEventFilterInstalled && qApp) {
		qApp->installEventFilter(this);
		_appEventFilterInstalled = true;
	}
	if (startOsLockMonitor && !_screenLockMonitor) {
		_screenLockMonitor = Platform::CreateScreenLockMonitor(this);
		if (_screenLockMonitor) {
			connect(_screenLockMonitor.get(), &Platform::ScreenLockMonitor::lockStateChanged,
				this, &MeetingRoomWindow::handleSystemScreenLockChanged);
			_screenLockMonitor->start();
		}
	}
	if (startOsLockMonitor && !_systemPowerMonitor) {
		_systemPowerMonitor = Platform::CreateSystemPowerMonitor(this);
		if (_systemPowerMonitor) {
			connect(_systemPowerMonitor.get(), &Platform::SystemPowerMonitor::systemSuspending,
				this, &MeetingRoomWindow::handleSystemPowerSuspending);
			connect(_systemPowerMonitor.get(), &Platform::SystemPowerMonitor::systemResumed,
				this, &MeetingRoomWindow::handleSystemPowerResumed);
			_systemPowerMonitor->start();
		}
	}
	if (startOsLockMonitor && !_cameraDeviceMonitor) {
		_cameraDeviceMonitor = Platform::CreateCameraDeviceMonitor(this);
		if (_cameraDeviceMonitor) {
			connect(_cameraDeviceMonitor.get(), &Platform::CameraDeviceMonitor::devicesChanged,
				this, &MeetingRoomWindow::handleCameraDevicesChanged);
			_cameraDeviceMonitor->start();
		}
	}
}

void MeetingRoomWindow::toggleLocalAudioMute() {
	requestLocalMicrophone(!_config.audioMuted);
}

void MeetingRoomWindow::openChatSidebar() {
	switchSidebar(ActiveSidebar::Chat);
}

bool MeetingRoomWindow::isStayInMeetingWhenLockedEnabled() const {
	if (_stayWhenLockedOverride.has_value()) {
		return *_stayWhenLockedOverride;
	}
	const auto &manager = _cameraSessionManager
		? *_cameraSessionManager
		: OpenMeeting::SessionManager::instance();
	return manager.mediaPreferences().stayInMeetingWhenLocked;
}

bool MeetingRoomWindow::isPushToTalkEnabled() const {
	if (_pushToTalkOverride.has_value()) {
		return *_pushToTalkOverride;
	}
	const auto &manager = _cameraSessionManager
		? *_cameraSessionManager
		: OpenMeeting::SessionManager::instance();
	return manager.mediaPreferences().pushToTalkWhenMuted;
}

void MeetingRoomWindow::applyPushToTalkMuted(bool muted) {
	if (_pushToTalkDirectMute) {
		_config.audioMuted = muted;
		if (_localRecorderMicMuted) {
			_localRecorderMicMuted->store(muted, std::memory_order_release);
		}
		if (_bottomBar) _bottomBar->setAudioMuted(muted);
		if (_localTile) _localTile->setAudioMuted(muted);
		syncShareToolbarMediaState();
		if (_coordinator) _coordinator->setLocalAudioMuted(muted);
		return;
	}
	requestLocalMicrophone(muted);
}

void MeetingRoomWindow::beginPushToTalk() {
	if (_pushToTalkActive || !_config.audioMuted) {
		return;
	}
	_pushToTalkActive = true;
	applyPushToTalkMuted(false);
	LogToConsole(LogCategory::Media, "PTT", QStringLiteral("Push-to-talk started"));
}

void MeetingRoomWindow::endPushToTalk() {
	if (!_pushToTalkActive) {
		return;
	}
	_pushToTalkActive = false;
	applyPushToTalkMuted(true);
	LogToConsole(LogCategory::Media, "PTT", QStringLiteral("Push-to-talk ended"));
}

void MeetingRoomWindow::handleSystemScreenLockChanged(bool locked) {
	if (!locked) {
		return;
	}
	endPushToTalk();
	if (!_sessionRunning || _closeRequested || _closingForSessionInvalidation) {
		return;
	}
	if (isStayInMeetingWhenLockedEnabled()) {
		LogToConsole(LogCategory::Connection, "SCREEN_LOCK_STAY",
			QStringLiteral("Screen locked; staying in meeting per user preference"));
		return;
	}
	++_screenLockExitCount;
	LogToConsole(LogCategory::Connection, "SCREEN_LOCK_EXIT",
		QCoreApplication::translate("MeetingUI", "Leaving meeting because the workstation was locked."));
	if (!_closeRequested) {
		_closeRequested = true;
		stopLiveKitSession(true);
	}
	close();
}

void MeetingRoomWindow::handleSystemPowerSuspending() {
	endPushToTalk();
	if (!_sessionRunning || _closeRequested || _closingForSessionInvalidation) {
		return;
	}
	if (_mediaIntentGeneration == 0) {
		beginMediaIntentSession();
	}
	const auto tr = _mediaIntent.OnSystemInterrupt(
		_mediaIntentGeneration,
		cohavora::media::kInterruptSystemSuspend,
		/*pause_share_on_interrupt=*/true);
	if (!tr.accepted) {
		return;
	}
	++_powerSuspendCount;
	ScopedSystemMediaIntentApply scoped(this);

	if ((tr.actions & cohavora::media::kMediaActionSuspendMic) != 0) {
		updatePendingMicrophone(true);
		if (_coordinator) {
			_coordinator->setLocalAudioMuted(true);
		} else {
			_config.audioMuted = true;
			if (_localRecorderMicMuted) {
				_localRecorderMicMuted->store(true, std::memory_order_release);
			}
			if (_bottomBar) _bottomBar->setAudioMuted(true);
			if (_localTile) _localTile->setAudioMuted(true);
			syncShareToolbarMediaState();
			if (_wasapiCap) queueMicrophoneMute(true);
		}
	}
	if ((tr.actions & cohavora::media::kMediaActionSuspendCam) != 0) {
		updatePendingCamera(false);
		if (!_currentCameraPath.isEmpty()) {
			_preferredRecoveryCameraPath = _currentCameraPath;
		}
		retireCameraCaptureAsync();
		_currentCameraPath.clear();
		const QPointer<MeetingRoomWindow> guard(this);
		if (const auto coordinator = _coordinator) {
			coordinator->setLocalVideoEnabled(false);
		} else {
			_config.videoEnabled = false;
			if (_bottomBar) _bottomBar->setVideoEnabled(false);
			if (_localTile) _localTile->setVideoActive(false);
			syncShareToolbarMediaState();
			notifyMeetingCameraPreviewSourceChanged();
		}
		if (!guard) return;
	}
	if ((tr.actions & cohavora::media::kMediaActionPauseShare) != 0) {
		if (_coordinator &&
			_coordinator->screenShareSnapshot().state == livekit::ScreenShareState::Active &&
			!_coordinator->screenShareSnapshot().paused) {
			_coordinator->setScreenSharePaused(true);
		}
	}
	LogToConsole(LogCategory::Media, "POWER_SUSPEND",
		QStringLiteral("System suspending; mic_desired=%1 cam_desired=%2 share_paused=%3")
			.arg(tr.snapshot.mic_desired)
			.arg(tr.snapshot.cam_desired)
			.arg(tr.snapshot.share_effective_paused));
}

void MeetingRoomWindow::handleSystemPowerResumed() {
	effectiveCameraDiscovery().invalidate();
	if (!_sessionRunning || _closeRequested || _closingForSessionInvalidation) {
		return;
	}
	if (_mediaIntentGeneration == 0) {
		beginMediaIntentSession();
	}
	const auto tr = _mediaIntent.OnSystemResume(
		_mediaIntentGeneration,
		cohavora::media::kInterruptSystemSuspend);
	if (!tr.accepted) {
		return;
	}
	++_powerResumeCount;
	ScopedSystemMediaIntentApply scoped(this);

	if ((tr.actions & cohavora::media::kMediaActionResumeMic) != 0) {
		if (_pushToTalkDirectMute) {
			if (_coordinator) {
				_coordinator->setLocalAudioMuted(false);
			} else {
				_config.audioMuted = false;
				if (_localRecorderMicMuted) {
					_localRecorderMicMuted->store(false, std::memory_order_release);
				}
				if (_bottomBar) _bottomBar->setAudioMuted(false);
				if (_localTile) _localTile->setAudioMuted(false);
				syncShareToolbarMediaState();
			}
		} else {
			requestLocalMicrophone(false);
		}
	}
	if ((tr.actions & cohavora::media::kMediaActionResumeCam) != 0) {
		const auto targetPath = !tr.snapshot.selected_camera_id.empty()
			? QString::fromStdString(tr.snapshot.selected_camera_id)
			: _preferredRecoveryCameraPath;
		if (_pushToTalkDirectMute && !_cameraDiscoveryOverride && !_mediaPreparationOverride) {
			recoverCameraAfterInterruptOrHotplug(targetPath);
		} else {
			// Re-verify camera availability on wake in case USB camera detached during sleep.
			_mediaIntent.OnSystemInterrupt(
				_mediaIntentGeneration,
				cohavora::media::kInterruptCameraUnavailable);
			handleCameraDevicesChanged();
		}
	}
	if ((tr.actions & cohavora::media::kMediaActionResumeShare) != 0) {
		if (_coordinator &&
			_coordinator->screenShareSnapshot().state == livekit::ScreenShareState::Active &&
			_coordinator->screenShareSnapshot().paused) {
			_coordinator->setScreenSharePaused(false);
		}
	}
	LogToConsole(LogCategory::Media, "POWER_RESUME",
		QStringLiteral("System resumed; actions=0x%1").arg(tr.actions, 0, 16));
}

void MeetingRoomWindow::dispatchIncomingChatNotification(
		const QString &senderName,
		const QString &text,
		bool isPrivate) {
	if (!_config.trayController || (isVisible() && !isMinimized() && isActiveWindow())) {
		return;
	}
	const bool encrypted = _coordinator && _coordinator->requiresEncryption();
	Platform::DesktopNotificationRequest req;
	req.id = QStringLiteral("chat-%1-%2").arg(effectiveMeetingId()).arg(QDateTime::currentMSecsSinceEpoch());
	req.category = Platform::DesktopNotificationCategory::ChatMessage;
	req.timeoutMs = 5000;
	if (encrypted) {
		req.title = QCoreApplication::translate("MeetingUI", "Encrypted Meeting Message");
		req.body = isPrivate
			? QCoreApplication::translate("MeetingUI", "%1 sent you a private encrypted message").arg(senderName)
			: QCoreApplication::translate("MeetingUI", "%1 sent a message in the encrypted meeting").arg(senderName);
	} else {
		req.title = isPrivate
			? QCoreApplication::translate("MeetingUI", "Private message from %1").arg(senderName)
			: QCoreApplication::translate("MeetingUI", "%1 · Meeting Chat").arg(senderName);
		req.body = text.left(140);
	}
	_config.trayController->notify(req, effectiveMeetingId());
}

void MeetingRoomWindow::resizeEvent(QResizeEvent *e) {
	const auto body = contentsRect();
	const int w = body.width();
	const int h = body.height();

 const int topBarH = _topBar->heightForWidth(w);
 const int bottomBarH = _bottomBar->heightForWidth(w);
 _topBar->setGeometry(body.x(), body.y(), w, topBarH);

 QWidget *sidebar = nullptr;
 if (_activeSidebar == ActiveSidebar::Participants) {
     sidebar = _participantsSidebar;
 } else if (_activeSidebar == ActiveSidebar::Chat) {
     sidebar = _chatSidebar;
 } else if (_activeSidebar == ActiveSidebar::Transcript) {
     sidebar = _transcriptSidebar;
 } else if (_activeSidebar == ActiveSidebar::Copilot) {
     sidebar = _copilotSidebar;
 } else if (_activeSidebar == ActiveSidebar::Polls) {
     sidebar = _pollPanel;
 }
 if (sidebar && sidebar->parentWidget() != this) sidebar = nullptr;
 const int sidebarW = sidebar
     ? ((_activeSidebar == ActiveSidebar::Copilot && _copilotExpanded)
         ? std::min(w * 2 / 3, std::max(440, sidebar->minimumSizeHint().width()))
         : std::min(w / 2, std::max(340, sidebar->minimumSizeHint().width())))
     : 0;
	const int stageW = w - sidebarW;
    const int annotationW = _annotationButton && !_annotationButton->isHidden()
        ? std::max(80, _annotationButton->sizeHint().width()) : 0;
    const int controlStopW = _remoteControlStopButton && !_remoteControlStopButton->isHidden()
        ? std::max(100, _remoteControlStopButton->sizeHint().width()) : 0;
    const int audioW = _screenAudioButton && !_screenAudioButton->isHidden()
        ? std::max(110, _screenAudioButton->sizeHint().width()) : 0;
    const int pauseW = _screenPauseButton && !_screenPauseButton->isHidden()
        ? std::max(84, _screenPauseButton->sizeHint().width()) : 0;
    const int leftBannerMargin = (_screenQualityButton && !_screenQualityButton->isHidden() ? 136 : 12) +
        (pauseW ? pauseW + 8 : 0);
    if (_screenShareBanner) _screenShareBanner->setContentsMargins(
        leftBannerMargin, 4,
        12 + (annotationW ? annotationW + 8 : 0) + (controlStopW ? controlStopW + 8 : 0) +
            (audioW ? audioW + 8 : 0), 4);
	const int shareBannerH = _screenShareBanner && !_screenShareBanner->isHidden() ? std::max(44, _screenShareBanner->heightForWidth(w)) : 0;
	const int encryptionH = _encryptionPanel && !_encryptionPanel->isHidden()
		? std::max(44, _encryptionPanel->sizeHint().height()) : 0;
	const int recordingH = _localRecordingBanner && !_localRecordingBanner->isHidden()
		? std::max(34, _localRecordingBanner->heightForWidth(w)) : 0;
	if (_encryptionPanel) _encryptionPanel->setGeometry(body.x(), body.y() + topBarH + shareBannerH, w, encryptionH);
	if (_localRecordingBanner) _localRecordingBanner->setGeometry(body.x(), body.y() + topBarH + shareBannerH + encryptionH, w, recordingH);
	const int stageTop = body.y() + topBarH + shareBannerH + encryptionH + recordingH;
	_topBandRect = QRect(body.x(), body.y(), w, std::max(0, stageTop - body.y()));
	const int stageH = std::max(0, body.y() + h - stageTop - bottomBarH);
	if (_screenShareBanner) _screenShareBanner->setGeometry(body.x(), body.y() + topBarH, w, shareBannerH);
    if (_screenQualityButton && shareBannerH > 0) {
        _screenQualityButton->setGeometry(12, (shareBannerH - 32) / 2, 116, 32);
        _screenQualityButton->raise();
    }
    if (_screenPauseButton && !_screenPauseButton->isHidden() && shareBannerH > 0) {
        const int pauseX = (_screenQualityButton && !_screenQualityButton->isHidden()) ? 136 : 12;
        _screenPauseButton->setGeometry(pauseX, (shareBannerH - 32) / 2, pauseW, 32);
        _screenPauseButton->raise();
    }
	if (_annotationButton && _annotationButton->isVisible() && shareBannerH > 0) {
		_annotationButton->adjustSize();
		const auto hint = _annotationButton->sizeHint();
		const int buttonHeight = std::min(hint.height(), std::max(1, shareBannerH - 8));
		const int buttonWidth = std::min(hint.width(), std::max(1, w - 24));
		_annotationButton->setGeometry(
			std::max(12, w - buttonWidth - 12),
			std::max(0, (shareBannerH - buttonHeight) / 2),
			buttonWidth,
			buttonHeight);
		_annotationButton->raise();
	}
    if (controlStopW && shareBannerH > 0) {
        _remoteControlStopButton->setGeometry(w - 12 - (annotationW ? annotationW + 8 : 0) - controlStopW,
            (shareBannerH - 32) / 2, controlStopW, 32);
        _remoteControlStopButton->raise();
    }
    if (audioW && shareBannerH > 0) {
        _screenAudioButton->setGeometry(w - 12 - (annotationW ? annotationW + 8 : 0) -
            (controlStopW ? controlStopW + 8 : 0) - audioW,
            (shareBannerH - 32) / 2, audioW, 32);
        _screenAudioButton->raise();
    }

	_stageContainer->setGeometry(body.x(), stageTop, stageW, stageH);
	_bottomBar->setGeometry(body.x(), body.y() + h - bottomBarH, w, bottomBarH);
	updateStageGeometry();

	const auto layoutPanel = [&](QWidget *panel) {
		if (!panel || panel->parentWidget() != this) return;
		if (panel == sidebar) {
			panel->setGeometry(body.x() + stageW, stageTop, sidebarW, stageH);
			panel->show();
			panel->raise();
			if (_animateNextSidebarOpen) {
				_animateNextSidebarOpen = false;
				if (!_sidebarSlideAnim) {
					_sidebarSlideAnim = new QVariantAnimation(this);
					_sidebarSlideAnim->setDuration(150);
					_sidebarSlideAnim->setEasingCurve(QEasingCurve::OutCubic);
					connect(_sidebarSlideAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
						if (!isVisible() || !_slidingSidebar || !_slidingSidebar->isVisible()) {
							_sidebarSlideAnim->stop();
							return;
						}
						_slidingSidebar->move(_slidingSidebarTargetX + v.toInt(), _slidingSidebarY);
						syncPerimeterSurfaceOrigins();
					});
					connect(_sidebarSlideAnim, &QVariantAnimation::finished, this, [this] {
						if (_slidingSidebar) {
							_slidingSidebar->move(_slidingSidebarTargetX, _slidingSidebarY);
						}
						syncPerimeterSurfaceOrigins();
					});
				}
				_sidebarSlideAnim->stop();
				const int startOffset = std::min(36, sidebarW);
				if (startOffset > 0) {
					_slidingSidebar = panel;
					_slidingSidebarTargetX = body.x() + stageW;
					_slidingSidebarY = stageTop;
					panel->move(body.x() + stageW + startOffset, stageTop);
					_sidebarSlideAnim->setStartValue(startOffset);
					_sidebarSlideAnim->setEndValue(0);
					_sidebarSlideAnim->start();
				}
			} else {
				if (_sidebarSlideAnim && _sidebarSlideAnim->state() == QAbstractAnimation::Running) {
					_sidebarSlideAnim->stop();
				}
				_slidingSidebar = panel;
				_slidingSidebarTargetX = body.x() + stageW;
				_slidingSidebarY = stageTop;
			}
		} else {
			if (_slidingSidebar == panel && _sidebarSlideAnim) {
				_sidebarSlideAnim->stop();
			}
			panel->hide();
		}
	};
	if (!sidebar) {
		_animateNextSidebarOpen = false;
		if (_sidebarSlideAnim) _sidebarSlideAnim->stop();
	}
	layoutPanel(_participantsSidebar);
	layoutPanel(_chatSidebar);
	layoutPanel(_transcriptSidebar);
	layoutPanel(_copilotSidebar);
	layoutPanel(_pollPanel);

	syncPerimeterSurfaceHosts();
	syncPerimeterSurfaceOrigins();

	if (_encryptionPanelShadow) {
		if (_encryptionPanel && !_encryptionPanel->isHidden() && encryptionH > 0) {
			_encryptionPanelShadow->setGeometry(body.x(), body.y() + topBarH + shareBannerH + encryptionH, w, 8);
			_encryptionPanelShadow->show();
			_encryptionPanelShadow->raise();
		} else {
			_encryptionPanelShadow->hide();
		}
	}

	updateVideoLayout();
	scheduleViewportIntent(false);
}

void MeetingRoomWindow::onRemoteParticipantJoined(const QString &identity, const QString &name) {
	applyRemoteParticipantJoined(identity, name, nullptr);
}

void MeetingRoomWindow::applyRemoteParticipantJoined(const QString &identity, const QString &name,
		const OpenMeeting::ParticipantPresentation *presentation, bool relayout) {
	if (identity.isEmpty()) return;
	QPointer<MeetingRoomWindow> owner(this);
	QPointer<OpenMeeting::MeetingCoordinator> coordinator(_coordinator.get());
	const auto current = [&] {
		return owner && (!presentation || (coordinator && owner->_coordinator.get() == coordinator &&
			coordinator->isParticipantPresentationCurrent(*presentation)));
	};
	if (!current()) return;

	const std::optional<OpenMeeting::ParticipantInfo> participantInfo = presentation
		? std::optional<OpenMeeting::ParticipantInfo>(presentation->participant)
		: (_coordinator ? _coordinator->participantInfo(identity) : std::nullopt);
	const QString ownAgentId = _roomAgentPublisher
		? _roomAgentPublisher->activeAgentIdentity()
		: QString();
	if ((participantInfo && participantInfo->isAgent) ||
		(!ownAgentId.isEmpty() && identity == ownAgentId)) {
		return;
	}

	QString dispName = name.isEmpty() ? identity : name;
	if (!presentation && dispName == identity && participantInfo && !participantInfo->name.isEmpty()) {
		dispName = participantInfo->name;
	}
	_remoteParticipantNames[identity] = dispName;

	auto it = _remoteTiles.find(identity);
	if (it == _remoteTiles.end()) {
		const bool hasVisibleCamera = std::any_of(
			_acceptedVideoPlan.visible_seats.begin(),
			_acceptedVideoPlan.visible_seats.end(),
			[&](const auto &seat) {
				return seat.source != livekit::TrackSource::ScreenShareVideo &&
					QString::fromStdString(seat.key.participant.identity.empty()
						? seat.key.participant.sid
						: seat.key.participant.identity) == identity;
			});
		if (!hasVisibleCamera) {
			if (_room) {
				auto itVol = _remoteVolumes.find(identity);
				if (itVol != _remoteVolumes.end()) {
					_room->SetParticipantVolume(identity.toStdString(), itVol->second);
					if (!current()) return;
				}
				if (_locallyMutedUsers.count(identity)) {
					_room->SetParticipantMuted(identity.toStdString(), true);
					if (!current()) return;
				}
			}
			_participantCount = 1 + static_cast<int>(_remoteParticipantNames.size());
			if (_bottomBar) _bottomBar->setParticipantCount(_participantCount);
			if (_sharePresentationController) _sharePresentationController->setParticipantCount(_participantCount);
			return;
		}
		const bool usingGpuCanvas = !_whiteboardVisible &&
			_usingGpuBackend.load(std::memory_order_acquire) && _videoCanvas != nullptr;
		const auto itVol = _remoteVolumes.find(identity);
		const float savedVolume = itVol != _remoteVolumes.end() ? itVol->second : 1.0f;
		const bool savedMuted = _locallyMutedUsers.count(identity) > 0;
		QPointer<VideoTileWidget> tile;
		if (!_remoteTilePool.empty()) {
			auto recycled = std::move(_remoteTilePool.back());
			_remoteTilePool.pop_back();
			recycled->resetForReuse(dispName, savedVolume, savedMuted);
			if (_cameraSessionManager) {
				recycled->setNameDisplayMode(_cameraSessionManager->mediaPreferences().participantNameDisplay);
			}
			tile = recycled.get();
			_remoteTiles[identity] = std::move(recycled);
		} else {
			tile = new VideoTileWidget(dispName, false, _stageContainer);
			if (!current()) {
				if (tile) delete tile.data();
				return;
			}
			_remoteTiles[identity].reset(tile.data());
			tile->resetForReuse(dispName, savedVolume, savedMuted);
			bindTileInteractions(tile.data());
		}
		tile->setHardwareCanvasMode(usingGpuCanvas);
		tile->setIdentity(identity);
		tile->setRenderKey(QStringLiteral("remote-camera/") + identity);
		if (!current() || !tile) return;
		tile->setVideoActive(false);
		if (!current() || !tile) return;

		connect(tile.data(), &VideoTileWidget::remoteVolumeChanged, this, [this, identity](float volume) {
			_remoteVolumes[identity] = volume;
			if (_room) {
				_room->SetParticipantVolume(identity.toStdString(), volume);
			}
		});

		connect(tile.data(), &VideoTileWidget::remoteLocalMuteToggled, this, [this, identity](bool muted) {
			if (muted) _locallyMutedUsers.insert(identity);
			else _locallyMutedUsers.erase(identity);
			if (_room) {
				_room->SetParticipantMuted(identity.toStdString(), muted);
			}
		});

		if (!usingGpuCanvas) {
			tile->show();
		}
		if (!current() || !tile) return;
	} else {
		if (!dispName.isEmpty() && it->second && it->second->displayName() != dispName) {
			it->second->setDisplayName(dispName);
			if (!current()) return;
		}
	}

	if (!current()) return;
	if (_room) {
		auto itVol = _remoteVolumes.find(identity);
		if (itVol != _remoteVolumes.end()) {
			_room->SetParticipantVolume(identity.toStdString(), itVol->second);
			if (!current()) return;
		}
		if (_locallyMutedUsers.count(identity)) {
			_room->SetParticipantMuted(identity.toStdString(), true);
			if (!current()) return;
		}
	}

	if (auto tileIt = _remoteTiles.find(identity);
		tileIt != _remoteTiles.end() && tileIt->second && participantInfo) {
		QPointer<VideoTileWidget> tile(tileIt->second.get());
		if (!current() || !tile) return;
		tile->setAudioMuted(participantInfo->isAudioMuted);
		if (!current() || !tile) return;
		tile->setConnectionQuality(participantInfo->connectionQuality);
		tile->setHandRaised(participantInfo->isHandRaised);
		if (!current() || !tile) return;
	}

	_participantCount = 1 + static_cast<int>(_remoteParticipantNames.size());
	if (_bottomBar) {
		_bottomBar->setParticipantCount(_participantCount);
		if (_sharePresentationController) _sharePresentationController->setParticipantCount(_participantCount);
		if (!current()) return;
	}

	LogToConsole(LogCategory::Participant, "USER_JOIN", QCoreApplication::translate("MeetingUI", "Remote participant joined: %1 (name: %2, participants: %3)").arg(identity).arg(dispName).arg(_participantCount));
	if (!current()) return;
	if (relayout) updateVideoLayout();
}

void MeetingRoomWindow::onRemoteParticipantLeft(const QString &identity) {
	std::vector<QString> retired;
	for (const auto &[sid, binding] : _remoteVideoBindings) {
		if (binding.identity == identity) retired.push_back(sid);
	}
	for (const auto &sid : retired) {
		removeRemoteVideo(sid);
		_remoteScreenTiles.erase(sid);
	}
	_remoteParticipantNames.erase(identity);
	if (_remoteRenderSession) {
		_remoteRenderSession->RemoveTracksForIdentity(identity.toStdString());
	}
	removeUserFromCanvases((QStringLiteral("remote-camera/") + identity).toStdString());
	auto it = _remoteTiles.find(identity);
	if (it != _remoteTiles.end()) {
		auto retired = std::move(it->second);
		_remoteTiles.erase(it);
		if (retired) {
			retired->setFrame({});
			recycleRemoteCameraTile(std::move(retired));
		}
	}

	if (_pinnedRenderKey == QStringLiteral("remote-camera/") + identity) {
		_pinnedRenderKey.clear();
		_pinnedTrackKey.reset();
	}

	_participantCount = 1 + static_cast<int>(_remoteParticipantNames.size());
	if (_bottomBar) {
		_bottomBar->setParticipantCount(_participantCount);
	}
	if (_sharePresentationController) _sharePresentationController->setParticipantCount(_participantCount);

	LogToConsole(LogCategory::Participant, "USER_LEFT", QCoreApplication::translate("MeetingUI", "Remote participant left: %1 (participants: %2)").arg(identity).arg(_participantCount));
	updateVideoLayout();
}


void MeetingRoomWindow::onRemoteTrackMuted(const QString &identity, bool isVideo, bool muted) {
	if (isVideo) {
		refreshRemoteVideoPresentations();
		return;
	}
	auto it = _remoteTiles.find(identity);
	if (it == _remoteTiles.end() || !it->second) return;
	it->second->setAudioMuted(muted);
	if (muted) it->second->setSpeaking(false, 0.0f);
	updateVideoLayout();
}

void MeetingRoomWindow::updateActiveSpeakers(const std::vector<livekit::ActiveSpeakerInfo> &speakers) {
	QString primarySpeakerName;
	std::unordered_map<std::string, float> speaking_levels;
	bool localSpeaking = false;
	float localLevel = 0.0f;

	for (const auto &spk : speakers) {
		if (spk.speaking) {
			speaking_levels[spk.sid] = spk.audio_level;
			speaking_levels[spk.identity] = spk.audio_level;
			if (spk.is_local) {
				localSpeaking = true;
				localLevel = spk.audio_level;
			}
			if (primarySpeakerName.isEmpty()) {
				primarySpeakerName = QString::fromStdString(spk.identity);
			}
		}
	}

	// 1. Update top status bar indicator
	if (_topBar) {
		const auto &preferences = OpenMeeting::SessionManager::instance().mediaPreferences();
		_topBar->setActiveSpeaker(preferences.showActiveSpeaker ? primarySpeakerName : QString());
	}

	// 2. Sync local tile speaking glow halo
	if (_localTile) {
		if (_config.audioMuted) {
			localSpeaking = false;
		}
		_localTile->setSpeaking(localSpeaking, localLevel);
	}

	// 3. Sync speaking glow halos for all remote tiles
	for (auto &[id, tile] : _remoteTiles) {
		if (tile) {
			bool remoteSpeaking = false;
			float remoteLevel = 0.0f;
			auto it = speaking_levels.find(id.toStdString());
			if (it != speaking_levels.end()) {
				remoteSpeaking = true;
				remoteLevel = it->second;
			}
			tile->setSpeaking(remoteSpeaking, remoteLevel);
		}
	}
}

void MeetingRoomWindow::tryActivateGpuBackend() {
	if (_whiteboardVisible || !_videoCanvas || !_remoteRenderSession || !_remoteRenderSession->active() ||
        _usingGpuBackend.load(std::memory_order_acquire)) return;
    if (_gpuBackendActivationAttempted) {
        if (!_videoCanvas->rendererReady()) return;
    } else {
        _gpuBackendActivationAttempted = true;
        _videoCanvas->setStageOverlay(_recoveryBanner);
        _videoCanvas->setGeometry(_stageContainer->rect());
        _videoCanvas->show();
    }

	if (!_videoCanvas->rendererReady()) {
        if (_videoCanvas->rendererPending()) return; // Qt initializes the GL context asynchronously.
		_renderDiagnostics = _videoCanvas->renderDiagnostics();
		if (_videoCanvasBinding) _videoCanvasBinding->retire();
		_remoteRenderSession->UseQtCpuBackend();
        if (_sharedWindow) _sharedWindow->useCpu();
        if (_floatingListWindow) _floatingListWindow->useCpu();
		_renderDiagnostics = _videoCanvas->renderDiagnostics();
		livekit::diagnostic::Event event;
		event.kind = livekit::diagnostic::EventKind::RenderBackendChanged;
		event.thread_role = livekit::diagnostic::ThreadRole::Ui;
		event.from_render_backend = livekit::diagnostic::RenderBackend::Gpu;
		event.to_render_backend = livekit::diagnostic::RenderBackend::QtCpu;
		event.render_reason = livekit::diagnostic::RenderReason::InitializationFailed;
		if (_coordinator) event.context = _coordinator->diagnosticContext();
		livekit::diagnostic::EmitBusinessEvent(event);
		LogToConsole(LogCategory::WebRTC, "RENDER", QCoreApplication::translate("MeetingUI", "GPU canvas initialization failed. Using the Qt CPU video backend: ") +
			livekit::render::RenderDiagnosticsSafeSummary(_renderDiagnostics));
		return;
	}

	_remoteRenderSession->UseGpuBackend(
        [this](const std::string& key, livekit::render::VideoRenderFrame::Ptr frame) {
            receiveGpuVideoFrame(key, std::move(frame));
        },
        _videoCanvas && _videoCanvas->usesDx11());
	_usingGpuBackend.store(true, std::memory_order_release);
	_renderDiagnostics = _videoCanvas->renderDiagnostics();
	livekit::diagnostic::Event event;
	event.kind = livekit::diagnostic::EventKind::RenderBackendChanged;
	event.thread_role = livekit::diagnostic::ThreadRole::Ui;
	event.from_render_backend = livekit::diagnostic::RenderBackend::QtCpu;
	event.to_render_backend = livekit::diagnostic::RenderBackend::Gpu;
	event.render_reason = livekit::diagnostic::RenderReason::GpuReady;
	if (_coordinator) event.context = _coordinator->diagnosticContext();
	livekit::diagnostic::EmitBusinessEvent(event);
	LogToConsole(LogCategory::WebRTC, "RENDER", QCoreApplication::translate("MeetingUI", "GPU video backend enabled: ") +
		livekit::render::RenderDiagnosticsSafeSummary(_renderDiagnostics));
	updateVideoLayout();
}

void MeetingRoomWindow::fallBackToQtCpuBackend() {
	if (_videoCanvasBinding) _videoCanvasBinding->revoke();
    if (_sharedWindow) _sharedWindow->useCpu();
    if (_floatingListWindow) _floatingListWindow->useCpu();
	const bool was_using_gpu = _usingGpuBackend.exchange(false, std::memory_order_acq_rel);
	if (_remoteRenderSession) {
		_remoteRenderSession->UseQtCpuBackend();
	}
	if (_videoCanvas) {
		_renderDiagnostics = _videoCanvas->renderDiagnostics();
		_videoCanvas->clearOverlayBannerImage();
		if (_videoCanvasBinding) _videoCanvasBinding->retire();
		_renderDiagnostics = _videoCanvas->renderDiagnostics();
	}
	if (_danmakuOverlay && _danmakuOverlay->isStripFallbackMode()) {
		_danmakuOverlay->syncGeometry();
	}
	if (was_using_gpu) {
		livekit::diagnostic::Event event;
		event.kind = livekit::diagnostic::EventKind::RenderBackendChanged;
		event.thread_role = livekit::diagnostic::ThreadRole::Ui;
		event.from_render_backend = livekit::diagnostic::RenderBackend::Gpu;
		event.to_render_backend = livekit::diagnostic::RenderBackend::QtCpu;
		event.render_reason = livekit::diagnostic::RenderReason::DeviceFailure;
		if (_coordinator) event.context = _coordinator->diagnosticContext();
		livekit::diagnostic::EmitBusinessEvent(event);
		LogToConsole(LogCategory::Error, "RENDER", QCoreApplication::translate("MeetingUI", "GPU presentation or device failure. Switched to the Qt CPU video backend: ") +
			livekit::render::RenderDiagnosticsSafeSummary(_renderDiagnostics));
	}
	updateVideoLayout();
}

void MeetingRoomWindow::syncVideoCanvasLayout(const std::vector<VideoTileWidget*> &tiles) {
	if (_whiteboardVisible || !_usingGpuBackend.load(std::memory_order_acquire) || !_videoCanvas) {
		return;
	}

	std::vector<livekit::render::VideoTileRect> canvas_tiles;
	canvas_tiles.reserve(tiles.size());
	for (auto *tile : tiles) {
		if (!tile) continue;
		const QRect geometry = tile->geometry();
		const auto visible = tile->layoutClipRect().translated(geometry.topLeft());
		canvas_tiles.push_back({
			tile->renderKey().toStdString(),
			geometry.x(), geometry.y(), geometry.width(), geometry.height(),
			tile->isSpeaking(), tile->audioLevel(), tile->isVideoActive() && !tile->isVideoStreamPaused(),
			livekit::render::VideoClipRect{visible.x(), visible.y(), visible.width(), visible.height()}
		});
		QPointer<VideoTileWidget> guarded(tile);
		QPointer<livekit::render::VideoCanvas> canvas(_videoCanvas);
		_videoCanvas->setTileDecoration(tile->renderKey().toStdString(),
			[guarded, canvas](const QSize &pixels, bool hasFrame, bool hovered) {
				if (!guarded) return QImage();
				const auto area = canvas && hasFrame
					? canvas->videoContentRect(guarded->renderKey().toStdString()).translated(-guarded->pos())
					: QRectF();
				return guarded->hardwareDecoration(pixels, hasFrame, hovered, area);
			}, tile->pinButtonRect(), [guarded] {
				return guarded ? guarded->toolTip() : QString();
			});
		tile->setHardwareCanvasMode(true);
		tile->hide();
	}

	_videoCanvas->setGeometry(_stageContainer->rect());
	_videoCanvas->setTilesLayout(canvas_tiles);
	_videoCanvas->show();
	_videoCanvas->raise();
	if (_remoteControlUi) {
		_remoteControlUi->raiseEntry();
		if (auto *rcBanner = _remoteControlUi->statusBannerWidget();
			rcBanner && rcBanner->isVisible() && rcBanner->parentWidget() == _stageContainer) {
			rcBanner->raise();
		}
	}
	if (_pollResultBanner && _pollResultBanner->isVisible() &&
		_pollResultBanner->parentWidget() == _stageContainer) {
		_pollResultBanner->raise();
	}
	if (_danmakuComposer && _danmakuComposerVisible && _danmakuComposer->isVisible() &&
		_danmakuComposer->parentWidget() == _stageContainer) {
		_danmakuComposer->raise();
	}
	if (_videoPagingControls && _videoPagingControls->isVisible()) {
		if (_videoPagingControls->isFloatingOverlay()) {
			_videoPagingControls->syncOverlayZOrder();
		} else {
			_videoPagingControls->raise();
		}
	}
	if (_inviteHintBanner) _inviteHintBanner->hide();
	if (_recoveryBanner && _recoveryBanner->isVisible()) {
		_recoveryBanner->raise();
	}
}

void MeetingRoomWindow::setupVideoCanvasInteractions() {
	_videoCanvasBinding = std::make_unique<VideoCanvasBinding>(*this);
}

void MeetingRoomWindow::bindTileInteractions(VideoTileWidget *tile) {
	if (_cameraSessionManager) {
		tile->setNameDisplayMode(_cameraSessionManager->mediaPreferences().participantNameDisplay);
	}
    connect(tile, &VideoTileWidget::moreRequested, this, [this, tile] { showVideoTileMenu(tile->renderKey()); });
	connect(tile, &VideoTileWidget::tileDoubleClicked, this, [this, tile] {
		setPinnedTile(tile->renderKey(), !tile->isPinned());
	});
	connect(tile, &VideoTileWidget::pinToggled, this, [this, tile](bool pinned) {
		setPinnedTile(tile->renderKey(), pinned);
	});
	connect(tile, &VideoTileWidget::presentationChanged, this, [this, tile] {
		const auto key = tile->renderKey().toStdString();
		const bool hasVideo = tile->isVideoActive() && !tile->isVideoStreamPaused();
		if (_floatingStripRenderKeys.count(tile->renderKey())) {
			if (_floatingListWindow) _floatingListWindow->updateTilePresentation(key, hasVideo);
		} else if (_videoCanvas) {
			_videoCanvas->updateTilePresentation(key, hasVideo);
		}
	});
}

void MeetingRoomWindow::setPinnedTile(const QString &renderKey, bool pinned) {
	if (pinned) {
		std::optional<livekit::LocalVideoTarget> local;
		if (_localTile && renderKey == _localTile->renderKey()) {
			local = livekit::LocalVideoTarget::Camera;
		} else if (_localScreenTile && renderKey == _localScreenTile->renderKey()) {
			local = livekit::LocalVideoTarget::ScreenShare;
		}
		const auto remote = local ? std::nullopt : trackKeyForRenderKey(renderKey);
		if (!local && !remote) return;
		_pinnedRenderKey = renderKey;
		_pinnedTrackKey = remote;
		_pinnedLocalTarget = local;
	} else if (_pinnedRenderKey == renderKey) {
		_pinnedRenderKey.clear();
		_pinnedTrackKey.reset();
		_pinnedLocalTarget.reset();
	}
	scheduleViewportIntent(true);
}

void MeetingRoomWindow::togglePinForRenderKey(const QString &renderKey) {
	const auto toggle = [&](VideoTileWidget *tile) {
		if (!tile || tile->renderKey() != renderKey) return false;
		setPinnedTile(tile->renderKey(), _pinnedRenderKey != tile->renderKey());
		return true;
	};
	if (toggle(_localTile) || toggle(_localScreenTile.get())) return;
	for (const auto &[id, tile] : _remoteTiles) if (toggle(tile.get())) return;
	for (const auto &[sid, tile] : _remoteScreenTiles) if (toggle(tile.get())) return;
}

void MeetingRoomWindow::setupWhiteboardBinding() {
	_bottomBar->whiteboardClicked() | rpl::on_next([this] {
		setWhiteboardVisible(!_whiteboardVisible);
	}, lifetime());
}

void MeetingRoomWindow::setupRemoteControl() {
    if (_remoteControlUi || !_coordinator || !_stageContainer) return;
    _remoteControlUi = std::make_unique<RemoteControlUi>(_stageContainer,_coordinator.get(),[this] {
        std::vector<RemoteControlTarget> targets;
        if (!_coordinator || _coordinator->state() != OpenMeeting::MeetingState::InMeeting) return targets;
        for (const auto& [sid,binding] : _remoteVideoBindings) {
            if (!binding.screen || binding.track.expired() ||
                !livekit::IsTrackTicketActive(binding.ticket, binding.key)) continue;
            auto* tile = remoteVideoTile(sid);
            QWidget* widget = nullptr;
            QRectF content;
            std::optional<QRectF> inputClip;
            if (!_whiteboardVisible && tile && canRenderRemoteVideo(sid) &&
                !(_detachedShareIntent && _detachedShareIntent->track == binding.key) &&
                !_floatingStripRenderKeys.count(tile->renderKey())) {
                if (_usingGpuBackend.load() && _videoCanvas && _videoCanvas->isVisible()) {
                    widget = _videoCanvas;
                    content = _videoCanvas->videoContentRect(tile->renderKey().toStdString());
                } else if (tile->isVisible()) {
                    widget = tile;
                    content = tile->remoteControlContentRect();
                }
                if (widget) {
                    const auto visible = tile->layoutClipRect();
                    inputClip = QRectF(widget->mapFromGlobal(tile->mapToGlobal(visible.topLeft())), visible.size());
                    if (widget == _videoCanvas) inputClip = inputClip->intersected(_videoCanvas->rect());
                    else inputClip = inputClip->intersected(QRectF(
                        tile->mapFrom(_stageContainer, QPoint()), _stageContainer->size()));
                }
            }
            const auto menuRect = tile && widget ? QRectF(tile->pinButtonRect().translated(
                widget->mapFromGlobal(tile->mapToGlobal(QPoint())))) : QRectF{};
            std::function<bool(const QPointF&)> ownsPoint;
            if (widget == _videoCanvas && _videoCanvas) {
                ownsPoint = [canvas = QPointer<livekit::render::VideoCanvas>(_videoCanvas),
                             renderKey = tile->renderKey().toStdString()](const QPointF& localPos) {
                    return canvas && canvas->acceptsRemoteInputAt(renderKey, localPos);
                };
            }
            targets.push_back({binding.identity,sid,tile ? tile->displayName() : binding.identity,
                widget,content,inputClip,menuRect,std::move(ownsPoint)});
        }
        return targets;
    },[this](bool blocked) {
        if (_annotationOverlay) _annotationOverlay->setInteractionEnabled(!blocked && _coordinator &&
            _coordinator->state() == OpenMeeting::MeetingState::InMeeting);
        if (_annotationButton) _annotationButton->setEnabled(!blocked && _annotationBinding.has_value());
        syncScreenShareControls();
    },[this](const QString& status) { updateRemoteControlStatus(status); });
    _remoteControlUi->setDialogParentProvider([this] { return shareOverlayDialogParent(); });
    _remoteControlUi->setTileMenuMode(true);
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"), Qt::CaseInsensitive)) {
        _remoteControlUi->setWaylandSafeHost(this, [this] { updateStageGeometry(); });
    }
    if (_videoCanvas) {
        if (auto *rcBanner = _remoteControlUi->statusBannerWidget()) {
            _videoCanvas->addRemoteInputExclusionWidget(rcBanner);
        }
        if (_pollResultBanner) {
            _videoCanvas->addRemoteInputExclusionWidget(_pollResultBanner);
        }
        if (_danmakuComposer) {
            _videoCanvas->addRemoteInputExclusionWidget(_danmakuComposer);
        }
    }
    connect(_coordinator.get(),&OpenMeeting::MeetingCoordinator::remoteControlChanged,this,
        [this](const livekit::remote_control::Projection& p) {
            std::string key;
            if (p.state == livekit::remote_control::State::Controlling)
                if (auto* tile = remoteVideoTile(QString::fromStdString(p.track))) key = tile->renderKey().toStdString();
            if (_videoCanvas) _videoCanvas->setRemoteInputKey(std::move(key));
            for (const auto& [sid,tile] : _remoteScreenTiles) tile->setRemoteInputEnabled(
                p.state == livekit::remote_control::State::Controlling && sid.toStdString() == p.track);
        });
}

void MeetingRoomWindow::setupVideoPagingControls() {
	if (_videoPagingControls || !_stageContainer) return;
	const bool floatingPager = MeetingUI::Platform::SupportsInteractiveFloatingOverlay();
	_videoPagingControls = new MeetingVideoPager(this, floatingPager);
	if (floatingPager) {
		_videoPagingControls->bindOverlayTarget(_stageContainer, this);
	}
	_videoPagingControls->hide();
	_videoPagingControls->pageRequested = [this](uint32_t page) {
		if (page >= _acceptedVideoPlan.page_count) return;
		_videoPage = page;
		scheduleViewportIntent(true);
	};
	if (_topBar) {
		connect(_topBar, &RoomTopBarWidget::videoPageJumpRequested, this, [this](QWidget *anchor) {
			if (!_videoPagingControls || _acceptedVideoPlan.page_count <= 1) return;
			_videoPagingControls->peek();
			_videoPagingControls->openJumpPopup(anchor);
		});
		connect(_topBar, &RoomTopBarWidget::videoPageStepRequested, this, [this](int delta) {
			if (_acceptedVideoPlan.page_count <= 1) return;
			const int64_t next = static_cast<int64_t>(_videoPage) + delta;
			if (next < 0 || next >= static_cast<int64_t>(_acceptedVideoPlan.page_count)) return;
			_videoPage = static_cast<uint32_t>(next);
			if (_videoPagingControls) _videoPagingControls->peek();
			scheduleViewportIntent(true);
		});
	}
	_layoutPopup = new MeetingLayoutPopup(this);
	_topBar->setLayoutSelection(_viewMode, _speakerLayout);
	_layoutPopup->layoutSelected = [this](livekit::VideoLayoutMode mode, livekit::SpeakerLayout layout) {
		_viewMode = mode == livekit::VideoLayoutMode::Grid ? VideoViewMode::Grid : VideoViewMode::Speaker;
		if (_viewMode == VideoViewMode::Grid) {
			_pinnedTrackKey.reset();
			_pinnedLocalTarget.reset();
			_pinnedRenderKey.clear();
		}
		_speakerLayout = layout;
		_videoPage = 0;
		saveVideoLayoutPreferences();
		_peekVideoPagerOnNextPlan = true;
		scheduleViewportIntent(true);
	};
	_layoutPopup->gridCapacitySelected = [this](uint32_t capacity) {
		if (capacity != 9 && capacity != 25 && capacity != 49) return;
		_viewMode = VideoViewMode::Grid;
		_pinnedTrackKey.reset();
		_pinnedLocalTarget.reset();
		_pinnedRenderKey.clear();
		_videoPageSize = capacity;
		_videoPage = 0;
		saveVideoLayoutPreferences();
		_peekVideoPagerOnNextPlan = true;
		scheduleViewportIntent(true);
	};
	_layoutPopup->speakingOnlyChanged = [this](bool enabled) {
		_speakingOnly = enabled;
		_videoPage = 0;
		saveVideoLayoutPreferences();
		_peekVideoPagerOnNextPlan = true;
		scheduleViewportIntent(true);
	};
	connect(_topBar, &RoomTopBarWidget::layoutMenuRequested, this, [this] {
		_layoutPopup->setSelection(_viewMode == VideoViewMode::Grid ? livekit::VideoLayoutMode::Grid
			: livekit::VideoLayoutMode::Speaker, _speakerLayout, _videoPageSize, _speakingOnly);
		_layoutPopup->showAnchored(_topBar->layoutButton());
	});
	connect(_topBar, &RoomTopBarWidget::agentMenuRequested, this, &MeetingRoomWindow::showAgentControlMenu);
	_viewportIntentTimer = new QTimer(this);
	_viewportIntentTimer->setSingleShot(true);
	connect(_viewportIntentTimer, &QTimer::timeout,
		this, &MeetingRoomWindow::submitViewportIntent);
}

void MeetingRoomWindow::peekActiveVideoPager() {
	if (isFloatingStripModeActive() && _floatingListWindow) {
		_floatingListWindow->peekPager();
	} else if (_videoPagingControls) {
		_videoPagingControls->peek();
	}
}

void MeetingRoomWindow::saveVideoLayoutPreferences() {
	if (!_persistVideoLayoutPreferences) return;
	const std::array<QString, 5> layouts = {QStringLiteral("right"), QStringLiteral("top"),
		QStringLiteral("top-left"), QStringLiteral("bottom-left"), QStringLiteral("floating")};
	const QString nextLayout = _viewMode == VideoViewMode::Grid
		? QStringLiteral("grid") : layouts[static_cast<size_t>(_speakerLayout)];
	if (_hasSavedVideoLayoutPreferences &&
		_savedVideoLayout == nextLayout &&
		_savedGridCapacity == _videoPageSize &&
		_savedSpeakingOnly == _speakingOnly) {
		return;
	}
	QSettings preferences;
	preferences.setValue(QStringLiteral("meeting/videoLayout"), nextLayout);
	preferences.setValue(QStringLiteral("meeting/gridCapacity"), _videoPageSize);
	preferences.setValue(QStringLiteral("meeting/speakingOnly"), _speakingOnly);
	_savedVideoLayout = nextLayout;
	_savedGridCapacity = _videoPageSize;
	_savedSpeakingOnly = _speakingOnly;
	_hasSavedVideoLayoutPreferences = true;
}

void MeetingRoomWindow::setupLiveCaptionBanner() {
	if (_liveCaptionBanner) {
		return;
	}
	_liveCaptionBanner = new RoomStageBannerLabel(Style::SurfaceRole::Popup, this);
	_liveCaptionBanner->setObjectName(QStringLiteral("MeetingLiveCaptionBanner"));
	_liveCaptionBanner->setTextFormat(Qt::PlainText);
	_liveCaptionBanner->setWordWrap(false);
	_liveCaptionBanner->setAlignment(Qt::AlignCenter);
	Style::setSemanticState(*_liveCaptionBanner, Style::SemanticState::Normal);
	MeetingUI::AppTheme::setStyleVariant(*_liveCaptionBanner, "meeting-room-window-captionbanner");
	_liveCaptionBanner->hide();

	_liveCaptionFadeTimer = new QTimer(this);
	_liveCaptionFadeTimer->setSingleShot(true);
	connect(_liveCaptionFadeTimer, &QTimer::timeout, this, [this] {
		clearLiveCaption();
	});
}

void MeetingRoomWindow::onMeetingTranscriptionReceived(const OpenMeeting::MeetingTranscriptItem &item) {
	if (_closeRequested) {
		return;
	}
	if (_transcriptSidebar) {
		_transcriptSidebar->upsertTranscript(item);
		scheduleTranscriptSave();
	}
	if (!_liveCaptionBanner) {
		return;
	}
	const auto &preferences = _cameraSessionManager
		? _cameraSessionManager->mediaPreferences()
		: OpenMeeting::SessionManager::instance().mediaPreferences();
	if (!preferences.showLiveCaptions) {
		clearLiveCaption();
		return;
	}
	const QString trimmedText = item.text.trimmed();
	const QString trimmedSource = item.sourceText.trimmed();
	if (trimmedText.isEmpty() && trimmedSource.isEmpty()) {
		return;
	}
	QString speaker = item.speakerName.trimmed();
	if (speaker.isEmpty()) {
		speaker = item.speakerIdentity.trimmed();
	}
	QString prefix;
	if (item.isAgentGenerated) {
		prefix = speaker.isEmpty()
			? QCoreApplication::translate("MeetingUI", "[AI]")
			: QCoreApplication::translate("MeetingUI", "[AI] %1").arg(speaker);
	} else {
		prefix = speaker;
	}
	const bool hasDistinctTranslation = item.isTranslated &&
		!trimmedSource.isEmpty() &&
		!trimmedText.isEmpty() &&
		trimmedSource != trimmedText;
	_liveCaptionSecondaryText.clear();
	if (hasDistinctTranslation) {
		switch (preferences.liveCaptionDisplayMode) {
		case OpenMeeting::LiveCaptionDisplayMode::Bilingual:
			_liveCaptionFullText = prefix.isEmpty()
				? trimmedSource
				: QStringLiteral("%1: %2").arg(prefix, trimmedSource);
			_liveCaptionSecondaryText = trimmedText;
			break;
		case OpenMeeting::LiveCaptionDisplayMode::OriginalOnly:
			_liveCaptionFullText = prefix.isEmpty()
				? trimmedSource
				: QStringLiteral("%1: %2").arg(prefix, trimmedSource);
			break;
		case OpenMeeting::LiveCaptionDisplayMode::TranslatedOnly:
		default:
			_liveCaptionFullText = prefix.isEmpty()
				? trimmedText
				: QStringLiteral("%1: %2").arg(prefix, trimmedText);
			break;
		}
	} else {
		const QString display = trimmedText.isEmpty() ? trimmedSource : trimmedText;
		_liveCaptionFullText = prefix.isEmpty()
			? display
			: QStringLiteral("%1: %2").arg(prefix, display);
	}

	if (_liveCaptionFadeTimer) {
		_liveCaptionFadeTimer->start(6000);
	}
	if (_sharePresentationController) {
		_sharePresentationController->setLiveCaption(_liveCaptionFullText, _liveCaptionSecondaryText);
	}
	const QSize previousStageSize = _stageContainer ? _stageContainer->size() : QSize();
	updateStageGeometry();
	if (_stageContainer && _stageContainer->size() != previousStageSize) {
		updateVideoLayout();
	}
}

void MeetingRoomWindow::clearLiveCaption() {
	if (_liveCaptionFadeTimer) {
		_liveCaptionFadeTimer->stop();
	}
	const bool hadCaption = !_liveCaptionFullText.isEmpty() || !_liveCaptionSecondaryText.isEmpty();
	_liveCaptionFullText.clear();
	_liveCaptionSecondaryText.clear();
	if (_sharePresentationController) {
		_sharePresentationController->clearLiveCaption();
	}
	if (_liveCaptionBanner) {
		_liveCaptionBanner->clear();
		_liveCaptionBanner->hide();
	}
	if (hadCaption && !_closeRequested && _stageContainer) {
		const QSize previousStageSize = _stageContainer->size();
		updateStageGeometry();
		if (_stageContainer->size() != previousStageSize && _sessionRunning.load()) {
			updateVideoLayout();
		}
	}
}

void MeetingRoomWindow::updateStageGeometry() {
	if (!_stageContainer || !_topBar || !_bottomBar) return;
	const bool waylandSafeHost = QGuiApplication::platformName().startsWith(
		QLatin1String("wayland"), Qt::CaseInsensitive);
	const int colX = contentsRect().x();
	const int colW = _stageContainer->width();
	const int baseStageTop = _topBar->geometry().bottom() + 1
		+ (_screenShareBanner && !_screenShareBanner->isHidden() ? _screenShareBanner->height() : 0)
		+ (_encryptionPanel && !_encryptionPanel->isHidden() ? _encryptionPanel->height() : 0)
		+ (_localRecordingBanner && !_localRecordingBanner->isHidden() ? _localRecordingBanner->height() : 0);
	int rcSafeTopH = 0;
	int pollSafeTopH = 0;
	if (waylandSafeHost && !_whiteboardVisible) {
		rcSafeTopH = _remoteControlUi ? _remoteControlUi->waylandSafeTopHeight(colW) : 0;
		if (_pollResultBanner && !_pollResultBanner->isHidden()) {
			pollSafeTopH = std::clamp(_pollResultBanner->sizeHint().height(), 40, 120) + 12;
		}
	}
	const int stageTop = baseStageTop + rcSafeTopH + pollSafeTopH;
	const int contentHeight = std::max(0, contentsRect().bottom() + 1 - stageTop - _bottomBar->height());
	const bool pagingOnStage = _videoPagingControls && _logicalWindowVisible && !isMinimized()
		&& !_whiteboardVisible && !isFloatingStripModeActive() && _acceptedVideoPlan.page_count > 1;
	const bool floatingPager = _videoPagingControls && _videoPagingControls->isFloatingOverlay();
	const int pagerHeight = (pagingOnStage && !floatingPager) ? std::min(kVideoPagerHeight, contentHeight) : 0;
	const bool captions = _liveCaptionBanner && !_liveCaptionFullText.isEmpty()
		&& _logicalWindowVisible && !isMinimized() && !_whiteboardVisible;
	const bool twoLines = captions && !_liveCaptionSecondaryText.isEmpty();
	const int captionHeight = captions ? std::min(twoLines ? 54 : 36, std::max(0, contentHeight - pagerHeight)) : 0;
	const bool waylandComposerVisible = waylandSafeHost && !_whiteboardVisible &&
		_danmakuComposer && _danmakuComposerVisible;
	const int composerHeight = waylandComposerVisible
		? std::min(std::max(54, _danmakuComposer->sizeHint().height() + 10),
		           std::max(0, contentHeight - pagerHeight - captionHeight))
		: 0;
	const QRect nextStageRect(colX, stageTop, colW,
		std::max(0, contentHeight - pagerHeight - captionHeight - composerHeight));
	const bool stageRectChanged = (_stageContainer->geometry() != nextStageRect);
	_stageContainer->setGeometry(nextStageRect);
	if (waylandSafeHost) {
		if (_remoteControlUi && rcSafeTopH > 0) {
			_remoteControlUi->layoutInWaylandSafeStrip(colX, baseStageTop, colW);
		}
		if (_pollResultBanner && !_pollResultBanner->isHidden() && pollSafeTopH > 0) {
			_pollResultBanner->repositionInColumn(colX, colW, baseStageTop + rcSafeTopH + 6);
		}
		if (waylandComposerVisible && composerHeight > 0) {
			const int barW = std::min(560, std::max(280, colW - 32));
			const int barH = std::min(std::max(36, composerHeight - 4),
				std::max(46, _danmakuComposer->sizeHint().height()));
			const int barX = colX + std::max(0, (colW - barW) / 2);
			const int barY = stageTop + nextStageRect.height() + std::max(2, (composerHeight - barH) / 2);
			_danmakuComposer->setGeometry(barX, barY, barW, barH);
			_danmakuComposer->show();
			_danmakuComposer->raise();
		}
	}
	if (_liveCaptionBanner) {
		const int bannerW = _stageContainer->width();
		_liveCaptionBanner->setGeometry(contentsRect().x(), stageTop + contentHeight - pagerHeight - captionHeight,
			bannerW, captionHeight);
		if (captions && captionHeight > 0) {
			const int maxTextW = std::max(80, bannerW - 32);
			const auto fm = _liveCaptionBanner->fontMetrics();
			if (twoLines) {
				const QString line1 = fm.elidedText(_liveCaptionFullText, Qt::ElideLeft, maxTextW);
				const QString line2 = fm.elidedText(_liveCaptionSecondaryText, Qt::ElideLeft, maxTextW);
				_liveCaptionBanner->setText(line1 + QLatin1Char('\n') + line2);
				_liveCaptionBanner->setAccessibleName(_liveCaptionFullText + QLatin1Char(' ') + _liveCaptionSecondaryText);
			} else {
				_liveCaptionBanner->setText(fm.elidedText(_liveCaptionFullText, Qt::ElideLeft, maxTextW));
				_liveCaptionBanner->setAccessibleName(_liveCaptionFullText);
			}
			_liveCaptionBanner->show();
			_liveCaptionBanner->raise();
		} else {
			_liveCaptionBanner->hide();
		}
	}
	if (_videoPagingControls) {
		if (floatingPager) {
			_videoPagingControls->setOverlayActive(pagingOnStage);
			_videoPagingControls->syncOverlayGeometry();
		} else {
			_videoPagingControls->setGeometry(contentsRect().x(), stageTop + contentHeight - pagerHeight,
				_stageContainer->width(), pagerHeight);
			_videoPagingControls->setVisible(pagingOnStage);
		}
	}
	if (_topBar) {
		_topBar->setVideoPageState(
			floatingPager && pagingOnStage,
			_acceptedVideoPlan.page,
			std::max<uint32_t>(1u, _acceptedVideoPlan.page_count));
	}
	positionStageOverlays();
	if (stageRectChanged && isVisible()) {
		updateVideoLayout();
	}
}

void MeetingRoomWindow::scheduleViewportIntent(bool immediate) {
	if (_presentationRetired || !_viewportIntentTimer) return;
	if (immediate) {
		_viewportIntentTimer->stop();
		submitViewportIntent();
	} else {
		_viewportIntentTimer->start(200);
	}
}

void MeetingRoomWindow::submitViewportIntent() {
	if (_presentationRetired) return;
	if (_topBar) _topBar->setLayoutSelection(_viewMode, _speakerLayout);
	syncFloatingListWindowVisibility();
	if (!_coordinator || !_stageContainer || _closeRequested) {
		_peekVideoPagerOnNextPlan = false;
		return;
	}
	livekit::ViewportIntent intent;
	if (_cameraSessionManager) {
		intent.resolution_match = _cameraSessionManager->mediaPreferences().receiveResolutionMatch;
	}
	switch (_viewMode) {
	case VideoViewMode::Auto: intent.mode = livekit::VideoLayoutMode::Auto; break;
	case VideoViewMode::Grid: intent.mode = livekit::VideoLayoutMode::Grid; break;
	case VideoViewMode::Pip: intent.mode = livekit::VideoLayoutMode::PictureInPicture; break;
	case VideoViewMode::Speaker: intent.mode = livekit::VideoLayoutMode::Speaker; break;
	}
	intent.page = _videoPage;
	intent.page_size = _videoPageSize;
	intent.speaker_layout = _speakerLayout;
	intent.speaking_only = _speakingOnly;
	intent.local_participant_present = _localTile != nullptr;
	intent.local_screen_share_present = _localScreenTile != nullptr;
	intent.pinned = _pinnedTrackKey;
	intent.pinned_local = _pinnedLocalTarget;
	intent.stage_content = _whiteboardVisible
		? livekit::StageContent::Whiteboard
		: livekit::StageContent::Video;
	intent.stage_rect = {0, 0, _stageContainer->width(),
		std::max(0, height() - _stageContainer->y() - _bottomBar->height())};
	intent.paging_bar_height =
		(_videoPagingControls && _videoPagingControls->isFloatingOverlay()) ? 0 : kVideoPagerHeight;
	intent.device_pixel_ratio = devicePixelRatioF();
    intent.remote_video_enabled = _receiveRemoteVideo;
	intent.window_visible = _logicalWindowVisible;
	intent.minimized = isMinimized();
    if (_detachedShareIntent && _sharedWindow) {
        auto share = _sharedWindow->viewport();
        share.surface_id = _detachedShareIntent->surface_id;
        share.track = _detachedShareIntent->track;
        share.local = _detachedShareIntent->local;
        intent.detached_share = std::move(share);
    }
    const bool shareSessionActive = _sharePresentationController && _sharePresentationController->isFloatingModeActive();
    const bool shareFloatingVideo = _sharePresentationController && _sharePresentationController->shouldShowFloatingVideo();
    const bool useFloatingStrip = shareSessionActive
        ? shareFloatingVideo
        : (_speakerLayout == livekit::SpeakerLayout::Floating);
    if (useFloatingStrip) {
        if (_floatingSurfaceId == 0) ++_floatingSurfaceId;
        livekit::FloatingStripViewport strip = _floatingListWindow
            ? _floatingListWindow->viewport()
            : livekit::FloatingStripViewport{};
        strip.surface_id = _floatingSurfaceId;
        if (shareFloatingVideo) {
            strip.share_override = true;
            strip.single_speaker_only = _sharePresentationController->isSingleSpeakerFloatingMode();
            strip.exclude_local_screen_share = _sharePresentationController->shouldHideFloatingVideoFromShare();
        }
        intent.floating_strip = std::move(strip);
    }
	if (_lastViewportIntent &&
		SameViewportIntentContent(*_lastViewportIntent, intent)) {
		const bool shouldPeek = std::exchange(_peekVideoPagerOnNextPlan, false);
		if (shouldPeek && _acceptedVideoPlan.page_count > 1) {
			peekActiveVideoPager();
		}
		return;
	}
	intent.view_revision = ++_viewportRevision;
	if (intent.view_revision == 0) intent.view_revision = ++_viewportRevision;
	_lastViewportIntent = intent;
	_coordinator->submitViewportIntent(std::move(intent));
}

void MeetingRoomWindow::setWhiteboardVisible(bool visible) {
	if (visible && !_whiteboardPanel) {
		_whiteboardPanel = new WhiteboardPanel(_stageContainer);
		connect(_whiteboardPanel, &WhiteboardPanel::closeRequested, this, [this] {
			setWhiteboardVisible(false);
		});
		connect(_whiteboardPanel->canvas(), &WhiteboardCanvas::documentChanged, this, [this] {
			_bottomBar->setWhiteboardHasContent(_whiteboardPanel->document().hasContent());
		});
		if (_coordinator) {
			connect(_whiteboardPanel, &WhiteboardPanel::commandProposed,
				_coordinator.get(), &OpenMeeting::MeetingCoordinator::submitWhiteboardCommand);
			connect(_whiteboardPanel, &WhiteboardPanel::imageProposed,
				_coordinator.get(), &OpenMeeting::MeetingCoordinator::submitWhiteboardImage);
			connect(_whiteboardPanel, &WhiteboardPanel::lockRequested,
				_coordinator.get(), &OpenMeeting::MeetingCoordinator::setWhiteboardLocked);
			connect(_whiteboardPanel, &WhiteboardPanel::writersOpenRequested,
				_coordinator.get(), &OpenMeeting::MeetingCoordinator::setWhiteboardWritersOpen);
			connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::whiteboardProjectionChanged,
				_whiteboardPanel, &WhiteboardPanel::applyProjection);
			connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::whiteboardCommandRejected,
				_whiteboardPanel->canvas(), [canvas = _whiteboardPanel->canvas()](const QString &id) {
					canvas->rejectCommand(id.toStdString());
				});
			if (_coordinator->state() == OpenMeeting::MeetingState::InMeeting ||
				_coordinator->state() == OpenMeeting::MeetingState::Reconnecting) {
				_whiteboardPanel->enableCollaboration();
				_coordinator->activateWhiteboard();
			}
		}
	}
	_whiteboardVisible = visible;
	updateStageGeometry();
	if (!visible && _whiteboardPanel) _whiteboardPanel->hide();
	scheduleViewportIntent(true);
	updateVideoLayout();
	if (visible) _whiteboardPanel->canvas()->setFocus(Qt::OtherFocusReason);
	else tryActivateGpuBackend();
}

void MeetingRoomWindow::showVideoTileMenu(const QString& renderKey, const QPoint& globalAnchor) {
    if (!_coordinator || _coordinator->state() != OpenMeeting::MeetingState::InMeeting || _closeRequested) return;
    VideoTileWidget* tile = nullptr;
    bool local = false, screenShare = false;
    if (_localTile && _localTile->renderKey() == renderKey) { tile = _localTile; local = true; }
    if (_localScreenTile && _localScreenTile->renderKey() == renderKey) {
        tile = _localScreenTile.get(); local = true; screenShare = true;
    }
    const auto key = local ? std::optional<livekit::TrackKey>{} : trackKeyForRenderKey(renderKey);
    if (key) {
        tile = remoteVideoTile(*key);
        const auto* seat = _acceptedVideoPlan.FindMediaSeat(*key);
        screenShare = seat && seat->source == livekit::TrackSource::ScreenShareVideo;
    }
    if (!tile) return;
    QPointer<VideoTileWidget> guarded(tile);
    const auto currentParticipant = [this, local, key]() -> std::optional<OpenMeeting::ParticipantInfo> {
        if (!_coordinator) return std::nullopt;
        for (const auto& person : _coordinator->participants()) {
            if ((local && person.isLocal) || (!local && key && person.participantKey == key->participant)) return person;
        }
        return std::nullopt;
    };
    const auto current = [this, guarded, renderKey, key, local] {
        return guarded && _coordinator && !_closeRequested &&
            _coordinator->state() == OpenMeeting::MeetingState::InMeeting &&
            (local || trackKeyForRenderKey(renderKey) == key);
    };
    const auto target = currentParticipant();
    const auto canManage = [this, local, targetIdentity = target ? target->identity : QString()] {
        return local || (_coordinator && !targetIdentity.isEmpty() &&
            _coordinator->canModerateParticipant(targetIdentity));
    };
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("videoTileActions"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    AppTheme::styleMenu(*menu, AppTheme::Tone::Dark);
    const auto add = [this, menu, current](const QString& text, const char* id, auto action) {
        auto* entry = menu->addAction(text); entry->setObjectName(QString::fromLatin1(id));
        connect(entry, &QAction::triggered, this, [current, action] { if (current()) action(); });
    };
    if (target && canManage()) {
        const bool muted = local ? _pendingAudioMuted.value_or(_config.audioMuted) : target->isAudioMuted;
        const bool allowMic = target->permissions.AllowsTrackSource(livekit::TrackSource::Microphone);
        if (!muted || allowMic) {
            add(muted ? (local ? tr("Unmute") : tr("Request unmute")) : tr("Mute"), "tileMicrophone",
                [this, local, muted, currentParticipant, canManage] {
                    const auto now = currentParticipant();
                    if (!now || !canManage() ||
                        (muted && !now->permissions.AllowsTrackSource(livekit::TrackSource::Microphone))) return;
                    if (local) requestLocalMicrophone(!muted);
                    else _coordinator->requestParticipantMicrophone(now->identity, muted);
                });
        }
        const bool enabled = local ? cameraControlActive() : target->isVideoEnabled;
        const bool allowCam = target->permissions.AllowsTrackSource(livekit::TrackSource::Camera);
        if (!screenShare && (enabled || allowCam)) {
            add(enabled ? tr("Stop video") : (local ? tr("Start video") : tr("Request video")), "tileCamera",
                [this, local, enabled, currentParticipant, canManage] {
                    const auto now = currentParticipant();
                    if (!now || !canManage() ||
                        (!enabled && !now->permissions.AllowsTrackSource(livekit::TrackSource::Camera))) return;
                    if (local) {
                        if (cameraControlActive() == enabled) requestLocalCamera(!enabled);
                    }
                    else _coordinator->requestParticipantCamera(now->identity, !enabled);
                });
        }
    }
    if (!local && key && target && screenShare && _remoteControlUi) {
        const auto identity = target->identity;
        const auto sid = QString::fromStdString(key->publication_sid);
        if (_remoteControlUi->controlsTarget(identity, sid)) {
            add(tr("End remote control"), "tileRemoteControl", [this, identity, sid] {
                if (_remoteControlUi && _remoteControlUi->controlsTarget(identity, sid)) _remoteControlUi->stop();
            });
        } else if (target->permissions.can_publish_data && _remoteControlUi->canRequestTarget(identity, sid)) {
            add(tr("Remote control"), "tileRemoteControl", [this, identity, sid, currentParticipant] {
                const auto now = currentParticipant();
                if (now && now->permissions.can_publish_data && _remoteControlUi) _remoteControlUi->requestTarget(identity, sid);
            });
        } else if (const auto hint = _remoteControlUi->capabilityHint(); !hint.isEmpty()) {
            auto* unavailable = menu->addAction(tr("Remote control"));
            unavailable->setObjectName(QStringLiteral("tileRemoteControlUnavailable"));
            unavailable->setEnabled(false);
            unavailable->setToolTip(hint);
            menu->setToolTipsVisible(true);
        }
    }
    if (local && screenShare && _remoteControlUi) {
        if (const auto hint = _remoteControlUi->capabilityHint(true); !hint.isEmpty()) {
            auto* unavailable = menu->addAction(hint);
            unavailable->setObjectName(QStringLiteral("tileRemoteControlHostUnavailable"));
            unavailable->setEnabled(false);
        }
    }
    const bool supported = !_videoCanvas ||
        _videoCanvas->renderDiagnostics().requested_backend != livekit::render::RenderBackend::OpenGL;
    const auto mayReceive = [this] {
        for (const auto& person : _coordinator->participants())
            if (person.isLocal) return person.permissions.can_subscribe;
        return true;
    };
    const bool permittedShare = local || (mayReceive() && key && remoteVideoSubscriptionError(*key) ==
        livekit::TrackPublication::SubscriptionError::None);
	if (screenShare && permittedShare && !local && key && (!_remoteControlUi || !_remoteControlUi->active())) {
		add(QCoreApplication::translate("MeetingUI", "Draw on shared screen"), "tileDrawAnnotation", [this, key, guarded] {
			_remoteAnnotationTarget = key;
			_remoteAnnotationPoints.clear();
			if (guarded) guarded->installEventFilter(this);
			if (_videoCanvas) _videoCanvas->installEventFilter(this);
		});
		add(QCoreApplication::translate("MeetingUI", "Undo my annotation"), "tileUndoAnnotation", [this, key] {
			publishRemoteAnnotation(*key, QStringLiteral("undo"));
		});
		add(QCoreApplication::translate("MeetingUI", "Clear my annotations"), "tileClearAnnotation", [this, key] {
			publishRemoteAnnotation(*key, QStringLiteral("clear"));
		});
	}
    if (screenShare && supported && permittedShare && !_sharedReturnPending &&
        (!_remoteControlUi || !_remoteControlUi->active())) {
        add(tr("Open in separate window"), "tilePopout", [this, key, local, mayReceive] {
            if (local || (mayReceive() && key && remoteVideoSubscriptionError(*key) ==
                livekit::TrackPublication::SubscriptionError::None)) detachSharedScreen(key, local);
        });
    }
    if (!menu->isEmpty()) menu->addSeparator();
    menu->addSection(tr("For my layout"));
    const bool pinned = _pinnedRenderKey == renderKey;
    add(pinned ? tr("Unlock this view") : tr("Lock this view"), "tilePin", [this, renderKey, pinned] {
        setPinnedTile(renderKey, !pinned);
    });
    if (_receiveRemoteVideo || mayReceive()) add(_receiveRemoteVideo ? tr("Stop receiving all other video") : tr("Resume receiving other video"),
        "tileReceiveVideo", [this, mayReceive] {
            if (!_receiveRemoteVideo && !mayReceive()) return;
            _receiveRemoteVideo = !_receiveRemoteVideo;
            scheduleViewportIntent(true);
        });
    // Rebuild on the next open if authority/lifetime changes while the menu is
    // visible. Each callback also revalidates the exact target and authority.
    connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::hostRoleChanged, menu, &QMenu::close);
    connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::participantPermissionsChanged, menu, &QMenu::close);
    connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::participantLeft, menu, &QMenu::close);
    connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::remoteVideoTrackUnavailable, menu, &QMenu::close);
    const QPoint popupPos = !globalAnchor.isNull()
        ? globalAnchor
        : (tile->isVisible()
            ? tile->mapToGlobal(tile->pinButtonRect().bottomLeft())
            : (_stageContainer
                ? _stageContainer->mapToGlobal(tile->geometry().topLeft() + tile->pinButtonRect().bottomLeft())
                : QCursor::pos()));
    if (!prepareSharePopup(*menu, _screenShareActive && _sharePresentationController &&
        _sharePresentationController->shouldExcludeSelfWindows())) {
        menu->deleteLater();
        return;
    }
    menu->popup(popupPos);
}

void MeetingRoomWindow::detachSharedScreen(std::optional<livekit::TrackKey> key, bool local) {
    if (_presentationRetired || !_coordinator || _closeRequested ||
        _coordinator->state() != OpenMeeting::MeetingState::InMeeting ||
        (_remoteControlUi && _remoteControlUi->active()) ||
        (local ? (!_localScreenTile || key.has_value()) : !key.has_value())) return;
    if (_sharedReturnPending) return;
    if (_detachedShareIntent && _detachedShareIntent->local == local && _detachedShareIntent->track == key) {
        if (_sharedWindow) _sharedWindow->locate();
        return;
    }
    QString name = tr("You");
    if (key) {
        const auto* seat = _acceptedVideoPlan.FindMediaSeat(*key);
        if (!seat || seat->source != livekit::TrackSource::ScreenShareVideo) return;
        const auto identity = QString::fromStdString(key->participant.identity);
        const auto found = _remoteParticipantNames.find(identity);
        name = found != _remoteParticipantNames.end() ? found->second : identity;
    }
    // DX11 uses an independent canvas/device. Never switch the meeting to CPU
    // merely because a second surface is requested. ANGLE multi-owner support
    // is a separate backend capability; do not silently degrade it here.
    const auto backend = _videoCanvas ? _videoCanvas->renderDiagnostics().requested_backend
        : livekit::render::RenderBackend::QtCpu;
#if defined(Q_OS_WIN)
    if (backend == livekit::render::RenderBackend::OpenGL) return;
#endif
    if (!_sharedWindow) {
        const bool gpu = _videoCanvas &&
#if defined(Q_OS_WIN)
            backend == livekit::render::RenderBackend::Dx11 &&
#else
            (backend == livekit::render::RenderBackend::OpenGL ||
             backend == livekit::render::RenderBackend::Dx11) &&
#endif
            (!_gpuBackendActivationAttempted || _videoCanvas->rendererReady() || _videoCanvas->rendererPending());
        _sharedWindow = std::make_unique<SharedScreenWindow>(gpu);
        _sharedWindow->setAttribute(Qt::WA_DontShowOnScreen, testAttribute(Qt::WA_DontShowOnScreen));
        connect(_sharedWindow.get(), &SharedScreenWindow::returnRequested,
            this, &MeetingRoomWindow::returnSharedScreen, Qt::QueuedConnection);
        connect(_sharedWindow.get(), &SharedScreenWindow::viewportChanged,
            this, [this] {
                updateLocalScreenPreviewDemand();
                scheduleViewportIntent();
            });
        connect(_sharedWindow.get(), &SharedScreenWindow::rendererUnavailable,
            this, &MeetingRoomWindow::fallBackToQtCpuBackend, Qt::QueuedConnection);
        connect(_sharedWindow.get(), &SharedScreenWindow::shareQualityRequested, this, [this] {
            if (_detachedShareIntent && _detachedShareIntent->local && _screenQualityButton)
                _screenQualityButton->click();
        });
        connect(_sharedWindow.get(), &SharedScreenWindow::annotationRequested, this, [this] {
            if (_detachedShareIntent && _detachedShareIntent->local && _annotationButton)
                _annotationButton->click();
        });
        const auto* targetScreen = screen();
        if (targetScreen && !_sharedWindow->restoredGeometry()) {
            const auto area = targetScreen->availableGeometry();
            _sharedWindow->resize(std::min(960, area.width()), std::min(600, area.height()));
            _sharedWindow->move(area.center() - _sharedWindow->rect().center());
        }
    }
    livekit::DetachedShareViewport intent;
    intent.surface_id = ++_nextSharedSurfaceId;
    if (!intent.surface_id) intent.surface_id = ++_nextSharedSurfaceId;
    intent.track = std::move(key);
    intent.local = local;
    _detachedShareIntent = std::move(intent);
    _sharedWindow->setSharingName(name);
    _sharedWindow->setStatus(tr("Waiting for shared screen…"), true);
    syncScreenShareControls();
    _sharedWindow->show();
    _sharedWindow->raise();
    scheduleViewportIntent(true);
}

void MeetingRoomWindow::returnSharedScreen() {
    if (!_detachedShareIntent || _closeRequested) return;
    // The old accepted route remains active until the single replacement plan
    // has returned the publication to the main stage.
    const auto key = _detachedShareIntent->track;
    const bool local = _detachedShareIntent->local;
    _detachedShareIntent.reset();
    _sharedReturnPending = true;
    syncScreenShareControls();
    if (key) {
        _pinnedTrackKey = key;
        _pinnedLocalTarget.reset();
        _pinnedRenderKey = QStringLiteral("remote-screen/") + QString::fromStdString(key->publication_sid);
    }
    else if (local && _localScreenTile) {
        _pinnedTrackKey.reset();
        _pinnedLocalTarget = livekit::LocalVideoTarget::ScreenShare;
        _pinnedRenderKey = _localScreenTile->renderKey();
    }
    if (isMinimized()) showNormal();
    else show();
    raise();
    activateWindow();
    if (_whiteboardVisible) setWhiteboardVisible(false);
    scheduleViewportIntent(true);
}

bool MeetingRoomWindow::isSharedScreenVisible() const {
    return _sharedWindow && _sharedWindow->viewing() &&
        (!_detachedShareIntent || _detachedShareIntent->surface_id == _acceptedVideoPlan.detached_surface_id) &&
        _acceptedVideoPlan.detached_surface_id &&
        _displayedSharedSurfaceId == _acceptedVideoPlan.detached_surface_id;
}

bool MeetingRoomWindow::isDetachedShareFrame(const QString& key) const {
    if (!isSharedScreenVisible()) return false;
    if (_acceptedVideoPlan.show_detached_local && _localScreenTile)
        return key == _localScreenTile->renderKey();
    return _acceptedVideoPlan.detached_share &&
        key.toStdString() == _acceptedVideoPlan.detached_share->key.publication_sid;
}

void MeetingRoomWindow::retireSharedScreenWindow() {
    _displayedSharedSurfaceId = 0;
    _sharedReturnPending = false;
    if (!_sharedWindow) return;
    auto retired = std::move(_sharedWindow);
    disconnect(retired.get(), nullptr, this, nullptr);
    retired->setAnnotationTile(nullptr);
    retired->clearFrame();
    if (retired->isVisible()) {
        retired->hide();
    }
    retired->shutdownRenderer();
    if (QCoreApplication::closingDown()) {
        retired.reset();
    } else {
        retired.release()->deleteLater();
    }
}

void MeetingRoomWindow::syncSharedScreenPlan() {
    if (!_sharedWindow) return;
    const auto& plan = _acceptedVideoPlan;
    if (!plan.detached_surface_id) {
        if (_sharedReturnPending) {
            retireSharedScreenWindow();
        } else {
            _sharedWindow->setAnnotationTile(nullptr);
            _displayedSharedSurfaceId = 0;
        }
        return;
    }
    if (_displayedSharedSurfaceId != plan.detached_surface_id) {
        _sharedWindow->clearFrame();
        _displayedSharedSurfaceId = plan.detached_surface_id;
    }
    _sharedWindow->setAnnotationTile(plan.detached_share ? remoteVideoTile(plan.detached_share->key) :
        (plan.detached_local ? _localScreenTile.get() : nullptr));
    if (!plan.detached_share && !plan.detached_local) {
        _sharedWindow->setStatus(tr("Screen sharing has ended."), true);
    } else if (plan.detached_share && std::find(plan.selected_video.begin(), plan.selected_video.end(),
                   plan.detached_share->key) == plan.selected_video.end()) {
        _sharedWindow->setStatus(tr("Waiting for shared screen…"), true);
    }
}

void MeetingRoomWindow::removeUserFromCanvases(const std::string& key) {
    if (_videoCanvas) _videoCanvas->removeUser(key);
    if (_floatingListWindow) _floatingListWindow->removeUser(key);
}

bool MeetingRoomWindow::isFloatingStripModeActive() const {
    if (_acceptedVideoPlan.coordinator_session == 0) {
        const bool shareSessionActive = _sharePresentationController &&
            _sharePresentationController->isFloatingModeActive();
        const bool shareFloatingVideo = _sharePresentationController &&
            _sharePresentationController->shouldShowFloatingVideo();
        return shareSessionActive
            ? shareFloatingVideo
            : (_viewMode == VideoViewMode::Speaker &&
               _speakerLayout == livekit::SpeakerLayout::Floating);
    }
    return _acceptedVideoPlan.floating_strip_active;
}

bool MeetingRoomWindow::isFloatingListVisible() const {
    return isFloatingStripModeActive() && _floatingListWindow && _floatingListWindow->viewing();
}

void MeetingRoomWindow::dockFloatingMemberList() {
    if (_presentationRetired || _closeRequested) return;
    _viewMode = VideoViewMode::Speaker;
    _speakerLayout = livekit::SpeakerLayout::Right;
    _videoPage = 0;
    saveVideoLayoutPreferences();
    syncFloatingListWindowVisibility();
    updateStageGeometry();
    scheduleViewportIntent(true);
    updateVideoLayout();
}

void MeetingRoomWindow::retireFloatingListWindow() {
    if (!_floatingListWindow) return;
    auto retired = std::move(_floatingListWindow);
    disconnect(retired.get(), nullptr, this, nullptr);
    retired->setShareSessionMode(false);
    retired->setExcludeFromCapture(false);
    if (retired->isVisible()) {
        retired->hide();
    }
    retired->shutdownRenderer();
    _lastFloatingCollapsed = false;
    _lastFloatingMinimized = false;
    retired.release()->deleteLater();
}

void MeetingRoomWindow::syncFloatingListWindowVisibility() {
    if (_presentationRetired) return;
    const bool hostAlive = !_closeRequested && !_closingForSessionInvalidation &&
        (!isHidden() || isMinimized());
    const bool explicitFloating = _viewMode == VideoViewMode::Speaker &&
        _speakerLayout == livekit::SpeakerLayout::Floating;
    const bool shareSessionActive = _sharePresentationController &&
        _sharePresentationController->isFloatingModeActive();
    const bool shareFloatingVideo = _sharePresentationController &&
        _sharePresentationController->shouldShowFloatingVideo();
    const bool normalFloatingAllowed = _speakerLayout == livekit::SpeakerLayout::Floating &&
        (explicitFloating || _acceptedVideoPlan.floating_strip_active);
    const bool shouldShow = hostAlive &&
        (shareSessionActive ? shareFloatingVideo : normalFloatingAllowed);

    if (!shouldShow) {
        retireFloatingListWindow();
        return;
    }

    if (!_floatingListWindow) {
        const auto backend = _videoCanvas
            ? _videoCanvas->renderDiagnostics().requested_backend
            : livekit::render::RenderBackend::QtCpu;
        bool gpu = false;
#if defined(Q_OS_WIN)
        if (backend == livekit::render::RenderBackend::OpenGL) {
            // Windows EGL/ANGLE serializes a single context owner process-wide.
            // Switch cleanly to QtCpu so all surfaces share one mutually-exclusive backend.
            fallBackToQtCpuBackend();
        } else if (backend == livekit::render::RenderBackend::Dx11) {
            gpu = _videoCanvas &&
                (!_gpuBackendActivationAttempted || _videoCanvas->rendererReady() || _videoCanvas->rendererPending());
        }
#else
        if (backend == livekit::render::RenderBackend::OpenGL ||
            backend == livekit::render::RenderBackend::Dx11) {
            gpu = _videoCanvas &&
                (!_gpuBackendActivationAttempted || _videoCanvas->rendererReady() || _videoCanvas->rendererPending());
        }
#endif
        _floatingListWindow = std::make_unique<FloatingMemberListWindow>(gpu, _persistVideoLayoutPreferences);
        _floatingListWindow->setAttribute(Qt::WA_DontShowOnScreen, testAttribute(Qt::WA_DontShowOnScreen));
        if (++_floatingSurfaceId == 0) ++_floatingSurfaceId;

        connect(_floatingListWindow.get(), &FloatingMemberListWindow::dockRequested,
            this, &MeetingRoomWindow::dockFloatingMemberList, Qt::QueuedConnection);
        connect(_floatingListWindow.get(), &FloatingMemberListWindow::hideRequested,
            this, [this] {
                if (_sharePresentationController) {
                    _sharePresentationController->setFloatingVideoHiddenForSession(true);
                }
            }, Qt::QueuedConnection);
        connect(_floatingListWindow.get(), &FloatingMemberListWindow::displayModeChanged,
            this, [this](FloatingMemberListWindow::DisplayMode mode) {
                if (!_sharePresentationController) return;
                _sharePresentationController->setFloatingVideoModeForSession(
                    mode == FloatingMemberListWindow::DisplayMode::SingleSpeaker
                        ? OpenMeeting::ScreenShareFloatingVideoMode::ActiveSpeaker
                        : OpenMeeting::ScreenShareFloatingVideoMode::ThumbnailStrip);
            });
        connect(_floatingListWindow.get(), &FloatingMemberListWindow::rendererUnavailable,
            this, &MeetingRoomWindow::fallBackToQtCpuBackend, Qt::QueuedConnection);
        connect(_floatingListWindow.get(), &FloatingMemberListWindow::pageRequested,
            this, [this](uint32_t page) {
                if (page >= _acceptedVideoPlan.page_count) return;
                _videoPage = page;
                scheduleViewportIntent(true);
            });
        connect(_floatingListWindow.get(), &FloatingMemberListWindow::tileDoubleClicked,
            this, &MeetingRoomWindow::togglePinForRenderKey);
        connect(_floatingListWindow.get(), &FloatingMemberListWindow::tileMenuRequested,
            this, [this](const QString& renderKey, const QPoint& globalPos) {
                showVideoTileMenu(renderKey, globalPos);
            });
        connect(_floatingListWindow.get(), &FloatingMemberListWindow::viewportChanged,
            this, [this] {
                if (!_floatingListWindow) return;
                const bool collapsed = _floatingListWindow->isCollapsed();
                const bool minimized = _floatingListWindow->isMinimized();
                const bool stateChanged = (collapsed != _lastFloatingCollapsed) ||
                    (minimized != _lastFloatingMinimized);
                _lastFloatingCollapsed = collapsed;
                _lastFloatingMinimized = minimized;
                updateLocalScreenPreviewDemand();
                scheduleViewportIntent(stateChanged);
            });

        _floatingListWindow->placeBeside(this);
        _lastFloatingCollapsed = _floatingListWindow->isCollapsed();
        _lastFloatingMinimized = _floatingListWindow->isMinimized();
    }

    _floatingListWindow->setShareSessionMode(shareSessionActive);
    _floatingListWindow->setDisplayMode(
        (_sharePresentationController && _sharePresentationController->isSingleSpeakerFloatingMode())
            ? FloatingMemberListWindow::DisplayMode::SingleSpeaker
            : FloatingMemberListWindow::DisplayMode::ThumbnailStrip);
    _floatingListWindow->setExcludeFromCapture(
        (_screenShareActive || shareSessionActive) &&
        _sharePresentationController &&
        _sharePresentationController->shouldExcludeSelfWindows());

    if (!_floatingListWindow->isVisible()) {
        _floatingListWindow->setPage(_acceptedVideoPlan.page,
            std::max<uint32_t>(1, _acceptedVideoPlan.page_count));
        _floatingListWindow->show();
        _floatingListWindow->raise();
    }
}

void MeetingRoomWindow::updateFloatingListLayout(VideoTileWidget* pinnedTile) {
    const bool floatingMode = isFloatingStripModeActive();
    if (!floatingMode || !_floatingListWindow) {
        if (!_floatingStripRenderKeys.empty()) {
            _floatingStripRenderKeys.clear();
            if (_localTile) _localTile->setExternalCpuSurfaceState(false, false, false, {});
            if (_localScreenTile) _localScreenTile->setExternalCpuSurfaceState(false, false, false, {});
            for (auto& [_, tile] : _remoteTiles) {
                if (tile) tile->setExternalCpuSurfaceState(false, false, false, {});
            }
            for (auto& [_, tile] : _remoteScreenTiles) {
                if (tile) tile->setExternalCpuSurfaceState(false, false, false, {});
            }
        }
        if (_floatingListWindow) _floatingListWindow->clearFrames();
        return;
    }

    _floatingListWindow->setPage(_acceptedVideoPlan.page,
        std::max<uint32_t>(1, _acceptedVideoPlan.page_count));

    const bool awaitingPlan = _acceptedVideoPlan.coordinator_session == 0;
    const bool stripViewing = _floatingListWindow->viewing();
    const bool stripGpu = _floatingListWindow->usesGpu() &&
        _usingGpuBackend.load(std::memory_order_acquire);

    struct StripItem {
        VideoTileWidget* tile = nullptr;
        QRect rect;
    };
    std::vector<StripItem> items;
    if (!awaitingPlan && stripViewing) {
        const auto toQRect = [](const livekit::LogicalViewport& vp) {
            return QRect(vp.x, vp.y, std::max(0, vp.width), std::max(0, vp.height));
        };
        if (_localTile && _acceptedVideoPlan.show_local_participant &&
            _acceptedVideoPlan.local_participant_in_floating_strip &&
            _acceptedVideoPlan.local_participant_rect) {
            items.push_back({_localTile, toQRect(*_acceptedVideoPlan.local_participant_rect)});
        }
        for (const auto& seat : _acceptedVideoPlan.visible_seats) {
            if (seat.role == livekit::VideoSeatRole::Main) continue;
            if (auto* tile = remoteVideoTile(seat.key)) {
                items.push_back({tile, toQRect(seat.rect)});
            }
        }
        if (_localScreenTile && _acceptedVideoPlan.show_local_screen_share &&
            _acceptedVideoPlan.local_screen_share_in_floating_strip &&
            _acceptedVideoPlan.local_screen_share_rect) {
            items.push_back({_localScreenTile.get(), toQRect(*_acceptedVideoPlan.local_screen_share_rect)});
        }
    }

    const auto stripViewport = _floatingListWindow->viewport();
    const int stripPagerH = _acceptedVideoPlan.page_count > 1
        ? std::clamp(stripViewport.paging_bar_height, 0, std::max(0, stripViewport.rect.height))
        : 0;
    const QRect stripStageRect(0, 0, std::max(0, stripViewport.rect.width),
        std::max(0, stripViewport.rect.height - stripPagerH));

    std::set<QString> nextKeys;
    std::vector<FloatingMemberSlot> memberSlots;
    memberSlots.reserve(items.size());
    for (const auto& item : items) {
        auto* tile = item.tile;
        if (!tile || item.rect.isEmpty()) continue;
        const QRect clipped = item.rect.intersected(stripStageRect);
        if (clipped.isEmpty()) continue;
        nextKeys.insert(tile->renderKey());
        if (_videoCanvas) _videoCanvas->removeUser(tile->renderKey().toStdString());
        tile->setPinned(tile == pinnedTile);
        tile->setPipMode(true);
        tile->resize(item.rect.size());
        tile->setLayoutClip(clipped.translated(-item.rect.topLeft()));
        tile->setHardwareCanvasMode(stripGpu);
        tile->setExternalCpuSurfaceState(
            !stripGpu, stripViewing, _floatingListWindow->isMinimized(), item.rect.size());
        if (tile->isVisible()) tile->hide();

        QPointer<VideoTileWidget> guarded(tile);
        FloatingMemberSlot slot;
        slot.renderKey = tile->renderKey();
        slot.rect = item.rect;
        slot.isSpeaking = tile->isSpeaking();
        slot.audioLevel = tile->audioLevel();
        slot.hasVideo = tile->isVideoActive() && !tile->isVideoStreamPaused();
        slot.pinRect = tile->pinButtonRect();
        slot.decorationPainter = [guarded](const QSize& pixels, bool hasFrame, bool hovered) {
            return guarded ? guarded->hardwareDecoration(pixels, hasFrame, hovered) : QImage();
        };
        slot.toolTipProvider = [guarded] {
            return guarded ? guarded->toolTip() : QString();
        };
        slot.cpuPainter = [guarded](QPainter& painter, const QRect& targetRect, bool hovered) {
            if (guarded) guarded->paintOnExternalSurface(painter, targetRect, hovered);
        };
        memberSlots.push_back(std::move(slot));
    }

    const auto resetIfRemoved = [&](VideoTileWidget* tile) {
        if (tile && !nextKeys.count(tile->renderKey())) {
            tile->setExternalCpuSurfaceState(false, false, false, {});
        }
    };
    resetIfRemoved(_localTile);
    resetIfRemoved(_localScreenTile.get());
    for (auto& [_, tile] : _remoteTiles) resetIfRemoved(tile.get());
    for (auto& [_, tile] : _remoteScreenTiles) resetIfRemoved(tile.get());
    _floatingStripRenderKeys = std::move(nextKeys);

    int totalListCandidates = static_cast<int>(_remoteParticipantNames.size()) +
        static_cast<int>(_remoteScreenTiles.size()) +
        (_localTile ? 1 : 0) + (_localScreenTile ? 1 : 0);
    if (isVideoStageVisible() && focusedVideoTile() != nullptr && totalListCandidates > 0) {
        --totalListCandidates;
    }
    _floatingListWindow->setMemberCount(
        _speakingOnly
            ? static_cast<int>(memberSlots.size())
            : std::max<int>(static_cast<int>(memberSlots.size()), totalListCandidates));

    const QString emptyHint = memberSlots.empty()
        ? (_speakingOnly
            ? tr("No speaking members right now")
            : tr("No other video participants"))
        : QString();
    _floatingListWindow->setSlots(std::move(memberSlots), emptyHint);
}

bool MeetingRoomWindow::isVideoStageVisible() const {
	return _logicalWindowVisible && !isMinimized() && !_whiteboardVisible &&
		_stageContainer && _stageContainer->width() > 0 &&
		_stageContainer->height() > 0;
}

bool MeetingRoomWindow::localScreenPreviewVisible() const {
    return _localScreenTile &&
        ((isVideoStageVisible() && (_acceptedVideoPlan.coordinator_session == 0 ||
          (_acceptedVideoPlan.show_local_screen_share &&
           !_acceptedVideoPlan.local_screen_share_in_floating_strip))) ||
         (isFloatingListVisible() && _acceptedVideoPlan.show_local_screen_share &&
          _acceptedVideoPlan.local_screen_share_in_floating_strip) ||
         (isSharedScreenVisible() && _acceptedVideoPlan.show_detached_local));
}

void MeetingRoomWindow::updateLocalScreenPreviewDemand() {
    if (_localScreenPreview) {
        if (!localScreenPreviewVisible()) {
            _localScreenPreview->DiscardLatest("screen", _localScreenPreview->generation());
        } else {
            scheduleRemoteRenderPull();
        }
    }
}

void MeetingRoomWindow::updateVideoLayout() {
    if (_presentationRetired) return;
    syncFloatingListWindowVisibility();
    updateLocalScreenPreviewDemand();
	const bool stageVisible = isVideoStageVisible();
	const bool awaitingPlan = _acceptedVideoPlan.coordinator_session == 0;
	const bool floatingMode = isFloatingStripModeActive();
	const bool floatingVisible = isFloatingListVisible();
	const bool showLocalOnStage = stageVisible && (awaitingPlan
		|| (_acceptedVideoPlan.show_local_participant &&
		    (!floatingMode || !_acceptedVideoPlan.local_participant_in_floating_strip)));
	const bool showLocalInStrip = floatingMode && floatingVisible && !awaitingPlan &&
		_acceptedVideoPlan.show_local_participant &&
		_acceptedVideoPlan.local_participant_in_floating_strip;
	const bool showLocalScreenOnStage = stageVisible && ((awaitingPlan && (!floatingMode || !showLocalOnStage))
		|| (!awaitingPlan && _acceptedVideoPlan.show_local_screen_share &&
		    (!floatingMode || !_acceptedVideoPlan.local_screen_share_in_floating_strip)));
    if (_remoteRenderSession && _localVideoSource) {
        if (_config.videoEnabled && (showLocalOnStage || showLocalInStrip)) {
            _remoteRenderSession->AttachLocalSource(_localVideoSource);
        } else {
            _remoteRenderSession->DetachLocalSource();
            removeUserFromCanvases("local");
            if (_localTile) _localTile->setFrame({});
        }
    }

	VideoTileWidget *pinnedTile = nullptr;
	if (_acceptedVideoPlan.pinned_local == livekit::LocalVideoTarget::Camera) {
		pinnedTile = _localTile;
	} else if (_acceptedVideoPlan.pinned_local == livekit::LocalVideoTarget::ScreenShare) {
		pinnedTile = _localScreenTile.get();
	} else if (_acceptedVideoPlan.pinned) {
		pinnedTile = remoteVideoTile(*_acceptedVideoPlan.pinned);
	}
	updateFloatingListLayout(pinnedTile);

	const int stageW = _stageContainer->width();
	const int stageH = _stageContainer->height();
	if (stageW <= 0 || stageH <= 0) return;

	std::vector<VideoTileWidget*> allTiles;
	if (_localTile && showLocalOnStage) {
		allTiles.push_back(_localTile);
	} else if (_localTile) {
		_localTile->hide();
		if (_videoCanvas) _videoCanvas->removeUser(_localTile->renderKey().toStdString());
	}
	const bool gallery = !floatingMode && (_acceptedVideoPlan.mode == livekit::VideoLayoutMode::Grid ||
		_acceptedVideoPlan.mode == livekit::VideoLayoutMode::Auto);
	if (_localScreenTile && showLocalScreenOnStage && gallery) {
		allTiles.push_back(_localScreenTile.get());
	} else if (_localScreenTile && !showLocalScreenOnStage) {
		_localScreenTile->hide();
		if (_videoCanvas) _videoCanvas->removeUser(_localScreenTile->renderKey().toStdString());
	}
	for (const auto &seat : _acceptedVideoPlan.visible_seats) {
		if (floatingMode && seat.role != livekit::VideoSeatRole::Main) continue;
		if (auto *tile = remoteVideoTile(seat.key);
			tile && std::find(allTiles.begin(), allTiles.end(), tile) == allTiles.end()) {
			allTiles.push_back(tile);
		}
	}
	if (_localScreenTile && showLocalScreenOnStage && !gallery) allTiles.push_back(_localScreenTile.get());
	for (auto &[_, tile] : _remoteTiles) {
		if (tile && std::find(allTiles.begin(), allTiles.end(), tile.get()) == allTiles.end()) {
			tile->hide();
			if (_videoCanvas) _videoCanvas->removeUser(tile->renderKey().toStdString());
		}
	}
	for (auto &[_, tile] : _remoteScreenTiles) {
		if (tile && std::find(allTiles.begin(), allTiles.end(), tile.get()) == allTiles.end()) {
			tile->hide();
			if (_videoCanvas) _videoCanvas->removeUser(tile->renderKey().toStdString());
		}
	}
	if (!isVideoStageVisible()) {
		for (auto *tile : allTiles) if (tile) tile->hide();
		for (auto &[_, tile] : _remoteTiles) if (tile) tile->hide();
		for (auto &[_, tile] : _remoteScreenTiles) if (tile) tile->hide();
		if (_localTile) _localTile->hide();
		if (_localScreenTile) _localScreenTile->hide();
		if (_videoCanvas) _videoCanvas->hide();
		if (_inviteHintBanner) _inviteHintBanner->hide();
		if (_videoPagingControls) _videoPagingControls->setOverlayActive(false);
		if (_whiteboardVisible && _whiteboardPanel) {
			_whiteboardPanel->setGeometry(_stageContainer->rect());
			_whiteboardPanel->show();
			_whiteboardPanel->raise();
		}
		if (_recoveryBanner && _recoveryBanner->isVisible()) {
			const auto size = bannerSize(*_recoveryBanner, stageW, 420);
			_recoveryBanner->setGeometry((stageW - size.width()) / 2, 16, size.width(), size.height());
			_recoveryBanner->raise();
		}
		return;
	}
	if (_whiteboardPanel) _whiteboardPanel->hide();
	const bool usingGpuCanvas = !_whiteboardVisible &&
		_usingGpuBackend.load(std::memory_order_acquire) && _videoCanvas != nullptr;
	for (auto *tile : allTiles) {
		tile->setPinned(tile == pinnedTile);
		tile->setHardwareCanvasMode(usingGpuCanvas);
	}

	const int N = static_cast<int>(allTiles.size());
	if (N == 0) {
		if (_remoteRenderSession) _remoteRenderSession->ClearTargetSizeHints();
		syncVideoCanvasLayout({});
		return;
	}

	const bool hasRemote = !_remoteTiles.empty();
	const bool localActive = _localTile && _localTile->isVideoActive();

 const auto inviteSize = bannerSize(*_inviteHintBanner, stageW, 220);
 const int bannerW = inviteSize.width();
 const int bannerH = inviteSize.height();
	_inviteHintBanner->setGeometry((stageW - bannerW) / 2, stageH - bannerH - 12, bannerW, bannerH);
	_inviteHintBanner->setVisible(!usingGpuCanvas && !hasRemote && !localActive);

	if (_recoveryBanner && _recoveryBanner->isVisible()) {
  const auto recoverySize = bannerSize(*_recoveryBanner, stageW, 420);
  const int recBannerW = recoverySize.width();
  const int recBannerH = recoverySize.height();
		_recoveryBanner->setGeometry((stageW - recBannerW) / 2, 16, recBannerW, recBannerH);
		_recoveryBanner->raise();
	}
	if (_missedCallBanner && _missedCallBanner->isVisible()) {
		const auto missedSize = bannerSize(*_missedCallBanner, stageW, 380);
		_missedCallBanner->setGeometry(
			std::max(12, stageW - missedSize.width() - 16),
			16,
			missedSize.width(),
			missedSize.height());
		_missedCallBanner->raise();
	}

	// Both subscription pixel demand and QWidget/GPU placement use this geometry.
	size_t mainIndex = 0;
	if (auto *focused = focusedVideoTile()) {
		const auto found = std::find(allTiles.begin(), allTiles.end(), focused);
		if (found != allTiles.end()) mainIndex = static_cast<size_t>(found - allTiles.begin());
	}
	if (!gallery && mainIndex != 0) {
		const auto main = allTiles.begin() + mainIndex;
		std::rotate(allTiles.begin(), main, main + 1);
		mainIndex = 0;
	}
	const auto effectiveMode = floatingMode ? livekit::VideoLayoutMode::Speaker : _acceptedVideoPlan.mode;
	const auto effectiveSpeakerLayout = floatingMode ? livekit::SpeakerLayout::Floating : _acceptedVideoPlan.speaker_layout;
	const auto geometry = livekit::CalculateVideoLayout(effectiveMode,
		effectiveSpeakerLayout, {0, 0, stageW, stageH},
		_acceptedVideoPlan.page_size ? _acceptedVideoPlan.page_size : 9, allTiles.size(), mainIndex);
	const auto clips = livekit::CalculateVideoLayoutClips(effectiveMode,
		effectiveSpeakerLayout, {0, 0, stageW, stageH}, allTiles.size(), mainIndex);
	for (size_t i = 0; i < allTiles.size(); ++i) {
		const auto &rect = geometry[i];
		auto *tile = allTiles[i];
		tile->setPipMode(!gallery && i != mainIndex &&
			_acceptedVideoPlan.mode == livekit::VideoLayoutMode::PictureInPicture);
		tile->setGeometry(rect.x, rect.y, rect.width, rect.height);
		const auto &clip = clips[i];
		tile->setLayoutClip(QRect(clip.x, clip.y, clip.width, clip.height).translated(-tile->pos()));
		if (usingGpuCanvas) {
			if (tile->isVisible()) tile->hide();
		} else {
			tile->setVisible(rect.width > 0 && rect.height > 0 && !tile->layoutClipRect().isEmpty());
			if (!gallery) tile->raise();
		}
	}
	if (_remoteRenderSession) {
		_remoteRenderSession->ClearTargetSizeHints();
		if (!usingGpuCanvas) {
			const qreal dpr = std::max(1.0, devicePixelRatioF());
			for (auto *tile : allTiles) {
				if (tile && !tile->isScreenShare() && tile->isVisible() &&
					tile->width() > 0 && tile->height() > 0) {
					_remoteRenderSession->SetTargetSizeHint(
						tile->renderKey().toStdString(),
						QSize(std::max(2, qRound(tile->width() * dpr)),
						      std::max(2, qRound(tile->height() * dpr))));
				}
			}
		}
	}
	syncVideoCanvasLayout(allTiles);
	syncPerimeterMediaLoadFreeze();
}

QRect MeetingRoomWindow::computeTopBandRect() const {
	const auto body = contentsRect();
	const int w = body.width();
	if (_topBandRect.isValid() && _topBandRect.topLeft() == body.topLeft()
		&& _topBandRect.width() == w) {
		return _topBandRect;
	}
	const int topBarH = _topBar ? _topBar->heightForWidth(w) : 0;
	const int shareBannerH = _screenShareBanner && !_screenShareBanner->isHidden()
		? std::max(44, _screenShareBanner->heightForWidth(w)) : 0;
	const int encryptionH = _encryptionPanel && !_encryptionPanel->isHidden()
		? std::max(44, _encryptionPanel->sizeHint().height()) : 0;
	const int recordingH = _localRecordingBanner && !_localRecordingBanner->isHidden()
		? std::max(34, _localRecordingBanner->heightForWidth(w)) : 0;
	return QRect(body.x(), body.y(), w, std::max(0, topBarH + shareBannerH + encryptionH + recordingH));
}

void MeetingRoomWindow::syncPerimeterSurfaceHosts() {
	const bool windowActive = !_presentationRetired && !_closeRequested && isVisible();
	const bool roomEffectsEnabled = windowActive
		&& AppTheme::inMeetingVisualEffectsEnabled()
		&& AppTheme::visualMode() != AppTheme::VisualMode::Simple;
	const QRect topBandRect = computeTopBandRect();
	const bool validTopBand = roomEffectsEnabled && _topBar && _topBar->parentWidget() == this
		&& !_topBar->isHidden() && topBandRect.width() > 0 && topBandRect.height() > 0;
	if (!validTopBand) {
		if (_topBarSurfaceHost) {
			_topBarSurfaceHost->retire();
			_topBarSurfaceHost->deleteLater();
			_topBarSurfaceHost.clear();
		}
	} else {
		if (!_topBarSurfaceHost) {
			_topBarSurfaceHost = new MeetingUI::Window::AppSurfaceHost(
				this,
				Cohavora::Effects::Scene::RoomPerimeter,
				MeetingUI::Window::SurfaceCoverage::RoomPerimeter,
				this);
			_topBarSurfaceHost->setCornerRadii({});
			_topBarSurfaceHost->setMediaLoadFrozen(_perimeterMediaLoadFrozen);
		}
		if (auto *bg = _topBarSurfaceHost->effectLayer(); !bg || bg->geometry() != topBandRect) {
			_topBarSurfaceHost->setManualGeometry(topBandRect);
		}
		_topBarSurfaceHost->setOriginInWindow(QPoint(0, 0), topBandRect.size());
		if (auto *bg = _topBarSurfaceHost->effectLayer()) {
			bg->lower();
		}
	}

	const auto syncHost = [this, roomEffectsEnabled](
			QPointer<MeetingUI::Window::AppSurfaceHost> &slot,
			QWidget *panel,
			bool enabled) {
		const bool validDocked = roomEffectsEnabled && enabled && panel
			&& panel->parentWidget() == this && !panel->isHidden();
		if (!validDocked) {
			if (slot) {
				slot->retire();
				slot->deleteLater();
				slot.clear();
			}
			return;
		}
		if (!slot) {
			slot = new MeetingUI::Window::AppSurfaceHost(
				panel,
				Cohavora::Effects::Scene::RoomPerimeter,
				MeetingUI::Window::SurfaceCoverage::RoomPerimeter,
				this);
			slot->setMediaLoadFrozen(_perimeterMediaLoadFrozen);
		}
		if (panel->isVisible()) {
			slot->setOriginInWindow(QPoint(0, 0), panel->size());
		}
	};

	syncHost(_bottomBarSurfaceHost, _bottomBar, true);
	syncHost(_participantsSurfaceHost, _participantsSidebar, _activeSidebar == ActiveSidebar::Participants);
	syncHost(_chatSurfaceHost, _chatSidebar, _activeSidebar == ActiveSidebar::Chat);
	syncHost(_transcriptSurfaceHost, _transcriptSidebar, _activeSidebar == ActiveSidebar::Transcript);
	syncHost(_copilotSurfaceHost, _copilotSidebar, _activeSidebar == ActiveSidebar::Copilot);
	syncHost(_pollSurfaceHost, _pollPanel, !_pollDetached && _activeSidebar == ActiveSidebar::Polls);
	if (_copilotSidebar) {
		const bool dockedInRoom = (_copilotSidebar->parentWidget() == this);
		_copilotSidebar->setProperty("cohavoraSuppressStandaloneEffect",
			dockedInRoom ? QVariant(!roomEffectsEnabled) : QVariant());
		_copilotSidebar->refreshSurfaceHost();
	}
}

void MeetingRoomWindow::syncPerimeterSurfaceOrigins() {
	if (_topBarSurfaceHost && _topBar && _topBar->parentWidget() == this && _topBar->isVisible()) {
		const QRect topBandRect = computeTopBandRect();
		if (topBandRect.width() > 0 && topBandRect.height() > 0) {
			_topBarSurfaceHost->setOriginInWindow(QPoint(0, 0), topBandRect.size());
		}
	}
	const auto syncOne = [this](
			const QPointer<MeetingUI::Window::AppSurfaceHost> &slot,
			QWidget *panel) {
		if (!slot || !panel || panel->parentWidget() != this || !panel->isVisible()) {
			return;
		}
		slot->setOriginInWindow(QPoint(0, 0), panel->size());
	};
	syncOne(_bottomBarSurfaceHost, _bottomBar);
	syncOne(_participantsSurfaceHost, _participantsSidebar);
	syncOne(_chatSurfaceHost, _chatSidebar);
	syncOne(_transcriptSurfaceHost, _transcriptSidebar);
	syncOne(_copilotSurfaceHost, _copilotSidebar);
	syncOne(_pollSurfaceHost, _pollPanel);
}

void MeetingRoomWindow::syncPerimeterMediaLoadFreeze() {
	int activeStreams = 0;
	if (_config.videoEnabled && _localTile && _localTile->isVideoActive() && !_localTile->isVideoStreamPaused()) {
		++activeStreams;
	}
	for (const auto &[_, tile] : _remoteTiles) {
		if (tile && tile->isVideoActive() && !tile->isVideoStreamPaused()) {
			++activeStreams;
		}
	}
	for (const auto &[_, tile] : _remoteScreenTiles) {
		if (tile && tile->isVideoActive() && !tile->isVideoStreamPaused()) {
			++activeStreams;
		}
	}
	if (_localScreenTile && _localScreenTile->isVideoActive() && !_localScreenTile->isVideoStreamPaused()) {
		++activeStreams;
	}
	const bool screenSharing = _screenShareActive
		|| (_localScreenTile != nullptr && _screenShareBannerNeeded)
		|| !_remoteScreenTiles.empty()
		|| (_acceptedVideoPlan.detached_share.has_value() && _acceptedVideoPlan.detached_share->width > 0);
	const bool frozen = (activeStreams >= 4) || screenSharing;
	const bool shouldRegisterGlobal = frozen && _logicalWindowVisible && !_closingForSessionInvalidation;
	const int effectiveMediaLoad = (_logicalWindowVisible && !_closingForSessionInvalidation)
		? (screenSharing ? std::max(activeStreams, 4) : activeStreams)
		: 0;
	if (_reportedEffectMediaStreams != effectiveMediaLoad) {
		MeetingUI::adjustEffectGlobalMediaStreamLoad(effectiveMediaLoad - _reportedEffectMediaStreams);
		_reportedEffectMediaStreams = effectiveMediaLoad;
	}
	if (_registeredHighLoadMeeting != shouldRegisterGlobal) {
		_registeredHighLoadMeeting = shouldRegisterGlobal;
		MeetingUI::Window::AppSurfaceHost::setGlobalHighLoadMeetingActive(_registeredHighLoadMeeting);
	}
	if (_perimeterMediaLoadFrozen == frozen) {
		return;
	}
	_perimeterMediaLoadFrozen = frozen;
	for (const auto &slot : {_topBarSurfaceHost, _bottomBarSurfaceHost,
			_participantsSurfaceHost, _chatSurfaceHost, _transcriptSurfaceHost,
			_copilotSurfaceHost, _pollSurfaceHost}) {
		if (slot) {
			slot->setMediaLoadFrozen(_perimeterMediaLoadFrozen);
		}
	}
}

void MeetingRoomWindow::retirePerimeterSurfaceHosts() {
	if (_reportedEffectMediaStreams != 0) {
		MeetingUI::adjustEffectGlobalMediaStreamLoad(-_reportedEffectMediaStreams);
		_reportedEffectMediaStreams = 0;
	}
	if (_registeredHighLoadMeeting) {
		_registeredHighLoadMeeting = false;
		MeetingUI::Window::AppSurfaceHost::setGlobalHighLoadMeetingActive(false);
	}
	for (auto *slot : {&_topBarSurfaceHost, &_bottomBarSurfaceHost,
			&_participantsSurfaceHost, &_chatSurfaceHost, &_transcriptSurfaceHost,
			&_copilotSurfaceHost, &_pollSurfaceHost}) {
		if (*slot) {
			(*slot)->retire();
			(*slot)->deleteLater();
			slot->clear();
		}
	}
}

void MeetingRoomWindow::paintEvent(QPaintEvent *e) {
	QPainter p(this);
	p.fillRect(rect(), themeColor(ColorRole::Stage));
}

void MeetingRoomWindow::receiveRenderedVideoFrame(
		const QImage& image,
		const QString& key,
		livekit::render::VideoRenderFrame::Ptr renderFrame) {
    if (isDetachedShareFrame(key)) {
        if (_acceptedVideoPlan.detached_local || canRenderRemoteVideo(key))
            _sharedWindow->setFrame(image, std::move(renderFrame));
        return;
    }
    if (_remoteControlUi) _remoteControlUi->noteFrame(key);
    if (key == QStringLiteral("local")) {
        if (_config.videoEnabled) {
            receiveLocalVideoFrame(image, std::move(renderFrame));
            if (_localTile && _floatingStripRenderKeys.count(_localTile->renderKey()) && _floatingListWindow) {
                _floatingListWindow->requestCpuRepaint();
            }
        }
    } else if (_localScreenTile && key == _localScreenTile->renderKey()) {
        _localScreenTile->setFrame(image, std::move(renderFrame));
        if (_floatingStripRenderKeys.count(_localScreenTile->renderKey()) && _floatingListWindow) {
            _floatingListWindow->requestCpuRepaint();
        }
    } else {
        receiveRemoteVideoFrame(image, key, std::move(renderFrame));
        if (auto* tile = remoteVideoTile(key)) {
            if (_floatingStripRenderKeys.count(tile->renderKey()) && _floatingListWindow) {
                _floatingListWindow->requestCpuRepaint();
            }
        }
    }
}

void MeetingRoomWindow::receiveGpuVideoFrame(const std::string& key, livekit::render::VideoRenderFrame::Ptr frame) {
    const auto routeKey = QString::fromStdString(key);
    if (isDetachedShareFrame(routeKey)) {
        if (_acceptedVideoPlan.detached_local || canRenderRemoteVideo(routeKey))
            _sharedWindow->setGpuFrame(std::move(frame));
        return;
    }
    if (_remoteControlUi) _remoteControlUi->noteFrame(QString::fromStdString(key));
    if (!_usingGpuBackend.load(std::memory_order_acquire)) return;
    const auto qkey = QString::fromStdString(key);
    VideoTileWidget* tile = nullptr;
    if (qkey == QStringLiteral("local")) {
        if (!_config.videoEnabled) return;
        tile = _localTile;
    } else if (_localScreenTile && qkey == _localScreenTile->renderKey()) {
        tile = _localScreenTile.get();
    } else {
        if (!canRenderRemoteVideo(qkey)) return;
        tile = remoteVideoTile(qkey);
        if (tile && !tile->isVideoActive()) { tile->setVideoActive(true); }
    }
    if (!tile) return;
    const std::string tileKey = tile->renderKey().toStdString();
    if (_floatingStripRenderKeys.count(tile->renderKey())) {
        if (_floatingListWindow) _floatingListWindow->updateGpuFrame(tileKey, std::move(frame));
    } else if (_videoCanvas) {
        _videoCanvas->updateFrame(tileKey, std::move(frame));
    }
}

void MeetingRoomWindow::receiveRemoteVideoFrame(
		const QImage &frame,
		const QString &trackSid,
		livekit::render::VideoRenderFrame::Ptr renderFrame) {
	if (frame.isNull() || !canRenderRemoteVideo(trackSid)) return;
	if (auto *tile = remoteVideoTile(trackSid)) {
		tile->setFrame(frame, std::move(renderFrame));
		if (!tile->isVideoActive()) {
			tile->setVideoActive(true);
			updateVideoLayout();
		}
	}
}

void MeetingRoomWindow::receiveLocalVideoFrame(
		const QImage &frame,
		livekit::render::VideoRenderFrame::Ptr renderFrame) {
	if (_localTile) {
		_localTile->setFrame(frame, std::move(renderFrame));
	}
}



void MeetingRoomWindow::applyParticipantPresentation(
		const OpenMeeting::ParticipantPresentation &presentation) {
	QPointer<MeetingRoomWindow> owner(this);
	QPointer<OpenMeeting::MeetingCoordinator> coordinator(_coordinator.get());
	const auto current = [&](const OpenMeeting::RemoteVideoTrackPresentation *track = nullptr) {
		return owner && coordinator && owner->_coordinator.get() == coordinator &&
			coordinator->isParticipantPresentationCurrent(presentation, track);
	};
	const QString ownAgentId = _roomAgentPublisher
		? _roomAgentPublisher->activeAgentIdentity()
		: QString();
	if (presentation.participant.isLocal ||
		presentation.participant.isAgent ||
		(!ownAgentId.isEmpty() && presentation.participant.identity == ownAgentId) ||
		!current()) return;
	applyRemoteParticipantJoined(presentation.participant.identity,
		presentation.participant.name, &presentation, presentation.videoTracks.empty());
	if (!current()) return;
	bool attachedAny = false;
	for (const auto &track : presentation.videoTracks) {
		if (!current()) return;
		if (!current(&track)) continue;
		owner->attachRemoteVideo(presentation, track, false, false);
		attachedAny = true;
	}
	if (!current()) return;
	if (attachedAny) {
		owner->reconcileRemoteRenderSelection();
	}
	if (owner && !presentation.videoTracks.empty()) {
		owner->updateVideoLayout();
	}
}

void MeetingRoomWindow::restoreParticipantPresentations() {
	QPointer<MeetingRoomWindow> owner(this);
	QPointer<OpenMeeting::MeetingCoordinator> coordinator(_coordinator.get());
	if (!coordinator) return;
	_lastSyncedVideoTracksRevision = coordinator->remoteVideoTracksRevision();
	const auto presentations = coordinator->participantPresentations();
	const QString ownAgentId = owner->_roomAgentPublisher
		? owner->_roomAgentPublisher->activeAgentIdentity()
		: QString();
	bool attachedAny = false;
	bool joinedAny = false;
	for (const auto &presentation : presentations) {
		if (!owner || !coordinator || owner->_coordinator.get() != coordinator ||
			coordinator->state() != OpenMeeting::MeetingState::InMeeting) return;
		if (presentation.participant.isLocal ||
			presentation.participant.isAgent ||
			(!ownAgentId.isEmpty() && presentation.participant.identity == ownAgentId) ||
			!coordinator->isParticipantPresentationCurrent(presentation)) continue;
		owner->applyRemoteParticipantJoined(presentation.participant.identity,
			presentation.participant.name, &presentation, false);
		joinedAny = true;
		for (const auto &track : presentation.videoTracks) {
			if (!owner || !coordinator || owner->_coordinator.get() != coordinator ||
				coordinator->state() != OpenMeeting::MeetingState::InMeeting) return;
			if (!coordinator->isParticipantPresentationCurrent(presentation, &track)) continue;
			owner->attachRemoteVideo(presentation, track, false, false);
			attachedAny = true;
		}
	}
	if (!owner || !coordinator || owner->_coordinator.get() != coordinator ||
		coordinator->state() != OpenMeeting::MeetingState::InMeeting) return;
	if (attachedAny) {
		owner->reconcileRemoteRenderSelection();
	}
	if (owner && (joinedAny || attachedAny)) {
		owner->updateVideoLayout();
	}
}

void MeetingRoomWindow::requestScreenShare() {
	if (!_coordinator) return;
	using State = livekit::ScreenShareState;
	const auto state = _coordinator->screenShareSnapshot().state;
	if (state == State::AwaitingPermission || state == State::Starting ||
		state == State::Active || state == State::StopFailed) {
		_coordinator->stopScreenShare();
	} else if (state == State::Idle || state == State::Failed) {
		showScreenSharePicker(false);
	}
}

void MeetingRoomWindow::showScreenSharePicker(bool switchExistingSource) {
	if (!_coordinator) return;
	if (_screenSharePickerDialog) {
		_screenSharePickerDialog->raise();
		_screenSharePickerDialog->activateWindow();
		return;
	}
	if (auto *picker = findChild<QDialog *>(QStringLiteral("screen-share-picker"))) {
		picker->raise();
		picker->activateWindow();
		return;
	}
	const auto share = _coordinator->screenShareSnapshot();
	if (switchExistingSource && (share.state != livekit::ScreenShareState::Active || !share.run_id)) return;
	_pendingSwitchRun = switchExistingSource ? share.run_id : 0;
	_defaultScreenSharePending = false;
	_coordinator->requestScreenShareSources();
}

void MeetingRoomWindow::requestDefaultScreenShare(bool shareAudio) {
	if (!_coordinator) return;
	using State = livekit::ScreenShareState;
	const auto state = _coordinator->screenShareSnapshot().state;
	if (state != State::Idle && state != State::Failed) return;
	_pendingSwitchRun = 0;
	_defaultScreenSharePending = true;
	_defaultScreenShareAudioPending = shareAudio;
	_coordinator->requestScreenShareSources();
}

void MeetingRoomWindow::handleScreenShareSources(
		const std::vector<livekit::DesktopSource> &sources) {
	const auto switchRun = std::exchange(_pendingSwitchRun, uint64_t{0});
	if (switchRun && (!_coordinator || _coordinator->screenShareSnapshot().run_id != switchRun ||
		_coordinator->screenShareSnapshot().state != livekit::ScreenShareState::Active)) return;
	if (sources.empty()) {
		_defaultScreenSharePending = false;
		_defaultScreenShareAudioPending = false;
		ShowMeetingWarning(
			shareOverlayDialogParent(),
			"meetingScreenShareNoSources",
			"meetingScreenShareNoSourcesDismiss",
			QCoreApplication::translate("MeetingUI", "Screen Sharing"),
			QCoreApplication::translate("MeetingUI", "No screens or windows available to share"));
		return;
	}
	if (_defaultScreenSharePending) {
		_defaultScreenSharePending = false;
		const bool shareAudio = std::exchange(_defaultScreenShareAudioPending, false);
		auto source = std::find_if(sources.begin(), sources.end(), [](const auto &candidate) {
			return candidate.kind == livekit::DesktopSourceKind::Screen;
		});
		if (source == sources.end()) source = sources.begin();
		livekit::ScreenShareAudioOptions audio;
		if (shareAudio && _coordinator && _coordinator->systemAudioSharingAvailable()) {
			audio.enabled = true;
		}
		if (_coordinator) _coordinator->startScreenShare(*source, livekit::ScreenShareQuality{
			livekit::ScreenShareResolution::Auto,
			OpenMeeting::SessionManager::instance().mediaPreferences().screenShareFps}, std::move(audio));
		return;
	}

	auto *dialog = new MeetingUI::Window::AppDialog(shareOverlayDialogParent(), [] {
		MeetingUI::Window::AppDialogOptions opts;
		opts.preferredSize = QSize(520, 460);
		opts.resizable = true;
		opts.showCloseButton = true;
		return opts;
	}());
	_screenSharePickerDialog = dialog;
	dialog->setObjectName(QStringLiteral("screen-share-picker"));
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->setDialogTitle(QCoreApplication::translate("MeetingUI", "Select a Source to Share"));

	auto *layout = dialog->contentLayout();
	layout->setContentsMargins(20, 16, 20, 12);
	layout->setSpacing(10);

	auto *sourceLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Select a screen or window (video only):"), dialog->contentWidget());
#ifdef Q_OS_LINUX
	sourceLabel->setText(QCoreApplication::translate("MeetingUI",
		"Choose screen or window, then allow sharing in the system picker."));
#else
	if (_coordinator && _coordinator->systemAudioSharingAvailable()) {
		sourceLabel->setText(QCoreApplication::translate("MeetingUI", "Select a screen or window:"));
	}
#endif
	layout->addWidget(sourceLabel);
	auto *sourceCombo = createElidedAccessibleComboBox(dialog);
	sourceCombo->setObjectName(QStringLiteral("screenShareSource"));
	sourceCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Share source"));
	sourceLabel->setBuddy(sourceCombo);
	for (size_t i = 0; i < sources.size(); ++i) {
		const auto &source = sources[i];
		const auto kind = source.kind == livekit::DesktopSourceKind::Screen
			? QCoreApplication::translate("MeetingUI", "Screen") : QCoreApplication::translate("MeetingUI", "Window");
#ifdef Q_OS_LINUX
		sourceCombo->addItem(kind);
#else
		sourceCombo->addItem(QString::number(i + 1) + QStringLiteral(". ") + kind +
			QStringLiteral(" — ") + QString::fromStdString(source.title));
#endif
	}
	layout->addWidget(sourceCombo);
	auto *resolutionLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Screen share resolution"), dialog);
	layout->addWidget(resolutionLabel);
	auto *resolutionCombo = createElidedAccessibleComboBox(dialog);
	resolutionCombo->setObjectName(QStringLiteral("screenShareStartResolution"));
	resolutionCombo->setAccessibleName(resolutionLabel->text());
	resolutionLabel->setBuddy(resolutionCombo);
	layout->addWidget(resolutionCombo);
	auto *resolutionHint = new QLabel(dialog);
	resolutionHint->setObjectName(QStringLiteral("screenShareStartResolutionHint"));
	resolutionHint->setWordWrap(true);
	resolutionHint->setVisible(false);
	layout->addWidget(resolutionHint);
	auto *fpsLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Screen share frame rate"), dialog);
	layout->addWidget(fpsLabel);
	auto *fpsCombo = createElidedAccessibleComboBox(dialog);
	fpsCombo->setObjectName(QStringLiteral("screenShareStartFps"));
	fpsCombo->setAccessibleName(fpsLabel->text());
	fpsLabel->setBuddy(fpsCombo);
	for (int fps : {15, 20, 30}) fpsCombo->addItem(QString::number(fps) + QStringLiteral(" FPS"), fps);
	const auto preferences = OpenMeeting::SessionManager::instance().mediaPreferences();
	const int preferredFps = preferences.screenShareFps;
	const int preferredIndex = fpsCombo->findData(preferredFps);
	fpsCombo->setCurrentIndex(preferredIndex >= 0 ? preferredIndex : fpsCombo->findData(20));
	layout->addWidget(fpsCombo);
	const auto updateResolutions = [this, sourceCombo, resolutionCombo, resolutionHint, fpsCombo, sources] {
		const int selected = resolutionCombo->currentData().isValid()
			? resolutionCombo->currentData().toInt() : int(livekit::ScreenShareResolution::Auto);
		const int index = sourceCombo->currentIndex();
		const auto pixels = index >= 0 && index < int(sources.size())
			? screenShareSourcePixelSize(sources[index]) : QSize{};
		populateScreenShareResolutionChoices(*resolutionCombo, pixels);
		selectScreenShareResolution(*resolutionCombo, selected);
		const int fps = fpsCombo->currentData().isValid() ? fpsCombo->currentData().toInt() : 20;
		const auto ceiling = _coordinator
			? _coordinator->evaluateScreenShareCodecCeiling(fps)
			: livekit::ScreenShareQualityConstraint{};
		annotateScreenShareResolutionChoices(*resolutionCombo, pixels, ceiling);
		const auto currentRes = static_cast<livekit::ScreenShareResolution>(resolutionCombo->currentData().toInt());
		const auto hint = screenShareConstraintHintText(pixels, currentRes, ceiling);
		resolutionHint->setText(hint);
		resolutionHint->setVisible(!hint.isEmpty());
	};
	updateResolutions(); // A newly opened picker always starts at Auto.
	connect(sourceCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), dialog,
		[updateResolutions](int) { updateResolutions(); });
	connect(fpsCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), dialog,
		[updateResolutions](int) { updateResolutions(); });
	connect(resolutionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), dialog,
		[this, sourceCombo, resolutionCombo, resolutionHint, fpsCombo, sources](int) {
			const int index = sourceCombo->currentIndex();
			const auto pixels = index >= 0 && index < int(sources.size())
				? screenShareSourcePixelSize(sources[index]) : QSize{};
			const int fps = fpsCombo->currentData().isValid() ? fpsCombo->currentData().toInt() : 20;
			const auto ceiling = _coordinator
				? _coordinator->evaluateScreenShareCodecCeiling(fps)
				: livekit::ScreenShareQualityConstraint{};
			const auto currentRes = static_cast<livekit::ScreenShareResolution>(resolutionCombo->currentData().toInt());
			const auto hint = screenShareConstraintHintText(pixels, currentRes, ceiling);
			resolutionHint->setText(hint);
			resolutionHint->setVisible(!hint.isEmpty());
		});

    QCheckBox *shareAudio = nullptr;
    QComboBox *audioOutput = nullptr;
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
    const auto audioCaps = _coordinator->systemAudioCapabilities();
    shareAudio = new QCheckBox(
#ifdef Q_OS_LINUX
        QCoreApplication::translate("MeetingUI", "Share system audio (preview)"),
#else
        QCoreApplication::translate("MeetingUI", "Share system audio"),
#endif
        dialog);
    shareAudio->setObjectName(QStringLiteral("screenShareSystemAudio"));
    shareAudio->setChecked(false);
    layout->addWidget(shareAudio);
    QString audioHintText;
    if (audioCaps.supports_output_selection) {
        audioOutput = createElidedAccessibleComboBox(dialog);
        audioOutput->setObjectName(QStringLiteral("screenShareAudioOutput"));
        audioOutput->setAccessibleName(QCoreApplication::translate("MeetingUI", "System audio output to share"));
        audioOutput->addItem(QCoreApplication::translate("MeetingUI", "System default output (follow changes)"), QString());
        for (const auto &output : _coordinator->screenShareAudioOutputs()) {
            if (output.id.empty()) continue;
            audioOutput->addItem(QString::fromStdString(output.name), QString::fromStdString(output.id));
        }
        const bool audioAvailable = audioCaps.available && audioOutput->count() > 1;
        shareAudio->setEnabled(audioAvailable);
        audioOutput->setEnabled(false);
        connect(shareAudio, &QCheckBox::toggled, audioOutput, &QWidget::setEnabled);
        layout->addWidget(audioOutput);
        audioHintText = audioAvailable
            ? QCoreApplication::translate("MeetingUI",
                "Shares other applications playing through the selected output. Cohavora and streams with no known application are excluded. Audio is independent of the selected screen or window.")
            : (audioCaps.available
                ? QCoreApplication::translate("MeetingUI", "No supported audio outputs are available. Video sharing is available.")
                : QCoreApplication::translate("MeetingUI", "System audio sharing is unavailable in this build. Video sharing is available."));
    } else {
        const bool audioAvailable = audioCaps.available;
        shareAudio->setEnabled(audioAvailable);
        audioHintText = audioAvailable
            ? QCoreApplication::translate("MeetingUI",
                "Shares audio from other applications across playback devices. Cohavora meeting audio is excluded. Audio is independent of the selected screen or window.")
            : QCoreApplication::translate("MeetingUI",
                "System audio sharing requires Windows 10 (Build 20348) or Windows 11 with Windows Audio service available. Video sharing is available.");
    }
    auto *audioHint = new QLabel(audioHintText, dialog);
    audioHint->setObjectName(QStringLiteral("screenShareAudioHint"));
    audioHint->setWordWrap(true);
    layout->addWidget(audioHint);
#endif
	const auto overlayCaps = MeetingUI::Platform::QueryShareOverlayCapabilities();
	const auto &effectivePrefs = _cameraSessionManager
		? _cameraSessionManager->mediaPreferences()
		: preferences;
	auto *excludeSelfCheck = new QCheckBox(
		QCoreApplication::translate("MeetingUI", "Exclude Cohavora windows from shared screen"),
		dialog);
	excludeSelfCheck->setObjectName(QStringLiteral("screenShareExcludeSelfWindows"));
	excludeSelfCheck->setEnabled(overlayCaps.excludeFromCapture);
	excludeSelfCheck->setChecked(
		overlayCaps.excludeFromCapture && effectivePrefs.screenShareExcludeSelfWindows);
	layout->addWidget(excludeSelfCheck);

	const QString excludeHintText = overlayCaps.excludeFromCapture
		? QCoreApplication::translate("MeetingUI",
			"Keeps Cohavora meeting windows, floating toolbars, member video strips, and side panels invisible to remote viewers while keeping screen annotations visible.")
		: QCoreApplication::translate("MeetingUI",
			"Excluding Cohavora windows from captured frames is not supported by the current display backend or OS version.");
	auto *excludeHint = new QLabel(excludeHintText, dialog->contentWidget());
	excludeHint->setObjectName(QStringLiteral("screenShareExcludeHint"));
	Style::setTypographyRole(*excludeHint, Style::TypographyRole::Caption);
	Style::setSemanticState(*excludeHint, Style::SemanticState::Muted);
	excludeHint->setWordWrap(true);
	excludeSelfCheck->setAccessibleDescription(excludeHintText);
	layout->addWidget(excludeHint);

	auto *cancelBtn = dialog->addActionButton(
		QCoreApplication::translate("MeetingUI", "Cancel"),
		Style::ControlRole::Secondary,
		false);
	cancelBtn->setObjectName(QStringLiteral("screenShareCancel"));
	auto *acceptBtn = dialog->addActionButton(
		QCoreApplication::translate("MeetingUI", "OK"),
		Style::ControlRole::Primary,
		true);
	acceptBtn->setObjectName(QStringLiteral("screenShareAccept"));

	Style::setTypographyRole(*resolutionHint, Style::TypographyRole::Caption);
	Style::setSemanticState(*resolutionHint, Style::SemanticState::Muted);
	if (audioHint) {
		Style::setTypographyRole(*audioHint, Style::TypographyRole::Caption);
		Style::setSemanticState(*audioHint, Style::SemanticState::Muted);
	}
	for (auto *combo : {sourceCombo, resolutionCombo, fpsCombo}) {
		Style::setSizeVariant(*combo, Style::SizeVariant::Normal);
	}
	if (audioOutput) {
		Style::setSizeVariant(*audioOutput, Style::SizeVariant::Normal);
	}

	QLabel *audioHintLabel = nullptr;
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
	audioHintLabel = audioHint;
#endif
	const auto applyPickerTheme = [dialog, resolutionHint, audioHintLabel, excludeHint]() {
		const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
			? AppTheme::Tone::Dark
			: AppTheme::Tone::Light;
		AppTheme::setTone(*dialog, tone);
		AppTheme::applySurfacePalette(*dialog, tone);
		AppTheme::styleChoiceControls(*dialog, tone);

		const QColor textSec = AppTheme::color(AppTheme::ColorRole::TextSecondary);
		for (auto *hintLbl : {resolutionHint, audioHintLabel, excludeHint}) {
			if (!hintLbl) continue;
			QPalette pal = hintLbl->palette();
			pal.setColor(QPalette::WindowText, textSec);
			hintLbl->setPalette(pal);
		}
		dialog->update();
	};
	applyPickerTheme();
	AppTheme::observeChanges(*dialog, applyPickerTheme);

	const int preferredH = shareAudio ? (audioOutput ? 584 : 534) : 464;
	dialog->resize(520, preferredH);
	dialog->setMaximumWidth(560);
	dialog->setMinimumSize(480, shareAudio ? (audioOutput ? 510 : 470) : 410);

	connect(acceptBtn, &QPushButton::clicked, dialog, &QDialog::accept);
	connect(cancelBtn, &QPushButton::clicked, dialog, &QDialog::reject);
	QPointer<OpenMeeting::MeetingCoordinator> coordinator(_coordinator.get());
	const std::weak_ptr<livekit::Room> room = _coordinator->room();
	const bool excludeSupported = overlayCaps.excludeFromCapture;
	connect(dialog, &QDialog::accepted, this,
		[this, coordinator, room, sources, sourceCombo, resolutionCombo, fpsCombo, shareAudio, audioOutput, excludeSelfCheck, excludeSupported, switchRun] {
			if (excludeSupported && excludeSelfCheck && excludeSelfCheck->isEnabled()) {
				auto &targetSession = _cameraSessionManager
					? *_cameraSessionManager
					: OpenMeeting::SessionManager::instance();
				auto updatedPrefs = targetSession.mediaPreferences();
				if (updatedPrefs.screenShareExcludeSelfWindows != excludeSelfCheck->isChecked()) {
					updatedPrefs.screenShareExcludeSelfWindows = excludeSelfCheck->isChecked();
					targetSession.setMediaPreferences(updatedPrefs);
				}
			}
			const int index = sourceCombo->currentIndex();
			livekit::ScreenShareAudioOptions audio;
            if (shareAudio && shareAudio->isEnabled() && shareAudio->isChecked()) {
                if (audioOutput) {
                    if (audioOutput->currentIndex() >= 0) {
                        audio.enabled = true;
                        audio.output_id = audioOutput->currentData().toString().toStdString();
                        audio.output_name = audioOutput->currentText().toStdString();
                    }
                } else {
                    audio.enabled = true;
                }
            }
			if (coordinator && !room.expired() && coordinator->room() == room.lock() &&
				index >= 0 && index < static_cast<int>(sources.size())) {
				const livekit::ScreenShareQuality q{
					static_cast<livekit::ScreenShareResolution>(resolutionCombo->currentData().toInt()),
					fpsCombo->currentData().toInt()};
				if (switchRun) {
					coordinator->switchScreenShare(switchRun, sources[index], q, std::move(audio));
				} else {
					coordinator->startScreenShare(sources[index], q, std::move(audio));
				}
			}
		});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::stateChanged,
		dialog, [dialog](OpenMeeting::MeetingState state, const QString &) {
			if (state != OpenMeeting::MeetingState::InMeeting) dialog->reject();
		});
	if (switchRun) {
		connect(coordinator, &OpenMeeting::MeetingCoordinator::screenShareChanged, dialog,
			[dialog, switchRun](const livekit::ScreenShareSnapshot &s) {
				if (s.run_id != switchRun || s.state != livekit::ScreenShareState::Active) dialog->reject();
			});
	}
	if (!prepareSharePopup(*dialog, _screenShareActive && _sharePresentationController &&
	    _sharePresentationController->shouldExcludeSelfWindows())) {
	    dialog->deleteLater();
	    return;
	}
	dialog->open();
}

void MeetingRoomWindow::openScreenShareAudioPicker(uint64_t run, uint64_t audioEpoch) {
    using AudioState = livekit::ScreenShareAudioState;
    if (!_coordinator || !_coordinator->isMeetingReady() || !_coordinator->systemAudioSharingAvailable()) return;
    const auto snapshot = _coordinator->screenShareSnapshot();
    if (snapshot.state != livekit::ScreenShareState::Active || snapshot.run_id != run ||
        snapshot.audio_epoch != audioEpoch ||
        (snapshot.audio_state != AudioState::Disabled && snapshot.audio_state != AudioState::Failed)) return;
    if (_screenShareAudioPickerDialog) {
        _screenShareAudioPickerDialog->raise();
        _screenShareAudioPickerDialog->activateWindow();
        return;
    }
    if (auto *existing = findChild<QDialog*>(QStringLiteral("screen-share-audio-picker"))) {
        existing->raise();
        existing->activateWindow();
        return;
    }
    const bool supportsOutputSelection = _coordinator->systemAudioSupportsOutputSelection();
    auto *dialog = new MeetingUI::Window::AppDialog(shareOverlayDialogParent(), [supportsOutputSelection] {
        MeetingUI::Window::AppDialogOptions opts;
        opts.preferredSize = QSize(520, supportsOutputSelection ? 350 : 240);
        opts.resizable = true;
        return opts;
    }());
    _screenShareAudioPickerDialog = dialog;
    dialog->setObjectName(QStringLiteral("screen-share-audio-picker"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setDialogTitle(QCoreApplication::translate("MeetingUI", "Share system audio"));
    auto *layout = dialog->contentLayout();
    layout->setContentsMargins(20, 16, 20, 12);
    layout->setSpacing(10);
    QComboBox *output = nullptr;
    QLabel *status = nullptr;
    QPushButton *refresh = nullptr;
    if (supportsOutputSelection) {
        auto *label = new QLabel(QCoreApplication::translate("MeetingUI", "System audio output to share"), dialog->contentWidget());
        layout->addWidget(label);
        output = createElidedAccessibleComboBox(dialog->contentWidget());
        output->setObjectName(QStringLiteral("screenShareAudioRestartOutput"));
        output->setAccessibleName(label->text());
        label->setBuddy(output);
        layout->addWidget(output);
        status = new QLabel(dialog->contentWidget());
        status->setObjectName(QStringLiteral("screenShareAudioOutputStatus"));
        Style::setTypographyRole(*status, Style::TypographyRole::Caption);
        Style::setSemanticState(*status, Style::SemanticState::Muted);
        status->setWordWrap(true);
        layout->addWidget(status);
    }
    auto *hint = new QLabel(
        supportsOutputSelection
            ? QCoreApplication::translate("MeetingUI",
                "Shares other applications playing through the selected output. Cohavora and streams with no known application are excluded. Audio is independent of the selected screen or window.")
            : QCoreApplication::translate("MeetingUI",
                "Shares audio from other applications across playback devices. Cohavora meeting audio is excluded. Audio is independent of the selected screen or window."),
        dialog->contentWidget());
    hint->setObjectName(QStringLiteral("screenShareAudioHint"));
    Style::setTypographyRole(*hint, Style::TypographyRole::Caption);
    Style::setSemanticState(*hint, Style::SemanticState::Muted);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    if (supportsOutputSelection) {
        refresh = new QPushButton(QCoreApplication::translate("MeetingUI", "Refresh audio outputs"), dialog->contentWidget());
        refresh->setObjectName(QStringLiteral("screenShareAudioRefresh"));
        Style::setControlRole(*refresh, Style::ControlRole::Secondary);
        Style::setSizeVariant(*refresh, Style::SizeVariant::Compact);
        layout->addWidget(refresh);
    }
    auto *cancelAudio = dialog->addActionButton(
        QCoreApplication::translate("MeetingUI", "Cancel"),
        Style::ControlRole::Secondary,
        false);
    cancelAudio->setObjectName(QStringLiteral("screenShareAudioCancel"));
    auto *start = dialog->addActionButton(
        QCoreApplication::translate("MeetingUI", "Start sharing audio"),
        Style::ControlRole::Primary,
        true);
    start->setObjectName(QStringLiteral("screenShareAudioStart"));
    start->setEnabled(!supportsOutputSelection);
    QPointer<OpenMeeting::MeetingCoordinator> coordinator(_coordinator.get());
    const std::weak_ptr<livekit::Room> room = _coordinator->room();
    const auto request = std::make_shared<uint64_t>(0);
    const auto isCurrent = [coordinator, room, run, audioEpoch] {
        if (!coordinator || room.expired() || coordinator->room() != room.lock() || !coordinator->isMeetingReady()) return false;
        const auto value = coordinator->screenShareSnapshot();
        return value.state == livekit::ScreenShareState::Active && value.run_id == run &&
            value.audio_epoch == audioEpoch &&
            (value.audio_state == AudioState::Disabled || value.audio_state == AudioState::Failed);
    };
    if (supportsOutputSelection) {
        const auto refreshOutputs = [coordinator, dialog, output, status, start, refresh, request, run, audioEpoch, isCurrent] {
            if (!isCurrent()) { dialog->reject(); return; }
            output->clear();
            output->setEnabled(false);
            start->setEnabled(false);
            refresh->setEnabled(false);
            status->setText(QCoreApplication::translate("MeetingUI", "Loading audio outputs…"));
            *request = coordinator->requestScreenShareAudioOutputs(run, audioEpoch);
            if (!*request) dialog->reject();
        };
        connect(coordinator.data(), &OpenMeeting::MeetingCoordinator::screenShareAudioOutputsReady, dialog,
            [dialog, output, status, start, refresh, request, run, audioEpoch,
             previousOutput = snapshot.audio_output_id, isCurrent](OpenMeeting::ScreenShareAudioOutputsSnapshot value) {
                if (value.request_id != *request || value.run_id != run || value.audio_epoch != audioEpoch) return;
                if (!isCurrent()) { dialog->reject(); return; }
                output->clear();
                output->addItem(QCoreApplication::translate("MeetingUI", "System default output (follow changes)"), QString());
                for (const auto &device : value.outputs) {
                    if (!device.id.empty())
                        output->addItem(QString::fromStdString(device.name), QString::fromStdString(device.id));
                }
                const bool available = output->count() > 1;
                const int previous = output->findData(QString::fromStdString(previousOutput));
                output->setCurrentIndex(available ? previous : -1);
                output->setEnabled(available);
                start->setEnabled(available && previous >= 0);
                refresh->setEnabled(true);
                status->setText(!available
                    ? QCoreApplication::translate("MeetingUI", "No supported audio outputs are available. Video sharing is available.")
                    : previous < 0
                    ? QCoreApplication::translate("MeetingUI", "The previous audio output is unavailable. Select another output.")
                    : QString());
            }, Qt::QueuedConnection);
        connect(output, QOverload<int>::of(&QComboBox::currentIndexChanged), dialog, [output, start](int index) {
            start->setEnabled(output->isEnabled() && output->count() > 1 && index >= 0);
        });
        connect(refresh, &QPushButton::clicked, dialog, refreshOutputs);
    }
    connect(start, &QPushButton::clicked, dialog, &QDialog::accept);
    connect(cancelAudio, &QPushButton::clicked, dialog, &QDialog::reject);
    connect(dialog, &QDialog::accepted, this, [coordinator, supportsOutputSelection, output, run, audioEpoch, isCurrent] {
        if (!isCurrent()) return;
        livekit::ScreenShareAudioOptions options;
        options.enabled = true;
        if (supportsOutputSelection) {
            if (!output || !output->isEnabled() || output->currentIndex() < 0) return;
            options.output_id = output->currentData().toString().toStdString();
            options.output_name = output->currentText().toStdString();
        }
        coordinator->startScreenShareAudio(std::move(options), run, audioEpoch);
    });
    connect(coordinator.data(), &OpenMeeting::MeetingCoordinator::screenShareChanged, dialog,
        [dialog, isCurrent](livekit::ScreenShareSnapshot) { if (!isCurrent()) dialog->reject(); });
    connect(coordinator.data(), &OpenMeeting::MeetingCoordinator::stateChanged, dialog,
        [dialog](OpenMeeting::MeetingState state, const QString&) {
            if (state != OpenMeeting::MeetingState::InMeeting) dialog->reject();
        });
    dialog->setMaximumWidth(560);
    AppTheme::styleChoiceControls(*dialog,
        AppTheme::effectiveTheme() == AppTheme::Theme::Dark ? AppTheme::Tone::Dark : AppTheme::Tone::Light);
    if (!prepareSharePopup(*dialog, _screenShareActive && _sharePresentationController &&
        _sharePresentationController->shouldExcludeSelfWindows())) {
        dialog->deleteLater();
        return;
    }
    dialog->open();
    if (refresh) {
        refresh->click();
    }
}

bool MeetingRoomWindow::isTrackVisible(const livekit::TrackKey &key) const {
    if (_acceptedVideoPlan.detached_share && _acceptedVideoPlan.detached_share->key == key &&
        _acceptedVideoPlan.detached_share->width && _acceptedVideoPlan.detached_share->height)
        return true;
	return std::any_of(
		_acceptedVideoPlan.visible_seats.begin(),
		_acceptedVideoPlan.visible_seats.end(),
		[&](const auto &seat) { return seat.key == key; });
}

std::optional<livekit::TrackKey> MeetingRoomWindow::trackKeyForRenderKey(
		const QString &renderKey) const {
	if (renderKey.isEmpty()) return std::nullopt;
	for (const auto &seat : _acceptedVideoPlan.visible_seats) {
		const auto *tile = remoteVideoTile(seat.key);
		if (tile && tile->renderKey() == renderKey) return seat.key;
	}
	return std::nullopt;
}

VideoTileWidget *MeetingRoomWindow::focusedVideoTile() const {
	if (_acceptedVideoPlan.focused_local == livekit::LocalVideoTarget::Camera) {
		return _localTile;
	}
	if (_acceptedVideoPlan.focused_local == livekit::LocalVideoTarget::ScreenShare) {
		return _localScreenTile.get();
	}
	return _acceptedVideoPlan.focused ? remoteVideoTile(*_acceptedVideoPlan.focused) : nullptr;
}

VideoTileWidget *MeetingRoomWindow::ensureRemoteCameraTile(
		const QString &identity,
		const QString &name) {
	applyRemoteParticipantJoined(identity, name, nullptr, false);
	const auto found = _remoteTiles.find(identity);
	return found == _remoteTiles.end() ? nullptr : found->second.get();
}

void MeetingRoomWindow::recycleRemoteCameraTile(std::unique_ptr<VideoTileWidget> tile) {
	if (!tile || _closeRequested ||
		_remoteTilePool.size() >= livekit::kMaximumRemoteVideoTracks) {
		return;
	}
	disconnect(tile.get(), &VideoTileWidget::remoteVolumeChanged, this, nullptr);
	disconnect(tile.get(), &VideoTileWidget::remoteLocalMuteToggled, this, nullptr);
	tile->hide();
	tile->resetForReuse(QString());
	_remoteTilePool.push_back(std::move(tile));
}

VideoTileWidget *MeetingRoomWindow::ensureRemoteScreenTile(
		const livekit::VideoSeat &seat,
		const QString &name) {
	const auto sid = QString::fromStdString(seat.key.publication_sid);
	if (sid.isEmpty()) return nullptr;
	const auto existing = _remoteScreenTiles.find(sid);
	if (existing != _remoteScreenTiles.end()) return existing->second.get();
	auto tile = std::make_unique<VideoTileWidget>(
		QCoreApplication::translate("MeetingUI", "%1 · Screen Share").arg(name),
		false, _stageContainer, true);
	tile->setIdentity(QStringLiteral("remote-screen/") + sid);
	bindTileInteractions(tile.get());
	auto *result = tile.get();
	_remoteScreenTiles.emplace(sid, std::move(tile));
	return result;
}

VideoTileWidget *MeetingRoomWindow::remoteVideoTile(
		const livekit::TrackKey &key) const {
	const auto sid = QString::fromStdString(key.publication_sid);
	const auto binding = _remoteVideoBindings.find(sid);
	if (binding != _remoteVideoBindings.end()) return remoteVideoTile(sid);
	const auto seat = std::find_if(
		_acceptedVideoPlan.visible_seats.begin(),
		_acceptedVideoPlan.visible_seats.end(),
		[&](const auto &value) { return value.key == key; });
	if (seat == _acceptedVideoPlan.visible_seats.end()) return nullptr;
	if (seat->source == livekit::TrackSource::ScreenShareVideo) {
		const auto tile = _remoteScreenTiles.find(sid);
		return tile == _remoteScreenTiles.end() ? nullptr : tile->second.get();
	}
	const auto identity = QString::fromStdString(
		key.participant.identity.empty() ? key.participant.sid : key.participant.identity);
	const auto tile = _remoteTiles.find(identity);
	return tile == _remoteTiles.end() ? nullptr : tile->second.get();
}

void MeetingRoomWindow::applyAcceptedVideoDemandPlan(
		livekit::VideoDemandPlan plan) {
    if (_presentationRetired) return;
    const auto requestedSurface = _detachedShareIntent ? _detachedShareIntent->surface_id : 0;
    if (_sharedWindow && _lastViewportIntent &&
        plan.view_revision < _lastViewportIntent->view_revision &&
        plan.detached_surface_id != requestedSurface) return;
	if (_acceptedVideoPlan.coordinator_session == plan.coordinator_session &&
		plan.policy_revision < _acceptedVideoPlan.policy_revision) {
		return;
	}
	if (_acceptedVideoPlan.coordinator_session != 0 &&
		_acceptedVideoPlan.coordinator_session != plan.coordinator_session) {
		_activeRemoteRenderLeases.clear();
		_lastViewportIntent.reset();
	}
	_acceptedVideoPlan = std::move(plan);
    syncSharedScreenPlan();
	// An older accepted plan must not overwrite a newer pin/unpin request.
	if (!_lastViewportIntent ||
		_acceptedVideoPlan.view_revision >= _lastViewportIntent->view_revision) {
		_pinnedTrackKey = _acceptedVideoPlan.pinned;
		_pinnedLocalTarget = _acceptedVideoPlan.pinned_local;
		if (!_pinnedTrackKey && !_pinnedLocalTarget) _pinnedRenderKey.clear();
	}
	// Display accepted state; only a response to the latest request may update pending input.
	if (!_lastViewportIntent || _acceptedVideoPlan.view_revision >= _lastViewportIntent->view_revision) {
		if ((_acceptedVideoPlan.stage_content == livekit::StageContent::Video ||
			 _acceptedVideoPlan.floating_strip_active) &&
			_acceptedVideoPlan.reason != livekit::VideoDemandReason::Hidden) {
			_videoPage = _acceptedVideoPlan.page;
		}
		if (_acceptedVideoPlan.mode == livekit::VideoLayoutMode::Grid &&
			(_acceptedVideoPlan.page_size == 4 || _acceptedVideoPlan.page_size == 9 ||
			 _acceptedVideoPlan.page_size == 16 || _acceptedVideoPlan.page_size == 25 ||
			 _acceptedVideoPlan.page_size == 49)) {
			_videoPageSize = _acceptedVideoPlan.page_size;
		}
	}
	syncFloatingListWindowVisibility();
	if (_videoPagingControls) _videoPagingControls->setPage(_acceptedVideoPlan.page,
		std::max<uint32_t>(1, _acceptedVideoPlan.page_count));
	if (_floatingListWindow) _floatingListWindow->setPage(_acceptedVideoPlan.page,
		std::max<uint32_t>(1, _acceptedVideoPlan.page_count));
	const auto previousStageSize = _stageContainer->size();
	updateStageGeometry();
	if (_peekVideoPagerOnNextPlan &&
		(!_lastViewportIntent || _acceptedVideoPlan.view_revision >= _lastViewportIntent->view_revision)) {
		_peekVideoPagerOnNextPlan = false;
		if (_acceptedVideoPlan.page_count > 1) {
			peekActiveVideoPager();
		}
	}
	if (previousStageSize != _stageContainer->size()) scheduleViewportIntent(false);
	syncVisibleRemoteTiles();
	// Presentations can arrive before the accepted plan creates their tiles.
	// Replay current media state so new tiles do not depend on a first frame.
	QPointer<MeetingRoomWindow> owner(this);
	refreshRemoteVideoPresentations();
	if (owner) owner->updateVideoLayout();
}

void MeetingRoomWindow::syncVisibleRemoteTiles() {
	std::set<QString> cameraIdentities;
	std::set<QString> screenSids;
	for (const auto &seat : _acceptedVideoPlan.visible_seats) {
		if (cameraIdentities.size() + screenSids.size() >= livekit::kMaximumRemoteVideoTracks) break;
		const auto identity = QString::fromStdString(
			seat.key.participant.identity.empty()
				? seat.key.participant.sid
				: seat.key.participant.identity);
		const auto knownName = _remoteParticipantNames.find(identity);
		const auto name = knownName == _remoteParticipantNames.end() || knownName->second.isEmpty()
			? identity : knownName->second;
		if (seat.source == livekit::TrackSource::ScreenShareVideo) {
			const auto sid = QString::fromStdString(seat.key.publication_sid);
			screenSids.insert(sid);
			if (auto *tile = ensureRemoteScreenTile(seat, name)) {
				tile->setVideoSubscriptionError(seat.subscription_error);
			}
		} else {
			cameraIdentities.insert(identity);
			auto *tile = ensureRemoteCameraTile(identity, name);
			if (tile) tile->setVideoSubscriptionError(seat.subscription_error);
			if (tile && seat.IsParticipantPlaceholder()) {
				tile->setFrame({});
				tile->setVideoActive(false);
				tile->setVideoStreamPaused(false);
			}
		}
	}

	for (auto it = _remoteTiles.begin(); it != _remoteTiles.end();) {
		if (cameraIdentities.count(it->first)) {
			++it;
			continue;
		}
		auto retired = std::move(it->second);
		it = _remoteTiles.erase(it);
		if (retired) {
			removeUserFromCanvases(retired->renderKey().toStdString());
			retired->setFrame({});
			recycleRemoteCameraTile(std::move(retired));
		}
	}
	for (auto it = _remoteScreenTiles.begin(); it != _remoteScreenTiles.end();) {
		if (screenSids.count(it->first)) {
			++it;
			continue;
		}
		if (it->second) {
			removeUserFromCanvases(it->second->renderKey().toStdString());
			it->second->setFrame({});
		}
		it = _remoteScreenTiles.erase(it);
	}
}

void MeetingRoomWindow::reconcileRemoteRenderSelection() {
	if (!_remoteRenderSession) return;
	std::vector<livekit::render::VideoRenderSession::RemoteTrackSelection> selection;
	selection.reserve(_acceptedVideoPlan.selected_video.size());
	for (const auto &key : _acceptedVideoPlan.selected_video) {
		const auto sid = QString::fromStdString(key.publication_sid);
		const auto binding = _remoteVideoBindings.find(sid);
		if (binding == _remoteVideoBindings.end() || binding->second.key != key ||
			binding->second.muted || binding->second.paused ||
			remoteVideoSubscriptionError(key) != livekit::TrackPublication::SubscriptionError::None) {
			continue;
		}
		const auto track = binding->second.track.lock();
		if (!track ||
			!livekit::IsTrackTicketActive(binding->second.ticket, key) ||
			!livekit::IsMediaBindingTicketActive(
				binding->second.mediaBindingTicket,
				binding->second.mediaBindingKey)) {
			continue;
		}
		livekit::render::VideoRenderSession::RemoteTrackSelection value;
		value.key = key;
		value.ticket = binding->second.ticket;
		value.media_binding_key = binding->second.mediaBindingKey;
		value.media_binding_ticket = binding->second.mediaBindingTicket;
		value.track = std::move(track);
		value.identity = binding->second.identity.toStdString();
		value.render_key = key.publication_sid;
        if (const auto* seat = _acceptedVideoPlan.FindMediaSeat(key)) {
            value.max_fps = livekit::VideoSubscriptionMaxFps(
                seat->subscription_width, seat->subscription_height);
        }
		selection.push_back(std::move(value));
	}
	const auto result = _remoteRenderSession->ApplySelection(
		_acceptedVideoPlan.coordinator_session,
		_acceptedVideoPlan.policy_revision,
		selection);
	livekit::VideoRenderSelectionObservation observation;
	observation.coordinator_session = _acceptedVideoPlan.coordinator_session;
	observation.catalog_revision = _acceptedVideoPlan.catalog_revision;
	observation.policy_revision = _acceptedVideoPlan.policy_revision;
	observation.actual_video.reserve(selection.size());
	observation.bound_video.reserve(result.attached);
	for (const auto &value : selection) {
		observation.actual_video.push_back(value.key);
	}
	std::map<QString, livekit::MediaBindingKey> active;
	for (std::size_t index = 0; index < result.tracks.size() &&
		index < selection.size(); ++index) {
		const auto status = result.tracks[index].second;
		if (status == livekit::render::VideoRenderSession::AttachResult::Attached ||
			status == livekit::render::VideoRenderSession::AttachResult::AlreadyBound) {
			active[QString::fromStdString(selection[index].key.publication_sid)] =
				selection[index].media_binding_key;
			observation.bound_video.push_back(selection[index].key);
		}
	}
	for (const auto &[sid, oldBinding] : _activeRemoteRenderLeases) {
		const auto current = active.find(sid);
		if (current != active.end() && current->second == oldBinding) continue;
        if (isDetachedShareFrame(sid)) _sharedWindow->setStatus(tr("Waiting for shared screen…"), true);
		if (auto *tile = remoteVideoTile(sid)) {
			removeUserFromCanvases(tile->renderKey().toStdString());
			tile->setFrame({});
		}
	}
	_activeRemoteRenderLeases = std::move(active);
	if (_coordinator) {
		_coordinator->reportVideoRenderSelection(std::move(observation));
	}
}

VideoTileWidget *MeetingRoomWindow::remoteVideoTile(const QString &trackSid) const {
	const auto found = _remoteVideoBindings.find(trackSid);
	if (found == _remoteVideoBindings.end()) return nullptr;
	if (found->second.screen) {
		const auto tile = _remoteScreenTiles.find(trackSid);
		return tile == _remoteScreenTiles.end() ? nullptr : tile->second.get();
	}
	const auto tile = _remoteTiles.find(found->second.identity);
	return tile == _remoteTiles.end() ? nullptr : tile->second.get();
}

bool MeetingRoomWindow::canRenderRemoteVideo(const QString &trackSid) const {
	const auto found = _remoteVideoBindings.find(trackSid);
	if (found == _remoteVideoBindings.end()) return false;
	const auto &binding = found->second;
	const auto lease = _activeRemoteRenderLeases.find(trackSid);
	if (lease == _activeRemoteRenderLeases.end() ||
		lease->second != binding.mediaBindingKey ||
		!isTrackVisible(binding.key)) {
		return false;
	}
	const auto track = binding.track.lock();
	return track && !track->muted() && !binding.muted && !binding.paused &&
		remoteVideoSubscriptionError(binding.key) == livekit::TrackPublication::SubscriptionError::None &&
		livekit::IsMediaBindingTicketActive(binding.mediaBindingTicket, binding.mediaBindingKey);
}

livekit::TrackPublication::SubscriptionError MeetingRoomWindow::remoteVideoSubscriptionError(
		const livekit::TrackKey &key) const {
    if (const auto* seat = _acceptedVideoPlan.FindMediaSeat(key)) return seat->subscription_error;
	return livekit::TrackPublication::SubscriptionError::None;
}

void MeetingRoomWindow::refreshRemoteVideoPresentations() {
	QPointer<MeetingRoomWindow> owner(this);
	QPointer<OpenMeeting::MeetingCoordinator> coordinator(_coordinator.get());
	if (!coordinator) return;
	_lastSyncedVideoTracksRevision = coordinator->remoteVideoTracksRevision();
	const auto presentations = coordinator->participantPresentations();
	bool needsRelayout = false;
	for (const auto &presentation : presentations) {
		for (const auto &video : presentation.videoTracks) {
			if (!owner || !coordinator || owner->_coordinator.get() != coordinator) return;
			needsRelayout = owner->attachRemoteVideo(presentation, video, false, false) || needsRelayout;
		}
	}
	// All presentations share one accepted plan. Publish its final selection
	// once, rather than a telemetry snapshot for every replayed track.
	if (owner && coordinator && owner->_coordinator.get() == coordinator) {
		owner->reconcileRemoteRenderSelection();
		if (owner && needsRelayout) {
			owner->updateVideoLayout();
		}
	}
}

bool MeetingRoomWindow::attachRemoteVideo(const OpenMeeting::ParticipantPresentation &presentation,
		const OpenMeeting::RemoteVideoTrackPresentation &value, bool reconcile, bool relayout) {
	if (!_remoteRenderSession || !_coordinator ||
		!_coordinator->isParticipantPresentationCurrent(presentation, &value)) return false;
	const auto &identity = presentation.participant.identity;
	const auto sid = QString::fromStdString(value.key.publication_sid);
	const bool screen = value.track->source() == livekit::TrackSource::ScreenShareVideo;
	QPointer<MeetingRoomWindow> owner(this);
	QPointer<OpenMeeting::MeetingCoordinator> coordinator(_coordinator.get());
	const auto current = [&] {
		return owner && coordinator && owner->_coordinator.get() == coordinator &&
			coordinator->isParticipantPresentationCurrent(presentation, &value);
	};
	if (const auto old = _remoteVideoBindings.find(sid);
		old != _remoteVideoBindings.end() && old->second.screen != screen) removeRemoteVideo(sid, reconcile);
	if (!current()) return false;
	const auto old = _remoteVideoBindings.find(sid);
	const bool resetFrame = old == _remoteVideoBindings.end() ||
		old->second.identity != identity || old->second.track.lock() != value.track ||
		old->second.mediaBindingKey != value.mediaBindingKey ||
		old->second.muted != value.muted || old->second.paused != value.paused;
	_remoteVideoBindings[sid] = {identity, screen, value.track,
		value.key, value.ticket, value.mediaBindingKey, value.mediaBindingTicket,
		value.muted, value.paused};
	bool screenTileCreated = false;
	if (screen && isTrackVisible(value.key) && !_remoteScreenTiles.count(sid)) {
		const auto seat = std::find_if(
			_acceptedVideoPlan.visible_seats.begin(),
			_acceptedVideoPlan.visible_seats.end(),
			[&](const auto &candidate) { return candidate.key == value.key; });
		if (seat != _acceptedVideoPlan.visible_seats.end()) {
			ensureRemoteScreenTile(*seat, presentation.participant.name);
			screenTileCreated = true;
		}
	}
	if (!current()) return false;
	QPointer<VideoTileWidget> tile(remoteVideoTile(sid));
	if (resetFrame) {
		// Revoke the render subscription before clearing either backend. This also
		// rejects callbacks already in flight when the same Track is rebound.
		_remoteRenderSession->RemoveTrack(sid.toStdString());
		_activeRemoteRenderLeases.erase(sid);
        if (isDetachedShareFrame(sid)) _sharedWindow->setStatus(tr("Waiting for shared screen…"), true);
		if (tile) {
			if (screen) tile->clearShareAnnotations();
			removeUserFromCanvases(tile->renderKey().toStdString());
			tile->setFrame({});
		}
	}
	if (tile) {
		tile->setVideoActive(!value.muted);
		tile->setVideoStreamPaused(!value.muted && value.paused);
		tile->setVideoSubscriptionError(remoteVideoSubscriptionError(value.key));
		tile->setConnectionQuality(presentation.participant.connectionQuality);
		tile->setHandRaised(presentation.participant.isHandRaised);
		if (screen) tile->setDisplayName(QCoreApplication::translate("MeetingUI", "%1 · Screen Share").arg(presentation.participant.name));
	}
	if (!current()) return false;
	const bool needsRelayout = resetFrame || screenTileCreated;
	if (reconcile) reconcileRemoteRenderSelection();
	if (relayout && needsRelayout) updateVideoLayout();
	if (_remoteControlUi) _remoteControlUi->refreshTargets();
	return needsRelayout;
}

void MeetingRoomWindow::removeRemoteVideo(const QString &trackSid, bool reconcile) {
    if (isDetachedShareFrame(trackSid)) _sharedWindow->setStatus(tr("Screen sharing has ended."), true);
	const auto binding = _remoteVideoBindings.find(trackSid);
	if (binding != _remoteVideoBindings.end() && _pinnedTrackKey &&
		binding->second.key == *_pinnedTrackKey) {
		_pinnedTrackKey.reset();
		_pinnedRenderKey.clear();
	}
	if (_remoteRenderSession) _remoteRenderSession->RemoveTrack(trackSid.toStdString());
	_activeRemoteRenderLeases.erase(trackSid);
	if (auto *tile = remoteVideoTile(trackSid)) {
		removeUserFromCanvases(tile->renderKey().toStdString());
		tile->setFrame({});
		tile->setVideoActive(false);
		tile->setVideoStreamPaused(false);
		if (_remoteScreenTiles.count(trackSid) && _pinnedRenderKey == tile->renderKey()) _pinnedRenderKey.clear();
	}
	_remoteScreenTiles.erase(trackSid);
	_remoteVideoBindings.erase(trackSid);
	if (_remoteControlUi) _remoteControlUi->refreshTargets();
	syncVisibleRemoteTiles();
	if (reconcile) reconcileRemoteRenderSelection();
	updateVideoLayout();
}

void MeetingRoomWindow::updateRemoteControlStatus(const QString& status) {
    if (_remoteControlStatus == status) return;
    _remoteControlStatus = status;
    if (_sharePresentationController) {
        _sharePresentationController->setRemoteControlActive(!status.isEmpty(), status);
    }
    if (!_screenShareBanner) return;
    _remoteControlStopButton->setVisible(!status.isEmpty());
    syncScreenShareControls();
    QResizeEvent layout(size(), size());
    resizeEvent(&layout);
}

void MeetingRoomWindow::openScreenShareQualityDialog() {
    if (!_coordinator || _coordinator->state() != OpenMeeting::MeetingState::InMeeting) return;
    if (_screenShareQualityDialog) {
        _screenShareQualityDialog->raise();
        _screenShareQualityDialog->activateWindow();
        return;
    }
    const auto state = _coordinator->screenShareSnapshot();
    QWidget* owner = _sharedWindow && _detachedShareIntent && _detachedShareIntent->local
        ? static_cast<QWidget*>(_sharedWindow.get()) : shareOverlayDialogParent();
    auto* dialog = new MeetingUI::Window::AppDialog(owner, [] {
        MeetingUI::Window::AppDialogOptions opts;
        opts.preferredSize = QSize(440, 280);
        opts.resizable = false;
        return opts;
    }());
    _screenShareQualityDialog = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName(QStringLiteral("screenShareQualityDialog"));
    dialog->setDialogTitle(QCoreApplication::translate("MeetingUI", "Screen share quality"));
    auto* layout = dialog->contentLayout();
    layout->setContentsMargins(20, 16, 20, 12);
    layout->setSpacing(10);
    layout->addWidget(new QLabel(QCoreApplication::translate("MeetingUI", "Resolution (keeps aspect ratio; smaller sources are not enlarged)"), dialog->contentWidget()));
    auto* resolution = createElidedAccessibleComboBox(dialog->contentWidget());
    resolution->setObjectName(QStringLiteral("activeScreenShareResolution"));
    resolution->setAccessibleName(QCoreApplication::translate("MeetingUI", "Screen share resolution"));
    const auto pixels = state.source_kind == livekit::DesktopSourceKind::Screen && state.annotation_binding
        ? QSize(state.annotation_binding->physical_width, state.annotation_binding->physical_height)
        : state.applied_quality
            ? QSize(state.applied_quality->source_width, state.applied_quality->source_height)
            : screenShareDisplayPixelSize(screen());
    populateScreenShareResolutionChoices(*resolution, pixels);
    selectScreenShareResolution(*resolution, static_cast<int>(state.requested_quality.resolution));
    layout->addWidget(resolution);
    auto* fps = createElidedAccessibleComboBox(dialog->contentWidget());
    fps->setObjectName(QStringLiteral("activeScreenShareFps"));
    fps->setAccessibleName(QCoreApplication::translate("MeetingUI", "Screen share frame rate"));
    for (int rate : {15, 20, 30}) fps->addItem(QString::number(rate) + " FPS", rate);
    fps->setCurrentIndex(fps->findData(state.requested_quality.fps));
    layout->addWidget(fps);
    auto* qualityHint = new QLabel(dialog->contentWidget());
    qualityHint->setObjectName(QStringLiteral("activeScreenShareQualityHint"));
    Style::setTypographyRole(*qualityHint, Style::TypographyRole::Caption);
    Style::setSemanticState(*qualityHint, Style::SemanticState::Muted);
    qualityHint->setWordWrap(true);
    qualityHint->setVisible(false);
    layout->addWidget(qualityHint);
    const auto updateActiveQualityHints = [this, state, pixels, resolution, fps, qualityHint] {
        const int selectedFps = fps->currentData().isValid() ? fps->currentData().toInt() : state.requested_quality.fps;
        const auto ceiling = _coordinator
            ? _coordinator->evaluateActiveScreenShareCodecCeiling(selectedFps)
            : livekit::ScreenShareQualityConstraint{};
        annotateScreenShareResolutionChoices(*resolution, pixels, ceiling);
        QStringList notes;
        if (state.quality_downgraded() && state.applied_quality) {
            const auto downgrade = screenShareDowngradeSummary(
                state.requested_quality.resolution, state.quality_constraint);
            notes.push_back(QCoreApplication::translate("MeetingUI", "Currently active: %1 × %2, %3 FPS%4")
                .arg(state.applied_quality->width)
                .arg(state.applied_quality->height)
                .arg(state.applied_quality->quality.fps)
                .arg(downgrade));
        }
        const auto selectedRes = static_cast<livekit::ScreenShareResolution>(resolution->currentData().toInt());
        const auto hint = screenShareConstraintHintText(pixels, selectedRes, ceiling);
        if (!hint.isEmpty()) notes.push_back(hint);
        const auto combined = notes.join(QLatin1Char('\n'));
        qualityHint->setText(combined);
        qualityHint->setVisible(!combined.isEmpty());
    };
    updateActiveQualityHints();
    connect(resolution, QOverload<int>::of(&QComboBox::currentIndexChanged), dialog,
        [updateActiveQualityHints](int) { updateActiveQualityHints(); });
    connect(fps, QOverload<int>::of(&QComboBox::currentIndexChanged), dialog,
        [updateActiveQualityHints](int) { updateActiveQualityHints(); });
    auto* closeBtn = dialog->addActionButton(
        QCoreApplication::translate("MeetingUI", "Close"),
        Style::ControlRole::Secondary,
        false);
    auto* applyBtn = dialog->addActionButton(
        QCoreApplication::translate("MeetingUI", "Apply"),
        Style::ControlRole::Primary,
        true);
    applyBtn->setObjectName(QStringLiteral("screenShareQualityApply"));
    dialog->setMaximumWidth(560);
    const auto syncQualityTheme = [dialog] {
        const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
            ? AppTheme::Tone::Dark
            : AppTheme::Tone::Light;
        AppTheme::setTone(*dialog, tone);
        AppTheme::applySurfacePalette(*dialog, tone);
        AppTheme::styleChoiceControls(*dialog, tone);
    };
    syncQualityTheme();
    AppTheme::observeChanges(*dialog, syncQualityTheme);
    connect(applyBtn, &QPushButton::clicked, dialog, [this, resolution, fps, dialog] {
        if (_coordinator) _coordinator->setScreenShareQuality({static_cast<livekit::ScreenShareResolution>(resolution->currentData().toInt()), fps->currentData().toInt()});
        dialog->accept();
    });
    connect(closeBtn, &QPushButton::clicked, dialog, &QDialog::reject);
    if (!prepareSharePopup(*dialog, _screenShareActive && _sharePresentationController &&
        _sharePresentationController->shouldExcludeSelfWindows())) {
        dialog->deleteLater();
        return;
    }
    dialog->open();
}

void MeetingRoomWindow::syncMainWindowCaptureExclusion() {
    const auto caps = MeetingUI::Platform::QueryShareOverlayCapabilities();
    const auto &prefs = _cameraSessionManager
        ? _cameraSessionManager->mediaPreferences()
        : OpenMeeting::SessionManager::instance().mediaPreferences();
    const bool shouldExclude =
        caps.excludeFromCapture &&
        _screenShareActive &&
        prefs.screenShareExcludeSelfWindows;
    setProperty("cohavoraExcludeFromCapture", shouldExclude);
    if (testAttribute(Qt::WA_WState_Created)) {
        MeetingUI::Platform::SetWindowExcludeFromCapture(winId(), shouldExclude);
    }
    if (_effectsDialog) {
        _effectsDialog->setProperty("cohavoraExcludeFromCapture", shouldExclude);
        if (_effectsDialog->testAttribute(Qt::WA_WState_Created)) {
            MeetingUI::Platform::SetWindowExcludeFromCapture(_effectsDialog->winId(), shouldExclude);
        }
    }
    if (_pollStandaloneWindow) {
        _pollStandaloneWindow->setProperty("cohavoraExcludeFromCapture", shouldExclude);
        if (_pollStandaloneWindow->testAttribute(Qt::WA_WState_Created)) {
            MeetingUI::Platform::SetWindowExcludeFromCapture(_pollStandaloneWindow->winId(), shouldExclude);
        }
    }
    for (QDialog *childDlg : findChildren<QDialog *>(QString(), Qt::FindDirectChildrenOnly)) {
        if (!childDlg || childDlg == _effectsDialog.data() || childDlg == _pollStandaloneWindow.data()) {
            continue;
        }
        childDlg->setProperty("cohavoraExcludeFromCapture", shouldExclude);
        if (childDlg->testAttribute(Qt::WA_WState_Created)) {
            MeetingUI::Platform::SetWindowExcludeFromCapture(childDlg->winId(), shouldExclude);
        }
    }
    if (_videoPagingControls) {
        _videoPagingControls->setExcludeFromCapture(shouldExclude);
    }
}

void MeetingRoomWindow::syncScreenShareControls() {
    const bool excludeMenus = _screenShareActive && _sharePresentationController &&
        _sharePresentationController->shouldExcludeSelfWindows();
    if (_bottomBar) _bottomBar->setDeviceMenuCaptureExclusion(excludeMenus);
    if (_danmakuOverlay) _danmakuOverlay->setExcludeFromCapture(excludeMenus);
    if (_videoPagingControls) _videoPagingControls->setExcludeFromCapture(excludeMenus);
    const bool detached = _screenShareActive && _sharedWindow &&
        _detachedShareIntent && _detachedShareIntent->local;
    const bool paused = _screenShareActive && _coordinator &&
        _coordinator->screenShareSnapshot().paused;
    const bool switching = _coordinator &&
        _coordinator->screenShareSnapshot().switching_source;
    if (_sharedWindow) {
        _sharedWindow->setLocalShareControls(detached ? _screenQualityButton : nullptr,
            detached ? _annotationButton : nullptr, _screenShareDetails);
    }
    if (!_screenShareBanner) return;
    const bool visible = _screenShareBannerNeeded && (!detached || !_remoteControlStatus.isEmpty() ||
        !_screenShareAudioStatus.isEmpty() || _screenShareAudioControlNeeded);
    const bool relayout = _screenShareBanner->isHidden() == visible;
    if (_screenShareBanner->property("paused").toBool() != paused) {
        _screenShareBanner->setProperty("paused", paused);
        if (auto *st = _screenShareBanner->style()) {
            st->unpolish(_screenShareBanner);
            st->polish(_screenShareBanner);
        }
        _screenShareBanner->update();
    }
    _screenShareBanner->setVisible(visible);
    _screenShareBanner->setText(detached ? _screenShareAudioStatus +
        (_remoteControlStatus.isEmpty() ? QString() : "\n" + _remoteControlStatus) :
        _screenShareText + (_remoteControlStatus.isEmpty() ? QString() : "\n" + _remoteControlStatus));
    _screenQualityButton->setVisible(_screenShareActive && !detached);
    if (_screenPauseButton) {
        _screenPauseButton->setVisible(_screenShareActive && !detached);
        _screenPauseButton->setEnabled(_screenShareActive && !detached && !switching &&
            _coordinator && _coordinator->state() == OpenMeeting::MeetingState::InMeeting);
    }
    _annotationButton->setVisible(_screenShareActive && !detached);
    _screenAudioButton->setVisible(_screenShareAudioControlNeeded);
    if (relayout) {
        QResizeEvent layout(size(), size());
        resizeEvent(&layout);
    }
}

void MeetingRoomWindow::showScreenShareAudioMenu(const QPoint &globalPos, QWidget *anchor) {
    if (!_coordinator) return;
    const auto state = _coordinator->screenShareSnapshot();
    const std::weak_ptr<livekit::Room> room = _coordinator->room();
    using AudioState = livekit::ScreenShareAudioState;
    auto *menu = new QMenu(anchor ? anchor : _screenAudioButton);
    menu->setObjectName(QStringLiteral("screenShareAudioMenu"));
    AppTheme::styleMenu(*menu, AppTheme::Tone::Dark);
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    connect(this, &QObject::destroyed, menu, &QObject::deleteLater);
    if (state.state == livekit::ScreenShareState::Active &&
        (state.audio_state == AudioState::Disabled || state.audio_state == AudioState::Failed)) {
        auto *start = menu->addAction(QCoreApplication::translate("MeetingUI",
            state.audio_state == AudioState::Failed ? "Retry shared audio…" : "Share system audio…"));
        start->setObjectName(QStringLiteral("screenShareAudioEnable"));
        start->setEnabled(_coordinator->isMeetingReady() && _coordinator->systemAudioSharingAvailable());
        connect(start, &QAction::triggered, this, [this, room, run = state.run_id, epoch = state.audio_epoch] {
            if (_coordinator && !room.expired() && _coordinator->room() == room.lock())
                openScreenShareAudioPicker(run, epoch);
        });
    }
    if (state.audio_state == AudioState::Active) {
        auto *mute = menu->addAction(QCoreApplication::translate("MeetingUI",
            state.audio_muted ? "Unmute shared audio" : "Mute shared audio"));
        mute->setObjectName(QStringLiteral("screenShareAudioMute"));
        mute->setEnabled(_coordinator->state() == OpenMeeting::MeetingState::InMeeting);
        connect(mute, &QAction::triggered, this, [this, room, run = state.run_id,
                epoch = state.audio_epoch, muted = !state.audio_muted] {
            if (_coordinator && !room.expired() && _coordinator->room() == room.lock())
                _coordinator->setScreenShareAudioMuted(muted, run, epoch);
        });
    }
    if (state.audio_state != AudioState::Disabled && state.audio_state != AudioState::Failed) {
        auto *stop = menu->addAction(QCoreApplication::translate("MeetingUI",
            state.audio_state == AudioState::StopFailed ? "Retry stopping shared audio" : "Stop sharing audio"));
        stop->setObjectName(QStringLiteral("screenShareAudioStop"));
        stop->setEnabled(state.audio_state != AudioState::Stopping);
        connect(stop, &QAction::triggered, this, [this, room, run = state.run_id, epoch = state.audio_epoch] {
            if (_coordinator && !room.expired() && _coordinator->room() == room.lock())
                _coordinator->stopScreenShareAudio(run, epoch);
        });
    }
    if (!prepareSharePopup(*menu, _screenShareActive && _sharePresentationController &&
        _sharePresentationController->shouldExcludeSelfWindows())) {
        menu->deleteLater();
        return;
    }
    menu->popup(globalPos);
}

void MeetingRoomWindow::applyScreenShareSnapshot(livekit::ScreenShareSnapshot snapshot) {
	using State = livekit::ScreenShareState;
	if (_presentationRetired && snapshot.state != State::Idle) return;
	_bottomBar->setScreenShareRunState(snapshot.state, snapshot.run_id);
	if (!_screenShareBanner) {
		_screenShareBanner = new RoomStageBannerLabel(Style::SurfaceRole::Banner, this);
        _screenShareBanner->setObjectName(QStringLiteral("screenShareBanner"));
		Style::setSemanticState(*_screenShareBanner, Style::SemanticState::Accent);
		_screenShareBanner->setTextFormat(Qt::PlainText);
		_screenShareBanner->setWordWrap(true);
		_screenShareBanner->setAlignment(Qt::AlignCenter);
        _screenShareBanner->setContentsMargins(136, 0, 110, 0);
        _screenQualityButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Share quality"), _screenShareBanner);
        _screenQualityButton->setObjectName(QStringLiteral("screenShareQuality"));
        Style::setControlRole(*_screenQualityButton, Style::ControlRole::Secondary);
        Style::setSizeVariant(*_screenQualityButton, Style::SizeVariant::Compact);
        connect(_screenQualityButton, &QPushButton::clicked, this, &MeetingRoomWindow::openScreenShareQualityDialog);
        _screenPauseButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Pause"), _screenShareBanner);
        _screenPauseButton->setObjectName(QStringLiteral("screenSharePause"));
        Style::setControlRole(*_screenPauseButton, Style::ControlRole::Secondary);
        Style::setSizeVariant(*_screenPauseButton, Style::SizeVariant::Compact);
        connect(_screenPauseButton, &QPushButton::clicked, this, [this] {
            if (!_coordinator || _coordinator->state() != OpenMeeting::MeetingState::InMeeting) return;
            const bool nextPaused = !_coordinator->screenShareSnapshot().paused;
            if (_mediaIntentGeneration != 0 && _mediaIntent.snapshot().share_active) {
                _mediaIntent.SetUserSharePaused(_mediaIntentGeneration, nextPaused);
            }
            _coordinator->setScreenSharePaused(nextPaused);
        });
		MeetingUI::AppTheme::setStyleVariant(*_screenShareBanner, "meeting-room-window-screensharebanner");
		_annotationButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Annotate"), _screenShareBanner);
		_annotationButton->setObjectName(QStringLiteral("screenShareAnnotation"));
		Style::setControlRole(*_annotationButton, Style::ControlRole::Secondary);
		Style::setSizeVariant(*_annotationButton, Style::SizeVariant::Compact);
		connect(_annotationButton, &QPushButton::clicked,
			this, &MeetingRoomWindow::openAnnotationOverlay);
        _remoteControlStopButton = new QPushButton(tr("Stop Control"), _screenShareBanner);
        _remoteControlStopButton->setObjectName(QStringLiteral("remoteControlStop"));
        Style::setControlRole(*_remoteControlStopButton, Style::ControlRole::Danger);
        Style::setSizeVariant(*_remoteControlStopButton, Style::SizeVariant::Compact);
        connect(_remoteControlStopButton, &QPushButton::clicked, this, [this] {
            if (_remoteControlUi) _remoteControlUi->stop();
        });
        _screenAudioButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Shared audio"), _screenShareBanner);
        _screenAudioButton->setObjectName(QStringLiteral("screenShareAudioControls"));
        Style::setControlRole(*_screenAudioButton, Style::ControlRole::Secondary);
        Style::setSizeVariant(*_screenAudioButton, Style::SizeVariant::Compact);
        connect(_screenAudioButton, &QPushButton::clicked, this, [this] {
            if (!_screenAudioButton) return;
            showScreenShareAudioMenu(
                _screenAudioButton->mapToGlobal(QPoint(0, _screenAudioButton->height())),
                _screenAudioButton);
        });
	}
	const bool active = snapshot.state == State::Active;
    _screenShareActive = active;
    syncMainWindowCaptureExclusion();
    if (_mediaIntentGeneration != 0) {
        if (active && !_mediaIntentShareActive) {
            _mediaIntentShareActive = true;
            _mediaIntent.OnShareStarted(
                _mediaIntentGeneration,
                static_cast<std::int32_t>(snapshot.requested_quality.resolution));
        } else if (!active &&
                   (snapshot.state == State::Idle || snapshot.state == State::Failed) &&
                   _mediaIntentShareActive) {
            _mediaIntentShareActive = false;
            _mediaIntent.OnShareStopped(_mediaIntentGeneration);
        }
    }
    _screenShareBannerNeeded = active || snapshot.state == State::AwaitingPermission ||
        snapshot.state == State::Starting ||
        snapshot.state == State::Stopping || snapshot.state == State::StopFailed;
	std::optional<livekit::ScreenBinding> nextBinding;
	if (active && snapshot.source_kind == livekit::DesktopSourceKind::Screen &&
		snapshot.annotation_binding) {
		// Quality and audio updates may repeat a binding Qt has already invalidated.
		// Keep the native snapshot intact for monitor and border placement.
		const auto &binding = *snapshot.annotation_binding;
		if (!_invalidAnnotationScope ||
			_invalidAnnotationScope->shareSessionId != binding.share_session_id ||
			_invalidAnnotationScope->sourceEpoch != binding.source_epoch) {
			nextBinding = binding;
		}
	}
	if (_annotationOverlay && (!nextBinding || !_annotationBinding ||
		*nextBinding != *_annotationBinding)) {
		closeAnnotationOverlay();
	}
	_annotationBinding = std::move(nextBinding);
	const auto shareTitle =
#ifdef Q_OS_LINUX
		QCoreApplication::translate("MeetingUI",
			snapshot.source_kind == livekit::DesktopSourceKind::Window ? "Window" : "Screen");
#else
		QString::fromStdString(snapshot.source_title).isEmpty()
			? QCoreApplication::translate("MeetingUI", "Screen")
			: QString::fromStdString(snapshot.source_title);
#endif
	_screenShareText = active
		? (snapshot.paused
			? QCoreApplication::translate("MeetingUI", "Sharing paused: %1").arg(shareTitle)
			: QCoreApplication::translate("MeetingUI", "Sharing: %1").arg(shareTitle))
		:
		snapshot.state == State::AwaitingPermission ? QCoreApplication::translate("MeetingUI", "Choose a screen or window in the system picker. Waiting for permission…") :
		snapshot.state == State::Starting ? QCoreApplication::translate("MeetingUI", "Starting screen sharing...") :
		snapshot.state == State::StopFailed ? QCoreApplication::translate("MeetingUI", "Capture stopped, but unpublishing failed. Try stopping sharing again.") :
		QCoreApplication::translate("MeetingUI", "Stopping screen sharing...");
    _screenQualityButton->setVisible(active);
    _screenQualityButton->setEnabled(active && _coordinator && _coordinator->state() == OpenMeeting::MeetingState::InMeeting &&
        snapshot.quality_status != livekit::ScreenShareQualityStatus::Degraded);
    if (_screenPauseButton) {
        _screenPauseButton->setText(QCoreApplication::translate("MeetingUI",
            snapshot.paused ? "Resume" : "Pause"));
        _screenPauseButton->setToolTip(QCoreApplication::translate("MeetingUI",
            snapshot.paused ? "Resume screen sharing" : "Pause screen sharing"));
    }
    QString qualityText;
    if (snapshot.applied_quality) qualityText = QCoreApplication::translate("MeetingUI", "%1 × %2, %3 FPS").arg(snapshot.applied_quality->width).arg(snapshot.applied_quality->height).arg(snapshot.applied_quality->quality.fps);
    const auto dimensionsLength = qualityText.size();
    const bool showDowngradeReason = snapshot.quality_downgraded() &&
        (snapshot.quality_status == livekit::ScreenShareQualityStatus::Applied ||
         snapshot.quality_status == livekit::ScreenShareQualityStatus::MetadataPending);
    if (showDowngradeReason) {
        qualityText += screenShareDowngradeSummary(
            snapshot.requested_quality.resolution, snapshot.quality_constraint);
    }
    switch (snapshot.quality_status) {
    case livekit::ScreenShareQualityStatus::Pending: qualityText += QCoreApplication::translate("MeetingUI", " — Applying…"); break;
    case livekit::ScreenShareQualityStatus::Rejected: qualityText += QCoreApplication::translate("MeetingUI", " — Change failed; previous quality restored"); break;
    case livekit::ScreenShareQualityStatus::MetadataPending: qualityText += QCoreApplication::translate("MeetingUI", " — Applied locally; synchronisation pending"); break;
    case livekit::ScreenShareQualityStatus::Degraded: qualityText += QCoreApplication::translate("MeetingUI", " — Quality state uncertain; stop sharing to recover"); break;
    default: break;
    }
    _screenShareDetails = snapshot.applied_quality
        ? QCoreApplication::translate("MeetingUI", "%1 FPS").arg(snapshot.applied_quality->quality.fps)
        : QString();
    _screenShareDetails += qualityText.mid(dimensionsLength);
    _screenQualityButton->setToolTip(qualityText);
    if (active) _screenShareText += "  " + qualityText;
    using AudioState = livekit::ScreenShareAudioState;
    _screenShareAudioStatus.clear();
    switch (snapshot.audio_state) {
    case AudioState::Disabled:
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
        if (active) _screenShareAudioStatus = QCoreApplication::translate("MeetingUI", "System audio off");
#endif
        break;
    case AudioState::Starting:
        _screenShareAudioStatus = QCoreApplication::translate("MeetingUI", "Starting shared audio…"); break;
    case AudioState::Active:
        _screenShareAudioStatus = QCoreApplication::translate("MeetingUI", snapshot.audio_muted
            ? "Shared audio muted" : "Sharing other application audio"); break;
    case AudioState::Stopping:
        _screenShareAudioStatus = QCoreApplication::translate("MeetingUI", "Stopping shared audio…"); break;
    case AudioState::Failed:
        _screenShareAudioStatus = active
            ? QCoreApplication::translate("MeetingUI", "System audio failed; video sharing continues")
            : QCoreApplication::translate("MeetingUI", "System audio failed"); break;
    case AudioState::StopFailed:
        _screenShareAudioStatus = QCoreApplication::translate("MeetingUI", "Audio capture stopped; retry removing its publication"); break;
    default: break;
    }
    if (!_screenShareAudioStatus.isEmpty() && !snapshot.audio_output_name.empty())
        _screenShareAudioStatus += QStringLiteral(" — ") + QString::fromStdString(snapshot.audio_output_name);
    if (!_screenShareAudioStatus.isEmpty()) _screenShareText += "\n" + _screenShareAudioStatus;
    _screenShareAudioControlNeeded = snapshot.audio_state == AudioState::Starting ||
        snapshot.audio_state == AudioState::Active || snapshot.audio_state == AudioState::Stopping ||
        snapshot.audio_state == AudioState::StopFailed;
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
    _screenShareAudioControlNeeded = _screenShareAudioControlNeeded || active;
#endif
    const bool canStartAudio = active && _coordinator && _coordinator->systemAudioSharingAvailable() &&
        _coordinator->isMeetingReady();
    const bool canStopAudio = snapshot.audio_state == AudioState::Starting ||
        snapshot.audio_state == AudioState::Active || snapshot.audio_state == AudioState::StopFailed;
    _screenAudioButton->setEnabled(canStartAudio || canStopAudio);
    _screenAudioButton->setToolTip(active && _coordinator && !_coordinator->systemAudioSharingAvailable()
        ? (_coordinator->systemAudioSupportsOutputSelection()
            ? QCoreApplication::translate("MeetingUI", "System audio sharing is unavailable in this build. Video sharing is available.")
            : QCoreApplication::translate("MeetingUI", "System audio sharing requires Windows 10 (Build 20348) or Windows 11 with Windows Audio service available. Video sharing is available."))
        : _screenShareAudioStatus);
    _screenShareBanner->setText(_screenShareText + (_remoteControlStatus.isEmpty() ? QString() : "\n" + _remoteControlStatus));
    _remoteControlStopButton->setVisible(active && !_remoteControlStatus.isEmpty());
	_annotationButton->setVisible(active);
#ifdef Q_OS_LINUX
	if (active) {
		_annotationButton->setToolTip(QCoreApplication::translate(
			"MeetingUI", "Annotation is not available for Wayland sharing yet."));
	}
#else
	if (active && snapshot.source_kind == livekit::DesktopSourceKind::Window) {
		_annotationButton->setToolTip(QCoreApplication::translate(
			"MeetingUI", "Only full-screen sharing can be annotated."));
	} else if (active && !_annotationBinding) {
		_annotationButton->setToolTip(QCoreApplication::translate(
			"MeetingUI", "The shared screen could not be mapped reliably."));
	} else {
		_annotationButton->setToolTip(QCoreApplication::translate(
			"MeetingUI", "Annotate the shared screen"));
	}
#endif
	setAnnotationInteractionEnabled(
		_coordinator && _coordinator->state() == OpenMeeting::MeetingState::InMeeting);
    auto nextPreview = active ? snapshot.preview : nullptr;
    if (_localScreenPreview && _localScreenPreview != nextPreview) {
        _localScreenPreview->SetFrameReadyCallback({});
        _localScreenPreview->DiscardLatest("screen", _localScreenPreview->generation());
        if (_localScreenTile) _localScreenTile->clearShareAnnotations();
    }
    _localScreenPreview = std::move(nextPreview);
    if (_localScreenPreview) {
        _localScreenPreview->SetFrameReadyCallback(makeVideoRenderReadyNotifier());
    }
	if (active && !_localScreenTile) {
		_localScreenTile = std::make_unique<VideoTileWidget>(QCoreApplication::translate("MeetingUI", "My Screen Share"), true, _stageContainer, true);
		_localScreenTile->setIdentity(QStringLiteral("local-screen"));
		_localScreenTile->setVideoActive(true);
		bindTileInteractions(_localScreenTile.get());
	} else if (!active && _localScreenTile) {
        if (_detachedShareIntent && _detachedShareIntent->local) {
            _detachedShareIntent.reset();
            retireSharedScreenWindow();
        }
		removeUserFromCanvases(_localScreenTile->renderKey().toStdString());
		if (_pinnedLocalTarget == livekit::LocalVideoTarget::ScreenShare) {
			_pinnedLocalTarget.reset();
			_pinnedRenderKey.clear();
		}
		_localScreenTile.reset();
	}
    if (_sharePresentationController) {
        syncShareToolbarMediaState();
        _sharePresentationController->setAnnotationAvailable(active && _annotationBinding.has_value());
        _sharePresentationController->setAnnotationActive(_annotationOverlay != nullptr);
        _sharePresentationController->onScreenShareSnapshot(snapshot);
    }
    syncScreenShareControls();
	QResizeEvent layout(size(), size());
	resizeEvent(&layout);
	syncPerimeterMediaLoadFreeze();
	scheduleViewportIntent(true);
}

void MeetingRoomWindow::openAnnotationOverlay() {
    if (_presentationRetired || (_remoteControlUi && _remoteControlUi->active())) return;
	if (_annotationOverlay || !_annotationBinding || !_coordinator ||
		_coordinator->state() != OpenMeeting::MeetingState::InMeeting) {
		return;
	}
	try {
		auto overlay = std::make_unique<AnnotationOverlayWindow>(
			*_annotationBinding, !_annotationOffscreenForDiagnostics);
		auto *raw = overlay.get();
		const QPointer<AnnotationOverlayWindow> guard(raw);
		connect(raw, &AnnotationOverlayWindow::closeRequested, this, [this, guard] {
			QMetaObject::invokeMethod(this, [this, guard] {
				if (guard && _annotationOverlay.get() == guard.data()) closeAnnotationOverlay();
			}, Qt::QueuedConnection);
		});
		connect(raw, &AnnotationOverlayWindow::bindingInvalidated, this, [this, guard] {
			if (!guard || _annotationOverlay.get() != guard.data()) return;
			auto retired = std::move(_annotationOverlay);
			retired.release()->deleteLater();
			invalidateAnnotationBinding();
			// The overlay's coordinates are invalid. Native ScreenShareSession
			// still validates source identity and owns capture termination.
		});
		_annotationOverlay = std::move(overlay);
		if (_sharePresentationController) {
			_sharePresentationController->setAnnotationActive(true);
			if (auto *toolbar = _sharePresentationController->toolbarWindow();
				toolbar && toolbar->isVisible()) {
				const int relBottom = toolbar->geometry().bottom() -
					(_sharePresentationController->sharedTargetScreen()
						? _sharePresentationController->sharedTargetScreen()->geometry().top()
						: 0);
				if (relBottom >= 0 && relBottom < 200) {
					_annotationOverlay->setTopBarOffset(std::max(12, relBottom + 10));
				}
			}
		}
	} catch (const std::exception &) {
		invalidateAnnotationBinding();
		ShowMeetingWarning(
			this,
			"meetingScreenAnnotationMappingError",
			"meetingScreenAnnotationMappingErrorDismiss",
			QCoreApplication::translate("MeetingUI", "Screen annotation"),
			QCoreApplication::translate("MeetingUI", "The shared screen could not be mapped reliably."));
	}
}

void MeetingRoomWindow::invalidateAnnotationBinding() {
	if (_annotationBinding) {
		_invalidAnnotationScope = InvalidAnnotationScope{
			std::move(_annotationBinding->share_session_id), _annotationBinding->source_epoch};
		_annotationBinding.reset();
	}
	if (_annotationButton) {
		_annotationButton->setEnabled(false);
		_annotationButton->setToolTip(QCoreApplication::translate(
			"MeetingUI", "The shared screen could not be mapped reliably."));
	}
	if (_sharePresentationController) {
		_sharePresentationController->setAnnotationAvailable(false);
		_sharePresentationController->setAnnotationActive(false);
	}
	syncScreenShareControls();
}

void MeetingRoomWindow::closeAnnotationOverlay() {
	if (_sharePresentationController) {
		_sharePresentationController->setAnnotationActive(false);
	}
	if (!_annotationOverlay) return;
	_annotationOverlay->closeOverlay();
	_annotationOverlay.reset();
}

void MeetingRoomWindow::setAnnotationInteractionEnabled(bool enabled) {
    enabled = enabled && !(_remoteControlUi && _remoteControlUi->active());
    if (_screenQualityButton) _screenQualityButton->setEnabled(enabled && _coordinator && _coordinator->screenShareSnapshot().quality_status != livekit::ScreenShareQualityStatus::Degraded);
	if (_annotationOverlay) _annotationOverlay->setInteractionEnabled(enabled);
	if (_annotationButton) _annotationButton->setEnabled(enabled && _annotationBinding.has_value());
    syncScreenShareControls();
}

void MeetingRoomWindow::setupCoordinatorBindings() {
    setupRemoteControl();
	if (!_coordinator) return;
	connect(_topBar, &RoomTopBarWidget::raisedHandsRequested, this, [this] {
		if (_activeSidebar != ActiveSidebar::Participants) switchSidebar(ActiveSidebar::Participants);
	});
    connect(_topBar, &RoomTopBarWidget::telemetryDetailsRequested, this, [this] {
        if (_telemetryDialog) {
            _telemetryDialog->showNormal(); _telemetryDialog->raise(); _telemetryDialog->activateWindow();
            return;
        }
        const auto context = _coordinator->diagnosticContext();
        _telemetryDialog = OpenLiveTelemetryDialog(this,
            {std::string(context.anonymous_session_id.View()), context.session_generation},
            livekit::telemetry::InstalledTelemetryHistoryStore(),
            [this] {
                if (_config.openSettingsPage)
                    _config.openSettingsPage(0, 0, shareOverlayDialogParent());
            }, _room);
    });
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::sessionStopping,
		this, [this] {
            stopLiveKitSession(false);
        }, Qt::DirectConnection);
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::topBarTelemetryChanged,
		_topBar, &RoomTopBarWidget::setTelemetrySummary);
	_bottomBar->shareScreenClicked() | rpl::on_next([this] { requestScreenShare(); }, lifetime());
	_bottomBar->setScreenShareAvailable(_coordinator->canStartScreenShare());
	_bottomBar->setWhiteboardHasContent(_coordinator->whiteboardHasContent());
	_bottomBar->setHandRaised(_coordinator->isLocalHandRaised());
	_bottomBar->setE2eeActive(_coordinator->requiresEncryption());
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::localHandRaisedChanged,
		_bottomBar, &RoomBottomBarWidget::setHandRaised);
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::whiteboardContentChanged,
		_bottomBar, &RoomBottomBarWidget::setWhiteboardHasContent);
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::screenShareAvailabilityChanged,
		_bottomBar, &RoomBottomBarWidget::setScreenShareAvailable);

	if (_coordinator->videoEffectController()) {
		syncVideoEffectPipelineBackground(
			_coordinator->videoEffectPipeline().get(),
			_coordinator->videoEffectController()->GetConfig());
		if (_bottomBar) {
			_bottomBar->setEffectsActive(
				_coordinator->videoEffectController()->GetConfig().HasAnyActiveEffect());
		}
	}
	if (_effectsDialog) {
		_effectsDialog->setExternalPipeline(_coordinator->videoEffectPipeline());
		_effectsDialog->setE2eeRequired(_coordinator->requiresEncryption());
		if (_effectsDialog->panel()) {
			_effectsDialog->panel()->bindVideoEffectController(_coordinator->videoEffectController().get());
			_effectsDialog->panel()->syncCatalogFromPluginHost();
		}
		syncEffectsDialogPreviewSource();
	}
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::videoEffectConfigChanged,
		this, [this](const QString &json) {
			if (_coordinator && _coordinator->videoEffectController()) {
				syncVideoEffectPipelineBackground(
					_coordinator->videoEffectPipeline().get(),
					_coordinator->videoEffectController()->GetConfig());
			}
			if (_effectsDialog && _effectsDialog->panel()) {
				_effectsDialog->panel()->setConfigJson(json);
			}
			if (_bottomBar && _coordinator && _coordinator->videoEffectController()) {
				_bottomBar->setEffectsActive(
					_coordinator->videoEffectController()->GetConfig().HasAnyActiveEffect());
			}
		});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::mediaPluginCatalogChanged,
		this, [this] {
			if (_effectsDialog && _effectsDialog->panel()) {
				_effectsDialog->setE2eeRequired(_coordinator->requiresEncryption());
				_effectsDialog->panel()->syncCatalogFromPluginHost();
			}
		});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::encryptionMediaStatusChanged,
		this, [this](const livekit::MediaEncryptionStatus &) {
			if (_effectsDialog && _coordinator) {
				_effectsDialog->setE2eeRequired(_coordinator->requiresEncryption());
			}
			if (_bottomBar && _coordinator) {
				_bottomBar->setE2eeActive(_coordinator->requiresEncryption());
			}
		});

	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::danmakuItemLaunched,
		this, [this](const cohavora::danmaku::DanmakuLaunchedItem &item) {
			if (_danmakuOverlay) {
				_danmakuOverlay->onItemLaunched(item);
			}
		});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::danmakuSentToChat,
		this, [this](const QString &msgId, const QString &text) {
			if (!_chatSidebar || text.isEmpty()) return;
			const int64_t seq = _coordinator
				? _coordinator->nextSequenceNumber()
				: (QDateTime::currentMSecsSinceEpoch() * 1000);
			OpenMeeting::ChatMessageItem item;
			item.id = msgId;
			item.senderIdentity = QStringLiteral("local");
			item.senderName = QCoreApplication::translate("MeetingUI", "%1 (Me)").arg(_config.displayName);
			item.text = text;
			item.timestamp = QDateTime::currentMSecsSinceEpoch();
			item.seq = seq;
			item.displayOrder = _coordinator ? _coordinator->nextChatDisplayOrder() : 0;
			item.isMine = true;
			item.status = OpenMeeting::MessageSendStatus::Sending;
			item.isPrivate = false;
			_chatSidebar->appendMessage(item);
			if (_coordinator) {
				_coordinator->sendChatMessage(text, msgId, seq, QString());
			}
			if (_agentCoordinator) {
				_agentCoordinator->recordMeetingChatMessage(item.senderName, text, true);
			}
		});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::danmakuPolicyChanged,
		this, [this](bool enabled, bool hostOnly) {
			if (_danmakuComposer) {
				_danmakuComposer->setPolicyState(enabled, hostOnly);
			}
			if (_bottomBar) {
				_bottomBar->setDanmakuPolicyState(enabled, hostOnly);
			}
		});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::danmakuSendFeedback,
		this, [this](int status, int retryAfterMs) {
			using Status = cohavora::danmaku::DanmakuSendStatus;
			const auto s = static_cast<Status>(status);
			QString hint;
			if (s == Status::RateLimited) {
				const double secs = std::max(0.1, std::ceil(retryAfterMs / 100.0) / 10.0);
				hint = QCoreApplication::translate("MeetingUI", "Please wait %1s before sending again")
					.arg(QString::number(secs, 'f', 1));
			} else if (s == Status::PolicyDisabled) {
				hint = QCoreApplication::translate("MeetingUI", "Danmaku is disabled by host");
			} else if (s == Status::HostOnlyRestricted) {
				hint = QCoreApplication::translate("MeetingUI", "Only host can send danmaku");
			} else if (s == Status::InvalidInput) {
				hint = QCoreApplication::translate("MeetingUI", "Message must be 1 to 80 characters");
			}
			if (_danmakuComposer && _danmakuComposerVisible) {
				if (s == Status::RateLimited) {
					_danmakuComposer->showRateLimitHint(retryAfterMs);
				} else if (!hint.isEmpty()) {
					_danmakuComposer->showStatusHint(hint);
				}
			} else if (_bottomBar && !hint.isEmpty()) {
				_bottomBar->showDanmakuHint(hint);
			}
		});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::pollStateJsonChanged,
		this, [this](const QString &stateJson, quint64 revision) {
			if (_pollPanel) {
				_pollPanel->onStateJson(stateJson, revision);
			}
		});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::pollAuthorityChanged,
		this, [this](const QString &hostIdentity, bool localIsAuthority) {
			if (_pollPanel) {
				_pollPanel->onAuthorityChanged(hostIdentity, localIsAuthority);
			}
			if (_danmakuComposer) {
				_danmakuComposer->setLocalAuthority(localIsAuthority);
			}
			if (_bottomBar) {
				_bottomBar->setDanmakuLocalAuthority(localIsAuthority);
			}
		});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::pollActionResult,
		this, [this](bool ok, const QString &errorCode, const QString &pollId) {
			if (_pollPanel) {
				_pollPanel->onActionResult(ok, errorCode, pollId);
			}
		});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::pollDetailResult,
		this, [this](quint64 requestId, bool ok, const QString &pollId, const QString &detailJson, const QString &errorCode) {
			if (_pollPanel) {
				_pollPanel->onDetailResult(requestId, ok, pollId, detailJson, errorCode);
			}
		});
	applyScreenShareSnapshot(_coordinator->screenShareSnapshot());
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::shareAnnotationReceived,
		this, [this](const QString &sender, const QByteArray &packet) {
			const auto object = QJsonDocument::fromJson(packet).object();
			const auto owner = object.value(QStringLiteral("shareOwner")).toString();
			const auto track = object.value(QStringLiteral("shareTrackSid")).toString();
			const auto revVal = object.value(QStringLiteral("revision"));
			const qint64 revision = revVal.isDouble() ? static_cast<qint64>(revVal.toDouble()) : 0;
			const auto inVideo = object.value(QStringLiteral("inVideo"));
			if (revision <= 0 || !inVideo.isBool() ||
				!cohavora::annotation::validEnvelope(sender.toStdString(), owner.toStdString(),
					track.toStdString(), quint64(revision), inVideo.toBool())) return;
			const auto share = _coordinator->screenShareSnapshot();
			const auto localOwner = (_cameraSessionManager ? *_cameraSessionManager :
				OpenMeeting::SessionManager::instance()).userId();
			if (_localScreenTile && share.state == livekit::ScreenShareState::Active && !share.paused &&
				cohavora::annotation::shouldProject(localOwner.toStdString(), share.track_sid,
					owner.toStdString(), track.toStdString(), 0, quint64(revision), inVideo.toBool())) {
				if (_localScreenTile->applyShareAnnotation(sender, object)) {
					if (_videoCanvas) _videoCanvas->updateTilePresentation(_localScreenTile->renderKey().toStdString(), true);
					if (_sharedWindow && _acceptedVideoPlan.detached_local) _sharedWindow->refreshAnnotations();
				}
				return;
			}
			const auto binding = _remoteVideoBindings.find(track);
			if (binding == _remoteVideoBindings.end() || !binding->second.screen ||
				binding->second.paused || binding->second.muted ||
				!livekit::IsTrackTicketActive(binding->second.ticket, binding->second.key)) return;
			if (!cohavora::annotation::shouldProject(binding->second.key.participant.identity,
				binding->second.key.publication_sid, owner.toStdString(), track.toStdString(),
				0, quint64(revision), inVideo.toBool())) return;
			const auto tile = _remoteScreenTiles.find(track);
			if (tile != _remoteScreenTiles.end() && tile->second->applyShareAnnotation(sender, object)) {
				if (_videoCanvas && tile->second->isVideoActive())
					_videoCanvas->updateTilePresentation(tile->second->renderKey().toStdString(), true);
				if (_sharedWindow && isDetachedShareFrame(track)) _sharedWindow->refreshAnnotations();
			}
		});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::screenShareChanged,
		this, [this](livekit::ScreenShareSnapshot snapshot) {
			applyScreenShareSnapshot(snapshot);
            const auto previousAudioError = _lastScreenAudioError;
            _lastScreenAudioError = snapshot.audio_error;
            if (snapshot.state == livekit::ScreenShareState::Active &&
                snapshot.audio_error != livekit::ScreenShareAudioError::None &&
                snapshot.audio_error != previousAudioError) {
                const auto message = snapshot.audio_error == livekit::ScreenShareAudioError::Unpublish
                    ? QCoreApplication::translate("MeetingUI", "Shared audio capture has stopped, but removal of its publication is not confirmed. Retry stopping shared audio or leave the meeting. Video sharing continues.")
                    : snapshot.audio_error == livekit::ScreenShareAudioError::Unavailable
                    ? QCoreApplication::translate("MeetingUI", "System audio sharing is unavailable. Video sharing continues.")
                    : QCoreApplication::translate("MeetingUI", "Shared audio could not be started or its selected output became unavailable. Audio capture has stopped. Video sharing continues.");
                ShowMeetingWarning(this, "meetingScreenShareAudioFailure", "meetingScreenShareAudioFailureDismiss",
                    QCoreApplication::translate("MeetingUI", "Shared audio"), message);
            }
			if (snapshot.error == livekit::ScreenShareError::None) return;
			QString message;
			if (snapshot.error == livekit::ScreenShareError::PermissionDenied)
				message = QCoreApplication::translate("MeetingUI", "Screen sharing permission was denied. You can try again and allow access in the system picker.");
			else if (snapshot.error == livekit::ScreenShareError::Capture)
				message = QCoreApplication::translate("MeetingUI", "The selected screen or window is no longer available. Sharing has stopped. You can select another source.");
			else if (snapshot.error == livekit::ScreenShareError::Publish)
				message = QCoreApplication::translate("MeetingUI", "Unable to publish the screen share. Capture has stopped. Check your connection and publishing permissions, then try again.");
			else message = QCoreApplication::translate("MeetingUI", "Local capture has stopped, but remote unpublishing is not yet confirmed. Try stopping again or leave the meeting.");
			ShowMeetingWarning(this, "meetingScreenShareFailure", "meetingScreenShareFailureDismiss",
				QCoreApplication::translate("MeetingUI", "Screen Sharing"), message);
		});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::screenShareSourcesReady,
		this, [this](const std::vector<livekit::DesktopSource> &sources) {
			handleScreenShareSources(sources);
		});

	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::remoteVideoTrackAvailable,
	        this, [this](const QString &id, std::shared_ptr<livekit::Track> track) {
			if (!_coordinator) return;
			const auto presentation = _coordinator->participantPresentation(id);
			if (!presentation) return;
			for (const auto &value : presentation->videoTracks) {
				if (value.track != track ||
					!_coordinator->isParticipantPresentationCurrent(*presentation, &value)) continue;
				const bool isScreen = track && track->source() == livekit::TrackSource::ScreenShareVideo;
				const bool cameraTileAlreadyPlaced = !isScreen &&
					_usingGpuBackend.load(std::memory_order_acquire) &&
					_remoteTiles.find(id) != _remoteTiles.end();
				attachRemoteVideo(*presentation, value, true, !cameraTileAlreadyPlaced);
				return;
			}
		});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::videoDemandPlanAccepted,
		this, &MeetingRoomWindow::applyAcceptedVideoDemandPlan);
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::remoteVideoTrackUnavailable,
	        this, [this](const QString &, const QString &trackSid) { removeRemoteVideo(trackSid); });
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::participantJoined,
	        this, [this](const QString &id, const QString &) {
		if (!_coordinator) return;
		if (const auto presentation = _coordinator->participantPresentation(id)) {
			applyParticipantPresentation(*presentation);
		}
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::participantLeft,
	        this, &MeetingRoomWindow::onRemoteParticipantLeft);
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::participantDisconnected,
	        this, [](const QString &, livekit::RoomDisconnectReason reason) {
		if (reason == livekit::RoomDisconnectReason::Unknown) return;
		LogToConsole(LogCategory::Participant, "PARTICIPANT_DISCONNECTED", QString::fromLatin1(livekit::ToString(reason)));
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::localTrackPublished,
	        this, [](const QString &, const QString &, bool isVideo) {
		LogToConsole(LogCategory::Media, "LOCAL_TRACK_PUBLISHED", isVideo ? QStringLiteral("video") : QStringLiteral("audio"));
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::participantEncryptionStatusChanged,
	        this, [](const QString &, bool isEncrypted) {
		LogToConsole(LogCategory::Connection, "E2EE_PARTICIPANT", isEncrypted ? QStringLiteral("encrypted") : QStringLiteral("unencrypted"));
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::e2eeStateChanged,
	        this, [](const QString &, const QString &, livekit::EncryptionState state) {
		const char* label = "UNKNOWN";
		switch (state) {
			case livekit::EncryptionState::NEW: label = "NEW"; break;
			case livekit::EncryptionState::OK: label = "OK"; break;
			case livekit::EncryptionState::ENCRYPTION_FAILED: label = "ENCRYPTION_FAILED"; break;
			case livekit::EncryptionState::DECRYPTION_FAILED: label = "DECRYPTION_FAILED"; break;
			case livekit::EncryptionState::MISSING_KEY: label = "MISSING_KEY"; break;
			case livekit::EncryptionState::INTERNAL_ERROR: label = "INTERNAL_ERROR"; break;
			case livekit::EncryptionState::KEY_RATCHETED: label = "KEY_RATCHETED"; break;
		}
		LogToConsole(LogCategory::Connection, "E2EE_STATE", QString::fromLatin1(label));
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::remoteTrackMuted,
	        this, [this](const QString &id, bool isVideo, bool muted) {
		onRemoteTrackMuted(id, isVideo, muted);
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::activeSpeakersChanged,
	        this, &MeetingRoomWindow::updateActiveSpeakers);
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::transcriptionReceived,
	        this, &MeetingRoomWindow::onMeetingTranscriptionReceived);
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::meetingDetailUpdated,
	        this, &MeetingRoomWindow::onMeetingDetailUpdated);
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::roomInfoUpdated,
	        this, [this](const OpenMeeting::MeetingRoomInfo &info) {
		if (!_coordinator || info.name.isEmpty() ||
			!_coordinator->meetingDetail().meetingName.isEmpty()) {
			return;
		}
		const QString meetingId = _coordinator->currentMeetingId();
		setWindowTitle(meetingId.isEmpty()
			? QCoreApplication::translate("MeetingUI", "Cohavora - %1").arg(info.name)
			: QCoreApplication::translate("MeetingUI", "Cohavora - %1 - Meeting ID: %2").arg(info.name, meetingId));
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::roomMoved,
	        this, [this](const OpenMeeting::MeetingRoomInfo &info) {
		LogToConsole(LogCategory::Connection, "ROOM_MOVED", QStringLiteral("moved"));
		if (!_coordinator || info.name.isEmpty() ||
			!_coordinator->meetingDetail().meetingName.isEmpty()) {
			return;
		}
		const QString meetingId = _coordinator->currentMeetingId();
		setWindowTitle(meetingId.isEmpty()
			? QCoreApplication::translate("MeetingUI", "Cohavora - %1").arg(info.name)
			: QCoreApplication::translate("MeetingUI", "Cohavora - %1 - Meeting ID: %2").arg(info.name, meetingId));
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::roomSidChanged,
	        this, [](const QString &) {
		LogToConsole(LogCategory::Connection, "ROOM_SID_CHANGED", QStringLiteral("updated"));
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::participantsUpdated,
	        this, [this, previousRaised = std::set<QString>{}](const std::vector<OpenMeeting::ParticipantInfo> &list) mutable {
		const QString ownAgentId = _roomAgentPublisher
			? _roomAgentPublisher->activeAgentIdentity()
			: QString();
		int agentCount = 0;
		int visibleParticipantCount = 0;
		int raisedHandCount = 0;
		std::set<QString> remoteRaised;
		QString firstRaisedName;
		int newlyRaised = 0;
		std::vector<QString> staleAgentIdentities;
		QString primaryAgentName;
		QString bestAgentState;
		int bestAgentPriority = -1;
		const auto agentStatePriority = [](const QString &state) -> int {
			const QString lower = state.trimmed().toLower();
			if (lower == QStringLiteral("speaking")) return 4;
			if (lower == QStringLiteral("thinking")) return 3;
			if (lower == QStringLiteral("listening")) return 2;
			if (lower == QStringLiteral("initializing")) return 1;
			return 0;
		};
		for (const auto &p : list) {
			const bool hiddenAgent = p.isAgent ||
				(!ownAgentId.isEmpty() && p.identity == ownAgentId);
			if (hiddenAgent) {
				if (ownAgentId.isEmpty() || p.identity != ownAgentId) {
					++agentCount;
					const QString display = p.name.trimmed().isEmpty() ? p.identity : p.name.trimmed();
					if (primaryAgentName.isEmpty()) {
						primaryAgentName = display;
					}
					const int prio = agentStatePriority(p.agentState);
					if (prio > bestAgentPriority) {
						bestAgentPriority = prio;
						bestAgentState = p.agentState;
						if (!display.isEmpty()) {
							primaryAgentName = display;
						}
					}
				}
				_remoteParticipantNames.erase(p.identity);
				if (_remoteTiles.count(p.identity) > 0) {
					staleAgentIdentities.push_back(p.identity);
				}
				continue;
			}
			++visibleParticipantCount;
			if (p.isHandRaised) ++raisedHandCount;
			if (p.isLocal) {
				if (_localTile) {
					_localTile->setConnectionQuality(p.connectionQuality);
					_localTile->setHandRaised(p.isHandRaised);
				}
				if (_topBar) {
					_topBar->setLocalConnectionQuality(p.connectionQuality);
				}
				continue;
			}
			if (p.isHandRaised) {
				remoteRaised.insert(p.identity);
				if (!previousRaised.count(p.identity)) {
					if (newlyRaised++ == 0) firstRaisedName = p.name.isEmpty() ? p.identity : p.name;
				}
			}
			_remoteParticipantNames[p.identity] =
				p.name.isEmpty() ? p.identity : p.name;
			auto it = _remoteTiles.find(p.identity);
			if (it != _remoteTiles.end() && it->second) {
				if (!p.name.isEmpty() && it->second->displayName() != p.name) {
					it->second->setDisplayName(p.name);
				}
				it->second->setAudioMuted(p.isAudioMuted);
				it->second->setConnectionQuality(p.connectionQuality);
				it->second->setHandRaised(p.isHandRaised);
			}
		}
		for (const auto &agentId : staleAgentIdentities) {
			onRemoteParticipantLeft(agentId);
		}
		if (_chatSidebar) {
			_chatSidebar->setParticipants(list);
		}
		_participantCount = visibleParticipantCount;
		_bottomBar->setParticipantCount(_participantCount);
		_bottomBar->setRaisedHandCount(raisedHandCount);
		_topBar->setRaisedHandCount(raisedHandCount);
		previousRaised = std::move(remoteRaised);
		if (newlyRaised > 0) _topBar->showRaisedHandsNotice(firstRaisedName, newlyRaised);
		if (_sharePresentationController) _sharePresentationController->setRaisedHandCount(raisedHandCount);
		if (_sharePresentationController) _sharePresentationController->setParticipantCount(_participantCount);
		_hasRemoteRoomAgent = (agentCount > 0);
		_remoteRoomAgentName = primaryAgentName;
		_remoteRoomAgentState = bestAgentState;
		_remoteRoomAgentCount = agentCount;
		refreshTopBarAgentStatus();
		if (_coordinator && _coordinator->remoteVideoTracksRevision() != _lastSyncedVideoTracksRevision) {
			refreshRemoteVideoPresentations();
		}
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::trackSubscriptionPermissionChanged,
	        this, [](const QString &, const QString &, const QString &, bool allowed) {
		LogToConsole(LogCategory::Connection, "SUBSCRIPTION_PERMISSION", allowed ? QStringLiteral("allowed") : QStringLiteral("denied"));
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::trackSubscriptionFailed,
	        this, [](const QString &, const QString &, const QString &, livekit::TrackPublication::SubscriptionError error) {
		LogToConsole(LogCategory::Connection, "SUBSCRIPTION_FAILED", QString::fromLatin1(livekit::ToString(error)));
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::localAudioMuteChanged,
	        this, [this](bool muted) {
		// A notification queued during recovery may arrive after its interrupt
		// has cleared. The bound room's live coordinator remains authoritative.
		if ((_room || _mediaIntent.snapshot().active_interrupts != 0) &&
			_coordinator->isLocalAudioMuted() != muted) return;
		_config.audioMuted = muted;
		if (_localRecorderMicMuted) {
			_localRecorderMicMuted->store(muted, std::memory_order_release);
		}
		_bottomBar->setAudioMuted(muted);
		_localTile->setAudioMuted(muted);
		syncShareToolbarMediaState();
		if (_wasapiCap) {
			queueMicrophoneMute(muted);
		}
		if (!_applyingSystemMediaIntent && !_pushToTalkActive && !_mediaPreparation &&
			_mediaIntentGeneration != 0 && _mediaIntent.snapshot().active_interrupts == 0 &&
			_mediaIntent.snapshot().mic_desired == muted) {
			_mediaIntent.SetUserMicDesired(_mediaIntentGeneration, !muted);
		}
	});
	bindLocalCameraControls();
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::kickedOff,
	        this, &MeetingRoomWindow::onKickedOff);
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::meetingKickOff,
	        this, &MeetingRoomWindow::onMeetingKickOff);
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::remoteMuteRequested,
	        this, &MeetingRoomWindow::onRemoteMuteRequested);
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::hostRoleChanged,
	        this, &MeetingRoomWindow::onHostRoleChanged);
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::meetingDetailUpdated,
	        this, &MeetingRoomWindow::onMeetingDetailUpdated);
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::stateChanged,
	        this, [this](OpenMeeting::MeetingState state, const QString &detail) {
		_bottomBar->setScreenShareAvailable(_coordinator->canStartScreenShare());
		if (state != OpenMeeting::MeetingState::InMeeting) {
			_defaultScreenSharePending = false;
		}
		if (state == OpenMeeting::MeetingState::Leaving
			|| state == OpenMeeting::MeetingState::Failed) {
			invalidateCameraCompletion();
			applyScreenShareSnapshot({});
		}
		QPointer<MeetingRoomWindow> guard(this);
		const bool wasReconnectingBeforeUi = _wasReconnecting;
		updateRecoveryStateUi(state, detail);
		if (!guard) {
			return;
		}
		if (_mediaIntentGeneration != 0) {
			if (state == OpenMeeting::MeetingState::Reconnecting) {
				_mediaIntent.OnReconnectStarted(_mediaIntentGeneration);
			} else if (state == OpenMeeting::MeetingState::InMeeting &&
				(wasReconnectingBeforeUi ||
				 (_mediaIntent.snapshot().active_interrupts & cohavora::media::kInterruptNetworkReconnect) != 0)) {
				const auto tr = _mediaIntent.OnReconnected(_mediaIntentGeneration);
				if (tr.accepted && tr.actions != cohavora::media::kMediaActionNone) {
					ScopedSystemMediaIntentApply scoped(this);
					if ((tr.actions & cohavora::media::kMediaActionResumeMic) != 0 && _config.audioMuted) {
						requestLocalMicrophone(false);
					}
					if ((tr.actions & cohavora::media::kMediaActionResumeCam) != 0 && !cameraControlActive()) {
						requestLocalCamera(true);
					}
					if ((tr.actions & cohavora::media::kMediaActionResumeShare) != 0 &&
						_coordinator &&
						_coordinator->screenShareSnapshot().state == livekit::ScreenShareState::Active &&
						_coordinator->screenShareSnapshot().paused) {
						_coordinator->setScreenSharePaused(false);
					}
				}
			}
		}
		if (state == OpenMeeting::MeetingState::InMeeting) {
			_room = _coordinator->room();
			const auto preferences = OpenMeeting::SessionManager::instance().mediaPreferences();
			// Apply stored join preferences only once; subsequent Reconnecting -> InMeeting
			// transitions (both SignalReconnect and FullReconnect) must preserve the user's
			// in-meeting speaker mute state.
			if (!_speakerStateInitialized) {
				_speakerRequestedMuted = !preferences.enableSpeaker;
				_speakerStateInitialized = true;
			}
			const bool muted = _speakerRequestedMuted;
			if (_speakerConfiguredRoom.lock() != _room) {
				_speakerConfiguredRoom = _room;
#ifdef Q_OS_LINUX
				requestSpeakerDevice(preferences.speakerDeviceId, true);
#elif defined(Q_OS_WIN)
				observeWindowsSpeakerEndpoint(preferences.speakerDeviceId);
#else
				if (!selectSpeakerDevice(preferences.speakerDeviceId)
					&& !preferences.speakerDeviceId.isEmpty()) {
					selectSpeakerDevice(QString());
				}
#endif
				setSpeakerOutputMuted(muted);
			} else {
#ifdef Q_OS_LINUX
				if (!_speakerDevicePending) applyEffectiveSpeakerMute();
#else
				applyEffectiveSpeakerMute();
#endif
			}
			restoreParticipantPresentations();
			maybeAutoStartMeetingTranslation();
		}
		notifyMeetingCameraPreviewSourceChanged();
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::errorOccurred,
	        this, [this](const QString &title, const QString &message) {
		if (_closingForSessionInvalidation ||
			OpenMeeting::SessionManager::instance().isSessionInvalidating() ||
			!_coordinator) {
			return;
		}
		const auto state = _coordinator->state();
		if (state == OpenMeeting::MeetingState::Failed) {
			invalidateCameraCompletion();
			QPointer<MeetingRoomWindow> guard(this);
			LogToConsole(LogCategory::Error, "SESSION_STARTUP", QString("%1: %2").arg(title, message));
			if (!guard) {
				return;
			}
			showDepartureNotice(title, message, QMessageBox::Critical);
			return;
		}
		LogToConsole(LogCategory::Error, "SESSION_OPERATION", QString("%1: %2").arg(title, message));
		if (state == OpenMeeting::MeetingState::Leaving ||
			state == OpenMeeting::MeetingState::Idle ||
			!isVisible()) {
			showStandaloneNotice(
				QStringLiteral("meetingOperationError"),
				QMessageBox::Warning,
				title,
				message);
			return;
		}
		auto *notice = new QMessageBox(QMessageBox::Warning, title, message,
			QMessageBox::Ok, this);
		notice->setObjectName(QStringLiteral("meetingOperationError"));
		notice->setAttribute(Qt::WA_DeleteOnClose);
		notice->open();
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::meetingDisconnected,
	        this, [this](livekit::RoomDisconnectReason reason) {
		if (_closingForSessionInvalidation ||
			OpenMeeting::SessionManager::instance().isSessionInvalidating()) {
			stopLiveKitSession(false);
			close();
			return;
		}
		if (_departureNotice) {
			stopLiveKitSession(false);
			return;
		}
		if (!_pendingDepartureTitle.isEmpty()) {
			const auto title = _pendingDepartureTitle;
			const auto message = _pendingDepartureMessage;
			_pendingDepartureTitle.clear();
			_pendingDepartureMessage.clear();
			if (!_standaloneDepartureNoticeShown) {
				_standaloneDepartureNoticeShown = true;
				closeAnnotationOverlay();
				_annotationBinding.reset();
				showStandaloneNotice(
					QStringLiteral("meetingDepartureNotice"),
					QMessageBox::Warning,
					title,
					message);
			}
			stopLiveKitSession(false);
			close();
			return;
		}
		if (reason != livekit::RoomDisconnectReason::UserLeave &&
			!_standaloneDepartureNoticeShown) {
			_standaloneDepartureNoticeShown = true;
			closeAnnotationOverlay();
			_annotationBinding.reset();
			QMessageBox::Icon icon = QMessageBox::Warning;
			QString title;
			QString message;
			switch (reason) {
			case livekit::RoomDisconnectReason::NetworkError:
			case livekit::RoomDisconnectReason::SignalClose:
			case livekit::RoomDisconnectReason::ConnectionTimeout:
			case livekit::RoomDisconnectReason::MediaFailure:
				title = QCoreApplication::translate("MeetingUI", "Connection Lost");
				message = QCoreApplication::translate(
					"MeetingUI",
					"The meeting connection was lost and could not be restored. Please check your network and join again.");
				break;
			case livekit::RoomDisconnectReason::RoomDeleted:
			case livekit::RoomDisconnectReason::RoomClosed:
				icon = QMessageBox::Information;
				title = QCoreApplication::translate("MeetingUI", "Meeting Ended");
				message = QCoreApplication::translate(
					"MeetingUI",
					"This meeting has ended and you have been disconnected.");
				break;
			case livekit::RoomDisconnectReason::ServerShutdown:
				title = QCoreApplication::translate("MeetingUI", "Server Disconnected");
				message = QCoreApplication::translate(
					"MeetingUI",
					"The meeting server closed the connection. Please try joining again later.");
				break;
			case livekit::RoomDisconnectReason::ParticipantRemoved:
				title = QCoreApplication::translate("MeetingUI", "Removed from Meeting");
				message = QCoreApplication::translate(
					"MeetingUI",
					"You have been removed from the meeting.");
				break;
			case livekit::RoomDisconnectReason::Unknown:
			case livekit::RoomDisconnectReason::DuplicateIdentity:
			case livekit::RoomDisconnectReason::UserLeave:
			case livekit::RoomDisconnectReason::StateMismatch:
			case livekit::RoomDisconnectReason::JoinFailure:
			case livekit::RoomDisconnectReason::Migration:
			case livekit::RoomDisconnectReason::UserUnavailable:
			case livekit::RoomDisconnectReason::UserRejected:
			case livekit::RoomDisconnectReason::SipTrunkFailure:
			case livekit::RoomDisconnectReason::AgentError:
				title = QCoreApplication::translate("MeetingUI", "Disconnected from Meeting");
				message = QCoreApplication::translate(
					"MeetingUI",
					"You were disconnected from the meeting unexpectedly. Please try joining again.");
				break;
			}
			showStandaloneNotice(
				QStringLiteral("meetingDepartureNotice"),
				icon,
				title,
				message);
		}
		stopLiveKitSession(false);
		close();
	});
	connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::meetingLeft,
	        this, [this]() {
		invalidateCameraCompletion();
		if (!_pendingDepartureTitle.isEmpty()) {
			// Capture callbacks were revoked by sessionStopping; the non-modal
			// notice remains responsive while native cleanup finishes separately.
			stopLiveKitSession();
			const auto title = _pendingDepartureTitle;
			const auto message = _pendingDepartureMessage;
			_pendingDepartureTitle.clear();
			_pendingDepartureMessage.clear();
			showDepartureNotice(title, message);
			return;
		}
		if (_departureNotice) {
			// Revoke presentation immediately while capture retirement completes.
			stopLiveKitSession();
			return;
		}
		stopLiveKitSession(false);
		close();
	});

	if (const auto meetingId = effectiveMeetingId(); !meetingId.isEmpty()) {
		if (_topBar) _topBar->setMeetingId(meetingId);
		setWindowTitle(QCoreApplication::translate("MeetingUI", "Cohavora - Meeting ID: %1").arg(meetingId));
	}

	updateRecoveryStateUi(_coordinator->state());
}

void MeetingRoomWindow::closeStandaloneNotices() {
	const auto widgets = QApplication::topLevelWidgets();
	for (QWidget *widget : widgets) {
		auto *notice = qobject_cast<QMessageBox *>(widget);
		if (notice && !notice->parentWidget() &&
			notice->property("meetingStandaloneNotice").toBool()) {
			notice->close();
		}
	}
}

void MeetingRoomWindow::showStandaloneNotice(
		const QString &objectName,
		QMessageBox::Icon icon,
		const QString &title,
		const QString &message) {
	auto *notice = new QMessageBox(icon, title, message, QMessageBox::Ok, nullptr);
	notice->setObjectName(objectName);
	notice->setProperty("meetingStandaloneNotice", true);
	notice->setAttribute(Qt::WA_DeleteOnClose);
	notice->setAttribute(Qt::WA_QuitOnClose, false);
	notice->setWindowModality(Qt::NonModal);
	notice->setWindowFlag(Qt::WindowStaysOnTopHint, true);
	notice->setMinimumSize(460, 180);
	AppTheme::setTone(*notice, AppTheme::Tone::Light);
	notice->show();
	notice->raise();
	notice->activateWindow();
}

void MeetingRoomWindow::showDepartureNotice(const QString &title, const QString &message,
		QMessageBox::Icon icon) {
	if (_departureNotice || _closeRequested || _closingForSessionInvalidation ||
		OpenMeeting::SessionManager::instance().isSessionInvalidating()) {
		return;
	}
	// A screen-sized TOPMOST annotation surface can otherwise remain above the
	// meeting-owned dialog during the short kick/leave transition.
	closeAnnotationOverlay();
	_annotationBinding.reset();
	// Do not retain the retired meeting HWND as the native owner.  In particular,
	// QDialog::open() creates a window-modal owner chain while Room teardown is
	// changing that owner's native state.  A standalone non-modal notice keeps
	// its input HWND enabled and still avoids a nested event loop.
	auto *notice = new QMessageBox(icon, title, message, QMessageBox::Ok, nullptr);
	notice->setObjectName("meetingDepartureNotice");
	notice->setAttribute(Qt::WA_DeleteOnClose);
	notice->setAttribute(Qt::WA_QuitOnClose, false);
	notice->setWindowModality(Qt::NonModal);
	notice->setWindowFlag(Qt::WindowStaysOnTopHint, true);
	notice->setMinimumSize(460, 180);
	AppTheme::setTone(*notice, AppTheme::Tone::Light);
	_departureNotice = notice;
	connect(notice, &QDialog::finished, this, [this]() {
		_departureNotice.clear();
		_pendingDepartureTitle.clear();
		_pendingDepartureMessage.clear();
		close();
	});
	notice->show();
	notice->raise();
	notice->activateWindow();
}

void MeetingRoomWindow::dismissDepartureNotice() {
	_pendingDepartureTitle.clear();
	_pendingDepartureMessage.clear();
	if (!_departureNotice) return;
	auto *notice = _departureNotice.data();
	_departureNotice.clear();
	QObject::disconnect(notice, nullptr, this, nullptr);
	notice->close();
}

void MeetingRoomWindow::onKickedOff(const QString &reason, int reasonCode) {
	if (_closingForSessionInvalidation ||
		OpenMeeting::SessionManager::instance().isSessionInvalidating()) {
		return;
	}
	invalidateCameraCompletion();
	if (_pendingDepartureTitle.isEmpty()) {
		_pendingDepartureTitle = QCoreApplication::translate("MeetingUI", "Remove from Meeting");
		_pendingDepartureMessage = QCoreApplication::translate(
			"MeetingUI", "You were removed from the meeting by the host.\nReason: %1 (code: %2)")
			.arg(reason.isEmpty() ? QCoreApplication::translate("MeetingUI", "Not Specified") : reason)
			.arg(reasonCode);
	}
}

void MeetingRoomWindow::onMeetingKickOff(livekit::RoomDisconnectReason reason) {
	if (reason != livekit::RoomDisconnectReason::DuplicateIdentity) {
		return;
	}
	if (_closingForSessionInvalidation ||
		OpenMeeting::SessionManager::instance().isSessionInvalidating()) {
		LogToConsole(LogCategory::Connection, "DUPLICATE_IDENTITY_SUPPRESSED",
		             "[UI] Suppress room-level dialog while account session is invalidating");
		return;
	}

	invalidateCameraCompletion();
	QPointer<MeetingRoomWindow> guard(this);
	LogToConsole(LogCategory::Connection, "DUPLICATE_IDENTITY",
	             "[UI] Show duplicate login dialog");
	if (!guard) return;
	showDepartureNotice(
	                     QCoreApplication::translate("MeetingUI", "Meeting Left"),
	                     QCoreApplication::translate("MeetingUI", "Your account joined this meeting on another device. This client has been disconnected."));
}

void MeetingRoomWindow::onSessionInvalidated(OpenMeeting::SessionInvalidationReason reason) {
	invalidateCameraCompletion();
	dismissDepartureNotice();
	closeStandaloneNotices();
	if (_closingForSessionInvalidation) {
		return;
	}
	QPointer<MeetingRoomWindow> guard(this);
	endPushToTalk();
	if (!guard || _closingForSessionInvalidation) return;
	_closingForSessionInvalidation = true;
	LogToConsole(LogCategory::Connection, "SESSION_INVALIDATED",
	             QString("[UI] Close meeting window for invalidated account session, reason=%1")
	                 .arg(static_cast<int>(reason)));

	// Do not show duplicate dialogs in the meeting window; MeetingMainWindow handles global prompts and re-authentication.
	if (guard) {
		guard->close();
	}
}

void MeetingRoomWindow::onRemoteMuteRequested(bool isVideo, bool mute, const QString &operatorId) {
	const auto operatorName = resolveParticipantDisplayName(_coordinator, operatorId, QString());
	if (isVideo) {
		if (mute) {
			const QPointer<MeetingRoomWindow> guard(this);
			requestLocalCamera(false);
			if (!guard) return;
			updateVideoLayout();
			if (!guard) return;
			const auto notice = QCoreApplication::translate("MeetingUI", "Host [%1] turned off your camera").arg(operatorName);
			LogToConsole(LogCategory::Media, "VIDEO", notice);
			if (!guard) return;
			QToolTip::showText(mapToGlobal(QPoint(width() / 2, 48)), Qt::convertFromPlainText(notice), this, rect(), 4500);
		} else {
			if (auto *existing = findChild<QMessageBox *>(QStringLiteral("remoteCameraEnablePrompt"))) {
				existing->raise();
				existing->activateWindow();
				return;
			}
			auto *box = new QMessageBox(QMessageBox::Question,
				QCoreApplication::translate("MeetingUI", "Request to Enable Camera"),
				QCoreApplication::translate("MeetingUI", "Host [%1] would like you to turn on your camera. Allow?").arg(operatorName),
				QMessageBox::Yes | QMessageBox::No, this);
			box->setObjectName(QStringLiteral("remoteCameraEnablePrompt"));
			box->setAttribute(Qt::WA_DeleteOnClose);
			box->setWindowModality(Qt::WindowModal);
			connect(box, &QMessageBox::finished, this, [this](int result) {
				if (result == QMessageBox::Yes) {
					const QPointer<MeetingRoomWindow> guard(this);
					requestLocalCamera(true);
					if (guard) guard->updateVideoLayout();
				}
			});
			box->open();
		}
	} else {
		if (mute) {
			requestLocalMicrophone(true);
			const auto notice = QCoreApplication::translate("MeetingUI", "Host [%1] muted you").arg(operatorName);
			LogToConsole(LogCategory::Media, "AUDIO", notice);
			QToolTip::showText(mapToGlobal(QPoint(width() / 2, 48)), Qt::convertFromPlainText(notice), this, rect(), 4500);
		} else {
			if (auto *existing = findChild<QMessageBox *>(QStringLiteral("remoteMicUnmutePrompt"))) {
				existing->raise();
				existing->activateWindow();
				return;
			}
			auto *box = new QMessageBox(QMessageBox::Question,
				QCoreApplication::translate("MeetingUI", "Request to Unmute"),
				QCoreApplication::translate("MeetingUI", "Host [%1] would like you to unmute your microphone. Allow?").arg(operatorName),
				QMessageBox::Yes | QMessageBox::No, this);
			box->setObjectName(QStringLiteral("remoteMicUnmutePrompt"));
			box->setAttribute(Qt::WA_DeleteOnClose);
			box->setWindowModality(Qt::WindowModal);
			connect(box, &QMessageBox::finished, this, [this](int result) {
				if (result == QMessageBox::Yes) {
					requestLocalMicrophone(false);
				}
			});
			box->open();
		}
	}
}

void MeetingRoomWindow::onMeetingDetailUpdated(const OpenMeeting::MeetingDetail &detail) {
	if (!detail.meetingName.isEmpty()) {
		setWindowTitle(QCoreApplication::translate("MeetingUI", "Cohavora - %1 - Meeting ID: %2").arg(detail.meetingName).arg(detail.meetingId));
	}
	if (_topBar && !detail.meetingId.isEmpty()) {
		_topBar->setMeetingId(detail.meetingId);
	}
	if (_chatSidebar && !detail.meetingId.isEmpty()) {
		_chatSidebar->setMeetingInfo(detail.meetingId, windowTitle());
		loadPersistedMeetingChat();
	}
	if (_transcriptSidebar && !detail.meetingId.isEmpty()) {
		_transcriptSidebar->setMeetingInfo(detail.meetingId, windowTitle());
		loadPersistedMeetingTranscript();
	}
	if (_participantsSidebar) {
		_participantsSidebar->updateParticipants(_coordinator ? _coordinator->participants() : std::vector<OpenMeeting::ParticipantInfo>{});
	}
}

void MeetingRoomWindow::onHostRoleChanged(const QString &newHostId, const QString &operatorName) {
	LogToConsole(LogCategory::Participant, "HOST", QCoreApplication::translate("MeetingUI", "Host transferred to: %1 (by: %2)").arg(newHostId).arg(operatorName));
	if (auto *existing = findChild<QMessageBox *>(QStringLiteral("hostRoleChangedNotice"))) {
		existing->close();
	}
	auto *box = new QMessageBox(QMessageBox::Information,
		QCoreApplication::translate("MeetingUI", "Host Changed"),
		QCoreApplication::translate("MeetingUI", "Participant [%1] is now the host").arg(newHostId),
		QMessageBox::Ok, this);
	box->setObjectName(QStringLiteral("hostRoleChangedNotice"));
	box->setAttribute(Qt::WA_DeleteOnClose);
	box->setWindowModality(Qt::NonModal);
	box->show();
}

void MeetingRoomWindow::beginLeaveTimingObservation() {
	if (!_coordinator) return;
	auto sample = _coordinator->beginLeaveTiming();
	QPointer<MeetingRoomWindow> room(this);
	QPointer<QWidget> before;
	for (auto *widget : QApplication::topLevelWidgets()) {
		if (widget->objectName() == QStringLiteral("MeetingMainWindow")) { before = widget; break; }
	}
	ObserveTimingBoundary(sample, [room, before] {
		return (!room || !room->isVisible()) && before && before->isVisible();
	});
}

bool MeetingRoomWindow::requiresLeaveConfirmationOnClose() const {
	if (_preparingMedia || _closeRequested || _closingForSessionInvalidation ||
		_departureNotice ||
		OpenMeeting::SessionManager::instance().isSessionInvalidating()) {
		return false;
	}
	if (!_coordinator) {
		return false;
	}
	const auto state = _coordinator->state();
	return state != OpenMeeting::MeetingState::Idle &&
		state != OpenMeeting::MeetingState::Leaving &&
		state != OpenMeeting::MeetingState::Failed;
}

void MeetingRoomWindow::handleEndMeetingClicked() {
	if (!requiresLeaveConfirmationOnClose()) { close(); return; }
	if (auto *existing = findChild<QMessageBox *>(QStringLiteral("meetingLeaveConfirmation"))) {
		existing->raise();
		existing->activateWindow();
		return;
	}
	auto leaveOnly = [this]() {
		beginLeaveTimingObservation();
		QPointer<MeetingRoomWindow> guard(this);
		stopLiveKitSession(false);
		if (!guard) return;
		if (_coordinator) {
			_coordinator->leaveMeetingAsync(false);
		}
		if (guard) guard->close();
	};
	if (_coordinator && _coordinator->isHost()) {
		auto *box = new QMessageBox(this);
		box->setObjectName(QStringLiteral("meetingLeaveConfirmation"));
		box->setAttribute(Qt::WA_DeleteOnClose);
		box->setWindowModality(Qt::WindowModal);
		box->setWindowTitle(QCoreApplication::translate("MeetingUI", "End Meeting"));
		box->setText(QCoreApplication::translate("MeetingUI", "You are the host. How would you like to leave?"));
		auto *leaveBtn = box->addButton(QCoreApplication::translate("MeetingUI", "Leave Only"), QMessageBox::ActionRole);
		auto *endBtn = box->addButton(QCoreApplication::translate("MeetingUI", "End for Everyone"), QMessageBox::DestructiveRole);
		auto *cancelBtn = box->addButton(QCoreApplication::translate("MeetingUI", "Cancel"), QMessageBox::RejectRole);
		leaveBtn->setObjectName(QStringLiteral("meetingLeaveConfirm"));
		endBtn->setObjectName(QStringLiteral("meetingEndForEveryone"));
		cancelBtn->setObjectName(QStringLiteral("meetingLeaveCancel"));
		connect(box, &QMessageBox::finished, this, [this, box, leaveBtn, endBtn, leaveOnly](int) {
			if (box->clickedButton() == leaveBtn) {
				leaveOnly();
			} else if (box->clickedButton() == endBtn) {
				beginLeaveTimingObservation();
				auto coordinator = _coordinator;
				QPointer<MeetingRoomWindow> guard(this);
				// Hide before retiring presentation; neither HTTP nor native cleanup
				// should keep the host on an empty meeting window.
				hide();
				stopLiveKitSession(false);
				if (!guard || !coordinator) return;
				coordinator->leaveMeetingAsync(true,
					[owner = QPointer<OpenMeeting::MeetingCoordinator>(coordinator.get())](
						bool ok, bool, const OpenMeeting::HttpError &) {
					if (ok) return;
					// A host transfer can reject the end request before it starts.
					if (owner && (owner->state() == OpenMeeting::MeetingState::InMeeting ||
						owner->state() == OpenMeeting::MeetingState::Reconnecting))
						owner->leaveMeetingAsync(false);
					auto *notice = new QMessageBox(QMessageBox::Warning,
						QCoreApplication::translate("MeetingUI", "End Meeting"),
						QCoreApplication::translate("MeetingUI", "Could not end the meeting. Please try again."),
						QMessageBox::Ok, nullptr);
					notice->setObjectName(QStringLiteral("meetingEndError"));
					notice->setProperty("meetingStandaloneNotice", true);
					notice->setAttribute(Qt::WA_DeleteOnClose);
					notice->setAttribute(Qt::WA_QuitOnClose, false);
					notice->setWindowModality(Qt::NonModal);
					AppTheme::setTone(*notice, AppTheme::Tone::Light);
					notice->show();
					notice->raise();
					notice->activateWindow();
				});
				if (guard) guard->close();
			}
		});
		box->open();
	} else {
		auto *box = new QMessageBox(QMessageBox::Question,
			QCoreApplication::translate("MeetingUI", "Leave Meeting"),
			QCoreApplication::translate("MeetingUI", "Are you sure you want to leave this meeting?"),
			QMessageBox::Yes | QMessageBox::No, this);
		box->setObjectName(QStringLiteral("meetingLeaveConfirmation"));
		box->setAttribute(Qt::WA_DeleteOnClose);
		box->setWindowModality(Qt::WindowModal);
		box->button(QMessageBox::Yes)->setObjectName(QStringLiteral("meetingLeaveConfirm"));
		box->button(QMessageBox::No)->setObjectName(QStringLiteral("meetingLeaveCancel"));
		connect(box, &QMessageBox::finished, this, [leaveOnly](int result) {
			if (result == QMessageBox::Yes) {
				leaveOnly();
			}
		});
		box->open();
	}
}

void MeetingRoomWindow::setupInvitationBinding() {
	if (_bottomBar) {
		_bottomBar->inviteClicked() | rpl::on_next([this] {
			handleInviteClicked();
		}, lifetime());
	}
	if (_config.callInvite) {
		connect(_config.callInvite, &OpenMeeting::CallInviteController::silentMissedCallWhileInMeeting,
			this, [this](const OpenMeeting::CallSession &session) {
				showSilentMissedCallBanner(session);
			});
	}
}

void MeetingRoomWindow::showSilentMissedCallBanner(const OpenMeeting::CallSession &session) {
	if (!_stageContainer || _closeRequested) return;
	if (!_missedCallBanner) {
		class ToastBannerLabel final : public QLabel {
		public:
			explicit ToastBannerLabel(QWidget *parent) : QLabel(parent) {
				Style::setSurfaceRole(*this, Style::SurfaceRole::Popup);
				Style::setTypographyRole(*this, Style::TypographyRole::Caption);
				setContentsMargins(14, 8, 14, 8);
			}
		protected:
			void paintEvent(QPaintEvent *event) override {
				QPainter p(this);
				p.setRenderHint(QPainter::Antialiasing, true);
				const auto gp = Style::resolveGlassPalette();
				QColor fill = gp.popup;
				fill.setAlpha(235);
				Style::Primitives::drawGlassSurface(
					p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8.0,
					fill, gp.border, gp.highlightInner);
				QLabel::paintEvent(event);
			}
		};
		_missedCallBanner = new ToastBannerLabel(_stageContainer);
		_missedCallBanner->setObjectName(QStringLiteral("MeetingMissedCallBanner"));
		_missedCallBanner->setTextFormat(Qt::PlainText);
		_missedCallBanner->setWordWrap(true);
		_missedCallBanner->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
		QPalette pal = _missedCallBanner->palette();
		pal.setColor(QPalette::WindowText, AppTheme::color(AppTheme::ColorRole::Text));
		_missedCallBanner->setPalette(pal);
		_missedCallBanner->hide();
	}
	if (!_missedCallBannerTimer) {
		_missedCallBannerTimer = new QTimer(this);
		_missedCallBannerTimer->setSingleShot(true);
		connect(_missedCallBannerTimer, &QTimer::timeout, this, [this] {
			if (_missedCallBanner) _missedCallBanner->hide();
		});
	}
	const QString caller = !session.callerNickname.trimmed().isEmpty()
		? session.callerNickname.trimmed()
		: session.callerUserId;
	_missedCallBanner->setText(QCoreApplication::translate(
		"MeetingUI", "Missed call from %1 (auto-replied Busy while in meeting)").arg(caller));
	_missedCallBanner->adjustSize();
	const int stageW = _stageContainer->width();
	const int bannerW = std::min(std::max(240, _missedCallBanner->sizeHint().width() + 8), std::max(240, stageW - 32));
	const int bannerH = std::max(34, _missedCallBanner->heightForWidth(bannerW));
	_missedCallBanner->setGeometry(std::max(12, stageW - bannerW - 16), 16, bannerW, bannerH);
	_missedCallBanner->show();
	_missedCallBanner->raise();
	_missedCallBannerTimer->start(4000);
}

void MeetingRoomWindow::handleInviteClicked() {
	if (_config.invitationMode != InvitationMode::BusinessMeetingId) {
		copyMeetingIdInvitation();
		return;
	}
	const auto ready = _coordinator
		&& _coordinator->state() == OpenMeeting::MeetingState::InMeeting
		&& !_coordinator->currentMeetingId().trimmed().isEmpty();
	if (ready && _config.contacts && _config.callInvite) {
		auto *menu = new QMenu(this);
		menu->setAttribute(Qt::WA_DeleteOnClose);
		AppTheme::styleMenu(
			*menu,
			AppTheme::effectiveTheme() == AppTheme::Theme::Dark
				? AppTheme::Tone::Dark
				: AppTheme::Tone::Light);
		auto *inviteContactsAct = menu->addAction(
			AppTheme::icon(AppTheme::Icon::Plus),
			QCoreApplication::translate("MeetingUI", "Invite Contacts..."));
		auto *copyIdAct = menu->addAction(
			AppTheme::icon(AppTheme::Icon::Copy),
			QCoreApplication::translate("MeetingUI", "Copy Meeting ID Invitation"));
		connect(inviteContactsAct, &QAction::triggered, this, [this] {
			openInMeetingContactInviteDialog();
		}, Qt::QueuedConnection);
		connect(copyIdAct, &QAction::triggered, this, [this] {
			copyMeetingIdInvitation();
		}, Qt::QueuedConnection);
		menu->popup(QCursor::pos());
		return;
	}
	copyMeetingIdInvitation();
}

void MeetingRoomWindow::openInMeetingContactInviteDialog() {
	if (!_config.contacts || !_config.callInvite || !_coordinator) return;
	if (auto *existing = findChild<ContactPickerDialog *>(QStringLiteral("inMeetingInviteDialog"))) {
		existing->raise();
		existing->activateWindow();
		return;
	}
	QSet<QString> excluded;
	const auto selfId = OpenMeeting::SessionManager::instance().userId();
	if (!selfId.isEmpty()) excluded.insert(selfId);
	for (const auto &p : _coordinator->participants()) {
		if (!p.identity.isEmpty()) excluded.insert(p.identity);
	}

	auto *picker = new ContactPickerDialog(
		*_config.contacts,
		_config.presence,
		QCoreApplication::translate("MeetingUI", "Invite Contacts to Meeting"),
		QCoreApplication::translate("MeetingUI", "Send Invite"),
		{},
		excluded,
		this);
	picker->setObjectName(QStringLiteral("inMeetingInviteDialog"));
	picker->setAttribute(Qt::WA_DeleteOnClose);
	picker->setWindowModality(Qt::WindowModal);
	connect(picker, &QDialog::accepted, this, [this, picker]() {
		if (!_config.callInvite) return;
		const auto selected = picker->selectedUserIds();
		if (selected.isEmpty()) return;

		int sentCount = 0;
		for (const auto &uid : selected) {
			if (_config.callInvite->inviteToActiveMeeting(uid)) {
				++sentCount;
			}
		}
		if (sentCount > 0) {
			LogToConsole(LogCategory::General, "INVITE",
				QStringLiteral("in_meeting_contact_invites_dispatched=%1").arg(sentCount));
			showInvitationNotice(
				true,
				QCoreApplication::translate("MeetingUI", "Invitations Sent"),
				QCoreApplication::translate("MeetingUI", "Sent real-time meeting invitations to %1 contact(s).").arg(sentCount));
		}
	});
	picker->open();
}

void MeetingRoomWindow::copyMeetingIdInvitation() {
	if (_config.invitationMode != InvitationMode::BusinessMeetingId) {
		QPointer<MeetingRoomWindow> guard(this);
		LogToConsole(LogCategory::General, "INVITE", QCoreApplication::translate("MeetingUI", "This connection does not support meeting ID invitations"));
		if (guard) {
			guard->showInvitationNotice(false, QCoreApplication::translate("MeetingUI", "Unable to Copy Invitation"),
				QCoreApplication::translate("MeetingUI", "This connection does not support meeting ID invitations. Ask the organizer to provide another way for participants to join."));
		}
		return;
	}

	const auto ready = _coordinator
		&& _coordinator->state() == OpenMeeting::MeetingState::InMeeting;
	const auto meetingId = ready ? _coordinator->currentMeetingId() : QString();
	bool validMeetingId = !meetingId.isEmpty();
	for (const QChar character : meetingId) {
		if (character.isSpace() || !character.isPrint()) {
			validMeetingId = false;
			break;
		}
	}
	if (!validMeetingId) {
		QPointer<MeetingRoomWindow> guard(this);
		LogToConsole(LogCategory::General, "INVITE", QCoreApplication::translate("MeetingUI", "The meeting is not ready. No invitation was copied."));
		if (guard) {
			guard->showInvitationNotice(false, QCoreApplication::translate("MeetingUI", "Invitation Unavailable"),
				QCoreApplication::translate("MeetingUI", "The meeting is not ready. The invitation cannot be copied yet."));
		}
		return;
	}

	const auto inviteText = QCoreApplication::translate("MeetingUI", "[Cohavora Meeting Invitation]\nMeeting ID: %1\nSign in with your own account in a client configured for the same meeting service, then join using this meeting ID.")
		.arg(meetingId);
	QPointer<MeetingRoomWindow> guard(this);
	QApplication::clipboard()->setText(inviteText);
	if (!guard) return;
	LogToConsole(LogCategory::General, "INVITE", QCoreApplication::translate("MeetingUI", "Meeting invitation copied to the clipboard"));
	if (guard) {
		guard->showInvitationNotice(true, QCoreApplication::translate("MeetingUI", "Invitation Copied"),
			QCoreApplication::translate("MeetingUI", "The meeting invitation has been copied to the clipboard. You can send it to other participants."));
	}
}

void MeetingRoomWindow::showInvitationNotice(
		bool success,
		const QString &title,
		const QString &message) {
	if (_invitationNoticeEffect) {
		auto effect = _invitationNoticeEffect;
		effect(success, title, message);
		return;
	}
	auto *box = new QMessageBox(
		success ? QMessageBox::Information : QMessageBox::Warning,
		title,
		message,
		QMessageBox::Ok,
		this);
	box->setObjectName(QStringLiteral("meetingInvitationNotice"));
	box->setAttribute(Qt::WA_DeleteOnClose);
	box->setWindowModality(Qt::WindowModal);
	AppTheme::setTone(
		*box,
		AppTheme::effectiveTheme() == AppTheme::Theme::Dark ? AppTheme::Tone::Dark : AppTheme::Tone::Light);
	box->open();
	prepareSharePopup(*box, property("cohavoraExcludeFromCapture").toBool());
}

void MeetingRoomWindow::bindLocalMediaSources() {
	if (!_captureUiCallbacks) {
		_captureUiCallbacks = OpenMeeting::QtCallbackGate<MeetingRoomWindow>::Create(this);
	}
	if (_coordinator) {
		_localAudioSource = _coordinator->localAudioSource();
		_localVideoSource = _coordinator->localVideoSource();
	}
	if (!_localAudioSource) {
		_localAudioSource = std::make_shared<livekit::AudioSource>(48000, 2);
	}
	if (_meetingTranslator) {
		_meetingTranslator->setLocalAudioSource(_localAudioSource);
	}
	if (_localRecorder && _localRecorder->is_active()) {
		bindLocalRecorderMicSubscription();
	}
	if (!_localVideoSource) {
		_localVideoSource = std::make_shared<livekit::VideoSource>(1280, 720);
	}
	if (_remoteRenderSession && _config.videoEnabled) {
		_remoteRenderSession->AttachLocalSource(_localVideoSource);
	}
	notifyMeetingCameraPreviewSourceChanged();
}

void MeetingRoomWindow::attachCoordinatorSession() {
	if (!_coordinator) return;
    if (!_encryptionPanel) {
        _encryptionPanel = new MeetingEncryptionPanel(this);
        _encryptionPanel->installEventFilter(this);
        _encryptionPanelShadow = new EncryptionBannerShadowOverlay(this);
        _encryptionPanelShadow->hide();
        _encryptionPanel->setRecoveryHandler([weak = std::weak_ptr<OpenMeeting::MeetingCoordinator>(_coordinator)](
            std::shared_ptr<livekit::MeetingSecretHandle> secret) {
            if (const auto owner = weak.lock()) owner->recoverEncryptionKey(std::move(secret));
            else if (secret) secret->Revoke();
        });
        const auto refresh = [this] {
            _encryptionPanel->setSession(_coordinator->requiresEncryption(),
                _coordinator->state() == OpenMeeting::MeetingState::InMeeting,
                _coordinator->canRecoverEncryptionKey());
        };
        connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::stateChanged, this,
            [refresh](OpenMeeting::MeetingState, const QString&) { refresh(); });
        // Native generation may arrive after InMeeting; it is published before
        // participantsUpdated, so refresh recovery availability at that boundary.
        connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::participantsUpdated, this,
            [refresh](const auto&) { refresh(); });
        connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::encryptionKeyRecoveryFinished, this,
            [this](bool installed) {
                _encryptionPanel->setInstallResult(installed, _coordinator->canRecoverEncryptionKey());
            });
        connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::encryptionMediaStatusChanged, this,
            [this](const livekit::MediaEncryptionStatus& status) { _encryptionPanel->setMediaStatus(status); });
        // Bounded display sampling, never a recovery retry or formal acceptance.
        auto* encryptionStatusTimer = new QTimer(_encryptionPanel);
        encryptionStatusTimer->setInterval(1000);
        connect(encryptionStatusTimer, &QTimer::timeout, this,
            [this] { _coordinator->refreshEncryptionMediaStatus(); });
        encryptionStatusTimer->start();
        refresh();
        _encryptionPanel->show();
        QResizeEvent layoutEvent(size(), size());
        resizeEvent(&layoutEvent);
    }


	// The entry owner starts the coordinator after constructing this window.
	// Connecting here as well would restart that session, replace its sources,
	// and leave the capture devices feeding only this window's old sources.
	// Arm cleanup before asynchronous preparation or admission begins.
	_sessionRunning = true;
	beginMediaIntentSession();
	_room = _coordinator->room();
	if (_coordinator->state() == OpenMeeting::MeetingState::InMeeting) {
		restoreParticipantPresentations();
	}
}

void MeetingRoomWindow::stopLiveKitSession(bool requestLeave) {
	Q_ASSERT(thread() == QThread::currentThread());
	// A departure notice can keep this window visible after the session stops.
	_presentationRetired = true;
	if (_viewportIntentTimer) _viewportIntentTimer->stop();
	if (_videoCanvasBinding) _videoCanvasBinding->revoke();
	_screenShareActive = false;
	retirePerimeterSurfaceHosts();
	syncMainWindowCaptureExclusion();
	endPushToTalk();
	if (_screenLockMonitor) {
		_screenLockMonitor->stop();
	}
	if (_systemPowerMonitor) {
		_systemPowerMonitor->stop();
	}
	if (_cameraDeviceMonitor) {
		_cameraDeviceMonitor->stop();
	}
	cancelCameraDiscovery();
	_preferredRecoveryCameraPath.clear();
	_mediaIntentShareActive = false;
	if (_mediaIntentGeneration != 0) {
		_mediaIntent.EndSession(_mediaIntentGeneration);
		_mediaIntentGeneration = 0;
	}
	flushPersistedMeetingChat();
	if (_minutesService) {
		_minutesService->cancel();
	}
	flushPersistedMeetingTranscript(true);
	if (_sharePresentationController) {
		_sharePresentationController->shutdown(false);
	}
    _detachedShareIntent.reset();
    retireSharedScreenWindow();
    _floatingStripRenderKeys.clear();
    _floatingSurfaceId = 0;
    if (_floatingListWindow && QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
        retireFloatingListWindow();
    } else if (_floatingListWindow) {
        disconnect(_floatingListWindow.get(), nullptr, this, nullptr);
        _floatingListWindow.reset();
    }
	// The Coordinator's cleanup owner retains native resources through drain.
	// A hidden/departure-notice window must not retain the retired Room and keys.
	_room.reset();
	if (_topBar) {
		_topBar->setLocalConnectionQuality(livekit::ConnectionQuality::Unknown);
	}
	CloseLiveTelemetryDialog(_telemetryDialog);
	if (_dtmfDialog) {
		_dtmfDialog->reject();
		_dtmfDialog.clear();
	}
	const bool wasRunning = _sessionRunning.exchange(false);
#ifdef Q_OS_WIN
	if (_speakerEndpointCallbacks) _speakerEndpointCallbacks->Revoke();
	_speakerEndpointCallbacks.reset();
	_speakerEndpointObserver.reset();
#endif
	if (_whiteboardPanel) _whiteboardPanel->canvas()->setEditingEnabled(false);
	cancelMediaPreparation();
	if (_captureUiCallbacks) _captureUiCallbacks->Revoke();
	if (_videoRenderUiGate) _videoRenderUiGate->Revoke();
	if (_remoteRenderPullQueued) _remoteRenderPullQueued->store(false, std::memory_order_release);
	invalidateCameraCompletion();
	cancelDeviceSwitchTelemetry();
	closeAnnotationOverlay();
	_annotationBinding.reset();
    if (_localScreenPreview) {
        _localScreenPreview->SetFrameReadyCallback({});
        _localScreenPreview->DiscardLatest("screen", _localScreenPreview->generation());
    }
	_localScreenPreview.reset();
	if (_remoteRenderSession) _remoteRenderSession->Deactivate();
	if (_meetingTimer) _meetingTimer->stop();
	if (_remoteRenderTimer) _remoteRenderTimer->stop();
	if (_remoteRenderCoalesceTimer) _remoteRenderCoalesceTimer->stop();
	if (_recoveryBannerFadeTimer) _recoveryBannerFadeTimer->stop();
	if (_localRecordingToastTimer) _localRecordingToastTimer->stop();
	if (_localRecorderUiGate) _localRecorderUiGate->Revoke();
	stopLocalMeetingRecording(false);
	if (_roomAgentPublisher) _roomAgentPublisher->disableAgentRole();
	if (_meetingTranslator) _meetingTranslator->stop();
	if (_danmakuOverlay) {
		_danmakuOverlay->retire(true);
		_danmakuOverlay.clear();
	}
	if (_danmakuComposer) {
		_danmakuComposer->hide();
		_danmakuComposerVisible = false;
	}
	if (_bottomBar) {
		_bottomBar->setDanmakuComposerOpen(false);
		_bottomBar->setPollUnvotedCount(0);
	}
	if (_pollResultBanner) {
		_pollResultBanner->clearBanner();
	}
	retirePollStandaloneWindow(false);
	retireVideoEffectsDialog(false);
	if (_pollPanel) {
		_pollPanel->clear();
	}
	_hasRemoteRoomAgent = false;
	_remoteRoomAgentName.clear();
	_remoteRoomAgentState.clear();
	_remoteRoomAgentCount = 0;
	_autoTranslationEvaluated = false;
	_e2eeAgentBroadcastAuthorized = false;
	refreshTopBarAgentStatus();
	clearLiveCaption();
	_usingGpuBackend.store(false, std::memory_order_release);
	if (_mediaPreparationErrorTimer) _mediaPreparationErrorTimer->stop();
	if (_videoCanvasBinding) _videoCanvasBinding->retire();
	_remoteTilePool.clear();

	retireLocalCapture();

	if (wasRunning && requestLeave && _coordinator &&
		_coordinator->state() != OpenMeeting::MeetingState::Failed) {
		_coordinator->leaveMeetingAsync(false);
	}
	if (wasRunning) {
		LogToConsole(LogCategory::Connection, "DISCONNECT", QCoreApplication::translate("MeetingUI", "Stopping"));
	}
}

#if defined(Q_OS_WIN)
int MeetingRoomWindow::nativeResizeHitTest(LPARAM position) const {
	if (!_handle || isMaximized() || isFullScreen()) return HTCLIENT;
	POINT point{ GET_X_LPARAM(position), GET_Y_LPARAM(position) };
	RECT client{};
	if (!ScreenToClient(_handle, &point) || !GetClientRect(_handle, &client) ||
		!PtInRect(&client, point)) return HTCLIENT;
	const int sideBorder = std::max(1, qRound(8 * devicePixelRatioF()));
	// The native frame already provides an outer resize edge. Only a narrow
	// inner vertical band is needed beside the top/bottom controls.
	const int verticalBorder = std::max(1,
		qRound(4 * devicePixelRatioF()) - kNativeVerticalFramePixels);
	const bool left = point.x < sideBorder;
	const bool right = point.x >= client.right - sideBorder;
	const bool top = point.y < verticalBorder;
	const bool bottom = point.y >= client.bottom - verticalBorder;
	if (top && left) return HTTOPLEFT;
	if (top && right) return HTTOPRIGHT;
	if (bottom && left) return HTBOTTOMLEFT;
	if (bottom && right) return HTBOTTOMRIGHT;
	if (left) return HTLEFT;
	if (right) return HTRIGHT;
	if (top) return HTTOP;
	if (bottom) return HTBOTTOM;
	return HTCLIENT;
}
#endif

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
bool MeetingRoomWindow::nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result)
#else
bool MeetingRoomWindow::nativeEventFilter(const QByteArray &eventType, void *message, long *result)
#endif
{
	Q_UNUSED(eventType);
#if defined(Q_OS_WIN)
	const auto msg = static_cast<MSG*>(message);
	if (msg && msg->message == WM_NCHITTEST && _handle && msg->hwnd != _handle &&
		IsChild(_handle, msg->hwnd) && nativeResizeHitTest(msg->lParam) != HTCLIENT) {
		// The GPU canvas and its paging overlay have native child HWNDs.
		// Let Windows continue hit-testing to the meeting's top-level HWND at
		// resize edges. Returning HTLEFT/etc. here would resize the child itself.
		*result = HTTRANSPARENT;
		return true;
	}
#endif
	return false;
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
bool MeetingRoomWindow::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
#else
bool MeetingRoomWindow::nativeEvent(const QByteArray &eventType, void *message, long *result)
#endif
{
#if defined(Q_OS_WIN)
	auto msg = reinterpret_cast<MSG*>(message);
	if (!msg) {
		return Ui::RpWidget::nativeEvent(eventType, message, result);
	}
	// Once the DX11 Canvas creates a native child HWND, Qt may forward a native
	// message whose hwnd is that child. Hit-testing and resizing are defined in
	// MeetingRoomWindow coordinates, so never use the child as the conversion
	// origin here.
	HWND handle = _handle ? _handle : msg->hwnd;

	switch (msg->message) {
	case WM_ERASEBKGND: {
		if (_handle && msg->hwnd == _handle) {
			// Qt's backing store paints the opaque client area in one pass.
			*result = 1;
			return true;
		}
	} break;

	case WM_NCACTIVATE: {
		if (_handle && msg->hwnd == _handle) {
			// Preserve activation state without drawing a native caption over Qt.
			*result = DefWindowProcW(_handle, msg->message, msg->wParam, -1);
			return true;
		}
	} break;

	case WM_NCCALCSIZE: {
		if (msg->hwnd == handle && msg->wParam == TRUE) {
			auto *parameters = reinterpret_cast<NCCALCSIZE_PARAMS *>(msg->lParam);
			const RECT proposed = parameters->rgrc[0];
			DefWindowProcW(handle, msg->message, msg->wParam, msg->lParam);
			// Keep a native frame on all four sides and replace the caption with
			// our Qt top bar. A thin top/bottom edge avoids a visible system band
			// without taking over the entire non-client area beside GPU HWNDs.
			const int resizeBorder = proposed.bottom - parameters->rgrc[0].bottom;
			const auto style = GetWindowLongPtrW(handle, GWL_STYLE);
			if ((style & WS_THICKFRAME) && !(style & WS_MAXIMIZE) &&
				!isFullScreen() && resizeBorder > 0) {
				// NCCALCSIZE can precede Qt's screen/DPI notification. A single
				// physical pixel keeps this frame stable across that transition.
				const int thinBorder = std::min(resizeBorder, kNativeVerticalFramePixels);
				parameters->rgrc[0].top = proposed.top + thinBorder;
				parameters->rgrc[0].bottom = proposed.bottom - thinBorder;
			} else {
				// Maximized windows still need the system's off-work-area inset.
				parameters->rgrc[0].top = proposed.top + resizeBorder;
			}
			*result = 0;
			return true;
		}
	} break;

	case WM_NCHITTEST: {
		if (!handle) break;
		POINT nativePoint{ GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam) };
		RECT client{};
		if (ScreenToClient(handle, &nativePoint) && GetClientRect(handle, &client) &&
			!PtInRect(&client, nativePoint)) {
			*result = DefWindowProcW(handle, msg->message, msg->wParam, msg->lParam);
			return true;
		}
		const int resizeHit = nativeResizeHitTest(msg->lParam);
		if (resizeHit != HTCLIENT) {
			*result = resizeHit;
			return true;
		}

		POINT p{ GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam) };
		ScreenToClient(handle, &p);

		const qreal ratio = devicePixelRatioF();
		const int x = static_cast<int>(p.x / ratio);
		const int y = static_cast<int>(p.y / ratio);

		// Alien title-bar widgets share this HWND. Only its actual empty area
		// may act as a caption; its controls must receive client mouse events.
		if (_topBar && _topBar->isWindowDragArea(
			_topBar->mapFrom(this, QPoint(x, y)))) {
			*result = HTCAPTION;
			return true;
		}

		*result = HTCLIENT;
		return true;
	} break;
	}
#endif
	return Ui::RpWidget::nativeEvent(eventType, message, result);
}

void MeetingRoomWindow::setupMeetingTranslationServices() {
	if (!_meetingTranslator) {
		_meetingTranslator = new OpenMeeting::MeetingTranslatorService(
			_agentCoordinator.get(), _coordinator.get(), nullptr, nullptr, this);
	}
	if (!_roomAgentPublisher) {
		_roomAgentPublisher = new OpenMeeting::RoomAgentPublisher(
			_coordinator.get(), &OpenMeeting::OpenMeetingHttpClient::instance(), {}, this);
	}
	connect(_meetingTranslator, &OpenMeeting::MeetingTranslatorService::stateChanged,
		this, [this](OpenMeeting::MeetingTranslatorState) {
			refreshTopBarAgentStatus();
		});
	connect(_meetingTranslator, &OpenMeeting::MeetingTranslatorService::activityChanged,
		this, [this](bool busy) {
			if (_roomAgentPublisher && _roomAgentPublisher->isActive()) {
				_roomAgentPublisher->setAgentActivityState(
					busy ? QStringLiteral("thinking") : QStringLiteral("listening"));
			}
			refreshTopBarAgentStatus();
		});
	connect(_meetingTranslator, &OpenMeeting::MeetingTranslatorService::transcriptProduced,
		this, [this](const OpenMeeting::MeetingTranscriptItem &item) {
			if (_roomAgentPublisher && _roomAgentPublisher->isActive()) {
				_roomAgentPublisher->publishTranscript(item);
			}
		});
	connect(_meetingTranslator, &OpenMeeting::MeetingTranslatorService::errorOccurred,
		this, [this](const QString &safeError) {
			LogToConsole(LogCategory::Error, "TRANSLATOR", safeError);
			if (_meetingTranslator && _meetingTranslator->state() == OpenMeeting::MeetingTranslatorState::Error) {
				if (_roomAgentPublisher) {
					_roomAgentPublisher->disableAgentRole();
				}
				ShowMeetingWarning(this, "meetingTranslatorError", "meetingTranslatorErrorDismiss",
					QCoreApplication::translate("MeetingUI", "Live Translation"), safeError);
			}
		});

	connect(_roomAgentPublisher, &OpenMeeting::RoomAgentPublisher::stateChanged,
		this, [this](OpenMeeting::RoomAgentRoleState) {
			refreshTopBarAgentStatus();
		});
	connect(_roomAgentPublisher, &OpenMeeting::RoomAgentPublisher::conflictDetected,
		this, [this](const OpenMeeting::ExistingRoomAgentInfo &existing) {
			const QString holder = !existing.name.trimmed().isEmpty()
				? existing.name.trimmed()
				: existing.identity;
			if (isCurrentUserMeetingHost()) {
				auto *box = new QMessageBox(
					QMessageBox::Question,
					QCoreApplication::translate("MeetingUI", "Room Agent Already Online"),
					QCoreApplication::translate(
						"MeetingUI",
						"This meeting room already has an active Agent (%1).\n\n"
						"As the host, would you like to take over and replace it with your client?")
						.arg(holder.isEmpty() ? QCoreApplication::translate("MeetingUI", "Unknown") : holder),
					QMessageBox::Yes | QMessageBox::No,
					this);
				box->setAttribute(Qt::WA_DeleteOnClose);
				AppTheme::setTone(*box, AppTheme::Tone::Dark);
				QPointer<MeetingRoomWindow> self(this);
				connect(box, &QMessageBox::finished, this, [self](int result) {
					if (!self || self->_closeRequested || !self->_sessionRunning.load(std::memory_order_acquire) ||
						!self->_coordinator || self->_coordinator->state() != OpenMeeting::MeetingState::InMeeting) {
						return;
					}
					if (result == QMessageBox::Yes) {
						self->enableRoomAgentRoleInteractive(true);
					} else if (self->_roomAgentPublisher) {
						self->_roomAgentPublisher->disableAgentRole();
					}
				});
				box->open();
			} else {
				ShowMeetingWarning(this, "meetingAgentConflict", "meetingAgentConflictDismiss",
					QCoreApplication::translate("MeetingUI", "Room Agent Already Online"),
					QCoreApplication::translate(
						"MeetingUI",
						"This meeting room already has an active Agent (%1). "
						"Your client will stay in local-only translation mode.")
						.arg(holder.isEmpty() ? QCoreApplication::translate("MeetingUI", "Unknown") : holder));
			}
		});
	connect(_roomAgentPublisher, &OpenMeeting::RoomAgentPublisher::takeoverRemoved,
		this, [this](const QString &reason) {
			LogToConsole(LogCategory::Connection, "AGENT_ROLE", reason);
			ShowMeetingWarning(this, "meetingAgentTakeover", "meetingAgentTakeoverDismiss",
				QCoreApplication::translate("MeetingUI", "Room Agent Role Released"), reason);
		});
	connect(_roomAgentPublisher, &OpenMeeting::RoomAgentPublisher::errorOccurred,
		this, [this](const QString &safeError) {
			LogToConsole(LogCategory::Error, "AGENT_ROLE", safeError);
			ShowMeetingWarning(this, "meetingAgentError", "meetingAgentErrorDismiss",
				QCoreApplication::translate("MeetingUI", "Room Agent"), safeError);
		});
}

bool MeetingRoomWindow::isCurrentUserMeetingHost() const {
	if (!_coordinator) return false;
	const QString myId = OpenMeeting::SessionManager::instance().userId();
	if (myId.isEmpty()) return false;
	const auto &detail = _coordinator->meetingDetail();
	return detail.effectiveHostUserId() == myId || detail.creatorUserId == myId;
}

void MeetingRoomWindow::refreshTopBarAgentStatus() {
	const bool localTranslatorActive = _meetingTranslator && _meetingTranslator->isRunning();
	const bool localAgentActive = _roomAgentPublisher && _roomAgentPublisher->isActive();
	if (_transcriptSidebar) {
		_transcriptSidebar->setTranscriptionStatus(
			localTranslatorActive,
			_hasRemoteRoomAgent || localAgentActive,
			localAgentActive ? _config.displayName : _remoteRoomAgentName);
	}
	if (_bottomBar) {
		_bottomBar->setTranscriptActive(localTranslatorActive || _hasRemoteRoomAgent || localAgentActive);
	}
	if (!_topBar) return;
	const bool localAgentStarting = _roomAgentPublisher &&
		(_roomAgentPublisher->state() == OpenMeeting::RoomAgentRoleState::RequestingToken ||
		 _roomAgentPublisher->state() == OpenMeeting::RoomAgentRoleState::Connecting ||
		 _roomAgentPublisher->state() == OpenMeeting::RoomAgentRoleState::Reconnecting);

	if (localAgentActive || localAgentStarting) {
		const QString stateStr = localAgentStarting
			? QStringLiteral("initializing")
			: ((_meetingTranslator && _meetingTranslator->isBusy())
				? QStringLiteral("thinking")
				: QStringLiteral("listening"));
		_topBar->setAgentStatus(
			true,
			stateStr,
			_config.displayName,
			1 + _remoteRoomAgentCount,
			localTranslatorActive,
			true);
		return;
	}
	_topBar->setAgentStatus(
		_hasRemoteRoomAgent,
		_remoteRoomAgentState,
		_remoteRoomAgentName,
		_remoteRoomAgentCount,
		localTranslatorActive,
		false);
}

void MeetingRoomWindow::maybeAutoStartMeetingTranslation() {
	if (_autoTranslationEvaluated || !_coordinator ||
		_coordinator->state() != OpenMeeting::MeetingState::InMeeting) {
		return;
	}
	_autoTranslationEvaluated = true;
	const auto &prefs = _cameraSessionManager
		? _cameraSessionManager->mediaPreferences()
		: OpenMeeting::SessionManager::instance().mediaPreferences();
	if (!prefs.enableLocalMeetingTranslation) {
		return;
	}
	if (prefs.preferRoomAgentTranscript && _hasRemoteRoomAgent) {
		return;
	}
	// Never silently exfiltrate decrypted audio in an E2EE meeting without explicit user action.
	if (_coordinator->requiresEncryption() &&
		(!_agentCoordinator || !_agentCoordinator->isE2eeContextAuthorized())) {
		return;
	}
	if (!startLocalMeetingTranslation(false)) {
		return;
	}
	// E2EE rooms always require explicit interactive confirmation before broadcasting plaintext captions.
	if (prefs.meetingTranslationRoleMode == OpenMeeting::MeetingTranslationRoleMode::RoomAgentIfAvailable &&
		!_hasRemoteRoomAgent &&
		!_coordinator->requiresEncryption()) {
		enableRoomAgentRoleInteractive(false);
	}
}

bool MeetingRoomWindow::startLocalMeetingTranslation(bool interactive, std::function<void()> onStarted) {
	if (!_meetingTranslator || _closeRequested || !_sessionRunning.load(std::memory_order_acquire) ||
		!_coordinator || _coordinator->state() != OpenMeeting::MeetingState::InMeeting) {
		return false;
	}
	if (_coordinator->requiresEncryption() && _agentCoordinator &&
		!_agentCoordinator->isE2eeContextAuthorized()) {
		if (!interactive) {
			return false;
		}
		if (auto *existing = findChild<QMessageBox *>(QStringLiteral("e2eeLocalTranslationConfirm"))) {
			existing->raise();
			existing->activateWindow();
			return false;
		}
		auto *box = new QMessageBox(
			QMessageBox::Warning,
			QCoreApplication::translate("MeetingUI", "Encrypted Meeting Audio Notice"),
			QCoreApplication::translate(
				"MeetingUI",
				"This meeting uses end-to-end encryption (E2EE). Starting local translation will send "
				"decrypted speech segments to your configured Speech-to-Text / Copilot API endpoint.\n\n"
				"Continue enabling local translation for this meeting?"),
			QMessageBox::Yes | QMessageBox::No,
			this);
		box->setObjectName(QStringLiteral("e2eeLocalTranslationConfirm"));
		box->setAttribute(Qt::WA_DeleteOnClose);
		box->setWindowModality(Qt::WindowModal);
		AppTheme::setTone(*box, AppTheme::Tone::Dark);
		QPointer<MeetingRoomWindow> self(this);
		connect(box, &QMessageBox::finished, this, [self, onStarted = std::move(onStarted)](int result) mutable {
			if (!self || result != QMessageBox::Yes) {
				return;
			}
			if (self->_closeRequested || !self->_sessionRunning.load(std::memory_order_acquire) ||
				!self->_coordinator || self->_coordinator->state() != OpenMeeting::MeetingState::InMeeting) {
				return;
			}
			if (self->_agentCoordinator) {
				self->_agentCoordinator->authorizeE2eeContextForCurrentMeeting(true);
			}
			if (self->startLocalMeetingTranslation(true) && onStarted) {
				onStarted();
			}
		});
		box->open();
		prepareSharePopup(*box, property("cohavoraExcludeFromCapture").toBool());
		return false;
	}

	if (_localAudioSource) {
		_meetingTranslator->setLocalAudioSource(_localAudioSource);
	}
	const auto &prefs = _cameraSessionManager
		? _cameraSessionManager->mediaPreferences()
		: OpenMeeting::SessionManager::instance().mediaPreferences();
	OpenMeeting::MeetingTranslatorConfig cfg;
	cfg.translateEnabled = prefs.enableTranslationOutput;
	cfg.targetLanguage = prefs.translationTargetLanguage;
	cfg.translationProfileId = prefs.translationProfileId;
	cfg.translationModelOverride = prefs.translationModelOverride;
	cfg.translationSystemPrompt = prefs.translationSystemPrompt;
	cfg.includeLocalMic = prefs.translateLocalMicrophone;
	cfg.maxConcurrentStreamingAsr = prefs.maxConcurrentStreamingAsr;
	cfg.streamingIdleReleaseMs = prefs.streamingIdleReleaseMs;
	const bool ok = _meetingTranslator->start(cfg);
	if (!ok && interactive) {
		ShowMeetingWarning(this, "meetingTranslatorStartFail", "meetingTranslatorStartFailDismiss",
			QCoreApplication::translate("MeetingUI", "Live Translation"),
			_meetingTranslator->lastError());
	}
	refreshTopBarAgentStatus();
	return ok;
}

void MeetingRoomWindow::stopLocalMeetingTranslation() {
	const QPointer<MeetingRoomWindow> self(this);
	const bool finishBroadcast = _roomAgentPublisher && _roomAgentPublisher->isActive() &&
		!_closeRequested && _sessionRunning.load(std::memory_order_acquire) && _coordinator &&
		_coordinator->state() == OpenMeeting::MeetingState::InMeeting &&
		(!_coordinator->requiresEncryption() || _e2eeAgentBroadcastAuthorized);
	if (!finishBroadcast && _roomAgentPublisher) {
		_roomAgentPublisher->disableAgentRole();
	}
	if (self && _meetingTranslator) {
		_meetingTranslator->stop();
	}
	if (self && finishBroadcast && _roomAgentPublisher && _roomAgentPublisher->isActive()) {
		_roomAgentPublisher->disableAgentRoleAfterTranscripts();
	}
	if (self) refreshTopBarAgentStatus();
}

void MeetingRoomWindow::enableRoomAgentRoleInteractive(bool forceTakeover) {
	if (!_roomAgentPublisher || !_coordinator ||
		_coordinator->state() != OpenMeeting::MeetingState::InMeeting) {
		return;
	}
	if (_coordinator->requiresEncryption() && !_e2eeAgentBroadcastAuthorized) {
		if (auto *existing = findChild<QMessageBox *>(QStringLiteral("e2eeAgentBroadcastConfirm"))) {
			existing->raise();
			existing->activateWindow();
			return;
		}
		auto *box = new QMessageBox(
			QMessageBox::Warning,
			QCoreApplication::translate("MeetingUI", "Confirm Plaintext Caption Broadcast (E2EE)"),
			QCoreApplication::translate(
				"MeetingUI",
				"This meeting is end-to-end encrypted (E2EE). Acting as the room Agent will broadcast "
				"recognized and translated captions in plaintext via LiveKit lk.transcription to all "
				"participants in this room.\n\n"
				"Do you confirm broadcasting captions to the room?"),
			QMessageBox::Yes | QMessageBox::No,
			this);
		box->setObjectName(QStringLiteral("e2eeAgentBroadcastConfirm"));
		box->setAttribute(Qt::WA_DeleteOnClose);
		box->setWindowModality(Qt::WindowModal);
		AppTheme::setTone(*box, AppTheme::Tone::Dark);
		QPointer<MeetingRoomWindow> self(this);
		connect(box, &QMessageBox::finished, this, [self, forceTakeover](int result) {
			if (!self || result != QMessageBox::Yes) return;
			if (self->_closeRequested || !self->_sessionRunning.load(std::memory_order_acquire) ||
				!self->_coordinator || self->_coordinator->state() != OpenMeeting::MeetingState::InMeeting) {
				return;
			}
			self->_e2eeAgentBroadcastAuthorized = true;
			self->enableRoomAgentRoleInteractive(forceTakeover);
		});
		box->open();
		prepareSharePopup(*box, property("cohavoraExcludeFromCapture").toBool());
		return;
	}

	if (!_meetingTranslator || !_meetingTranslator->isRunning()) {
		QPointer<MeetingRoomWindow> self(this);
		if (!startLocalMeetingTranslation(true, [self, forceTakeover] {
			if (self) self->enableRoomAgentRoleInteractive(forceTakeover);
		})) {
			return;
		}
	}

	const auto &prefs = _cameraSessionManager
		? _cameraSessionManager->mediaPreferences()
		: OpenMeeting::SessionManager::instance().mediaPreferences();
	OpenMeeting::RoomAgentRoleConfig roleCfg;
	roleCfg.meetingId = _coordinator->currentMeetingId();
	roleCfg.role = prefs.enableTranslationOutput
		? QStringLiteral("translator")
		: QStringLiteral("transcriber");
	roleCfg.displayName = QCoreApplication::translate("MeetingUI", "AI Agent (%1)")
		.arg(_config.displayName.trimmed().isEmpty()
			? OpenMeeting::SessionManager::instance().userId()
			: _config.displayName.trimmed());
	roleCfg.sourceLanguage = (_agentCoordinator && !_agentCoordinator->dictationLanguage().trimmed().isEmpty())
		? _agentCoordinator->dictationLanguage().trimmed()
		: QStringLiteral("auto");
	roleCfg.targetLanguage = prefs.enableTranslationOutput
		? prefs.translationTargetLanguage
		: QString();
	roleCfg.allowInsecureTransport = OpenMeeting::isDebugHttpTransportEnabled();

	_roomAgentPublisher->enableAgentRole(roleCfg, forceTakeover);
	refreshTopBarAgentStatus();
}

void MeetingRoomWindow::disableRoomAgentRole() {
	if (_roomAgentPublisher) {
		_roomAgentPublisher->disableAgentRole();
	}
	refreshTopBarAgentStatus();
}

void MeetingRoomWindow::showAgentControlMenu(const QPoint &globalPos) {
	if (auto *existing = findChild<QMenu *>(QStringLiteral("agentControlMenu"))) {
		existing->close();
	}
	auto *menu = new QMenu(this);
	menu->setObjectName(QStringLiteral("agentControlMenu"));
	menu->setAttribute(Qt::WA_DeleteOnClose);
	AppTheme::styleMenu(
		*menu,
		AppTheme::effectiveTheme() == AppTheme::Theme::Dark
			? AppTheme::Tone::Dark
			: AppTheme::Tone::Light);

	const bool inMeeting = _coordinator &&
		_coordinator->state() == OpenMeeting::MeetingState::InMeeting;
	const bool localRunning = _meetingTranslator && _meetingTranslator->isRunning();
	const bool localAgentActive = _roomAgentPublisher && _roomAgentPublisher->isBusyOrActive();

	QString statusLine;
	if (localAgentActive) {
		statusLine = QCoreApplication::translate("MeetingUI", "Room Agent: Active (This Device)");
	} else if (_hasRemoteRoomAgent) {
		statusLine = QCoreApplication::translate("MeetingUI", "Room Agent: Online (%1)")
			.arg(_remoteRoomAgentName.isEmpty()
				? QCoreApplication::translate("MeetingUI", "Remote")
				: _remoteRoomAgentName);
	} else {
		statusLine = QCoreApplication::translate("MeetingUI", "Room Agent: Offline");
	}
	QAction *header = menu->addAction(statusLine);
	header->setEnabled(false);
	menu->addSeparator();

	QAction *openTranscriptAct = menu->addAction(
		QCoreApplication::translate("MeetingUI", "Open Transcript && Minutes"));
	connect(openTranscriptAct, &QAction::triggered, this, [this] {
		if (_transcriptSidebar) {
			if (_activeSidebar != ActiveSidebar::Transcript) {
				switchSidebar(ActiveSidebar::Transcript);
			}
			_transcriptSidebar->switchToTranscriptTab();
		}
	});
	menu->addSeparator();

	// 1. Toggle local meeting translation on/off anytime
	QAction *toggleTranslatorAct = menu->addAction(
		localRunning
			? QCoreApplication::translate("MeetingUI", "Stop Live Translation")
			: QCoreApplication::translate("MeetingUI", "Start Live Translation (Local)"));
	toggleTranslatorAct->setEnabled(inMeeting);
	connect(toggleTranslatorAct, &QAction::triggered, this, [this, localRunning] {
		if (localRunning) {
			stopLocalMeetingTranslation();
		} else {
			startLocalMeetingTranslation(true);
		}
	});

	// 2. Claim / release room Agent role anytime
	if (localAgentActive) {
		QAction *releaseAgentAct = menu->addAction(
			QCoreApplication::translate("MeetingUI", "Release Room Agent Role (Keep Local Only)"));
		connect(releaseAgentAct, &QAction::triggered, this, [this] {
			disableRoomAgentRole();
		});
	} else if (_hasRemoteRoomAgent) {
		if (isCurrentUserMeetingHost()) {
			QAction *takeoverAct = menu->addAction(
				QCoreApplication::translate("MeetingUI", "Take Over as Room Agent (Host)"));
			takeoverAct->setEnabled(inMeeting);
			connect(takeoverAct, &QAction::triggered, this, [this] {
				if (auto *existing = findChild<QMessageBox *>(QStringLiteral("takeOverAgentConfirm"))) {
					existing->raise();
					existing->activateWindow();
					return;
				}
				auto *box = new QMessageBox(
					QMessageBox::Question,
					QCoreApplication::translate("MeetingUI", "Take Over Room Agent"),
					QCoreApplication::translate(
						"MeetingUI",
						"Disconnect the current room Agent (%1) and broadcast captions from this device instead?")
						.arg(_remoteRoomAgentName.isEmpty()
							? QCoreApplication::translate("MeetingUI", "Remote")
							: _remoteRoomAgentName),
					QMessageBox::Yes | QMessageBox::No,
					this);
				box->setObjectName(QStringLiteral("takeOverAgentConfirm"));
				box->setAttribute(Qt::WA_DeleteOnClose);
				box->setWindowModality(Qt::WindowModal);
				AppTheme::setTone(*box, AppTheme::Tone::Dark);
				connect(box, &QMessageBox::finished, this, [this](int result) {
					if (result == QMessageBox::Yes) {
						enableRoomAgentRoleInteractive(true);
					}
				});
				box->open();
			});
		} else {
			QAction *occupiedAct = menu->addAction(
				QCoreApplication::translate("MeetingUI", "Room Agent Occupied (Host Can Take Over)"));
			occupiedAct->setEnabled(false);
		}
	} else {
		QAction *claimAgentAct = menu->addAction(
			QCoreApplication::translate("MeetingUI", "Act as Room Agent (Broadcast Captions)"));
		claimAgentAct->setEnabled(inMeeting);
		connect(claimAgentAct, &QAction::triggered, this, [this] {
			enableRoomAgentRoleInteractive(false);
		});
	}

	menu->addSeparator();

	// 3. Target language quick submenu
	auto &session = _cameraSessionManager ? *_cameraSessionManager : OpenMeeting::SessionManager::instance();
	const auto prefs = session.mediaPreferences();

	QMenu *langMenu = menu->addMenu(QCoreApplication::translate("MeetingUI", "Translation Target"));
	AppTheme::styleMenu(
		*langMenu,
		AppTheme::effectiveTheme() == AppTheme::Theme::Dark
			? AppTheme::Tone::Dark
			: AppTheme::Tone::Light);
	struct LangChoice {
		QString label;
		QString code;
		bool enableTranslate;
	};
	const std::vector<LangChoice> choices = {
		{ QCoreApplication::translate("MeetingUI", "Original Only (No Translation)"), QString(), false },
		{ QStringLiteral("中文 (zh)"), QStringLiteral("zh"), true },
		{ QStringLiteral("English (en)"), QStringLiteral("en"), true },
		{ QStringLiteral("日本語 (ja)"), QStringLiteral("ja"), true },
		{ QStringLiteral("한국어 (ko)"), QStringLiteral("ko"), true },
		{ QStringLiteral("Français (fr)"), QStringLiteral("fr"), true },
		{ QStringLiteral("Deutsch (de)"), QStringLiteral("de"), true },
		{ QStringLiteral("Español (es)"), QStringLiteral("es"), true },
	};
	bool matchedPreset = false;
	for (const auto &choice : choices) {
		QAction *a = langMenu->addAction(choice.label);
		a->setCheckable(true);
		const bool checked = (!choice.enableTranslate && !prefs.enableTranslationOutput) ||
			(choice.enableTranslate && prefs.enableTranslationOutput &&
			 prefs.translationTargetLanguage.compare(choice.code, Qt::CaseInsensitive) == 0);
		if (choice.enableTranslate && checked) {
			matchedPreset = true;
		}
		a->setChecked(checked);
		connect(a, &QAction::triggered, this, [this, choice] {
			auto &targetSession = _cameraSessionManager
				? *_cameraSessionManager
				: OpenMeeting::SessionManager::instance();
			auto updated = targetSession.mediaPreferences();
			updated.enableTranslationOutput = choice.enableTranslate;
			if (choice.enableTranslate && !choice.code.isEmpty()) {
				updated.translationTargetLanguage = choice.code;
			}
			targetSession.setMediaPreferences(updated);
		});
	}
	if (prefs.enableTranslationOutput && !prefs.translationTargetLanguage.trimmed().isEmpty() && !matchedPreset) {
		const QString customLang = prefs.translationTargetLanguage.trimmed();
		QAction *customAct = langMenu->addAction(
			QCoreApplication::translate("MeetingUI", "Custom (%1)").arg(customLang));
		customAct->setCheckable(true);
		customAct->setChecked(true);
	}

	// 4. Quick toggle for showing live captions
	QAction *captionToggleAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Show live captions"));
	captionToggleAct->setCheckable(true);
	captionToggleAct->setChecked(prefs.showLiveCaptions);
	connect(captionToggleAct, &QAction::toggled, this, [this](bool checked) {
		auto &targetSession = _cameraSessionManager
			? *_cameraSessionManager
			: OpenMeeting::SessionManager::instance();
		auto updated = targetSession.mediaPreferences();
		updated.showLiveCaptions = checked;
		targetSession.setMediaPreferences(updated);
	});

	menu->addSeparator();
	QAction *settingsAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Translation & Copilot Settings..."));
	connect(settingsAct, &QAction::triggered, this, [this] {
		openCopilotSettingsDialog();
	});

	menu->popup(globalPos);
}

namespace {

QString formatRecordingTimerText(std::uint64_t durationMs) {
	const auto totalSec = static_cast<int>(durationMs / 1000u);
	const int hours = totalSec / 3600;
	const int mins = (totalSec % 3600) / 60;
	const int secs = totalSec % 60;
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

std::string buildLocalTimestampToken() {
	const std::time_t now = std::time(nullptr);
	std::tm localTm{};
#if defined(_WIN32)
	const bool ok = (localtime_s(&localTm, &now) == 0);
#else
	const bool ok = (localtime_r(&now, &localTm) != nullptr);
#endif
	if (!ok) {
		return "recording";
	}
	char buf[32] = {};
	const std::size_t n = std::strftime(buf, sizeof(buf), "%Y%m%d_%H%M%S", &localTm);
	return n > 0 ? std::string(buf, n) : std::string("recording");
}

} // namespace

std::filesystem::path MeetingRoomWindow::buildDefaultLocalRecordingPath() const {
	QString baseDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
	if (baseDir.trimmed().isEmpty()) {
		baseDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
	}
	const QDir recordingsDir(QDir(baseDir).filePath(QStringLiteral("Cohavora/Recordings")));
	const std::string meetingId = effectiveMeetingId().toUtf8().toStdString();
	const std::string stamp = buildLocalTimestampToken();
	const std::string defaultName =
		cohavora::media::LocalMeetingRecorder::BuildDefaultFileName(meetingId, stamp);

	std::filesystem::path dirPath = cohavora::platform::PathFromQString(recordingsDir.absolutePath());
	std::filesystem::path candidate = dirPath / defaultName;
	std::error_code ec;
	if (!std::filesystem::exists(candidate, ec)) {
		return candidate;
	}
	const std::string safeId = cohavora::media::LocalMeetingRecorder::SanitizeMeetingId(meetingId);
	for (int seq = 1; seq < 1000; ++seq) {
		candidate = dirPath / ("meeting_" + safeId + "_" + stamp + "_" + std::to_string(seq) + ".wav");
		ec.clear();
		if (!std::filesystem::exists(candidate, ec)) {
			return candidate;
		}
	}
	return candidate;
}

void MeetingRoomWindow::bindLocalRecorderMicSubscription() {
	if (_localRecorderMicSub) {
		_localRecorderMicSub->disconnect();
		_localRecorderMicSub.reset();
	}
	if (!_localAudioSource || !_localRecorder || !_localRecorder->is_active()) {
		return;
	}
	auto weakRecorder = std::weak_ptr<cohavora::media::LocalMeetingRecorder>(_localRecorder);
	auto micMuted = _localRecorderMicMuted;
	_localRecorderMicSub = _localAudioSource->subscribe(
		[weakRecorder, micMuted](const livekit::AudioFrame &frame) {
			if (micMuted && micMuted->load(std::memory_order_acquire)) {
				return;
			}
			const auto recorder = weakRecorder.lock();
			if (!recorder) {
				return;
			}
			const int sr = frame.sampleRate();
			const int ch = frame.numChannels();
			const int spc = frame.samplesPerChannel();
			if (sr <= 0 || ch <= 0 || spc <= 0) {
				return;
			}
			const std::size_t needed = static_cast<std::size_t>(spc) * static_cast<std::size_t>(ch);
			if (frame.data().size() < needed) {
				return;
			}
			recorder->FeedLocalPcm(frame.data().data(), static_cast<std::size_t>(spc), sr, ch);
		});
}

void MeetingRoomWindow::bindLocalRecorderAudioSources() {
	unbindLocalRecorderAudioSources();
	if (!_localRecorder || !_localRecorder->is_active()) {
		return;
	}
	bindLocalRecorderMicSubscription();
	if (_coordinator) {
		auto weakRecorder = std::weak_ptr<cohavora::media::LocalMeetingRecorder>(_localRecorder);
		_localRecorderRemoteObserverId = _coordinator->addRemoteAudioFrameObserver(
			[weakRecorder](
				const QString &speakerIdentity,
				const QString &,
				const QString &trackSid,
				const livekit::AudioFrame &frame) {
				const auto recorder = weakRecorder.lock();
				if (!recorder) {
					return;
				}
				const int sr = frame.sampleRate();
				const int ch = frame.numChannels();
				const int spc = frame.samplesPerChannel();
				if (sr <= 0 || ch <= 0 || spc <= 0) {
					return;
				}
				const std::size_t needed = static_cast<std::size_t>(spc) * static_cast<std::size_t>(ch);
				if (frame.data().size() < needed) {
					return;
				}
				const std::string key = !trackSid.isEmpty()
					? trackSid.toStdString()
					: speakerIdentity.toStdString();
				recorder->FeedRemotePcm(key, frame.data().data(), static_cast<std::size_t>(spc), sr, ch);
			},
			/*includeScreenShareAudio=*/true);
	}
}

void MeetingRoomWindow::unbindLocalRecorderAudioSources() {
	if (_localRecorderMicSub) {
		_localRecorderMicSub->disconnect();
		_localRecorderMicSub.reset();
	}
	if (_localRecorderRemoteObserverId != 0) {
		const auto id = _localRecorderRemoteObserverId;
		_localRecorderRemoteObserverId = 0;
		if (_coordinator) {
			_coordinator->removeRemoteAudioFrameObserver(id);
		}
	}
}

void MeetingRoomWindow::showLocalRecordingBanner(
		const QString &text,
		const char *styleVariant,
		int autoHideMs) {
	if (!_localRecordingBanner || _closeRequested) {
		return;
	}
	if (_localRecordingToastTimer) {
		_localRecordingToastTimer->stop();
	}
	_localRecordingToastActive = (autoHideMs > 0);
	const bool relayout = _localRecordingBanner->isHidden();
	if (styleVariant) {
		const QString nextVariant = QString::fromLatin1(styleVariant);
		if (_localRecordingBannerVariant != nextVariant) {
			_localRecordingBannerVariant = nextVariant;
			if (nextVariant.contains(QStringLiteral("paused"))) {
				Style::setSemanticState(*_localRecordingBanner, Style::SemanticState::Warning);
			} else if (nextVariant.contains(QStringLiteral("error")) || nextVariant.contains(QStringLiteral("failed"))) {
				Style::setSemanticState(*_localRecordingBanner, Style::SemanticState::Danger);
			} else if (nextVariant.contains(QStringLiteral("saved")) || nextVariant.contains(QStringLiteral("active"))) {
				Style::setSemanticState(*_localRecordingBanner, Style::SemanticState::Success);
			} else {
				Style::setSemanticState(*_localRecordingBanner, Style::SemanticState::Normal);
			}
			MeetingUI::AppTheme::setStyleVariant(*_localRecordingBanner, styleVariant);
		}
	}
	if (_localRecordingBanner->text() != text) {
		_localRecordingBanner->setText(text);
	}
	_localRecordingBanner->show();
	_localRecordingBanner->raise();
	if (relayout) {
		QResizeEvent layout(size(), size());
		resizeEvent(&layout);
	}
	if (autoHideMs > 0 && _localRecordingToastTimer) {
		_localRecordingToastTimer->start(autoHideMs);
	}
}

void MeetingRoomWindow::hideLocalRecordingBanner() {
	_localRecordingToastActive = false;
	if (_localRecordingToastTimer) {
		_localRecordingToastTimer->stop();
	}
	if (!_localRecordingBanner || _localRecordingBanner->isHidden()) {
		return;
	}
	_localRecordingBanner->hide();
	QResizeEvent layout(size(), size());
	resizeEvent(&layout);
}

void MeetingRoomWindow::syncLocalRecordingUi() {
	using RecState = cohavora::media::LocalRecordingState;
	if (!_localRecorder) {
		if (_bottomBar) {
			_bottomBar->setLocalRecordingState(RecState::Idle, 0);
		}
		if (!_localRecordingToastActive) {
			hideLocalRecordingBanner();
		}
		return;
	}
	const auto snap = _localRecorder->Snapshot();
	const int elapsedSec = static_cast<int>(snap.duration_ms / 1000u);
	if (_bottomBar) {
		_bottomBar->setLocalRecordingState(snap.state, elapsedSec);
	}
	if (_localRecordingToastActive) {
		return;
	}
	if (snap.state == RecState::Recording) {
		showLocalRecordingBanner(
			QCoreApplication::translate("MeetingUI", "REC %1 - Local meeting audio recording")
				.arg(formatRecordingTimerText(snap.duration_ms)),
			"meeting-room-window-recoverybanner-4");
	} else if (snap.state == RecState::Paused) {
		showLocalRecordingBanner(
			QCoreApplication::translate("MeetingUI", "PAUSED %1 - Local meeting audio recording paused")
				.arg(formatRecordingTimerText(snap.duration_ms)),
			"meeting-room-window-recoverybanner-2");
	} else {
		hideLocalRecordingBanner();
	}
}

void MeetingRoomWindow::handleLocalRecordingStateChanged(
		const cohavora::media::LocalRecordingSnapshot &snapshot) {
	if (_closeRequested) {
		return;
	}
	if (snapshot.state == cohavora::media::LocalRecordingState::Error) {
		unbindLocalRecorderAudioSources();
		if (_bottomBar) {
			_bottomBar->setLocalRecordingState(cohavora::media::LocalRecordingState::Error, 0);
		}
		const QString errText = snapshot.last_error.empty()
			? QCoreApplication::translate("MeetingUI", "Write failed")
			: QString::fromStdString(snapshot.last_error);
		LogToConsole(LogCategory::Error, "LOCAL_RECORDING",
			QCoreApplication::translate("MeetingUI", "Local recording error: %1").arg(errText));
		showLocalRecordingBanner(
			QCoreApplication::translate("MeetingUI", "Local recording failed: %1").arg(errText),
			"meeting-room-window-recoverybanner-4",
			6000);
	}
}

void MeetingRoomWindow::startLocalMeetingRecording() {
	if (!_coordinator || _coordinator->state() != OpenMeeting::MeetingState::InMeeting || _closeRequested) {
		showLocalRecordingBanner(
			QCoreApplication::translate("MeetingUI", "Join the meeting before starting local recording."),
			"meeting-room-window-recoverybanner-2",
			3500);
		return;
	}
	if (_localRecorder && _localRecorder->is_active()) {
		return;
	}
	if (!_localRecorder) {
		_localRecorder = std::make_shared<cohavora::media::LocalMeetingRecorder>();
	}
	if (!_localRecorderUiGate || !_localRecorderUiGate->active()) {
		_localRecorderUiGate = OpenMeeting::QtCallbackGate<MeetingRoomWindow>::Create(this);
	}
	_localRecorder->SetStateCallback({});

	if (_localRecorderMicMuted) {
		_localRecorderMicMuted->store(_config.audioMuted, std::memory_order_release);
	}

	const std::filesystem::path outputPath = buildDefaultLocalRecordingPath();
	cohavora::media::LocalMeetingRecorder::Options opts;
	opts.enable_background_thread = true;
	opts.frame_ms = cohavora::media::LocalMeetingRecorder::kDefaultFrameMs;

	if (!_localRecorder->Start(outputPath, opts)) {
		const auto snap = _localRecorder->Snapshot();
		const QString errText = snap.last_error.empty()
			? QCoreApplication::translate("MeetingUI", "Unable to start recording")
			: QString::fromStdString(snap.last_error);
		LogToConsole(LogCategory::Error, "LOCAL_RECORDING",
			QCoreApplication::translate("MeetingUI", "Failed to start local recording: %1").arg(errText));
		if (_bottomBar) {
			_bottomBar->setLocalRecordingState(cohavora::media::LocalRecordingState::Error, 0);
		}
		showLocalRecordingBanner(
			QCoreApplication::translate("MeetingUI", "Local recording failed: %1").arg(errText),
			"meeting-room-window-recoverybanner-4",
			6000);
		return;
	}

	auto gate = _localRecorderUiGate;
	_localRecorder->SetStateCallback([gate](const cohavora::media::LocalRecordingSnapshot &snap) {
		if (!gate || !gate->active()) {
			return;
		}
		if (snap.state == cohavora::media::LocalRecordingState::Error) {
			gate->Post([snap](MeetingRoomWindow *self) {
				self->handleLocalRecordingStateChanged(snap);
			});
		}
	});

	_localRecordingToastActive = false;
	bindLocalRecorderAudioSources();
	syncLocalRecordingUi();
	LogToConsole(LogCategory::Media, "LOCAL_RECORDING",
		QCoreApplication::translate("MeetingUI", "Local recording started: %1")
			.arg(cohavora::platform::QStringFromPath(outputPath.filename())));
}

void MeetingRoomWindow::pauseLocalMeetingRecording() {
	if (!_localRecorder || !_localRecorder->Pause()) {
		return;
	}
	_localRecordingToastActive = false;
	syncLocalRecordingUi();
	LogToConsole(LogCategory::Media, "LOCAL_RECORDING",
		QCoreApplication::translate("MeetingUI", "Local recording paused"));
}

void MeetingRoomWindow::resumeLocalMeetingRecording() {
	if (!_localRecorder || !_localRecorder->Resume()) {
		return;
	}
	_localRecordingToastActive = false;
	syncLocalRecordingUi();
	LogToConsole(LogCategory::Media, "LOCAL_RECORDING",
		QCoreApplication::translate("MeetingUI", "Local recording resumed"));
}

void MeetingRoomWindow::handleLocalRecordingStopped(
		const cohavora::media::LocalRecordingSnapshot &snap,
		bool showSavedToast) {
	const QString savedPath = cohavora::platform::QStringFromPath(snap.file_path);
	const bool newRecordingActive = (_localRecorder && _localRecorder->is_active());
	if (snap.state == cohavora::media::LocalRecordingState::Error) {
		const QString errText = snap.last_error.empty()
			? QCoreApplication::translate("MeetingUI", "Write failed")
			: QString::fromStdString(snap.last_error);
		LogToConsole(LogCategory::Error, "LOCAL_RECORDING",
			QCoreApplication::translate("MeetingUI", "Local recording stopped with error: %1").arg(errText));
		if (!newRecordingActive && showSavedToast && !_closeRequested) {
			showLocalRecordingBanner(
				QCoreApplication::translate("MeetingUI", "Local recording failed: %1").arg(errText),
				"meeting-room-window-recoverybanner-4",
				6000);
		} else if (!newRecordingActive) {
			hideLocalRecordingBanner();
		}
		return;
	}

	LogToConsole(LogCategory::Media, "LOCAL_RECORDING",
		QCoreApplication::translate("MeetingUI", "Local recording saved (%1 bytes): %2")
			.arg(snap.data_bytes_written)
			.arg(savedPath));
	if (!newRecordingActive && showSavedToast && !_closeRequested) {
		showLocalRecordingBanner(
			QCoreApplication::translate("MeetingUI", "Local recording saved: %1").arg(savedPath),
			"meeting-room-window-recoverybanner-3",
			5000);
	} else if (!newRecordingActive) {
		hideLocalRecordingBanner();
	}
}

void MeetingRoomWindow::stopLocalMeetingRecording(bool showSavedToast) {
	unbindLocalRecorderAudioSources();
	auto recorder = std::move(_localRecorder);
	if (!recorder) {
		if (_bottomBar) {
			_bottomBar->setLocalRecordingState(cohavora::media::LocalRecordingState::Idle, 0);
		}
		if (!showSavedToast) {
			hideLocalRecordingBanner();
		}
		return;
	}
	const bool wasActive = recorder->is_active();
	recorder->SetStateCallback({});
	if (_bottomBar) {
		_bottomBar->setLocalRecordingState(cohavora::media::LocalRecordingState::Idle, 0);
	}
	if (!wasActive) {
		if (!showSavedToast) {
			hideLocalRecordingBanner();
		}
		return;
	}
	if (!showSavedToast || _closeRequested) {
		hideLocalRecordingBanner();
	}
	auto gate = _localRecorderUiGate;
	const bool notifyUi = showSavedToast && !_closeRequested && gate && gate->active();
	if (!OpenMeeting::SessionShutdownService::Instance().SubmitCleanup(
			[recorder, gate, notifyUi]() mutable {
				const auto snap = recorder->Stop();
				recorder.reset();
				if (notifyUi && gate && gate->active()) {
					gate->Post([snap](MeetingRoomWindow *self) {
						self->handleLocalRecordingStopped(snap, true);
					});
				}
			})) {
		const auto snap = recorder->Stop();
		recorder.reset();
		handleLocalRecordingStopped(snap, showSavedToast);
	}
}

void MeetingRoomWindow::setupDanmakuAndPollUi() {
	if (!_stageContainer) {
		return;
	}
	const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
		? AppTheme::Tone::Dark
		: AppTheme::Tone::Light;
	const auto &prefs = _cameraSessionManager
		? _cameraSessionManager->mediaPreferences()
		: OpenMeeting::SessionManager::instance().mediaPreferences();

	const bool waylandSafeHost = QGuiApplication::platformName().startsWith(
		QLatin1String("wayland"), Qt::CaseInsensitive);
	_danmakuOverlay = new DanmakuOverlayWidget(_stageContainer, this);
	_danmakuOverlay->setLocalVisible(prefs.showDanmaku);
	_danmakuOverlay->setGpuFrameSink([this](const QRect &stageRect, const QImage &image) -> bool {
		if (!_videoCanvas || !_usingGpuBackend.load(std::memory_order_acquire) ||
			_whiteboardVisible || !_videoCanvas->isVisible()) {
			if (_videoCanvas) {
				_videoCanvas->clearOverlayBannerImage();
			}
			return false;
		}
		if (image.isNull() || stageRect.isEmpty()) {
			_videoCanvas->clearOverlayBannerImage();
			return true;
		}
		_videoCanvas->setOverlayBannerImage(stageRect, image);
		return true;
	});
	connect(_danmakuOverlay, &DanmakuOverlayWidget::viewportChanged, this,
		[this](const cohavora::danmaku::DanmakuViewport &vp) {
			if (_coordinator) {
				_coordinator->updateDanmakuViewport(vp);
			}
		});

	_danmakuComposer = new DanmakuComposerBar(waylandSafeHost ? static_cast<QWidget *>(this) : _stageContainer);
	_danmakuComposer->setTone(tone);
	_danmakuComposer->setLocalVisible(prefs.showDanmaku);
	_danmakuComposer->hide();
	connect(_danmakuComposer, &DanmakuComposerBar::sendRequested, this,
		[this](const cohavora::danmaku::DanmakuSendInput &input) {
			if (_coordinator) {
				_coordinator->sendDanmaku(input);
			}
		});
	connect(_danmakuComposer, &DanmakuComposerBar::localVisibilityChanged, this,
		[this](bool visible) {
			if (_danmakuOverlay) {
				_danmakuOverlay->setLocalVisible(visible);
			}
			if (_bottomBar) {
				_bottomBar->setDanmakuVisible(visible);
			}
			if (_coordinator) {
				_coordinator->setDanmakuLocalVisible(visible);
			}
		});
	connect(_danmakuComposer, &DanmakuComposerBar::hostPolicyChangeRequested, this,
		[this](bool enabled, bool hostOnly) {
			if (_coordinator) {
				_coordinator->setDanmakuPolicy(enabled, hostOnly);
			}
		});
	connect(_danmakuComposer, &DanmakuComposerBar::closeRequested, this, [this]() {
		_danmakuComposerVisible = false;
		if (_danmakuComposer) {
			_danmakuComposer->hide();
		}
		if (_bottomBar) {
			_bottomBar->setDanmakuComposerOpen(false);
		}
		updateStageGeometry();
	});
	if (_bottomBar) {
		_bottomBar->setDanmakuVisible(prefs.showDanmaku);
	}

	_pollPanel = new MeetingPollPanelWidget(this);
	_pollPanel->setTone(tone);
	_pollPanel->hide();
	if (_coordinator) {
		const auto projectPollNames = [panel = _pollPanel](const std::vector<OpenMeeting::ParticipantInfo> &people) {
			QHash<QString, QString> names;
			for (const auto &person : people) {
				const auto name = person.name.trimmed();
				if (!person.isAgent && !person.identity.isEmpty() &&
					name != person.identity && !isChatSenderPlaceholderName(name)) {
					names.insert(person.identity, name);
				}
			}
			panel->updateParticipantNames(std::move(names));
		};
		connect(_coordinator.get(), &OpenMeeting::MeetingCoordinator::participantsUpdated,
		        _pollPanel, projectPollNames);
		projectPollNames(_coordinator->participants());
	}
	_pollPanel->setExportProvider(
		[this](const QString &pollId,
			   cohavora::poll::PollExportFormat format,
			   std::function<void(std::optional<QString>)> onDone) {
			if (_coordinator) {
				_coordinator->exportPollSnapshot(pollId, format, std::move(onDone));
			} else if (onDone) {
				onDone(std::nullopt);
			}
		});
	connect(_pollPanel, &MeetingPollPanelWidget::createPollRequested, this,
		[this](const QString &specJson) {
			if (_coordinator) {
				_coordinator->createPoll(specJson);
			}
		});
	connect(_pollPanel, &MeetingPollPanelWidget::castVoteRequested, this,
		[this](const QString &pollId, const std::vector<std::int32_t> &indices) {
			if (_coordinator) {
				_coordinator->castPollVote(pollId, indices);
			}
		});
	connect(_pollPanel, &MeetingPollPanelWidget::managePollRequested, this,
		[this](const QString &pollId, cohavora::poll::PollManageAction action) {
			if (_coordinator) {
				_coordinator->managePoll(pollId, action);
			}
		});
	connect(_pollPanel, &MeetingPollPanelWidget::detailRequested, this,
		[this](const QString &pollId, std::uint32_t offset, quint64 requestId) {
			if (_coordinator) {
				_coordinator->requestPollDetail(pollId, offset, requestId);
			}
		});
	connect(_pollPanel, &MeetingPollPanelWidget::openUnvotedCountChanged, this,
		[this](int count) {
			if (_bottomBar) {
				_bottomBar->setPollUnvotedCount(count);
			}
		});
	connect(_pollPanel, &MeetingPollPanelWidget::detachWindowRequested, this, [this]() {
		detachPollPanelToWindow();
	});
	connect(_pollPanel, &MeetingPollPanelWidget::embedWindowRequested, this, [this]() {
		embedPollPanelFromWindow(true);
	});
	connect(_pollPanel, &MeetingPollPanelWidget::closeRequested, this, [this]() {
		if (_pollDetached) {
			embedPollPanelFromWindow(false);
			return;
		}
		if (_activeSidebar == ActiveSidebar::Polls) {
			switchSidebar(ActiveSidebar::None);
		}
	});

	_pollResultBanner = new PollResultBannerWidget(waylandSafeHost ? static_cast<QWidget *>(this) : _stageContainer);
	_pollResultBanner->hide();
	connect(_pollResultBanner, &PollResultBannerWidget::visibilityStateChanged, this, [this](bool) {
		updateStageGeometry();
	});
	connect(_pollPanel, &MeetingPollPanelWidget::publishedPollBannerReady, this,
		[this](const MeetingUI::PollCardData &poll) {
			if (_pollResultBanner && _stageContainer) {
				_pollResultBanner->showPublishedPoll(poll);
				if (_pollResultBanner->parentWidget() == _stageContainer) {
					_pollResultBanner->repositionInStage(_stageContainer, 16);
				} else {
					updateStageGeometry();
				}
			}
		});
	connect(_pollResultBanner, &PollResultBannerWidget::viewPollRequested, this,
		[this](const QString &pollId) {
			const QPointer<MeetingPollPanelWidget> panel(_pollPanel);
			if (!panel || pollId.isEmpty() || !panel->model()->findPoll(pollId)) return;
			const QPointer<MeetingRoomWindow> self(this);
			const bool floating = _sharePresentationController && _sharePresentationController->isFloatingModeActive();
			const bool floatingPoll = floating && _sharePresentationController->floatingToolPanelSidebarId() == 12;
			if ((_pollDetached && _pollStandaloneWindow) || floatingPoll) {
				const QPointer<QWidget> host(panel->window());
				if (host->isMinimized()) host->showNormal();
				else host->show();
				if (host) host->raise();
				if (host) host->activateWindow();
				if (self && _pollDetached && _bottomBar) _bottomBar->setActiveSidebar(12);
			} else if (floating || _activeSidebar != ActiveSidebar::Polls) {
				switchSidebar(ActiveSidebar::Polls);
			}
			if (self && panel) panel->revealPoll(pollId);
		});

	if (_videoCanvas) {
		_videoCanvas->addRemoteInputExclusionWidget(_pollResultBanner);
		_videoCanvas->addRemoteInputExclusionWidget(_danmakuComposer);
	}
}

void MeetingRoomWindow::setupEffectsPanelUi() {
	if (_coordinator && _coordinator->videoEffectController()) {
		syncVideoEffectPipelineBackground(
			_coordinator->videoEffectPipeline().get(),
			_coordinator->videoEffectController()->GetConfig());
		if (_bottomBar) {
			_bottomBar->setEffectsActive(
				_coordinator->videoEffectController()->GetConfig().HasAnyActiveEffect());
		}
	}
}

void MeetingRoomWindow::syncEffectsDialogPreviewSource() {
	if (!_effectsDialog) {
		return;
	}
	if (_coordinator) {
		_effectsDialog->setExternalPipeline(_coordinator->videoEffectPipeline());
	}
}

void MeetingRoomWindow::showVideoEffectsDialog() {
	if (_effectsDialog) {
		if (_coordinator) {
			_effectsDialog->setE2eeRequired(_coordinator->requiresEncryption());
		}
		if (_effectsDialog->panel()) {
			_effectsDialog->panel()->syncCatalogFromPluginHost();
		}
		syncEffectsDialogPreviewSource();
		_effectsDialog->show();
		_effectsDialog->raise();
		_effectsDialog->activateWindow();
		return;
	}

	auto controller = _coordinator
		? _coordinator->videoEffectController()
		: std::make_shared<cohavora::plugin::VideoEffectController>();
	if (!controller) {
		controller = std::make_shared<cohavora::plugin::VideoEffectController>();
	}

	auto *dlg = new VideoEffectsDialog(controller, shareOverlayDialogParent());
	dlg->setAttribute(Qt::WA_DeleteOnClose, true);
	if (_coordinator) {
		dlg->setE2eeRequired(_coordinator->requiresEncryption());
	}
	_effectsDialog = dlg;

	connect(dlg, &VideoEffectsDialog::configJsonChanged, this, [this](const QString &json) {
		if (_coordinator) {
			_coordinator->setVideoEffectConfigJson(json);
			if (_coordinator->videoEffectController() && _bottomBar) {
				_bottomBar->setEffectsActive(
					_coordinator->videoEffectController()->GetConfig().HasAnyActiveEffect());
			}
		} else {
			OpenMeeting::SessionManager::instance().setVideoEffectConfigJson(json);
		}
	});
	connect(dlg, &VideoEffectsDialog::audioDenoiseModeChanged, this,
		[this](VideoEffectsPanelWidget::AudioDenoiseUiMode uiMode, const QString &pluginId) {
			const QString effectivePluginId =
				(uiMode == VideoEffectsPanelWidget::AudioDenoiseUiMode::Plugin)
					? pluginId.trimmed()
					: QString();
			const auto resolvedMode =
				VideoEffectsPanelWidget::ResolveNoiseSuppressionMode(uiMode, effectivePluginId);
			if (_coordinator) {
				_coordinator->applyAudioDenoiseMode(resolvedMode, effectivePluginId);
			} else {
				OpenMeeting::SessionManager::instance().setAudioDenoiseSelection(
					resolvedMode, effectivePluginId);
			}
		});
	connect(dlg, &VideoEffectsDialog::importChvpackRequested, this,
		[this, dlg = QPointer<VideoEffectsDialog>(dlg)](const QString &filePath) {
			if (filePath.trimmed().isEmpty() || !dlg || dlg->isImportInProgress()) {
				return;
			}
			const bool e2eeReq = _coordinator
				? _coordinator->requiresEncryption()
				: OpenMeeting::SessionManager::instance().meetingSecurityPreferences().allMeetingsE2ee;
			const std::string utf8Path = filePath.toStdString();
			QPointer<MeetingRoomWindow> weakSelf(this);
			dlg->setImportInProgress(true);
			dlg->showStatusFeedback(
				QCoreApplication::translate("MeetingUI", "Importing model pack..."),
				false);
			QThreadPool::globalInstance()->start([weakSelf, dlg, utf8Path, e2eeReq]() {
				cohavora::plugin::PluginHost::Instance().RegisterBuiltinPlugins();
				std::string packId;
				std::string errCode;
				const auto rc = cohavora::plugin::ModelPackManager::Instance().ImportPack(
					utf8Path, e2eeReq, &packId, &errCode);
				QCoreApplication *app = QCoreApplication::instance();
				if (!app) {
					return;
				}
				const QString qPackId = QString::fromStdString(packId);
				const QString qErr = errCode.empty()
					? (rc == COHAVORA_PLUGIN_E2EE_BLOCKED
						? QStringLiteral("e2ee_blocked_unsigned_pack")
						: QStringLiteral("import_failed"))
					: QString::fromStdString(errCode);
				QMetaObject::invokeMethod(
					app,
					[weakSelf, dlg, rc, qPackId, qErr]() {
						if (rc == COHAVORA_PLUGIN_OK && weakSelf && weakSelf->_coordinator) {
							emit weakSelf->_coordinator->mediaPluginCatalogChanged();
						}
						if (!dlg) {
							return;
						}
						dlg->setImportInProgress(false);
						if (rc == COHAVORA_PLUGIN_OK) {
							dlg->showStatusFeedback(
								QCoreApplication::translate("MeetingUI", "Imported model pack: %1").arg(qPackId),
								false);
						} else {
							dlg->showStatusFeedback(
								qErr == QLatin1String("e2ee_blocked_unsigned_pack")
									? QCoreApplication::translate("MeetingUI", "Unsigned pack blocked by E2EE policy")
									: QCoreApplication::translate("MeetingUI", "Model pack import failed: %1").arg(qErr),
								true);
						}
						if (dlg->panel()) {
							dlg->panel()->syncCatalogFromPluginHost();
						}
					},
					Qt::QueuedConnection);
			});
		});
	connect(dlg, &VideoEffectsDialog::pluginActivationRequested, this,
		[this, dlg = QPointer<VideoEffectsDialog>(dlg)](const QString &pluginId, bool active) {
			QString err;
			bool ok = false;
			if (_coordinator) {
				ok = _coordinator->setMediaPluginActive(pluginId, active, &err);
			} else {
				const bool e2eeReq = OpenMeeting::SessionManager::instance()
					.meetingSecurityPreferences().allMeetingsE2ee;
				const auto rc = cohavora::plugin::PluginHost::Instance().SetPluginActive(
					pluginId.toStdString(), active, e2eeReq);
				ok = (rc == COHAVORA_PLUGIN_OK);
				if (!ok) {
					err = (rc == COHAVORA_PLUGIN_E2EE_BLOCKED)
						? QStringLiteral("e2ee_blocked_unsigned_plugin")
						: QStringLiteral("plugin_activation_failed");
				}
			}
			if (dlg) {
				if (!ok) {
					dlg->showStatusFeedback(
						err == QLatin1String("e2ee_blocked_unsigned_plugin")
							? QCoreApplication::translate("MeetingUI", "Unsigned external plugin blocked by E2EE policy")
							: QCoreApplication::translate("MeetingUI", "Plugin activation failed: %1").arg(err),
						true);
				}
				if (dlg->panel()) {
					dlg->panel()->syncCatalogFromPluginHost();
				}
			}
		});
	connect(dlg, &VideoEffectsDialog::catalogRefreshRequested, this,
		[dlg = QPointer<VideoEffectsDialog>(dlg)]() {
			if (dlg && dlg->panel()) {
				dlg->panel()->syncCatalogFromPluginHost();
			}
		});

	syncEffectsDialogPreviewSource();
	dlg->show();
	syncMainWindowCaptureExclusion();
	dlg->raise();
	dlg->activateWindow();
}

void MeetingRoomWindow::retireVideoEffectsDialog(bool immediateDelete) {
	if (!_effectsDialog) {
		return;
	}
	QPointer<VideoEffectsDialog> dlg = _effectsDialog;
	_effectsDialog.clear();
	dlg->disconnect(this);
	dlg->hide();
	if (immediateDelete) {
		delete dlg.data();
	} else {
		dlg->deleteLater();
	}
}

void MeetingRoomWindow::detachPollPanelToWindow() {
	if (!_pollPanel) {
		return;
	}
	if (_pollDetached && _pollStandaloneWindow) {
		_pollStandaloneWindow->show();
		_pollStandaloneWindow->raise();
		_pollStandaloneWindow->activateWindow();
		return;
	}

	_pollDetached = true;
	if (_activeSidebar == ActiveSidebar::Polls) {
		_activeSidebar = ActiveSidebar::None;
	}

	class PollDetachedContainerDialog final : public MeetingUI::Window::AppDialog {
	public:
		std::function<void()> onNativeClosed;
		explicit PollDetachedContainerDialog(QWidget *parent)
			: MeetingUI::Window::AppDialog(parent, [] {
				  MeetingUI::Window::AppDialogOptions opts;
				  opts.preferredSize = QSize(390, 560);
				  opts.resizable = true;
				  opts.useBuiltInTitleBar = false;
				  return opts;
			  }()) {}
	protected:
		void closeEvent(QCloseEvent *ev) override {
			if (onNativeClosed) {
				ev->ignore();
				onNativeClosed();
				return;
			}
			MeetingUI::Window::AppDialog::closeEvent(ev);
		}
	};

	if (_pollSurfaceHost) {
		_pollSurfaceHost->retire();
		_pollSurfaceHost->deleteLater();
		_pollSurfaceHost.clear();
	}

	auto *win = new PollDetachedContainerDialog(shareOverlayDialogParent());
	win->setObjectName(QStringLiteral("pollStandaloneWindow"));
	win->setDialogTitle(QCoreApplication::translate("MeetingUI", "Polls"));
	win->setModal(false);
	win->setFooterVisible(false);

	auto *vbox = win->contentLayout();
	vbox->setContentsMargins(0, 0, 0, 0);
	vbox->setSpacing(0);

	_pollPanel->hide();
	_pollPanel->setEmbeddedMode(false);
	_pollPanel->setParent(win->contentWidget());
	vbox->addWidget(_pollPanel, 1);
	_pollPanel->show();

	win->setMinimumSize(330, 420);

	const QPointer<QWidget> headerBar(_pollPanel->headerBar());
	win->setCaptionHitTestOverride([win, headerBar](QPoint point) {
		if (!headerBar || !headerBar->isVisibleTo(win)) {
			return false;
		}
		const QPoint local = headerBar->mapFrom(win, point);
		if (!headerBar->rect().contains(local)) {
			return false;
		}
		for (QWidget *child = headerBar->childAt(local); child && child != headerBar;
			 child = child->parentWidget()) {
			if (qobject_cast<QAbstractButton *>(child) || child->focusPolicy() != Qt::NoFocus) {
				return false;
			}
		}
		return true;
	});

	win->onNativeClosed = [this]() {
		embedPollPanelFromWindow(false);
	};
	_pollStandaloneWindow = win;

	if (_bottomBar) {
		_bottomBar->setActiveSidebar(12);
	}
	if (isVisible() && !isMinimized()) {
		QResizeEvent ev(size(), size());
		resizeEvent(&ev);
	}
	win->show();
	syncMainWindowCaptureExclusion();
	win->raise();
	win->activateWindow();
}

void MeetingRoomWindow::embedPollPanelFromWindow(bool showInSidebar) {
	_pollDetached = false;
	QPointer<QDialog> oldWin = _pollStandaloneWindow;
	_pollStandaloneWindow.clear();

	if (_pollPanel) {
		if (auto *appDlg = qobject_cast<MeetingUI::Window::AppDialog *>(oldWin.data())) {
			appDlg->contentLayout()->removeWidget(_pollPanel);
		} else if (oldWin && oldWin->layout()) {
			oldWin->layout()->removeWidget(_pollPanel);
		}
		_pollPanel->hide();
		_pollPanel->setParent(this);
		_pollPanel->setWindowModeToggleVisible(true);
		_pollPanel->setEmbeddedMode(true);
	}

	if (oldWin) {
		oldWin->disconnect();
		oldWin->hide();
		oldWin->deleteLater();
	}

	if (showInSidebar) {
		_activeSidebar = ActiveSidebar::Polls;
		_animateNextSidebarOpen = isVisible() && AppTheme::animationsEnabled();
		if (_bottomBar) {
			_bottomBar->setActiveSidebar(12);
		}
	} else if (_bottomBar && _activeSidebar == ActiveSidebar::None) {
		_bottomBar->setActiveSidebar(0);
	}

	if (isVisible() && !isMinimized()) {
		QResizeEvent ev(size(), size());
		resizeEvent(&ev);
	}
}

void MeetingRoomWindow::retirePollStandaloneWindow(bool immediateDelete) {
	_pollDetached = false;
	QPointer<QDialog> oldWin = _pollStandaloneWindow;
	_pollStandaloneWindow.clear();

	if (_pollPanel && _pollPanel->parentWidget() != this) {
		if (auto *appDlg = qobject_cast<MeetingUI::Window::AppDialog *>(oldWin.data())) {
			appDlg->contentLayout()->removeWidget(_pollPanel);
		} else if (oldWin && oldWin->layout()) {
			oldWin->layout()->removeWidget(_pollPanel);
		}
		_pollPanel->hide();
		_pollPanel->setParent(this);
		_pollPanel->setWindowModeToggleVisible(true);
		_pollPanel->setEmbeddedMode(true);
	}

	if (oldWin) {
		oldWin->disconnect();
		oldWin->hide();
		if (immediateDelete) {
			delete oldWin.data();
		} else {
			oldWin->deleteLater();
		}
	}
}

void MeetingRoomWindow::toggleDanmakuComposer() {
	if (!_danmakuComposer) {
		return;
	}
	_danmakuComposerVisible = !_danmakuComposerVisible;
	if (_bottomBar) {
		_bottomBar->setDanmakuComposerOpen(_danmakuComposerVisible);
	}
	updateStageGeometry();
	if (_danmakuComposerVisible) {
		_danmakuComposer->show();
		_danmakuComposer->raise();
		_danmakuComposer->focusInput();
	} else {
		_danmakuComposer->hide();
	}
}

void MeetingRoomWindow::positionStageOverlays() {
	if (!_stageContainer) {
		return;
	}
	if (_pollResultBanner && _pollResultBanner->isVisible() &&
		_pollResultBanner->parentWidget() == _stageContainer) {
		_pollResultBanner->repositionInStage(_stageContainer, 16);
	}
	if (_danmakuComposer && _danmakuComposer->parentWidget() == _stageContainer) {
		const int stageW = _stageContainer->width();
		const int stageH = _stageContainer->height();
		const int barW = std::min(560, std::max(280, stageW - 32));
		const int barH = std::max(46, _danmakuComposer->sizeHint().height());
		const int barX = std::max(0, (stageW - barW) / 2);
		const int barY = std::max(8, stageH - barH - 12);
		_danmakuComposer->setGeometry(barX, barY, barW, barH);
		if (_danmakuComposerVisible) {
			_danmakuComposer->show();
			_danmakuComposer->raise();
		}
	}
	if (_danmakuOverlay) {
		_danmakuOverlay->syncGeometry();
	}
	if (_videoPagingControls && _videoPagingControls->isFloatingOverlay()) {
		const int extraBottom = (_danmakuComposer && _danmakuComposerVisible)
			? (_danmakuComposer->height() + 20)
			: 12;
		_videoPagingControls->setBottomOffset(extraBottom);
		_videoPagingControls->syncOverlayGeometry();
	}
}

} // namespace MeetingUI
