#pragma once

#include "src/core/meeting_chat_types.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QHash>
#include <QtCore/QSortFilterProxyModel>
#include <QtCore/QVector>
#include <QtGui/QPixmap>

#include <vector>

namespace OpenMeeting {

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
    ItemRole
};

/**
 * @brief 会议聊天列表数据模型（支持 seq 有序插入、增量更新、缩略图缓存与安全撤回）。
 */
class MeetingChatModel final : public QAbstractListModel {
    Q_OBJECT
public:
    explicit MeetingChatModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    void appendMessage(const ChatMessageItem &msg);
    void setMessages(const QVector<ChatMessageItem> &messages);
    void clear();

    bool updateMessageStatus(
        const QString &messageId,
        MessageSendStatus status,
        int progress = 100,
        const QString &errorMessage = QString());
    bool updateReceivingProgress(const QString &transferId, int progress);
    bool completeReceivingMedia(const QString &transferId, const QByteArray &data);
    bool failReceivingMedia(const QString &transferId, const QString &reason);
    bool markRecalled(
        const QString &messageId,
        const QString &actorIdentity,
        const QString &actorName,
        bool bypassSenderCheck = false);

    [[nodiscard]] ChatMessageItem findMessage(const QString &messageId) const;
    [[nodiscard]] const std::vector<ChatMessageItem> &messages() const { return _items; }
    [[nodiscard]] QVector<ChatMessageItem> toVector() const;
    [[nodiscard]] QPixmap thumbnailForId(const QString &messageId) const;

private:
    void rebuildIndexMapFrom(int startRow);
    void cacheThumbnailForItem(const ChatMessageItem &item);

    std::vector<ChatMessageItem> _items;
    QHash<QString, int> _idToRow;
    QHash<QString, QPixmap> _thumbnails;
};

/**
 * @brief 支持关键词与私聊过滤的聊天消息代理模型。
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
