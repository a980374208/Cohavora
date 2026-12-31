// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/channel_message_view.h"

#include "src/net/server_error_messages.h"
#include "src/net/session_manager.h"
#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/style/style_primitives.h"
#include "src/ui/window/app_dialog.h"

#include <QtCore/QBuffer>
#include <QtCore/QCoreApplication>
#include <QtCore/QDate>
#include <QtCore/QDateTime>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMimeData>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtGui/QClipboard>
#include <QtGui/QDragEnterEvent>
#include <QtGui/QDropEvent>
#include <QtGui/QFontMetrics>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QTextCursor>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFrame>
#include <QtWidgets/QGridLayout>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QStackedWidget>
#include <QtWidgets/QToolTip>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <numbers>

namespace MeetingUI {
namespace {

// ---------------------------------------------------------------------------
// Bounded 64-slot Chat Image QImage LRU Cache (UI thread only; zero QPixmap leaks)
// ---------------------------------------------------------------------------

constexpr size_t kMaxChatImageEntries = 64;
constexpr qint64 kChatImageRetryMs = 30'000;
constexpr int kMaxChatImageDecodeDim = 8192;
constexpr int64_t kMaxChatImageDecodePixels = 33'554'432LL;
constexpr int kMaxChatImageDisplayDim = 1920;

struct ChatImageEntry {
    QString cacheKey;
    QImage fullImage;
    QImage thumbImage;
    bool loading = false;
    bool failed = false;
    qint64 failedAtMs = 0;
    quint64 lastUseTick = 0;
};

struct ChatImageListener {
    QPointer<QObject> context;
    std::function<void()> callback;
};

struct ChatImageCacheState {
    std::vector<ChatImageEntry> entries;
    std::vector<ChatImageListener> listeners;
    quint64 tick = 0;
    quint64 cacheGeneration = 0;
    bool notifyScheduled = false;
    bool quitHookInstalled = false;
};

ChatImageCacheState &chatImageCache() {
    static ChatImageCacheState s;
    if (!s.quitHookInstalled) {
        if (auto *app = QCoreApplication::instance()) {
            s.quitHookInstalled = true;
            QObject::connect(app, &QCoreApplication::aboutToQuit, [] {
                clearChatImageCache();
                auto &c = chatImageCache();
                c.listeners.clear();
                c.notifyScheduled = false;
            });
        }
    }
    return s;
}

void scheduleChatImageListenersNotify() {
    auto &st = chatImageCache();
    if (st.notifyScheduled) return;
    auto *app = QCoreApplication::instance();
    if (!app) return;
    st.notifyScheduled = true;
    QTimer::singleShot(0, app, [] {
        auto &s = chatImageCache();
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

void registerChatImageListener(QObject *context, std::function<void()> cb) {
    if (!context || !cb) return;
    auto &st = chatImageCache();
    st.listeners.erase(
        std::remove_if(st.listeners.begin(), st.listeners.end(),
                       [context](const ChatImageListener &l) {
                           return !l.context || l.context == context;
                       }),
        st.listeners.end());
    st.listeners.push_back(ChatImageListener{QPointer<QObject>(context), std::move(cb)});
}

const ChatImageEntry *requestOrLookupChatImage(const QString &url) {
    const QString clean = url.trimmed();
    if (clean.isEmpty()) return nullptr;

    const QString serverScope = OpenMeeting::SessionManager::instance().serverBaseUrl().trimmed();
    const QString cacheKey = serverScope + QLatin1Char('|') + clean;

    auto &st = chatImageCache();
    ChatImageEntry *found = nullptr;
    for (auto &e : st.entries) {
        if (e.cacheKey == cacheKey) {
            e.lastUseTick = ++st.tick;
            found = &e;
            break;
        }
    }
    if (found && !found->fullImage.isNull()) {
        return found;
    }
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (found) {
        if (found->loading) return found;
        if (found->failed && (nowMs - found->failedAtMs) < kChatImageRetryMs) {
            return found;
        }
    } else {
        if (st.entries.size() >= kMaxChatImageEntries) {
            auto oldest = std::min_element(
                st.entries.begin(), st.entries.end(),
                [](const ChatImageEntry &a, const ChatImageEntry &b) {
                    return a.lastUseTick < b.lastUseTick;
                });
            if (oldest != st.entries.end()) {
                st.entries.erase(oldest);
            }
        }
        st.entries.push_back(ChatImageEntry{cacheKey, {}, {}, true, false, 0, ++st.tick});
        found = &st.entries.back();
    }
    found->loading = true;
    found->failed = false;

    const QString reqUrl = clean;
    const quint64 expectedCacheGen = st.cacheGeneration;
    OpenMeeting::SessionManager::instance().httpClient().downloadMediaBytes(
        reqUrl,
        [cacheKey, expectedCacheGen](bool ok, const QByteArray &bytes, const OpenMeeting::HttpError &) {
            auto &s = chatImageCache();
            if (s.cacheGeneration != expectedCacheGen) {
                return;
            }
            for (auto &entry : s.entries) {
                if (entry.cacheKey != cacheKey) continue;
                entry.loading = false;
                if (ok && !bytes.isEmpty()) {
                    QBuffer buffer;
                    buffer.setData(bytes);
                    if (buffer.open(QIODevice::ReadOnly)) {
                        QImageReader reader(&buffer);
                        reader.setAutoTransform(true);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
                        QImageReader::setAllocationLimit(64);
#endif
                        const QSize rawSize = reader.size();
                        bool blocked = false;
                        if (rawSize.isValid()) {
                            if (rawSize.width() <= 0 || rawSize.height() <= 0 ||
                                rawSize.width() > kMaxChatImageDecodeDim ||
                                rawSize.height() > kMaxChatImageDecodeDim ||
                                static_cast<int64_t>(rawSize.width()) * static_cast<int64_t>(rawSize.height()) > kMaxChatImageDecodePixels) {
                                blocked = true;
                            } else if (rawSize.width() > kMaxChatImageDisplayDim ||
                                       rawSize.height() > kMaxChatImageDisplayDim) {
                                reader.setScaledSize(
                                    rawSize.scaled(kMaxChatImageDisplayDim, kMaxChatImageDisplayDim, Qt::KeepAspectRatio));
                            }
                        }
                        if (!blocked) {
                            QImage img = reader.read();
                            if (!img.isNull() &&
                                img.width() > 0 && img.height() > 0 &&
                                img.width() <= kMaxChatImageDecodeDim &&
                                img.height() <= kMaxChatImageDecodeDim &&
                                static_cast<int64_t>(img.width()) * static_cast<int64_t>(img.height()) <= kMaxChatImageDecodePixels) {
                                if (img.width() > kMaxChatImageDisplayDim ||
                                    img.height() > kMaxChatImageDisplayDim) {
                                    img = img.scaled(
                                        kMaxChatImageDisplayDim, kMaxChatImageDisplayDim,
                                        Qt::KeepAspectRatio, Qt::SmoothTransformation);
                                }
                                entry.fullImage = img;
                                QImage thumb = (img.width() > 640 || img.height() > 480)
                                    ? img.scaled(640, 480, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                                    : img;
                                entry.thumbImage = thumb.convertToFormat(QImage::Format_ARGB32_Premultiplied);
                                entry.failed = false;
                                entry.lastUseTick = ++s.tick;
                                scheduleChatImageListenersNotify();
                                return;
                            }
                        }
                    }
                }
                entry.failed = true;
                entry.failedAtMs = QDateTime::currentMSecsSinceEpoch();
                scheduleChatImageListenersNotify();
                return;
            }
        });
    return found;
}

// ---------------------------------------------------------------------------
// 8 Cross-Platform Animated Vector Stickers (KOOK / Fig.4 Style)
// ---------------------------------------------------------------------------

struct StickerMeta {
    const char *id;
    const char *labelKey;
};

constexpr std::array<StickerMeta, 8> kAnimatedStickers = {{
    {"fist_pump", "Cheer Fist"},
    {"laugh_slap", "Laughing Tears"},
    {"fire_hype", "On Fire"},
    {"heart_pulse", "Heart Pulse"},
    {"party_cheers", "Celebrate"},
    {"peek_eyes", "Peeking"},
    {"trophy_gg", "Victory GG"},
    {"sleep_fish", "Slacking Off"},
}};

QString localizedStickerLabel(const QString &stickerId) {
    for (const auto &s : kAnimatedStickers) {
        if (stickerId == QLatin1String(s.id)) {
            return QCoreApplication::translate("MeetingUI", s.labelKey);
        }
    }
    return QCoreApplication::translate("MeetingUI", "Animated Sticker");
}

void paintFistPumpSticker(QPainter &p, const QRectF &rect, double phase) {
    // Fig.4: Energetic cartoon fist punching / shaking with warm peach skin & rich cocoa outline
    const qreal s = std::min(rect.width(), rect.height());
    const qreal punch = std::sin(phase * 2.0 * std::numbers::pi);
    const qreal shake = std::sin(phase * 4.0 * std::numbers::pi);
    const qreal scale = 0.90 + 0.11 * std::max(0.0, punch);
    const qreal rotDeg = -10.0 + 13.0 * shake;
    const qreal dx = punch * s * 0.04;
    const qreal dy = -std::abs(punch) * s * 0.05;

    p.save();
    p.translate(rect.center() + QPointF(dx, dy));
    p.rotate(rotDeg);
    p.scale(scale, scale);

    // Subtle motion impact arcs around upper-left / right on peak punch
    if (punch > 0.15) {
        QPen arcPen(QColor(0xF5, 0x9E, 0x0B, static_cast<int>(180 * punch)),
                    std::max<qreal>(1.8, s * 0.032), Qt::SolidLine, Qt::RoundCap);
        p.setPen(arcPen);
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(-s * 0.44, -s * 0.44, s * 0.88, s * 0.88), 115 * 16, 40 * 16);
        p.drawArc(QRectF(-s * 0.44, -s * 0.44, s * 0.88, s * 0.88), 10 * 16, 32 * 16);
    }

    const QColor skinFill(0xFF, 0xD2, 0xB4);
    const QColor skinShade(0xF4, 0xAD, 0x86);
    const QColor outline(0x9C, 0x4E, 0x26);
    const qreal lw = std::max<qreal>(2.0, s * 0.045);

    p.setPen(QPen(outline, lw, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));

    // Main clenched palm silhouette
    QLinearGradient palmGrad(-s * 0.28, -s * 0.30, s * 0.28, s * 0.32);
    palmGrad.setColorAt(0.0, QColor(0xFF, 0xDF, 0xC6));
    palmGrad.setColorAt(0.75, skinFill);
    palmGrad.setColorAt(1.0, skinShade);
    p.setBrush(palmGrad);
    p.drawRoundedRect(QRectF(-s * 0.28, -s * 0.24, s * 0.56, s * 0.54), s * 0.22, s * 0.22);

    // 4 curled cartoon knuckles stacked along upper-left curve (matching Fig.4)
    const std::array<QRectF, 4> knuckles = {{
        QRectF(-s * 0.12, -s * 0.35, s * 0.22, s * 0.21),
        QRectF(-s * 0.24, -s * 0.27, s * 0.21, s * 0.20),
        QRectF(-s * 0.31, -s * 0.13, s * 0.21, s * 0.19),
        QRectF(-s * 0.29,  s * 0.02, s * 0.22, s * 0.20),
    }};
    for (const auto &kr : knuckles) {
        p.setBrush(palmGrad);
        p.drawRoundedRect(kr, s * 0.09, s * 0.09);
    }

    // Wrapped thumb curving cleanly across the center-right palm
    QPainterPath thumb;
    thumb.moveTo(s * 0.02, -s * 0.12);
    thumb.cubicTo(s * 0.24, -s * 0.22, s * 0.34, -s * 0.02, s * 0.26, s * 0.18);
    thumb.cubicTo(s * 0.18, s * 0.34, -s * 0.06, s * 0.32, -s * 0.14, s * 0.22);
    thumb.cubicTo(-s * 0.04, s * 0.16, s * 0.04, s * 0.06, -s * 0.02, -s * 0.02);
    thumb.cubicTo(-s * 0.06, -s * 0.08, -s * 0.04, -s * 0.11, s * 0.02, -s * 0.12);
    p.setBrush(palmGrad);
    p.drawPath(thumb);

    // Soft highlight & palm crease line
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 110));
    p.drawEllipse(QRectF(s * 0.03, -s * 0.08, s * 0.12, s * 0.07));
    p.restore();
}

void paintLaughSlapSticker(QPainter &p, const QRectF &rect, double phase) {
    const qreal s = std::min(rect.width(), rect.height());
    const qreal bounce = std::abs(std::sin(phase * 2.0 * std::numbers::pi));
    const qreal tilt = std::sin(phase * 2.0 * std::numbers::pi) * 10.0;

    p.save();
    p.translate(rect.center() + QPointF(0, -bounce * s * 0.07));
    p.rotate(tilt);

    const qreal r = s * 0.37;
    QRadialGradient fg(-r * 0.25, -r * 0.25, r * 1.4);
    fg.setColorAt(0.0, QColor(0xFF, 0xEA, 0x70));
    fg.setColorAt(1.0, QColor(0xF5, 0x9E, 0x0B));
    p.setPen(QPen(QColor(0xB4, 0x53, 0x09), std::max<qreal>(1.8, s * 0.035)));
    p.setBrush(fg);
    p.drawEllipse(QPointF(0, 0), r, r);

    // Laughing > < eyes
    p.setPen(QPen(QColor(0x5C, 0x2D, 0x0C), std::max<qreal>(2.0, s * 0.045), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawLine(QPointF(-r * 0.48, -r * 0.22), QPointF(-r * 0.18, -r * 0.08));
    p.drawLine(QPointF(-r * 0.18, -r * 0.08), QPointF(-r * 0.46,  r * 0.04));
    p.drawLine(QPointF( r * 0.48, -r * 0.22), QPointF( r * 0.18, -r * 0.08));
    p.drawLine(QPointF( r * 0.18, -r * 0.08), QPointF( r * 0.46,  r * 0.04));

    // Wide laughing mouth
    QPainterPath mouth;
    mouth.moveTo(-r * 0.48, r * 0.14);
    mouth.lineTo(r * 0.48, r * 0.14);
    mouth.quadTo(0.0, r * 0.78, -r * 0.48, r * 0.14);
    p.setBrush(QColor(0x7C, 0x2D, 0x12));
    p.drawPath(mouth);

    // Flying animated blue teardrops
    const qreal tearSlide = std::fmod(phase * 1.5, 1.0);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x38, 0xBD, 0xF8));
    p.drawEllipse(QPointF(-r * (0.68 + tearSlide * 0.24), -r * 0.02 + tearSlide * r * 0.22), r * 0.16, r * 0.11);
    p.drawEllipse(QPointF( r * (0.68 + tearSlide * 0.24), -r * 0.02 + tearSlide * r * 0.22), r * 0.16, r * 0.11);
    p.restore();
}

void paintFireHypeSticker(QPainter &p, const QRectF &rect, double phase) {
    const qreal s = std::min(rect.width(), rect.height());
    const qreal flick = std::sin(phase * 4.0 * std::numbers::pi);
    const qreal sway = std::sin(phase * 2.0 * std::numbers::pi) * s * 0.05;

    p.save();
    p.translate(rect.center());

    QPainterPath outer;
    outer.moveTo(0, s * 0.38);
    outer.cubicTo(-s * 0.40, s * 0.34, -s * 0.36, -s * 0.06, -s * 0.08 + sway, -s * 0.40 - flick * s * 0.04);
    outer.cubicTo(s * 0.05, -s * 0.14, s * 0.14 + sway, -s * 0.32, s * 0.24, -s * 0.16);
    outer.cubicTo(s * 0.42, s * 0.06, s * 0.36, s * 0.34, 0, s * 0.38);
    QLinearGradient fg(0, -s * 0.42, 0, s * 0.38);
    fg.setColorAt(0.0, QColor(0xFF, 0xEA, 0x00));
    fg.setColorAt(0.45, QColor(0xFF, 0x6B, 0x00));
    fg.setColorAt(1.0, QColor(0xDC, 0x26, 0x26));
    p.setPen(QPen(QColor(0x99, 0x1B, 0x1B), std::max<qreal>(1.6, s * 0.03)));
    p.setBrush(fg);
    p.drawPath(outer);

    QPainterPath inner;
    inner.moveTo(0, s * 0.32);
    inner.cubicTo(-s * 0.20, s * 0.28, -s * 0.18, s * 0.04, sway * 0.6, -s * 0.16 + flick * s * 0.03);
    inner.cubicTo(s * 0.18, s * 0.02, s * 0.20, s * 0.28, 0, s * 0.32);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0xFE, 0xF0, 0x8A));
    p.drawPath(inner);

    // Rising sparks
    const qreal sp1 = std::fmod(phase * 1.4, 1.0);
    const qreal sp2 = std::fmod(phase * 1.4 + 0.5, 1.0);
    p.setBrush(QColor(0xFB, 0xBF, 0x24, static_cast<int>(255 * (1.0 - sp1))));
    p.drawEllipse(QPointF(-s * 0.22, -s * 0.10 - sp1 * s * 0.34), s * 0.045, s * 0.045);
    p.setBrush(QColor(0xFB, 0x92, 0x3C, static_cast<int>(255 * (1.0 - sp2))));
    p.drawEllipse(QPointF(s * 0.24, -s * 0.08 - sp2 * s * 0.32), s * 0.04, s * 0.04);
    p.restore();
}

void paintHeartPulseSticker(QPainter &p, const QRectF &rect, double phase) {
    const qreal s = std::min(rect.width(), rect.height());
    const qreal beat = 0.88 + 0.15 * std::pow(std::max(0.0, std::sin(phase * 2.0 * std::numbers::pi)), 2.0);

    p.save();
    p.translate(rect.center());
    p.scale(beat, beat);

    QPainterPath heart;
    heart.moveTo(0, s * 0.34);
    heart.cubicTo(-s * 0.46, s * 0.06, -s * 0.42, -s * 0.36, -s * 0.14, -s * 0.34);
    heart.cubicTo(-s * 0.04, -s * 0.33, 0, -s * 0.22, 0, -s * 0.18);
    heart.cubicTo(0, -s * 0.22, s * 0.04, -s * 0.33, s * 0.14, -s * 0.34);
    heart.cubicTo(s * 0.42, -s * 0.36, s * 0.46, s * 0.06, 0, s * 0.34);
    QRadialGradient hg(-s * 0.12, -s * 0.16, s * 0.52);
    hg.setColorAt(0.0, QColor(0xFB, 0x71, 0x85));
    hg.setColorAt(1.0, QColor(0xE1, 0x1D, 0x48));
    p.setPen(QPen(QColor(0x9F, 0x12, 0x39), std::max<qreal>(1.8, s * 0.035)));
    p.setBrush(hg);
    p.drawPath(heart);

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 130));
    p.drawEllipse(QRectF(-s * 0.24, -s * 0.22, s * 0.14, s * 0.09));

    // Orbiting sparkles
    const qreal a = phase * 2.0 * std::numbers::pi;
    p.setBrush(QColor(0xFD, 0xE0, 0x47));
    p.drawEllipse(QPointF(std::cos(a) * s * 0.40, std::sin(a) * s * 0.36), s * 0.05, s * 0.05);
    p.drawEllipse(QPointF(std::cos(a + 3.14) * s * 0.40, std::sin(a + 3.14) * s * 0.36), s * 0.04, s * 0.04);
    p.restore();
}

void paintPartyCheersSticker(QPainter &p, const QRectF &rect, double phase) {
    const qreal s = std::min(rect.width(), rect.height());
    const qreal pop = std::sin(phase * 2.0 * std::numbers::pi);
    const qreal burst = std::fmod(phase, 1.0);

    p.save();
    p.translate(rect.center());

    // Cone popper
    p.save();
    p.rotate(-8.0 + 8.0 * pop);
    QPolygonF cone;
    cone << QPointF(-s * 0.34, s * 0.34)
         << QPointF(-s * 0.12, -s * 0.10)
         << QPointF(s * 0.16, s * 0.14);
    p.setPen(QPen(QColor(0x9A, 0x34, 0x12), std::max<qreal>(1.6, s * 0.032), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(QColor(0xF5, 0x9E, 0x0B));
    p.drawPolygon(cone);
    p.restore();

    // Animated bursting confetti dots
    const std::array<QColor, 5> colors = {{
        QColor(0xEF, 0x44, 0x44), QColor(0x22, 0xC5, 0x5E),
        QColor(0x3B, 0x82, 0xF6), QColor(0xA8, 0x55, 0xF7), QColor(0xEA, 0xB3, 0x08)
    }};
    p.setPen(Qt::NoPen);
    for (int i = 0; i < 5; ++i) {
        const qreal ang = -1.35 + i * 0.42;
        const qreal dist = s * (0.14 + 0.30 * burst);
        QColor c = colors[static_cast<size_t>(i)];
        c.setAlpha(static_cast<int>(255 * (1.0 - burst * 0.75)));
        p.setBrush(c);
        p.drawRoundedRect(QRectF(std::cos(ang) * dist - s * 0.04,
                                 std::sin(ang) * dist - s * 0.04,
                                 s * 0.085, s * 0.055), 2.0, 2.0);
    }
    p.restore();
}

void paintPeekEyesSticker(QPainter &p, const QRectF &rect, double phase) {
    const qreal s = std::min(rect.width(), rect.height());
    const qreal lookX = std::sin(phase * 2.0 * std::numbers::pi) * s * 0.065;
    const bool blinking = std::fmod(phase, 1.0) > 0.88;

    p.save();
    p.translate(rect.center());

    const qreal ew = s * 0.33;
    const qreal eh = blinking ? s * 0.07 : s * 0.42;
    p.setPen(QPen(QColor(0x1E, 0x29, 0x3B), std::max<qreal>(1.8, s * 0.036)));
    p.setBrush(Qt::white);
    p.drawEllipse(QRectF(-ew - s * 0.04, -eh * 0.5, ew, eh));
    p.drawEllipse(QRectF( s * 0.04, -eh * 0.5, ew, eh));

    if (!blinking) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x0F, 0x17, 0x2A));
        const qreal pr = s * 0.095;
        p.drawEllipse(QPointF(-ew * 0.5 - s * 0.04 + lookX, 0), pr, pr);
        p.drawEllipse(QPointF( ew * 0.5 + s * 0.04 + lookX, 0), pr, pr);
        p.setBrush(Qt::white);
        p.drawEllipse(QPointF(-ew * 0.5 - s * 0.04 + lookX - pr * 0.35, -pr * 0.35), pr * 0.32, pr * 0.32);
        p.drawEllipse(QPointF( ew * 0.5 + s * 0.04 + lookX - pr * 0.35, -pr * 0.35), pr * 0.32, pr * 0.32);
    }
    p.restore();
}

void paintTrophyGgSticker(QPainter &p, const QRectF &rect, double phase) {
    const qreal s = std::min(rect.width(), rect.height());
    const qreal bob = std::sin(phase * 2.0 * std::numbers::pi) * s * 0.045;

    p.save();
    p.translate(rect.center() + QPointF(0, bob));
    const QColor gold(0xFB, 0xBF, 0x24);
    const QColor goldDark(0xB4, 0x53, 0x09);
    p.setPen(QPen(goldDark, std::max<qreal>(1.8, s * 0.035), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    // Handles
    p.drawArc(QRectF(-s * 0.38, -s * 0.24, s * 0.22, s * 0.26), 90 * 16, 180 * 16);
    p.drawArc(QRectF( s * 0.16, -s * 0.24, s * 0.22, s * 0.26), -90 * 16, 180 * 16);
    // Cup
    p.setBrush(gold);
    QPainterPath cup;
    cup.moveTo(-s * 0.24, -s * 0.30);
    cup.lineTo(s * 0.24, -s * 0.30);
    cup.quadTo(s * 0.22, s * 0.12, 0, s * 0.14);
    cup.quadTo(-s * 0.22, s * 0.12, -s * 0.24, -s * 0.30);
    p.drawPath(cup);
    // Stem & base
    p.drawRect(QRectF(-s * 0.05, s * 0.14, s * 0.10, s * 0.14));
    p.drawRoundedRect(QRectF(-s * 0.20, s * 0.26, s * 0.40, s * 0.10), s * 0.04, s * 0.04);

    // Gleaming star glint
    const qreal twinkle = 0.5 + 0.5 * std::sin(phase * 4.0 * std::numbers::pi);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, static_cast<int>(220 * twinkle)));
    p.drawEllipse(QPointF(-s * 0.10, -s * 0.16), s * 0.06, s * 0.06);
    p.restore();
}

void paintSleepFishSticker(QPainter &p, const QRectF &rect, double phase) {
    const qreal s = std::min(rect.width(), rect.height());
    const qreal breathe = 0.96 + 0.05 * std::sin(phase * 2.0 * std::numbers::pi);

    p.save();
    p.translate(rect.center());
    p.save();
    p.scale(breathe, 1.0 / breathe);
    const qreal r = s * 0.31;
    p.setPen(QPen(QColor(0x47, 0x55, 0x69), std::max<qreal>(1.8, s * 0.035)));
    p.setBrush(QColor(0x93, 0xC5, 0xFD));
    p.drawEllipse(QPointF(-s * 0.06, s * 0.06), r, r);
    // Closed sleepy arcs
    p.setPen(QPen(QColor(0x1E, 0x29, 0x3B), std::max<qreal>(1.8, s * 0.035), Qt::SolidLine, Qt::RoundCap));
    p.drawArc(QRectF(-s * 0.24, -s * 0.02, s * 0.14, s * 0.10), 180 * 16, 180 * 16);
    p.drawArc(QRectF(-s * 0.02, -s * 0.02, s * 0.14, s * 0.10), 180 * 16, 180 * 16);
    p.drawEllipse(QPointF(-s * 0.06, s * 0.18), s * 0.04, s * 0.05);
    p.restore();

    // Floating Z z z
    const qreal rise = std::fmod(phase, 1.0);
    QFont zf = ChannelUi::pixelFont(12, QFont::Bold);
    p.setFont(zf);
    p.setPen(QColor(0x3B, 0x82, 0xF6, static_cast<int>(255 * (1.0 - rise * 0.7))));
    p.drawText(QRectF(s * 0.10, -s * 0.16 - rise * s * 0.24, s * 0.26, s * 0.24), Qt::AlignCenter, QStringLiteral("Z"));
    const qreal rise2 = std::fmod(phase + 0.5, 1.0);
    p.setFont(ChannelUi::pixelFont(10, QFont::Bold));
    p.setPen(QColor(0x60, 0xA5, 0xFA, static_cast<int>(255 * (1.0 - rise2 * 0.7))));
    p.drawText(QRectF(s * 0.24, -s * 0.06 - rise2 * s * 0.26, s * 0.22, s * 0.22), Qt::AlignCenter, QStringLiteral("z"));
    p.restore();
}

// Live-animating sticker button inside the 2-tab sticker picker popup
class AnimatedStickerPickerButton final : public QPushButton {
public:
    AnimatedStickerPickerButton(const QString &stickerId, const QString &label, QWidget *parent = nullptr)
        : QPushButton(parent)
        , _stickerId(stickerId)
        , _label(label) {
        setFixedSize(72, 74);
        setCursor(Qt::PointingHandCursor);
        setToolTip(label);
        setAccessibleName(label);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto pal = ChannelUi::resolvePalette();
        if (underMouse()) {
            p.setPen(Qt::NoPen);
            p.setBrush(pal.hoverBg);
            p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 8.0, 8.0);
        }
        paintAnimatedSticker(p, QRectF(10, 4, 52, 52), _stickerId, QDateTime::currentMSecsSinceEpoch());
        p.setFont(ChannelUi::pixelFont(10, QFont::Medium));
        p.setPen(pal.textSecondary);
        p.drawText(QRect(2, 56, width() - 4, 16), Qt::AlignCenter, _label);
    }

private:
    QString _stickerId;
    QString _label;
};

// Gated 50ms animation + image/avatar repaint controller owned by a QListView
class ChatMediaAnimationDriver final : public QObject {
public:
    ChatMediaAnimationDriver(QListView *view,
                             ChannelMessageListModel *model,
                             ChannelMessageItemDelegate *delegate)
        : QObject(view)
        , _view(view)
        , _model(model)
        , _delegate(delegate) {
        _timer.setInterval(50);
        connect(&_timer, &QTimer::timeout, this, [this] { onAnimationTick(); });

        if (_view) {
            _view->installEventFilter(this);
            if (_view->viewport()) {
                _view->viewport()->installEventFilter(this);
            }
            if (_view->verticalScrollBar()) {
                connect(_view->verticalScrollBar(), &QScrollBar::valueChanged,
                        this, [this] { refreshTimerState(); });
            }
        }
        if (_model) {
            connect(_model, &QAbstractItemModel::rowsInserted, this, [this] { refreshTimerState(); });
            connect(_model, &QAbstractItemModel::rowsRemoved, this, [this] { refreshTimerState(); });
            connect(_model, &QAbstractItemModel::dataChanged, this, [this] { refreshTimerState(); });
            connect(_model, &QAbstractItemModel::modelReset, this, [this] { refreshTimerState(); });
        }
        if (delegate && _view) {
            connect(delegate, &ChannelMessageItemDelegate::imageClicked,
                    this, [this](const QString &url, const QString &sender) {
                        if (_view) {
                            showChatImageLightboxDialog(_view->window(), url, sender);
                        }
                    });
        }
        InitialsAvatarPainter::registerAvatarChangedCallback(this, [this] {
            if (_view && _view->viewport() && _view->isVisible()) {
                _view->viewport()->update();
            }
        });
        registerChatImageListener(this, [this] {
            if (_view && _view->viewport() && _view->isVisible()) {
                _view->doItemsLayout();
                _view->viewport()->update();
            }
        });
        refreshTimerState();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (watched == _view && event) {
            if (event->type() == QEvent::Show || event->type() == QEvent::Resize) {
                refreshTimerState();
            } else if (event->type() == QEvent::Hide) {
                _timer.stop();
                if (_delegate) {
                    _delegate->clearHoveredAction();
                }
            }
        } else if (_view && watched == _view->viewport() && event && event->type() == QEvent::Leave) {
            if (_delegate) {
                _delegate->clearHoveredAction();
            }
            _view->viewport()->unsetCursor();
            QToolTip::hideText();
            _view->viewport()->update();
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QRegion visibleStickerRegion() const {
        QRegion region;
        if (!_view || !_model || !_view->viewport() || !_view->isVisible()) {
            return region;
        }
        const QRect vp = _view->viewport()->rect();
        if (vp.isEmpty()) return region;
        const int total = _model->rowCount();
        for (int r = 0; r < total; ++r) {
            const UnifiedChatMessage *msg = _model->itemAt(r);
            if (!msg || msg->isDateDivider || msg->deleted || msg->kind != QStringLiteral("sticker")) {
                continue;
            }
            const QRect vr = _view->visualRect(_model->index(r, 0));
            if (vr.isValid() && vr.intersects(vp)) {
                region += vr.intersected(vp);
            }
        }
        return region;
    }

    void refreshTimerState() {
        if (!_view || !_view->isVisible() || visibleStickerRegion().isEmpty()) {
            if (_timer.isActive()) _timer.stop();
        } else if (!_timer.isActive()) {
            _timer.start();
        }
    }

    void onAnimationTick() {
        const QRegion dirty = visibleStickerRegion();
        if (dirty.isEmpty()) {
            _timer.stop();
            return;
        }
        if (_view && _view->viewport()) {
            _view->viewport()->update(dirty);
        }
    }

    QPointer<QListView> _view;
    QPointer<ChannelMessageListModel> _model;
    QPointer<ChannelMessageItemDelegate> _delegate;
    QTimer _timer;
};

} // namespace

void paintAnimatedSticker(
        QPainter &painter,
        const QRectF &rect,
        const QString &stickerId,
        qint64 nowMs) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    const double phase = std::fmod(static_cast<double>(nowMs % 1200) / 1200.0, 1.0);
    if (stickerId == QStringLiteral("laugh_slap")) {
        paintLaughSlapSticker(painter, rect, phase);
    } else if (stickerId == QStringLiteral("fire_hype")) {
        paintFireHypeSticker(painter, rect, phase);
    } else if (stickerId == QStringLiteral("heart_pulse")) {
        paintHeartPulseSticker(painter, rect, phase);
    } else if (stickerId == QStringLiteral("party_cheers")) {
        paintPartyCheersSticker(painter, rect, phase);
    } else if (stickerId == QStringLiteral("peek_eyes")) {
        paintPeekEyesSticker(painter, rect, phase);
    } else if (stickerId == QStringLiteral("trophy_gg")) {
        paintTrophyGgSticker(painter, rect, phase);
    } else if (stickerId == QStringLiteral("sleep_fish")) {
        paintSleepFishSticker(painter, rect, phase);
    } else {
        // Default & "fist_pump"
        paintFistPumpSticker(painter, rect, phase);
    }
    painter.restore();
}

void showChatImageLightboxDialog(
        QWidget *parent,
        const QString &imageUrl,
        const QString &senderName) {
    if (imageUrl.trimmed().isEmpty()) return;

    class ImageCanvas final : public QWidget {
    public:
        explicit ImageCanvas(QWidget *p = nullptr) : QWidget(p) {
            setMinimumSize(460, 340);
        }
        void setImage(const QImage &img) { _img = img; update(); }
        const QImage &image() const { return _img; }
    protected:
        void paintEvent(QPaintEvent *) override {
            QPainter p(this);
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            const auto pal = ChannelUi::resolvePalette();
            p.fillRect(rect(), pal.stageBg);
            if (_img.isNull()) {
                p.setFont(ChannelUi::pixelFont(13, QFont::Medium));
                p.setPen(pal.textMuted);
                p.drawText(rect(), Qt::AlignCenter,
                           QCoreApplication::translate("MeetingUI", "Loading image..."));
                return;
            }
            const QSize fitted = _img.size().scaled(
                std::max(1, width() - 16),
                std::max(1, height() - 16),
                Qt::KeepAspectRatio);
            const QRect target((width() - fitted.width()) / 2,
                               (height() - fitted.height()) / 2,
                               fitted.width(),
                               fitted.height());
            p.drawImage(target, _img);
        }
    private:
        QImage _img;
    };

    auto *dlg = new MeetingUI::Window::AppDialog(parent, [] {
        MeetingUI::Window::AppDialogOptions opts;
        opts.preferredSize = QSize(760, 560);
        opts.resizable = true;
        opts.adaptiveScroll = false;
        return opts;
    }());
    dlg->setAttribute(Qt::WA_DeleteOnClose, true);
    dlg->setObjectName(QStringLiteral("channelImageLightboxDialog"));
    dlg->setDialogTitle(senderName.trimmed().isEmpty()
        ? QCoreApplication::translate("MeetingUI", "Image Preview")
        : QCoreApplication::translate("MeetingUI", "Image from %1").arg(senderName));

    auto *canvas = new ImageCanvas(dlg->contentWidget());
    dlg->contentLayout()->setContentsMargins(12, 8, 12, 8);
    dlg->contentLayout()->addWidget(canvas, 1);

    auto *copyBtn = dlg->addActionButton(
        QCoreApplication::translate("MeetingUI", "Copy Image"), Style::ControlRole::Secondary, false);
    auto *saveBtn = dlg->addActionButton(
        QCoreApplication::translate("MeetingUI", "Save As..."), Style::ControlRole::Secondary, false);
    auto *closeBtn = dlg->addActionButton(
        QCoreApplication::translate("MeetingUI", "Close"), Style::ControlRole::Primary, true);
    QObject::connect(closeBtn, &QPushButton::clicked, dlg, &QDialog::accept);

    auto &session = OpenMeeting::SessionManager::instance();
    const quint64 expectedAuthGen = session.authGeneration();
    const QPointer<MeetingUI::Window::AppDialog> dlgGuard(dlg);
    const QPointer<ImageCanvas> canvasGuard(canvas);
    const QPointer<QPushButton> copyBtnGuard(copyBtn);
    const QPointer<QPushButton> saveBtnGuard(saveBtn);

    QObject::connect(&session, &OpenMeeting::SessionManager::authenticationReset,
                     dlg, [dlgGuard](quint64) {
                         if (dlgGuard) dlgGuard->close();
                     });
    QObject::connect(&session, &OpenMeeting::SessionManager::sessionInvalidated,
                     dlg, [dlgGuard](OpenMeeting::SessionInvalidationReason) {
                         if (dlgGuard) dlgGuard->close();
                     });
    QObject::connect(&session, &OpenMeeting::SessionManager::loggedOut,
                     dlg, [dlgGuard] {
                         if (dlgGuard) dlgGuard->close();
                     });

    auto syncFromCache = [canvasGuard, copyBtnGuard, saveBtnGuard, imageUrl] {
        if (!canvasGuard || !copyBtnGuard || !saveBtnGuard) {
            return;
        }
        const auto *entry = requestOrLookupChatImage(imageUrl);
        if (entry && !entry->fullImage.isNull()) {
            canvasGuard->setImage(entry->fullImage);
            copyBtnGuard->setEnabled(true);
            saveBtnGuard->setEnabled(true);
        } else {
            copyBtnGuard->setEnabled(false);
            saveBtnGuard->setEnabled(false);
        }
    };
    registerChatImageListener(dlg, syncFromCache);
    syncFromCache();

    QObject::connect(copyBtn, &QPushButton::clicked, dlg, [canvasGuard] {
        if (canvasGuard && !canvasGuard->image().isNull() && QApplication::clipboard()) {
            QApplication::clipboard()->setImage(canvasGuard->image());
        }
    });
    QObject::connect(saveBtn, &QPushButton::clicked, dlg, [dlgGuard, canvasGuard, expectedAuthGen] {
        if (!dlgGuard || !canvasGuard || canvasGuard->image().isNull()) {
            return;
        }
        const QString outPath = QFileDialog::getSaveFileName(
            dlgGuard.data(),
            QCoreApplication::translate("MeetingUI", "Save Image"),
            QStringLiteral("image.png"),
            QCoreApplication::translate("MeetingUI", "PNG Image (*.png);;JPEG Image (*.jpg)"));
        auto &sess = OpenMeeting::SessionManager::instance();
        if (!dlgGuard || !canvasGuard || !sess.isLoggedIn() ||
            sess.authGeneration() != expectedAuthGen ||
            canvasGuard->image().isNull() || outPath.isEmpty()) {
            return;
        }
        canvasGuard->image().save(outPath);
    });

    dlg->show();
}

void clearChatImageCache() {
    auto &c = chatImageCache();
    ++c.cacheGeneration;
    decltype(c.entries){}.swap(c.entries);
    if (!QCoreApplication::closingDown()) {
        scheduleChatImageListenersNotify();
    }
}

void attachChatMediaAndAnimationDriver(
        QListView *view,
        ChannelMessageListModel *model,
        ChannelMessageItemDelegate *delegate) {
    if (!view || !model) return;
    new ChatMediaAnimationDriver(view, model, delegate);
}

// ---------------------------------------------------------------------------
// ChannelMessageListModel
// ---------------------------------------------------------------------------

ChannelMessageListModel::ChannelMessageListModel(QObject *parent)
    : QAbstractListModel(parent) {}

int ChannelMessageListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(_items.size());
}

Qt::ItemFlags ChannelMessageListModel::flags(const QModelIndex &index) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_items.size())) {
        return Qt::NoItemFlags;
    }
    if (_items[static_cast<size_t>(index.row())].isDateDivider) {
        return Qt::ItemIsEnabled;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

const UnifiedChatMessage *ChannelMessageListModel::itemAt(int row) const {
    if (row < 0 || row >= static_cast<int>(_items.size())) {
        return nullptr;
    }
    return &_items[static_cast<size_t>(row)];
}

int ChannelMessageListModel::findMessageRow(const QString &messageId) const {
    if (messageId.isEmpty()) {
        return -1;
    }
    for (size_t i = 0; i < _items.size(); ++i) {
        if (!_items[i].isDateDivider && _items[i].messageId == messageId) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

QVariant ChannelMessageListModel::data(const QModelIndex &index, int role) const {
    const UnifiedChatMessage *m = itemAt(index.row());
    if (!m) {
        return {};
    }
    if (m->isDateDivider) {
        switch (role) {
        case Qt::DisplayRole:
        case Qt::AccessibleTextRole:
        case MsgDateLabelRole:
            return m->dateLabel;
        case MsgIsDateDividerRole:
            return true;
        default:
            return {};
        }
    }

    switch (role) {
    case Qt::DisplayRole:
    case Qt::AccessibleTextRole: {
        if (m->deleted) {
            return QCoreApplication::translate("MeetingUI", "%1: [This message was deleted]").arg(m->senderNickname);
        }
        QString body = m->content;
        if (m->kind == QStringLiteral("image")) {
            body = body.trimmed().isEmpty()
                ? QCoreApplication::translate("MeetingUI", "[Image]")
                : QStringLiteral("%1 %2").arg(QCoreApplication::translate("MeetingUI", "[Image]"), body);
        } else if (m->kind == QStringLiteral("sticker")) {
            body = QStringLiteral("[%1]").arg(localizedStickerLabel(m->content));
        }
        return QStringLiteral("%1 (%2): %3").arg(m->senderNickname, m->formattedTime, body);
    }
    case MsgIsDateDividerRole:
        return false;
    case MsgIdRole:
        return m->messageId;
    case MsgGuildIdRole:
        return m->guildId;
    case MsgChannelIdRole:
        return m->channelOrThreadId;
    case MsgSenderUserIdRole:
        return m->senderUserId;
    case MsgSenderNicknameRole:
        return m->senderNickname;
    case MsgSenderAvatarUrlRole:
        return m->senderAvatarUrl;
    case MsgSenderRoleColorRole:
        return m->senderRoleColor;
    case MsgKindRole:
        return m->kind;
    case MsgContentRole:
        return m->content;
    case MsgImageUrlRole:
        return m->imageUrl;
    case MsgImageWidthRole:
        return m->imageWidth;
    case MsgImageHeightRole:
        return m->imageHeight;
    case MsgInviteGuildIdRole:
        return m->inviteGuildId;
    case MsgInviteChannelIdRole:
        return m->inviteChannelId;
    case MsgInviteChannelNameRole:
        return m->inviteChannelName;
    case MsgReplyToIdRole:
        return m->replyToId;
    case MsgReplySenderNameRole:
        return m->replySenderName;
    case MsgReplyPreviewRole:
        return m->replyPreview;
    case MsgPinnedRole:
        return m->pinned;
    case MsgDeletedRole:
        return m->deleted;
    case MsgFormattedTimeRole:
        return m->formattedTime;
    case MsgReactionsCountRole:
        return static_cast<int>(m->reactions.size());
    default:
        return {};
    }
}

void ChannelMessageListModel::setSelfUserId(const QString &selfUserId) {
    if (_selfUserId == selfUserId) {
        return;
    }
    _selfUserId = selfUserId;
    if (!_items.empty()) {
        emit dataChanged(index(0, 0), index(static_cast<int>(_items.size()) - 1, 0));
    }
}

QString ChannelMessageListModel::formatDayDivider(qint64 epochMs) {
    if (epochMs <= 0) {
        return QCoreApplication::translate("MeetingUI", "Today");
    }
    const time_t sec = static_cast<time_t>(epochMs / 1000);
    std::tm tmLocal{};
#if defined(_WIN32)
    if (localtime_s(&tmLocal, &sec) != 0) {
        return QCoreApplication::translate("MeetingUI", "Today");
    }
#else
    if (localtime_r(&sec, &tmLocal) == nullptr) {
        return QCoreApplication::translate("MeetingUI", "Today");
    }
#endif
    const time_t nowSec = std::time(nullptr);
    std::tm nowTm{};
#if defined(_WIN32)
    localtime_s(&nowTm, &nowSec);
#else
    localtime_r(&nowSec, &nowTm);
#endif
    if (tmLocal.tm_year == nowTm.tm_year && tmLocal.tm_yday == nowTm.tm_yday) {
        return QCoreApplication::translate("MeetingUI", "Today");
    }
    return QStringLiteral("%1-%2-%3")
        .arg(tmLocal.tm_year + 1900, 4, 10, QLatin1Char('0'))
        .arg(tmLocal.tm_mon + 1, 2, 10, QLatin1Char('0'))
        .arg(tmLocal.tm_mday, 2, 10, QLatin1Char('0'));
}

QString ChannelMessageListModel::formatClockTime(qint64 epochMs) {
    if (epochMs <= 0) {
        return {};
    }
    const time_t sec = static_cast<time_t>(epochMs / 1000);
    std::tm tmLocal{};
#if defined(_WIN32)
    if (localtime_s(&tmLocal, &sec) != 0) {
        return {};
    }
#else
    if (localtime_r(&sec, &tmLocal) == nullptr) {
        return {};
    }
#endif
    return QStringLiteral("%1:%2")
        .arg(tmLocal.tm_hour, 2, 10, QLatin1Char('0'))
        .arg(tmLocal.tm_min, 2, 10, QLatin1Char('0'));
}

void ChannelMessageListModel::applyItemsIncremental(std::vector<UnifiedChatMessage> next) {
    if (next == _items) {
        return;
    }

    // Fast append path for incoming live chat messages
    if (next.size() > _items.size() && !_items.empty()) {
        bool prefixMatches = true;
        for (size_t i = 0; i < _items.size(); ++i) {
            if (!(_items[i] == next[i])) {
                prefixMatches = false;
                break;
            }
        }
        if (prefixMatches) {
            const int firstNew = static_cast<int>(_items.size());
            const int lastNew = static_cast<int>(next.size()) - 1;
            beginInsertRows(QModelIndex(), firstNew, lastNew);
            _items = std::move(next);
            endInsertRows();
            return;
        }

        // Fast prepend path for loading older message history at the top (suffix match)
        const size_t added = next.size() - _items.size();
        bool suffixMatches = true;
        for (size_t i = 0; i < _items.size(); ++i) {
            if (!(_items[i] == next[added + i])) {
                suffixMatches = false;
                break;
            }
        }
        if (suffixMatches) {
            beginInsertRows(QModelIndex(), 0, static_cast<int>(added) - 1);
            _items = std::move(next);
            endInsertRows();
            return;
        }
        if (_items.size() > 1 && _items[0].isDateDivider) {
            bool tailMatches = true;
            for (size_t i = 1; i < _items.size(); ++i) {
                if (!(_items[i] == next[added + i])) {
                    tailMatches = false;
                    break;
                }
            }
            if (tailMatches) {
                beginInsertRows(QModelIndex(), 0, static_cast<int>(added) - 1);
                _items = std::move(next);
                endInsertRows();
                emit dataChanged(index(static_cast<int>(added), 0),
                                 index(static_cast<int>(added), 0));
                return;
            }
        }
    }

    // Same row count update path (e.g. reaction toggled, message pinned or deleted)
    if (next.size() == _items.size()) {
        int firstChanged = -1;
        int lastChanged = -1;
        for (size_t i = 0; i < next.size(); ++i) {
            if (!(_items[i] == next[i])) {
                if (firstChanged < 0) firstChanged = static_cast<int>(i);
                lastChanged = static_cast<int>(i);
            }
        }
        _items = std::move(next);
        if (firstChanged >= 0) {
            emit dataChanged(index(firstChanged, 0), index(lastChanged, 0));
        }
        return;
    }

    if (next.size() > _items.size()) {
        const int oldSize = static_cast<int>(_items.size());
        const int newSize = static_cast<int>(next.size());
        beginInsertRows(QModelIndex(), oldSize, newSize - 1);
        _items = std::move(next);
        endInsertRows();
        if (oldSize > 0) {
            emit dataChanged(index(0, 0), index(oldSize - 1, 0));
        }
        return;
    }

    const int oldSize = static_cast<int>(_items.size());
    const int newSize = static_cast<int>(next.size());
    beginRemoveRows(QModelIndex(), newSize, oldSize - 1);
    _items = std::move(next);
    endRemoveRows();
    if (newSize > 0) {
        emit dataChanged(index(0, 0), index(newSize - 1, 0));
    }
}

void ChannelMessageListModel::setChannelMessages(
        const std::vector<OpenMeeting::ChannelMessage> &messages,
        const QString &fallbackGuildId) {
    std::vector<UnifiedChatMessage> next;
    next.reserve(messages.size() + 4);
    QString lastDay;

    for (const auto &m : messages) {
        const QString day = formatDayDivider(m.createdAtMs);
        if (!day.isEmpty() && day != lastDay) {
            lastDay = day;
            UnifiedChatMessage div;
            div.isDateDivider = true;
            div.dateLabel = day;
            next.push_back(std::move(div));
        }

        UnifiedChatMessage item;
        item.messageId = m.messageId;
        item.guildId = m.guildId.isEmpty() ? fallbackGuildId : m.guildId;
        item.channelOrThreadId = m.channelId;
        item.seq = m.seq;
        item.senderUserId = m.senderUserId;
        item.senderNickname = m.senderNickname.trimmed().isEmpty() ? m.senderUserId : m.senderNickname;
        item.senderAvatarUrl = m.senderAvatarUrl;
        if (!item.senderUserId.isEmpty() && !item.senderAvatarUrl.trimmed().isEmpty()) {
            InitialsAvatarPainter::setUserAvatarUrl(item.senderUserId, item.senderAvatarUrl);
        }
        item.senderRoleColor = m.senderRoleColor;
        item.kind = m.kind.trimmed().isEmpty() ? QStringLiteral("text") : m.kind;
        item.content = m.content;
        item.imageUrl = m.imageUrl;
        item.imageWidth = m.imageWidth;
        item.imageHeight = m.imageHeight;
        item.inviteGuildId = item.guildId;
        item.inviteChannelId = m.inviteChannelId;
        item.inviteChannelName = m.inviteChannelName;
        item.replyToId = m.replyToId;
        item.replySenderName = m.replySenderName;
        item.replyPreview = m.replyPreview;
        item.reactions = m.reactions;
        item.pinned = m.pinned;
        item.deleted = m.deleted;
        item.createdAtMs = m.createdAtMs;
        item.formattedTime = formatClockTime(m.createdAtMs);
        next.push_back(std::move(item));
    }

    applyItemsIncremental(std::move(next));
}

void ChannelMessageListModel::setDmMessages(const std::vector<OpenMeeting::DmMessage> &messages) {
    std::vector<UnifiedChatMessage> next;
    next.reserve(messages.size() + 4);
    QString lastDay;

    for (const auto &m : messages) {
        const QString day = formatDayDivider(m.createdAtMs);
        if (!day.isEmpty() && day != lastDay) {
            lastDay = day;
            UnifiedChatMessage div;
            div.isDateDivider = true;
            div.dateLabel = day;
            next.push_back(std::move(div));
        }

        UnifiedChatMessage item;
        item.messageId = m.messageId;
        item.channelOrThreadId = m.threadId;
        item.seq = m.seq;
        item.senderUserId = m.senderUserId;
        item.senderNickname = m.senderNickname.trimmed().isEmpty() ? m.senderUserId : m.senderNickname;
        item.senderAvatarUrl = m.senderAvatarUrl;
        if (!item.senderUserId.isEmpty() && !item.senderAvatarUrl.trimmed().isEmpty()) {
            InitialsAvatarPainter::setUserAvatarUrl(item.senderUserId, item.senderAvatarUrl);
        }
        item.kind = m.kind.trimmed().isEmpty() ? QStringLiteral("text") : m.kind;
        item.content = m.content;
        item.imageUrl = m.imageUrl;
        item.imageWidth = m.imageWidth;
        item.imageHeight = m.imageHeight;
        item.inviteGuildId = m.inviteGuildId;
        item.inviteChannelId = m.inviteChannelId;
        item.inviteChannelName = m.inviteChannelName;
        item.replyToId = m.replyToId;
        item.replyPreview = m.replyPreview;
        item.reactions = m.reactions;
        item.createdAtMs = m.createdAtMs;
        item.formattedTime = formatClockTime(m.createdAtMs);
        next.push_back(std::move(item));
    }

    applyItemsIncremental(std::move(next));
}

void ChannelMessageListModel::clearMessages() {
    applyItemsIncremental({});
}

// ---------------------------------------------------------------------------
// ChannelMessageItemDelegate
// ---------------------------------------------------------------------------

ChannelMessageItemDelegate::ChannelMessageItemDelegate(
        ChannelMessageListModel *model,
        bool compactMode,
        QObject *parent)
    : QStyledItemDelegate(parent)
    , _model(model)
    , _compactMode(compactMode) {}

ChannelMessageItemDelegate::LayoutMetrics ChannelMessageItemDelegate::computeLayout(
        const QRect &itemRect,
        const UnifiedChatMessage &msg) const {
    LayoutMetrics lm;
    const int width = std::max(220, itemRect.width());
    const int effectiveRight = itemRect.left() + width - 1;

    if (msg.isDateDivider) {
        lm.totalHeight = 32;
        return lm;
    }

    if (msg.kind == QStringLiteral("system")) {
        lm.totalHeight = 30;
        return lm;
    }

    const int hPad = _compactMode ? 10 : 16;
    const int avatarSize = _compactMode ? 28 : 34;
    const int topY = itemRect.top() + 8;

    lm.avatarRect = QRect(itemRect.left() + hPad, topY, avatarSize, avatarSize);
    const int bodyLeft = lm.avatarRect.right() + (_compactMode ? 8 : 11);
    const int bodyWidth = std::max(120, effectiveRight - hPad - bodyLeft);

    int curY = topY;

    // Optional reply quote block
    if (!msg.replyToId.isEmpty() || !msg.replyPreview.isEmpty()) {
        lm.replyRect = QRect(bodyLeft, curY, bodyWidth, 20);
        curY += 23;
    }

    // Sender nickname + time + pinned badge header
    lm.headerRect = QRect(bodyLeft, curY, bodyWidth, 18);
    curY += 20;

    // Message content text (hidden for animated sticker; optional caption for image/voice_invite)
    const bool isSticker = !msg.deleted && msg.kind == QStringLiteral("sticker");
    const bool isImage = !msg.deleted && msg.kind == QStringLiteral("image") && !msg.imageUrl.isEmpty();
    const QString displayText = msg.deleted
        ? QCoreApplication::translate("MeetingUI", "[This message was deleted]")
        : msg.content;
    if (!isSticker && (!displayText.trimmed().isEmpty() || (!isImage && msg.kind != QStringLiteral("voice_invite")))) {
        const QFont bodyFont = ChannelUi::pixelFont(_compactMode ? 12 : 13, QFont::Normal);
        const QFontMetrics fm(bodyFont);
        const QRect bound = fm.boundingRect(
            QRect(0, 0, bodyWidth, 4000),
            Qt::TextWordWrap | Qt::AlignLeft,
            displayText);
        const int textH = std::max(18, bound.height() + 2);
        lm.textRect = QRect(bodyLeft, curY, bodyWidth, textH);
        curY += textH + 4;
    }

    // Inline Image attachment thumbnail
    if (isImage) {
        const int maxW = std::min(bodyWidth, _compactMode ? 210 : 320);
        const int maxH = _compactMode ? 170 : 240;
        int srcW = msg.imageWidth;
        int srcH = msg.imageHeight;
        if (srcW <= 0 || srcH <= 0) {
            if (const auto *cached = requestOrLookupChatImage(msg.imageUrl);
                cached && !cached->thumbImage.isNull()) {
                srcW = cached->thumbImage.width();
                srcH = cached->thumbImage.height();
            } else {
                srcW = 180;
                srcH = 135;
            }
        }
        const double scale = std::min({
            1.0,
            static_cast<double>(maxW) / static_cast<double>(std::max(1, srcW)),
            static_cast<double>(maxH) / static_cast<double>(std::max(1, srcH))
        });
        const int thumbW = std::clamp(qRound(srcW * scale), 84, maxW);
        const int thumbH = std::clamp(qRound(srcH * scale), 64, maxH);
        lm.imageRect = QRect(bodyLeft, curY + 2, thumbW, thumbH);
        curY += thumbH + 6;
    }

    // Inline KOOK-style animated sticker
    if (isSticker) {
        const int stickerSize = _compactMode ? 68 : 88;
        lm.stickerRect = QRect(bodyLeft, curY + 2, stickerSize, stickerSize);
        curY += stickerSize + 6;
    }

    // Voice invite card
    if (!msg.deleted && msg.kind == QStringLiteral("voice_invite")) {
        const int cardW = std::min(bodyWidth, 320);
        lm.inviteCardRect = QRect(bodyLeft, curY + 2, cardW, 66);
        curY += 72;
    }

    // Emoji reactions row
    if (!msg.deleted && !msg.reactions.empty()) {
        const QFont rFont = ChannelUi::pixelFont(11, QFont::Medium);
        const QFontMetrics rFm(rFont);
        int rx = bodyLeft;
        int ry = curY + 2;
        const int chipH = 22;
        bool anyChip = false;

        for (const auto &react : msg.reactions) {
            if (react.userIds.isEmpty()) continue;
            anyChip = true;
            const QString label = QStringLiteral("%1 %2").arg(react.emoji).arg(react.userIds.size());
            const int chipW = std::max(38, rFm.horizontalAdvance(label) + 16);
            if (rx + chipW > bodyLeft + bodyWidth && rx > bodyLeft) {
                rx = bodyLeft;
                ry += chipH + 4;
            }
            lm.reactionChips.push_back({QRect(rx, ry, chipW, chipH), react.emoji});
            rx += chipW + 5;
        }
        if (anyChip) {
            curY = ry + chipH + 4;
        }
    }

    lm.totalHeight = std::max(avatarSize + 16, (curY - itemRect.top()) + 8);

    // Top-right hover quick-action capsule: aligned with avatar vertical axis and
    // symmetrically inset inside the row highlight / focus ring (avoiding top-edge
    // crowding on single-line messages and collision with focus ring borders).
    const int btnCount = (_allowReactions ? 1 : 0) + 1 + (_allowMoreMenu ? 1 : 0);
    const int btnW = _compactMode ? 24 : 28;
    const int btnH = _compactMode ? 22 : 24;
    const int btnGap = _compactMode ? 2 : 3;
    const int padX = _compactMode ? 2 : 3;
    const int padY = 2;
    const int barH = btnH + padY * 2;
    const int barW = padX * 2 + btnCount * btnW + std::max(0, btnCount - 1) * btnGap;
    const int rightInset = 6 + (_compactMode ? 8 : 10);
    const int barX = std::max(itemRect.left() + hPad, effectiveRight - rightInset - barW + 1);
    const int barY = itemRect.top() + (_compactMode ? 10 : 11);
    lm.hoverBarRect = QRect(barX, barY, barW, barH);
    int hx = lm.hoverBarRect.left() + padX;
    const int hy = lm.hoverBarRect.top() + padY;
    if (_allowReactions) {
        lm.hoverEmojiRect = QRect(hx, hy, btnW, btnH);
        hx += btnW + btnGap;
    }
    lm.hoverReplyRect = QRect(hx, hy, btnW, btnH);
    hx += btnW + btnGap;
    if (_allowMoreMenu) {
        lm.hoverMoreRect = QRect(hx, hy, btnW, btnH);
    }

    return lm;
}

QSize ChannelMessageItemDelegate::sizeHint(
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    const UnifiedChatMessage *msg = _model ? _model->itemAt(index.row()) : nullptr;
    int w = option.rect.width();
    if (w <= 60 && option.widget) {
        if (const auto *view = qobject_cast<const QAbstractItemView *>(option.widget)) {
            if (view->viewport() && view->viewport()->width() > 60) {
                w = view->viewport()->width();
            }
        }
        if (w <= 60 && option.widget->width() > 60) {
            w = option.widget->width();
        }
    }
    if (w <= 60) {
        w = 520;
    }
    if (!msg) {
        return QSize(w, 48);
    }
    const auto lm = computeLayout(QRect(0, 0, w, 0), *msg);
    return QSize(w, lm.totalHeight);
}

void ChannelMessageItemDelegate::paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    if (!painter || !_model) {
        return;
    }
    const UnifiedChatMessage *msg = _model->itemAt(index.row());
    if (!msg) {
        return;
    }

    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    const QRect r = option.rect;
    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    // 1. Date divider row
    if (msg->isDateDivider) {
        painter->setFont(ChannelUi::pixelFont(11, QFont::Medium));
        const QFontMetrics fm(painter->font());
        const int tw = fm.horizontalAdvance(msg->dateLabel) + 18;
        const int cy = r.center().y();
        painter->setPen(QPen(pal.borderSubtle, 1.0));
        painter->drawLine(r.left() + 16, cy, r.center().x() - tw / 2, cy);
        painter->drawLine(r.center().x() + tw / 2, cy, r.right() - 16, cy);
        painter->setPen(pal.textMuted);
        painter->drawText(r, Qt::AlignCenter, msg->dateLabel);
        painter->restore();
        return;
    }

    // 2. System pill row
    if (msg->kind == QStringLiteral("system")) {
        painter->setFont(ChannelUi::pixelFont(11, QFont::Normal));
        painter->setPen(pal.textMuted);
        painter->drawText(r.adjusted(16, 0, -16, 0), Qt::AlignCenter, msg->content);
        painter->restore();
        return;
    }

    const auto lm = computeLayout(r, *msg);
    const QRectF rowCard(r.adjusted(6, 2, -6, -2));
    const bool hasFocus = (option.state & QStyle::State_HasFocus) != 0;

    if (hovered) {
        painter->setPen(Qt::NoPen);
        QColor hoverRow = pal.hoverBg;
        hoverRow.setAlpha(pal.dark ? 70 : 120);
        painter->setBrush(hoverRow);
        painter->drawRoundedRect(rowCard, 9.0, 9.0);
    }
    if (hasFocus) {
        Style::Primitives::drawFocusRing(*painter, rowCard, 9.0, pal.lime);
    }

    // Avatar
    InitialsAvatarPainter::paintAvatar(
        *painter,
        QRectF(lm.avatarRect),
        msg->senderUserId.isEmpty() ? msg->senderNickname : msg->senderUserId,
        msg->senderNickname);

    // Inline reply quote preview
    if (lm.replyRect.isValid()) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(pal.cardAltBg);
        painter->drawRoundedRect(QRectF(lm.replyRect), 5.0, 5.0);

        const QPixmap &repIco = _icons.pixmap(ChannelUi::Glyph::ReplyArrow, 11, pal.textMuted, dpr);
        painter->drawPixmap(lm.replyRect.left() + 6, lm.replyRect.center().y() - 5, repIco);

        painter->setFont(ChannelUi::pixelFont(11, QFont::Normal));
        painter->setPen(pal.textSecondary);
        const QString quoteStr = msg->replySenderName.isEmpty()
            ? msg->replyPreview
            : QStringLiteral("%1: %2").arg(msg->replySenderName, msg->replyPreview);
        const QFontMetrics qfm(painter->font());
        const QRect qtRect = lm.replyRect.adjusted(22, 0, -6, 0);
        painter->drawText(
            qtRect,
            Qt::AlignVCenter | Qt::AlignLeft,
            qfm.elidedText(quoteStr, Qt::ElideRight, qtRect.width()));
    }

    // Header: Nickname (with highest role color) + Timestamp + Pinned tag
    {
        const QColor nameColor = ChannelUi::parseHexColor(msg->senderRoleColor, pal.textPrimary);
        painter->setFont(ChannelUi::pixelFont(_compactMode ? 12 : 13, QFont::DemiBold));
        painter->setPen(nameColor);
        const QFontMetrics nfm(painter->font());
        const QString elidedName = nfm.elidedText(msg->senderNickname, Qt::ElideRight, lm.headerRect.width() - 90);
        painter->drawText(lm.headerRect, Qt::AlignVCenter | Qt::AlignLeft, elidedName);

        int hx = lm.headerRect.left() + nfm.horizontalAdvance(elidedName) + 8;
        if (!msg->formattedTime.isEmpty()) {
            painter->setFont(ChannelUi::pixelFont(11, QFont::Normal));
            painter->setPen(pal.textMuted);
            const QFontMetrics tfm(painter->font());
            const int tw = tfm.horizontalAdvance(msg->formattedTime);
            painter->drawText(
                QRect(hx, lm.headerRect.top(), tw + 4, lm.headerRect.height()),
                Qt::AlignVCenter | Qt::AlignLeft,
                msg->formattedTime);
            hx += tw + 8;
        }
        if (msg->pinned) {
            ChannelUi::paintPillBadge(
                *painter,
                hx + 40,
                lm.headerRect.center().y(),
                QCoreApplication::translate("MeetingUI", "Pinned"),
                pal.limeSoft,
                pal.lime,
                15,
                10);
        }
    }

    // Message content body
    if (lm.textRect.isValid()) {
        QFont bodyFont = ChannelUi::pixelFont(_compactMode ? 12 : 13, QFont::Normal);
        bodyFont.setItalic(msg->deleted);
        painter->setFont(bodyFont);
        painter->setPen(msg->deleted ? pal.textMuted : pal.textPrimary);
        const QString displayText = msg->deleted
            ? QCoreApplication::translate("MeetingUI", "[This message was deleted]")
            : msg->content;
        painter->drawText(lm.textRect, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, displayText);
    }

    // Inline image attachment thumbnail
    if (lm.imageRect.isValid()) {
        const QRectF imgF(lm.imageRect);
        const auto *entry = requestOrLookupChatImage(msg->imageUrl);
        painter->save();
        QPainterPath clipPath;
        clipPath.addRoundedRect(imgF, 9.0, 9.0);
        painter->setClipPath(clipPath);
        if (entry && !entry->thumbImage.isNull()) {
            painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
            painter->drawImage(imgF, entry->thumbImage);
        } else {
            painter->setPen(Qt::NoPen);
            painter->setBrush(pal.cardAltBg);
            painter->drawRect(imgF);
            const QPixmap &pic = _icons.pixmap(ChannelUi::Glyph::PictureImage, 24, pal.textMuted, dpr);
            painter->drawPixmap(
                qRound(imgF.center().x() - 12.0),
                qRound(imgF.center().y() - 16.0),
                pic);
            painter->setFont(ChannelUi::pixelFont(11, QFont::Normal));
            painter->setPen(pal.textMuted);
            painter->drawText(
                QRectF(imgF.left() + 6, imgF.center().y() + 10, imgF.width() - 12, 18),
                Qt::AlignCenter,
                (entry && entry->failed)
                    ? QCoreApplication::translate("MeetingUI", "Failed to load image")
                    : QCoreApplication::translate("MeetingUI", "Loading image..."));
        }
        painter->restore();
        painter->setPen(QPen(pal.borderSubtle, 1.0));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(imgF.adjusted(0.5, 0.5, -0.5, -0.5), 9.0, 9.0);
    }

    // Inline animated vector sticker
    if (lm.stickerRect.isValid()) {
        paintAnimatedSticker(
            *painter,
            QRectF(lm.stickerRect),
            msg->content,
            QDateTime::currentMSecsSinceEpoch());
    }

    // Clickable Voice / Live Stream Invite Card (kind == "voice_invite")
    if (lm.inviteCardRect.isValid()) {
        const QRectF cardF(lm.inviteCardRect);
        painter->setPen(QPen(pal.lime, 1.1));
        painter->setBrush(pal.cardBg);
        painter->drawRoundedRect(cardF, 10.0, 10.0);

        painter->setFont(ChannelUi::pixelFont(11, QFont::Normal));
        painter->setPen(pal.textMuted);
        painter->drawText(
            lm.inviteCardRect.adjusted(12, 7, -12, -40),
            Qt::AlignLeft | Qt::AlignVCenter,
            QCoreApplication::translate("MeetingUI", "Voice / Live Channel Invite · Click to Join"));

        const QRectF icoBox(lm.inviteCardRect.left() + 12.0, lm.inviteCardRect.top() + 28.0, 28.0, 28.0);
        painter->setPen(Qt::NoPen);
        painter->setBrush(pal.limeSoft);
        painter->drawRoundedRect(icoBox, 7.0, 7.0);
        const QPixmap &spk = _icons.pixmap(ChannelUi::Glyph::Speaker, 15, pal.lime, dpr);
        painter->drawPixmap(qRound(icoBox.center().x() - 7.5), qRound(icoBox.center().y() - 7.5), spk);

        const int joinW = ChannelUi::paintPillBadge(
            *painter,
            lm.inviteCardRect.right() - 12,
            qRound(icoBox.center().y()),
            QCoreApplication::translate("MeetingUI", "Join Now"),
            pal.lime,
            pal.limeInk,
            24,
            11);

        painter->setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
        painter->setPen(pal.textPrimary);
        const QString chTitle = msg->inviteChannelName.trimmed().isEmpty()
            ? QCoreApplication::translate("MeetingUI", "Voice Channel")
            : msg->inviteChannelName;
        const int nameLeft = qRound(icoBox.right() + 9.0);
        const int nameW = std::max(0, lm.inviteCardRect.right() - 18 - joinW - nameLeft);
        const QFontMetrics cfm(painter->font());
        painter->drawText(
            QRect(nameLeft, qRound(icoBox.top()), nameW, 28),
            Qt::AlignVCenter | Qt::AlignLeft,
            cfm.elidedText(chTitle, Qt::ElideRight, nameW));
    }

    // Emoji reaction chips
    if (!lm.reactionChips.empty()) {
        const QString &selfId = _model->selfUserId();
        painter->setFont(ChannelUi::pixelFont(11, QFont::Medium));
        for (size_t i = 0; i < lm.reactionChips.size() && i < msg->reactions.size(); ++i) {
            const auto &chip = lm.reactionChips[i];
            // Match reaction entry
            const auto it = std::find_if(msg->reactions.begin(), msg->reactions.end(),
                                         [&](const auto &rItem) { return rItem.emoji == chip.emoji; });
            if (it == msg->reactions.end()) continue;
            const bool mine = !selfId.isEmpty() && it->userIds.contains(selfId);

            painter->setPen(QPen(mine ? pal.lime : pal.borderSubtle, 1.0));
            painter->setBrush(mine ? pal.limeSoft : pal.cardAltBg);
            painter->drawRoundedRect(QRectF(chip.rect), 11.0, 11.0);

            painter->setPen(mine ? pal.lime : pal.textSecondary);
            painter->drawText(
                chip.rect,
                Qt::AlignCenter,
                QStringLiteral("%1 %2").arg(it->emoji).arg(it->userIds.size()));
        }
    }

    // Hover quick-action bar (Emoji reaction / Quote reply / More menu)
    if (hovered && !msg->deleted) {
        const QRectF barF(lm.hoverBarRect);
        // Soft drop shadow for clean floating elevation above message background
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(0, 0, 0, pal.dark ? 68 : 20));
        painter->drawRoundedRect(barF.translated(0.0, 1.5), 8.5, 8.5);

        QColor pillBg = pal.cardBg;
        pillBg.setAlpha(pal.dark ? 244 : 252);
        const QColor pillBorder = hasFocus
            ? Style::withOpacity(pal.lime, pal.dark ? 0.42 : 0.36)
            : Style::withOpacity(pal.border, pal.dark ? 0.90 : 0.80);
        painter->setPen(QPen(pillBorder, 1.0));
        painter->setBrush(pillBg);
        painter->drawRoundedRect(barF.adjusted(0.5, 0.5, -0.5, -0.5), 8.0, 8.0);

        const int iconPx = _compactMode ? 14 : 15;
        const bool isRowActiveHover = (_hoveredActionRow == index.row());
        const auto paintActionButton = [&](const QRect &btnRect,
                                           ChannelUi::Glyph glyph,
                                           HoverActionSlot slot) {
            if (!btnRect.isValid()) return;
            const bool btnHot = isRowActiveHover && (_hoveredActionSlot == slot);
            if (btnHot) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(pal.limeSoft);
                painter->drawRoundedRect(QRectF(btnRect), 6.0, 6.0);
            }
            const QColor iconColor = btnHot ? pal.lime : pal.textSecondary;
            const QPixmap &pix = _icons.pixmap(glyph, iconPx, iconColor, dpr);
            painter->drawPixmap(
                btnRect.left() + (btnRect.width() - iconPx) / 2,
                btnRect.top() + (btnRect.height() - iconPx) / 2,
                pix);
        };

        const auto paintDividerBetween = [&](const QRect &leftBtn, const QRect &rightBtn) {
            if (!leftBtn.isValid() || !rightBtn.isValid()) return;
            const qreal divX = 0.5 * (leftBtn.right() + 1 + rightBtn.left());
            const qreal cy = barF.center().y();
            painter->setPen(QPen(pal.borderSubtle, 1.0));
            painter->drawLine(QPointF(divX, cy - 6.0), QPointF(divX, cy + 6.0));
        };

        paintActionButton(lm.hoverEmojiRect, ChannelUi::Glyph::EmojiSmile, HoverActionSlot::Emoji);
        paintDividerBetween(lm.hoverEmojiRect, lm.hoverReplyRect);
        paintActionButton(lm.hoverReplyRect, ChannelUi::Glyph::ReplyArrow, HoverActionSlot::Reply);
        paintDividerBetween(lm.hoverReplyRect, lm.hoverMoreRect);
        paintActionButton(lm.hoverMoreRect, ChannelUi::Glyph::MoreDots, HoverActionSlot::More);
    }

    painter->restore();
}

bool ChannelMessageItemDelegate::isPointOnAvatar(
        const QRect &itemRect,
        const QModelIndex &index,
        const QPoint &pos) const {
    if (!_model || !index.isValid()) {
        return false;
    }
    const UnifiedChatMessage *msg = _model->itemAt(index.row());
    if (!msg || msg->isDateDivider || msg->kind == QStringLiteral("system")) {
        return false;
    }
    return computeLayout(itemRect, *msg).avatarRect.contains(pos);
}

bool ChannelMessageItemDelegate::editorEvent(
        QEvent *event,
        QAbstractItemModel *,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) {
    if (!event || !_model || !index.isValid()) {
        return false;
    }
    const UnifiedChatMessage *msg = _model->itemAt(index.row());
    if (!msg || msg->isDateDivider || msg->kind == QStringLiteral("system")) {
        return false;
    }

    if (event->type() == QEvent::MouseMove) {
        auto *me = static_cast<QMouseEvent *>(event);
        const QPoint pos = me->pos();
        const auto lm = computeLayout(option.rect, *msg);
        HoverActionSlot nextSlot = HoverActionSlot::None;
        QString tip;
        bool clickable = lm.avatarRect.contains(pos);

        if (!msg->deleted) {
            if (lm.hoverEmojiRect.isValid() && lm.hoverEmojiRect.contains(pos)) {
                nextSlot = HoverActionSlot::Emoji;
                tip = QCoreApplication::translate("MeetingUI", "Add Reaction");
                clickable = true;
            } else if (lm.hoverReplyRect.isValid() && lm.hoverReplyRect.contains(pos)) {
                nextSlot = HoverActionSlot::Reply;
                tip = QCoreApplication::translate("MeetingUI", "Reply");
                clickable = true;
            } else if (lm.hoverMoreRect.isValid() && lm.hoverMoreRect.contains(pos)) {
                nextSlot = HoverActionSlot::More;
                tip = QCoreApplication::translate("MeetingUI", "More Actions");
                clickable = true;
            } else if ((lm.imageRect.isValid() && lm.imageRect.contains(pos)) ||
                       (lm.inviteCardRect.isValid() && lm.inviteCardRect.contains(pos))) {
                clickable = true;
            } else {
                for (const auto &chip : lm.reactionChips) {
                    if (chip.rect.contains(pos)) {
                        clickable = true;
                        break;
                    }
                }
            }
        }

        const int nextRow = (nextSlot != HoverActionSlot::None) ? index.row() : -1;
        const bool slotChanged = (nextRow != _hoveredActionRow || nextSlot != _hoveredActionSlot);
        const int prevRow = _hoveredActionRow;
        _hoveredActionRow = nextRow;
        _hoveredActionSlot = nextSlot;

        if (auto *view = qobject_cast<QAbstractItemView *>(const_cast<QWidget *>(option.widget))) {
            if (QWidget *vp = view->viewport()) {
                if (clickable) {
                    if (vp->cursor().shape() != Qt::PointingHandCursor) {
                        vp->setCursor(Qt::PointingHandCursor);
                    }
                } else if (vp->cursor().shape() != Qt::ArrowCursor) {
                    vp->unsetCursor();
                }
                if (slotChanged) {
                    if (prevRow >= 0 && prevRow != index.row() && view->model()) {
                        const QRect prevRect = view->visualRect(view->model()->index(prevRow, 0));
                        if (prevRect.isValid()) vp->update(prevRect);
                    }
                    vp->update(option.rect);
                    if (!tip.isEmpty()) {
                        QToolTip::showText(ChannelUi::mouseGlobalPos(me), tip, vp, lm.hoverBarRect);
                    } else {
                        QToolTip::hideText();
                    }
                }
            }
        }
        return false;
    }

    if (event->type() != QEvent::MouseButtonRelease) {
        return false;
    }
    auto *me = static_cast<QMouseEvent *>(event);
    if (me->button() != Qt::LeftButton) {
        return false;
    }
    const QPoint pos = me->pos();
    const QPoint globalPos = ChannelUi::mouseGlobalPos(me);
    const auto lm = computeLayout(option.rect, *msg);

    if (!msg->deleted) {
        if (lm.hoverEmojiRect.isValid() && lm.hoverEmojiRect.contains(pos)) {
            emit quickEmojiPickerRequested(msg->messageId, globalPos);
            return true;
        }
        if (lm.hoverReplyRect.isValid() && lm.hoverReplyRect.contains(pos)) {
            QString preview = msg->content.left(60);
            if (msg->kind == QStringLiteral("image") && preview.trimmed().isEmpty()) {
                preview = QCoreApplication::translate("MeetingUI", "[Image]");
            } else if (msg->kind == QStringLiteral("sticker")) {
                preview = QStringLiteral("[%1]").arg(localizedStickerLabel(msg->content));
            }
            emit replyRequested(msg->messageId, msg->senderNickname, preview);
            return true;
        }
        if (lm.hoverMoreRect.isValid() && lm.hoverMoreRect.contains(pos)) {
            emit messageMoreMenuRequested(
                msg->messageId, msg->content, msg->pinned, msg->senderUserId, globalPos);
            return true;
        }
        if (lm.imageRect.isValid() && lm.imageRect.contains(pos)) {
            emit imageClicked(msg->imageUrl, msg->senderNickname);
            return true;
        }
        if (lm.inviteCardRect.isValid() && lm.inviteCardRect.contains(pos)) {
            emit voiceInviteJoinRequested(msg->inviteGuildId, msg->inviteChannelId);
            return true;
        }
        for (const auto &chip : lm.reactionChips) {
            if (chip.rect.contains(pos)) {
                emit reactionToggleRequested(msg->messageId, chip.emoji);
                return true;
            }
        }
    }

    if (lm.avatarRect.contains(pos)) {
        emit senderContextMenuRequested(msg->senderUserId, msg->senderNickname, globalPos);
        return true;
    }

    return false;
}

// ---------------------------------------------------------------------------
// Quick Emoji Popup Helper
// ---------------------------------------------------------------------------

void showQuickEmojiPopup(
        QWidget *parent,
        const QPoint &globalAnchor,
        std::function<void(const QString &)> onPicked) {
    const auto pal = ChannelUi::resolvePalette();
    auto *pop = new ChannelUi::ChannelPopupFrame(parent);
    pop->setObjectName(QStringLiteral("channelQuickEmojiPopup"));
    pop->setAccessibleName(QCoreApplication::translate("MeetingUI", "Quick Emoji Reactions Popover"));
    pop->setCornerRadius(10.0);

    auto *grid = new QGridLayout(pop);
    grid->setContentsMargins(12, 12, 12, 12);
    grid->setSpacing(4);

    static const QStringList kEmojis = {
        QStringLiteral("👍"), QStringLiteral("🔥"), QStringLiteral("😂"), QStringLiteral("🎉"),
        QStringLiteral("❤️"), QStringLiteral("👀"), QStringLiteral("🚀"), QStringLiteral("👏"),
    };

    for (int i = 0; i < kEmojis.size(); ++i) {
        const QString em = kEmojis[i];
        auto *btn = new QPushButton(em, pop);
        btn->setFixedSize(34, 34);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setAccessibleName(em);
        btn->setFont(ChannelUi::pixelFont(16, QFont::Normal));
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: transparent; border: none; border-radius: 6px; outline: none; }"
            "QPushButton:hover { background: %1; }"
            "QPushButton:pressed { background: %2; }")
            .arg(ChannelUi::qss(pal.hoverBg), ChannelUi::qss(pal.selectedBg)));
        QObject::connect(btn, &QPushButton::clicked, pop, [pop, em, cb = onPicked] {
            pop->retirePopup();
            if (cb) cb(em);
        });
        grid->addWidget(btn, i / 4, i % 4);
    }

    pop->adjustSize();
    pop->move(globalAnchor - QPoint(pop->width() / 2, pop->height() + 6));
    pop->show();
}

void showEmojiAndStickerPopup(
        QWidget *parent,
        const QPoint &globalAnchor,
        std::function<void(const QString &)> onEmojiPicked,
        std::function<void(const QString &)> onStickerPicked) {
    const auto pal = ChannelUi::resolvePalette();
    auto *pop = new ChannelUi::ChannelPopupFrame(parent);
    pop->setObjectName(QStringLiteral("channelEmojiAndStickerPopup"));
    pop->setAccessibleName(QCoreApplication::translate("MeetingUI", "Emoji and Animated Stickers Popover"));
    pop->setCornerRadius(12.0);

    auto *root = new QVBoxLayout(pop);
    root->setContentsMargins(14, 12, 14, 14);
    root->setSpacing(8);

    auto *tabRow = new QHBoxLayout();
    tabRow->setContentsMargins(0, 0, 0, 0);
    tabRow->setSpacing(6);

    auto *emojiTabBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Emoji"), pop);
    auto *stickerTabBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Animated Stickers"), pop);
    emojiTabBtn->setFixedHeight(26);
    stickerTabBtn->setFixedHeight(26);
    emojiTabBtn->setCursor(Qt::PointingHandCursor);
    stickerTabBtn->setCursor(Qt::PointingHandCursor);
    tabRow->addWidget(emojiTabBtn);
    tabRow->addWidget(stickerTabBtn);
    tabRow->addStretch(1);
    root->addLayout(tabRow);

    auto *stack = new QStackedWidget(pop);

    // Page 0: Standard Unicode emojis (24 common emojis in 6x4 grid)
    auto *emojiPage = new QWidget(stack);
    auto *emojiGrid = new QGridLayout(emojiPage);
    emojiGrid->setContentsMargins(0, 2, 0, 0);
    emojiGrid->setSpacing(4);
    static const QStringList kComposerEmojis = {
        QStringLiteral("😀"), QStringLiteral("😂"), QStringLiteral("🥹"), QStringLiteral("😎"),
        QStringLiteral("🤔"), QStringLiteral("😭"), QStringLiteral("😡"), QStringLiteral("🥳"),
        QStringLiteral("👍"), QStringLiteral("👏"), QStringLiteral("🙏"), QStringLiteral("💪"),
        QStringLiteral("🔥"), QStringLiteral("❤️"), QStringLiteral("🎉"), QStringLiteral("🚀"),
        QStringLiteral("👀"), QStringLiteral("💯"), QStringLiteral("✨"), QStringLiteral("🎮"),
        QStringLiteral("🏆"), QStringLiteral("☕"), QStringLiteral("🍻"), QStringLiteral("🫡"),
    };
    for (int i = 0; i < kComposerEmojis.size(); ++i) {
        const QString em = kComposerEmojis[i];
        auto *btn = new QPushButton(em, emojiPage);
        btn->setFixedSize(44, 38);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setAccessibleName(em);
        btn->setFont(ChannelUi::pixelFont(16, QFont::Normal));
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: transparent; border: none; border-radius: 7px; outline: none; }"
            "QPushButton:hover { background: %1; }"
            "QPushButton:pressed { background: %2; }")
            .arg(ChannelUi::qss(pal.hoverBg), ChannelUi::qss(pal.selectedBg)));
        QObject::connect(btn, &QPushButton::clicked, pop, [pop, em, cb = onEmojiPicked] {
            pop->retirePopup();
            if (cb) cb(em);
        });
        emojiGrid->addWidget(btn, i / 6, i % 6);
    }
    stack->addWidget(emojiPage);

    // Page 1: 8 Live-Animating Vector Stickers (4x2 grid)
    auto *stickerPage = new QWidget(stack);
    auto *stickerGrid = new QGridLayout(stickerPage);
    stickerGrid->setContentsMargins(0, 2, 0, 0);
    stickerGrid->setSpacing(6);
    auto *stickerButtons = new QVector<QPointer<QWidget>>();
    QObject::connect(pop, &QObject::destroyed, [stickerButtons] { delete stickerButtons; });
    for (int i = 0; i < static_cast<int>(kAnimatedStickers.size()); ++i) {
        const QString sid = QString::fromLatin1(kAnimatedStickers[static_cast<size_t>(i)].id);
        const QString label = QCoreApplication::translate("MeetingUI", kAnimatedStickers[static_cast<size_t>(i)].labelKey);
        auto *sbtn = new AnimatedStickerPickerButton(sid, label, stickerPage);
        stickerButtons->push_back(sbtn);
        QObject::connect(sbtn, &QPushButton::clicked, pop, [pop, sid, cb = onStickerPicked] {
            pop->retirePopup();
            if (cb) cb(sid);
        });
        stickerGrid->addWidget(sbtn, i / 4, i % 4);
    }
    stack->addWidget(stickerPage);
    root->addWidget(stack);

    auto *animTimer = new QTimer(pop);
    animTimer->setInterval(50);
    QObject::connect(animTimer, &QTimer::timeout, pop, [stickerButtons] {
        for (const auto &w : *stickerButtons) {
            if (w && w->isVisible()) w->update();
        }
    });

    auto applyTabStyles = [pal, emojiTabBtn, stickerTabBtn, stack, animTimer](int idx) {
        stack->setCurrentIndex(idx);
        auto styleTab = [&](QPushButton *b, bool active) {
            b->setFont(ChannelUi::pixelFont(12, active ? QFont::Bold : QFont::Medium));
            b->setStyleSheet(QStringLiteral(
                "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; padding: 0 10px; outline: none; }"
                "QPushButton:hover { background: %3; }")
                .arg(active ? ChannelUi::qss(pal.limeSoft) : QStringLiteral("transparent"),
                     active ? pal.lime.name() : pal.textSecondary.name(),
                     active ? ChannelUi::qss(pal.limeSoft) : ChannelUi::qss(pal.hoverBg)));
        };
        styleTab(emojiTabBtn, idx == 0);
        styleTab(stickerTabBtn, idx == 1);
        if (idx == 1) animTimer->start();
        else animTimer->stop();
    };
    QObject::connect(emojiTabBtn, &QPushButton::clicked, pop, [applyTabStyles] { applyTabStyles(0); });
    QObject::connect(stickerTabBtn, &QPushButton::clicked, pop, [applyTabStyles] { applyTabStyles(1); });
    // Default open on Animated Stickers tab if desired? Open on Emoji tab with Sticker tab 1-click away.
    applyTabStyles(0);

    pop->adjustSize();
    pop->move(globalAnchor - QPoint(pop->width() / 2, pop->height() + 6));
    pop->show();
}

// ---------------------------------------------------------------------------
// ChannelChatComposerWidget
// ---------------------------------------------------------------------------

ChannelChatComposerWidget::ChannelChatComposerWidget(QWidget *parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("channelChatComposerWidget"));
    connect(&OpenMeeting::SessionManager::instance(), &OpenMeeting::SessionManager::authenticationReset,
            this, &ChannelChatComposerWidget::resetConversation);
    setAcceptDrops(true);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(12, 4, 12, 12);
    root->setSpacing(0);

    // Reply quote cancelable banner (hidden when not replying)
    _replyBanner = new QWidget(this);
    _replyBanner->setFixedHeight(28);
    auto *replyRow = new QHBoxLayout(_replyBanner);
    replyRow->setContentsMargins(12, 0, 6, 0);
    replyRow->setSpacing(6);

    _replyLabel = new QLabel(_replyBanner);
    _replyLabel->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    replyRow->addWidget(_replyLabel, 1);

    _cancelReplyBtn = new QPushButton(_replyBanner);
    _cancelReplyBtn->setObjectName(QStringLiteral("channelComposerCancelReplyBtn"));
    _cancelReplyBtn->setFixedSize(20, 20);
    _cancelReplyBtn->setCursor(Qt::PointingHandCursor);
    _cancelReplyBtn->setFlat(true);
    connect(_cancelReplyBtn, &QPushButton::clicked, this, [this] {
        clearReplyContext();
    });
    replyRow->addWidget(_cancelReplyBtn, 0);
    _replyBanner->hide();
    root->addWidget(_replyBanner);

    // Floating rounded input pill
    _pillFrame = new QWidget(this);
    _pillFrame->setObjectName(QStringLiteral("channelComposerPillFrame"));
    auto *pillRow = new QHBoxLayout(_pillFrame);
    pillRow->setContentsMargins(8, 4, 8, 4);
    pillRow->setSpacing(6);

    _emojiBtn = new QPushButton(_pillFrame);
    _emojiBtn->setObjectName(QStringLiteral("channelComposerEmojiBtn"));
    _emojiBtn->setFixedSize(28, 28);
    _emojiBtn->setCursor(Qt::PointingHandCursor);
    _emojiBtn->setFlat(true);
    connect(_emojiBtn, &QPushButton::clicked, this, [this] {
        const QPoint pos = _emojiBtn->mapToGlobal(QPoint(_emojiBtn->width() / 2, 0));
        showEmojiAndStickerPopup(
            this,
            pos,
            [this](const QString &emoji) {
                if (_inputEdit) {
                    _inputEdit->insertPlainText(emoji);
                    _inputEdit->setFocus();
                }
            },
            [this](const QString &stickerId) {
                const QString replyId = _replyToMessageId;
                clearReplyContext();
                emit stickerSubmitted(stickerId, replyId);
            });
    });
    pillRow->addWidget(_emojiBtn, 0, Qt::AlignBottom);

    _imageBtn = new QPushButton(_pillFrame);
    _imageBtn->setObjectName(QStringLiteral("channelComposerImageBtn"));
    _imageBtn->setFixedSize(28, 28);
    _imageBtn->setCursor(Qt::PointingHandCursor);
    _imageBtn->setFlat(true);
    connect(_imageBtn, &QPushButton::clicked, this, [this] {
        handlePickImageFile();
    });
    pillRow->addWidget(_imageBtn, 0, Qt::AlignBottom);

    _inputEdit = new ImePlaceholderPlainTextEdit(_pillFrame);
    _inputEdit->setObjectName(QStringLiteral("channelComposerInputEdit"));
    _inputEdit->setFrameShape(QFrame::NoFrame);
    _inputEdit->document()->setDocumentMargin(2.0);
    _inputEdit->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _inputEdit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _inputEdit->setFont(ChannelUi::pixelFont(13, QFont::Normal));
    _inputEdit->setFixedHeight(32);
    _inputEdit->setAcceptDrops(true);
    _inputEdit->installEventFilter(this);
    if (_inputEdit->viewport()) {
        _inputEdit->viewport()->installEventFilter(this);
    }
    connect(_inputEdit, &QPlainTextEdit::textChanged, this, [this] {
        updateEditorHeight();
    });
    pillRow->addWidget(_inputEdit, 1);

    _voiceInviteBtn = new QPushButton(_pillFrame);
    _voiceInviteBtn->setObjectName(QStringLiteral("channelComposerVoiceInviteBtn"));
    _voiceInviteBtn->setFixedSize(28, 28);
    _voiceInviteBtn->setCursor(Qt::PointingHandCursor);
    _voiceInviteBtn->setFlat(true);
    connect(_voiceInviteBtn, &QPushButton::clicked,
            this, &ChannelChatComposerWidget::sendVoiceInviteRequested);
    pillRow->addWidget(_voiceInviteBtn, 0, Qt::AlignBottom);

    _sendBtn = new QPushButton(_pillFrame);
    _sendBtn->setObjectName(QStringLiteral("channelComposerSendBtn"));
    _sendBtn->setFixedHeight(28);
    _sendBtn->setCursor(Qt::PointingHandCursor);
    connect(_sendBtn, &QPushButton::clicked, this, [this] {
        submitCurrentText();
    });
    pillRow->addWidget(_sendBtn, 0, Qt::AlignBottom);

    root->addWidget(_pillFrame);

    retranslateUi();
    refreshTheme();
}

void ChannelChatComposerWidget::setPlaceholderText(const QString &placeholder) {
    if (_inputEdit) {
        _inputEdit->setManagedPlaceholderText(placeholder);
    }
}

void ChannelChatComposerWidget::setVoiceInviteButtonVisible(bool visible) {
    if (_voiceInviteBtn) {
        _voiceInviteBtn->setVisible(visible);
    }
}

void ChannelChatComposerWidget::setReplyContext(
        const QString &messageId,
        const QString &senderName,
        const QString &preview) {
    ++_replyRevision;
    _replyToMessageId = messageId;
    if (_replyLabel) {
        const QFontMetrics fm(_replyLabel->font());
        const QString text = QCoreApplication::translate("MeetingUI", "Replying to %1: %2")
            .arg(senderName, preview.simplified());
        _replyLabel->setText(fm.elidedText(text, Qt::ElideRight, std::max(180, width() - 70)));
    }
    if (_replyBanner && !_replyBanner->isVisible()) {
        _replyBanner->show();
    }
    focusInput();
}

void ChannelChatComposerWidget::resetConversation() {
    ++_uploadGeneration;
    _uploadingImage = false;
    clearReplyContext();
    clearPendingMentions();
    if (_imageBtn) _imageBtn->setEnabled(true);
}

void ChannelChatComposerWidget::clearReplyContext() {
    ++_replyRevision;
    _replyToMessageId.clear();
    if (_replyBanner && !_replyBanner->isHidden()) {
        _replyBanner->hide();
    }
}

void ChannelChatComposerWidget::clearPendingMentions() {
    _pendingMentions.clear();
}

void ChannelChatComposerWidget::insertMention(const QString &displayName, const QString &userId) {
    const QString token = QStringLiteral("@%1").arg(displayName);
    if (!userId.isEmpty()) {
        const bool exists = std::any_of(
            _pendingMentions.begin(),
            _pendingMentions.end(),
            [&](const PendingMention &m) { return m.userId == userId && m.token == token; });
        if (!exists) {
            _pendingMentions.push_back({userId, token});
        }
    }
    if (_inputEdit) {
        _inputEdit->insertPlainText(token + QLatin1Char(' '));
        focusInput();
    }
}

void ChannelChatComposerWidget::focusInput() {
    if (_inputEdit) {
        _inputEdit->setFocus(Qt::OtherFocusReason);
    }
}

bool ChannelChatComposerWidget::eventFilter(QObject *watched, QEvent *event) {
    if ((watched == _inputEdit || (_inputEdit && watched == _inputEdit->viewport())) && event) {
        if (event->type() == QEvent::KeyPress && watched == _inputEdit) {
            auto *ke = static_cast<QKeyEvent *>(event);
            if (ke->matches(QKeySequence::Paste)) {
                if (const auto *cb = QApplication::clipboard()) {
                    if (tryHandleImageDropOrPaste(cb->mimeData())) {
                        return true;
                    }
                }
            }
            if ((ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) &&
                !(ke->modifiers() & Qt::ShiftModifier)) {
                submitCurrentText();
                return true;
            }
            if (ke->key() == Qt::Key_Escape && !_replyToMessageId.isEmpty()) {
                clearReplyContext();
                return true;
            }
        } else if (event->type() == QEvent::DragEnter) {
            auto *de = static_cast<QDragEnterEvent *>(event);
            if (de->mimeData() && (de->mimeData()->hasImage() || de->mimeData()->hasUrls())) {
                de->acceptProposedAction();
                return true;
            }
        } else if (event->type() == QEvent::Drop) {
            auto *de = static_cast<QDropEvent *>(event);
            if (tryHandleImageDropOrPaste(de->mimeData())) {
                de->acceptProposedAction();
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ChannelChatComposerWidget::dragEnterEvent(QDragEnterEvent *event) {
    if (event && event->mimeData() &&
        (event->mimeData()->hasImage() || event->mimeData()->hasUrls())) {
        event->acceptProposedAction();
        return;
    }
    QWidget::dragEnterEvent(event);
}

void ChannelChatComposerWidget::dropEvent(QDropEvent *event) {
    if (event && tryHandleImageDropOrPaste(event->mimeData())) {
        event->acceptProposedAction();
        return;
    }
    QWidget::dropEvent(event);
}

void ChannelChatComposerWidget::handlePickImageFile() {
    if (_uploadingImage) return;
    auto &session = OpenMeeting::SessionManager::instance();
    if (!session.isLoggedIn()) return;
    const QPointer<ChannelChatComposerWidget> self(this);
    const auto generation = _uploadGeneration;
    const quint64 expectedAuthGen = session.authGeneration();
    const QString filePath = QFileDialog::getOpenFileName(
        window(),
        QCoreApplication::translate("MeetingUI", "Choose Image to Send"),
        QString(),
        QCoreApplication::translate("MeetingUI", "Images (*.png *.jpg *.jpeg *.webp *.gif)"));
    if (!self || !session.isLoggedIn() || session.authGeneration() != expectedAuthGen ||
        generation != self->_uploadGeneration || filePath.isEmpty()) {
        return;
    }

    QFile f(filePath);
    QByteArray rawBytes;
    if (f.open(QIODevice::ReadOnly)) {
        rawBytes = f.read(4 * 1024 * 1024 + 1);
    }
    const QString ext = QFileInfo(filePath).suffix().toLower();
    QString mime = QStringLiteral("image/png");
    if (ext == QStringLiteral("jpg") || ext == QStringLiteral("jpeg")) mime = QStringLiteral("image/jpeg");
    else if (ext == QStringLiteral("webp")) mime = QStringLiteral("image/webp");
    else if (ext == QStringLiteral("gif")) mime = QStringLiteral("image/gif");

    QImageReader reader(filePath);
    reader.setAutoTransform(true);
    const QImage img = reader.read();
    if (img.isNull()) {
        ChannelUi::showThemedNoticeBox(
            window(),
            QMessageBox::Warning,
            QCoreApplication::translate("MeetingUI", "Send Image"),
            QCoreApplication::translate("MeetingUI", "Failed to read the selected image file."),
            QStringLiteral("channelSendImageReadError"));
        return;
    }
    uploadAndEmitImage(img, rawBytes, mime);
}

bool ChannelChatComposerWidget::tryHandleImageDropOrPaste(const QMimeData *mimeData) {
    if (!mimeData || _uploadingImage) return false;
    if (mimeData->hasImage()) {
        const QImage img = qvariant_cast<QImage>(mimeData->imageData());
        if (!img.isNull()) {
            uploadAndEmitImage(img);
            return true;
        }
    }
    if (mimeData->hasUrls()) {
        for (const QUrl &u : mimeData->urls()) {
            if (!u.isLocalFile()) continue;
            const QString localPath = u.toLocalFile();
            const QString ext = QFileInfo(localPath).suffix().toLower();
            if (ext != QStringLiteral("png") && ext != QStringLiteral("jpg") &&
                ext != QStringLiteral("jpeg") && ext != QStringLiteral("webp") &&
                ext != QStringLiteral("gif")) {
                continue;
            }
            QFile f(localPath);
            QByteArray raw;
            if (f.open(QIODevice::ReadOnly)) {
                raw = f.read(4 * 1024 * 1024 + 1);
            }
            QString mime = QStringLiteral("image/png");
            if (ext == QStringLiteral("jpg") || ext == QStringLiteral("jpeg")) mime = QStringLiteral("image/jpeg");
            else if (ext == QStringLiteral("webp")) mime = QStringLiteral("image/webp");
            else if (ext == QStringLiteral("gif")) mime = QStringLiteral("image/gif");

            QImageReader reader(localPath);
            reader.setAutoTransform(true);
            const QImage img = reader.read();
            if (!img.isNull()) {
                uploadAndEmitImage(img, raw, mime);
                return true;
            }
        }
    }
    return false;
}

void ChannelChatComposerWidget::uploadAndEmitImage(
        const QImage &image,
        const QByteArray &originalBytes,
        const QString &originalMime) {
    if (_uploadingImage || image.isNull() || image.width() <= 0 || image.height() <= 0) {
        return;
    }

    constexpr int kMaxDim = 1920;
    constexpr qint64 kMaxBytes = 3500 * 1024;
    QImage target = image;
    bool resized = false;
    if (target.width() > kMaxDim || target.height() > kMaxDim) {
        target = target.scaled(kMaxDim, kMaxDim, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        resized = true;
    }

    QByteArray payload;
    QString mimeType = originalMime.trimmed();
    if (!resized && !originalBytes.isEmpty() && originalBytes.size() <= kMaxBytes && !mimeType.isEmpty()) {
        payload = originalBytes;
    } else {
        mimeType = QStringLiteral("image/png");
        {
            QBuffer buf(&payload);
            buf.open(QIODevice::WriteOnly);
            target.save(&buf, "PNG");
        }
        if (payload.size() > 1200 * 1024) {
            payload.clear();
            QBuffer buf(&payload);
            buf.open(QIODevice::WriteOnly);
            target.save(&buf, "JPEG", 88);
            mimeType = QStringLiteral("image/jpeg");
        }
    }

    if (payload.isEmpty() || payload.size() > 4 * 1024 * 1024) {
        ChannelUi::showThemedNoticeBox(
            window(),
            QMessageBox::Warning,
            QCoreApplication::translate("MeetingUI", "Send Image"),
            QCoreApplication::translate("MeetingUI", "Image exceeds the 4 MB upload limit."),
            QStringLiteral("channelSendImageSizeError"));
        return;
    }

    const int imgW = target.width();
    const int imgH = target.height();
    auto callback = beginImageUpload(imgW, imgH);
    if (callback) {
        OpenMeeting::SessionManager::instance().httpClient().uploadMedia(
            payload, mimeType, imgW, imgH, std::move(callback));
    }
}

OpenMeeting::ResultCallback<OpenMeeting::UploadedMediaInfo>
ChannelChatComposerWidget::beginImageUpload(int imgW, int imgH) {
    if (_uploadingImage) return {};
    const QPointer<ChannelChatComposerWidget> self(this);
    const auto generation = ++_uploadGeneration;
    const auto auth = OpenMeeting::SessionManager::instance().authGeneration();
    const auto revision = _replyRevision;
    const auto replyId = _replyToMessageId;
    _uploadingImage = true;
    if (_imageBtn) _imageBtn->setEnabled(false);
    if (!self || generation != self->_uploadGeneration) return {};
    return [self, generation, auth, revision, replyId, imgW, imgH](
            bool ok, const OpenMeeting::UploadedMediaInfo &info, const OpenMeeting::HttpError &err) {
        if (!self || self->_uploadGeneration != generation || !self->_uploadingImage) return;
        self->_uploadingImage = false;
        if (self->_imageBtn) self->_imageBtn->setEnabled(true);
        if (!self || self->_uploadGeneration != generation ||
            OpenMeeting::SessionManager::instance().authGeneration() != auth) return;
        if (!ok || info.url.trimmed().isEmpty()) {
            ChannelUi::showThemedNoticeBox(
                self->window(),
                QMessageBox::Warning,
                QCoreApplication::translate("MeetingUI", "Send Image"),
                OpenMeeting::localizedServerErrorMessage(
                    err, QCoreApplication::translate("MeetingUI", "Failed to upload image.")),
                QStringLiteral("channelSendImageUploadError"));
            return;
        }
        emit self->imageSubmitted(
            info.url.trimmed(),
            info.width > 0 ? info.width : imgW,
            info.height > 0 ? info.height : imgH,
            replyId);
        if (self && self->_uploadGeneration == generation && self->_replyRevision == revision)
            self->clearReplyContext();
    };
}

void ChannelChatComposerWidget::updateEditorHeight() {
    if (!_inputEdit) return;
    const int rawBlocks = std::max(1, _inputEdit->document()->blockCount());
    _inputEdit->setVerticalScrollBarPolicy(
        rawBlocks > 4 ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    const int blocks = std::min(rawBlocks, 4);
    const int targetH = 12 + blocks * 20;
    if (_inputEdit->height() != targetH) {
        _inputEdit->setFixedHeight(targetH);
    }
}

void ChannelChatComposerWidget::submitCurrentText() {
    if (!_inputEdit) return;
    const QString text = _inputEdit->toPlainText().trimmed();
    if (text.isEmpty()) {
        return;
    }
    const QString replyId = _replyToMessageId;
    QStringList mentions;
    for (const auto &pm : _pendingMentions) {
        if (!pm.userId.isEmpty() && !pm.token.isEmpty() &&
            text.contains(pm.token) && !mentions.contains(pm.userId)) {
            mentions.push_back(pm.userId);
        }
    }
    _inputEdit->clear();
    _pendingMentions.clear();
    clearReplyContext();
    updateEditorHeight();
    emit messageSubmitted(text, replyId, mentions);
}

void ChannelChatComposerWidget::refreshTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = devicePixelRatioF();

    if (_replyBanner) {
        _replyBanner->setStyleSheet(QStringLiteral(
            "background: %1; border: 1px solid %2; border-bottom: none; "
            "border-top-left-radius: 10px; border-top-right-radius: 10px;")
            .arg(ChannelUi::qss(pal.cardAltBg), ChannelUi::qss(pal.borderSubtle)));
    }
    if (_replyLabel) {
        _replyLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent; border: none;").arg(pal.textSecondary.name()));
    }
    if (_cancelReplyBtn) {
        _cancelReplyBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::CloseCross, 12, pal.textMuted, dpr)));
    }
    if (_pillFrame) {
        _pillFrame->setStyleSheet(QStringLiteral(
            "QWidget#channelComposerPillFrame { background: %1; border: 1px solid %2; border-radius: 11px; }")
            .arg(ChannelUi::qss(pal.inputBg), ChannelUi::qss(pal.border)));
    }
    if (_inputEdit) {
        _inputEdit->setStyleSheet(QStringLiteral(
            "QPlainTextEdit { background: transparent; color: %1; border: none; padding: 4px 2px; }")
            .arg(pal.textPrimary.name()));
    }
    if (_emojiBtn) {
        _emojiBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::EmojiSmile, 16, pal.textSecondary, dpr)));
        _emojiBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: transparent; border: none; border-radius: 6px; outline: none; }"
            "QPushButton:hover { background: %1; }"
            "QPushButton:pressed { background: %2; }")
            .arg(ChannelUi::qss(pal.hoverBg), ChannelUi::qss(pal.selectedBg)));
    }
    if (_imageBtn) {
        _imageBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::PictureImage, 16, pal.textSecondary, dpr)));
        _imageBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: transparent; border: none; border-radius: 6px; outline: none; }"
            "QPushButton:hover { background: %1; }"
            "QPushButton:pressed { background: %2; }")
            .arg(ChannelUi::qss(pal.hoverBg), ChannelUi::qss(pal.selectedBg)));
    }
    if (_voiceInviteBtn) {
        _voiceInviteBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::Speaker, 15, pal.lime, dpr)));
        _voiceInviteBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: transparent; border: none; border-radius: 6px; outline: none; }"
            "QPushButton:hover { background: %1; }"
            "QPushButton:pressed { background: %2; }")
            .arg(ChannelUi::qss(pal.hoverBg), ChannelUi::qss(pal.selectedBg)));
    }
    if (_sendBtn) {
        _sendBtn->setFont(ChannelUi::pixelFont(12, QFont::Bold));
        _sendBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 7px; padding: 0 12px; outline: none; }"
            "QPushButton:hover { background: %3; }"
            "QPushButton:pressed { background: %4; }")
            .arg(pal.lime.name(), pal.limeInk.name(), pal.limeHover.name(), pal.lime.darker(112).name()));
    }
}

void ChannelChatComposerWidget::retranslateUi() {
    if (_emojiBtn) {
        _emojiBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Emoji & Animated Stickers"));
        _emojiBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Emoji & Animated Stickers"));
    }
    if (_imageBtn) {
        _imageBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Send Image (or paste / drop image)"));
        _imageBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Send Image"));
    }
    if (_inputEdit) {
        _inputEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Chat Message Input"));
    }
    if (_voiceInviteBtn) {
        _voiceInviteBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Send Current Voice Channel Invite Card"));
        _voiceInviteBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Send Voice Invite Card"));
    }
    if (_sendBtn) {
        _sendBtn->setText(QCoreApplication::translate("MeetingUI", "Send"));
        _sendBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Send Message"));
    }
    if (_cancelReplyBtn) {
        _cancelReplyBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Cancel Reply"));
        _cancelReplyBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Cancel Reply"));
    }
}

} // namespace MeetingUI
