// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/meeting_chat_types.h"

#include <QtCore/QString>
#include <QtCore/QVector>
#include <optional>

namespace OpenMeeting {

/**
 * @brief Atomically persist meeting chat history scoped by account and meeting ID, with Markdown export support.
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
        const QString &accountScope,
        const QString &meetingId,
        bool *writable = nullptr,
        std::optional<bool> *e2eeRequiredOut = nullptr,
        bool *wasPlaintextOut = nullptr) const;
    bool saveMessages(
        const QString &accountScope,
        const QString &meetingId,
        const QVector<ChatMessageItem> &messages,
        std::optional<bool> e2eeRequired = std::nullopt) const;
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
