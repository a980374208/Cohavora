// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <QtCore/QUuid>

namespace OpenMeeting {

// Retain the newest rows that fit alongside the archive metadata.
inline bool saveBoundedMeetingArchive(const QString &path, QJsonObject root,
        const QString &rowsKey, qint64 limit) {
    auto payload = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (payload.size() > limit) {
        payload.clear();
        auto rows = root.take(rowsKey).toArray();
        root.insert(rowsKey, QJsonArray{});
        qint64 bytes = QJsonDocument(root).toJson(QJsonDocument::Compact).size();
        if (bytes > limit) return false;
        int first = rows.size();
        while (first > 0) {
            const auto rowBytes = QJsonDocument(rows.at(first - 1).toObject())
                .toJson(QJsonDocument::Compact).size();
            const qint64 cost = qint64(rowBytes) + (first < rows.size() ? 1 : 0);
            if (cost > limit - bytes) break;
            bytes += cost;
            --first;
        }
        if (first == rows.size() && !rows.isEmpty()) return false;
        QJsonArray retained;
        for (int i = first; i < rows.size(); ++i) retained.append(rows.at(i));
        root.insert(rowsKey, retained);
        payload = QJsonDocument(root).toJson(QJsonDocument::Compact);
        if (payload.size() > limit) return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(payload) != payload.size()) return false;
    if (QFileInfo(path).size() > limit &&
        !QFile::copy(path, path + QStringLiteral(".oversize-") + QUuid::createUuid().toString(QUuid::WithoutBraces)))
        return false;
    return file.commit();
}

} // namespace OpenMeeting
