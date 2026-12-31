// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QCoreApplication>

#include "base/basic_types.h"
#include "ui/widgets/rp_window.h"
#include "src/core/meeting_media_intent.h"
#include "src/core/local_meeting_recorder.h"
#include "src/core/os_network_hint.h"
#include "src/platform/camera_device_monitor.h"
#include "src/platform/screen_lock_monitor.h"
#include "src/platform/system_power_monitor.h"
#include "src/rtc/video_frame.h"
#include "src/core/room.h"
#include "src/core/local_audio_track.h"
#include "src/core/local_video_track.h"
#include "src/media/camera_source_manager.h"
#include "src/media/camera_enumerator.h"
#include "src/media/audio_device_enumerator.h"
#include "src/media/microphone_capture.h"
#include "src/core/meeting_coordinator.h"
#include "src/core/session_shutdown_service.h"
#include "src/render/video_render_session.h"
#include "src/ui/participants_sidebar_widget.h"
#include "src/ui/meeting_chat_sidebar_widget.h"
#include "src/ui/meeting_transcript_sidebar_widget.h"
#include "src/agent/agent_coordinator.h"
#include "src/agent/meeting_minutes_service.h"
#include "src/agent/meeting_translator_service.h"
#include "src/agent/room_agent_publisher.h"
#include "src/ui/copilot_sidebar_widget.h"
#include "src/ui/render/video_canvas.h"
#include "src/ui/camera_switch_completion_owner.h"
#include "src/ui/camera_device_discovery.h"
#include "src/ui/audio_device_discovery.h"
#include <array>
#include "src/ui/video_tile_widget.h"
#include "src/ui/room_top_bar_widget.h"
#include "src/ui/room_bottom_bar_widget.h"
#include "src/ui/sip_dtmf_keypad_dialog.h"
#include "src/ui/window/app_surface_host.h"

#include <QtWidgets/QWidget>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtCore/QPointer>
#include <QtCore/QPointF>
#include <QtCore/QAbstractNativeEventFilter>
#include "media/camera_source_manager.h"
#include <QtWidgets/QSlider>
#include "src/ui/audio_visualizer_widget.h"
#include <QtCore/QTimer>
#include <QtCore/QTime>
#include <QtGui/QImage>
#include <QtGui/QFont>
#include <QtGui/QPainter>
#include <memory>

class QVariantAnimation;
#include <vector>
#include <thread>
#include <atomic>
#include <mutex>
#include <cstring>
#include <functional>
#include <optional>
#include <set>


class CameraOwnerInspectionAccess;
class ParticipantWindowInspectionAccess;

namespace OpenMeeting {
class CallInviteController;
struct CallSession;
class ContactCatalogController;
class PresenceWatchController;
}

namespace MeetingApp {
class AutomationHostBridge;
}

namespace MeetingUI {
class MeetingEncryptionPanel;
class RemoteControlUi;
class MeetingLayoutPopup;
class MeetingVideoPager;
class SharedScreenWindow;
class FloatingMemberListWindow;
class ScreenSharePresentationController;
class SystemTrayController;
class DesktopShellInspectionAccess;

class WhiteboardPanel;
class AnnotationOverlayWindow;
class DanmakuOverlayWidget;
class DanmakuComposerBar;
class MeetingPollPanelWidget;
class PollResultBannerWidget;
class VideoEffectsDialog;


enum class ActiveSidebar {
	None,          // Sidebar collapsed, video stage full-width
	Participants,  // Show participants list only
	Chat,          // Show meeting chat history only
	Transcript,    // Real-time multi-party transcription and meeting minutes
	Copilot,       // AI Copilot sidebar
	Polls          // In-meeting polls & voting sidebar (embedded by default)
};

enum class InvitationMode {
	Disabled,
	BusinessMeetingId,
};


// ----------------------------------------------------
// MeetingRoomWindow: Modern meeting room main window
// ----------------------------------------------------
class MeetingRoomWindow : public Ui::RpWidget, private QAbstractNativeEventFilter {
	Q_OBJECT
	friend class MeetingApp::AutomationHostBridge;
public:
	struct Config {
		QString serverUrl;
		QString token;
		QString meetingId;
		QString displayName = QCoreApplication::translate("MeetingUI", "Cohavora User");
		bool audioMuted = false;
		bool videoEnabled = true;
		QString videoCodec = "vp8"; // "vp8", "h264", "vp9", "av1"
		QString backupCodec = "vp8";
		livekit::BackupCodecPolicy backupCodecPolicy = livekit::BackupCodecPolicy::PreferRegression;
		InvitationMode invitationMode = InvitationMode::Disabled;
		std::shared_ptr<OpenMeeting::AgentCoordinator> agentCoordinator;
		OpenMeeting::ContactCatalogController *contacts = nullptr;
		OpenMeeting::PresenceWatchController *presence = nullptr;
		OpenMeeting::CallInviteController *callInvite = nullptr;
		SystemTrayController *trayController = nullptr;
		std::function<void(QWidget *parent)> openCopilotSettings;
		std::function<void(int pageIndex, int subTabIndex, QWidget *parent)> openSettingsPage;
	};

	// Constructs presentation only; no device startup waits on the Qt thread.
	explicit MeetingRoomWindow(const Config &config,
	                           std::shared_ptr<OpenMeeting::MeetingCoordinator> coordinator = nullptr,
	                           QWidget *parent = nullptr);
	// Call after show(). Admission is invoked once, only after device preparation.
	void prepareMediaAndJoin(std::function<void()> admission);
	void requestScreenShare();
	void requestDefaultScreenShare(bool shareAudio = false);
	void setScreenShareFloatingPresentationEnabled(bool enabled);
	static void closeStandaloneNotices();
	static void showStandaloneNotice(const QString &objectName, QMessageBox::Icon icon,
		const QString &title, const QString &message);
	~MeetingRoomWindow() override;

	void receiveRemoteVideoFrame(
		const QImage &frame,
		const QString &user,
		livekit::render::VideoRenderFrame::Ptr renderFrame = {});
	void receiveLocalVideoFrame(
		const QImage &frame,
		livekit::render::VideoRenderFrame::Ptr renderFrame = {});

	void onRemoteParticipantJoined(const QString &identity, const QString &name = QString());
	void onRemoteParticipantLeft(const QString &identity);
	void onRemoteTrackMuted(const QString &identity, bool isVideo, bool muted);
	void updateActiveSpeakers(const std::vector<livekit::ActiveSpeakerInfo> &speakers);

	void onKickedOff(const QString &reason, int reasonCode);
	void onMeetingKickOff(livekit::RoomDisconnectReason reason);
	void onSessionInvalidated(OpenMeeting::SessionInvalidationReason reason);
	void onRemoteMuteRequested(bool isVideo, bool mute, const QString &operatorId);
	void onMeetingDetailUpdated(const OpenMeeting::MeetingDetail &detail);
	void onHostRoleChanged(const QString &newHostId, const QString &operatorName);
	void handleEndMeetingClicked();
	[[nodiscard]] bool requiresLeaveConfirmationOnClose() const;
	void beginLeaveTimingObservation();
	void toggleLocalAudioMute();
	void openChatSidebar();
	void handleSystemScreenLockChanged(bool locked);
	void handleSystemPowerSuspending();
	void handleSystemPowerResumed();
	void handleCameraDevicesChanged();
	std::shared_ptr<livekit::VideoSource> meetingCameraPreviewSource() const;
	void applyMeetingCameraSettings(const QString &devicePath, int width, int height, int fps);
	[[nodiscard]] bool isPushToTalkActive() const { return _pushToTalkActive; }
	[[nodiscard]] bool isLocalAudioMuted() const { return _config.audioMuted; }
	livekit::render::RenderDiagnostics renderDiagnostics() const { return _renderDiagnostics; }

signals:
	void meetingCameraPreviewSourceChanged();

protected:
	bool eventHook(QEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;
	void resizeEvent(QResizeEvent *e) override;
	void moveEvent(QMoveEvent *e) override;
	void paintEvent(QPaintEvent *e) override;
	void showEvent(QShowEvent *e) override;
	void hideEvent(QHideEvent *e) override;
	void changeEvent(QEvent *e) override;
	void closeEvent(QCloseEvent *e) override;

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;
#else
	bool nativeEvent(const QByteArray &eventType, void *message, long *result) override;
#endif

private slots:
	void onTimerTick();
	void onRemoteRenderTick();
	void onProactiveRemoteRenderWake();

private:
	friend class ::CameraOwnerInspectionAccess;
	friend class ::ParticipantWindowInspectionAccess;
	friend class DesktopShellInspectionAccess;
	struct ParticipantWindowInjectionTag final {};
	MeetingRoomWindow(
		ParticipantWindowInjectionTag,
		const Config &config,
		std::shared_ptr<OpenMeeting::MeetingCoordinator> coordinator,
		bool fullLayoutForChatPrivacy = false,
		QWidget *parent = nullptr);

	struct CameraOwnerInjectionTag final {};
	using CameraLogEffect = std::function<void(bool error, const QString &tag, const QString &message)>;
	using CameraWarningEffect = std::function<void(QWidget *parent, const QString &title, const QString &message)>;
	using InvitationNoticeEffect = std::function<void(bool success, const QString &title, const QString &message)>;

	MeetingRoomWindow(
		CameraOwnerInjectionTag,
		const Config &config,
		std::shared_ptr<livekit::CameraSourceManager> cameraManager,
		OpenMeeting::SessionManager &sessionManager,
		QWidget *parent = nullptr);

	void setupNativeWindow();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override;
#else
	bool nativeEventFilter(const QByteArray &eventType, void *message, long *result) override;
#endif
#if defined(Q_OS_WIN)
	int nativeResizeHitTest(LPARAM position) const;
#endif
	bool _nativeResizeFilterInstalled = false;
	void initLayout();
	void updateVideoLayout();
	void setupWhiteboardBinding();
	void setupDanmakuAndPollUi();
	void setupEffectsPanelUi();
	void showVideoEffectsDialog();
	void syncEffectsDialogPreviewSource();
	void retireVideoEffectsDialog(bool immediateDelete = false);
	void detachPollPanelToWindow();
	void embedPollPanelFromWindow(bool showInSidebar);
	void retirePollStandaloneWindow(bool immediateDelete = false);
	void toggleDanmakuComposer();
	void positionStageOverlays();
	void setupRemoteControl();
	std::unique_ptr<RemoteControlUi> _remoteControlUi;
    void showVideoTileMenu(const QString& renderKey, const QPoint& globalAnchor = {});
    void detachSharedScreen(std::optional<livekit::TrackKey> key, bool local);
    void returnSharedScreen();
    void retireSharedScreenWindow();
    void syncSharedScreenPlan();
    void syncFloatingListWindowVisibility();
    void retireFloatingListWindow();
    void dockFloatingMemberList();
    bool isFloatingStripModeActive() const;
    bool isFloatingListVisible() const;
    void updateFloatingListLayout(VideoTileWidget* pinnedTile);
    void removeUserFromCanvases(const std::string& key);

    bool isDetachedShareFrame(const QString& key) const;
    bool isSharedScreenVisible() const;
    std::unique_ptr<SharedScreenWindow> _sharedWindow;
    std::unique_ptr<FloatingMemberListWindow> _floatingListWindow;
    std::set<QString> _floatingStripRenderKeys;
    uint64_t _floatingSurfaceId = 0;
    bool _lastFloatingCollapsed = false;
    bool _lastFloatingMinimized = false;
    std::optional<livekit::DetachedShareViewport> _detachedShareIntent;
    uint64_t _nextSharedSurfaceId = 0;
    uint64_t _displayedSharedSurfaceId = 0;
    bool _sharedReturnPending = false;
    bool _receiveRemoteVideo = true;
	void setupVideoPagingControls();
	void peekActiveVideoPager();
	void setupLiveCaptionBanner();
	void onMeetingTranscriptionReceived(const OpenMeeting::MeetingTranscriptItem &item);
	void clearLiveCaption();
	void saveVideoLayoutPreferences();
	QString _savedVideoLayout;
	uint32_t _savedGridCapacity = 9;
	bool _savedSpeakingOnly = false;
	bool _hasSavedVideoLayoutPreferences = false;
	void updateStageGeometry();
	void setWhiteboardVisible(bool visible);
	void scheduleViewportIntent(bool immediate = false);
	void submitViewportIntent();
	void applyAcceptedVideoDemandPlan(livekit::VideoDemandPlan plan);
	void syncVisibleRemoteTiles();
	void reconcileRemoteRenderSelection();
	bool isVideoStageVisible() const;
    bool localScreenPreviewVisible() const;
    void updateLocalScreenPreviewDemand();
	bool isTrackVisible(const livekit::TrackKey &key) const;
	std::optional<livekit::TrackKey> trackKeyForRenderKey(const QString &renderKey) const;
	VideoTileWidget *ensureRemoteCameraTile(const QString &identity, const QString &name);
	void recycleRemoteCameraTile(std::unique_ptr<VideoTileWidget> tile);
	VideoTileWidget *ensureRemoteScreenTile(const livekit::VideoSeat &seat, const QString &name);
	VideoTileWidget *remoteVideoTile(const livekit::TrackKey &key) const;
	void openAnnotationOverlay();
	void closeAnnotationOverlay();
	void invalidateAnnotationBinding();
	bool handleRemoteAnnotationGesture(QObject *watched, QEvent *event);
	void publishRemoteAnnotation(const livekit::TrackKey &key, const QString &action);
	std::optional<livekit::TrackKey> _remoteAnnotationTarget;
	std::vector<QPointF> _remoteAnnotationPoints;
	quint64 _remoteAnnotationRevision = 0;
	void setAnnotationInteractionEnabled(bool enabled);
	void tryActivateGpuBackend();
	void receiveRenderedVideoFrame(
		const QImage&,
		const QString&,
		livekit::render::VideoRenderFrame::Ptr);
	void receiveGpuVideoFrame(const std::string&, livekit::render::VideoRenderFrame::Ptr);
	void fallBackToQtCpuBackend();
	void syncVideoCanvasLayout(const std::vector<VideoTileWidget*> &tiles);
	void setupVideoCanvasInteractions();
	void bindTileInteractions(VideoTileWidget *tile);
	void setPinnedTile(const QString &renderKey, bool pinned);
	VideoTileWidget *focusedVideoTile() const;
	void togglePinForRenderKey(const QString &renderKey);
	void setupCoordinatorBindings();
	void showDepartureNotice(const QString &title, const QString &message,
		QMessageBox::Icon icon = QMessageBox::Warning);
	void dismissDepartureNotice();
	void setupInvitationBinding();
	void handleInviteClicked();
	void copyMeetingIdInvitation();
	void openInMeetingContactInviteDialog();
	void showSilentMissedCallBanner(const OpenMeeting::CallSession &session);
	void showInvitationNotice(bool success, const QString &title, const QString &message);
	void restoreParticipantPresentations();
	void applyParticipantPresentation(const OpenMeeting::ParticipantPresentation &presentation);
	bool attachRemoteVideo(const OpenMeeting::ParticipantPresentation &presentation,
		const OpenMeeting::RemoteVideoTrackPresentation &track, bool reconcile = true, bool relayout = true);
	void removeRemoteVideo(const QString &trackSid, bool reconcile = true);
	VideoTileWidget *remoteVideoTile(const QString &trackSid) const;
	bool canRenderRemoteVideo(const QString &trackSid) const;
	livekit::TrackPublication::SubscriptionError remoteVideoSubscriptionError(
		const livekit::TrackKey &key) const;
	void refreshRemoteVideoPresentations();
	void applyScreenShareSnapshot(livekit::ScreenShareSnapshot snapshot);
    void updateRemoteControlStatus(const QString& status);
    void syncScreenShareControls();
    void syncMainWindowCaptureExclusion();
    void setupSharePresentationController();
    void syncShareToolbarMediaState();
    QWidget *shareOverlayDialogParent() const;
    void dockSidebarFromFloatingPanel(int sidebarId);
    void showScreenSharePicker(bool switchExistingSource);
    void openScreenShareQualityDialog();
	void handleScreenShareSources(const std::vector<livekit::DesktopSource> &sources);
    void openScreenShareAudioPicker(uint64_t run, uint64_t audioEpoch);
    void showScreenShareAudioMenu(const QPoint &globalPos, QWidget *anchor = nullptr);
	void applyRemoteParticipantJoined(const QString &identity, const QString &name,
		const OpenMeeting::ParticipantPresentation *presentation, bool relayout = true);
	void setupCameraCompletionOwner(OpenMeeting::SessionManager &sessionManager);
	void renewCameraCompletionOwner();
	void adoptPreparedCamera(std::shared_ptr<livekit::CameraSourceManager> camera, const QString &path);
	void cancelCameraDiscovery();
	void applyParticipantNameDisplayPreferences(const OpenMeeting::MediaPreferences &preferences);
	void setupAudioPreferencesBinding(OpenMeeting::SessionManager &sessionManager);
#ifdef Q_OS_WIN
	void observeWindowsSpeakerEndpoint(const QString &preferredDeviceId);
#endif
	void applyAudioProcessingPreferences(const OpenMeeting::MediaPreferences &preferences);
#ifdef Q_OS_LINUX
	void requestSpeakerDevice(const QString &deviceId, bool fallbackToDefault = false,
		std::function<void(bool)> completed = {});
#else
	bool selectSpeakerDevice(const QString &deviceId);
#endif
	void requestMicrophoneSwitch(const QString &deviceId);
	void queueMicrophoneMute(bool muted, bool commitRequestedState = false);
	void applyMicrophoneAvailability(bool available);
	void bindMicrophoneCaptureState();
	void setSpeakerOutputMuted(bool muted);
	void applyEffectiveSpeakerMute();
	void bindCameraDeviceChanges();
	void requestCameraSwitch(const QString &devicePath,
		std::optional<livekit::CameraCaptureConfig> settingsConfig = std::nullopt);
	void handleCameraSwitchResult(
		const CameraSwitchCompletionOwner::Ticket &ticket,
		const QString &devicePath,
		bool success,
		const std::string &error);
	void invalidateCameraCompletion();
	CameraDeviceDiscovery &effectiveCameraDiscovery() const;
	void beginMediaIntentSession();
	void applyCameraDevicesHotplugSnapshot(
		std::uint64_t generation,
		const CameraDeviceDiscovery::Devices &devices);
	void retireCameraCaptureAsync();
	void recoverCameraAfterInterruptOrHotplug(const QString &targetDevicePath);
	struct ScopedSystemMediaIntentApply {
		QPointer<MeetingRoomWindow> owner;
		bool previous = false;
		explicit ScopedSystemMediaIntentApply(MeetingRoomWindow *w)
			: owner(w), previous(w ? w->_applyingSystemMediaIntent : false) {
			if (owner) owner->_applyingSystemMediaIntent = true;
		}
		~ScopedSystemMediaIntentApply() {
			if (owner) owner->_applyingSystemMediaIntent = previous;
		}
	};
	void setupDesktopShellHooks(bool startOsLockMonitor);
	[[nodiscard]] bool isStayInMeetingWhenLockedEnabled() const;
	[[nodiscard]] bool isPushToTalkEnabled() const;
	void beginPushToTalk();
	void endPushToTalk();
	void applyPushToTalkMuted(bool muted);
	void dispatchIncomingChatNotification(
		const QString &senderName,
		const QString &text,
		bool isPrivate);
	struct DeviceSwitchTelemetry {
		std::weak_ptr<livekit::telemetry::SessionTelemetry> telemetry;
		std::string operationId;
		livekit::telemetry::OperationKind kind =
			livekit::telemetry::OperationKind::Unknown;
		std::uint64_t serial = 0;
	};
	std::uint64_t beginDeviceSwitchTelemetry(
		DeviceSwitchTelemetry &operation,
		livekit::telemetry::OperationKind kind);
	void finishDeviceSwitchTelemetry(
		DeviceSwitchTelemetry &operation,
		std::uint64_t serial,
		livekit::telemetry::OperationOutcome outcome);
	void cancelDeviceSwitchTelemetry();
	struct MediaPreparation;
	void beginMediaPreparation(bool microphone, bool camera);
	void updatePendingMicrophone(bool muted);
	void updatePendingCamera(bool enabled);
	void failMediaPreparation();
	void requestLocalMicrophone(bool muted);
	void requestLocalCamera(bool enabled);
	void bindLocalCameraControls();
	std::optional<bool> pendingCameraControl() const;
	bool cameraControlActive() const;
	void finishMediaPreparation();
	void cancelMediaPreparation();
	void updateMediaPreparationFeedback();
	void setMediaPreparationError(const QString &error);
	std::shared_ptr<MediaPreparation> _mediaPreparation;
	std::shared_ptr<OpenMeeting::QtCallbackGate<MeetingRoomWindow>> _preparationCallbacks;
	std::function<void()> _pendingAdmission;
	std::function<std::shared_ptr<livekit::CameraSourceManager>(bool, bool)> _mediaPreparationOverride;
	bool _mediaPreparationStarted = false;
	bool _preparingMedia = false;
	// Pending intent survives availability signals; _config remains effective state.
	std::optional<bool> _pendingAudioMuted;
	std::optional<bool> _pendingVideoEnabled;
	// Bound to this capture only. The coordinator owns the pending request.
	std::optional<uint64_t> _cameraPublicationRevision;
	QString _mediaPreparationError;
	QTimer *_mediaPreparationErrorTimer = nullptr;
	bool _audioPreferencesBound = false;
	void retireLocalCapture();
	void bindLocalMediaSources();
	void attachCoordinatorSession();
	void stopLiveKitSession(bool requestLeave = true);
	std::function<void()> makeVideoRenderReadyNotifier();
	void scheduleRemoteRenderPull();

	std::shared_ptr<OpenMeeting::MeetingCoordinator> _coordinator;

	Config _config;
	int _elapsedSeconds = 0;
	QTimer *_meetingTimer = nullptr;
	QTimer *_remoteRenderTimer = nullptr;
	QTimer *_remoteRenderCoalesceTimer = nullptr;
	std::shared_ptr<OpenMeeting::QtCallbackGate<MeetingRoomWindow>> _videoRenderUiGate;
	std::shared_ptr<std::atomic<bool>> _remoteRenderPullQueued =
		std::make_shared<std::atomic<bool>>(false);
	std::chrono::steady_clock::time_point _lastRemoteRenderPullSteady{};
	std::unique_ptr<livekit::render::VideoRenderSession> _remoteRenderSession;
	std::atomic<bool> _usingGpuBackend{false};
	bool _gpuBackendActivationAttempted = false;
	livekit::render::RenderDiagnostics _renderDiagnostics;
	qint64 _lastRenderTelemetrySampleMs = 0;
	bool _closeRequested = false;
	bool _presentationRetired = false;
	bool _closingForSessionInvalidation = false;
	bool _deferredSelfDeletePending = false;
	bool hasActiveOwnedModalOrPopup() const;
	void dismissOwnedPopupsAndModals();
	void scheduleDeferredSelfDelete(int delayMs = 0);
	bool _standaloneDepartureNoticeShown = false;
	QPointer<QMessageBox> _departureNotice;
	QString _pendingDepartureTitle;
	QString _pendingDepartureMessage;
	VideoViewMode _viewMode = VideoViewMode::Grid;
	livekit::VideoDemandPlan _acceptedVideoPlan;
	std::optional<livekit::ViewportIntent> _lastViewportIntent;
	uint64_t _viewportRevision = 0;
	uint32_t _videoPage = 0;
	uint32_t _videoPageSize = 9;
	livekit::SpeakerLayout _speakerLayout = livekit::SpeakerLayout::Right;
	bool _speakingOnly = false;
	bool _persistVideoLayoutPreferences = false;
	bool _logicalWindowVisible = true;
	bool _peekVideoPagerOnNextPlan = false;
	QTimer *_viewportIntentTimer = nullptr;
	MeetingVideoPager *_videoPagingControls = nullptr;
	MeetingLayoutPopup *_layoutPopup = nullptr;

	// Participation state
	int _participantCount = 1;
	QString _pinnedRenderKey;
	std::optional<livekit::TrackKey> _pinnedTrackKey;
	std::optional<livekit::LocalVideoTarget> _pinnedLocalTarget;

	// UI components
	QPointer<QDialog> _telemetryDialog;
	RoomTopBarWidget *_topBar = nullptr;
	QWidget *_stageContainer = nullptr;
	livekit::render::VideoCanvas *_videoCanvas = nullptr;
	class VideoCanvasBinding;
	std::unique_ptr<VideoCanvasBinding> _videoCanvasBinding;
	VideoTileWidget *_localTile = nullptr;
	std::map<QString, std::unique_ptr<VideoTileWidget>> _remoteTiles;
	std::vector<std::unique_ptr<VideoTileWidget>> _remoteTilePool;
	std::map<QString, QString> _remoteParticipantNames;
	struct RemoteVideoBinding {
		QString identity;
		bool screen = false;
		std::weak_ptr<livekit::Track> track;
		livekit::TrackKey key;
		livekit::TrackTicket ticket;
		livekit::MediaBindingKey mediaBindingKey;
		livekit::MediaBindingTicket mediaBindingTicket;
		bool muted = false;
		bool paused = false;
	};
	std::map<QString, RemoteVideoBinding> _remoteVideoBindings;
	std::map<QString, livekit::MediaBindingKey> _activeRemoteRenderLeases;
	uint64_t _lastSyncedVideoTracksRevision = ~uint64_t{0};
	std::map<QString, std::unique_ptr<VideoTileWidget>> _remoteScreenTiles;
	std::unique_ptr<VideoTileWidget> _localScreenTile;
	std::shared_ptr<livekit::render::VideoRenderRouter> _localScreenPreview;
	MeetingEncryptionPanel *_encryptionPanel = nullptr;
	QWidget *_encryptionPanelShadow = nullptr;
	QLabel *_screenShareBanner = nullptr;
    QString _screenShareText;
    QString _screenShareDetails;
    QString _screenShareAudioStatus;
    bool _screenShareAudioControlNeeded = false;
    bool _screenShareActive = false;
    bool _screenShareBannerNeeded = false;
    QString _remoteControlStatus;
    QPushButton *_remoteControlStopButton = nullptr;
	QPushButton *_screenPauseButton = nullptr;
	QPushButton *_annotationButton = nullptr;
	QPushButton *_screenQualityButton = nullptr;
    QPushButton *_screenAudioButton = nullptr;
    livekit::ScreenShareAudioError _lastScreenAudioError = livekit::ScreenShareAudioError::None;
	std::unique_ptr<AnnotationOverlayWindow> _annotationOverlay;
	std::optional<livekit::ScreenBinding> _annotationBinding;
	struct InvalidAnnotationScope {
		std::string shareSessionId;
		std::uint64_t sourceEpoch;
	};
	std::optional<InvalidAnnotationScope> _invalidAnnotationScope;
	std::unique_ptr<ScreenSharePresentationController> _sharePresentationController;
	bool _sharePresentationEnabled = true;
	uint64_t _pendingSwitchRun = 0;
	QPointer<QDialog> _screenSharePickerDialog;
	QPointer<QDialog> _screenShareAudioPickerDialog;
	QPointer<QDialog> _screenShareQualityDialog;
	bool _annotationOffscreenForDiagnostics = false;
	bool _defaultScreenSharePending = false;
	bool _defaultScreenShareAudioPending = false;
	QLabel *_inviteHintBanner = nullptr;
	QLabel *_recoveryBanner = nullptr;
	QTimer *_recoveryBannerFadeTimer = nullptr;
	QVariantAnimation *_recoveryBannerAnim = nullptr;
	bool _recoveryBannerHiding = false;
	void ensureRecoveryBannerAnim();
	QVariantAnimation *_sidebarSlideAnim = nullptr;
	QPointer<QWidget> _slidingSidebar;
	int _slidingSidebarTargetX = 0;
	int _slidingSidebarY = 0;
	bool _animateNextSidebarOpen = false;
	QLabel *_localRecordingBanner = nullptr;
	QTimer *_localRecordingToastTimer = nullptr;
	QString _localRecordingBannerVariant;
	bool _localRecordingToastActive = false;
	std::shared_ptr<cohavora::media::LocalMeetingRecorder> _localRecorder;
	std::shared_ptr<OpenMeeting::QtCallbackGate<MeetingRoomWindow>> _localRecorderUiGate;
	std::shared_ptr<std::atomic<bool>> _localRecorderMicMuted = std::make_shared<std::atomic<bool>>(false);
	std::shared_ptr<livekit::AudioSource::Subscription> _localRecorderMicSub;
	OpenMeeting::MeetingCoordinator::RemoteAudioObserverId _localRecorderRemoteObserverId = 0;
	QTimer *_osNetworkHintTimer = nullptr;
	std::unique_ptr<QObject> _osNetworkMonitor;
	cohavora::network::PathHint _osNetworkHint = cohavora::network::PathHint::None;
	bool _showingOsNetworkHint = false;
	QLabel *_missedCallBanner = nullptr;
	QTimer *_missedCallBannerTimer = nullptr;
	QLabel *_liveCaptionBanner = nullptr;
	QTimer *_liveCaptionFadeTimer = nullptr;
	QString _liveCaptionFullText;
	bool _wasReconnecting = false;
	RoomBottomBarWidget *_bottomBar = nullptr;
	QPointer<SipDtmfKeypadDialog> _dtmfDialog;
	WhiteboardPanel *_whiteboardPanel = nullptr;
	bool _whiteboardVisible = false;
	OpenMeeting::ParticipantsSidebarWidget *_participantsSidebar = nullptr;
	OpenMeeting::MeetingChatSidebarWidget *_chatSidebar = nullptr;
	OpenMeeting::MeetingTranscriptSidebarWidget *_transcriptSidebar = nullptr;
	std::shared_ptr<OpenMeeting::AgentCoordinator> _agentCoordinator;
	OpenMeeting::CopilotSidebarWidget *_copilotSidebar = nullptr;
	OpenMeeting::MeetingTranslatorService *_meetingTranslator = nullptr;
	OpenMeeting::MeetingMinutesService *_minutesService = nullptr;
	OpenMeeting::RoomAgentPublisher *_roomAgentPublisher = nullptr;
	bool _hasRemoteRoomAgent = false;
	QString _remoteRoomAgentName;
	QString _remoteRoomAgentState;
	int _remoteRoomAgentCount = 0;
	bool _autoTranslationEvaluated = false;
	bool _e2eeAgentBroadcastAuthorized = false;
	QString _liveCaptionSecondaryText;
	ActiveSidebar _activeSidebar = ActiveSidebar::None;
	bool _copilotExpanded = false;
	QPointer<DanmakuOverlayWidget> _danmakuOverlay;
	DanmakuComposerBar *_danmakuComposer = nullptr;
	MeetingPollPanelWidget *_pollPanel = nullptr;
	QPointer<QDialog> _pollStandaloneWindow;
	bool _pollDetached = false;
	PollResultBannerWidget *_pollResultBanner = nullptr;
	QPointer<VideoEffectsDialog> _effectsDialog;
	bool _danmakuComposerVisible = false;

	void updateChatUnread(bool messageReceived = false);
	void switchSidebar(ActiveSidebar target);
	QString effectiveMeetingId() const;
	QString chatAccountScopeKey() const;
	void loadPersistedMeetingChat();
	void scheduleChatSave();
	void flushPersistedMeetingChat();
	void loadPersistedMeetingTranscript();
	void scheduleTranscriptSave();
	void flushPersistedMeetingTranscript(bool refreshMinutes = false);
	QStringList collectTranscriptParticipantNames() const;
	bool markChatEnvelopeHandled(const QString &senderIdentity, int64_t seq, const QString &text);
	QPointer<MeetingUI::Window::AppSurfaceHost> _topBarSurfaceHost;
	QPointer<MeetingUI::Window::AppSurfaceHost> _bottomBarSurfaceHost;
	QPointer<MeetingUI::Window::AppSurfaceHost> _participantsSurfaceHost;
	QPointer<MeetingUI::Window::AppSurfaceHost> _chatSurfaceHost;
	QPointer<MeetingUI::Window::AppSurfaceHost> _transcriptSurfaceHost;
	QPointer<MeetingUI::Window::AppSurfaceHost> _copilotSurfaceHost;
	QPointer<MeetingUI::Window::AppSurfaceHost> _pollSurfaceHost;
	bool _perimeterMediaLoadFrozen = false;
	bool _registeredHighLoadMeeting = false;
	int _reportedEffectMediaStreams = 0;
	QRect _topBandRect;
	QRect computeTopBandRect() const;
	void syncPerimeterSurfaceHosts();
	void syncPerimeterSurfaceOrigins();
	void syncPerimeterMediaLoadFreeze();
	void retirePerimeterSurfaceHosts();
	QTimer *_chatSaveTimer = nullptr;
	QTimer *_transcriptSaveTimer = nullptr;
	bool _persistChatHistory = false;
	bool _chatPersistenceLoaded = false;
	bool _transcriptPersistenceLoaded = false;
	bool _minutesSavePending = false;
	int _lastMinutesTranscriptCount = 0;
	QStringList _recentChatEnvelopeKeys;
	void openCopilotSettingsDialog();
	void showSipDtmfKeypad();
	void setupMeetingTranslationServices();
	void refreshTopBarAgentStatus();
	void showAgentControlMenu(const QPoint &globalPos);
	void maybeAutoStartMeetingTranslation();
	bool startLocalMeetingTranslation(bool interactive, std::function<void()> onStarted = {});
	void stopLocalMeetingTranslation();
	void enableRoomAgentRoleInteractive(bool forceTakeover = false);
	void disableRoomAgentRole();
	bool isCurrentUserMeetingHost() const;
	void updateRecoveryStateUi(OpenMeeting::MeetingState state, const QString &detail = QString());
	void renderOsNetworkHint();
	void startLocalMeetingRecording();
	void pauseLocalMeetingRecording();
	void resumeLocalMeetingRecording();
	void stopLocalMeetingRecording(bool showSavedToast);
	void handleLocalRecordingStopped(const cohavora::media::LocalRecordingSnapshot &snapshot, bool showSavedToast);
	void bindLocalRecorderAudioSources();
	void bindLocalRecorderMicSubscription();
	void unbindLocalRecorderAudioSources();
	void handleLocalRecordingStateChanged(const cohavora::media::LocalRecordingSnapshot &snapshot);
	void showLocalRecordingBanner(const QString &text, const char *styleVariant, int autoHideMs = 0);
	void hideLocalRecordingBanner();
	void syncLocalRecordingUi();
	std::filesystem::path buildDefaultLocalRecordingPath() const;

	// Local camera capture
	std::shared_ptr<livekit::CameraSourceManager> _cameraManager;
	std::optional<livekit::CameraCaptureConfig> _settingsCameraSwitch;
	// An automatic preference (0x0) is valid only while its concrete
	// capture mode still matches the manager's active configuration.
	struct CameraSettingsCommit {
		livekit::CameraCaptureConfig preference;
		livekit::CameraCaptureConfig active;
	};
	std::optional<CameraSettingsCommit> _committedCameraSettings;
	struct DeferredCameraSelection {
		uint64_t session;
		uint64_t revision;
		livekit::CameraCaptureConfig preference;
	};
	std::optional<DeferredCameraSelection> _deferredCameraSelection;
	CameraDeviceDiscovery::Request _settingsCameraDiscovery;
	CameraSwitchCompletionOwner::Ticket _pendingCameraSwitch;
	std::unique_ptr<CameraSwitchCompletionOwner> _cameraCompletionOwner;
	OpenMeeting::SessionManager *_cameraSessionManager = nullptr;
	std::unique_ptr<Platform::ScreenLockMonitor> _screenLockMonitor;
	std::unique_ptr<Platform::CameraDeviceMonitor> _cameraDeviceMonitor;
	std::unique_ptr<Platform::SystemPowerMonitor> _systemPowerMonitor;
	CameraDeviceDiscovery *_cameraDiscoveryOverride = nullptr;
	CameraDeviceDiscovery::Request _hotplugCameraDiscoveryToken;
	std::shared_ptr<OpenMeeting::QtCallbackGate<MeetingRoomWindow>> _hotplugCallbacks;
	cohavora::media::MeetingMediaIntentController _mediaIntent;
	std::uint64_t _mediaIntentGeneration = 0;
	QString _preferredRecoveryCameraPath;
	bool _applyingSystemMediaIntent = false;
	bool _mediaIntentShareActive = false;
	bool _appEventFilterInstalled = false;
	bool _pushToTalkActive = false;
	bool _pushToTalkDirectMute = false;
	std::optional<bool> _stayWhenLockedOverride;
	std::optional<bool> _pushToTalkOverride;
	int _screenLockExitCount = 0;
	int _powerSuspendCount = 0;
	int _powerResumeCount = 0;
	int _cameraHotplugRecoverCount = 0;
	CameraLogEffect _cameraLogEffect;
	CameraWarningEffect _cameraWarningEffect;
	InvitationNoticeEffect _invitationNoticeEffect;
	QString _currentCameraPath;
	DeviceSwitchTelemetry _cameraSwitchTelemetry;
	DeviceSwitchTelemetry _microphoneSwitchTelemetry;
	DeviceSwitchTelemetry _speakerSwitchTelemetry;
	std::uint64_t _pendingMicrophoneDeviceGeneration = 0;
	std::weak_ptr<livekit::Room> _speakerConfiguredRoom;
	bool _speakerStateInitialized = false;
	bool _speakerRequestedMuted = true;
#ifdef Q_OS_LINUX
	std::shared_ptr<std::atomic<std::uint64_t>> _microphoneMuteIntent =
		std::make_shared<std::atomic<std::uint64_t>>(0);
	std::shared_ptr<std::atomic<std::uint64_t>> _microphoneSwitchIntent =
		std::make_shared<std::atomic<std::uint64_t>>(0);
	std::shared_ptr<std::atomic<std::uint64_t>> _speakerDeviceIntent =
		std::make_shared<std::atomic<std::uint64_t>>(0);
	std::shared_ptr<std::atomic<std::uint64_t>> _speakerMuteIntent =
		std::make_shared<std::atomic<std::uint64_t>>(0);
	bool _speakerDevicePending = false;
	bool _microphoneMutePending = false;
	bool _microphoneSwitchPending = false;
	bool _microphoneStateCommit = false;
#endif
	bool _usingRealCamera = false;

	// Local microphone capture
	std::shared_ptr<livekit::MicrophoneCapture> _wasapiCap;
	std::shared_ptr<OpenMeeting::QtCallbackGate<MeetingRoomWindow>> _captureUiCallbacks;
#ifdef Q_OS_WIN
	std::shared_ptr<OpenMeeting::QtCallbackGate<MeetingRoomWindow>> _speakerEndpointCallbacks;
	std::shared_ptr<void> _speakerEndpointObserver;
#endif
	bool _microphoneAvailable = false;
	bool _speakerAvailable = false;

	// LiveKit async communication core
	std::shared_ptr<livekit::Room> _room;
	std::atomic<bool> _sessionRunning{false};

	std::shared_ptr<livekit::VideoSource> _localVideoSource;
	const void *_lastNotifiedCameraPreviewSourcePtr = nullptr;
	void notifyMeetingCameraPreviewSourceChanged();
	std::shared_ptr<livekit::AudioSource> _localAudioSource;

	// Per-remote-participant volume and mute management
	std::unordered_map<QString, float> _remoteVolumes;
	std::unordered_set<QString> _locallyMutedUsers;

#if defined(Q_OS_WIN)
	HWND _handle = nullptr;
#endif
};

} // namespace MeetingUI
