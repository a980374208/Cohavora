// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "base/basic_types.h"
#include "src/core/call_invite_controller.h"
#include "src/net/contact_types.h"
#include "src/ui/channel/channel_ui_palette.h"
#include "src/ui/main_shell_window.h"
#include "src/ui/meeting_entry_guard.h"
#include "ui/widgets/rp_window.h"

#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtGui/QIcon>
#include <QtWidgets/QFrame>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QDialog;
class QLabel;
class QMessageBox;
class QPushButton;
class QStackedWidget;
class QTimer;

namespace livekit {
struct DesktopSource;
} // namespace livekit

namespace OpenMeeting {
enum class SessionInvalidationReason;
class AgentCoordinator;
class ChannelChatController;
class ChannelVoiceSessionController;
class ContactCatalogController;
class CopilotSidebarWidget;
class DirectMessageController;
class GuildCatalogController;
class MeetingCoordinator;
class PresenceWatchController;
class UserEventStreamClient;
} // namespace OpenMeeting

namespace Cohavora::Update {
class UpdateService;
} // namespace Cohavora::Update

namespace MeetingUI {

namespace Window {
class AppSurfaceHost;
} // namespace Window

class ChannelGameOverlayWindow;
class ChannelVoiceConsoleWidget;
class FriendsSidebarPanel;
class FriendsWorkspaceWidget;
class GuildChannelSidebarPanel;
class GuildRailView;
class IncomingCallWindow;
class LoginDialog;
class MeetingRoomWindow;
class OutgoingCallOverlay;
class SettingsDialog;
class SystemTrayController;
class TextChannelWorkspaceWidget;
class TranslationPackDownloader;
class VoiceStageWorkspaceWidget;
class WindowControlsWidget;

// Frameless rounded top-level shell for Channel Mode (Oopz / KOOK style).
// Owns the 40px top header bar (pure drag zone without mode switch button, right Copilot/Inbox/Settings/WindowControls),
// 60px GuildRailView, 246px context sidebar + 3-tier persistent ChannelVoiceConsoleWidget,
// 3-view main workspace stack (Friends / Fig.1 Text Channel / Fig.2 Voice & Screen Share Stage),
// collapsible CopilotSidebarWidget, Ctrl+K QuickSwitcherDialog, and click-through ChannelGameOverlayWindow.
class ChannelMainWindow : public Ui::RpWidget, public MainShellWindowInterface {
    Q_OBJECT
public:
    static constexpr int kWindowCornerRadius = 12;
    static constexpr int kHeaderHeight = 40;
    static constexpr int kGuildRailWidth = 60;
    static constexpr int kChannelTreeWidth = 246;

    explicit ChannelMainWindow(QWidget *parent = nullptr);
    ~ChannelMainWindow() override;

    // MainShellWindowInterface
    void setQuitRequestedHandler(std::function<void()> handler) override;
    void setRestartRequestedHandler(std::function<void()> handler) override;
    void setSkipSpontaneousCloseConfirmation(bool skip) override;
    void setSessionEndPending(bool pending) override;
    void prepareForQuit() override;
    [[nodiscard]] bool isMinimizedToTray() const override { return _minimizedToTray; }
    void restoreFromTray() override;
    [[nodiscard]] QWidget *asWidget() noexcept override { return this; }

    // Runtime controller accessors
    [[nodiscard]] OpenMeeting::UserEventStreamClient *eventStream() const noexcept { return _eventStream; }
    [[nodiscard]] OpenMeeting::ContactCatalogController *contactCatalog() const noexcept { return _contactCatalog; }
    [[nodiscard]] OpenMeeting::PresenceWatchController *presenceWatch() const noexcept { return _presenceWatch; }
    [[nodiscard]] OpenMeeting::CallInviteController *callInviteController() const noexcept { return _callInvite; }
    [[nodiscard]] OpenMeeting::GuildCatalogController *guildCatalog() const noexcept { return _guildCatalog; }
    [[nodiscard]] OpenMeeting::ChannelChatController *channelChat() const noexcept { return _channelChat; }
    [[nodiscard]] OpenMeeting::DirectMessageController *directMessages() const noexcept { return _directMessages; }
    [[nodiscard]] OpenMeeting::ChannelVoiceSessionController *voiceSession() const noexcept { return _voiceSession; }
    [[nodiscard]] SystemTrayController *systemTrayController() const noexcept { return _trayController; }

    // Structural pane host containers & MVD workspace views
    [[nodiscard]] QWidget *workspaceHost() const noexcept { return _workspaceHost; }
    [[nodiscard]] QWidget *guildRailHost() const noexcept { return _guildRailHost; }
    [[nodiscard]] QWidget *channelTreeHost() const noexcept { return _channelTreeHost; }
    [[nodiscard]] QWidget *stageContentHost() const noexcept { return _stageContentHost; }
    [[nodiscard]] GuildRailView *guildRailView() const noexcept { return _guildRailView; }
    [[nodiscard]] ChannelVoiceConsoleWidget *voiceConsole() const noexcept { return _voiceConsole; }
    [[nodiscard]] VoiceStageWorkspaceWidget *voiceStageWorkspace() const noexcept { return _voiceStageWorkspace; }

    void openSettingsAtPage(int pageIndex = 0, QWidget *dialogParent = nullptr, int subTabIndex = -1);
    void requestWorkspaceModeRestart();
    void onSessionInvalidated(OpenMeeting::SessionInvalidationReason reason);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;
#else
    bool nativeEvent(const QByteArray &eventType, void *message, long *result) override;
#endif
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void changeEvent(QEvent *e) override;
    void showEvent(QShowEvent *e) override;
    void hideEvent(QHideEvent *e) override;
    void closeEvent(QCloseEvent *e) override;

private:
    enum class PrimaryScope : int {
        Friends = 0,
        Guild = 1,
    };

    enum class GuildStageLayout : int {
        TextChannelFig1 = 0,
        VoiceStageFig2 = 1,
    };

    void setupNativeWindow();
    void setupRuntimeControllers();
    void bindActiveVoiceCoordinator(OpenMeeting::MeetingCoordinator *coord);
    void setupCallInviteArbitration();
    void joinDirectCallMeeting(OpenMeeting::CallJoinHandoff &&handoff);
    void launchDirectCallMeetingWindow(OpenMeeting::CallJoinHandoff &&handoff);
    void completePendingDirectCallIfReady();
    void clearPendingDirectCall();
    void startRealtimeSyncForSession();
    void stopRealtimeSync();
    void initLayout();
    void initShortcuts();
    void initSystemTray();
    void layoutWorkspace();
    bool isTitleBarDragPosition(const QPoint &pos) const;

    // Navigation & workspace switching
    void switchToFriendsScope();
    void selectGuild(const QString &guildId);
    void selectTextChannel(const QString &guildId, const QString &channelId);
    void joinAndOpenVoiceStage(const QString &guildId, const QString &voiceChannelId);
    void joinAndWatchMemberStream(const QString &guildId,
                                  const QString &voiceChannelId,
                                  const QString &memberUserId);
    void joinAndOpenVoiceStageInternal(const QString &guildId,
                                       const QString &voiceChannelId,
                                       const QString &watchMemberUserId);
    void joinVoiceChannelWithPasswordCheck(const QString &guildId,
                                           const QString &voiceChannelId,
                                           const QString &watchMemberUserId = {});
    void completePendingVoiceJoinIfReady();
    void clearPendingVoiceJoin();
    void openVoiceStageViewOnly(const QString &guildId, const QString &voiceChannelId);
    void locateMyActiveVoiceChannel();
    void syncActiveTextChannelViewedState();
    int execTrackedWorkspaceModal(QDialog *dialog);
    void dismissActiveWorkspaceModals();

    // Synchronization across MVD views
    void syncAllChannelViews();
    void syncRailAndInboxBadges();
    void syncFriendsSidebarCounts();
    void syncGuildSidebarAndWorkspaces();
    void syncSelfIdentityAndAvatar();
    void syncSettingsRestartIndicator();
    void syncVoiceTrayAndStatusSummary();
    void syncGameOverlayState();
    void refreshThemeVisuals();
    void retranslateUi();

    // Dialogs, Menus, Copilot & Overlay actions
    OpenMeeting::CopilotSidebarWidget *ensureCopilotSidebar();
    void toggleCopilotSidebar();
    void setGameOverlayEnabled(bool enabled);
    void retireGameOverlay();
    void openCreateGuildWizard();
    void openQuickSwitcher();
    void openInboxPopover();
    void openInviteDialog(const QString &guildId,
                          const QString &channelId = {},
                          const QString &channelName = {});
    void openGuildSettingsDialog(const QString &guildId, int initialTab = 0);
    void openCreateChannelDialog(const QString &guildId,
                                 const QString &channelKind,
                                 const QString &parentCategoryId);
    void openEditChannelDialog(const QString &guildId, const QString &channelId, int initialTab = 0);
    void openEditGuildNicknameDialog(const QString &guildId);
    void handleScreenShareButtonAction(bool forceOpenPicker = false);
    void handleScreenShareSourcesReady(const std::vector<livekit::DesktopSource> &sources);
    void openTelemetryMonitorDialog();

    void popupServerHeaderMenu(const QString &guildId, const QPoint &globalPos);
    void popupServerRailMenu(const QString &guildId, const QPoint &globalPos);
    void popupServerContextMenu(const QString &guildId, const QPoint &globalPos);
    void popupCategoryContextMenu(const QString &guildId,
                                  const QString &categoryId,
                                  bool isBuiltin,
                                  bool isExpanded,
                                  const QPoint &globalPos);
    void popupChannelContextMenu(const QString &guildId,
                                 const QString &channelId,
                                 bool isVoice,
                                 const QPoint &globalPos);
    void popupMemberContextMenu(const QString &guildId,
                                const QString &userId,
                                const QString &displayName,
                                const QString &voiceChannelId,
                                const QPoint &globalPos);
    void showSelfAccountMenu(const QPoint &globalAnchor);

    void openActiveSessionsDialog();
    void closeSettingsDialog();
    void enableInstallerQuitBypass();
    void requestUserClose();
    void confirmMainWindowClose();
    void handleUserLogout();
    void showLoginDialog();
    void hideLogConsole();
    void dismissIncomingCallUi();

    // 40px Header Bar
    QWidget *_headerBar = nullptr;
    QWidget *_brandMark = nullptr;
    QLabel *_brandTitleLabel = nullptr;
    QPushButton *_copilotButton = nullptr;
    QPushButton *_inboxButton = nullptr;
    QPushButton *_settingsButton = nullptr;
    WindowControlsWidget *_windowControls = nullptr;

    // 3-Pane Shell + Collapsible Copilot
    Window::AppSurfaceHost *_backdrop = nullptr;
    QWidget *_workspaceHost = nullptr;
    QFrame *_guildRailHost = nullptr;
    QFrame *_channelTreeHost = nullptr;
    QFrame *_stageContentHost = nullptr;

    GuildRailView *_guildRailView = nullptr;

    QStackedWidget *_leftSidebarStack = nullptr;
    FriendsSidebarPanel *_friendsSidebar = nullptr;
    GuildChannelSidebarPanel *_guildSidebar = nullptr;
    ChannelVoiceConsoleWidget *_voiceConsole = nullptr;

    QStackedWidget *_rightWorkspaceStack = nullptr;
    FriendsWorkspaceWidget *_friendsWorkspace = nullptr;
    TextChannelWorkspaceWidget *_textWorkspace = nullptr;
    VoiceStageWorkspaceWidget *_voiceStageWorkspace = nullptr;

    std::shared_ptr<OpenMeeting::AgentCoordinator> _agentCoordinator;
    OpenMeeting::CopilotSidebarWidget *_copilotSidebar = nullptr;
    bool _copilotVisible = false;
    bool _copilotExpanded = false;

    // Runtime Controllers
    OpenMeeting::UserEventStreamClient *_eventStream = nullptr;
    OpenMeeting::ContactCatalogController *_contactCatalog = nullptr;
    OpenMeeting::PresenceWatchController *_presenceWatch = nullptr;
    OpenMeeting::CallInviteController *_callInvite = nullptr;
    OpenMeeting::GuildCatalogController *_guildCatalog = nullptr;
    OpenMeeting::ChannelChatController *_channelChat = nullptr;
    OpenMeeting::DirectMessageController *_directMessages = nullptr;
    OpenMeeting::ChannelVoiceSessionController *_voiceSession = nullptr;
    QPointer<OpenMeeting::MeetingCoordinator> _boundVoiceCoordinator;

    SystemTrayController *_trayController = nullptr;
    TranslationPackDownloader *_translationDownloader = nullptr;
    Cohavora::Update::UpdateService *_updateService = nullptr;

    // Navigation & Live Voice Presence State
    PrimaryScope _primaryScope = PrimaryScope::Friends;
    GuildStageLayout _guildStageLayout = GuildStageLayout::TextChannelFig1;
    QString _viewedVoiceGuildId;
    QString _viewedVoiceChannelId;
    QString _pendingVoiceJoinGuildId;
    QString _pendingVoiceJoinChannelId;
    QString _pendingVoiceJoinWatchUserId;
    quint64 _pendingVoiceJoinAuthGen = 0;
    bool _abortDirectCallHandoffForVoiceJoin = false;
    OpenMeeting::PresenceStatus _selfManualPresence = OpenMeeting::PresenceStatus::Online;
    QSet<QString> _speakingUserIds;
    QSet<QString> _locallyMutedUserIds;
    int _latestRttMs = 0;
    bool _screenSharePickerPending = false;

    // 1v1 Direct Call & Modal Guards
    MeetingEntryGuard _directCallEntryGuard;
    std::optional<OpenMeeting::CallJoinHandoff> _pendingDirectCallHandoff;
    quint64 _pendingDirectCallAuthGen = 0;
    QTimer *_pendingDirectCallWatchdog = nullptr;
    QPointer<MeetingRoomWindow> _activeDirectCallWindow;
    QPointer<ChannelGameOverlayWindow> _gameOverlayWindow;
    QPointer<IncomingCallWindow> _incomingCallWindow;
    QPointer<OutgoingCallOverlay> _outgoingCallOverlay;
    QString _activeIncomingCallNotificationId;
    QPointer<LoginDialog> _reauthLoginDialog;
    QPointer<SettingsDialog> _settingsDialog;
    QPointer<QDialog> _activeWorkspaceModal;
    std::vector<QPointer<QDialog>> _activeWorkspaceModals;
    QPointer<QMessageBox> _closeConfirmBox;
    QPointer<QMessageBox> _restartConfirmBox;

    std::function<void()> _quitRequestedHandler;
    std::function<void()> _restartRequestedHandler;
    bool _forceQuit = false;
    bool _closeConfirmed = false;
    bool _sessionEndPending = false;
    bool _minimizedToTray = false;
    bool _trayMinimizedTipShown = false;
    bool _skipSpontaneousCloseConfirmation = false;
    bool _sessionInvalidationDialogActive = false;

    struct SettingsIconCacheKey {
        int dprPercent = 0;
        int effectiveTheme = -1;
        bool restartPending = false;
        bool operator==(const SettingsIconCacheKey &) const = default;
    };
    SettingsIconCacheKey _cachedSettingsIconKey;
    QIcon _cachedSettingsIcon;

    struct InboxIconCacheKey {
        int dprPercent = 0;
        int effectiveTheme = -1;
        int badgeBucket = 0; // 0 = none, 1..99, 100 = 99+
        bool operator==(const InboxIconCacheKey &) const = default;
    };
    InboxIconCacheKey _cachedInboxIconKey;
    QIcon _cachedInboxIcon;

    ChannelUi::IconBank _icons;

#if defined(Q_OS_WIN)
    HWND _handle = nullptr;
#endif
};

} // namespace MeetingUI
