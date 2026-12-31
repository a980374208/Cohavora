// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/guild_types.h"
#include "src/net/http_types.h"
#include "src/ui/channel/channel_ui_palette.h"
#include "src/ui/ime_placeholder_plain_text_edit.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QPoint>
#include <QtCore/QStringList>
#include <QtWidgets/QLabel>
#include <QtWidgets/QListView>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QWidget>

#include <functional>
#include <vector>

namespace MeetingUI {

struct UnifiedChatMessage {
    bool isDateDivider = false;
    QString dateLabel;

    QString messageId;
    QString guildId;
    QString channelOrThreadId;
    qint64 seq = 0;
    QString senderUserId;
    QString senderNickname;
    QString senderAvatarUrl;
    QString senderRoleColor;
    QString kind; // "text" | "image" | "sticker" | "voice_invite" | "system"
    QString content;
    QString imageUrl;
    int imageWidth = 0;
    int imageHeight = 0;
    QString inviteGuildId;
    QString inviteChannelId;
    QString inviteChannelName;
    QString replyToId;
    QString replySenderName;
    QString replyPreview;
    std::vector<OpenMeeting::MessageReaction> reactions;
    bool pinned = false;
    bool deleted = false;
    qint64 createdAtMs = 0;
    QString formattedTime;

    bool operator==(const UnifiedChatMessage &) const = default;
};

enum ChannelMessageRole : int {
    MsgIsDateDividerRole = Qt::UserRole + 1,
    MsgDateLabelRole,
    MsgIdRole,
    MsgGuildIdRole,
    MsgChannelIdRole,
    MsgSenderUserIdRole,
    MsgSenderNicknameRole,
    MsgSenderAvatarUrlRole,
    MsgSenderRoleColorRole,
    MsgKindRole,
    MsgContentRole,
    MsgImageUrlRole,
    MsgImageWidthRole,
    MsgImageHeightRole,
    MsgInviteGuildIdRole,
    MsgInviteChannelIdRole,
    MsgInviteChannelNameRole,
    MsgReplyToIdRole,
    MsgReplySenderNameRole,
    MsgReplyPreviewRole,
    MsgPinnedRole,
    MsgDeletedRole,
    MsgFormattedTimeRole,
    MsgReactionsCountRole,
};

class ChannelMessageListModel final : public QAbstractListModel {
    Q_OBJECT
public:
    explicit ChannelMessageListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    void setSelfUserId(const QString &selfUserId);
    const QString &selfUserId() const noexcept { return _selfUserId; }

    void setChannelMessages(const std::vector<OpenMeeting::ChannelMessage> &messages,
                            const QString &fallbackGuildId);
    void setDmMessages(const std::vector<OpenMeeting::DmMessage> &messages);
    void clearMessages();

    const UnifiedChatMessage *itemAt(int row) const;
    int findMessageRow(const QString &messageId) const;

private:
    void applyItemsIncremental(std::vector<UnifiedChatMessage> next);
    static QString formatDayDivider(qint64 epochMs);
    static QString formatClockTime(qint64 epochMs);

    QString _selfUserId;
    std::vector<UnifiedChatMessage> _items;
};

class ChannelMessageItemDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit ChannelMessageItemDelegate(ChannelMessageListModel *model,
                                        bool compactMode = false,
                                        QObject *parent = nullptr);

    void setAllowPinAndDeleteHover(bool allow) noexcept { _allowMoreMenu = allow; }
    void setAllowReactions(bool allow) noexcept { _allowReactions = allow; }
    void clearHoveredAction() noexcept {
        _hoveredActionRow = -1;
        _hoveredActionSlot = HoverActionSlot::None;
    }
    bool isPointOnAvatar(const QRect &itemRect, const QModelIndex &index, const QPoint &pos) const;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option, const QModelIndex &index) override;

signals:
    void voiceInviteJoinRequested(const QString &guildId, const QString &channelId);
    void imageClicked(const QString &imageUrl, const QString &senderName);
    void reactionToggleRequested(const QString &messageId, const QString &emoji);
    void quickEmojiPickerRequested(const QString &messageId, const QPoint &globalPos);
    void replyRequested(const QString &messageId,
                        const QString &senderNickname,
                        const QString &preview);
    void messageMoreMenuRequested(const QString &messageId,
                                  const QString &content,
                                  bool pinned,
                                  const QString &senderUserId,
                                  const QPoint &globalPos);
    void senderContextMenuRequested(const QString &userId,
                                    const QString &displayName,
                                    const QPoint &globalPos);

private:
    struct LayoutMetrics {
        int totalHeight = 56;
        QRect avatarRect;
        QRect replyRect;
        QRect headerRect;
        QRect textRect;
        QRect imageRect;
        QRect stickerRect;
        QRect inviteCardRect;
        struct ReactionChip {
            QRect rect;
            QString emoji;
        };
        std::vector<ReactionChip> reactionChips;
        QRect hoverBarRect;
        QRect hoverEmojiRect;
        QRect hoverReplyRect;
        QRect hoverMoreRect;
    };

    enum class HoverActionSlot : int {
        None = 0,
        Emoji = 1,
        Reply = 2,
        More = 3,
    };

    LayoutMetrics computeLayout(const QRect &itemRect, const UnifiedChatMessage &msg) const;

    ChannelMessageListModel *_model = nullptr;
    bool _compactMode = false;
    bool _allowMoreMenu = true;
    bool _allowReactions = true;
    int _hoveredActionRow = -1;
    HoverActionSlot _hoveredActionSlot = HoverActionSlot::None;
    mutable ChannelUi::IconBank _icons;
};

// Paints a lively pure-QPainter animated sticker for the given cross-platform stickerId.
void paintAnimatedSticker(QPainter &painter,
                          const QRectF &rect,
                          const QString &stickerId,
                          qint64 nowMs);

// Shows a themed lightbox dialog displaying the full-resolution chat image with Copy & Save actions.
void showChatImageLightboxDialog(QWidget *parent,
                                 const QString &imageUrl,
                                 const QString &senderName);

// Clears all cached chat images (e.g. on logout or session reset) and schedules listener repaints.
void clearChatImageCache();

// Attaches avatar/image cache repaint listeners, click-to-lightbox, and a gated 50ms
// sticker animation timer (active ONLY while view is visible AND a sticker row is in viewport).
void attachChatMediaAndAnimationDriver(QListView *view,
                                       ChannelMessageListModel *model,
                                       ChannelMessageItemDelegate *delegate);

// Shows a lightweight popup grid of common reaction emojis and invokes onPicked(emoji).
void showQuickEmojiPopup(QWidget *parent,
                         const QPoint &globalAnchor,
                         std::function<void(const QString &)> onPicked);

// Shows a 2-tab popup for inserting Unicode emojis or sending KOOK-style animated stickers.
void showEmojiAndStickerPopup(QWidget *parent,
                              const QPoint &globalAnchor,
                              std::function<void(const QString &)> onEmojiPicked,
                              std::function<void(const QString &)> onStickerPicked);

// Floating rounded chat composer with cancelable reply preview banner, Enter-to-send /
// Shift+Enter-newline, @mention tracking, image upload/paste/drop, emoji & animated sticker
// picker, and voice-invite card sender.
class ChannelChatComposerWidget final : public QWidget {
    Q_OBJECT
public:
    explicit ChannelChatComposerWidget(QWidget *parent = nullptr);

    void setPlaceholderText(const QString &placeholder);
    void setVoiceInviteButtonVisible(bool visible);
    void setReplyContext(const QString &messageId,
                         const QString &senderName,
                         const QString &preview);
    void clearReplyContext();
    void resetConversation();
    void clearPendingMentions();
    void insertMention(const QString &displayName, const QString &userId = {});
    void focusInput();

    void refreshTheme();
    void retranslateUi();

signals:
    void messageSubmitted(const QString &text,
                          const QString &replyToId,
                          const QStringList &mentions);
    void imageSubmitted(const QString &imageUrl,
                        int imageWidth,
                        int imageHeight,
                        const QString &replyToId);
    void stickerSubmitted(const QString &stickerId,
                          const QString &replyToId);
    void sendVoiceInviteRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void updateEditorHeight();
    void submitCurrentText();
    friend struct ChannelComposerInspectionAccess;
    OpenMeeting::ResultCallback<OpenMeeting::UploadedMediaInfo> beginImageUpload(int width, int height);
    void handlePickImageFile();
    bool tryHandleImageDropOrPaste(const QMimeData *mimeData);
    void uploadAndEmitImage(const QImage &image,
                            const QByteArray &originalBytes = {},
                            const QString &originalMime = {});

    QWidget *_replyBanner = nullptr;
    QLabel *_replyLabel = nullptr;
    QPushButton *_cancelReplyBtn = nullptr;

    QWidget *_pillFrame = nullptr;
    QPushButton *_emojiBtn = nullptr;
    QPushButton *_imageBtn = nullptr;
    ImePlaceholderPlainTextEdit *_inputEdit = nullptr;
    QPushButton *_voiceInviteBtn = nullptr;
    QPushButton *_sendBtn = nullptr;

    struct PendingMention {
        QString userId;
        QString token; // "@displayName"
    };

    QString _replyToMessageId;
    quint64 _uploadGeneration = 0;
    quint64 _replyRevision = 0;
    bool _uploadingImage = false;
    std::vector<PendingMention> _pendingMentions;
    ChannelUi::IconBank _icons;
};

} // namespace MeetingUI
