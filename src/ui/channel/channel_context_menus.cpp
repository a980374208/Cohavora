// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/channel_context_menus.h"

#include "src/core/call_invite_controller.h"
#include "src/core/contact_catalog_controller.h"
#include "src/core/guild/channel_chat_controller.h"
#include "src/core/guild/channel_voice_session_controller.h"
#include "src/core/guild/dnd_schedule_policy.h"
#include "src/core/guild/guild_catalog_controller.h"
#include "src/net/session_manager.h"
#include "src/ui/app_theme.h"
#include "src/ui/channel/channel_modals.h"
#include "src/ui/channel/channel_ui_palette.h"
#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/contacts/user_profile_dialog.h"
#include "src/ui/window/app_dialog.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QPointer>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <QtWidgets/QApplication>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSlider>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QWidgetAction>

#include <algorithm>

namespace MeetingUI {

namespace {

QString stripSelfSuffix(QString name) {
    const QString locSuffix = QCoreApplication::translate("MeetingUI", " (Me)");
    if (name.endsWith(locSuffix)) {
        name.chop(locSuffix.size());
    } else if (name.endsWith(QStringLiteral(" (Me)"))) {
        name.chop(5);
    } else if (name.endsWith(QStringLiteral(" (我)"))) {
        name.chop(4);
    }
    return name.trimmed();
}

class PeerProfileCardDialog final : public MeetingUI::Window::AppDialog {
public:
    PeerProfileCardDialog(const QString &userId,
                          const QString &displayName,
                          const QString &roleSummary,
                          int localVolumePct,
                          OpenMeeting::ContactCatalogController *contacts,
                          OpenMeeting::CallInviteController *callInvite,
                          std::function<void()> onOpenDm,
                          QWidget *parent)
        : AppDialog(parent, [] {
              MeetingUI::Window::AppDialogOptions opts;
              opts.preferredSize = QSize(396, 326);
              opts.resizable = false;
              return opts;
          }()) {
        setObjectName(QStringLiteral("channelPeerProfileCardDialog"));
        setDialogTitle(QCoreApplication::translate("MeetingUI", "Member Profile"));

        auto *lay = contentLayout();
        lay->setContentsMargins(22, 14, 22, 14);
        lay->setSpacing(10);

        auto *topRow = new QHBoxLayout();
        topRow->setSpacing(14);

        auto *avatarWidget = new QWidget(contentWidget());
        avatarWidget->setFixedSize(56, 56);
        auto *avatarPixLabel = new QLabel(avatarWidget);
        avatarPixLabel->setFixedSize(56, 56);
        avatarPixLabel->setPixmap(
            InitialsAvatarPainter::buildAvatarIcon(userId, displayName, 56, devicePixelRatioF())
                .pixmap(QSize(56, 56)));
        topRow->addWidget(avatarWidget, 0, Qt::AlignTop);

        auto *metaCol = new QVBoxLayout();
        metaCol->setSpacing(4);
        _nameLbl = new QLabel(displayName, contentWidget());
        _nameLbl->setFont(ChannelUi::pixelFont(16, QFont::Bold));
        metaCol->addWidget(_nameLbl);

        _idLbl = new QLabel(QStringLiteral("ID: %1").arg(userId), contentWidget());
        _idLbl->setFont(ChannelUi::pixelFont(11, QFont::Normal));
        _idLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
        metaCol->addWidget(_idLbl);

        if (!roleSummary.isEmpty()) {
            _roleLbl = new QLabel(roleSummary, contentWidget());
            _roleLbl->setFont(ChannelUi::pixelFont(12, QFont::Medium));
            metaCol->addWidget(_roleLbl);
        }
        topRow->addLayout(metaCol, 1);
        lay->addLayout(topRow);

        _sigLbl = new QLabel(
            QCoreApplication::translate("MeetingUI", "Local Receive Volume: %1%").arg(localVolumePct),
            contentWidget());
        _sigLbl->setWordWrap(true);
        _sigLbl->setFont(ChannelUi::pixelFont(12, QFont::Normal));
        lay->addWidget(_sigLbl);

        if (contacts && !userId.isEmpty()) {
            QPointer<QLabel> sigGuard(_sigLbl);
            contacts->fetchUserProfile(
                userId,
                [sigGuard, localVolumePct](bool ok, const OpenMeeting::UserProfileResponse &resp, const OpenMeeting::HttpError &) {
                    if (!sigGuard || !ok) return;
                    const QString sig = resp.profile.signature.trimmed();
                    if (!sig.isEmpty()) {
                        sigGuard->setText(QStringLiteral("%1\n%2")
                            .arg(sig, QCoreApplication::translate("MeetingUI", "Local Receive Volume: %1%").arg(localVolumePct)));
                    }
                });
        }

        auto *btnRow = new QHBoxLayout();
        btnRow->setSpacing(8);

        _dmBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Direct Message"), contentWidget());
        _dmBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Direct Message"));
        _dmBtn->setFixedHeight(32);
        _dmBtn->setCursor(Qt::PointingHandCursor);
        _dmBtn->setFont(ChannelUi::pixelFont(12, QFont::Bold));
        connect(_dmBtn, &QPushButton::clicked, this, [this, onOpenDm] {
            accept();
            if (onOpenDm) onOpenDm();
        });
        btnRow->addWidget(_dmBtn);

        if (callInvite && !userId.isEmpty()) {
            QPointer<OpenMeeting::CallInviteController> callGuard(callInvite);
            auto *audioBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "1v1 Voice"), contentWidget());
            audioBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Start 1v1 Voice Call"));
            audioBtn->setFixedHeight(32);
            audioBtn->setCursor(Qt::PointingHandCursor);
            connect(audioBtn, &QPushButton::clicked, this, [this, callGuard, userId] {
                accept();
                if (callGuard) callGuard->startDirectCall(userId, OpenMeeting::CallMediaType::Audio);
            });
            btnRow->addWidget(audioBtn);

            auto *videoBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "1v1 Video"), contentWidget());
            videoBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Start 1v1 Video Call"));
            videoBtn->setFixedHeight(32);
            videoBtn->setCursor(Qt::PointingHandCursor);
            connect(videoBtn, &QPushButton::clicked, this, [this, callGuard, userId] {
                accept();
                if (callGuard) callGuard->startDirectCall(userId, OpenMeeting::CallMediaType::Video);
            });
            btnRow->addWidget(videoBtn);
        }
        btnRow->addStretch(1);
        lay->addLayout(btnRow);
        lay->addStretch(1);

        auto *closeBtn = addActionButton(QCoreApplication::translate("MeetingUI", "Close"), Style::ControlRole::Secondary, true);
        connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);

        applyTheme();
        AppTheme::observeChanges(*this, [this] { applyTheme(); });
    }

private:
    void applyTheme() {
        const auto pal = ChannelUi::resolvePalette();
        if (_nameLbl) _nameLbl->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textPrimary.name()));
        if (_idLbl) _idLbl->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textMuted.name()));
        if (_roleLbl) _roleLbl->setStyleSheet(QStringLiteral("color: %1;").arg(pal.lime.name()));
        if (_sigLbl) _sigLbl->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textSecondary.name()));
        if (_dmBtn) {
            _dmBtn->setStyleSheet(QStringLiteral(
                "QPushButton { background: %1; color: %2; border: none; border-radius: 7px; padding: 0 14px; }"
                "QPushButton:hover { background: %3; }")
                .arg(pal.lime.name(), pal.limeInk.name(), pal.limeHover.name()));
        }
        update();
    }

    QLabel *_nameLbl = nullptr;
    QLabel *_idLbl = nullptr;
    QLabel *_roleLbl = nullptr;
    QLabel *_sigLbl = nullptr;
    QPushButton *_dmBtn = nullptr;
};

void showLeaveServerConfirmation(
        QWidget *parent,
        OpenMeeting::GuildCatalogController *guildCatalog,
        const QString &guildId,
        const QString &guildName,
        AppTheme::Tone tone,
        QPointer<QWidget> prevFocus) {
    const QString body = QCoreApplication::translate(
        "MeetingUI", "Are you sure you want to leave server \"%1\"? You will need an invite code to rejoin.").arg(guildName);
    auto *box = new QMessageBox(
        QMessageBox::Warning,
        QCoreApplication::translate("MeetingUI", "Leave Server"),
        body,
        QMessageBox::NoButton,
        parent ? parent->window() : nullptr);
    box->setAttribute(Qt::WA_DeleteOnClose, true);
    box->setWindowModality(Qt::WindowModal);
    box->setTextFormat(Qt::PlainText);
    box->setAccessibleName(body);
    box->setAccessibleDescription(body);
    AppTheme::setTone(*box, tone);
    auto *cancelBtn = box->addButton(QCoreApplication::translate("MeetingUI", "Cancel"), QMessageBox::RejectRole);
    auto *confirmBtn = box->addButton(QCoreApplication::translate("MeetingUI", "Leave Server"), QMessageBox::DestructiveRole);
    box->setDefaultButton(cancelBtn);
    box->setEscapeButton(cancelBtn);
    ChannelUi::registerTrackedModal(box);
    QPointer<QMessageBox> boxGuard(box);
    QPointer<OpenMeeting::GuildCatalogController> catalogGuard(guildCatalog);
    QObject::connect(box, &QMessageBox::finished, guildCatalog,
                     [boxGuard, confirmBtn, catalogGuard, guildId, prevFocus](int) {
        if (boxGuard && boxGuard->clickedButton() == confirmBtn && catalogGuard) {
            catalogGuard->leaveGuild(guildId);
        }
        if (prevFocus && prevFocus->isVisible() && prevFocus->isEnabled()) {
            prevFocus->setFocus(Qt::OtherFocusReason);
        }
    });
    box->open();
}

} // namespace

// ---------------------------------------------------------------------------
// Shared DND Submenu & Message More Menu Helpers
// ---------------------------------------------------------------------------

void ChannelContextMenus::populateDndMenu(
        QMenu *dndMenu,
        bool currentlyMuted,
        std::function<void(int)> applyMinutes) {
    if (!dndMenu) {
        return;
    }
    struct Preset {
        int minutes;
        QString label;
    };
    const Preset presets[] = {
        {cohavora::guild::kDndDuration15Minutes, QCoreApplication::translate("MeetingUI", "For 15 minutes")},
        {cohavora::guild::kDndDuration1HourMinutes, QCoreApplication::translate("MeetingUI", "For 1 hour")},
        {cohavora::guild::kDndDuration8HoursMinutes, QCoreApplication::translate("MeetingUI", "For 8 hours")},
        {cohavora::guild::kDndDuration24HoursMinutes, QCoreApplication::translate("MeetingUI", "For 24 hours")},
        {cohavora::guild::kDndDurationUntilTurnedOff, QCoreApplication::translate("MeetingUI", "Until I turn it off")},
    };
    for (const auto &p : presets) {
        auto *act = dndMenu->addAction(p.label);
        QObject::connect(act, &QAction::triggered, dndMenu, [applyMinutes, mins = p.minutes] {
            if (applyMinutes) applyMinutes(mins);
        });
    }
    dndMenu->addSeparator();
    auto *offAct = dndMenu->addAction(QCoreApplication::translate("MeetingUI", "Turn Off Do Not Disturb"));
    offAct->setEnabled(currentlyMuted);
    QObject::connect(offAct, &QAction::triggered, dndMenu, [applyMinutes] {
        if (applyMinutes) applyMinutes(cohavora::guild::kDndDurationOffMinutes);
    });
}

void ChannelContextMenus::popupMessageMoreMenu(
        QWidget *parent,
        const QPoint &globalPos,
        const QString &guildId,
        const QString &channelId,
        const QString &messageId,
        const QString &content,
        bool pinned,
        const QString &senderUserId,
        OpenMeeting::GuildCatalogController *guildCatalog,
        OpenMeeting::ChannelChatController *channelChat) {
    if (messageId.isEmpty() || guildId.isEmpty() || channelId.isEmpty()) {
        return;
    }
    auto *menu = new QMenu(parent);
    menu->setAttribute(Qt::WA_DeleteOnClose, true);
    AppTheme::styleMenu(
        *menu,
        AppTheme::effectiveTheme() == AppTheme::Theme::Dark
            ? AppTheme::Tone::Dark
            : AppTheme::Tone::Light);

    const bool canManageMsg = guildCatalog &&
        guildCatalog->hasPermission(guildId, OpenMeeting::GuildPerm::ManageMsg);
    const QString selfId = OpenMeeting::SessionManager::instance().userId();
    const bool canDelete = canManageMsg || (!selfId.isEmpty() && senderUserId == selfId);
    QPointer<OpenMeeting::ChannelChatController> chatGuard(channelChat);

    if (canManageMsg) {
        auto *pinAct = menu->addAction(pinned
            ? QCoreApplication::translate("MeetingUI", "Unpin Message")
            : QCoreApplication::translate("MeetingUI", "Pin Message"));
        QObject::connect(pinAct, &QAction::triggered, menu, [chatGuard, guildId, channelId, messageId, pinned] {
            if (chatGuard) {
                chatGuard->setMessagePinned(guildId, channelId, messageId, !pinned);
            }
        });
    }

    auto *copyAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Copy Message Text"));
    QObject::connect(copyAct, &QAction::triggered, menu, [content] {
        if (auto *cb = QGuiApplication::clipboard()) {
            cb->setText(content);
        }
    });

    if (canDelete) {
        menu->addSeparator();
        auto *delAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Delete Message"));
        delAct->setProperty("cohavoraDanger", true);
        QObject::connect(delAct, &QAction::triggered, menu, [chatGuard, guildId, channelId, messageId] {
            if (chatGuard) {
                chatGuard->deleteMessage(guildId, channelId, messageId);
            }
        });
    }

    menu->popup(globalPos);
}

// ---------------------------------------------------------------------------
// 1A. Top-Left Server Header Dropdown Menu (Fig.1 Owner vs Fig.3 Non-Owner)
// ---------------------------------------------------------------------------

void ChannelContextMenus::popupServerHeaderMenu(
        QWidget *parent,
        const QPoint &globalPos,
        const QString &guildId,
        OpenMeeting::GuildCatalogController *guildCatalog,
        const ChannelMenuCallbacks &callbacks) {
    if (!guildCatalog || guildId.isEmpty()) {
        return;
    }
    const auto guildOpt = guildCatalog->findGuild(guildId);
    if (!guildOpt) {
        return;
    }
    const auto &guild = *guildOpt;
    const QString selfId = OpenMeeting::SessionManager::instance().userId();
    const bool isOwner = !selfId.isEmpty() && (guild.ownerUserId == selfId);
    const bool canManageServer = isOwner || guildCatalog->hasPermission(guildId, OpenMeeting::GuildPerm::Admin);
    const bool canCreateCh = isOwner ||
        guildCatalog->hasPermission(guildId, OpenMeeting::GuildPerm::ManageTextCh) ||
        guildCatalog->hasPermission(guildId, OpenMeeting::GuildPerm::ManageVoiceCh);

    const auto pal = ChannelUi::resolvePalette();
    const auto tone = pal.dark ? AppTheme::Tone::Dark : AppTheme::Tone::Light;
    const qreal dpr = parent ? parent->devicePixelRatioF() : 1.0;

    auto *menu = new QMenu(parent);
    menu->setAttribute(Qt::WA_DeleteOnClose, true);
    AppTheme::styleMenu(*menu, tone);

    ChannelUi::IconBank icons;
    auto iconFor = [&](ChannelUi::Glyph glyph, const QColor &col) {
        return QIcon(icons.pixmap(glyph, 16, col, dpr));
    };

    QWidget *hostWindow = parent ? parent->window() : nullptr;
    const QPointer<QWidget> prevFocus = hostWindow ? hostWindow->focusWidget() : QApplication::focusWidget();

    auto *inviteAct = menu->addAction(
        iconFor(ChannelUi::Glyph::UserPlus, pal.textSecondary),
        QCoreApplication::translate("MeetingUI", "Invite People"));
    QObject::connect(inviteAct, &QAction::triggered, menu, [callbacks, guildId] {
        if (callbacks.openInviteDialog) {
            callbacks.openInviteDialog(guildId, QString(), QString());
        }
    });

    if (canManageServer) {
        auto *settingsAct = menu->addAction(
            iconFor(ChannelUi::Glyph::SettingsGear, pal.textSecondary),
            QCoreApplication::translate("MeetingUI", "Server Settings"));
        QObject::connect(settingsAct, &QAction::triggered, menu, [callbacks, guildId] {
            if (callbacks.openGuildSettingsDialog) {
                callbacks.openGuildSettingsDialog(guildId, static_cast<int>(GuildSettingsTab::Overview));
            }
        });
    }

    if (canCreateCh) {
        auto *createChAct = menu->addAction(
            iconFor(ChannelUi::Glyph::Plus, pal.textSecondary),
            QCoreApplication::translate("MeetingUI", "Create New Channel"));
        QObject::connect(createChAct, &QAction::triggered, menu, [callbacks, guildId] {
            if (callbacks.openCreateChannelDialog) {
                callbacks.openCreateChannelDialog(guildId, QStringLiteral("text"), QString());
            }
        });

        auto *createCatAct = menu->addAction(
            iconFor(ChannelUi::Glyph::FolderGroup, pal.textSecondary),
            QCoreApplication::translate("MeetingUI", "Create New Category"));
        QObject::connect(createCatAct, &QAction::triggered, menu, [callbacks, guildId] {
            if (callbacks.openCreateCategoryDialog) {
                callbacks.openCreateCategoryDialog(guildId);
            } else if (callbacks.openCreateChannelDialog) {
                callbacks.openCreateChannelDialog(guildId, QStringLiteral("category"), QString());
            }
        });
    }

    if (canManageServer || canCreateCh) {
        menu->addSeparator();
    }

    auto *notifyAct = menu->addAction(
        iconFor(ChannelUi::Glyph::Bell, pal.textSecondary),
        QCoreApplication::translate("MeetingUI", "Notification Settings"));
    QObject::connect(notifyAct, &QAction::triggered, menu, [callbacks, guildId] {
        if (callbacks.openGuildSettingsDialog) {
            callbacks.openGuildSettingsDialog(guildId, static_cast<int>(GuildSettingsTab::Notifications));
        }
    });

    auto *privacyAct = menu->addAction(
        iconFor(ChannelUi::Glyph::ShieldAi, pal.textSecondary),
        QCoreApplication::translate("MeetingUI", "Privacy Settings"));
    QObject::connect(privacyAct, &QAction::triggered, menu, [callbacks, guildId] {
        if (callbacks.openGuildSettingsDialog) {
            callbacks.openGuildSettingsDialog(guildId, static_cast<int>(GuildSettingsTab::Privacy));
        }
    });

    auto *nickAct = menu->addAction(
        iconFor(ChannelUi::Glyph::EditPen, pal.textSecondary),
        QCoreApplication::translate("MeetingUI", "My Server Nickname"));
    QObject::connect(nickAct, &QAction::triggered, menu, [callbacks, guildId] {
        if (callbacks.openEditGuildNicknameDialog) {
            callbacks.openEditGuildNicknameDialog(guildId);
        }
    });

    auto *hideMutedAct = menu->addAction(
        iconFor(ChannelUi::Glyph::EyeOff, pal.textSecondary),
        QCoreApplication::translate("MeetingUI", "Hide Muted Channels"));
    hideMutedAct->setCheckable(true);
    hideMutedAct->setChecked(callbacks.isHideMutedChannels ? callbacks.isHideMutedChannels(guildId) : false);
    QObject::connect(hideMutedAct, &QAction::triggered, menu, [callbacks, guildId](bool checked) {
        if (callbacks.setHideMutedChannels) {
            callbacks.setHideMutedChannels(guildId, checked);
        }
    });

    // Fig.1 (owner) has NO "离开服务器"; Fig.3 (non-owner) shows red "离开服务器" at bottom.
    if (!isOwner) {
        menu->addSeparator();
        auto *leaveAct = menu->addAction(
            iconFor(ChannelUi::Glyph::LeaveDoor, pal.danger),
            QCoreApplication::translate("MeetingUI", "Leave Server"));
        leaveAct->setProperty("cohavoraDanger", true);
        QObject::connect(leaveAct, &QAction::triggered, menu,
                         [parent, guildCatalog, guildId, guildName = guild.name, tone, prevFocus] {
            showLeaveServerConfirmation(parent, guildCatalog, guildId, guildName, tone, prevFocus);
        });
    }

    menu->popup(globalPos);
}

// ---------------------------------------------------------------------------
// 1B. Far-Left Server Rail Context Menu (Fig.8 Owner vs Fig.9 Non-Owner)
// ---------------------------------------------------------------------------

void ChannelContextMenus::popupServerRailMenu(
        QWidget *parent,
        const QPoint &globalPos,
        const QString &guildId,
        OpenMeeting::GuildCatalogController *guildCatalog,
        const ChannelMenuCallbacks &callbacks) {
    if (!guildCatalog || guildId.isEmpty()) {
        return;
    }
    const auto guildOpt = guildCatalog->findGuild(guildId);
    if (!guildOpt) {
        return;
    }
    const auto &guild = *guildOpt;
    const QString selfId = OpenMeeting::SessionManager::instance().userId();
    const bool isOwner = !selfId.isEmpty() && (guild.ownerUserId == selfId);
    const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
        ? AppTheme::Tone::Dark
        : AppTheme::Tone::Light;

    auto *menu = new QMenu(parent);
    menu->setAttribute(Qt::WA_DeleteOnClose, true);
    AppTheme::styleMenu(*menu, tone);

    QWidget *hostWindow = parent ? parent->window() : nullptr;
    const QPointer<QWidget> prevFocus = hostWindow ? hostWindow->focusWidget() : QApplication::focusWidget();

    auto *markReadAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Mark as Read"));
    markReadAct->setEnabled(guild.unreadCount > 0);
    QObject::connect(markReadAct, &QAction::triggered, menu, [guildCatalog, guild] {
        for (const auto &ch : guild.channels) {
            if ((ch.isText() || ch.isVoice()) && ch.unreadCount > 0) {
                if (ch.lastMsgSeq > 0) {
                    guildCatalog->markChannelReadLocal(guild.guildId, ch.channelId, ch.lastMsgSeq);
                } else {
                    OpenMeeting::SetGuildPrefRequest req;
                    req.guildId = guild.guildId;
                    req.channelId = ch.channelId;
                    req.markReadSeq = -1;
                    guildCatalog->setGuildPreference(req);
                }
            }
        }
    });

    menu->addSeparator();

    auto *inviteAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Invite People"));
    QObject::connect(inviteAct, &QAction::triggered, menu, [callbacks, guildId] {
        if (callbacks.openInviteDialog) {
            callbacks.openInviteDialog(guildId, QString(), QString());
        }
    });

    menu->addSeparator();

    const bool isMuted = guildCatalog->isGuildMutedAt(guildId);
    auto *dndSub = menu->addMenu(isMuted
        ? QCoreApplication::translate("MeetingUI", "Do Not Disturb (On)")
        : QCoreApplication::translate("MeetingUI", "Do Not Disturb"));
    AppTheme::styleMenu(*dndSub, tone);
    populateDndMenu(dndSub, isMuted, [guildCatalog, guildId](int mins) {
        guildCatalog->setGuildDndDuration(guildId, mins);
    });

    menu->addSeparator();

    auto *notifyAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Notification Settings"));
    QObject::connect(notifyAct, &QAction::triggered, menu, [callbacks, guildId] {
        if (callbacks.openGuildSettingsDialog) {
            callbacks.openGuildSettingsDialog(guildId, static_cast<int>(GuildSettingsTab::Notifications));
        }
    });

    auto *privacyAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Privacy Settings"));
    QObject::connect(privacyAct, &QAction::triggered, menu, [callbacks, guildId] {
        if (callbacks.openGuildSettingsDialog) {
            callbacks.openGuildSettingsDialog(guildId, static_cast<int>(GuildSettingsTab::Privacy));
        }
    });

    menu->addSeparator();

    const bool canToggleFolders = !guild.channels.empty();
    auto *collapseAllAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Collapse All Folders"));
    collapseAllAct->setEnabled(canToggleFolders);
    QObject::connect(collapseAllAct, &QAction::triggered, menu, [callbacks, guildCatalog, guildId] {
        if (guildCatalog && guildCatalog->selectedGuildId() != guildId && callbacks.selectGuild) {
            callbacks.selectGuild(guildId);
        }
        if (callbacks.collapseAllCategories) callbacks.collapseAllCategories();
    });

    auto *expandAllAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Expand All Folders"));
    expandAllAct->setEnabled(canToggleFolders);
    QObject::connect(expandAllAct, &QAction::triggered, menu, [callbacks, guildCatalog, guildId] {
        if (guildCatalog && guildCatalog->selectedGuildId() != guildId && callbacks.selectGuild) {
            callbacks.selectGuild(guildId);
        }
        if (callbacks.expandAllCategories) callbacks.expandAllCategories();
    });

    // Fig.8 (own server): NO "离开服务器"; Fig.9 (other's server): red "离开服务器" above "复制服务器名称".
    if (!isOwner) {
        menu->addSeparator();
        auto *leaveAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Leave Server"));
        leaveAct->setProperty("cohavoraDanger", true);
        QObject::connect(leaveAct, &QAction::triggered, menu,
                         [parent, guildCatalog, guildId, guildName = guild.name, tone, prevFocus] {
            showLeaveServerConfirmation(parent, guildCatalog, guildId, guildName, tone, prevFocus);
        });
    }

    menu->addSeparator();

    auto *copyNameAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Copy Server Name"));
    QObject::connect(copyNameAct, &QAction::triggered, menu, [name = guild.name] {
        if (auto *cb = QGuiApplication::clipboard()) cb->setText(name);
    });

    menu->popup(globalPos);
}

void ChannelContextMenus::popupServerMenu(
        QWidget *parent,
        const QPoint &globalPos,
        const QString &guildId,
        OpenMeeting::GuildCatalogController *guildCatalog,
        const ChannelMenuCallbacks &callbacks) {
    popupServerRailMenu(parent, globalPos, guildId, guildCatalog, callbacks);
}

// ---------------------------------------------------------------------------
// 1C. Category Context Menu (Edit Category / Role Permissions / Delete Category)
// ---------------------------------------------------------------------------

void ChannelContextMenus::popupCategoryMenu(
        QWidget *parent,
        const QPoint &globalPos,
        const QString &guildId,
        const QString &categoryId,
        bool isBuiltin,
        bool isExpanded,
        OpenMeeting::GuildCatalogController *guildCatalog,
        const ChannelMenuCallbacks &callbacks) {
    if (!guildCatalog || guildId.isEmpty()) {
        return;
    }
    const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
        ? AppTheme::Tone::Dark
        : AppTheme::Tone::Light;

    auto *menu = new QMenu(parent);
    menu->setAttribute(Qt::WA_DeleteOnClose, true);
    AppTheme::styleMenu(*menu, tone);

    QWidget *hostWindow = parent ? parent->window() : nullptr;
    const QPointer<QWidget> prevFocus = hostWindow ? hostWindow->focusWidget() : QApplication::focusWidget();

    auto *toggleAct = menu->addAction(isExpanded
        ? QCoreApplication::translate("MeetingUI", "Collapse Category")
        : QCoreApplication::translate("MeetingUI", "Expand Category"));
    QObject::connect(toggleAct, &QAction::triggered, menu, [callbacks, categoryId, isExpanded] {
        if (callbacks.setCategoryExpanded) {
            callbacks.setCategoryExpanded(categoryId, !isExpanded);
        }
    });

    auto *collapseAllAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Collapse All Categories"));
    QObject::connect(collapseAllAct, &QAction::triggered, menu, [callbacks] {
        if (callbacks.collapseAllCategories) callbacks.collapseAllCategories();
    });

    auto *expandAllAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Expand All Categories"));
    QObject::connect(expandAllAct, &QAction::triggered, menu, [callbacks] {
        if (callbacks.expandAllCategories) callbacks.expandAllCategories();
    });

    if (!isBuiltin && !categoryId.isEmpty()) {
        const auto chOpt = guildCatalog->findChannel(guildId, categoryId);
        const QString catName = chOpt ? chOpt->name : QCoreApplication::translate("MeetingUI", "Category");
        const bool canEdit = guildCatalog->canEditChannel(guildId, categoryId);
        const bool canManage = guildCatalog->hasChannelPermission(guildId, categoryId, OpenMeeting::GuildPerm::ManageTextCh) ||
            guildCatalog->hasChannelPermission(guildId, categoryId, OpenMeeting::GuildPerm::ManageVoiceCh);

        if (canManage || canEdit) {
            menu->addSeparator();
        }
        if (canManage) {
            auto *createChAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Create Channel"));
            QObject::connect(createChAct, &QAction::triggered, menu, [callbacks, guildId, categoryId, catName] {
                const QString defaultKind =
                    (catName.contains(QStringLiteral("语音")) ||
                     catName.contains(QStringLiteral("Voice"), Qt::CaseInsensitive))
                    ? QStringLiteral("voice")
                    : QStringLiteral("text");
                if (callbacks.openCreateChannelDialog) {
                    callbacks.openCreateChannelDialog(guildId, defaultKind, categoryId);
                }
            });
        }
        if (canEdit) {
            auto *editCatAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Edit Category"));
            QObject::connect(editCatAct, &QAction::triggered, menu, [callbacks, guildId, categoryId] {
                if (callbacks.openEditChannelSettingsTab) {
                    callbacks.openEditChannelSettingsTab(guildId, categoryId, 0);
                } else if (callbacks.openEditChannelDialog) {
                    callbacks.openEditChannelDialog(guildId, categoryId);
                }
            });
            auto *permAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Role Permissions"));
            QObject::connect(permAct, &QAction::triggered, menu, [callbacks, guildId, categoryId] {
                if (callbacks.openEditChannelSettingsTab) {
                    callbacks.openEditChannelSettingsTab(guildId, categoryId, 1);
                } else if (callbacks.openEditChannelDialog) {
                    callbacks.openEditChannelDialog(guildId, categoryId);
                }
            });
        }

        menu->addSeparator();
        auto *copyIdAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Copy Category ID"));
        QObject::connect(copyIdAct, &QAction::triggered, menu, [categoryId] {
            if (auto *cb = QGuiApplication::clipboard()) cb->setText(categoryId);
        });

        if (canManage) {
            menu->addSeparator();
            auto *delAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Delete Category"));
            delAct->setProperty("cohavoraDanger", true);
            QObject::connect(delAct, &QAction::triggered, menu,
                             [parent, guildCatalog, guildId, categoryId, catName, tone, prevFocus] {
                const QString body = QCoreApplication::translate(
                    "MeetingUI", "Are you sure you want to delete category \"%1\"? Channels inside it will be kept at top level.").arg(catName);
                auto *box = new QMessageBox(
                    QMessageBox::Warning,
                    QCoreApplication::translate("MeetingUI", "Delete Category"),
                    body,
                    QMessageBox::NoButton,
                    parent ? parent->window() : nullptr);
                box->setAttribute(Qt::WA_DeleteOnClose, true);
                box->setWindowModality(Qt::WindowModal);
                box->setTextFormat(Qt::PlainText);
                box->setAccessibleName(body);
                box->setAccessibleDescription(body);
                AppTheme::setTone(*box, tone);
                auto *cancelBtn = box->addButton(QCoreApplication::translate("MeetingUI", "Cancel"), QMessageBox::RejectRole);
                auto *confirmBtn = box->addButton(QCoreApplication::translate("MeetingUI", "Delete Category"), QMessageBox::DestructiveRole);
                box->setDefaultButton(cancelBtn);
                box->setEscapeButton(cancelBtn);
                ChannelUi::registerTrackedModal(box);
                QPointer<QMessageBox> boxGuard(box);
                QPointer<OpenMeeting::GuildCatalogController> catalogGuard(guildCatalog);
                QObject::connect(box, &QMessageBox::finished, guildCatalog,
                                 [boxGuard, confirmBtn, catalogGuard, guildId, categoryId, prevFocus](int) {
                    if (boxGuard && boxGuard->clickedButton() == confirmBtn && catalogGuard) {
                        catalogGuard->deleteChannel(guildId, categoryId);
                    }
                    if (prevFocus && prevFocus->isVisible() && prevFocus->isEnabled()) {
                        prevFocus->setFocus(Qt::OtherFocusReason);
                    }
                });
                box->open();
            });
        }
    }

    menu->popup(globalPos);
}

// ---------------------------------------------------------------------------
// 2. Channel Context Menu
// ---------------------------------------------------------------------------

void ChannelContextMenus::popupChannelMenu(
        QWidget *parent,
        const QPoint &globalPos,
        const QString &guildId,
        const QString &channelId,
        bool isVoiceChannel,
        OpenMeeting::GuildCatalogController *guildCatalog,
        OpenMeeting::ChannelVoiceSessionController *voiceSession,
        const ChannelMenuCallbacks &callbacks) {
    if (!guildCatalog || guildId.isEmpty() || channelId.isEmpty()) {
        return;
    }
    const auto chOpt = guildCatalog->findChannel(guildId, channelId);
    if (!chOpt) {
        return;
    }
    const auto &ch = *chOpt;
    const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
        ? AppTheme::Tone::Dark
        : AppTheme::Tone::Light;

    auto *menu = new QMenu(parent);
    menu->setAttribute(Qt::WA_DeleteOnClose, true);
    AppTheme::styleMenu(*menu, tone);

    QWidget *hostWindow = parent ? parent->window() : nullptr;
    const QPointer<QWidget> prevFocus = hostWindow ? hostWindow->focusWidget() : QApplication::focusWidget();

    if (isVoiceChannel) {
        auto *joinAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Join Voice Channel"));
        QObject::connect(joinAct, &QAction::triggered, menu, [callbacks, guildId, channelId] {
            if (callbacks.joinVoiceChannel) callbacks.joinVoiceChannel(guildId, channelId);
        });
        menu->addSeparator();
    }

    auto *markReadAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Mark as Read"));
    markReadAct->setEnabled(ch.unreadCount > 0);
    QObject::connect(markReadAct, &QAction::triggered, menu, [guildCatalog, guildId, channelId, seq = ch.lastMsgSeq] {
        if (seq > 0) {
            guildCatalog->markChannelReadLocal(guildId, channelId, seq);
        } else {
            OpenMeeting::SetGuildPrefRequest req;
            req.guildId = guildId;
            req.channelId = channelId;
            req.markReadSeq = -1;
            guildCatalog->setGuildPreference(req);
        }
    });

    const bool isMuted = guildCatalog->isChannelMutedAt(guildId, channelId);
    auto *dndSub = menu->addMenu(isMuted
        ? QCoreApplication::translate("MeetingUI", "Channel Do Not Disturb (On)")
        : QCoreApplication::translate("MeetingUI", "Channel Do Not Disturb"));
    AppTheme::styleMenu(*dndSub, tone);
    populateDndMenu(dndSub, isMuted, [guildCatalog, guildId, channelId](int mins) {
        guildCatalog->setChannelDndDuration(guildId, channelId, mins);
    });

    menu->addSeparator();

    auto *inviteAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Invite Friends"));
    QObject::connect(inviteAct, &QAction::triggered, menu, [callbacks, guildId, channelId, chName = ch.name] {
        if (callbacks.openInviteDialog) callbacks.openInviteDialog(guildId, channelId, chName);
    });

    auto *followAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Follow Channel"));
    followAct->setCheckable(true);
    followAct->setChecked(ch.followed);
    QObject::connect(followAct, &QAction::triggered, menu, [guildCatalog, guildId, channelId](bool checked) {
        OpenMeeting::SetGuildPrefRequest req;
        req.guildId = guildId;
        req.channelId = channelId;
        req.followed = checked;
        guildCatalog->setGuildPreference(req);
    });

    if (isVoiceChannel) {
        const bool curCollapsed = callbacks.isVoiceChannelCollapsed
            ? callbacks.isVoiceChannelCollapsed(channelId)
            : ch.collapsed;
        auto *colVoiceAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Collapse This Voice Channel"));
        colVoiceAct->setCheckable(true);
        colVoiceAct->setChecked(curCollapsed);
        QObject::connect(colVoiceAct, &QAction::triggered, menu, [callbacks, guildId, channelId](bool checked) {
            if (callbacks.setVoiceChannelCollapsed) {
                callbacks.setVoiceChannelCollapsed(guildId, channelId, checked);
            }
        });
    }

    auto *collapseAllAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Collapse All Categories"));
    QObject::connect(collapseAllAct, &QAction::triggered, menu, [callbacks] {
        if (callbacks.collapseAllCategories) callbacks.collapseAllCategories();
    });

    menu->addSeparator();

    auto *locateAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Locate My Channel"));
    locateAct->setEnabled(voiceSession && voiceSession->isInVoiceChannel());
    QObject::connect(locateAct, &QAction::triggered, menu, [callbacks] {
        if (callbacks.locateMyActiveVoice) callbacks.locateMyActiveVoice();
    });

    const qint64 manageFlag = isVoiceChannel
        ? OpenMeeting::GuildPerm::ManageVoiceCh
        : OpenMeeting::GuildPerm::ManageTextCh;
    const bool canManage = guildCatalog->hasChannelPermission(guildId, channelId, manageFlag);
    const bool canEdit = guildCatalog->canEditChannel(guildId, channelId);

    if (canEdit) {
        auto *editAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Edit Channel"));
        QObject::connect(editAct, &QAction::triggered, menu, [callbacks, guildId, channelId] {
            if (callbacks.openEditChannelSettingsTab) {
                callbacks.openEditChannelSettingsTab(guildId, channelId, 0);
            } else if (callbacks.openEditChannelDialog) {
                callbacks.openEditChannelDialog(guildId, channelId);
            }
        });
        auto *permAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Role Permissions"));
        QObject::connect(permAct, &QAction::triggered, menu, [callbacks, guildId, channelId] {
            if (callbacks.openEditChannelSettingsTab) {
                callbacks.openEditChannelSettingsTab(guildId, channelId, 1);
            } else if (callbacks.openEditChannelDialog) {
                callbacks.openEditChannelDialog(guildId, channelId);
            }
        });
    }

    auto *copyIdAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Copy Channel ID"));
    QObject::connect(copyIdAct, &QAction::triggered, menu, [channelId] {
        if (auto *cb = QGuiApplication::clipboard()) cb->setText(channelId);
    });

    if (canManage) {
        menu->addSeparator();
        auto *delAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Delete Channel"));
        delAct->setProperty("cohavoraDanger", true);
        QObject::connect(delAct, &QAction::triggered, menu,
                         [parent, guildCatalog, guildId, channelId, chName = ch.name, tone, prevFocus] {
            const QString body = QCoreApplication::translate(
                "MeetingUI", "Are you sure you want to permanently delete channel \"%1\"? This action cannot be undone.").arg(chName);
            auto *box = new QMessageBox(
                QMessageBox::Warning,
                QCoreApplication::translate("MeetingUI", "Delete Channel"),
                body,
                QMessageBox::NoButton,
                parent ? parent->window() : nullptr);
            box->setAttribute(Qt::WA_DeleteOnClose, true);
            box->setWindowModality(Qt::WindowModal);
            box->setTextFormat(Qt::PlainText);
            box->setAccessibleName(body);
            box->setAccessibleDescription(body);
            AppTheme::setTone(*box, tone);
            auto *cancelBtn = box->addButton(QCoreApplication::translate("MeetingUI", "Cancel"), QMessageBox::RejectRole);
            auto *confirmBtn = box->addButton(QCoreApplication::translate("MeetingUI", "Delete Channel"), QMessageBox::DestructiveRole);
            box->setDefaultButton(cancelBtn);
            box->setEscapeButton(cancelBtn);
            ChannelUi::registerTrackedModal(box);
            QPointer<QMessageBox> boxGuard(box);
            QPointer<OpenMeeting::GuildCatalogController> catalogGuard(guildCatalog);
            QObject::connect(box, &QMessageBox::finished, guildCatalog,
                             [boxGuard, confirmBtn, catalogGuard, guildId, channelId, prevFocus](int) {
                if (boxGuard && boxGuard->clickedButton() == confirmBtn && catalogGuard) {
                    catalogGuard->deleteChannel(guildId, channelId);
                }
                if (prevFocus && prevFocus->isVisible() && prevFocus->isEnabled()) {
                    prevFocus->setFocus(Qt::OtherFocusReason);
                }
            });
            box->open();
        });
    }

    menu->popup(globalPos);
}

// ---------------------------------------------------------------------------
// 3. Member Context Menu (Includes embedded QWidgetAction 0%..200% volume slider!)
// ---------------------------------------------------------------------------

void ChannelContextMenus::popupMemberMenu(
        QWidget *parent,
        const QPoint &globalPos,
        const QString &guildId,
        const QString &userId,
        const QString &rawDisplayName,
        const QString &voiceChannelId,
        OpenMeeting::GuildCatalogController *guildCatalog,
        OpenMeeting::ChannelVoiceSessionController *voiceSession,
        OpenMeeting::ContactCatalogController *contactCatalog,
        OpenMeeting::CallInviteController *callInvite,
        const ChannelMenuCallbacks &callbacks) {
    if (userId.isEmpty() && rawDisplayName.isEmpty()) {
        return;
    }
    const QString cleanName = stripSelfSuffix(rawDisplayName.isEmpty() ? userId : rawDisplayName);
    const QString selfId = OpenMeeting::SessionManager::instance().userId();
    const bool isSelf = (!selfId.isEmpty() && userId == selfId);
    const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
        ? AppTheme::Tone::Dark
        : AppTheme::Tone::Light;
    const auto pal = ChannelUi::resolvePalette();

    auto *menu = new QMenu(parent);
    menu->setAttribute(Qt::WA_DeleteOnClose, true);
    AppTheme::styleMenu(*menu, tone);

    // 1. View Personal Profile (queued onto winParent so dialog never execs inside WA_DeleteOnClose QMenu)
    QPointer<QWidget> winParent(parent ? parent->window() : nullptr);
    QPointer<OpenMeeting::GuildCatalogController> catalogGuard(guildCatalog);
    QPointer<OpenMeeting::ChannelVoiceSessionController> voiceGuard(voiceSession);
    QPointer<OpenMeeting::ContactCatalogController> contactGuard(contactCatalog);
    QPointer<OpenMeeting::CallInviteController> callGuard(callInvite);
    QObject *profileReceiver = winParent ? static_cast<QObject *>(winParent.data()) : QCoreApplication::instance();

    auto *profileAct = menu->addAction(QCoreApplication::translate("MeetingUI", "View Profile"));
    QObject::connect(
        profileAct,
        &QAction::triggered,
        profileReceiver,
        [winParent, isSelf, guildId, userId, cleanName, catalogGuard, voiceGuard, contactGuard, callGuard,
         openDmCb = callbacks.openDirectMessageWithPeer] {
            QWidget *modalParent = winParent ? winParent.data() : nullptr;
            if (isSelf && contactGuard) {
                ChannelUi::ScopedHeapDialog<MeetingUI::UserProfileDialog> dlg(
                    *contactGuard, OpenMeeting::SessionManager::instance(), modalParent);
                dlg.exec();
                return;
            }
            QString roleSummary;
            if (catalogGuard && !guildId.isEmpty()) {
                for (const auto &m : catalogGuard->membersForGuild(guildId)) {
                    if (m.userId == userId) {
                        roleSummary = m.highestRoleName;
                        break;
                    }
                }
            }
            const int vol = voiceGuard ? voiceGuard->participantVolumePercent(userId) : 100;
            ChannelUi::ScopedHeapDialog<PeerProfileCardDialog> dlg(
                userId,
                cleanName,
                roleSummary,
                vol,
                contactGuard.data(),
                callGuard.data(),
                [openDmCb, userId] {
                    if (openDmCb && !userId.isEmpty()) {
                        openDmCb(userId);
                    }
                },
                modalParent);
            dlg.exec();
        },
        Qt::QueuedConnection);

    // 1B. Watch Stream (shown when the member is currently screen sharing in a voice channel)
    if (guildCatalog && !guildId.isEmpty() && !userId.isEmpty() && callbacks.watchMemberStream) {
        QString sharingVoiceChannelId;
        if (const auto gOpt = guildCatalog->findGuild(guildId)) {
            for (const auto &vs : gOpt->voiceStates) {
                if (vs.userId == userId && vs.screenSharing && !vs.channelId.isEmpty()) {
                    sharingVoiceChannelId = vs.channelId;
                    break;
                }
            }
        }
        if (!sharingVoiceChannelId.isEmpty()) {
            auto *watchAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Watch Stream"));
            QObject::connect(watchAct, &QAction::triggered, menu,
                             [cb = callbacks.watchMemberStream, guildId, sharingVoiceChannelId, userId] {
                if (cb) cb(guildId, sharingVoiceChannelId, userId);
            });
        }
    }

    // 2. @Mention
    auto *mentionAct = menu->addAction(QCoreApplication::translate("MeetingUI", "@Mention %1").arg(cleanName));
    QObject::connect(mentionAct, &QAction::triggered, menu, [callbacks, userId, cleanName] {
        if (callbacks.mentionMemberInActiveChat) {
            callbacks.mentionMemberInActiveChat(userId, cleanName);
        }
    });

    // 3. Embedded QWidgetAction 0%..200% Local Volume Slider + Local Mute (for non-self users)
    if (!isSelf && voiceSession && !userId.isEmpty()) {
        menu->addSeparator();

        auto *volAction = new QWidgetAction(menu);
        auto *volContainer = new QWidget(menu);
        auto *volLay = new QVBoxLayout(volContainer);
        volLay->setContentsMargins(14, 6, 14, 8);
        volLay->setSpacing(4);

        auto *volHead = new QHBoxLayout();
        auto *volTitle = new QLabel(QCoreApplication::translate("MeetingUI", "User Volume"), volContainer);
        volTitle->setFont(ChannelUi::pixelFont(12, QFont::Medium));
        volTitle->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(pal.textSecondary.name()));

        const int currentVol = voiceSession->participantVolumePercent(userId);
        auto *volPctLbl = new QLabel(QStringLiteral("%1%").arg(currentVol), volContainer);
        volPctLbl->setFont(ChannelUi::pixelFont(12, QFont::Bold));
        volPctLbl->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(pal.lime.name()));

        volHead->addWidget(volTitle);
        volHead->addStretch(1);
        volHead->addWidget(volPctLbl);
        volLay->addLayout(volHead);

        auto *slider = new QSlider(Qt::Horizontal, volContainer);
        slider->setObjectName(QStringLiteral("channelMemberContextVolumeSlider"));
        slider->setAccessibleName(QCoreApplication::translate("MeetingUI", "Local receive volume for %1").arg(cleanName));
        slider->setRange(0, 200);
        slider->setValue(currentVol);
        slider->setMinimumWidth(164);
        QObject::connect(slider, &QSlider::valueChanged, volContainer, [voiceSession, userId, volPctLbl](int val) {
            volPctLbl->setText(QStringLiteral("%1%").arg(val));
            voiceSession->setParticipantVolumePercent(userId, val);
        });
        volLay->addWidget(slider);

        volAction->setDefaultWidget(volContainer);
        menu->addAction(volAction);

        const bool locallyMuted = voiceSession->isParticipantLocallyMuted(userId);
        auto *localMuteAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Mute User Locally"));
        localMuteAct->setCheckable(true);
        localMuteAct->setChecked(locallyMuted);
        QObject::connect(localMuteAct, &QAction::triggered, menu, [voiceSession, userId](bool checked) {
            voiceSession->setParticipantLocallyMuted(userId, checked);
        });
    }

    // 4. Role Management Submenu (visible to admins / ManageRoles permission)
    if (guildCatalog && !guildId.isEmpty() && !userId.isEmpty() &&
        guildCatalog->hasPermission(guildId, OpenMeeting::GuildPerm::ManageRoles)) {
        if (const auto guildOpt = guildCatalog->findGuild(guildId)) {
            QStringList currentRoleIds;
            for (const auto &gm : guildCatalog->membersForGuild(guildId)) {
                if (gm.userId == userId) {
                    currentRoleIds = gm.roleIds;
                    break;
                }
            }

            std::vector<OpenMeeting::GuildRole> assignableRoles;
            for (const auto &role : guildOpt->roles) {
                if (role.key != QStringLiteral("member")) {
                    assignableRoles.push_back(role);
                }
            }

            if (!assignableRoles.empty()) {
                menu->addSeparator();
                auto *rolesSub = menu->addMenu(QCoreApplication::translate("MeetingUI", "Manage Roles"));
                AppTheme::styleMenu(*rolesSub, tone);

                for (const auto &role : assignableRoles) {
                    auto *roleAct = rolesSub->addAction(role.name);
                    roleAct->setCheckable(true);
                    roleAct->setChecked(currentRoleIds.contains(role.roleId));
                    QObject::connect(roleAct, &QAction::triggered, rolesSub,
                                     [guildCatalog, guildId, userId, roleId = role.roleId, currentRoleIds](bool checked) {
                                         QStringList nextRoles = currentRoleIds;
                                         if (checked) {
                                             if (!nextRoles.contains(roleId)) nextRoles.push_back(roleId);
                                         } else {
                                             nextRoles.removeAll(roleId);
                                         }
                                         OpenMeeting::UpdateGuildMemberRolesRequest req;
                                         req.guildId = guildId;
                                         req.targetUserId = userId;
                                         req.roleIds = nextRoles;
                                         guildCatalog->updateMemberRoles(req);
                                     });
                }
            }
        }
    }

    // 5. Kick from active voice channel (visible when target is in voice & local user has KickVoice perm)
    QString effectiveVoiceChId = voiceChannelId;
    if (effectiveVoiceChId.isEmpty() && guildCatalog && !guildId.isEmpty()) {
        if (const auto vs = guildCatalog->findVoiceMemberState(guildId, userId)) {
            effectiveVoiceChId = vs->channelId;
        }
    }
    if (!isSelf && !effectiveVoiceChId.isEmpty() && guildCatalog && !guildId.isEmpty() &&
        guildCatalog->hasPermission(guildId, OpenMeeting::GuildPerm::KickVoice)) {
        menu->addSeparator();
        auto *kickAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Disconnect from Voice Channel"));
        kickAct->setProperty("cohavoraDanger", true);
        QObject::connect(kickAct, &QAction::triggered, menu, [guildCatalog, guildId, effectiveVoiceChId, userId] {
            OpenMeeting::KickVoiceMemberRequest req;
            req.guildId = guildId;
            req.channelId = effectiveVoiceChId;
            req.targetUserId = userId;
            guildCatalog->kickVoiceMember(req);
        });
    }

    // 6. Server Blacklist (visible to guild owner or Admin, never targeting self or owner)
    if (!isSelf && guildCatalog && !guildId.isEmpty() && !userId.isEmpty()) {
        const auto guildOpt = guildCatalog->findGuild(guildId);
        const bool isOwnerSelf = guildOpt && !selfId.isEmpty() && guildOpt->ownerUserId == selfId;
        const bool isTargetOwner = guildOpt && guildOpt->ownerUserId == userId;
        const bool canBan = isOwnerSelf || guildCatalog->hasPermission(guildId, OpenMeeting::GuildPerm::Admin);
        if (canBan && !isTargetOwner) {
            if (effectiveVoiceChId.isEmpty() || !guildCatalog->hasPermission(guildId, OpenMeeting::GuildPerm::KickVoice)) {
                menu->addSeparator();
            }
            auto *banAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Add to Server Blacklist..."));
            banAct->setProperty("cohavoraDanger", true);
            QObject::connect(
                banAct,
                &QAction::triggered,
                profileReceiver,
                [winParent, catalogGuard, guildId, userId, cleanName] {
                    if (!catalogGuard) return;
                    QWidget *modalParent = winParent ? winParent.data() : nullptr;
                    const bool ok = ChannelUi::showThemedConfirmBox(
                        modalParent,
                        QMessageBox::Warning,
                        QCoreApplication::translate("MeetingUI", "Add to Server Blacklist"),
                        QCoreApplication::translate("MeetingUI", "Are you sure you want to blacklist \"%1\"? They will be removed from this server and blocked from rejoining.").arg(cleanName),
                        QCoreApplication::translate("MeetingUI", "Add to Blacklist"),
                        QCoreApplication::translate("MeetingUI", "Cancel"),
                        QMessageBox::DestructiveRole);
                    if (!ok || !catalogGuard) return;
                    OpenMeeting::BanGuildMemberRequest req;
                    req.guildId = guildId;
                    req.targetUserId = userId;
                    catalogGuard->banGuildMember(req);
                },
                Qt::QueuedConnection);
        }
    }

    menu->popup(globalPos);
}

} // namespace MeetingUI
