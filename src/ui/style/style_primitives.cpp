// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/style/style_primitives.h"

#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"

#include <QtGui/QPainterPath>
#include <QtGui/QPen>
#include <algorithm>
#include <array>

namespace MeetingUI::Style::Primitives {
namespace {

QRectF crispRect(const QRectF &rect, qreal penWidth = 1.0) {
  const qreal inset = penWidth * 0.5;
  if (rect.width() <= penWidth || rect.height() <= penWidth) {
    return rect;
  }
  return rect.adjusted(inset, inset, -inset, -inset);
}

QColor lerpColor(const QColor &a, const QColor &b, qreal t) {
  const qreal k = std::clamp(t, 0.0, 1.0);
  const qreal inv = 1.0 - k;
  return QColor::fromRgbF(
      a.redF() * inv + b.redF() * k,
      a.greenF() * inv + b.greenF() * k,
      a.blueF() * inv + b.blueF() * k,
      a.alphaF() * inv + b.alphaF() * k);
}

QColor withAlpha(QColor c, qreal alpha) {
  c.setAlphaF(std::clamp(alpha, 0.0, 1.0));
  return c;
}

QRectF centeredSquare(const QRectF &rect) {
  const qreal side = std::min(rect.width(), rect.height());
  return QRectF(rect.center().x() - side * 0.5,
                rect.center().y() - side * 0.5, side, side);
}

} // namespace

void drawGlassSurface(QPainter &p, const QRectF &rect, qreal radius,
                      const QColor &fill, const QColor &border,
                      const QColor &innerHighlight) {
  if (rect.isEmpty()) {
    return;
  }
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);

  const bool hasBorder = border.isValid() && border.alpha() > 0;
  const QRectF body = hasBorder ? crispRect(rect, 1.0) : rect;
  const qreal maxRadius = std::min(body.width(), body.height()) * 0.5;
  const qreal r = std::clamp(radius, 0.0, maxRadius);

  if (fill.isValid() && fill.alpha() > 0) {
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawRoundedRect(body, r, r);
  }

  if (innerHighlight.isValid() && innerHighlight.alpha() > 0 &&
      body.width() > 4.0 && body.height() > 4.0) {
    const QRectF inner = body.adjusted(1.0, 1.0, -1.0, -1.0);
    const qreal ir = std::max<qreal>(0.0, r - 1.0);
    p.setPen(QPen(innerHighlight, 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(inner, ir, ir);
  }

  if (hasBorder) {
    p.setPen(QPen(border, 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(body, r, r);
  }

  p.restore();
}

void drawFocusRing(QPainter &p, const QRectF &rect, qreal radius,
                   const QColor &accent, qreal opacity) {
  const qreal alpha = std::clamp(opacity, 0.0, 1.0);
  if (rect.isEmpty() || !accent.isValid() || alpha <= 0.001) {
    return;
  }
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);

  const QRectF ringRect = crispRect(rect, 2.0);
  const qreal maxRadius = std::min(ringRect.width(), ringRect.height()) * 0.5;
  const qreal r = std::clamp(radius, 0.0, maxRadius);

  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(withAlpha(accent, accent.alphaF() * alpha * 0.25), 3.0));
  p.drawRoundedRect(ringRect, r, r);

  p.setPen(QPen(withAlpha(accent, accent.alphaF() * alpha), 1.6));
  p.drawRoundedRect(ringRect, r, r);

  p.restore();
}

void drawPillSelection(QPainter &p, const QRectF &rect, qreal radius,
                       const QColor &fill, const QColor &border) {
  if (rect.isEmpty()) {
    return;
  }
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);

  const bool hasBorder = border.isValid() && border.alpha() > 0;
  const QRectF body = hasBorder ? crispRect(rect, 1.0) : rect;
  const qreal r =
      std::clamp(radius, 0.0, std::min(body.width(), body.height()) * 0.5);

  if (fill.isValid() && fill.alpha() > 0) {
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawRoundedRect(body, r, r);
  }
  if (hasBorder) {
    p.setPen(QPen(border, 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(body, r, r);
  }

  p.restore();
}

void drawCheckIndicator(QPainter &p, const QRectF &rect, bool checked,
                        bool partial, bool hovered, bool disabled,
                        qreal animT) {
  if (rect.isEmpty()) {
    return;
  }
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);

  const qreal t = std::clamp(animT, 0.0, 1.0);
  const QRectF square = centeredSquare(rect);
  const QRectF box = crispRect(square, 1.0);
  const qreal radius = std::min<qreal>(4.5, box.width() * 0.28);

  const QColor surface = AppTheme::color(AppTheme::ColorRole::Surface);
  const QColor surfaceAlt = AppTheme::color(AppTheme::ColorRole::SurfaceAlt);
  const QColor hoverBg = AppTheme::color(AppTheme::ColorRole::Hover);
  const QColor borderBase = AppTheme::color(AppTheme::ColorRole::Border);
  const QColor accent = AppTheme::color(
      hovered ? AppTheme::ColorRole::AccentHover : AppTheme::ColorRole::Accent);
  const QColor muted = AppTheme::color(AppTheme::ColorRole::TextMuted);
  const QColor onAccent = AppTheme::color(AppTheme::ColorRole::OnAccent);

  const QColor uncheckedFill = disabled ? surfaceAlt : (hovered ? hoverBg : surface);
  const QColor idleBorder =
      Style::contrastRatio(borderBase, uncheckedFill) < 3.0
          ? lerpColor(borderBase, muted, 0.72)
          : borderBase;
  const QColor uncheckedBorder =
      disabled ? borderBase : (hovered ? accent : idleBorder);
  const QColor checkedFill = disabled ? muted : accent;

  const QColor fill = lerpColor(uncheckedFill, checkedFill, t);
  const QColor border = lerpColor(uncheckedBorder, checkedFill, t);

  p.setBrush(fill);
  p.setPen(QPen(border, 1.0));
  p.drawRoundedRect(box, radius, radius);

  const qreal markAlpha = (checked || partial) ? std::max(t, 0.0) : t;
  if (markAlpha > 0.02) {
    QColor fg = onAccent;
    fg.setAlphaF(onAccent.alphaF() * markAlpha);
    const qreal strokeW = std::max<qreal>(1.6, box.width() * 0.125);
    p.setPen(QPen(fg, strokeW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);

    if (partial) {
      const qreal y = box.center().y();
      p.drawLine(QPointF(box.left() + box.width() * 0.24, y),
                 QPointF(box.left() + box.width() * 0.76, y));
    } else {
      const QPointF p1(box.left() + box.width() * 0.24,
                       box.top() + box.height() * 0.52);
      const QPointF p2(box.left() + box.width() * 0.43,
                       box.top() + box.height() * 0.71);
      const QPointF p3(box.left() + box.width() * 0.76,
                       box.top() + box.height() * 0.30);
      QPainterPath check;
      check.moveTo(p1);
      check.lineTo(p2);
      check.lineTo(p3);
      p.drawPath(check);
    }
  }

  p.restore();
}

void drawRadioIndicator(QPainter &p, const QRectF &rect, bool checked,
                        bool hovered, bool disabled, qreal animT) {
  if (rect.isEmpty()) {
    return;
  }
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);

  const qreal t = std::clamp(animT, 0.0, 1.0);
  const QRectF circle = crispRect(centeredSquare(rect), 1.0);

  const QColor surface = AppTheme::color(AppTheme::ColorRole::Surface);
  const QColor surfaceAlt = AppTheme::color(AppTheme::ColorRole::SurfaceAlt);
  const QColor hoverBg = AppTheme::color(AppTheme::ColorRole::Hover);
  const QColor borderBase = AppTheme::color(AppTheme::ColorRole::Border);
  const QColor accent = AppTheme::color(
      hovered ? AppTheme::ColorRole::AccentHover : AppTheme::ColorRole::Accent);
  const QColor muted = AppTheme::color(AppTheme::ColorRole::TextMuted);
  const QColor onAccent = AppTheme::color(AppTheme::ColorRole::OnAccent);

  const QColor uncheckedFill = disabled ? surfaceAlt : (hovered ? hoverBg : surface);
  const QColor idleBorder =
      Style::contrastRatio(borderBase, uncheckedFill) < 3.0
          ? lerpColor(borderBase, muted, 0.72)
          : borderBase;
  const QColor uncheckedBorder =
      disabled ? borderBase : (hovered ? accent : idleBorder);
  const QColor checkedFill = disabled ? muted : accent;

  p.setBrush(lerpColor(uncheckedFill, checkedFill, t));
  p.setPen(QPen(lerpColor(uncheckedBorder, checkedFill, t), 1.0));
  p.drawEllipse(circle);

  const qreal dotScale = (checked || t > 0.02) ? t : 0.0;
  if (dotScale > 0.04) {
    const qreal dotRadius = circle.width() * 0.22 * dotScale;
    p.setPen(Qt::NoPen);
    p.setBrush(withAlpha(onAccent, onAccent.alphaF() * dotScale));
    p.drawEllipse(circle.center(), dotRadius, dotRadius);
  }

  p.restore();
}

void drawSwitch(QPainter &p, const QRectF &rect, bool checked, bool hovered,
                bool pressed, bool disabled, qreal animT) {
  Q_UNUSED(checked);
  if (rect.isEmpty()) {
    return;
  }
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);

  const qreal t = std::clamp(animT, 0.0, 1.0);
  const qreal aspect = 39.0 / 22.0;
  qreal trackW = std::min(rect.width(), rect.height() * aspect);
  qreal trackH = trackW / aspect;
  if (trackH > rect.height()) {
    trackH = rect.height();
    trackW = trackH * aspect;
  }
  const QRectF trackBounds(rect.center().x() - trackW * 0.5,
                           rect.center().y() - trackH * 0.5, trackW, trackH);
  const QRectF track = crispRect(trackBounds, 1.0);
  const qreal trackRadius = track.height() * 0.5;

  const bool isDark = AppTheme::effectiveTheme() == AppTheme::Theme::Dark;
  const QColor surfaceAlt = AppTheme::color(AppTheme::ColorRole::SurfaceAlt);
  const QColor hoverBg = AppTheme::color(AppTheme::ColorRole::Hover);
  const QColor pressedBg = AppTheme::color(AppTheme::ColorRole::Pressed);
  const QColor borderBase = AppTheme::color(AppTheme::ColorRole::Border);
  const QColor accent = AppTheme::color(
      pressed ? AppTheme::ColorRole::AccentPressed
              : (hovered ? AppTheme::ColorRole::AccentHover
                         : AppTheme::ColorRole::Accent));
  const QColor muted = AppTheme::color(AppTheme::ColorRole::TextMuted);
  const QColor onAccent = AppTheme::color(AppTheme::ColorRole::OnAccent);
  const QColor textCol = AppTheme::color(AppTheme::ColorRole::Text);

  if (hovered && !disabled) {
    const QRectF ringRect = trackBounds.adjusted(-1.5, -1.5, 1.5, 1.5);
    p.setPen(QPen(withAlpha(accent, 0.24), 2.0));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(ringRect, trackRadius + 1.5, trackRadius + 1.5);
  }

  const QColor offFill = disabled
      ? surfaceAlt
      : (pressed ? pressedBg : (hovered ? hoverBg : surfaceAlt));
  const QColor onFill = disabled ? muted : accent;
  const QColor trackFill = lerpColor(offFill, onFill, t);
  const QColor offBorder = disabled ? borderBase : (hovered ? accent : borderBase);
  const QColor trackBorder = lerpColor(offBorder, onFill, t);

  p.setBrush(trackFill);
  p.setPen(QPen(trackBorder, 1.0));
  p.drawRoundedRect(track, trackRadius, trackRadius);

  const qreal pad = std::max<qreal>(2.0, track.height() * 0.14);
  const qreal knobDia = std::max<qreal>(6.0, track.height() - 2.0 * pad);
  const qreal knobW = (pressed && !disabled)
      ? std::min(knobDia * 1.15, track.width() - 2.0 * pad)
      : knobDia;
  const qreal xMin = track.left() + pad;
  const qreal xMax = std::max(xMin, track.right() - pad - knobW);
  const qreal knobX = xMin + (xMax - xMin) * t;
  const QRectF knobRect(knobX, track.top() + pad, knobW, knobDia);
  const qreal knobRadius = knobDia * 0.5;

  const QRectF shadowRect = knobRect.translated(0.0, 1.0).adjusted(-0.4, -0.3, 0.4, 0.6);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 0, 0, disabled ? 16 : 38));
  p.drawRoundedRect(shadowRect, knobRadius, knobRadius);

  const QColor offKnob = isDark ? textCol : QColor(255, 255, 255);
  const QColor onKnob = disabled ? AppTheme::color(AppTheme::ColorRole::Surface) : onAccent;
  const QColor knobFill = lerpColor(offKnob, onKnob, t);

  p.setBrush(knobFill);
  p.setPen(QPen(QColor(0, 0, 0, isDark ? 36 : 24), 0.75));
  p.drawRoundedRect(knobRect, knobRadius, knobRadius);

  p.restore();
}

void drawChevron(QPainter &p, const QRectF &rect, bool pointingUp,
                 const QColor &color) {
  if (rect.isEmpty() || !color.isValid()) {
    return;
  }
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);

  const qreal cx = rect.center().x();
  const qreal cy = rect.center().y();
  const qreal halfW = std::min(rect.width(), rect.height()) * 0.28;
  const qreal halfH = halfW * 0.55;

  p.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  p.setBrush(Qt::NoBrush);

  const std::array<QPointF, 3> pts = pointingUp
      ? std::array<QPointF, 3>{
            QPointF(cx - halfW, cy + halfH),
            QPointF(cx, cy - halfH),
            QPointF(cx + halfW, cy + halfH),
        }
      : std::array<QPointF, 3>{
            QPointF(cx - halfW, cy - halfH),
            QPointF(cx, cy + halfH),
            QPointF(cx + halfW, cy - halfH),
        };
  p.drawPolyline(pts.data(), static_cast<int>(pts.size()));

  p.restore();
}

void drawSlider(QPainter &p, const QRectF &groove, const QRectF &handle,
                qreal ratio, bool horizontal, bool hovered, bool pressed,
                bool disabled, qreal hoverT) {
  if (groove.isEmpty()) {
    return;
  }
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);

  const qreal r = std::clamp(ratio, 0.0, 1.0);
  const qreal ht = std::clamp(hoverT, 0.0, 1.0);

  const QColor accent = AppTheme::color(
      pressed ? AppTheme::ColorRole::AccentPressed
              : (hovered ? AppTheme::ColorRole::AccentHover
                         : AppTheme::ColorRole::Accent));
  const QColor surface = AppTheme::color(AppTheme::ColorRole::Surface);
  const QColor textCol = AppTheme::color(AppTheme::ColorRole::Text);
  const QColor muted = AppTheme::color(AppTheme::ColorRole::TextMuted);
  const QColor trackInactive = disabled
      ? AppTheme::color(AppTheme::ColorRole::SurfaceAlt)
      : withAlpha(textCol, 0.18);
  const QColor trackActive = disabled ? muted : accent;

  QRectF track;
  QRectF active;
  if (horizontal) {
    const qreal trackH = std::clamp(groove.height(), 3.0, 5.0);
    track = QRectF(groove.left(), groove.center().y() - trackH * 0.5,
                   groove.width(), trackH);
    const qreal activeEnd = handle.isEmpty()
        ? (track.left() + track.width() * r)
        : std::clamp(handle.center().x(), track.left(), track.right());
    active = QRectF(track.left(), track.top(),
                    std::max<qreal>(0.0, activeEnd - track.left()), trackH);
  } else {
    const qreal trackW = std::clamp(groove.width(), 3.0, 5.0);
    track = QRectF(groove.center().x() - trackW * 0.5, groove.top(),
                   trackW, groove.height());
    const qreal activeTop = handle.isEmpty()
        ? (track.bottom() - track.height() * r)
        : std::clamp(handle.center().y(), track.top(), track.bottom());
    active = QRectF(track.left(), activeTop, trackW,
                    std::max<qreal>(0.0, track.bottom() - activeTop));
  }

  const qreal trackRadius =
      (horizontal ? track.height() : track.width()) * 0.5;
  p.setPen(Qt::NoPen);
  p.setBrush(trackInactive);
  p.drawRoundedRect(track, trackRadius, trackRadius);

  if (active.width() > 0.5 && active.height() > 0.5) {
    p.setBrush(trackActive);
    p.drawRoundedRect(active, trackRadius, trackRadius);
  }

  if (!handle.isEmpty()) {
    const qreal baseDia = std::min(handle.width(), handle.height());
    const qreal scale = disabled ? 1.0 : (pressed ? 0.92 : (1.0 + 0.08 * ht));
    const qreal dia = baseDia * scale;
    const QPointF center = handle.center();

    if (ht > 0.01 && !disabled) {
      const qreal haloRadius = dia * 0.5 + 4.5 * ht;
      p.setPen(Qt::NoPen);
      p.setBrush(withAlpha(accent, 0.18 * ht));
      p.drawEllipse(center, haloRadius, haloRadius);
    }

    const QRectF thumb(center.x() - dia * 0.5, center.y() - dia * 0.5, dia, dia);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, disabled ? 14 : 30));
    p.drawEllipse(thumb.translated(0.0, 1.0));

    p.setBrush(surface);
    p.setPen(QPen(trackActive, 2.0));
    p.drawEllipse(crispRect(thumb, 2.0));
  }

  p.restore();
}

void drawScrollBar(QPainter &p, const QRectF &track, const QRectF &thumb,
                   bool vertical, bool hovered, bool pressed, qreal hoverT) {
  if (thumb.isEmpty()) {
    return;
  }
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);

  const qreal ht = std::clamp(hoverT, 0.0, 1.0);
  const QColor border = AppTheme::color(AppTheme::ColorRole::Border);
  const QColor muted = AppTheme::color(AppTheme::ColorRole::TextMuted);
  const QColor secondary = AppTheme::color(AppTheme::ColorRole::TextSecondary);

  if (!track.isEmpty() && ht > 0.01) {
    p.setPen(Qt::NoPen);
    p.setBrush(withAlpha(border, 0.18 * ht));
    p.drawRoundedRect(track, 4.0, 4.0);
  }

  const qreal maxInset = vertical
      ? std::max<qreal>(0.5, (thumb.width() - 4.0) * 0.5)
      : std::max<qreal>(0.5, (thumb.height() - 4.0) * 0.5);
  const qreal inset = std::min(maxInset, 1.0 + (1.0 - ht) * 0.8);
  const QRectF pill = vertical
      ? thumb.adjusted(inset, 2.0, -inset, -2.0)
      : thumb.adjusted(2.0, inset, -2.0, -inset);

  if (pill.width() > 0.5 && pill.height() > 0.5) {
    const qreal radius = std::min(pill.width(), pill.height()) * 0.5;
    QColor fill = lerpColor(withAlpha(muted, 0.52),
                            withAlpha(secondary, 0.78), ht);
    if (pressed) {
      fill = withAlpha(secondary, 0.90);
    } else if (hovered && ht < 0.01) {
      fill = withAlpha(secondary, 0.74);
    }
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawRoundedRect(pill, radius, radius);
  }

  p.restore();
}

void drawBadge(QPainter &p, const QRectF &rect, const QString &text,
               const QColor &bg, const QColor &fg) {
  if (rect.isEmpty()) {
    return;
  }
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);

  const qreal radius = std::min(rect.width(), rect.height()) * 0.5;
  p.setPen(Qt::NoPen);
  p.setBrush(bg);
  p.drawRoundedRect(rect, radius, radius);

  if (!text.isEmpty()) {
    p.setFont(fontFor(TypographyRole::Caption));
    p.setPen(fg);
    p.drawText(rect, Qt::AlignCenter, text);
  }

  p.restore();
}

} // namespace MeetingUI::Style::Primitives
