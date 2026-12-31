// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/meeting_chat_types.h"
#include "src/core/meeting_coordinator.h"
#include "src/ui/meeting_chat_model.h"

#include <QtCore/QByteArray>
#include <QtCore/QMimeData>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtCore/QVector>
#include <QtGui/QDragEnterEvent>
#include <QtGui/QDragLeaveEvent>
#include <QtGui/QDragMoveEvent>
#include <QtGui/QDropEvent>
#include <QtGui/QImage>
#include <QtGui/QKeyEvent>
#include <QtGui/QShowEvent>
#include "src/ui/ime_placeholder_plain_text_edit.h"
#include "src/ui/window/app_dialog.h"
#include <QtWidgets/QComboBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QWidget>

#include <vector>

namespace MeetingUI::Window {
class AppSurfaceHost;
}

namespace OpenMeeting {

class MeetingChatItemDelegate;

// ----------------------------------------------------
// ChatInputEdit: Multi-line input box supporting Enter-to-send and clipboard image paste (Ctrl+V)
// ----------------------------------------------------
class ChatInputEdit : public MeetingUI::ImePlaceholderPlainTextEdit {
    Q_OBJECT
public:
    explicit ChatInputEdit(QWidget *parent = nullptr);
    ~ChatInputEdit() override = default;

signals:
    void sendTriggered();
    void imagePasted(const QImage &image);

protected:
    void keyPressEvent(QKeyEvent *e) override;
    bool canInsertFromMimeData(const QMimeData *source) const override;
    void insertFromMimeData(const QMimeData *source) override;
    [[nodiscard]] QSize sizeHint() const override;
};

// ----------------------------------------------------
// SendConfirmDialog: Confirmation dialog before sending dragged files/images
// ----------------------------------------------------
class SendConfirmDialog : public MeetingUI::Window::AppDialog {
    Q_OBJECT
public:
    explicit SendConfirmDialog(const QStringList &filePaths, QWidget *parent = nullptr);
    ~SendConfirmDialog() override = default;

private:
    void setupUi(const QStringList &filePaths);
};

// ----------------------------------------------------
// MeetingChatSidebarWidget: Main meeting chat sidebar widget (virtualized MVD architecture)
// ----------------------------------------------------
class MeetingChatSidebarWidget : public QWidget {
    Q_OBJECT
public:
    explicit MeetingChatSidebarWidget(QWidget *parent = nullptr);
    ~MeetingChatSidebarWidget() override = default;

    void appendMessage(const ChatMessageItem &msg, const RemoteChatOrigin &origin = {});
    void setPersistedMessages(const QVector<ChatMessageItem> &messages);
    void updateMessageStatus(
        const QString &messageId,
        MessageSendStatus status,
        int progress = 100,
        const QString &errorMessage = QString());

    // Receiver-side media chunk management
    void startReceivingMedia(
        const QString &transferId,
        const QString &senderId,
        const QString &senderName,
        const QString &mediaType,
        const QString &fileName,
        qint64 totalSize,
        int64_t seq = 0,
        bool isPrivate = false,
        const QString &recipientIdentity = QString(),
        const QString &recipientName = QString(),
        uint64_t displayOrder = 0,
        const RemoteChatSender &sender = {});
    void updateReceivingProgress(const QString &transferId, int progress);
    void completeReceivingMedia(
        const QString &transferId,
        const QString &mediaType,
        const QString &fileName,
        const QByteArray &data);
    void failReceivingMedia(const QString &transferId, const QString &reason);

    bool markMessageRecalled(
        const QString &messageId,
        const QString &actorIdentity,
        const QString &actorName,
        bool bypassSenderCheck = false);
    [[nodiscard]] ChatRecallResult markRemoteRecalled(
        const RemoteChatOrigin &origin, bool isPrivate, const QString &recipientIdentity,
        const QString &actorName);

    void setParticipants(const std::vector<ParticipantInfo> &participants);
    void setMeetingInfo(const QString &meetingId, const QString &meetingTitle);
    void setPrivateRecipient(const QString &identity);
    [[nodiscard]] QString currentRecipientIdentity() const;
    [[nodiscard]] QString currentRecipientName() const;

    void clearMessages();
    [[nodiscard]] int messageCount() const;
    [[nodiscard]] ChatMessageItem findMessage(const QString &messageId) const;
    [[nodiscard]] QVector<ChatMessageItem> allMessages() const;
    [[nodiscard]] MeetingChatModel *model() const { return _model; }
    [[nodiscard]] MeetingChatFilterProxyModel *proxyModel() const { return _proxyModel; }
    [[nodiscard]] QString takePendingLocalFilePath();
    bool setMessageLocalFilePath(const QString &messageId, const QString &localFilePath);

signals:
    void messageSent(const QString &text);
    void imageSent(const QString &fileName, const QByteArray &data);
    void fileSent(const QString &fileName, const QByteArray &data);
    void retryRequested(const QString &messageId);
    void recallRequested(const QString &messageId, const QString &recipientIdentity);
    void closeRequested();

protected:
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void showEvent(QShowEvent *e) override;
    void changeEvent(QEvent *e) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dragMoveEvent(QDragMoveEvent *e) override;
    void dragLeaveEvent(QDragLeaveEvent *e) override;
    void dropEvent(QDropEvent *e) override;

private slots:
    void onSendClicked();
    void onTextChanged();
    void scrollToBottom();
    void onChooseImageClicked();
    void onChooseFileClicked();
    void onImagePasted(const QImage &image);
    void onSearchToggleClicked();
    void onExportMarkdownClicked();
    void onContextMenuRequested(const QPoint &pos);

private:
    void setupUi();
    void syncStandaloneSurfaceHost();
    void refreshHeaderTitle();
    void syncThemeVisuals();
    void syncLeftEdgeShadowStrip();
    void updateEmptyState();
    void updateInputEditHeight();
    void handleDropMimeData(const QMimeData *mimeData);
    void handleDroppedFiles(const QStringList &filePaths);
    void setDropOverlayVisible(bool visible);
    void openImagePreviewForId(const QString &messageId);
    void showMessageMenu(const QModelIndex &proxyIdx, const QPoint &pos, bool keyboard);
    void handleFileActionForId(const QString &messageId);
    void showTransientStatusHint(const QString &text);
    struct RecipientBinding {
        livekit::ParticipantTicket ticket;
        bool native;
    };
    using Recipient = std::shared_ptr<const RecipientBinding>;
    struct SendTarget {
        QString meeting;
        QString identity;
        Recipient binding;
    };
    Recipient availableRecipient(const QString &identity) const;
    Recipient messageRecipient(const ChatMessageItem &item) const;
    bool retryRecipientAvailable(const ChatMessageItem &item) const;
    SendTarget sendTarget() const;
    bool confirmTarget(const SendTarget &target);
    void recipientUnavailable();
    static void showImagePreviewDialog(const QImage &img, const QString &title, QWidget *parent = nullptr);

    QLabel *_titleLabel = nullptr;
    QPushButton *_searchToggleBtn = nullptr;
    QPushButton *_exportBtn = nullptr;
    QPushButton *_closeBtn = nullptr;

    QWidget *_searchBarWidget = nullptr;
    QLineEdit *_searchEdit = nullptr;

    QListView *_listView = nullptr;
    MeetingChatModel *_model = nullptr;
    MeetingChatFilterProxyModel *_proxyModel = nullptr;
    MeetingChatItemDelegate *_delegate = nullptr;
    QLabel *_emptyStateLabel = nullptr;
    QPushButton *_scrollToBottomBtn = nullptr;
    QWidget *_glassTint = nullptr;
    QWidget *_leftEdgeShadowStrip = nullptr;
    QPointer<MeetingUI::Window::AppSurfaceHost> _standaloneSurfaceHost;

    QWidget *_inputContainer = nullptr;
    QComboBox *_recipientCombo = nullptr;
    QHash<QString, Recipient> _recipients;
    QHash<QString, SendTarget> _privateTargets;
    bool _sendingText = false;
    QLabel *_recipientNoticeLabel = nullptr;
    QTimer *_recipientNoticeTimer = nullptr;
    ChatInputEdit *_inputEdit = nullptr;
    QPushButton *_imageBtn = nullptr;
    QPushButton *_fileBtn = nullptr;
    QPushButton *_sendBtn = nullptr;
    QLabel *_dropOverlay = nullptr;

    QString _meetingId;
    QString _meetingTitle;
    QString _pendingLocalFilePath;
    QTimer *_relayoutTimer = nullptr;
    int _lastLayoutWidth = -1;
    bool _isAtBottom = true;
    bool _isDraggingOver = false;
};

} // namespace OpenMeeting
