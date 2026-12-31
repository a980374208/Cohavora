// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/contact_types.h"

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QRectF>
#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QIcon>
#include <QtGui/QPainter>

#include <functional>
#include <optional>

namespace MeetingUI {

class InitialsAvatarPainter final {
public:
    using ImageFetchFn = std::function<void(
        const QString &url,
        std::function<void(bool ok, const QByteArray &bytes)>)>;

    static QColor colorForUserId(const QString &userId);
    static QString extractInitial(const QString &displayName);
    static QColor presenceColor(OpenMeeting::PresenceStatus status);
    static QString presenceLabel(OpenMeeting::PresenceStatus status);

    static void setImageFetcher(ImageFetchFn fetcher);
    static void setUserAvatarUrl(const QString &userId, const QString &avatarUrl);
    static QString userAvatarUrl(const QString &userId);
    static void registerAvatarChangedCallback(QObject *context, std::function<void()> onChanged);
    static void clearAvatarCache();

    static void paintAvatar(
        QPainter &painter,
        const QRectF &rect,
        const QString &userId,
        const QString &displayName,
        std::optional<OpenMeeting::PresenceStatus> presence = std::nullopt,
        const QColor &dotBorderColor = {},
        bool grayscale = false);

    static void paintRoundedRectIcon(
        QPainter &painter,
        const QRectF &rect,
        qreal cornerRadius,
        const QString &cacheKey,
        const QString &fallbackText,
        const QColor &fallbackBg,
        int fontPx = 14);

    static QIcon buildAvatarIcon(
        const QString &userId,
        const QString &displayName,
        int logicalSize,
        qreal devicePixelRatio,
        std::optional<OpenMeeting::PresenceStatus> presence = std::nullopt,
        bool grayscale = false);
};

} // namespace MeetingUI
