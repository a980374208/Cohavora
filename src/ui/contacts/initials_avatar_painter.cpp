// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/contacts/initials_avatar_painter.h"

#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"

#include <QtCore/QBuffer>
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/qglobal.h>
#include <QtGui/QFont>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtGui/QPainterPath>
#include <QtGui/QPixmap>

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace MeetingUI {
namespace {

constexpr size_t kMaxAvatarUrlEntries = 512;
constexpr size_t kMaxAvatarImageEntries = 128;
constexpr qint64 kAvatarRetryCooldownMs = 60'000;
constexpr int kMaxAvatarDecodeDim = 8192;
constexpr int64_t kMaxAvatarDecodePixels = 33'554'432LL;
constexpr int kAvatarPrescaleDim = 512;

struct AvatarUrlEntry {
    QString userId;
    QString url;
    quint64 lastUseTick = 0;
};

struct AvatarImageEntry {
    QString url;
    QImage colorImage;
    QImage grayscaleImage;
    bool loading = false;
    bool failed = false;
    qint64 failedAtMs = 0;
    quint64 lastUseTick = 0;
};

struct AvatarChangedListener {
    QPointer<QObject> context;
    std::function<void()> callback;
};

struct AvatarCacheState {
    InitialsAvatarPainter::ImageFetchFn fetcher;
    std::vector<AvatarUrlEntry> urlEntries;
    std::vector<AvatarImageEntry> imageEntries;
    std::vector<AvatarChangedListener> listeners;
    quint64 tick = 0;
    quint64 cacheGeneration = 0;
    bool notifyScheduled = false;
    bool quitHookInstalled = false;
};

AvatarCacheState &avatarState() {
    static AvatarCacheState s;
    if (!s.quitHookInstalled) {
        if (auto *app = QCoreApplication::instance()) {
            s.quitHookInstalled = true;
            QObject::connect(app, &QCoreApplication::aboutToQuit, [] {
                auto &st = avatarState();
                ++st.cacheGeneration;
                decltype(st.urlEntries){}.swap(st.urlEntries);
                decltype(st.imageEntries){}.swap(st.imageEntries);
                st.listeners.clear();
                st.fetcher = nullptr;
                st.notifyScheduled = false;
            });
        }
    }
    return s;
}

void scheduleAvatarListenersNotify() {
    auto &st = avatarState();
    if (st.notifyScheduled) return;
    auto *app = QCoreApplication::instance();
    if (!app) return;
    st.notifyScheduled = true;
    QTimer::singleShot(0, app, [] {
        auto &s = avatarState();
        s.notifyScheduled = false;
        std::vector<std::function<void()>> live;
        live.reserve(s.listeners.size());
        auto it = s.listeners.begin();
        while (it != s.listeners.end()) {
            if (!it->context || !it->callback) {
                it = s.listeners.erase(it);
            } else {
                live.push_back(it->callback);
                ++it;
            }
        }
        for (const auto &cb : live) {
            cb();
        }
    });
}

QImage decodeAvatarSquare(const QByteArray &rawBytes) {
    if (rawBytes.isEmpty()) {
        return {};
    }
    QBuffer buffer;
    buffer.setData(rawBytes);
    if (!buffer.open(QIODevice::ReadOnly)) {
        return {};
    }
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QImageReader::setAllocationLimit(64);
#endif
    const QSize rawSize = reader.size();
    if (rawSize.isValid()) {
        if (rawSize.width() <= 0 || rawSize.height() <= 0 ||
            rawSize.width() > kMaxAvatarDecodeDim || rawSize.height() > kMaxAvatarDecodeDim ||
            static_cast<int64_t>(rawSize.width()) * static_cast<int64_t>(rawSize.height()) > kMaxAvatarDecodePixels) {
            return {};
        }
        if (rawSize.width() > kAvatarPrescaleDim && rawSize.height() > kAvatarPrescaleDim) {
            reader.setScaledSize(
                rawSize.scaled(kAvatarPrescaleDim, kAvatarPrescaleDim, Qt::KeepAspectRatioByExpanding));
        }
    }
    QImage img = reader.read();
    if (img.isNull() || img.width() <= 0 || img.height() <= 0 ||
        img.width() > kMaxAvatarDecodeDim || img.height() > kMaxAvatarDecodeDim ||
        static_cast<int64_t>(img.width()) * static_cast<int64_t>(img.height()) > kMaxAvatarDecodePixels) {
        return {};
    }
    const int side = std::min(img.width(), img.height());
    const QRect crop((img.width() - side) / 2, (img.height() - side) / 2, side, side);
    QImage sq = img.copy(crop);
    if (sq.width() > 160) {
        sq = sq.scaled(160, 160, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    return sq.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

const QImage &ensureGrayscaleVariant(AvatarImageEntry &entry) {
    if (entry.grayscaleImage.isNull() && !entry.colorImage.isNull()) {
        entry.grayscaleImage = entry.colorImage
            .convertToFormat(QImage::Format_Grayscale8)
            .convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    return entry.grayscaleImage;
}

const QImage *resolveAvatarImageForUser(const QString &userId, bool grayscale) {
    if (userId.isEmpty()) return nullptr;
    auto &st = avatarState();
    QString url;
    for (auto &u : st.urlEntries) {
        if (u.userId == userId) {
            u.lastUseTick = ++st.tick;
            url = u.url;
            break;
        }
    }
    if (url.isEmpty()) return nullptr;

    AvatarImageEntry *found = nullptr;
    for (auto &img : st.imageEntries) {
        if (img.url == url) {
            img.lastUseTick = ++st.tick;
            found = &img;
            break;
        }
    }

    if (found && !found->colorImage.isNull()) {
        return grayscale ? &ensureGrayscaleVariant(*found) : &found->colorImage;
    }

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (found) {
        if (found->loading) return nullptr;
        if (found->failed && (nowMs - found->failedAtMs) < kAvatarRetryCooldownMs) {
            return nullptr;
        }
    }

    if (!st.fetcher) return nullptr;

    if (!found) {
        if (st.imageEntries.size() >= kMaxAvatarImageEntries) {
            auto oldest = std::min_element(
                st.imageEntries.begin(),
                st.imageEntries.end(),
                [](const AvatarImageEntry &a, const AvatarImageEntry &b) {
                    return a.lastUseTick < b.lastUseTick;
                });
            if (oldest != st.imageEntries.end()) {
                st.imageEntries.erase(oldest);
            }
        }
        st.imageEntries.push_back(AvatarImageEntry{url, {}, {}, true, false, 0, ++st.tick});
    } else {
        found->loading = true;
        found->failed = false;
    }

    const QString requestedUrl = url;
    const quint64 expectedCacheGen = st.cacheGeneration;
    st.fetcher(requestedUrl, [requestedUrl, expectedCacheGen](bool ok, const QByteArray &bytes) {
        auto &s = avatarState();
        if (s.cacheGeneration != expectedCacheGen) {
            return;
        }
        for (auto &entry : s.imageEntries) {
            if (entry.url != requestedUrl) continue;
            entry.loading = false;
            if (ok && !bytes.isEmpty()) {
                QImage decoded = decodeAvatarSquare(bytes);
                if (!decoded.isNull()) {
                    entry.colorImage = std::move(decoded);
                    entry.grayscaleImage = QImage();
                    entry.failed = false;
                    entry.lastUseTick = ++s.tick;
                    scheduleAvatarListenersNotify();
                    return;
                }
            }
            entry.failed = true;
            entry.failedAtMs = QDateTime::currentMSecsSinceEpoch();
            return;
        }
    });
    return nullptr;
}

// Curated 8-color semantic palette with strong white-text contrast in both Light and Dark themes.
constexpr std::array<uint32_t, 8> kAvatarPalette = {
    0x2563EB, // Cobalt Blue
    0x0D9488, // Teal
    0x7C3AED, // Violet
    0xD97706, // Amber
    0xDB2777, // Rose
    0x059669, // Emerald
    0x4F46E5, // Indigo
    0xEA580C, // Tangerine
};

uint32_t fnv1aHash(const QByteArray &bytes) {
    uint32_t hash = 2166136261u;
    for (const char ch : bytes) {
        hash ^= static_cast<uint8_t>(ch);
        hash *= 16777619u;
    }
    return hash;
}

} // namespace

QColor InitialsAvatarPainter::colorForUserId(const QString &userId) {
    const QByteArray bytes = userId.trimmed().toUtf8();
    if (bytes.isEmpty()) {
        return AppTheme::color(AppTheme::ColorRole::Accent);
    }
    const size_t idx = fnv1aHash(bytes) % kAvatarPalette.size();
    return QColor::fromRgb(kAvatarPalette[idx]);
}

QString InitialsAvatarPainter::extractInitial(const QString &displayName) {
    const QString trimmed = displayName.trimmed();
    if (trimmed.isEmpty()) return QStringLiteral("?");
    // Safely decode full Unicode code points (never splitting surrogate pairs).
    const QVector<uint> codePoints = trimmed.toUcs4();
    if (codePoints.isEmpty()) return QStringLiteral("?");
    const uint first = codePoints.first();
    if (first >= 0x4E00 && first <= 0x9FFF) {
        // For CJK names, use the last character when 2..4 chars (familiar enterprise directory style), else first.
        const uint chosen = (codePoints.size() >= 2 && codePoints.size() <= 4)
            ? codePoints.last() : first;
        return QString::fromUcs4(&chosen, 1);
    }
    return QString::fromUcs4(&first, 1).toUpper();
}

QColor InitialsAvatarPainter::presenceColor(OpenMeeting::PresenceStatus status) {
    switch (status) {
    case OpenMeeting::PresenceStatus::Online:
        return AppTheme::color(AppTheme::ColorRole::Success);
    case OpenMeeting::PresenceStatus::InMeeting:
        return AppTheme::color(AppTheme::ColorRole::Danger);
    case OpenMeeting::PresenceStatus::Away:
        return AppTheme::color(AppTheme::ColorRole::Warning);
    case OpenMeeting::PresenceStatus::Offline:
    default:
        return AppTheme::color(AppTheme::ColorRole::TextMuted);
    }
}

QString InitialsAvatarPainter::presenceLabel(OpenMeeting::PresenceStatus status) {
    switch (status) {
    case OpenMeeting::PresenceStatus::Online:
        return QCoreApplication::translate("MeetingUI", "Online");
    case OpenMeeting::PresenceStatus::InMeeting:
        return QCoreApplication::translate("MeetingUI", "In Meeting", "contact presence");
    case OpenMeeting::PresenceStatus::Away:
        return QCoreApplication::translate("MeetingUI", "Away");
    case OpenMeeting::PresenceStatus::Offline:
    default:
        return QCoreApplication::translate("MeetingUI", "Offline");
    }
}

void InitialsAvatarPainter::setImageFetcher(ImageFetchFn fetcher) {
    avatarState().fetcher = std::move(fetcher);
}

void InitialsAvatarPainter::setUserAvatarUrl(const QString &userId, const QString &avatarUrl) {
    const QString cleanUid = userId.trimmed();
    const QString cleanUrl = avatarUrl.trimmed();
    if (cleanUid.isEmpty()) return;

    auto &st = avatarState();
    for (auto it = st.urlEntries.begin(); it != st.urlEntries.end(); ++it) {
        if (it->userId == cleanUid) {
            if (it->url == cleanUrl) {
                it->lastUseTick = ++st.tick;
                return;
            }
            if (cleanUrl.isEmpty()) {
                st.urlEntries.erase(it);
            } else {
                it->url = cleanUrl;
                it->lastUseTick = ++st.tick;
            }
            scheduleAvatarListenersNotify();
            return;
        }
    }
    if (cleanUrl.isEmpty()) return;

    if (st.urlEntries.size() >= kMaxAvatarUrlEntries) {
        auto oldest = std::min_element(
            st.urlEntries.begin(),
            st.urlEntries.end(),
            [](const AvatarUrlEntry &a, const AvatarUrlEntry &b) {
                return a.lastUseTick < b.lastUseTick;
            });
        if (oldest != st.urlEntries.end()) {
            st.urlEntries.erase(oldest);
        }
    }
    st.urlEntries.push_back(AvatarUrlEntry{cleanUid, cleanUrl, ++st.tick});
    scheduleAvatarListenersNotify();
}

QString InitialsAvatarPainter::userAvatarUrl(const QString &userId) {
    const QString cleanUid = userId.trimmed();
    if (cleanUid.isEmpty()) return {};
    const auto &st = avatarState();
    for (const auto &e : st.urlEntries) {
        if (e.userId == cleanUid) return e.url;
    }
    return {};
}

void InitialsAvatarPainter::registerAvatarChangedCallback(
    QObject *context,
    std::function<void()> onChanged) {
    if (!context || !onChanged) return;
    auto &st = avatarState();
    st.listeners.erase(
        std::remove_if(st.listeners.begin(), st.listeners.end(),
                       [context](const AvatarChangedListener &l) {
                           return !l.context || l.context == context;
                       }),
        st.listeners.end());
    st.listeners.push_back(AvatarChangedListener{QPointer<QObject>(context), std::move(onChanged)});
}

void InitialsAvatarPainter::clearAvatarCache() {
    auto &st = avatarState();
    ++st.cacheGeneration;
    decltype(st.urlEntries){}.swap(st.urlEntries);
    decltype(st.imageEntries){}.swap(st.imageEntries);
    if (!QCoreApplication::closingDown()) {
        scheduleAvatarListenersNotify();
    }
}

void InitialsAvatarPainter::paintAvatar(
        QPainter &painter,
        const QRectF &rect,
        const QString &userId,
        const QString &displayName,
        std::optional<OpenMeeting::PresenceStatus> presence,
        const QColor &dotBorderColor,
        bool grayscale) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QImage *customImg = resolveAvatarImageForUser(userId, grayscale);
    if (customImg && !customImg->isNull()) {
        painter.save();
        QPainterPath clipPath;
        clipPath.addEllipse(rect);
        painter.setClipPath(clipPath);
        painter.drawImage(rect, *customImg);
        painter.restore();
    } else {
        QColor bg = colorForUserId(userId);
        if (grayscale) {
            const int gray = qGray(bg.rgb());
            bg = QColor(gray, gray, gray);
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(bg);
        painter.drawEllipse(rect);

        QFont font = Style::fontFor(Style::TypographyRole::Title);
        font.setPixelSize(std::max(10, static_cast<int>(rect.height() * 0.44)));
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(Qt::white);
        painter.drawText(rect, Qt::AlignCenter, extractInitial(displayName));
    }

    if (presence) {
        const qreal dotDiameter = std::clamp(rect.height() * 0.30, 7.0, 14.0);
        const QRectF dotRect(
            rect.right() - dotDiameter + 1.0,
            rect.bottom() - dotDiameter + 1.0,
            dotDiameter,
            dotDiameter);
        const QColor border = dotBorderColor.isValid()
            ? dotBorderColor
            : AppTheme::color(AppTheme::ColorRole::Surface);
        painter.setBrush(presenceColor(*presence));
        painter.setPen(QPen(border, std::max<qreal>(1.5, dotDiameter * 0.16)));
        painter.drawEllipse(dotRect);
    }

    painter.restore();
}

void InitialsAvatarPainter::paintRoundedRectIcon(
        QPainter &painter,
        const QRectF &rect,
        qreal cornerRadius,
        const QString &cacheKey,
        const QString &fallbackText,
        const QColor &fallbackBg,
        int fontPx) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QImage *customImg = resolveAvatarImageForUser(cacheKey, /*grayscale=*/false);
    if (customImg && !customImg->isNull()) {
        QPainterPath clipPath;
        clipPath.addRoundedRect(rect, cornerRadius, cornerRadius);
        painter.setClipPath(clipPath);
        painter.drawImage(rect, *customImg);
    } else {
        painter.setPen(Qt::NoPen);
        painter.setBrush(fallbackBg.isValid() ? fallbackBg : AppTheme::color(AppTheme::ColorRole::Accent));
        painter.drawRoundedRect(rect, cornerRadius, cornerRadius);

        QFont font = Style::fontFor(Style::TypographyRole::Title);
        font.setPixelSize(std::max(10, fontPx));
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(Qt::white);
        painter.drawText(rect, Qt::AlignCenter, fallbackText);
    }
    painter.restore();
}

QIcon InitialsAvatarPainter::buildAvatarIcon(
        const QString &userId,
        const QString &displayName,
        int logicalSize,
        qreal devicePixelRatio,
        std::optional<OpenMeeting::PresenceStatus> presence,
        bool grayscale) {
    const qreal scale = std::max<qreal>(1.0, devicePixelRatio);
    const int pixelSize = std::max(1, static_cast<int>(logicalSize * scale));
    QPixmap pix(pixelSize, pixelSize);
    pix.setDevicePixelRatio(scale);
    pix.fill(Qt::transparent);

    QPainter painter(&pix);
    paintAvatar(painter, QRectF(0.5, 0.5, logicalSize - 1.0, logicalSize - 1.0),
                userId, displayName, presence, {}, grayscale);
    return QIcon(pix);
}

} // namespace MeetingUI
