// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "src/telemetry/ui_timing_measurement.h"

#include "base/basic_types.h"
#include "ui/widgets/rp_window.h"
#include "src/ui/main_shell_window.h"
#include "src/ui/action_card_widget.h"
#include "src/ui/schedule_widget.h"
#include "src/ui/meeting_entry_guard.h"
#include "src/agent/agent_coordinator.h"
#include "src/ui/copilot_sidebar_widget.h"
#include "src/net/meeting_types.h"
#include "src/e2ee/meeting_encryption.h"
#include <QtCore/QPointer>
#include <QtGui/QIcon>
#include <QtGui/QKeyEvent>
#include <QtWidgets/QBoxLayout>
#include "src/ui/window/app_dialog.h"
#include <QtWidgets/QFrame>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QLabel>

#include <memory>
#include <optional>
#include <utility>

namespace OpenMeeting {
enum class SessionInvalidationReason;
class CallInviteController;
struct CallJoinHandoff;
class ContactCatalogController;
class MeetingCatalogController;
class MeetingCoordinator;
class PresenceWatchController;
class SessionManager;
class UserEventStreamClient;
}

namespace Cohavora::Update {
class UpdateService;
}

namespace MeetingApp {
class AutomationHostBridge;
}

class QTimer;
class QMessageBox;
class QVariantAnimation;

namespace MeetingUI {

namespace Window {
class AppSurfaceHost;
}

class ContactsPageWidget;
class IncomingCallWindow;
class LoginDialog;
class TranslationPackDownloader;
class MeetingRoomWindow;
class OutgoingCallOverlay;
class SettingsDialog;
class SystemTrayController;

class WindowControlsWidget : public Ui::RpWidget {
public:
	explicit WindowControlsWidget(QWidget *parent = nullptr);
	~WindowControlsWidget() override = default;

	void setMaximized(bool maximized);

	rpl::producer<> minimizeClicked() const { return _minClicks.events(); }
	rpl::producer<> maximizeClicked() const { return _maxClicks.events(); }
	rpl::producer<> closeClicked() const { return _closeClicks.events(); }

protected:
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;

private:
	enum class HoverBtn { None, Min, Max, Close };
	HoverBtn _hoverBtn = HoverBtn::None;
	bool _maximized = false;
	QRect _minRect;
	QRect _maxRect;
	QRect _closeRect;

	rpl::event_stream<> _minClicks;
	rpl::event_stream<> _maxClicks;
	rpl::event_stream<> _closeClicks;
};

// Join meeting dialog
class JoinMeetingDialog : public MeetingUI::Window::AppDialog {
    friend class MeetingEntryEncryptionInspectionAccess;
	Q_OBJECT
public:
	explicit JoinMeetingDialog(
		QWidget *parent = nullptr,
		const QString &initialMeetingId = QString(),
		std::optional<OpenMeeting::MeetingSettings> meetingSettings = std::nullopt,
		OpenMeeting::SessionManager *session = nullptr);
	~JoinMeetingDialog() override;

	QString serverUrl() const;
	QString token() const;
	QString meetingId() const;
	QString password() const;
	QString displayName() const;
	bool isAudioMuted() const;
	bool isVideoMuted() const;
	bool isManualConnection() const { return _isManualConnection; }
	std::optional<livekit::MeetingEncryptionRequest> takeEncryptionRequest();
	void setMeetingPassword(const QString &password);

	std::shared_ptr<livekit::diagnostic::UiTimingMeasurement> takeJoinTiming() { return std::exchange(_joinTiming, {}); }
	std::shared_ptr<livekit::diagnostic::UiTimingMeasurement> takePageTiming() { return std::exchange(_pageTiming, {}); }
	void accept() override;
	void reject() override;

protected:
	void showEvent(QShowEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void closeEvent(QCloseEvent *e) override;

private slots:
	void onJoinClicked();
	void toggleManualServer();

private:
	std::shared_ptr<livekit::diagnostic::UiTimingMeasurement> _joinTiming;
	std::shared_ptr<livekit::diagnostic::UiTimingMeasurement> _pageTiming;
	void scheduleFormFit();
	void fitFormToScreen();
	void setLoading(bool loading, const QString &statusText = QString());
	void showError(const QString &msg);
	void persistMediaPreferences();
	void updateEncryptionDefaults();
	bool prepareEncryptionRequest();
	void clearEncryptionEditor();
	void revokeEncryptionRequest();

	QPushButton *_closeBtn = nullptr;
	QLineEdit *_meetingIdInput = nullptr;
	QLineEdit *_passwordInput = nullptr;
	QLineEdit *_displayNameInput = nullptr;
	QCheckBox *_audioMuteBox = nullptr;
	QCheckBox *_videoMuteBox = nullptr;
	QPushButton *_joinBtn = nullptr;
	QPushButton *_cancelBtn = nullptr;
	QLabel *_statusLabel = nullptr;
	QLabel *_meetingPolicyLabel = nullptr;

	QPushButton *_manualToggleBtn = nullptr;
	QWidget *_manualWidget = nullptr;
	QLineEdit *_serverUrlInput = nullptr;
	QLineEdit *_tokenInput = nullptr;
	QPushButton *_encryptionToggleBtn = nullptr;
	QWidget *_encryptionWidget = nullptr;
	QCheckBox *_encryptionRequired = nullptr;
	QLineEdit *_encryptionKeyInput = nullptr;
	QLabel *_encryptionError = nullptr;
	bool _globalEncryption = false;
	std::optional<livekit::MeetingEncryptionRequest> _encryptionRequest;

	QString _resolvedServerUrl;
	QString _resolvedToken;
	QString _cleanMeetingId;

	bool _isLoading = false;
	bool _isCancelled = false;
	bool _isManualConnection = false;
	bool _formFitPending = false;
	bool _initialFitDone = false;
	std::optional<OpenMeeting::MeetingSettings> _meetingSettings;
	OpenMeeting::SessionManager *_session = nullptr;

	QPoint _dragPosition;
	bool _isDragging = false;
};

class MeetingMainWindow : public Ui::RpWidget, public MainShellWindowInterface {
    friend class MeetingEntryEncryptionInspectionAccess;
    friend class MeetingApp::AutomationHostBridge;
public:
	explicit MeetingMainWindow(QWidget *parent = nullptr);
	~MeetingMainWindow() override;
	void openCopilotSettings(QWidget *dialogParent = nullptr);
	void openSettingsAtPage(int pageIndex, QWidget *dialogParent = nullptr, int copilotSubTab = -1);
	void setQuitRequestedHandler(std::function<void()> handler) override;
	void setRestartRequestedHandler(std::function<void()> handler) override;
	void setSkipSpontaneousCloseConfirmation(bool skip) override;
	void setSessionEndPending(bool pending) override;
	void enableInstallerQuitBypass();
	void prepareForQuit() override;
	void restoreFromTray() override;
	[[nodiscard]] bool isMinimizedToTray() const override { return _minimizedToTray; }
	[[nodiscard]] QWidget *asWidget() noexcept override { return this; }
	[[nodiscard]] SystemTrayController *systemTrayController() const { return _trayController; }

protected:
	void resizeEvent(QResizeEvent *e) override;
	void paintEvent(QPaintEvent *e) override;
	void showEvent(QShowEvent *e) override;
	void closeEvent(QCloseEvent *e) override;
	void changeEvent(QEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;
	bool eventFilter(QObject *watched, QEvent *event) override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;
#else
	bool nativeEvent(const QByteArray &eventType, void *message, long *result) override;
#endif

private:
	void setupNativeWindow();
	void initLayout();
	void refreshThemeVisuals();
	void syncHeaderDate();
	void syncAccountBadge();
	void syncSettingsRestartIndicator();
	void requestWorkspaceModeRestart();
	void syncGuestWorkspaceMode();
	void syncJoinPresets();
	void showAccountMenu();
	void triggerInlineJoin();
	bool isTitleBarDragPosition(const QPoint &pos) const;
	void onCardClicked(ActionCardType type);
	void openQuickMeeting(std::unique_ptr<QObject> reservation, bool startScreenShare);
	void onSessionInvalidated(OpenMeeting::SessionInvalidationReason reason);
	void handleUserLogout();
	void showLoginDialog();
	void closeMeetingWindows();
	void closeSettingsDialog();
	void bindSettingsDialogToRoom(SettingsDialog *dialog, MeetingRoomWindow *room);
	void prepareSettingsForMeetingRoom(MeetingRoomWindow *room);
	void requestUserClose();
	void confirmMainWindowClose();
	void hideLogConsole();
	void showBookingDialog(const QStringList &preselectedInvitees = {});
	void showMeetingListDialog();
	void showMeetingDetail(const QString &meetingId);
	void joinMeetingFromCatalogDetail(const OpenMeeting::MeetingCatalogDetail &detail, quint64 authGeneration);
	void switchMainTab(bool showContacts);
	void updateContactsNavBadge();
	void setupContactsAndCallRuntime();
	void startEventStreamForSession();
	void joinCallMeeting(OpenMeeting::CallJoinHandoff &&handoff);
	void beginMeetingEntry(
		const QString &meetingId = QString(),
		std::optional<OpenMeeting::MeetingSettings> meetingSettings = std::nullopt,
		bool requireFreshDetail = false,
		bool shareScreenAfterJoin = false);
	void openJoinMeetingDialog(
		std::unique_ptr<QObject> reservation,
		const QString &meetingId,
		std::optional<OpenMeeting::MeetingSettings> meetingSettings,
		bool shareScreenAfterJoin,
		const QString &initialPassword = QString());
	void handlePendingMeetingEntryDetail();
	void clearPendingMeetingEntry();
	QJsonObject startLobbyJoinMeeting(
		const QString &meetingId,
		const QString &password,
		const QString &displayName,
		std::optional<livekit::MeetingEncryptionRequest> encryptionOverride = std::nullopt);
	QJsonObject startLobbyQuickMeeting(
		const QString &title,
		int durationMinutes,
		std::optional<livekit::MeetingEncryptionRequest> encryptionOverride = std::nullopt);
	void syncSchedule();
	void bindMeetingCatalog(OpenMeeting::MeetingCoordinator *coordinator);
	void initSystemTray();
	ContactsPageWidget *ensureContactsPage();
	OpenMeeting::CopilotSidebarWidget *ensureCopilotSidebar();
	QFrame *ensureActiveMeetingBanner();
	QFrame *ensureIncomingCallBanner();
	QFrame *ensureMultiDeviceBanner();
	void syncActiveMeetingBanner();
	void applyActiveMeetingBannerTheme();
	void syncMultiDeviceBanner();
	void applyMultiDeviceBannerTheme();
	void openActiveSessionsDialog();
	void syncIncomingCallBanner();
	void applyIncomingCallBannerTheme();
	void dismissIncomingCallUi();
	void layoutMainWorkspace();
	void animateCopilotWidthTo(int targetWidth);
	MeetingRoomWindow *findActiveMeetingRoomWindow() const;
	void toggleCopilotDrawer(std::optional<bool> visible = std::nullopt);
	int copilotDrawerWidth(int totalWidth) const;
	bool shouldUseCopilotOverlay(int totalWidth, int drawerWidth) const;
	void updatePresetStripLayout(int availableWidth);
	void showThemeImportToast(const QString &message, bool isError = false);
	void retranslateUi();

	static constexpr int kWindowCornerRadius = 12;
	static constexpr int kHeaderHeight = 48;
	static constexpr int kActiveMeetingBannerHeight = 36;
	static constexpr int kMultiDeviceBannerHeight = 32;
	static constexpr int kIncomingCallBannerHeight = 44;
	static constexpr int kMaxColumnWidth = 700;
	static constexpr int kMinDockedMainWidth = 680;

	QWidget *_headerBar = nullptr;
	QFrame *_incomingCallBanner = nullptr;
	QLabel *_incomingCallIconLabel = nullptr;
	QLabel *_incomingCallCallerLabel = nullptr;
	QLabel *_incomingCallSubtitleLabel = nullptr;
	QLabel *_incomingCallCountdownLabel = nullptr;
	QPushButton *_incomingCallDeclineBtn = nullptr;
	QPushButton *_incomingCallAcceptBtn = nullptr;
	quint64 _incomingCallBannerThemeRev = 0;
	QString _activeIncomingCallNotificationId;

	QFrame *_activeMeetingBanner = nullptr;
	QLabel *_activeMeetingIconLabel = nullptr;
	QLabel *_activeMeetingBannerLabel = nullptr;
	QPushButton *_activeMeetingReturnBtn = nullptr;
	quint64 _activeMeetingBannerThemeRev = 0;

	QFrame *_multiDeviceBanner = nullptr;
	QLabel *_multiDeviceIconLabel = nullptr;
	QLabel *_multiDeviceBannerLabel = nullptr;
	QPushButton *_multiDeviceManageBtn = nullptr;
	quint64 _multiDeviceBannerThemeRev = 0;

	QWidget *_brandBadge = nullptr;
	QLabel *_dateBadge = nullptr;
	QFrame *_mainNavCapsule = nullptr;
	QPushButton *_navMeetingsButton = nullptr;
	QPushButton *_navContactsButton = nullptr;
	QPushButton *_copilotButton = nullptr;
	QPushButton *_settingsButton = nullptr;
	QPushButton *_accountButton = nullptr;
	MeetingUI::Window::AppSurfaceHost *_homeBackdrop = nullptr;
	QPointer<QLabel> _themeToastLabel;
	QPointer<QTimer> _themeToastTimer;
	QWidget *_centerColumn = nullptr;
	ContactsPageWidget *_contactsPage = nullptr;
	bool _showingContactsTab = false;
	QPushButton *_quickMeetingButton = nullptr;
	QFrame *_joinInputBox = nullptr;
	QLineEdit *_meetingIdInput = nullptr;
	QPushButton *_joinMeetingButton = nullptr;
	QPushButton *_scheduleMeetingButton = nullptr;
	QPushButton *_shareScreenButton = nullptr;
	QPushButton *_allMeetingsButton = nullptr;
	ScheduleWidget *_scheduleWidget = nullptr;
	QFrame *_presetStrip = nullptr;
	QVBoxLayout *_presetOuterLayout = nullptr;
	QHBoxLayout *_presetTopRow = nullptr;
	QHBoxLayout *_presetBottomRow = nullptr;
	QLabel *_presetLabel = nullptr;
	QPushButton *_presetMicButton = nullptr;
	QPushButton *_presetCameraButton = nullptr;
	QPushButton *_presetE2eeButton = nullptr;
	QPushButton *_moreSettingsButton = nullptr;
	bool _presetCompactTwoRow = false;
	WindowControlsWidget *_windowControls = nullptr;
	std::shared_ptr<OpenMeeting::AgentCoordinator> _agentCoordinator;
	OpenMeeting::CopilotSidebarWidget *_copilotSidebar = nullptr;
	QVariantAnimation *_copilotWidthAnim = nullptr;
	int _animatedCopilotWidth = 0;
	int _copilotAnimSurfaceWidth = 0;
	bool _copilotVisible = false;
	bool _copilotExpanded = false;
	QWidget *_copilotOverlayScrim = nullptr;
	bool _copilotOverlayActive = false;
	OpenMeeting::MeetingCatalogController *_meetingCatalog = nullptr;
	OpenMeeting::UserEventStreamClient *_eventStream = nullptr;
	OpenMeeting::ContactCatalogController *_contactCatalog = nullptr;
	OpenMeeting::PresenceWatchController *_presenceWatch = nullptr;
	OpenMeeting::CallInviteController *_callInvite = nullptr;
	QPointer<IncomingCallWindow> _incomingCallWindow;
	QPointer<OutgoingCallOverlay> _outgoingCallOverlay;
	QPointer<OpenMeeting::MeetingCoordinator> _activeMeetingCoordinator;
	struct MeetingCatalogBinding {
		std::optional<OpenMeeting::MeetingRecord> active;
	};
	std::weak_ptr<MeetingCatalogBinding> _meetingCatalogBinding;
	SystemTrayController *_trayController = nullptr;
	std::function<void()> _quitRequestedHandler;
	std::function<void()> _restartRequestedHandler;
	bool _forceQuit = false;
	bool _sessionEndPending = false;
	bool _minimizedToTray = false;
	bool _trayMinimizedTipShown = false;
	Cohavora::Update::UpdateService *_updateService = nullptr;
	TranslationPackDownloader *_translationDownloader = nullptr;
	QPointer<LoginDialog> _reauthLoginDialog;
	QPointer<SettingsDialog> _settingsDialog;
	QPointer<MeetingRoomWindow> _settingsBoundRoom;
	QPointer<QMessageBox> _closeConfirmBox;
	QPointer<QMessageBox> _restartConfirmBox;
	bool _closeConfirmed = false;
	bool _skipSpontaneousCloseConfirmation = false;
	bool _sessionInvalidationDialogActive = false;
	struct AvatarCacheKey {
		QString displayName;
		bool loggedIn = false;
		int dprPercent = 0;
		int effectiveTheme = -1;

		bool operator==(const AvatarCacheKey &other) const {
			return loggedIn == other.loggedIn &&
				dprPercent == other.dprPercent &&
				effectiveTheme == other.effectiveTheme &&
				displayName == other.displayName;
		}
	};
	AvatarCacheKey _cachedAvatarKey;
	QIcon _cachedAvatarIcon;
	struct SettingsIconCacheKey {
		int dprPercent = 0;
		int effectiveTheme = -1;
		bool restartPending = false;

		bool operator==(const SettingsIconCacheKey &other) const {
			return dprPercent == other.dprPercent &&
				effectiveTheme == other.effectiveTheme &&
				restartPending == other.restartPending;
		}
	};
	SettingsIconCacheKey _cachedSettingsIconKey;
	QIcon _cachedSettingsIcon;
	MeetingEntryGuard _meetingEntryGuard;
	std::unique_ptr<QObject> _pendingMeetingReservation;
	QString _pendingMeetingId;
	bool _pendingShareScreen = false;
	quint64 _pendingMeetingEntryGeneration = 0;
	QPointer<QDialog> _pendingMeetingProgress;

#if defined(Q_OS_WIN)
	HWND _handle = nullptr;
#endif
};

} // namespace MeetingUI
