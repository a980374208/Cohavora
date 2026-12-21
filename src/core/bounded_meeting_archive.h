// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <QtCore/QUuid>
#include <QtCore/QVariant>
#include <optional>
#include "src/core/local_archive_cipher.h"

namespace OpenMeeting {

inline qint64 readMeetingArchiveInt64(const QJsonObject &obj, const QString &key, qint64 fallback = 0) {
    const QJsonValue v = obj.value(key);
    if (v.isUndefined() || v.isNull()) {
        return fallback;
    }
    bool ok = false;
    const qint64 res = v.toVariant().toLongLong(&ok);
    return ok ? res : static_cast<qint64>(v.toDouble(static_cast<double>(fallback)));
}

inline QString meetingArchiveSegment(const QString &raw, const QString &fallbackPrefix) {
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

inline QString meetingArchivePath(const QString &baseDirectory,
        const QString &accountScope, const QString &meetingId) {
    const QString safeScope = meetingArchiveSegment(accountScope, QStringLiteral("anonymous"));
    const QString safeMeeting = meetingArchiveSegment(meetingId, QStringLiteral("meeting"));
    return QDir(QDir(baseDirectory).filePath(safeScope)).filePath(safeMeeting + QStringLiteral(".json"));
}

// Missing is a valid first save. A failed read must never become an empty
// snapshot. Only meeting archives have the legacy oversize backup below.
inline std::optional<QJsonObject> readHistoryObject(const QString &path, int version,
        const QString &rowsKey, qint64 limit, bool backupOversize = false,
        const QString &storeKind = {}, const QString &safeScope = {}, const QString &safeRecordId = {},
        bool *wasPlaintextOut = nullptr) {
    if (wasPlaintextOut) *wasPlaintextOut = false;
    QFile file(path);
    if (!file.exists()) return QJsonObject{};
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    const auto size = file.size();
    if (size > limit && backupOversize) return QJsonObject{};
    if (size <= 0 || size > limit) return std::nullopt;
    const auto rawBytes = file.read(size + 1);
    if (file.error() != QFileDevice::NoError || rawBytes.size() != size) return std::nullopt;
    const QFileInfo fi(path);
    QDir parentDir = fi.dir();
    const QString effScope = safeScope.isEmpty() ? parentDir.dirName() : safeScope;
    const QString effRecord = safeRecordId.isEmpty() ? fi.completeBaseName() : safeRecordId;
    QString effKind = storeKind;
    if (effKind.isEmpty()) {
        parentDir.cdUp();
        effKind = parentDir.dirName();
    }
    const auto plainBytes = LocalArchiveCipher::openArchiveBlob(
        rawBytes, effKind, effScope, effRecord, wasPlaintextOut);
    if (!plainBytes) return std::nullopt;
    const auto root = QJsonDocument::fromJson(*plainBytes).object();
    if (root.value(QStringLiteral("version")).toInt() != version ||
        !root.value(rowsKey).isArray()) return std::nullopt;
    return root;
}

// Retain the newest rows that fit alongside the archive metadata.
inline bool saveBoundedMeetingArchive(const QString &path, QJsonObject root,
        const QString &rowsKey, qint64 limit,
        const QString &storeKind = {}, const QString &safeScope = {}, const QString &safeRecordId = {}) {
    const QFileInfo fi(path);
    QDir parentDir = fi.dir();
    const QString effScope = safeScope.isEmpty() ? parentDir.dirName() : safeScope;
    const QString effRecord = safeRecordId.isEmpty() ? fi.completeBaseName() : safeRecordId;
    QString effKind = storeKind;
    if (effKind.isEmpty()) {
        parentDir.cdUp();
        effKind = parentDir.dirName();
    }
    if (!readHistoryObject(path, root.value(QStringLiteral("version")).toInt(),
                           rowsKey, limit, true, effKind, effScope, effRecord)) return false;
    const qint64 maxPlainLimit = limit - LocalArchiveCipher::kEnvelopeOverheadBytes;
    if (maxPlainLimit <= 0) return false;
    auto payload = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (payload.size() > maxPlainLimit) {
        payload.clear();
        auto rows = root.take(rowsKey).toArray();
        root.insert(rowsKey, QJsonArray{});
        qint64 bytes = QJsonDocument(root).toJson(QJsonDocument::Compact).size();
        if (bytes > maxPlainLimit) return false;
        int first = rows.size();
        while (first > 0) {
            const auto rowBytes = QJsonDocument(rows.at(first - 1).toObject())
                .toJson(QJsonDocument::Compact).size();
            const qint64 cost = qint64(rowBytes) + (first < rows.size() ? 1 : 0);
            if (cost > maxPlainLimit - bytes) break;
            bytes += cost;
            --first;
        }
        if (first == rows.size() && !rows.isEmpty()) return false;
        QJsonArray retained;
        for (int i = first; i < rows.size(); ++i) retained.append(rows.at(i));
        root.insert(rowsKey, retained);
        payload = QJsonDocument(root).toJson(QJsonDocument::Compact);
        if (payload.size() > maxPlainLimit) return false;
    }
    const auto sealed = LocalArchiveCipher::sealArchiveBlob(payload, effKind, effScope, effRecord);
    if (!sealed || sealed->size() > limit) return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(*sealed) != sealed->size()) return false;
    if (QFileInfo(path).size() > limit &&
        !QFile::copy(path, path + QStringLiteral(".oversize-") + QUuid::createUuid().toString(QUuid::WithoutBraces)))
        return false;
    if (!file.commit()) return false;
    LocalArchiveCipher::hardenPrivateArchivePath(fi.absolutePath(), path);
    return true;
}

} // namespace OpenMeeting
