// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QRectF>
#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QPainter>

namespace MeetingUI::Style::Primitives {

void drawGlassSurface(QPainter &p, const QRectF &rect, qreal radius,
                      const QColor &fill, const QColor &border,
                      const QColor &innerHighlight = QColor());

void drawFocusRing(QPainter &p, const QRectF &rect, qreal radius,
                   const QColor &accent, qreal opacity = 1.0);

void drawPillSelection(QPainter &p, const QRectF &rect, qreal radius,
                       const QColor &fill, const QColor &border = QColor());

void drawCheckIndicator(QPainter &p, const QRectF &rect, bool checked,
                        bool partial, bool hovered, bool disabled, qreal animT);

void drawRadioIndicator(QPainter &p, const QRectF &rect, bool checked,
                        bool hovered, bool disabled, qreal animT);

void drawSwitch(QPainter &p, const QRectF &rect, bool checked, bool hovered,
                bool pressed, bool disabled, qreal animT);

void drawChevron(QPainter &p, const QRectF &rect, bool pointingUp,
                 const QColor &color);

void drawSlider(QPainter &p, const QRectF &groove, const QRectF &handle,
                qreal ratio, bool horizontal, bool hovered, bool pressed,
                bool disabled, qreal hoverT);

void drawScrollBar(QPainter &p, const QRectF &track, const QRectF &thumb,
                   bool vertical, bool hovered, bool pressed, qreal hoverT);

void drawBadge(QPainter &p, const QRectF &rect, const QString &text,
               const QColor &bg, const QColor &fg);

} // namespace MeetingUI::Style::Primitives
