// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/theme_gallery_delegate.h"

#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"
#include "src/ui/theme_gallery_model.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QFontMetrics>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPixmap>
#include <QtGui/QRadialGradient>
#include <QtWidgets/QStyle>

#include <algorithm>
#include <cmath>

namespace MeetingUI {

namespace {

void paintModeThumbnail(
    QPainter &painter,
    const QRectF &thumbRect,
    AppTheme::VisualMode mode,
    const QPixmap &customThumb,
    bool hasCustomPkg,
    const QColor &customBg,
    const QColor &customAccent,
    const Style::GlassPalette &gp,
    const Style::PreviewSwatch &swatch) {
  if (!customThumb.isNull()) {
    const QSize scaledSize =
        customThumb.size().scaled(thumbRect.size().toSize(), Qt::KeepAspectRatioByExpanding);
    const QRectF targetRect(
        thumbRect.center().x() - scaledSize.width() * 0.5,
        thumbRect.center().y() - scaledSize.height() * 0.5,
        scaledSize.width(),
        scaledSize.height());
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawPixmap(targetRect, customThumb, QRectF(customThumb.rect()));
    return;
  }

  const auto indigo = Style::virtualBgPresetColors(QStringLiteral("indigo"));
  const auto slate = Style::virtualBgPresetColors(QStringLiteral("slate"));
  const auto theme = AppTheme::effectiveTheme();
  const bool dark = theme == AppTheme::Theme::Dark;
  const Style::EffectThumbPalette pal = Style::effectThumbPalette(mode, theme);

  const auto paintLinear = [&](const QColor &a, const QColor &b, bool diagonal = true) {
    QLinearGradient g(
        thumbRect.topLeft(),
        diagonal ? thumbRect.bottomRight() : thumbRect.bottomLeft());
    g.setColorAt(0.0, a);
    g.setColorAt(1.0, b);
    painter.fillRect(thumbRect, g);
  };

  const auto paintGlow = [&](const QPointF &center, qreal rx, qreal ry, const QColor &col, int alpha) {
    painter.save();
    painter.translate(center);
    painter.scale(rx, ry);
    QRadialGradient g(QPointF(0.0, 0.0), 1.0);
    QColor c0 = col;
    c0.setAlpha(alpha);
    QColor c1 = col;
    c1.setAlpha(0);
    g.setColorAt(0.0, c0);
    g.setColorAt(1.0, c1);
    painter.setPen(Qt::NoPen);
    painter.setBrush(g);
    painter.drawRect(QRectF(-1.0, -1.0, 2.0, 2.0));
    painter.restore();
  };

  const auto drawCrossStar = [&](const QPointF &center, qreal r, const QColor &col) {
    paintGlow(center, r * 1.9, r * 1.9, col, dark ? 110 : 75);
    QPainterPath star;
    constexpr qreal kPi = 3.14159265358979323846;
    for (int j = 0; j < 8; ++j) {
      const qreal angle = j * (kPi / 4.0);
      const qreal dist = (j % 2 == 0) ? r : r * 0.14;
      const QPointF pt(center.x() + std::cos(angle) * dist,
                       center.y() + std::sin(angle) * dist);
      if (j == 0) star.moveTo(pt);
      else star.lineTo(pt);
    }
    star.closeSubpath();
    painter.setPen(Qt::NoPen);
    QColor sCol = dark ? pal.star : col;
    sCol.setAlpha(dark ? 235 : 215);
    painter.setBrush(sCol);
    painter.drawPath(star);
    QColor core(Qt::white);
    core.setAlpha(245);
    painter.setBrush(core);
    const qreal cr = std::max<qreal>(0.9, r * 0.18);
    painter.drawEllipse(center, cr, cr);
  };

  const qreal w = thumbRect.width();
  const qreal h = thumbRect.height();
  const qreal x0 = thumbRect.left();
  const qreal y0 = thumbRect.top();

  switch (mode) {
  case AppTheme::VisualMode::Simple: {
    paintLinear(swatch.window, swatch.surface, false);
    QColor orb = swatch.accent;
    orb.setAlpha(46);
    painter.setPen(Qt::NoPen);
    painter.setBrush(orb);
    painter.drawEllipse(
        QPointF(thumbRect.right() - 16.0, thumbRect.top() + 14.0), 14.0, 14.0);
    break;
  }
  case AppTheme::VisualMode::Nebula: {
    const QColor baseA = pal.baseA;
    const QColor baseB = pal.baseB;
    const QColor cA = pal.primary;
    const QColor cB = pal.secondary;
    paintLinear(baseA, baseB);
    paintGlow(QPointF(x0 + w * 0.16, y0 + h * 0.30), w * 0.45, h * 0.58, cA, dark ? 95 : 58);
    paintGlow(QPointF(x0 + w * 0.86, y0 + h * 0.56), w * 0.42, h * 0.56, cB, dark ? 92 : 62);

    QLinearGradient ribbonGrad(QPointF(x0, y0), QPointF(x0 + w, y0));
    ribbonGrad.setColorAt(0.0, cA);
    ribbonGrad.setColorAt(0.38, cB);
    ribbonGrad.setColorAt(0.72, cA);
    ribbonGrad.setColorAt(1.0, cB);
    painter.setBrush(Qt::NoBrush);
    for (int i = 0; i < 3; ++i) {
      QPainterPath wave;
      const qreal yOff = (i - 1) * 4.2;
      wave.moveTo(x0, y0 + h * 0.62 + yOff);
      wave.cubicTo(
          x0 + w * 0.30, y0 + h * 0.18 + yOff,
          x0 + w * 0.68, y0 + h * 0.88 + yOff * 0.55,
          x0 + w, y0 + h * 0.36 + yOff * 0.7);
      painter.save();
      painter.setOpacity(i == 0 ? (dark ? 0.78 : 0.62) : (i == 1 ? 0.44 : 0.28));
      painter.setPen(QPen(ribbonGrad, i == 0 ? 1.35 : (i == 1 ? 0.9 : 0.65)));
      painter.drawPath(wave);
      painter.restore();
    }
    drawCrossStar(QPointF(x0 + w * 0.09, y0 + h * 0.24), 4.6, cA);
    drawCrossStar(QPointF(x0 + w * 0.90, y0 + h * 0.26), 5.0, cB);
    drawCrossStar(QPointF(x0 + w * 0.14, y0 + h * 0.78), 3.6, cB);
    drawCrossStar(QPointF(x0 + w * 0.86, y0 + h * 0.72), 3.8, cA);
    break;
  }
  case AppTheme::VisualMode::Tide: {
    const QColor base = pal.baseA;
    const QColor ice = pal.primary;
    const QColor violet = pal.secondary;
    const QColor gold = pal.tertiary;
    const QColor pale = pal.highlight;
    painter.fillRect(thumbRect, base);

    const auto arcY = [](qreal u, int k) -> qreal {
      return 0.76 - 0.54 * u + 0.11 * std::sin(6.4 * u + 0.4) +
             k * (0.20 - 0.36 * u);
    };
    for (int k = 0; k < 2; ++k) {
      for (int i = 0; i < 6; ++i) {
        const qreal u = static_cast<qreal>(i) / 5.0;
        const QColor mistCol = k == 0
            ? (i < 3 ? ice : violet)
            : (i < 3 ? violet : pale);
        paintGlow(QPointF(x0 + u * w, y0 + arcY(u, k) * h),
                  w * 0.24, h * (k == 0 ? 0.34 : 0.24),
                  mistCol, dark ? (k == 0 ? 52 : 34) : (k == 0 ? 28 : 18));
      }
    }
    const QColor starPalette[4] = {ice, violet, gold, pale};
    painter.setPen(Qt::NoPen);
    for (int i = 0; i < 56; ++i) {
      const qreal u = std::fmod(i * 0.61803398875, 1.0);
      const qreal n = std::fmod(i * 0.38196601125 + 0.17, 1.0);
      const int branch = (i % 4 == 0) ? 1 : 0;
      const qreal spread = (n - 0.5) * (i % 6 == 0 ? 0.82 : 0.34);
      const qreal px = x0 + u * w;
      const qreal py = y0 + std::clamp(arcY(u, branch) + spread, 0.06, 0.94) * h;
      QColor sc = starPalette[(i % 13 == 0) ? 2 : (i % 4)];
      sc.setAlpha(dark ? (140 + (i * 23) % 105) : (105 + (i * 19) % 110));
      painter.setBrush(sc);
      const qreal sr = (i % 9 == 0) ? 1.45 : ((i % 3 == 0) ? 1.05 : 0.72);
      painter.drawEllipse(QPointF(px, py), sr, sr);
    }
    drawCrossStar(QPointF(x0 + w * 0.14, y0 + arcY(0.14, 0) * h), 4.6, ice);
    drawCrossStar(QPointF(x0 + w * 0.56, y0 + arcY(0.56, 0) * h), 3.6, violet);
    drawCrossStar(QPointF(x0 + w * 0.87, y0 + arcY(0.87, 0) * h), 5.2, gold);
    break;
  }
  case AppTheme::VisualMode::Aurora: {
    const QColor base = pal.baseA;
    const QColor cA = pal.primary;
    const QColor cB = pal.secondary;
    const QColor cC = pal.tertiary;
    painter.fillRect(thumbRect, base);
    paintGlow(QPointF(x0 + w * 0.20, y0 + h * 0.30), w * 0.55, h * 0.65, cB, dark ? 52 : 34);
    paintGlow(QPointF(x0 + w * 0.82, y0 + h * 0.72), w * 0.50, h * 0.58, cA, dark ? 44 : 28);

    const qreal scale = dark ? 1.0 : 0.65;
    for (int j = 0; j < 2; ++j) {
      const QColor col = (j == 0) ? cA : cC;
      for (qreal sx = 0.0; sx < w; sx += 2.0) {
        const qreal u = sx / w;
        const qreal v = 0.48 + 0.17 * std::sin(6.0 * u + 0.6) +
                        0.10 * std::cos(10.0 * u + j) + j * 0.17;
        const qreal cy = y0 + v * h;
        const qreal ch = h * (0.46 + 0.14 * std::cos(u * 11.0));
        QLinearGradient strip(QPointF(x0 + sx, cy - ch), QPointF(x0 + sx, cy + ch * 0.24));
        QColor s0 = col; s0.setAlpha(0);
        QColor s1 = cB; s1.setAlpha(static_cast<int>((dark ? 92 : 68) * scale));
        QColor s2 = col; s2.setAlpha(static_cast<int>((dark ? 210 : 155) * scale));
        strip.setColorAt(0.0, s0);
        strip.setColorAt(0.60, s1);
        strip.setColorAt(0.92, s2);
        strip.setColorAt(1.0, s0);
        painter.save();
        painter.setOpacity(std::clamp(scale * (0.34 + 0.16 * std::sin(u * 29.0 + j)), 0.12, 0.72));
        painter.fillRect(QRectF(x0 + sx, cy - ch, 2.2, ch * 1.24), strip);
        painter.restore();
      }
    }
    painter.setPen(Qt::NoPen);
    for (int i = 0; i < 16; ++i) {
      const qreal su = std::fmod(i * 0.371 + 0.09, 1.0);
      const qreal sv = std::fmod(i * 0.547 + 0.07, 0.85);
      QColor speck = dark ? QColor(Qt::white) : cA;
      speck.setAlpha(dark ? 150 : 95);
      painter.setBrush(speck);
      painter.drawRect(QRectF(x0 + su * w, y0 + sv * h, 1.2, 1.2));
    }
    break;
  }
  case AppTheme::VisualMode::Orbit: {
    paintLinear(indigo.start, slate.end);
    QColor ring = AppTheme::color(AppTheme::ColorRole::OnAccent);
    ring.setAlpha(125);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(ring, 1.3));
    const QPointF c = thumbRect.center();
    painter.drawEllipse(c, 26.0, 12.0);
    painter.drawEllipse(c, 15.0, 7.0);
    painter.setPen(Qt::NoPen);
    painter.setBrush(swatch.accent);
    painter.drawEllipse(QPointF(c.x() + 20.0, c.y() - 6.0), 3.4, 3.4);
    break;
  }
  case AppTheme::VisualMode::Bokeh: {
    const QColor base = pal.baseA;
    const QColor cols[3] = {pal.primary, pal.secondary, pal.tertiary};
    painter.fillRect(thumbRect, base);
    paintGlow(QPointF(x0 + w * 0.22, y0 + h * 0.36), w * 0.56, h * 0.65, cols[1], dark ? 52 : 34);
    paintGlow(QPointF(x0 + w * 0.80, y0 + h * 0.70), w * 0.52, h * 0.58, cols[0], dark ? 44 : 28);

    struct BokehDisc { qreal u, v, r; int colIdx; qreal opacity; };
    const BokehDisc discs[8] = {
        {0.18, 0.36, 9.5, 0, 0.76},
        {0.34, 0.68, 6.2, 2, 0.68},
        {0.52, 0.30, 11.0, 1, 0.64},
        {0.72, 0.58, 8.2, 0, 0.72},
        {0.86, 0.28, 6.8, 2, 0.78},
        {0.44, 0.62, 4.6, 1, 0.74},
        {0.66, 0.24, 4.2, 0, 0.66},
        {0.12, 0.78, 5.2, 1, 0.58},
    };
    painter.setPen(Qt::NoPen);
    for (const auto &d : discs) {
      const QPointF center(x0 + d.u * w, y0 + d.v * h);
      const QColor &col = cols[d.colIdx];
      paintGlow(center, d.r * 1.9, d.r * 1.9, col, static_cast<int>((dark ? 42 : 28) * d.opacity));
      QRadialGradient discGrad(center, d.r);
      const qreal aScale = (dark ? 1.0 : 0.72) * d.opacity;
      QColor inner = col; inner.setAlpha(static_cast<int>(36 * aScale));
      QColor mid = col;   mid.setAlpha(static_cast<int>(108 * aScale));
      QColor rim = col;   rim.setAlpha(static_cast<int>(215 * aScale));
      QColor out = col;   out.setAlpha(0);
      discGrad.setColorAt(0.0, inner);
      discGrad.setColorAt(0.80, mid);
      discGrad.setColorAt(0.94, rim);
      discGrad.setColorAt(1.0, out);
      painter.setBrush(discGrad);
      painter.drawEllipse(center, d.r, d.r);
    }
    break;
  }
  case AppTheme::VisualMode::Contours: {
    const QColor base = pal.baseA;
    const QColor cA = pal.primary;
    const QColor cB = pal.secondary;
    const QColor gold = pal.tertiary;
    painter.fillRect(thumbRect, base);
    paintGlow(QPointF(x0 + w * 0.24, y0 + h * 0.32), w * 0.52, h * 0.62, cB, dark ? 44 : 28);
    paintGlow(QPointF(x0 + w * 0.80, y0 + h * 0.72), w * 0.48, h * 0.56, cA, dark ? 40 : 26);

    painter.setBrush(Qt::NoBrush);
    for (int i = 0; i < 10; ++i) {
      const qreal v = static_cast<qreal>(i) / 9.0;
      const bool isMajor = (i == 3 || i == 7);
      QPainterPath path;
      for (qreal sx = -2.0; sx <= w + 2.0; sx += 3.0) {
        const qreal u = sx / w;
        const qreal yNorm = 1.24 * v - 0.12 +
                            0.14 * std::sin(u * 6.0 + v * 4.8) +
                            0.07 * std::sin(12.5 * u - 3.6 * v) +
                            0.03 * std::cos(18.0 * u + 7.2 * v);
        const QPointF pt(x0 + sx, y0 + yNorm * h);
        if (sx <= -2.0) path.moveTo(pt);
        else path.lineTo(pt);
      }
      QColor stroke = isMajor ? gold : (i < 5 ? cA : cB);
      stroke.setAlpha(isMajor ? (dark ? 225 : 195) : (dark ? 115 : 88));
      painter.setPen(QPen(stroke, isMajor ? 1.45 : 0.82));
      painter.drawPath(path);
    }
    break;
  }
  case AppTheme::VisualMode::Custom:
  default: {
    if (hasCustomPkg && customBg.isValid()) {
      const QColor accent = customAccent.isValid() ? customAccent : swatch.accent;
      paintLinear(customBg, accent);
    } else {
      paintLinear(AppTheme::color(AppTheme::ColorRole::Hover), gp.card);
      const QPointF c = thumbRect.center();
      painter.setPen(QPen(AppTheme::color(AppTheme::ColorRole::TextMuted), 1.5,
                          Qt::SolidLine, Qt::RoundCap));
      painter.drawLine(QPointF(c.x() - 6.0, c.y()), QPointF(c.x() + 6.0, c.y()));
      painter.drawLine(QPointF(c.x(), c.y() - 6.0), QPointF(c.x(), c.y() + 6.0));
    }
    break;
  }
  }
}

} // namespace

ThemeGalleryDelegate::ThemeGalleryDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {}

QSize ThemeGalleryDelegate::sizeHint(const QStyleOptionViewItem &,
                                     const QModelIndex &) const {
  return QSize(134, 106);
}

void ThemeGalleryDelegate::paint(QPainter *painter,
                                 const QStyleOptionViewItem &option,
                                 const QModelIndex &index) const {
  if (!painter || !index.isValid()) {
    return;
  }

  painter->save();
  painter->setRenderHint(QPainter::Antialiasing, true);

  const QRectF cardRect = QRectF(option.rect).adjusted(4.0, 4.0, -4.0, -4.0);
  const auto mode = static_cast<AppTheme::VisualMode>(
      index.data(ThemeGalleryModel::ModeRole).toInt());
  const QString title = index.data(Qt::DisplayRole).toString();
  const QString subtitle =
      index.data(ThemeGalleryModel::SubtitleRole).toString();
  const bool isActive = index.data(ThemeGalleryModel::ActiveRole).toBool();
  const bool hasCustomPkg =
      index.data(ThemeGalleryModel::HasCustomPackageRole).toBool();
  const QPixmap customThumb =
      index.data(ThemeGalleryModel::ThumbnailRole).value<QPixmap>();
  const QColor customBg =
      index.data(ThemeGalleryModel::CustomBackgroundColorRole).value<QColor>();
  const QColor customAccent =
      index.data(ThemeGalleryModel::CustomAccentColorRole).value<QColor>();

  const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
  const bool focused = option.state.testFlag(QStyle::State_HasFocus);
  const bool selected = option.state.testFlag(QStyle::State_Selected);

  const Style::GlassPalette gp = Style::resolveGlassPalette();
  const Style::PreviewSwatch swatch =
      Style::themePreviewSwatch(AppTheme::effectiveTheme());

  const QColor fill =
      hovered && !isActive ? AppTheme::color(AppTheme::ColorRole::Hover) : gp.card;
  const QColor border = isActive ? swatch.accent : gp.borderSubtle;
  Style::Primitives::drawGlassSurface(
      *painter, cardRect, 10.0, fill, border, gp.highlightInner);

  if (isActive || selected) {
    QColor selFill = swatch.accent;
    selFill.setAlpha(isActive ? 22 : 12);
    Style::Primitives::drawPillSelection(
        *painter,
        cardRect.adjusted(1.0, 1.0, -1.0, -1.0),
        9.0,
        selFill,
        isActive ? swatch.accent : QColor());
  }

  const QRectF thumbRect(
      cardRect.left() + 6.0, cardRect.top() + 6.0, cardRect.width() - 12.0, 44.0);
  {
    painter->save();
    QPainterPath clipPath;
    clipPath.addRoundedRect(thumbRect, 6.0, 6.0);
    painter->setClipPath(clipPath);
    paintModeThumbnail(
        *painter,
        thumbRect,
        mode,
        customThumb,
        hasCustomPkg,
        customBg,
        customAccent,
        gp,
        swatch);
    painter->restore();
    painter->setBrush(Qt::NoBrush);
    painter->setPen(QPen(gp.borderSubtle, 1.0));
    painter->drawRoundedRect(thumbRect, 6.0, 6.0);
  }

  if (isActive) {
    const QString badgeText = QCoreApplication::translate("MeetingUI", "In Use");
    const QFontMetrics fm(Style::fontFor(Style::TypographyRole::Caption));
    const qreal badgeW =
        std::min(thumbRect.width() - 8.0, static_cast<qreal>(fm.horizontalAdvance(badgeText) + 14));
    const QRectF badgeRect(
        thumbRect.right() - badgeW - 4.0, thumbRect.top() + 4.0, badgeW, 18.0);
    Style::Primitives::drawBadge(
        *painter,
        badgeRect,
        badgeText,
        swatch.accent,
        AppTheme::color(AppTheme::ColorRole::OnAccent));
  }

  const QRectF titleRect(
      cardRect.left() + 8.0,
      thumbRect.bottom() + 5.0,
      cardRect.width() - 16.0,
      18.0);
  const QFont &titleFont = Style::fontFor(Style::TypographyRole::BodyMedium);
  const QFontMetrics titleFm(titleFont);
  painter->setFont(titleFont);
  painter->setPen(AppTheme::color(AppTheme::ColorRole::Text));
  painter->drawText(
      titleRect,
      Qt::AlignLeft | Qt::AlignVCenter,
      titleFm.elidedText(title, Qt::ElideRight, static_cast<int>(titleRect.width())));

  const QRectF subRect(
      cardRect.left() + 8.0,
      titleRect.bottom() + 2.0,
      cardRect.width() - 16.0,
      16.0);
  const QFont &subFont = Style::fontFor(Style::TypographyRole::Caption);
  const QFontMetrics subFm(subFont);
  painter->setFont(subFont);
  painter->setPen(AppTheme::color(AppTheme::ColorRole::TextMuted));
  painter->drawText(
      subRect,
      Qt::AlignLeft | Qt::AlignVCenter,
      subFm.elidedText(subtitle, Qt::ElideRight, static_cast<int>(subRect.width())));

  if (focused) {
    Style::Primitives::drawFocusRing(*painter, cardRect, 10.0, swatch.accent, 1.0);
  }

  painter->restore();
}

} // namespace MeetingUI
