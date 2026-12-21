// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/meeting_chat_store.h"

#include "src/core/service_account_scope.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include "bounded_meeting_archive.h"
#include <QtCore/QStandardPaths>
#include <QtCore/QStringList>

#include <algorithm>

namespace OpenMeeting {
namespace {

constexpr int kChatStorageSchemaVersion = 1;
constexpr qint64 kMaxHistoryFileBytes = 4LL * 1024 * 1024;
constexpr int kMaxPersistedMessages = 2000;

QString messageTypeToString(ChatMessageType type) {
    switch (type) {
    case ChatMessageType::Image:
        return QStringLiteral("image");
    case ChatMessageType::File:
        return QStringLiteral("file");
    case ChatMessageType::Text:
    default:
        return QStringLiteral("text");
    }
}

ChatMessageType stringToMessageType(const QString &raw, bool *ok = nullptr) {
    if (ok) *ok = true;
    if (raw == QStringLiteral("image")) return ChatMessageType::Image;
    if (raw == QStringLiteral("file")) return ChatMessageType::File;
    if (raw == QStringLiteral("text")) return ChatMessageType::Text;
    if (ok) *ok = false;
    return ChatMessageType::Text;
}

QJsonObject serializeMessage(const ChatMessageItem &msg) {
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), msg.id);
    obj.insert(QStringLiteral("senderIdentity"), msg.senderIdentity);
    obj.insert(QStringLiteral("senderName"), msg.senderName);
    obj.insert(QStringLiteral("type"), messageTypeToString(msg.type));
    obj.insert(QStringLiteral("timestamp"), msg.timestamp);
    obj.insert(QStringLiteral("seq"), msg.seq);
    obj.insert(QStringLiteral("isMine"), msg.isMine);
    if (msg.isPrivate) {
        obj.insert(QStringLiteral("isPrivate"), true);
        if (!msg.recipientIdentity.isEmpty()) {
            obj.insert(QStringLiteral("recipientIdentity"), msg.recipientIdentity);
        }
        if (!msg.recipientName.isEmpty()) {
            obj.insert(QStringLiteral("recipientName"), msg.recipientName);
        }
    }
    if (msg.isRecalled) {
        obj.insert(QStringLiteral("isRecalled"), true);
        obj.insert(QStringLiteral("recalledAt"), msg.recalledAt);
        if (!msg.recalledByName.isEmpty()) {
            obj.insert(QStringLiteral("recalledByName"), msg.recalledByName);
        }
    } else {
        if (!msg.text.isEmpty()) {
            obj.insert(QStringLiteral("text"), msg.text);
        }
        if (!msg.fileName.isEmpty()) {
            obj.insert(QStringLiteral("fileName"), msg.fileName);
        }
        if (msg.fileSize > 0) {
            obj.insert(QStringLiteral("fileSize"), msg.fileSize);
        }
        if (!msg.localFilePath.isEmpty()) {
            obj.insert(QStringLiteral("localFilePath"), msg.localFilePath);
        }
    }
    return obj;
}

bool deserializeMessage(const QJsonObject &obj, ChatMessageItem &out) {
    const QString id = obj.value(QStringLiteral("id")).toString().trimmed();
    if (id.isEmpty()) {
        return false;
    }
    bool typeOk = false;
    const ChatMessageType msgType = stringToMessageType(obj.value(QStringLiteral("type")).toString(), &typeOk);
    if (!typeOk) {
        return false;
    }
    out = ChatMessageItem{};
    out.id = id;
    out.senderIdentity = obj.value(QStringLiteral("senderIdentity")).toString();
    out.senderName = obj.value(QStringLiteral("senderName")).toString();
    out.type = msgType;
    out.timestamp = readMeetingArchiveInt64(obj, QStringLiteral("timestamp"));
    out.seq = readMeetingArchiveInt64(obj, QStringLiteral("seq"));
    out.isMine = obj.value(QStringLiteral("isMine")).toBool(false);
    out.status = MessageSendStatus::Sent;
    out.progress = 100;
    out.isPrivate = obj.value(QStringLiteral("isPrivate")).toBool(false);
    if (out.isPrivate) {
        out.recipientIdentity = obj.value(QStringLiteral("recipientIdentity")).toString();
        out.recipientName = obj.value(QStringLiteral("recipientName")).toString();
    }
    out.isRecalled = obj.value(QStringLiteral("isRecalled")).toBool(false);
    if (out.isRecalled) {
        out.recalledAt = readMeetingArchiveInt64(obj, QStringLiteral("recalledAt"));
        out.recalledByName = obj.value(QStringLiteral("recalledByName")).toString();
    } else {
        out.text = obj.value(QStringLiteral("text")).toString();
        out.fileName = obj.value(QStringLiteral("fileName")).toString();
        out.fileSize = readMeetingArchiveInt64(obj, QStringLiteral("fileSize"));
        out.localFilePath = obj.value(QStringLiteral("localFilePath")).toString();
    }
    return true;
}

} // namespace

MeetingChatStore::MeetingChatStore(QString baseDirectory)
    : _baseDirectory(std::move(baseDirectory)) {
    if (_baseDirectory.trimmed().isEmpty()) {
        _baseDirectory = resolveBaseDirectory();
    }
}

QString MeetingChatStore::resolveBaseDirectory() {
    if (!qEnvironmentVariableIsEmpty("LIVEKIT_UIA_DATA_ROOT")) {
        const QString uiaRoot = qEnvironmentVariable("LIVEKIT_UIA_DATA_ROOT").trimmed();
        if (!uiaRoot.isEmpty()) {
            return QDir(uiaRoot).filePath(QStringLiteral("meeting_chat"));
        }
    }
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return QDir(appData).filePath(QStringLiteral("meeting_chat"));
}

QString MeetingChatStore::accountScopeKey(
    bool loggedIn, const QString &userId, const QString &serviceUrl) {
    return localServiceAccountScopeKey(loggedIn, userId, serviceUrl);
}

QString MeetingChatStore::historyFilePath(
    const QString &accountScope, const QString &meetingId) const {
    return meetingArchivePath(_baseDirectory, accountScope, meetingId);
}

bool MeetingChatStore::hasHistory(
    const QString &accountScope, const QString &meetingId) const {
    if (meetingId.trimmed().isEmpty()) {
        return false;
    }
    const QFileInfo fi(historyFilePath(accountScope, meetingId));
    return fi.exists() && fi.isFile() && fi.size() > 0 && fi.size() <= kMaxHistoryFileBytes;
}

QVector<ChatMessageItem> MeetingChatStore::loadMessages(
    const QString &accountScope,
    const QString &meetingId,
    bool *writable,
    std::optional<bool> *e2eeRequiredOut,
    bool *wasPlaintextOut) const {
    QVector<ChatMessageItem> result;
    if (writable) *writable = false;
    if (e2eeRequiredOut) *e2eeRequiredOut = std::nullopt;
    if (wasPlaintextOut) *wasPlaintextOut = false;
    if (meetingId.trimmed().isEmpty()) return result;
    const QString safeScope = meetingArchiveSegment(accountScope, QStringLiteral("anonymous"));
    const QString safeMeeting = meetingArchiveSegment(meetingId, QStringLiteral("meeting"));
    const auto source = readHistoryObject(
        historyFilePath(accountScope, meetingId),
        kChatStorageSchemaVersion,
        QStringLiteral("messages"),
        kMaxHistoryFileBytes,
        true,
        QStringLiteral("meeting_chat"),
        safeScope,
        safeMeeting,
        wasPlaintextOut);
    if (!source) return result;
    if (writable) *writable = true;
    if (source->isEmpty()) return result;
    const auto &root = *source;
    if (e2eeRequiredOut) {
        const QJsonValue e2eeVal = root.value(QStringLiteral("e2eeRequired"));
        if (e2eeVal.isBool()) {
            *e2eeRequiredOut = e2eeVal.toBool();
        }
    }
    const QJsonArray array = root.value(QStringLiteral("messages")).toArray();
    result.reserve(std::min<int>(static_cast<int>(array.size()), kMaxPersistedMessages));
    for (const QJsonValue &val : array) {
        if (!val.isObject()) {
            continue;
        }
        ChatMessageItem item;
        if (deserializeMessage(val.toObject(), item)) {
            result.push_back(std::move(item));
            if (result.size() >= kMaxPersistedMessages) {
                break;
            }
        }
    }
    return result;
}

bool MeetingChatStore::saveMessages(
    const QString &accountScope,
    const QString &meetingId,
    const QVector<ChatMessageItem> &messages,
    std::optional<bool> e2eeRequired) const {
    if (meetingId.trimmed().isEmpty()) {
        return false;
    }
    QVector<ChatMessageItem> persistable;
    persistable.reserve(messages.size());
    for (const auto &msg : messages) {
        if (msg.id.trimmed().isEmpty()) {
            continue;
        }
        if (msg.isRecalled || msg.status == MessageSendStatus::Sent) {
            persistable.push_back(msg);
        }
    }
    if (persistable.size() > kMaxPersistedMessages) {
        persistable.erase(persistable.begin(), persistable.end() - kMaxPersistedMessages);
    }

    const QString path = historyFilePath(accountScope, meetingId);
    const QFileInfo fi(path);
    if (!QDir().mkpath(fi.absolutePath())) {
        return false;
    }

    QJsonArray array;
    for (const auto &msg : persistable) {
        array.append(serializeMessage(msg));
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), kChatStorageSchemaVersion);
    root.insert(QStringLiteral("meetingId"), meetingId.trimmed());
    root.insert(QStringLiteral("updatedAtMs"), QDateTime::currentMSecsSinceEpoch());
    if (e2eeRequired.has_value()) {
        root.insert(QStringLiteral("e2eeRequired"), *e2eeRequired);
    }
    root.insert(QStringLiteral("messages"), array);

    const QString safeScope = meetingArchiveSegment(accountScope, QStringLiteral("anonymous"));
    const QString safeMeeting = meetingArchiveSegment(meetingId, QStringLiteral("meeting"));
    return saveBoundedMeetingArchive(
        path, root, QStringLiteral("messages"), kMaxHistoryFileBytes,
        QStringLiteral("meeting_chat"), safeScope, safeMeeting);
}

bool MeetingChatStore::deleteHistory(
    const QString &accountScope, const QString &meetingId) const {
    if (meetingId.trimmed().isEmpty()) {
        return false;
    }
    const QString path = historyFilePath(accountScope, meetingId);
    if (!QFile::exists(path)) {
        return true;
    }
    return QFile::remove(path);
}

QString MeetingChatStore::exportToMarkdown(
    const QString &meetingTitle,
    const QString &meetingId,
    const QVector<ChatMessageItem> &messages) {
    QStringList lines;
    const QString cleanTitle = meetingTitle.trimmed().isEmpty()
        ? QCoreApplication::translate("MeetingUI", "Meeting Chat")
        : meetingTitle.trimmed();
    lines.push_back(QStringLiteral("# %1").arg(cleanTitle));
    if (!meetingId.trimmed().isEmpty()) {
        lines.push_back(QCoreApplication::translate("MeetingUI", "- Meeting ID: `%1`").arg(meetingId.trimmed()));
    }
    lines.push_back(QCoreApplication::translate("MeetingUI", "- Exported: %1")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))));
    lines.push_back(QString());

    for (const auto &msg : messages) {
        if (!msg.isRecalled && msg.status != MessageSendStatus::Sent) {
            continue;
        }
        const QString timeStr = msg.timestamp > 0
            ? QDateTime::fromMSecsSinceEpoch(msg.timestamp).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
            : QStringLiteral("--:--:--");
        const QString sender = msg.senderName.trimmed().isEmpty()
            ? (msg.senderIdentity.trimmed().isEmpty() ? QStringLiteral("Unknown") : msg.senderIdentity.trimmed())
            : msg.senderName.trimmed();

        QString tag;
        if (msg.isPrivate) {
            if (msg.isMine && !msg.recipientName.trimmed().isEmpty()) {
                tag = QCoreApplication::translate("MeetingUI", " [Private -> %1]").arg(msg.recipientName.trimmed());
            } else {
                tag = QCoreApplication::translate("MeetingUI", " [Private]");
            }
        }

        if (msg.isRecalled) {
            lines.push_back(QStringLiteral("- `%1` **%2**%3: _%4_")
                .arg(timeStr, sender, tag, QCoreApplication::translate("MeetingUI", "Message recalled")));
            continue;
        }

        if (msg.type == ChatMessageType::Image) {
            const QString fileLabel = msg.fileName.trimmed().isEmpty()
                ? QCoreApplication::translate("MeetingUI", "image")
                : msg.fileName.trimmed();
            lines.push_back(QStringLiteral("- `%1` **%2**%3: [%4: `%5` (%6)]")
                .arg(timeStr, sender, tag,
                    QCoreApplication::translate("MeetingUI", "Image"),
                    fileLabel, formatChatFileSize(msg.fileSize)));
        } else if (msg.type == ChatMessageType::File) {
            const QString fileLabel = msg.fileName.trimmed().isEmpty()
                ? QCoreApplication::translate("MeetingUI", "file")
                : msg.fileName.trimmed();
            lines.push_back(QStringLiteral("- `%1` **%2**%3: [%4: `%5` (%6)]")
                .arg(timeStr, sender, tag,
                    QCoreApplication::translate("MeetingUI", "File"),
                    fileLabel, formatChatFileSize(msg.fileSize)));
        } else {
            QString body = msg.text;
            body.replace(QLatin1Char('\n'), QStringLiteral("\n  "));
            lines.push_back(QStringLiteral("- `%1` **%2**%3: %4").arg(timeStr, sender, tag, body));
        }
    }

    return lines.join(QLatin1Char('\n')).trimmed() + QLatin1Char('\n');
}

} // namespace OpenMeeting
