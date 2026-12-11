// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QLocale>
#include <QtCore/QMetaType>
#include <QtCore/QString>
#include <QtCore/QCoreApplication>

#include <cstdint>

namespace OpenMeeting {

enum class ChatMessageType {
    Text,
    Image,
    File
};

enum class MessageSendStatus {
    Sending,   // Outgoing message or attachment is currently sending / uploading
    Sent,      // Settled terminal state: published (outgoing) or received/completed/recalled (incoming)
    Failed,    // Outgoing send or inbound receive failed
    Receiving  // Inbound attachment is currently receiving / downloading
};

/**
 * @brief Meeting chat message value object (shared across persistence, MVD model, delegate painting, and detail review).
 */
struct ChatMessageItem {
    QString id;
    QString senderIdentity;
    QString senderName;
    ChatMessageType type = ChatMessageType::Text;
    QString text;           // Text content or caption accompanying an image/file
    QString fileName;       // File name (e.g., screenshot.png, report.pdf)
    qint64 fileSize = 0;    // File size (bytes)
    QByteArray fileData;    // Binary payload for image or file (not persisted to JSON history)
    QString localFilePath;  // Local path retained for locally sent files to open directly
    qint64 timestamp = 0;   // Timestamp in milliseconds
    qint64 seq = 0;         // Sender-scoped monotonic sequence number; UI ordering uses displayOrder
    uint64_t displayOrder{0}; // Local monotonically increasing commit/receive order for UI display (E1=A)
    bool isMine = false;
    MessageSendStatus status = MessageSendStatus::Sent;
    int progress = 100;     // Transfer progress 0-100
    QString errorMessage;   // Failure error message

    // Phase 2A: private chat and recall metadata
    bool isPrivate = false;
    QString recipientIdentity;
    QString recipientName;
    bool isRecalled = false;
    qint64 recalledAt = 0;
    QString recalledByName;
};

inline QString formatChatFileSize(qint64 bytes) {
    if (bytes < 1024) {
        return QCoreApplication::translate("MeetingUI", "%1 B").arg(QLocale().toString(bytes));
    }
    const double kb = bytes / 1024.0;
    if (kb < 1024.0) {
        return QCoreApplication::translate("MeetingUI", "%1 KB").arg(QLocale().toString(kb, 'f', 1));
    }
    const double mb = kb / 1024.0;
    return QCoreApplication::translate("MeetingUI", "%1 MB").arg(QLocale().toString(mb, 'f', 1));
}

} // namespace OpenMeeting

Q_DECLARE_METATYPE(OpenMeeting::ChatMessageItem)
