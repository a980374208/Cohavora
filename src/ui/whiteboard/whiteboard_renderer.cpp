// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "whiteboard_renderer.h"
#include <QtGui/QPainter>
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace MeetingUI::WhiteboardRendering {
namespace wb = livekit::whiteboard;
namespace {

constexpr double kPi = 3.14159265358979323846;

inline double PointToSegmentDistSq(QPointF p, QPointF a, QPointF b) noexcept {
    const double abx = b.x() - a.x();
    const double aby = b.y() - a.y();
    const double apx = p.x() - a.x();
    const double apy = p.y() - a.y();
    const double ab_len_sq = abx * abx + aby * aby;
    if (ab_len_sq <= 1e-12) {
        return apx * apx + apy * apy;
    }
    const double t = std::clamp((apx * abx + apy * aby) / ab_len_sq, 0.0, 1.0);
    const double dx = apx - t * abx;
    const double dy = apy - t * aby;
    return dx * dx + dy * dy;
}

void SimplifyPolylineRdp(
    const std::vector<wb::Point>& src,
    double epsilon_sq,
    std::vector<QPointF>& out) {
    const std::size_t n = src.size();
    out.clear();
    if (n == 0) {
        return;
    }
    if (n <= 8) {
        out.reserve(n);
        for (const auto& p : src) {
            out.emplace_back(p.x, p.y);
        }
        return;
    }
    std::vector<uint8_t> keep(n, 0);
    keep[0] = 1;
    keep[n - 1] = 1;
    std::vector<std::pair<std::size_t, std::size_t>> stack;
    stack.reserve(32);
    stack.emplace_back(0, n - 1);
    while (!stack.empty()) {
        const auto [lo, hi] = stack.back();
        stack.pop_back();
        if (hi <= lo + 1) {
            continue;
        }
        const QPointF a(src[lo].x, src[lo].y);
        const QPointF b(src[hi].x, src[hi].y);
        double max_d2 = -1.0;
        std::size_t split = lo;
        for (std::size_t i = lo + 1; i < hi; ++i) {
            const double d2 = PointToSegmentDistSq(QPointF(src[i].x, src[i].y), a, b);
            if (d2 > max_d2) {
                max_d2 = d2;
                split = i;
            }
        }
        if (max_d2 > epsilon_sq) {
            keep[split] = 1;
            stack.emplace_back(lo, split);
            stack.emplace_back(split, hi);
        }
    }
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        if (keep[i]) {
            out.emplace_back(src[i].x, src[i].y);
        }
    }
}

} // namespace

Item compile(const wb::Object &object) {
    Item item;
    item.id = object.id;
    item.kind = object.kind;
    item.color = QColor::fromRgb(object.color);
    item.width = object.width;
    item.fontSize = object.fontSize;
    item.text = QString::fromUtf8(object.text.data(), static_cast<int>(object.text.size()));
    if (object.points.empty()) return item;
    const QPointF first(object.points.front().x, object.points.front().y);
    const QPointF last(object.points.back().x, object.points.back().y);
    const QRectF box = QRectF(first, last).normalized();
    switch (object.kind) {
    case wb::ObjectKind::Pen:
    case wb::ObjectKind::Highlighter:
        item.path.moveTo(first);
        for (const auto &p : object.points) item.path.lineTo(p.x, p.y);
        // A tap should create a visible round dot and remain erasable.
        if (item.path.boundingRect().isEmpty() && object.points.size() == 1)
            item.path.lineTo(first + QPointF(0.01, 0));
        SimplifyPolylineRdp(object.points, 0.25 * 0.25, item.hitPoints);
        break;
    case wb::ObjectKind::Rectangle:
        item.path.addRect(box);
        item.hitPoints = {box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft(), box.topLeft()};
        break;
    case wb::ObjectKind::Ellipse: {
        item.path.addEllipse(box);
        constexpr int kSegments = 32;
        item.hitPoints.reserve(kSegments + 1);
        const QPointF center = box.center();
        const double rx = box.width() * 0.5;
        const double ry = box.height() * 0.5;
        for (int i = 0; i <= kSegments; ++i) {
            const double ang = (2.0 * kPi * i) / kSegments;
            item.hitPoints.emplace_back(center.x() + rx * std::cos(ang),
                                        center.y() + ry * std::sin(ang));
        }
        break;
    }
    case wb::ObjectKind::Text: item.textRect = box; break;
    case wb::ObjectKind::Arrow: {
        item.path.moveTo(first);
        item.path.lineTo(last);
        item.hitPoints = {first, last};
        const double length = std::hypot(last.x() - first.x(), last.y() - first.y());
        if (length > 0) {
            const auto direction = (last - first) / length;
            const auto normal = QPointF(-direction.y(), direction.x());
            const auto head = std::min(length * 0.4, std::max(16.0, object.width * 4));
            const QPointF wingA = last - direction * head + normal * head * 0.5;
            const QPointF wingB = last - direction * head - normal * head * 0.5;
            item.path.moveTo(wingA);
            item.path.lineTo(last);
            item.path.lineTo(wingB);
            item.arrowWingA = wingA;
            item.arrowWingB = wingB;
            item.hasArrowHead = true;
        }
        break;
    }
    case wb::ObjectKind::Line:
        item.path.moveTo(first);
        item.path.lineTo(last);
        item.hitPoints = {first, last};
        break;
    }
    const double margin = item.width / 2 + 2;
    item.bounds = (object.kind == wb::ObjectKind::Text ? box : item.path.boundingRect())
        .adjusted(-margin, -margin, margin, margin);
    return item;
}

void draw(QPainter &painter, const Item &item) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    if (item.kind == wb::ObjectKind::Highlighter) painter.setOpacity(0.28);
    painter.setPen(QPen(item.color, item.width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    if (item.kind == wb::ObjectKind::Text) {
        QFont font(QStringLiteral("Microsoft YaHei"));
        font.setPixelSize(qRound(item.fontSize));
        painter.setFont(font);
        painter.setClipRect(item.textRect, Qt::IntersectClip);
        painter.drawText(item.textRect, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, item.text);
    } else {
        painter.drawPath(item.path);
    }
    painter.restore();
}

bool hit(const Item &item, QPointF point, double tolerance) {
    if (point.x() < item.bounds.left() - tolerance ||
        point.x() > item.bounds.right() + tolerance ||
        point.y() < item.bounds.top() - tolerance ||
        point.y() > item.bounds.bottom() + tolerance) {
        return false;
    }
    if (item.kind == wb::ObjectKind::Text) {
        return item.textRect.contains(point);
    }
    const std::size_t n = item.hitPoints.size();
    if (n == 0) {
        return false;
    }
    const double radius = item.width * 0.5 + tolerance;
    const double radius_sq = radius * radius;
    if (n == 1) {
        const double dx = point.x() - item.hitPoints[0].x();
        const double dy = point.y() - item.hitPoints[0].y();
        return (dx * dx + dy * dy) <= radius_sq;
    }
    for (std::size_t i = 1; i < n; ++i) {
        if (PointToSegmentDistSq(point, item.hitPoints[i - 1], item.hitPoints[i]) <= radius_sq) {
            return true;
        }
    }
    if (item.hasArrowHead) {
        const QPointF tip = item.hitPoints.back();
        if (PointToSegmentDistSq(point, item.arrowWingA, tip) <= radius_sq ||
            PointToSegmentDistSq(point, tip, item.arrowWingB) <= radius_sq) {
            return true;
        }
    }
    return false;
}

QImage renderPage(const wb::Page &page, const QImage &background, bool transparent) {
    if (!std::isfinite(page.width) || !std::isfinite(page.height) || page.width < 1 || page.height < 1 ||
        page.width > 4096 || page.height > 4096) return {};
    QImage image(QSize(qRound(page.width), qRound(page.height)), QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) return {};
    image.fill(transparent ? Qt::transparent : Qt::white);
    QPainter painter(&image);
    painter.setClipRect(QRectF(0, 0, page.width, page.height));
    if (!transparent && !page.backgroundAssetId.empty() && !background.isNull()) {
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(QRectF(0, 0, page.width, page.height), background);
    }
    for (const auto &object : page.objects) draw(painter, compile(object));
    return image;
}
} // namespace MeetingUI::WhiteboardRendering
