// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"
#include <QtCore/QCoreApplication>
#include "src/ui/sidebar_widget.h"
#include "src/net/session_manager.h"
#include <QtGui/QMouseEvent>
#include <QtGui/QResizeEvent>
#include <QtGui/QHideEvent>
#include <QtGui/QFont>
#include <cmath>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

SidebarWidget::SidebarWidget(QWidget *parent)
	: Ui::RpWidget(parent) {
	setMouseTracking(true);
	setAttribute(Qt::WA_OpaquePaintEvent, false);
	setAutoFillBackground(false);
	Style::setSurfaceRole(*this, Style::SurfaceRole::Sidebar);
	_accessibleAvatar = new QPushButton(this);
	_accessibleAvatar->setObjectName(QStringLiteral("mainAccountMenu"));
	_accessibleAvatar->setAccessibleName(QCoreApplication::translate("MeetingUI", "Account menu"));
	_accessibleAvatar->setFlat(true);
	_accessibleAvatar->setAttribute(Qt::WA_TransparentForMouseEvents);
	_accessibleAvatar->setAutoFillBackground(false);
	Style::setControlRole(*_accessibleAvatar, Style::ControlRole::Ghost);
	Style::setSizeVariant(*_accessibleAvatar, Style::SizeVariant::Compact);
	connect(_accessibleAvatar, &QPushButton::clicked, this, [this] { _avatarClicks.fire({}); });
	_accessibleSettings = new QPushButton(this);
	_accessibleSettings->setObjectName(QStringLiteral("mainSettings"));
	_accessibleSettings->setAccessibleName(QCoreApplication::translate("MeetingUI", "Settings"));
	_accessibleSettings->setToolTip(QCoreApplication::translate("MeetingUI", "Settings"));
	_accessibleSettings->setFlat(true);
	_accessibleSettings->setAttribute(Qt::WA_TransparentForMouseEvents);
	_accessibleSettings->setAutoFillBackground(false);
	Style::setControlRole(*_accessibleSettings, Style::ControlRole::Ghost);
	Style::setSizeVariant(*_accessibleSettings, Style::SizeVariant::Compact);
	connect(_accessibleSettings, &QPushButton::clicked, this, [this] {
		_bottomItemClicks.fire_copy(BottomItemType::Settings);
	});
	_accessibleCopilot = new QPushButton(this);
	_accessibleCopilot->setObjectName(QStringLiteral("mainCopilot"));
	_accessibleCopilot->setAccessibleName(QCoreApplication::translate("MeetingUI", "AI Copilot"));
	_accessibleCopilot->setToolTip(QCoreApplication::translate("MeetingUI", "AI Copilot"));
	_accessibleCopilot->setFlat(true);
	_accessibleCopilot->setAttribute(Qt::WA_TransparentForMouseEvents);
	_accessibleCopilot->setAutoFillBackground(false);
	Style::setControlRole(*_accessibleCopilot, Style::ControlRole::Ghost);
	Style::setSizeVariant(*_accessibleCopilot, Style::SizeVariant::Compact);
	connect(_accessibleCopilot, &QPushButton::clicked, this, [this] {
		_bottomItemClicks.fire_copy(BottomItemType::Copilot);
	});
}

void SidebarWidget::setActiveNav(NavItemType type) {
	if (_activeNav == type) {
		return;
	}
	const auto findItemRect = [&](NavItemType nav) -> QRect {
		for (const auto &item : _navItems) {
			if (item.type == nav) {
				return item.rect;
			}
		}
		return {};
	};
	const QRect oldRect = findItemRect(_activeNav);
	const QRect newRect = findItemRect(type);
	const double fromY = _activePillAnim.animating()
		? _activePillAnim.value(_activePillY >= 0.0 ? _activePillY : oldRect.y())
		: (!oldRect.isEmpty() ? oldRect.y() : newRect.y());
	_activeNav = type;
	_navChanges.fire_copy(_activeNav);
	if (AppTheme::animationsEnabled() && isVisible() && !newRect.isEmpty() && fromY >= 0.0 && std::abs(fromY - newRect.y()) > 0.5) {
		_activePillY = fromY;
		_activePillAnim.start([this] {
			update();
		}, fromY, static_cast<double>(newRect.y()), 160, anim::easeOutCubic);
	} else {
		_activePillAnim.stop();
		_activePillY = newRect.isEmpty() ? -1.0 : static_cast<double>(newRect.y());
		update();
	}
}

void SidebarWidget::setCopilotActive(bool active) {
	if (_copilotActive != active) {
		_copilotActive = active;
		update();
	}
}

void SidebarWidget::setCornerRadius(int radius) {
	if (_cornerRadius != radius) {
		_cornerRadius = radius;
		update();
	}
}

void SidebarWidget::updateLayout() {
	const int w = width();
	const int h = height();

	// Top avatar position
	const int avatarSize = 40;
	_avatarRect = QRect((w - avatarSize) / 2, 24, avatarSize, avatarSize);
	_accessibleAvatar->setGeometry(_avatarRect);

	// Middle navigation items
	_navItems.clear();
	const int navItemWidth = 56;
	const int navItemHeight = 56;
	const int navStartY = 84;
	const int navSpacing = 12;

	NavItem meetingNav;
	meetingNav.type = NavItemType::Meeting;
	meetingNav.text = QCoreApplication::translate("MeetingUI", "Meetings");
	meetingNav.rect = QRect((w - navItemWidth) / 2, navStartY, navItemWidth, navItemHeight);
	_navItems.push_back(meetingNav);

	NavItem contactsNav;
	contactsNav.type = NavItemType::Contacts;
	contactsNav.text = QCoreApplication::translate("MeetingUI", "Contacts");
	contactsNav.rect = QRect((w - navItemWidth) / 2, navStartY + (navItemHeight + navSpacing), navItemWidth, navItemHeight);
	_navItems.push_back(contactsNav);

	// Bottom utility items
	_bottomItems.clear();
	const int bottomItemSize = 36;
	const int bottomSpacing = 8;
	int bottomY = h - 20 - bottomItemSize;

	BottomItem userItem;
	userItem.type = BottomItemType::User;
	userItem.tooltip = QCoreApplication::translate("MeetingUI", "User Center");
	userItem.rect = QRect((w - bottomItemSize) / 2, bottomY, bottomItemSize, bottomItemSize);
	_bottomItems.push_back(userItem);

	bottomY -= (bottomItemSize + bottomSpacing);
	BottomItem settingsItem;
	settingsItem.type = BottomItemType::Settings;
	settingsItem.tooltip = QCoreApplication::translate("MeetingUI", "Settings");
	settingsItem.rect = QRect((w - bottomItemSize) / 2, bottomY, bottomItemSize, bottomItemSize);
	_bottomItems.push_back(settingsItem);
	_accessibleSettings->setGeometry(settingsItem.rect);

	bottomY -= (bottomItemSize + bottomSpacing);
	BottomItem copilotItem;
	copilotItem.type = BottomItemType::Copilot;
	copilotItem.tooltip = QCoreApplication::translate("MeetingUI", "AI Copilot");
	copilotItem.rect = QRect((w - bottomItemSize) / 2, bottomY, bottomItemSize, bottomItemSize);
	_bottomItems.push_back(copilotItem);
	_accessibleCopilot->setGeometry(copilotItem.rect);
}

QRect SidebarWidget::avatarHitRect() const {
	if (_avatarRect.isEmpty()) {
		return {};
	}
	// Include bottom-right online status badge outer ring (center avRect.right()-3, bottom()-3, radius 6px)
	return _avatarRect.adjusted(0, 0, 3, 3);
}

void SidebarWidget::resizeEvent(QResizeEvent *e) {
	Ui::RpWidget::resizeEvent(e);
	updateLayout();
}

void SidebarWidget::paintEvent(QPaintEvent *e) {
	updateLayout();

	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	p.setRenderHint(QPainter::TextAntialiasing);
	p.setRenderHint(QPainter::SmoothPixmapTransform);

	const int w = width();
	const int h = height();
	const auto gp = Style::resolveGlassPalette();

	// Background: smooth rounded top-left and bottom-left corners, square top-right and bottom-right corners flush with the right main workspace
	if (_cornerRadius > 0) {
		QPainterPath bgPath;
		bgPath.moveTo(w, 0);
		bgPath.lineTo(_cornerRadius, 0);
		bgPath.arcTo(0, 0, _cornerRadius * 2, _cornerRadius * 2, 90, 90);
		bgPath.lineTo(0, h - _cornerRadius);
		bgPath.arcTo(0, h - _cornerRadius * 2, _cornerRadius * 2, _cornerRadius * 2, 180, 90);
		bgPath.lineTo(w, h);
		bgPath.closeSubpath();
		p.fillPath(bgPath, gp.sidebar);
	} else {
		p.fillRect(rect(), gp.sidebar);
	}

	// Right-side divider
	p.setPen(gp.borderSubtle);
	p.drawLine(w - 1, 0, w - 1, h);

	// Draw avatar
	drawAvatar(p, _avatarRect);

	// Draw active sliding pill behind navigation items
	for (const auto &item : _navItems) {
		if (item.type == _activeNav && !item.rect.isEmpty()) {
			QRect pillRect = item.rect;
			if (_activePillAnim.animating()) {
				pillRect.moveTop(static_cast<int>(std::lround(_activePillAnim.value(item.rect.y()))));
			}
			p.setPen(Qt::NoPen);
			p.setBrush(Theme::color(Theme::ColorRole::AccentSoft));
			p.drawRoundedRect(pillRect, 8, 8);
			break;
		}
	}

	// Draw navigation items
	for (const auto &item : _navItems) {
		const bool isActive = (item.type == _activeNav);
		const bool isHovered = (_hoveredNav && *_hoveredNav == item.type);

		// Active pill is drawn above; draw hover fill for inactive hovered item
		if (!isActive && isHovered) {
			p.setPen(Qt::NoPen);
			p.setBrush(Theme::color(Theme::ColorRole::Hover));
			p.drawRoundedRect(item.rect, 8, 8);
		}

		// Icon area
		const QRect iconRect(item.rect.x() + (item.rect.width() - 24) / 2, item.rect.y() + 6, 24, 24);
		drawNavIcon(p, item.type, iconRect, isActive, isHovered);

		// Label text
		p.setFont(Style::fontFor(isActive ? Style::TypographyRole::BodyMedium : Style::TypographyRole::Caption));

		p.setPen(isActive ? Theme::color(Theme::ColorRole::Accent) : (isHovered ? Theme::color(Theme::ColorRole::Text) : Theme::color(Theme::ColorRole::TextSecondary)));
		p.drawText(QRect(item.rect.x(), item.rect.y() + 32, item.rect.width(), 20), Qt::AlignCenter, item.text);
	}

	// Draw bottom items
	for (const auto &bItem : _bottomItems) {
		const bool isHovered = (_hoveredBottom && *_hoveredBottom == bItem.type);
		const bool isActive = (bItem.type == BottomItemType::Copilot && _copilotActive);
		if (isActive) {
			p.setPen(Qt::NoPen);
			p.setBrush(Theme::color(Theme::ColorRole::AccentSoft));
			p.drawRoundedRect(bItem.rect, 6, 6);
		} else if (isHovered) {
			p.setPen(Qt::NoPen);
			p.setBrush(Theme::color(Theme::ColorRole::Hover));
			p.drawRoundedRect(bItem.rect, 6, 6);
		}
		drawBottomIcon(p, bItem.type, bItem.rect, isHovered || isActive);
	}
}

void SidebarWidget::drawAvatar(QPainter &p, const QRect &r) {
	p.save();
	p.setRenderHint(QPainter::Antialiasing);

	// Hover scale-up glow
	QRect avRect = r;
	if (_avatarHovered) {
		p.setPen(QPen(Theme::color(Theme::ColorRole::AccentSoft), 2));
	} else {
		p.setPen(QPen(Theme::color(Theme::ColorRole::Border), 1));
	}

	// Avatar outer circle
	p.setBrush(Theme::color(Theme::ColorRole::Surface));
	p.drawEllipse(avRect);

	// Avatar inner gradient circle
	QRect innerRect = avRect.adjusted(3, 3, -3, -3);
	QLinearGradient grad(innerRect.topLeft(), innerRect.bottomRight());
	grad.setColorAt(0.0, Theme::color(Theme::ColorRole::AccentSoft));
	grad.setColorAt(1.0, Theme::color(Theme::ColorRole::AccentSoft).darker(106));
	p.setPen(Qt::NoPen);
	p.setBrush(grad);
	p.drawEllipse(innerRect);

	// User avatar content
	auto &session = OpenMeeting::SessionManager::instance();
	bool isLogged = session.isLoggedIn();
	QString name = session.nickname();

	if (isLogged && !name.isEmpty()) {
		p.setFont(Style::fontFor(Style::TypographyRole::Subtitle));
		p.setPen(Theme::color(Theme::ColorRole::Accent));
		QString letter = name.left(1).toUpper();
		p.drawText(innerRect, Qt::AlignCenter, letter);
	} else {
		// Signed out: user silhouette icon
		p.setPen(Qt::NoPen);
		p.setBrush(Theme::color(Theme::ColorRole::Accent));
		// Head
		p.drawEllipse(innerRect.center().x() - 4, innerRect.top() + 7, 8, 8);
		// Body
		QPainterPath bodyPath;
		bodyPath.moveTo(innerRect.center().x() - 9, innerRect.bottom() - 3);
		bodyPath.cubicTo(innerRect.center().x() - 8, innerRect.center().y() + 4,
						 innerRect.center().x() + 8, innerRect.center().y() + 4,
						 innerRect.center().x() + 9, innerRect.bottom() - 3);
		bodyPath.closeSubpath();
		p.drawPath(bodyPath);
	}

	// Online status badge (bottom-right)
	const int badgeRadius = 5;
	const QPoint badgeCenter(avRect.right() - 3, avRect.bottom() - 3);
	// White outer ring
	p.setPen(Qt::NoPen);
	p.setBrush(Theme::color(Theme::ColorRole::Surface));
	p.drawEllipse(badgeCenter, badgeRadius + 1, badgeRadius + 1);
	// Status dot (green when signed in, gray when signed out)
	p.setBrush(Theme::color(isLogged ? Theme::ColorRole::Success : Theme::ColorRole::TextMuted));
	p.drawEllipse(badgeCenter, badgeRadius, badgeRadius);

	p.restore();
}

void SidebarWidget::drawNavIcon(QPainter &p, NavItemType type, const QRect &r, bool active, bool hovered) {
	p.save();
	p.setRenderHint(QPainter::Antialiasing);

	const QColor color = active ? Theme::color(Theme::ColorRole::Accent) : (hovered ? Theme::color(Theme::ColorRole::Text) : Theme::color(Theme::ColorRole::TextSecondary));
	p.setPen(QPen(color, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	p.setBrush(Qt::NoBrush);

	const int cx = r.center().x();
	const int cy = r.center().y();

	if (type == NavItemType::Meeting) {
		// Camera icon
		QRect camBody(cx - 9, cy - 6, 12, 12);
		p.drawRoundedRect(camBody, 2, 2);
		if (active) {
			p.setBrush(color);
			p.drawRoundedRect(camBody, 2, 2);
			p.setBrush(Qt::NoBrush);
		}
		QPainterPath camHead;
		camHead.moveTo(camBody.right(), cy - 2);
		camHead.lineTo(cx + 8, cy - 5);
		camHead.lineTo(cx + 8, cy + 5);
		camHead.lineTo(camBody.right(), cy + 2);
		camHead.closeSubpath();
		if (active) {
			p.fillPath(camHead, color);
		} else {
			p.drawPath(camHead);
		}
	} else if (type == NavItemType::Contacts) {
		// Contacts book icon
		QRect bookRect(cx - 7, cy - 8, 14, 16);
		p.drawRoundedRect(bookRect, 2, 2);
		p.drawLine(cx - 4, cy - 4, cx + 4, cy - 4);
		p.drawLine(cx - 4, cy, cx + 4, cy);
		p.drawLine(cx - 4, cy + 4, cx + 1, cy + 4);
	}

	p.restore();
}

void SidebarWidget::drawBottomIcon(QPainter &p, BottomItemType type, const QRect &r, bool hovered) {
	p.save();
	p.setRenderHint(QPainter::Antialiasing);

	const QColor color = hovered
		? (type == BottomItemType::Copilot ? Theme::color(Theme::ColorRole::Accent) : Theme::color(Theme::ColorRole::Text))
		: Theme::color(Theme::ColorRole::TextMuted);
	p.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	p.setBrush(Qt::NoBrush);

	const int cx = r.center().x();
	const int cy = r.center().y();

	if (type == BottomItemType::Settings) {
		// Settings gear icon
		p.drawEllipse(QPoint(cx, cy), 4, 4);
		for (int i = 0; i < 6; ++i) {
			const double rad = i * 3.14159265 / 3.0;
			const int x1 = cx + int(std::cos(rad) * 6);
			const int y1 = cy + int(std::sin(rad) * 6);
			const int x2 = cx + int(std::cos(rad) * 8);
			const int y2 = cy + int(std::sin(rad) * 8);
			p.drawLine(x1, y1, x2, y2);
		}
	} else if (type == BottomItemType::User) {
		// User-plus icon
		p.drawEllipse(cx - 3, cy - 6, 6, 6);
		QPainterPath bodyPath;
		bodyPath.moveTo(cx - 7, cy + 6);
		bodyPath.cubicTo(cx - 6, cy + 1, cx + 1, cy + 1, cx + 2, cy + 6);
		p.drawPath(bodyPath);
		// Plus sign
		p.drawLine(cx + 4, cy - 1, cx + 8, cy - 1);
		p.drawLine(cx + 6, cy - 3, cx + 6, cy + 1);
	} else if (type == BottomItemType::Copilot) {
		// AI Copilot four-point sparkle icon
		QPainterPath spark;
		spark.moveTo(cx - 1, cy - 8);
		spark.quadTo(cx - 1, cy - 1, cx + 6, cy - 1);
		spark.quadTo(cx - 1, cy - 1, cx - 1, cy + 6);
		spark.quadTo(cx - 1, cy - 1, cx - 8, cy - 1);
		spark.quadTo(cx - 1, cy - 1, cx - 1, cy - 8);
		p.drawPath(spark);
		p.drawEllipse(QPoint(cx + 5, cy - 6), 2, 2);
	}

	p.restore();
}

void SidebarWidget::mouseMoveEvent(QMouseEvent *e) {
	if (!(e->buttons() & Qt::LeftButton)) {
		_avatarPressed = false;
	}
	const QPoint pos = e->pos();

	const bool avHover = avatarHitRect().contains(pos);
	if (avHover != _avatarHovered) {
		_avatarHovered = avHover;
		update();
	}

	std::optional<NavItemType> newHoveredNav;
	for (const auto &item : _navItems) {
		if (item.rect.contains(pos)) {
			newHoveredNav = item.type;
			break;
		}
	}
	if (newHoveredNav != _hoveredNav) {
		_hoveredNav = newHoveredNav;
		update();
	}

	std::optional<BottomItemType> newHoveredBottom;
	for (const auto &item : _bottomItems) {
		if (item.rect.contains(pos)) {
			newHoveredBottom = item.type;
			break;
		}
	}
	if (newHoveredBottom != _hoveredBottom) {
		_hoveredBottom = newHoveredBottom;
		update();
	}
}

void SidebarWidget::mousePressEvent(QMouseEvent *e) {
	_avatarPressed = false;
	if (e->button() != Qt::LeftButton) {
		Ui::RpWidget::mousePressEvent(e);
		return;
	}
	const QPoint pos = e->pos();
	if (avatarHitRect().contains(pos)) {
		_avatarPressed = true;
		e->accept();
		return;
	}
	for (const auto &item : _navItems) {
		if (item.rect.contains(pos)) {
			setActiveNav(item.type);
			e->accept();
			return;
		}
	}
	for (const auto &item : _bottomItems) {
		if (item.rect.contains(pos)) {
			_bottomItemClicks.fire_copy(item.type);
			e->accept();
			return;
		}
	}
	Ui::RpWidget::mousePressEvent(e);
}

void SidebarWidget::mouseReleaseEvent(QMouseEvent *e) {
	const bool wasAvatarPressed = _avatarPressed;
	_avatarPressed = false;
	if (e->button() == Qt::LeftButton && wasAvatarPressed && avatarHitRect().contains(e->pos())) {
		_avatarClicks.fire({});
		e->accept();
		return;
	}
	Ui::RpWidget::mouseReleaseEvent(e);
}

void SidebarWidget::leaveEventHook(QEvent *e) {
	_avatarHovered = false;
	_hoveredNav = std::nullopt;
	_hoveredBottom = std::nullopt;
	update();
	Ui::RpWidget::leaveEventHook(e);
}

void SidebarWidget::hideEvent(QHideEvent *e) {
	_activePillAnim.stop();
	_avatarHovered = false;
	_hoveredNav = std::nullopt;
	_hoveredBottom = std::nullopt;
	Ui::RpWidget::hideEvent(e);
}

} // namespace MeetingUI
