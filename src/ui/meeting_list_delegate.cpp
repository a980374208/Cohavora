// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/visual_mode.h"
#include "src/ui/app_theme.h"
#include <QtCore/QCoreApplication>
#include "src/ui/meeting_list_delegate.h"

#include "src/ui/meeting_list_model.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtGui/QPainter>
#include <QtWidgets/QApplication>
#include <algorithm>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

MeetingListDelegate::MeetingListDelegate(bool compact, QObject *parent)
	: QStyledItemDelegate(parent)
	, _compact(compact) {
}

QSize MeetingListDelegate::sizeHint(
		const QStyleOptionViewItem &option,
		const QModelIndex &index) const {
	const auto headerHeight = index.data(MeetingShowDateHeaderRole).toBool() ? 27 : 5;
	return QSize(option.rect.width(), headerHeight + (_compact ? 62 : 72));
}

void MeetingListDelegate::paint(
		QPainter *painter,
		const QStyleOptionViewItem &option,
		const QModelIndex &index) const {
	painter->save();
	painter->setRenderHint(QPainter::Antialiasing);
	painter->setRenderHint(QPainter::TextAntialiasing);

	auto content = option.rect.adjusted(4, 0, -4, -4);
	if (index.data(MeetingShowDateHeaderRole).toBool()) {
		painter->setFont(Style::fontFor(Style::TypographyRole::Caption));
		painter->setPen(Theme::color(Theme::ColorRole::TextSecondary));
		painter->drawText(
			QRect(content.left() + 4, content.top(), content.width() - 8, 22),
			Qt::AlignLeft | Qt::AlignVCenter,
			index.data(MeetingDateGroupRole).toString());
		content.setTop(content.top() + 27);
	} else {
		content.setTop(content.top() + 5);
	}

	const bool selected = option.state.testFlag(QStyle::State_Selected);
	const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
	const bool focused = option.state.testFlag(QStyle::State_HasFocus);
	const auto status = index.data(MeetingStatusRole).toString();
	const bool inProgress = status == QCoreApplication::translate("MeetingUI", "In Progress");
	const Style::GlassPalette gp = Style::resolveGlassPalette();
	const qreal radius = _compact ? 9.0 : 7.0;

	if (selected) {
		Style::Primitives::drawPillSelection(
			*painter, QRectF(content), radius,
			Theme::color(Theme::ColorRole::AccentSoft),
			Theme::color(Theme::ColorRole::Accent));
	} else {
		const QColor fill = hovered
			? Theme::color(Theme::ColorRole::Hover)
			: ((_compact && inProgress) ? Theme::color(Theme::ColorRole::AccentSoft) : gp.card);
		const QColor border = (_compact && inProgress)
			? Theme::color(Theme::ColorRole::Accent)
			: gp.border;
		Style::Primitives::drawGlassSurface(
			*painter, QRectF(content), radius, fill, border, gp.highlightInner);
	}
	if (focused) {
		Style::Primitives::drawFocusRing(
			*painter, QRectF(content), radius,
			Theme::color(Theme::ColorRole::Accent), 0.72);
	}

	const auto title = index.data(MeetingTitleRole).toString();
	const auto creator = index.data(MeetingCreatorRole).toString();

	const int left = content.left() + 13;
	const int right = content.right() - 13;
	painter->setFont(Style::fontFor(Style::TypographyRole::Subtitle));
	painter->setPen(Theme::color(Theme::ColorRole::Accent));
	painter->drawText(
		QRect(left, content.top() + 8, 52, 23),
		Qt::AlignLeft | Qt::AlignVCenter,
		index.data(MeetingTimeDisplayRole).toString());

	const bool isInvited = index.data(MeetingIsInvitedRole).toBool();
	const QString statusBadge = isInvited
		? QCoreApplication::translate("MeetingUI", "Invited · %1").arg(status)
		: status;
	const QFont &badgeFont = Style::fontFor(Style::TypographyRole::Caption);
	const QFontMetrics badgeFm(badgeFont);
	const int badgeWidth = std::clamp(badgeFm.horizontalAdvance(statusBadge) + 16, 48, 128);
	const QRectF badgeRect(right - badgeWidth, content.top() + 9, badgeWidth, 21);
	QColor badgeBg = Theme::color(Theme::ColorRole::SurfaceAlt);
	QColor badgeFg = Theme::color(Theme::ColorRole::TextSecondary);
	if (inProgress) {
		badgeBg = Theme::color(Theme::ColorRole::Success);
		badgeBg.setAlpha(36);
		badgeFg = Theme::color(Theme::ColorRole::Success);
	} else if (isInvited) {
		badgeBg = Theme::color(Theme::ColorRole::AccentSoft);
		badgeFg = Theme::color(Theme::ColorRole::Accent);
	}
	Style::Primitives::drawBadge(
		*painter, badgeRect,
		badgeFm.elidedText(statusBadge, Qt::ElideRight, std::max(16, badgeWidth - 10)),
		badgeBg, badgeFg);

	painter->setFont(Style::fontFor(Style::TypographyRole::Subtitle));
	painter->setPen(Theme::color(Theme::ColorRole::Text));
	const int titleWidth = std::max(40, right - left - 60 - badgeWidth - 8);
	painter->drawText(
		QRect(left + 60, content.top() + 8, titleWidth, 23),
		Qt::AlignLeft | Qt::AlignVCenter,
		painter->fontMetrics().elidedText(title, Qt::ElideRight, titleWidth));

	painter->setFont(Style::fontFor(Style::TypographyRole::Caption));
	auto subtitle = creator.trimmed().isEmpty()
		? QCoreApplication::translate("MeetingUI", "Meeting ID %1").arg(index.data(MeetingIdRole).toString())
		: QCoreApplication::translate("MeetingUI", "%1 · Meeting ID %2").arg(creator, index.data(MeetingIdRole).toString());
	const auto repeat = index.data(MeetingRepeatRole).toString();
	if (repeat != QCoreApplication::translate("MeetingUI", "Does Not Repeat")) {
		subtitle += QString::fromUtf8(" · %1").arg(repeat);
	}
	painter->setPen(Theme::color(Theme::ColorRole::TextMuted));
	painter->drawText(
		QRect(left + 60, content.top() + 34, right - left - 60, 20),
		Qt::AlignLeft | Qt::AlignVCenter,
		painter->fontMetrics().elidedText(subtitle, Qt::ElideRight, right - left - 60));

	painter->restore();
}

} // namespace MeetingUI
