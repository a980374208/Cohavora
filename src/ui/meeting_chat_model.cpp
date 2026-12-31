// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/meeting_chat_model.h"
#include "src/core/chat_attachment_core.h"

#include <QtCore/QDateTime>
#include <QtCore/QCoreApplication>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>

#include <algorithm>

namespace OpenMeeting {
namespace {

QPixmap buildRoundedThumbnail(const QImage &img) {
    if (img.isNull()) {
        return {};
    }
    const QImage scaled = img.scaled(210, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QPixmap rounded(scaled.size());
    rounded.fill(Qt::transparent);
    QPainter p(&rounded);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath path;
    path.addRoundedRect(0, 0, scaled.width(), scaled.height(), 6, 6);
    p.setClipPath(path);
    p.drawImage(0, 0, scaled);
    p.end();
    return rounded;
}

} // namespace

MeetingChatModel::MeetingChatModel(QObject *parent)
    : QAbstractListModel(parent) {
}

int MeetingChatModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(_items.size());
}

QVariant MeetingChatModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_items.size())) {
        return {};
    }
    const auto &item = _items[static_cast<std::size_t>(index.row())];
    switch (role) {
    case Qt::DisplayRole:
    case TextRole:
        return item.text;
    case Qt::AccessibleTextRole: {
        if (item.isRecalled) {
            return tr("[Recalled]");
        }
        const QString statusStr = [&]() {
            switch (item.status) {
            case MessageSendStatus::Sending:
                return QStringLiteral("Sending %1%").arg(item.progress);
            case MessageSendStatus::Receiving:
                return QStringLiteral("Receiving %1%").arg(item.progress);
            case MessageSendStatus::Failed: {
                QString failed = QCoreApplication::translate("MeetingUI", "Operation Failed");
                if (!item.errorMessage.isEmpty()) failed += QStringLiteral(" · ") + item.errorMessage;
                if (item.isMine) failed += QStringLiteral(" · ") + QCoreApplication::translate("MeetingUI", "Retry");
                return failed;
            }
            case MessageSendStatus::Sent:
                return QStringLiteral("Sent");
            }
            return QStringLiteral("Sent");
        }();
        const qint64 effectiveBytes = !item.fileData.isEmpty() ? item.fileData.size() : item.fileSize;
        if (item.type == ChatMessageType::Image) {
            return QStringLiteral("[Image] %1 (%2, %3 B, %4)")
                .arg(item.fileName, statusStr)
                .arg(item.fileSize)
                .arg(effectiveBytes);
        }
        if (item.type == ChatMessageType::File) {
            return QStringLiteral("[File] %1 (%2, %3 B, %4)")
                .arg(item.fileName, statusStr)
                .arg(item.fileSize)
                .arg(effectiveBytes);
        }
        return item.status == MessageSendStatus::Failed ? item.text + QStringLiteral(" · ") + statusStr : item.text;
    }
    case MessageIdRole:
        return item.id;
    case SenderIdentityRole:
        return item.senderIdentity;
    case SenderNameRole:
        return item.senderName;
    case TypeRole:
        return static_cast<int>(item.type);
    case FileNameRole:
        return item.fileName;
    case FileSizeRole:
        return item.fileSize;
    case FileDataRole: {
        if (!item.fileData.isEmpty()) {
            return item.fileData;
        }
        if (!item.localFilePath.isEmpty() && QFileInfo::exists(item.localFilePath)) {
            QFile file(item.localFilePath);
            if (file.open(QIODevice::ReadOnly)) {
                return file.readAll();
            }
        }
        return QByteArray();
    }
    case LocalFilePathRole:
        return item.localFilePath;
    case TimestampRole:
        return item.timestamp;
    case SeqRole:
        return item.seq;
    case IsMineRole:
        return item.isMine;
    case StatusRole:
        return static_cast<int>(item.status);
    case ProgressRole:
        return item.progress;
    case ErrorMessageRole:
        return item.errorMessage;
    case IsPrivateRole:
        return item.isPrivate;
    case RecipientIdentityRole:
        return item.recipientIdentity;
    case RecipientNameRole:
        return item.recipientName;
    case IsRecalledRole:
        return item.isRecalled;
    case RecalledAtRole:
        return item.recalledAt;
    case RecalledByNameRole:
        return item.recalledByName;
    case ThumbnailRole:
        return item.isRecalled || item.id.isEmpty() ? QVariant() : QVariant::fromValue(thumbnailForId(item.id));
    case ItemRole:
        return QVariant::fromValue(item);
    case DisplayOrderRole:
        return QVariant::fromValue<qulonglong>(item.displayOrder);
    default:
        return {};
    }
}

void MeetingChatModel::rebuildIndexMapFrom(int startRow) {
    for (int i = std::max(0, startRow); i < static_cast<int>(_items.size()); ++i) {
        const auto &id = _items[static_cast<std::size_t>(i)].id;
        if (!id.isEmpty()) {
            _idToRow.insert(id, i);
        }
    }
}

void MeetingChatModel::insertThumbnail(const QString &id, const QPixmap &pixmap) const {
    if (id.isEmpty() || pixmap.isNull()) {
        return;
    }
    if (_thumbnails.contains(id)) {
        _thumbnails.insert(id, pixmap);
        std::erase(_thumbnailOrder, id);
        _thumbnailOrder.push_back(id);
        return;
    }
    while (_thumbnails.size() >= kMaxCachedThumbnails && !_thumbnailOrder.empty()) {
        const QString evicted = _thumbnailOrder.front();
        _thumbnailOrder.erase(_thumbnailOrder.begin());
        _thumbnails.remove(evicted);
    }
    _thumbnails.insert(id, pixmap);
    _thumbnailOrder.push_back(id);
}

void MeetingChatModel::removeThumbnail(const QString &id) const {
    if (id.isEmpty()) {
        return;
    }
    _thumbnails.remove(id);
    std::erase(_thumbnailOrder, id);
}

void MeetingChatModel::cacheThumbnailForItem(const ChatMessageItem &item) const {
    if (item.isRecalled || item.type != ChatMessageType::Image || item.id.isEmpty()) {
        return;
    }
    if (item.status == MessageSendStatus::Receiving) {
        return;
    }
    QImage img;
    if (!item.fileData.isEmpty()) {
        img.loadFromData(item.fileData);
    } else if (!item.localFilePath.isEmpty() && QFileInfo::exists(item.localFilePath)) {
        img.load(item.localFilePath);
    }
    if (!img.isNull()) {
        insertThumbnail(item.id, buildRoundedThumbnail(img));
    }
}

void MeetingChatModel::maybeReleaseBackedFileData(ChatMessageItem &item) {
    if (item.localFilePath.isEmpty() || item.fileData.isEmpty()) {
        return;
    }
    if (item.status == MessageSendStatus::Sending || item.status == MessageSendStatus::Receiving) {
        return;
    }
    if (!QFileInfo::exists(item.localFilePath)) {
        return;
    }
    if (item.fileSize <= 0) {
        item.fileSize = item.fileData.size();
    }
    cacheThumbnailForItem(item);
    QByteArray{}.swap(item.fileData);
}

QString RemoteChatOrigin::attachmentWireId(qint64 seq) {
    return seq > 0 ? QStringLiteral("attachment-seq/%1").arg(seq) : QString();
}

void MeetingChatModel::appendMessage(const ChatMessageItem &msg, const RemoteChatOrigin &origin) {
    const bool authenticated = !msg.isMine && origin.sender.valid() &&
        origin.sender.identity == msg.senderIdentity && !origin.wireId.isEmpty() &&
        msg.isPrivate == !msg.recipientIdentity.isEmpty() &&
        (msg.type == ChatMessageType::Text
            ? !origin.wireId.startsWith(QStringLiteral("attachment-seq/"))
            : origin.wireId == RemoteChatOrigin::attachmentWireId(msg.seq));
    ChatMessageItem item = msg;
    if (item.seq <= 0) {
        item.seq = (item.timestamp > 0) ? item.timestamp : QDateTime::currentMSecsSinceEpoch();
    }

    if (!item.id.isEmpty() && _idToRow.contains(item.id)) {
        const int existingRow = _idToRow.value(item.id);
        if (existingRow >= 0 && existingRow < static_cast<int>(_items.size())) {
            const auto &existing = _items[static_cast<std::size_t>(existingRow)];
            const auto previous = _remoteOrigins.constFind(item.id);
            const bool sameOwner =
                (existing.isMine == item.isMine) &&
                (existing.senderIdentity == item.senderIdentity) &&
                (authenticated ? previous != _remoteOrigins.cend() && previous.value() == origin &&
                    existing.isPrivate == item.isPrivate && existing.recipientIdentity == item.recipientIdentity
                    : previous == _remoteOrigins.cend());
            if (sameOwner) {
                if (existing.isRecalled) {
                    return;
                }
                if (existing.displayOrder > 0) {
                    item.displayOrder = existing.displayOrder;
                } else if (item.displayOrder == 0) {
                    item.displayOrder = ++_lastDisplayOrder;
                } else {
                    _lastDisplayOrder = (std::max)(_lastDisplayOrder, item.displayOrder);
                }
                cacheThumbnailForItem(item);
                maybeReleaseBackedFileData(item);
                _items[static_cast<std::size_t>(existingRow)] = item;
                const QModelIndex idx = index(existingRow);
                emit dataChanged(idx, idx);
                return;
            }
            const std::uint64_t nextOrder =
                item.displayOrder > 0 ? item.displayOrder : (_lastDisplayOrder + 1);
            QString scopedId = QString::fromStdString(cohavora::chat::MakeRemoteChatUiId(
                item.senderIdentity.toStdString(),
                item.id.toStdString(),
                item.seq,
                nextOrder));
            if (_idToRow.contains(scopedId)) {
                std::uint64_t suffix = 1;
                while (_idToRow.contains(QStringLiteral("%1#%2").arg(scopedId).arg(suffix))) {
                    ++suffix;
                }
                scopedId = QStringLiteral("%1#%2").arg(scopedId).arg(suffix);
            }
            item.id = std::move(scopedId);
        }
    }

    if (item.displayOrder == 0) {
        item.displayOrder = ++_lastDisplayOrder;
    } else {
        _lastDisplayOrder = (std::max)(_lastDisplayOrder, item.displayOrder);
    }

    int insertIndex = static_cast<int>(_items.size());
    for (int i = static_cast<int>(_items.size()) - 1; i >= 0; --i) {
        if (item.displayOrder >= _items[static_cast<std::size_t>(i)].displayOrder) {
            insertIndex = i + 1;
            break;
        }
        insertIndex = i;
    }

    cacheThumbnailForItem(item);
    maybeReleaseBackedFileData(item);
    beginInsertRows(QModelIndex(), insertIndex, insertIndex);
    _items.insert(_items.begin() + insertIndex, item);
    rebuildIndexMapFrom(insertIndex);
    if (authenticated && !item.id.isEmpty()) _remoteOrigins.insert(item.id, origin);
    endInsertRows();
}

void MeetingChatModel::setMessages(const QVector<ChatMessageItem> &messages) {
    resetMessages(messages, false);
}

void MeetingChatModel::mergePersistedMessages(const QVector<ChatMessageItem> &messages) {
    resetMessages(messages, true);
}

void MeetingChatModel::resetMessages(const QVector<ChatMessageItem> &messages, bool mergeHistory) {
    beginResetModel();
    if (!mergeHistory) {
        _items.clear();
        _idToRow.clear();
        _remoteOrigins.clear();
        _lastDisplayOrder = 0;
    }
    _thumbnails.clear();
    _thumbnailOrder.clear();
    _items.reserve(_items.size() + static_cast<std::size_t>(messages.size()));
    for (auto item : messages) {
        // A late history load must never replace an authenticated live row.
        if (mergeHistory && !item.id.isEmpty() && _idToRow.contains(item.id)) continue;
        if (item.seq <= 0) {
            item.seq = (item.timestamp > 0) ? item.timestamp : QDateTime::currentMSecsSinceEpoch();
        }
        _lastDisplayOrder = (std::max)(_lastDisplayOrder, item.displayOrder);
        _items.push_back(std::move(item));
    }
    std::stable_sort(_items.begin(), _items.end(),
        [](const ChatMessageItem &a, const ChatMessageItem &b) {
            return a.displayOrder < b.displayOrder;
        });
    rebuildIndexMapFrom(0);
    for (auto &item : _items) {
        cacheThumbnailForItem(item);
        maybeReleaseBackedFileData(item);
    }
    endResetModel();
}

void MeetingChatModel::clear() {
    _lastDisplayOrder = 0;
    if (_items.empty()) {
        return;
    }
    beginResetModel();
    std::vector<ChatMessageItem>{}.swap(_items);
    _idToRow.clear();
    _remoteOrigins.clear();
    _thumbnails.clear();
    std::vector<QString>{}.swap(_thumbnailOrder);
    endResetModel();
}

bool MeetingChatModel::updateMessageStatus(
    const QString &messageId,
    MessageSendStatus status,
    int progress,
    const QString &errorMessage) {
    if (messageId.isEmpty() || !_idToRow.contains(messageId)) {
        return false;
    }
    const int row = _idToRow.value(messageId);
    if (row < 0 || row >= static_cast<int>(_items.size())) {
        return false;
    }
    auto &item = _items[static_cast<std::size_t>(row)];
    if (item.isRecalled) {
        return false;
    }
    item.status = status;
    item.progress = progress;
    item.errorMessage = errorMessage;
    maybeReleaseBackedFileData(item);
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {FileDataRole, StatusRole, ProgressRole, ErrorMessageRole, ItemRole, Qt::AccessibleTextRole});
    return true;
}

bool MeetingChatModel::updateReceivingProgress(const QString &transferId, int progress) {
    if (transferId.isEmpty() || !_idToRow.contains(transferId)) {
        return false;
    }
    const int row = _idToRow.value(transferId);
    if (row < 0 || row >= static_cast<int>(_items.size())) {
        return false;
    }
    auto &item = _items[static_cast<std::size_t>(row)];
    if (item.isRecalled) {
        return false;
    }
    item.progress = progress;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {ProgressRole, ItemRole, Qt::AccessibleTextRole});
    return true;
}

bool MeetingChatModel::completeReceivingMedia(const QString &transferId, const QByteArray &data) {
    if (transferId.isEmpty() || !_idToRow.contains(transferId)) {
        return false;
    }
    const int row = _idToRow.value(transferId);
    if (row < 0 || row >= static_cast<int>(_items.size())) {
        return false;
    }
    auto &item = _items[static_cast<std::size_t>(row)];
    if (item.isRecalled) {
        return false;
    }
    item.fileData = data;
    item.fileSize = data.size();
    item.status = MessageSendStatus::Sent;
    item.progress = 100;
    cacheThumbnailForItem(item);
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {FileDataRole, FileSizeRole, StatusRole, ProgressRole, ThumbnailRole, ItemRole, Qt::AccessibleTextRole});
    return true;
}

bool MeetingChatModel::failReceivingMedia(const QString &transferId, const QString &reason) {
    if (transferId.isEmpty() || !_idToRow.contains(transferId)) {
        return false;
    }
    const int row = _idToRow.value(transferId);
    if (row < 0 || row >= static_cast<int>(_items.size())) {
        return false;
    }
    auto &item = _items[static_cast<std::size_t>(row)];
    if (item.isRecalled) {
        return false;
    }
    item.status = MessageSendStatus::Failed;
    item.errorMessage = reason;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {StatusRole, ErrorMessageRole, ItemRole, Qt::AccessibleTextRole});
    return true;
}

bool MeetingChatModel::setMessageLocalFilePath(const QString &messageId, const QString &localFilePath) {
    if (messageId.isEmpty() || localFilePath.isEmpty() || !_idToRow.contains(messageId)) {
        return false;
    }
    const int row = _idToRow.value(messageId);
    if (row < 0 || row >= static_cast<int>(_items.size())) {
        return false;
    }
    auto &item = _items[static_cast<std::size_t>(row)];
    if (item.isRecalled) {
        return false;
    }
    item.localFilePath = localFilePath;
    maybeReleaseBackedFileData(item);
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, {FileDataRole, LocalFilePathRole, ItemRole, Qt::AccessibleTextRole});
    return true;
}

void MeetingChatModel::restoreRemoteSender(const RemoteChatSender &sender) {
    if (!sender.valid()) return;
    for (auto it = _remoteOrigins.begin(); it != _remoteOrigins.end();) {
        auto &previous = it->sender;
        if (previous.identity != sender.identity || previous == sender) {
            ++it;
            continue;
        }
        // Follow a stable sender once per Room transition. An identity reused in
        // the same Room must not inherit the previous participant's messages.
        if (previous.session == sender.session && previous.room < sender.room && previous.sid == sender.sid) {
            previous = sender;
            ++it;
        } else {
            it = _remoteOrigins.erase(it);
        }
    }
}

ChatRecallResult MeetingChatModel::markRemoteRecalled(
    const RemoteChatOrigin &origin, bool isPrivate, const QString &recipientIdentity,
    const QString &actorName) {
    if (!origin.sender.valid() || origin.wireId.isEmpty() || isPrivate != !recipientIdentity.isEmpty()) return {};
    int row = -1;
    for (auto it = _remoteOrigins.cbegin(); it != _remoteOrigins.cend(); ++it) {
        if (it.value() != origin) continue;
        const int candidate = _idToRow.value(it.key(), -1);
        if (candidate < 0) continue;
        const auto &item = _items[static_cast<std::size_t>(candidate)];
        if (item.isPrivate != isPrivate || item.recipientIdentity != recipientIdentity ||
            !cohavora::chat::CanRemoteRecall(origin.sender.identity.toStdString(),
                item.isMine, item.senderIdentity.toStdString())) continue;
        // Count recalled rows too. Replaying a previously consumed sequence
        // must not select another transfer reusing it.
        if (row >= 0) return {};
        row = candidate;
    }
    if (row < 0) return {};
    const auto &item = _items[static_cast<std::size_t>(row)];
    const QString receiving = item.type != ChatMessageType::Text && item.status == MessageSendStatus::Receiving
        ? item.id : QString();
    if (!recallRow(row, actorName)) return {};
    return {true, receiving};
}

bool MeetingChatModel::markRecalled(
    const QString &messageId,
    const QString &actorIdentity,
    const QString &actorName,
    bool bypassSenderCheck) {
    int row = _idToRow.value(messageId, -1);
    // The unscoped API only supports legacy public text. Live remote messages
    // require markRemoteRecalled, even if the supplied id is a local row id.
    if (!bypassSenderCheck && (actorIdentity.isEmpty() || messageId.isEmpty() ||
        messageId.startsWith(QStringLiteral("attachment-seq/")) ||
        messageId.startsWith(QStringLiteral("remote:")) || messageId.startsWith(QStringLiteral("recv:")))) return false;
    if (!bypassSenderCheck && row < 0) {
        const QString scopedId = QString::fromStdString(cohavora::chat::MakeRemoteChatUiId(
            actorIdentity.toStdString(),
            messageId.toStdString(),
            0,
            0));
        row = _idToRow.value(scopedId, -1);
    }
    if (row < 0 || row >= static_cast<int>(_items.size())) {
        return false;
    }
    const auto &item = _items[static_cast<std::size_t>(row)];
    if (!bypassSenderCheck) {
        if (item.type != ChatMessageType::Text || item.isPrivate || _remoteOrigins.contains(item.id) ||
            !cohavora::chat::CanRemoteRecall(
                actorIdentity.toStdString(),
                item.isMine,
                item.senderIdentity.toStdString())) {
            return false;
        }
    } else if (!item.isMine) return false;
    return recallRow(row, actorName);
}

bool MeetingChatModel::recallRow(int row, const QString &actorName) {
    auto &item = _items[static_cast<std::size_t>(row)];
    if (item.isRecalled) return false;
    item.isRecalled = true;
    item.recalledAt = QDateTime::currentMSecsSinceEpoch();
    item.recalledByName = actorName;
    item.text.clear();
    item.fileName.clear();
    QByteArray{}.swap(item.fileData);
    item.localFilePath.clear();
    item.fileSize = 0;
    item.errorMessage.clear();
    item.progress = 100;
    item.status = MessageSendStatus::Sent;
    removeThumbnail(item.id);

    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx);
    return true;
}

QModelIndex MeetingChatModel::indexForMessage(const QString &messageId) const {
    return messageId.isEmpty() ? QModelIndex{} : index(_idToRow.value(messageId, -1), 0);
}

RemoteChatSender MeetingChatModel::remoteSenderFor(const QString &messageId) const {
    return _remoteOrigins.value(messageId).sender;
}

ChatMessageItem MeetingChatModel::findMessage(const QString &messageId) const {
    const auto row = indexForMessage(messageId);
    return row.isValid() ? _items[static_cast<std::size_t>(row.row())] : ChatMessageItem{};
}

QVector<ChatMessageItem> MeetingChatModel::toVector() const {
    QVector<ChatMessageItem> out;
    out.reserve(static_cast<int>(_items.size()));
    for (const auto &item : _items) {
        out.push_back(item);
    }
    return out;
}

QPixmap MeetingChatModel::thumbnailForId(const QString &messageId) const {
    if (messageId.isEmpty()) {
        return {};
    }
    if (auto it = _thumbnails.find(messageId); it != _thumbnails.end()) {
        return it.value();
    }
    const int row = _idToRow.value(messageId, -1);
    if (row >= 0 && row < static_cast<int>(_items.size())) {
        cacheThumbnailForItem(_items[static_cast<std::size_t>(row)]);
        return _thumbnails.value(messageId);
    }
    return {};
}

MeetingChatFilterProxyModel::MeetingChatFilterProxyModel(QObject *parent)
    : QSortFilterProxyModel(parent) {
}

void MeetingChatFilterProxyModel::setSearchKeyword(const QString &keyword) {
    const QString cleaned = keyword.trimmed();
    if (_keyword == cleaned) {
        return;
    }
    _keyword = cleaned;
    invalidateFilter();
}

void MeetingChatFilterProxyModel::setPrivateOnly(bool privateOnly) {
    if (_privateOnly == privateOnly) {
        return;
    }
    _privateOnly = privateOnly;
    invalidateFilter();
}

bool MeetingChatFilterProxyModel::filterAcceptsRow(
    int sourceRow, const QModelIndex &sourceParent) const {
    const auto *modelPtr = sourceModel();
    if (!modelPtr) {
        return true;
    }
    const QModelIndex idx = modelPtr->index(sourceRow, 0, sourceParent);
    if (!idx.isValid()) {
        return false;
    }
    if (_privateOnly && !idx.data(IsPrivateRole).toBool()) {
        return false;
    }
    if (_keyword.isEmpty()) {
        return true;
    }
    if (idx.data(TextRole).toString().contains(_keyword, Qt::CaseInsensitive)) {
        return true;
    }
    if (idx.data(SenderNameRole).toString().contains(_keyword, Qt::CaseInsensitive)) {
        return true;
    }
    if (idx.data(FileNameRole).toString().contains(_keyword, Qt::CaseInsensitive)) {
        return true;
    }
    if (idx.data(RecipientNameRole).toString().contains(_keyword, Qt::CaseInsensitive)) {
        return true;
    }
    return false;
}

} // namespace OpenMeeting
