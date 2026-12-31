// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/meeting_chat_types.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QHash>
#include <QtCore/QSortFilterProxyModel>
#include <QtCore/QVector>
#include <QtGui/QPixmap>

#include <vector>

namespace OpenMeeting {

// Live provenance only. Persisted ChatMessageItem values cannot grant recall rights.
struct RemoteChatSender {
    uint64_t session = 0;
    uint64_t room = 0;
    uint64_t incarnation = 0;
    QString sid;
    QString identity;
    bool operator==(const RemoteChatSender &) const = default;
    [[nodiscard]] bool valid() const {
        return session && room && incarnation && !sid.isEmpty() && !identity.isEmpty();
    }
};

struct RemoteChatOrigin {
    RemoteChatSender sender;
    QString wireId;
    static QString attachmentWireId(qint64 seq);
    bool operator==(const RemoteChatOrigin &) const = default;
};

struct ChatRecallResult {
    bool updated = false;
    QString receivingTransferId;
};

enum ChatItemRoles {
    MessageIdRole = Qt::UserRole + 1,
    SenderIdentityRole,
    SenderNameRole,
    TypeRole,
    TextRole,
    FileNameRole,
    FileSizeRole,
    FileDataRole,
    LocalFilePathRole,
    TimestampRole,
    SeqRole,
    IsMineRole,
    StatusRole,
    ProgressRole,
    ErrorMessageRole,
    IsPrivateRole,
    RecipientIdentityRole,
    RecipientNameRole,
    IsRecalledRole,
    RecalledAtRole,
    RecalledByNameRole,
    ThumbnailRole,
    ItemRole,
    DisplayOrderRole
};

/**
 * @brief Meeting chat list data model (supports seq-ordered insertion, incremental updates, thumbnail caching, and safe recall).
 */
class MeetingChatModel final : public QAbstractListModel {
    Q_OBJECT
public:
    explicit MeetingChatModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    void appendMessage(const ChatMessageItem &msg, const RemoteChatOrigin &origin = {});
    void setMessages(const QVector<ChatMessageItem> &messages);
    void mergePersistedMessages(const QVector<ChatMessageItem> &messages);
    void clear();

    bool updateMessageStatus(
        const QString &messageId,
        MessageSendStatus status,
        int progress = 100,
        const QString &errorMessage = QString());
    bool updateReceivingProgress(const QString &transferId, int progress);
    bool completeReceivingMedia(const QString &transferId, const QByteArray &data);
    bool failReceivingMedia(const QString &transferId, const QString &reason);
    bool setMessageLocalFilePath(const QString &messageId, const QString &localFilePath);
    bool markRecalled(
        const QString &messageId,
        const QString &actorIdentity,
        const QString &actorName,
        bool bypassSenderCheck = false);
    void restoreRemoteSender(const RemoteChatSender &sender);
    [[nodiscard]] ChatRecallResult markRemoteRecalled(
        const RemoteChatOrigin &origin, bool isPrivate, const QString &recipientIdentity,
        const QString &actorName);

    [[nodiscard]] ChatMessageItem findMessage(const QString &messageId) const;
    [[nodiscard]] QModelIndex indexForMessage(const QString &messageId) const;
    [[nodiscard]] RemoteChatSender remoteSenderFor(const QString &messageId) const;
    [[nodiscard]] const std::vector<ChatMessageItem> &messages() const { return _items; }
    [[nodiscard]] QVector<ChatMessageItem> toVector() const;
    [[nodiscard]] QPixmap thumbnailForId(const QString &messageId) const;

private:
    static constexpr int kMaxCachedThumbnails = 64;

    void rebuildIndexMapFrom(int startRow);
    void cacheThumbnailForItem(const ChatMessageItem &item) const;
    void insertThumbnail(const QString &id, const QPixmap &pixmap) const;
    void removeThumbnail(const QString &id) const;
    void maybeReleaseBackedFileData(ChatMessageItem &item);
    bool recallRow(int row, const QString &actorName);
    void resetMessages(const QVector<ChatMessageItem> &messages, bool mergeHistory);

    std::vector<ChatMessageItem> _items;
    QHash<QString, int> _idToRow;
    QHash<QString, RemoteChatOrigin> _remoteOrigins;
    mutable QHash<QString, QPixmap> _thumbnails;
    mutable std::vector<QString> _thumbnailOrder;
    uint64_t _lastDisplayOrder = 0;
};

/**
 * @brief Chat message proxy model supporting keyword and private-chat filtering.
 */
class MeetingChatFilterProxyModel final : public QSortFilterProxyModel {
    Q_OBJECT
public:
    explicit MeetingChatFilterProxyModel(QObject *parent = nullptr);

    void setSearchKeyword(const QString &keyword);
    [[nodiscard]] QString searchKeyword() const { return _keyword; }
    void setPrivateOnly(bool privateOnly);
    [[nodiscard]] bool privateOnly() const { return _privateOnly; }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    QString _keyword;
    bool _privateOnly = false;
};

} // namespace OpenMeeting
