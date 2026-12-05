// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/meeting_chat_store.h"

#include "src/core/service_account_scope.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <QtCore/QStandardPaths>
#include <QtCore/QStringList>

#include <algorithm>

namespace OpenMeeting {
namespace {

constexpr int kChatStorageSchemaVersion = 1;
constexpr qint64 kMaxHistoryFileBytes = 4LL * 1024 * 1024;
constexpr int kMaxPersistedMessages = 2000;

qint64 readInt64(const QJsonObject &obj, const QString &key, qint64 fallback = 0) {
    const QJsonValue v = obj.value(key);
    if (v.isUndefined() || v.isNull()) {
        return fallback;
    }
    bool ok = false;
    const qint64 res = v.toVariant().toLongLong(&ok);
    return ok ? res : static_cast<qint64>(v.toDouble(static_cast<double>(fallback)));
}

QString sanitizePathSegment(const QString &raw, const QString &fallbackPrefix) {
    const QString trimmed = raw.trimmed();
    QString safe;
    safe.reserve(trimmed.size());
    bool allSafe = !trimmed.isEmpty();
    for (const QChar ch : trimmed) {
        if ((ch >= QLatin1Char('a') && ch <= QLatin1Char('z')) ||
            (ch >= QLatin1Char('A') && ch <= QLatin1Char('Z')) ||
            (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) ||
            ch == QLatin1Char('_') || ch == QLatin1Char('-')) {
            safe.append(ch);
        } else {
            allSafe = false;
            break;
        }
        if (safe.size() >= 64) {
            allSafe = false;
            break;
        }
    }
    if (allSafe && !safe.isEmpty()) {
        return safe;
    }
    if (trimmed.isEmpty()) {
        return fallbackPrefix;
    }
    const QByteArray hash = QCryptographicHash::hash(trimmed.toUtf8(), QCryptographicHash::Sha256).toHex();
    return fallbackPrefix + QLatin1Char('_') + QString::fromLatin1(hash.left(32));
}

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
    out.timestamp = readInt64(obj, QStringLiteral("timestamp"));
    out.seq = readInt64(obj, QStringLiteral("seq"));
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
        out.recalledAt = readInt64(obj, QStringLiteral("recalledAt"));
        out.recalledByName = obj.value(QStringLiteral("recalledByName")).toString();
    } else {
        out.text = obj.value(QStringLiteral("text")).toString();
        out.fileName = obj.value(QStringLiteral("fileName")).toString();
        out.fileSize = readInt64(obj, QStringLiteral("fileSize"));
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
    const QString safeScope = sanitizePathSegment(accountScope, QStringLiteral("anonymous"));
    const QString safeMeeting = sanitizePathSegment(meetingId, QStringLiteral("meeting"));
    return QDir(QDir(_baseDirectory).filePath(safeScope)).filePath(safeMeeting + QStringLiteral(".json"));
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
    const QString &accountScope, const QString &meetingId) const {
    QVector<ChatMessageItem> result;
    if (meetingId.trimmed().isEmpty()) {
        return result;
    }
    QFile file(historyFilePath(accountScope, meetingId));
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return result;
    }
    if (file.size() <= 0 || file.size() > kMaxHistoryFileBytes) {
        return result;
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return result;
    }
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("version")).toInt() != kChatStorageSchemaVersion) {
        return result;
    }
    const QJsonArray array = root.value(QStringLiteral("messages")).toArray();
    result.reserve(std::min(array.size(), kMaxPersistedMessages));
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
    const QVector<ChatMessageItem> &messages) const {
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
    root.insert(QStringLiteral("messages"), array);

    QSaveFile saveFile(path);
    if (!saveFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (saveFile.write(payload) != payload.size()) {
        saveFile.cancelWriting();
        return false;
    }
    return saveFile.commit();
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
