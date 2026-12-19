// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"
#include <QtCore/QCoreApplication>
#include "src/ui/action_card_widget.h"
#include "src/media/desktop_capture.h"
#include "styles/style_widgets.h"
#include <QtGui/QMouseEvent>
#include <QtGui/QHideEvent>
#include <QtGui/QFont>
#include <cmath>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {
constexpr int kCardSize = 120;
constexpr int kCardTop = 5;
constexpr int kTitleGap = 12;
constexpr int kBottomPadding = 8;

const QFont &CardTitleFont() {
	return MeetingUI::Style::fontFor(MeetingUI::Style::TypographyRole::Subtitle);
}
} // namespace

ActionCardWidget::ActionCardWidget(
	QWidget *parent,
	ActionCardType type,
	const QString &title,
	bool hasDropdown)
	: Ui::RpWidget(parent)
	, _type(type)
	, _title(title)
	, _hasDropdown(hasDropdown) {
	setMouseTracking(true);
	setAttribute(Qt::WA_OpaquePaintEvent, false);
	setAutoFillBackground(false);
	Style::setSurfaceRole(*this, Style::SurfaceRole::ContentTransparent);
	_accessibleButton = new QPushButton(this);
	const auto id = [type] {
		switch (type) {
		case ActionCardType::JoinMeeting: return "mainJoinMeeting";
		case ActionCardType::QuickMeeting: return "mainQuickMeeting";
		case ActionCardType::ScheduleMeeting: return "mainScheduleMeeting";
		case ActionCardType::ShareScreen: return "mainShareScreen";
		}
		return "mainAction";
	}();
	_accessibleButton->setObjectName(QString::fromLatin1(id));
	_accessibleButton->setAccessibleName(title);
	_accessibleButton->setFlat(true);
	_accessibleButton->setAttribute(Qt::WA_TransparentForMouseEvents);
	_accessibleButton->setAutoFillBackground(false);
	Style::setControlRole(*_accessibleButton, Style::ControlRole::Ghost);
	Style::setSizeVariant(*_accessibleButton, Style::SizeVariant::Compact);
	connect(_accessibleButton, &QPushButton::clicked, this, [this] {
		if (isEnabled()) _clicks.fire_copy(_type);
	});
#if defined(Q_OS_LINUX)
	if (_type == ActionCardType::ShareScreen && !livekit::DesktopCaptureSupported()) {
		const auto reason = QCoreApplication::translate("MeetingUI", "Screen sharing is not available on this platform yet.");
		setToolTip(reason);
		setAccessibleDescription(reason);
		_accessibleButton->setToolTip(reason);
		_accessibleButton->setAccessibleDescription(reason);
		setEnabled(false);
	}
#endif

	// Reuse TDeskTop's internal Ui::BoxShadow 9-slice Gaussian-blurred baked shadow
	_normalShadow = std::make_unique<Ui::BoxShadow>(style::BoxShadow{
		.blurRadius = 12,
		.offset = QPoint(0, 4),
		.opacity = 0.28,
	});

	_hoverShadow = std::make_unique<Ui::BoxShadow>(style::BoxShadow{
		.blurRadius = 18,
		.offset = QPoint(0, 7),
		.opacity = 0.42,
	});
}

void ActionCardWidget::changeEvent(QEvent *e) {
	if (e->type() == QEvent::EnabledChange) {
		_hovered = false;
		_pressed = false;
		update();
	}
	Ui::RpWidget::changeEvent(e);
}

void ActionCardWidget::resizeEvent(QResizeEvent *e) {
	Ui::RpWidget::resizeEvent(e);
	_accessibleButton->setGeometry(rect());
}

QSize ActionCardWidget::sizeHint() const {
	const int titleHeight = std::max(22, QFontMetrics(CardTitleFont()).height());
	const int titleWidth = QFontMetrics(CardTitleFont()).horizontalAdvance(_title) + 16;
	return QSize(std::max(kCardSize, titleWidth), kCardTop + kCardSize + kTitleGap + titleHeight + kBottomPadding);
}

int ActionCardWidget::heightForWidth(int width) const {
 const int textWidth = std::max(1, width - (_hasDropdown ? 18 : 0));
 const int textHeight = QFontMetrics(CardTitleFont()).boundingRect(
     QRect(0, 0, textWidth, 1000), Qt::TextWordWrap, _title).height();
 return kCardTop + std::min(width, kCardSize) + kTitleGap + std::max(22, textHeight) + kBottomPadding;
}

void ActionCardWidget::paintEvent(QPaintEvent *e) {
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	p.setRenderHint(QPainter::TextAntialiasing);
	p.setRenderHint(QPainter::SmoothPixmapTransform);

	const int w = width();
	const bool enabled = isEnabled();

	// Button card area (upper square card)
	const int cardSize = std::min(w, kCardSize);
	const float hp = enabled ? std::clamp(_hoverProgress, 0.0f, 1.0f) : 0.0f;
	const float pp = enabled ? std::clamp(_pressProgress, 0.0f, 1.0f) : 0.0f;
	const int cardY = kCardTop - static_cast<int>(std::lround(3.0f * hp)) + static_cast<int>(std::lround(1.5f * pp));
	_cardRect = QRect((w - cardSize) / 2, cardY, cardSize, cardSize);

	// 1. Render 9-slice antialiased shadow using TDeskTop native Ui::BoxShadow
	if (enabled) {
		if (_normalShadow && hp < 1.0f) {
			_normalShadow->paint(p, _cardRect, 20, _normalShadow->opacity() * (1.0 - hp));
		}
		if (_hoverShadow && hp > 0.0f) {
			_hoverShadow->paint(p, _cardRect, 20, _hoverShadow->opacity() * hp);
		}
	}

	// 2. Draw card body (sky-blue gradient + 20px rounded corners)
	p.save();
	QLinearGradient grad(_cardRect.topLeft(), _cardRect.bottomLeft());
	if (!enabled) {
		grad.setColorAt(0.0, Theme::color(Theme::ColorRole::SurfaceAlt));
		grad.setColorAt(1.0, Theme::color(Theme::ColorRole::SurfaceAlt));
	} else if (_pressed) {
		grad.setColorAt(0.0, Theme::color(Theme::ColorRole::AccentPressed).darker(105));
		grad.setColorAt(1.0, Theme::color(Theme::ColorRole::AccentPressed));
	} else if (_hovered) {
		grad.setColorAt(0.0, Theme::color(Theme::ColorRole::AccentHover).lighter(105));
		grad.setColorAt(1.0, Theme::color(Theme::ColorRole::AccentHover));
	} else {
		grad.setColorAt(0.0, Theme::color(Theme::ColorRole::Accent).lighter(105));
		grad.setColorAt(1.0, Theme::color(Theme::ColorRole::Accent).darker(105));
	}

	auto border = Theme::color(enabled ? Theme::ColorRole::OnAccent : Theme::ColorRole::Border);
	if (enabled) border.setAlpha(_hovered ? 90 : 50);
	p.setPen(QPen(border, 1.0));
	p.setBrush(grad);
	p.drawRoundedRect(_cardRect, 20, 20);

	// Draw large centered card icon
	drawCardIcon(p, _cardRect);
	if (!enabled) {
		p.setFont(Style::fontFor(Style::TypographyRole::Caption));
		p.setPen(Theme::color(Theme::ColorRole::TextMuted));
		p.drawText(_cardRect.adjusted(4, _cardRect.height() * 2 / 3, -4, -8),
			Qt::AlignCenter | Qt::TextWordWrap, QCoreApplication::translate("MeetingUI", "Not available"));
	}
	p.restore();

	// Draw title text below
	const QFont font = CardTitleFont();
	p.setFont(font);
	p.setPen(Theme::color(enabled ? Theme::ColorRole::Text : Theme::ColorRole::TextMuted));

	const int textTop = kCardTop + cardSize + kTitleGap;
	const int titleHeight = std::max(22, height() - textTop - kBottomPadding);
	QRect textRect(0, textTop, w, titleHeight);

	if (_hasDropdown) {
		// Compute centered layout including the small dropdown arrow
		QFontMetrics fm(font);
		const int textW = std::min(fm.horizontalAdvance(_title), std::max(1, w - 18));
		const int totalW = textW + 14;
		const int startX = (w - totalW) / 2;

		p.drawText(QRect(startX, textTop, textW, titleHeight), Qt::AlignCenter | Qt::TextWordWrap, _title);

		// Draw small dropdown arrow
		p.save();
		p.setPen(QPen(Theme::color(Theme::ColorRole::TextSecondary), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		const int arrowX = startX + textW + 6;
		const int arrowY = textRect.center().y() - 2;
		QPainterPath arrowPath;
		arrowPath.moveTo(arrowX, arrowY);
		arrowPath.lineTo(arrowX + 4, arrowY + 4);
		arrowPath.lineTo(arrowX + 8, arrowY);
		p.drawPath(arrowPath);
		_dropdownRect = QRect(arrowX - 4, textTop, 18, titleHeight);
		p.restore();
	} else {
		p.drawText(textRect, Qt::AlignCenter | Qt::TextWordWrap, _title);
		_dropdownRect = QRect();
	}
}

void ActionCardWidget::drawCardIcon(QPainter &p, const QRect &r) {
	p.save();
	p.setRenderHint(QPainter::Antialiasing);

	const int cx = r.center().x();
	const int cy = r.center().y() - (isEnabled() ? 0 : 12);
	const auto iconColor = Theme::color(isEnabled() ? Theme::ColorRole::OnAccent : Theme::ColorRole::TextMuted);

	p.setPen(QPen(iconColor, 6.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	p.setBrush(Qt::NoBrush);

	if (_type == ActionCardType::JoinMeeting) {
		// Bold white plus sign (+)
		const int len = 16;
		p.drawLine(cx - len, cy, cx + len, cy);
		p.drawLine(cx, cy - len, cx, cy + len);
	} else if (_type == ActionCardType::QuickMeeting) {
		// Dynamic white lightning bolt
		p.setPen(Qt::NoPen);
		p.setBrush(iconColor);

		QPainterPath path;
		path.moveTo(cx + 4, cy - 22);
		path.lineTo(cx - 14, cy + 2);
		path.lineTo(cx - 1, cy + 2);
		path.lineTo(cx - 6, cy + 22);
		path.lineTo(cx + 14, cy - 2);
		path.lineTo(cx + 1, cy - 2);
		path.closeSubpath();
		p.drawPath(path);
	} else if (_type == ActionCardType::ScheduleMeeting) {
		// Rounded shield checkmark / large check
		p.setPen(QPen(iconColor, 6.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.setBrush(Qt::NoBrush);

		QPainterPath path;
		path.moveTo(cx - 14, cy);
		path.lineTo(cx - 4, cy + 10);
		path.lineTo(cx + 14, cy - 10);
		p.drawPath(path);
	} else if (_type == ActionCardType::ShareScreen) {
		// Dual-window screen share icon
		p.setPen(QPen(iconColor, 4.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.setBrush(Qt::NoBrush);

		// Back screen
		QRect backScreen(cx - 14, cy - 14, 20, 16);
		p.drawRoundedRect(backScreen, 3, 3);

		// Front primary screen (filled with white border)
		p.setBrush(Theme::color(isEnabled() ? Theme::ColorRole::Accent : Theme::ColorRole::SurfaceAlt));
		QRect frontScreen(cx - 6, cy - 6, 22, 18);
		p.drawRoundedRect(frontScreen, 3, 3);

		// Stand base
		p.drawLine(cx + 5, cy + 12, cx + 5, cy + 16);
		p.drawLine(cx, cy + 16, cx + 10, cy + 16);
	}

	p.restore();
}

void ActionCardWidget::mouseMoveEvent(QMouseEvent *e) {
	update();
}

void ActionCardWidget::mousePressEvent(QMouseEvent *e) {
	if (!isEnabled()) return;
	if (e->button() == Qt::LeftButton) {
		_pressed = true;
		if (!AppTheme::animationsEnabled()) {
			_pressAnim.stop();
			_pressProgress = 1.0f;
			update();
			return;
		}
		_pressAnim.start([this] {
			_pressProgress = static_cast<float>(_pressAnim.value(1.0));
			update();
		}, _pressProgress, 1.0, 80, anim::easeOutCubic);
	}
}

void ActionCardWidget::mouseReleaseEvent(QMouseEvent *e) {
	if (!isEnabled()) return;
	if (_pressed) {
		_pressed = false;
		if (!AppTheme::animationsEnabled()) {
			_pressAnim.stop();
			_pressProgress = 0.0f;
			update();
		} else {
			_pressAnim.start([this] {
				_pressProgress = static_cast<float>(_pressAnim.value(0.0));
				update();
			}, _pressProgress, 0.0, 80, anim::easeOutCubic);
		}
		if (_cardRect.contains(e->pos()) || rect().contains(e->pos())) {
			if (_hasDropdown && _dropdownRect.contains(e->pos())) {
				_dropdownClicks.fire_copy(_type);
			} else {
				_clicks.fire_copy(_type);
			}
		}
	}
}

void ActionCardWidget::enterEventHook(QEnterEvent *e) {
	if (!isEnabled()) return;
	_hovered = true;
	if (!AppTheme::animationsEnabled()) {
		_hoverAnim.stop();
		_hoverProgress = 1.0f;
		update();
		return;
	}
	_hoverAnim.start([this] {
		_hoverProgress = static_cast<float>(_hoverAnim.value(1.0));
		update();
	}, _hoverProgress, 1.0, 140, anim::easeOutCubic);
}

void ActionCardWidget::leaveEventHook(QEvent *e) {
	_hovered = false;
	_pressed = false;
	if (!AppTheme::animationsEnabled()) {
		_hoverAnim.stop();
		_pressAnim.stop();
		_hoverProgress = 0.0f;
		_pressProgress = 0.0f;
		update();
		return;
	}
	_hoverAnim.start([this] {
		_hoverProgress = static_cast<float>(_hoverAnim.value(0.0));
		update();
	}, _hoverProgress, 0.0, 140, anim::easeOutCubic);
	if (_pressProgress > 0.0f || _pressAnim.animating()) {
		_pressAnim.start([this] {
			_pressProgress = static_cast<float>(_pressAnim.value(0.0));
			update();
		}, _pressProgress, 0.0, 80, anim::easeOutCubic);
	}
}

void ActionCardWidget::hideEvent(QHideEvent *e) {
	_hoverAnim.stop();
	_pressAnim.stop();
	_hovered = false;
	_pressed = false;
	_hoverProgress = 0.0f;
	_pressProgress = 0.0f;
	Ui::RpWidget::hideEvent(e);
}

// ----------------------------------------------------
// ActionGridContainer container
// ----------------------------------------------------

ActionGridContainer::ActionGridContainer(QWidget *parent)
	: Ui::RpWidget(parent) {
	setAutoFillBackground(false);
	Style::setSurfaceRole(*this, Style::SurfaceRole::ContentTransparent);
	_joinCard = new ActionCardWidget(this, ActionCardType::JoinMeeting, QCoreApplication::translate("MeetingUI", "Join Meeting"), false);
	_quickCard = new ActionCardWidget(this, ActionCardType::QuickMeeting, QCoreApplication::translate("MeetingUI", "Start Meeting"), false);
	_scheduleCard = new ActionCardWidget(this, ActionCardType::ScheduleMeeting, QCoreApplication::translate("MeetingUI", "Schedule Meeting"), false);
	_shareCard = new ActionCardWidget(this, ActionCardType::ShareScreen, QCoreApplication::translate("MeetingUI", "Share Screen"), false);

	_joinCard->clicked() | rpl::on_next([this](ActionCardType t) { _cardClicks.fire_copy(t); }, lifetime());
	_quickCard->clicked() | rpl::on_next([this](ActionCardType t) { _cardClicks.fire_copy(t); }, lifetime());
	_scheduleCard->clicked() | rpl::on_next([this](ActionCardType t) { _cardClicks.fire_copy(t); }, lifetime());
	_shareCard->clicked() | rpl::on_next([this](ActionCardType t) { _cardClicks.fire_copy(t); }, lifetime());
}

void ActionGridContainer::resizeEvent(QResizeEvent *e) {
	const int w = width();
	const int h = height();

	const int desiredCardW = std::max({ _joinCard->sizeHint().width(), _quickCard->sizeHint().width(),
		_scheduleCard->sizeHint().width(), _shareCard->sizeHint().width() });
	const int cardW = std::max(1, std::min(desiredCardW, (w - 48) / 2));
	const int cardH = std::max({ _joinCard->heightForWidth(cardW), _quickCard->heightForWidth(cardW),
		_scheduleCard->heightForWidth(cardW), _shareCard->heightForWidth(cardW) });
	const int gapX = 24;
	const int gapY = 24;

	const int totalGridW = cardW * 2 + gapX;
	const int totalGridH = cardH * 2 + gapY;

	const int startX = std::max(12, (w - totalGridW) / 2);
	const int startY = std::max(12, (h - totalGridH) / 2);

	_joinCard->setGeometry(startX, startY, cardW, cardH);
	_quickCard->setGeometry(startX + cardW + gapX, startY, cardW, cardH);
	_scheduleCard->setGeometry(startX, startY + cardH + gapY, cardW, cardH);
	_shareCard->setGeometry(startX + cardW + gapX, startY + cardH + gapY, cardW, cardH);
}

} // namespace MeetingUI
