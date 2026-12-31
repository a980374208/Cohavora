// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/channel_main_window.h"

#include "src/agent/agent_coordinator.h"
#include "src/core/call_invite_controller.h"
#include "src/core/contact_catalog_controller.h"
#include "src/core/dm/direct_message_controller.h"
#include "src/core/guild/channel_chat_controller.h"
#include "src/core/guild/channel_voice_session_controller.h"
#include "src/core/guild/guild_catalog_controller.h"
#include "src/core/meeting_coordinator.h"
#include "src/core/presence_watch_controller.h"
#include "src/net/server_error_messages.h"
#include "src/net/session_manager.h"
#include "src/net/user_event_stream_client.h"
#include "src/platform/game_overlay_support.h"
#include "src/platform/uia_window_cleanup.h"
#include "src/telemetry/telemetry_report.h"
#include "src/ui/active_sessions_dialog.h"
#include "src/ui/app_branding.h"
#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"
#include "src/ui/app_translation.h"
#include "src/ui/call/incoming_call_window.h"
#include "src/ui/call/outgoing_call_overlay.h"
#include "src/ui/channel/channel_context_menus.h"
#include "src/ui/channel/channel_game_overlay_window.h"
#include "src/ui/channel/channel_message_view.h"
#include "src/ui/channel/channel_modals.h"
#include "src/ui/channel/channel_voice_console_widget.h"
#include "src/ui/channel/create_guild_wizard_dialog.h"
#include "src/ui/channel/friends_sidebar_panel.h"
#include "src/ui/channel/friends_workspace_widget.h"
#include "src/ui/channel/guild_channel_sidebar_panel.h"
#include "src/ui/channel/guild_rail_view.h"
#include "src/ui/channel/quick_switcher_dialog.h"
#include "src/ui/channel/text_channel_workspace_widget.h"
#include "src/ui/channel/voice_stage_workspace_widget.h"
#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/contacts/user_profile_dialog.h"
#include "src/ui/copilot_sidebar_widget.h"
#include "src/ui/frameless_dialog_frame.h"
#include "src/ui/login_dialog.h"
#include "src/ui/meeting_log_console.h"
#include "src/ui/meeting_main_window.h"
#include "src/ui/meeting_room_window.h"
#include "src/ui/settings_dialog.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"
#include "src/ui/system_tray_controller.h"
#include "src/ui/telemetry_dialogs.h"
#include "src/ui/translation_pack_downloader.h"
#include "src/ui/window/app_surface_host.h"
#include "src/update/update_service.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QOperatingSystemVersion>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtCore/qglobal.h>
#include <QtCore/qscopeguard.h>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QtGui/QAction>
#include <QtGui/QShortcut>
#else
#include <QtWidgets/QAction>
#include <QtWidgets/QShortcut>
#endif
#include <QtGui/QClipboard>
#include <QtGui/QCloseEvent>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QHideEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPixmap>
#include <QtGui/QResizeEvent>
#include <QtGui/QScreen>
#include <QtGui/QShowEvent>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QApplication>
#include <QtWidgets/QBoxLayout>
#include <QtWidgets/QFrame>
#include <QtWidgets/QInputDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStackedWidget>
#include <QtWidgets/QStyle>
#include <QtWidgets/QTextEdit>

#include <openssl/crypto.h>

#include <algorithm>

#if defined(Q_OS_WIN)
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#endif

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

class ChannelBrandMarkWidget final : public QWidget {
public:
    explicit ChannelBrandMarkWidget(QWidget *parent = nullptr)
        : QWidget(parent)
        , _brandIcon(QStringLiteral(":/meeting-ui/icons/cohavora.svg")) {
        setFixedSize(22, 22);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!_brandIcon.isNull()) {
            _brandIcon.paint(&p, QRect(1, 1, 20, 20));
            return;
        }
        QPainterPath badge;
        badge.addRoundedRect(QRectF(1.0, 1.0, 20.0, 20.0), 6.0, 6.0);
        p.fillPath(badge, Theme::color(Theme::ColorRole::Accent));
    }

private:
    QIcon _brandIcon;
};

// Top header bar sharing unified outer-frame chrome with the left Guild Rail:
// draws its bottom divider ONLY to the right of the Guild Rail right seam so
// the top header and left rail merge seamlessly into one L-shaped outer shell.
class ChannelHeaderBarWidget final : public QWidget {
public:
    explicit ChannelHeaderBarWidget(std::function<int()> railSeamXProvider, QWidget *parent = nullptr)
        : QWidget(parent)
        , _railSeamXProvider(std::move(railSeamXProvider)) {
        setAttribute(Qt::WA_StyledBackground, false);
        setAutoFillBackground(false);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        const auto pal = ChannelUi::resolvePalette();
        p.fillRect(rect(), pal.headerBg);
        const int seamX = std::clamp(
            _railSeamXProvider ? _railSeamXProvider() : ChannelMainWindow::kGuildRailWidth,
            0,
            width());
        if (seamX < width()) {
            p.setPen(pal.borderSubtle);
            p.drawLine(seamX, height() - 1, width() - 1, height() - 1);
        }
    }

private:
    std::function<int()> _railSeamXProvider;
};

QString resolveChannelUserAccountOrId(
        const OpenMeeting::SessionManager &session,
        const OpenMeeting::ContactCatalogController *catalog) {
    if (catalog && catalog->selfProfile().has_value()) {
        const QString selfAccount = catalog->selfProfile()->account.trimmed();
        if (!selfAccount.isEmpty()) {
            return selfAccount;
        }
    }
    const QString savedAccount = session.savedAccount().trimmed();
    if (!savedAccount.isEmpty()) {
        return savedAccount;
    }
    return session.userId();
}

QIcon buildChannelInboxButtonIcon(ChannelUi::IconBank &icons, int unreadCount, qreal dpr) {
    const auto pal = ChannelUi::resolvePalette();
    const int logical = 18;
    const qreal scale = std::max<qreal>(1.0, dpr);
    QPixmap pix(static_cast<int>(logical * scale), static_cast<int>(logical * scale));
    pix.setDevicePixelRatio(scale);
    pix.fill(Qt::transparent);

    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    const QPixmap &tray = icons.pixmap(
        ChannelUi::Glyph::InboxTray,
        16,
        unreadCount > 0 ? pal.textPrimary : pal.textSecondary,
        scale);
    p.drawPixmap(1, 1, tray);

    if (unreadCount > 0) {
        const QRectF dotRect(logical - 6.5, 0.5, 6.0, 6.0);
        p.setBrush(pal.danger);
        p.setPen(QPen(Theme::color(Theme::ColorRole::Surface), 1.2));
        p.drawEllipse(dotRect);
    }
    return QIcon(pix);
}

void repolishChannelWidget(QWidget *w) {
    if (!w) return;
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

} // namespace

ChannelMainWindow::ChannelMainWindow(QWidget *parent)
    : Ui::RpWidget(parent) {
    setObjectName(QStringLiteral("ChannelMainWindow"));
    Style::setSurfaceRole(*this, Style::SurfaceRole::WindowRoot);
    AppTheme::markStyleMigrated(*this);
    setWindowTitle(AppBranding::displayName());
    resize(1240, 780);
    setMinimumSize(980, 620);
    if (!parent) {
        AppTheme::centerOnScreen(*this);
    }
    setMouseTracking(true);
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint | Qt::WindowMinMaxButtonsHint);

    auto &session = OpenMeeting::SessionManager::instance();
    InitialsAvatarPainter::setImageFetcher(
        [](const QString &url, std::function<void(bool, const QByteArray &)> cb) {
            OpenMeeting::SessionManager::instance().httpClient().downloadMediaBytes(
                url,
                [cb = std::move(cb)](bool ok, const QByteArray &bytes, const OpenMeeting::HttpError &) {
                    if (cb) cb(ok, bytes);
                });
        });
    setupRuntimeControllers();
    initLayout();
    initShortcuts();
    initSystemTray();

    if (qApp) {
        qApp->installEventFilter(this);
    }

    FramelessDialogFrameOptions frameOpts;
    frameOpts.radius = kWindowCornerRadius;
    frameOpts.resizable = true;
    frameOpts.resizeMargin = 8;
    frameOpts.captionHitTest = [this](QPoint position) {
        return isTitleBarDragPosition(position);
    };
    installFramelessDialogFrame(*this, std::move(frameOpts));

    connect(&session,
        &OpenMeeting::SessionManager::sessionInvalidated,
        this,
        &ChannelMainWindow::onSessionInvalidated,
        Qt::QueuedConnection);
    connect(&session, &OpenMeeting::SessionManager::authenticationReset,
        this, [this](quint64) {
            clearPendingVoiceJoin();
            clearPendingDirectCall();
            clearChatImageCache();
            InitialsAvatarPainter::clearAvatarCache();
            dismissActiveWorkspaceModals();
            stopRealtimeSync();
            retireGameOverlay();
            dismissIncomingCallUi();
            if (_outgoingCallOverlay) _outgoingCallOverlay->dismiss();
            if (_trayController) _trayController->updateInMeetingState(false);
            if (_presenceWatch) _presenceWatch->setLocalInMeeting(false);
            _speakingUserIds.clear();
            _locallyMutedUserIds.clear();
            syncAllChannelViews();
        });
    connect(&session, &OpenMeeting::SessionManager::loggedIn,
        this, [this](const OpenMeeting::UserInfo &) {
            syncSelfIdentityAndAvatar();
            startRealtimeSyncForSession();
            syncAllChannelViews();
        });
    connect(&session, &OpenMeeting::SessionManager::currentUserProfileChanged,
        this, [this](const OpenMeeting::UserInfo &) {
            syncSelfIdentityAndAvatar();
        });
    connect(&session, &OpenMeeting::SessionManager::loggedOut,
        this, [this] {
            clearPendingVoiceJoin();
            clearPendingDirectCall();
            clearChatImageCache();
            InitialsAvatarPainter::clearAvatarCache();
            dismissActiveWorkspaceModals();
            stopRealtimeSync();
            retireGameOverlay();
            dismissIncomingCallUi();
            if (_outgoingCallOverlay) _outgoingCallOverlay->dismiss();
            if (_trayController) _trayController->updateInMeetingState(false);
            if (_presenceWatch) _presenceWatch->setLocalInMeeting(false);
            _speakingUserIds.clear();
            _locallyMutedUserIds.clear();
            syncAllChannelViews();
        });
    connect(&session, &OpenMeeting::SessionManager::workspaceModeConfigurationChanged,
        this, [this] {
            syncSettingsRestartIndicator();
        });
    Theme::observeChanges(*this, [this] {
        refreshThemeVisuals();
    });

    _translationDownloader = new TranslationPackDownloader(session.serverBaseUrl(), this);
    connect(_translationDownloader, &TranslationPackDownloader::languageReady,
        this, [this](AppTranslation::Language, bool downloaded) {
            if (downloaded) {
                retranslateUi();
            }
        });
    {
        const auto effective = AppTranslation::effectiveLanguage();
        if (!AppTranslation::isLanguageAvailableLocally(effective)) {
            _translationDownloader->ensureLanguageAvailable(effective);
        }
    }

    syncSettingsRestartIndicator();
    refreshThemeVisuals();
    retranslateUi();
    syncAllChannelViews();

    if (session.isLoggedIn() && !session.isGuestSession()) {
        startRealtimeSyncForSession();
    }
}

ChannelMainWindow::~ChannelMainWindow() {
    MeetingUI::Platform::DisconnectUiaForWidgetTree(this);
    if (qApp) {
        qApp->removeEventFilter(this);
    }
    clearPendingVoiceJoin();
    clearPendingDirectCall();
    retireGameOverlay();
    dismissActiveWorkspaceModals();
    if (_closeConfirmBox) {
        disconnect(_closeConfirmBox, nullptr, this, nullptr);
        _closeConfirmBox->reject();
        _closeConfirmBox->deleteLater();
        _closeConfirmBox = nullptr;
    }
    if (_restartConfirmBox) {
        disconnect(_restartConfirmBox, nullptr, this, nullptr);
        _restartConfirmBox->reject();
        _restartConfirmBox->deleteLater();
        _restartConfirmBox = nullptr;
    }
    closeSettingsDialog();
    if (_incomingCallWindow) {
        disconnect(_incomingCallWindow, nullptr, this, nullptr);
        _incomingCallWindow->dismiss();
        _incomingCallWindow->close();
        MeetingUI::Platform::DisconnectUiaForWidgetTree(_incomingCallWindow);
        delete _incomingCallWindow;
        _incomingCallWindow = nullptr;
    }
    if (_reauthLoginDialog) {
        disconnect(_reauthLoginDialog, nullptr, this, nullptr);
        _reauthLoginDialog->close();
        _reauthLoginDialog->deleteLater();
        _reauthLoginDialog = nullptr;
    }
    if (_voiceSession && _voiceSession->isInVoiceChannel()) {
        _voiceSession->leaveVoiceChannel(false);
    }
    if (_eventStream) {
        _eventStream->stop();
    }
    MeetingUI::Platform::ScheduleUiaIdleCleanup();
}

void ChannelMainWindow::setQuitRequestedHandler(std::function<void()> handler) {
    _quitRequestedHandler = std::move(handler);
}

void ChannelMainWindow::setRestartRequestedHandler(std::function<void()> handler) {
    _restartRequestedHandler = std::move(handler);
}

void ChannelMainWindow::setSkipSpontaneousCloseConfirmation(bool skip) {
    _skipSpontaneousCloseConfirmation = skip;
}

void ChannelMainWindow::setSessionEndPending(bool pending) {
    _sessionEndPending = pending;
}

void ChannelMainWindow::enableInstallerQuitBypass() {
    _forceQuit = true;
    _minimizedToTray = false;
    if (_closeConfirmBox) {
        _closeConfirmBox->reject();
    }
}

void ChannelMainWindow::prepareForQuit() {
    _forceQuit = true;
    _sessionEndPending = false;
    _minimizedToTray = false;
    clearPendingVoiceJoin();
    clearPendingDirectCall();
    retireGameOverlay();
    dismissActiveWorkspaceModals();
    if (_closeConfirmBox) {
        _closeConfirmBox->reject();
    }
    if (_restartConfirmBox) {
        _restartConfirmBox->reject();
    }
    closeSettingsDialog();
    if (_activeDirectCallWindow) {
        _activeDirectCallWindow->close();
        _activeDirectCallWindow = nullptr;
    }
    if (_incomingCallWindow) {
        disconnect(_incomingCallWindow, nullptr, this, nullptr);
        _incomingCallWindow->dismiss();
        _incomingCallWindow->close();
        MeetingUI::Platform::DisconnectUiaForWidgetTree(_incomingCallWindow);
        delete _incomingCallWindow;
        _incomingCallWindow = nullptr;
        MeetingUI::Platform::ScheduleUiaIdleCleanup();
    }
    if (_reauthLoginDialog) {
        disconnect(_reauthLoginDialog, nullptr, this, nullptr);
        _reauthLoginDialog->close();
        _reauthLoginDialog->deleteLater();
        _reauthLoginDialog = nullptr;
    }
    if (_voiceSession && _voiceSession->isInVoiceChannel()) {
        _voiceSession->leaveVoiceChannel(true);
    }
    if (_eventStream) {
        _eventStream->stop();
    }
    if (_trayController) {
        _trayController->setTrayVisible(false);
    }
}

void ChannelMainWindow::restoreFromTray() {
    _minimizedToTray = false;
    show();
    if (isMinimized()) {
        showNormal();
    }
    raise();
    activateWindow();
}

void ChannelMainWindow::setupRuntimeControllers() {
    auto &session = OpenMeeting::SessionManager::instance();
    _eventStream = new OpenMeeting::UserEventStreamClient(session, this);
    _contactCatalog = new OpenMeeting::ContactCatalogController(session, this);
    _presenceWatch = new OpenMeeting::PresenceWatchController(session, *_contactCatalog, *_eventStream, this);
    _callInvite = new OpenMeeting::CallInviteController(session, *_eventStream, this);
    _guildCatalog = new OpenMeeting::GuildCatalogController(session, *_eventStream, this);
    _channelChat = new OpenMeeting::ChannelChatController(session, *_eventStream, _guildCatalog, this);
    _directMessages = new OpenMeeting::DirectMessageController(session, *_eventStream, this);
    _voiceSession = new OpenMeeting::ChannelVoiceSessionController(session, *_eventStream, _guildCatalog, this);

    _agentCoordinator = std::make_shared<OpenMeeting::AgentCoordinator>(session);
    _agentCoordinator->attachContacts(_contactCatalog, _presenceWatch, _callInvite);

    setupCallInviteArbitration();

    connect(_eventStream, &OpenMeeting::UserEventStreamClient::helloReceived,
        this, [](const OpenMeeting::EventStreamHello &hello) {
            OpenMeeting::SessionManager::instance().setActiveSessions(hello.activeSessions);
        });
    connect(_eventStream, &OpenMeeting::UserEventStreamClient::sessionDevicesChanged,
        this, [](const QList<OpenMeeting::ActiveSessionInfo> &sessions) {
            OpenMeeting::SessionManager::instance().setActiveSessions(sessions);
        });
    connect(_eventStream, &OpenMeeting::UserEventStreamClient::syncSeqAdvanced,
        this, [this](qint64 seq) {
            if (_contactCatalog) _contactCatalog->advanceSyncSeq(seq);
        });
    connect(_eventStream, &OpenMeeting::UserEventStreamClient::contactRelationUpdated,
        this, [this](const QJsonObject &payload) {
            if (_contactCatalog) _contactCatalog->applyRelationEvent(payload);
        });
    connect(_eventStream, &OpenMeeting::UserEventStreamClient::contactRequestReceived,
        this, [this](const QJsonObject &payload) {
            if (_contactCatalog) _contactCatalog->applyRequestReceivedEvent(payload);
        });
    connect(_eventStream, &OpenMeeting::UserEventStreamClient::contactRequestHandled,
        this, [this](const QJsonObject &payload) {
            if (_contactCatalog) _contactCatalog->applyRequestHandledEvent(payload);
        });
    connect(_eventStream, &OpenMeeting::UserEventStreamClient::orgTreeUpdated,
        this, [this](qint64 treeVersion) {
            if (_contactCatalog) _contactCatalog->applyOrgTreeUpdatedEvent(treeVersion);
        });
    connect(_eventStream, &OpenMeeting::UserEventStreamClient::syncResetRequired,
        this, [this] {
            if (_contactCatalog) _contactCatalog->handleSyncResetRequired();
        });
    connect(_eventStream, &OpenMeeting::UserEventStreamClient::presenceBatchReceived,
        this, [this](const std::vector<OpenMeeting::UserPresence> &items) {
            if (_directMessages) _directMessages->applyPresenceBatch(items);
        });

    const auto mapWsInvalidation = [](const QString &reason, OpenMeeting::SessionInvalidationReason fallback) {
        const QString r = reason.trimmed().toLower();
        if (r == QStringLiteral("password_changed")) return OpenMeeting::SessionInvalidationReason::PasswordChanged;
        if (r == QStringLiteral("account_disabled")) return OpenMeeting::SessionInvalidationReason::AccountDisabled;
        if (r == QStringLiteral("refresh_expired")) return OpenMeeting::SessionInvalidationReason::RefreshExpired;
        if (r == QStringLiteral("token_revoked") || r == QStringLiteral("reuse_detected") ||
            r == QStringLiteral("admin_kick") || r == QStringLiteral("token_invalid") ||
            r == QStringLiteral("logout")) {
            return OpenMeeting::SessionInvalidationReason::TokenRevoked;
        }
        if (r == QStringLiteral("token_expired")) return OpenMeeting::SessionInvalidationReason::TokenExpired;
        if (r == QStringLiteral("duplicated_login")) return OpenMeeting::SessionInvalidationReason::DuplicatedLogin;
        return fallback;
    };
    connect(_eventStream, &OpenMeeting::UserEventStreamClient::sessionKicked,
        this, [mapWsInvalidation](const QString &reason) {
            OpenMeeting::SessionManager::instance().invalidateSession(
                mapWsInvalidation(reason, OpenMeeting::SessionInvalidationReason::DuplicatedLogin));
        });
    connect(_eventStream, &OpenMeeting::UserEventStreamClient::sessionAuthRejected,
        this, [mapWsInvalidation](const QString &reason) {
            OpenMeeting::SessionManager::instance().invalidateSession(
                mapWsInvalidation(reason, OpenMeeting::SessionInvalidationReason::TokenExpired));
        });

    // Contact & DM updates
    connect(_contactCatalog, &OpenMeeting::ContactCatalogController::selfProfileChanged,
        this, [this] {
            syncSelfIdentityAndAvatar();
            syncFriendsSidebarCounts();
        });
    connect(_contactCatalog, &OpenMeeting::ContactCatalogController::userProfileUpdated,
        this, [this](const QString &uid) {
            if (_contactCatalog) {
                if (const auto prof = _contactCatalog->findProfile(uid)) {
                    InitialsAvatarPainter::setUserAvatarUrl(prof->userId, prof->avatarUrl);
                }
            }
            if (uid == OpenMeeting::SessionManager::instance().userId()) {
                syncSelfIdentityAndAvatar();
            }
        });
    connect(_contactCatalog, &OpenMeeting::ContactCatalogController::contactsChanged,
        this, [this] {
            if (_contactCatalog) {
                for (const auto &rel : _contactCatalog->contacts()) {
                    if (rel.profile && !rel.profile->userId.isEmpty() && !rel.profile->avatarUrl.trimmed().isEmpty()) {
                        InitialsAvatarPainter::setUserAvatarUrl(rel.profile->userId, rel.profile->avatarUrl);
                    }
                }
            }
            syncFriendsSidebarCounts();
            syncRailAndInboxBadges();
        });
    connect(_contactCatalog, &OpenMeeting::ContactCatalogController::requestsChanged,
        this, [this] {
            syncFriendsSidebarCounts();
            syncRailAndInboxBadges();
        });
    connect(_presenceWatch, &OpenMeeting::PresenceWatchController::presencesUpdated,
        this, [this](const QStringList &) {
            syncFriendsSidebarCounts();
            syncSelfIdentityAndAvatar();
        });
    connect(_directMessages, &OpenMeeting::DirectMessageController::threadsChanged,
        this, [this] {
            if (_directMessages) {
                for (const auto &t : _directMessages->threads()) {
                    if (!t.peerUserId.isEmpty() && !t.peerAvatarUrl.trimmed().isEmpty()) {
                        InitialsAvatarPainter::setUserAvatarUrl(t.peerUserId, t.peerAvatarUrl);
                    }
                }
            }
            if (_friendsSidebar) {
                _friendsSidebar->setDmThreads(
                    _directMessages->threads(),
                    _friendsWorkspace ? _friendsWorkspace->currentDmThreadId() : QString());
            }
            syncRailAndInboxBadges();
        });
    connect(_directMessages, &OpenMeeting::DirectMessageController::totalUnreadCountChanged,
        this, [this](int) {
            syncRailAndInboxBadges();
        });

    // Guild Catalog updates
    connect(_guildCatalog, &OpenMeeting::GuildCatalogController::guildsChanged,
        this, [this] {
            if (_voiceSession && _voiceSession->isInVoiceChannel() &&
                !_voiceSession->activeGuildId().isEmpty() &&
                !_guildCatalog->findGuild(_voiceSession->activeGuildId())) {
                _voiceSession->leaveVoiceChannel(false);
            }
            if (_primaryScope == PrimaryScope::Guild &&
                !_guildCatalog->findGuild(_guildCatalog->selectedGuildId())) {
                if (!_guildCatalog->guilds().empty()) {
                    _guildCatalog->setSelectedGuildId(_guildCatalog->guilds().front().guildId);
                } else {
                    switchToFriendsScope();
                }
            }
            syncAllChannelViews();
        });
    connect(_guildCatalog, &OpenMeeting::GuildCatalogController::guildUpdated,
        this, [this](const QString &) {
            syncAllChannelViews();
        });
    connect(_guildCatalog, &OpenMeeting::GuildCatalogController::guildMembersChanged,
        this, [this](const QString &) {
            syncGuildSidebarAndWorkspaces();
        });
    connect(_guildCatalog, &OpenMeeting::GuildCatalogController::guildVoiceStatesChanged,
        this, [this](const QString &) {
            syncGuildSidebarAndWorkspaces();
            syncGameOverlayState();
        });
    connect(_guildCatalog, &OpenMeeting::GuildCatalogController::unreadCountsChanged,
        this, [this](int) {
            syncRailAndInboxBadges();
            syncGuildSidebarAndWorkspaces();
        });
    connect(_guildCatalog, &OpenMeeting::GuildCatalogController::channelDeleted,
        this, [this](const QString &guildId, const QString &channelId) {
            if (_voiceSession && _voiceSession->isInVoiceChannel() &&
                !channelId.isEmpty() && _voiceSession->activeChannelId() == channelId) {
                _voiceSession->leaveVoiceChannel(false);
            }
            if (!channelId.isEmpty() && _viewedVoiceChannelId == channelId &&
                (guildId.isEmpty() || _viewedVoiceGuildId == guildId)) {
                _viewedVoiceGuildId.clear();
                _viewedVoiceChannelId.clear();
                if (_primaryScope == PrimaryScope::Guild &&
                    _guildStageLayout == GuildStageLayout::VoiceStageFig2) {
                    const QString selText = _guildCatalog ? _guildCatalog->selectedTextChannelId() : QString();
                    if (!selText.isEmpty() && !guildId.isEmpty()) {
                        selectTextChannel(guildId, selText);
                    } else {
                        switchToFriendsScope();
                    }
                }
            }
        });

    // Voice Session updates
    connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::coordinatorChanged,
        this, &ChannelMainWindow::bindActiveVoiceCoordinator);
    connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::stateChanged,
        this, [this](OpenMeeting::ChannelVoiceState st) {
            bindActiveVoiceCoordinator(_voiceSession->coordinator());
            if (st == OpenMeeting::ChannelVoiceState::Disconnected) {
                _speakingUserIds.clear();
                _latestRttMs = 0;
                if (_voiceConsole) {
                    _voiceConsole->setLocalSpeaking(false);
                    _voiceConsole->updateTelemetryMetrics(0, 0.0, 0.0, QString());
                }
                if (_pendingDirectCallHandoff.has_value()) {
                    QTimer::singleShot(0, this, &ChannelMainWindow::completePendingDirectCallIfReady);
                }
            }
            syncVoiceTrayAndStatusSummary();
            syncAllChannelViews();
        });
    connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::activeVoiceChannelChanged,
        this, [this](const QString &, const QString &) {
            bindActiveVoiceCoordinator(_voiceSession->coordinator());
            syncAllChannelViews();
        });
    connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::selfAudioStateChanged,
        this, [this](bool, bool, bool) {
            syncVoiceTrayAndStatusSummary();
            syncGuildSidebarAndWorkspaces();
            syncGameOverlayState();
        });
    connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::participantVolumeChanged,
        this, [this](const QString &uid, int, bool locallyMuted) {
            if (locallyMuted) _locallyMutedUserIds.insert(uid);
            else _locallyMutedUserIds.remove(uid);
            syncGuildSidebarAndWorkspaces();
        });
    connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::participantsUpdated,
        this, [this](const std::vector<OpenMeeting::ParticipantInfo> &participants) {
            QSet<QString> nextSpeaking;
            const QString selfId = OpenMeeting::SessionManager::instance().userId();
            for (const auto &p : participants) {
                if (p.isSpeaking && !p.isAudioMuted) {
                    nextSpeaking.insert(p.isLocal && !selfId.isEmpty() ? selfId : p.identity);
                }
            }
            const bool localSpk = !selfId.isEmpty() && nextSpeaking.contains(selfId);
            if (_voiceConsole) {
                _voiceConsole->setLocalSpeaking(localSpk);
            }
            if (_speakingUserIds != nextSpeaking) {
                _speakingUserIds = std::move(nextSpeaking);
                if (_guildSidebar && _guildSidebar->isVisible() && _guildSidebar->treeModel()) {
                    _guildSidebar->treeModel()->setSpeakingUsers(_speakingUserIds);
                }
                if (_textWorkspace && _textWorkspace->isVisible()) {
                    _textWorkspace->syncMemberRoster(_speakingUserIds, _locallyMutedUserIds);
                }
                if (_voiceStageWorkspace && _voiceStageWorkspace->isVisible()) {
                    _voiceStageWorkspace->syncStageState(_speakingUserIds, _locallyMutedUserIds);
                }
                syncSelfIdentityAndAvatar();
                syncGameOverlayState();
            } else if (_voiceStageWorkspace && _voiceStageWorkspace->isVisible() &&
                       !_voiceStageWorkspace->watchedStreamUserId().isEmpty()) {
                _voiceStageWorkspace->syncStageState(_speakingUserIds, _locallyMutedUserIds);
            }
        });
    connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::screenShareSourcesReady,
        this, &ChannelMainWindow::handleScreenShareSourcesReady);
    connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::screenShareChanged,
        this, [this](const livekit::ScreenShareSnapshot &) {
            syncGuildSidebarAndWorkspaces();
        });
    connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::cameraEnabledChanged,
        this, [this](bool) {
            syncGuildSidebarAndWorkspaces();
        });
}

void ChannelMainWindow::bindActiveVoiceCoordinator(OpenMeeting::MeetingCoordinator *coord) {
    if (_boundVoiceCoordinator == coord) {
        return;
    }
    if (_boundVoiceCoordinator) {
        disconnect(_boundVoiceCoordinator, nullptr, this, nullptr);
    }
    _boundVoiceCoordinator = coord;
    if (_agentCoordinator) {
        _agentCoordinator->attachMeeting(coord);
    }
    if (!coord) {
        return;
    }

    connect(coord, &OpenMeeting::MeetingCoordinator::stateChanged,
        this, [this](OpenMeeting::MeetingState state, const QString &) {
            if (state == OpenMeeting::MeetingState::Idle &&
                _pendingDirectCallHandoff.has_value()) {
                QTimer::singleShot(0, this, &ChannelMainWindow::completePendingDirectCallIfReady);
            }
        });
    connect(coord, &OpenMeeting::MeetingCoordinator::remoteVideoTrackAvailable,
        this, [this](const QString &, const std::shared_ptr<livekit::Track> &) {
            syncGuildSidebarAndWorkspaces();
        });
    connect(coord, &OpenMeeting::MeetingCoordinator::remoteVideoTrackUnavailable,
        this, [this](const QString &, const QString &) {
            syncGuildSidebarAndWorkspaces();
        });
    connect(coord, &OpenMeeting::MeetingCoordinator::remoteTrackMuted,
        this, [this](const QString &, bool isVideo, bool) {
            if (isVideo) syncGuildSidebarAndWorkspaces();
        });
    connect(coord, &OpenMeeting::MeetingCoordinator::telemetrySnapshotChanged,
        this, [this](const QVariantMap &snapshot) {
            if (_agentCoordinator) {
                _agentCoordinator->updateTelemetrySnapshot(snapshot);
            }
            int rtt = snapshot.value(QStringLiteral("rtt_ms")).toInt();
            if (rtt <= 0) {
                rtt = snapshot.value(QStringLiteral("rttMs")).toInt();
            }
            const double upLoss = snapshot.value(QStringLiteral("uplink_loss_pct")).toDouble();
            const double downLoss = snapshot.value(QStringLiteral("downlink_loss_pct")).toDouble();
            const QString codec = snapshot.value(QStringLiteral("audio_codec")).toString();
            _latestRttMs = rtt;
            if (_voiceConsole) {
                _voiceConsole->updateTelemetryMetrics(rtt, upLoss, downLoss, codec);
            }
            syncGameOverlayState();
        });
}

void ChannelMainWindow::setupCallInviteArbitration() {
    if (!_callInvite) return;

    _callInvite->setEntryArbitrationHooks(
        [this]() { return _directCallEntryGuard.tryAcquire(); },
        [this]() { return _activeDirectCallWindow != nullptr; },
        [this]() { return QString(); },
        [this]() { return false; },
        [this](OpenMeeting::CallJoinHandoff &&handoff) {
            joinDirectCallMeeting(std::move(handoff));
        });

    connect(_callInvite, &OpenMeeting::CallInviteController::incomingCallRinging,
        this, [this](const OpenMeeting::CallSession &callSession) {
            if (!_incomingCallWindow) {
                _incomingCallWindow = new IncomingCallWindow();
                connect(_incomingCallWindow, &IncomingCallWindow::acceptClicked, this, [this] {
                    if (_callInvite) _callInvite->acceptIncomingCall();
                });
                connect(_incomingCallWindow, &IncomingCallWindow::rejectClicked, this, [this] {
                    if (_callInvite) _callInvite->rejectIncomingCall();
                });
            }
            _incomingCallWindow->presentCall(callSession, _callInvite->remainingSeconds());
        });

    connect(_callInvite, &OpenMeeting::CallInviteController::outgoingCallRinging,
        this, [this](const OpenMeeting::CallSession &callSession) {
            if (!_outgoingCallOverlay) {
                _outgoingCallOverlay = new OutgoingCallOverlay(this);
                connect(_outgoingCallOverlay, &OutgoingCallOverlay::cancelClicked, this, [this] {
                    if (_callInvite) _callInvite->cancelOutgoingCall();
                });
            }
            const QString calleeName = _contactCatalog
                ? _contactCatalog->displayNameForUser(callSession.calleeUserId)
                : callSession.calleeUserId;
            _outgoingCallOverlay->presentOutgoing(callSession, calleeName, _callInvite->remainingSeconds());
        });

    connect(_callInvite, &OpenMeeting::CallInviteController::countdownTick, this, [this](int remaining) {
        if (_incomingCallWindow && _incomingCallWindow->isVisible()) {
            _incomingCallWindow->updateCountdown(remaining);
        }
        if (_outgoingCallOverlay && _outgoingCallOverlay->isVisible()) {
            _outgoingCallOverlay->updateCountdown(remaining);
        }
    });

    connect(_callInvite, &OpenMeeting::CallInviteController::stateChanged,
        this, [this](OpenMeeting::CallControllerState state, const std::optional<OpenMeeting::CallSession> &) {
            if (state != OpenMeeting::CallControllerState::IncomingRinging) {
                dismissIncomingCallUi();
            }
            if (state == OpenMeeting::CallControllerState::Idle ||
                state == OpenMeeting::CallControllerState::HandingOffToMeeting) {
                if (_outgoingCallOverlay) _outgoingCallOverlay->dismiss();
            }
            if (state == OpenMeeting::CallControllerState::Idle && !_pendingVoiceJoinChannelId.isEmpty()) {
                QTimer::singleShot(0, this, &ChannelMainWindow::completePendingVoiceJoinIfReady);
            }
        });

    connect(_callInvite, &OpenMeeting::CallInviteController::callEnded,
        this, [this](const QString &, OpenMeeting::CallEndReason reason) {
            dismissIncomingCallUi();
            if (_outgoingCallOverlay) _outgoingCallOverlay->dismiss();
            if (reason == OpenMeeting::CallEndReason::Busy) {
                ChannelUi::showThemedNoticeBox(
                    this,
                    QMessageBox::Information,
                    QCoreApplication::translate("MeetingUI", "User Busy"),
                    QCoreApplication::translate("MeetingUI", "The other party is currently in a call or meeting."),
                    QStringLiteral("channelDirectCallBusyNotice"),
                    &_activeWorkspaceModal);
            } else if (reason == OpenMeeting::CallEndReason::Rejected) {
                ChannelUi::showThemedNoticeBox(
                    this,
                    QMessageBox::Information,
                    QCoreApplication::translate("MeetingUI", "Call Declined"),
                    QCoreApplication::translate("MeetingUI", "The other party declined your call invitation."),
                    QStringLiteral("channelDirectCallRejectedNotice"),
                    &_activeWorkspaceModal);
            } else if (reason == OpenMeeting::CallEndReason::Timeout) {
                ChannelUi::showThemedNoticeBox(
                    this,
                    QMessageBox::Information,
                    QCoreApplication::translate("MeetingUI", "No Answer"),
                    QCoreApplication::translate("MeetingUI", "The other party did not answer in time."),
                    QStringLiteral("channelDirectCallTimeoutNotice"),
                    &_activeWorkspaceModal);
            }
        });

    connect(_callInvite, &OpenMeeting::CallInviteController::errorMessage,
        this, [this](const QString &msg) {
            if (msg.isEmpty()) {
                return;
            }
            dismissIncomingCallUi();
            if (_outgoingCallOverlay) _outgoingCallOverlay->dismiss();
            ChannelUi::showThemedNoticeBox(
                this,
                QMessageBox::Information,
                QCoreApplication::translate("MeetingUI", "Call"),
                msg,
                QStringLiteral("channelDirectCallErrorNotice"),
                &_activeWorkspaceModal);
        });
}

void ChannelMainWindow::clearPendingDirectCall() {
    if (_pendingDirectCallWatchdog) {
        _pendingDirectCallWatchdog->stop();
    }
    if (_pendingDirectCallHandoff) {
        _pendingDirectCallHandoff->entryReservation.reset();
        _pendingDirectCallHandoff.reset();
    }
    _pendingDirectCallAuthGen = 0;
}

void ChannelMainWindow::completePendingDirectCallIfReady() {
    if (!_pendingDirectCallHandoff.has_value()) {
        return;
    }
    auto &session = OpenMeeting::SessionManager::instance();
    if (_forceQuit || !session.isLoggedIn() ||
        session.authGeneration() != _pendingDirectCallAuthGen) {
        clearPendingDirectCall();
        return;
    }
    const bool voiceBusy = _voiceSession && (
        _voiceSession->isInVoiceChannel() ||
        _voiceSession->state() == OpenMeeting::ChannelVoiceState::Leaving ||
        (_voiceSession->coordinator() &&
         _voiceSession->coordinator()->state() != OpenMeeting::MeetingState::Idle));
    if (voiceBusy && _pendingDirectCallWatchdog && _pendingDirectCallWatchdog->isActive()) {
        return;
    }
    if (_pendingDirectCallWatchdog) {
        _pendingDirectCallWatchdog->stop();
    }
    OpenMeeting::CallJoinHandoff handoff = std::move(*_pendingDirectCallHandoff);
    _pendingDirectCallHandoff.reset();
    _pendingDirectCallAuthGen = 0;
    launchDirectCallMeetingWindow(std::move(handoff));
}

void ChannelMainWindow::joinDirectCallMeeting(OpenMeeting::CallJoinHandoff &&handoff) {
    auto &session = OpenMeeting::SessionManager::instance();
    const auto expectedAuthGen = session.authGeneration();
    if (_abortDirectCallHandoffForVoiceJoin &&
        !_pendingVoiceJoinChannelId.isEmpty() &&
        session.isLoggedIn() &&
        expectedAuthGen == _pendingVoiceJoinAuthGen) {
        _abortDirectCallHandoffForVoiceJoin = false;
        handoff.entryReservation.reset();
        QTimer::singleShot(0, this, &ChannelMainWindow::completePendingVoiceJoinIfReady);
        return;
    }
    clearPendingVoiceJoin();
    clearPendingDirectCall();
    if (!session.isLoggedIn() || handoff.liveKit.url.isEmpty() || handoff.liveKit.token.isEmpty()) {
        handoff.entryReservation.reset();
        return;
    }
    if (!handoff.entryReservation) {
        handoff.entryReservation = _directCallEntryGuard.tryAcquire();
        if (!handoff.entryReservation) {
            return;
        }
    }

    // Async hardware-release barrier: disconnect active server voice channel and wait for
    // teardown completion (with a 1500ms watchdog fallback) before opening 1v1 call room.
    const bool voiceBusy = _voiceSession && (
        _voiceSession->isInVoiceChannel() ||
        _voiceSession->state() == OpenMeeting::ChannelVoiceState::Leaving ||
        (_voiceSession->coordinator() &&
         _voiceSession->coordinator()->state() != OpenMeeting::MeetingState::Idle));
    if (voiceBusy) {
        bindActiveVoiceCoordinator(_voiceSession->coordinator());
        _pendingDirectCallHandoff = std::move(handoff);
        _pendingDirectCallAuthGen = expectedAuthGen;
        if (!_pendingDirectCallWatchdog) {
            _pendingDirectCallWatchdog = new QTimer(this);
            _pendingDirectCallWatchdog->setSingleShot(true);
            connect(_pendingDirectCallWatchdog, &QTimer::timeout,
                    this, &ChannelMainWindow::completePendingDirectCallIfReady);
        }
        _pendingDirectCallWatchdog->start(1500);
        _voiceSession->leaveVoiceChannel(true);
        return;
    }

    launchDirectCallMeetingWindow(std::move(handoff));
}

void ChannelMainWindow::launchDirectCallMeetingWindow(OpenMeeting::CallJoinHandoff &&handoff) {
    auto &session = OpenMeeting::SessionManager::instance();
    const auto expectedAuthGen = session.authGeneration();
    if (_forceQuit || !session.isLoggedIn() ||
        handoff.liveKit.url.isEmpty() || handoff.liveKit.token.isEmpty()) {
        handoff.entryReservation.reset();
        return;
    }
    if (!handoff.entryReservation) {
        handoff.entryReservation = _directCallEntryGuard.tryAcquire();
        if (!handoff.entryReservation) {
            return;
        }
    }

    livekit::MeetingEncryptionRequest encryption;
    try {
        if (handoff.confirmedKey) {
            encryption.mode = livekit::MeetingEncryptionMode::Required;
            encryption.secret = std::move(handoff.confirmedKey);
            encryption.Validate();
        } else {
            encryption = session.meetingEncryptionRequest(OpenMeeting::MeetingEncryptionEntry::JoinMeeting);
        }
    } catch (const livekit::EncryptionRequestException &) {
        handoff.entryReservation.reset();
        return;
    }

    const auto preferences = OpenMeeting::resolveCallJoinMediaPreferences(
        session.mediaPreferences(), handoff);

    MeetingRoomWindow::Config config;
    config.serverUrl = handoff.liveKit.url;
    config.token = handoff.liveKit.token;
    config.meetingId = handoff.session.meetingId;
    config.displayName = session.nickname();
    config.audioMuted = !preferences.enableMicrophone;
    config.videoEnabled = preferences.enableVideo;
    config.invitationMode = InvitationMode::Disabled;
    config.agentCoordinator = _agentCoordinator;
    config.contacts = _contactCatalog;
    config.presence = _presenceWatch;
    config.callInvite = _callInvite;
    config.trayController = _trayController;

    auto coordinator = OpenMeeting::MeetingCoordinator::create();
    auto *roomWindow = new MeetingRoomWindow(config, coordinator);
    _activeDirectCallWindow = roomWindow;
    handoff.entryReservation->setParent(roomWindow);
    handoff.entryReservation.release();
    roomWindow->setAttribute(Qt::WA_DeleteOnClose);
    roomWindow->show();

    roomWindow->prepareMediaAndJoin([coordinator, config, preferences, expectedAuthGen,
        sessionManager = &session, window = QPointer<MeetingRoomWindow>(roomWindow),
        encryption = std::move(encryption)]() mutable {
        if (!sessionManager->isLoggedIn() || sessionManager->authGeneration() != expectedAuthGen) {
            encryption.Revoke();
            if (window) window->close();
            return;
        }
        coordinator->connectDirectlyAsync(
            config.serverUrl, config.token, config.meetingId, config.displayName, preferences, std::move(encryption));
    });
}

void ChannelMainWindow::startRealtimeSyncForSession() {
    auto &session = OpenMeeting::SessionManager::instance();
    if (!session.isLoggedIn() || session.isGuestSession()) {
        return;
    }
    if (_eventStream) {
        if (_contactCatalog) {
            _eventStream->setInitialSinceSeq(_contactCatalog->syncSeq());
        }
        _eventStream->start();
    }
    if (_contactCatalog) {
        _contactCatalog->refreshAll();
    }
    if (_guildCatalog) {
        _guildCatalog->refreshJoinedGuilds();
    }
    if (_directMessages) {
        _directMessages->refreshThreads();
    }
}

void ChannelMainWindow::stopRealtimeSync() {
    if (_voiceSession && _voiceSession->isInVoiceChannel()) {
        _voiceSession->leaveVoiceChannel(false);
    }
    if (_eventStream) {
        _eventStream->stop();
    }
}

void ChannelMainWindow::initLayout() {
    // -----------------------------------------------------------------------
    // 1. Compact 40px Top Header Bar
    // Left: COHAVORA Brand Mark + Title
    // Middle: Pure unobstructed drag zone (NO mode switch button!)
    // Right: Copilot toggle + Inbox + Settings (with pending restart dot) + WindowControls
    // -----------------------------------------------------------------------
    _headerBar = new ChannelHeaderBarWidget(
        [this]() -> int {
            if (_guildRailView && _headerBar && _guildRailView->width() > 0) {
                return _guildRailView->mapTo(_headerBar, QPoint(_guildRailView->width() - 1, 0)).x();
            }
            return kGuildRailWidth;
        },
        this);
    _headerBar->setObjectName(QStringLiteral("channelHeaderBar"));
    Style::setSurfaceRole(*_headerBar, Style::SurfaceRole::ContentTransparent);

    auto *headerLayout = new QHBoxLayout(_headerBar);
    headerLayout->setContentsMargins(14, 0, 6, 0);
    headerLayout->setSpacing(6);

    _brandMark = new ChannelBrandMarkWidget(_headerBar);
    headerLayout->addWidget(_brandMark, 0, Qt::AlignVCenter);

    _brandTitleLabel = new QLabel(AppBranding::name().toUpper(), _headerBar);
    _brandTitleLabel->setObjectName(QStringLiteral("channelBrandTitle"));
    _brandTitleLabel->setFont(ChannelUi::pixelFont(13, QFont::Bold));
    _brandTitleLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
    headerLayout->addWidget(_brandTitleLabel, 0, Qt::AlignVCenter);

    headerLayout->addStretch(1);

    _copilotButton = new QPushButton(_headerBar);
    _copilotButton->setObjectName(QStringLiteral("channelCopilotToggleButton"));
    Style::setControlRole(*_copilotButton, Style::ControlRole::IconButton);
    Style::setSizeVariant(*_copilotButton, Style::SizeVariant::Compact);
    _copilotButton->setCursor(Qt::PointingHandCursor);
    _copilotButton->setFixedSize(30, 30);
    _copilotButton->setIconSize(QSize(16, 16));
    connect(_copilotButton, &QPushButton::clicked, this, [this] {
        toggleCopilotSidebar();
    });
    headerLayout->addWidget(_copilotButton, 0, Qt::AlignVCenter);

    _inboxButton = new QPushButton(_headerBar);
    _inboxButton->setObjectName(QStringLiteral("channelInboxButton"));
    Style::setControlRole(*_inboxButton, Style::ControlRole::IconButton);
    Style::setSizeVariant(*_inboxButton, Style::SizeVariant::Compact);
    _inboxButton->setCursor(Qt::PointingHandCursor);
    _inboxButton->setFixedSize(30, 30);
    _inboxButton->setIconSize(QSize(18, 18));
    connect(_inboxButton, &QPushButton::clicked, this, [this] {
        openInboxPopover();
    });
    headerLayout->addWidget(_inboxButton, 0, Qt::AlignVCenter);

    _settingsButton = new QPushButton(_headerBar);
    _settingsButton->setObjectName(QStringLiteral("channelSettingsButton"));
    Style::setControlRole(*_settingsButton, Style::ControlRole::IconButton);
    Style::setSizeVariant(*_settingsButton, Style::SizeVariant::Compact);
    _settingsButton->setCursor(Qt::PointingHandCursor);
    _settingsButton->setFixedSize(30, 30);
    _settingsButton->setIconSize(QSize(16, 16));
    connect(_settingsButton, &QPushButton::clicked, this, [this] {
        openSettingsAtPage(static_cast<int>(SettingsDialog::Page::General), this);
    });
    headerLayout->addWidget(_settingsButton, 0, Qt::AlignVCenter);

    auto *headerDivider = new QFrame(_headerBar);
    headerDivider->setObjectName(QStringLiteral("channelHeaderDivider"));
    headerDivider->setFrameShape(QFrame::VLine);
    headerDivider->setFixedSize(1, 14);
    headerLayout->addWidget(headerDivider, 0, Qt::AlignVCenter);

    _windowControls = new WindowControlsWidget(_headerBar);
    headerLayout->addWidget(_windowControls, 0, Qt::AlignVCenter);

    _windowControls->minimizeClicked() | rpl::on_next([this] {
        showMinimized();
    }, lifetime());
    _windowControls->maximizeClicked() | rpl::on_next([this] {
        if (isMaximized()) {
            showNormal();
        } else {
            showMaximized();
        }
    }, lifetime());
    _windowControls->closeClicked() | rpl::on_next([this] {
        requestUserClose();
    }, lifetime());

    // -----------------------------------------------------------------------
    // 2. Full-Window Surface Backdrop + 3-Pane Oopz Workspace Host
    // -----------------------------------------------------------------------
    _backdrop = new Window::AppSurfaceHost(
        this,
        Cohavora::Effects::Scene::FullWindow,
        Window::SurfaceCoverage::FullWindow,
        this);

    _workspaceHost = new QWidget(this);
    _workspaceHost->setObjectName(QStringLiteral("channelWorkspaceHost"));
    auto *workspaceLayout = new QHBoxLayout(_workspaceHost);
    workspaceLayout->setContentsMargins(0, 0, 0, 0);
    workspaceLayout->setSpacing(0);

    // Left-1: 60px Guild Rail View (MVD)
    _guildRailHost = new QFrame(_workspaceHost);
    _guildRailHost->setObjectName(QStringLiteral("channelGuildRailHost"));
    _guildRailHost->setFixedWidth(kGuildRailWidth);
    auto *railHostLay = new QVBoxLayout(_guildRailHost);
    railHostLay->setContentsMargins(0, 0, 0, 0);
    railHostLay->setSpacing(0);

    _guildRailView = new GuildRailView(_guildRailHost);
    connect(_guildRailView, &GuildRailView::friendsSelected,
            this, &ChannelMainWindow::switchToFriendsScope);
    connect(_guildRailView, &GuildRailView::guildSelected,
            this, &ChannelMainWindow::selectGuild);
    connect(_guildRailView, &GuildRailView::guildContextMenuRequested,
            this, &ChannelMainWindow::popupServerRailMenu);
    connect(_guildRailView, &GuildRailView::createOrJoinGuildRequested,
            this, &ChannelMainWindow::openCreateGuildWizard);
    connect(_guildRailView, &GuildRailView::selfAccountMenuRequested,
            this, &ChannelMainWindow::showSelfAccountMenu);
    railHostLay->addWidget(_guildRailView);
    workspaceLayout->addWidget(_guildRailHost);

    // Left-2: 246px Context Sidebar Stack + Persistent 3-Tier Voice Console
    _channelTreeHost = new QFrame(_workspaceHost);
    _channelTreeHost->setObjectName(QStringLiteral("channelTreePaneHost"));
    _channelTreeHost->setFixedWidth(kChannelTreeWidth);
    auto *left2Lay = new QVBoxLayout(_channelTreeHost);
    left2Lay->setContentsMargins(0, 0, 0, 0);
    left2Lay->setSpacing(0);

    _leftSidebarStack = new QStackedWidget(_channelTreeHost);
    _friendsSidebar = new FriendsSidebarPanel(_leftSidebarStack);
    _guildSidebar = new GuildChannelSidebarPanel(_leftSidebarStack);
    _leftSidebarStack->addWidget(_friendsSidebar);
    _leftSidebarStack->addWidget(_guildSidebar);
    left2Lay->addWidget(_leftSidebarStack, 1);

    _voiceConsole = new ChannelVoiceConsoleWidget(_voiceSession, _channelTreeHost);
    left2Lay->addWidget(_voiceConsole, 0);
    workspaceLayout->addWidget(_channelTreeHost);

    // Right Main Area: 3-View Workspace Stack
    _stageContentHost = new QFrame(_workspaceHost);
    _stageContentHost->setObjectName(QStringLiteral("channelStageContentHost"));
    auto *rightHostLay = new QHBoxLayout(_stageContentHost);
    rightHostLay->setContentsMargins(0, 0, 0, 0);
    rightHostLay->setSpacing(0);

    _rightWorkspaceStack = new QStackedWidget(_stageContentHost);
    _friendsWorkspace = new FriendsWorkspaceWidget(
        _contactCatalog, _presenceWatch, _directMessages, _callInvite, _voiceSession, _rightWorkspaceStack);
    _textWorkspace = new TextChannelWorkspaceWidget(
        _guildCatalog, _channelChat, _voiceSession, _rightWorkspaceStack);
    _voiceStageWorkspace = new VoiceStageWorkspaceWidget(
        _guildCatalog, _channelChat, _voiceSession, _rightWorkspaceStack);

    _rightWorkspaceStack->addWidget(_friendsWorkspace);
    _rightWorkspaceStack->addWidget(_textWorkspace);
    _rightWorkspaceStack->addWidget(_voiceStageWorkspace);
    rightHostLay->addWidget(_rightWorkspaceStack, 1);

    workspaceLayout->addWidget(_stageContentHost, 1);

    // Wire Friends Sidebar <-> Friends Workspace
    connect(_friendsSidebar, &FriendsSidebarPanel::filterTabSelected,
            this, [this](FriendsFilterTab tab) {
                switchToFriendsScope();
                _friendsWorkspace->showFilterTab(tab);
            });
    connect(_friendsSidebar, &FriendsSidebarPanel::addFriendRequested,
            this, [this] {
                switchToFriendsScope();
                _friendsWorkspace->showFilterTab(FriendsFilterTab::AddFriend);
            });
    connect(_friendsSidebar, &FriendsSidebarPanel::newDmRequested,
            this, [this] {
                switchToFriendsScope();
                _friendsWorkspace->showFilterTab(FriendsFilterTab::All);
            });
    connect(_friendsSidebar, &FriendsSidebarPanel::dmThreadSelected,
            this, [this](const QString &threadId) {
                switchToFriendsScope();
                _friendsWorkspace->openDmThread(threadId);
            });
    connect(_friendsSidebar, &FriendsSidebarPanel::quickSwitcherRequested,
            this, &ChannelMainWindow::openQuickSwitcher);

    connect(_friendsWorkspace, &FriendsWorkspaceWidget::activeTabOrThreadChanged,
            this, [this](FriendsFilterTab tab, const QString &dmThreadId) {
                if (_friendsSidebar) {
                    _friendsSidebar->setActiveTab(tab);
                    if (_directMessages) {
                        _friendsSidebar->setDmThreads(_directMessages->threads(), dmThreadId);
                    }
                }
            });
    connect(_friendsWorkspace, &FriendsWorkspaceWidget::joinVoiceInviteRequested,
            this, &ChannelMainWindow::joinAndOpenVoiceStage);

    // Wire Guild Sidebar <-> Text & Voice Workspaces
    connect(_guildSidebar, &GuildChannelSidebarPanel::serverMenuRequested,
            this, &ChannelMainWindow::popupServerHeaderMenu);
    connect(_guildSidebar, &GuildChannelSidebarPanel::quickSwitcherRequested,
            this, &ChannelMainWindow::openQuickSwitcher);
    connect(_guildSidebar, &GuildChannelSidebarPanel::createChannelRequested,
            this, &ChannelMainWindow::openCreateChannelDialog);
    connect(_guildSidebar, &GuildChannelSidebarPanel::inviteToChannelRequested,
            this, &ChannelMainWindow::openInviteDialog);
    connect(_guildSidebar, &GuildChannelSidebarPanel::editChannelRequested,
            this, [this](const QString &gId, const QString &cId) {
                openEditChannelDialog(gId, cId, 0);
            });
    connect(_guildSidebar, &GuildChannelSidebarPanel::textChannelSelected,
            this, &ChannelMainWindow::selectTextChannel);
    connect(_guildSidebar, &GuildChannelSidebarPanel::voiceChannelJoinRequested,
            this, &ChannelMainWindow::joinAndOpenVoiceStage);
    connect(_guildSidebar, &GuildChannelSidebarPanel::liveMemberWatchRequested,
            this, &ChannelMainWindow::joinAndWatchMemberStream);
    connect(_guildSidebar, &GuildChannelSidebarPanel::voiceChannelCollapsedToggled,
            this, [this](const QString &gId, const QString &cId, bool collapsed) {
                if (!_guildCatalog) return;
                OpenMeeting::SetGuildPrefRequest req;
                req.guildId = gId;
                req.channelId = cId;
                req.collapsed = collapsed;
                _guildCatalog->setGuildPreference(req);
            });
    connect(_guildSidebar, &GuildChannelSidebarPanel::categoryContextMenuRequested,
            this, &ChannelMainWindow::popupCategoryContextMenu);
    connect(_guildSidebar, &GuildChannelSidebarPanel::channelContextMenuRequested,
            this, &ChannelMainWindow::popupChannelContextMenu);
    connect(_guildSidebar, &GuildChannelSidebarPanel::memberContextMenuRequested,
            this, &ChannelMainWindow::popupMemberContextMenu);

    // Wire Text Channel Workspace (Fig.1)
    connect(_textWorkspace, &TextChannelWorkspaceWidget::inviteToChannelRequested,
            this, &ChannelMainWindow::openInviteDialog);
    connect(_textWorkspace, &TextChannelWorkspaceWidget::joinVoiceChannelRequested,
            this, &ChannelMainWindow::joinAndOpenVoiceStage);
    connect(_textWorkspace, &TextChannelWorkspaceWidget::memberContextMenuRequested,
            this, &ChannelMainWindow::popupMemberContextMenu);

    // Wire Voice Stage Workspace (Fig.2)
    connect(_voiceStageWorkspace, &VoiceStageWorkspaceWidget::returnToTextChannelRequested,
            this, &ChannelMainWindow::selectTextChannel);
    connect(_voiceStageWorkspace, &VoiceStageWorkspaceWidget::inviteToVoiceChannelRequested,
            this, &ChannelMainWindow::openInviteDialog);
    connect(_voiceStageWorkspace, &VoiceStageWorkspaceWidget::screenShareActionRequested,
            this, [this] { handleScreenShareButtonAction(true); });
    connect(_voiceStageWorkspace, &VoiceStageWorkspaceWidget::joinVoiceChannelRequested,
            this, &ChannelMainWindow::joinAndOpenVoiceStage);
    connect(_voiceStageWorkspace, &VoiceStageWorkspaceWidget::memberContextMenuRequested,
            this, &ChannelMainWindow::popupMemberContextMenu);

    // Wire Bottom 3-Tier Voice Console
    connect(_voiceConsole, &ChannelVoiceConsoleWidget::returnToVoiceStageRequested,
            this, [this] {
                if (_voiceSession && _voiceSession->isInVoiceChannel()) {
                    openVoiceStageViewOnly(_voiceSession->activeGuildId(), _voiceSession->activeChannelId());
                }
            });
    connect(_voiceConsole, &ChannelVoiceConsoleWidget::screenShareActionRequested,
            this, [this] { handleScreenShareButtonAction(false); });
    connect(_voiceConsole, &ChannelVoiceConsoleWidget::openAudioSettingsRequested,
            this, [this] {
                openSettingsAtPage(static_cast<int>(SettingsDialog::Page::Audio), this);
            });
    connect(_voiceConsole, &ChannelVoiceConsoleWidget::toggleGameOverlayRequested,
            this, &ChannelMainWindow::setGameOverlayEnabled);
    connect(_voiceConsole, &ChannelVoiceConsoleWidget::telemetryMonitorRequested,
            this, &ChannelMainWindow::openTelemetryMonitorDialog);

    Theme::setStyleVariant(*_headerBar, "main-home-window");
}

void ChannelMainWindow::initShortcuts() {
    auto *ctrlK = new QShortcut(QKeySequence(QStringLiteral("Ctrl+K")), this);
    ctrlK->setContext(Qt::WindowShortcut);
    connect(ctrlK, &QShortcut::activated, this, &ChannelMainWindow::openQuickSwitcher);
}

bool ChannelMainWindow::eventFilter(QObject *watched, QEvent *event) {
    if (event && (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease)) {
        if (_voiceConsole && _voiceConsole->isPushToTalkMode() && _voiceConsole->pttMonitor()) {
            auto *ke = static_cast<QKeyEvent *>(event);
            if (!ke->isAutoRepeat()) {
                const bool isPress = (event->type() == QEvent::KeyPress);
                QWidget *fw = QApplication::focusWidget();
                bool typingInEditor = false;
                if (fw && fw->isEnabled()) {
                    if (const auto *le = qobject_cast<const QLineEdit *>(fw)) {
                        typingInEditor = !le->isReadOnly();
                    } else if (const auto *pte = qobject_cast<const QPlainTextEdit *>(fw)) {
                        typingInEditor = !pte->isReadOnly();
                    } else if (const auto *te = qobject_cast<const QTextEdit *>(fw)) {
                        typingInEditor = !te->isReadOnly();
                    }
                }
                // Do not trigger PTT key-down while typing text into an input box,
                // but always forward key-release so held PTT keys never latch!
                if (!isPress || !typingInEditor) {
                    _voiceConsole->pttMonitor()->notifyFocusedKeyTransition(ke->key(), isPress);
                }
            }
        }
    }
    return Ui::RpWidget::eventFilter(watched, event);
}

void ChannelMainWindow::initSystemTray() {
    if (_trayController) {
        return;
    }
    _trayController = new SystemTrayController(this);
    connect(_trayController, &SystemTrayController::showMainWindowRequested, this, [this] {
        restoreFromTray();
    });
    connect(_trayController, &SystemTrayController::returnToMeetingRequested, this, [this] {
        restoreFromTray();
        if (_voiceSession && _voiceSession->isInVoiceChannel()) {
            openVoiceStageViewOnly(_voiceSession->activeGuildId(), _voiceSession->activeChannelId());
        }
    });
    connect(_trayController, &SystemTrayController::toggleMuteRequested, this, [this] {
        if (_voiceSession && _voiceSession->isInVoiceChannel()) {
            _voiceSession->toggleMicMute();
        }
    });
    connect(_trayController, &SystemTrayController::openSettingsRequested, this, [this] {
        restoreFromTray();
        openSettingsAtPage(static_cast<int>(SettingsDialog::Page::General), this);
    });
    connect(_trayController, &SystemTrayController::quitRequested, this, [this] {
        prepareForQuit();
        if (_quitRequestedHandler) {
            _quitRequestedHandler();
        } else {
            close();
        }
    });
}

// ---------------------------------------------------------------------------
// Navigation & Workspace Switching
// ---------------------------------------------------------------------------

void ChannelMainWindow::syncActiveTextChannelViewedState() {
    if (!_guildCatalog) {
        return;
    }
    const bool textVisible = isVisible() &&
        !isMinimized() &&
        _primaryScope == PrimaryScope::Guild &&
        _guildStageLayout == GuildStageLayout::TextChannelFig1 &&
        _rightWorkspaceStack &&
        _rightWorkspaceStack->currentWidget() == _textWorkspace;
    _guildCatalog->setTextChannelActivelyViewed(textVisible);
}

int ChannelMainWindow::execTrackedWorkspaceModal(QDialog *dialog) {
    if (!dialog) {
        return QDialog::Rejected;
    }
    ChannelUi::registerTrackedModal(dialog);
    _activeWorkspaceModals.erase(
        std::remove_if(
            _activeWorkspaceModals.begin(),
            _activeWorkspaceModals.end(),
            [](const QPointer<QDialog> &ptr) { return ptr.isNull(); }),
        _activeWorkspaceModals.end());
    _activeWorkspaceModals.emplace_back(dialog);
    const QPointer<QDialog> prevTop = _activeWorkspaceModal;
    const QPointer<QDialog> dlgPtr(dialog);
    _activeWorkspaceModal = dlgPtr;
    const QPointer<ChannelMainWindow> self(this);
    const auto guard = qScopeGuard([self, dlgPtr, prevTop] {
        ChannelUi::unregisterTrackedModal(dlgPtr.data());
        if (!self) {
            return;
        }
        auto &stack = self->_activeWorkspaceModals;
        stack.erase(
            std::remove_if(
                stack.begin(),
                stack.end(),
                [dlgPtr](const QPointer<QDialog> &ptr) {
                    return ptr.isNull() || ptr == dlgPtr;
                }),
            stack.end());
        if (self->_activeWorkspaceModal == dlgPtr) {
            self->_activeWorkspaceModal = !stack.empty() ? stack.back() : prevTop;
        }
    });
    return dialog->exec();
}

void ChannelMainWindow::dismissActiveWorkspaceModals() {
    ChannelUi::dismissAllTrackedModals();
    const auto snapshot = _activeWorkspaceModals;
    for (auto it = snapshot.rbegin(); it != snapshot.rend(); ++it) {
        if (QDialog *dlg = it->data()) {
            dlg->reject();
        }
    }
    _activeWorkspaceModals.clear();
    if (_activeWorkspaceModal) {
        _activeWorkspaceModal->reject();
        _activeWorkspaceModal = nullptr;
    }
}

void ChannelMainWindow::clearPendingVoiceJoin() {
    _pendingVoiceJoinGuildId.clear();
    _pendingVoiceJoinChannelId.clear();
    _pendingVoiceJoinWatchUserId.clear();
    _pendingVoiceJoinAuthGen = 0;
    _abortDirectCallHandoffForVoiceJoin = false;
}

void ChannelMainWindow::completePendingVoiceJoinIfReady() {
    if (_pendingVoiceJoinGuildId.isEmpty() || _pendingVoiceJoinChannelId.isEmpty()) {
        return;
    }
    auto &session = OpenMeeting::SessionManager::instance();
    if (_forceQuit || !session.isLoggedIn() || session.authGeneration() != _pendingVoiceJoinAuthGen) {
        clearPendingVoiceJoin();
        return;
    }
    if (_activeDirectCallWindow != nullptr) {
        return;
    }
    if (_callInvite && _callInvite->state() != OpenMeeting::CallControllerState::Idle) {
        return;
    }
    const QString gId = _pendingVoiceJoinGuildId;
    const QString vcId = _pendingVoiceJoinChannelId;
    const QString watchUid = _pendingVoiceJoinWatchUserId;
    clearPendingVoiceJoin();
    joinVoiceChannelWithPasswordCheck(gId, vcId, watchUid);
}

void ChannelMainWindow::switchToFriendsScope() {
    _primaryScope = PrimaryScope::Friends;
    _leftSidebarStack->setCurrentWidget(_friendsSidebar);
    _rightWorkspaceStack->setCurrentWidget(_friendsWorkspace);
    syncActiveTextChannelViewedState();
    syncAllChannelViews();
}

void ChannelMainWindow::selectGuild(const QString &guildId) {
    if (guildId.isEmpty() || !_guildCatalog) {
        return;
    }
    _primaryScope = PrimaryScope::Guild;
    _guildCatalog->setSelectedGuildId(guildId);
    _guildCatalog->refreshGuildMembers(guildId);

    // If we are actively in a voice channel belonging to this guild and previously on Fig.2,
    // or if this guild has a selected text channel, show the corresponding workspace cleanly.
    const QString selTextId = _guildCatalog->selectedTextChannelId();
    const auto selTextOpt = selTextId.isEmpty() ? std::nullopt : _guildCatalog->findChannel(guildId, selTextId);
    const bool selTextNeedsUnlock = selTextOpt && selTextOpt->locked &&
        !_guildCatalog->canBypassChannelLock(guildId, selTextId) &&
        (!_channelChat || !_channelChat->hasChannelAccessPassword(guildId, selTextId));
    if (!selTextId.isEmpty() && !selTextNeedsUnlock) {
        _guildStageLayout = GuildStageLayout::TextChannelFig1;
        _rightWorkspaceStack->setCurrentWidget(_textWorkspace);
        syncActiveTextChannelViewedState();
        _textWorkspace->setActiveTextChannel(guildId, selTextId);
        if (_textWorkspace->isVisible() && _channelChat) {
            _channelChat->acknowledgeActiveChannelRead();
        }
    } else if (const auto g = _guildCatalog->findGuild(guildId)) {
        for (const auto &ch : g->channels) {
            if (ch.isVoice()) {
                _viewedVoiceGuildId = guildId;
                _viewedVoiceChannelId = ch.channelId;
                _guildStageLayout = GuildStageLayout::VoiceStageFig2;
                _voiceStageWorkspace->setViewedVoiceChannel(guildId, ch.channelId, QString(), QString());
                _rightWorkspaceStack->setCurrentWidget(_voiceStageWorkspace);
                syncActiveTextChannelViewedState();
                break;
            }
        }
    } else {
        syncActiveTextChannelViewedState();
    }

    _leftSidebarStack->setCurrentWidget(_guildSidebar);
    syncAllChannelViews();
}

void ChannelMainWindow::selectTextChannel(const QString &guildId, const QString &channelId) {
    if (guildId.isEmpty() || channelId.isEmpty() || !_guildCatalog) {
        return;
    }
    const auto chOpt = _guildCatalog->findChannel(guildId, channelId);
    const bool locked = chOpt && chOpt->locked;
    const bool bypassLock = _guildCatalog->canBypassChannelLock(guildId, channelId);
    if (locked && !bypassLock && _channelChat &&
        !_channelChat->hasChannelAccessPassword(guildId, channelId)) {
        auto &session = OpenMeeting::SessionManager::instance();
        const quint64 expectedGen = session.authGeneration();
        const QPointer<ChannelMainWindow> self(this);
        ChannelUi::ScopedHeapDialog<ChannelPasswordDialog> dlg(
            chOpt->name,
            [self, guildId, channelId](const QString &password,
                                       std::function<void(bool, const QString &)> done) {
                if (!self || !self->_channelChat) {
                    if (done) done(false, QString());
                    return;
                }
                self->_channelChat->setChannelAccessPassword(guildId, channelId, password);
                self->_channelChat->loadInitialHistory(
                    guildId,
                    channelId,
                    50,
                    [self, guildId, channelId, done](bool ok,
                                                     const OpenMeeting::ChannelMessageHistoryResponse &,
                                                     const OpenMeeting::HttpError &err) {
                        if (!ok) {
                            if (self && self->_channelChat) {
                                self->_channelChat->clearChannelAccessPassword(guildId, channelId);
                            }
                            if (done) done(false, OpenMeeting::localizedServerErrorMessage(err));
                            return;
                        }
                        if (done) done(true, QString());
                    });
            },
            this);
        if (execTrackedWorkspaceModal(dlg.get()) != QDialog::Accepted || !self ||
            !session.isLoggedIn() || session.authGeneration() != expectedGen) {
            return;
        }
    }

    // Iron rule: clicking a text channel switches right workspace to Fig.1 Text Channel
    // while keeping any active background voice channel session connected without interruption!
    _primaryScope = PrimaryScope::Guild;
    _guildStageLayout = GuildStageLayout::TextChannelFig1;
    _guildCatalog->setSelectedGuildId(guildId);
    _guildCatalog->setSelectedTextChannelId(channelId);

    _leftSidebarStack->setCurrentWidget(_guildSidebar);
    _rightWorkspaceStack->setCurrentWidget(_textWorkspace);
    syncActiveTextChannelViewedState();
    _textWorkspace->setActiveTextChannel(guildId, channelId);
    if (_textWorkspace->isVisible() && _channelChat) {
        _channelChat->acknowledgeActiveChannelRead();
    }

    if (chOpt) {
        _voiceStageWorkspace->setLastTextChannelAnchor(channelId, chOpt->name);
    }
    syncAllChannelViews();
}

void ChannelMainWindow::joinAndOpenVoiceStage(const QString &guildId, const QString &voiceChannelId) {
    joinAndOpenVoiceStageInternal(guildId, voiceChannelId, QString());
}

void ChannelMainWindow::joinAndWatchMemberStream(
        const QString &guildId,
        const QString &voiceChannelId,
        const QString &memberUserId) {
    joinAndOpenVoiceStageInternal(guildId, voiceChannelId, memberUserId.trimmed());
}

void ChannelMainWindow::joinAndOpenVoiceStageInternal(
        const QString &guildId,
        const QString &voiceChannelId,
        const QString &watchMemberUserId) {
    if (guildId.isEmpty() || voiceChannelId.isEmpty() || !_voiceSession) {
        return;
    }
    if (_voiceSession->isInVoiceChannel() &&
        _voiceSession->activeGuildId() == guildId &&
        _voiceSession->activeChannelId() == voiceChannelId) {
        openVoiceStageViewOnly(guildId, voiceChannelId);
        if (_voiceStageWorkspace) {
            if (!watchMemberUserId.isEmpty()) {
                _voiceStageWorkspace->watchMemberStream(watchMemberUserId);
            } else {
                if (!_voiceStageWorkspace->isVoiceChatVisible()) {
                    _voiceStageWorkspace->setVoiceChatVisible(true);
                }
                _voiceStageWorkspace->focusVoiceChatInput();
            }
        }
        return;
    }

    const bool directCallWindowOpen = (_activeDirectCallWindow != nullptr);
    const bool callInviteBusy = (_callInvite && _callInvite->state() != OpenMeeting::CallControllerState::Idle);
    if (directCallWindowOpen || callInviteBusy) {
        auto &session = OpenMeeting::SessionManager::instance();
        const quint64 expectedGen = session.authGeneration();
        const QPointer<ChannelMainWindow> self(this);
        const bool confirmed = ChannelUi::showThemedConfirmBox(
            this,
            QMessageBox::Question,
            QCoreApplication::translate("MeetingUI", "Switch to Voice Channel"),
            QCoreApplication::translate(
                "MeetingUI",
                "You are currently in a 1v1 call or call invitation. End the current 1v1 call and join this voice channel?"),
            QCoreApplication::translate("MeetingUI", "End Call & Join"),
            QCoreApplication::translate("MeetingUI", "Cancel"),
            QMessageBox::DestructiveRole,
            QStringLiteral("channelVoiceDirectCallConflictConfirm"),
            &_activeWorkspaceModal);
        if (!confirmed || !self || !session.isLoggedIn() || session.authGeneration() != expectedGen) {
            return;
        }

        clearPendingDirectCall();
        _pendingVoiceJoinGuildId = guildId;
        _pendingVoiceJoinChannelId = voiceChannelId;
        _pendingVoiceJoinWatchUserId = watchMemberUserId;
        _pendingVoiceJoinAuthGen = expectedGen;
        _abortDirectCallHandoffForVoiceJoin = false;

        if (_callInvite) {
            const auto st = _callInvite->state();
            if (st == OpenMeeting::CallControllerState::IncomingRinging) {
                _callInvite->rejectIncomingCall(QStringLiteral("busy"));
            } else if (st == OpenMeeting::CallControllerState::OutgoingStarting ||
                       st == OpenMeeting::CallControllerState::OutgoingRinging) {
                _callInvite->cancelOutgoingCall();
            } else if (st == OpenMeeting::CallControllerState::Accepting ||
                       st == OpenMeeting::CallControllerState::HandingOffToMeeting) {
                _abortDirectCallHandoffForVoiceJoin = true;
            }
        }
        dismissIncomingCallUi();
        if (_outgoingCallOverlay) {
            _outgoingCallOverlay->dismiss();
        }

        if (_activeDirectCallWindow) {
            QPointer<MeetingRoomWindow> roomWin = _activeDirectCallWindow;
            connect(roomWin, &QObject::destroyed, this,
                    &ChannelMainWindow::completePendingVoiceJoinIfReady,
                    Qt::QueuedConnection);
            roomWin->close();
            return;
        }

        completePendingVoiceJoinIfReady();
        return;
    }

    joinVoiceChannelWithPasswordCheck(guildId, voiceChannelId, watchMemberUserId);
}

void ChannelMainWindow::joinVoiceChannelWithPasswordCheck(
        const QString &guildId,
        const QString &voiceChannelId,
        const QString &watchMemberUserId) {
    if (guildId.isEmpty() || voiceChannelId.isEmpty() || !_voiceSession) {
        return;
    }
    clearPendingDirectCall();
    const auto applyWatchIntent = [this, watchMemberUserId] {
        if (!_voiceStageWorkspace) {
            return;
        }
        if (!watchMemberUserId.isEmpty()) {
            _voiceStageWorkspace->watchMemberStream(watchMemberUserId);
        } else {
            _voiceStageWorkspace->clearWatchedStream();
        }
    };
    const auto chOpt = _guildCatalog ? _guildCatalog->findChannel(guildId, voiceChannelId) : std::nullopt;
    const bool locked = chOpt && chOpt->locked;
    // Creator and Administrators bypass password entry completely for locked channels.
    const bool bypassLock = !_guildCatalog || _guildCatalog->canBypassChannelLock(guildId, voiceChannelId);
    if (locked && !bypassLock) {
        auto &session = OpenMeeting::SessionManager::instance();
        const quint64 expectedGen = session.authGeneration();
        const QPointer<ChannelMainWindow> self(this);
        ChannelUi::ScopedHeapDialog<ChannelPasswordDialog> dlg(
            chOpt->name,
            [self, guildId, voiceChannelId](const QString &password,
                                            std::function<void(bool, const QString &)> done) {
                if (!self || !self->_voiceSession) {
                    if (done) done(false, QString());
                    return;
                }
                self->_voiceSession->joinVoiceChannel(
                    guildId,
                    voiceChannelId,
                    [self, guildId, voiceChannelId, password, done](bool ok,
                                                                    const OpenMeeting::JoinGuildVoiceResponse &,
                                                                    const OpenMeeting::HttpError &err) {
                        if (!ok) {
                            if (done) done(false, OpenMeeting::localizedServerErrorMessage(err));
                            return;
                        }
                        if (self && self->_channelChat) {
                            self->_channelChat->setChannelAccessPassword(guildId, voiceChannelId, password);
                        }
                        if (done) done(true, QString());
                    },
                    password);
            },
            this);
        if (execTrackedWorkspaceModal(dlg.get()) != QDialog::Accepted || !self ||
            !session.isLoggedIn() || session.authGeneration() != expectedGen) {
            return;
        }
        openVoiceStageViewOnly(guildId, voiceChannelId);
        applyWatchIntent();
        return;
    }

    _voiceSession->joinVoiceChannel(guildId, voiceChannelId);
    openVoiceStageViewOnly(guildId, voiceChannelId);
    applyWatchIntent();
}

void ChannelMainWindow::openVoiceStageViewOnly(const QString &guildId, const QString &voiceChannelId) {
    if (guildId.isEmpty() || voiceChannelId.isEmpty() || !_guildCatalog) {
        return;
    }
    _primaryScope = PrimaryScope::Guild;
    _guildStageLayout = GuildStageLayout::VoiceStageFig2;
    _viewedVoiceGuildId = guildId;
    _viewedVoiceChannelId = voiceChannelId;
    _guildCatalog->setSelectedGuildId(guildId);

    const QString lastTextId = _guildCatalog->selectedTextChannelId();
    QString lastTextName;
    if (!lastTextId.isEmpty()) {
        if (const auto tc = _guildCatalog->findChannel(guildId, lastTextId)) {
            lastTextName = tc->name;
        }
    }

    _leftSidebarStack->setCurrentWidget(_guildSidebar);
    _voiceStageWorkspace->setViewedVoiceChannel(guildId, voiceChannelId, lastTextId, lastTextName);
    _rightWorkspaceStack->setCurrentWidget(_voiceStageWorkspace);
    syncActiveTextChannelViewedState();
    syncAllChannelViews();
}

void ChannelMainWindow::locateMyActiveVoiceChannel() {
    if (!_voiceSession || !_voiceSession->isInVoiceChannel()) {
        return;
    }
    const QString gId = _voiceSession->activeGuildId();
    const QString vcId = _voiceSession->activeChannelId();
    if (gId.isEmpty() || vcId.isEmpty()) {
        return;
    }
    _primaryScope = PrimaryScope::Guild;
    _guildCatalog->setSelectedGuildId(gId);
    _leftSidebarStack->setCurrentWidget(_guildSidebar);
    syncAllChannelViews();
    if (_guildSidebar) {
        _guildSidebar->locateVoiceChannel(vcId);
    }
}

// ---------------------------------------------------------------------------
// Synchronization Across MVD Views
// ---------------------------------------------------------------------------

void ChannelMainWindow::syncAllChannelViews() {
    syncSelfIdentityAndAvatar();
    syncRailAndInboxBadges();
    syncFriendsSidebarCounts();
    syncGuildSidebarAndWorkspaces();
    syncVoiceTrayAndStatusSummary();
    syncGameOverlayState();
}

void ChannelMainWindow::syncRailAndInboxBadges() {
    const int dmUnread = _directMessages ? _directMessages->totalUnreadCount() : 0;
    const int pendingReqs = _contactCatalog ? static_cast<int>(_contactCatalog->pendingRequestCount()) : 0;
    const int aggregatedInbox = std::max(0, dmUnread + pendingReqs);

    if (_guildRailView && _guildRailView->model() && _guildCatalog) {
        const bool friendsActive = (_primaryScope == PrimaryScope::Friends);
        const QString activeVoiceGuild = (_voiceSession && _voiceSession->isInVoiceChannel())
            ? _voiceSession->activeGuildId()
            : QString();
        _guildRailView->model()->setFriendsState(friendsActive, aggregatedInbox);
        _guildRailView->model()->setGuilds(
            _guildCatalog->guilds(),
            _guildCatalog->selectedGuildId(),
            friendsActive,
            activeVoiceGuild,
            QDateTime::currentMSecsSinceEpoch());
    }

    if (_inboxButton) {
        const int bucket = aggregatedInbox > 99 ? 100 : aggregatedInbox;
        const InboxIconCacheKey nextKey{
            qRound(devicePixelRatioF() * 100.0),
            static_cast<int>(AppTheme::effectiveTheme()),
            bucket,
        };
        if (_cachedInboxIcon.isNull() || !(_cachedInboxIconKey == nextKey)) {
            _cachedInboxIconKey = nextKey;
            _cachedInboxIcon = buildChannelInboxButtonIcon(_icons, aggregatedInbox, devicePixelRatioF());
        }
        _inboxButton->setIcon(_cachedInboxIcon);
        _inboxButton->setToolTip(aggregatedInbox > 0
            ? QCoreApplication::translate("MeetingUI", "Inbox (%1 unread messages or friend requests)").arg(aggregatedInbox)
            : QCoreApplication::translate("MeetingUI", "Inbox"));
    }
}

void ChannelMainWindow::syncFriendsSidebarCounts() {
    if (!_friendsSidebar || !_contactCatalog) {
        return;
    }
    int onlineCnt = 0;
    int allCnt = 0;
    int intimateCnt = 0;
    int blockedCnt = 0;
    for (const auto &c : _contactCatalog->contacts()) {
        if (c.isBlocked) {
            ++blockedCnt;
            continue;
        }
        ++allCnt;
        if (c.isIntimate) {
            ++intimateCnt;
        }
        if (_presenceWatch &&
            _presenceWatch->statusFor(c.targetUserId) != OpenMeeting::PresenceStatus::Offline) {
            ++onlineCnt;
        }
    }
    const int reqCnt = static_cast<int>(_contactCatalog->pendingRequestCount());
    _friendsSidebar->setFriendFilterCounts(onlineCnt, allCnt, intimateCnt, reqCnt, blockedCnt);
    if (_directMessages) {
        _friendsSidebar->setDmThreads(
            _directMessages->threads(),
            _friendsWorkspace ? _friendsWorkspace->currentDmThreadId() : QString());
    }
}

void ChannelMainWindow::syncGuildSidebarAndWorkspaces() {
    if (!_guildCatalog) {
        return;
    }
    const QString selGuildId = _guildCatalog->selectedGuildId();
    const auto guildOpt = selGuildId.isEmpty() ? std::nullopt : _guildCatalog->findGuild(selGuildId);
    const QString selfId = OpenMeeting::SessionManager::instance().userId();
    const QString activeVoiceChId = (_voiceSession && _voiceSession->isInVoiceChannel() &&
                                     _voiceSession->activeGuildId() == selGuildId)
        ? _voiceSession->activeChannelId()
        : QString();

    if (_guildSidebar && _guildSidebar->isVisible()) {
        _guildSidebar->syncGuildSnapshot(
            guildOpt ? &(*guildOpt) : nullptr,
            _guildCatalog->selectedTextChannelId(),
            _primaryScope == PrimaryScope::Guild && _guildStageLayout == GuildStageLayout::TextChannelFig1,
            activeVoiceChId,
            selfId,
            _speakingUserIds,
            _locallyMutedUserIds,
            QDateTime::currentMSecsSinceEpoch());
    }

    if (_textWorkspace && _textWorkspace->isVisible() && !selGuildId.isEmpty()) {
        if (!_guildCatalog->selectedTextChannelId().isEmpty()) {
            _textWorkspace->setActiveTextChannel(selGuildId, _guildCatalog->selectedTextChannelId());
        }
        _textWorkspace->syncMemberRoster(_speakingUserIds, _locallyMutedUserIds);
    }

    if (_voiceStageWorkspace) {
        const bool inVoice = _voiceSession && _voiceSession->isInVoiceChannel();
        if (_primaryScope == PrimaryScope::Guild &&
            _guildStageLayout == GuildStageLayout::VoiceStageFig2 &&
            !_viewedVoiceGuildId.isEmpty() &&
            !_viewedVoiceChannelId.isEmpty()) {
            _voiceStageWorkspace->syncStageState(_speakingUserIds, _locallyMutedUserIds);
        } else {
            // Keep background voice presence/stream cleanup synchronized while viewing TextChannelFig1 / Friends
            _voiceStageWorkspace->handleBackgroundVoiceUpdate(
                inVoice ? _speakingUserIds : QSet<QString>{},
                inVoice ? _locallyMutedUserIds : QSet<QString>{},
                inVoice);
        }
    }
}

void ChannelMainWindow::syncSelfIdentityAndAvatar() {
    const auto &session = OpenMeeting::SessionManager::instance();
    const bool loggedIn = session.isLoggedIn();
    const QString accountOrId = loggedIn
        ? resolveChannelUserAccountOrId(session, _contactCatalog)
        : QString();
    const QString nick = session.nickname().trimmed();
    const QString displayName = loggedIn
        ? (nick.isEmpty() ? accountOrId : nick)
        : QCoreApplication::translate("MeetingUI", "Not Signed In");

    const QString selfId = session.userId();
    if (loggedIn && !selfId.isEmpty() && _contactCatalog) {
        if (const auto &selfProf = _contactCatalog->selfProfile()) {
            InitialsAvatarPainter::setUserAvatarUrl(selfId, selfProf->avatarUrl);
        }
    }
    const bool selfSpeaking = loggedIn && !selfId.isEmpty() && _speakingUserIds.contains(selfId);

    if (_guildRailView && _guildRailView->selfAvatarButton()) {
        _guildRailView->selfAvatarButton()->setUserState(
            selfId,
            displayName,
            loggedIn ? _selfManualPresence : OpenMeeting::PresenceStatus::Offline,
            selfSpeaking);
    }
    if (_friendsSidebar) {
        _friendsSidebar->setSelfIdentityText(displayName, accountOrId.left(8));
    }
}

void ChannelMainWindow::syncSettingsRestartIndicator() {
    if (!_settingsButton) return;
    const bool restartPending =
        OpenMeeting::SessionManager::instance().isWorkspaceModeRestartPending();
    const QString baseLabel = QCoreApplication::translate("MeetingUI", "Settings");
    const QString tipText = restartPending
        ? QCoreApplication::translate("MeetingUI", "Settings (Restart pending to switch to Meeting Mode)")
        : baseLabel;
    _settingsButton->setAccessibleName(baseLabel);
    _settingsButton->setAccessibleDescription(tipText);
    _settingsButton->setToolTip(tipText);
    _settingsButton->setIconSize(restartPending ? QSize(18, 18) : QSize(16, 16));

    const SettingsIconCacheKey nextKey{
        qRound(devicePixelRatioF() * 100.0),
        static_cast<int>(AppTheme::effectiveTheme()),
        restartPending,
    };
    if (_cachedSettingsIcon.isNull() || !(_cachedSettingsIconKey == nextKey)) {
        _cachedSettingsIconKey = nextKey;
        _cachedSettingsIcon = Theme::settingsButtonIcon(restartPending, devicePixelRatioF());
    }
    _settingsButton->setIcon(_cachedSettingsIcon);
}

void ChannelMainWindow::syncVoiceTrayAndStatusSummary() {
    const bool inVoice = _voiceSession && _voiceSession->isInVoiceChannel();
    if (_trayController) {
        _trayController->updateInMeetingState(
            inVoice,
            inVoice ? _voiceSession->activeChannelName() : QString(),
            inVoice ? _voiceSession->isEffectiveMicMuted() : true,
            inVoice ? !_voiceSession->isServerMuted() : false);
    }
    if (_presenceWatch) {
        _presenceWatch->setLocalInMeeting(inVoice);
    }
}

void ChannelMainWindow::syncGameOverlayState() {
    if (!_gameOverlayWindow) {
        return;
    }
    const bool inVoice = _voiceSession && _voiceSession->isInVoiceChannel();
    std::vector<GameOverlaySpeakerItem> items;
    if (inVoice && _guildCatalog) {
        const QString gId = _voiceSession->activeGuildId();
        const QString cId = _voiceSession->activeChannelId();
        for (const auto &vs : _guildCatalog->voiceStatesForChannel(gId, cId)) {
            GameOverlaySpeakerItem item;
            item.userId = vs.userId;
            item.displayName = vs.displayName();
            item.speaking = _speakingUserIds.contains(vs.userId);
            item.muted = vs.selfMuted || vs.serverMuted || vs.selfDeafened;
            item.deafened = vs.selfDeafened;
            items.push_back(std::move(item));
        }
    }
    _gameOverlayWindow->setOverlayState(
        inVoice,
        inVoice ? _voiceSession->activeChannelName() : QString(),
        _latestRttMs,
        std::move(items));
}

// ---------------------------------------------------------------------------
// Copilot Drawer, Game Overlay, Wizard, Quick Switcher & Modals
// ---------------------------------------------------------------------------

OpenMeeting::CopilotSidebarWidget *ChannelMainWindow::ensureCopilotSidebar() {
    if (_copilotSidebar) {
        return _copilotSidebar;
    }
    _copilotSidebar = new OpenMeeting::CopilotSidebarWidget(_agentCoordinator.get(), _workspaceHost);
    _copilotSidebar->setLeftEdgeShadowEnabled(true);
    _copilotSidebar->setExpanded(_copilotExpanded);
    _copilotSidebar->setFixedWidth(_copilotExpanded ? 500 : 360);
    _copilotSidebar->hide();

    if (auto *lay = qobject_cast<QHBoxLayout *>(_workspaceHost->layout())) {
        lay->addWidget(_copilotSidebar, 0);
    }

    connect(_copilotSidebar, &OpenMeeting::CopilotSidebarWidget::closeRequested, this, [this] {
        _copilotVisible = false;
        if (_copilotSidebar) _copilotSidebar->hide();
        refreshThemeVisuals();
    });
    connect(_copilotSidebar, &OpenMeeting::CopilotSidebarWidget::expandToggleRequested, this, [this] {
        _copilotExpanded = !_copilotExpanded;
        if (_copilotSidebar) {
            _copilotSidebar->setExpanded(_copilotExpanded);
            _copilotSidebar->setFixedWidth(_copilotExpanded ? 500 : 360);
        }
    });
    connect(_copilotSidebar, &OpenMeeting::CopilotSidebarWidget::openSettingsRequested, this, [this] {
        openSettingsAtPage(static_cast<int>(SettingsDialog::Page::Copilot), this);
    });
    connect(_copilotSidebar, &OpenMeeting::CopilotSidebarWidget::openSettingsPageRequested,
            this, [this](int pageIndex, int subTabIndex) {
                openSettingsAtPage(pageIndex, this, subTabIndex);
            });
    return _copilotSidebar;
}

void ChannelMainWindow::toggleCopilotSidebar() {
    _copilotVisible = !_copilotVisible;
    auto *sidebar = ensureCopilotSidebar();
    sidebar->setVisible(_copilotVisible);
    if (_copilotVisible) {
        sidebar->focusInput();
    }
    refreshThemeVisuals();
}

void ChannelMainWindow::setGameOverlayEnabled(bool enabled) {
    if (!enabled || !MeetingUI::Platform::isGameOverlayClickThroughSupported()) {
        retireGameOverlay();
        if (_voiceConsole) _voiceConsole->setGameOverlayActive(false);
        return;
    }
    if (!_gameOverlayWindow) {
        _gameOverlayWindow = new ChannelGameOverlayWindow(this);
    }
    syncGameOverlayState();
    _gameOverlayWindow->positionOnTargetScreen(this);
    _gameOverlayWindow->show();
    if (_voiceConsole) _voiceConsole->setGameOverlayActive(true);
}

void ChannelMainWindow::retireGameOverlay() {
    if (!_gameOverlayWindow) {
        return;
    }
    QPointer<ChannelGameOverlayWindow> overlay = _gameOverlayWindow;
    _gameOverlayWindow = nullptr;
    overlay->retireOverlay();
}

void ChannelMainWindow::openCreateGuildWizard() {
    if (!_guildCatalog) return;
    const auto &session = OpenMeeting::SessionManager::instance();
    const quint64 expectedGen = session.authGeneration();
    const QPointer<ChannelMainWindow> self(this);
    QString createdGuildId;
    ChannelUi::ScopedHeapDialog<CreateGuildWizardDialog> dlg(_guildCatalog, this);
    connect(dlg.get(), &CreateGuildWizardDialog::guildCreatedOrJoined,
            this, [&createdGuildId](const QString &newGuildId) {
                createdGuildId = newGuildId;
            });
    if (execTrackedWorkspaceModal(dlg.get()) != QDialog::Accepted || !self) {
        return;
    }
    if (!session.isLoggedIn() || session.authGeneration() != expectedGen) {
        return;
    }
    if (!createdGuildId.isEmpty()) {
        selectGuild(createdGuildId);
    }
}

void ChannelMainWindow::openQuickSwitcher() {
    const auto &session = OpenMeeting::SessionManager::instance();
    const quint64 expectedGen = session.authGeneration();
    const QPointer<ChannelMainWindow> self(this);
    ChannelUi::ScopedHeapDialog<QuickSwitcherDialog> dlg(
        _guildCatalog, _directMessages, _contactCatalog, this);
    if (execTrackedWorkspaceModal(dlg.get()) != QDialog::Accepted ||
        !self || !dlg || !dlg->hasSelectedTarget()) {
        return;
    }
    if (!session.isLoggedIn() || session.authGeneration() != expectedGen) {
        return;
    }
    const auto target = dlg->selectedTarget();
    switch (target.kind) {
    case QuickSwitchTargetKind::Friend:
        switchToFriendsScope();
        _friendsWorkspace->openDmWithPeer(target.primaryId);
        break;
    case QuickSwitchTargetKind::DmThread:
        switchToFriendsScope();
        _friendsWorkspace->openDmThread(target.primaryId);
        break;
    case QuickSwitchTargetKind::TextChannel:
        selectTextChannel(target.secondaryId, target.primaryId);
        break;
    case QuickSwitchTargetKind::VoiceChannel:
        joinAndOpenVoiceStage(target.secondaryId, target.primaryId);
        break;
    case QuickSwitchTargetKind::Guild:
        selectGuild(target.primaryId);
        break;
    }
}

void ChannelMainWindow::openInboxPopover() {
    if (!_inboxButton) return;
    const QPoint anchor = _inboxButton->mapToGlobal(QPoint(-290, _inboxButton->height() + 6));
    showChannelInboxPopover(
        this,
        anchor,
        _directMessages,
        _contactCatalog,
        [this](const QString &threadId) {
            switchToFriendsScope();
            _friendsWorkspace->openDmThread(threadId);
        },
        [this]() {
            switchToFriendsScope();
            _friendsWorkspace->showFilterTab(FriendsFilterTab::Requests);
        });
}

void ChannelMainWindow::openInviteDialog(
        const QString &guildId,
        const QString &channelId,
        const QString &channelName) {
    if (!_guildCatalog || guildId.isEmpty()) return;
    const auto &session = OpenMeeting::SessionManager::instance();
    const quint64 expectedGen = session.authGeneration();
    const QPointer<ChannelMainWindow> self(this);
    ChannelUi::ScopedHeapDialog<GuildInviteDialog> dlg(
        _guildCatalog, _contactCatalog, _directMessages, guildId, channelId, channelName,
        _presenceWatch, _channelChat, this);
    if (execTrackedWorkspaceModal(dlg.get()) == QDialog::Accepted && self &&
        session.isLoggedIn() && session.authGeneration() == expectedGen) {
        syncAllChannelViews();
    }
}

void ChannelMainWindow::openGuildSettingsDialog(const QString &guildId, int initialTab) {
    if (!_guildCatalog || guildId.isEmpty()) return;
    const auto &session = OpenMeeting::SessionManager::instance();
    const quint64 expectedGen = session.authGeneration();
    const QPointer<ChannelMainWindow> self(this);
    ChannelUi::ScopedHeapDialog<GuildSettingsDialog> dlg(
        _guildCatalog,
        guildId,
        initialTab,
        [self](const QString &gId) {
            return (self && self->_guildSidebar) ? self->_guildSidebar->isHideMutedChannelsEnabled(gId) : false;
        },
        [self](const QString &gId, bool hide) {
            if (self && self->_guildSidebar) {
                self->_guildSidebar->setHideMutedChannelsEnabled(gId, hide);
                self->syncGuildSidebarAndWorkspaces();
            }
        },
        this);
    if (execTrackedWorkspaceModal(dlg.get()) == QDialog::Accepted && self &&
        session.isLoggedIn() && session.authGeneration() == expectedGen) {
        syncAllChannelViews();
    }
}

void ChannelMainWindow::openEditGuildNicknameDialog(const QString &guildId) {
    if (!_guildCatalog || guildId.isEmpty()) return;
    const auto &session = OpenMeeting::SessionManager::instance();
    const quint64 expectedGen = session.authGeneration();
    const QPointer<ChannelMainWindow> self(this);
    ChannelUi::ScopedHeapDialog<EditGuildNicknameDialog> dlg(_guildCatalog, guildId, this);
    if (execTrackedWorkspaceModal(dlg.get()) == QDialog::Accepted && self &&
        session.isLoggedIn() && session.authGeneration() == expectedGen) {
        syncAllChannelViews();
    }
}

void ChannelMainWindow::openCreateChannelDialog(
        const QString &guildId,
        const QString &channelKind,
        const QString &parentCategoryId) {
    if (!_guildCatalog || guildId.isEmpty()) return;
    const auto &session = OpenMeeting::SessionManager::instance();
    const quint64 expectedGen = session.authGeneration();
    const QPointer<ChannelMainWindow> self(this);
    ChannelUi::ScopedHeapDialog<CreateOrEditChannelDialog> dlg(
        _guildCatalog, guildId, channelKind, parentCategoryId, nullptr, this);
    if (execTrackedWorkspaceModal(dlg.get()) == QDialog::Accepted && self &&
        session.isLoggedIn() && session.authGeneration() == expectedGen) {
        syncAllChannelViews();
    }
}

void ChannelMainWindow::openEditChannelDialog(
        const QString &guildId,
        const QString &channelId,
        int initialTab) {
    if (!_guildCatalog || guildId.isEmpty() || channelId.isEmpty()) return;
    const auto chOpt = _guildCatalog->findChannel(guildId, channelId);
    if (!chOpt) return;
    const auto &session = OpenMeeting::SessionManager::instance();
    const quint64 expectedGen = session.authGeneration();
    const QPointer<ChannelMainWindow> self(this);
    ChannelUi::ScopedHeapDialog<ChannelSettingsDialog> dlg(
        _guildCatalog, guildId, channelId, initialTab, this);
    if (execTrackedWorkspaceModal(dlg.get()) == QDialog::Accepted && self &&
        session.isLoggedIn() && session.authGeneration() == expectedGen) {
        syncAllChannelViews();
    }
}

void ChannelMainWindow::handleScreenShareButtonAction(bool forceOpenPicker) {
    if (!_voiceSession) return;
    if (!_voiceSession->isInVoiceChannel()) {
        if (!_viewedVoiceGuildId.isEmpty() && !_viewedVoiceChannelId.isEmpty()) {
            joinAndOpenVoiceStage(_viewedVoiceGuildId, _viewedVoiceChannelId);
            return;
        }
        ChannelUi::showThemedNoticeBox(
            this,
            QMessageBox::Information,
            QCoreApplication::translate("MeetingUI", "Screen Share"),
            QCoreApplication::translate("MeetingUI", "Double-click to join a voice channel before starting screen sharing."),
            QStringLiteral("channelScreenShareJoinVoiceNotice"),
            &_activeWorkspaceModal);
        return;
    }

    if (_voiceSession->isScreenSharing() && !forceOpenPicker) {
        _voiceSession->stopScreenShare();
        return;
    }

    _screenSharePickerPending = true;
    _voiceSession->requestScreenShareSources();
}

void ChannelMainWindow::handleScreenShareSourcesReady(
        const std::vector<livekit::DesktopSource> &sources) {
    if (!_screenSharePickerPending) {
        return;
    }
    _screenSharePickerPending = false;
    if (sources.empty()) {
        ChannelUi::showThemedNoticeBox(
            this,
            QMessageBox::Warning,
            QCoreApplication::translate("MeetingUI", "Screen Share"),
            QCoreApplication::translate("MeetingUI", "No shareable screens or windows were detected."),
            QStringLiteral("channelScreenShareNoSourcesNotice"),
            &_activeWorkspaceModal);
        return;
    }
    const auto &session = OpenMeeting::SessionManager::instance();
    const quint64 expectedGen = session.authGeneration();
    const QPointer<ChannelMainWindow> self(this);
    ChannelUi::ScopedHeapDialog<ChannelScreenShareDialog> dlg(_voiceSession, sources, this);
    if (execTrackedWorkspaceModal(dlg.get()) == QDialog::Accepted && self &&
        session.isLoggedIn() && session.authGeneration() == expectedGen &&
        _voiceSession && _voiceSession->isInVoiceChannel()) {
        openVoiceStageViewOnly(_voiceSession->activeGuildId(), _voiceSession->activeChannelId());
    }
}

void ChannelMainWindow::openTelemetryMonitorDialog() {
    if (_voiceSession && _voiceSession->isInVoiceChannel() && _voiceSession->coordinator()) {
        OpenTelemetryDetailsDialog(
            this,
            _voiceSession->coordinator()->currentTelemetrySnapshotProjection(),
            QString(),
            _voiceSession->activeChannelId());
        return;
    }
    OpenPostMeetingTelemetryDialog(this);
}

// ---------------------------------------------------------------------------
// Context Menus & Self Account Menu
// ---------------------------------------------------------------------------

ChannelMenuCallbacks makeServerMenuCallbacks(
        ChannelMainWindow *self,
        GuildChannelSidebarPanel *guildSidebar,
        std::function<void(const QString &, const QString &, const QString &)> openInvite,
        std::function<void(const QString &, int)> openSettings,
        std::function<void(const QString &, const QString &, const QString &)> openCreateCh,
        std::function<void(const QString &)> openEditNick,
        std::function<void(const QString &)> selectGuildFn,
        std::function<void()> syncSidebarFn) {
    ChannelMenuCallbacks cb;
    cb.openInviteDialog = std::move(openInvite);
    cb.openGuildSettingsDialog = std::move(openSettings);
    cb.openCreateChannelDialog = openCreateCh;
    cb.openCreateCategoryDialog = [openCreateCh](const QString &gId) {
        if (openCreateCh) openCreateCh(gId, QStringLiteral("category"), QString());
    };
    cb.openEditGuildNicknameDialog = std::move(openEditNick);
    cb.selectGuild = std::move(selectGuildFn);
    cb.collapseAllCategories = [guildSidebar] {
        if (guildSidebar) guildSidebar->collapseAllCategories();
    };
    cb.expandAllCategories = [guildSidebar] {
        if (guildSidebar) guildSidebar->expandAllCategories();
    };
    cb.isHideMutedChannels = [guildSidebar](const QString &gId) {
        return guildSidebar ? guildSidebar->isHideMutedChannelsEnabled(gId) : false;
    };
    cb.setHideMutedChannels = [guildSidebar, syncSidebarFn](const QString &gId, bool hide) {
        if (guildSidebar) {
            guildSidebar->setHideMutedChannelsEnabled(gId, hide);
        }
        if (syncSidebarFn) syncSidebarFn();
    };
    Q_UNUSED(self);
    return cb;
}

void ChannelMainWindow::popupServerHeaderMenu(const QString &guildId, const QPoint &globalPos) {
    const auto cb = makeServerMenuCallbacks(
        this,
        _guildSidebar,
        [this](const QString &gId, const QString &cId, const QString &cName) { openInviteDialog(gId, cId, cName); },
        [this](const QString &gId, int tab) { openGuildSettingsDialog(gId, tab); },
        [this](const QString &gId, const QString &kind, const QString &parentCat) { openCreateChannelDialog(gId, kind, parentCat); },
        [this](const QString &gId) { openEditGuildNicknameDialog(gId); },
        [this](const QString &gId) { selectGuild(gId); },
        [this] { syncGuildSidebarAndWorkspaces(); });
    ChannelContextMenus::popupServerHeaderMenu(this, globalPos, guildId, _guildCatalog, cb);
}

void ChannelMainWindow::popupServerRailMenu(const QString &guildId, const QPoint &globalPos) {
    const auto cb = makeServerMenuCallbacks(
        this,
        _guildSidebar,
        [this](const QString &gId, const QString &cId, const QString &cName) { openInviteDialog(gId, cId, cName); },
        [this](const QString &gId, int tab) { openGuildSettingsDialog(gId, tab); },
        [this](const QString &gId, const QString &kind, const QString &parentCat) { openCreateChannelDialog(gId, kind, parentCat); },
        [this](const QString &gId) { openEditGuildNicknameDialog(gId); },
        [this](const QString &gId) { selectGuild(gId); },
        [this] { syncGuildSidebarAndWorkspaces(); });
    ChannelContextMenus::popupServerRailMenu(this, globalPos, guildId, _guildCatalog, cb);
}

void ChannelMainWindow::popupServerContextMenu(const QString &guildId, const QPoint &globalPos) {
    popupServerRailMenu(guildId, globalPos);
}

void ChannelMainWindow::popupCategoryContextMenu(
        const QString &guildId,
        const QString &categoryId,
        bool isBuiltin,
        bool isExpanded,
        const QPoint &globalPos) {
    ChannelMenuCallbacks cb;
    cb.openCreateChannelDialog = [this](const QString &gId, const QString &kind, const QString &parentCat) {
        openCreateChannelDialog(gId, kind, parentCat);
    };
    cb.openEditChannelDialog = [this](const QString &gId, const QString &cId) {
        openEditChannelDialog(gId, cId, 0);
    };
    cb.openEditChannelSettingsTab = [this](const QString &gId, const QString &cId, int tab) {
        openEditChannelDialog(gId, cId, tab);
    };
    cb.collapseAllCategories = [this] {
        if (_guildSidebar) _guildSidebar->collapseAllCategories();
    };
    cb.expandAllCategories = [this] {
        if (_guildSidebar) _guildSidebar->expandAllCategories();
    };
    cb.setCategoryExpanded = [this](const QString &catId, bool expanded) {
        if (!_guildSidebar || !_guildSidebar->treeModel() || !_guildSidebar->treeView()) return;
        const QModelIndex idx = _guildSidebar->treeModel()->findChannelIndex(catId);
        if (idx.isValid()) {
            _guildSidebar->treeView()->setExpanded(idx, expanded);
            _guildSidebar->treeView()->viewport()->update();
        }
    };
    ChannelContextMenus::popupCategoryMenu(
        this, globalPos, guildId, categoryId, isBuiltin, isExpanded, _guildCatalog, cb);
}

void ChannelMainWindow::popupChannelContextMenu(
        const QString &guildId,
        const QString &channelId,
        bool isVoice,
        const QPoint &globalPos) {
    ChannelMenuCallbacks cb;
    cb.joinVoiceChannel = [this](const QString &gId, const QString &vcId) {
        joinAndOpenVoiceStage(gId, vcId);
    };
    cb.openInviteDialog = [this](const QString &gId, const QString &cId, const QString &cName) {
        openInviteDialog(gId, cId, cName);
    };
    cb.openEditChannelDialog = [this](const QString &gId, const QString &cId) {
        openEditChannelDialog(gId, cId, 0);
    };
    cb.openEditChannelSettingsTab = [this](const QString &gId, const QString &cId, int tab) {
        openEditChannelDialog(gId, cId, tab);
    };
    cb.collapseAllCategories = [this] {
        if (_guildSidebar) _guildSidebar->collapseAllCategories();
    };
    cb.isVoiceChannelCollapsed = [this](const QString &cId) {
        return _guildSidebar ? _guildSidebar->isVoiceChannelCollapsed(cId) : false;
    };
    cb.setVoiceChannelCollapsed = [this](const QString &gId, const QString &cId, bool collapsed) {
        if (_guildSidebar) _guildSidebar->setVoiceChannelCollapsed(cId, collapsed);
        if (_guildCatalog) {
            OpenMeeting::SetGuildPrefRequest req;
            req.guildId = gId;
            req.channelId = cId;
            req.collapsed = collapsed;
            _guildCatalog->setGuildPreference(req);
        }
    };
    cb.locateMyActiveVoice = [this] {
        locateMyActiveVoiceChannel();
    };

    ChannelContextMenus::popupChannelMenu(
        this, globalPos, guildId, channelId, isVoice, _guildCatalog, _voiceSession, cb);
}

void ChannelMainWindow::popupMemberContextMenu(
        const QString &guildId,
        const QString &userId,
        const QString &displayName,
        const QString &voiceChannelId,
        const QPoint &globalPos) {
    ChannelMenuCallbacks cb;
    cb.mentionMemberInActiveChat = [this](const QString &uid, const QString &cleanName) {
        if (_primaryScope == PrimaryScope::Guild &&
            _guildStageLayout == GuildStageLayout::VoiceStageFig2 &&
            _voiceStageWorkspace) {
            _voiceStageWorkspace->insertMentionIntoVoiceChat(cleanName, uid);
        } else if (_textWorkspace) {
            _textWorkspace->insertMentionIntoComposer(cleanName, uid);
        }
    };
    cb.openDirectMessageWithPeer = [this](const QString &peerUserId) {
        switchToFriendsScope();
        _friendsWorkspace->openDmWithPeer(peerUserId);
    };
    cb.watchMemberStream = [this](const QString &gId, const QString &vcId, const QString &uId) {
        joinAndWatchMemberStream(gId, vcId, uId);
    };

    ChannelContextMenus::popupMemberMenu(
        this,
        globalPos,
        guildId,
        userId,
        displayName,
        voiceChannelId,
        _guildCatalog,
        _voiceSession,
        _contactCatalog,
        _callInvite,
        cb);
}

void ChannelMainWindow::showSelfAccountMenu(const QPoint &globalAnchor) {
    auto &session = OpenMeeting::SessionManager::instance();
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose, true);
    AppTheme::styleMenu(
        *menu,
        AppTheme::effectiveTheme() == AppTheme::Theme::Dark
            ? AppTheme::Tone::Dark
            : AppTheme::Tone::Light);

    const QString accountOrId = session.isLoggedIn()
        ? resolveChannelUserAccountOrId(session, _contactCatalog)
        : QString();
    const QString nick = session.nickname().trimmed();
    const QString displayName = nick.isEmpty() ? accountOrId : nick;
    const QString statusStr = !session.isLoggedIn()
        ? QCoreApplication::translate("MeetingUI", "Not Signed In")
        : QStringLiteral("%1 (%2)").arg(displayName, accountOrId);
    menu->addAction(statusStr)->setEnabled(false);
    menu->addSeparator();

    if (session.isLoggedIn() && !session.isGuestSession()) {
        auto *onlineAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Online"));
        onlineAct->setCheckable(true);
        onlineAct->setChecked(_selfManualPresence == OpenMeeting::PresenceStatus::Online);
        connect(onlineAct, &QAction::triggered, this, [this] {
            _selfManualPresence = OpenMeeting::PresenceStatus::Online;
            if (_presenceWatch) _presenceWatch->setManualStatus(OpenMeeting::PresenceStatus::Online);
            syncSelfIdentityAndAvatar();
        });

        auto *awayAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Away"));
        awayAct->setCheckable(true);
        awayAct->setChecked(_selfManualPresence == OpenMeeting::PresenceStatus::Away);
        connect(awayAct, &QAction::triggered, this, [this] {
            _selfManualPresence = OpenMeeting::PresenceStatus::Away;
            if (_presenceWatch) _presenceWatch->setManualStatus(OpenMeeting::PresenceStatus::Away);
            syncSelfIdentityAndAvatar();
        });

        menu->addSeparator();

        auto *copyIdAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Copy Account ID"));
        connect(copyIdAct, &QAction::triggered, this, [accountOrId] {
            if (auto *cb = QGuiApplication::clipboard()) {
                cb->setText(accountOrId);
            }
        });

        if (_contactCatalog) {
            auto *profileAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Profile..."));
            profileAct->setObjectName(QStringLiteral("channelPersonalProfile"));
            connect(profileAct, &QAction::triggered, this, [this] {
                if (!_contactCatalog) return;
                auto &sess = OpenMeeting::SessionManager::instance();
                const quint64 expectedGen = sess.authGeneration();
                const QPointer<ChannelMainWindow> self(this);
                ChannelUi::ScopedHeapDialog<MeetingUI::UserProfileDialog> dlg(
                    *_contactCatalog, sess, this);
                if (execTrackedWorkspaceModal(dlg.get()) == QDialog::Accepted && self &&
                    sess.isLoggedIn() && sess.authGeneration() == expectedGen) {
                    syncSelfIdentityAndAvatar();
                }
            }, Qt::QueuedConnection);
        }

        const int count = session.activeSessions().size();
        auto *devicesAction = menu->addAction(
            count > 0
                ? QCoreApplication::translate("MeetingUI", "Signed-in Devices (%1)...").arg(count)
                : QCoreApplication::translate("MeetingUI", "Signed-in Devices..."));
        devicesAction->setObjectName(QStringLiteral("channelSignedInDevices"));
        connect(devicesAction, &QAction::triggered, this, [this] {
            openActiveSessionsDialog();
        }, Qt::QueuedConnection);
        menu->addSeparator();
    }

    auto *settingsAction = menu->addAction(QCoreApplication::translate("MeetingUI", "Settings..."));
    connect(settingsAction, &QAction::triggered, this, [this] {
        openSettingsAtPage(static_cast<int>(SettingsDialog::Page::General), this);
    }, Qt::QueuedConnection);

    menu->addSeparator();
    auto *logoutAction = menu->addAction(QCoreApplication::translate("MeetingUI", "Sign Out"));
    connect(logoutAction, &QAction::triggered, this, [this] {
        handleUserLogout();
    }, Qt::QueuedConnection);

    menu->popup(globalAnchor);
}

// ---------------------------------------------------------------------------
// Native Frameless Window, Geometry, Theme & Settings Lifecycle
// ---------------------------------------------------------------------------

void ChannelMainWindow::setupNativeWindow() {
#if defined(Q_OS_WIN)
    _handle = testAttribute(Qt::WA_WState_Created)
        ? reinterpret_cast<HWND>(internalWinId())
        : nullptr;
#endif
}

void ChannelMainWindow::layoutWorkspace() {
    const auto body = contentsRect();
    const int w = body.width();
    const int h = body.height();
    const int borderInset = (isMaximized() || isFullScreen()) ? 0 : 1;
    const bool squareBorder = property("framelessSquareBorder").toBool();
    const int headerInset = squareBorder ? borderInset : 0;

    if (_headerBar) {
        _headerBar->setGeometry(
            body.x() + headerInset,
            body.y() + headerInset,
            std::max(0, w - headerInset * 2),
            std::max(0, kHeaderHeight - headerInset));
        _headerBar->update();
    }

    const int bodyTop = body.y() + kHeaderHeight;
    const int bodyH = std::max(0, body.y() + h - bodyTop - borderInset);
    if (_workspaceHost) {
        _workspaceHost->setGeometry(
            body.x() + borderInset,
            bodyTop,
            std::max(0, w - borderInset * 2),
            bodyH);
    }
    if (_backdrop) {
        _backdrop->setEffectState(Cohavora::Effects::State::Idle);
        _backdrop->syncLayout();
    }
}

bool ChannelMainWindow::isTitleBarDragPosition(const QPoint &pos) const {
    if (!contentsRect().contains(pos) || pos.y() >= contentsRect().top() + kHeaderHeight) {
        return false;
    }
    QWidget *hit = childAt(pos);
    while (hit && hit != this) {
        if (hit == _windowControls ||
            qobject_cast<QAbstractButton *>(hit) ||
            qobject_cast<QLineEdit *>(hit)) {
            return false;
        }
        hit = hit->parentWidget();
    }
    return true;
}

void ChannelMainWindow::refreshThemeVisuals() {
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = devicePixelRatioF();

    syncSettingsRestartIndicator();
    syncRailAndInboxBadges();
    syncSelfIdentityAndAvatar();

    if (_headerBar) {
        _headerBar->setStyleSheet(QStringLiteral(
            "QWidget#channelHeaderBar { background: transparent; border: none; }"));
        _headerBar->update();
    }
    if (_brandMark) _brandMark->update();
    if (_brandTitleLabel) {
        _brandTitleLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent; letter-spacing: 0.6px;")
                .arg(pal.textPrimary.name()));
    }
    if (_copilotButton) {
        _copilotButton->setIcon(QIcon(_icons.pixmap(
            ChannelUi::Glyph::CopilotSparkle,
            16,
            _copilotVisible ? pal.lime : pal.textSecondary,
            dpr)));
    }
    if (_channelTreeHost) {
        _channelTreeHost->setStyleSheet(QStringLiteral(
            "QFrame#channelTreePaneHost { background: %1; border-right: 1px solid %2; }")
            .arg(ChannelUi::qss(pal.sidebarBg), ChannelUi::qss(pal.borderSubtle)));
    }
    if (_backdrop) {
        _backdrop->syncLayout();
    }
    if (_guildRailView) _guildRailView->refreshTheme();
    if (_friendsSidebar) _friendsSidebar->refreshTheme();
    if (_guildSidebar) _guildSidebar->refreshTheme();
    if (_voiceConsole) _voiceConsole->refreshTheme();
    if (_friendsWorkspace) _friendsWorkspace->refreshTheme();
    if (_textWorkspace) _textWorkspace->refreshTheme();
    if (_voiceStageWorkspace) _voiceStageWorkspace->refreshTheme();
    if (_windowControls) _windowControls->update();
    if (_guildRailHost) repolishChannelWidget(_guildRailHost);
    if (_stageContentHost) repolishChannelWidget(_stageContentHost);
    update();
}

void ChannelMainWindow::retranslateUi() {
    if (_brandTitleLabel) {
        _brandTitleLabel->setText(AppBranding::name().toUpper());
    }
    if (_copilotButton) {
        _copilotButton->setToolTip(QCoreApplication::translate("MeetingUI", "AI Copilot Sidebar"));
        _copilotButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "Toggle AI Copilot Sidebar"));
    }
    if (_inboxButton) {
        _inboxButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "Inbox"));
    }
    if (_guildRailHost) {
        _guildRailHost->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server and Direct Messages Navigation Rail"));
    }
    if (_channelTreeHost) {
        _channelTreeHost->setAccessibleName(QCoreApplication::translate("MeetingUI", "Channel Sidebar and Voice Console"));
    }
    if (_stageContentHost) {
        _stageContentHost->setAccessibleName(QCoreApplication::translate("MeetingUI", "Channel Main Workspace"));
    }
    if (_guildRailView) _guildRailView->retranslateUi();
    if (_friendsSidebar) _friendsSidebar->retranslateUi();
    if (_guildSidebar) _guildSidebar->retranslateUi();
    if (_voiceConsole) _voiceConsole->retranslateUi();
    if (_friendsWorkspace) _friendsWorkspace->retranslateUi();
    if (_textWorkspace) _textWorkspace->retranslateUi();
    if (_voiceStageWorkspace) _voiceStageWorkspace->retranslateUi();
    syncSettingsRestartIndicator();
    syncRailAndInboxBadges();
    syncSelfIdentityAndAvatar();
    update();
}

void ChannelMainWindow::openSettingsAtPage(int pageIndex, QWidget *dialogParent, int subTabIndex) {
    const auto targetPage = static_cast<SettingsDialog::Page>(pageIndex);
    if (_settingsDialog) {
        _settingsDialog->showPage(targetPage);
        if (subTabIndex >= 0) {
            _settingsDialog->setCopilotSubTab(subTabIndex);
        }
        if (_settingsDialog->isMinimized()) {
            _settingsDialog->showNormal();
        }
        _settingsDialog->show();
        _settingsDialog->raise();
        _settingsDialog->activateWindow();
        return;
    }
    const auto clickedAt = CameraDeviceDiscovery::Clock::now();
    auto *dialog = new SettingsDialog(OpenMeeting::SessionManager::instance(), nullptr, clickedAt);
    dialog->setAgentCoordinator(_agentCoordinator.get());
    dialog->setAttribute(Qt::WA_DeleteOnClose, true);
    dialog->setAttribute(Qt::WA_QuitOnClose, false);
    dialog->setModal(false);
    dialog->setWindowModality(Qt::NonModal);
    _settingsDialog = dialog;
    dialog->showPage(targetPage);
    if (subTabIndex >= 0) {
        dialog->setCopilotSubTab(subTabIndex);
    }

    connect(dialog, &SettingsDialog::diagnosticConsoleRequested, this, [] {
        MeetingLogConsoleWindow::Instance().show();
        MeetingLogConsoleWindow::Instance().raise();
        MeetingLogConsoleWindow::Instance().activateWindow();
    });
    connect(dialog, &SettingsDialog::installerStarted, this, [this] {
        enableInstallerQuitBypass();
    });
    connect(dialog, &SettingsDialog::restartApplicationRequested, this, [this] {
        requestWorkspaceModeRestart();
    });
    connect(dialog, &QDialog::finished, this, [this](int) {
        syncSelfIdentityAndAvatar();
        syncSettingsRestartIndicator();
    });

    QWidget *anchor = (dialogParent && dialogParent->isVisible())
        ? dialogParent->window()
        : (isVisible() ? this : nullptr);
    if (anchor) {
        const QRect anchorGeo = anchor->frameGeometry();
        QPoint targetPos = anchorGeo.center() - QPoint(dialog->width() / 2, dialog->height() / 2);
        QScreen *scr = anchor->screen() ? anchor->screen() : QGuiApplication::primaryScreen();
        if (scr) {
            const QRect avail = scr->availableGeometry();
            const int maxX = std::max(avail.left(), avail.right() - dialog->width() + 1);
            const int maxY = std::max(avail.top(), avail.bottom() - dialog->height() + 1);
            targetPos.setX(std::clamp(targetPos.x(), avail.left(), maxX));
            targetPos.setY(std::clamp(targetPos.y(), avail.top(), maxY));
        }
        dialog->move(targetPos);
    }
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void ChannelMainWindow::closeSettingsDialog() {
    if (!_settingsDialog) {
        return;
    }
    QPointer<SettingsDialog> dlg = _settingsDialog;
    _settingsDialog = nullptr;
    disconnect(dlg, nullptr, this, nullptr);
    dlg->dismissOwnedPopupsAndModals();
    dlg->reject();
    if (dlg) {
        dlg->deleteLater();
    }
}

void ChannelMainWindow::requestWorkspaceModeRestart() {
    const bool inVoice = _voiceSession && _voiceSession->isInVoiceChannel();
    if (!inVoice) {
        prepareForQuit();
        if (_restartRequestedHandler) {
            _restartRequestedHandler();
        } else if (_quitRequestedHandler) {
            _quitRequestedHandler();
        } else {
            close();
        }
        return;
    }

    if (_restartConfirmBox) {
        if (_restartConfirmBox->isMinimized()) {
            _restartConfirmBox->showNormal();
        }
        _restartConfirmBox->raise();
        _restartConfirmBox->activateWindow();
        return;
    }

    const QPointer<QWidget> prevFocus = focusWidget();
    const QString title = QCoreApplication::translate("MeetingUI", "Switch to Meeting Mode");
    const QString body = QCoreApplication::translate(
        "MeetingUI",
        "Leave the current voice channel and restart immediately to switch to Meeting Mode?");
    QWidget *modalParent = _settingsDialog && _settingsDialog->isVisible()
        ? static_cast<QWidget *>(_settingsDialog.data())
        : static_cast<QWidget *>(this);
    auto *box = new QMessageBox(QMessageBox::Question, title, body, QMessageBox::NoButton, modalParent);
    box->setObjectName(QStringLiteral("workspaceModeRestartConfirmation"));
    box->setAttribute(Qt::WA_DeleteOnClose, true);
    box->setWindowModality(Qt::WindowModal);
    box->setTextFormat(Qt::PlainText);
    box->setAccessibleName(body);
    box->setAccessibleDescription(body);
    const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
        ? AppTheme::Tone::Dark
        : AppTheme::Tone::Light;
    AppTheme::setTone(*box, tone);
    auto *cancelBtn = box->addButton(
        QCoreApplication::translate("MeetingUI", "Cancel"), QMessageBox::RejectRole);
    cancelBtn->setObjectName(QStringLiteral("workspaceRestartCancel"));
    auto *restartBtn = box->addButton(
        QCoreApplication::translate("MeetingUI", "Leave & Restart"), QMessageBox::DestructiveRole);
    restartBtn->setObjectName(QStringLiteral("workspaceRestartConfirm"));
    box->setDefaultButton(cancelBtn);
    box->setEscapeButton(cancelBtn);
    _restartConfirmBox = box;
    ChannelUi::registerTrackedModal(box);

    QPointer<ChannelMainWindow> self(this);
    QPointer<QMessageBox> boxGuard(box);
    connect(box, &QMessageBox::finished, this, [self, boxGuard, restartBtn, prevFocus](int) {
        if (!self) return;
        if (self->_restartConfirmBox == boxGuard) {
            self->_restartConfirmBox = nullptr;
        }
        if (boxGuard && boxGuard->clickedButton() == restartBtn) {
            self->prepareForQuit();
            if (self->_restartRequestedHandler) {
                self->_restartRequestedHandler();
            } else if (self->_quitRequestedHandler) {
                self->_quitRequestedHandler();
            } else {
                self->close();
            }
            return;
        }
        if (prevFocus && prevFocus->isVisible() && prevFocus->isEnabled()) {
            prevFocus->setFocus(Qt::OtherFocusReason);
        }
    });
    box->open();
}

void ChannelMainWindow::openActiveSessionsDialog() {
    auto &session = OpenMeeting::SessionManager::instance();
    if (!session.isLoggedIn() || session.isGuestSession()) {
        return;
    }
    const quint64 expectedGen = session.authGeneration();
    const QPointer<ChannelMainWindow> self(this);
    ChannelUi::ScopedHeapDialog<MeetingUI::ActiveSessionsDialog> dlg(session, this);
    if (execTrackedWorkspaceModal(dlg.get()) == QDialog::Accepted && self &&
        session.isLoggedIn() && session.authGeneration() == expectedGen) {
        syncSelfIdentityAndAvatar();
    }
}

void ChannelMainWindow::requestUserClose() {
    if (_forceQuit || _closeConfirmed || _sessionEndPending) {
        close();
        return;
    }
    const auto &prefs = OpenMeeting::SessionManager::instance().mediaPreferences();
    if (OpenMeeting::SessionManager::instance().isLoggedIn() && !prefs.quitOnMainWindowClose) {
        close();
        return;
    }
    confirmMainWindowClose();
}

void ChannelMainWindow::confirmMainWindowClose() {
    if (_closeConfirmBox) {
        if (_closeConfirmBox->isMinimized()) {
            _closeConfirmBox->showNormal();
        }
        _closeConfirmBox->raise();
        _closeConfirmBox->activateWindow();
        return;
    }
    const QPointer<QWidget> prevFocus = focusWidget();
    const bool inVoice = _voiceSession && _voiceSession->isInVoiceChannel();
    const QString title = QCoreApplication::translate("MeetingUI", "Quit %1").arg(AppBranding::name());
    const QString body = inVoice
        ? QCoreApplication::translate("MeetingUI", "You are currently connected to a voice channel. Are you sure you want to quit %1?").arg(AppBranding::name())
        : QCoreApplication::translate("MeetingUI", "Are you sure you want to quit %1?").arg(AppBranding::name());
    auto *box = new QMessageBox(QMessageBox::Question, title, body, QMessageBox::NoButton, this);
    box->setObjectName(QStringLiteral("channelCloseConfirmation"));
    box->setAttribute(Qt::WA_DeleteOnClose, true);
    box->setWindowModality(Qt::WindowModal);
    box->setTextFormat(Qt::PlainText);
    box->setAccessibleName(body);
    box->setAccessibleDescription(body);
    const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
        ? AppTheme::Tone::Dark
        : AppTheme::Tone::Light;
    AppTheme::setTone(*box, tone);
    auto *cancelBtn = box->addButton(
        QCoreApplication::translate("MeetingUI", "Cancel"), QMessageBox::RejectRole);
    cancelBtn->setObjectName(QStringLiteral("channelCloseCancel"));
    auto *quitBtn = box->addButton(
        QCoreApplication::translate("MeetingUI", "Quit"), QMessageBox::DestructiveRole);
    quitBtn->setObjectName(QStringLiteral("channelCloseConfirm"));
    box->setDefaultButton(cancelBtn);
    box->setEscapeButton(cancelBtn);
    _closeConfirmBox = box;
    ChannelUi::registerTrackedModal(box);

    QPointer<ChannelMainWindow> self(this);
    QPointer<QMessageBox> boxGuard(box);
    connect(box, &QMessageBox::finished, this, [self, boxGuard, quitBtn, prevFocus](int) {
        if (!self) return;
        if (self->_closeConfirmBox == boxGuard) {
            self->_closeConfirmBox = nullptr;
        }
        if (boxGuard && boxGuard->clickedButton() == quitBtn) {
            self->_closeConfirmed = true;
            if (self->_quitRequestedHandler) {
                self->prepareForQuit();
                self->_quitRequestedHandler();
            } else {
                self->close();
            }
            return;
        }
        if (prevFocus && self->isVisible() &&
            (prevFocus == self.data() || self->isAncestorOf(prevFocus)) &&
            prevFocus->isVisible() && prevFocus->isEnabled()) {
            prevFocus->setFocus(Qt::OtherFocusReason);
        }
    });
    box->open();
}

void ChannelMainWindow::dismissIncomingCallUi() {
    if (!_activeIncomingCallNotificationId.isEmpty() && _trayController) {
        _trayController->dismissNotification(_activeIncomingCallNotificationId);
        _activeIncomingCallNotificationId.clear();
    }
    if (_incomingCallWindow) {
        _incomingCallWindow->dismiss();
    }
}

void ChannelMainWindow::hideLogConsole() {
    const auto topLevelWidgets = QApplication::topLevelWidgets();
    for (QWidget *widget : topLevelWidgets) {
        if (auto *console = qobject_cast<MeetingLogConsoleWindow *>(widget)) {
            console->hide();
        }
    }
}

void ChannelMainWindow::handleUserLogout() {
    if (_sessionInvalidationDialogActive || _reauthLoginDialog) return;
    _sessionInvalidationDialogActive = true;
    const QPointer<ChannelMainWindow> self(this);
    const auto reset = qScopeGuard([self] {
        if (self) self->_sessionInvalidationDialogActive = false;
    });
    _minimizedToTray = false;
    clearPendingVoiceJoin();
    clearPendingDirectCall();
    retireGameOverlay();
    dismissActiveWorkspaceModals();
    if (_closeConfirmBox) {
        _closeConfirmBox->reject();
    }
    if (_restartConfirmBox) {
        _restartConfirmBox->reject();
    }
    closeSettingsDialog();
    if (_voiceSession && _voiceSession->isInVoiceChannel()) {
        _voiceSession->leaveVoiceChannel(true);
    }
    hideLogConsole();
    OpenMeeting::SessionManager::instance().logout();
    if (!self || _forceQuit) {
        return;
    }
    showLoginDialog();
}

void ChannelMainWindow::showLoginDialog() {
    dismissActiveWorkspaceModals();
    if (_closeConfirmBox) {
        _closeConfirmBox->reject();
    }
    if (_restartConfirmBox) {
        _restartConfirmBox->reject();
    }
    closeSettingsDialog();
    hide();
    if (OpenMeeting::SessionManager::instance().isLoggedIn()) {
        syncSelfIdentityAndAvatar();
        startRealtimeSyncForSession();
        show();
        raise();
        activateWindow();
        return;
    }
    if (_reauthLoginDialog) {
        _reauthLoginDialog->show();
        _reauthLoginDialog->raise();
        _reauthLoginDialog->activateWindow();
        return;
    }

    auto *loginDlg = new LoginDialog(OpenMeeting::SessionManager::instance());
    loginDlg->setAttribute(Qt::WA_DeleteOnClose);
    _reauthLoginDialog = loginDlg;
    connect(loginDlg, &QDialog::accepted, this, [this] {
        _reauthLoginDialog = nullptr;
        if (OpenMeeting::SessionManager::instance().isLoggedIn()) {
            syncSelfIdentityAndAvatar();
            startRealtimeSyncForSession();
            show();
            raise();
            activateWindow();
            return;
        }
        const QPointer<ChannelMainWindow> self(this);
        ChannelUi::showThemedNoticeBox(
            nullptr,
            QMessageBox::Warning,
            QCoreApplication::translate("MeetingUI", "Sign-In Incomplete"),
            QCoreApplication::translate("MeetingUI", "The login session has not been established. Please sign in again."),
            QStringLiteral("channelLoginIncompleteNotice"));
        if (!self || self->_forceQuit) {
            return;
        }
        QTimer::singleShot(0, this, [this] {
            if (!_forceQuit) {
                showLoginDialog();
            }
        });
    });
    connect(loginDlg, &QDialog::rejected, this, [this] {
        _reauthLoginDialog = nullptr;
        if (_forceQuit) {
            return;
        }
        close();
        if (!_minimizedToTray && _quitRequestedHandler) {
            _quitRequestedHandler();
        }
    });
    loginDlg->open();
}

void ChannelMainWindow::onSessionInvalidated(OpenMeeting::SessionInvalidationReason reason) {
    if (_sessionInvalidationDialogActive ||
        _reauthLoginDialog ||
        _forceQuit ||
        OpenMeeting::SessionManager::instance().isLoggedIn()) {
        return;
    }
    _sessionInvalidationDialogActive = true;
    _minimizedToTray = false;
    clearPendingVoiceJoin();
    clearPendingDirectCall();
    retireGameOverlay();
    dismissActiveWorkspaceModals();
    if (_closeConfirmBox) {
        _closeConfirmBox->reject();
    }
    if (_restartConfirmBox) {
        _restartConfirmBox->reject();
    }
    closeSettingsDialog();
    stopRealtimeSync();
    hide();
    hideLogConsole();

    QString title = QCoreApplication::translate("MeetingUI", "Session Expired");
    QString body = QCoreApplication::translate("MeetingUI", "Your sign-in session has expired. Please sign in again.");
    if (reason == OpenMeeting::SessionInvalidationReason::DuplicatedLogin) {
        title = QCoreApplication::translate("MeetingUI", "Signed In on Another Device");
        body = QCoreApplication::translate("MeetingUI", "Your account was signed in on another device, and this client has been signed out.");
    } else if (reason == OpenMeeting::SessionInvalidationReason::PasswordChanged) {
        title = QCoreApplication::translate("MeetingUI", "Password Changed");
        body = QCoreApplication::translate("MeetingUI", "Your account password was changed. Please sign in with your new password.");
    } else if (reason == OpenMeeting::SessionInvalidationReason::AccountDisabled) {
        title = QCoreApplication::translate("MeetingUI", "Account Disabled");
        body = QCoreApplication::translate("MeetingUI", "This account has been disabled by an administrator.");
    } else if (reason == OpenMeeting::SessionInvalidationReason::TokenRevoked) {
        title = QCoreApplication::translate("MeetingUI", "Device Signed Out");
        body = QCoreApplication::translate("MeetingUI", "The login session on this device has been revoked. Please sign in again.");
    }

    const QPointer<ChannelMainWindow> self(this);
    auto presentNoticeAndLogin = std::make_shared<std::function<void()>>();
    std::weak_ptr<std::function<void()>> weakPresent = presentNoticeAndLogin;
    *presentNoticeAndLogin = [self, title, body, weakPresent]() {
        if (!self) {
            return;
        }
        if (self->_forceQuit || self->_reauthLoginDialog ||
            OpenMeeting::SessionManager::instance().isLoggedIn()) {
            self->_sessionInvalidationDialogActive = false;
            return;
        }
        const auto *curThread = QThread::currentThread();
        if (curThread && curThread->loopLevel() > 1) {
            if (QWidget *popup = QApplication::activePopupWidget()) {
                popup->close();
            }
            self->dismissActiveWorkspaceModals();
            if (QWidget *modal = QApplication::activeModalWidget()) {
                if (auto *dlg = qobject_cast<QDialog *>(modal)) {
                    dlg->reject();
                } else {
                    modal->close();
                }
            }
            if (auto locked = weakPresent.lock()) {
                QTimer::singleShot(20, self.data(), [locked] { (*locked)(); });
            } else {
                self->_sessionInvalidationDialogActive = false;
            }
            return;
        }
        const auto reset = qScopeGuard([self] {
            if (self) self->_sessionInvalidationDialogActive = false;
        });
        ChannelUi::showThemedNoticeBox(
            nullptr,
            QMessageBox::Warning,
            title,
            body,
            QStringLiteral("channelSessionInvalidatedNotice"));
        if (!self || self->_forceQuit) {
            return;
        }
        self->showLoginDialog();
    };
    (*presentNoticeAndLogin)();
}

void ChannelMainWindow::showEvent(QShowEvent *e) {
    Ui::RpWidget::showEvent(e);
    _minimizedToTray = false;
    if (_trayController) {
        _trayController->setTrayVisible(true);
    }
    setupNativeWindow();
    syncActiveTextChannelViewedState();
    syncAllChannelViews();
    syncSettingsRestartIndicator();
    if (_textWorkspace && _textWorkspace->isVisible() && _channelChat) {
        _channelChat->acknowledgeActiveChannelRead();
    }
    layoutWorkspace();
}

void ChannelMainWindow::hideEvent(QHideEvent *e) {
    Ui::RpWidget::hideEvent(e);
    syncActiveTextChannelViewedState();
}

void ChannelMainWindow::closeEvent(QCloseEvent *e) {
    const auto &prefs = OpenMeeting::SessionManager::instance().mediaPreferences();
    if (!_forceQuit &&
        !_closeConfirmed &&
        !_sessionEndPending &&
        OpenMeeting::SessionManager::instance().isLoggedIn() &&
        !prefs.quitOnMainWindowClose) {
        initSystemTray();
        if (!_trayController || !_trayController->setTrayVisible(true)) {
            _minimizedToTray = false;
            e->ignore();
            confirmMainWindowClose();
            return;
        }
        _minimizedToTray = true;
        if (!_trayMinimizedTipShown) {
            _trayMinimizedTipShown = true;
            Platform::DesktopNotificationRequest req;
            req.id = QStringLiteral("tray-minimized");
            req.title = AppBranding::name();
            req.body = QCoreApplication::translate(
                "MeetingUI",
                "Cohavora has been minimized to the system tray and will remain connected for voice channels and notifications.");
            req.category = Platform::DesktopNotificationCategory::Generic;
            req.timeoutMs = 4000;
            _trayController->notify(req);
        }
        e->ignore();
        hide();
        return;
    }
    if (e && e->spontaneous() && !_forceQuit && !_closeConfirmed && !_sessionEndPending &&
        !_skipSpontaneousCloseConfirmation && isVisible() &&
        !QCoreApplication::closingDown()) {
        e->ignore();
        confirmMainWindowClose();
        return;
    }
    _minimizedToTray = false;
    _closeConfirmed = false;
    clearPendingVoiceJoin();
    clearPendingDirectCall();
    retireGameOverlay();
    dismissActiveWorkspaceModals();
    if (_closeConfirmBox) {
        _closeConfirmBox->reject();
    }
    if (_restartConfirmBox) {
        _restartConfirmBox->reject();
    }
    closeSettingsDialog();
    if (_voiceSession && _voiceSession->isInVoiceChannel()) {
        _voiceSession->leaveVoiceChannel(true);
    }
    if (_eventStream) {
        _eventStream->stop();
    }
    dismissIncomingCallUi();
    if (_outgoingCallOverlay) {
        _outgoingCallOverlay->dismiss();
    }
    hideLogConsole();
    if (_trayController) {
        _trayController->setTrayVisible(false);
    }
    Ui::RpWidget::closeEvent(e);
}

void ChannelMainWindow::resizeEvent(QResizeEvent *e) {
    Q_UNUSED(e);
    layoutWorkspace();
}

void ChannelMainWindow::changeEvent(QEvent *e) {
    Ui::RpWidget::changeEvent(e);
    if (e->type() == QEvent::WindowStateChange) {
        if (_windowControls) {
            _windowControls->setMaximized(isMaximized() || isFullScreen());
        }
        syncActiveTextChannelViewedState();
        if (!isMinimized() && _textWorkspace && _textWorkspace->isVisible() && _channelChat) {
            _textWorkspace->syncChannelHeaderAndMessages();
            _channelChat->acknowledgeActiveChannelRead();
        }
        layoutWorkspace();
        update();
    } else if (e->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
}

void ChannelMainWindow::paintEvent(QPaintEvent *e) {
    Q_UNUSED(e);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const auto body = contentsRect();
    const int w = body.width();
    const int h = body.height();
    const bool squareFallback = property("framelessSquareBorder").toBool();
    const bool nativeOpaque = property("nativeOpaqueFrameless").toBool() ||
        !testAttribute(Qt::WA_TranslucentBackground);
    const int radius = (isMaximized() || isFullScreen() || squareFallback || nativeOpaque)
        ? 0
        : kWindowCornerRadius;
    const auto gp = Style::resolveGlassPalette();

    p.translate(body.topLeft());
    QPainterPath windowPath;
    if (radius > 0) {
        windowPath.addRoundedRect(QRectF(0, 0, w, h), radius, radius);
        p.fillPath(windowPath, gp.windowRoot);
    } else {
        p.fillRect(QRect(0, 0, w, h), gp.windowRoot);
    }

    const bool paintFallbackHeader =
        (AppTheme::visualMode() == AppTheme::VisualMode::Simple) ||
        AppTheme::isHighContrastActive() ||
        !AppTheme::animationsEnabled();
    if (paintFallbackHeader) {
        const int borderInset = (isMaximized() || isFullScreen()) ? 0 : 1;
        const int railSeamX = std::min(w, borderInset + kGuildRailWidth - 1);
        p.save();
        if (radius > 0) {
            p.setClipPath(windowPath);
        }
        p.fillRect(QRect(0, 0, w, kHeaderHeight), gp.headerBar);
        p.setPen(gp.borderSubtle);
        if (railSeamX < w) {
            p.drawLine(railSeamX, kHeaderHeight - 1, w, kHeaderHeight - 1);
        }
        p.restore();
    }

    if (radius > 0) {
        p.setPen(QPen(gp.border, 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(0.5, 0.5, w - 1.0, h - 1.0), radius, radius);
    } else if (squareFallback && !isMaximized() && !isFullScreen()) {
        p.setPen(QPen(gp.border, 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(0.5, 0.5, w - 1.0, h - 1.0));
    }
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
bool ChannelMainWindow::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
#else
bool ChannelMainWindow::nativeEvent(const QByteArray &eventType, void *message, long *result)
#endif
{
#if defined(Q_OS_WIN)
    auto *msg = reinterpret_cast<MSG *>(message);
    if (!msg) {
        return Ui::RpWidget::nativeEvent(eventType, message, result);
    }
    if (msg->hwnd) {
        _handle = msg->hwnd;
    }

    switch (msg->message) {
    case WM_QUERYENDSESSION: {
        setSessionEndPending(true);
    } break;

    case WM_ENDSESSION: {
        if (msg->wParam != FALSE) {
            prepareForQuit();
        } else {
            setSessionEndPending(false);
        }
    } break;
    }
#endif
    // Never swallow WM_DESTROY so ScopedUiaWindowCleanup disconnects providers cleanly.
    return Ui::RpWidget::nativeEvent(eventType, message, result);
}

} // namespace MeetingUI
