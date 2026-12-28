// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/visual_mode.h"
#include "src/ui/app_theme.h"
#include "src/ui/effect_background.h"
#include "src/ui/frameless_dialog_frame.h"
#include "src/ui/share_popup_privacy.h"

#include <QtCore/QEasingCurve>
#include <QtCore/QVariantAnimation>
#include <QtGui/QGuiApplication>
#include <atomic>

#include <QtCore/QChildEvent>
#include <QtCore/QDir>
#include <QtCore/QEvent>
#include <QtCore/QAbstractNativeEventFilter>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QSettings>
#include <QtCore/QScopedValueRollback>
#include <QtCore/QStandardPaths>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtCore/QVariant>
#include <QtGui/QCursor>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtGui/QPaintEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPalette>
#include <QtGui/QScreen>
#include <QtGui/QWindow>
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
#include <cmath>
#include <cstring>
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

#if defined(COHAVORA_HAS_COHAVORA_STYLE)
#include "src/ui/style/cohavora_style.h"
#include "src/ui/style/design_tokens.h"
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
constexpr auto kAutoChromeProperty = "meetingUiAutoChrome";
constexpr auto kNoAutoChromeProperty = "meetingUiNoAutoChrome";
constexpr auto kStyleMigratedProperty = "meetingUiStyleMigrated";
constexpr int kAutoTitleBarHeight = 40;
constexpr auto kVisualModeSetting = "ui/visualEffectMode";
constexpr auto kInMeetingVisualEffectsSetting = "ui/inMeetingVisualEffectsEnabled";
constexpr auto kCustomThemePathSetting = "ui/customThemePath";
constexpr auto kCustomThemeShareSetting = "ui/customShareCode";
constexpr auto kPendingCustomThemeSetting = "ui/pendingCustomTheme";
VisualMode currentMode = VisualMode::Simple;
bool inMeetingVisualEffectsEnabledState = true;
constexpr auto kThemeSetting = "ui/theme";

void writeSettingIfChanged(QSettings &settings, const char *key, const QString &value) {
	const QString qKey = QString::fromLatin1(key);
	if (value.isEmpty()) {
		if (settings.contains(qKey)) settings.remove(qKey);
	} else if (settings.value(qKey).toString() != value) {
		settings.setValue(qKey, value);
	}
}

void writeSettingIfChanged(QSettings &settings, const char *key, bool value) {
	const QString qKey = QString::fromLatin1(key);
	if (!settings.contains(qKey) || settings.value(qKey).toBool() != value) {
		settings.setValue(qKey, value);
	}
}

void boxBlurRgbaHorizontal(const uint8_t *src, uint8_t *dst, int w, int h, int radius) {
	const int div = radius * 2 + 1;
	for (int y = 0; y < h; ++y) {
		const uint8_t *row = src + static_cast<size_t>(y) * static_cast<size_t>(w) * 4u;
		uint8_t *out = dst + static_cast<size_t>(y) * static_cast<size_t>(w) * 4u;
		int sumR = 0, sumG = 0, sumB = 0, sumA = 0;
		for (int i = -radius; i <= radius; ++i) {
			const int sx = std::clamp(i, 0, w - 1);
			const uint8_t *p = row + static_cast<size_t>(sx) * 4u;
			sumR += p[0];
			sumG += p[1];
			sumB += p[2];
			sumA += p[3];
		}
		for (int x = 0; x < w; ++x) {
			uint8_t *o = out + static_cast<size_t>(x) * 4u;
			o[0] = static_cast<uint8_t>(sumR / div);
			o[1] = static_cast<uint8_t>(sumG / div);
			o[2] = static_cast<uint8_t>(sumB / div);
			o[3] = static_cast<uint8_t>(sumA / div);
			const int addX = std::clamp(x + radius + 1, 0, w - 1);
			const int remX = std::clamp(x - radius, 0, w - 1);
			const uint8_t *pa = row + static_cast<size_t>(addX) * 4u;
			const uint8_t *pr = row + static_cast<size_t>(remX) * 4u;
			sumR += int(pa[0]) - int(pr[0]);
			sumG += int(pa[1]) - int(pr[1]);
			sumB += int(pa[2]) - int(pr[2]);
			sumA += int(pa[3]) - int(pr[3]);
		}
	}
}

void boxBlurRgbaVertical(const uint8_t *src, uint8_t *dst, int w, int h, int radius) {
	const int div = radius * 2 + 1;
	const size_t stride = static_cast<size_t>(w) * 4u;
	for (int x = 0; x < w; ++x) {
		int sumR = 0, sumG = 0, sumB = 0, sumA = 0;
		for (int i = -radius; i <= radius; ++i) {
			const int sy = std::clamp(i, 0, h - 1);
			const uint8_t *p = src + static_cast<size_t>(sy) * stride + static_cast<size_t>(x) * 4u;
			sumR += p[0];
			sumG += p[1];
			sumB += p[2];
			sumA += p[3];
		}
		for (int y = 0; y < h; ++y) {
			uint8_t *o = dst + static_cast<size_t>(y) * stride + static_cast<size_t>(x) * 4u;
			o[0] = static_cast<uint8_t>(sumR / div);
			o[1] = static_cast<uint8_t>(sumG / div);
			o[2] = static_cast<uint8_t>(sumB / div);
			o[3] = static_cast<uint8_t>(sumA / div);
			const int addY = std::clamp(y + radius + 1, 0, h - 1);
			const int remY = std::clamp(y - radius, 0, h - 1);
			const uint8_t *pa = src + static_cast<size_t>(addY) * stride + static_cast<size_t>(x) * 4u;
			const uint8_t *pr = src + static_cast<size_t>(remY) * stride + static_cast<size_t>(x) * 4u;
			sumR += int(pa[0]) - int(pr[0]);
			sumG += int(pa[1]) - int(pr[1]);
			sumB += int(pa[2]) - int(pr[2]);
			sumA += int(pa[3]) - int(pr[3]);
		}
	}
}

void blur3PassRgba(std::vector<uint8_t> &rgba, int w, int h, int radiusPx) {
	if (radiusPx <= 0 || w <= 1 || h <= 1) return;
	const int r = std::clamp(radiusPx, 1, 32);
	std::vector<uint8_t> scratch(rgba.size());
	for (int pass = 0; pass < 3; ++pass) {
		boxBlurRgbaHorizontal(rgba.data(), scratch.data(), w, h, r);
		boxBlurRgbaVertical(scratch.data(), rgba.data(), w, h, r);
	}
}

QSize boundedScaledSize(const QSize &orig, int maxW, int maxH, uint64_t maxPixels) {
	if (!orig.isValid() || orig.isEmpty()) return QSize(maxW, maxH);
	double scale = 1.0;
	if (orig.width() > maxW) scale = std::min(scale, double(maxW) / double(orig.width()));
	if (orig.height() > maxH) scale = std::min(scale, double(maxH) / double(orig.height()));
	const double pixels = double(orig.width()) * scale * double(orig.height()) * scale;
	if (pixels > double(maxPixels)) {
		scale *= std::sqrt(double(maxPixels) / pixels);
	}
	return QSize(
		std::max(1, static_cast<int>(std::floor(orig.width() * scale))),
		std::max(1, static_cast<int>(std::floor(orig.height() * scale))));
}

QString themesStorageDirectory() {
	QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	if (base.isEmpty()) {
		base = QDir::tempPath() + QStringLiteral("/Cohavora");
	}
	const QString dirPath = base + QStringLiteral("/themes");
	QDir().mkpath(dirPath);
	return dirPath;
}

bool saveBytesAtomically(const QString &targetPath, const uint8_t *data, size_t size) {
	QSaveFile file(targetPath);
	if (!file.open(QIODevice::WriteOnly)) return false;
	if (size > 0 && file.write(reinterpret_cast<const char *>(data), static_cast<qint64>(size)) != static_cast<qint64>(size)) {
		file.cancelWriting();
		return false;
	}
	return file.commit();
}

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
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	void enterEvent(QEnterEvent *event) override {
#else
	void enterEvent(QEvent *event) override {
#endif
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
		const bool nativeOpaque = !dialog_
			|| dialog_->property("nativeOpaqueFrameless").toBool()
			|| !dialog_->testAttribute(Qt::WA_TranslucentBackground);
		const bool squareBorder = dialog_ && dialog_->property("framelessSquareBorder").toBool()
			&& !dialog_->isMaximized() && !dialog_->isFullScreen();
		const int topRadius = (nativeOpaque || squareBorder || !dialog_
			|| dialog_->isMaximized() || dialog_->isFullScreen())
			? 0
			: 12;
		if (topRadius > 0) {
			p.setRenderHint(QPainter::Antialiasing, true);
			QPainterPath clipPath;
			const qreal w = width();
			const qreal h = height();
			const qreal r = std::min<qreal>(topRadius, std::min(w * 0.5, h));
			clipPath.moveTo(0.0, h);
			clipPath.lineTo(0.0, r);
			clipPath.arcTo(QRectF(0.0, 0.0, 2.0 * r, 2.0 * r), 180.0, -90.0);
			clipPath.lineTo(w - r, 0.0);
			clipPath.arcTo(QRectF(w - 2.0 * r, 0.0, 2.0 * r, 2.0 * r), 90.0, -90.0);
			clipPath.lineTo(w, h);
			clipPath.closeSubpath();
			p.setClipPath(clipPath);
		}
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
		if (topRadius > 0 && dialog_) {
			const auto *cornerOverlay = dialog_->findChild<QWidget *>(
				QStringLiteral("linuxWindowCornerOverlay"),
				Qt::FindDirectChildrenOnly);
			if (!cornerOverlay || !cornerOverlay->isVisible()) {
				p.setRenderHint(QPainter::Antialiasing, true);
				QColor borderCol = color(ColorRole::Border);
				borderCol.setAlpha(dialog_->isActiveWindow() ? 180 : 140);
				p.setPen(QPen(borderCol, 1.0));
				p.setBrush(Qt::NoBrush);
				const QRectF dialogStroke = QRectF(dialog_->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
				p.drawRoundedRect(dialogStroke, topRadius - 0.5, topRadius - 0.5);
			}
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

#if !defined(Q_OS_WIN)
struct WidgetNativeSurfaceAccess : QWidget {
	static void destroyTopLevel(QWidget &widget) {
		(widget.*(&WidgetNativeSurfaceAccess::destroy))(true, false);
	}
	static void createTopLevel(QWidget &widget) {
		(widget.*(&WidgetNativeSurfaceAccess::create))(0, true, true);
	}
};
#endif

class DialogChromeController final : public QObject {
public:
	explicit DialogChromeController(QDialog &dialog)
		: QObject(&dialog)
		, dialog_(&dialog)
		, isProgress_(qobject_cast<QProgressDialog *>(&dialog) != nullptr)
		, isStdDialog_((qobject_cast<QMessageBox *>(&dialog) != nullptr)
			|| (qobject_cast<QInputDialog *>(&dialog) != nullptr)
			|| isProgress_) {
		setObjectName(QStringLiteral("meetingUiDialogChromeController"));
		dialog.setProperty(kAutoChromeProperty, true);

		const Qt::WindowFlags initialFlags = dialog.windowFlags();
		const bool hadMin = initialFlags.testFlag(Qt::WindowMinimizeButtonHint);
		const bool hadMax = initialFlags.testFlag(Qt::WindowMaximizeButtonHint);
		const bool showClose = !initialFlags.testFlag(Qt::CustomizeWindowHint)
			|| initialFlags.testFlag(Qt::WindowCloseButtonHint);

		Qt::WindowFlags updatedFlags = initialFlags;
		updatedFlags &= ~Qt::WindowContextHelpButtonHint;
		updatedFlags |= Qt::FramelessWindowHint;
#if !defined(Q_OS_WIN)
		const bool recreateNativeSurface =
			dialog.testAttribute(Qt::WA_WState_Created) && !dialog.isVisible();
		if (recreateNativeSurface) {
			WidgetNativeSurfaceAccess::destroyTopLevel(dialog);
		}
#endif
		if (!dialog.testAttribute(Qt::WA_WState_Created) || !dialog.isVisible()) {
			dialog.overrideWindowFlags(updatedFlags);
		}
		dialog.setSizeGripEnabled(false);

		const bool isFixedDialogKind = isStdDialog_;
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
#if !defined(Q_OS_WIN)
		if (recreateNativeSurface && !dialog.testAttribute(Qt::WA_WState_Created)) {
			WidgetNativeSurfaceAccess::createTopLevel(dialog);
		}
#endif

		dialog.installEventFilter(this);
		observeChanges(*this, [this] {
			if (titleBar_) {
				titleBar_->syncState();
			}
			if (dialog_) {
				dialog_->update();
			}
		});
		syncTitleBarGeometry();
	}

protected:
	bool eventFilter(QObject *watched, QEvent *event) override {
		if (watched == dialog_ && dialog_ && titleBar_) {
			switch (event->type()) {
			case QEvent::Paint:
				paintDialogSurface();
				break;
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
				raiseTitleBarBelowOverlay();
				break;
			case QEvent::WindowTitleChange:
			case QEvent::WindowIconChange:
				titleBar_->syncState();
				break;
			case QEvent::DynamicPropertyChange: {
				const auto *propEvent = static_cast<QDynamicPropertyChangeEvent *>(event);
				if (propEvent &&
					(propEvent->propertyName() == "framelessSquareBorder" ||
					 propEvent->propertyName() == "nativeOpaqueFrameless")) {
					syncTitleBarGeometry();
					dialog_->update();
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
	void raiseTitleBarBelowOverlay() {
		if (!dialog_ || !titleBar_) {
			return;
		}
		titleBar_->raise();
		if (auto *cornerOverlay = dialog_->findChild<QWidget *>(
				QStringLiteral("linuxWindowCornerOverlay"),
				Qt::FindDirectChildrenOnly)) {
			cornerOverlay->raise();
		}
	}

	void paintDialogSurface() {
		if (!dialog_) {
			return;
		}
		const QRect bounds = dialog_->rect();
		if (bounds.isEmpty()) {
			return;
		}
		const bool nativeOpaque = dialog_->property("nativeOpaqueFrameless").toBool()
			|| !dialog_->testAttribute(Qt::WA_TranslucentBackground);
		const bool squareBorder = dialog_->property("framelessSquareBorder").toBool()
			&& !dialog_->isMaximized() && !dialog_->isFullScreen();
		const auto *cornerOverlay = dialog_->findChild<QWidget *>(
			QStringLiteral("linuxWindowCornerOverlay"),
			Qt::FindDirectChildrenOnly);
		const bool needFallbackBorder = squareBorder
			|| (!nativeOpaque && !dialog_->isMaximized() && !dialog_->isFullScreen()
				&& (!cornerOverlay || !cornerOverlay->isVisible()));
		if (nativeOpaque && !needFallbackBorder) {
			return;
		}

		QPainter p(dialog_);
		const int radius = (nativeOpaque || squareBorder || dialog_->isMaximized() || dialog_->isFullScreen())
			? 0
			: 12;
		if (!nativeOpaque) {
			const QColor fill = (isStdDialog_ || dialog_->property(kSurfacePaletteProperty).toBool())
				? color(ColorRole::Surface)
				: color(ColorRole::Window);
			if (radius > 0) {
				p.setRenderHint(QPainter::Antialiasing, true);
				QPainterPath path;
				path.addRoundedRect(QRectF(bounds), radius, radius);
				p.fillPath(path, fill);
			} else {
				p.fillRect(bounds, fill);
			}
		}
		if (needFallbackBorder) {
			const QRectF strokeRect = QRectF(bounds).adjusted(0.5, 0.5, -0.5, -0.5);
			p.setBrush(Qt::NoBrush);
			if (radius > 0) {
				p.setRenderHint(QPainter::Antialiasing, true);
				QColor borderCol = color(ColorRole::Border);
				borderCol.setAlpha(dialog_->isActiveWindow() ? 180 : 140);
				p.setPen(QPen(borderCol, 1.0));
				p.drawRoundedRect(strokeRect, radius - 0.5, radius - 0.5);
			} else {
				p.setRenderHint(QPainter::Antialiasing, false);
				p.setPen(QPen(color(ColorRole::Border), 1.0));
				p.drawRect(strokeRect);
			}
		}
	}

	void syncTitleBarGeometry() {
		if (!dialog_ || !titleBar_) {
			return;
		}
		const int inset = dialog_->property("framelessSquareBorder").toBool() ? 1 : 0;
		const int w = std::max(0, dialog_->width() - inset * 2);
		const int h = std::max(0, kAutoTitleBarHeight - inset);
		titleBar_->setGeometry(inset, inset, w, h);
		raiseTitleBarBelowOverlay();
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
	bool isStdDialog_ = false;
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

constexpr auto kAutoExcludeFromCaptureProperty = "cohavoraAutoExcludeFromCapture";

bool strictAncestorExcludesFromCapture(const QWidget *widget) {
	if (!widget) {
		return false;
	}
	for (const QWidget *cur = widget->parentWidget(); cur; cur = cur->parentWidget()) {
		if (cur->property("cohavoraExcludeFromCapture").toBool()) {
			return true;
		}
	}
	const QWindow *win = widget->windowHandle();
	if (!win) {
		if (const QWidget *top = widget->window()) {
			win = top->windowHandle();
		}
	}
	for (const QWindow *cur = win ? win->transientParent() : nullptr; cur; cur = cur->transientParent()) {
		if (cur->property("cohavoraExcludeFromCapture").toBool()) {
			return true;
		}
		for (const QWidget *top : QApplication::topLevelWidgets()) {
			if (top && top->windowHandle() == cur &&
				top->property("cohavoraExcludeFromCapture").toBool()) {
				return true;
			}
		}
	}
	return false;
}

void syncAutoSharePopupExclusion(QWidget &popup) {
	if (strictAncestorExcludesFromCapture(&popup)) {
		if (!popup.property("cohavoraExcludeFromCapture").toBool()) {
			popup.setProperty(kAutoExcludeFromCaptureProperty, true);
		}
		popup.setProperty("cohavoraExcludeFromCapture", true);
		MeetingUI::prepareSharePopup(popup, true);
	} else if (popup.property(kAutoExcludeFromCaptureProperty).toBool()) {
		popup.setProperty(kAutoExcludeFromCaptureProperty, false);
		popup.setProperty("cohavoraExcludeFromCapture", false);
		if (popup.testAttribute(Qt::WA_WState_Created) &&
			Platform::QueryShareOverlayCapabilities().excludeFromCapture) {
			Platform::SetWindowExcludeFromCapture(popup.winId(), false);
		}
	}
}

class ThemeEventFilter final : public QObject {
public:
	using QObject::QObject;

protected:
	bool eventFilter(QObject *watched, QEvent *event) override {
#if !defined(COHAVORA_HAS_COHAVORA_STYLE)
		if (event->type() == QEvent::Polish && !stylingChoice_) {
			if (auto *choice = qobject_cast<QComboBox *>(watched)) {
				QScopedValueRollback<bool> guard(stylingChoice_, true);
				styleChoiceControls(*choice, toneFromWidget(choice));
			}
		}
#endif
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
				syncAutoSharePopupExclusion(*menu);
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
			if (dialog->isWindow()) {
				syncAutoSharePopupExclusion(*dialog);
			}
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
#if defined(COHAVORA_HAS_COHAVORA_STYLE)
		options_.zeroQssMode = true;
		application_.setStyle(new MeetingUI::Style::CohavoraStyle());
		application_.setFont(MeetingUI::Style::fontFor(MeetingUI::Style::TypographyRole::Body));
		const int savedOpacityDelta = std::clamp(
			QSettings().value(QStringLiteral("ui/panelOpacityDelta"), 0).toInt(),
			-32, 28);
		MeetingUI::Style::setPreviewGlassOpacityDelta(savedOpacityDelta);
#endif
		const auto mode = QSettings().value(QString::fromLatin1(kVisualModeSetting)).toString();
		currentMode = visualModeFromId(mode);
		inMeetingVisualEffectsEnabledState =
			QSettings().value(QString::fromLatin1(kInMeetingVisualEffectsSetting), true).toBool();
		loadPersistedCustomThemeSettingsLocked();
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
		effective = resolveEffectiveTheme();
		syncActiveBackdropTokens();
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
	Theme resolveEffectiveTheme() const {
		const auto base = selected == Theme::System ? system_ : selected;
#if defined(COHAVORA_HAS_COHAVORA_STYLE) && COHAVORA_HAS_COHAVORA_STYLE
		if (currentMode == VisualMode::Custom && savedCustomPackage_) {
			const auto toEffectiveTone = [](Theme t) {
				switch (t) {
				case Theme::Dark: return Cohavora::Effects::EffectiveTone::Dark;
				case Theme::Teal: return Cohavora::Effects::EffectiveTone::Teal;
				case Theme::Light:
				default: return Cohavora::Effects::EffectiveTone::Light;
				}
			};
			const auto fromEffectiveTone = [](Cohavora::Effects::EffectiveTone t) {
				switch (t) {
				case Cohavora::Effects::EffectiveTone::Dark: return Theme::Dark;
				case Cohavora::Effects::EffectiveTone::Teal: return Theme::Teal;
				case Cohavora::Effects::EffectiveTone::Light:
				default: return Theme::Light;
				}
			};
			const auto resolved = Cohavora::Effects::resolveEffectiveTone(
				toEffectiveTone(base),
				savedCustomPackage_->tonePolicy,
				savedCustomPackage_->backgroundRgb,
				savedCustomPackage_->luminance.meanLuma);
			return fromEffectiveTone(resolved);
		}
#endif
		return base;
	}
	void syncActiveBackdropTokens() {
#if defined(COHAVORA_HAS_COHAVORA_STYLE)
		if (currentMode == VisualMode::Custom && savedCustomPackage_) {
			MeetingUI::Style::setActiveCustomGlassOverrides(savedCustomPackage_->glass);
			const auto &pkg = *savedCustomPackage_;
			if (pkg.luminance.meanLuma >= 0.f) {
				MeetingUI::Style::setActiveBackgroundLuminance(
					pkg.luminance.meanLuma, pkg.luminance.variance);
				return;
			}
			const auto sha = pkg.sha256;
			const bool hasSha = std::any_of(sha.begin(), sha.end(),
				[](uint8_t b) { return b != 0; });
			if (hasSha && hasCachedCustomLuma_ && cachedCustomLumaSha_ == sha) {
				MeetingUI::Style::setActiveBackgroundLuminance(
					cachedCustomMeanLuma_, cachedCustomVariance_);
				return;
			}
			float meanLuma = -1.f;
			float variance = 0.f;
			const auto *imgBytes = !pkg.posterWebp.empty()
				? &pkg.posterWebp
				: (!pkg.bgDesktopWebp.empty() ? &pkg.bgDesktopWebp : nullptr);
			if (imgBytes) {
				std::vector<uint8_t> rgba;
				int tw = 0, th = 0;
				if (Cohavora::Effects::decodeWebpToRgbaBounded(
						imgBytes->data(), imgBytes->size(), 256, 256,
						rgba, tw, th) &&
					tw > 0 && th > 0 &&
					rgba.size() >= static_cast<size_t>(tw) * static_cast<size_t>(th) * 4u) {
					const auto stats = Cohavora::Effects::computeLuminanceStatsRgba(
						rgba.data(), tw, th);
					meanLuma = stats.meanLuma;
					variance = stats.variance;
				}
				std::vector<uint8_t>{}.swap(rgba);
			}
			if (meanLuma < 0.f) {
				const auto c = Cohavora::Effects::Color::rgb(pkg.backgroundRgb);
				meanLuma = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
				variance = 0.f;
			}
			if (hasSha) {
				cachedCustomLumaSha_ = sha;
				cachedCustomMeanLuma_ = meanLuma;
				cachedCustomVariance_ = variance;
				hasCachedCustomLuma_ = true;
			}
			MeetingUI::Style::setActiveBackgroundLuminance(meanLuma, variance);
			return;
		}
		MeetingUI::Style::clearActiveCustomGlassOverrides();
		const auto winColor = color(ColorRole::Window);
		const float luma = static_cast<float>(
			0.2126 * winColor.redF() + 0.7152 * winColor.greenF() +
			0.0722 * winColor.blueF());
		MeetingUI::Style::setActiveBackgroundLuminance(luma, 0.f);
#endif
	}
	void apply(bool notifySelection = false, bool initial = false) {
		const auto next = resolveEffectiveTheme();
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
			syncActiveBackdropTokens();
			if (notifySelection) notifyObservers();
			return;
		}
		effective = next;
		syncActiveBackdropTokens();
		++generation;
		const auto tone = currentTone();
		const char *nextToneName = toneName(tone);
		for (auto *win : QApplication::topLevelWidgets()) {
			if (win && win->property(kToneProperty).toByteArray() != nextToneName) {
				win->setProperty(kToneProperty, nextToneName);
			}
		}
		application_.setPalette(applicationPalette());
#if defined(COHAVORA_HAS_COHAVORA_STYLE)
		std::vector<QPointer<QWidget>> paletteWidgets;
		std::vector<QPointer<QWidget>> styledPaletteWidgets;
		for (auto *widget : QApplication::allWidgets()) {
			if (!widget) continue;
			if (widget->property(kSurfacePaletteProperty).toBool()) {
				paletteWidgets.emplace_back(widget);
			} else if (widget->property("cohavoraStyledPalette").toBool()) {
				styledPaletteWidgets.emplace_back(widget);
			}
		}
		for (const auto &widget : paletteWidgets) {
			if (widget) applySurfacePalette(*widget, tone);
		}
		if (auto *cohavoraStyle = qobject_cast<MeetingUI::Style::CohavoraStyle *>(QApplication::style())) {
			for (const auto &widget : styledPaletteWidgets) {
				if (widget) {
					cohavoraStyle->applySemanticPalette(widget);
					if (widget->isVisible()) widget->update();
				}
			}
		}
		for (auto *win : QApplication::topLevelWidgets()) {
			if (win && win->isVisible()) {
				applyNativeCorners(*win, tone);
				win->update();
			}
		}
#else
		std::vector<QPointer<QWidget>> widgets;
		for (auto *widget : QApplication::allWidgets()) widgets.emplace_back(widget);
		for (const auto &widget : widgets) {
			if (!widget) continue;
			if (widget->property(kSurfacePaletteProperty).toBool()) applySurfacePalette(*widget, tone);
			if (auto *combo = qobject_cast<QComboBox *>(widget.data())) styleChoiceControls(*combo, tone);
			if (widget->isWindow() && widget->isVisible()) applyNativeCorners(*widget, tone);
			widget->update();
		}
#endif
		notifyObservers();
	}
	bool zeroQssMode() const { return options_.zeroQssMode; }
	void refreshGlassOpacityFast() {
		for (auto *win : QApplication::topLevelWidgets()) {
			if (win && win->isVisible() && !win->isMinimized()) {
				win->update();
			}
		}
	}
	void refreshMetricsFast() {
		++generation;
		application_.setPalette(applicationPalette());
		for (auto *widget : QApplication::topLevelWidgets()) {
			if (widget && widget->isVisible()) {
				widget->update();
				for (auto *child : widget->findChildren<QWidget *>()) {
					if (child && child->isVisible()) {
						child->update();
					}
				}
			}
		}
		notifyObservers();
	}
	void notifyObserversPublic() { notifyObservers(); }
	std::shared_ptr<const Cohavora::Effects::ThemePackage> activeCustomPackage() {
		if (currentMode != VisualMode::Custom) return nullptr;
		ensurePersistedCustomThemeLoaded();
		return currentMode == VisualMode::Custom ? savedCustomPackage_ : nullptr;
	}
	bool hasSavedCustomPackage() {
		ensurePersistedCustomThemeLoaded();
		return savedCustomPackage_ != nullptr;
	}
	QString customThemePath() const { return customThemePath_; }
	QString customThemeDisplayName() {
		ensurePersistedCustomThemeLoaded();
		if (savedCustomPackage_ && !savedCustomPackage_->name.empty()) {
			return QString::fromUtf8(savedCustomPackage_->name.c_str(),
									 int(savedCustomPackage_->name.size()));
		}
		if (!customThemePath_.isEmpty()) return QFileInfo(customThemePath_).completeBaseName();
		return {};
	}
	bool crashFallbackTriggered() const { return crashFallbackTriggered_; }
	void acknowledgeCrashFallback() { crashFallbackTriggered_ = false; }

	void setSavedCustomTheme(std::shared_ptr<const Cohavora::Effects::ThemePackage> pkg,
							 const QString &storedPath,
							 const QString &storedShareCode) {
		beginCustomThemeRequest();
		savedCustomPackage_ = std::move(pkg);
		customPackageLoaded_ = true;
		hasCachedCustomLuma_ = false;
		customThemePath_ = storedPath;
		customThemeShareCode_ = storedShareCode;
		crashFallbackTriggered_ = false;
		currentMode = VisualMode::Custom;
		QSettings settings;
		writeSettingIfChanged(settings, kVisualModeSetting, visualModeId(currentMode));
		writeSettingIfChanged(settings, kCustomThemePathSetting, customThemePath_);
		writeSettingIfChanged(settings, kCustomThemeShareSetting, customThemeShareCode_);
		if (settings.contains(QString::fromLatin1(kPendingCustomThemeSetting))) {
			settings.remove(QString::fromLatin1(kPendingCustomThemeSetting));
		}
		apply(true, true);
	}

	void clearSavedCustomTheme() {
		beginCustomThemeRequest();
		savedCustomPackage_.reset();
		customPackageLoaded_ = true;
		hasCachedCustomLuma_ = false;
		customThemePath_.clear();
		customThemeShareCode_.clear();
		QSettings settings;
		writeSettingIfChanged(settings, kCustomThemePathSetting, QString());
		writeSettingIfChanged(settings, kCustomThemeShareSetting, QString());
		if (currentMode == VisualMode::Custom) {
			currentMode = VisualMode::Simple;
			writeSettingIfChanged(settings, kVisualModeSetting, visualModeId(currentMode));
		}
		apply(true, true);
	}

	void loadPersistedCustomThemeSettingsLocked() {
#if defined(COHAVORA_HAS_COHAVORA_STYLE) && COHAVORA_HAS_COHAVORA_STYLE
		QSettings settings;
		customThemePath_ = settings.value(QString::fromLatin1(kCustomThemePathSetting)).toString().trimmed();
		customThemeShareCode_ = settings.value(QString::fromLatin1(kCustomThemeShareSetting)).toString().trimmed();
		savedCustomPackage_.reset();
		customPackageLoaded_ = false;
		if (currentMode == VisualMode::Custom) {
			ensurePersistedCustomThemeLoaded();
		}
#endif
	}

	void ensurePersistedCustomThemeLoaded() {
#if defined(COHAVORA_HAS_COHAVORA_STYLE) && COHAVORA_HAS_COHAVORA_STYLE
		if (customPackageLoaded_) return;
		customPackageLoaded_ = true;
		QSettings settings;
		const QString pending = settings.value(QString::fromLatin1(kPendingCustomThemeSetting)).toString().trimmed();
		std::shared_ptr<Cohavora::Effects::ThemePackage> loaded;

		if (!customThemePath_.isEmpty() && QFileInfo::exists(customThemePath_)) {
			QFile f(customThemePath_);
			if (f.open(QIODevice::ReadOnly) && f.size() <= qint64(Cohavora::Effects::kMaxArchiveBytes)) {
				const QByteArray bytes = f.readAll();
				auto pkg = std::make_shared<Cohavora::Effects::ThemePackage>();
				if (Cohavora::Effects::parseThemePackageFromZip(
						reinterpret_cast<const uint8_t *>(bytes.constData()),
						static_cast<size_t>(bytes.size()), *pkg).ok) {
					loaded = std::move(pkg);
				}
			}
		} else if (!customThemeShareCode_.isEmpty()) {
			auto pkg = std::make_shared<Cohavora::Effects::ThemePackage>();
			const QByteArray utf8 = customThemeShareCode_.toUtf8();
			if (Cohavora::Effects::parseThemeShareCode(
					std::string_view(utf8.constData(), static_cast<size_t>(utf8.size())),
					*pkg).ok) {
				loaded = std::move(pkg);
			}
		}

		if (!pending.isEmpty() && currentMode == VisualMode::Custom) {
			bool hashMatches = !loaded;
			if (loaded) {
				const auto loadedHash = Cohavora::Effects::effectivePackageHash(*loaded);
				const QString loadedHashHex = QString::fromLatin1(
					QByteArray(reinterpret_cast<const char *>(loadedHash.data()),
							   static_cast<int>(loadedHash.size())).toHex());
				hashMatches = (pending.compare(loadedHashHex, Qt::CaseInsensitive) == 0);
			}
			settings.remove(QString::fromLatin1(kPendingCustomThemeSetting));
			if (hashMatches) {
				currentMode = VisualMode::Simple;
				writeSettingIfChanged(settings, kVisualModeSetting, visualModeId(currentMode));
				crashFallbackTriggered_ = true;
				savedCustomPackage_.reset();
				return;
			}
		}
		savedCustomPackage_ = std::move(loaded);
		if (currentMode == VisualMode::Custom && !savedCustomPackage_) {
			currentMode = VisualMode::Simple;
			writeSettingIfChanged(settings, kVisualModeSetting, visualModeId(currentMode));
		}
#endif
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
	Theme system_ = Theme::Light;
#if defined(Q_OS_LINUX)
	LinuxSystemTheme *linuxSystemTheme_ = nullptr;
#endif
	std::vector<Observer> observers_;
	quint64 observerId_ = 0;
	std::shared_ptr<const Cohavora::Effects::ThemePackage> savedCustomPackage_;
	bool customPackageLoaded_ = false;
	std::array<uint8_t, 32> cachedCustomLumaSha_{};
	float cachedCustomMeanLuma_ = -1.f;
	float cachedCustomVariance_ = 0.f;
	bool hasCachedCustomLuma_ = false;
	QString customThemePath_;
	QString customThemeShareCode_;
	bool crashFallbackTriggered_ = false;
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
	content->setAutoFillBackground(false);
	if (auto *vp = scroll->viewport()) {
		vp->setAutoFillBackground(false);
	}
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

VisualMode visualModeFromId(const QString &id) {
	if (id == QStringLiteral("off") || id == QStringLiteral("simple")) return VisualMode::Simple;
	// Value 2 (former "moonlight") is reserved/removed; fall back safely to Nebula.
	if (id == QStringLiteral("moonlight") || id == QStringLiteral("nebula")) return VisualMode::Nebula;
	if (id == QStringLiteral("tide")) return VisualMode::Tide;
	if (id == QStringLiteral("aurora")) return VisualMode::Aurora;
	if (id == QStringLiteral("orbit")) return VisualMode::Orbit;
	if (id == QStringLiteral("bokeh")) return VisualMode::Bokeh;
	if (id == QStringLiteral("contours")) return VisualMode::Contours;
	if (id == QStringLiteral("custom")) return VisualMode::Custom;
	return VisualMode::Simple;
}

QString visualModeId(VisualMode mode) {
	switch (mode) {
	case VisualMode::Simple: return QStringLiteral("off");
	case VisualMode::Tide: return QStringLiteral("tide");
	case VisualMode::Aurora: return QStringLiteral("aurora");
	case VisualMode::Orbit: return QStringLiteral("orbit");
	case VisualMode::Bokeh: return QStringLiteral("bokeh");
	case VisualMode::Contours: return QStringLiteral("contours");
	case VisualMode::Custom: return QStringLiteral("custom");
	case VisualMode::Nebula:
	default: return QStringLiteral("nebula");
	}
}

VisualMode visualMode() { return currentMode; }

void setVisualMode(VisualMode mode) {
	Q_ASSERT(!qApp || QThread::currentThread() == qApp->thread());
	beginCustomThemeRequest();
	if (!runtime || mode == currentMode) return;
	currentMode = mode;
	if (currentMode == VisualMode::Custom) {
		runtime->ensurePersistedCustomThemeLoaded();
	}
	const QString modeId = visualModeId(currentMode);
	QSettings settings;
	if (settings.value(QString::fromLatin1(kVisualModeSetting)).toString() != modeId) {
		settings.setValue(QString::fromLatin1(kVisualModeSetting), modeId);
	}
	runtime->apply(true, true);
}

bool inMeetingVisualEffectsEnabled() {
	return inMeetingVisualEffectsEnabledState;
}

void setInMeetingVisualEffectsEnabled(bool enabled) {
	Q_ASSERT(!qApp || QThread::currentThread() == qApp->thread());
	if (!runtime || inMeetingVisualEffectsEnabledState == enabled) return;
	inMeetingVisualEffectsEnabledState = enabled;
	QSettings settings;
	writeSettingIfChanged(settings, kInMeetingVisualEffectsSetting, enabled);
	runtime->apply(false, true);
}

bool isZeroQssMode() { return runtime && runtime->zeroQssMode(); }

bool isHighContrastActive() {
#if defined(Q_OS_WIN)
	HIGHCONTRASTW hc{};
	hc.cbSize = sizeof(hc);
	if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0)) {
		return (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
	}
#endif
	return false;
}

void markStyleMigrated(QWidget &topLevelWindow) {
	topLevelWindow.setProperty(kStyleMigratedProperty, true);
	topLevelWindow.setProperty(kNoAutoChromeProperty, true);
}

void notifyVisualMetricsChanged() {
	Q_ASSERT(!qApp || QThread::currentThread() == qApp->thread());
	if (!runtime) return;
	runtime->refreshMetricsFast();
}

void notifyGlassOpacityChanged() {
	Q_ASSERT(!qApp || QThread::currentThread() == qApp->thread());
	if (!runtime) return;
	runtime->refreshGlassOpacityFast();
}

std::shared_ptr<const Cohavora::Effects::ThemePackage> activeThemePackage() {
	return runtime ? runtime->activeCustomPackage() : nullptr;
}

bool hasSavedCustomTheme() {
	return runtime && runtime->hasSavedCustomPackage();
}

QString customThemePath() {
	return runtime ? runtime->customThemePath() : QString();
}

QString customThemeDisplayName() {
	return runtime ? runtime->customThemeDisplayName() : QString();
}

static std::atomic<uint64_t> g_customThemeRequestSeq{0};

uint64_t beginCustomThemeRequest() {
	return g_customThemeRequestSeq.fetch_add(1, std::memory_order_acq_rel) + 1;
}

uint64_t currentCustomThemeRequestId() {
	return g_customThemeRequestSeq.load(std::memory_order_acquire);
}

PreparedThemeFile prepareThemeFromFile(const QString &filePath) {
	PreparedThemeFile out;
#if defined(COHAVORA_HAS_COHAVORA_STYLE) && COHAVORA_HAS_COHAVORA_STYLE
	const QFileInfo fi(filePath);
	if (!fi.exists() || !fi.isFile()) {
		out.result = {false, "FILE_NOT_FOUND", "Theme file does not exist."};
		return out;
	}
	if (fi.size() <= 0 || fi.size() > qint64(Cohavora::Effects::kMaxArchiveBytes)) {
		out.result = {false, "ARCHIVE_TOO_LARGE", "Theme file exceeds 20 MB size limit."};
		return out;
	}
	QFile f(filePath);
	if (!f.open(QIODevice::ReadOnly)) {
		out.result = {false, "FILE_OPEN_FAILED", "Failed to read theme file."};
		return out;
	}
	const QByteArray raw = f.readAll();
	if (raw.size() <= 0 || raw.size() > qint64(Cohavora::Effects::kMaxArchiveBytes)) {
		out.result = {false, "ARCHIVE_TOO_LARGE", "Theme file exceeds 20 MB size limit."};
		return out;
	}
	std::vector<uint8_t> canonicalZip;
	if (fi.suffix().compare(QLatin1String("json"), Qt::CaseInsensitive) == 0) {
		Cohavora::Effects::ThemePackage parsedJson;
		auto res = Cohavora::Effects::parseThemePackageFromJson(
			std::string_view(raw.constData(), static_cast<size_t>(raw.size())), parsedJson);
		if (!res.ok) {
			out.result = res;
			return out;
		}
		res = Cohavora::Effects::encodeThemePackageToZip(parsedJson, canonicalZip);
		if (!res.ok) {
			out.result = res;
			return out;
		}
	} else {
		canonicalZip.assign(
			reinterpret_cast<const uint8_t *>(raw.constData()),
			reinterpret_cast<const uint8_t *>(raw.constData()) + raw.size());
	}
	auto verified = std::make_shared<Cohavora::Effects::ThemePackage>();
	const auto zipRes = Cohavora::Effects::parseThemePackageFromZip(
		canonicalZip.data(), canonicalZip.size(), *verified);
	if (!zipRes.ok) {
		out.result = zipRes;
		return out;
	}
	out.zipBytes = std::move(canonicalZip);
	out.verifiedPackage = std::move(verified);
	out.result = {true, "", ""};
	return out;
#else
	Q_UNUSED(filePath);
	out.result = {false, "UNAVAILABLE", "Custom themes are unavailable in this configuration."};
	return out;
#endif
}

Cohavora::Effects::ValidationResult commitPreparedThemeFile(
	PreparedThemeFile &&prepared, uint64_t requestId) {
#if defined(COHAVORA_HAS_COHAVORA_STYLE) && COHAVORA_HAS_COHAVORA_STYLE
	if (requestId != 0 && requestId != currentCustomThemeRequestId()) {
		return {false, "STALE_REQUEST", ""};
	}
	if (!prepared.result.ok || prepared.zipBytes.empty() || !prepared.verifiedPackage) {
		return prepared.result.ok
			? Cohavora::Effects::ValidationResult{false, "INVALID_PACKAGE", "Prepared theme package is empty."}
			: prepared.result;
	}
	const QString destPath = themesStorageDirectory() + QStringLiteral("/active_custom.cohatheme");
	if (!saveBytesAtomically(destPath, prepared.zipBytes.data(), prepared.zipBytes.size())) {
		return {false, "WRITE_FAILED", "Failed to store imported theme package."};
	}
	std::vector<uint8_t>{}.swap(prepared.zipBytes);
	if (runtime) {
		runtime->setSavedCustomTheme(std::move(prepared.verifiedPackage), destPath, QString());
	}
	return {true, "", ""};
#else
	Q_UNUSED(prepared);
	Q_UNUSED(requestId);
	return {false, "UNAVAILABLE", "Custom themes are unavailable in this configuration."};
#endif
}

Cohavora::Effects::ValidationResult importThemeFromFile(const QString &filePath) {
	return commitPreparedThemeFile(prepareThemeFromFile(filePath), 0);
}

Cohavora::Effects::ValidationResult importThemeFromShareCode(const QString &shareCode) {
#if defined(COHAVORA_HAS_COHAVORA_STYLE) && COHAVORA_HAS_COHAVORA_STYLE
	const QString trimmed = shareCode.trimmed();
	const QByteArray utf8 = trimmed.toUtf8();
	auto pkg = std::make_shared<Cohavora::Effects::ThemePackage>();
	const auto res = Cohavora::Effects::parseThemeShareCode(
		std::string_view(utf8.constData(), static_cast<size_t>(utf8.size())), *pkg);
	if (!res.ok) return res;
	if (runtime) {
		runtime->setSavedCustomTheme(std::move(pkg), QString(), trimmed);
	}
	return {true, "", ""};
#else
	Q_UNUSED(shareCode);
	return {false, "UNAVAILABLE", "Custom themes are unavailable in this configuration."};
#endif
}

PreparedLocalWallpaper prepareLocalWallpaper(
	const QString &imagePath,
	int blurRadiusPx,
	int brightnessPercent,
	Cohavora::Effects::LayerType overlayEffect,
	bool enablePointerRepel) {
	PreparedLocalWallpaper out;
#if defined(COHAVORA_HAS_COHAVORA_STYLE) && COHAVORA_HAS_COHAVORA_STYLE
	const QFileInfo fi(imagePath);
	if (!fi.exists() || !fi.isFile()) {
		out.result = {false, "FILE_NOT_FOUND", "Wallpaper image does not exist."};
		return out;
	}
	QImageReader reader(imagePath);
	reader.setAutoTransform(true);
	if (!reader.canRead()) {
		out.result = {false, "UNSUPPORTED_IMAGE", "Unsupported wallpaper image format."};
		return out;
	}
	const QSize origSize = reader.size();
	if (origSize.isValid()) {
		const QSize scaled = boundedScaledSize(
			origSize, 2560, 1440, static_cast<uint64_t>(Cohavora::Effects::kMaxImagePixels));
		reader.setScaledSize(scaled);
	}
	QImage decoded = reader.read();
	if (decoded.isNull()) {
		out.result = {false, "DECODE_FAILED", "Failed to decode wallpaper image."};
		return out;
	}
	if (decoded.width() > 2560 || decoded.height() > 1440 ||
		uint64_t(decoded.width()) * uint64_t(decoded.height()) >
			static_cast<uint64_t>(Cohavora::Effects::kMaxImagePixels)) {
		decoded = decoded.scaled(
			boundedScaledSize(decoded.size(), 2560, 1440,
							  static_cast<uint64_t>(Cohavora::Effects::kMaxImagePixels)),
			Qt::KeepAspectRatio, Qt::SmoothTransformation);
	}

	QImage rgbaImg = decoded.convertToFormat(QImage::Format_RGBA8888);
	decoded = QImage{};
	if (rgbaImg.isNull()) {
		out.result = {false, "CONVERT_FAILED", "Failed to prepare RGBA image."};
		return out;
	}

	const int w = rgbaImg.width();
	const int h = rgbaImg.height();
	std::vector<uint8_t> desktopRgba(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
	for (int y = 0; y < h; ++y) {
		std::memcpy(desktopRgba.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 4u,
					rgbaImg.constScanLine(y), static_cast<size_t>(w) * 4u);
	}
	rgbaImg = QImage{};

	const int clampedBright = std::clamp(brightnessPercent, 20, 150);
	if (clampedBright != 100) {
		const float factor = static_cast<float>(clampedBright) / 100.f;
		for (size_t i = 0; i + 3 < desktopRgba.size(); i += 4) {
			desktopRgba[i + 0] = static_cast<uint8_t>(std::clamp(desktopRgba[i + 0] * factor, 0.f, 255.f));
			desktopRgba[i + 1] = static_cast<uint8_t>(std::clamp(desktopRgba[i + 1] * factor, 0.f, 255.f));
			desktopRgba[i + 2] = static_cast<uint8_t>(std::clamp(desktopRgba[i + 2] * factor, 0.f, 255.f));
		}
	}
	if (blurRadiusPx > 0) {
		blur3PassRgba(desktopRgba, w, h, blurRadiusPx);
	}

	Cohavora::Effects::ThemePackage pkg;
	pkg.version = 1;
	pkg.id = "local-wallpaper";
	pkg.name = fi.completeBaseName().left(64).toUtf8().toStdString();
	if (pkg.name.empty()) pkg.name = "Local Wallpaper";
	pkg.author = "User";
	pkg.tonePolicy = Cohavora::Effects::TonePolicy::Auto;
	pkg.backgroundRgb = 0xFF0A1424u;
	pkg.luminance = Cohavora::Effects::computeLuminanceStatsRgba(desktopRgba.data(), w, h);

	if (!Cohavora::Effects::encodeRgbaToWebp(desktopRgba.data(), w, h, w * 4, 86.f, pkg.bgDesktopWebp)) {
		out.result = {false, "WEBP_ENCODE_FAILED", "Failed to encode wallpaper image."};
		return out;
	}

	QImage tempDesktop(desktopRgba.data(), w, h, w * 4, QImage::Format_RGBA8888);
	const QSize posterSize = boundedScaledSize(QSize(w, h), 320, 180, 320u * 180u);
	QImage posterImg = tempDesktop.scaled(posterSize, Qt::KeepAspectRatio, Qt::SmoothTransformation)
						   .convertToFormat(QImage::Format_RGBA8888);
	if (!posterImg.isNull()) {
		Cohavora::Effects::encodeRgbaToWebp(posterImg.constBits(), posterImg.width(),
											posterImg.height(), posterImg.bytesPerLine(),
											80.f, pkg.posterWebp);
	}
	posterImg = QImage{};

	if (w > 1080 || h > 1920) {
		const QSize mobileSize = boundedScaledSize(QSize(w, h), 1080, 1920, 1080u * 1920u);
		QImage mobileImg = tempDesktop.scaled(mobileSize, Qt::KeepAspectRatio, Qt::SmoothTransformation)
							   .convertToFormat(QImage::Format_RGBA8888);
		if (!mobileImg.isNull()) {
			Cohavora::Effects::encodeRgbaToWebp(mobileImg.constBits(), mobileImg.width(),
												mobileImg.height(), mobileImg.bytesPerLine(),
												82.f, pkg.bgMobileWebp);
		}
		mobileImg = QImage{};
	}
	tempDesktop = QImage{};
	std::vector<uint8_t>{}.swap(desktopRgba);

	Cohavora::Effects::LayerSpec imgLayer;
	imgLayer.type = Cohavora::Effects::LayerType::Image;
	imgLayer.assetPath = "assets/bg_desktop.webp";
	imgLayer.opacity = 1.f;
	imgLayer.blend = Cohavora::Effects::BlendMode::Normal;
	imgLayer.title = "Wallpaper";
	pkg.layers.push_back(std::move(imgLayer));

	if (overlayEffect != Cohavora::Effects::LayerType::Image &&
		overlayEffect != Cohavora::Effects::LayerType::Gradient) {
		Cohavora::Effects::LayerSpec fxLayer;
		fxLayer.type = overlayEffect;
		fxLayer.blend = Cohavora::Effects::BlendMode::Screen;
		fxLayer.opacity = 0.6f;
		fxLayer.count = 450;
		fxLayer.reaction = enablePointerRepel
			? Cohavora::Effects::PointerReaction::Repel
			: Cohavora::Effects::PointerReaction::None;
		fxLayer.title = "Dynamic Overlay";
		pkg.layers.push_back(std::move(fxLayer));
	}

	const auto packRes = Cohavora::Effects::encodeThemePackageToZip(pkg, out.zipBytes);
	if (!packRes.ok) {
		std::vector<uint8_t>{}.swap(out.zipBytes);
		out.result = packRes;
		return out;
	}

	auto verified = std::make_shared<Cohavora::Effects::ThemePackage>();
	const auto parseRes = Cohavora::Effects::parseThemePackageFromZip(
		out.zipBytes.data(), out.zipBytes.size(), *verified);
	if (!parseRes.ok) {
		std::vector<uint8_t>{}.swap(out.zipBytes);
		out.result = parseRes;
		return out;
	}

	out.verifiedPackage = std::move(verified);
	out.result = {true, "", ""};
	return out;
#else
	Q_UNUSED(imagePath);
	Q_UNUSED(blurRadiusPx);
	Q_UNUSED(brightnessPercent);
	Q_UNUSED(overlayEffect);
	Q_UNUSED(enablePointerRepel);
	out.result = {false, "UNAVAILABLE", "Wallpaper import is unavailable in this configuration."};
	return out;
#endif
}

Cohavora::Effects::ValidationResult commitPreparedLocalWallpaper(
	PreparedLocalWallpaper &&prepared, uint64_t requestId) {
#if defined(COHAVORA_HAS_COHAVORA_STYLE) && COHAVORA_HAS_COHAVORA_STYLE
	if (requestId != 0 && requestId != currentCustomThemeRequestId()) {
		return {false, "STALE_REQUEST", ""};
	}
	if (!prepared.result.ok || prepared.zipBytes.empty() || !prepared.verifiedPackage) {
		return prepared.result.ok
			? Cohavora::Effects::ValidationResult{false, "INVALID_PACKAGE", "Prepared wallpaper package is empty."}
			: prepared.result;
	}
	const QString destPath = themesStorageDirectory() + QStringLiteral("/custom_wallpaper.cohatheme");
	if (!saveBytesAtomically(destPath, prepared.zipBytes.data(), prepared.zipBytes.size())) {
		return {false, "WRITE_FAILED", "Failed to save baked wallpaper theme."};
	}
	std::vector<uint8_t>{}.swap(prepared.zipBytes);
	if (runtime) {
		runtime->setSavedCustomTheme(std::move(prepared.verifiedPackage), destPath, QString());
	}
	return {true, "", ""};
#else
	Q_UNUSED(prepared);
	return {false, "UNAVAILABLE", "Wallpaper import is unavailable in this configuration."};
#endif
}

Cohavora::Effects::ValidationResult importLocalWallpaper(
	const QString &imagePath,
	int blurRadiusPx,
	int brightnessPercent,
	Cohavora::Effects::LayerType overlayEffect,
	bool enablePointerRepel) {
	auto prepared = prepareLocalWallpaper(
		imagePath, blurRadiusPx, brightnessPercent, overlayEffect, enablePointerRepel);
	return commitPreparedLocalWallpaper(std::move(prepared));
}

void clearCustomTheme() {
	Q_ASSERT(!qApp || QThread::currentThread() == qApp->thread());
	if (runtime) runtime->clearSavedCustomTheme();
}

bool customThemeCrashFallbackTriggered() {
	return runtime && runtime->crashFallbackTriggered();
}

void acknowledgeCustomThemeCrashFallback() {
	if (runtime) runtime->acknowledgeCrashFallback();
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

// Each show owns one wait. Invalidate it synchronously, even if deleteLater()
// and an already queued first-frame notification run in the next event loop.
class PendingWindowFade final : public QObject {
public:
	explicit PendingWindowFade(QWidget &window) : QObject(&window) {
		setObjectName(name());
		window.installEventFilter(this);
	}

	static void cancel(QWidget &window) {
		if (auto *wait = dynamic_cast<PendingWindowFade *>(
				window.findChild<QObject *>(name(), Qt::FindDirectChildrenOnly))) {
			wait->finish();
		}
	}

	bool finish() {
		if (!active_) {
			return false;
		}
		active_ = false;
		parent()->removeEventFilter(this);
		setObjectName(QString());
		deleteLater();
		return true;
	}

private:
	static QString name() { return QStringLiteral("cohavoraPendingWindowFade"); }

	bool eventFilter(QObject *watched, QEvent *event) override {
		if (event->type() == QEvent::Hide && finish()) {
			static_cast<QWidget *>(watched)->setWindowOpacity(1.0);
		}
		return false;
	}

	bool active_ = true;
};

const auto kFadeAnimName = QStringLiteral("cohavoraWindowFadeAnim");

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
	PendingWindowFade::cancel(window);
	if (auto *anim = window.findChild<QVariantAnimation *>(
			kFadeAnimName, Qt::FindDirectChildrenOnly)) {
		anim->stop();
	}
	if (!supportsWindowFadeIn()) {
		if (window.windowOpacity() < 1.0) {
			window.setWindowOpacity(1.0);
		}
		return false;
	}
	window.setWindowOpacity(0.0);
	return true;
}

void startWindowFadeIn(QWidget &window, int durationMs) {
	PendingWindowFade::cancel(window);
	auto *anim = window.findChild<QVariantAnimation *>(kFadeAnimName, Qt::FindDirectChildrenOnly);
	if (anim) {
		anim->stop();
	}
	if (!supportsWindowFadeIn() || durationMs <= 0) {
		if (window.windowOpacity() < 1.0) {
			window.setWindowOpacity(1.0);
		}
		return;
	}
	if (!anim) {
		anim = new QVariantAnimation(&window);
		anim->setObjectName(kFadeAnimName);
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

void startWindowFadeInWhenReady(QWidget &window, int durationMs, int maxWaitMs) {
#if defined(COHAVORA_HAS_COHAVORA_STYLE) && COHAVORA_HAS_COHAVORA_STYLE
	PendingWindowFade::cancel(window);
	if (!supportsWindowFadeIn() || durationMs <= 0) {
		startWindowFadeIn(window, durationMs);
		return;
	}
	QWidget *effectLayer = window.findChild<QWidget *>(
		QStringLiteral("cohavoraEffectBackground"),
		Qt::FindDirectChildrenOnly);
	if (!effectLayer || !effectLayer->isVisible() || isEffectFirstFrameSettled(effectLayer)) {
		startWindowFadeIn(window, durationMs);
		return;
	}
	auto *wait = new PendingWindowFade(window);
	const QPointer<QWidget> weakWindow(&window);
	auto reveal = [weakWindow, wait, durationMs]() {
		if (!weakWindow || !wait->finish()) {
			return;
		}
		if (weakWindow->isVisible()) {
			startWindowFadeIn(*weakWindow, durationMs);
		} else if (weakWindow->windowOpacity() < 1.0) {
			weakWindow->setWindowOpacity(1.0);
		}
	};
	// Cap startup wait so software rendering or driver stalls never leave
	// a window invisible.
	QTimer::singleShot(std::max(0, maxWaitMs), wait, reveal);
	observeEffectFirstFrame(effectLayer, wait, reveal);
#else
	Q_UNUSED(maxWaitMs);
	startWindowFadeIn(window, durationMs);
#endif
}

void showWithFade(QWidget &window, int durationMs) {
	const bool fadePrepared = prepareWindowFadeIn(window);
	window.show();
	if (fadePrepared) {
		startWindowFadeInWhenReady(window, durationMs);
	}
}

} // namespace MeetingUI::AppTheme
