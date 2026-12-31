// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/channel_ui_palette.h"

#include "src/ui/style/design_tokens.h"

#include <QtCore/QCoreApplication>
#include <QtCore/qscopeguard.h>
#include <QtGui/QFontMetrics>
#include <QtGui/QPainterPath>
#include <QtWidgets/QApplication>
#include <QtWidgets/QPushButton>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace MeetingUI::ChannelUi {

namespace {

int snapDiscretePixelSize(int px) noexcept {
    if (px <= 10) return 10;
    if (px == 11) return 11;
    if (px == 12) return 12;
    if (px == 13) return 13;
    if (px <= 15) return 14;
    if (px <= 18) return 16;
    return 20;
}

} // namespace

Palette resolvePalette() {
    const auto theme = AppTheme::effectiveTheme();
    Palette p;
    p.dark = (theme == AppTheme::Theme::Dark);

    const auto glass = Style::resolveGlassPalette(
        Style::activeBackgroundMeanLuma(),
        Style::activeBackgroundVariance());
    const bool glassActive =
        (AppTheme::visualMode() != AppTheme::VisualMode::Simple) &&
        !AppTheme::isHighContrastActive() &&
        AppTheme::animationsEnabled();

    p.textPrimary = AppTheme::color(AppTheme::ColorRole::Text);
    p.textSecondary = AppTheme::color(AppTheme::ColorRole::TextSecondary);
    p.textMuted = AppTheme::color(AppTheme::ColorRole::TextMuted);
    p.warning = AppTheme::color(AppTheme::ColorRole::Warning);
    p.success = AppTheme::color(AppTheme::ColorRole::Success);
    p.danger = AppTheme::color(AppTheme::ColorRole::Danger);
    p.dangerSoft = Style::withOpacity(p.danger, p.dark ? 0.22 : 0.13);

    // Unify primary interactive accent with AppTheme (matching SettingsDialog & AppDialog).
    p.lime = AppTheme::color(AppTheme::ColorRole::Accent);
    p.limeHover = AppTheme::color(AppTheme::ColorRole::AccentHover);
    p.limeInk = AppTheme::color(AppTheme::ColorRole::OnAccent);
    p.limeSoft = Style::withOpacity(p.lime, p.dark ? 0.22 : 0.14);
    p.accent = p.lime;
    p.accentSoft = p.limeSoft;

    const QColor baseWindow = AppTheme::color(AppTheme::ColorRole::Window);
    const QColor baseSurface = AppTheme::color(AppTheme::ColorRole::Surface);
    const QColor baseSurfaceAlt = AppTheme::color(AppTheme::ColorRole::SurfaceAlt);
    const QColor baseStage = AppTheme::color(AppTheme::ColorRole::Stage);
    const QColor baseTile = AppTheme::color(AppTheme::ColorRole::Tile);
    const QColor baseHover = AppTheme::color(AppTheme::ColorRole::Hover);
    const QColor basePressed = AppTheme::color(AppTheme::ColorRole::Pressed);
    const QColor baseBorder = AppTheme::color(AppTheme::ColorRole::Border);

    if (!glassActive) {
        p.railBg = p.dark ? QColor(0x14, 0x17, 0x1D) : baseStage;
        p.headerBg = p.railBg;
        p.sidebarBg = p.dark ? QColor(0x1C, 0x20, 0x27) : baseSurfaceAlt;
        p.consoleBg = p.dark ? QColor(0x18, 0x1B, 0x22) : baseStage;
        p.workspaceBg = p.dark ? baseWindow : baseSurface;
        p.stageBg = baseStage;
        p.cardBg = baseSurface;
        p.cardAltBg = p.dark ? baseSurfaceAlt : baseTile;
        p.inputBg = baseSurface;
        p.hoverBg = baseHover;
        p.selectedBg = basePressed;
        p.border = baseBorder;
        p.borderSubtle = p.dark
            ? QColor(255, 255, 255, 22)
            : Style::withOpacity(baseBorder, 0.72);
    } else {
        const double sbA = glass.sidebar.alphaF();
        const double cdA = glass.card.alphaF();

        p.railBg = Style::withOpacity(
            p.dark ? QColor(0x14, 0x17, 0x1D) : baseWindow,
            p.dark ? 0.24 : 0.16);
        p.headerBg = p.railBg;
        p.sidebarBg = Style::withOpacity(baseSurface, std::clamp(sbA * 0.78, 0.28, 0.62));
        p.consoleBg = Style::withOpacity(baseSurfaceAlt, std::clamp(sbA * 0.84, 0.32, 0.68));
        p.workspaceBg = Style::withOpacity(baseWindow, p.dark ? 0.18 : 0.12);
        p.stageBg = Style::withOpacity(baseWindow, p.dark ? 0.18 : 0.12);
        p.cardBg = glass.card;
        p.cardAltBg = glass.banner;
        p.inputBg = glass.inputField;
        p.hoverBg = Style::withOpacity(baseHover, std::clamp(cdA + 0.08, 0.35, 0.95));
        p.selectedBg = Style::withOpacity(basePressed, std::clamp(cdA + 0.14, 0.42, 0.96));
        p.border = glass.border;
        p.borderSubtle = glass.borderSubtle;
    }
    return p;
}

QFont pixelFont(int discretePixelSize, QFont::Weight weight) {
    QFont f = Style::fontFor(Style::TypographyRole::Body);
    f.setPixelSize(snapDiscretePixelSize(discretePixelSize));
    f.setWeight(weight);
    return f;
}

QColor parseHexColor(const QString &hex, const QColor &fallback) {
    const QString trimmed = hex.trimmed();
    if (trimmed.isEmpty()) {
        return fallback;
    }
    const QColor c(trimmed);
    return c.isValid() ? c : fallback;
}

const QPixmap &IconBank::pixmap(Glyph glyph, int logicalSize, const QColor &color, qreal dpr) {
    const int safeSize = std::clamp(logicalSize, 8, 48);
    const qreal safeDpr = std::clamp(dpr, 1.0, 4.0);
    const Key key{
        static_cast<int>(glyph),
        safeSize,
        color.rgba(),
        qRound(safeDpr * 100.0),
    };
    auto it = _cache.find(key);
    if (it != _cache.end()) {
        return it.value();
    }
    if (_cache.size() > 256) {
        _cache.clear();
    }
    return _cache.insert(key, renderGlyph(glyph, safeSize, color, safeDpr)).value();
}

QPixmap IconBank::renderGlyph(Glyph glyph, int logicalSize, const QColor &color, qreal dpr) {
    QPixmap pix(qRound(logicalSize * dpr), qRound(logicalSize * dpr));
    pix.setDevicePixelRatio(dpr);
    pix.fill(Qt::transparent);

    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal s = static_cast<qreal>(logicalSize);
    const qreal sw = std::max<qreal>(1.35, s * 0.105);
    QPen pen(color, sw, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    auto drawSlash = [&]() {
        p.drawLine(QPointF(s * 0.18, s * 0.18), QPointF(s * 0.82, s * 0.82));
    };

    switch (glyph) {
    case Glyph::ChatBubble: {
        QPainterPath path;
        path.addRoundedRect(QRectF(s * 0.14, s * 0.18, s * 0.72, s * 0.52), s * 0.16, s * 0.16);
        p.drawPath(path);
        p.drawLine(QPointF(s * 0.28, s * 0.70), QPointF(s * 0.20, s * 0.84));
        p.drawLine(QPointF(s * 0.20, s * 0.84), QPointF(s * 0.42, s * 0.70));
        break;
    }
    case Glyph::Hash: {
        p.drawLine(QPointF(s * 0.36, s * 0.18), QPointF(s * 0.28, s * 0.82));
        p.drawLine(QPointF(s * 0.68, s * 0.18), QPointF(s * 0.60, s * 0.82));
        p.drawLine(QPointF(s * 0.18, s * 0.38), QPointF(s * 0.82, s * 0.38));
        p.drawLine(QPointF(s * 0.16, s * 0.62), QPointF(s * 0.80, s * 0.62));
        break;
    }
    case Glyph::Speaker: {
        QPolygonF cone;
        cone << QPointF(s * 0.14, s * 0.37)
             << QPointF(s * 0.31, s * 0.37)
             << QPointF(s * 0.53, s * 0.20)
             << QPointF(s * 0.53, s * 0.80)
             << QPointF(s * 0.31, s * 0.63)
             << QPointF(s * 0.14, s * 0.63);
        p.drawPolygon(cone);
        p.drawLine(QPointF(s * 0.68, s * 0.33), QPointF(s * 0.80, s * 0.33));
        p.drawLine(QPointF(s * 0.68, s * 0.50), QPointF(s * 0.84, s * 0.50));
        p.drawLine(QPointF(s * 0.68, s * 0.67), QPointF(s * 0.80, s * 0.67));
        break;
    }
    case Glyph::MicOpen:
    case Glyph::MicMuted: {
        p.drawRoundedRect(QRectF(s * 0.36, s * 0.14, s * 0.28, s * 0.44), s * 0.14, s * 0.14);
        p.drawArc(QRectF(s * 0.23, s * 0.26, s * 0.54, s * 0.44), -180 * 16, 180 * 16);
        p.drawLine(QPointF(s * 0.50, s * 0.70), QPointF(s * 0.50, s * 0.86));
        p.drawLine(QPointF(s * 0.34, s * 0.86), QPointF(s * 0.66, s * 0.86));
        if (glyph == Glyph::MicMuted) {
            drawSlash();
        }
        break;
    }
    case Glyph::HeadsetOpen:
    case Glyph::Deafened: {
        p.drawArc(QRectF(s * 0.18, s * 0.18, s * 0.64, s * 0.60), 0, 180 * 16);
        p.drawRoundedRect(QRectF(s * 0.15, s * 0.48, s * 0.16, s * 0.28), s * 0.06, s * 0.06);
        p.drawRoundedRect(QRectF(s * 0.69, s * 0.48, s * 0.16, s * 0.28), s * 0.06, s * 0.06);
        if (glyph == Glyph::Deafened) {
            drawSlash();
        }
        break;
    }
    case Glyph::Bell:
    case Glyph::BellOff: {
        QPainterPath bell;
        bell.moveTo(s * 0.24, s * 0.68);
        bell.lineTo(s * 0.76, s * 0.68);
        bell.quadTo(s * 0.68, s * 0.56, s * 0.68, s * 0.42);
        bell.arcTo(QRectF(s * 0.32, s * 0.20, s * 0.36, s * 0.38), 0, 180);
        bell.quadTo(s * 0.32, s * 0.56, s * 0.24, s * 0.68);
        p.drawPath(bell);
        p.drawArc(QRectF(s * 0.42, s * 0.66, s * 0.16, s * 0.16), -180 * 16, 180 * 16);
        if (glyph == Glyph::BellOff) {
            drawSlash();
        }
        break;
    }
    case Glyph::StarFilled:
    case Glyph::StarOutline: {
        QPolygonF star;
        const QPointF c(s * 0.5, s * 0.52);
        const qreal rOuter = s * 0.36;
        const qreal rInner = s * 0.16;
        for (int i = 0; i < 10; ++i) {
            const qreal angle = -std::numbers::pi / 2.0 + i * (std::numbers::pi / 5.0);
            const qreal r = (i % 2 == 0) ? rOuter : rInner;
            star << QPointF(c.x() + std::cos(angle) * r, c.y() + std::sin(angle) * r);
        }
        if (glyph == Glyph::StarFilled) {
            p.setBrush(color);
        }
        p.drawPolygon(star);
        break;
    }
    case Glyph::Plus: {
        p.drawLine(QPointF(s * 0.50, s * 0.22), QPointF(s * 0.50, s * 0.78));
        p.drawLine(QPointF(s * 0.22, s * 0.50), QPointF(s * 0.78, s * 0.50));
        break;
    }
    case Glyph::Search: {
        p.drawEllipse(QRectF(s * 0.18, s * 0.18, s * 0.48, s * 0.48));
        p.drawLine(QPointF(s * 0.60, s * 0.60), QPointF(s * 0.82, s * 0.82));
        break;
    }
    case Glyph::Pin: {
        p.drawLine(QPointF(s * 0.32, s * 0.22), QPointF(s * 0.68, s * 0.22));
        p.drawLine(QPointF(s * 0.38, s * 0.22), QPointF(s * 0.34, s * 0.54));
        p.drawLine(QPointF(s * 0.62, s * 0.22), QPointF(s * 0.66, s * 0.54));
        p.drawLine(QPointF(s * 0.24, s * 0.54), QPointF(s * 0.76, s * 0.54));
        p.drawLine(QPointF(s * 0.50, s * 0.54), QPointF(s * 0.50, s * 0.84));
        break;
    }
    case Glyph::Users: {
        p.drawEllipse(QRectF(s * 0.22, s * 0.20, s * 0.28, s * 0.28));
        p.drawArc(QRectF(s * 0.12, s * 0.52, s * 0.48, s * 0.36), 0, 180 * 16);
        p.drawEllipse(QRectF(s * 0.56, s * 0.24, s * 0.22, s * 0.22));
        p.drawArc(QRectF(s * 0.50, s * 0.54, s * 0.38, s * 0.30), 0, 160 * 16);
        break;
    }
    case Glyph::MenuBars: {
        p.drawLine(QPointF(s * 0.20, s * 0.28), QPointF(s * 0.80, s * 0.28));
        p.drawLine(QPointF(s * 0.20, s * 0.50), QPointF(s * 0.80, s * 0.50));
        p.drawLine(QPointF(s * 0.20, s * 0.72), QPointF(s * 0.80, s * 0.72));
        break;
    }
    case Glyph::PowerOff: {
        p.drawLine(QPointF(s * 0.50, s * 0.16), QPointF(s * 0.50, s * 0.48));
        p.drawArc(QRectF(s * 0.20, s * 0.24, s * 0.60, s * 0.60), 130 * 16, 280 * 16);
        break;
    }
    case Glyph::ScreenShare: {
        p.drawRoundedRect(QRectF(s * 0.14, s * 0.18, s * 0.72, s * 0.50), s * 0.08, s * 0.08);
        p.drawLine(QPointF(s * 0.34, s * 0.82), QPointF(s * 0.66, s * 0.82));
        p.drawLine(QPointF(s * 0.50, s * 0.68), QPointF(s * 0.50, s * 0.82));
        p.drawLine(QPointF(s * 0.50, s * 0.54), QPointF(s * 0.50, s * 0.32));
        p.drawLine(QPointF(s * 0.39, s * 0.42), QPointF(s * 0.50, s * 0.31));
        p.drawLine(QPointF(s * 0.61, s * 0.42), QPointF(s * 0.50, s * 0.31));
        break;
    }
    case Glyph::CameraOn:
    case Glyph::CameraOff: {
        p.drawRoundedRect(QRectF(s * 0.14, s * 0.28, s * 0.48, s * 0.44), s * 0.08, s * 0.08);
        QPolygonF lens;
        lens << QPointF(s * 0.62, s * 0.42)
             << QPointF(s * 0.86, s * 0.30)
             << QPointF(s * 0.86, s * 0.70)
             << QPointF(s * 0.62, s * 0.58);
        p.drawPolygon(lens);
        if (glyph == Glyph::CameraOff) {
            drawSlash();
        }
        break;
    }
    case Glyph::RecordDot: {
        p.drawEllipse(QRectF(s * 0.18, s * 0.18, s * 0.64, s * 0.64));
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QRectF(s * 0.35, s * 0.35, s * 0.30, s * 0.30));
        break;
    }
    case Glyph::ShieldAi: {
        QPainterPath sh;
        sh.moveTo(s * 0.50, s * 0.16);
        sh.lineTo(s * 0.80, s * 0.28);
        sh.quadTo(s * 0.80, s * 0.66, s * 0.50, s * 0.86);
        sh.quadTo(s * 0.20, s * 0.66, s * 0.20, s * 0.28);
        sh.closeSubpath();
        p.drawPath(sh);
        break;
    }
    case Glyph::OverlayLayers: {
        QPolygonF top;
        top << QPointF(s * 0.50, s * 0.18) << QPointF(s * 0.84, s * 0.36)
            << QPointF(s * 0.50, s * 0.54) << QPointF(s * 0.16, s * 0.36);
        p.drawPolygon(top);
        p.drawLine(QPointF(s * 0.16, s * 0.54), QPointF(s * 0.50, s * 0.70));
        p.drawLine(QPointF(s * 0.50, s * 0.70), QPointF(s * 0.84, s * 0.54));
        p.drawLine(QPointF(s * 0.16, s * 0.68), QPointF(s * 0.50, s * 0.84));
        p.drawLine(QPointF(s * 0.50, s * 0.84), QPointF(s * 0.84, s * 0.68));
        break;
    }
    case Glyph::ActivityPulse: {
        QPainterPath wave;
        wave.moveTo(s * 0.12, s * 0.52);
        wave.lineTo(s * 0.30, s * 0.52);
        wave.lineTo(s * 0.42, s * 0.22);
        wave.lineTo(s * 0.58, s * 0.80);
        wave.lineTo(s * 0.70, s * 0.52);
        wave.lineTo(s * 0.88, s * 0.52);
        p.drawPath(wave);
        break;
    }
    case Glyph::EmojiSmile: {
        p.drawEllipse(QRectF(s * 0.16, s * 0.16, s * 0.68, s * 0.68));
        p.drawArc(QRectF(s * 0.32, s * 0.36, s * 0.36, s * 0.30), -150 * 16, 120 * 16);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(s * 0.38, s * 0.40), sw * 0.8, sw * 0.8);
        p.drawEllipse(QPointF(s * 0.62, s * 0.40), sw * 0.8, sw * 0.8);
        break;
    }
    case Glyph::ReplyArrow: {
        p.drawLine(QPointF(s * 0.42, s * 0.26), QPointF(s * 0.20, s * 0.46));
        p.drawLine(QPointF(s * 0.20, s * 0.46), QPointF(s * 0.42, s * 0.66));
        QPainterPath tail;
        tail.moveTo(s * 0.22, s * 0.46);
        tail.lineTo(s * 0.58, s * 0.46);
        tail.quadTo(s * 0.80, s * 0.46, s * 0.80, s * 0.74);
        p.drawPath(tail);
        break;
    }
    case Glyph::MoreDots: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        const qreal r = std::max<qreal>(1.2, s * 0.08);
        p.drawEllipse(QPointF(s * 0.26, s * 0.50), r, r);
        p.drawEllipse(QPointF(s * 0.50, s * 0.50), r, r);
        p.drawEllipse(QPointF(s * 0.74, s * 0.50), r, r);
        break;
    }
    case Glyph::ChevronDown: {
        p.drawLine(QPointF(s * 0.24, s * 0.38), QPointF(s * 0.50, s * 0.64));
        p.drawLine(QPointF(s * 0.50, s * 0.64), QPointF(s * 0.76, s * 0.38));
        break;
    }
    case Glyph::ChevronUp: {
        p.drawLine(QPointF(s * 0.24, s * 0.62), QPointF(s * 0.50, s * 0.36));
        p.drawLine(QPointF(s * 0.50, s * 0.36), QPointF(s * 0.76, s * 0.62));
        break;
    }
    case Glyph::ChevronRight: {
        p.drawLine(QPointF(s * 0.38, s * 0.24), QPointF(s * 0.64, s * 0.50));
        p.drawLine(QPointF(s * 0.64, s * 0.50), QPointF(s * 0.38, s * 0.76));
        break;
    }
    case Glyph::ChevronLeft: {
        p.drawLine(QPointF(s * 0.62, s * 0.24), QPointF(s * 0.36, s * 0.50));
        p.drawLine(QPointF(s * 0.36, s * 0.50), QPointF(s * 0.62, s * 0.76));
        break;
    }
    case Glyph::PhoneCall: {
        QPainterPath ph;
        ph.moveTo(s * 0.26, s * 0.22);
        ph.quadTo(s * 0.16, s * 0.42, s * 0.36, s * 0.64);
        ph.quadTo(s * 0.58, s * 0.84, s * 0.78, s * 0.74);
        ph.lineTo(s * 0.66, s * 0.58);
        ph.lineTo(s * 0.54, s * 0.64);
        ph.quadTo(s * 0.42, s * 0.56, s * 0.36, s * 0.46);
        ph.lineTo(s * 0.42, s * 0.34);
        ph.closeSubpath();
        p.drawPath(ph);
        break;
    }
    case Glyph::VideoCall: {
        p.drawRoundedRect(QRectF(s * 0.14, s * 0.28, s * 0.48, s * 0.44), s * 0.08, s * 0.08);
        QPolygonF lens;
        lens << QPointF(s * 0.62, s * 0.42) << QPointF(s * 0.86, s * 0.30)
             << QPointF(s * 0.86, s * 0.70) << QPointF(s * 0.62, s * 0.58);
        p.drawPolygon(lens);
        break;
    }
    case Glyph::UserPlus: {
        p.drawEllipse(QRectF(s * 0.20, s * 0.20, s * 0.28, s * 0.28));
        p.drawArc(QRectF(s * 0.10, s * 0.52, s * 0.48, s * 0.36), 0, 180 * 16);
        p.drawLine(QPointF(s * 0.74, s * 0.32), QPointF(s * 0.74, s * 0.58));
        p.drawLine(QPointF(s * 0.61, s * 0.45), QPointF(s * 0.87, s * 0.45));
        break;
    }
    case Glyph::SignalBars: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(s * 0.16, s * 0.58, s * 0.14, s * 0.24), 1.5, 1.5);
        p.drawRoundedRect(QRectF(s * 0.42, s * 0.38, s * 0.14, s * 0.44), 1.5, 1.5);
        p.drawRoundedRect(QRectF(s * 0.68, s * 0.18, s * 0.14, s * 0.64), 1.5, 1.5);
        break;
    }
    case Glyph::Sliders: {
        p.drawLine(QPointF(s * 0.18, s * 0.30), QPointF(s * 0.82, s * 0.30));
        p.drawLine(QPointF(s * 0.18, s * 0.70), QPointF(s * 0.82, s * 0.70));
        p.setBrush(color);
        p.drawEllipse(QPointF(s * 0.38, s * 0.30), s * 0.09, s * 0.09);
        p.drawEllipse(QPointF(s * 0.64, s * 0.70), s * 0.09, s * 0.09);
        break;
    }
    case Glyph::CloseCross: {
        p.drawLine(QPointF(s * 0.24, s * 0.24), QPointF(s * 0.76, s * 0.76));
        p.drawLine(QPointF(s * 0.76, s * 0.24), QPointF(s * 0.24, s * 0.76));
        break;
    }
    case Glyph::CopilotSparkle: {
        QPainterPath sp;
        sp.moveTo(s * 0.50, s * 0.14);
        sp.quadTo(s * 0.54, s * 0.46, s * 0.86, s * 0.50);
        sp.quadTo(s * 0.54, s * 0.54, s * 0.50, s * 0.86);
        sp.quadTo(s * 0.46, s * 0.54, s * 0.14, s * 0.50);
        sp.quadTo(s * 0.46, s * 0.46, s * 0.50, s * 0.14);
        p.drawPath(sp);
        break;
    }
    case Glyph::InboxTray: {
        p.drawRoundedRect(QRectF(s * 0.16, s * 0.20, s * 0.68, s * 0.60), s * 0.10, s * 0.10);
        QPainterPath lip;
        lip.moveTo(s * 0.16, s * 0.54);
        lip.lineTo(s * 0.36, s * 0.54);
        lip.arcTo(QRectF(s * 0.36, s * 0.44, s * 0.28, s * 0.22), 180, 180);
        lip.lineTo(s * 0.84, s * 0.54);
        p.drawPath(lip);
        break;
    }
    case Glyph::SettingsGear: {
        p.drawEllipse(QRectF(s * 0.34, s * 0.34, s * 0.32, s * 0.32));
        p.drawEllipse(QRectF(s * 0.18, s * 0.18, s * 0.64, s * 0.64));
        break;
    }
    case Glyph::EditPen: {
        p.drawLine(QPointF(s * 0.20, s * 0.80), QPointF(s * 0.36, s * 0.76));
        p.drawLine(QPointF(s * 0.20, s * 0.80), QPointF(s * 0.24, s * 0.64));
        p.drawLine(QPointF(s * 0.24, s * 0.64), QPointF(s * 0.66, s * 0.22));
        p.drawLine(QPointF(s * 0.36, s * 0.76), QPointF(s * 0.78, s * 0.34));
        p.drawLine(QPointF(s * 0.66, s * 0.22), QPointF(s * 0.78, s * 0.34));
        p.drawLine(QPointF(s * 0.22, s * 0.86), QPointF(s * 0.82, s * 0.86));
        break;
    }
    case Glyph::EyeOff: {
        QPainterPath eye;
        eye.moveTo(s * 0.14, s * 0.50);
        eye.quadTo(s * 0.50, s * 0.18, s * 0.86, s * 0.50);
        eye.quadTo(s * 0.50, s * 0.82, s * 0.14, s * 0.50);
        p.drawPath(eye);
        p.drawEllipse(QRectF(s * 0.39, s * 0.39, s * 0.22, s * 0.22));
        drawSlash();
        break;
    }
    case Glyph::FolderGroup: {
        p.drawLine(QPointF(s * 0.18, s * 0.28), QPointF(s * 0.74, s * 0.28));
        p.drawLine(QPointF(s * 0.18, s * 0.50), QPointF(s * 0.60, s * 0.50));
        p.drawLine(QPointF(s * 0.18, s * 0.72), QPointF(s * 0.50, s * 0.72));
        p.drawLine(QPointF(s * 0.74, s * 0.56), QPointF(s * 0.74, s * 0.82));
        p.drawLine(QPointF(s * 0.61, s * 0.69), QPointF(s * 0.87, s * 0.69));
        break;
    }
    case Glyph::LeaveDoor: {
        p.drawArc(QRectF(s * 0.16, s * 0.16, s * 0.68, s * 0.68), 45 * 16, 270 * 16);
        p.drawLine(QPointF(s * 0.44, s * 0.50), QPointF(s * 0.82, s * 0.50));
        p.drawLine(QPointF(s * 0.68, s * 0.36), QPointF(s * 0.82, s * 0.50));
        p.drawLine(QPointF(s * 0.68, s * 0.64), QPointF(s * 0.82, s * 0.50));
        break;
    }
    case Glyph::Lock: {
        p.drawArc(QRectF(s * 0.31, s * 0.15, s * 0.38, s * 0.36), 0, 180 * 16);
        p.drawLine(QPointF(s * 0.31, s * 0.33), QPointF(s * 0.31, s * 0.45));
        p.drawLine(QPointF(s * 0.69, s * 0.33), QPointF(s * 0.69, s * 0.45));
        p.drawRoundedRect(QRectF(s * 0.21, s * 0.44, s * 0.58, s * 0.42), s * 0.10, s * 0.10);
        p.setBrush(color);
        p.drawEllipse(QPointF(s * 0.50, s * 0.64), s * 0.06, s * 0.06);
        break;
    }
    case Glyph::CheckMark: {
        p.drawLine(QPointF(s * 0.20, s * 0.52), QPointF(s * 0.42, s * 0.74));
        p.drawLine(QPointF(s * 0.42, s * 0.74), QPointF(s * 0.82, s * 0.28));
        break;
    }
    case Glyph::SlashLine: {
        p.drawLine(QPointF(s * 0.66, s * 0.20), QPointF(s * 0.34, s * 0.80));
        break;
    }
    case Glyph::Crown: {
        QPainterPath crown;
        crown.moveTo(s * 0.14, s * 0.74);
        crown.lineTo(s * 0.14, s * 0.34);
        crown.lineTo(s * 0.34, s * 0.52);
        crown.lineTo(s * 0.50, s * 0.24);
        crown.lineTo(s * 0.66, s * 0.52);
        crown.lineTo(s * 0.86, s * 0.34);
        crown.lineTo(s * 0.86, s * 0.74);
        crown.closeSubpath();
        p.setBrush(color);
        p.drawPath(crown);
        break;
    }
    case Glyph::PictureImage: {
        p.drawRoundedRect(QRectF(s * 0.14, s * 0.18, s * 0.72, s * 0.64), s * 0.10, s * 0.10);
        p.setBrush(color);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(s * 0.35, s * 0.38), s * 0.08, s * 0.08);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        QPainterPath mt;
        mt.moveTo(s * 0.18, s * 0.76);
        mt.lineTo(s * 0.44, s * 0.50);
        mt.lineTo(s * 0.58, s * 0.64);
        mt.lineTo(s * 0.70, s * 0.52);
        mt.lineTo(s * 0.84, s * 0.76);
        p.drawPath(mt);
        break;
    }
    case Glyph::QrCode: {
        const qreal box = s * 0.30;
        const qreal rad = std::max<qreal>(0.8, s * 0.04);
        const qreal dot = std::max<qreal>(1.6, s * 0.10);
        // Three corner finder squares
        const std::array<QPointF, 3> corners = {
            QPointF(s * 0.14, s * 0.14),
            QPointF(s * 0.56, s * 0.14),
            QPointF(s * 0.14, s * 0.56),
        };
        for (const QPointF &pt : corners) {
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(pt.x(), pt.y(), box, box), rad, rad);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRect(QRectF(pt.x() + (box - dot) * 0.5, pt.y() + (box - dot) * 0.5, dot, dot));
        }
        // Bottom-right data modules
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        const qreal cell = std::max<qreal>(1.8, s * 0.11);
        p.drawRect(QRectF(s * 0.56, s * 0.56, cell, cell));
        p.drawRect(QRectF(s * 0.75, s * 0.56, cell, cell));
        p.drawRect(QRectF(s * 0.65, s * 0.67, cell, cell));
        p.drawRect(QRectF(s * 0.56, s * 0.76, cell, cell));
        p.drawRect(QRectF(s * 0.75, s * 0.76, cell, cell));
        break;
    }
    }
    return pix;
}

void ChannelPopupFrame::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const auto pal = resolvePalette();
    const qreal m = static_cast<qreal>(kShadowMargin);
    const QRectF body = QRectF(rect()).adjusted(m + 0.5, m + 0.5, -(m + 0.5), -(m + 0.5));
    if (body.width() <= 2.0 || body.height() <= 2.0) {
        return;
    }

    // Soft rounded shadow inside the transparent outer margin (0% opaque outside corners).
    const int baseAlpha = pal.dark ? 30 : 18;
    for (int i = 3; i >= 1; --i) {
        const qreal expand = static_cast<qreal>(i);
        QColor sc(0, 0, 0, baseAlpha / i);
        p.setPen(Qt::NoPen);
        p.setBrush(sc);
        p.drawRoundedRect(
            body.adjusted(-expand * 0.6, -expand * 0.35 + 1.0, expand * 0.6, expand * 0.85 + 1.0),
            _cornerRadius + expand * 0.5,
            _cornerRadius + expand * 0.5);
    }

    QColor fill = pal.cardBg;
    const int minAlpha = pal.dark ? 246 : 252;
    if (fill.alpha() < minAlpha) {
        fill.setAlpha(minAlpha);
    }
    p.setPen(QPen(pal.border, 1.0));
    p.setBrush(fill);
    p.drawRoundedRect(body, _cornerRadius, _cornerRadius);
}

int paintDualAudioStatusIcons(
        QPainter &painter,
        IconBank &icons,
        int rightEdgeX,
        int centerY,
        int iconSize,
        bool muted,
        bool deafened,
        const QColor &dangerColor,
        qreal dpr) {
    int x = rightEdgeX;
    int consumed = 0;
    const int gap = 3;

    // Draw right-to-left so left-to-right visual order is always [MicMuted] [Deafened]
    if (deafened) {
        x -= iconSize;
        const QPixmap &deafPix = icons.pixmap(Glyph::Deafened, iconSize, dangerColor, dpr);
        painter.drawPixmap(x, centerY - iconSize / 2, deafPix);
        consumed += iconSize;
    }
    if (muted) {
        if (consumed > 0) {
            x -= gap;
            consumed += gap;
        }
        x -= iconSize;
        const QPixmap &micPix = icons.pixmap(Glyph::MicMuted, iconSize, dangerColor, dpr);
        painter.drawPixmap(x, centerY - iconSize / 2, micPix);
        consumed += iconSize;
    }
    return consumed;
}

int paintPillBadge(
        QPainter &painter,
        int rightEdgeX,
        int centerY,
        const QString &text,
        const QColor &bg,
        const QColor &fg,
        int heightPx,
        int fontPx) {
    if (text.isEmpty()) {
        return 0;
    }
    painter.save();
    const QFont f = pixelFont(fontPx, QFont::Bold);
    painter.setFont(f);
    const QFontMetrics fm(f);
    const int textW = fm.horizontalAdvance(text);
    const int pillW = std::max(heightPx, textW + 10);
    const QRectF pillRect(rightEdgeX - pillW, centerY - heightPx / 2.0, pillW, heightPx);

    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(bg);
    painter.drawRoundedRect(pillRect, heightPx / 2.0, heightPx / 2.0);

    painter.setPen(fg);
    painter.drawText(pillRect, Qt::AlignCenter, text);
    painter.restore();
    return pillW;
}

namespace {

std::vector<QPointer<QDialog>> &trackedModalStack() {
    static std::vector<QPointer<QDialog>> s_stack;
    return s_stack;
}

void pruneNullTrackedModals(std::vector<QPointer<QDialog>> &stack) {
    stack.erase(
        std::remove_if(
            stack.begin(),
            stack.end(),
            [](const QPointer<QDialog> &ptr) { return ptr.isNull(); }),
        stack.end());
    if (stack.empty() && stack.capacity() > 0) {
        std::vector<QPointer<QDialog>>{}.swap(stack);
    }
}

} // namespace

void registerTrackedModal(QDialog *dialog) {
    if (!dialog) {
        return;
    }
    auto &stack = trackedModalStack();
    pruneNullTrackedModals(stack);
    for (const auto &entry : stack) {
        if (entry.data() == dialog) {
            return;
        }
    }
    stack.emplace_back(dialog);
    QObject::connect(dialog, &QDialog::finished, dialog, [dialog](int) {
        unregisterTrackedModal(dialog);
    });
}

void unregisterTrackedModal(QDialog *dialog) noexcept {
    auto &stack = trackedModalStack();
    stack.erase(
        std::remove_if(
            stack.begin(),
            stack.end(),
            [dialog](const QPointer<QDialog> &ptr) {
                return ptr.isNull() || ptr.data() == dialog;
            }),
        stack.end());
    if (stack.empty() && stack.capacity() > 0) {
        std::vector<QPointer<QDialog>>{}.swap(stack);
    }
}

void dismissAllTrackedModals() {
    auto &stack = trackedModalStack();
    pruneNullTrackedModals(stack);
    if (stack.empty()) {
        return;
    }
    const std::vector<QPointer<QDialog>> snapshot = stack;
    for (auto it = snapshot.rbegin(); it != snapshot.rend(); ++it) {
        if (QDialog *dlg = it->data()) {
            dlg->reject();
        }
    }
    pruneNullTrackedModals(stack);
}

void showThemedNoticeBox(
        QWidget *parent,
        QMessageBox::Icon icon,
        const QString &title,
        const QString &body,
        const QString &objectName,
        QPointer<QDialog> *activeDialogSlot) {
    QWidget *modalParent = parent ? parent->window() : nullptr;
    const QPointer<QWidget> prevFocus = modalParent
        ? modalParent->focusWidget()
        : QApplication::focusWidget();

    auto *box = new QMessageBox(icon, title, body, QMessageBox::NoButton, modalParent);
    if (!objectName.isEmpty()) {
        box->setObjectName(objectName);
    }
    box->setWindowModality(modalParent ? Qt::WindowModal : Qt::ApplicationModal);
    box->setTextFormat(Qt::PlainText);
    box->setAccessibleName(body);
    box->setAccessibleDescription(body);
    const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
        ? AppTheme::Tone::Dark
        : AppTheme::Tone::Light;
    AppTheme::setTone(*box, tone);

    auto *okBtn = box->addButton(QCoreApplication::translate("MeetingUI", "OK"), QMessageBox::AcceptRole);
    box->setDefaultButton(okBtn);
    box->setEscapeButton(okBtn);

    registerTrackedModal(box);
    const QPointer<QMessageBox> boxGuard(box);
    const QPointer<QDialog> boxDlgPtr(box);
    const QPointer<QDialog> prevSlot = activeDialogSlot ? *activeDialogSlot : QPointer<QDialog>();
    if (activeDialogSlot) {
        *activeDialogSlot = boxDlgPtr;
    }
    const auto cleanupGuard = qScopeGuard([activeDialogSlot, boxGuard, boxDlgPtr, prevSlot] {
        if (activeDialogSlot && *activeDialogSlot == boxDlgPtr) {
            *activeDialogSlot = prevSlot;
        }
        if (QMessageBox *raw = boxGuard.data()) {
            unregisterTrackedModal(raw);
            raw->hide();
            MeetingUI::Platform::DisconnectUiaForWidgetTree(raw);
            raw->deleteLater();
            MeetingUI::Platform::ScheduleUiaIdleCleanup();
        }
    });

    box->exec();

    if (prevFocus && prevFocus->isVisible() && prevFocus->isEnabled()) {
        prevFocus->setFocus(Qt::OtherFocusReason);
    }
}

bool showThemedConfirmBox(
        QWidget *parent,
        QMessageBox::Icon icon,
        const QString &title,
        const QString &body,
        const QString &confirmText,
        const QString &cancelText,
        QMessageBox::ButtonRole confirmRole,
        const QString &objectName,
        QPointer<QDialog> *activeDialogSlot) {
    QWidget *modalParent = parent ? parent->window() : nullptr;
    const QPointer<QWidget> prevFocus = modalParent
        ? modalParent->focusWidget()
        : QApplication::focusWidget();

    auto *box = new QMessageBox(icon, title, body, QMessageBox::NoButton, modalParent);
    if (!objectName.isEmpty()) {
        box->setObjectName(objectName);
    }
    box->setWindowModality(modalParent ? Qt::WindowModal : Qt::ApplicationModal);
    box->setTextFormat(Qt::PlainText);
    box->setAccessibleName(body);
    box->setAccessibleDescription(body);
    const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
        ? AppTheme::Tone::Dark
        : AppTheme::Tone::Light;
    AppTheme::setTone(*box, tone);

    auto *cancelBtn = box->addButton(cancelText, QMessageBox::RejectRole);
    auto *confirmBtn = box->addButton(confirmText, confirmRole);
    box->setDefaultButton(cancelBtn);
    box->setEscapeButton(cancelBtn);

    registerTrackedModal(box);
    const QPointer<QMessageBox> boxGuard(box);
    const QPointer<QDialog> boxDlgPtr(box);
    const QPointer<QDialog> prevSlot = activeDialogSlot ? *activeDialogSlot : QPointer<QDialog>();
    if (activeDialogSlot) {
        *activeDialogSlot = boxDlgPtr;
    }
    const auto cleanupGuard = qScopeGuard([activeDialogSlot, boxGuard, boxDlgPtr, prevSlot] {
        if (activeDialogSlot && *activeDialogSlot == boxDlgPtr) {
            *activeDialogSlot = prevSlot;
        }
        if (QMessageBox *raw = boxGuard.data()) {
            unregisterTrackedModal(raw);
            raw->hide();
            MeetingUI::Platform::DisconnectUiaForWidgetTree(raw);
            raw->deleteLater();
            MeetingUI::Platform::ScheduleUiaIdleCleanup();
        }
    });

    box->exec();
    const bool accepted = boxGuard && (boxGuard->clickedButton() == confirmBtn);

    if (!accepted && prevFocus && prevFocus->isVisible() && prevFocus->isEnabled()) {
        prevFocus->setFocus(Qt::OtherFocusReason);
    }
    return accepted;
}

} // namespace MeetingUI::ChannelUi
