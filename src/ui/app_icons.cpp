// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"

#include <QtGui/QIconEngine>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPalette>
#include <QtWidgets/QApplication>
#include <algorithm>
#include <cmath>
#include <optional>

namespace MeetingUI::AppTheme {
namespace {
class ThemeIconEngine final : public QIconEngine {
public:
    explicit ThemeIconEngine(Icon kind, std::optional<ColorRole> role = std::nullopt)
        : _kind(kind), _role(role) {}
    QIconEngine *clone() const override { return new ThemeIconEngine(_kind, _role); }
    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override {
        painter->save();
        const auto side = std::min(rect.width(), rect.height());
        painter->translate(rect.x() + (rect.width() - side) / 2., rect.y() + (rect.height() - side) / 2.);
        painter->scale(side / 24., side / 24.);
        painter->setRenderHint(QPainter::Antialiasing);
        const bool layoutIcon = _kind == Icon::LayoutGrid || _kind == Icon::LayoutRight ||
            _kind == Icon::LayoutTop || _kind == Icon::LayoutUpperL || _kind == Icon::LayoutLowerL ||
            _kind == Icon::LayoutFloating || _kind == Icon::ChevronDown;
        const bool isWhiteboardIcon = static_cast<int>(_kind) >= static_cast<int>(Icon::WbPen);
        const auto color = mode == QIcon::Selected ? AppTheme::color(ColorRole::OnAccent)
            : _role.has_value() ? AppTheme::color(mode == QIcon::Disabled ? ColorRole::TextMuted : *_role)
            : (isWhiteboardIcon && state == QIcon::On && mode == QIcon::Normal)
                ? AppTheme::color(ColorRole::Accent)
            : layoutIcon ? AppTheme::color(mode == QIcon::Disabled ? ColorRole::TextMuted : ColorRole::Accent)
            : QApplication::palette().color(
                mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active, QPalette::WindowText);
        painter->setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);
        switch (_kind) {
        case Icon::Close:
            painter->drawLine(QPointF(6, 6), QPointF(18, 18));
            painter->drawLine(QPointF(18, 6), QPointF(6, 18));
            break;
        case Icon::Details:
            painter->drawRoundedRect(QRectF(3, 4, 18, 16), 2, 2);
            for (const auto y : {8, 12, 16}) {
                painter->drawPoint(QPointF(7, y));
                painter->drawLine(QPointF(11, y), QPointF(17, y));
            }
            break;
        case Icon::Video: {
            painter->drawRoundedRect(QRectF(3, 6, 12, 12), 2, 2);
            QPainterPath path;
            path.moveTo(15, 10); path.lineTo(21, 7); path.lineTo(21, 17); path.lineTo(15, 14);
            painter->drawPath(path);
            break;
        }
        case Icon::VideoOff: {
            painter->drawRoundedRect(QRectF(3, 6, 12, 12), 2, 2);
            QPainterPath path;
            path.moveTo(15, 10); path.lineTo(21, 7); path.lineTo(21, 17); path.lineTo(15, 14);
            painter->drawPath(path);
            painter->drawLine(QPointF(3.5, 4.5), QPointF(20.5, 19.5));
            break;
        }
        case Icon::Audio: {
            QPainterPath path;
            path.moveTo(3, 9); path.lineTo(7, 9); path.lineTo(12, 5); path.lineTo(12, 19);
            path.lineTo(7, 15); path.lineTo(3, 15); path.closeSubpath();
            painter->drawPath(path);
            painter->drawArc(QRectF(10, 6, 9, 12), -60 * 16, 120 * 16);
            painter->drawArc(QRectF(10, 3, 13, 18), -60 * 16, 120 * 16);
            break;
        }
        case Icon::Information:
            painter->drawEllipse(QRectF(3, 3, 18, 18));
            painter->drawPoint(QPointF(12, 7));
            painter->drawLine(QPointF(12, 11), QPointF(12, 17));
            break;
        case Icon::LayoutGrid:
            for (const auto y : {4., 14.})
                for (const auto x : {4., 14.})
                    painter->drawRoundedRect(QRectF(x, y, 6, 6), 1, 1);
            break;
        case Icon::LayoutRight:
            painter->drawRoundedRect(QRectF(3, 4, 11, 16), 1, 1);
            for (const auto y : {4., 10., 16.})
                painter->drawRoundedRect(QRectF(17, y, 4, 4), .6, .6);
            break;
        case Icon::LayoutTop:
            for (const auto x : {3., 10., 17.})
                painter->drawRoundedRect(QRectF(x, 4, 4, 4), .6, .6);
            painter->drawRoundedRect(QRectF(3, 11, 18, 9), 1, 1);
            break;
        case Icon::LayoutUpperL:
        case Icon::LayoutLowerL: {
            const bool upper = _kind == Icon::LayoutUpperL;
            const auto stripY = upper ? 3. : 17.;
            const auto mainY = upper ? 10. : 3.;
            for (const auto x : {3., 10., 17.})
                painter->drawRoundedRect(QRectF(x, stripY, 4, 4), .6, .6);
            painter->drawRoundedRect(QRectF(3, mainY, 11, 11), 1, 1);
            for (const auto y : {mainY, mainY + 7.})
                painter->drawRoundedRect(QRectF(17, y, 4, 4), .6, .6);
            break;
        }
        case Icon::LayoutFloating:
            painter->drawRoundedRect(QRectF(2.5, 4.5, 11.5, 15.0), 1, 1);
            painter->drawRoundedRect(QRectF(15.5, 3.0, 6.0, 18.0), .8, .8);
            painter->drawLine(QPointF(16.0, 6.5), QPointF(21.0, 6.5));
            painter->drawLine(QPointF(16.5, 11.5), QPointF(20.5, 11.5));
            painter->drawLine(QPointF(16.5, 16.0), QPointF(20.5, 16.0));
            break;
        case Icon::ChevronDown:
            painter->drawLine(QPointF(6, 9), QPointF(12, 15));
            painter->drawLine(QPointF(12, 15), QPointF(18, 9));
            break;
        case Icon::ChevronRight:
            painter->drawLine(QPointF(9, 6), QPointF(15, 12));
            painter->drawLine(QPointF(15, 12), QPointF(9, 18));
            break;
        case Icon::Plus:
            painter->drawLine(QPointF(12, 5), QPointF(12, 19));
            painter->drawLine(QPointF(5, 12), QPointF(19, 12));
            break;
        case Icon::MoreHorizontal:
            painter->setPen(Qt::NoPen);
            painter->setBrush(color);
            for (const auto x : {6., 12., 18.})
                painter->drawEllipse(QPointF(x, 12.), 1.6, 1.6);
            break;
        case Icon::Back:
            painter->drawLine(QPointF(19, 12), QPointF(5, 12));
            painter->drawLine(QPointF(11, 6), QPointF(5, 12));
            painter->drawLine(QPointF(5, 12), QPointF(11, 18));
            break;
        case Icon::History:
            painter->drawArc(QRectF(4, 4, 16, 16), 135 * 16, -295 * 16);
            painter->drawLine(QPointF(4, 6), QPointF(4, 10));
            painter->drawLine(QPointF(4, 10), QPointF(8, 10));
            painter->drawLine(QPointF(12, 7.5), QPointF(12, 12.5));
            painter->drawLine(QPointF(12, 12.5), QPointF(15.5, 14.5));
            break;
        case Icon::SidebarRight:
            painter->drawRoundedRect(QRectF(3, 4, 18, 16), 2, 2);
            painter->drawLine(QPointF(15, 4), QPointF(15, 20));
            break;
        case Icon::Expand:
            painter->drawLine(QPointF(4, 9), QPointF(4, 4));
            painter->drawLine(QPointF(4, 4), QPointF(9, 4));
            painter->drawLine(QPointF(15, 4), QPointF(20, 4));
            painter->drawLine(QPointF(20, 4), QPointF(20, 9));
            painter->drawLine(QPointF(20, 15), QPointF(20, 20));
            painter->drawLine(QPointF(20, 20), QPointF(15, 20));
            painter->drawLine(QPointF(9, 20), QPointF(4, 20));
            painter->drawLine(QPointF(4, 20), QPointF(4, 15));
            break;
        case Icon::Collapse:
            painter->drawLine(QPointF(9, 4), QPointF(9, 9));
            painter->drawLine(QPointF(9, 9), QPointF(4, 9));
            painter->drawLine(QPointF(15, 4), QPointF(15, 9));
            painter->drawLine(QPointF(15, 9), QPointF(20, 9));
            painter->drawLine(QPointF(20, 15), QPointF(15, 15));
            painter->drawLine(QPointF(15, 15), QPointF(15, 20));
            painter->drawLine(QPointF(4, 15), QPointF(9, 15));
            painter->drawLine(QPointF(9, 15), QPointF(9, 20));
            break;
        case Icon::Settings: {
            painter->drawEllipse(QPointF(12, 12), 3.2, 3.2);
            painter->drawEllipse(QPointF(12, 12), 7.2, 7.2);
            for (int deg = 0; deg < 360; deg += 45) {
                const qreal rad = deg * 3.14159265358979323846 / 180.0;
                const qreal c = std::cos(rad);
                const qreal s = std::sin(rad);
                painter->drawLine(QPointF(12 + c * 7.5, 12 + s * 7.5), QPointF(12 + c * 9.8, 12 + s * 9.8));
            }
            break;
        }
        case Icon::Copy:
            painter->drawRoundedRect(QRectF(9, 9, 11, 11), 2, 2);
            painter->drawLine(QPointF(6, 15), QPointF(5, 15));
            painter->drawArc(QRectF(4, 12, 3, 3), 180 * 16, 90 * 16);
            painter->drawLine(QPointF(4, 13.5), QPointF(4, 5.5));
            painter->drawArc(QRectF(4, 4, 3, 3), 90 * 16, 90 * 16);
            painter->drawLine(QPointF(5.5, 4), QPointF(13.5, 4));
            painter->drawArc(QRectF(12, 4, 3, 3), 0, 90 * 16);
            painter->drawLine(QPointF(15, 5.5), QPointF(15, 6.5));
            break;
        case Icon::Check:
            painter->drawLine(QPointF(5, 12.5), QPointF(9.5, 17));
            painter->drawLine(QPointF(9.5, 17), QPointF(19, 7.5));
            break;
        case Icon::Refresh:
            painter->drawArc(QRectF(4, 4, 16, 16), 45 * 16, 285 * 16);
            painter->drawLine(QPointF(19.5, 4.5), QPointF(19.5, 9));
            painter->drawLine(QPointF(19.5, 9), QPointF(15, 9));
            break;
        case Icon::Edit: {
            QPainterPath path;
            path.moveTo(4, 20);
            path.lineTo(5, 15.5);
            path.lineTo(15.5, 5);
            path.lineTo(19, 8.5);
            path.lineTo(8.5, 19);
            path.closeSubpath();
            painter->drawPath(path);
            painter->drawLine(QPointF(13.5, 7), QPointF(17, 10.5));
            break;
        }
        case Icon::ErrorCircle:
            painter->drawEllipse(QRectF(3.5, 3.5, 17, 17));
            painter->drawLine(QPointF(9, 9), QPointF(15, 15));
            painter->drawLine(QPointF(15, 9), QPointF(9, 15));
            break;
        case Icon::Microphone:
            painter->drawRoundedRect(QRectF(9, 3.5, 6, 10.5), 3, 3);
            painter->drawArc(QRectF(5.5, 8, 13, 9.5), 180 * 16, 180 * 16);
            painter->drawLine(QPointF(12, 17.5), QPointF(12, 20.5));
            painter->drawLine(QPointF(8.5, 20.5), QPointF(15.5, 20.5));
            break;
        case Icon::MicrophoneOff:
            painter->drawRoundedRect(QRectF(9, 3.5, 6, 10.5), 3, 3);
            painter->drawArc(QRectF(5.5, 8, 13, 9.5), 180 * 16, 180 * 16);
            painter->drawLine(QPointF(12, 17.5), QPointF(12, 20.5));
            painter->drawLine(QPointF(8.5, 20.5), QPointF(15.5, 20.5));
            painter->drawLine(QPointF(4, 4), QPointF(20, 20));
            break;
        case Icon::Send:
            painter->drawLine(QPointF(12, 18.5), QPointF(12, 5.5));
            painter->drawLine(QPointF(6.5, 11), QPointF(12, 5.5));
            painter->drawLine(QPointF(12, 5.5), QPointF(17.5, 11));
            break;
        case Icon::PaperPlane: {
            QPainterPath path;
            path.moveTo(20.5, 3.5);
            path.lineTo(3.5, 10.2);
            path.lineTo(10.8, 13.2);
            path.lineTo(13.8, 20.5);
            path.closeSubpath();
            painter->drawPath(path);
            painter->drawLine(QPointF(20.5, 3.5), QPointF(10.8, 13.2));
            break;
        }
        case Icon::Stop:
            painter->setPen(Qt::NoPen);
            painter->setBrush(color);
            painter->drawRoundedRect(QRectF(7, 7, 10, 10), 2, 2);
            break;
        case Icon::Sparkle: {
            QPainterPath path;
            path.moveTo(12, 3);
            path.quadTo(12, 12, 21, 12);
            path.quadTo(12, 12, 12, 21);
            path.quadTo(12, 12, 3, 12);
            path.quadTo(12, 12, 12, 3);
            painter->drawPath(path);
            break;
        }
        case Icon::ChatMode: {
            QPainterPath path;
            path.moveTo(5, 5);
            path.lineTo(19, 5);
            path.quadTo(20.5, 5, 20.5, 6.5);
            path.lineTo(20.5, 15.5);
            path.quadTo(20.5, 17, 19, 17);
            path.lineTo(9, 17);
            path.lineTo(4.5, 20.5);
            path.lineTo(4.5, 17);
            path.quadTo(3.5, 17, 3.5, 15.5);
            path.lineTo(3.5, 6.5);
            path.quadTo(3.5, 5, 5, 5);
            painter->drawPath(path);
            break;
        }
        case Icon::Antenna:
            painter->drawLine(QPointF(12, 11), QPointF(12, 20));
            painter->drawLine(QPointF(8.5, 20), QPointF(15.5, 20));
            painter->drawLine(QPointF(12, 11), QPointF(9, 20));
            painter->drawLine(QPointF(12, 11), QPointF(15, 20));
            painter->drawArc(QRectF(8, 5, 8, 8), 35 * 16, 110 * 16);
            painter->drawArc(QRectF(5, 2.5, 14, 13), 35 * 16, 110 * 16);
            painter->setPen(Qt::NoPen);
            painter->setBrush(color);
            painter->drawEllipse(QPointF(12, 9.5), 1.6, 1.6);
            break;
        case Icon::ArrowDown:
            painter->drawLine(QPointF(12, 5.5), QPointF(12, 18.5));
            painter->drawLine(QPointF(6.5, 13), QPointF(12, 18.5));
            painter->drawLine(QPointF(12, 18.5), QPointF(17.5, 13));
            break;
        case Icon::Trash:
            painter->drawLine(QPointF(4, 7), QPointF(20, 7));
            painter->drawLine(QPointF(9.5, 7), QPointF(9.5, 4.5));
            painter->drawLine(QPointF(9.5, 4.5), QPointF(14.5, 4.5));
            painter->drawLine(QPointF(14.5, 4.5), QPointF(14.5, 7));
            painter->drawRoundedRect(QRectF(6, 7, 12, 13), 1.5, 1.5);
            painter->drawLine(QPointF(10, 10.5), QPointF(10, 16.5));
            painter->drawLine(QPointF(14, 10.5), QPointF(14, 16.5));
            break;
        case Icon::Calendar:
            painter->drawRoundedRect(QRectF(3.5, 5, 17, 15.5), 2.5, 2.5);
            painter->drawLine(QPointF(8, 3), QPointF(8, 7));
            painter->drawLine(QPointF(16, 3), QPointF(16, 7));
            painter->drawLine(QPointF(3.5, 10), QPointF(20.5, 10));
            break;
        case Icon::ScreenShare:
            painter->drawRoundedRect(QRectF(3, 4.5, 18, 12.5), 2, 2);
            painter->drawLine(QPointF(8.5, 20), QPointF(15.5, 20));
            painter->drawLine(QPointF(12, 17), QPointF(12, 20));
            painter->drawLine(QPointF(12, 14), QPointF(12, 8.2));
            painter->drawLine(QPointF(9.2, 11), QPointF(12, 8.2));
            painter->drawLine(QPointF(14.8, 11), QPointF(12, 8.2));
            break;
        case Icon::Shield: {
            QPainterPath path;
            path.moveTo(12, 3.2);
            path.lineTo(19, 6.2);
            path.lineTo(19, 11.8);
            path.cubicTo(19, 16.3, 15.9, 19.3, 12, 20.8);
            path.cubicTo(8.1, 19.3, 5, 16.3, 5, 11.8);
            path.lineTo(5, 6.2);
            path.closeSubpath();
            painter->drawPath(path);
            break;
        }
        case Icon::Eye: {
            QPainterPath path;
            path.moveTo(2.5, 12);
            path.quadTo(12, 3.5, 21.5, 12);
            path.quadTo(12, 20.5, 2.5, 12);
            painter->drawPath(path);
            painter->drawEllipse(QPointF(12, 12), 2.8, 2.8);
            break;
        }
        case Icon::EyeOff: {
            QPainterPath path;
            path.moveTo(2.5, 12);
            path.quadTo(12, 3.5, 21.5, 12);
            path.quadTo(12, 20.5, 2.5, 12);
            painter->drawPath(path);
            painter->drawEllipse(QPointF(12, 12), 2.5, 2.5);
            painter->drawLine(QPointF(4, 4), QPointF(20, 20));
            break;
        }
        case Icon::Server:
            painter->drawRoundedRect(QRectF(3.5, 4, 17, 6.5), 2, 2);
            painter->drawRoundedRect(QRectF(3.5, 13.5, 17, 6.5), 2, 2);
            painter->drawPoint(QPointF(7, 7.25));
            painter->drawPoint(QPointF(7, 16.75));
            painter->drawLine(QPointF(11, 7.25), QPointF(17, 7.25));
            painter->drawLine(QPointF(11, 16.75), QPointF(17, 16.75));
            break;
        case Icon::Pause:
            painter->drawRoundedRect(QRectF(6.5, 5, 3.5, 14), 1.2, 1.2);
            painter->drawRoundedRect(QRectF(14, 5, 3.5, 14), 1.2, 1.2);
            break;
        case Icon::Play: {
            QPainterPath tri;
            tri.moveTo(7.5, 5);
            tri.lineTo(18.5, 12);
            tri.lineTo(7.5, 19);
            tri.closeSubpath();
            painter->drawPath(tri);
            break;
        }
        case Icon::Annotate: {
            painter->drawLine(QPointF(4.5, 19.5), QPointF(9, 19.5));
            QPainterPath pen;
            pen.moveTo(6, 15.5);
            pen.lineTo(16.5, 5);
            pen.lineTo(19, 7.5);
            pen.lineTo(8.5, 18);
            pen.lineTo(5, 19);
            pen.closeSubpath();
            painter->drawPath(pen);
            break;
        }
        case Icon::SwitchScreen:
            painter->drawRoundedRect(QRectF(3.5, 4.5, 17, 11.5), 2, 2);
            painter->drawLine(QPointF(8.5, 19.5), QPointF(15.5, 19.5));
            painter->drawLine(QPointF(8.5, 9), QPointF(15.5, 9));
            painter->drawLine(QPointF(13.5, 7), QPointF(15.5, 9));
            painter->drawLine(QPointF(13.5, 11), QPointF(15.5, 9));
            painter->drawLine(QPointF(15.5, 12.5), QPointF(8.5, 12.5));
            painter->drawLine(QPointF(10.5, 10.5), QPointF(8.5, 12.5));
            painter->drawLine(QPointF(10.5, 14.5), QPointF(8.5, 12.5));
            break;
        case Icon::RestoreWindow:
            painter->drawRoundedRect(QRectF(4, 7.5, 12.5, 11.5), 2, 2);
            painter->drawLine(QPointF(7.5, 7.5), QPointF(7.5, 5));
            painter->drawLine(QPointF(7.5, 5), QPointF(19.5, 5));
            painter->drawLine(QPointF(19.5, 5), QPointF(19.5, 15.5));
            painter->drawLine(QPointF(19.5, 15.5), QPointF(16.5, 15.5));
            break;
        case Icon::Pin: {
            QPainterPath pin;
            pin.moveTo(8, 4.5);
            pin.lineTo(16, 4.5);
            pin.lineTo(14.5, 10.5);
            pin.lineTo(17, 13);
            pin.lineTo(7, 13);
            pin.lineTo(9.5, 10.5);
            pin.closeSubpath();
            painter->drawPath(pin);
            painter->drawLine(QPointF(12, 13), QPointF(12, 19.5));
            break;
        }
        case Icon::WbPen: {
            QPainterPath path;
            path.moveTo(16.2, 4.3);
            path.lineTo(19.7, 7.8);
            path.lineTo(8.3, 19.2);
            path.lineTo(4.3, 19.7);
            path.lineTo(4.8, 15.7);
            path.closeSubpath();
            painter->drawPath(path);
            painter->drawLine(QPointF(13.8, 6.7), QPointF(17.3, 10.2));
            break;
        }
        case Icon::WbHighlighter: {
            QPainterPath body;
            body.moveTo(14.8, 3.8);
            body.lineTo(20.2, 9.2);
            body.lineTo(10.8, 18.6);
            body.lineTo(5.4, 13.2);
            body.closeSubpath();
            painter->drawPath(body);
            painter->drawLine(QPointF(5.4, 13.2), QPointF(3.8, 18.5));
            painter->drawLine(QPointF(3.8, 18.5), QPointF(8.5, 18.5));
            painter->drawLine(QPointF(11.5, 19.8), QPointF(20.2, 19.8));
            break;
        }
        case Icon::WbLine:
            painter->drawLine(QPointF(5, 19), QPointF(19, 5));
            painter->setBrush(color);
            painter->drawEllipse(QPointF(5, 19), 1.4, 1.4);
            painter->drawEllipse(QPointF(19, 5), 1.4, 1.4);
            painter->setBrush(Qt::NoBrush);
            break;
        case Icon::WbRectangle:
            painter->drawRoundedRect(QRectF(4.5, 5.8, 15, 12.4), 1.5, 1.5);
            break;
        case Icon::WbEllipse:
            painter->drawEllipse(QRectF(4, 5.8, 16, 12.4));
            break;
        case Icon::WbArrow:
            painter->drawLine(QPointF(5.2, 18.8), QPointF(18.5, 5.5));
            painter->drawLine(QPointF(11.5, 5.5), QPointF(18.5, 5.5));
            painter->drawLine(QPointF(18.5, 5.5), QPointF(18.5, 12.5));
            break;
        case Icon::WbText:
            painter->drawLine(QPointF(5.5, 6), QPointF(18.5, 6));
            painter->drawLine(QPointF(5.5, 6), QPointF(5.5, 8));
            painter->drawLine(QPointF(18.5, 6), QPointF(18.5, 8));
            painter->drawLine(QPointF(12, 6), QPointF(12, 18.5));
            painter->drawLine(QPointF(9, 18.5), QPointF(15, 18.5));
            break;
        case Icon::WbEraser: {
            QPainterPath p;
            p.moveTo(13.5, 4.5);
            p.lineTo(20, 11);
            p.lineTo(11.8, 19.2);
            p.lineTo(6.2, 19.2);
            p.lineTo(4, 17);
            p.closeSubpath();
            painter->drawPath(p);
            painter->drawLine(QPointF(8.4, 9.6), QPointF(14.9, 16.1));
            break;
        }
        case Icon::WbLaser:
            painter->drawLine(QPointF(4.5, 19.5), QPointF(11.5, 12.5));
            painter->drawEllipse(QPointF(15, 9), 2.5, 2.5);
            painter->drawLine(QPointF(15, 3.5), QPointF(15, 5));
            painter->drawLine(QPointF(19, 9), QPointF(20.5, 9));
            painter->drawLine(QPointF(18.2, 5.8), QPointF(19.4, 4.6));
            break;
        case Icon::WbPan:
            painter->drawLine(QPointF(12, 3.5), QPointF(12, 20.5));
            painter->drawLine(QPointF(3.5, 12), QPointF(20.5, 12));
            painter->drawLine(QPointF(9.5, 6), QPointF(12, 3.5));
            painter->drawLine(QPointF(14.5, 6), QPointF(12, 3.5));
            painter->drawLine(QPointF(9.5, 18), QPointF(12, 20.5));
            painter->drawLine(QPointF(14.5, 18), QPointF(12, 20.5));
            painter->drawLine(QPointF(6, 9.5), QPointF(3.5, 12));
            painter->drawLine(QPointF(6, 14.5), QPointF(3.5, 12));
            painter->drawLine(QPointF(18, 9.5), QPointF(20.5, 12));
            painter->drawLine(QPointF(18, 14.5), QPointF(20.5, 12));
            break;
        case Icon::WbUndo: {
            QPainterPath arc;
            arc.moveTo(6.5, 9);
            arc.lineTo(14, 9);
            arc.cubicTo(18.5, 9, 19.5, 12.5, 19.5, 14.5);
            arc.cubicTo(19.5, 16.8, 17.5, 18.5, 14.5, 18.5);
            arc.lineTo(10.5, 18.5);
            painter->drawPath(arc);
            painter->drawLine(QPointF(9.5, 6), QPointF(6, 9));
            painter->drawLine(QPointF(9.5, 12), QPointF(6, 9));
            break;
        }
        case Icon::WbRedo: {
            QPainterPath arc;
            arc.moveTo(17.5, 9);
            arc.lineTo(10, 9);
            arc.cubicTo(5.5, 9, 4.5, 12.5, 4.5, 14.5);
            arc.cubicTo(4.5, 16.8, 6.5, 18.5, 9.5, 18.5);
            arc.lineTo(13.5, 18.5);
            painter->drawPath(arc);
            painter->drawLine(QPointF(14.5, 6), QPointF(18, 9));
            painter->drawLine(QPointF(14.5, 12), QPointF(18, 9));
            break;
        }
        case Icon::WbImage:
            painter->drawRoundedRect(QRectF(3.5, 4.5, 17, 15), 2, 2);
            painter->drawLine(QPointF(5.5, 16.5), QPointF(10, 11.5));
            painter->drawLine(QPointF(10, 11.5), QPointF(13.5, 15));
            painter->drawLine(QPointF(12.5, 14), QPointF(15.5, 11));
            painter->drawLine(QPointF(15.5, 11), QPointF(18.5, 16.5));
            painter->setBrush(color);
            painter->drawEllipse(QPointF(15.5, 8), 1.3, 1.3);
            painter->setBrush(Qt::NoBrush);
            break;
        case Icon::WbExport:
            painter->drawLine(QPointF(12, 4.5), QPointF(12, 14.5));
            painter->drawLine(QPointF(8.5, 8), QPointF(12, 4.5));
            painter->drawLine(QPointF(15.5, 8), QPointF(12, 4.5));
            painter->drawLine(QPointF(4.5, 15), QPointF(4.5, 19));
            painter->drawLine(QPointF(4.5, 19), QPointF(19.5, 19));
            painter->drawLine(QPointF(19.5, 19), QPointF(19.5, 15));
            break;
        case Icon::WbFit:
            painter->drawLine(QPointF(4.5, 8.5), QPointF(4.5, 4.5));
            painter->drawLine(QPointF(4.5, 4.5), QPointF(8.5, 4.5));
            painter->drawLine(QPointF(15.5, 4.5), QPointF(19.5, 4.5));
            painter->drawLine(QPointF(19.5, 4.5), QPointF(19.5, 8.5));
            painter->drawLine(QPointF(4.5, 15.5), QPointF(4.5, 19.5));
            painter->drawLine(QPointF(4.5, 19.5), QPointF(8.5, 19.5));
            painter->drawLine(QPointF(15.5, 19.5), QPointF(19.5, 19.5));
            painter->drawLine(QPointF(19.5, 19.5), QPointF(19.5, 15.5));
            painter->drawRoundedRect(QRectF(8.5, 8.5, 7, 7), 1, 1);
            break;
        case Icon::WbLock:
            painter->drawRoundedRect(QRectF(5.5, 10.8, 13, 9), 2, 2);
            painter->drawArc(QRectF(8, 4.2, 8, 10), 0, 180 * 16);
            break;
        case Icon::WbCursor: {
            QPainterPath cursor;
            cursor.moveTo(6.2, 4);
            cursor.lineTo(6.2, 17.5);
            cursor.lineTo(10, 14.2);
            cursor.lineTo(12.6, 19.5);
            cursor.lineTo(15, 18.4);
            cursor.lineTo(12.5, 13.1);
            cursor.lineTo(17.5, 12.8);
            cursor.closeSubpath();
            painter->drawPath(cursor);
            break;
        }
        case Icon::WbDragHandle:
            painter->setBrush(color);
            painter->setPen(Qt::NoPen);
            for (const qreal y : {7.0, 12.0, 17.0}) {
                painter->drawEllipse(QPointF(9, y), 1.35, 1.35);
                painter->drawEllipse(QPointF(15, y), 1.35, 1.35);
            }
            painter->setBrush(Qt::NoBrush);
            break;
        }
        painter->restore();
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap result(size);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        paint(&painter, QRect(QPoint(), size), mode, state);
        return result;
    }
private:
    Icon _kind;
    std::optional<ColorRole> _role;
};
} // namespace

QIcon icon(Icon kind) { return QIcon(new ThemeIconEngine(kind)); }
QIcon icon(Icon kind, ColorRole role) { return QIcon(new ThemeIconEngine(kind, role)); }

QIcon settingsButtonIcon(bool restartPending, qreal dpr) {
    if (!restartPending) {
        return icon(Icon::Settings, ColorRole::TextSecondary);
    }
    const int logical = 18;
    const qreal scale = std::max<qreal>(1.0, dpr);
    QPixmap pix(static_cast<int>(logical * scale), static_cast<int>(logical * scale));
    pix.setDevicePixelRatio(scale);
    pix.fill(Qt::transparent);

    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    const QPixmap base = icon(Icon::Settings, ColorRole::Accent).pixmap(QSize(16, 16));
    p.drawPixmap(1, 1, base);

    const QRectF badgeRect(logical - 6.5, 0.5, 6.0, 6.0);
    p.setBrush(color(ColorRole::Warning));
    p.setPen(QPen(color(ColorRole::Surface), 1.2));
    p.drawEllipse(badgeRect);
    return QIcon(pix);
}
} // namespace MeetingUI::AppTheme
