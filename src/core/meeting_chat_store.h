#pragma once

#include "src/core/meeting_chat_types.h"

#include <QtCore/QString>
#include <QtCore/QVector>

namespace OpenMeeting {

/**
 * @brief 按账号作用域 + 会议 ID 原子持久化会议聊天历史，并支持导出 Markdown。
 */
class MeetingChatStore final {
public:
    explicit MeetingChatStore(QString baseDirectory = {});

    [[nodiscard]] static QString resolveBaseDirectory();
    [[nodiscard]] static QString accountScopeKey(
        bool loggedIn, const QString &userId, const QString &serviceUrl);

    [[nodiscard]] QString historyFilePath(
        const QString &accountScope, const QString &meetingId) const;
    [[nodiscard]] bool hasHistory(
        const QString &accountScope, const QString &meetingId) const;
    [[nodiscard]] QVector<ChatMessageItem> loadMessages(
        const QString &accountScope, const QString &meetingId) const;
    bool saveMessages(
        const QString &accountScope,
        const QString &meetingId,
        const QVector<ChatMessageItem> &messages) const;
    bool deleteHistory(
        const QString &accountScope, const QString &meetingId) const;

    [[nodiscard]] static QString exportToMarkdown(
        const QString &meetingTitle,
        const QString &meetingId,
        const QVector<ChatMessageItem> &messages);

private:
    QString _baseDirectory;
};

} // namespace OpenMeeting
