// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/text_channel_workspace_widget.h"

#include "src/core/guild/channel_chat_controller.h"
#include "src/core/guild/channel_voice_session_controller.h"
#include "src/core/guild/dnd_schedule_policy.h"
#include "src/core/guild/guild_catalog_controller.h"
#include "src/net/session_manager.h"
#include "src/ui/channel/channel_context_menus.h"
#include "src/ui/style/design_tokens.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtGui/QClipboard>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QShowEvent>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {

TextChannelWorkspaceWidget::TextChannelWorkspaceWidget(
        OpenMeeting::GuildCatalogController *guildCatalog,
        OpenMeeting::ChannelChatController *channelChat,
        OpenMeeting::ChannelVoiceSessionController *voiceSession,
        QWidget *parent)
    : QWidget(parent)
    , _guildCatalog(guildCatalog)
    , _channelChat(channelChat)
    , _voiceSession(voiceSession) {
    setObjectName(QStringLiteral("channelTextWorkspaceWidget"));

    _searchDebounceTimer.setSingleShot(true);
    _searchDebounceTimer.setInterval(260);
    connect(&_searchDebounceTimer, &QTimer::timeout,
            this, &TextChannelWorkspaceWidget::triggerInChannelSearch);

    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // -----------------------------------------------------------------------
    // 1. Center Text Chat Column
    // -----------------------------------------------------------------------
    auto *centerCol = new QWidget(this);
    auto *centerLay = new QVBoxLayout(centerCol);
    centerLay->setContentsMargins(0, 0, 0, 0);
    centerLay->setSpacing(0);

    auto *topBar = new QWidget(centerCol);
    topBar->setFixedHeight(48);
    auto *topRow = new QHBoxLayout(topBar);
    topRow->setContentsMargins(16, 0, 14, 0);
    topRow->setSpacing(6);

    _hashIconLabel = new QLabel(topBar);
    _hashIconLabel->setFixedSize(16, 16);
    topRow->addWidget(_hashIconLabel, 0, Qt::AlignVCenter);

    _channelTitleLabel = new QLabel(topBar);
    _channelTitleLabel->setFont(ChannelUi::pixelFont(14, QFont::Bold));
    topRow->addWidget(_channelTitleLabel, 0, Qt::AlignVCenter);

    _channelDndBadgeLabel = new QLabel(topBar);
    _channelDndBadgeLabel->setFixedSize(14, 14);
    _channelDndBadgeLabel->hide();
    topRow->addWidget(_channelDndBadgeLabel, 0, Qt::AlignVCenter);

    _channelStarBadgeLabel = new QLabel(topBar);
    _channelStarBadgeLabel->setFixedSize(14, 14);
    _channelStarBadgeLabel->hide();
    topRow->addWidget(_channelStarBadgeLabel, 0, Qt::AlignVCenter);

    _channelTopicLabel = new QLabel(topBar);
    _channelTopicLabel->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    topRow->addWidget(_channelTopicLabel, 1, Qt::AlignVCenter);

    _inviteBtn = new QPushButton(topBar);
    _inviteBtn->setObjectName(QStringLiteral("channelTextHeaderInviteBtn"));
    _inviteBtn->setFixedHeight(28);
    _inviteBtn->setCursor(Qt::PointingHandCursor);
    connect(_inviteBtn, &QPushButton::clicked, this, [this] {
        if (!_guildId.isEmpty()) {
            emit inviteToChannelRequested(_guildId, _channelId, _channelName);
        }
    });
    topRow->addWidget(_inviteBtn, 0, Qt::AlignVCenter);
    centerLay->addWidget(topBar);

    // Collapsible in-channel keyword search bar
    _searchBar = new QWidget(centerCol);
    _searchBar->setFixedHeight(38);
    auto *searchRow = new QHBoxLayout(_searchBar);
    searchRow->setContentsMargins(16, 4, 14, 4);
    searchRow->setSpacing(8);

    _searchEdit = new QLineEdit(_searchBar);
    _searchEdit->setObjectName(QStringLiteral("channelInChannelSearchEdit"));
    _searchEdit->setFixedHeight(28);
    _searchEdit->setClearButtonEnabled(true);
    connect(_searchEdit, &QLineEdit::textChanged, this, [this](const QString &) {
        _searchDebounceTimer.start();
    });
    searchRow->addWidget(_searchEdit, 1);

    _searchCountLabel = new QLabel(_searchBar);
    _searchCountLabel->setFont(ChannelUi::pixelFont(11, QFont::Medium));
    searchRow->addWidget(_searchCountLabel, 0);

    _closeSearchBtn = new QPushButton(_searchBar);
    _closeSearchBtn->setObjectName(QStringLiteral("channelCloseSearchBarBtn"));
    _closeSearchBtn->setFixedSize(24, 24);
    _closeSearchBtn->setCursor(Qt::PointingHandCursor);
    _closeSearchBtn->setFlat(true);
    connect(_closeSearchBtn, &QPushButton::clicked, this, [this] {
        toggleSearchBar();
    });
    searchRow->addWidget(_closeSearchBtn, 0);
    _searchBar->hide();
    centerLay->addWidget(_searchBar);

    // Message List View (100% MVD)
    _messageListView = new QListView(centerCol);
    _messageListView->setObjectName(QStringLiteral("channelTextMessageListView"));
    _messageListView->setFrameShape(QFrame::NoFrame);
    _messageListView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _messageListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _messageListView->setSelectionMode(QAbstractItemView::NoSelection);
    _messageListView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _messageListView->setMouseTracking(true);
    _messageListView->setUniformItemSizes(false);
    _messageListView->setResizeMode(QListView::Adjust);
    _messageListView->setContextMenuPolicy(Qt::CustomContextMenu);
    _messageListView->viewport()->setAutoFillBackground(false);

    _messageModel = new ChannelMessageListModel(_messageListView);
    _messageDelegate = new ChannelMessageItemDelegate(_messageModel, false, _messageListView);
    _messageListView->setModel(_messageModel);
    _messageListView->setItemDelegate(_messageDelegate);
    _messageListView->installEventFilter(this);
    attachChatMediaAndAnimationDriver(_messageListView, _messageModel, _messageDelegate);

    connect(_messageListView, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const auto [idx, globalPos] = ChannelUi::resolveContextMenuTarget(_messageListView, pos);
        if (!idx.isValid() || !_messageModel) return;
        const UnifiedChatMessage *msg = _messageModel->itemAt(idx.row());
        if (!msg || msg->isDateDivider || msg->kind == QStringLiteral("system")) return;
        if (_messageListView->viewport()->rect().contains(pos) &&
            _messageDelegate->isPointOnAvatar(_messageListView->visualRect(idx), idx, pos)) {
            if (!_guildId.isEmpty()) {
                emit memberContextMenuRequested(_guildId, msg->senderUserId, msg->senderNickname, QString(), globalPos);
            }
            return;
        }
        if (!msg->deleted) {
            showMessageMoreMenu(msg->messageId, msg->content, msg->pinned, msg->senderUserId, globalPos);
        }
    });

    connect(_messageDelegate, &ChannelMessageItemDelegate::voiceInviteJoinRequested,
            this, [this](const QString &gId, const QString &cId) {
                const QString targetGuild = gId.isEmpty() ? _guildId : gId;
                if (!targetGuild.isEmpty() && !cId.isEmpty()) {
                    emit joinVoiceChannelRequested(targetGuild, cId);
                }
            });
    connect(_messageDelegate, &ChannelMessageItemDelegate::reactionToggleRequested,
            this, [this](const QString &messageId, const QString &emoji) {
                if (_channelChat && !_guildId.isEmpty() && !_channelId.isEmpty()) {
                    _channelChat->toggleReaction(_guildId, _channelId, messageId, emoji);
                }
            });
    connect(_messageDelegate, &ChannelMessageItemDelegate::quickEmojiPickerRequested,
            this, [this](const QString &messageId, const QPoint &globalPos) {
                showQuickEmojiPopup(this, globalPos, [this, messageId](const QString &emoji) {
                    if (_channelChat && !_guildId.isEmpty() && !_channelId.isEmpty()) {
                        _channelChat->toggleReaction(_guildId, _channelId, messageId, emoji);
                    }
                });
            });
    connect(_messageDelegate, &ChannelMessageItemDelegate::replyRequested,
            this, [this](const QString &messageId, const QString &sender, const QString &preview) {
                if (_composer) {
                    _composer->setReplyContext(messageId, sender, preview);
                }
            });
    connect(_messageDelegate, &ChannelMessageItemDelegate::messageMoreMenuRequested,
            this, &TextChannelWorkspaceWidget::showMessageMoreMenu);
    connect(_messageDelegate, &ChannelMessageItemDelegate::senderContextMenuRequested,
            this, [this](const QString &userId, const QString &dispName, const QPoint &globalPos) {
                if (!_guildId.isEmpty()) {
                    emit memberContextMenuRequested(_guildId, userId, dispName, QString(), globalPos);
                }
            });

    connect(_messageListView->verticalScrollBar(), &QScrollBar::valueChanged,
            this, [this](int val) {
                if (val == 0 && !_searchBarVisible && _channelChat &&
                    !_guildId.isEmpty() && !_channelId.isEmpty() &&
                    _channelChat->hasMoreHistory(_guildId, _channelId)) {
                    _channelChat->loadOlderHistory(_guildId, _channelId);
                }
            });

    centerLay->addWidget(_messageListView, 1);

    // Floating rounded composer
    _composer = new ChannelChatComposerWidget(centerCol);
    connect(_composer, &ChannelChatComposerWidget::messageSubmitted,
            this, [this](const QString &text, const QString &replyToId, const QStringList &mentions) {
                if (_channelChat && !_guildId.isEmpty() && !_channelId.isEmpty()) {
                    _channelChat->sendTextMessage(_guildId, _channelId, text, replyToId, mentions);
                }
            });
    connect(_composer, &ChannelChatComposerWidget::imageSubmitted,
            this, [this](const QString &imageUrl, int imageWidth, int imageHeight, const QString &replyToId) {
                if (_channelChat && !_guildId.isEmpty() && !_channelId.isEmpty()) {
                    _channelChat->sendImageMessage(
                        _guildId, _channelId, imageUrl, imageWidth, imageHeight, QString(), replyToId);
                }
            });
    connect(_composer, &ChannelChatComposerWidget::stickerSubmitted,
            this, [this](const QString &stickerId, const QString &replyToId) {
                if (_channelChat && !_guildId.isEmpty() && !_channelId.isEmpty()) {
                    _channelChat->sendStickerMessage(_guildId, _channelId, stickerId, replyToId);
                }
            });
    connect(_composer, &ChannelChatComposerWidget::sendVoiceInviteRequested,
            this, [this] {
                if (!_channelChat || _guildId.isEmpty() || _channelId.isEmpty()) return;
                if (_voiceSession && _voiceSession->isInVoiceChannel() &&
                    _voiceSession->activeGuildId() == _guildId) {
                    _channelChat->sendVoiceInviteMessage(
                        _guildId,
                        _channelId,
                        _voiceSession->activeChannelId(),
                        _voiceSession->activeChannelName());
                } else if (_guildCatalog) {
                    // Pick first voice channel in guild if user isn't currently connected
                    if (const auto g = _guildCatalog->findGuild(_guildId)) {
                        for (const auto &ch : g->channels) {
                            if (ch.isVoice()) {
                                _channelChat->sendVoiceInviteMessage(
                                    _guildId, _channelId, ch.channelId, ch.name);
                                return;
                            }
                        }
                    }
                }
            });
    centerLay->addWidget(_composer);
    root->addWidget(centerCol, 1);

    // -----------------------------------------------------------------------
    // 2. Right-1 Collapsible 218px Member Roster (100% MVD)
    // -----------------------------------------------------------------------
    _memberRosterView = new GuildMemberRosterView(this);
    connect(_memberRosterView, &GuildMemberRosterView::quickInviteCardClicked, this, [this] {
        if (!_guildId.isEmpty()) {
            emit inviteToChannelRequested(_guildId, _channelId, _channelName);
        }
    });
    connect(_memberRosterView, &GuildMemberRosterView::memberContextMenuRequested,
            this, [this](const QString &uid, const QString &name, const QString &vcId, const QPoint &pos) {
                if (!_guildId.isEmpty()) {
                    emit memberContextMenuRequested(_guildId, uid, name, vcId, pos);
                }
            });
    root->addWidget(_memberRosterView, 0);

    // -----------------------------------------------------------------------
    // 3. Rightmost 42px Narrow Tool Rail
    // -----------------------------------------------------------------------
    _rightToolRail = new QWidget(this);
    _rightToolRail->setObjectName(QStringLiteral("channelTextRightToolRail"));
    _rightToolRail->setFixedWidth(kRightToolRailWidth);
    auto *railLay = new QVBoxLayout(_rightToolRail);
    railLay->setContentsMargins(6, 10, 6, 10);
    railLay->setSpacing(8);

    auto makeRailBtn = [&](const QString &objName) {
        auto *btn = new QPushButton(_rightToolRail);
        btn->setObjectName(objName);
        btn->setFixedSize(30, 30);
        btn->setCursor(Qt::PointingHandCursor);
        railLay->addWidget(btn, 0, Qt::AlignHCenter);
        return btn;
    };

    _railDndBtn = makeRailBtn(QStringLiteral("channelRailDndBtn"));
    connect(_railDndBtn, &QPushButton::clicked, this, [this] {
        showChannelDndQuickMenu();
    });

    _railPinsBtn = makeRailBtn(QStringLiteral("channelRailPinsBtn"));
    connect(_railPinsBtn, &QPushButton::clicked, this, [this] {
        showPinnedMessagesPopover();
    });

    _railMembersToggleBtn = makeRailBtn(QStringLiteral("channelRailMembersToggleBtn"));
    connect(_railMembersToggleBtn, &QPushButton::clicked, this, [this] {
        _memberRosterVisible = !_memberRosterVisible;
        _memberRosterView->setVisible(_memberRosterVisible);
        refreshTheme();
    });

    _railSearchToggleBtn = makeRailBtn(QStringLiteral("channelRailSearchToggleBtn"));
    connect(_railSearchToggleBtn, &QPushButton::clicked, this, [this] {
        toggleSearchBar();
    });

    railLay->addStretch(1);
    root->addWidget(_rightToolRail, 0);

    // Wire controller updates
    if (_channelChat) {
        connect(_channelChat, &OpenMeeting::ChannelChatController::messagesChanged,
                this, [this](const QString &gId, const QString &cId) {
                    if (gId == _guildId && cId == _channelId) {
                        syncChannelHeaderAndMessages();
                    }
                });
        connect(_channelChat, &OpenMeeting::ChannelChatController::messageAppended,
                this, [this](const QString &gId, const QString &cId, const OpenMeeting::ChannelMessage &) {
                    if (gId == _guildId && cId == _channelId) {
                        syncChannelHeaderAndMessages();
                        if (isVisible()) {
                            _channelChat->acknowledgeActiveChannelRead();
                        }
                    }
                });
        connect(_channelChat, &OpenMeeting::ChannelChatController::messageUpdated,
                this, [this](const QString &gId, const QString &cId, const OpenMeeting::ChannelMessage &) {
                    if (gId == _guildId && cId == _channelId) {
                        syncChannelHeaderAndMessages();
                    }
                });
        connect(_channelChat, &OpenMeeting::ChannelChatController::messageDeleted,
                this, [this](const QString &gId, const QString &cId, const QString &) {
                    if (gId == _guildId && cId == _channelId) {
                        syncChannelHeaderAndMessages();
                    }
                });
        connect(_channelChat, &OpenMeeting::ChannelChatController::searchResultsChanged,
                this, [this] {
                    if (_searchBarVisible && !_searchEdit->text().trimmed().isEmpty()) {
                        syncChannelHeaderAndMessages();
                    }
                });
    }

    retranslateUi();
    refreshTheme();
}

TextChannelWorkspaceWidget::~TextChannelWorkspaceWidget() {
    if (_pinnedPopover) {
        _pinnedPopover->hide();
        MeetingUI::Platform::DisconnectUiaForWidgetTree(_pinnedPopover);
        MeetingUI::Platform::ScheduleUiaIdleCleanup();
        _pinnedPopover->deleteLater();
        _pinnedPopover = nullptr;
    }
}

void TextChannelWorkspaceWidget::setActiveTextChannel(const QString &guildId, const QString &channelId) {
    const bool changed = (_guildId != guildId || _channelId != channelId);
    _guildId = guildId;
    _channelId = channelId;
    if (changed && _composer) _composer->resetConversation();

    if (changed) {
        if (_searchBarVisible) {
            _searchEdit->clear();
            if (_channelChat) _channelChat->clearSearchResults();
        }
        if (_channelChat && !_guildId.isEmpty() && !_channelId.isEmpty()) {
            _channelChat->setActiveChannel(_guildId, _channelId, isVisible());
            if (isVisible()) {
                _channelChat->acknowledgeActiveChannelRead();
            }
        }
        if (_guildCatalog && !_guildId.isEmpty()) {
            _guildCatalog->refreshGuildMembers(_guildId);
        }
    }
    if (!isVisible()) {
        return;
    }
    syncChannelHeaderAndMessages();
}

void TextChannelWorkspaceWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if (_channelChat && !_guildId.isEmpty() && !_channelId.isEmpty()) {
        _channelChat->setActiveChannel(_guildId, _channelId, true);
        _channelChat->acknowledgeActiveChannelRead();
    }
    syncChannelHeaderAndMessages();
}

bool TextChannelWorkspaceWidget::eventFilter(QObject *watched, QEvent *event) {
    if (watched == _messageListView && _messageListView && event && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (!ke->isAutoRepeat() &&
            (ke->key() == Qt::Key_Menu ||
             (ke->key() == Qt::Key_F10 && (ke->modifiers() & Qt::ShiftModifier)))) {
            const QModelIndex idx = _messageListView->currentIndex();
            if (idx.isValid() && _messageModel) {
                const UnifiedChatMessage *msg = _messageModel->itemAt(idx.row());
                if (msg && !msg->isDateDivider && msg->kind != QStringLiteral("system") && !msg->deleted) {
                    const QRect vr = _messageListView->visualRect(idx);
                    const QPoint globalPos = _messageListView->viewport()->mapToGlobal(
                        vr.isValid() ? vr.center() : _messageListView->viewport()->rect().center());
                    showMessageMoreMenu(msg->messageId, msg->content, msg->pinned, msg->senderUserId, globalPos);
                    return true;
                }
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void TextChannelWorkspaceWidget::syncChannelHeaderAndMessages() {
    if (!isVisible()) {
        return;
    }
    _messageModel->setSelfUserId(OpenMeeting::SessionManager::instance().userId());

    bool channelMuted = false;
    bool channelFollowed = false;
    QString topic;

    if (_guildCatalog && !_guildId.isEmpty() && !_channelId.isEmpty()) {
        if (const auto ch = _guildCatalog->findChannel(_guildId, _channelId)) {
            _channelName = ch->name;
            topic = ch->topic.trimmed();
            channelMuted = _guildCatalog->isChannelMutedAt(_guildId, _channelId);
            channelFollowed = ch->followed;
        }
    }

    _channelTitleLabel->setText(_channelName.isEmpty()
        ? QCoreApplication::translate("MeetingUI", "Text Channel")
        : _channelName);

    const QFontMetrics tfm(_channelTopicLabel->font());
    _channelTopicLabel->setText(topic.isEmpty()
        ? QString()
        : tfm.elidedText(QStringLiteral("·  %1").arg(topic), Qt::ElideRight, 360));

    _channelDndBadgeLabel->setVisible(channelMuted);
    _channelStarBadgeLabel->setVisible(channelFollowed);

    _composer->setPlaceholderText(
        QCoreApplication::translate("MeetingUI", "Message #%1 — Enter to send (Shift+Enter for new line)...")
            .arg(_channelName.isEmpty() ? QStringLiteral("general") : _channelName));

    if (!_channelChat || _guildId.isEmpty() || _channelId.isEmpty()) {
        _messageModel->clearMessages();
        return;
    }

    auto *sb = _messageListView->verticalScrollBar();
    const bool nearBottom = !sb || (sb->maximum() - sb->value() <= 52);

    const QString query = _searchBarVisible ? _searchEdit->text().trimmed() : QString();
    if (!query.isEmpty()) {
        const auto &results = _channelChat->searchResults();
        _searchCountLabel->setText(
            QCoreApplication::translate("MeetingUI", "%1 results").arg(results.size()));
        _messageModel->setChannelMessages(results, _guildId);
    } else {
        if (_searchBarVisible) {
            _searchCountLabel->clear();
        }
        _messageModel->setChannelMessages(
            _channelChat->messagesForChannel(_guildId, _channelId),
            _guildId);
        if (nearBottom) {
            _messageListView->scrollToBottom();
        }
    }
}

void TextChannelWorkspaceWidget::syncMemberRoster(
        const QSet<QString> &speakingUserIds,
        const QSet<QString> &locallyMutedUserIds) {
    if (!isVisible() || !_guildCatalog || !_memberRosterView || _guildId.isEmpty()) {
        return;
    }
    const auto gOpt = _guildCatalog->findGuild(_guildId);
    _memberRosterView->model()->setMembers(
        _guildCatalog->membersForGuild(_guildId),
        gOpt ? &(*gOpt) : nullptr,
        speakingUserIds,
        locallyMutedUserIds);
}

void TextChannelWorkspaceWidget::insertMentionIntoComposer(
        const QString &displayName,
        const QString &userId) {
    if (_composer) {
        _composer->insertMention(displayName, userId);
    }
}

void TextChannelWorkspaceWidget::toggleSearchBar() {
    _searchBarVisible = !_searchBarVisible;
    _searchBar->setVisible(_searchBarVisible);
    if (_searchBarVisible) {
        _searchEdit->setFocus();
    } else {
        _searchEdit->clear();
        if (_channelChat) {
            _channelChat->clearSearchResults();
        }
        syncChannelHeaderAndMessages();
    }
    refreshTheme();
}

void TextChannelWorkspaceWidget::triggerInChannelSearch() {
    if (!_channelChat || _guildId.isEmpty() || _channelId.isEmpty()) {
        return;
    }
    const QString q = _searchEdit->text().trimmed();
    if (q.isEmpty()) {
        _channelChat->clearSearchResults();
        syncChannelHeaderAndMessages();
        return;
    }
    OpenMeeting::ChannelMessageSearchRequest req;
    req.guildId = _guildId;
    req.channelId = _channelId;
    req.keyword = q;
    req.limit = 50;
    _channelChat->searchMessages(req);
}

void TextChannelWorkspaceWidget::showChannelDndQuickMenu() {
    if (!_guildCatalog || _guildId.isEmpty() || _channelId.isEmpty()) {
        return;
    }
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose, true);
    AppTheme::styleMenu(
        *menu,
        AppTheme::effectiveTheme() == AppTheme::Theme::Dark
            ? AppTheme::Tone::Dark
            : AppTheme::Tone::Light);

    const bool currentlyMuted = _guildCatalog->isChannelMutedAt(_guildId, _channelId);
    QPointer<OpenMeeting::GuildCatalogController> catalogGuard(_guildCatalog);
    const QString gId = _guildId;
    const QString cId = _channelId;
    ChannelContextMenus::populateDndMenu(menu, currentlyMuted, [catalogGuard, gId, cId](int mins) {
        if (catalogGuard) {
            catalogGuard->setChannelDndDuration(gId, cId, mins);
        }
    });

    const QPoint pos = _railDndBtn->mapToGlobal(QPoint(-180, _railDndBtn->height() + 4));
    menu->popup(pos);
}

void TextChannelWorkspaceWidget::showPinnedMessagesPopover() {
    if (_pinnedPopover) {
        _pinnedPopover->hide();
        MeetingUI::Platform::DisconnectUiaForWidgetTree(_pinnedPopover);
        MeetingUI::Platform::ScheduleUiaIdleCleanup();
        _pinnedPopover->deleteLater();
        _pinnedPopover = nullptr;
        return;
    }
    if (!_channelChat || _guildId.isEmpty() || _channelId.isEmpty()) {
        return;
    }

    const auto pal = ChannelUi::resolvePalette();
    auto *pop = new ChannelUi::ChannelPopupFrame(this);
    pop->setObjectName(QStringLiteral("channelPinnedMessagesPopover"));
    pop->setAccessibleName(QCoreApplication::translate("MeetingUI", "Channel Pinned Messages Popover"));
    pop->setFixedSize(368, 388);

    auto *lay = new QVBoxLayout(pop);
    lay->setContentsMargins(16, 14, 16, 14);
    lay->setSpacing(6);

    auto *title = new QLabel(QCoreApplication::translate("MeetingUI", "📌 Pinned Messages"), pop);
    title->setFont(ChannelUi::pixelFont(13, QFont::Bold));
    title->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(pal.textPrimary.name()));
    lay->addWidget(title);

    // 100% MVD Pinned Messages QListView
    auto *pinView = new QListView(pop);
    pinView->setObjectName(QStringLiteral("channelPinnedMessagesListView"));
    pinView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Channel Pinned Messages List"));
    pinView->setFrameShape(QFrame::NoFrame);
    pinView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    pinView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    pinView->setSelectionMode(QAbstractItemView::NoSelection);
    pinView->setUniformItemSizes(false);
    pinView->setResizeMode(QListView::Adjust);
    pinView->setMouseTracking(true);
    pinView->setAutoFillBackground(false);
    Style::setSurfaceRole(*pinView, Style::SurfaceRole::ContentTransparent);
    pinView->viewport()->setAutoFillBackground(false);
    Style::setSurfaceRole(*pinView->viewport(), Style::SurfaceRole::ContentTransparent);

    auto *pinModel = new ChannelMessageListModel(pinView);
    pinModel->setSelfUserId(OpenMeeting::SessionManager::instance().userId());
    auto *pinDel = new ChannelMessageItemDelegate(pinModel, true, pinView);
    pinDel->setAllowReactions(false);
    pinView->setModel(pinModel);
    pinView->setItemDelegate(pinDel);

    QPointer<TextChannelWorkspaceWidget> self(this);
    QPointer<QFrame> popGuard(pop);
    QPointer<ChannelMessageListModel> modelGuard(pinModel);
    QPointer<QLabel> titleGuard(title);
    const QString guildId = _guildId;
    const QString channelId = _channelId;

    const auto refreshPins = [self, popGuard, modelGuard, titleGuard, guildId, channelId]() {
        if (!self || !self->_channelChat || !popGuard || !modelGuard || !titleGuard) {
            return;
        }
        const auto pins = self->_channelChat->pinnedMessagesForChannel(guildId, channelId);
        titleGuard->setText(QCoreApplication::translate("MeetingUI", "Pinned Messages (%1)").arg(pins.size()));
        modelGuard->setChannelMessages(pins, guildId);
    };
    refreshPins();

    connect(pinDel, &ChannelMessageItemDelegate::messageMoreMenuRequested,
            pop, [self, popGuard, modelGuard, titleGuard, guildId, channelId, refreshPins](
                     const QString &msgId, const QString &, bool, const QString &, const QPoint &) {
                if (!self || !self->_channelChat || !popGuard || !modelGuard || !titleGuard) {
                    return;
                }
                self->_channelChat->setMessagePinned(
                    guildId, channelId, msgId, false,
                    [self, popGuard, modelGuard, titleGuard, refreshPins](
                        bool, const OpenMeeting::ChannelMessage &, const OpenMeeting::HttpError &) {
                        if (!self || !popGuard || !modelGuard || !titleGuard) {
                            return;
                        }
                        refreshPins();
                    });
            });

    _channelChat->loadPinnedMessages(
        guildId, channelId,
        [self, popGuard, modelGuard, titleGuard, refreshPins](
            bool, const OpenMeeting::ChannelMessageHistoryResponse &, const OpenMeeting::HttpError &) {
            if (!self || !popGuard || !modelGuard || !titleGuard) {
                return;
            }
            refreshPins();
        });

    lay->addWidget(pinView, 1);
    _pinnedPopover = pop;

    const QPoint anchor = _railPinsBtn->mapToGlobal(QPoint(-pop->width() - 6, 0));
    pop->move(anchor);
    pop->show();
}

void TextChannelWorkspaceWidget::showMessageMoreMenu(
        const QString &messageId,
        const QString &content,
        bool pinned,
        const QString &senderUserId,
        const QPoint &globalPos) {
    ChannelContextMenus::popupMessageMoreMenu(
        this,
        globalPos,
        _guildId,
        _channelId,
        messageId,
        content,
        pinned,
        senderUserId,
        _guildCatalog,
        _channelChat);
}

void TextChannelWorkspaceWidget::refreshTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = devicePixelRatioF();

    setStyleSheet(QStringLiteral("QWidget#channelTextWorkspaceWidget { background: %1; }")
        .arg(ChannelUi::qss(pal.workspaceBg)));

    if (_hashIconLabel) {
        _hashIconLabel->setPixmap(_icons.pixmap(ChannelUi::Glyph::Hash, 16, pal.textMuted, dpr));
    }
    if (_channelTitleLabel) {
        _channelTitleLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent;").arg(pal.textPrimary.name()));
    }
    if (_channelTopicLabel) {
        _channelTopicLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent;").arg(pal.textMuted.name()));
    }
    if (_channelDndBadgeLabel) {
        _channelDndBadgeLabel->setPixmap(_icons.pixmap(ChannelUi::Glyph::BellOff, 13, pal.textMuted, dpr));
    }
    if (_channelStarBadgeLabel) {
        _channelStarBadgeLabel->setPixmap(_icons.pixmap(ChannelUi::Glyph::StarFilled, 13, pal.warning, dpr));
    }
    if (_inviteBtn) {
        _inviteBtn->setFont(ChannelUi::pixelFont(12, QFont::Medium));
        _inviteBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::UserPlus, 13, pal.textPrimary, dpr)));
        _inviteBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 0 10px; }"
            "QPushButton:hover { background: %4; }")
            .arg(ChannelUi::qss(pal.cardBg), pal.textPrimary.name(), ChannelUi::qss(pal.border), ChannelUi::qss(pal.hoverBg)));
    }

    if (_searchBar) {
        _searchBar->setStyleSheet(QStringLiteral(
            "background: %1; border-bottom: 1px solid %2;")
            .arg(ChannelUi::qss(pal.cardBg), ChannelUi::qss(pal.borderSubtle)));
    }
    if (_searchEdit) {
        _searchEdit->setStyleSheet(QStringLiteral(
            "QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 0 8px; }")
            .arg(ChannelUi::qss(pal.inputBg), pal.textPrimary.name(), ChannelUi::qss(pal.border)));
    }
    if (_searchCountLabel) {
        _searchCountLabel->setStyleSheet(
            QStringLiteral("color: %1; border: none;").arg(pal.textMuted.name()));
    }
    if (_closeSearchBtn) {
        _closeSearchBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::CloseCross, 13, pal.textMuted, dpr)));
    }

    if (_rightToolRail) {
        _rightToolRail->setStyleSheet(QStringLiteral(
            "QWidget#channelTextRightToolRail { background: %1; border-left: 1px solid %2; }")
            .arg(ChannelUi::qss(pal.railBg), ChannelUi::qss(pal.borderSubtle)));
    }

    const bool chMuted = _guildCatalog && !_guildId.isEmpty() && !_channelId.isEmpty() &&
        _guildCatalog->isChannelMutedAt(_guildId, _channelId);

    auto styleRailBtn = [&](QPushButton *btn, ChannelUi::Glyph glyph, bool activeLime, bool activeWarn) {
        if (!btn) return;
        const QColor fg = activeLime ? pal.lime : (activeWarn ? pal.danger : pal.textSecondary);
        btn->setIcon(QIcon(_icons.pixmap(glyph, 16, fg, dpr)));
        btn->setIconSize(QSize(16, 16));
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; border: none; border-radius: 7px; }"
            "QPushButton:hover { background: %2; }")
            .arg(activeLime ? ChannelUi::qss(pal.limeSoft) : QStringLiteral("transparent"),
                 ChannelUi::qss(pal.hoverBg)));
    };

    styleRailBtn(_railDndBtn, chMuted ? ChannelUi::Glyph::BellOff : ChannelUi::Glyph::Bell, false, chMuted);
    styleRailBtn(_railPinsBtn, ChannelUi::Glyph::Pin, false, false);
    styleRailBtn(_railMembersToggleBtn, ChannelUi::Glyph::Users, _memberRosterVisible, false);
    styleRailBtn(_railSearchToggleBtn, ChannelUi::Glyph::Search, _searchBarVisible, false);

    if (_composer) _composer->refreshTheme();
    if (_memberRosterView) _memberRosterView->refreshTheme();
    if (_messageListView) _messageListView->viewport()->update();
    update();
}

void TextChannelWorkspaceWidget::retranslateUi() {
    setAccessibleName(QCoreApplication::translate("MeetingUI", "Text Channel Workspace"));
    if (_inviteBtn) {
        _inviteBtn->setText(QCoreApplication::translate("MeetingUI", " Invite"));
        _inviteBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Invite Friends to Channel"));
    }
    if (_searchEdit) {
        _searchEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Search messages in this channel..."));
        _searchEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Search Channel Messages"));
    }
    if (_closeSearchBtn) {
        _closeSearchBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Close Channel Search Bar"));
    }
    if (_messageListView) {
        _messageListView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Text Channel Messages"));
    }
    if (_railDndBtn) {
        _railDndBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Channel Do Not Disturb Quick Settings"));
        _railDndBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Channel Do Not Disturb Menu"));
    }
    if (_railPinsBtn) {
        _railPinsBtn->setToolTip(QCoreApplication::translate("MeetingUI", "View Pinned Messages"));
        _railPinsBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Pinned Messages"));
    }
    if (_railMembersToggleBtn) {
        _railMembersToggleBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Show or Hide Member Roster"));
        _railMembersToggleBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Toggle Member Roster"));
    }
    if (_railSearchToggleBtn) {
        _railSearchToggleBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Search Channel Messages"));
        _railSearchToggleBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Toggle Channel Search"));
    }
    if (_composer) _composer->retranslateUi();
    if (_memberRosterView) _memberRosterView->retranslateUi();
}

} // namespace MeetingUI
