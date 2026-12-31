// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/screen_share_session.h"
#include "src/net/guild_types.h"
#include "src/ui/channel/channel_ui_palette.h"
#include "src/ui/window/app_dialog.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QPoint>
#include <QtCore/QPointer>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QFrame>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QStackedWidget>
#include <QtWidgets/QStyledItemDelegate>

#include <functional>
#include <optional>
#include <vector>

namespace OpenMeeting {
class ChannelChatController;
class ChannelVoiceSessionController;
class ContactCatalogController;
class DirectMessageController;
class GuildCatalogController;
class PresenceWatchController;
} // namespace OpenMeeting

namespace MeetingUI {

// 1. Create or Edit Text/Voice Channel or Category Dialog
class CreateOrEditChannelDialog final : public MeetingUI::Window::AppDialog {
    Q_OBJECT
public:
    CreateOrEditChannelDialog(OpenMeeting::GuildCatalogController *guildCatalog,
                              const QString &guildId,
                              const QString &channelKind,
                              const QString &parentCategoryId,
                              const OpenMeeting::GuildChannel *existingChannel = nullptr,
                              QWidget *parent = nullptr);

private:
    void applyTheme();
    void syncDialogHeightForKind(const QString &kind);
    void submit();

    OpenMeeting::GuildCatalogController *_guildCatalog = nullptr;
    QString _guildId;
    QString _channelId;
    QString _parentCategoryId;
    bool _editMode = false;

    QComboBox *_kindCombo = nullptr;
    QLineEdit *_nameEdit = nullptr;
    QLabel *_topicLabel = nullptr;
    QLineEdit *_topicEdit = nullptr;
    QWidget *_voiceFieldsHost = nullptr;
    QSpinBox *_userLimitSpin = nullptr;
    QComboBox *_bitrateCombo = nullptr;
    QLabel *_exposeVoicePresenceHintLabel = nullptr;
    QAbstractButton *_exposeVoicePresenceSwitch = nullptr;
    QLabel *_passwordLabel = nullptr;
    QLineEdit *_passwordEdit = nullptr;
    QLabel *_errorLabel = nullptr;
    QPushButton *_submitBtn = nullptr;
};

// 1a. KOOK-Style Two-Column Channel / Category Settings Dialog (100% MVD)
enum class ChannelSettingsTab : int {
    Overview = 0,
    Permissions = 1,
};

class ChannelSettingsDialog final : public MeetingUI::Window::AppDialog {
    Q_OBJECT
public:
    ChannelSettingsDialog(OpenMeeting::GuildCatalogController *guildCatalog,
                          const QString &guildId,
                          const QString &channelId,
                          int initialTab = static_cast<int>(ChannelSettingsTab::Overview),
                          QWidget *parent = nullptr);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QWidget *buildOverviewPage();
    QWidget *buildPermissionsPage();
    void applyTheme();
    void selectTab(ChannelSettingsTab tab);
    void syncFromCatalog();
    void saveOverviewChanges(bool closeOnSuccess);
    void saveOverwritesImmediate();
    void openAddPermissionTargetMenu();
    void confirmDeleteChannelOrCategory();
    bool isOverviewDirty() const;

    OpenMeeting::GuildCatalogController *_guildCatalog = nullptr;
    QString _guildId;
    QString _channelId;
    QString _channelKind;
    bool _isCategory = false;
    bool _isVoice = false;
    bool _initiallyLocked = false;
    bool _canManageGeneral = false;
    bool _canManagePerms = false;
    bool _canDelete = false;
    bool _syncingControls = false;
    ChannelSettingsTab _currentTab = ChannelSettingsTab::Overview;

    QString _savedName;
    QString _savedTopic;
    int _savedUserLimit = 0;
    int _savedBitrateKbps = 64;
    bool _savedDefaultCollapsed = false;
    bool _savedExposeVoicePresence = false;

    QListView *_navView = nullptr;
    QStackedWidget *_stack = nullptr;
    QHash<int, int> _tabToPageIndex;

    // Overview page widgets
    QFrame *_generalCard = nullptr;
    QLineEdit *_nameEdit = nullptr;
    QLineEdit *_topicEdit = nullptr;
    QSpinBox *_userLimitSpin = nullptr;
    QComboBox *_bitrateCombo = nullptr;
    QAbstractButton *_exposeVoicePresenceSwitch = nullptr;
    QAbstractButton *_defaultCollapsedSwitch = nullptr;
    QAbstractButton *_lockSwitch = nullptr;
    QWidget *_passwordRowHost = nullptr;
    QLineEdit *_passwordEdit = nullptr;
    QPushButton *_togglePwdVisBtn = nullptr;
    QPushButton *_saveOverviewBtn = nullptr;
    QLabel *_overviewStatusLbl = nullptr;

    // Role Permissions page widgets (100% MVD)
    QFrame *_permOuterCard = nullptr;
    QPushButton *_addTargetBtn = nullptr;
    QListView *_permTargetsView = nullptr;
    QListView *_permItemsView = nullptr;
    QLabel *_permStatusLbl = nullptr;
    std::vector<OpenMeeting::ChannelPermOverwrite> _workingOverwrites;
    QString _selectedTargetType = QStringLiteral("everyone");
    QString _selectedTargetId = QStringLiteral("everyone");
};

// 1d. Channel Password Entry Dialog (for ordinary members entering a locked channel)
class ChannelPasswordDialog final : public MeetingUI::Window::AppDialog {
    Q_OBJECT
public:
    using VerifyCallback = std::function<void(
        const QString &password,
        std::function<void(bool ok, const QString &errorMessage)>)>;

    ChannelPasswordDialog(const QString &channelName,
                          VerifyCallback verifyCallback,
                          QWidget *parent = nullptr);

    QString enteredPassword() const;

private:
    void applyTheme();
    void submitPassword();

    VerifyCallback _verifyCallback;
    QLabel *_promptLabel = nullptr;
    QLineEdit *_passwordEdit = nullptr;
    QPushButton *_toggleVisBtn = nullptr;
    QLabel *_errorLabel = nullptr;
    QPushButton *_submitBtn = nullptr;
    QPushButton *_cancelBtn = nullptr;
};

// 1b. Per-Server Nickname Dialog ("我的服务器内昵称")
class EditGuildNicknameDialog final : public MeetingUI::Window::AppDialog {
    Q_OBJECT
public:
    EditGuildNicknameDialog(OpenMeeting::GuildCatalogController *guildCatalog,
                            const QString &guildId,
                            QWidget *parent = nullptr);

private:
    void applyTheme();
    void submit();

    OpenMeeting::GuildCatalogController *_guildCatalog = nullptr;
    QString _guildId;
    QLineEdit *_nickEdit = nullptr;
    QLabel *_hintLabel = nullptr;
    QLabel *_errorLabel = nullptr;
    QPushButton *_saveBtn = nullptr;
};

// 1c. Delete Server Confirmation Dialog (Fig.4 — type exact server name to delete)
class DeleteGuildConfirmDialog final : public MeetingUI::Window::AppDialog {
    Q_OBJECT
public:
    DeleteGuildConfirmDialog(OpenMeeting::GuildCatalogController *guildCatalog,
                             const QString &guildId,
                             const QString &guildName,
                             QWidget *parent = nullptr);

private:
    void applyTheme();
    void submitDelete();

    OpenMeeting::GuildCatalogController *_guildCatalog = nullptr;
    QString _guildId;
    QString _guildName;
    QFrame *_warnBanner = nullptr;
    QLabel *_warnLabel = nullptr;
    QLineEdit *_nameEdit = nullptr;
    QLabel *_errorLabel = nullptr;
    QPushButton *_deleteBtn = nullptr;
};

// 2. Guild Invite Dialog (KOOK-aligned invite modal + 100% MVD flat friends list + share link/QR)
class GuildInviteDialog final : public MeetingUI::Window::AppDialog {
    Q_OBJECT
public:
    GuildInviteDialog(OpenMeeting::GuildCatalogController *guildCatalog,
                      OpenMeeting::ContactCatalogController *contactCatalog,
                      OpenMeeting::DirectMessageController *directMessages,
                      const QString &guildId,
                      const QString &targetChannelId = {},
                      const QString &targetChannelName = {},
                      OpenMeeting::PresenceWatchController *presenceWatch = nullptr,
                      OpenMeeting::ChannelChatController *channelChat = nullptr,
                      QWidget *parent = nullptr);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void applyTheme();
    void refreshInviteFromServer();
    void updateShareLinkUi();
    void updateExpiryLabel();
    QString formatShareLink(const QString &code) const;
    void showInviteQrPopover();
    void triggerLiveSquadInvite();
    void triggerInviteForRow(int row, const QString &peerUserId);

    OpenMeeting::GuildCatalogController *_guildCatalog = nullptr;
    OpenMeeting::ContactCatalogController *_contactCatalog = nullptr;
    OpenMeeting::DirectMessageController *_directMessages = nullptr;
    OpenMeeting::PresenceWatchController *_presenceWatch = nullptr;
    OpenMeeting::ChannelChatController *_channelChat = nullptr;
    QString _guildId;
    QString _guildName;
    QString _targetChannelId;
    QString _targetChannelName;
    QString _inviteCode;
    qint64 _inviteExpiresAtMs = 0;

    QFrame *_searchBarFrame = nullptr;
    QLineEdit *_searchEdit = nullptr;
    QLabel *_searchIconLbl = nullptr;
    QWidget *_squadRow = nullptr;
    QLabel *_squadBadgeLbl = nullptr;
    QLabel *_squadTitleLbl = nullptr;
    QLabel *_squadSubLbl = nullptr;
    QPushButton *_launchSquadBtn = nullptr;
    QFrame *_squadDivider = nullptr;
    QListView *_contactsView = nullptr;
    QLabel *_shareCaptionLbl = nullptr;
    QFrame *_linkBoxFrame = nullptr;
    QLineEdit *_codeEdit = nullptr;
    QPushButton *_qrBtn = nullptr;
    QPushButton *_copyBtn = nullptr;
    QLabel *_expiryLbl = nullptr;
    QPushButton *_editExpiryBtn = nullptr;
    std::function<void(int)> _markRowInvited;
    ChannelUi::IconBank _icons;
};

enum class GuildSettingsTab : int {
    Overview = 0,
    Roles = 1,
    Channels = 2,
    Members = 3,
    Invites = 4,
    Notifications = 5,
    Privacy = 6,
    Bans = 7,
};

// 3. Guild Settings Dialog (Fig.2 — two-column KOOK-style server settings with 100% MVD navigation & lists)
class GuildSettingsDialog final : public MeetingUI::Window::AppDialog {
    Q_OBJECT
public:
    GuildSettingsDialog(OpenMeeting::GuildCatalogController *guildCatalog,
                        const QString &guildId,
                        int initialTab = static_cast<int>(GuildSettingsTab::Overview),
                        std::function<bool(const QString &)> isHideMutedChannels = {},
                        std::function<void(const QString &, bool)> setHideMutedChannels = {},
                        QWidget *parent = nullptr);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QWidget *buildOverviewPage();
    QWidget *buildRolesPage();
    QWidget *buildChannelsPage();
    QWidget *buildMembersPage();
    QWidget *buildInvitesPage();
    QWidget *buildBansPage();
    QWidget *buildNotificationsPage();
    QWidget *buildPrivacyPage();

    void applyTheme();
    void selectTab(GuildSettingsTab tab);
    void syncOverviewFromCatalog();
    void syncRolesFromCatalog(const QString &preferRoleId = {});
    void roleEdited();
    void updateRoleActions();
    bool finishRoleWrite(quint64 editor, const QString &roleId);
    void selectRoleInEditor(const QString &roleId);
    void beginCreateNewRole();
    void applyRoleColorSwatch(const QString &hexColor);
    void saveActiveRole();
    void deleteActiveRole();
    void syncChannelsModel();
    void syncMembersModel();
    void syncInviteFromCatalog();
    void refreshBansFromServer();
    void syncBansViewState();
    void openAddBanDialog();
    bool canManage(qint64 permission) const;
    std::optional<OpenMeeting::GuildMember> currentMember(
        const OpenMeeting::GuildMember &target, bool roles) const;
    void openMemberMenu(OpenMeeting::GuildMember member, const QPoint &position, bool rolesOnly);
    void confirmMemberRemoval(OpenMeeting::GuildMember member, bool blacklist);
    void confirmUnbanUser(OpenMeeting::GuildBan ban);
    void setProfileEditMode(bool editing);
    void saveProfileInfo();
    void pickCustomGuildIcon();
    void resetGuildIconToText();
    void applyCardColor(const QString &hexColor);
    void applyRegionTag(const QString &regionTag);
    void applyInviteOnly(bool inviteOnly);
    void openDeleteServerConfirmation();

    QPointer<OpenMeeting::GuildCatalogController> _guildCatalog;
    QString _guildId;
    QString _actorId;
    quint64 _authGeneration = 0;
    bool _isOwner = false;
    bool _canManageServer = false;
    bool _canManageRoles = false;
    bool _canManageChannels = false;
    bool _syncingControls = false;
    bool _editingProfile = false;
    bool _uploadingIcon = false;
    bool _editingNewRole = false;
    bool _syncingRoleEditor = false;
    quint64 _pendingRoleEditor = 0;
    quint64 _roleEditorId = 0;
    quint64 _roleEditRevision = 0;
    GuildSettingsTab _currentTab = GuildSettingsTab::Overview;
    std::function<bool(const QString &)> _isHideMutedChannels;
    std::function<void(const QString &, bool)> _setHideMutedChannels;

    QListView *_navView = nullptr;
    QStackedWidget *_stack = nullptr;
    QHash<int, int> _tabToPageIndex;

    // Overview page widgets
    QFrame *_infoCard = nullptr;
    QLabel *_nameValueLbl = nullptr;
    QLineEdit *_nameEdit = nullptr;
    QWidget *_iconPreviewWidget = nullptr;
    QPushButton *_uploadIconBtn = nullptr;
    QPushButton *_resetIconBtn = nullptr;
    QLineEdit *_iconTextEdit = nullptr;
    QString _currentIconUrl;
    QLabel *_descValueLbl = nullptr;
    QLineEdit *_descEdit = nullptr;
    QPushButton *_editInfoBtn = nullptr;
    QPushButton *_saveInfoBtn = nullptr;
    QPushButton *_cancelInfoBtn = nullptr;
    QLabel *_overviewStatusLbl = nullptr;
    std::vector<QPushButton *> _colorSwatches;
    QString _selectedIconColor;
    QWidget *_previewCard = nullptr;
    QFrame *_regionCard = nullptr;
    QComboBox *_regionCombo = nullptr;
    QLabel *_guildIdValueLbl = nullptr;
    QPushButton *_copyGuildIdBtn = nullptr;
    QFrame *_inviteOnlyDivider = nullptr;
    QLabel *_inviteOnlyDescLbl = nullptr;
    QAbstractButton *_inviteOnlySwitch = nullptr;
    bool _savedInviteOnly = false;

    // Roles page widgets (two-column interactive 100% MVD editor)
    QLabel *_rolesSubtitleLbl = nullptr;
    QFrame *_rolesSplitCard = nullptr;
    QPushButton *_addRoleBtn = nullptr;
    QListView *_rolesView = nullptr;
    QLabel *_rolesPriorityHintLbl = nullptr;
    QLineEdit *_roleNameEdit = nullptr;
    QLineEdit *_roleDescEdit = nullptr;
    QLabel *_roleDescHintLbl = nullptr;
    QLabel *_roleColorPreviewLbl = nullptr;
    std::vector<QPushButton *> _roleColorSwatches;
    QString _selectedRoleId;
    QString _selectedRoleColor;
    QListView *_rolePermsView = nullptr;
    QPushButton *_deleteRoleBtn = nullptr;
    QPushButton *_saveRoleBtn = nullptr;
    QLabel *_roleStatusLbl = nullptr;

    // Channels / Members / Invites / Bans / Notifications / Privacy widgets
    QListView *_channelsView = nullptr;
    QLineEdit *_memberSearchEdit = nullptr;
    QListView *_membersView = nullptr;
    QLineEdit *_inviteCodeEdit = nullptr;
    QPushButton *_copyInviteBtn = nullptr;
    QPushButton *_regenInviteBtn = nullptr;

    QPushButton *_bansAddBtn = nullptr;
    QFrame *_bansSearchFrame = nullptr;
    QLineEdit *_bansSearchEdit = nullptr;
    QLabel *_bansSearchIconLbl = nullptr;
    QStackedWidget *_bansContentStack = nullptr;
    QWidget *_bansEmptyWidget = nullptr;
    QListView *_bansView = nullptr;
    QLabel *_bansStatusLbl = nullptr;

    QComboBox *_dndDurationCombo = nullptr;
    QCheckBox *_suppressEveryoneCheck = nullptr;
    QCheckBox *_hideMutedCheck = nullptr;
    QCheckBox *_allowDmCheck = nullptr;
    QLineEdit *_myNicknameEdit = nullptr;
    QPushButton *_saveMyNicknameBtn = nullptr;
    ChannelUi::IconBank _icons;
};

// 4. Channel Screen Share Picker Dialog (Display/Window source, Resolution, FPS, System/Process Audio)
class ChannelScreenShareDialog final : public MeetingUI::Window::AppDialog {
    Q_OBJECT
public:
    ChannelScreenShareDialog(OpenMeeting::ChannelVoiceSessionController *voiceSession,
                             const std::vector<livekit::DesktopSource> &sources,
                             QWidget *parent = nullptr);

private:
    void applyTheme();
    void updateResolutionChoices();
    void startSelectedShare();

    OpenMeeting::ChannelVoiceSessionController *_voiceSession = nullptr;
    std::vector<livekit::DesktopSource> _sources;
    QComboBox *_sourceCombo = nullptr;
    QComboBox *_resolutionCombo = nullptr;
    QLabel *_constraintHintLabel = nullptr;
    QComboBox *_fpsCombo = nullptr;
    QCheckBox *_systemAudioCheck = nullptr;
    QComboBox *_audioOutputCombo = nullptr;
};

// 5. Top-bar Inbox Aggregated Popover (Unread DMs + Pending Friend Requests — 100% MVD)
void showChannelInboxPopover(
    QWidget *parent,
    const QPoint &globalAnchor,
    OpenMeeting::DirectMessageController *directMessages,
    OpenMeeting::ContactCatalogController *contacts,
    std::function<void(const QString &threadId)> onOpenDmThread,
    std::function<void()> onOpenFriendRequests);

} // namespace MeetingUI
