// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/visual_mode.h"
#include "src/ui/app_theme.h"
#include "src/ui/frameless_dialog_frame.h"

#include <QtCore/QEasingCurve>
#include <QtCore/QVariantAnimation>
#include <QtGui/QGuiApplication>

#include <QtCore/QChildEvent>
#include <QtCore/QEvent>
#include <QtCore/QAbstractNativeEventFilter>
#include <QtCore/QFile>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QSettings>
#include <QtCore/QScopedValueRollback>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtCore/QVariant>
#include <QtGui/QCursor>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QPaintEvent>
#include <QtGui/QPainter>
#include <QtGui/QPalette>
#include <QtGui/QScreen>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QApplication>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QInputDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLayout>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QProgressDialog>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSizePolicy>
#include <QtWidgets/QStyle>
#include <QtWidgets/QWidget>
#include <algorithm>
#include <array>
#include <memory>
#include <utility>
#include <vector>

#if defined(Q_OS_LINUX)
#include "src/ui/linux_system_theme.h"
#endif

#if defined(Q_OS_WIN)
#include <dwmapi.h>
#include <windows.h>
#endif

namespace MeetingUI::AppTheme {
namespace {

constexpr auto kToneProperty = "meetingUiTone";
constexpr auto kRoleProperty = "meetingUiRole";
constexpr auto kInstalledProperty = "meetingUiThemeInstalled";
constexpr auto kMenuStyledToneProperty = "meetingUiMenuStyledTone";
constexpr auto kDialogStyledToneProperty = "meetingUiDialogStyledTone";
constexpr auto kCenteredProperty = "meetingUiCentered";
constexpr auto kAdaptiveSizedProperty = "meetingUiAdaptiveSized";
constexpr auto kSurfacePaletteProperty = "meetingUiSurfacePalette";
constexpr auto kComboPopupCleanupProperty = "meetingUiComboPopupCleanup";
constexpr auto kAutoChromeProperty = "meetingUiAutoChrome";
constexpr auto kNoAutoChromeProperty = "meetingUiNoAutoChrome";
constexpr int kAutoTitleBarHeight = 40;
constexpr auto kVisualModeSetting = "ui/visualEffectMode";
VisualMode currentMode = VisualMode::Nebula;
constexpr auto kThemeSetting = "ui/theme";

class ThemeRuntime;
QPointer<ThemeRuntime> runtime;

Tone currentTone() { return effectiveTheme() == Theme::Dark ? Tone::Dark : Tone::Light; }
bool installed() { return qApp && qApp->property(kInstalledProperty).toBool(); }
Tone resolvedTone(Tone tone) { return installed() ? currentTone() : tone; }

using Colors = std::array<const char *, 20>;
const Colors &themeColors(Theme theme) {
	static constexpr Colors light = {
		"#f5f7fa", "#ffffff", "#f0f2f5", "#e8edf4", "#dce3ed",
		"#1f2329", "#4e5969", "#667080", "#dfe3e8",
		"#0969da", "#0759b8", "#064b9d", "#eaf3ff", "#ffffff",
		"#15803d", "#b45309", "#d9363e", "#e9edf3", "#f8fafc", "#e9edf3",
	};
	static constexpr Colors dark = {
		"#171a20", "#242831", "#2b303a", "#353c49", "#404959",
		"#f3f4f6", "#bcc4d1", "#939dab", "#454f60",
		"#65b5ff", "#8ac8ff", "#3c9aee", "#213f5e", "#102338",
		"#65d494", "#f4c26a", "#ff8b94", "#121820", "#242d39", "#18212c",
	};
	static constexpr Colors teal = {
		"#eaf4f0", "#fbfffd", "#dfede7", "#d0e5dc", "#c1dcd0",
		"#183c32", "#42685b", "#586f65", "#bbd2c7",
		"#087f65", "#076e58", "#055b49", "#d9f1e7", "#ffffff",
		"#157541", "#a35d09", "#c4374d", "#d6e9e0", "#f2faf6", "#d6e9e0",
	};
	return theme == Theme::Dark ? dark : theme == Theme::Teal ? teal : light;
}

QPalette applicationPalette() {
	QPalette palette;
	const auto assign = [&](QPalette::ColorRole target, ColorRole source) {
		palette.setColor(QPalette::All, target, color(source));
	};
	assign(QPalette::Window, ColorRole::Window);
	assign(QPalette::WindowText, ColorRole::Text);
	assign(QPalette::Base, ColorRole::Surface);
	assign(QPalette::AlternateBase, ColorRole::SurfaceAlt);
	assign(QPalette::Text, ColorRole::Text);
	assign(QPalette::Button, ColorRole::SurfaceAlt);
	assign(QPalette::ButtonText, ColorRole::Text);
	assign(QPalette::Highlight, ColorRole::AccentSoft);
	assign(QPalette::HighlightedText, ColorRole::Accent);
	assign(QPalette::ToolTipBase, ColorRole::Surface);
	assign(QPalette::ToolTipText, ColorRole::Text);
	assign(QPalette::Link, ColorRole::Accent);
	assign(QPalette::LinkVisited, ColorRole::Success);
	assign(QPalette::Mid, ColorRole::Border);
	assign(QPalette::Dark, ColorRole::Border);
	assign(QPalette::Light, ColorRole::Surface);
	assign(QPalette::BrightText, ColorRole::Danger);
	for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText,
		QPalette::HighlightedText, QPalette::PlaceholderText}) {
		palette.setColor(QPalette::Disabled, role, color(ColorRole::TextMuted));
	}
	palette.setColor(QPalette::Active, QPalette::PlaceholderText, color(ColorRole::TextMuted));
	palette.setColor(QPalette::Inactive, QPalette::PlaceholderText, color(ColorRole::TextMuted));
	return palette;
}

QString renderSheet(QString sheet) {
	static constexpr std::array<const char *, 20> names = {
		"window", "surface", "surface-alt", "hover", "pressed",
		"text", "text-secondary", "text-muted", "border",
		"accent", "accent-hover", "accent-pressed", "accent-soft", "on-accent",
		"success", "warning", "danger", "stage", "tile", "letterbox",
	};
	for (size_t i = 0; i != names.size(); ++i) {
		sheet.replace(QStringLiteral("@%1@").arg(QString::fromLatin1(names[i])),
			color(static_cast<ColorRole>(i)).name());
	}
	for (const auto &entry : {std::pair{"success", ColorRole::Success},
		std::pair{"warning", ColorRole::Warning}, std::pair{"danger", ColorRole::Danger}}) {
		const auto foreground = color(entry.second);
		const auto background = color(ColorRole::Surface);
		const QColor soft((foreground.red()*12 + background.red()*88)/100,
			(foreground.green()*12 + background.green()*88)/100,
			(foreground.blue()*12 + background.blue()*88)/100);
		sheet.replace(QStringLiteral("@%1-soft@").arg(QString::fromLatin1(entry.first)), soft.name());
		sheet.replace(QStringLiteral("@%1-hover@").arg(QString::fromLatin1(entry.first)),
			effectiveTheme() == Theme::Dark ? foreground.lighter(112).name() : foreground.darker(110).name());
		sheet.replace(QStringLiteral("@%1-pressed@").arg(QString::fromLatin1(entry.first)),
			foreground.darker(115).name());
	}
	const auto rgba = [](const QColor &value) {
		return QStringLiteral("%1, %2, %3").arg(value.red()).arg(value.green()).arg(value.blue());
	};
	sheet.replace(QStringLiteral("@text-rgb@"), rgba(color(ColorRole::Text)));
	const auto surface = color(ColorRole::Surface);
	const auto accent = color(ColorRole::Accent);
	const int glassAlpha = currentMode == VisualMode::Simple ? 255 : surface.lightness() < 128 ? 140 : (accent.green() > accent.blue() ? 153 : 166);
	sheet.replace(QStringLiteral("@panel-glass@"), QStringLiteral("rgba(%1, %2)")
		.arg(rgba(surface)).arg(std::min(255, glassAlpha + 55)));
	sheet.replace(QStringLiteral("@schedule-glass@"),
		QStringLiteral("rgba(%1, %2)").arg(rgba(surface)).arg(glassAlpha));
	sheet.replace(QStringLiteral("@surface-rgb@"), rgba(color(ColorRole::Surface)));
	sheet.replace(QStringLiteral("@accent-rgb@"), rgba(color(ColorRole::Accent)));
	sheet.replace(QStringLiteral("@success-rgb@"), rgba(color(ColorRole::Success)));
	sheet.replace(QStringLiteral("@warning-rgb@"), rgba(color(ColorRole::Warning)));
	sheet.replace(QStringLiteral("@danger-rgb@"), rgba(color(ColorRole::Danger)));
	sheet.replace(QStringLiteral("@arrow-tone@"), effectiveTheme() == Theme::Dark
		? QStringLiteral("dark") : QStringLiteral("light"));
	return sheet;
}

std::optional<Theme> platformTheme() {
#if defined(Q_OS_WIN)
	QSettings settings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
		QSettings::NativeFormat);
	const auto value = settings.value(QStringLiteral("AppsUseLightTheme"));
	bool valid = false;
	const auto mode = value.toInt(&valid);
	if (valid && settings.status() == QSettings::NoError && (mode == 0 || mode == 1)) {
		return mode == 0 ? Theme::Dark : Theme::Light;
	}
#endif
	return std::nullopt;
}

const char *toneName(Tone tone) {
	return tone == Tone::Dark ? "dark" : "light";
}

Tone toneFromWidget(const QWidget *widget) {
	if (installed()) return currentTone();
	for (auto *current = widget; current; current = current->parentWidget()) {
		const auto value = current->property(kToneProperty).toByteArray();
		if (value == "dark") {
			return Tone::Dark;
		}
		if (value == "light") {
			return Tone::Light;
		}
	}
	return Tone::Light;
}

void refreshStyle(QWidget &widget) {
	if (auto *style = widget.style()) {
		style->unpolish(&widget);
		style->polish(&widget);
	}
	widget.update();
}

void ensureComboPopupStyleCleanup(QComboBox *combo) {
	if (!combo || combo->property(kComboPopupCleanupProperty).toBool()) {
		return;
	}
	combo->setProperty(kComboPopupCleanupProperty, true);
	QObject::connect(combo, &QObject::destroyed, [](QObject *object) {
		// Work around Qt 5.15 QStyleSheetStyle::initObject() skipping
		// QComboBoxPrivateContainer while its parent is a QComboBox with an
		// empty local styleSheet: renderRule() still populates
		// renderRulesCache without connecting QStyleSheetStyleCaches::objectDestroyed().
		// During QObject::~QObject() of the QComboBox, object->metaObject() is
		// already QObject (no longer QComboBox), while popup children are still
		// valid QWidgets before deleteChildren(). Calling style->polish(popup)
		// lets initObject(popup) succeed and connect destroyed -> objectDestroyed,
		// so deleteChildren() immediately evicts all QStyleSheetStyle caches.
		for (auto *child : object->children()) {
			auto *popup = qobject_cast<QWidget *>(child);
			if (!popup || !popup->windowFlags().testFlag(Qt::Popup)) {
				continue;
			}
			if (auto *style = popup->style();
					style && !popup->testAttribute(Qt::WA_StyleSheetTarget)) {
				style->polish(popup);
			}
		}
	});
}

QScreen *screenForWindow(const QWidget &window) {
	const QWidget *anchor = window.parentWidget();
	while (anchor && !anchor->isWindow()) {
		anchor = anchor->parentWidget();
	}
	if (!anchor) {
		anchor = &window;
	}
	if (auto *screen = QGuiApplication::screenAt(anchor->frameGeometry().center())) {
		return screen;
	}
	if (auto *screen = QGuiApplication::screenAt(QCursor::pos())) {
		return screen;
	}
	return QGuiApplication::primaryScreen();
}

void setButtonRole(QAbstractButton *button, const char *role) {
	if (!button) {
		return;
	}
	button->setProperty(kRoleProperty, role);
	refreshStyle(*button);
}

const char *messageButtonRole(QMessageBox::ButtonRole role) {
	switch (role) {
	case QMessageBox::AcceptRole:
	case QMessageBox::YesRole:
	case QMessageBox::ApplyRole:
		return "primary";
	case QMessageBox::DestructiveRole:
		return "danger";
	case QMessageBox::HelpRole:
		return "link";
	default:
		return "secondary";
	}
}

const char *dialogButtonRole(QDialogButtonBox::ButtonRole role) {
	switch (role) {
	case QDialogButtonBox::AcceptRole:
	case QDialogButtonBox::YesRole:
	case QDialogButtonBox::ApplyRole:
		return "primary";
	case QDialogButtonBox::DestructiveRole:
		return "danger";
	case QDialogButtonBox::HelpRole:
		return "link";
	default:
		return "secondary";
	}
}

void styleDialogButtons(QDialogButtonBox &buttonBox) {
	for (auto *button : buttonBox.buttons()) {
		setButtonRole(button, dialogButtonRole(buttonBox.buttonRole(button)));
	}
}

void prepareMessageBoxLabels(QMessageBox &box) {
	const auto configureLabel = [&](const char *name, bool mainLabel) {
		if (auto *label = box.findChild<QLabel *>(QString::fromLatin1(name))) {
			label->setWordWrap(true);
			if (mainLabel) {
				label->setTextFormat(Qt::PlainText);
			}
			label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
			label->setMinimumWidth(0);
			label->setMaximumWidth(520);
		}
	};
	configureLabel("qt_msgbox_label", true);
	configureLabel("qt_msgbox_informativelabel", false);
}

void syncMessageBoxLayout(QMessageBox &box, const QSize &requestedMinimum) {
	prepareMessageBoxLabels(box);
	const bool autoChrome = box.property(kAutoChromeProperty).toBool();
	box.setMaximumSize(QSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX));
	if (auto *layout = box.layout()) {
		if (autoChrome) {
			layout->setContentsMargins(20, 14, 20, 18);
		}
		layout->invalidate();
		layout->activate();
	}
	QSize target = box.sizeHint()
	                   .expandedTo(box.minimumSizeHint())
	                   .expandedTo(requestedMinimum);
	if (auto *layout = box.layout(); layout && layout->hasHeightForWidth()) {
		target.setHeight(std::max(target.height(),
		                          layout->totalHeightForWidth(target.width())));
	}
	if (auto *layout = box.layout(); autoChrome && layout) {
		target = target.expandedTo(layout->totalMinimumSize());
	}
	if (const auto *screen = box.screen() ? box.screen() : QGuiApplication::primaryScreen()) {
		const QSize limit = screen->availableGeometry().size() - QSize(32, 32);
		if (limit.width() > 0 && limit.height() > 0) {
			target = target.boundedTo(limit);
		}
	}
	// Keep maximumSize >= target >= minimumSize; sending min > max disconnects Wayland.
	const QSize minSize(std::min(requestedMinimum.width(), target.width()),
	                    std::min(requestedMinimum.height(), target.height()));
	box.setMaximumSize(QSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX));
	box.setMinimumSize(minSize);
	box.resize(target);
	if (auto *layout = box.layout()) {
		layout->activate();
	}
	// Discard the LayoutRequest posted by label->setWordWrap(true) / minimumSize
	// updates we just satisfied, preventing QMessageBox::event() from re-running
	// updateSize() and resetting wordWrap back to false.
	QCoreApplication::removePostedEvents(&box, QEvent::LayoutRequest);
}

void configureMessageBox(QMessageBox &box, Tone tone) {
	if (box.accessibleName().isEmpty()) {
		box.setAccessibleName(box.windowTitle());
	}
	box.setProperty(kToneProperty, toneName(tone));
	// QMessageBox may already have fixed its size. Keep each intermediate
	// constraint valid, including when restyling an exposed Wayland window.
	box.setMaximumWidth(std::max(box.maximumWidth(), 460));
	box.setMinimumWidth(460);
	prepareMessageBoxLabels(box);
	for (auto *button : box.buttons()) {
		setButtonRole(button, messageButtonRole(box.buttonRole(button)));
	}
	refreshStyle(box);
}

void configureInputDialog(QInputDialog &dialog, Tone tone) {
	dialog.setProperty(kToneProperty, toneName(tone));
	dialog.setMinimumWidth(420);
	for (auto *buttonBox : dialog.findChildren<QDialogButtonBox *>()) {
		styleDialogButtons(*buttonBox);
	}
	refreshStyle(dialog);
}

void configureProgressDialog(QProgressDialog &dialog, Tone tone) {
	dialog.setProperty(kToneProperty, toneName(tone));
	dialog.setMinimumWidth(380);
	for (auto *button : dialog.findChildren<QPushButton *>()) {
		setButtonRole(button, "secondary");
	}
	refreshStyle(dialog);
}

void applyNativeCorners(QWidget &widget, Tone tone) {
#if defined(Q_OS_WIN)
	if (widget.testAttribute(Qt::WA_TranslucentBackground)) {
		return;
	}
	auto handle = reinterpret_cast<HWND>(widget.winId());
	if (!handle) {
		return;
	}
	DWORD preference = 2; // DWMWCP_ROUND
	DwmSetWindowAttribute(
		handle,
		33 /* DWMWA_WINDOW_CORNER_PREFERENCE */,
		&preference,
		sizeof(preference));
	BOOL darkTitleBar = tone == Tone::Dark ? TRUE : FALSE;
	DwmSetWindowAttribute(
		handle,
		20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */,
		&darkTitleBar,
		sizeof(darkTitleBar));
#else
	Q_UNUSED(widget);
	Q_UNUSED(tone);
#endif
}

void centerOnParentOrScreen(QWidget &window) {
	auto *parentWindow = window.parentWidget();
	while (parentWindow && !parentWindow->isWindow()) {
		parentWindow = parentWindow->parentWidget();
	}
	if (!parentWindow || !parentWindow->isVisible()) {
		centerOnScreen(window);
		return;
	}

	auto size = window.frameGeometry().size();
	if (size.isEmpty()) {
		size = window.size();
	}
	const auto parentGeometry = parentWindow->frameGeometry();
	auto *screen = QGuiApplication::screenAt(parentGeometry.center());
	if (!screen) {
		screen = screenForWindow(window);
	}
	if (!screen) {
		return;
	}

	const auto available = screen->availableGeometry();
	const auto desiredX = parentGeometry.center().x() - size.width() / 2;
	const auto desiredY = parentGeometry.center().y() - size.height() / 2;
	const auto maxX = qMax(available.left(), available.right() - size.width() + 1);
	const auto maxY = qMax(available.top(), available.bottom() - size.height() + 1);
	window.move(
		qBound(available.left(), desiredX, maxX),
		qBound(available.top(), desiredY, maxY));
}

class DialogChromeButton final : public QAbstractButton {
public:
	enum class Kind { Minimize, Maximize, Close };

	DialogChromeButton(Kind kind, QWidget *parent = nullptr)
		: QAbstractButton(parent)
		, kind_(kind) {
		setObjectName(kind == Kind::Minimize
			? QStringLiteral("autoDialogMinBtn")
			: (kind == Kind::Maximize
				? QStringLiteral("autoDialogMaxBtn")
				: QStringLiteral("autoDialogCloseBtn")));
		setFixedSize(28, 28);
		setCursor(Qt::PointingHandCursor);
		setFocusPolicy(Qt::NoFocus);
		setAttribute(Qt::WA_StyledBackground, false);
		updateAccessibleName();
	}

	void setMaximized(bool maximized) {
		if (maximized_ == maximized) {
			return;
		}
		maximized_ = maximized;
		updateAccessibleName();
		update();
	}

protected:
	void enterEvent(QEvent *event) override {
		hovered_ = true;
		update();
		QAbstractButton::enterEvent(event);
	}

	void leaveEvent(QEvent *event) override {
		hovered_ = false;
		update();
		QAbstractButton::leaveEvent(event);
	}

	void paintEvent(QPaintEvent *event) override {
		Q_UNUSED(event);
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, true);
		if (isDown()) {
			p.setPen(Qt::NoPen);
			p.setBrush(color(ColorRole::Pressed));
			p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 6, 6);
		} else if (hovered_) {
			p.setPen(Qt::NoPen);
			p.setBrush(color(ColorRole::Hover));
			p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 6, 6);
		}
		const QColor fg = (hovered_ || isDown())
			? color(ColorRole::Text)
			: color(ColorRole::TextSecondary);
		p.setPen(QPen(fg, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.setBrush(Qt::NoBrush);
		const QPointF c = rect().center() + QPointF(0.5, 0.5);
		if (kind_ == Kind::Close) {
			p.drawLine(c + QPointF(-4.2, -4.2), c + QPointF(4.2, 4.2));
			p.drawLine(c + QPointF(4.2, -4.2), c + QPointF(-4.2, 4.2));
		} else if (kind_ == Kind::Minimize) {
			p.drawLine(c + QPointF(-4.5, 0.5), c + QPointF(4.5, 0.5));
		} else if (maximized_) {
			p.drawRect(QRectF(c.x() - 4.0, c.y() - 2.0, 6.2, 6.2));
			p.drawLine(QPointF(c.x() - 2.0, c.y() - 4.0), QPointF(c.x() + 4.2, c.y() - 4.0));
			p.drawLine(QPointF(c.x() + 4.2, c.y() - 4.0), QPointF(c.x() + 4.2, c.y() + 2.2));
		} else {
			p.drawRect(QRectF(c.x() - 4.2, c.y() - 4.2, 8.4, 8.4));
		}
	}

private:
	void updateAccessibleName() {
		if (kind_ == Kind::Close) {
			setAccessibleName(QCoreApplication::translate("MeetingUI", "Close"));
		} else if (kind_ == Kind::Minimize) {
			setAccessibleName(QCoreApplication::translate("MeetingUI", "Minimize"));
		} else {
			setAccessibleName(QCoreApplication::translate("MeetingUI", maximized_ ? "Restore" : "Maximize"));
		}
	}

	Kind kind_;
	bool hovered_ = false;
	bool maximized_ = false;
};

class DialogChromeTitleBar final : public QWidget {
public:
	DialogChromeTitleBar(QDialog *dialog, bool showMin, bool showMax, bool showClose)
		: QWidget(dialog)
		, dialog_(dialog) {
		setObjectName(QStringLiteral("autoDialogTitleBar"));
		setAttribute(Qt::WA_StyledBackground, false);
		setFixedHeight(kAutoTitleBarHeight);
		if (showMin) {
			minBtn_ = new DialogChromeButton(DialogChromeButton::Kind::Minimize, this);
			connect(minBtn_, &QAbstractButton::clicked, dialog, &QWidget::showMinimized);
		}
		if (showMax) {
			maxBtn_ = new DialogChromeButton(DialogChromeButton::Kind::Maximize, this);
			connect(maxBtn_, &QAbstractButton::clicked, dialog, [dialog] {
				if (dialog->isMaximized()) {
					dialog->showNormal();
				} else {
					dialog->showMaximized();
				}
			});
		}
		if (showClose) {
			closeBtn_ = new DialogChromeButton(DialogChromeButton::Kind::Close, this);
			connect(closeBtn_, &QAbstractButton::clicked, dialog, &QWidget::close);
		}
		layoutButtons();
	}

	void syncState() {
		if (maxBtn_ && dialog_) {
			maxBtn_->setMaximized(dialog_->isMaximized());
		}
		update();
		for (auto *btn : {minBtn_.data(), maxBtn_.data(), closeBtn_.data()}) {
			if (btn) btn->update();
		}
	}

	bool isCaptionPoint(QPoint localPt) const {
		if (!rect().contains(localPt)) {
			return false;
		}
		for (const auto *btn : {minBtn_.data(), maxBtn_.data(), closeBtn_.data()}) {
			if (btn && btn->isVisibleTo(this) && btn->geometry().contains(localPt)) {
				return false;
			}
		}
		return true;
	}

protected:
	void resizeEvent(QResizeEvent *event) override {
		QWidget::resizeEvent(event);
		layoutButtons();
	}

	void paintEvent(QPaintEvent *event) override {
		Q_UNUSED(event);
		QPainter p(this);
		p.fillRect(rect(), color(ColorRole::Surface));
		p.setPen(QPen(color(ColorRole::Border), 1.0));
		p.drawLine(0, height() - 1, width(), height() - 1);

		int textLeft = 14;
		QIcon icon = dialog_ ? dialog_->windowIcon() : QIcon();
		if (icon.isNull()) {
			icon = QApplication::windowIcon();
		}
		if (!icon.isNull()) {
			const QRect iconRect(14, (height() - 16) / 2, 16, 16);
			icon.paint(&p, iconRect);
			textLeft = 38;
		}
		int rightLimit = width() - 12;
		for (const auto *btn : {minBtn_.data(), maxBtn_.data(), closeBtn_.data()}) {
			if (btn && btn->isVisibleTo(this)) {
				rightLimit = std::min(rightLimit, btn->x() - 8);
			}
		}
		const QString title = (dialog_ && !dialog_->windowTitle().trimmed().isEmpty())
			? dialog_->windowTitle().trimmed()
			: QCoreApplication::applicationName();
		if (!title.isEmpty() && rightLimit > textLeft) {
			QFont font(QStringLiteral("Microsoft YaHei"));
			font.setPixelSize(13);
			font.setWeight(QFont::DemiBold);
			p.setFont(font);
			p.setPen(color(ColorRole::Text));
			const QString elided = QFontMetrics(font).elidedText(title, Qt::ElideRight, rightLimit - textLeft);
			p.drawText(QRect(textLeft, 0, rightLimit - textLeft, height()), Qt::AlignVCenter | Qt::AlignLeft, elided);
		}
	}

private:
	void layoutButtons() {
		constexpr int rightPad = 8;
		constexpr int gap = 4;
		int right = width() - rightPad;
		const std::array<DialogChromeButton *, 3> ordered = {closeBtn_.data(), maxBtn_.data(), minBtn_.data()};
		for (auto *btn : ordered) {
			if (!btn) continue;
			const int y = std::max(0, (height() - btn->height()) / 2);
			right -= btn->width();
			btn->move(right, y);
			right -= gap;
		}
	}

	QPointer<QDialog> dialog_;
	QPointer<DialogChromeButton> minBtn_;
	QPointer<DialogChromeButton> maxBtn_;
	QPointer<DialogChromeButton> closeBtn_;
};

class DialogChromeController final : public QObject {
public:
	explicit DialogChromeController(QDialog &dialog)
		: QObject(&dialog)
		, dialog_(&dialog)
		, isProgress_(qobject_cast<QProgressDialog *>(&dialog) != nullptr) {
		setObjectName(QStringLiteral("meetingUiDialogChromeController"));

		const Qt::WindowFlags initialFlags = dialog.windowFlags();
		const bool hadMin = initialFlags.testFlag(Qt::WindowMinimizeButtonHint);
		const bool hadMax = initialFlags.testFlag(Qt::WindowMaximizeButtonHint);
		const bool showClose = !initialFlags.testFlag(Qt::CustomizeWindowHint)
			|| initialFlags.testFlag(Qt::WindowCloseButtonHint);

		Qt::WindowFlags updatedFlags = initialFlags;
		updatedFlags &= ~Qt::WindowContextHelpButtonHint;
		updatedFlags |= Qt::FramelessWindowHint;
		if (!dialog.testAttribute(Qt::WA_WState_Created)) {
			dialog.overrideWindowFlags(updatedFlags);
		}
		dialog.setSizeGripEnabled(false);
		dialog.setProperty(kAutoChromeProperty, true);

		const bool isFixedDialogKind = (qobject_cast<QMessageBox *>(&dialog) != nullptr)
			|| (qobject_cast<QInputDialog *>(&dialog) != nullptr)
			|| isProgress_;
		if (!isProgress_) {
			const QMargins m = dialog.contentsMargins();
			dialog.setContentsMargins(m.left(), m.top() + kAutoTitleBarHeight, m.right(), m.bottom());
			if (dialog.maximumHeight() < QWIDGETSIZE_MAX) {
				dialog.setMaximumHeight(dialog.maximumHeight() + kAutoTitleBarHeight);
			}
			if (dialog.minimumHeight() > 0 && dialog.minimumHeight() < QWIDGETSIZE_MAX) {
				dialog.setMinimumHeight(dialog.minimumHeight() + kAutoTitleBarHeight);
			}
			if (dialog.testAttribute(Qt::WA_Resized)) {
				dialog.resize(
					dialog.width(),
					std::min(dialog.maximumHeight(), dialog.height() + kAutoTitleBarHeight));
			}
		}

		titleBar_ = new DialogChromeTitleBar(&dialog, hadMin, hadMax, showClose);

		const QPointer<DialogChromeTitleBar> titleBarGuard(titleBar_);
		const QPointer<QDialog> dialogGuard(&dialog);
		FramelessDialogFrameOptions frameOptions;
		frameOptions.radius = 12;
		frameOptions.resizable = !isFixedDialogKind
			&& (dialog.minimumWidth() < dialog.maximumWidth() || dialog.minimumHeight() < dialog.maximumHeight());
		frameOptions.resizeMargin = frameOptions.resizable ? 6 : 0;
		frameOptions.captionHitTest = [dialogGuard, titleBarGuard](QPoint point) {
			if (!dialogGuard || !titleBarGuard || !titleBarGuard->isVisibleTo(dialogGuard)) {
				return false;
			}
			const QPoint local = titleBarGuard->mapFrom(dialogGuard, point);
			return titleBarGuard->isCaptionPoint(local);
		};
		MeetingUI::installFramelessDialogFrame(dialog, std::move(frameOptions));

		dialog.installEventFilter(this);
		observeChanges(*this, [this] {
			if (titleBar_) {
				titleBar_->syncState();
			}
		});
		syncTitleBarGeometry();
	}

protected:
	bool eventFilter(QObject *watched, QEvent *event) override {
		if (watched == dialog_ && dialog_ && titleBar_) {
			switch (event->type()) {
			case QEvent::Show:
				syncTitleBarGeometry();
				if (isProgress_) {
					scheduleProgressSync();
				}
				break;
			case QEvent::Resize:
			case QEvent::WindowStateChange:
				syncTitleBarGeometry();
				if (isProgress_) {
					syncProgressChildren();
				}
				break;
			case QEvent::LayoutRequest:
				if (isProgress_) {
					scheduleProgressSync();
				}
				titleBar_->raise();
				break;
			case QEvent::WindowTitleChange:
			case QEvent::WindowIconChange:
				titleBar_->syncState();
				break;
			case QEvent::DynamicPropertyChange: {
				const auto *propEvent = static_cast<QDynamicPropertyChangeEvent *>(event);
				if (propEvent && propEvent->propertyName() == "framelessSquareBorder") {
					syncTitleBarGeometry();
				}
				break;
			}
			default:
				break;
			}
		}
		return QObject::eventFilter(watched, event);
	}

private:
	void syncTitleBarGeometry() {
		if (!dialog_ || !titleBar_) {
			return;
		}
		const int inset = dialog_->property("framelessSquareBorder").toBool() ? 1 : 0;
		const int w = std::max(0, dialog_->width() - inset * 2);
		const int h = std::max(0, kAutoTitleBarHeight - inset);
		titleBar_->setGeometry(inset, inset, w, h);
		titleBar_->raise();
		titleBar_->show();
		titleBar_->syncState();
	}

	void scheduleProgressSync() {
		if (progressSyncQueued_) {
			return;
		}
		progressSyncQueued_ = true;
		QTimer::singleShot(0, this, [this] {
			progressSyncQueued_ = false;
			syncProgressChildren();
		});
	}

	void syncProgressChildren() {
		if (!dialog_ || !isProgress_) {
			return;
		}
		int minY = QWIDGETSIZE_MAX;
		int maxBottom = 0;
		for (auto *child : dialog_->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
			if (!child || child == titleBar_ || !child->isVisibleTo(dialog_)) {
				continue;
			}
			minY = std::min(minY, child->y());
			maxBottom = std::max(maxBottom, child->geometry().bottom() + 1);
		}
		if (minY != QWIDGETSIZE_MAX && minY < kAutoTitleBarHeight + 6) {
			const int shift = kAutoTitleBarHeight;
			for (auto *child : dialog_->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
				if (!child || child == titleBar_) continue;
				child->move(child->x(), child->y() + shift);
			}
			const int neededH = maxBottom + shift + 12;
			if (dialog_->height() < neededH) {
				if (dialog_->maximumHeight() < neededH) {
					dialog_->setMaximumHeight(QWIDGETSIZE_MAX);
				}
				if (dialog_->minimumHeight() > 0 && dialog_->minimumHeight() < neededH) {
					dialog_->setMinimumHeight(neededH);
				}
				dialog_->resize(dialog_->width(), neededH);
			}
		}
		syncTitleBarGeometry();
	}

	QPointer<QDialog> dialog_;
	QPointer<DialogChromeTitleBar> titleBar_;
	bool isProgress_ = false;
	bool progressSyncQueued_ = false;
};

bool shouldInstallAutoChrome(QDialog &dialog) {
	if (dialog.property(kAutoChromeProperty).toBool()
		|| dialog.property(kNoAutoChromeProperty).toBool()
		|| dialog.property("nativeOpaqueFrameless").toBool()) {
		return false;
	}
	if (qobject_cast<QFileDialog *>(&dialog)) {
		return false;
	}
	const auto flags = dialog.windowFlags();
	if (flags.testFlag(Qt::FramelessWindowHint) || flags.testFlag(Qt::Popup)) {
		return false;
	}
	const auto type = flags & Qt::WindowType_Mask;
	if (type == Qt::Popup || type == Qt::ToolTip || type == Qt::SplashScreen) {
		return false;
	}
	if (dialog.findChild<QObject *>(QStringLiteral("winFramelessDialogFrame"), Qt::FindDirectChildrenOnly)
		|| dialog.findChild<QObject *>(QStringLiteral("meetingUiDialogChromeController"), Qt::FindDirectChildrenOnly)) {
		return false;
	}
	return true;
}

void installAutoDialogChrome(QDialog &dialog) {
	if (!shouldInstallAutoChrome(dialog)) {
		return;
	}
	new DialogChromeController(dialog);
}

class ThemeEventFilter final : public QObject {
public:
	using QObject::QObject;

protected:
	bool eventFilter(QObject *watched, QEvent *event) override {
		if (event->type() == QEvent::ChildAdded) {
			if (auto *choice = qobject_cast<QComboBox *>(watched)) {
				auto *childEvent = static_cast<QChildEvent *>(event);
				if (auto *popup = qobject_cast<QWidget *>(childEvent->child());
						popup && popup->windowFlags().testFlag(Qt::Popup)) {
					ensureComboPopupStyleCleanup(choice);
				}
			}
			return QObject::eventFilter(watched, event);
		}
		if (event->type() == QEvent::Polish && !stylingChoice_) {
			if (auto *choice = qobject_cast<QComboBox *>(watched)) {
				QScopedValueRollback<bool> guard(stylingChoice_, true);
				ensureComboPopupStyleCleanup(choice);
				styleChoiceControls(*choice, toneFromWidget(choice));
			}
		}
		if (auto *menu = qobject_cast<QMenu *>(watched)) {
			if (event->type() != QEvent::Polish && event->type() != QEvent::Show) {
				return QObject::eventFilter(watched, event);
			}
			const auto tone = toneFromWidget(menu);
			if (menu->property(kMenuStyledToneProperty).toByteArray() != toneName(tone)) {
				styleMenu(*menu, tone);
			}
			if (event->type() == QEvent::Show) {
				applyNativeCorners(*menu, tone);
			}
			return QObject::eventFilter(watched, event);
		}
		if (event->type() != QEvent::Polish && event->type() != QEvent::Show) {
			return QObject::eventFilter(watched, event);
		}

		auto *dialog = qobject_cast<QDialog *>(watched);
		if (!dialog) {
			return QObject::eventFilter(watched, event);
		}

		if (dialog->windowFlags().testFlag(Qt::WindowContextHelpButtonHint)
			&& !dialog->testAttribute(Qt::WA_WState_Created)) {
			dialog->overrideWindowFlags(dialog->windowFlags() & ~Qt::WindowContextHelpButtonHint);
		}
		if (event->type() == QEvent::Polish || (event->type() == QEvent::Show && !dialog->testAttribute(Qt::WA_WState_Created))) {
			installAutoDialogChrome(*dialog);
		}

		// Static file-dialog helpers create their own buttons. Pair their text
		// with themed surfaces instead of retaining the Windows native background.
		if (qobject_cast<QFileDialog *>(dialog) && !dialog->property("uiStyle").isValid()) {
			setStyleVariant(*dialog, "standard-dialog");
		}

		auto *box = qobject_cast<QMessageBox *>(dialog);
		auto *input = qobject_cast<QInputDialog *>(dialog);
		auto *progress = qobject_cast<QProgressDialog *>(dialog);
		const auto tone = toneFromWidget(dialog);
		if (box || input || progress) {
			const auto styledTone = dialog->property(kDialogStyledToneProperty).toByteArray();
			if (styledTone != toneName(tone)) {
				dialog->setProperty(kDialogStyledToneProperty, toneName(tone));
				if (box) {
					configureMessageBox(*box, tone);
				} else if (input) {
					configureInputDialog(*input, tone);
				} else {
					configureProgressDialog(*progress, tone);
				}
			}
			if (box && event->type() == QEvent::Show) {
				// QMessageBox::showEvent recalculates and can replace a minimum
				// requested by the caller and reset wordWrap. Restore it after Qt finishes that layout.
				const auto requestedMinimum = box->minimumSize().expandedTo(QSize(460, 0));
				prepareMessageBoxLabels(*box);
				box->adjustSize();
				QPointer<QMessageBox> guard(box);
				QTimer::singleShot(0, box, [guard, requestedMinimum] {
					if (!guard) return;
					syncMessageBoxLayout(*guard, requestedMinimum);
					centerOnParentOrScreen(*guard);
				});
			}
		} else if (event->type() == QEvent::Show
			&& !dialog->property(kToneProperty).isValid()) {
			dialog->setProperty(kToneProperty, toneName(tone));
		}
		if (event->type() == QEvent::Show) {
			if (dialog->property("meetingUiAdaptive").toBool()
				&& !dialog->property(kAdaptiveSizedProperty).toBool()) {
				auto *content = dialog->findChild<QWidget *>(QStringLiteral("adaptiveDialogContent"));
				auto desired = dialog->property("meetingUiPreferredSize").toSize();
				if (content) desired = desired.expandedTo(content->sizeHint());
				const QMargins cm = dialog->contentsMargins();
				desired += QSize(cm.left() + cm.right(), cm.top() + cm.bottom());
				if (auto *screen = screenForWindow(*dialog)) {
					desired = desired.boundedTo(screen->availableGeometry().size() - QSize(32, 64));
				}
				dialog->resize(desired);
				dialog->setProperty(kAdaptiveSizedProperty, true);
			}
			applyNativeCorners(*dialog, tone);
			if (!dialog->property(kCenteredProperty).toBool()) {
				centerOnParentOrScreen(*dialog);
				dialog->setProperty(kCenteredProperty, true);
			}
		}
		return QObject::eventFilter(watched, event);
	}
private:
	bool stylingChoice_ = false;
};

class ThemeRuntime final : public QObject, public QAbstractNativeEventFilter {
public:
	ThemeRuntime(QApplication &application, InstallOptions options)
		: QObject(&application), application_(application), options_(std::move(options)) {
		for (const auto *path : {":/meeting-ui/styles/widgets.qss", ":/meeting-ui/styles/application.qss"}) {
			QFile file(QString::fromLatin1(path));
			if (!file.open(QIODevice::ReadOnly)) qFatal("Cannot load the application theme resource");
			sheet_ += QString::fromUtf8(file.readAll()) + QLatin1Char('\n');
		}
		const auto mode = QSettings().value(QString::fromLatin1(kVisualModeSetting)).toString();
		currentMode = mode == QStringLiteral("off") ? VisualMode::Simple
			: mode == QStringLiteral("moonlight") ? VisualMode::Moonlight : VisualMode::Nebula;
		const auto saved = QSettings().value(QString::fromLatin1(kThemeSetting), QStringLiteral("system")).toString();
		selected = themeFromId(saved);
		if (saved != themeId(selected)) QSettings().setValue(QString::fromLatin1(kThemeSetting), themeId(selected));
#if defined(Q_OS_LINUX)
		if (!options_.systemThemeProbe) {
			linuxSystemTheme_ = new LinuxSystemTheme(this);
			connect(linuxSystemTheme_, &LinuxSystemTheme::changed, this, [this] {
				system_ = linuxSystemTheme_->prefersDark().value_or(false) ? Theme::Dark : Theme::Light;
				if (selected == Theme::System) apply(false);
			});
		}
#endif
		probeSystem();
		effective = selected == Theme::System ? system_ : selected;
		application_.installNativeEventFilter(this);
		application_.installEventFilter(this);
	}
	~ThemeRuntime() override { application_.removeNativeEventFilter(this); }

	void setSelection(Theme value) {
		value = themeFromId(themeId(value));
		const bool selectionChanged = selected != value;
		selected = value;
		if (selectionChanged || !QSettings().contains(QString::fromLatin1(kThemeSetting)))
			QSettings().setValue(QString::fromLatin1(kThemeSetting), themeId(selected));
		if (selected == Theme::System) probeSystem();
		apply(selectionChanged);
	}
	void refreshSystem() {
		probeSystem();
		if (selected == Theme::System) apply(false);
	}
	void apply(bool notifySelection = false, bool initial = false) {
		const auto next = selected == Theme::System ? system_ : selected;
		if (applying_) {
			pendingNotify_ = pendingNotify_ || notifySelection;
			if (!applyQueued_) {
				applyQueued_ = true;
				QTimer::singleShot(0, this, [this] {
					applyQueued_ = false;
					const auto notify = std::exchange(pendingNotify_, false);
					apply(notify);
				});
			}
			return;
		}
		QScopedValueRollback<bool> guard(applying_, true);
		if (!initial && effective == next) {
			if (notifySelection) notifyObservers();
			return;
		}
		effective = next;
		++generation;
		std::vector<QPointer<QWidget>> widgets;
		for (auto *widget : QApplication::allWidgets()) widgets.emplace_back(widget);
		for (const auto &widget : widgets) if (widget) widget->setProperty(kToneProperty, toneName(currentTone()));
		application_.setPalette(applicationPalette());
		application_.setStyleSheet(renderSheet(sheet_));
		for (const auto &widget : widgets) {
			if (!widget) continue;
			// QSS also sets WA_SetPalette. Only replace palettes owned by this API;
			// overriding every explicit palette would undo freshly polished menu colors.
			if (widget->property(kSurfacePaletteProperty).toBool()) applySurfacePalette(*widget, currentTone());
			if (auto *combo = qobject_cast<QComboBox *>(widget.data())) styleChoiceControls(*combo, currentTone());
			if (widget->isWindow() && widget->isVisible()) applyNativeCorners(*widget, currentTone());
			widget->update();
		}
		notifyObservers();
	}
	void observe(QObject &context, std::function<void()> callback) {
		const auto id = ++observerId_;
		observers_.push_back({id, &context,
			std::make_shared<std::function<void()>>(std::move(callback))});
		connect(&context, &QObject::destroyed, this, [this, id] {
			std::erase_if(observers_, [id](const Observer &entry) { return entry.id == id; });
		});
	}
	Theme selected = Theme::System;
	Theme effective = Theme::Light;
	quint64 generation = 0;

protected:
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	bool nativeEventFilter(const QByteArray &, void *message, qintptr *) override {
#else
	bool nativeEventFilter(const QByteArray &, void *message, long *) override {
#endif
#if defined(Q_OS_WIN)
		const auto *msg = static_cast<MSG *>(message);
		if (msg && (msg->message == WM_SETTINGCHANGE || msg->message == WM_THEMECHANGED)) scheduleProbe();
#endif
		return false;
	}
	bool eventFilter(QObject *watched, QEvent *event) override {
		if (watched == &application_ && event->type() == QEvent::ApplicationActivate) scheduleProbe();
		return QObject::eventFilter(watched, event);
	}

private:
	struct Observer {
		quint64 id;
		QPointer<QObject> context;
		std::shared_ptr<std::function<void()>> callback;
	};
	void probeSystem() {
#if defined(Q_OS_LINUX)
		if (linuxSystemTheme_) {
			system_ = linuxSystemTheme_->prefersDark().value_or(false) ? Theme::Dark : Theme::Light;
			linuxSystemTheme_->refresh();
			return;
		}
#endif
		const auto result = options_.systemThemeProbe ? options_.systemThemeProbe() : platformTheme();
		if (result && (*result == Theme::Light || *result == Theme::Dark)) system_ = *result;
	}
	void scheduleProbe() {
		if (probeQueued_ || selected != Theme::System) return;
		probeQueued_ = true;
		QTimer::singleShot(0, this, [this] { probeQueued_ = false; refreshSystem(); });
	}
	void notifyObservers() {
		// A callback may destroy another subscriber or create a new one.
		const auto snapshot = observers_;
		for (const auto &entry : snapshot) if (entry.context) (*entry.callback)();
	}
	QApplication &application_;
	InstallOptions options_;
	QString sheet_;
	Theme system_ = Theme::Light;
#if defined(Q_OS_LINUX)
	LinuxSystemTheme *linuxSystemTheme_ = nullptr;
#endif
	std::vector<Observer> observers_;
	quint64 observerId_ = 0;
	bool probeQueued_ = false, applying_ = false, applyQueued_ = false, pendingNotify_ = false;
};

} // namespace

void configureModelessWindow(QDialog &dialog) {
	dialog.setWindowFlags(
		Qt::Window
		| Qt::WindowTitleHint
		| Qt::WindowSystemMenuHint
		| Qt::WindowMinMaxButtonsHint
		| Qt::WindowCloseButtonHint);
	dialog.setModal(false);
	dialog.setWindowModality(Qt::NonModal);
}

void makeDialogAdaptive(QDialog &dialog, QSize preferredSize) {
	if (!dialog.layout() || dialog.property("meetingUiAdaptive").toBool()) return;
	dialog.setProperty("meetingUiAdaptive", true);
	for (auto *label : dialog.findChildren<QLabel *>()) {
		if (label->maximumHeight() == QWIDGETSIZE_MAX) label->setWordWrap(true);
	}
	for (auto *form : dialog.findChildren<QFormLayout *>()) {
		form->setRowWrapPolicy(QFormLayout::WrapLongRows);
		form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
	}
	auto *content = new QWidget;
	content->setObjectName(QStringLiteral("adaptiveDialogContent"));
	content->setLayout(dialog.layout());
	content->layout()->setSizeConstraint(QLayout::SetMinAndMaxSize);
	auto *scroll = new QScrollArea(&dialog);
	scroll->setObjectName(QStringLiteral("adaptiveDialogScroll"));
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setWidgetResizable(true);
	scroll->viewport()->setAutoFillBackground(false);
	content->setAutoFillBackground(false);
	scroll->setWidget(content);
	auto *root = new QVBoxLayout(&dialog);
	root->setContentsMargins(0, 0, 0, 0);
	root->addWidget(scroll);
	dialog.setMinimumSize(280, 180);
	dialog.setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
	dialog.setSizeGripEnabled(!dialog.windowFlags().testFlag(Qt::FramelessWindowHint));
	dialog.setProperty("meetingUiPreferredSize", preferredSize);
	dialog.resize(preferredSize);
}

void install(QApplication &application, InstallOptions options) {
	if (application.property(kInstalledProperty).toBool()) {
		return;
	}
	Q_ASSERT(QThread::currentThread() == application.thread());
	// Disable Qt 5's legacy QComboBox roll effect (QRollEffect::grab triggers
	// unpolished QStyleSheetStyle::renderRule entries that leak per popup open).
	QApplication::setEffectEnabled(Qt::UI_AnimateCombo, false);
	runtime = new ThemeRuntime(application, std::move(options));
	application.setProperty(kInstalledProperty, true);
	application.installEventFilter(new ThemeEventFilter(&application));
	runtime->apply(false, true);
}

QString themeId(Theme theme) {
	switch (theme) {
	case Theme::Light: return QStringLiteral("light");
	case Theme::Dark: return QStringLiteral("dark");
	case Theme::Teal: return QStringLiteral("teal");
	default: return QStringLiteral("system");
	}
}

Theme themeFromId(const QString &id) {
	if (id == QStringLiteral("light")) return Theme::Light;
	if (id == QStringLiteral("dark")) return Theme::Dark;
	if (id == QStringLiteral("teal")) return Theme::Teal;
	return Theme::System;
}

Theme selectedTheme() { return runtime ? runtime->selected : Theme::System; }
Theme effectiveTheme() { return runtime ? runtime->effective : Theme::Light; }
quint64 revision() { return runtime ? runtime->generation : 0; }
QColor color(ColorRole role) {
	const auto index = static_cast<size_t>(role);
	const auto &colors = themeColors(effectiveTheme());
	Q_ASSERT(index < colors.size());
	return QColor(QString::fromLatin1(colors[index < colors.size() ? index : 5]));
}

VisualMode visualMode() { return currentMode; }

void setVisualMode(VisualMode mode) {
	Q_ASSERT(!qApp || QThread::currentThread() == qApp->thread());
	if (!runtime || mode == currentMode) return;
	const bool restyle = mode == VisualMode::Simple || currentMode == VisualMode::Simple;
	currentMode = mode;
	QSettings().setValue(QString::fromLatin1(kVisualModeSetting),
		mode == VisualMode::Simple ? QStringLiteral("off") :
		mode == VisualMode::Moonlight ? QStringLiteral("moonlight") : QStringLiteral("nebula"));
	runtime->apply(true, restyle);
}

void setTheme(Theme theme) {
	Q_ASSERT(!qApp || QThread::currentThread() == qApp->thread());
	if (runtime) runtime->setSelection(theme);
}

void refreshSystemTheme() {
	Q_ASSERT(!qApp || QThread::currentThread() == qApp->thread());
	if (runtime) runtime->refreshSystem();
}

void observeChanges(QObject &context, std::function<void()> callback) {
	Q_ASSERT(!qApp || (QThread::currentThread() == qApp->thread() && context.thread() == qApp->thread()));
	if (runtime) runtime->observe(context, std::move(callback));
}

void setTone(QWidget &widget, Tone tone) {
	tone = resolvedTone(tone);
	widget.setProperty(kToneProperty, toneName(tone));
	refreshStyle(widget);
}

void applyChoiceSurface(QWidget &surface, Tone tone) {
	tone = resolvedTone(tone);
	auto palette = installed() ? applicationPalette() : surface.palette();
	const auto light = tone == Tone::Light;
	if (!installed()) {
		palette.setColor(QPalette::Window, light ? QColor("#ffffff") : QColor("#242831"));
		palette.setColor(QPalette::WindowText, light ? QColor("#1f2329") : QColor("#f3f4f6"));
		palette.setColor(QPalette::Base, light ? QColor("#ffffff") : QColor("#242831"));
		palette.setColor(QPalette::AlternateBase, light ? QColor("#f7f8fa") : QColor("#2b303a"));
		palette.setColor(QPalette::Text, light ? QColor("#1f2329") : QColor("#f3f4f6"));
		palette.setColor(QPalette::Highlight, light ? QColor("#eaf3ff") : QColor("#394252"));
		palette.setColor(QPalette::HighlightedText, light ? QColor("#1677ff") : QColor("#ffffff"));
	} else {
		palette.setColor(QPalette::Window, color(ColorRole::Surface));
	}
	surface.setProperty(kSurfacePaletteProperty, true);
	setTone(surface, tone);
	surface.setPalette(palette);
	surface.setAutoFillBackground(true);
}

void applySurfacePalette(QWidget &widget, Tone tone) {
	tone = resolvedTone(tone);
	applyChoiceSurface(widget, tone);
	auto palette = widget.palette();
	palette.setColor(QPalette::Link, installed() ? color(ColorRole::Accent)
		: tone == Tone::Dark ? QColor("#65b5ff") : QColor("#1677ff"));
	palette.setColor(QPalette::LinkVisited, installed() ? color(ColorRole::Success)
		: tone == Tone::Dark ? QColor("#8edbc2") : QColor("#267d66"));
	// QStyleSheetStyle can restore platform Link roles during polish. Custom
	// painters use these theme tokens independently of that palette rewrite.
	widget.setProperty("chartPrimaryColor", palette.color(QPalette::Link));
	widget.setProperty("chartSecondaryColor", palette.color(QPalette::LinkVisited));
	widget.setPalette(palette);
}

void styleChoiceControls(QWidget &widget, Tone tone) {
	tone = resolvedTone(tone);
	setTone(widget, tone);
	auto choices = widget.findChildren<QComboBox *>();
	if (auto *choice = qobject_cast<QComboBox *>(&widget)) {
		choices.push_front(choice);
	}
	for (auto *choice : choices) {
		ensureComboPopupStyleCleanup(choice);
		setTone(*choice, tone);
		auto *view = choice->view();
		if (!view || !view->viewport()) continue;
		applyChoiceSurface(*view, tone);
		applyChoiceSurface(*view->viewport(), tone);
		// Qt reparents the list beneath a private Qt::Popup container. Style that
		// container directly so a dark meeting-window ancestor cannot leak in.
		auto *popup = view->window();
		if (popup && popup != choice->window()
				&& popup->windowFlags().testFlag(Qt::Popup)) {
			applyChoiceSurface(*popup, tone);
		}
	}
}

void styleMenu(QMenu &menu, Tone tone) {
	tone = resolvedTone(tone);
	menu.setProperty(kToneProperty, toneName(tone));
	menu.setProperty(kMenuStyledToneProperty, toneName(tone));
#if !defined(Q_OS_WIN)
	menu.setAttribute(Qt::WA_TranslucentBackground, true);
#endif
	refreshStyle(menu);
}

void centerOnScreen(QWidget &window) {
	auto *screen = screenForWindow(window);
	if (!screen) {
		return;
	}
	const auto available = screen->availableGeometry();
	auto size = window.frameGeometry().size();
	if (size.isEmpty()) {
		size = window.size();
	}
	const auto x = available.x() + qMax(0, (available.width() - size.width()) / 2);
	const auto y = available.y() + qMax(0, (available.height() - size.height()) / 2);
	window.move(x, y);
}

namespace {

bool supportsWindowFadeIn() {
	if (!animationsEnabled()) {
		return false;
	}
	const QString platform = QGuiApplication::platformName().toLower();
	if (platform.contains(QStringLiteral("wayland"))
			|| platform == QStringLiteral("offscreen")
			|| platform == QStringLiteral("minimal")) {
		return false;
	}
	return true;
}

} // namespace

bool animationsEnabled() {
	const QByteArray overrideVal = qgetenv("COHAVORA_REDUCE_MOTION").trimmed().toLower();
	if (overrideVal == "1" || overrideVal == "true" || overrideVal == "yes" || overrideVal == "on") {
		return false;
	}
	if (overrideVal == "0" || overrideVal == "false" || overrideVal == "no" || overrideVal == "off") {
		return true;
	}
	const QString platform = QGuiApplication::platformName().toLower();
	if (platform == QStringLiteral("offscreen") || platform == QStringLiteral("minimal")) {
		return false;
	}
#ifdef Q_OS_WIN
	BOOL enabled = TRUE;
	if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) && !enabled) {
		return false;
	}
#endif
	return true;
}

bool prepareWindowFadeIn(QWidget &window) {
	if (!supportsWindowFadeIn()) {
		return false;
	}
	window.setWindowOpacity(0.0);
	return true;
}

void startWindowFadeIn(QWidget &window, int durationMs) {
	static constexpr auto kFadeAnimName = "cohavoraWindowFadeAnim";
	if (auto *existing = window.findChild<QVariantAnimation *>(QString::fromLatin1(kFadeAnimName))) {
		existing->stop();
	}
	if (!supportsWindowFadeIn() || durationMs <= 0) {
		if (window.windowOpacity() < 1.0) {
			window.setWindowOpacity(1.0);
		}
		return;
	}
	auto *anim = window.findChild<QVariantAnimation *>(QString::fromLatin1(kFadeAnimName));
	if (!anim) {
		anim = new QVariantAnimation(&window);
		anim->setObjectName(QString::fromLatin1(kFadeAnimName));
		anim->setEasingCurve(QEasingCurve::OutCubic);
		QPointer<QWidget> weakWindow(&window);
		QObject::connect(anim, &QVariantAnimation::valueChanged, anim, [weakWindow, anim](const QVariant &value) {
			if (!weakWindow || !weakWindow->isVisible()) {
				anim->stop();
				if (weakWindow && weakWindow->windowOpacity() < 1.0) {
					weakWindow->setWindowOpacity(1.0);
				}
				return;
			}
			weakWindow->setWindowOpacity(value.toDouble());
		});
		QObject::connect(anim, &QVariantAnimation::finished, anim, [weakWindow]() {
			if (weakWindow) {
				weakWindow->setWindowOpacity(1.0);
			}
		});
	}
	window.setWindowOpacity(0.0);
	anim->setDuration(durationMs);
	anim->setStartValue(0.0);
	anim->setEndValue(1.0);
	anim->start();
}

void showWithFade(QWidget &window, int durationMs) {
	prepareWindowFadeIn(window);
	window.show();
	startWindowFadeIn(window, durationMs);
}

} // namespace MeetingUI::AppTheme
