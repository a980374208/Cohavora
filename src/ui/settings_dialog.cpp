// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/visual_mode.h"
#include "src/ui/whiteboard/accessible_combo_box.h"
#include <QtCore/QCoreApplication>
#include "src/ui/app_branding.h"
#include "src/ui/app_theme.h"
#include "src/ui/app_translation.h"
#include "src/ui/translation_pack_downloader.h"
#include "src/ui/app_icons.h"
#include "src/ui/settings_dialog.h"
#include "src/platform/share_overlay_support.h"
#include "src/platform/uia_window_cleanup.h"
#include "src/ui/copilot_settings_page.h"
#include "src/ui/detail/settings_ui_helpers.h"
#include "src/ui/screen_share_quality_controls.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"
#include "src/ui/theme_gallery_delegate.h"
#include "src/ui/theme_gallery_model.h"
#include "src/update/update_service.h"
#include "src/visual_effects/theme_package.h"
#include <QtWidgets/QFileDialog>

#include "src/core/room.h"
#include "src/core/session_shutdown_service.h"
#include "src/e2ee/meeting_encryption.h"
#include "src/media/camera_source_manager.h"
#include "src/media/uplink_noise_suppressor.h"
#include "src/net/account_credentials_policy.h"
#include "src/telemetry/diagnostic_pipeline.h"
#include "src/ui/audio_device_test_controller.h"
#include "src/ui/camera_preview_widget.h"
#include "src/ui/effects/effects_schema_form_widget.h"
#include "src/ui/effects/video_effects_dialog.h"
#include "src/ui/effects/video_effects_panel_widget.h"
#include "src/plugin/builtin/builtin_audio_denoise_plugin.h"
#include "src/plugin/plugin_host.h"
#include "src/plugin/pack/model_pack_manager.h"
#include "src/plugin/video/video_effect_controller.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QSignalBlocker>
#include <QtCore/QPointer>
#include <QtCore/QThread>
#include <QtCore/QThreadPool>
#include <QtCore/QTimer>
#include <QtCore/QVariant>
#include <QtCore/qscopeguard.h>
#include <QtGui/QClipboard>
#include <QtGui/QCloseEvent>
#include <QtGui/QIcon>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPixmap>
#include <QtGui/QRegion>
#include <QtGui/QWheelEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QAbstractSpinBox>
#include <QtWidgets/QButtonGroup>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDoubleSpinBox>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QFrame>
#include <QtWidgets/QGridLayout>
#include <QtWidgets/QHBoxLayout>
#include <QtCore/QAbstractListModel>
#include <QtCore/QItemSelectionModel>
#include <QtCore/QScopedValueRollback>
#include <QtCore/QSettings>
#include <QtWidgets/QLabel>
#include <QtWidgets/QListView>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QProgressBar>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QRadioButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QSlider>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QStackedLayout>
#include <QtWidgets/QStackedWidget>
#include <QtWidgets/QStyle>
#include <QtWidgets/QStyleOptionViewItem>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QToolTip>
#include <QtWidgets/QVBoxLayout>
#include <QtGui/QStandardItemModel>
#include "src/rtc/webrtc_manager.h"
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
#include "src/rtc/linux/linux_encoder_capability_controller.h"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <utility>


namespace MeetingUI {
namespace {

#ifdef Q_OS_WIN
constexpr bool kAudioDeviceTestsSupported = true;
#else
constexpr bool kAudioDeviceTestsSupported = false;
#endif

constexpr auto kDeviceIdRole = Qt::UserRole;
constexpr auto kDevicePendingRole = Qt::UserRole + 1;
constexpr auto kWidthRole = Qt::UserRole;
constexpr auto kHeightRole = Qt::UserRole + 1;
constexpr auto kFpsRole = Qt::UserRole + 2;
constexpr auto kSurfaceRadius = 12;
constexpr auto kTitleBarHeight = 56;

Window::AppDialogOptions settingsDialogOptions() {
	Window::AppDialogOptions opts;
	opts.preferredSize = QSize(900, 680);
	opts.cornerRadius = kSurfaceRadius;
	opts.resizable = true;
	opts.showMinimizeButton = false;
	opts.showMaximizeButton = false;
	opts.showCloseButton = true;
	opts.useBuiltInTitleBar = false;
	opts.adaptiveScroll = true;
	opts.enableEffectBackdrop = true;
	opts.effectScene = Cohavora::Effects::Scene::FullWindow;
	opts.coverage = Window::SurfaceCoverage::FullWindow;
	return opts;
}

void setLegacyVariantAndSemantic(
		QWidget *widget,
		const char *,
		Style::SemanticState semanticState) {
	if (!widget) {
		return;
	}
	Style::setSemanticState(*widget, semanticState);
}

constexpr int kBasePanelOpacityPercent = 72;
constexpr int kMinPanelOpacityPercent = 40;
constexpr int kMaxPanelOpacityPercent = 100;

int panelOpacityPercentFromDelta(int deltaPercent) {
	return std::clamp(kBasePanelOpacityPercent + deltaPercent,
		kMinPanelOpacityPercent, kMaxPanelOpacityPercent);
}

int panelOpacityDeltaFromPercent(int opacityPercent) {
	return std::clamp(opacityPercent, kMinPanelOpacityPercent, kMaxPanelOpacityPercent)
		- kBasePanelOpacityPercent;
}

QString formatPanelOpacityPercent(int opacityPercent) {
	return QStringLiteral("%1%").arg(
		std::clamp(opacityPercent, kMinPanelOpacityPercent, kMaxPanelOpacityPercent));
}

void persistPanelOpacityDeltaIfChanged(int deltaPercent) {
	QSettings settings;
	const QString key = QStringLiteral("ui/panelOpacityDelta");
	if (!settings.contains(key) || settings.value(key).toInt() != deltaPercent) {
		settings.setValue(key, deltaPercent);
	}
}

#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
QString linuxEncoderCapabilityHint(const livekit::VideoEncoderBackendCapability& capability) {
	using Reason = livekit::LinuxEncoderCapabilityReason;
	const char* text = QT_TRANSLATE_NOOP("MeetingUI", "The encoder could not be initialized.");
	if (capability.probe_ready) text = QT_TRANSLATE_NOOP("MeetingUI", "Initialization succeeded. Encoded output has not been verified.");
	else switch (capability.reason) {
	case Reason::NotCompiled: text = QT_TRANSLATE_NOOP("MeetingUI", "This encoder is not included in this build."); break;
	case Reason::NotProbed: text = QT_TRANSLATE_NOOP("MeetingUI", "This encoder has not been checked yet."); break;
	case Reason::MissingLibrary: text = QT_TRANSLATE_NOOP("MeetingUI", "The required encoder runtime is missing."); break;
	case Reason::RuntimeIncompatible: text = QT_TRANSLATE_NOOP("MeetingUI", "The installed encoder runtime is incompatible with this build."); break;
	case Reason::NoDevice: text = QT_TRANSLATE_NOOP("MeetingUI", "No matching encoding device is accessible."); break;
	case Reason::PermissionDenied: text = QT_TRANSLATE_NOOP("MeetingUI", "Access to the encoding device was denied."); break;
	case Reason::UnsupportedProfile:
	case Reason::UnsupportedConfiguration: text = QT_TRANSLATE_NOOP("MeetingUI", "The encoding configuration is not supported."); break;
	case Reason::TimedOut: text = QT_TRANSLATE_NOOP("MeetingUI", "Encoder detection timed out. Restart the application before retrying."); break;
	case Reason::RetirementFailed: text = QT_TRANSLATE_NOOP("MeetingUI", "Encoder cleanup could not be confirmed. Restart the application before retrying."); break;
	case Reason::DeviceChanged: text = QT_TRANSLATE_NOOP("MeetingUI", "The selected GPU changed. Restart the application to select a different device."); break;
	case Reason::Cancelled: text = QT_TRANSLATE_NOOP("MeetingUI", "Encoder detection was cancelled."); break;
	default: break;
	}
	return QCoreApplication::translate("MeetingUI", text);
}
#endif

class RoundedSurface final : public QFrame {
public:
	explicit RoundedSurface(QWidget *parent)
		: QFrame(parent) {
	}
};

QLabel *makePageTitle(const QString &text, QWidget *parent) {
	auto *label = new QLabel(text, parent);
	Style::setTypographyRole(*label, Style::TypographyRole::Title);
	label->setFont(Style::fontFor(Style::TypographyRole::Title));
	label->setObjectName(QStringLiteral("pageTitle"));
	return label;
}

QLabel *makeSectionTitle(const QString &text, QWidget *parent) {
	auto *label = new QLabel(text, parent);
	Style::setTypographyRole(*label, Style::TypographyRole::Subtitle);
	label->setFont(Style::fontFor(Style::TypographyRole::Subtitle));
	label->setObjectName(QStringLiteral("sectionTitle"));
	return label;
}

} // namespace

constexpr int kNavGroupHeaderRole = Qt::UserRole + 10;
constexpr int kNavIconKindRole = Qt::UserRole + 11;

struct SettingsNavEntry {
	QString label;
	AppTheme::Icon iconKind = AppTheme::Icon::Settings;
	QString groupHeader;
};

class SettingsNavModel final : public QAbstractListModel {
public:
	explicit SettingsNavModel(QObject *parent = nullptr)
		: QAbstractListModel(parent) {}

	int rowCount(const QModelIndex &parent = QModelIndex()) const override {
		return parent.isValid() ? 0 : static_cast<int>(_items.size());
	}

	QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override {
		if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_items.size())) {
			return {};
		}
		const auto &entry = _items[static_cast<size_t>(index.row())];
		switch (role) {
		case Qt::DisplayRole:
			return entry.label;
		case kNavIconKindRole:
			return static_cast<int>(entry.iconKind);
		case kNavGroupHeaderRole:
			return entry.groupHeader;
		default:
			return {};
		}
	}

	void setEntries(std::vector<SettingsNavEntry> entries) {
		beginResetModel();
		_items = std::move(entries);
		endResetModel();
	}

	void setLabels(const std::array<QString, 6> &labels) {
		const size_t count = std::min(_items.size(), labels.size());
		bool changed = false;
		for (size_t i = 0; i < count; ++i) {
			if (_items[i].label != labels[i]) {
				_items[i].label = labels[i];
				changed = true;
			}
		}
		if (changed && count > 0) {
			emit dataChanged(index(0, 0), index(static_cast<int>(count) - 1, 0), { Qt::DisplayRole });
		}
	}

	QString labelAt(int row) const {
		if (row < 0 || row >= static_cast<int>(_items.size())) {
			return {};
		}
		return _items[static_cast<size_t>(row)].label;
	}

	void setGroupHeader(int row, const QString &groupHeader) {
		if (row < 0 || row >= static_cast<int>(_items.size())) {
			return;
		}
		auto &entry = _items[static_cast<size_t>(row)];
		if (entry.groupHeader == groupHeader) {
			return;
		}
		entry.groupHeader = groupHeader;
		const QModelIndex idx = index(row, 0);
		emit dataChanged(idx, idx, { kNavGroupHeaderRole });
	}

private:
	std::vector<SettingsNavEntry> _items;
};

class SettingsNavDelegate final : public QStyledItemDelegate {
public:
	explicit SettingsNavDelegate(QObject *parent = nullptr)
		: QStyledItemDelegate(parent) {}

	QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override {
		const bool hasHeader = !index.data(kNavGroupHeaderRole).toString().isEmpty();
		const int extra = hasHeader ? (index.row() == 0 ? 24 : 30) : 0;
		return QSize(option.rect.width(), 38 + extra);
	}

	void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
		p->save();
		p->setRenderHint(QPainter::Antialiasing);
		p->setRenderHint(QPainter::TextAntialiasing);

		QRect itemRect = option.rect.adjusted(2, 1, -2, -1);
		const Style::GlassPalette gp = Style::resolveGlassPalette();
		const Style::PreviewSwatch swatch = Style::themePreviewSwatch(AppTheme::effectiveTheme());

		const QString groupTitle = index.data(kNavGroupHeaderRole).toString();
		if (!groupTitle.isEmpty()) {
			const int headerH = index.row() == 0 ? 22 : 28;
			const QRect headerRect(itemRect.left() + 10, itemRect.top() + (index.row() == 0 ? 2 : 8),
				itemRect.width() - 16, 18);
			p->setFont(Style::fontFor(Style::TypographyRole::Caption));
			p->setPen(AppTheme::color(AppTheme::ColorRole::TextMuted));
			p->drawText(headerRect, Qt::AlignLeft | Qt::AlignVCenter, groupTitle);
			itemRect.setTop(itemRect.top() + headerH + 2);
		}

		const bool selected = option.state.testFlag(QStyle::State_Selected);
		const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
		const bool focused = option.state.testFlag(QStyle::State_HasFocus);
		if (selected) {
			QColor selBorder = swatch.accent;
			selBorder.setAlpha(60);
			Style::Primitives::drawPillSelection(
				*p, QRectF(itemRect), 8.0,
				AppTheme::color(AppTheme::ColorRole::AccentSoft), selBorder);
		} else if (hovered) {
			Style::Primitives::drawPillSelection(
				*p, QRectF(itemRect), 8.0,
				AppTheme::color(AppTheme::ColorRole::Hover));
		}

		const auto iconKind = static_cast<AppTheme::Icon>(index.data(kNavIconKindRole).toInt());
		const auto role = selected ? AppTheme::ColorRole::Accent : AppTheme::ColorRole::TextSecondary;
		const QIcon ic = AppTheme::icon(iconKind, role);
		const QRect iconRect(itemRect.left() + 10, itemRect.center().y() - 7, 15, 15);
		ic.paint(p, iconRect);

		p->setFont(Style::fontFor(selected ? Style::TypographyRole::BodyMedium : Style::TypographyRole::Body));
		p->setPen(selected ? swatch.accent : AppTheme::color(AppTheme::ColorRole::Text));
		const QRect textRect(iconRect.right() + 10, itemRect.top(), itemRect.right() - iconRect.right() - 16, itemRect.height());
		p->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, index.data(Qt::DisplayRole).toString());

		if (focused) {
			Style::Primitives::drawFocusRing(*p, QRectF(itemRect), 8.0, swatch.accent, 0.9);
		}

		p->restore();
	}
};

namespace {

QIcon buildThemeSwatchIcon(AppTheme::Theme theme, qreal dpr) {
	const int size = 14;
	const qreal scale = std::max<qreal>(1.0, dpr);
	QPixmap pix(static_cast<int>(size * scale), static_cast<int>(size * scale));
	pix.setDevicePixelRatio(scale);
	pix.fill(Qt::transparent);

	QPainter p(&pix);
	p.setRenderHint(QPainter::Antialiasing, true);
	const QRectF r(1.5, 1.5, size - 3.0, size - 3.0);

	if (theme == AppTheme::Theme::System) {
		const auto lightSwatch = Style::themePreviewSwatch(AppTheme::Theme::Light);
		const auto darkSwatch = Style::themePreviewSwatch(AppTheme::Theme::Dark);
		QPainterPath clip;
		clip.addEllipse(r);
		p.setClipPath(clip);
		p.fillRect(QRectF(0, 0, size / 2.0, size), lightSwatch.window);
		p.fillRect(QRectF(size / 2.0, 0, size / 2.0, size), darkSwatch.window);
		p.setClipping(false);
		p.setPen(QPen(AppTheme::color(AppTheme::ColorRole::TextSecondary), 1.0));
		p.setBrush(Qt::NoBrush);
		p.drawEllipse(r);
	} else {
		const auto swatch = Style::themePreviewSwatch(theme);
		const QColor dotColor = (theme == AppTheme::Theme::Dark)
			? swatch.window
			: swatch.accent;
		p.setPen(QPen(AppTheme::color(AppTheme::ColorRole::Border), 1.0));
		p.setBrush(dotColor);
		p.drawEllipse(r);
	}
	return QIcon(pix);
}

QString displayDeviceName(const std::string &name, bool isDefault) {
	auto result = QString::fromStdString(name);
	if (result.trimmed().isEmpty()) {
		result = QCoreApplication::translate("MeetingUI", "Unnamed Device");
	}
	if (isDefault) {
		result += QCoreApplication::translate("MeetingUI", "(System Default)");
	}
	return result;
}

int findData(const QComboBox *combo, const QString &value) {
	if (!combo || value.isEmpty()) {
		return -1;
	}
	for (auto i = 0; i != combo->count(); ++i) {
		if (combo->itemData(i, kDeviceIdRole).toString() == value) {
			return i;
		}
	}
	return -1;
}

void populateVideoCodecChoices(QComboBox *combo, bool capabilitiesReady,
		const livekit::VideoEncoderBackendCapability *hardware = nullptr,
		bool screenShare = false,
		const QString &encoderPreference = {}) {
	combo->clear();
	const auto add = [combo](const QString &label, const QString &value,
			bool available, const QString &reason = {}) {
		combo->addItem(label, value);
		const auto index = combo->count() - 1;
		if (!available) {
			combo->setItemData(index, reason, Qt::ToolTipRole);
			if (auto *model = qobject_cast<QStandardItemModel*>(combo->model())) {
				if (auto *item = model->item(index)) item->setEnabled(false);
			}
		}
	};
	if (!hardware) {
		add(screenShare
				? QCoreApplication::translate("MeetingUI", "Auto (prefer hardware H.264 / VP9)")
				: QCoreApplication::translate("MeetingUI", "Auto (prefer hardware H.264)"),
			QStringLiteral("auto"), true);
	}
	if (!capabilitiesReady) return;
	if (hardware) {
		if (hardware->h264) add(QStringLiteral("H.264"), QStringLiteral("h264"), true);
		if (hardware->h265) add(QStringLiteral("H.265"), QStringLiteral("h265"), true);
		return;
	}
	const auto preferenceStd = encoderPreference.toStdString();
	for (const auto &entry : std::array<std::pair<const char*, const char*>, 4>{
			std::pair{"VP8", "vp8"}, std::pair{"H.264", "h264"},
			std::pair{"VP9", "vp9"}, std::pair{"AV1", "av1"}}) {
		const auto available = livekit::IsVideoEncoderFormatSupported(
			entry.second, {}, preferenceStd);
		add(QString::fromLatin1(entry.first), QString::fromLatin1(entry.second), available,
			QCoreApplication::translate(
				"MeetingUI", "This codec is unavailable in the current WebRTC package."));
	}
	if (livekit::IsVideoEncoderFormatSupported("h265", {}, preferenceStd)) {
		add(QStringLiteral("H.265"), QStringLiteral("h265"), true);
	}
}

QString receiveResolutionMatchHelp(livekit::VideoResolutionMatch mode) {
	switch (mode) {
	case livekit::VideoResolutionMatch::Up:
		return QCoreApplication::translate("MeetingUI",
			"Selects the smallest available layer whose width and height both meet or exceed the display demand, reducing blur from enlarging a lower-resolution image.\n\n"
			"Example: with 180p, 360p and 720p layers, a display demand of about 500p selects 720p.\n\n"
			"Usually uses more bandwidth and decoding resources. If no layer is large enough, uses the highest layer within the allowed limits. The example assumes matching aspect ratios.");
	case livekit::VideoResolutionMatch::Down:
		return QCoreApplication::translate("MeetingUI",
			"Selects the largest available layer whose width and height both stay within the display demand, avoiding unnecessarily high resolution for a small view.\n\n"
			"Example: with 180p, 360p and 720p layers, a display demand of about 500p selects 360p.\n\n"
			"Usually saves bandwidth and decoding resources, but enlargement may look softer. If no layer is small enough, uses the lowest layer within the allowed limits. The example assumes matching aspect ratios.");
	case livekit::VideoResolutionMatch::Nearest:
		return QCoreApplication::translate("MeetingUI",
			"Compares each layer's relative width and height differences from the display demand and selects the closest layer. Equal distances prefer the lower resolution.\n\n"
			"Example: with 180p, 360p and 720p layers of the same aspect ratio:\n"
			"About 500p needed → selects 360p\nAbout 600p needed → selects 720p\n540p needed → equal distances, selects 360p\n\n"
			"Balances clarity and resource usage. The selected layer changes with the display size.");
	default:
		return QCoreApplication::translate("MeetingUI",
			"Chooses the matching direction according to the view's role.\n\n"
			"• Main views and detached screen-share windows match up to prioritize clarity.\n"
			"• Gallery tiles, sidebar thumbnails and picture-in-picture thumbnails match down to save bandwidth and decoding resources.\n\n"
			"This is the default behavior. Changing the layout or display size recalculates the receiving layer.");
	}
}

QString resolutionMatchToolTip(const QString &title, const QString &description) {
	auto body = description.toHtmlEscaped();
	body.replace(QStringLiteral("\n\n"), QStringLiteral("</p><p>"));
	body.replace(QLatin1Char('\n'), QStringLiteral("<br/>"));
	return QStringLiteral("<qt><b>%1</b><p>%2</p></qt>").arg(title.toHtmlEscaped(), body);
}

void syncResolutionMatchHelp(QComboBox *combo) {
	combo->setToolTip(combo->currentData(Qt::ToolTipRole).toString());
	combo->setAccessibleDescription(combo->currentData(Qt::AccessibleDescriptionRole).toString());
}

} // namespace

SettingsDialog::SettingsDialog(
		OpenMeeting::SessionManager &session,
		QWidget *parent,
		CameraDeviceDiscovery::Clock::time_point clickedAt)
	: Window::AppDialog(parent, settingsDialogOptions())
	, _session(session)
	, _clickedAt(clickedAt)
	, _paintTiming(std::make_shared<livekit::diagnostic::UiTimingMeasurement>(
		livekit::diagnostic::TimingMetric::UiFirstPaint, livekit::diagnostic::TimingScene::Settings, clickedAt)) {
	setObjectName(QStringLiteral("settingsDialog"));
	setWindowFlags((windowFlags() & ~Qt::WindowType_Mask) | Qt::Window);
	setModal(false);
	setWindowModality(Qt::NonModal);
	setDialogTitle(QCoreApplication::translate("MeetingUI", "Settings"));
	AppTheme::setTone(
		*this,
		AppTheme::effectiveTheme() == AppTheme::Theme::Dark
			? AppTheme::Tone::Dark
			: AppTheme::Tone::Light);
	buildUi();
	const QPointer<QWidget> titleBar = findChild<QWidget *>(QStringLiteral("titleBar"));
	const QPointer<QWidget> sidebarTitleBar = findChild<QWidget *>(QStringLiteral("sidebarTitleBar"));
	setCaptionHitTestOverride([this, titleBar, sidebarTitleBar](QPoint point) {
		const auto checkBar = [this, point](QWidget *bar) {
			if (!bar || !bar->isVisibleTo(this)) return false;
			const auto local = bar->mapFrom(this, point);
			if (!bar->rect().contains(local)) return false;
			for (auto *child = bar->childAt(local); child && child != bar;
					child = child->parentWidget()) {
				if (qobject_cast<QAbstractButton *>(child) || child->focusPolicy() != Qt::NoFocus) return false;
			}
			return true;
		};
		return checkBar(titleBar) || checkBar(sidebarTitleBar);
	});
	if (auto *host = surfaceHost()) {
		host->setDropEnabled(true);
		connect(host, &Window::AppSurfaceHost::themePackageDropped,
			this, &SettingsDialog::handleDroppedThemeFile);
	}
	syncThemeControls();
	refreshDialogThemeVisuals();
	AppTheme::observeChanges(*this, [this] {
		syncThemeControls();
		refreshDialogThemeVisuals();
	});
	connect(_visualEffectCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		this, [this](int index) {
			if (_updatingUi || _retranslating) return;
			if (index >= 0) {
				const auto mode = AppTheme::visualModeFromId(
					_visualEffectCombo->itemData(index).toString());
				if (mode == AppTheme::VisualMode::Custom && !AppTheme::hasSavedCustomTheme()) {
					setCustomThemeFeedback(
						QCoreApplication::translate(
							"MeetingUI",
							"Import a .cohatheme package, paste a share code, or choose a local wallpaper below."),
						Style::SemanticState::Muted);
					if (_wallpaperPanel && !_wallpaperPanel->isVisible()) {
						_wallpaperPanel->setVisible(true);
						if (_wallpaperToggleBtn) {
							const QSignalBlocker b(_wallpaperToggleBtn);
							_wallpaperToggleBtn->setChecked(true);
						}
					}
					syncThemeControls();
					return;
				}
				AppTheme::setVisualMode(mode);
				syncThemeControls();
			}
		});
	if (_inMeetingVisualEffects) {
		connect(_inMeetingVisualEffects, &QCheckBox::toggled, this, [this](bool checked) {
			if (_updatingUi || _retranslating) return;
			AppTheme::setInMeetingVisualEffectsEnabled(checked);
		});
	}
	_languageCombo->setCurrentIndex(_languageCombo->findData(
		AppTranslation::languageId(AppTranslation::selectedLanguage())));
	_translationDownloader = new TranslationPackDownloader(_session.serverBaseUrl(), this);
	connect(_translationDownloader, &TranslationPackDownloader::languageReady,
		this, [this](AppTranslation::Language, bool downloaded) {
			if (_closed) return;
			if (_languageStatusLabel) {
				_languageStatusLabel->clear();
				_languageStatusLabel->setVisible(false);
			}
			if (downloaded) {
				retranslateUi();
				emit languageChanged();
			}
		});
	connect(_translationDownloader, &TranslationPackDownloader::downloadFailed,
		this, [this](AppTranslation::Language, const QString &) {
			if (_closed) return;
			if (_languageStatusLabel) {
				_languageStatusLabel->setText(QCoreApplication::translate(
					"MeetingUI", "Language pack download failed; using fallback language."));
				_languageStatusLabel->setVisible(true);
			}
		});
	connect(_languageCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		this, [this](int index) {
			if (index < 0 || _updatingUi || _retranslating) return;
			const auto next = AppTranslation::languageFromId(_languageCombo->itemData(index).toString());
			if (next == AppTranslation::selectedLanguage()) return;
			AppTranslation::setLanguage(next);
			QApplication::setLayoutDirection(Qt::LeftToRight);
			retranslateUi();
			emit languageChanged();
			const auto effective = AppTranslation::effectiveLanguage();
			if (!AppTranslation::isLanguageAvailableLocally(effective)) {
				if (_languageStatusLabel) {
					_languageStatusLabel->setText(QCoreApplication::translate(
						"MeetingUI", "Downloading language pack…"));
					_languageStatusLabel->setVisible(true);
				}
				_translationDownloader->setServerBaseUrl(_session.serverBaseUrl());
				_translationDownloader->ensureLanguageAvailable(effective);
			} else {
				_translationDownloader->cancel();
				if (_languageStatusLabel) {
					_languageStatusLabel->clear();
					_languageStatusLabel->setVisible(false);
				}
			}
		});
	setPreferences(_session.mediaPreferences());
	syncSecurityControls();
	connectPreferenceControls();
	connectDeviceControllers();
	applyVideoEncoderCapabilities(livekit::GetVideoEncoderCapabilities());
	_capabilityTimer = new QTimer(this);
	_capabilityTimer->setInterval(200);
	connect(_capabilityTimer, &QTimer::timeout, this, &SettingsDialog::refreshEncoderCapabilitiesIfVisible);

	connect(
		&_session,
		&OpenMeeting::SessionManager::preferencesChanged,
		this,
		[this](const OpenMeeting::MediaPreferences &value) {
			if (!_updatingUi) {
				setPreferences(value);
			}
		});
	connect(this, &QDialog::finished, this, [this] {
		if (_effectsDialog) {
			_effectsDialog->close();
			_effectsDialog->deleteLater();
		}
		clearSecurityEditor();
		if (_copilotPage) _copilotPage->clearKeyEditors();
		_audioTestController->stopAll();
		setMicrophoneTestActive(false);
		_cameraPreview->stopPreview();
		emit cameraPreviewStopped();
	});
	connect(
		&_session,
		&OpenMeeting::SessionManager::meetingSecurityPreferencesChanged,
		this,
		&SettingsDialog::syncSecurityControls);
	connect(
		&_session,
		&OpenMeeting::SessionManager::authenticationReset,
		this,
		[this] {
			// A draft key belongs to the same authentication generation as the
			// in-memory saved key, even when no key has been saved yet.
			clearSecurityEditor();
			updateSecurityKeyControls();
			syncAccountPasswordCard();
		});
	connect(&_session, &OpenMeeting::SessionManager::loggedIn, this, [this] {
		syncAccountPasswordCard();
	});
	connect(&_session, &OpenMeeting::SessionManager::loggedOut, this, [this] {
		clearSecurityEditor();
		syncAccountPasswordCard();
	});

	prepareDevicePlaceholders();
}

SettingsDialog::~SettingsDialog() {
	MeetingUI::Platform::DisconnectUiaForWidgetTree(this);
	if (_effectsDialog) {
		_effectsDialog->close();
		delete _effectsDialog.data();
	}
	if (_copilotPage) _copilotPage->shutdown();
	clearSecurityEditor();
	cancelDeviceDiscovery();
	if (_audioTestController) {
		_audioTestController->stopAll();
	}
	if (_cameraPreview) {
		_cameraPreview->stopPreview();
	}
	MeetingUI::Platform::ScheduleUiaIdleCleanup();
}

void SettingsDialog::done(int result) {
	_closed = true;
	dismissOwnedPopupsAndModals();
	if (_effectsDialog) {
		_effectsDialog->close();
		_effectsDialog->deleteLater();
	}
	if (_copilotPage) _copilotPage->flushBeforeClose();
	if (_updateService) _updateService->cancel();
	clearSecurityEditor();
	cancelDeviceDiscovery();
	if (_panelOpacityPersistTimer) {
		_panelOpacityPersistTimer->stop();
	}
	persistPanelOpacityDeltaIfChanged(Style::previewGlassOpacityDelta());
	if (testAttribute(Qt::WA_DeleteOnClose) &&
		(QThread::currentThread()->loopLevel() > 1 || hasActiveOwnedModalOrPopup())) {
		setAttribute(Qt::WA_DeleteOnClose, false);
		scheduleDeferredSelfDelete(0);
	}
	Window::AppDialog::done(result);
}

bool SettingsDialog::hasActiveOwnedModalOrPopup() const {
	const auto isOwnedBySettings = [this](const QWidget *candidate) {
		for (const QWidget *cur = candidate; cur; cur = cur->parentWidget()) {
			if (cur == this) return true;
		}
		return false;
	};
	if (const QWidget *popup = QApplication::activePopupWidget(); popup && isOwnedBySettings(popup)) {
		return true;
	}
	if (const QWidget *modal = QApplication::activeModalWidget(); modal && modal != this && isOwnedBySettings(modal)) {
		return true;
	}
	for (const QMenu *menu : findChildren<QMenu *>()) {
		if (menu && menu->isVisible()) return true;
	}
	for (const QDialog *dlg : findChildren<QDialog *>()) {
		if (!dlg || dlg == _effectsDialog.data()) continue;
		if (dlg->isVisible() && dlg->isModal()) return true;
	}
	return false;
}

void SettingsDialog::dismissOwnedPopupsAndModals() {
	const auto isOwnedBySettings = [this](const QWidget *candidate) {
		for (const QWidget *cur = candidate; cur; cur = cur->parentWidget()) {
			if (cur == this) return true;
		}
		return false;
	};
	QList<QPointer<QMenu>> menus;
	for (QMenu *menu : findChildren<QMenu *>()) {
		if (menu) menus.append(QPointer<QMenu>(menu));
	}
	if (auto *popupMenu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
		if (isOwnedBySettings(popupMenu) && !menus.contains(popupMenu)) {
			menus.append(QPointer<QMenu>(popupMenu));
		}
	}
	for (const auto &menu : menus) {
		if (menu && menu->isVisible()) {
			menu->close();
		}
	}

	QList<QPointer<QDialog>> dialogs;
	for (QDialog *dlg : findChildren<QDialog *>()) {
		if (!dlg || dlg == _effectsDialog.data()) continue;
		dialogs.append(QPointer<QDialog>(dlg));
	}
	for (QWidget *top : QApplication::topLevelWidgets()) {
		auto *dlg = qobject_cast<QDialog *>(top);
		if (!dlg || dlg == this || dlg == _effectsDialog.data()) continue;
		if (isOwnedBySettings(dlg) && !dialogs.contains(dlg)) {
			dialogs.append(QPointer<QDialog>(dlg));
		}
	}
	// Reject deepest/newest child dialogs first so modal pickers owned by child dialogs
	// unwind cleanly before their parents close.
	for (int i = dialogs.size() - 1; i >= 0; --i) {
		const auto &dlg = dialogs[i];
		if (dlg && (dlg->isVisible() || dlg->isModal())) {
			dlg->reject();
		}
	}
}

void SettingsDialog::scheduleDeferredSelfDelete(int delayMs) {
	if (_deferredSelfDeletePending) {
		return;
	}
	auto *app = QCoreApplication::instance();
	if (!app) {
		return;
	}
	_deferredSelfDeletePending = true;
	QPointer<SettingsDialog> self(this);
	QTimer::singleShot(delayMs, app, [self] {
		if (!self) {
			return;
		}
		self->_deferredSelfDeletePending = false;
		if (QThread::currentThread()->loopLevel() > 1 || self->hasActiveOwnedModalOrPopup()) {
			self->dismissOwnedPopupsAndModals();
			self->scheduleDeferredSelfDelete(10);
			return;
		}
		// A filtered DeferredDelete leaves Qt's internal deleteLater flag set,
		// so a subsequent deleteLater() can be silently dropped; delete directly
		// on this fresh top-level GUI turn once no nested loop or child modal remains.
		delete self.data();
	});
}

bool SettingsDialog::event(QEvent *event) {
	if (event && event->type() == QEvent::DeferredDelete &&
		(QThread::currentThread()->loopLevel() > 1 || hasActiveOwnedModalOrPopup())) {
		dismissOwnedPopupsAndModals();
		scheduleDeferredSelfDelete(0);
		return true;
	}
	return Window::AppDialog::event(event);
}

void SettingsDialog::closeEvent(QCloseEvent *event) {
	dismissOwnedPopupsAndModals();
	if (testAttribute(Qt::WA_DeleteOnClose) &&
		(QThread::currentThread()->loopLevel() > 1 || hasActiveOwnedModalOrPopup())) {
		setAttribute(Qt::WA_DeleteOnClose, false);
		scheduleDeferredSelfDelete(0);
	}
	Window::AppDialog::closeEvent(event);
}

void SettingsDialog::cancelDeviceDiscovery() {
	_closed = true;
	if (_capabilityTimer) _capabilityTimer->stop();
	if (_cameraCallbacks) _cameraCallbacks->Revoke();
	_cameraRequest.reset();
}

void SettingsDialog::changeEvent(QEvent *event) {
	Window::AppDialog::changeEvent(event);
}

void SettingsDialog::refreshEncoderCapabilitiesIfVisible() {
	if (!_capabilityTimer) return;
	if (_closed || !isVisible()) {
		_capabilityTimer->stop();
		return;
	}
#if !defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
	if (_videoEncoderCapabilitiesReady) {
		_capabilityTimer->stop();
		return;
	}
#endif
	if (!_capabilityTimer->isActive()) _capabilityTimer->start();
	const auto capabilities = livekit::GetVideoEncoderCapabilities();
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
	if (!capabilities.ready && !capabilities.probing)
		livekit::detail::RequestLinuxVideoEncoderCapabilityRefresh();
	if (_videoEncoderCapabilities && capabilities.revision <= _videoEncoderCapabilities->revision) return;
#else
	if (!capabilities.ready) return;
	_capabilityTimer->stop();
#endif
	applyVideoEncoderCapabilities(capabilities);
}

void SettingsDialog::showEvent(QShowEvent *event) {
	syncMinimumDialogSize();
	Window::AppDialog::showEvent(event);
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
	if (!_closed) livekit::detail::RequestLinuxVideoEncoderCapabilityRefresh();
#endif
	refreshEncoderCapabilitiesIfVisible();
}

void SettingsDialog::hideEvent(QHideEvent *event) {
	if (_capabilityTimer) _capabilityTimer->stop();
	Window::AppDialog::hideEvent(event);
}

void SettingsDialog::keyPressEvent(QKeyEvent *event) {
	Window::AppDialog::keyPressEvent(event);
}

void SettingsDialog::bindTranslatedText(QWidget *widget, const char *key) {
	if (widget && key) {
		_textBindings.push_back({ widget, key });
	}
}

void SettingsDialog::bindCardTitle(QFrame *card, const char *key) {
	if (!card || !key) {
		return;
	}
	if (auto *titleLabel = card->findChild<QLabel *>(QStringLiteral("settingsCardTitle"))) {
		_textBindings.push_back({ titleLabel, key });
	}
}

bool SettingsDialog::eventFilter(QObject *watched, QEvent *event) {
	if (event->type() == QEvent::Wheel) {
		auto *watchedWidget = qobject_cast<QWidget *>(watched);
		if (watchedWidget &&
			(qobject_cast<QComboBox *>(watchedWidget) ||
			 qobject_cast<QAbstractSpinBox *>(watchedWidget))) {
			// Scroll the enclosing page instead of changing a setting, including
			// focused combos and spin boxes. At an inner boundary, try the outer scroll area.
			const auto *wheel = static_cast<QWheelEvent *>(event);
			event->ignore();
			for (auto *parent = watchedWidget->parentWidget(); parent; parent = parent->parentWidget()) {
				if (auto *scroll = qobject_cast<QScrollArea *>(parent)) {
					auto *viewport = scroll->viewport();
					QWheelEvent forwarded(viewport->mapFromGlobal(wheel->globalPosition().toPoint()),
						wheel->globalPosition(), wheel->pixelDelta(), wheel->angleDelta(),
						wheel->buttons(), wheel->modifiers(), wheel->phase(), wheel->inverted(), wheel->source());
					QCoreApplication::sendEvent(viewport, &forwarded);
					if (forwarded.isAccepted()) {
						event->accept();
						break;
					}
				}
			}
			return true;
		}
	}
	if (watched == _e2eeKey && event->type() == QEvent::KeyPress) {
		const auto *keyEvent = static_cast<QKeyEvent *>(event);
		if (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) {
			saveSecurityKey();
			return true;
		}
	}
	if (event->type() != QEvent::Paint || _firstPaintScheduled || _closed || !isVisible()) {
		return Window::AppDialog::eventFilter(watched, event);
	}
	_firstPaintScheduled = true;
	// The translucent top-level itself can be completely covered and never
	// receive Paint. Observe the real navigation viewport instead, then return
	// to the event loop after this paint pass. This is not compositor presentation.
	QTimer::singleShot(0, this, [this] {
		if (_closed || !isVisible()) { _firstPaintScheduled = false; return; }
		_paintTiming->Finish(livekit::diagnostic::Outcome::Success);
		_firstPaintReported = true;
		const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
			CameraDeviceDiscovery::Clock::now() - _clickedAt).count();
		livekit::diagnostic::EmitBusinessEvent(
			livekit::diagnostic::Event::SettingsPaint(elapsed));
		startDeviceDiscovery(_forceDeviceRefresh);
	});
	return Window::AppDialog::eventFilter(watched, event);
}

void SettingsDialog::buildUi() {
	auto *root = contentLayout();
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(0);
	auto *content = contentWidget();

	auto *surface = new RoundedSurface(content);
	surface->setObjectName(QStringLiteral("settingsSurface"));
	surface->setMinimumSize(0, 0);
	surface->setAutoFillBackground(false);
	Style::setSurfaceRole(*surface, Style::SurfaceRole::ContentTransparent);
	auto *surfaceLayout = new QHBoxLayout(surface);
	surfaceLayout->setContentsMargins(0, 0, 0, 0);
	surfaceLayout->setSpacing(0);
	root->addWidget(surface, 1);

	// 1. Left category navigation rail (Plan 2: title + quick search + preference/advanced pill nav)
	auto *sidebar = new QFrame(surface);
	sidebar->setObjectName(QStringLiteral("settingsSidebar"));
	sidebar->setAutoFillBackground(false);
	Style::setSurfaceRole(*sidebar, Style::SurfaceRole::Sidebar);
	sidebar->setFixedWidth(206);
	auto *sidebarLayout = new QVBoxLayout(sidebar);
	sidebarLayout->setContentsMargins(0, 0, 0, 10);
	sidebarLayout->setSpacing(0);

	auto *sidebarTitleBar = new QWidget(sidebar);
	sidebarTitleBar->setObjectName(QStringLiteral("sidebarTitleBar"));
	sidebarTitleBar->setAutoFillBackground(false);
	Style::setSurfaceRole(*sidebarTitleBar, Style::SurfaceRole::ContentTransparent);
	sidebarTitleBar->setFixedHeight(kTitleBarHeight);
	auto *sidebarTitleLayout = new QHBoxLayout(sidebarTitleBar);
	sidebarTitleLayout->setContentsMargins(16, 0, 14, 0);
	sidebarTitleLayout->setSpacing(8);
	_sidebarTitleLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Settings"), sidebarTitleBar);
	_sidebarTitleLabel->setObjectName(QStringLiteral("settingsSidebarTitle"));
	_sidebarTitleLabel->setWordWrap(false);
	_sidebarTitleLabel->setProperty("keepSingleLine", true);
	Style::setTypographyRole(*_sidebarTitleLabel, Style::TypographyRole::Title);
	_sidebarTitleLabel->setFont(Style::fontFor(Style::TypographyRole::Title));
	sidebarTitleLayout->addWidget(_sidebarTitleLabel);
	sidebarTitleLayout->addStretch(1);
	sidebarLayout->addWidget(sidebarTitleBar);

	auto *searchWrap = new QWidget(sidebar);
	searchWrap->setObjectName(QStringLiteral("settingsSearchWrap"));
	searchWrap->setAutoFillBackground(false);
	Style::setSurfaceRole(*searchWrap, Style::SurfaceRole::ContentTransparent);
	auto *searchLayout = new QVBoxLayout(searchWrap);
	searchLayout->setContentsMargins(12, 4, 12, 8);
	searchLayout->setSpacing(0);
	_searchEdit = new QLineEdit(searchWrap);
	_searchEdit->setObjectName(QStringLiteral("settingsSearchInput"));
	_searchEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Search settings..."));
	_searchEdit->setClearButtonEnabled(true);
	_searchEdit->setFixedHeight(32);
	Style::setSizeVariant(*_searchEdit, Style::SizeVariant::Compact);
	searchLayout->addWidget(_searchEdit);
	sidebarLayout->addWidget(searchWrap);

	_navigationModel = new SettingsNavModel(sidebar);
	_navigation = new QListView(sidebar);
	_navigation->viewport()->installEventFilter(this);
	_navigation->setObjectName(QStringLiteral("settingsNavigation"));
	_navigation->setAutoFillBackground(false);
	Style::setSurfaceRole(*_navigation, Style::SurfaceRole::ContentTransparent);
	if (auto *navVp = _navigation->viewport()) {
		navVp->setAutoFillBackground(false);
		Style::setSurfaceRole(*navVp, Style::SurfaceRole::ContentTransparent);
	}
	_navigation->setAccessibleName(QCoreApplication::translate("MeetingUI", "Settings sections"));
	_navigation->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	_navigation->setWordWrap(false);
	_navigation->setTextElideMode(Qt::ElideRight);
	_navigation->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	_navigation->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	_navigation->setSelectionMode(QAbstractItemView::SingleSelection);
	_navigation->setEditTriggers(QAbstractItemView::NoEditTriggers);
	_navigation->setMouseTracking(true);
	_navigation->setSpacing(2);
	_navigation->setModel(_navigationModel);
	_navigation->setItemDelegate(new SettingsNavDelegate(_navigation));

	std::vector<SettingsNavEntry> navEntries;
	const auto addNav = [&navEntries](AppTheme::Icon iconKind, const QString &label, const QString &groupHeader = QString()) {
		navEntries.push_back(SettingsNavEntry{ label, iconKind, groupHeader });
	};
	addNav(AppTheme::Icon::Settings, QCoreApplication::translate("MeetingUI", "General"),
		QCoreApplication::translate("MeetingUI", "Preferences"));
	addNav(AppTheme::Icon::Video, QCoreApplication::translate("MeetingUI", "Video"));
	addNav(AppTheme::Icon::Microphone, QCoreApplication::translate("MeetingUI", "Audio"));
	addNav(AppTheme::Icon::Shield, QCoreApplication::translate("MeetingUI", "Security"),
		QCoreApplication::translate("MeetingUI", "Advanced & Integrations"));
	addNav(AppTheme::Icon::Sparkle, QCoreApplication::translate("MeetingUI", "Copilot"));
	addNav(AppTheme::Icon::Information, QCoreApplication::translate("MeetingUI", "About"));
	_navigationModel->setEntries(std::move(navEntries));
	sidebarLayout->addWidget(_navigation, 1);
	surfaceLayout->addWidget(sidebar);

	// 2. Right main content pane (transparent over single window-level AppSurfaceHost)
	auto *mainPane = new QWidget(surface);
	mainPane->setObjectName(QStringLiteral("settingsMainPane"));
	mainPane->setAutoFillBackground(false);
	Style::setSurfaceRole(*mainPane, Style::SurfaceRole::ContentTransparent);
	auto *mainPaneLayout = new QVBoxLayout(mainPane);
	mainPaneLayout->setContentsMargins(0, 0, 0, 0);
	mainPaneLayout->setSpacing(0);

	auto *titleBar = new QWidget(mainPane);
	titleBar->setObjectName(QStringLiteral("titleBar"));
	titleBar->setAutoFillBackground(false);
	Style::setSurfaceRole(*titleBar, Style::SurfaceRole::HeaderBar);
	titleBar->setFixedHeight(kTitleBarHeight);
	auto *titleLayout = new QHBoxLayout(titleBar);
	titleLayout->setContentsMargins(20, 0, 12, 0);
	_pageHeaderLabel = new QLabel(QCoreApplication::translate("MeetingUI", "General"), titleBar);
	_pageHeaderLabel->setObjectName(QStringLiteral("dialogTitle"));
	Style::setTypographyRole(*_pageHeaderLabel, Style::TypographyRole::Title);
	_pageHeaderLabel->setFont(Style::fontFor(Style::TypographyRole::Title));
	titleLayout->addWidget(_pageHeaderLabel);
	titleLayout->addStretch(1);
	_closeButton = new QPushButton(titleBar);
	_closeButton->setObjectName(QStringLiteral("closeButton"));
	_closeButton->setIcon(AppTheme::icon(AppTheme::Icon::Close, AppTheme::ColorRole::TextSecondary));
	_closeButton->setToolTip(QCoreApplication::translate("MeetingUI", "Close"));
	_closeButton->setAccessibleName(_closeButton->toolTip());
	_closeButton->setCursor(Qt::PointingHandCursor);
	_closeButton->setFixedSize(28, 28);
	Style::setControlRole(*_closeButton, Style::ControlRole::IconButton);
	Style::setSizeVariant(*_closeButton, Style::SizeVariant::Compact);
	titleLayout->addWidget(_closeButton);
	connect(_closeButton, &QPushButton::clicked, this, &QDialog::accept);
	mainPaneLayout->addWidget(titleBar);

	_pages = new QStackedWidget(mainPane);
	_pages->setObjectName(QStringLiteral("settingsPages"));
	_pages->setAutoFillBackground(false);
	Style::setSurfaceRole(*_pages, Style::SurfaceRole::ContentTransparent);
	_pages->addWidget(buildGeneralPage());
	_pages->addWidget(buildVideoPage());
	_pages->addWidget(buildAudioPage());
	_pages->addWidget(buildSecurityPage());
	_pages->addWidget(buildCopilotPage());
	auto *about = buildAboutPage();
	_pages->addWidget(about);
	mainPaneLayout->addWidget(_pages, 1);
	surfaceLayout->addWidget(mainPane, 1);

	connect(_searchEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
		filterNavigation(text);
	});
	if (auto *selModel = _navigation->selectionModel()) {
		connect(selModel, &QItemSelectionModel::currentRowChanged, this,
			[this](const QModelIndex &current, const QModelIndex &) {
				const int row = current.row();
				if (row < 0 || row >= _pages->count()) {
					return;
				}
				const auto wasVideo = _pages->currentIndex() == static_cast<int>(Page::Video);
				_pages->setCurrentIndex(row);
				syncNavigationHeader();
				const auto isVideo = row == static_cast<int>(Page::Video);
				if (isVideo) {
					requestPreviewIfVisible();
				} else if (wasVideo) {
					_cameraPreview->stopPreview();
					emit cameraPreviewStopped();
				}
				if (row != static_cast<int>(Page::Audio) && _microphoneTestActive) {
					setMicrophoneTestActive(false);
					emit microphoneTestStopped();
				}
				if (row == static_cast<int>(Page::Copilot) && _copilotPage) {
					_copilotPage->ensureReady();
					_copilotPage->maybeAutoRefreshModels();
				}
			});
		connect(selModel, &QItemSelectionModel::selectionChanged, this, [this] {
			if (auto *sel = _navigation->selectionModel()) {
				const auto selected = sel->selectedRows();
				if (!selected.isEmpty() && _navigation->currentIndex() != selected.front()) {
					_navigation->setCurrentIndex(selected.front());
				}
			}
		});
	}
	selectNavigationRow(static_cast<int>(Page::General));
	syncNavigationHeader();
	const auto pageWidgets = _pages->findChildren<QWidget *>();
	for (auto *widget : pageWidgets) {
		if (qobject_cast<QComboBox *>(widget) || qobject_cast<QAbstractSpinBox *>(widget)) {
			widget->installEventFilter(this);
		} else if (auto *label = qobject_cast<QLabel *>(widget)) {
			if (!label->wordWrap() && label->maximumHeight() == QWIDGETSIZE_MAX &&
					!label->property("keepSingleLine").toBool()) {
				label->setWordWrap(true);
			}
		}
	}
	if (auto *outerScroll = findChild<QScrollArea *>(QStringLiteral("adaptiveDialogScroll"))) {
		outerScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		outerScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	}
	syncMinimumDialogSize();
}

void SettingsDialog::syncMinimumDialogSize() {
	constexpr QSize kMinDialogSize(860, 620);
	QSize targetMin = kMinDialogSize;
	if (auto *scr = screen() ? screen() : QGuiApplication::primaryScreen()) {
		const QSize limit = scr->availableGeometry().size() - QSize(32, 64);
		if (limit.width() > 0 && limit.height() > 0) {
			targetMin = QSize(
				std::max(std::min(320, limit.width()), std::min(targetMin.width(), limit.width())),
				std::max(std::min(240, limit.height()), std::min(targetMin.height(), limit.height())));
		}
	}
	setMinimumSize(targetMin);
	if (width() < targetMin.width() || height() < targetMin.height()) {
		resize(size().expandedTo(targetMin));
	}
}

void SettingsDialog::selectNavigationRow(int row) {
	if (!_navigation || !_navigationModel) {
		return;
	}
	const QModelIndex idx = _navigationModel->index(row, 0);
	if (!idx.isValid()) {
		return;
	}
	if (auto *sel = _navigation->selectionModel()) {
		sel->setCurrentIndex(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
	} else {
		_navigation->setCurrentIndex(idx);
	}
}

int SettingsDialog::currentNavigationRow() const {
	if (!_navigation) {
		return -1;
	}
	return _navigation->currentIndex().row();
}

void SettingsDialog::syncNavigationHeader() {
	if (!_pageHeaderLabel || !_navigationModel) {
		return;
	}
	const QString label = _navigationModel->labelAt(currentNavigationRow());
	if (!label.isEmpty()) {
		_pageHeaderLabel->setText(label);
	}
}

void SettingsDialog::filterNavigation(const QString &query) {
	if (!_navigation || !_navigationModel || !_pages) {
		return;
	}
	const QString needle = query.trimmed().toLower();
	int firstVisibleRow = -1;
	const auto refreshGroupHeaders = [this] {
		bool seenPref = false;
		bool seenAdv = false;
		const int count = _navigationModel->rowCount();
		for (int i = 0; i < count; ++i) {
			if (_navigation->isRowHidden(i)) {
				_navigationModel->setGroupHeader(i, QString());
				continue;
			}
			if (i < 3) {
				_navigationModel->setGroupHeader(i, seenPref ? QString()
					: QCoreApplication::translate("MeetingUI", "Preferences"));
				seenPref = true;
			} else {
				_navigationModel->setGroupHeader(i, seenAdv ? QString()
					: QCoreApplication::translate("MeetingUI", "Advanced & Integrations"));
				seenAdv = true;
			}
		}
	};

	const int navCount = _navigationModel->rowCount();
	for (int i = 0; i < navCount && i < _pages->count(); ++i) {
		const QString label = _navigationModel->labelAt(i);
		bool matched = needle.isEmpty();
		if (!matched && label.toLower().contains(needle)) {
			matched = true;
		}
		if (!matched) {
			QWidget *page = _pages->widget(i);
			if (page) {
				if (page == _copilotPage) {
					_copilotPage->ensureUiBuilt();
				}
				for (const auto *lbl : page->findChildren<QLabel *>()) {
					if (lbl->text().toLower().contains(needle)) { matched = true; break; }
				}
				if (!matched) {
					for (const auto *chk : page->findChildren<QAbstractButton *>()) {
						if (!chk->isHidden() && chk->text().toLower().contains(needle)) { matched = true; break; }
					}
				}
			}
		}
		_navigation->setRowHidden(i, !matched);
		if (matched && firstVisibleRow < 0) {
			firstVisibleRow = i;
		}
	}
	refreshGroupHeaders();
	_navigation->doItemsLayout();
	if (firstVisibleRow >= 0 && _navigation->isRowHidden(currentNavigationRow())) {
		selectNavigationRow(firstVisibleRow);
	}
	if (!needle.isEmpty() && _pages->currentIndex() == static_cast<int>(Page::Copilot) && _copilotPage) {
		_copilotPage->focusSearchMatch(needle);
	}
}

void SettingsDialog::refreshDialogThemeVisuals() {
	const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
		? AppTheme::Tone::Dark
		: AppTheme::Tone::Light;
	const QByteArray toneName = (tone == AppTheme::Tone::Dark)
		? QByteArrayLiteral("dark")
		: QByteArrayLiteral("light");
	if (property("meetingUiTone").toByteArray() != toneName) {
		AppTheme::setTone(*this, tone);
		if (_pages) {
			AppTheme::styleChoiceControls(*_pages, tone);
		}
	}
	if (_closeButton) {
		_closeButton->setIcon(AppTheme::icon(AppTheme::Icon::Close, AppTheme::ColorRole::TextSecondary));
	}
	if (_copilotPage) {
		_copilotPage->refreshThemeVisuals();
	}
	if (_audioDenoiseSchemaForm) {
		_audioDenoiseSchemaForm->setTone(tone);
	}
	if (_audioDenoiseSchemaForm) {
		_audioDenoiseSchemaForm->setTone(tone);
	}
	updateVideoEffectsSummaryUi();
	const std::array<AppTheme::Theme, 4> themes = {
		AppTheme::Theme::System, AppTheme::Theme::Light, AppTheme::Theme::Dark, AppTheme::Theme::Teal
	};
	const qreal dpr = devicePixelRatioF();
	for (size_t i = 0; i < _themeSwatchButtons.size(); ++i) {
		if (auto *btn = _themeSwatchButtons[i]) {
			btn->setIcon(buildThemeSwatchIcon(themes[i], dpr));
		}
	}
	if (_themeGalleryModel) {
		_themeGalleryModel->refreshActiveMode();
	}
	if (_themeGalleryView && _themeGalleryView->viewport()) {
		_themeGalleryView->viewport()->update();
	}
	if (_navigation && _navigation->viewport()) {
		_navigation->viewport()->update();
	}
	syncWorkspaceModeControls();
	update();
}

void SettingsDialog::syncWorkspaceModeControls() {
	const auto configuredMode = _session.configuredWorkspaceMode();
	const bool channelSelected = (configuredMode == OpenMeeting::WorkspaceMode::Channel);

	const auto applyModeButtonStyle = [](QPushButton *btn, bool selected, AppTheme::Icon iconKind) {
		if (!btn) return;
		const QSignalBlocker blocker(btn);
		btn->setChecked(selected);
		Style::setControlRole(*btn,
			selected ? Style::ControlRole::Primary : Style::ControlRole::Secondary);
		btn->setIcon(AppTheme::icon(
			iconKind,
			selected ? AppTheme::ColorRole::OnAccent : AppTheme::ColorRole::TextSecondary));
		if (auto *st = btn->style()) {
			st->unpolish(btn);
			st->polish(btn);
		}
		btn->update();
	};

	applyModeButtonStyle(_workspaceMeetingModeBtn, !channelSelected, AppTheme::Icon::Video);
	applyModeButtonStyle(_workspaceChannelModeBtn, channelSelected, AppTheme::Icon::Server);

	if (!_workspaceModeRestartBanner) {
		return;
	}
	const bool restartPending = _session.isWorkspaceModeRestartPending();
	if (!restartPending) {
		if (!_workspaceModeRestartBanner->isHidden()) {
			_workspaceModeRestartBanner->hide();
		}
		return;
	}

	const QString targetName = channelSelected
		? QCoreApplication::translate("MeetingUI", "Channel Mode")
		: QCoreApplication::translate("MeetingUI", "Meeting Mode");
	const QString bannerText = QCoreApplication::translate(
		"MeetingUI",
		"Workspace mode changed to %1. Restart Cohavora to switch the main window shell.")
		.arg(targetName);
	if (_workspaceModeRestartLabel && _workspaceModeRestartLabel->text() != bannerText) {
		_workspaceModeRestartLabel->setText(bannerText);
	}
	if (_workspaceModeRestartBtn) {
		const QString btnText = QCoreApplication::translate("MeetingUI", "Restart Now");
		if (_workspaceModeRestartBtn->text() != btnText) {
			_workspaceModeRestartBtn->setText(btnText);
			_workspaceModeRestartBtn->setAccessibleName(btnText);
		}
	}
	if (_workspaceModeRestartBanner->isHidden()) {
		_workspaceModeRestartBanner->show();
	}
}

QWidget *SettingsDialog::buildGeneralPage() {
	auto *scroll = makeScrollablePage(_pages);
	auto *content = scroll->widget();
	auto *layout = static_cast<QVBoxLayout *>(content->layout());

	// Card 1: Appearance & Language (visual theme swatches + MVD gallery + custom theme + language)
	_visualEffectCombo = createAccessibleComboBox(content);
	_visualEffectCombo->setObjectName(QStringLiteral("settingsVisualEffectCombo"));
	_visualEffectCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Background effects"));
	_visualEffectCombo->addItem(QCoreApplication::translate("MeetingUI", "Simple"), QStringLiteral("off"));
	_visualEffectCombo->addItem(QCoreApplication::translate("MeetingUI", "Nebula"), QStringLiteral("nebula"));
	_visualEffectCombo->addItem(QCoreApplication::translate("MeetingUI", "Tide"), QStringLiteral("tide"));
	_visualEffectCombo->addItem(QCoreApplication::translate("MeetingUI", "Aurora"), QStringLiteral("aurora"));
	_visualEffectCombo->addItem(QCoreApplication::translate("MeetingUI", "Orbit"), QStringLiteral("orbit"));
	_visualEffectCombo->addItem(QCoreApplication::translate("MeetingUI", "Bokeh"), QStringLiteral("bokeh"));
	_visualEffectCombo->addItem(QCoreApplication::translate("MeetingUI", "Contours"), QStringLiteral("contours"));
	_visualEffectCombo->addItem(QCoreApplication::translate("MeetingUI", "Custom"), QStringLiteral("custom"));
	_visualEffectCombo->setMinimumWidth(132);

	const auto immediateChangeHint = QCoreApplication::translate(
		"MeetingUI", "Changes apply immediately and are saved for the next launch.");
	auto *appearanceHeaderRight = new QWidget(content);
	appearanceHeaderRight->setAutoFillBackground(false);
	Style::setSurfaceRole(*appearanceHeaderRight, Style::SurfaceRole::ContentTransparent);
	auto *appearanceHeaderRightLayout = new QHBoxLayout(appearanceHeaderRight);
	appearanceHeaderRightLayout->setContentsMargins(0, 0, 0, 0);
	appearanceHeaderRightLayout->setSpacing(6);
	auto *effectHintIcon = makeHintIcon(
		QCoreApplication::translate("MeetingUI", "Background effects"),
		QCoreApplication::translate("MeetingUI", "Background effects follow the theme and use fewer resources during meetings. Changes apply immediately."),
		appearanceHeaderRight,
		15);
	effectHintIcon->setObjectName(QStringLiteral("settingsVisualEffectHintIcon"));
	appearanceHeaderRightLayout->addWidget(effectHintIcon, 0, Qt::AlignVCenter);
	appearanceHeaderRightLayout->addWidget(_visualEffectCombo, 0, Qt::AlignVCenter);

	QVBoxLayout *appearanceBody = nullptr;
	auto *appearanceCard = makeSettingsCard(
		QCoreApplication::translate("MeetingUI", "Appearance & Language"),
		content, &appearanceBody, appearanceHeaderRight);
	bindCardTitle(appearanceCard, QT_TRANSLATE_NOOP("MeetingUI", "Appearance & Language"));

	_crashFallbackBanner = new QFrame(appearanceCard);
	_crashFallbackBanner->setObjectName(QStringLiteral("settingsCrashFallbackBanner"));
	Style::setSurfaceRole(*_crashFallbackBanner, Style::SurfaceRole::Banner);
	Style::setSemanticState(*_crashFallbackBanner, Style::SemanticState::Warning);
	auto *crashBannerLayout = new QHBoxLayout(_crashFallbackBanner);
	crashBannerLayout->setContentsMargins(10, 8, 10, 8);
	crashBannerLayout->setSpacing(8);
	_crashFallbackLabel = new QLabel(
		QCoreApplication::translate(
			"MeetingUI",
			"A custom theme caused an unexpected exit on the previous launch and was safely reset to Nebula."),
		_crashFallbackBanner);
	_crashFallbackLabel->setWordWrap(true);
	Style::setTypographyRole(*_crashFallbackLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_crashFallbackLabel, Style::SemanticState::Warning);
	crashBannerLayout->addWidget(_crashFallbackLabel, 1);
	_crashFallbackDismissBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Acknowledge"),
		_crashFallbackBanner);
	_crashFallbackDismissBtn->setObjectName(QStringLiteral("settingsCrashFallbackDismissBtn"));
	_crashFallbackDismissBtn->setAccessibleName(_crashFallbackDismissBtn->text());
	_crashFallbackDismissBtn->setAutoDefault(false);
	_crashFallbackDismissBtn->setCursor(Qt::PointingHandCursor);
	Style::setControlRole(*_crashFallbackDismissBtn, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_crashFallbackDismissBtn, Style::SizeVariant::Compact);
	connect(_crashFallbackDismissBtn, &QPushButton::clicked, this, [this] {
		AppTheme::acknowledgeCustomThemeCrashFallback();
		syncThemeControls();
	});
	crashBannerLayout->addWidget(_crashFallbackDismissBtn, 0, Qt::AlignVCenter);
	_crashFallbackBanner->setVisible(AppTheme::customThemeCrashFallbackTriggered());
	appearanceBody->addWidget(_crashFallbackBanner);

	auto *swatchRow = new QHBoxLayout();
	swatchRow->setContentsMargins(0, 0, 0, 0);
	swatchRow->setSpacing(8);
	const std::array<std::pair<AppTheme::Theme, QString>, 4> swatchSpecs = {{
		{ AppTheme::Theme::System, QCoreApplication::translate("MeetingUI", "System") },
		{ AppTheme::Theme::Light, QCoreApplication::translate("MeetingUI", "Light") },
		{ AppTheme::Theme::Dark, QCoreApplication::translate("MeetingUI", "Dark") },
		{ AppTheme::Theme::Teal, QCoreApplication::translate("MeetingUI", "Teal") },
	}};
	for (size_t i = 0; i < swatchSpecs.size(); ++i) {
		auto *btn = new QPushButton(swatchSpecs[i].second, appearanceCard);
		btn->setObjectName(QStringLiteral("settingsThemeSwatch"));
		btn->setCheckable(true);
		btn->setAutoDefault(false);
		btn->setCursor(Qt::PointingHandCursor);
		btn->setFixedHeight(36);
		btn->setIconSize(QSize(14, 14));
		btn->setIcon(buildThemeSwatchIcon(swatchSpecs[i].first, devicePixelRatioF()));
		Style::setControlRole(*btn, Style::ControlRole::Secondary);
		Style::setSizeVariant(*btn, Style::SizeVariant::Normal);
		const auto targetTheme = swatchSpecs[i].first;
		connect(btn, &QPushButton::toggled, this, [this, targetTheme](bool checked) {
			// UIA Toggle changes checked state without emitting clicked. The selected
			// theme cannot be deselected; syncThemeControls blocks recursive toggles.
			if (checked) AppTheme::setTheme(targetTheme);
			else syncThemeControls();
		});
		_themeSwatchButtons[i] = btn;
		swatchRow->addWidget(btn, 1);
	}
	appearanceBody->addLayout(swatchRow);

	_themeGalleryModel = new ThemeGalleryModel(appearanceCard);
	_themeGalleryView = new QListView(appearanceCard);
	_themeGalleryView->setObjectName(QStringLiteral("settingsThemeGalleryView"));
	_themeGalleryView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Theme gallery"));
	_themeGalleryView->setAccessibleDescription(QCoreApplication::translate(
		"MeetingUI", "Choose a built-in ambient visual effect or custom theme package"));
	_themeGalleryView->setFrameShape(QFrame::NoFrame);
	_themeGalleryView->setAutoFillBackground(false);
	Style::setSurfaceRole(*_themeGalleryView, Style::SurfaceRole::ContentTransparent);
	if (auto *galleryVp = _themeGalleryView->viewport()) {
		galleryVp->setAutoFillBackground(false);
		Style::setSurfaceRole(*galleryVp, Style::SurfaceRole::ContentTransparent);
	}
	_themeGalleryView->setViewMode(QListView::IconMode);
	_themeGalleryView->setFlow(QListView::LeftToRight);
	_themeGalleryView->setWrapping(true);
	_themeGalleryView->setResizeMode(QListView::Adjust);
	_themeGalleryView->setUniformItemSizes(true);
	_themeGalleryView->setGridSize(QSize(138, 110));
	_themeGalleryView->setSpacing(2);
	_themeGalleryView->setMovement(QListView::Static);
	_themeGalleryView->setSelectionMode(QAbstractItemView::SingleSelection);
	_themeGalleryView->setEditTriggers(QAbstractItemView::NoEditTriggers);
	_themeGalleryView->setMouseTracking(true);
	_themeGalleryView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	_themeGalleryView->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	_themeGalleryView->setMinimumHeight(228);
	_themeGalleryView->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
	_themeGalleryView->setModel(_themeGalleryModel);
	_themeGalleryView->setItemDelegate(new ThemeGalleryDelegate(_themeGalleryView));
	appearanceBody->addWidget(_themeGalleryView);

	const auto activateGalleryIndex = [this](const QModelIndex &idx) {
		if (!idx.isValid() || _updatingUi || _retranslating || !_themeGalleryModel) {
			return;
		}
		const auto mode = static_cast<AppTheme::VisualMode>(
			idx.data(ThemeGalleryModel::ModeRole).toInt());
		if (mode == AppTheme::VisualMode::Custom && !AppTheme::hasSavedCustomTheme()) {
			setCustomThemeFeedback(
				QCoreApplication::translate(
					"MeetingUI",
					"Import a .cohatheme package, paste a share code, or choose a local wallpaper below."),
				Style::SemanticState::Muted);
			if (_wallpaperPanel && !_wallpaperPanel->isVisible()) {
				_wallpaperPanel->setVisible(true);
				if (_wallpaperToggleBtn) {
					const QSignalBlocker b(_wallpaperToggleBtn);
					_wallpaperToggleBtn->setChecked(true);
				}
			}
			syncThemeControls();
			return;
		}
		if (AppTheme::visualMode() != mode) {
			AppTheme::setVisualMode(mode);
		}
		syncThemeControls();
	};
	connect(_themeGalleryView, &QListView::clicked, this, activateGalleryIndex);
	connect(_themeGalleryView, &QListView::activated, this, activateGalleryIndex);
	if (auto *sel = _themeGalleryView->selectionModel()) {
		connect(sel, &QItemSelectionModel::currentChanged, this,
			[activateGalleryIndex](const QModelIndex &current, const QModelIndex &) {
				activateGalleryIndex(current);
			});
	}

	auto *themeActionRow = new QHBoxLayout();
	themeActionRow->setContentsMargins(0, 0, 0, 0);
	themeActionRow->setSpacing(8);

	_importThemeBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Import Theme..."),
		appearanceCard);
	_importThemeBtn->setObjectName(QStringLiteral("settingsImportThemeBtn"));
	_importThemeBtn->setAccessibleName(_importThemeBtn->text());
	_importThemeBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Import .cohatheme or .json theme package"));
	_importThemeBtn->setAutoDefault(false);
	_importThemeBtn->setCursor(Qt::PointingHandCursor);
	Style::setControlRole(*_importThemeBtn, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_importThemeBtn, Style::SizeVariant::Compact);
	connect(_importThemeBtn, &QPushButton::clicked, this, [this] {
		if (_importThemeFileDialog) {
			_importThemeFileDialog->raise();
			_importThemeFileDialog->activateWindow();
			return;
		}
		const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
			? AppTheme::Tone::Dark
			: AppTheme::Tone::Light;
		auto *dlg = new QFileDialog(
			this,
			QCoreApplication::translate("MeetingUI", "Import Theme Package"));
		dlg->setObjectName(QStringLiteral("settingsImportThemeFileDialog"));
		dlg->setAttribute(Qt::WA_DeleteOnClose);
		dlg->setWindowModality(Qt::WindowModal);
		dlg->setOption(QFileDialog::DontUseNativeDialog);
		dlg->setAcceptMode(QFileDialog::AcceptOpen);
		dlg->setFileMode(QFileDialog::ExistingFile);
		dlg->setNameFilter(
			QCoreApplication::translate("MeetingUI", "Theme Packages (*.cohatheme *.json);;All Files (*)"));
		AppTheme::setTone(*dlg, tone);
		AppTheme::styleChoiceControls(*dlg, tone);
		_importThemeFileDialog = dlg;
		QPointer<SettingsDialog> self(this);
		QPointer<QFileDialog> dlgGuard(dlg);
		connect(dlg, &QDialog::finished, this, [self, dlgGuard](int result) {
			if (!self || self->_closed || !dlgGuard || result != QDialog::Accepted) {
				return;
			}
			const QStringList files = dlgGuard->selectedFiles();
			if (!files.isEmpty() && !files.front().isEmpty()) {
				self->handleDroppedThemeFile(files.front());
			}
		});
		dlg->open();
	});
	themeActionRow->addWidget(_importThemeBtn);

	_pasteShareCodeBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Share Code..."),
		appearanceCard);
	_pasteShareCodeBtn->setObjectName(QStringLiteral("settingsPasteShareCodeBtn"));
	_pasteShareCodeBtn->setAccessibleName(_pasteShareCodeBtn->text());
	_pasteShareCodeBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Paste a cohatheme1: share code"));
	_pasteShareCodeBtn->setAutoDefault(false);
	_pasteShareCodeBtn->setCursor(Qt::PointingHandCursor);
	Style::setControlRole(*_pasteShareCodeBtn, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_pasteShareCodeBtn, Style::SizeVariant::Compact);
	themeActionRow->addWidget(_pasteShareCodeBtn);

	_wallpaperToggleBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Local Wallpaper..."),
		appearanceCard);
	_wallpaperToggleBtn->setObjectName(QStringLiteral("settingsWallpaperToggleBtn"));
	_wallpaperToggleBtn->setAccessibleName(_wallpaperToggleBtn->text());
	_wallpaperToggleBtn->setCheckable(true);
	_wallpaperToggleBtn->setChecked(false);
	_wallpaperToggleBtn->setAutoDefault(false);
	_wallpaperToggleBtn->setCursor(Qt::PointingHandCursor);
	Style::setControlRole(*_wallpaperToggleBtn, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_wallpaperToggleBtn, Style::SizeVariant::Compact);
	themeActionRow->addWidget(_wallpaperToggleBtn);

	themeActionRow->addStretch(1);

	_clearCustomThemeBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Clear Custom"),
		appearanceCard);
	_clearCustomThemeBtn->setObjectName(QStringLiteral("settingsClearCustomThemeBtn"));
	_clearCustomThemeBtn->setAccessibleName(_clearCustomThemeBtn->text());
	_clearCustomThemeBtn->setAutoDefault(false);
	_clearCustomThemeBtn->setCursor(Qt::PointingHandCursor);
	Style::setControlRole(*_clearCustomThemeBtn, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_clearCustomThemeBtn, Style::SizeVariant::Compact);
	connect(_clearCustomThemeBtn, &QPushButton::clicked, this, [this] {
		AppTheme::clearCustomTheme();
		if (_themeGalleryModel) {
			_themeGalleryModel->rebuild();
		}
		syncThemeControls();
		refreshDialogThemeVisuals();
		setCustomThemeFeedback(
			QCoreApplication::translate("MeetingUI", "Custom theme cleared."),
			Style::SemanticState::Muted);
	});
	themeActionRow->addWidget(_clearCustomThemeBtn);
	appearanceBody->addLayout(themeActionRow);

	_shareCodeRow = new QWidget(appearanceCard);
	_shareCodeRow->setObjectName(QStringLiteral("settingsShareCodeRow"));
	_shareCodeRow->setAutoFillBackground(false);
	Style::setSurfaceRole(*_shareCodeRow, Style::SurfaceRole::ContentTransparent);
	auto *shareCodeLayout = new QHBoxLayout(_shareCodeRow);
	shareCodeLayout->setContentsMargins(0, 0, 0, 0);
	shareCodeLayout->setSpacing(8);
	_shareCodeEdit = new QLineEdit(_shareCodeRow);
	_shareCodeEdit->setObjectName(QStringLiteral("settingsShareCodeEdit"));
	_shareCodeEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Theme share code"));
	_shareCodeEdit->setPlaceholderText(QStringLiteral("cohatheme1:..."));
	_shareCodeEdit->setClearButtonEnabled(true);
	Style::setSizeVariant(*_shareCodeEdit, Style::SizeVariant::Compact);
	shareCodeLayout->addWidget(_shareCodeEdit, 1);
	_applyShareCodeBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Apply"), _shareCodeRow);
	_applyShareCodeBtn->setObjectName(QStringLiteral("settingsApplyShareCodeBtn"));
	_applyShareCodeBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Apply share code"));
	_applyShareCodeBtn->setAutoDefault(false);
	_applyShareCodeBtn->setCursor(Qt::PointingHandCursor);
	Style::setControlRole(*_applyShareCodeBtn, Style::ControlRole::Primary);
	Style::setSizeVariant(*_applyShareCodeBtn, Style::SizeVariant::Compact);
	shareCodeLayout->addWidget(_applyShareCodeBtn);
	_shareCodeRow->hide();
	appearanceBody->addWidget(_shareCodeRow);

	const auto applyShareCodeText = [this](const QString &raw) {
		const QString trimmed = raw.trimmed();
		if (trimmed.isEmpty()) {
			if (_shareCodeRow) _shareCodeRow->show();
			if (_shareCodeEdit) _shareCodeEdit->setFocus();
			setCustomThemeFeedback(
				QCoreApplication::translate("MeetingUI", "Paste a cohatheme1: share code and click Apply."),
				Style::SemanticState::Muted);
			return;
		}
		const auto res = AppTheme::importThemeFromShareCode(trimmed);
		if (res.ok) {
			if (_themeGalleryModel) _themeGalleryModel->rebuild();
			syncThemeControls();
			refreshDialogThemeVisuals();
			setCustomThemeFeedback(
				QCoreApplication::translate("MeetingUI", "Custom theme applied from share code."),
				Style::SemanticState::Success);
		} else {
			if (_shareCodeRow) _shareCodeRow->show();
			setCustomThemeFeedback(
				res.safeMessage.empty()
					? QCoreApplication::translate("MeetingUI", "Invalid theme share code.")
					: QString::fromStdString(res.safeMessage),
				Style::SemanticState::Danger);
		}
	};
	connect(_pasteShareCodeBtn, &QPushButton::clicked, this, [this, applyShareCodeText] {
		const QString clip = QApplication::clipboard()
			? QApplication::clipboard()->text().trimmed()
			: QString();
		const bool validCandidate =
			clip.startsWith(QStringLiteral("cohatheme1:")) &&
			clip.size() <= static_cast<int>(Cohavora::Effects::kMaxShareCodeChars);
		if (validCandidate) {
			if (_shareCodeEdit) {
				_shareCodeEdit->setText(clip);
			}
			applyShareCodeText(clip);
		} else if (_shareCodeRow) {
			const bool nextVisible = !_shareCodeRow->isVisible();
			if (nextVisible && _shareCodeEdit) {
				_shareCodeEdit->clear();
			}
			_shareCodeRow->setVisible(nextVisible);
			if (nextVisible && _shareCodeEdit) {
				_shareCodeEdit->setFocus();
			}
		}
	});
	connect(_applyShareCodeBtn, &QPushButton::clicked, this, [this, applyShareCodeText] {
		applyShareCodeText(_shareCodeEdit ? _shareCodeEdit->text() : QString());
	});

	_wallpaperPanel = new QFrame(appearanceCard);
	_wallpaperPanel->setObjectName(QStringLiteral("settingsWallpaperPanel"));
	Style::setSurfaceRole(*_wallpaperPanel, Style::SurfaceRole::Banner);
	auto *wpLayout = new QVBoxLayout(_wallpaperPanel);
	wpLayout->setContentsMargins(12, 10, 12, 10);
	wpLayout->setSpacing(8);

	_wallpaperTitleLabel = new QLabel(
		QCoreApplication::translate("MeetingUI", "Local Wallpaper"),
		_wallpaperPanel);
	Style::setTypographyRole(*_wallpaperTitleLabel, Style::TypographyRole::BodyMedium);
	wpLayout->addWidget(_wallpaperTitleLabel);

	auto *wpFileRow = new QHBoxLayout();
	wpFileRow->setSpacing(8);
	_wallpaperPathEdit = new QLineEdit(_wallpaperPanel);
	_wallpaperPathEdit->setObjectName(QStringLiteral("settingsWallpaperPathEdit"));
	_wallpaperPathEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Wallpaper image path"));
	_wallpaperPathEdit->setReadOnly(true);
	_wallpaperPathEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Choose PNG, JPG, or WebP image..."));
	Style::setSizeVariant(*_wallpaperPathEdit, Style::SizeVariant::Compact);
	wpFileRow->addWidget(_wallpaperPathEdit, 1);

	_wallpaperBrowseBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Choose Image..."),
		_wallpaperPanel);
	_wallpaperBrowseBtn->setObjectName(QStringLiteral("settingsWallpaperBrowseBtn"));
	_wallpaperBrowseBtn->setAccessibleName(_wallpaperBrowseBtn->text());
	_wallpaperBrowseBtn->setAutoDefault(false);
	_wallpaperBrowseBtn->setCursor(Qt::PointingHandCursor);
	Style::setControlRole(*_wallpaperBrowseBtn, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_wallpaperBrowseBtn, Style::SizeVariant::Compact);
	connect(_wallpaperBrowseBtn, &QPushButton::clicked, this, [this] {
		if (_wallpaperFileDialog) {
			_wallpaperFileDialog->raise();
			_wallpaperFileDialog->activateWindow();
			return;
		}
		const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
			? AppTheme::Tone::Dark
			: AppTheme::Tone::Light;
		auto *dlg = new QFileDialog(
			this,
			QCoreApplication::translate("MeetingUI", "Choose Wallpaper Image"));
		dlg->setObjectName(QStringLiteral("settingsWallpaperImageDialog"));
		dlg->setAttribute(Qt::WA_DeleteOnClose);
		dlg->setWindowModality(Qt::WindowModal);
		dlg->setOption(QFileDialog::DontUseNativeDialog);
		dlg->setAcceptMode(QFileDialog::AcceptOpen);
		dlg->setFileMode(QFileDialog::ExistingFile);
		dlg->setNameFilter(
			QCoreApplication::translate("MeetingUI", "Images (*.png *.jpg *.jpeg *.webp);;All Files (*)"));
		AppTheme::setTone(*dlg, tone);
		AppTheme::styleChoiceControls(*dlg, tone);
		_wallpaperFileDialog = dlg;
		QPointer<SettingsDialog> self(this);
		QPointer<QFileDialog> dlgGuard(dlg);
		connect(dlg, &QDialog::finished, this, [self, dlgGuard](int result) {
			if (!self || self->_closed || !dlgGuard || result != QDialog::Accepted) {
				return;
			}
			const QStringList files = dlgGuard->selectedFiles();
			if (!files.isEmpty() && !files.front().isEmpty() && self->_wallpaperPathEdit) {
				self->_wallpaperPathEdit->setText(files.front());
			}
		});
		dlg->open();
	});
	wpFileRow->addWidget(_wallpaperBrowseBtn);
	wpLayout->addLayout(wpFileRow);

	auto *wpSlidersGrid = new QGridLayout();
	wpSlidersGrid->setHorizontalSpacing(10);
	wpSlidersGrid->setVerticalSpacing(6);

	_wallpaperBlurLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Blur Radius"), _wallpaperPanel);
	_wallpaperBlurLabel->setProperty("keepSingleLine", true);
	_wallpaperBlurSlider = new QSlider(Qt::Horizontal, _wallpaperPanel);
	_wallpaperBlurSlider->setObjectName(QStringLiteral("settingsWallpaperBlurSlider"));
	_wallpaperBlurSlider->setAccessibleName(_wallpaperBlurLabel->text());
	_wallpaperBlurSlider->setRange(0, 24);
	_wallpaperBlurSlider->setValue(6);
	_wallpaperBlurValueLabel = new QLabel(QStringLiteral("6 px"), _wallpaperPanel);
	_wallpaperBlurValueLabel->setProperty("keepSingleLine", true);
	_wallpaperBlurValueLabel->setMinimumWidth(42);
	_wallpaperBlurValueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	Style::setTypographyRole(*_wallpaperBlurValueLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_wallpaperBlurValueLabel, Style::SemanticState::Muted);
	connect(_wallpaperBlurSlider, &QSlider::valueChanged, this, [this](int value) {
		if (_wallpaperBlurValueLabel) {
			_wallpaperBlurValueLabel->setText(QStringLiteral("%1 px").arg(value));
		}
	});
	wpSlidersGrid->addWidget(_wallpaperBlurLabel, 0, 0);
	wpSlidersGrid->addWidget(_wallpaperBlurSlider, 0, 1);
	wpSlidersGrid->addWidget(_wallpaperBlurValueLabel, 0, 2);

	_wallpaperBrightnessLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Brightness"), _wallpaperPanel);
	_wallpaperBrightnessLabel->setProperty("keepSingleLine", true);
	_wallpaperBrightnessSlider = new QSlider(Qt::Horizontal, _wallpaperPanel);
	_wallpaperBrightnessSlider->setObjectName(QStringLiteral("settingsWallpaperBrightnessSlider"));
	_wallpaperBrightnessSlider->setAccessibleName(_wallpaperBrightnessLabel->text());
	_wallpaperBrightnessSlider->setRange(40, 130);
	_wallpaperBrightnessSlider->setValue(100);
	_wallpaperBrightnessValueLabel = new QLabel(QStringLiteral("100%"), _wallpaperPanel);
	_wallpaperBrightnessValueLabel->setProperty("keepSingleLine", true);
	_wallpaperBrightnessValueLabel->setMinimumWidth(42);
	_wallpaperBrightnessValueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	Style::setTypographyRole(*_wallpaperBrightnessValueLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_wallpaperBrightnessValueLabel, Style::SemanticState::Muted);
	connect(_wallpaperBrightnessSlider, &QSlider::valueChanged, this, [this](int value) {
		if (_wallpaperBrightnessValueLabel) {
			_wallpaperBrightnessValueLabel->setText(QStringLiteral("%1%").arg(value));
		}
	});
	wpSlidersGrid->addWidget(_wallpaperBrightnessLabel, 1, 0);
	wpSlidersGrid->addWidget(_wallpaperBrightnessSlider, 1, 1);
	wpSlidersGrid->addWidget(_wallpaperBrightnessValueLabel, 1, 2);
	wpSlidersGrid->setColumnStretch(1, 1);
	wpLayout->addLayout(wpSlidersGrid);

	auto *wpOverlayRow = new QHBoxLayout();
	wpOverlayRow->setSpacing(10);
	_wallpaperOverlayLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Overlay Effect"), _wallpaperPanel);
	_wallpaperOverlayLabel->setProperty("keepSingleLine", true);
	wpOverlayRow->addWidget(_wallpaperOverlayLabel);
	_wallpaperOverlayCombo = createAccessibleComboBox(_wallpaperPanel);
	_wallpaperOverlayCombo->setObjectName(QStringLiteral("settingsWallpaperOverlayCombo"));
	_wallpaperOverlayCombo->setAccessibleName(_wallpaperOverlayLabel->text());
	_wallpaperOverlayCombo->addItem(QCoreApplication::translate("MeetingUI", "None"), static_cast<int>(Cohavora::Effects::LayerType::Gradient));
	_wallpaperOverlayCombo->addItem(QCoreApplication::translate("MeetingUI", "Tide"), static_cast<int>(Cohavora::Effects::LayerType::Tide));
	_wallpaperOverlayCombo->addItem(QCoreApplication::translate("MeetingUI", "Nebula"), static_cast<int>(Cohavora::Effects::LayerType::Nebula));
	_wallpaperOverlayCombo->addItem(QCoreApplication::translate("MeetingUI", "Aurora"), static_cast<int>(Cohavora::Effects::LayerType::Aurora));
	_wallpaperOverlayCombo->addItem(QCoreApplication::translate("MeetingUI", "Orbit"), static_cast<int>(Cohavora::Effects::LayerType::Orbit));
	_wallpaperOverlayCombo->addItem(QCoreApplication::translate("MeetingUI", "Bokeh"), static_cast<int>(Cohavora::Effects::LayerType::Bokeh));
	_wallpaperOverlayCombo->addItem(QCoreApplication::translate("MeetingUI", "Contours"), static_cast<int>(Cohavora::Effects::LayerType::Contours));
	_wallpaperOverlayCombo->setCurrentIndex(1);
	_wallpaperOverlayLabel->setBuddy(_wallpaperOverlayCombo);
	wpOverlayRow->addWidget(_wallpaperOverlayCombo, 1);

	_wallpaperRepelCheck = new QCheckBox(QCoreApplication::translate("MeetingUI", "Pointer repel"), _wallpaperPanel);
	_wallpaperRepelCheck->setObjectName(QStringLiteral("settingsWallpaperRepelCheck"));
	_wallpaperRepelCheck->setAccessibleName(_wallpaperRepelCheck->text());
	_wallpaperRepelCheck->setChecked(true);
	wpOverlayRow->addWidget(_wallpaperRepelCheck);

	_applyWallpaperBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Apply Wallpaper"), _wallpaperPanel);
	_applyWallpaperBtn->setObjectName(QStringLiteral("settingsApplyWallpaperBtn"));
	_applyWallpaperBtn->setAccessibleName(_applyWallpaperBtn->text());
	_applyWallpaperBtn->setAutoDefault(false);
	_applyWallpaperBtn->setCursor(Qt::PointingHandCursor);
	Style::setControlRole(*_applyWallpaperBtn, Style::ControlRole::Primary);
	Style::setSizeVariant(*_applyWallpaperBtn, Style::SizeVariant::Compact);
	connect(_applyWallpaperBtn, &QPushButton::clicked, this, [this] {
		const QString path = _wallpaperPathEdit ? _wallpaperPathEdit->text().trimmed() : QString();
		if (path.isEmpty()) {
			setCustomThemeFeedback(
				QCoreApplication::translate("MeetingUI", "Choose an image file first."),
				Style::SemanticState::Warning);
			return;
		}
		importWallpaperFromPath(path);
	});
	wpOverlayRow->addWidget(_applyWallpaperBtn);
	wpLayout->addLayout(wpOverlayRow);

	_wallpaperPanel->hide();
	appearanceBody->addWidget(_wallpaperPanel);
	connect(_wallpaperToggleBtn, &QPushButton::toggled, this, [this](bool checked) {
		if (_wallpaperPanel) {
			_wallpaperPanel->setVisible(checked);
		}
	});

	auto *opacityRow = new QHBoxLayout();
	opacityRow->setContentsMargins(0, 0, 0, 0);
	opacityRow->setSpacing(10);
	_panelOpacityLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Panel Opacity"), appearanceCard);
	_panelOpacityLabel->setProperty("keepSingleLine", true);
	opacityRow->addWidget(_panelOpacityLabel);
	_panelOpacitySlider = new QSlider(Qt::Horizontal, appearanceCard);
	_panelOpacitySlider->setObjectName(QStringLiteral("settingsPanelOpacitySlider"));
	_panelOpacitySlider->setAccessibleName(_panelOpacityLabel->text());
	_panelOpacitySlider->setRange(kMinPanelOpacityPercent, kMaxPanelOpacityPercent);
	const int initialOpacityPercent = panelOpacityPercentFromDelta(Style::previewGlassOpacityDelta());
	_panelOpacitySlider->setValue(initialOpacityPercent);
	opacityRow->addWidget(_panelOpacitySlider, 1);
	_panelOpacityValueLabel = new QLabel(
		formatPanelOpacityPercent(initialOpacityPercent),
		appearanceCard);
	_panelOpacityValueLabel->setProperty("keepSingleLine", true);
	_panelOpacityValueLabel->setMinimumWidth(44);
	_panelOpacityValueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	Style::setTypographyRole(*_panelOpacityValueLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_panelOpacityValueLabel, Style::SemanticState::Muted);
	opacityRow->addWidget(_panelOpacityValueLabel);
	_panelOpacityPersistTimer = new QTimer(this);
	_panelOpacityPersistTimer->setSingleShot(true);
	_panelOpacityPersistTimer->setInterval(120);
	connect(_panelOpacityPersistTimer, &QTimer::timeout, this, [this] {
		if (_panelOpacitySlider) {
			persistPanelOpacityDeltaIfChanged(panelOpacityDeltaFromPercent(_panelOpacitySlider->value()));
		}
	});
	connect(_panelOpacitySlider, &QSlider::valueChanged, this, [this](int percent) {
		if (_panelOpacityValueLabel) {
			_panelOpacityValueLabel->setText(formatPanelOpacityPercent(percent));
		}
		if (!_updatingUi && !_retranslating) {
			Style::setPreviewGlassOpacityDelta(panelOpacityDeltaFromPercent(percent));
			AppTheme::notifyGlassOpacityChanged();
			if (_panelOpacityPersistTimer) {
				_panelOpacityPersistTimer->start();
			}
		}
	});
	connect(_panelOpacitySlider, &QSlider::sliderReleased, this, [this] {
		if (_panelOpacityPersistTimer) {
			_panelOpacityPersistTimer->stop();
		}
		if (_panelOpacitySlider) {
			persistPanelOpacityDeltaIfChanged(panelOpacityDeltaFromPercent(_panelOpacitySlider->value()));
		}
	});
	appearanceBody->addLayout(opacityRow);

	_customThemeStatusLabel = new QLabel(appearanceCard);
	_customThemeStatusLabel->setObjectName(QStringLiteral("settingsCustomThemeStatus"));
	_customThemeStatusLabel->setWordWrap(true);
	_customThemeStatusLabel->setTextFormat(Qt::PlainText);
	Style::setTypographyRole(*_customThemeStatusLabel, Style::TypographyRole::Caption);
	_customThemeStatusLabel->hide();
	appearanceBody->addWidget(_customThemeStatusLabel);

	_inMeetingVisualEffects = new QCheckBox(
		QCoreApplication::translate("MeetingUI", "Enable dynamic background effects in meetings"),
		appearanceCard);
	_inMeetingVisualEffects->setObjectName(QStringLiteral("settingsInMeetingVisualEffects"));
	bindTranslatedText(_inMeetingVisualEffects, QT_TRANSLATE_NOOP("MeetingUI", "Enable dynamic background effects in meetings"));
	const auto inMeetingEffectsHintText = QCoreApplication::translate("MeetingUI",
		"Render theme background effects on the meeting top bar, bottom toolbar, and sidebars (excludes the video canvas). Disable to reduce GPU/CPU usage during meetings.");
	auto *inMeetingEffectsHintIcon = makeHintIcon(
		_inMeetingVisualEffects->text(), inMeetingEffectsHintText, appearanceCard);
	inMeetingEffectsHintIcon->setObjectName(QStringLiteral("settingsInMeetingVisualEffectsHintIcon"));
	_inMeetingVisualEffects->setAccessibleDescription(inMeetingEffectsHintText);
	_inMeetingVisualEffects->setChecked(AppTheme::inMeetingVisualEffectsEnabled());
	appearanceBody->addLayout(makeTitleWithHintRow(_inMeetingVisualEffects, inMeetingEffectsHintIcon));

	auto *langDivider = new QFrame(appearanceCard);
	langDivider->setObjectName(QStringLiteral("settingsRowDivider"));
	langDivider->setFixedHeight(1);
	appearanceBody->addWidget(langDivider);

	auto *languageLabel = makeSectionTitle(QCoreApplication::translate("MeetingUI", "Language"), appearanceCard);
	bindTranslatedText(languageLabel, QT_TRANSLATE_NOOP("MeetingUI", "Language"));
	auto *languageHintIcon = makeHintIcon(languageLabel->text(), immediateChangeHint, appearanceCard);
	languageHintIcon->setObjectName(QStringLiteral("settingsLanguageHintIcon"));
	appearanceBody->addLayout(makeTitleWithHintRow(languageLabel, languageHintIcon));
	_languageCombo = createAccessibleComboBox(appearanceCard);
	_languageCombo->setObjectName(QStringLiteral("settingsLanguageCombo"));
	_languageCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Language"));
	_languageCombo->addItem(QCoreApplication::translate("MeetingUI", "Follow system"),
		AppTranslation::languageId(AppTranslation::Language::System));
	for (const auto &opt : AppTranslation::supportedLanguages()) {
		_languageCombo->addItem(QString::fromUtf8(opt.nativeName),
			QString::fromLatin1(opt.id));
	}
	languageLabel->setBuddy(_languageCombo);
	appearanceBody->addWidget(_languageCombo);
	_languageStatusLabel = new QLabel(appearanceCard);
	_languageStatusLabel->setObjectName(QStringLiteral("settingsLanguageStatusLabel"));
	_languageStatusLabel->setWordWrap(true);
	_languageStatusLabel->setVisible(false);
	appearanceBody->addWidget(_languageStatusLabel);
	layout->addWidget(appearanceCard);

	// Card 2: Default Join Preferences
	QVBoxLayout *joinBody = nullptr;
	auto *joinCard = makeSettingsCard(
		QCoreApplication::translate("MeetingUI", "Default Join Preferences"), content, &joinBody);
	bindCardTitle(joinCard, QT_TRANSLATE_NOOP("MeetingUI", "Default Join Preferences"));
	_generalCamera = new QCheckBox(QCoreApplication::translate("MeetingUI", "Enable camera on joining"), joinCard);
	_generalCamera->setObjectName(QStringLiteral("settingsJoinCamera"));
	bindTranslatedText(_generalCamera, QT_TRANSLATE_NOOP("MeetingUI", "Enable camera on joining"));
	_generalMicrophone = new QCheckBox(QCoreApplication::translate("MeetingUI", "Enable microphone on joining"), joinCard);
	_generalMicrophone->setObjectName(QStringLiteral("settingsJoinMicrophone"));
	bindTranslatedText(_generalMicrophone, QT_TRANSLATE_NOOP("MeetingUI", "Enable microphone on joining"));
	_generalSpeaker = new QCheckBox(QCoreApplication::translate("MeetingUI", "Use computer audio when joining"), joinCard);
	bindTranslatedText(_generalSpeaker, QT_TRANSLATE_NOOP("MeetingUI", "Use computer audio when joining"));
	joinBody->addWidget(_generalMicrophone);
	joinBody->addWidget(_generalCamera);
	joinBody->addWidget(_generalSpeaker);
	layout->addWidget(joinCard);

	// Card 3: In-Meeting Display & Window Behavior
	QVBoxLayout *meetingBody = nullptr;
	auto *meetingCard = makeSettingsCard(
		QCoreApplication::translate("MeetingUI", "Meeting Display & Window"), content, &meetingBody);
	bindCardTitle(meetingCard, QT_TRANSLATE_NOOP("MeetingUI", "Meeting Display & Window"));
	auto *nameDisplayLabel = makeSectionTitle(
		QCoreApplication::translate("MeetingUI", "Participant names in meetings"), meetingCard);
	bindTranslatedText(nameDisplayLabel, QT_TRANSLATE_NOOP("MeetingUI", "Participant names in meetings"));
	const auto nameDisplayHintText = QCoreApplication::translate("MeetingUI",
		"Auto shows names when the participant window's width × height is greater than 250000; otherwise, names appear on hover.");
	auto *nameDisplayHintIcon = makeHintIcon(nameDisplayLabel->text(), nameDisplayHintText, meetingCard);
	nameDisplayHintIcon->setObjectName(QStringLiteral("settingsParticipantNameDisplayHintIcon"));
	meetingBody->addLayout(makeTitleWithHintRow(nameDisplayLabel, nameDisplayHintIcon));
	_participantNameDisplayCombo = createAccessibleComboBox(meetingCard);
	_participantNameDisplayCombo->setObjectName(QStringLiteral("settingsParticipantNameDisplay"));
	_participantNameDisplayCombo->setAccessibleName(nameDisplayLabel->text());
	_participantNameDisplayCombo->addItem(QCoreApplication::translate("MeetingUI", "Auto (default)"),
		static_cast<int>(OpenMeeting::ParticipantNameDisplayMode::Auto));
	_participantNameDisplayCombo->addItem(QCoreApplication::translate("MeetingUI", "Always show"),
		static_cast<int>(OpenMeeting::ParticipantNameDisplayMode::Always));
	_participantNameDisplayCombo->addItem(QCoreApplication::translate("MeetingUI", "Show on hover"),
		static_cast<int>(OpenMeeting::ParticipantNameDisplayMode::OnHover));
	nameDisplayLabel->setBuddy(_participantNameDisplayCombo);
	_participantNameDisplayCombo->setAccessibleDescription(nameDisplayHintText);
	meetingBody->addWidget(_participantNameDisplayCombo);

	auto *behaviorDivider = new QFrame(meetingCard);
	behaviorDivider->setObjectName(QStringLiteral("settingsRowDivider"));
	behaviorDivider->setFixedHeight(1);
	meetingBody->addWidget(behaviorDivider);

	_showActiveSpeaker = new QCheckBox(QCoreApplication::translate("MeetingUI", "Show the active speaker"), meetingCard);
	_showActiveSpeaker->setObjectName(QStringLiteral("settingsShowActiveSpeaker"));
	bindTranslatedText(_showActiveSpeaker, QT_TRANSLATE_NOOP("MeetingUI", "Show the active speaker"));
	_showLiveCaptions = new QCheckBox(QCoreApplication::translate("MeetingUI", "Show live captions"), meetingCard);
	_showLiveCaptions->setObjectName(QStringLiteral("settingsShowLiveCaptions"));
	bindTranslatedText(_showLiveCaptions, QT_TRANSLATE_NOOP("MeetingUI", "Show live captions"));
	_stayWhenLocked = new QCheckBox(QCoreApplication::translate("MeetingUI", "Stay in the meeting when the screen is locked"), meetingCard);
	_stayWhenLocked->setObjectName(QStringLiteral("settingsStayWhenLocked"));
	bindTranslatedText(_stayWhenLocked, QT_TRANSLATE_NOOP("MeetingUI", "Stay in the meeting when the screen is locked"));
	_quitOnClose = new QCheckBox(QCoreApplication::translate("MeetingUI", "Quit when the main window is closed"), meetingCard);
	_quitOnClose->setObjectName(QStringLiteral("settingsQuitOnClose"));
	bindTranslatedText(_quitOnClose, QT_TRANSLATE_NOOP("MeetingUI", "Quit when the main window is closed"));
	_continuousStatsSampling = new QCheckBox(
		QCoreApplication::translate("MeetingUI", "Continuously collect WebRTC stats every second"),
		meetingCard);
	_continuousStatsSampling->setObjectName(QStringLiteral("settingsContinuousStatsSampling"));
	bindTranslatedText(_continuousStatsSampling, QT_TRANSLATE_NOOP("MeetingUI", "Continuously collect WebRTC stats every second"));
	const auto continuousStatsHintText = QCoreApplication::translate("MeetingUI",
		"Disabled by default to reduce periodic stats polling and track parsing overhead. Enable to populate real-time network and media stats in the telemetry panel.");
	auto *continuousStatsHintIcon = makeHintIcon(
		_continuousStatsSampling->text(), continuousStatsHintText, meetingCard);
	continuousStatsHintIcon->setObjectName(QStringLiteral("settingsContinuousStatsSamplingHintIcon"));
	_continuousStatsSampling->setAccessibleDescription(continuousStatsHintText);
	meetingBody->addWidget(_showActiveSpeaker);
	meetingBody->addWidget(_showLiveCaptions);
	meetingBody->addWidget(_stayWhenLocked);
	meetingBody->addWidget(_quitOnClose);
	meetingBody->addLayout(makeTitleWithHintRow(_continuousStatsSampling, continuousStatsHintIcon));
	layout->addWidget(meetingCard);

	// Card 4 (bottom of General): Application Workspace Mode (Meeting Mode vs Channel Mode / Oopz)
	QVBoxLayout *workspaceModeBody = nullptr;
	auto *workspaceModeCard = makeSettingsCard(
		QCoreApplication::translate("MeetingUI", "Application Workspace Mode"),
		content,
		&workspaceModeBody);
	bindCardTitle(workspaceModeCard, QT_TRANSLATE_NOOP("MeetingUI", "Application Workspace Mode"));

	_workspaceModeDescLabel = new QLabel(
		QCoreApplication::translate(
			"MeetingUI",
			"Choose between traditional scheduled/instant meetings and persistent community servers with drop-in voice channels."),
		workspaceModeCard);
	_workspaceModeDescLabel->setObjectName(QStringLiteral("settingsWorkspaceModeDescLabel"));
	_workspaceModeDescLabel->setWordWrap(true);
	Style::setTypographyRole(*_workspaceModeDescLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_workspaceModeDescLabel, Style::SemanticState::Muted);
	workspaceModeBody->addWidget(_workspaceModeDescLabel);

	auto *modeRow = new QHBoxLayout();
	modeRow->setContentsMargins(0, 0, 0, 0);
	modeRow->setSpacing(10);

	const QString meetingModeTitle = QCoreApplication::translate("MeetingUI", "Meeting Mode");
	const QString meetingModeDesc = QCoreApplication::translate(
		"MeetingUI",
		"Traditional meeting mode: join by meeting ID, scheduled calendar, and full-screen meeting room.");
	_workspaceMeetingModeBtn = new QPushButton(meetingModeTitle, workspaceModeCard);
	_workspaceMeetingModeBtn->setObjectName(QStringLiteral("settingsWorkspaceModeMeetingBtn"));
	_workspaceMeetingModeBtn->setCheckable(true);
	_workspaceMeetingModeBtn->setAutoDefault(false);
	_workspaceMeetingModeBtn->setCursor(Qt::PointingHandCursor);
	_workspaceMeetingModeBtn->setFixedHeight(40);
	_workspaceMeetingModeBtn->setIconSize(QSize(16, 16));
	_workspaceMeetingModeBtn->setAccessibleName(meetingModeTitle);
	_workspaceMeetingModeBtn->setAccessibleDescription(meetingModeDesc);
	_workspaceMeetingModeBtn->setToolTip(meetingModeDesc);
	Style::setControlRole(*_workspaceMeetingModeBtn, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_workspaceMeetingModeBtn, Style::SizeVariant::Normal);
	connect(_workspaceMeetingModeBtn, &QPushButton::toggled, this, [this](bool checked) {
		if (_updatingUi || _retranslating) return;
		if (checked) {
			_session.setConfiguredWorkspaceMode(OpenMeeting::WorkspaceMode::Meeting);
		}
		syncWorkspaceModeControls();
	});
	modeRow->addWidget(_workspaceMeetingModeBtn, 1);

	const QString channelModeTitle = QCoreApplication::translate("MeetingUI", "Channel Mode");
	const QString channelModeDesc = QCoreApplication::translate(
		"MeetingUI",
		"Community channel mode: persistent servers, drop-in voice channels, text chat, and screen sharing.");
	_workspaceChannelModeBtn = new QPushButton(channelModeTitle, workspaceModeCard);
	_workspaceChannelModeBtn->setObjectName(QStringLiteral("settingsWorkspaceModeChannelBtn"));
	_workspaceChannelModeBtn->setCheckable(true);
	_workspaceChannelModeBtn->setAutoDefault(false);
	_workspaceChannelModeBtn->setCursor(Qt::PointingHandCursor);
	_workspaceChannelModeBtn->setFixedHeight(40);
	_workspaceChannelModeBtn->setIconSize(QSize(16, 16));
	_workspaceChannelModeBtn->setAccessibleName(channelModeTitle);
	_workspaceChannelModeBtn->setAccessibleDescription(channelModeDesc);
	_workspaceChannelModeBtn->setToolTip(channelModeDesc);
	Style::setControlRole(*_workspaceChannelModeBtn, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_workspaceChannelModeBtn, Style::SizeVariant::Normal);
	connect(_workspaceChannelModeBtn, &QPushButton::toggled, this, [this](bool checked) {
		if (_updatingUi || _retranslating) return;
		if (checked) {
			_session.setConfiguredWorkspaceMode(OpenMeeting::WorkspaceMode::Channel);
		}
		syncWorkspaceModeControls();
	});
	modeRow->addWidget(_workspaceChannelModeBtn, 1);
	workspaceModeBody->addLayout(modeRow);

	_workspaceModeRestartBanner = new QFrame(workspaceModeCard);
	_workspaceModeRestartBanner->setObjectName(QStringLiteral("settingsWorkspaceModeRestartBanner"));
	Style::setSurfaceRole(*_workspaceModeRestartBanner, Style::SurfaceRole::Banner);
	Style::setSemanticState(*_workspaceModeRestartBanner, Style::SemanticState::Accent);
	auto *restartBannerLayout = new QHBoxLayout(_workspaceModeRestartBanner);
	restartBannerLayout->setContentsMargins(12, 8, 12, 8);
	restartBannerLayout->setSpacing(10);

	_workspaceModeRestartLabel = new QLabel(_workspaceModeRestartBanner);
	_workspaceModeRestartLabel->setObjectName(QStringLiteral("settingsWorkspaceModeRestartLabel"));
	_workspaceModeRestartLabel->setWordWrap(true);
	_workspaceModeRestartLabel->setTextFormat(Qt::PlainText);
	Style::setTypographyRole(*_workspaceModeRestartLabel, Style::TypographyRole::Caption);
	restartBannerLayout->addWidget(_workspaceModeRestartLabel, 1);

	_workspaceModeRestartBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Restart Now"),
		_workspaceModeRestartBanner);
	_workspaceModeRestartBtn->setObjectName(QStringLiteral("settingsWorkspaceModeRestartNowBtn"));
	_workspaceModeRestartBtn->setAccessibleName(_workspaceModeRestartBtn->text());
	_workspaceModeRestartBtn->setAccessibleDescription(
		QCoreApplication::translate("MeetingUI", "Restart Cohavora now to apply the selected workspace mode."));
	_workspaceModeRestartBtn->setAutoDefault(false);
	_workspaceModeRestartBtn->setCursor(Qt::PointingHandCursor);
	Style::setControlRole(*_workspaceModeRestartBtn, Style::ControlRole::Primary);
	Style::setSizeVariant(*_workspaceModeRestartBtn, Style::SizeVariant::Compact);
	connect(_workspaceModeRestartBtn, &QPushButton::clicked, this, [this] {
		emit restartApplicationRequested();
	});
	restartBannerLayout->addWidget(_workspaceModeRestartBtn, 0, Qt::AlignVCenter);
	_workspaceModeRestartBanner->hide();
	workspaceModeBody->addWidget(_workspaceModeRestartBanner);

	connect(&_session, &OpenMeeting::SessionManager::workspaceModeConfigurationChanged,
		this, [this] { syncWorkspaceModeControls(); });
	syncWorkspaceModeControls();
	layout->addWidget(workspaceModeCard);

	layout->addStretch();
	return scroll;
}

void SettingsDialog::syncThemeControls() {
	const auto selected = AppTheme::selectedTheme();
	const auto currentVisualMode = AppTheme::visualMode();
	if (_visualEffectCombo) {
		const QSignalBlocker blocker(_visualEffectCombo);
		const int comboIdx = _visualEffectCombo->findData(AppTheme::visualModeId(currentVisualMode));
		_visualEffectCombo->setCurrentIndex(comboIdx >= 0 ? comboIdx : 0);
	}
	if (_inMeetingVisualEffects) {
		const QSignalBlocker blocker(_inMeetingVisualEffects);
		_inMeetingVisualEffects->setChecked(AppTheme::inMeetingVisualEffectsEnabled());
	}
	if (_themeGalleryModel) {
		_themeGalleryModel->refreshActiveMode();
	}
	if (_themeGalleryView && _themeGalleryModel) {
		const int targetRow = _themeGalleryModel->rowForMode(currentVisualMode);
		const QModelIndex targetIdx = _themeGalleryModel->index(targetRow, 0);
		if (auto *sel = _themeGalleryView->selectionModel()) {
			const QSignalBlocker blocker(sel);
			if (targetIdx.isValid()) {
				sel->setCurrentIndex(targetIdx, QItemSelectionModel::ClearAndSelect);
			} else {
				sel->clearSelection();
			}
		}
	}
	if (_crashFallbackBanner) {
		_crashFallbackBanner->setVisible(AppTheme::customThemeCrashFallbackTriggered());
	}
	if (_clearCustomThemeBtn) {
		_clearCustomThemeBtn->setEnabled(AppTheme::hasSavedCustomTheme());
	}
	if (_panelOpacitySlider) {
		const QSignalBlocker blocker(_panelOpacitySlider);
		const int percent = panelOpacityPercentFromDelta(Style::previewGlassOpacityDelta());
		_panelOpacitySlider->setValue(percent);
		if (_panelOpacityValueLabel) {
			_panelOpacityValueLabel->setText(formatPanelOpacityPercent(percent));
		}
	}
	const std::array<AppTheme::Theme, 4> themes = {
		AppTheme::Theme::System, AppTheme::Theme::Light, AppTheme::Theme::Dark, AppTheme::Theme::Teal
	};
	for (size_t i = 0; i < _themeSwatchButtons.size(); ++i) {
		if (auto *btn = _themeSwatchButtons[i]) {
			const bool checked = (selected == themes[i]);
			if (btn->isChecked() != checked) {
				const QSignalBlocker b(btn);
				btn->setChecked(checked);
			}
		}
	}
}

void SettingsDialog::setCustomThemeFeedback(const QString &message, Style::SemanticState state) {
	if (!_customThemeStatusLabel) {
		return;
	}
	Style::setSemanticState(*_customThemeStatusLabel, state);
	_customThemeStatusLabel->setText(message);
	_customThemeStatusLabel->setVisible(!message.trimmed().isEmpty());
}

void SettingsDialog::handleDroppedThemeFile(const QString &filePath) {
	const QString trimmed = filePath.trimmed();
	if (trimmed.isEmpty()) {
		return;
	}
	const QString suffix = QFileInfo(trimmed).suffix().toLower();
	if (suffix == QStringLiteral("png") ||
		suffix == QStringLiteral("jpg") ||
		suffix == QStringLiteral("jpeg") ||
		suffix == QStringLiteral("webp")) {
		if (_wallpaperPathEdit) {
			_wallpaperPathEdit->setText(trimmed);
		}
		if (_wallpaperPanel && !_wallpaperPanel->isVisible()) {
			_wallpaperPanel->setVisible(true);
			if (_wallpaperToggleBtn) {
				const QSignalBlocker blocker(_wallpaperToggleBtn);
				_wallpaperToggleBtn->setChecked(true);
			}
		}
		importWallpaperFromPath(trimmed);
		return;
	}

	const uint64_t reqId = AppTheme::beginCustomThemeRequest();
	_activeThemeImportJobId = reqId;
	if (_importThemeBtn) _importThemeBtn->setEnabled(false);
	setCustomThemeFeedback(
		QCoreApplication::translate("MeetingUI", "Importing theme package..."),
		Style::SemanticState::Muted);
	const QPointer<SettingsDialog> selfGuard(this);
	QCoreApplication *app = QCoreApplication::instance();
	if (!app) {
		if (_importThemeBtn) _importThemeBtn->setEnabled(true);
		return;
	}
	QThreadPool::globalInstance()->start([app, selfGuard, reqId, trimmed] {
		auto prepared = std::make_shared<AppTheme::PreparedThemeFile>(
			AppTheme::prepareThemeFromFile(trimmed));
		QMetaObject::invokeMethod(app, [selfGuard, reqId, prepared] {
			if (!selfGuard || selfGuard->_closed) {
				return;
			}
			if (reqId == selfGuard->_activeThemeImportJobId) {
				if (selfGuard->_importThemeBtn) selfGuard->_importThemeBtn->setEnabled(true);
				if (selfGuard->_applyWallpaperBtn) selfGuard->_applyWallpaperBtn->setEnabled(true);
				if (selfGuard->_wallpaperBrowseBtn) selfGuard->_wallpaperBrowseBtn->setEnabled(true);
			}
			if (reqId != AppTheme::currentCustomThemeRequestId()) {
				return;
			}
			const auto res = AppTheme::commitPreparedThemeFile(std::move(*prepared), reqId);
			if (res.errorCode == "STALE_REQUEST") {
				return;
			}
			if (res.ok) {
				if (selfGuard->_themeGalleryModel) {
					selfGuard->_themeGalleryModel->rebuild();
				}
				selfGuard->syncThemeControls();
				selfGuard->refreshDialogThemeVisuals();
				selfGuard->setCustomThemeFeedback(
					QCoreApplication::translate("MeetingUI", "Custom theme package applied."),
					Style::SemanticState::Success);
			} else {
				selfGuard->setCustomThemeFeedback(
					res.safeMessage.empty()
						? QCoreApplication::translate("MeetingUI", "Failed to import theme package.")
						: QString::fromStdString(res.safeMessage),
					Style::SemanticState::Danger);
			}
		}, Qt::QueuedConnection);
	});
}

void SettingsDialog::importWallpaperFromPath(const QString &imagePath) {
	const int blurPx = _wallpaperBlurSlider ? _wallpaperBlurSlider->value() : 0;
	const int brightness = _wallpaperBrightnessSlider ? _wallpaperBrightnessSlider->value() : 100;
	const auto overlay = _wallpaperOverlayCombo
		? static_cast<Cohavora::Effects::LayerType>(_wallpaperOverlayCombo->currentData().toInt())
		: Cohavora::Effects::LayerType::Tide;
	const bool enableRepel = !_wallpaperRepelCheck || _wallpaperRepelCheck->isChecked();
	const uint64_t reqId = AppTheme::beginCustomThemeRequest();
	_activeThemeImportJobId = reqId;
	if (_applyWallpaperBtn) _applyWallpaperBtn->setEnabled(false);
	if (_wallpaperBrowseBtn) _wallpaperBrowseBtn->setEnabled(false);
	setCustomThemeFeedback(
		QCoreApplication::translate("MeetingUI", "Preparing wallpaper..."),
		Style::SemanticState::Muted);
	const QPointer<SettingsDialog> selfGuard(this);
	QCoreApplication *app = QCoreApplication::instance();
	if (!app) {
		if (_applyWallpaperBtn) _applyWallpaperBtn->setEnabled(true);
		if (_wallpaperBrowseBtn) _wallpaperBrowseBtn->setEnabled(true);
		return;
	}
	QThreadPool::globalInstance()->start(
		[app, selfGuard, reqId, imagePath, blurPx, brightness, overlay, enableRepel] {
			auto prepared = std::make_shared<AppTheme::PreparedLocalWallpaper>(
				AppTheme::prepareLocalWallpaper(
					imagePath, blurPx, brightness, overlay, enableRepel));
			QMetaObject::invokeMethod(app, [selfGuard, reqId, prepared] {
				if (!selfGuard || selfGuard->_closed) {
					return;
				}
				if (reqId == selfGuard->_activeThemeImportJobId) {
					if (selfGuard->_importThemeBtn) selfGuard->_importThemeBtn->setEnabled(true);
					if (selfGuard->_applyWallpaperBtn) selfGuard->_applyWallpaperBtn->setEnabled(true);
					if (selfGuard->_wallpaperBrowseBtn) selfGuard->_wallpaperBrowseBtn->setEnabled(true);
				}
				if (reqId != AppTheme::currentCustomThemeRequestId()) {
					return;
				}
				const auto res = AppTheme::commitPreparedLocalWallpaper(std::move(*prepared), reqId);
				if (res.errorCode == "STALE_REQUEST") {
					return;
				}
				if (res.ok) {
					if (selfGuard->_themeGalleryModel) {
						selfGuard->_themeGalleryModel->rebuild();
					}
					selfGuard->syncThemeControls();
					selfGuard->refreshDialogThemeVisuals();
					selfGuard->setCustomThemeFeedback(
						QCoreApplication::translate("MeetingUI", "Wallpaper applied."),
						Style::SemanticState::Success);
				} else {
					selfGuard->setCustomThemeFeedback(
						res.safeMessage.empty()
							? QCoreApplication::translate("MeetingUI", "Failed to load wallpaper image.")
							: QString::fromStdString(res.safeMessage),
						Style::SemanticState::Danger);
				}
			}, Qt::QueuedConnection);
		});
}

QWidget *SettingsDialog::buildVideoPage() {
	auto *scroll = makeScrollablePage(_pages);
	auto *content = scroll->widget();
	auto *layout = static_cast<QVBoxLayout *>(content->layout());

	// Card 1: Camera Preview & Capture Device
	QVBoxLayout *cameraBody = nullptr;
	auto *cameraCard = makeSettingsCard(
		QCoreApplication::translate("MeetingUI", "Camera & Preview"), content, &cameraBody);
	bindCardTitle(cameraCard, QT_TRANSLATE_NOOP("MeetingUI", "Camera & Preview"));

	cohavora::plugin::PluginHost::Instance().RegisterBuiltinPlugins();
	_effectsController = std::make_shared<cohavora::plugin::VideoEffectController>();

	_previewHost = new QFrame(cameraCard);
	_previewHost->setObjectName(QStringLiteral("previewHost"));
	_previewHost->setMinimumHeight(220);
	_previewHost->setMaximumHeight(280);
	_previewHost->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	auto *previewLayout = new QVBoxLayout(_previewHost);
	previewLayout->setContentsMargins(0, 0, 0, 0);
	_cameraPreview = new CameraPreviewWidget(_previewHost);
	_cameraPreview->setVideoEffectController(_effectsController);
	connect(_cameraPreview, &CameraPreviewWidget::firstFrameRendered, this, [this](const QString &id) {
		_session.recordDeviceObservation(cohavora::media::PrejoinDevice::Camera, id);
	});
	connect(_cameraPreview, &CameraPreviewWidget::previewStateChanged, this, [this](const QString &, bool error) {
		if (error) {
			_session.recordDeviceObservation(cohavora::media::PrejoinDevice::Camera,
				preferences().cameraDeviceId, cohavora::media::DeviceCheckStatus::Failed);
		}
	});
	previewLayout->addWidget(_cameraPreview, 1);
	_previewMessage = new QLabel(QCoreApplication::translate("MeetingUI", "Camera Preview"), _previewHost);
	_previewMessage->setObjectName(QStringLiteral("previewMessage"));
	_previewMessage->setAlignment(Qt::AlignCenter);
	_previewMessage->setWordWrap(true);
	_previewMessage->hide();
	previewLayout->addWidget(_previewMessage, 1);
	cameraBody->addWidget(_previewHost);

	auto *cameraSectionLabel = makeSectionTitle(QCoreApplication::translate("MeetingUI", "Camera"), cameraCard);
	bindTranslatedText(cameraSectionLabel, QT_TRANSLATE_NOOP("MeetingUI", "Camera"));
	cameraBody->addWidget(cameraSectionLabel);
	auto *cameraRow = new QHBoxLayout();
	cameraRow->setContentsMargins(0, 0, 0, 0);
	cameraRow->setSpacing(8);
	_cameraCombo = createAccessibleComboBox(cameraCard);
	_cameraCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Camera"));
	_cameraCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	_cameraCombo->setMinimumContentsLength(28);
	_cameraCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	cameraRow->addWidget(_cameraCombo, 1);

	_openEffectsDialogBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Beauty"),
		cameraCard);
	_openEffectsDialogBtn->setObjectName(QStringLiteral("secondaryButton"));
	_openEffectsDialogBtn->setCursor(Qt::PointingHandCursor);
	_openEffectsDialogBtn->setMinimumHeight(34);
	Style::setControlRole(*_openEffectsDialogBtn, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_openEffectsDialogBtn, Style::SizeVariant::Compact);
	bindTranslatedText(_openEffectsDialogBtn, QT_TRANSLATE_NOOP("MeetingUI", "Beauty"));
	connect(_openEffectsDialogBtn, &QPushButton::clicked, this, &SettingsDialog::openVideoEffectsDialog);
	cameraRow->addWidget(_openEffectsDialogBtn, 0, Qt::AlignVCenter);
	cameraBody->addLayout(cameraRow);

	_effectsSummaryLabel = new QLabel(cameraCard);
	_effectsSummaryLabel->setObjectName(QStringLiteral("hintLabel"));
	_effectsSummaryLabel->setWordWrap(true);
	Style::setTypographyRole(*_effectsSummaryLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_effectsSummaryLabel, Style::SemanticState::Muted);
	_effectsSummaryLabel->hide();
	cameraBody->addWidget(_effectsSummaryLabel);

	_videoCamera = new QCheckBox(QCoreApplication::translate("MeetingUI", "Enable camera on joining"), cameraCard);
	bindTranslatedText(_videoCamera, QT_TRANSLATE_NOOP("MeetingUI", "Enable camera on joining"));
	cameraBody->addWidget(_videoCamera);

	_showChannelCameraBtn = new QCheckBox(
		QCoreApplication::translate("MeetingUI", "Show camera button in voice channel console"),
		cameraCard);
	_showChannelCameraBtn->setObjectName(QStringLiteral("settingsShowChannelCameraBtnCheck"));
	bindTranslatedText(
		_showChannelCameraBtn,
		QT_TRANSLATE_NOOP("MeetingUI", "Show camera button in voice channel console"));
	_showChannelCameraBtn->setVisible(_session.activeWorkspaceMode() == OpenMeeting::WorkspaceMode::Channel);
	cameraBody->addWidget(_showChannelCameraBtn);

	_highDefinition = new QCheckBox(QCoreApplication::translate("MeetingUI", "HD Camera Quality"), cameraCard);
	bindTranslatedText(_highDefinition, QT_TRANSLATE_NOOP("MeetingUI", "HD Camera Quality"));
	const auto resolutionHintText = QCoreApplication::translate(
		"MeetingUI", "Selects the device mode closest to 1920 × 1080 by default. Devices below 1080p use their highest available resolution.");
	auto *resolutionHintIcon = makeHintIcon(_highDefinition->text(), resolutionHintText, cameraCard);
	resolutionHintIcon->setObjectName(QStringLiteral("settingsResolutionHintIcon"));
	cameraBody->addLayout(makeTitleWithHintRow(_highDefinition, resolutionHintIcon));
	_resolutionCombo = createAccessibleComboBox(cameraCard);
	_resolutionCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Camera resolution"));
	_resolutionCombo->setMinimumWidth(280);
	_resolutionCombo->setAccessibleDescription(resolutionHintText);
	cameraBody->addWidget(_resolutionCombo);
	layout->addWidget(cameraCard);

	// Card 2: Publish Encoding & Screen Sharing
	QVBoxLayout *codecBody = nullptr;
	auto *codecCard = makeSettingsCard(
		QCoreApplication::translate("MeetingUI", "Publishing codec"), content, &codecBody);
	bindCardTitle(codecCard, QT_TRANSLATE_NOOP("MeetingUI", "Publishing codec"));
	const auto encoderLabel = QCoreApplication::translate("MeetingUI", "Video encoder");
	auto *encoderTitle = new QLabel(encoderLabel, codecCard);
	bindTranslatedText(encoderTitle, QT_TRANSLATE_NOOP("MeetingUI", "Video encoder"));
	const auto encoderHintText = QCoreApplication::translate("MeetingUI",
		"Applies to camera and screen sharing when a new encoder is created. Auto prefers available hardware. Software fallback for the same codec depends on the selected encoder and codec; unsupported combinations may fail to start.");
	_videoEncoderHintIcon = makeHintIcon(encoderLabel, encoderHintText, codecCard);
	_videoEncoderHintIcon->setObjectName(QStringLiteral("videoEncoderPreferenceHint"));
	codecBody->addLayout(makeTitleWithHintRow(encoderTitle, _videoEncoderHintIcon));
	_videoEncoderCombo = createAccessibleComboBox(codecCard);
	_videoEncoderCombo->setObjectName(QStringLiteral("videoEncoderPreference"));
	_videoEncoderCombo->setAccessibleName(encoderLabel);
	encoderTitle->setBuddy(_videoEncoderCombo);
	_videoEncoderCombo->addItem(QCoreApplication::translate("MeetingUI", "Auto (prefer hardware)"), QStringLiteral("auto"));
	_videoEncoderCombo->addItem(QCoreApplication::translate("MeetingUI", "Software"), QStringLiteral("software"));
	_videoEncoderCombo->setToolTip(encoderHintText);
	_videoEncoderCombo->setAccessibleDescription(encoderHintText);
	codecBody->addWidget(_videoEncoderCombo);
	auto *cameraCodecLabel = new QLabel(
		QCoreApplication::translate("MeetingUI", "Camera"), codecCard);
	bindTranslatedText(cameraCodecLabel, QT_TRANSLATE_NOOP("MeetingUI", "Camera"));
	codecBody->addWidget(cameraCodecLabel);
	_cameraCodecCombo = createAccessibleComboBox(codecCard);
	_cameraCodecCombo->setObjectName(QStringLiteral("cameraVideoCodec"));
	_cameraCodecCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Camera codec"));
	populateVideoCodecChoices(_cameraCodecCombo, false);
	codecBody->addWidget(_cameraCodecCombo);
	auto *screenShareCodecLabel = new QLabel(
		QCoreApplication::translate("MeetingUI", "Screen share"), codecCard);
	bindTranslatedText(screenShareCodecLabel, QT_TRANSLATE_NOOP("MeetingUI", "Screen share"));
	codecBody->addWidget(screenShareCodecLabel);
	_screenShareCodecCombo = createAccessibleComboBox(codecCard);
	_screenShareCodecCombo->setObjectName(QStringLiteral("screenShareVideoCodec"));
	_screenShareCodecCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Screen share codec"));
	populateVideoCodecChoices(_screenShareCodecCombo, false, nullptr, true);
	codecBody->addWidget(_screenShareCodecCombo);
	auto *screenShareResLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Screen share resolution"), codecCard);
	bindTranslatedText(screenShareResLabel, QT_TRANSLATE_NOOP("MeetingUI", "Screen share resolution"));
	codecBody->addWidget(screenShareResLabel);
	_screenShareResolutionCombo = createAccessibleComboBox(codecCard);
	_screenShareResolutionCombo->setObjectName(QStringLiteral("screenShareResolution"));
	_screenShareResolutionCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Screen share resolution"));
	populateScreenShareResolutionChoices(*_screenShareResolutionCombo, screenShareDisplayPixelSize(screen()));
	codecBody->addWidget(_screenShareResolutionCombo);
	_screenShareResolutionHint = new QLabel(codecCard);
	_screenShareResolutionHint->setObjectName(QStringLiteral("screenShareResolutionHint"));
	_screenShareResolutionHint->setWordWrap(true);
	_screenShareResolutionHint->setVisible(false);
	codecBody->addWidget(_screenShareResolutionHint);
	auto *screenShareFpsLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Screen share frame rate"), codecCard);
	bindTranslatedText(screenShareFpsLabel, QT_TRANSLATE_NOOP("MeetingUI", "Screen share frame rate"));
	codecBody->addWidget(screenShareFpsLabel);
	_screenShareFpsCombo = createAccessibleComboBox(codecCard);
	_screenShareFpsCombo->setObjectName(QStringLiteral("screenShareFps"));
	for (int fps : {15, 20, 30}) _screenShareFpsCombo->addItem(QString::number(fps) + " FPS", fps);
	codecBody->addWidget(_screenShareFpsCombo);
	layout->addWidget(codecCard);

	// Card 3: Receive Quality & Mirroring
	QVBoxLayout *receiveBody = nullptr;
	auto *receiveCard = makeSettingsCard(
		QCoreApplication::translate("MeetingUI", "Receive quality & Mirror"), content, &receiveBody);
	bindCardTitle(receiveCard, QT_TRANSLATE_NOOP("MeetingUI", "Receive quality & Mirror"));
	const auto matchLabel = QCoreApplication::translate("MeetingUI", "Simulcast resolution matching");
	auto *matchTitle = new QLabel(matchLabel, receiveCard);
	matchTitle->setObjectName(QStringLiteral("receiveResolutionMatchLabel"));
	matchTitle->setAccessibleName(matchLabel);
	bindTranslatedText(matchTitle, QT_TRANSLATE_NOOP("MeetingUI", "Simulcast resolution matching"));
	const auto generalHelp = QCoreApplication::translate("MeetingUI",
		"Selects a receiving layer from the resolutions published by the other participant, using the actual display size and screen scaling.\n\n"
		"Applies to remote cameras and screen shares, including detached screen-share windows. Changes are saved and applied to the current meeting immediately; local publishing resolution is unchanged.\n\n"
		"All strategies follow the existing resolution limits. A single valid layer is used as-is. Without layer information, the display dimensions are requested and the server determines the received layer.\n\n"
		"Actual receiving quality also depends on published layers, network bandwidth and server scheduling.");
	const auto matchSummaryHelp = QCoreApplication::translate("MeetingUI",
		"Auto matches up for the main view and down for other views. Applies immediately to received camera and screen-share video. Actual quality depends on published layers and network conditions.");
	const auto combinedMatchHelp = matchSummaryHelp + QStringLiteral("\n\n") + generalHelp;
	auto *matchHintIcon = makeHintIcon(matchLabel, combinedMatchHelp, receiveCard);
	matchHintIcon->setObjectName(QStringLiteral("receiveResolutionMatchHintIcon"));
	matchTitle->setAccessibleDescription(combinedMatchHelp);
	receiveBody->addLayout(makeTitleWithHintRow(matchTitle, matchHintIcon));
	_receiveResolutionMatchCombo = createAccessibleComboBox(receiveCard);
	_receiveResolutionMatchCombo->setObjectName(QStringLiteral("receiveResolutionMatch"));
	_receiveResolutionMatchCombo->setAccessibleName(matchLabel);
	_receiveResolutionMatchCombo->addItem(QCoreApplication::translate("MeetingUI", "Auto (follow layout)"), QStringLiteral("auto"));
	_receiveResolutionMatchCombo->addItem(QCoreApplication::translate("MeetingUI", "Match up (prefer clarity)"), QStringLiteral("up"));
	_receiveResolutionMatchCombo->addItem(QCoreApplication::translate("MeetingUI", "Match down (save bandwidth)"), QStringLiteral("down"));
	_receiveResolutionMatchCombo->addItem(QCoreApplication::translate("MeetingUI", "Nearest resolution"), QStringLiteral("nearest"));
	matchTitle->setBuddy(_receiveResolutionMatchCombo);
	_receiveResolutionMatchCombo->setToolTipDuration(30000);
	for (int index = 0; index != _receiveResolutionMatchCombo->count(); ++index) {
		const auto mode = livekit::ParseVideoResolutionMatch(
			_receiveResolutionMatchCombo->itemData(index).toString().toStdString());
		const auto description = receiveResolutionMatchHelp(mode);
		_receiveResolutionMatchCombo->setItemData(index,
			resolutionMatchToolTip(_receiveResolutionMatchCombo->itemText(index), description), Qt::ToolTipRole);
		_receiveResolutionMatchCombo->setItemData(index, description, Qt::AccessibleDescriptionRole);
	}
	syncResolutionMatchHelp(_receiveResolutionMatchCombo);
	connect(_receiveResolutionMatchCombo,
		static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this,
		[this](int) { syncResolutionMatchHelp(_receiveResolutionMatchCombo); });
	receiveBody->addWidget(_receiveResolutionMatchCombo);

	auto *mirrorDivider = new QFrame(receiveCard);
	mirrorDivider->setObjectName(QStringLiteral("settingsRowDivider"));
	mirrorDivider->setFixedHeight(1);
	receiveBody->addWidget(mirrorDivider);

	_mirrorEnabled = new QCheckBox(QCoreApplication::translate("MeetingUI", "Mirror Video"), receiveCard);
	bindTranslatedText(_mirrorEnabled, QT_TRANSLATE_NOOP("MeetingUI", "Mirror Video"));
	receiveBody->addWidget(_mirrorEnabled);
	_localMirror = new QRadioButton(QCoreApplication::translate("MeetingUI", "Mirror only my preview"), receiveCard);
	bindTranslatedText(_localMirror, QT_TRANSLATE_NOOP("MeetingUI", "Mirror only my preview"));
	_remoteMirror = new QRadioButton(QCoreApplication::translate("MeetingUI", "Mirror for all participants"), receiveCard);
	bindTranslatedText(_remoteMirror, QT_TRANSLATE_NOOP("MeetingUI", "Mirror for all participants"));
	auto *mirrorGroup = new QButtonGroup(receiveCard);
	mirrorGroup->setExclusive(true);
	mirrorGroup->addButton(_localMirror);
	mirrorGroup->addButton(_remoteMirror);
	auto *localRow = new QHBoxLayout();
	localRow->setContentsMargins(24, 0, 0, 0);
	localRow->addWidget(_localMirror);
	localRow->addStretch();
	receiveBody->addLayout(localRow);
	auto *remoteRow = new QHBoxLayout();
	remoteRow->setContentsMargins(24, 0, 0, 0);
	remoteRow->addWidget(_remoteMirror);
	remoteRow->addStretch();
	receiveBody->addLayout(remoteRow);
	layout->addWidget(receiveCard);

	// Card 4: Screen Sharing Display
	QVBoxLayout *shareBody = nullptr;
	auto *shareCard = makeSettingsCard(
		QCoreApplication::translate("MeetingUI", "Screen Sharing Display"),
		content, &shareBody);
	bindCardTitle(shareCard, QT_TRANSLATE_NOOP("MeetingUI", "Screen Sharing Display"));

	auto *shareModeLabel = makeSectionTitle(
		QCoreApplication::translate("MeetingUI", "Display Mode"), shareCard);
	bindTranslatedText(shareModeLabel, QT_TRANSLATE_NOOP("MeetingUI", "Display Mode"));
	const auto shareModeHintText = QCoreApplication::translate("MeetingUI",
		"Smart minimizes the meeting window only when sharing the screen it resides on; dual-monitor sharing keeps the main window visible.");
	auto *shareModeHint = makeHintIcon(shareModeLabel->text(), shareModeHintText, shareCard);
	shareModeHint->setObjectName(QStringLiteral("settingsScreenShareModeHintIcon"));
	shareBody->addLayout(makeTitleWithHintRow(shareModeLabel, shareModeHint));

	_screenSharePresentationMode = createAccessibleComboBox(shareCard);
	_screenSharePresentationMode->setObjectName(QStringLiteral("settingsScreenSharePresentationMode"));
	_screenSharePresentationMode->setAccessibleName(shareModeLabel->text());
	_screenSharePresentationMode->setAccessibleDescription(shareModeHintText);
	_screenSharePresentationMode->addItem(
		QCoreApplication::translate("MeetingUI", "Smart (Minimize on Shared Monitor)"),
		static_cast<int>(OpenMeeting::ScreenSharePresentationMode::SmartMultiMonitor));
	_screenSharePresentationMode->addItem(
		QCoreApplication::translate("MeetingUI", "Always Minimize & Float Controls"),
		static_cast<int>(OpenMeeting::ScreenSharePresentationMode::AlwaysFloating));
	_screenSharePresentationMode->addItem(
		QCoreApplication::translate("MeetingUI", "Keep Main Window"),
		static_cast<int>(OpenMeeting::ScreenSharePresentationMode::KeepMainWindow));
	shareModeLabel->setBuddy(_screenSharePresentationMode);
	shareBody->addWidget(_screenSharePresentationMode);

	_screenShareExcludeSelfWindows = new QCheckBox(
		QCoreApplication::translate("MeetingUI", "Exclude Cohavora windows from shared screen"),
		shareCard);
	_screenShareExcludeSelfWindows->setObjectName(QStringLiteral("settingsScreenShareExcludeSelfWindows"));
	bindTranslatedText(_screenShareExcludeSelfWindows, QT_TRANSLATE_NOOP("MeetingUI", "Exclude Cohavora windows from shared screen"));
	const auto excludeHintText = QCoreApplication::translate("MeetingUI",
		"Keeps Cohavora meeting windows, floating toolbars, member video strips, and side panels invisible to remote viewers while keeping screen annotations visible.");
	auto *excludeHint = makeHintIcon(_screenShareExcludeSelfWindows->text(), excludeHintText, shareCard);
	excludeHint->setObjectName(QStringLiteral("settingsScreenShareExcludeHintIcon"));
	_screenShareExcludeSelfWindows->setAccessibleDescription(excludeHintText);
	shareBody->addLayout(makeTitleWithHintRow(_screenShareExcludeSelfWindows, excludeHint));

	_screenShareShowRegionBorder = new QCheckBox(
		QCoreApplication::translate("MeetingUI", "Show colored border around shared screen or window"),
		shareCard);
	_screenShareShowRegionBorder->setObjectName(QStringLiteral("settingsScreenShareShowRegionBorder"));
	bindTranslatedText(_screenShareShowRegionBorder, QT_TRANSLATE_NOOP("MeetingUI", "Show colored border around shared screen or window"));
	const auto borderHintText = QCoreApplication::translate("MeetingUI",
		"Highlights the shared region with a green border while active and an orange border when paused.");
	auto *borderHint = makeHintIcon(_screenShareShowRegionBorder->text(), borderHintText, shareCard);
	borderHint->setObjectName(QStringLiteral("settingsScreenShareBorderHintIcon"));
	_screenShareShowRegionBorder->setAccessibleDescription(borderHintText);
	shareBody->addLayout(makeTitleWithHintRow(_screenShareShowRegionBorder, borderHint));

	_screenShareAutoCollapseToolbar = new QCheckBox(
		QCoreApplication::translate("MeetingUI", "Auto-collapse floating toolbar when idle"),
		shareCard);
	_screenShareAutoCollapseToolbar->setObjectName(QStringLiteral("settingsScreenShareAutoCollapseToolbar"));
	bindTranslatedText(_screenShareAutoCollapseToolbar, QT_TRANSLATE_NOOP("MeetingUI", "Auto-collapse floating toolbar when idle"));
	shareBody->addWidget(_screenShareAutoCollapseToolbar);

	_screenShareShowFloatingVideo = new QCheckBox(
		QCoreApplication::translate("MeetingUI", "Show floating video window while main window is minimized"),
		shareCard);
	_screenShareShowFloatingVideo->setObjectName(QStringLiteral("settingsScreenShareShowFloatingVideo"));
	bindTranslatedText(_screenShareShowFloatingVideo, QT_TRANSLATE_NOOP("MeetingUI", "Show floating video window while main window is minimized"));
	shareBody->addWidget(_screenShareShowFloatingVideo);

	auto *floatingVideoLabel = makeSectionTitle(
		QCoreApplication::translate("MeetingUI", "Floating Video View"), shareCard);
	bindTranslatedText(floatingVideoLabel, QT_TRANSLATE_NOOP("MeetingUI", "Floating Video View"));
	shareBody->addWidget(floatingVideoLabel);
	_screenShareFloatingVideoMode = createAccessibleComboBox(shareCard);
	_screenShareFloatingVideoMode->setObjectName(QStringLiteral("settingsScreenShareFloatingVideoMode"));
	_screenShareFloatingVideoMode->setAccessibleName(floatingVideoLabel->text());
	_screenShareFloatingVideoMode->addItem(
		QCoreApplication::translate("MeetingUI", "Thumbnail Strip"),
		static_cast<int>(OpenMeeting::ScreenShareFloatingVideoMode::ThumbnailStrip));
	_screenShareFloatingVideoMode->addItem(
		QCoreApplication::translate("MeetingUI", "Active Speaker Only"),
		static_cast<int>(OpenMeeting::ScreenShareFloatingVideoMode::ActiveSpeaker));
	_screenShareFloatingVideoMode->addItem(
		QCoreApplication::translate("MeetingUI", "Hidden"),
		static_cast<int>(OpenMeeting::ScreenShareFloatingVideoMode::Hidden));
	floatingVideoLabel->setBuddy(_screenShareFloatingVideoMode);
	shareBody->addWidget(_screenShareFloatingVideoMode);

	_screenShareCapabilityHint = new QLabel(shareCard);
	_screenShareCapabilityHint->setObjectName(QStringLiteral("hintLabel"));
	_screenShareCapabilityHint->setWordWrap(true);
	Style::setTypographyRole(*_screenShareCapabilityHint, Style::TypographyRole::Caption);
	Style::setSemanticState(*_screenShareCapabilityHint, Style::SemanticState::Muted);
	_screenShareCapabilityHint->setVisible(false);
	shareBody->addWidget(_screenShareCapabilityHint);

	layout->addWidget(shareCard);
	updateScreenSharePresentationControls();

	updateVideoEffectsSummaryUi();
	layout->addStretch();
	return scroll;
}

QWidget *SettingsDialog::buildAudioPage() {
	auto *scroll = makeScrollablePage(_pages);
	auto *content = scroll->widget();
	auto *layout = static_cast<QVBoxLayout *>(content->layout());

	// Card 1: Speaker & Microphone Devices
	QVBoxLayout *deviceBody = nullptr;
	auto *deviceCard = makeSettingsCard(
		QCoreApplication::translate("MeetingUI", "Input & Output Devices"), content, &deviceBody);
	bindCardTitle(deviceCard, QT_TRANSLATE_NOOP("MeetingUI", "Input & Output Devices"));

	auto *speakerSectionLabel = makeSectionTitle(QCoreApplication::translate("MeetingUI", "Speaker"), deviceCard);
	bindTranslatedText(speakerSectionLabel, QT_TRANSLATE_NOOP("MeetingUI", "Speaker"));
	deviceBody->addWidget(speakerSectionLabel);
	auto *speakerRow = new QHBoxLayout();
	speakerRow->setSpacing(8);
	_speakerCombo = createAccessibleComboBox(deviceCard);
	_speakerCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Speaker"));
	_speakerCombo->setObjectName(QStringLiteral("speakerDeviceCombo"));
	_speakerCombo->setMinimumContentsLength(24);
	_speakerTestButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Test Speaker"), deviceCard);
	_speakerTestButton->setObjectName(QStringLiteral("secondaryButton"));
	_speakerTestButton->setMinimumWidth(108);
	Style::setControlRole(*_speakerTestButton, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_speakerTestButton, Style::SizeVariant::Compact);
	speakerRow->addWidget(_speakerCombo, 1);
	speakerRow->addWidget(_speakerTestButton);
	deviceBody->addLayout(speakerRow);

	auto *devDivider = new QFrame(deviceCard);
	devDivider->setObjectName(QStringLiteral("settingsRowDivider"));
	devDivider->setFixedHeight(1);
	deviceBody->addWidget(devDivider);

	auto *micSectionLabel = makeSectionTitle(QCoreApplication::translate("MeetingUI", "Microphone"), deviceCard);
	bindTranslatedText(micSectionLabel, QT_TRANSLATE_NOOP("MeetingUI", "Microphone"));
	deviceBody->addWidget(micSectionLabel);
	auto *microphoneRow = new QHBoxLayout();
	microphoneRow->setSpacing(8);
	_microphoneCombo = createAccessibleComboBox(deviceCard);
	_microphoneCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Microphone"));
	_microphoneCombo->setObjectName(QStringLiteral("microphoneDeviceCombo"));
	_microphoneCombo->setMinimumContentsLength(24);
	_microphoneTestButton = new QPushButton(QCoreApplication::translate("MeetingUI", "Test Microphone"), deviceCard);
	_microphoneTestButton->setObjectName(QStringLiteral("secondaryButton"));
	_microphoneTestButton->setCheckable(true);
	_microphoneTestButton->setMinimumWidth(108);
	Style::setControlRole(*_microphoneTestButton, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_microphoneTestButton, Style::SizeVariant::Compact);
	microphoneRow->addWidget(_microphoneCombo, 1);
	microphoneRow->addWidget(_microphoneTestButton);
	deviceBody->addLayout(microphoneRow);
	_microphoneLevel = new QProgressBar(deviceCard);
	_microphoneLevel->setRange(0, 100);
	_microphoneLevel->setValue(0);
	_microphoneLevel->setTextVisible(false);
	_microphoneLevel->setAccessibleName(QCoreApplication::translate("MeetingUI", "Microphone Input Level"));
	deviceBody->addWidget(_microphoneLevel);
	_audioStatus = new QLabel(deviceCard);
	_audioStatus->setObjectName(QStringLiteral("hintLabel"));
	_audioStatus->setWordWrap(true);
	Style::setTypographyRole(*_audioStatus, Style::TypographyRole::Caption);
	Style::setSemanticState(*_audioStatus, Style::SemanticState::Muted);
	_audioStatus->hide();
	deviceBody->addWidget(_audioStatus);
	layout->addWidget(deviceCard);

	// Card 2: Join Audio Behavior
	QVBoxLayout *joinAudioBody = nullptr;
	auto *joinAudioCard = makeSettingsCard(
		QCoreApplication::translate("MeetingUI", "Audio Behavior"), content, &joinAudioBody);
	bindCardTitle(joinAudioCard, QT_TRANSLATE_NOOP("MeetingUI", "Audio Behavior"));
	_audioMicrophone = new QCheckBox(QCoreApplication::translate("MeetingUI", "Enable microphone on joining"), joinAudioCard);
	bindTranslatedText(_audioMicrophone, QT_TRANSLATE_NOOP("MeetingUI", "Enable microphone on joining"));
	_audioSpeaker = new QCheckBox(QCoreApplication::translate("MeetingUI", "Use computer audio when joining"), joinAudioCard);
	bindTranslatedText(_audioSpeaker, QT_TRANSLATE_NOOP("MeetingUI", "Use computer audio when joining"));
	_pushToTalk = new QCheckBox(QCoreApplication::translate("MeetingUI", "Hold Space to temporarily unmute"), joinAudioCard);
	bindTranslatedText(_pushToTalk, QT_TRANSLATE_NOOP("MeetingUI", "Hold Space to temporarily unmute"));
	joinAudioBody->addWidget(_audioMicrophone);
	joinAudioBody->addWidget(_audioSpeaker);
	joinAudioBody->addWidget(_pushToTalk);
	layout->addWidget(joinAudioCard);

	// Card 3: Noise Suppression & Audio Enhancement
	QVBoxLayout *enhanceBody = nullptr;
	QWidget *enhanceHeaderHint = nullptr;
#ifndef Q_OS_WIN
	auto *processingHintIcon = makeHintIcon(
		QCoreApplication::translate("MeetingUI", "Noise Reduction and Audio Enhancement"),
		QCoreApplication::translate("MeetingUI",
			"Audio processing changes take effect the next time you join a meeting."),
		content,
		15);
	processingHintIcon->setObjectName(QStringLiteral("settingsAudioProcessingHintIcon"));
	enhanceHeaderHint = processingHintIcon;
#endif
	auto *enhanceCard = makeSettingsCard(
		QCoreApplication::translate("MeetingUI", "Noise Reduction and Audio Enhancement"),
		content, &enhanceBody, enhanceHeaderHint);
	bindCardTitle(enhanceCard, QT_TRANSLATE_NOOP("MeetingUI", "Noise Reduction and Audio Enhancement"));
	_echoCancellation = new QCheckBox(QCoreApplication::translate("MeetingUI", "Echo cancellation (AEC)"), enhanceCard);
	_echoCancellation->setObjectName(QStringLiteral("echoCancellationCheckBox"));
	bindTranslatedText(_echoCancellation, QT_TRANSLATE_NOOP("MeetingUI", "Echo cancellation (AEC)"));
	_noiseSuppression = new QCheckBox(QCoreApplication::translate("MeetingUI", "Noise suppression (ANS)"), enhanceCard);
	_noiseSuppression->setObjectName(QStringLiteral("noiseSuppressionCheckBox"));
	bindTranslatedText(_noiseSuppression, QT_TRANSLATE_NOOP("MeetingUI", "Noise suppression (ANS)"));

	auto *nsModeRow = new QHBoxLayout();
	nsModeRow->setContentsMargins(22, 0, 0, 0);
	nsModeRow->setSpacing(10);
	auto *nsModeLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Noise Suppression Mode"), enhanceCard);
	nsModeLabel->setObjectName(QStringLiteral("settingsSecondaryLabel"));
	bindTranslatedText(nsModeLabel, QT_TRANSLATE_NOOP("MeetingUI", "Noise Suppression Mode"));
	_noiseSuppressionModeCombo = createAccessibleComboBox(enhanceCard);
	_noiseSuppressionModeCombo->setObjectName(QStringLiteral("noiseSuppressionModeCombo"));
	_noiseSuppressionModeCombo->setAccessibleName(nsModeLabel->text());
	_noiseSuppressionModeCombo->addItem(
		QCoreApplication::translate("MeetingUI", "Standard (WebRTC APM High)"),
		static_cast<int>(livekit::NoiseSuppressionMode::Standard));
	_noiseSuppressionModeCombo->addItem(
		QCoreApplication::translate("MeetingUI", "AI Enhanced (Plugin first, WebRTC VeryHigh fallback)"),
		static_cast<int>(livekit::NoiseSuppressionMode::AiEnhanced));
	nsModeLabel->setBuddy(_noiseSuppressionModeCombo);
	nsModeRow->addWidget(nsModeLabel);
	nsModeRow->addWidget(_noiseSuppressionModeCombo, 1);

	_noiseSuppressionBackendHint = new QLabel(enhanceCard);
	_noiseSuppressionBackendHint->setObjectName(QStringLiteral("noiseSuppressionBackendHint"));
	_noiseSuppressionBackendHint->setContentsMargins(22, 0, 0, 0);
	_noiseSuppressionBackendHint->setWordWrap(true);
	Style::setTypographyRole(*_noiseSuppressionBackendHint, Style::TypographyRole::Caption);
	Style::setSemanticState(*_noiseSuppressionBackendHint, Style::SemanticState::Muted);

	_autoGainControl = new QCheckBox(QCoreApplication::translate("MeetingUI", "Automatic gain control (AGC)"), enhanceCard);
	_autoGainControl->setObjectName(QStringLiteral("autoGainControlCheckBox"));
	bindTranslatedText(_autoGainControl, QT_TRANSLATE_NOOP("MeetingUI", "Automatic gain control (AGC)"));
	enhanceBody->addWidget(_echoCancellation);
	enhanceBody->addWidget(_noiseSuppression);
	enhanceBody->addLayout(nsModeRow);
	enhanceBody->addWidget(_noiseSuppressionBackendHint);
	enhanceBody->addWidget(_autoGainControl);

	auto *advDivider = new QFrame(enhanceCard);
	advDivider->setObjectName(QStringLiteral("settingsRowDivider"));
	advDivider->setFrameShape(QFrame::HLine);
	advDivider->setFixedHeight(1);
	enhanceBody->addWidget(advDivider);

	auto *advToggleRow = new QHBoxLayout();
	advToggleRow->setContentsMargins(0, 0, 0, 0);
	_audioDenoiseAdvancedToggleBtn = new QPushButton(enhanceCard);
	_audioDenoiseAdvancedToggleBtn->setObjectName(QStringLiteral("audioDenoiseAdvancedToggleBtn"));
	_audioDenoiseAdvancedToggleBtn->setCheckable(true);
	_audioDenoiseAdvancedToggleBtn->setChecked(false);
	_audioDenoiseAdvancedToggleBtn->setAutoDefault(false);
	_audioDenoiseAdvancedToggleBtn->setCursor(Qt::PointingHandCursor);
	Style::setControlRole(*_audioDenoiseAdvancedToggleBtn, Style::ControlRole::Ghost);
	Style::setSizeVariant(*_audioDenoiseAdvancedToggleBtn, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_audioDenoiseAdvancedToggleBtn, Style::TypographyRole::Caption);
	advToggleRow->addWidget(_audioDenoiseAdvancedToggleBtn);
	advToggleRow->addStretch(1);
	enhanceBody->addLayout(advToggleRow);

	_audioDenoiseAdvancedBody = new QWidget(enhanceCard);
	_audioDenoiseAdvancedBody->setObjectName(QStringLiteral("audioDenoiseAdvancedBody"));
	_audioDenoiseAdvancedBody->setAutoFillBackground(false);
	Style::setSurfaceRole(*_audioDenoiseAdvancedBody, Style::SurfaceRole::ContentTransparent);
	auto *advBodyLayout = new QVBoxLayout(_audioDenoiseAdvancedBody);
	advBodyLayout->setContentsMargins(22, 4, 0, 2);
	advBodyLayout->setSpacing(8);

	auto *advHeaderRow = new QHBoxLayout();
	advHeaderRow->setContentsMargins(0, 0, 0, 0);
	advHeaderRow->setSpacing(8);
	_audioDenoiseAdvancedTitle = new QLabel(
		QCoreApplication::translate("MeetingUI", "AI Audio Denoise"), _audioDenoiseAdvancedBody);
	Style::setTypographyRole(*_audioDenoiseAdvancedTitle, Style::TypographyRole::BodyMedium);
	bindTranslatedText(_audioDenoiseAdvancedTitle, QT_TRANSLATE_NOOP("MeetingUI", "AI Audio Denoise"));
	_audioDenoiseResetBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Reset to Defaults"), _audioDenoiseAdvancedBody);
	_audioDenoiseResetBtn->setObjectName(QStringLiteral("audioDenoiseResetBtn"));
	_audioDenoiseResetBtn->setAutoDefault(false);
	_audioDenoiseResetBtn->setCursor(Qt::PointingHandCursor);
	Style::setControlRole(*_audioDenoiseResetBtn, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_audioDenoiseResetBtn, Style::SizeVariant::Compact);
	bindTranslatedText(_audioDenoiseResetBtn, QT_TRANSLATE_NOOP("MeetingUI", "Reset to Defaults"));
	advHeaderRow->addWidget(_audioDenoiseAdvancedTitle);
	advHeaderRow->addStretch(1);
	advHeaderRow->addWidget(_audioDenoiseResetBtn);
	advBodyLayout->addLayout(advHeaderRow);

	_audioDenoiseAdvancedHint = new QLabel(
		QCoreApplication::translate(
			"MeetingUI",
			"AI Audio Denoise parameters take effect when AI Enhanced noise suppression mode is selected."),
		_audioDenoiseAdvancedBody);
	_audioDenoiseAdvancedHint->setObjectName(QStringLiteral("hintLabel"));
	_audioDenoiseAdvancedHint->setWordWrap(true);
	Style::setTypographyRole(*_audioDenoiseAdvancedHint, Style::TypographyRole::Caption);
	Style::setSemanticState(*_audioDenoiseAdvancedHint, Style::SemanticState::Muted);
	bindTranslatedText(
		_audioDenoiseAdvancedHint,
		QT_TRANSLATE_NOOP(
			"MeetingUI",
			"AI Audio Denoise parameters take effect when AI Enhanced noise suppression mode is selected."));
	advBodyLayout->addWidget(_audioDenoiseAdvancedHint);

	_audioDenoiseSchemaForm = new EffectsSchemaFormWidget(_audioDenoiseAdvancedBody);
	_audioDenoiseSchemaForm->setObjectName(QStringLiteral("audioDenoiseSchemaForm"));
	_audioDenoiseSchemaForm->setHeaderVisible(false);
	{
		auto &host = cohavora::plugin::PluginHost::Instance();
		host.RegisterBuiltinPlugins();
		std::string schemaJson;
		if (host.GetSchemaJson(cohavora::plugin::kBuiltinAudioDenoisePluginId, schemaJson) == COHAVORA_PLUGIN_OK) {
			_audioDenoiseSchemaJson = QString::fromStdString(schemaJson);
			_audioDenoiseSchemaForm->setSchemaJson(_audioDenoiseSchemaJson);
		}
	}
	advBodyLayout->addWidget(_audioDenoiseSchemaForm);

	_audioDenoiseAdvancedBody->hide();
	enhanceBody->addWidget(_audioDenoiseAdvancedBody);

	installAudioDenoiseSchemaEventFilters();
	updateAudioDenoiseAdvancedLabels();
	updateNoiseSuppressionControls();
#ifndef Q_OS_WIN
	const auto testHint = QCoreApplication::translate("MeetingUI",
		"Audio device testing is not available on this platform yet.");
	_microphoneTestButton->setToolTip(testHint);
	_speakerTestButton->setToolTip(testHint);
	_microphoneLevel->hide();
#endif
	layout->addWidget(enhanceCard);
	layout->addStretch();
	return scroll;
}

void SettingsDialog::connectDeviceControllers() {
	_audioTestController = new AudioDeviceTestController(this);
	connect(
		this,
		&SettingsDialog::microphoneTestStarted,
		this,
		[this](const QString &deviceId) {
			_session.recordDeviceObservation(cohavora::media::PrejoinDevice::Microphone, {});
			_audioTestController->startMicrophoneTest(deviceId);
		});
	connect(
		this,
		&SettingsDialog::microphoneTestStopped,
		_audioTestController,
		&AudioDeviceTestController::stopMicrophoneTest);
	connect(
		this,
		&SettingsDialog::speakerTestRequested,
		_audioTestController,
		[this](const QString &deviceId) {
			_session.recordDeviceObservation(cohavora::media::PrejoinDevice::Speaker, {});
			_audioStatus->hide();
			_audioTestController->playSpeakerTestTone(deviceId);
		});
	connect(
		_audioTestController,
		&AudioDeviceTestController::microphoneLevelChanged,
		this,
		&SettingsDialog::setMicrophoneLevel);
	connect(_audioTestController, &AudioDeviceTestController::microphoneSamplesReady,
		this, [this](const QString &id) {
			_microphoneLevel->setRange(0, 100);
			_microphoneLevel->setAccessibleDescription(
				QCoreApplication::translate("MeetingUI", "Receiving microphone samples"));
			_session.recordDeviceObservation(cohavora::media::PrejoinDevice::Microphone, id);
		});
	connect(_audioTestController, &AudioDeviceTestController::speakerTonePlayed,
		this, [this](const QString &id) {
			_session.recordDeviceObservation(cohavora::media::PrejoinDevice::Speaker, id);
		});
	connect(
		_audioTestController,
		&AudioDeviceTestController::microphoneTestStateChanged,
		this,
		&SettingsDialog::setMicrophoneTestActive);
	connect(
		_audioTestController,
		&AudioDeviceTestController::speakerTestStateChanged,
		this,
		&SettingsDialog::setSpeakerTestActive);
	connect(
		_audioTestController,
		&AudioDeviceTestController::microphoneTestFailed,
		this,
		[this](const QString &message, const QString &endpoint) {
			_session.recordDeviceObservation(cohavora::media::PrejoinDevice::Microphone, endpoint,
				cohavora::media::DeviceCheckStatus::Failed);
			setMicrophoneTestActive(false);
			setLegacyVariantAndSemantic(_audioStatus, "settings-dialog-audiostatus", Style::SemanticState::Accent);
			_audioStatus->setText(message);
			_audioStatus->show();
		});
	connect(
		_audioTestController,
		&AudioDeviceTestController::speakerTestFinished,
		this,
		[this](bool success, const QString &message, const QString &endpoint) {
			if (!success) {
				_session.recordDeviceObservation(cohavora::media::PrejoinDevice::Speaker, endpoint,
					cohavora::media::DeviceCheckStatus::Failed);
			}
			setLegacyVariantAndSemantic(
				_audioStatus,
				success ? "settings-dialog-audiostatus-2-active" : "settings-dialog-audiostatus-2-normal",
				success ? Style::SemanticState::Success : Style::SemanticState::Danger);
			_audioStatus->setText(success
				? QCoreApplication::translate("MeetingUI", "Speaker test complete")
				: message);
			_audioStatus->setVisible(success || !message.isEmpty());
		});
	connect(
		_audioTestController,
		&AudioDeviceTestController::deviceEnumerationFailed,
		this,
		[this](const QString &message) {
			// Keep the pending IDs so editing other settings cannot reset a
			// saved endpoint after a transient enumeration failure.
			for (auto *combo : { _microphoneCombo, _speakerCombo }) {
				if (combo->count() > 0 && combo->itemData(0, kDevicePendingRole).toBool()) {
					combo->setItemText(0, QCoreApplication::translate("MeetingUI", "Failed to list audio devices"));
				}
			}
			setLegacyVariantAndSemantic(_audioStatus, "settings-dialog-audiostatus-3", Style::SemanticState::Danger);
			_audioStatus->setText(message);
			_audioStatus->show();
		});
	connect(
		_audioTestController,
		&AudioDeviceTestController::deviceEnumerationStateChanged,
		this,
		[this](bool active) {
			if (active) {
				_microphoneTestButton->setEnabled(false);
				_speakerTestButton->setEnabled(false);
			}
		});
	connect(
		_audioTestController,
		&AudioDeviceTestController::devicesChanged,
		this,
		[this](
				const QVector<AudioDeviceDescriptor> &microphones,
				const QVector<AudioDeviceDescriptor> &speakers) {
			const auto saved = _session.mediaPreferences();
			const auto oldUpdating = _updatingUi;
			_updatingUi = true;
			_microphoneCombo->clear();
			_speakerCombo->clear();
			// An empty ID represents the system default, not a pinned endpoint.
			_microphoneCombo->addItem(QCoreApplication::translate("MeetingUI", "System Default"), QString());
			_speakerCombo->addItem(QCoreApplication::translate("MeetingUI", "System Default"), QString());
			for (const auto &device : microphones) {
				if (device.id.isEmpty()) continue; // System Default is already listed above.
				auto name = device.name.trimmed().isEmpty()
					? QCoreApplication::translate("MeetingUI", "Unnamed Device")
					: device.name;
				if (device.isDefault) name += QCoreApplication::translate("MeetingUI", "(System Default)");
				_microphoneCombo->addItem(name, device.id);
			}
			for (const auto &device : speakers) {
				if (device.id.isEmpty()) continue; // System Default is already listed above.
				auto name = device.name.trimmed().isEmpty()
					? QCoreApplication::translate("MeetingUI", "Unnamed Device")
					: device.name;
				if (device.isDefault) name += QCoreApplication::translate("MeetingUI", "(System Default)");
				_speakerCombo->addItem(name, device.id);
			}

			if (microphones.isEmpty()) {
				_microphoneCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "No microphone detected"));
				_microphoneCombo->setEnabled(false);
				_microphoneTestButton->setEnabled(false);
			} else {
				_microphoneCombo->setEnabled(true);
				_microphoneTestButton->setEnabled(kAudioDeviceTestsSupported);
				const auto selected = findData(_microphoneCombo, saved.microphoneDeviceId);
				_microphoneCombo->setCurrentIndex(
					selected >= 0 ? selected : 0);
			}
			if (speakers.isEmpty()) {
				_speakerCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "No speaker detected"));
				_speakerCombo->setEnabled(false);
				_speakerTestButton->setEnabled(false);
			} else {
				_speakerCombo->setEnabled(true);
				_speakerTestButton->setEnabled(kAudioDeviceTestsSupported);
				const auto selected = findData(_speakerCombo, saved.speakerDeviceId);
				_speakerCombo->setCurrentIndex(
					selected >= 0 ? selected : 0);
			}
			_updatingUi = oldUpdating;
			_audioStatus->hide();

			const auto resolved = preferences();
			if (resolved.microphoneDeviceId != saved.microphoneDeviceId
				|| resolved.speakerDeviceId != saved.speakerDeviceId) {
				commitPreferences();
			}
		});
}

QWidget *SettingsDialog::buildSecurityPage() {
	auto *scroll = makeScrollablePage(_pages);
	auto *content = scroll->widget();
	auto *layout = static_cast<QVBoxLayout *>(content->layout());

	// Card 1: End-to-End Encryption Scope
	QVBoxLayout *scopeBody = nullptr;
	auto *scopeCard = makeSettingsCard(
		QCoreApplication::translate("MeetingUI", "End-to-end encryption (E2EE)"), content, &scopeBody);
	bindCardTitle(scopeCard, QT_TRANSLATE_NOOP("MeetingUI", "End-to-end encryption (E2EE)"));

	_quickE2ee = new QCheckBox(QCoreApplication::translate(
		"MeetingUI", "Encrypt quick meetings"), scopeCard);
	_quickE2ee->setObjectName(QStringLiteral("settingsQuickE2ee"));
	bindTranslatedText(_quickE2ee, QT_TRANSLATE_NOOP("MeetingUI", "Encrypt quick meetings"));
	scopeBody->addWidget(_quickE2ee);
	_screenShareE2ee = new QCheckBox(QCoreApplication::translate(
		"MeetingUI", "Encrypt screen sharing"), scopeCard);
	_screenShareE2ee->setObjectName(QStringLiteral("settingsScreenShareE2ee"));
	bindTranslatedText(_screenShareE2ee, QT_TRANSLATE_NOOP("MeetingUI", "Encrypt screen sharing"));
	scopeBody->addWidget(_screenShareE2ee);
	_meetingDetailsE2ee = new QCheckBox(QCoreApplication::translate(
		"MeetingUI", "Encrypt meetings joined from meeting details"), scopeCard);
	_meetingDetailsE2ee->setObjectName(QStringLiteral("settingsMeetingDetailsE2ee"));
	bindTranslatedText(_meetingDetailsE2ee, QT_TRANSLATE_NOOP("MeetingUI", "Encrypt meetings joined from meeting details"));
	scopeBody->addWidget(_meetingDetailsE2ee);
	_allE2ee = new QCheckBox(QCoreApplication::translate(
		"MeetingUI", "Encrypt all meetings"), scopeCard);
	_allE2ee->setObjectName(QStringLiteral("settingsAllE2ee"));
	bindTranslatedText(_allE2ee, QT_TRANSLATE_NOOP("MeetingUI", "Encrypt all meetings"));
	const auto scopeHintText = QCoreApplication::translate(
		"MeetingUI", "All meetings also includes quick meetings, screen sharing, and meeting details.");
	auto *scopeHintIcon = makeHintIcon(_allE2ee->text(), scopeHintText, scopeCard);
	scopeHintIcon->setObjectName(QStringLiteral("settingsAllE2eeHintIcon"));
	_allE2ee->setAccessibleDescription(scopeHintText);
	scopeBody->addLayout(makeTitleWithHintRow(_allE2ee, scopeHintIcon));
	_persistEncryptedHistory = new QCheckBox(QCoreApplication::translate(
		"MeetingUI", "Save encrypted meeting history locally"), scopeCard);
	_persistEncryptedHistory->setObjectName(QStringLiteral("settingsPersistEncryptedHistory"));
	_persistEncryptedHistory->setAccessibleName(QCoreApplication::translate(
		"MeetingUI", "Save encrypted meeting history locally"));
	bindTranslatedText(_persistEncryptedHistory, QT_TRANSLATE_NOOP("MeetingUI", "Save encrypted meeting history locally"));
	const auto persistHintText = QCoreApplication::translate(
		"MeetingUI", "Off by default. When off, chat, transcripts, and minutes from end-to-end encrypted meetings remain in memory only and are not saved to disk.");
	auto *persistHintIcon = makeHintIcon(_persistEncryptedHistory->text(), persistHintText, scopeCard);
	persistHintIcon->setObjectName(QStringLiteral("settingsPersistEncryptedHistoryHintIcon"));
	_persistEncryptedHistory->setAccessibleDescription(persistHintText);
	scopeBody->addLayout(makeTitleWithHintRow(_persistEncryptedHistory, persistHintIcon));
	layout->addWidget(scopeCard);

	// Card 2: Session Encryption Key
	const QStringList keyHintLines = {
		QCoreApplication::translate("MeetingUI", "Use the same encryption key as the other participants and share it through a trusted channel. Participant and connection metadata remain visible to the service."),
		QCoreApplication::translate("MeetingUI", "The encryption key is kept only in memory for this sign-in and cleared on sign-out."),
		QCoreApplication::translate("MeetingUI", "Changes apply the next time you create or join a meeting."),
		QCoreApplication::translate("MeetingUI", "Encrypted meetings support VP8 and H264. Auto uses VP8; select a supported codec in Settings for camera and screen sharing."),
	};
	auto *keyHintIcon = makeHintIcon(
		QCoreApplication::translate("MeetingUI", "Encryption key"),
		keyHintLines.join(QLatin1Char('\n')),
		content,
		15);
	keyHintIcon->setObjectName(QStringLiteral("settingsE2eeKeyHintIcon"));
	QVBoxLayout *keyBody = nullptr;
	auto *keyCard = makeSettingsCard(
		QCoreApplication::translate("MeetingUI", "Encryption key"), content, &keyBody, keyHintIcon);
	bindCardTitle(keyCard, QT_TRANSLATE_NOOP("MeetingUI", "Encryption key"));
	_e2eeKey = new QLineEdit(keyCard);
	_e2eeKey->setObjectName(QStringLiteral("settingsE2eeKey"));
	_e2eeKey->setAccessibleName(QCoreApplication::translate("MeetingUI", "Encryption key"));
	_e2eeKey->setEchoMode(QLineEdit::Password);
	_e2eeKey->setInputMethodHints(Qt::ImhHiddenText | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText);
	_e2eeKey->setContextMenuPolicy(Qt::NoContextMenu);
	_e2eeKey->installEventFilter(this);
	// Retain one overflow character so an overlong paste is rejected rather
	// than silently accepted as a different encryption key.
	_e2eeKey->setMaxLength(4097);
	keyBody->addWidget(_e2eeKey);

	auto *keyButtons = new QHBoxLayout();
	keyButtons->setSpacing(8);
	_e2eeSaveKey = new QPushButton(QCoreApplication::translate("MeetingUI", "Save key"), keyCard);
	_e2eeSaveKey->setObjectName(QStringLiteral("settingsE2eeSaveKey"));
	_e2eeSaveKey->setAutoDefault(false);
	Style::setControlRole(*_e2eeSaveKey, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_e2eeSaveKey, Style::SizeVariant::Compact);
	bindTranslatedText(_e2eeSaveKey, QT_TRANSLATE_NOOP("MeetingUI", "Save key"));
	_e2eeClearKey = new QPushButton(QCoreApplication::translate("MeetingUI", "Clear key"), keyCard);
	_e2eeClearKey->setObjectName(QStringLiteral("settingsE2eeClearKey"));
	_e2eeClearKey->setAutoDefault(false);
	Style::setControlRole(*_e2eeClearKey, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_e2eeClearKey, Style::SizeVariant::Compact);
	bindTranslatedText(_e2eeClearKey, QT_TRANSLATE_NOOP("MeetingUI", "Clear key"));
	keyButtons->addWidget(_e2eeSaveKey);
	keyButtons->addWidget(_e2eeClearKey);
	keyButtons->addStretch();
	keyBody->addLayout(keyButtons);

	_e2eeStatus = new QLabel(keyCard);
	_e2eeStatus->setObjectName(QStringLiteral("settingsE2eeStatus"));
	_e2eeStatus->setWordWrap(true);
	Style::setTypographyRole(*_e2eeStatus, Style::TypographyRole::Caption);
	Style::setSemanticState(*_e2eeStatus, Style::SemanticState::Muted);
	keyBody->addWidget(_e2eeStatus);
	layout->addWidget(keyCard);

	// Card 3: Account Password Security (collapsible; hidden in guest mode)
	QVBoxLayout *pwdBodyLayout = nullptr;
	_passwordToggleBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Change Login Password"), content);
	_passwordToggleBtn->setObjectName(QStringLiteral("secondaryButton"));
	_passwordToggleBtn->setCheckable(true);
	_passwordToggleBtn->setAutoDefault(false);
	Style::setControlRole(*_passwordToggleBtn, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_passwordToggleBtn, Style::SizeVariant::Compact);
	bindTranslatedText(_passwordToggleBtn, QT_TRANSLATE_NOOP("MeetingUI", "Change Login Password"));

	auto *pwdCard = makeSettingsCard(
		QCoreApplication::translate("MeetingUI", "Account Security"),
		content,
		&pwdBodyLayout,
		_passwordToggleBtn);
	_passwordCard = pwdCard;
	bindCardTitle(pwdCard, QT_TRANSLATE_NOOP("MeetingUI", "Account Security"));

	auto *pwdHint = new QLabel(
		QCoreApplication::translate("MeetingUI", "Verify your current password to set a new login password while keeping this session signed in."),
		pwdCard);
	pwdHint->setObjectName(QStringLiteral("hintLabel"));
	pwdHint->setWordWrap(true);
	Style::setTypographyRole(*pwdHint, Style::TypographyRole::Caption);
	Style::setSemanticState(*pwdHint, Style::SemanticState::Muted);
	bindTranslatedText(pwdHint, QT_TRANSLATE_NOOP("MeetingUI", "Verify your current password to set a new login password while keeping this session signed in."));
	pwdBodyLayout->addWidget(pwdHint);

	_passwordBody = new QWidget(pwdCard);
	_passwordBody->setAutoFillBackground(false);
	Style::setSurfaceRole(*_passwordBody, Style::SurfaceRole::ContentTransparent);
	auto *pwdForm = new QFormLayout(_passwordBody);
	pwdForm->setContentsMargins(0, 4, 0, 0);
	pwdForm->setHorizontalSpacing(14);
	pwdForm->setVerticalSpacing(10);

	const auto makePwdField = [this](const QString &objName, const QString &placeholder) {
		auto *edit = new QLineEdit(_passwordBody);
		edit->setObjectName(objName);
		edit->setEchoMode(QLineEdit::Password);
		edit->setInputMethodHints(Qt::ImhHiddenText | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText);
		edit->setContextMenuPolicy(Qt::NoContextMenu);
		edit->setMaxLength(OpenMeeting::kMaxPasswordLength);
		edit->setPlaceholderText(placeholder);
		return edit;
	};
	_pwdCurrentEdit = makePwdField(
		QStringLiteral("settingsCurrentPasswordEdit"),
		QCoreApplication::translate("MeetingUI", "Enter current password"));
	_pwdNewEdit = makePwdField(
		QStringLiteral("settingsNewPasswordEdit"),
		QCoreApplication::translate("MeetingUI", "Enter new password (%1-%2 characters)")
			.arg(OpenMeeting::kMinPasswordLength).arg(OpenMeeting::kMaxPasswordLength));
	_pwdConfirmEdit = makePwdField(
		QStringLiteral("settingsConfirmPasswordEdit"),
		QCoreApplication::translate("MeetingUI", "Re-enter new password"));

	auto *currLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Current Password"), _passwordBody);
	bindTranslatedText(currLabel, QT_TRANSLATE_NOOP("MeetingUI", "Current Password"));
	auto *newLabel = new QLabel(QCoreApplication::translate("MeetingUI", "New Password"), _passwordBody);
	bindTranslatedText(newLabel, QT_TRANSLATE_NOOP("MeetingUI", "New Password"));
	auto *confLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Confirm Password"), _passwordBody);
	bindTranslatedText(confLabel, QT_TRANSLATE_NOOP("MeetingUI", "Confirm Password"));
	pwdForm->addRow(currLabel, _pwdCurrentEdit);
	pwdForm->addRow(newLabel, _pwdNewEdit);
	pwdForm->addRow(confLabel, _pwdConfirmEdit);

	_pwdStatusLabel = new QLabel(_passwordBody);
	_pwdStatusLabel->setObjectName(QStringLiteral("settingsPasswordStatus"));
	_pwdStatusLabel->setWordWrap(true);
	_pwdStatusLabel->setTextFormat(Qt::PlainText);
	Style::setTypographyRole(*_pwdStatusLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_pwdStatusLabel, Style::SemanticState::Muted);
	_pwdStatusLabel->hide();
	pwdForm->addRow(QString(), _pwdStatusLabel);

	auto *pwdActionRow = new QHBoxLayout();
	pwdActionRow->setSpacing(8);
	_pwdSubmitBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Update Password"), _passwordBody);
	_pwdSubmitBtn->setObjectName(QStringLiteral("primaryButton"));
	_pwdSubmitBtn->setAutoDefault(false);
	Style::setControlRole(*_pwdSubmitBtn, Style::ControlRole::Primary);
	Style::setSizeVariant(*_pwdSubmitBtn, Style::SizeVariant::Compact);
	bindTranslatedText(_pwdSubmitBtn, QT_TRANSLATE_NOOP("MeetingUI", "Update Password"));
	pwdActionRow->addWidget(_pwdSubmitBtn);
	pwdActionRow->addStretch(1);
	pwdForm->addRow(QString(), pwdActionRow);

	_passwordBody->hide();
	pwdBodyLayout->addWidget(_passwordBody);
	layout->addWidget(pwdCard);
	syncAccountPasswordCard();

	connect(_passwordToggleBtn, &QPushButton::toggled, this, [this](bool checked) {
		if (_passwordBody) _passwordBody->setVisible(checked);
		if (!checked) {
			wipeAndClearLineEdit(_pwdCurrentEdit);
			wipeAndClearLineEdit(_pwdNewEdit);
			wipeAndClearLineEdit(_pwdConfirmEdit);
			if (_pwdStatusLabel) _pwdStatusLabel->hide();
		} else if (_pwdCurrentEdit) {
			_pwdCurrentEdit->setFocus();
		}
	});
	connect(_pwdSubmitBtn, &QPushButton::clicked, this, [this] { handleChangePassword(); });
	layout->addStretch();

	connect(_quickE2ee, &QCheckBox::toggled, this, [this] {
		commitSecurityPreferences();
	});
	connect(_screenShareE2ee, &QCheckBox::toggled, this, [this] {
		commitSecurityPreferences();
	});
	connect(_meetingDetailsE2ee, &QCheckBox::toggled, this, [this] {
		commitSecurityPreferences();
	});
	connect(_allE2ee, &QCheckBox::toggled, this, [this] {
		commitSecurityPreferences();
	});
	connect(_persistEncryptedHistory, &QCheckBox::toggled, this, [this] {
		commitSecurityPreferences();
	});
	connect(_e2eeKey, &QLineEdit::textChanged, this, [this] {
		updateSecurityKeyControls();
	});
	connect(_e2eeSaveKey, &QPushButton::clicked, this, &SettingsDialog::saveSecurityKey);
	connect(_e2eeClearKey, &QPushButton::clicked, this, [this] {
		clearSecurityEditor();
		_session.clearMeetingEncryptionKey();
		updateSecurityKeyControls();
	});
	return scroll;
}

void SettingsDialog::syncSecurityControls() {
	const auto value = _session.meetingSecurityPreferences();
	const QSignalBlocker quickBlocker(_quickE2ee);
	const QSignalBlocker screenShareBlocker(_screenShareE2ee);
	const QSignalBlocker meetingDetailsBlocker(_meetingDetailsE2ee);
	const QSignalBlocker allBlocker(_allE2ee);
	const QSignalBlocker persistBlocker(_persistEncryptedHistory);
	_quickE2ee->setChecked(value.quickMeetingsE2ee || value.allMeetingsE2ee);
	_screenShareE2ee->setChecked(value.screenShareE2ee || value.allMeetingsE2ee);
	_meetingDetailsE2ee->setChecked(value.meetingDetailsE2ee || value.allMeetingsE2ee);
	_allE2ee->setChecked(value.allMeetingsE2ee);
	if (_persistEncryptedHistory) {
		_persistEncryptedHistory->setChecked(value.persistEncryptedMeetingHistory);
	}
	_quickE2ee->setEnabled(!value.allMeetingsE2ee);
	_screenShareE2ee->setEnabled(!value.allMeetingsE2ee);
	_meetingDetailsE2ee->setEnabled(!value.allMeetingsE2ee);
#ifdef Q_OS_LINUX
    // Imported requirements stay visible and fail closed. The user may turn
    // them off explicitly, but this build cannot enable a new E2EE policy.
    _quickE2ee->setEnabled(!value.allMeetingsE2ee && value.quickMeetingsE2ee);
    _screenShareE2ee->setEnabled(!value.allMeetingsE2ee && value.screenShareE2ee);
    _meetingDetailsE2ee->setEnabled(!value.allMeetingsE2ee && value.meetingDetailsE2ee);
    _allE2ee->setEnabled(value.allMeetingsE2ee);
#endif
	updateSecurityKeyControls();
}

void SettingsDialog::commitSecurityPreferences() {
	auto value = _session.meetingSecurityPreferences();
	// While All is active the checked entry controls are only a projection of
	// its override. Never save that projection over the independent choices.
	if (!value.allMeetingsE2ee && !_allE2ee->isChecked()) {
		value.quickMeetingsE2ee = _quickE2ee->isChecked();
		value.screenShareE2ee = _screenShareE2ee->isChecked();
		value.meetingDetailsE2ee = _meetingDetailsE2ee->isChecked();
	}
	value.allMeetingsE2ee = _allE2ee->isChecked();
	if (_persistEncryptedHistory) {
		value.persistEncryptedMeetingHistory = _persistEncryptedHistory->isChecked();
	}
	_session.setMeetingSecurityPreferences(value);
	syncSecurityControls();
}

void SettingsDialog::updateSecurityKeyControls() {
#ifdef Q_OS_LINUX
    _e2eeKey->setEnabled(false);
    _e2eeSaveKey->setEnabled(false);
    _e2eeClearKey->setEnabled(_session.hasMeetingEncryptionKey());
    _e2eeStatus->setText(QCoreApplication::translate("MeetingUI",
        "End-to-end encryption is not available on Linux yet. Meetings that require it cannot be joined."));
    _e2eeStatus->show();
    return;
#endif
	const auto enabled = _quickE2ee->isChecked() || _screenShareE2ee->isChecked() ||
		_meetingDetailsE2ee->isChecked() || _allE2ee->isChecked();
	if (enabled) livekit::MarkSensitiveMemoryUsed();
	_e2eeKey->setEnabled(enabled);
	if (!enabled && !_e2eeKey->text().isEmpty()) clearSecurityEditor();
	const auto hasKey = _session.hasMeetingEncryptionKey();
	_e2eeKey->setPlaceholderText(hasKey
		? QCoreApplication::translate("MeetingUI", "Key configured. Enter a new key to replace it.")
		: QCoreApplication::translate("MeetingUI", "ASCII encryption key (not the meeting password)"));
	_e2eeSaveKey->setEnabled(enabled && !_e2eeKey->text().isEmpty());
	_e2eeClearKey->setEnabled(hasKey);
	setLegacyVariantAndSemantic(
		_e2eeStatus,
		hasKey ? "settings-dialog-audiostatus-2-active" : "",
		hasKey ? Style::SemanticState::Success : Style::SemanticState::Muted);
	_e2eeStatus->setText(hasKey
		? QCoreApplication::translate("MeetingUI", "Encryption key configured.")
		: QCoreApplication::translate("MeetingUI", "Without a saved encryption key, E2EE is off. You can create or join meetings normally."));
	_e2eeStatus->setVisible(enabled || hasKey);
}

void SettingsDialog::saveSecurityKey() {
	if (!_e2eeKey->isEnabled() || _e2eeKey->text().isEmpty()) return;
	auto text = _e2eeKey->text();
	auto bytes = text.toUtf8();
	const auto cleanup = qScopeGuard([&] {
		if (!text.isEmpty()) OPENSSL_cleanse(text.data(), static_cast<size_t>(text.size()) * sizeof(QChar));
		if (!bytes.isEmpty()) OPENSSL_cleanse(bytes.data(), static_cast<size_t>(bytes.size()));
	});
	clearSecurityEditor();
	updateSecurityKeyControls();
	try {
		_session.setMeetingEncryptionKey(std::vector<uint8_t>(bytes.begin(), bytes.end()));
		updateSecurityKeyControls();
	} catch (const livekit::EncryptionRequestException&) {
		setLegacyVariantAndSemantic(_e2eeStatus, "settings-dialog-audiostatus-3", Style::SemanticState::Danger);
		_e2eeStatus->setText(QCoreApplication::translate("MeetingUI", "Enter 1 to 4096 printable ASCII characters. Unicode keys are not supported."));
		_e2eeStatus->show();
	}
}

void SettingsDialog::clearSecurityEditor() {
	wipeAndClearLineEdit(_e2eeKey);
	wipeAndClearLineEdit(_pwdCurrentEdit);
	wipeAndClearLineEdit(_pwdNewEdit);
	wipeAndClearLineEdit(_pwdConfirmEdit);
}

void SettingsDialog::syncAccountPasswordCard() {
	if (!_passwordCard) return;
	const bool visible = !_session.isGuestSession();
	_passwordCard->setVisible(visible);
	if (!visible) {
		wipeAndClearLineEdit(_pwdCurrentEdit);
		wipeAndClearLineEdit(_pwdNewEdit);
		wipeAndClearLineEdit(_pwdConfirmEdit);
		if (_passwordToggleBtn) _passwordToggleBtn->setChecked(false);
		if (_passwordBody) _passwordBody->hide();
		if (_pwdStatusLabel) _pwdStatusLabel->hide();
	}
}

void SettingsDialog::handleChangePassword() {
	if (_updatingPassword || _session.isGuestSession()) return;
	if (!_pwdCurrentEdit || !_pwdNewEdit || !_pwdConfirmEdit || !_pwdSubmitBtn || !_pwdStatusLabel) return;

	QString currentPwd = _pwdCurrentEdit->text();
	QString newPwd = _pwdNewEdit->text();
	QString confirmPwd = _pwdConfirmEdit->text();
	const auto validation = OpenMeeting::validatePasswordUpdate(currentPwd, newPwd, confirmPwd);
	wipeQString(confirmPwd);

	if (validation != OpenMeeting::PasswordUpdateValidationError::None) {
		wipeQString(currentPwd);
		wipeQString(newPwd);
		setLegacyVariantAndSemantic(_pwdStatusLabel, "settings-dialog-audiostatus-3", Style::SemanticState::Danger);
		_pwdStatusLabel->setText(OpenMeeting::passwordUpdateValidationMessage(validation));
		_pwdStatusLabel->show();
		return;
	}

	_updatingPassword = true;
	_pwdSubmitBtn->setEnabled(false);
	_pwdCurrentEdit->setEnabled(false);
	_pwdNewEdit->setEnabled(false);
	_pwdConfirmEdit->setEnabled(false);
	setLegacyVariantAndSemantic(_pwdStatusLabel, "settings-dialog-audiostatus", Style::SemanticState::Accent);
	_pwdStatusLabel->setText(QCoreApplication::translate("MeetingUI", "Updating login password..."));
	_pwdStatusLabel->show();

	const QPointer<SettingsDialog> self(this);
	_session.updateUserPassword(
		currentPwd,
		newPwd,
		[self](bool ok, const QString &errMsg) {
			if (!self) return;
			self->_updatingPassword = false;
			wipeAndClearLineEdit(self->_pwdCurrentEdit);
			wipeAndClearLineEdit(self->_pwdNewEdit);
			wipeAndClearLineEdit(self->_pwdConfirmEdit);
			self->_pwdSubmitBtn->setEnabled(true);
			self->_pwdCurrentEdit->setEnabled(true);
			self->_pwdNewEdit->setEnabled(true);
			self->_pwdConfirmEdit->setEnabled(true);
			if (ok) {
				setLegacyVariantAndSemantic(self->_pwdStatusLabel, "settings-dialog-audiostatus-2", Style::SemanticState::Success);
				self->_pwdStatusLabel->setText(QCoreApplication::translate(
					"MeetingUI", "Login password updated. Keep your new password safe."));
				self->_pwdStatusLabel->show();
				self->accept();
			} else {
				setLegacyVariantAndSemantic(self->_pwdStatusLabel, "settings-dialog-audiostatus-3", Style::SemanticState::Danger);
				self->_pwdStatusLabel->setText(errMsg.isEmpty()
					? QCoreApplication::translate("MeetingUI", "Failed to update password.")
					: errMsg);
				self->_pwdStatusLabel->show();
				self->_pwdCurrentEdit->setFocus();
			}
		});
	wipeQString(currentPwd);
	wipeQString(newPwd);
}

void SettingsDialog::setAgentCoordinator(OpenMeeting::AgentCoordinator *coordinator) {
	if (_copilotPage) {
		_copilotPage->setAgentCoordinator(
			coordinator,
			_pages && _pages->currentIndex() == static_cast<int>(Page::Copilot));
	}
}

void SettingsDialog::setCopilotSubTab(int index) {
	if (_copilotPage) {
		_copilotPage->setSubTab(index);
	}
}

int SettingsDialog::currentCopilotSubTab() const {
	return _copilotPage ? _copilotPage->currentSubTab() : 0;
}

QWidget *SettingsDialog::buildCopilotPage() {
	_copilotPage = new CopilotSettingsPage(_session, _pages);
	return _copilotPage;
}

QWidget *SettingsDialog::buildAboutPage() {
	auto *scroll = makeScrollablePage(_pages);
	auto *content = scroll->widget();
	auto *layout = static_cast<QVBoxLayout *>(content->layout());

	QVBoxLayout *aboutBody = nullptr;
	auto *aboutCard = makeSettingsCard(QString(), content, &aboutBody);
	aboutBody->setContentsMargins(24, 28, 24, 28);
	aboutBody->setSpacing(12);

	auto *productName = new QLabel(QCoreApplication::applicationName(), aboutCard);
	if (productName->text().trimmed().isEmpty()) {
		productName->setText(AppBranding::name());
	}
	productName->setAlignment(Qt::AlignCenter);
	Style::setTypographyRole(*productName, Style::TypographyRole::Headline);
	productName->setFont(Style::fontFor(Style::TypographyRole::Headline));
	aboutBody->addWidget(productName);

	auto version = QCoreApplication::applicationVersion().trimmed();
	if (version.isEmpty()) {
		version = QCoreApplication::translate("MeetingUI", "Development Build");
	}
	_aboutVersionLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Version %1").arg(version), aboutCard);
	_aboutVersionLabel->setObjectName(QStringLiteral("hintLabel"));
	_aboutVersionLabel->setAlignment(Qt::AlignCenter);
	Style::setTypographyRole(*_aboutVersionLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_aboutVersionLabel, Style::SemanticState::Muted);
	aboutBody->addWidget(_aboutVersionLabel);

	_updateService = new Cohavora::Update::UpdateService(
		Cohavora::Update::UpdateService::BuildConfiguration(),
		QCoreApplication::applicationVersion(), this);
	_updateCheck = new QPushButton(QCoreApplication::translate("MeetingUI", "Check for Updates"), aboutCard);
	_updateCheck->setObjectName(QStringLiteral("secondaryButton"));
	_updateCheck->setAccessibleName(QCoreApplication::translate("MeetingUI", "Check for Updates"));
	_updateCheck->setMinimumWidth(220);
	Style::setControlRole(*_updateCheck, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_updateCheck, Style::SizeVariant::Normal);
	bindTranslatedText(_updateCheck, QT_TRANSLATE_NOOP("MeetingUI", "Check for Updates"));
	aboutBody->addWidget(_updateCheck, 0, Qt::AlignHCenter);

	_diagnosticConsoleBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Diagnostic Logs..."), aboutCard);
	_diagnosticConsoleBtn->setObjectName(QStringLiteral("secondaryButton"));
	_diagnosticConsoleBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Diagnostic Logs..."));
	_diagnosticConsoleBtn->setMinimumWidth(220);
	Style::setControlRole(*_diagnosticConsoleBtn, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_diagnosticConsoleBtn, Style::SizeVariant::Normal);
	bindTranslatedText(_diagnosticConsoleBtn, QT_TRANSLATE_NOOP("MeetingUI", "Diagnostic Logs..."));
	aboutBody->addWidget(_diagnosticConsoleBtn, 0, Qt::AlignHCenter);
	connect(_diagnosticConsoleBtn, &QPushButton::clicked, this, [this] {
		emit diagnosticConsoleRequested();
	});
	_updateStatus = new QLabel(aboutCard);
	_updateStatus->setObjectName(QStringLiteral("hintLabel"));
	_updateStatus->setAlignment(Qt::AlignCenter);
	_updateStatus->setWordWrap(true);
	_updateStatus->setTextFormat(Qt::PlainText);
	Style::setTypographyRole(*_updateStatus, Style::TypographyRole::Caption);
	Style::setSemanticState(*_updateStatus, Style::SemanticState::Muted);
	aboutBody->addWidget(_updateStatus);
	_updateNotes = new QLabel(aboutCard);
	_updateNotes->setObjectName(QStringLiteral("hintLabel"));
	_updateNotes->setWordWrap(true);
	_updateNotes->setTextFormat(Qt::PlainText);
	_updateNotes->setTextInteractionFlags(Qt::TextSelectableByMouse);
	Style::setTypographyRole(*_updateNotes, Style::TypographyRole::Caption);
	Style::setSemanticState(*_updateNotes, Style::SemanticState::Muted);
	aboutBody->addWidget(_updateNotes);
	_updateProgress = new QProgressBar(aboutCard);
	_updateProgress->setRange(0, 100);
	_updateProgress->setTextVisible(false);
	aboutBody->addWidget(_updateProgress);
	auto *actions = new QHBoxLayout();
	_updateAction = new QPushButton(aboutCard);
	_updateAction->setObjectName(QStringLiteral("secondaryButton"));
	Style::setControlRole(*_updateAction, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_updateAction, Style::SizeVariant::Compact);
	_updateCancel = new QPushButton(QCoreApplication::translate("MeetingUI", "Cancel"), aboutCard);
	_updateCancel->setObjectName(QStringLiteral("secondaryButton"));
	Style::setControlRole(*_updateCancel, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_updateCancel, Style::SizeVariant::Compact);
	bindTranslatedText(_updateCancel, QT_TRANSLATE_NOOP("MeetingUI", "Cancel"));
	actions->addStretch();
	actions->addWidget(_updateAction);
	actions->addWidget(_updateCancel);
	actions->addStretch();
	aboutBody->addLayout(actions);
	layout->addWidget(aboutCard);
	layout->addStretch(1);
	connect(_updateCheck, &QPushButton::clicked, _updateService, &Cohavora::Update::UpdateService::check);
	connect(_updateCancel, &QPushButton::clicked, _updateService, &Cohavora::Update::UpdateService::cancel);
	connect(_updateAction, &QPushButton::clicked, this, [this] {
		using State = Cohavora::Update::State;
		if (_updateService->state() == State::Available) {
			_updateService->download();
		} else if (_updateService->state() == State::Ready) {
#ifdef Q_OS_LINUX
            auto* directory = new QFileDialog(this,QCoreApplication::translate("MeetingUI", "Save installation package"));
            directory->setAttribute(Qt::WA_DeleteOnClose);
            directory->setOption(QFileDialog::DontUseNativeDialog);
            directory->setOption(QFileDialog::ShowDirsOnly);
            directory->setFileMode(QFileDialog::Directory);
            AppTheme::styleChoiceControls(*directory,
                AppTheme::effectiveTheme() == AppTheme::Theme::Light
                    ? AppTheme::Tone::Light : AppTheme::Tone::Dark);
            connect(directory,&QFileDialog::accepted,this,[this,directory] {
                const auto selected = directory->selectedFiles();
                if (selected.size() == 1) _updateService->exportPackage(selected.front());
            });
            directory->open();
#else
			_updateService->launchInstaller();
#endif
		}
	});
	connect(_updateService, &Cohavora::Update::UpdateService::changed, this, &SettingsDialog::syncUpdateControls);
	connect(_updateService, &Cohavora::Update::UpdateService::downloadProgress,
		this, [this](qint64 received, qint64 total) {
			_updateProgress->setValue(total > 0 ? int(received * 100 / total) : 0);
		});
	connect(_updateService, &Cohavora::Update::UpdateService::installerStarted, this, [this] {
		_updateStatus->setText(QCoreApplication::translate("MeetingUI",
			"Installer started. Finish your meeting and close Cohavora to complete the update."));
		emit installerStarted();
	});
	syncUpdateControls();
	return scroll;
}

void SettingsDialog::syncUpdateControls() {
#if !defined(Q_OS_WIN) && !defined(Q_OS_LINUX)
    _updateCheck->setEnabled(false);
    _updateCancel->hide();
    _updateProgress->hide();
    _updateAction->hide();
    _updateNotes->hide();
    _updateStatus->setText(QCoreApplication::translate("MeetingUI",
        "Updates are not available on this platform yet."));
    return;
#endif
#ifdef Q_OS_LINUX
    if (!_updateService->checksConfigured()) {
        _updateCheck->setEnabled(false);
        _updateCancel->hide(); _updateProgress->hide(); _updateAction->hide(); _updateNotes->hide();
        _updateStatus->setText(QCoreApplication::translate("MeetingUI",
            "No trusted Linux update source is configured for this platform. Use your signed package repository."));
        return;
    }
#endif
	using State = Cohavora::Update::State;
	using Error = Cohavora::Update::Error;
	const auto state = _updateService->state();
	const auto busy = state == State::Checking || state == State::Downloading || state == State::Verifying;
	_updateCheck->setEnabled(!busy);
	_updateCancel->setVisible(busy);
	_updateProgress->setVisible(state == State::Downloading || state == State::Verifying);
	_updateProgress->setRange(0, state == State::Verifying ? 0 : 100);
	if (state != State::Downloading) _updateProgress->setValue(0);
	_updateAction->setVisible(state == State::Available || state == State::Ready);
	_updateAction->setText(state == State::Ready
#ifdef Q_OS_LINUX
        ? QCoreApplication::translate("MeetingUI", "Save installation package")
#else
		? QCoreApplication::translate("MeetingUI", "Start Installer")
#endif
		: QCoreApplication::translate("MeetingUI", "Download Update"));
	const auto hasRelease = state == State::Available || state == State::Downloading ||
		state == State::Ready || state == State::Verifying;
	_updateNotes->setVisible(hasRelease && !_updateService->release().notes.isEmpty());
	_updateNotes->setText(hasRelease ? _updateService->release().notes : QString());
	QString message;
	switch (state) {
	case State::Idle:
		message = QCoreApplication::translate("MeetingUI", "Check for a new version of Cohavora."); break;
	case State::Checking:
		message = QCoreApplication::translate("MeetingUI", "Checking for updates..."); break;
	case State::UpToDate:
		message = QCoreApplication::translate("MeetingUI", "You are using the latest version."); break;
	case State::Available:
		message = QCoreApplication::translate("MeetingUI", "Version %1 is available.")
			.arg(_updateService->release().version); break;
	case State::Downloading:
		message = QCoreApplication::translate("MeetingUI", "Downloading the update..."); break;
	case State::Ready:
#ifdef Q_OS_LINUX
        message = QCoreApplication::translate("MeetingUI", "Package verified. Save it, then leave your meeting and close Cohavora before installing with the system package manager."); break;
#else
		message = QCoreApplication::translate("MeetingUI", "Update verified. Start the installer when you are ready to close Cohavora."); break;
#endif
	case State::Verifying:
#ifdef Q_OS_LINUX
        message = QCoreApplication::translate("MeetingUI", "Verifying and saving the installation package..."); break;
#else
		message = QCoreApplication::translate("MeetingUI", "Verifying the installer..."); break;
#endif
	case State::Exported:
        message = QCoreApplication::translate("MeetingUI", "Package saved to %1. Leave your meeting and close Cohavora before installing with the system package manager.")
            .arg(_updateService->exportedPackagePath()); break;
	case State::InstallerStarted:
		message = QCoreApplication::translate("MeetingUI",
			"Installer started. Finish your meeting and close Cohavora to complete the update."); break;
	case State::Failed:
		switch (_updateService->error()) {
		case Error::NotConfigured:
			message = QCoreApplication::translate("MeetingUI", "Updates are not configured for this build."); break;
		case Error::InvalidConfiguration:
			message = QCoreApplication::translate("MeetingUI", "The update configuration is invalid."); break;
		case Error::InvalidManifest:
			message = QCoreApplication::translate("MeetingUI", "The update information could not be verified. Try again later."); break;
		case Error::Disk:
#ifdef Q_OS_LINUX
            message = QCoreApplication::translate("MeetingUI", "The package could not be saved. Choose a personal folder that other users cannot modify and check available disk space."); break;
#else
			message = QCoreApplication::translate("MeetingUI", "The update could not be saved. Check available disk space and try again."); break;
#endif
		case Error::Integrity:
#ifdef Q_OS_LINUX
            message = QCoreApplication::translate("MeetingUI", "The package could not be verified. Check for updates to try again."); break;
#else
			message = QCoreApplication::translate("MeetingUI", "The installer could not be verified. Check for updates to try again."); break;
#endif
		case Error::Launch:
			message = QCoreApplication::translate("MeetingUI", "The installer could not be started. Check for updates to try again."); break;
		default:
			message = QCoreApplication::translate("MeetingUI", "The update server could not be reached. Try again later."); break;
		}
		break;
	}
	_updateStatus->setText(message);
}

void SettingsDialog::connectPreferenceControls() {
	auto syncAndCommit = [this](QCheckBox *source) {
		if (_updatingUi) {
			return;
		}
		syncJoinPreferenceControls(source);
		commitPreferences();
	};
	for (auto *checkBox : {
		_generalCamera,
		_videoCamera,
		_generalMicrophone,
		_audioMicrophone,
		_generalSpeaker,
		_audioSpeaker }) {
		connect(checkBox, &QCheckBox::toggled, this, [syncAndCommit, checkBox](bool) {
			syncAndCommit(checkBox);
		});
	}
	for (auto *checkBox : {
		_showChannelCameraBtn,
		_quitOnClose,
		_showActiveSpeaker,
		_showLiveCaptions,
		_stayWhenLocked,
		_continuousStatsSampling,
		_screenShareExcludeSelfWindows,
		_screenShareShowRegionBorder,
		_screenShareAutoCollapseToolbar,
		_pushToTalk,
		_echoCancellation,
		_autoGainControl }) {
		if (!checkBox) continue;
		connect(checkBox, &QCheckBox::toggled, this, [this](bool) {
			if (!_updatingUi) {
				commitPreferences();
			}
		});
	}
	if (_noiseSuppression) {
		connect(_noiseSuppression, &QCheckBox::toggled, this, [this](bool) {
			updateNoiseSuppressionControls();
			if (!_updatingUi) {
				commitPreferences();
			}
		});
	}
	if (_noiseSuppressionModeCombo) {
		connect(
			_noiseSuppressionModeCombo,
			static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
			this,
			[this](int) {
				updateNoiseSuppressionControls();
				if (!_updatingUi) {
					commitPreferences();
				}
			});
	}
	if (_audioDenoiseAdvancedToggleBtn) {
		connect(_audioDenoiseAdvancedToggleBtn, &QPushButton::toggled, this, [this](bool checked) {
			if (_audioDenoiseAdvancedBody) {
				_audioDenoiseAdvancedBody->setVisible(checked);
			}
			if (checked && _audioDenoiseSchemaForm) {
				const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
					? AppTheme::Tone::Dark
					: AppTheme::Tone::Light;
				_audioDenoiseSchemaForm->setTone(tone);
			}
			updateAudioDenoiseAdvancedLabels();
		});
	}
	if (_audioDenoiseSchemaForm) {
		connect(_audioDenoiseSchemaForm, &EffectsSchemaFormWidget::valuesChanged, this, [this](const QString &valuesJson) {
			_audioDenoiseOptionsJson = valuesJson;
			if (!_updatingUi) {
				commitPreferences();
			}
		});
	}
	if (_audioDenoiseResetBtn) {
		connect(_audioDenoiseResetBtn, &QPushButton::clicked, this, [this]() {
			_audioDenoiseOptionsJson.clear();
			if (_audioDenoiseSchemaForm && !_audioDenoiseSchemaJson.isEmpty()) {
				const QScopedValueRollback<bool> guard(_updatingUi, true);
				if (!_audioDenoiseSchemaForm->hasProperties()) {
					_audioDenoiseSchemaForm->setSchemaJson(_audioDenoiseSchemaJson);
					installAudioDenoiseSchemaEventFilters();
				} else {
					_audioDenoiseSchemaForm->resetToDefaults();
				}
			}
			if (!_updatingUi) {
				commitPreferences();
			}
		});
	}
	if (_screenShareShowFloatingVideo) {
		connect(_screenShareShowFloatingVideo, &QCheckBox::toggled, this, [this](bool) {
			updateScreenSharePresentationControls();
			if (!_updatingUi) {
				commitPreferences();
			}
		});
	}
	if (_copilotPage) {
		_copilotPage->connectTranslationControls();
		connect(_copilotPage, &CopilotSettingsPage::preferencesChanged, this, [this] {
			if (!_updatingUi) {
				commitPreferences();
			}
		});
	}

	connect(_mirrorEnabled, &QCheckBox::toggled, this, [this](bool) {
		if (_updatingUi) {
			return;
		}
		updateMirrorControls();
		commitPreferences();
		requestPreviewIfVisible();
	});
	connect(_localMirror, &QRadioButton::toggled, this, [this](bool checked) {
		if (checked && !_updatingUi) {
			commitPreferences();
			requestPreviewIfVisible();
		}
	});
	connect(_remoteMirror, &QRadioButton::toggled, this, [this](bool checked) {
		if (checked && !_updatingUi) {
			commitPreferences();
			requestPreviewIfVisible();
		}
	});

	connect(_highDefinition, &QCheckBox::toggled, this, [this](bool) {
		if (_updatingUi) {
			return;
		}
		updateHighDefinitionControls();
		commitPreferences();
		emitCameraSelection();
		requestPreviewIfVisible();
	});
	connect(
		_resolutionCombo,
		static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		this,
		[this](int) {
			if (_updatingUi) {
				return;
			}
			commitPreferences();
			emitCameraSelection();
			requestPreviewIfVisible();
		});
	connect(_videoEncoderCombo,
		static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		this, [this](int) {
			if (_updatingUi) return;
			// Normalize both formats before emitting the new backend preference.
			// No observer sees a hardware backend paired with a software-only codec.
			syncVideoCodecChoices(_cameraCodecCombo->currentData().toString(),
				_screenShareCodecCombo->currentData().toString());
			updateScreenShareResolutionCeilingUi();
			commitPreferences();
		});
	for (auto *combo : {_screenShareCodecCombo, _screenShareResolutionCombo, _screenShareFpsCombo}) {
		connect(combo,
			static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
			this, [this, combo](int) {
				if (_updatingUi) return;
				updateScreenShareResolutionCeilingUi();
				commitPreferences(combo == _screenShareResolutionCombo);
			});
	}
	// Choosing the already displayed Auto fallback has no index change.
	connect(_screenShareResolutionCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::activated), this, [this](int) {
		if (!_updatingUi && showingScreenShareResolutionFallback(
				*_screenShareResolutionCombo, _session.mediaPreferences().screenShareResolution)) {
			commitPreferences(true);
		}
	});
	for (auto *combo : {_cameraCodecCombo, _receiveResolutionMatchCombo, _participantNameDisplayCombo, _screenShareFloatingVideoMode}) {
		if (!combo) continue;
		connect(combo,
			static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
			this, [this](int) {
				if (!_updatingUi) commitPreferences();
			});
	}
	if (_screenSharePresentationMode) {
		connect(_screenSharePresentationMode,
			static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
			this, [this](int) {
				updateScreenSharePresentationControls();
				if (!_updatingUi) {
					commitPreferences();
				}
			});
	}
	connect(
		_cameraCombo,
		static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		this,
		[this](int) {
			if (_updatingUi) {
				return;
			}
			auto automatic = _session.mediaPreferences();
			automatic.videoCaptureWidth = 0;
			automatic.videoCaptureHeight = 0;
			automatic.videoCaptureFps = 0;
			rebuildResolutionChoices(automatic);
			commitPreferences();
			emitCameraSelection();
			requestPreviewIfVisible();
		});

	connect(
		_microphoneCombo,
		static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		this,
		[this](int) {
			if (_updatingUi) {
				return;
			}
			if (_microphoneTestActive) {
				setMicrophoneTestActive(false);
				emit microphoneTestStopped();
			}
			commitPreferences();
			emit microphoneSelectionChanged(selectedMicrophoneDeviceId());
		});
	connect(
		_speakerCombo,
		static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		this,
		[this](int) {
			if (_updatingUi) {
				return;
			}
			commitPreferences();
			emit speakerSelectionChanged(selectedSpeakerDeviceId());
		});
	connect(_microphoneTestButton, &QPushButton::clicked, this, [this](bool checked) {
		setMicrophoneTestActive(checked);
		if (checked) {
			emit microphoneTestStarted(selectedMicrophoneDeviceId());
		} else {
			emit microphoneTestStopped();
		}
	});
	connect(_speakerTestButton, &QPushButton::clicked, this, [this] {
		emit speakerTestRequested(selectedSpeakerDeviceId());
	});
}

void SettingsDialog::applyVideoEncoderCapabilities(
		const livekit::VideoEncoderCapabilities &capabilities) {
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
	if (_closed || (_videoEncoderCapabilities &&
		capabilities.revision <= _videoEncoderCapabilities->revision)) return;
	_videoEncoderCapabilitiesReady = capabilities.ready;
	_videoEncoderCapabilities = std::make_shared<const livekit::VideoEncoderCapabilities>(capabilities);
#endif
	for (auto *combo : {_videoEncoderCombo, _cameraCodecCombo, _screenShareCodecCombo}) {
		combo->setEnabled(capabilities.ready);
	}
	auto description = QCoreApplication::translate("MeetingUI",
		"Applies to camera and screen sharing when a new encoder is created. Auto prefers available hardware. Software fallback for the same codec depends on the selected encoder and codec; unsupported combinations may fail to start.");
	const auto preferenceReason = _session.mediaPreferences().videoEncoderPreferenceReason;
	if (preferenceReason == OpenMeeting::VideoEncoderPreferenceReason::UnsupportedOnPlatform) {
		description += QLatin1Char('\n') + QCoreApplication::translate("MeetingUI",
			"The saved encoder is unsupported on this platform. Auto is used; settings for other platforms are preserved.");
	} else if (preferenceReason == OpenMeeting::VideoEncoderPreferenceReason::InvalidValue) {
		description += QLatin1Char('\n') + QCoreApplication::translate("MeetingUI", "The saved encoder setting is invalid. Auto is used.");
	}
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
	description += QLatin1Char('\n') + QCoreApplication::translate("MeetingUI",
		"Unavailable hardware choices are preserved. Availability confirms initialization only; meeting statistics show whether hardware has produced encoded frames.");
#endif
	const auto text = capabilities.ready ? description :
		QCoreApplication::translate("MeetingUI", "Detecting available video encoders...")
			+ QLatin1Char('\n') + description;
	const auto tone = preferenceReason != OpenMeeting::VideoEncoderPreferenceReason::None
		? QStringLiteral("warning")
		: QString();
	setHintIcon(_videoEncoderHintIcon, text, tone);
	_videoEncoderCombo->setToolTip(text);
	_videoEncoderCombo->setAccessibleDescription(text);
	if (!capabilities.ready) return;
	_videoEncoderCapabilities = std::make_shared<const livekit::VideoEncoderCapabilities>(capabilities);
	_videoCodecChoicesDirty = true;
	const auto oldUpdating = _updatingUi;
	_updatingUi = true;
	auto preferences = _session.mediaPreferences();
	_videoEncoderCombo->clear();
	_videoEncoderCombo->addItem(QCoreApplication::translate("MeetingUI", "Auto (prefer hardware)"), QStringLiteral("auto"));
	_videoEncoderCombo->addItem(QCoreApplication::translate("MeetingUI", "Software"), QStringLiteral("software"));
#if !defined(Q_OS_LINUX)
	if (capabilities.amf.h264 || capabilities.amf.h265) {
		_videoEncoderCombo->addItem(QStringLiteral("AMD AMF"), QStringLiteral("amf"));
	}
#endif
	if (capabilities.nvenc.h264 || capabilities.nvenc.h265
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
		|| capabilities.nvenc.compiled
#endif
	) {
		auto label = QStringLiteral("NVIDIA NVENC");
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
		if (!capabilities.nvenc.h264 && !capabilities.nvenc.h265) {
			label += QCoreApplication::translate("MeetingUI", " (unavailable)");
		}
#endif
		_videoEncoderCombo->addItem(label, QStringLiteral("nvenc"));
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
		_videoEncoderCombo->setItemData(_videoEncoderCombo->count() - 1,
			linuxEncoderCapabilityHint(capabilities.nvenc), Qt::ToolTipRole);
#endif
	}
	if (capabilities.qsv.h264 || capabilities.qsv.h265
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
		|| capabilities.qsv.compiled
#endif
	) {
		auto label = QStringLiteral("Intel QSV");
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
		if (!capabilities.qsv.h264 && !capabilities.qsv.h265) {
			label += QCoreApplication::translate("MeetingUI", " (unavailable)");
		}
#endif
		_videoEncoderCombo->addItem(label, QStringLiteral("qsv"));
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
		_videoEncoderCombo->setItemData(_videoEncoderCombo->count() - 1,
			linuxEncoderCapabilityHint(capabilities.qsv), Qt::ToolTipRole);
#endif
	}
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
	if (capabilities.vaapi.compiled || capabilities.vaapi.h264 || capabilities.vaapi.h265) {
		auto label = QStringLiteral("VAAPI");
		if (!capabilities.vaapi.h264 && !capabilities.vaapi.h265) {
			label += QCoreApplication::translate("MeetingUI", " (unavailable)");
		}
		_videoEncoderCombo->addItem(label, QStringLiteral("vaapi"));
		_videoEncoderCombo->setItemData(_videoEncoderCombo->count() - 1,
			linuxEncoderCapabilityHint(capabilities.vaapi), Qt::ToolTipRole);
	}
#endif
	const auto savedBackend = OpenMeeting::normalizeVideoEncoderPreference(preferences.videoEncoderPreference);
#if defined(Q_OS_LINUX)
	// A missing driver/device is transient and must not rewrite saved intent.
	if (_videoEncoderCombo->findData(savedBackend) < 0) {
		const auto label = savedBackend == QStringLiteral("qsv") ? QStringLiteral("Intel QSV") :
				(savedBackend == QStringLiteral("nvenc") ? QStringLiteral("NVIDIA NVENC") :
					(savedBackend == QStringLiteral("vaapi") ? QStringLiteral("VAAPI") : savedBackend));
		_videoEncoderCombo->addItem(label + QCoreApplication::translate("MeetingUI", " (unavailable)"), savedBackend);
	}
#endif
	const bool missingBackend = _videoEncoderCombo->findData(savedBackend) < 0;
	if (missingBackend) preferences.videoEncoderPreference = QStringLiteral("auto");
	_videoEncoderCapabilitiesReady = true;
	setPreferences(preferences);
	const auto cameraCodec = _cameraCodecCombo->currentData().toString();
	const auto screenShareCodec = _screenShareCodecCombo->currentData().toString();
	const bool changedCodecs = cameraCodec != preferences.cameraVideoCodec ||
		screenShareCodec != preferences.screenShareVideoCodec;
	preferences.cameraVideoCodec = cameraCodec;
	preferences.screenShareVideoCodec = screenShareCodec;
	_updatingUi = oldUpdating;
	// A preference saved on another PC must agree with the visible selection.
	if (missingBackend || changedCodecs) _session.setMediaPreferences(preferences);
}

void SettingsDialog::syncVideoCodecChoices(
		const QString &cameraCodec, const QString &screenShareCodec) {
	if (!_videoEncoderCapabilitiesReady || !_videoEncoderCapabilities) return;
	const auto preference = _videoEncoderCombo->currentData().toString();
	const livekit::VideoEncoderBackendCapability *hardware = nullptr;
	if (preference == QStringLiteral("amf")) hardware = &_videoEncoderCapabilities->amf;
	else if (preference == QStringLiteral("nvenc")) hardware = &_videoEncoderCapabilities->nvenc;
	else if (preference == QStringLiteral("qsv")) hardware = &_videoEncoderCapabilities->qsv;
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
	else if (preference == QStringLiteral("vaapi")) hardware = &_videoEncoderCapabilities->vaapi;
#endif
	const QSignalBlocker cameraBlocker(_cameraCodecCombo);
	const QSignalBlocker screenShareBlocker(_screenShareCodecCombo);
	if (_videoCodecChoicesDirty || _videoCodecBackend != preference) {
		populateVideoCodecChoices(_cameraCodecCombo, true, hardware, false, preference);
		populateVideoCodecChoices(_screenShareCodecCombo, true, hardware, true, preference);
		_videoCodecBackend = preference;
		_videoCodecChoicesDirty = false;
	}
	const auto select = [&](QComboBox *combo, const QString &codec) {
		const auto requested = OpenMeeting::normalizeVideoCodecPreference(codec);
		auto selected = findData(combo, requested);
#if defined(Q_OS_LINUX)
		if (selected < 0) {
			combo->addItem(requested.toUpper() + QCoreApplication::translate("MeetingUI", " (unavailable)"), requested);
			selected = combo->count() - 1;
			if (auto *model = qobject_cast<QStandardItemModel*>(combo->model())) {
				if (auto *item = model->item(selected)) item->setEnabled(false);
			}
		}
#endif
		// Hardware lists are ordered H264, then H265, and contain only probed formats.
		combo->setCurrentIndex(selected >= 0 ? selected : 0);
	};
	select(_cameraCodecCombo, cameraCodec);
	select(_screenShareCodecCombo, screenShareCodec);
	updateScreenShareResolutionCeilingUi();
}

void SettingsDialog::updateScreenShareResolutionCeilingUi() {
	if (!_screenShareResolutionCombo || !_screenShareResolutionHint) return;
	if (!_videoEncoderCapabilitiesReady) {
		_screenShareResolutionHint->clear();
		_screenShareResolutionHint->setVisible(false);
		return;
	}
	const auto saved = _session.mediaPreferences();
	const auto codec = OpenMeeting::normalizeVideoCodecPreference(
		_videoEncoderCapabilitiesReady && _screenShareCodecCombo && _screenShareCodecCombo->currentData().isValid()
			? _screenShareCodecCombo->currentData().toString()
			: saved.screenShareVideoCodec).toStdString();
	const auto encoder = OpenMeeting::normalizeVideoEncoderPreference(
		_videoEncoderCapabilitiesReady && _videoEncoderCombo && _videoEncoderCombo->currentData().isValid()
			? _videoEncoderCombo->currentData().toString()
			: saved.videoEncoderPreference).toStdString();
	const int fps = _screenShareFpsCombo && _screenShareFpsCombo->currentData().isValid()
		? _screenShareFpsCombo->currentData().toInt()
		: saved.screenShareFps;
	QSize pixels = screenShareDisplayPixelSize(screen());
	if (_screenShareResolutionCombo->findData(static_cast<int>(livekit::ScreenShareResolution::P2160)) >= 0) {
		pixels = QSize(std::max(pixels.width(), 3840), std::max(pixels.height(), 2160));
	} else if (_screenShareResolutionCombo->findData(static_cast<int>(livekit::ScreenShareResolution::P1440)) >= 0) {
		pixels = QSize(std::max(pixels.width(), 2560), std::max(pixels.height(), 1440));
	} else if (_screenShareResolutionCombo->findData(static_cast<int>(livekit::ScreenShareResolution::P1080)) >= 0) {
		pixels = QSize(std::max(pixels.width(), 1920), std::max(pixels.height(), 1080));
	}
	const auto ceiling = livekit::EvaluateScreenShareCodecCeiling(codec, encoder, fps);
	annotateScreenShareResolutionChoices(*_screenShareResolutionCombo, pixels, ceiling);
	const auto selected = _screenShareResolutionCombo->currentData().isValid()
		? static_cast<livekit::ScreenShareResolution>(_screenShareResolutionCombo->currentData().toInt())
		: livekit::ScreenShareResolution::Auto;
	const auto hint = screenShareConstraintHintText(pixels, selected, ceiling);
	_screenShareResolutionHint->setText(hint);
	_screenShareResolutionHint->setVisible(!hint.isEmpty());
}

void SettingsDialog::updateScreenSharePresentationControls() {
	if (!_screenSharePresentationMode) return;
	const auto caps = MeetingUI::Platform::QueryShareOverlayCapabilities();
	const auto mode = static_cast<OpenMeeting::ScreenSharePresentationMode>(
		_screenSharePresentationMode->currentData().toInt());
	const bool keepMainWindow = (mode == OpenMeeting::ScreenSharePresentationMode::KeepMainWindow);
	const bool regionBorderSupported = caps.screenRegionBorder || caps.windowRegionBorder;

	if (_screenShareExcludeSelfWindows) {
		const bool supported = caps.excludeFromCapture;
		_screenShareExcludeSelfWindows->setEnabled(supported);
		_screenShareExcludeSelfWindows->setToolTip(supported
			? QString()
			: QCoreApplication::translate("MeetingUI",
				"Not supported by the current display backend or OS version."));
	}
	if (_screenShareShowRegionBorder) {
		_screenShareShowRegionBorder->setEnabled(regionBorderSupported);
		_screenShareShowRegionBorder->setToolTip(regionBorderSupported
			? QString()
			: QCoreApplication::translate("MeetingUI",
				"Screen border overlays are not supported by the current display backend."));
	}
	if (_screenShareAutoCollapseToolbar) {
		const bool supported = caps.topEdgeFloatingDock;
		_screenShareAutoCollapseToolbar->setEnabled(supported && !keepMainWindow);
		_screenShareAutoCollapseToolbar->setToolTip(supported
			? QString()
			: QCoreApplication::translate("MeetingUI",
				"Top-edge toolbar docking is not supported by the current display backend."));
	}
	const bool showFloatingVideo =
		!_screenShareShowFloatingVideo || _screenShareShowFloatingVideo->isChecked();
	if (_screenShareShowFloatingVideo) {
		_screenShareShowFloatingVideo->setEnabled(!keepMainWindow);
	}
	if (_screenShareFloatingVideoMode) {
		_screenShareFloatingVideoMode->setEnabled(!keepMainWindow && showFloatingVideo);
	}
	if (_screenShareCapabilityHint) {
		const bool limited = !caps.excludeFromCapture || !regionBorderSupported || !caps.topEdgeFloatingDock;
		_screenShareCapabilityHint->setText(limited
			? QCoreApplication::translate("MeetingUI",
				"The current display backend uses lightweight floating mode; capture exclusion, screen border overlay, or top-edge auto-docking is unavailable.")
			: QString());
		_screenShareCapabilityHint->setVisible(limited);
	}
}

void SettingsDialog::updateNoiseSuppressionControls() {
	const bool nsEnabled = _noiseSuppression && _noiseSuppression->isChecked();
	if (_noiseSuppressionModeCombo) {
		_noiseSuppressionModeCombo->setEnabled(nsEnabled);
	}
	const auto mode = _noiseSuppressionModeCombo
		? static_cast<livekit::NoiseSuppressionMode>(_noiseSuppressionModeCombo->currentData().toInt())
		: livekit::NoiseSuppressionMode::AiEnhanced;
	const bool aiParamsActive = nsEnabled && mode == livekit::NoiseSuppressionMode::AiEnhanced;
	if (_audioDenoiseSchemaForm) {
		_audioDenoiseSchemaForm->setEnabled(aiParamsActive);
	}
	if (_audioDenoiseResetBtn) {
		_audioDenoiseResetBtn->setEnabled(aiParamsActive);
	}
	if (_audioDenoiseAdvancedHint) {
		_audioDenoiseAdvancedHint->setVisible(!aiParamsActive);
	}
	if (!_noiseSuppressionBackendHint) {
		return;
	}
	if (!nsEnabled) {
		_noiseSuppressionBackendHint->setText(QCoreApplication::translate(
			"MeetingUI",
			"Active backend: Noise suppression disabled."));
		return;
	}
	if (mode == livekit::NoiseSuppressionMode::Standard) {
		_noiseSuppressionBackendHint->setText(QCoreApplication::translate(
			"MeetingUI",
			"Active backend: WebRTC APM High (standard balanced noise suppression)."));
		return;
	}
	const auto probe = livekit::ProbeAiNoiseFilterAvailability(
		{},
		_session.mediaPreferences().aiNoiseFilterPluginPath.toStdString());
	if (probe.active_backend == livekit::ActiveNoiseSuppressionBackend::AiFilterPlugin) {
		_noiseSuppressionBackendHint->setText(QCoreApplication::translate(
			"MeetingUI",
			"Active backend: AI Audio Filter Plugin (%1).")
			.arg(QString::fromStdString(probe.active_plugin_id)));
	} else {
		_noiseSuppressionBackendHint->setText(QCoreApplication::translate(
			"MeetingUI",
			"Active backend: WebRTC APM VeryHigh fallback (no external AI filter plugin installed)."));
	}
}

void SettingsDialog::updateAudioDenoiseAdvancedLabels() {
	if (_audioDenoiseAdvancedToggleBtn) {
		const bool expanded = _audioDenoiseAdvancedToggleBtn->isChecked();
		const QString prefix = expanded ? QStringLiteral("▾ ") : QStringLiteral("▸ ");
		_audioDenoiseAdvancedToggleBtn->setText(
			prefix + QCoreApplication::translate("MeetingUI", "Advanced Settings"));
	}
}

void SettingsDialog::installAudioDenoiseSchemaEventFilters() {
	if (!_audioDenoiseSchemaForm) {
		return;
	}
	const auto children = _audioDenoiseSchemaForm->findChildren<QWidget *>();
	for (auto *child : children) {
		if (qobject_cast<QComboBox *>(child) || qobject_cast<QAbstractSpinBox *>(child)) {
			child->installEventFilter(this);
		}
	}
}

OpenMeeting::MediaPreferences SettingsDialog::preferences() const {
	auto value = _session.mediaPreferences();
	value.enableVideo = _generalCamera && _generalCamera->isChecked();
	if (_showChannelCameraBtn) {
		value.showChannelCameraButton = _showChannelCameraBtn->isChecked();
	}
	value.enableMicrophone = _generalMicrophone && _generalMicrophone->isChecked();
	value.enableSpeaker = _generalSpeaker && _generalSpeaker->isChecked();
	value.quitOnMainWindowClose = _quitOnClose && _quitOnClose->isChecked();
	value.showActiveSpeaker = _showActiveSpeaker && _showActiveSpeaker->isChecked();
	value.showLiveCaptions = !_showLiveCaptions || _showLiveCaptions->isChecked();
	if (_copilotPage) {
		_copilotPage->readTranslationPreferences(value);
	}
	value.participantNameDisplay = static_cast<OpenMeeting::ParticipantNameDisplayMode>(
		_participantNameDisplayCombo->currentData().toInt());
	value.stayInMeetingWhenLocked = _stayWhenLocked && _stayWhenLocked->isChecked();
	value.enableContinuousStatsSampling =
		_continuousStatsSampling && _continuousStatsSampling->isChecked();
	if (_screenSharePresentationMode) {
		value.screenSharePresentationMode = static_cast<OpenMeeting::ScreenSharePresentationMode>(
			_screenSharePresentationMode->currentData().toInt());
	}
	value.screenShareExcludeSelfWindows =
		!_screenShareExcludeSelfWindows || _screenShareExcludeSelfWindows->isChecked();
	value.screenShareShowRegionBorder =
		!_screenShareShowRegionBorder || _screenShareShowRegionBorder->isChecked();
	value.screenShareAutoCollapseToolbar =
		!_screenShareAutoCollapseToolbar || _screenShareAutoCollapseToolbar->isChecked();
	value.screenShareShowFloatingVideo =
		!_screenShareShowFloatingVideo || _screenShareShowFloatingVideo->isChecked();
	if (_screenShareFloatingVideoMode) {
		value.screenShareFloatingVideoMode = static_cast<OpenMeeting::ScreenShareFloatingVideoMode>(
			_screenShareFloatingVideoMode->currentData().toInt());
	}
	value.pushToTalkWhenMuted = _pushToTalk && _pushToTalk->isChecked();
	value.echoCancellation = _echoCancellation && _echoCancellation->isChecked();
	value.noiseSuppression = _noiseSuppression && _noiseSuppression->isChecked();
	if (!value.noiseSuppression) {
		value.noiseSuppressionMode = livekit::NoiseSuppressionMode::Off;
	} else if (_noiseSuppressionModeCombo) {
		value.noiseSuppressionMode = static_cast<livekit::NoiseSuppressionMode>(
			_noiseSuppressionModeCombo->currentData().toInt());
	} else {
		value.noiseSuppressionMode = livekit::NoiseSuppressionMode::AiEnhanced;
	}
	value.autoGainControl = _autoGainControl && _autoGainControl->isChecked();
	value.audioDenoisePluginId = _audioDenoisePluginId;
	value.audioDenoiseOptionsJson = _audioDenoiseOptionsJson;
	if (_effectsController) {
		value.videoEffectConfigJson = QString::fromStdString(_effectsController->GetConfigJson());
	}
	const auto cameraId = selectedCameraDeviceId();
	const bool cameraChanged = _videoDevicesReady && !cameraId.isEmpty() && value.cameraDeviceId != cameraId;
	if (_videoDevicesReady) value.cameraDeviceId = cameraId;
	value.microphoneDeviceId = selectedMicrophoneDeviceId();
	value.speakerDeviceId = selectedSpeakerDeviceId();
	if (_videoEncoderCapabilitiesReady) {
		value.cameraVideoCodec = _cameraCodecCombo->currentData().toString();
		value.videoEncoderPreference = _videoEncoderCombo->currentData().toString();
		value.screenShareVideoCodec = _screenShareCodecCombo->currentData().toString();
	}
	value.screenShareResolution = _screenShareResolutionCombo->currentData().toInt();
	value.screenShareFps = _screenShareFpsCombo->currentData().toInt();
	value.receiveResolutionMatch = livekit::ParseVideoResolutionMatch(
		_receiveResolutionMatchCombo->currentData().toString().toStdString());

	if (!_mirrorEnabled || !_mirrorEnabled->isChecked()) {
		value.mirrorMode = OpenMeeting::VideoMirrorMode::Off;
	} else if (_remoteMirror && _remoteMirror->isChecked()) {
		value.mirrorMode = OpenMeeting::VideoMirrorMode::LocalAndRemote;
	} else {
		value.mirrorMode = OpenMeeting::VideoMirrorMode::LocalOnly;
	}

	// Discovery can list a camera without any usable modes. Its placeholder
	// is not an instruction to discard the saved capture dimensions.
	const auto format = selectedVideoFormat();
	if (_videoDevicesReady && ((format.width > 0 && format.height > 0) || cameraChanged)) {
		if (_highDefinition && _highDefinition->isChecked() && format.width > 0 && format.height > 0) {
			value.videoCaptureWidth = format.width;
			value.videoCaptureHeight = format.height;
			value.videoCaptureFps = format.fps;
		} else {
			value.videoCaptureWidth = 0;
			value.videoCaptureHeight = 0;
			value.videoCaptureFps = 0;
		}
	}
	return value;
}

void SettingsDialog::setPreferences(const OpenMeeting::MediaPreferences &value) {
	const auto oldUpdating = _updatingUi;
	_updatingUi = true;
	_generalCamera->setChecked(value.enableVideo);
	if (_cameraCombo && _cameraCombo->count() > 0) {
		if (!_videoDevicesReady) {
			_cameraCombo->setItemData(0, value.cameraDeviceId, kDeviceIdRole);
		} else {
			const auto selected = findData(_cameraCombo, value.cameraDeviceId);
			if (selected >= 0) _cameraCombo->setCurrentIndex(selected);
		}
	}
	_videoCamera->setChecked(value.enableVideo);
	if (_showChannelCameraBtn) {
		_showChannelCameraBtn->setChecked(value.showChannelCameraButton);
	}
	_generalMicrophone->setChecked(value.enableMicrophone);
	_audioMicrophone->setChecked(value.enableMicrophone);
	_generalSpeaker->setChecked(value.enableSpeaker);
	_audioSpeaker->setChecked(value.enableSpeaker);
	_quitOnClose->setChecked(value.quitOnMainWindowClose);
	_showActiveSpeaker->setChecked(value.showActiveSpeaker);
	_showLiveCaptions->setChecked(value.showLiveCaptions);
	if (_copilotPage) {
		_copilotPage->applyTranslationPreferences(value);
	}
	const auto nameDisplayIndex = _participantNameDisplayCombo->findData(static_cast<int>(value.participantNameDisplay));
	_participantNameDisplayCombo->setCurrentIndex(nameDisplayIndex >= 0 ? nameDisplayIndex : 0);
	_stayWhenLocked->setChecked(value.stayInMeetingWhenLocked);
	if (_continuousStatsSampling) {
		_continuousStatsSampling->setChecked(value.enableContinuousStatsSampling);
	}
	if (_screenSharePresentationMode) {
		if (const int index = _screenSharePresentationMode->findData(
				static_cast<int>(value.screenSharePresentationMode));
			index >= 0) {
			_screenSharePresentationMode->setCurrentIndex(index);
		}
	}
	if (_screenShareExcludeSelfWindows) {
		_screenShareExcludeSelfWindows->setChecked(value.screenShareExcludeSelfWindows);
	}
	if (_screenShareShowRegionBorder) {
		_screenShareShowRegionBorder->setChecked(value.screenShareShowRegionBorder);
	}
	if (_screenShareAutoCollapseToolbar) {
		_screenShareAutoCollapseToolbar->setChecked(value.screenShareAutoCollapseToolbar);
	}
	if (_screenShareShowFloatingVideo) {
		_screenShareShowFloatingVideo->setChecked(value.screenShareShowFloatingVideo);
	}
	if (_screenShareFloatingVideoMode) {
		if (const int index = _screenShareFloatingVideoMode->findData(
				static_cast<int>(value.screenShareFloatingVideoMode));
			index >= 0) {
			_screenShareFloatingVideoMode->setCurrentIndex(index);
		}
	}
	updateScreenSharePresentationControls();
	_pushToTalk->setChecked(value.pushToTalkWhenMuted);
	_echoCancellation->setChecked(value.echoCancellation);
	const bool nsEnabled = value.noiseSuppression &&
		value.noiseSuppressionMode != livekit::NoiseSuppressionMode::Off;
	_noiseSuppression->setChecked(nsEnabled);
	if (_noiseSuppressionModeCombo) {
		const auto targetMode = value.noiseSuppressionMode == livekit::NoiseSuppressionMode::Standard
			? livekit::NoiseSuppressionMode::Standard
			: livekit::NoiseSuppressionMode::AiEnhanced;
		const int idx = _noiseSuppressionModeCombo->findData(static_cast<int>(targetMode));
		_noiseSuppressionModeCombo->setCurrentIndex(idx >= 0 ? idx : 1);
	}
	updateNoiseSuppressionControls();
	_audioDenoisePluginId = value.audioDenoisePluginId;
	_audioDenoiseOptionsJson = value.audioDenoiseOptionsJson;
	if (_audioDenoiseSchemaForm && !_audioDenoiseSchemaJson.isEmpty()) {
		if (!_audioDenoiseSchemaForm->hasProperties()) {
			_audioDenoiseSchemaForm->setSchemaJson(_audioDenoiseSchemaJson, _audioDenoiseOptionsJson);
			installAudioDenoiseSchemaEventFilters();
		} else {
			_audioDenoiseSchemaForm->resetToDefaults();
			if (!_audioDenoiseOptionsJson.trimmed().isEmpty()) {
				_audioDenoiseSchemaForm->setValuesJson(_audioDenoiseOptionsJson);
			}
		}
	}
	if (_effectsController) {
		if (!value.videoEffectConfigJson.trimmed().isEmpty()) {
			_effectsController->SetConfigJson(value.videoEffectConfigJson.toStdString());
			auto migrated = _effectsController->GetConfig();
			bool changed = false;
			if (migrated.beauty.enabled && migrated.beauty.IsIdentity()) {
				migrated.beauty.enabled = false;
				changed = true;
			}
			if (migrated.reshape.enabled && migrated.reshape.IsIdentity()) {
				migrated.reshape.enabled = false;
				changed = true;
			}
			if (changed) {
				_effectsController->SetConfig(migrated);
			}
		}
		if (_cameraPreview) {
			_cameraPreview->syncVideoEffectsBackground();
		}
		if (_effectsDialog && _effectsDialog->panel()) {
			_effectsDialog->setE2eeRequired(_session.meetingSecurityPreferences().allMeetingsE2ee);
			_effectsDialog->panel()->setConfig(_effectsController->GetConfig());
			_effectsDialog->panel()->syncCatalogFromPluginHost();
		}
		updateVideoEffectsSummaryUi();
	}
	_autoGainControl->setChecked(value.autoGainControl);
	if (_videoEncoderCombo) {
		const auto selected = findData(_videoEncoderCombo,
			OpenMeeting::normalizeVideoEncoderPreference(value.videoEncoderPreference));
		_videoEncoderCombo->setCurrentIndex(selected >= 0 ? selected : 0);
	}
	syncVideoCodecChoices(value.cameraVideoCodec, value.screenShareVideoCodec);
	selectScreenShareResolution(*_screenShareResolutionCombo, value.screenShareResolution);
	_screenShareFpsCombo->setCurrentIndex(_screenShareFpsCombo->findData(value.screenShareFps));
	updateScreenShareResolutionCeilingUi();
	_receiveResolutionMatchCombo->setCurrentIndex(_receiveResolutionMatchCombo->findData(
		QString::fromLatin1(livekit::VideoResolutionMatchName(value.receiveResolutionMatch))));
	if (_microphoneCombo && _microphoneCombo->count() > 0) {
		if (_microphoneCombo->itemData(0, kDevicePendingRole).toBool()) {
			_microphoneCombo->setItemData(0, value.microphoneDeviceId, kDeviceIdRole);
		} else {
			const auto selected = _microphoneCombo->findData(value.microphoneDeviceId, kDeviceIdRole);
			_microphoneCombo->setCurrentIndex(selected >= 0 ? selected : 0);
		}
	}
	if (_speakerCombo && _speakerCombo->count() > 0) {
		if (_speakerCombo->itemData(0, kDevicePendingRole).toBool()) {
			// Keep the requested endpoint while asynchronous enumeration is pending.
			_speakerCombo->setItemData(0, value.speakerDeviceId, kDeviceIdRole);
		} else {
			const auto selected = _speakerCombo->findData(value.speakerDeviceId, kDeviceIdRole);
			_speakerCombo->setCurrentIndex(selected >= 0 ? selected : 0);
		}
	}

	const auto mirrorEnabled = value.mirrorMode != OpenMeeting::VideoMirrorMode::Off;
	_mirrorEnabled->setChecked(mirrorEnabled);
	_remoteMirror->setChecked(value.mirrorMode == OpenMeeting::VideoMirrorMode::LocalAndRemote);
	_localMirror->setChecked(value.mirrorMode != OpenMeeting::VideoMirrorMode::LocalAndRemote);
	_highDefinition->setChecked(
		value.videoCaptureWidth > 0 && value.videoCaptureHeight > 0);
	if (_videoDevicesReady) rebuildResolutionChoices(value);
	updateMirrorControls();
	updateHighDefinitionControls();
	_updatingUi = oldUpdating;
}

QString SettingsDialog::selectedCameraDeviceId() const {
	if (!_videoDevicesReady) return _session.mediaPreferences().cameraDeviceId;
	return _cameraCombo && _cameraCombo->currentIndex() >= 0
		? _cameraCombo->currentData(kDeviceIdRole).toString()
		: QString();
}

QString SettingsDialog::selectedMicrophoneDeviceId() const {
	return _microphoneCombo && _microphoneCombo->currentIndex() >= 0
		? _microphoneCombo->currentData(kDeviceIdRole).toString()
		: QString();
}

QString SettingsDialog::selectedSpeakerDeviceId() const {
	return _speakerCombo && _speakerCombo->currentIndex() >= 0
		? _speakerCombo->currentData(kDeviceIdRole).toString()
		: QString();
}

QWidget *SettingsDialog::videoPreviewHost() const {
	return _previewHost;
}

void SettingsDialog::showPage(Page page) {
	selectNavigationRow(static_cast<int>(page));
}

SettingsDialog::Page SettingsDialog::currentPage() const {
	const int row = currentNavigationRow();
	if (row >= 0) {
		return static_cast<Page>(row);
	}
	return Page::General;
}

void SettingsDialog::setVideoPreviewWidget(QWidget *previewWidget) {
	if (!_previewHost || !previewWidget) {
		return;
	}
	_usingExternalPreview = true;
	_cameraPreview->stopPreview();
	_cameraPreview->hide();
	previewWidget->setParent(_previewHost);
	previewWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	_previewHost->layout()->addWidget(previewWidget);
	_previewMessage->hide();
}

void SettingsDialog::setMeetingCameraSource(std::shared_ptr<livekit::VideoSource> source) {
	const auto previous = _meetingCameraSource.lock();
	const bool changed = (previous.get() != source.get());
	if (!source && _cameraPreview) _cameraPreview->stopPreview();
	_meetingCameraSource = std::move(source);
	if (changed && !_meetingCameraSource.expired()) {
		requestPreviewIfVisible();
	}
}

void SettingsDialog::refreshDevices() {
	if (_closed) return;
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
	livekit::detail::RequestLinuxVideoEncoderCapabilityRefresh(true);
	applyVideoEncoderCapabilities(livekit::GetVideoEncoderCapabilities());
#endif
	if (!_firstPaintReported) {
		_forceDeviceRefresh = true;
		return;
	}
	startDeviceDiscovery(true);
}

void SettingsDialog::prepareDevicePlaceholders() {
	const auto value = _session.mediaPreferences();
	const auto oldUpdating = _updatingUi;
	_updatingUi = true;
	_videoDevicesReady = false;
	_cameraCombo->clear();
	_cameraCombo->addItem(QCoreApplication::translate("MeetingUI", "Loading cameras..."), value.cameraDeviceId);
	_cameraCombo->setEnabled(false);
	_cameraFormats.clear();
	_resolutionCombo->clear();
	_resolutionCombo->setEnabled(false);
	_highDefinition->setEnabled(false);
	_microphoneCombo->clear();
	_microphoneCombo->addItem(QCoreApplication::translate("MeetingUI", "Testing microphone..."), value.microphoneDeviceId);
	_microphoneCombo->setItemData(0, true, kDevicePendingRole);
	_microphoneCombo->setEnabled(false);
	_speakerCombo->clear();
	_speakerCombo->addItem(QCoreApplication::translate("MeetingUI", "Testing speaker..."), value.speakerDeviceId);
	_speakerCombo->setItemData(0, true, kDevicePendingRole);
	_speakerCombo->setEnabled(false);
	_microphoneTestButton->setEnabled(false);
	_speakerTestButton->setEnabled(false);
	_updatingUi = oldUpdating;
}

void SettingsDialog::startDeviceDiscovery(bool forceRefresh) {
	if (_closed) return;
	if (_cameraCallbacks) _cameraCallbacks->Revoke();
	_cameraRequest.reset();
	prepareDevicePlaceholders();
	_cameraCallbacks = OpenMeeting::QtCallbackGate<SettingsDialog>::Create(this);
	_cameraRequest = _cameraDiscovery->request(
		[gate = _cameraCallbacks](const CameraDeviceDiscovery::Result &result) {
			gate->Post([result](SettingsDialog *dialog) {
				if (!result.succeeded) {
					dialog->_cameraCombo->setItemText(0,
						QCoreApplication::translate("MeetingUI", "Failed to list cameras"));
					return;
				}
				dialog->applyVideoDevices(*result.devices);
				dialog->requestPreviewIfVisible();
			});
		}, forceRefresh);
	_audioTestController->refreshDevices();
}

void SettingsDialog::applyVideoDevices(const CameraDeviceDiscovery::Devices &devices) {
	// Read preferences at delivery time, not when the worker was started.
	const auto value = _session.mediaPreferences();
	const auto oldUpdating = _updatingUi;
	_updatingUi = true;
	_videoDevicesReady = true;
	_cameraCombo->clear();
	_cameraFormats.clear();
	int defaultIndex = -1;
	{
		for (const auto &device : devices) {
			auto deviceId = QString::fromStdString(device.path);
			if (deviceId.isEmpty()) {
				deviceId = QString::fromStdString(device.name);
			}
			_cameraCombo->addItem(displayDeviceName(device.name, device.is_default), deviceId);
			if (device.is_default) {
				defaultIndex = _cameraCombo->count() - 1;
			}

			QVector<VideoFormat> formats;
			// Use the same merged (including inverted) FPS ranges as capture.
			const auto modes = livekit::CameraSourceManager::GetSupportedResolutions(device);
			for (auto it = modes.rbegin(); it != modes.rend(); ++it) {
				formats.push_back({ it->width, it->height, it->max_fps > 0 ? it->max_fps : 30 });
			}
			_cameraFormats.insert(deviceId, formats);
		}
	}

	bool matchedSavedCamera = false;
	if (_cameraCombo->count() == 0) {
		_cameraCombo->addItem(QCoreApplication::translate("MeetingUI", "No camera available"), QString());
		_cameraCombo->setEnabled(false);
		setVideoPreviewMessage(QCoreApplication::translate("MeetingUI", "No camera available"), true);
	} else {
		_cameraCombo->setEnabled(true);
		auto selectedIndex = findData(_cameraCombo, value.cameraDeviceId);
		matchedSavedCamera = (selectedIndex >= 0);
		if (selectedIndex < 0) {
			selectedIndex = defaultIndex >= 0 ? defaultIndex : 0;
		}
		_cameraCombo->setCurrentIndex(selectedIndex);
	}
	_highDefinition->setChecked(value.videoCaptureWidth > 0 && value.videoCaptureHeight > 0);
	rebuildResolutionChoices(value);
	_updatingUi = oldUpdating;

	if (_cameraCombo->isEnabled() && matchedSavedCamera) {
		const auto resolved = preferences();
		if (resolved.cameraDeviceId != value.cameraDeviceId
			|| resolved.videoCaptureWidth != value.videoCaptureWidth
			|| resolved.videoCaptureHeight != value.videoCaptureHeight
			|| (resolved.videoCaptureWidth > 0 && resolved.videoCaptureFps != value.videoCaptureFps)) {
			commitPreferences();
		}
	}
}

void SettingsDialog::rebuildResolutionChoices(
		const OpenMeeting::MediaPreferences &value) {
	const auto oldUpdating = _updatingUi;
	_updatingUi = true;
	_resolutionCombo->clear();
	const auto device = selectedCameraDeviceId();
	const auto formats = _cameraFormats.value(device);
	for (const auto &format : formats) {
		// There is one row per size, but a saved capture rate can be lower
		// than the device maximum. Only new choices use the default 30 fps cap.
		const auto requested = value.cameraDeviceId == device &&
			value.videoCaptureWidth == format.width && value.videoCaptureHeight == format.height &&
			value.videoCaptureFps > 0 ? value.videoCaptureFps : 30;
		const auto fps = (std::min)(format.fps, requested);
		_resolutionCombo->addItem(
			QCoreApplication::translate("MeetingUI", "%1 × %2  ·  %3 fps")
				.arg(format.width)
				.arg(format.height)
				.arg(fps));
		const auto index = _resolutionCombo->count() - 1;
		_resolutionCombo->setItemData(index, format.width, kWidthRole);
		_resolutionCombo->setItemData(index, format.height, kHeightRole);
		_resolutionCombo->setItemData(index, fps, kFpsRole);
	}

	if (formats.isEmpty()) {
		_resolutionCombo->addItem(QCoreApplication::translate("MeetingUI", "No resolution modes available"));
		_resolutionCombo->setEnabled(false);
		_highDefinition->setEnabled(false);
	} else {
		_highDefinition->setEnabled(true);
		auto selected = -1;
		if (value.videoCaptureWidth > 0 && value.videoCaptureHeight > 0) {
			for (auto i = 0; i != formats.size(); ++i) {
				if (formats[i].width == value.videoCaptureWidth
					&& formats[i].height == value.videoCaptureHeight) {
					selected = i;
					break;
				}
			}
		}
		_resolutionCombo->setCurrentIndex(selected >= 0 ? selected : defaultFormatIndex(formats));
		_resolutionCombo->setEnabled(_highDefinition->isChecked());
	}
	_updatingUi = oldUpdating;
}

int SettingsDialog::defaultFormatIndex(const QVector<VideoFormat> &formats) const {
	std::vector<livekit::CameraResolution> modes;
	modes.reserve(formats.size());
	for (const auto &format : formats) {
		modes.push_back({format.width, format.height, format.fps});
	}
	const auto automatic = livekit::CameraSourceManager::SelectDefaultResolution(modes);
	if (!automatic) return -1;
	for (auto i = 0; i != formats.size(); ++i) {
		if (formats[i].width == automatic->width && formats[i].height == automatic->height) return i;
	}
	return -1;
}

SettingsDialog::VideoFormat SettingsDialog::selectedVideoFormat() const {
	if (!_resolutionCombo || _resolutionCombo->currentIndex() < 0) {
		return {};
	}
	return {
		_resolutionCombo->currentData(kWidthRole).toInt(),
		_resolutionCombo->currentData(kHeightRole).toInt(),
		_resolutionCombo->currentData(kFpsRole).toInt(),
	};
}

void SettingsDialog::syncJoinPreferenceControls(QCheckBox *source) {
	const auto oldUpdating = _updatingUi;
	_updatingUi = true;
	if (source == _generalCamera || source == _videoCamera) {
		_generalCamera->setChecked(source->isChecked());
		_videoCamera->setChecked(source->isChecked());
	} else if (source == _generalMicrophone || source == _audioMicrophone) {
		_generalMicrophone->setChecked(source->isChecked());
		_audioMicrophone->setChecked(source->isChecked());
	} else if (source == _generalSpeaker || source == _audioSpeaker) {
		_generalSpeaker->setChecked(source->isChecked());
		_audioSpeaker->setChecked(source->isChecked());
	}
	_updatingUi = oldUpdating;
}

void SettingsDialog::updateMirrorControls() {
	const auto enabled = _mirrorEnabled && _mirrorEnabled->isChecked();
	_localMirror->setEnabled(enabled);
	_remoteMirror->setEnabled(enabled);
	if (enabled && !_localMirror->isChecked() && !_remoteMirror->isChecked()) {
		_localMirror->setChecked(true);
	}
	if (_cameraPreview) {
		_cameraPreview->setMirrored(enabled);
	}
}

void SettingsDialog::updateHighDefinitionControls() {
	_resolutionCombo->setEnabled(
		_highDefinition->isEnabled() && _highDefinition->isChecked()
		&& !_cameraFormats.value(selectedCameraDeviceId()).isEmpty());
}

void SettingsDialog::updateVideoEffectsSummaryUi() {
	if (!_effectsSummaryLabel) {
		return;
	}
	if (!_effectsController || !_effectsController->GetConfig().HasAnyActiveEffect()) {
		_effectsSummaryLabel->clear();
		_effectsSummaryLabel->hide();
		if (_openEffectsDialogBtn) {
			_openEffectsDialogBtn->setToolTip(
				QCoreApplication::translate("MeetingUI", "Beauty & Video Effects"));
		}
		return;
	}
	const auto cfg = _effectsController->GetConfig();
	QStringList activeParts;
	if (cfg.beauty.enabled && !cfg.beauty.IsIdentity()) {
		activeParts.push_back(QCoreApplication::translate("MeetingUI", "Skin Beauty"));
	}
	if (cfg.reshape.enabled && !cfg.reshape.IsIdentity()) {
		activeParts.push_back(QCoreApplication::translate("MeetingUI", "Facial Reshape"));
	}
	if (cfg.virtual_background.mode == cohavora::plugin::VirtualBackgroundMode::Blur) {
		activeParts.push_back(QCoreApplication::translate("MeetingUI", "Background Blur"));
	} else if (cfg.virtual_background.mode == cohavora::plugin::VirtualBackgroundMode::Image) {
		activeParts.push_back(QCoreApplication::translate("MeetingUI", "Virtual Background"));
	}
	if (cfg.IsExternalPluginActive()) {
		activeParts.push_back(QCoreApplication::translate("MeetingUI", "Effect Plugin"));
	}
	const QString summaryText = QCoreApplication::translate("MeetingUI", "Active: %1")
		.arg(activeParts.join(QStringLiteral(" · ")));
	_effectsSummaryLabel->setText(summaryText);
	_effectsSummaryLabel->show();
	if (_openEffectsDialogBtn) {
		_openEffectsDialogBtn->setToolTip(summaryText);
	}
}

void SettingsDialog::openVideoEffectsDialog() {
	if (!_effectsController) {
		_effectsController = std::make_shared<cohavora::plugin::VideoEffectController>();
		if (_cameraPreview) {
			_cameraPreview->setVideoEffectController(_effectsController);
		}
	}

	const auto syncEffectsPipeline = [this](VideoEffectsDialog *dlg) {
		if (!dlg) {
			return;
		}
		if (_cameraPreview) {
			dlg->setExternalPipeline(_cameraPreview->videoEffectPipeline());
		}
	};

	if (_effectsDialog) {
		_effectsDialog->setE2eeRequired(_session.meetingSecurityPreferences().allMeetingsE2ee);
		if (_effectsDialog->panel()) {
			_effectsDialog->panel()->syncCatalogFromPluginHost();
		}
		syncEffectsPipeline(_effectsDialog);
		_effectsDialog->show();
		_effectsDialog->raise();
		_effectsDialog->activateWindow();
		return;
	}

	auto *dlg = new VideoEffectsDialog(_effectsController, this);
	dlg->setAttribute(Qt::WA_DeleteOnClose, true);
	dlg->setE2eeRequired(_session.meetingSecurityPreferences().allMeetingsE2ee);
	_effectsDialog = dlg;

	connect(dlg, &VideoEffectsDialog::configJsonChanged, this, [this](const QString &) {
		if (_cameraPreview) {
			_cameraPreview->syncVideoEffectsBackground();
		}
		updateVideoEffectsSummaryUi();
		if (!_updatingUi) {
			commitPreferences();
		}
	});
	connect(dlg, &VideoEffectsDialog::audioDenoiseModeChanged, this,
		[this](VideoEffectsPanelWidget::AudioDenoiseUiMode uiMode, const QString &pluginId) {
			const QString effectivePluginId =
				(uiMode == VideoEffectsPanelWidget::AudioDenoiseUiMode::Plugin)
					? pluginId.trimmed()
					: QString();
			const auto resolvedMode =
				VideoEffectsPanelWidget::ResolveNoiseSuppressionMode(uiMode, effectivePluginId);
			_audioDenoisePluginId = effectivePluginId;
			{
				QScopedValueRollback<bool> guard(_updatingUi, true);
				if (_noiseSuppression) {
					_noiseSuppression->setChecked(resolvedMode != livekit::NoiseSuppressionMode::Off);
				}
				if (_noiseSuppressionModeCombo && resolvedMode != livekit::NoiseSuppressionMode::Off) {
					const int idx = _noiseSuppressionModeCombo->findData(static_cast<int>(resolvedMode));
					if (idx >= 0) {
						_noiseSuppressionModeCombo->setCurrentIndex(idx);
					}
				}
			}
			updateNoiseSuppressionControls();
			if (!_updatingUi) {
				commitPreferences();
			}
		});
	connect(dlg, &VideoEffectsDialog::importChvpackRequested, this, [this, dlg = QPointer<VideoEffectsDialog>(dlg)](const QString &filePath) {
		if (filePath.trimmed().isEmpty() || !dlg || dlg->isImportInProgress()) {
			return;
		}
		const bool e2eeReq = _session.meetingSecurityPreferences().allMeetingsE2ee;
		const std::string utf8Path = filePath.toStdString();
		dlg->setImportInProgress(true);
		dlg->showStatusFeedback(
			QCoreApplication::translate("MeetingUI", "Importing model pack..."),
			false);
		QThreadPool::globalInstance()->start([dlg, utf8Path, e2eeReq]() {
			cohavora::plugin::PluginHost::Instance().RegisterBuiltinPlugins();
			std::string packId;
			std::string errCode;
			const auto rc = cohavora::plugin::ModelPackManager::Instance().ImportPack(
				utf8Path, e2eeReq, &packId, &errCode);
			QCoreApplication *app = QCoreApplication::instance();
			if (!app) {
				return;
			}
			const QString qPackId = QString::fromStdString(packId);
			const QString qErrCode = QString::fromStdString(errCode);
			QMetaObject::invokeMethod(
				app,
				[dlg, rc, qPackId, qErrCode]() {
					if (!dlg) {
						return;
					}
					dlg->setImportInProgress(false);
					if (rc == COHAVORA_PLUGIN_OK) {
						dlg->showStatusFeedback(
							QCoreApplication::translate("MeetingUI", "Imported model pack: %1")
								.arg(qPackId),
							false);
					} else {
						dlg->showStatusFeedback(
							rc == COHAVORA_PLUGIN_E2EE_BLOCKED
								? QCoreApplication::translate("MeetingUI", "Unsigned pack blocked by E2EE policy")
								: QCoreApplication::translate("MeetingUI", "Model pack import failed: %1")
									.arg(qErrCode),
							true);
					}
					if (dlg->panel()) {
						dlg->panel()->syncCatalogFromPluginHost();
					}
				},
				Qt::QueuedConnection);
		});
	});
	connect(dlg, &VideoEffectsDialog::pluginActivationRequested, this, [this, dlg = QPointer<VideoEffectsDialog>(dlg)](const QString &pluginId, bool active) {
		const bool e2eeReq = _session.meetingSecurityPreferences().allMeetingsE2ee;
		const auto rc = cohavora::plugin::PluginHost::Instance().SetPluginActive(
			pluginId.toStdString(), active, e2eeReq);
		if (dlg) {
			if (rc == COHAVORA_PLUGIN_E2EE_BLOCKED) {
				dlg->showStatusFeedback(
					QCoreApplication::translate("MeetingUI", "Unsigned external plugin blocked by E2EE policy"),
					true);
			}
			if (dlg->panel()) {
				dlg->panel()->syncCatalogFromPluginHost();
			}
		}
		updateVideoEffectsSummaryUi();
		if (!_updatingUi) {
			commitPreferences();
		}
	});
	connect(dlg, &VideoEffectsDialog::catalogRefreshRequested, this, [dlg = QPointer<VideoEffectsDialog>(dlg)]() {
		if (dlg && dlg->panel()) {
			dlg->panel()->syncCatalogFromPluginHost();
		}
	});

	syncEffectsPipeline(dlg);
	dlg->show();
	dlg->raise();
	dlg->activateWindow();
}

void SettingsDialog::commitPreferences(bool screenShareResolutionChosen) {
	if (_updatingUi) {
		return;
	}
	auto value = preferences();
	const auto savedResolution = _session.mediaPreferences().screenShareResolution;
	if (!screenShareResolutionChosen &&
		showingScreenShareResolutionFallback(*_screenShareResolutionCombo, savedResolution)) {
		value.screenShareResolution = savedResolution;
	}
	const auto oldUpdating = _updatingUi;
	_updatingUi = true;
	_session.setMediaPreferences(value);
	_updatingUi = oldUpdating;
	emit preferencesEdited(value);
}

void SettingsDialog::emitCameraSelection() {
	const auto value = preferences();
	emit cameraSelectionChanged(
		value.cameraDeviceId,
		value.videoCaptureWidth,
		value.videoCaptureHeight,
		value.videoCaptureFps);
}

void SettingsDialog::requestPreviewIfVisible() {
	if (_closed || !_videoDevicesReady || !isVisible()
		|| !_pages || _pages->currentIndex() != static_cast<int>(Page::Video)) {
		return;
	}
	if (const auto source = _meetingCameraSource.lock()) {
		_previewMessage->hide();
		_cameraPreview->show();
		_cameraPreview->followMeetingCamera(source);
		return;
	}
	const auto value = preferences();
	if (value.cameraDeviceId.isEmpty()) {
		if (!_usingExternalPreview) {
			_session.recordDeviceObservation(cohavora::media::PrejoinDevice::Camera, {},
				cohavora::media::DeviceCheckStatus::Failed);
		}
		_cameraPreview->stopPreview();
		setVideoPreviewMessage(QCoreApplication::translate("MeetingUI", "No camera available"), true);
		return;
	}
	auto format = selectedVideoFormat();
	if (!_highDefinition->isChecked()) {
		// The disabled row retains the last manual selection. Preview the
		// automatic capture mode without replacing that selection or saving it.
		const auto formats = _cameraFormats.value(value.cameraDeviceId);
		format = formats.value(defaultFormatIndex(formats));
		format.fps = (std::min)(30, format.fps);
	}
	if (!_usingExternalPreview) {
		_session.recordDeviceObservation(cohavora::media::PrejoinDevice::Camera, {});
		_previewMessage->hide();
		_cameraPreview->show();
		_cameraPreview->startPreview(
			value.cameraDeviceId,
			format.width,
			format.height,
			format.fps);
	}
	emit cameraPreviewRequested(
		value.cameraDeviceId,
		format.width,
		format.height,
		format.fps);
}

void SettingsDialog::setMicrophoneLevel(float normalizedLevel) {
	if (!_microphoneLevel) {
		return;
	}
	const auto level = std::clamp(normalizedLevel, 0.0f, 1.0f);
	_microphoneLevel->setValue(static_cast<int>(std::lround(level * 100.0f)));
}

void SettingsDialog::setMicrophoneTestActive(bool active) {
	_microphoneTestActive = active;
	if (!_microphoneTestButton) {
		return;
	}
	const QSignalBlocker blocker(_microphoneTestButton);
	_microphoneTestButton->setChecked(active);
	_microphoneTestButton->setText(
		active ? QCoreApplication::translate("MeetingUI", "Stop Test") : QCoreApplication::translate("MeetingUI", "Test Microphone"));
	if (active) {
		_microphoneLevel->setRange(0, 0);
		_microphoneLevel->setAccessibleDescription(
			QCoreApplication::translate("MeetingUI", "Waiting for microphone samples"));
	} else {
		_microphoneLevel->setRange(0, 100);
		_microphoneLevel->setAccessibleDescription({});
		setMicrophoneLevel(0.0f);
	}
}

void SettingsDialog::setSpeakerTestActive(bool active) {
	_speakerTestActive = active;
	if (!_speakerTestButton) {
		return;
	}
	_speakerTestButton->setEnabled(!active && _speakerCombo->isEnabled());
	_speakerTestButton->setText(
		active ? QCoreApplication::translate("MeetingUI", "Playing") : QCoreApplication::translate("MeetingUI", "Test Speaker"));
}

void SettingsDialog::setVideoPreviewMessage(const QString &message, bool error) {
	if (!_previewMessage) {
		return;
	}
	_previewMessage->setText(message);
	setLegacyVariantAndSemantic(
		_previewMessage,
		error ? "settings-dialog-previewmessage-active" : "settings-dialog-previewmessage-normal",
		error ? Style::SemanticState::Danger : Style::SemanticState::Muted);
	_previewMessage->setVisible(true);
	if (!_usingExternalPreview) {
		_cameraPreview->setVisible(false);
	}
}

void SettingsDialog::retranslateUi() {
	if (!_pages || _retranslating) {
		return;
	}
	Window::AppDialog::retranslateUi();
	const QScopedValueRollback<bool> retranslateGuard(_retranslating, true);
	const QScopedValueRollback<bool> updateGuard(_updatingUi, true);

	setDialogTitle(QCoreApplication::translate("MeetingUI", "Settings"));
	if (_sidebarTitleLabel) {
		_sidebarTitleLabel->setText(QCoreApplication::translate("MeetingUI", "Settings"));
	}
	if (_searchEdit) {
		_searchEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Search settings..."));
	}
	if (_navigation) {
		_navigation->setAccessibleName(QCoreApplication::translate("MeetingUI", "Settings sections"));
	}
	if (_closeButton) {
		const QString closeTip = QCoreApplication::translate("MeetingUI", "Close");
		_closeButton->setToolTip(closeTip);
		_closeButton->setAccessibleName(closeTip);
	}
	if (_navigationModel) {
		_navigationModel->setLabels({
			QCoreApplication::translate("MeetingUI", "General"),
			QCoreApplication::translate("MeetingUI", "Video"),
			QCoreApplication::translate("MeetingUI", "Audio"),
			QCoreApplication::translate("MeetingUI", "Security"),
			QCoreApplication::translate("MeetingUI", "Copilot"),
			QCoreApplication::translate("MeetingUI", "About"),
		});
		filterNavigation(_searchEdit ? _searchEdit->text() : QString());
		syncNavigationHeader();
	}

	for (const auto &binding : _textBindings) {
		if (!binding.widget || !binding.key) {
			continue;
		}
		const QString translated = QCoreApplication::translate("MeetingUI", binding.key);
		if (auto *lbl = qobject_cast<QLabel *>(binding.widget)) {
			lbl->setText(translated);
		} else if (auto *btn = qobject_cast<QAbstractButton *>(binding.widget)) {
			btn->setText(translated);
		}
	}

	const std::array<QString, 4> themeLabels = {
		QCoreApplication::translate("MeetingUI", "System"),
		QCoreApplication::translate("MeetingUI", "Light"),
		QCoreApplication::translate("MeetingUI", "Dark"),
		QCoreApplication::translate("MeetingUI", "Teal"),
	};
	for (size_t i = 0; i < _themeSwatchButtons.size(); ++i) {
		if (auto *btn = _themeSwatchButtons[i]) {
			btn->setText(themeLabels[i]);
		}
	}
	if (_workspaceModeDescLabel) {
		_workspaceModeDescLabel->setText(QCoreApplication::translate(
			"MeetingUI",
			"Choose between traditional scheduled/instant meetings and persistent community servers with drop-in voice channels."));
	}
	if (_workspaceMeetingModeBtn) {
		const QString title = QCoreApplication::translate("MeetingUI", "Meeting Mode");
		const QString desc = QCoreApplication::translate(
			"MeetingUI",
			"Traditional meeting mode: join by meeting ID, scheduled calendar, and full-screen meeting room.");
		_workspaceMeetingModeBtn->setText(title);
		_workspaceMeetingModeBtn->setAccessibleName(title);
		_workspaceMeetingModeBtn->setAccessibleDescription(desc);
		_workspaceMeetingModeBtn->setToolTip(desc);
	}
	if (_workspaceChannelModeBtn) {
		const QString title = QCoreApplication::translate("MeetingUI", "Channel Mode");
		const QString desc = QCoreApplication::translate(
			"MeetingUI",
			"Community channel mode: persistent servers, drop-in voice channels, text chat, and screen sharing.");
		_workspaceChannelModeBtn->setText(title);
		_workspaceChannelModeBtn->setAccessibleName(title);
		_workspaceChannelModeBtn->setAccessibleDescription(desc);
		_workspaceChannelModeBtn->setToolTip(desc);
	}
	if (_workspaceModeRestartBtn) {
		_workspaceModeRestartBtn->setAccessibleDescription(
			QCoreApplication::translate("MeetingUI", "Restart Cohavora now to apply the selected workspace mode."));
	}
	syncWorkspaceModeControls();
	updateVideoEffectsSummaryUi();
	if (_visualEffectCombo) {
		const QSignalBlocker blocker(_visualEffectCombo);
		_visualEffectCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Background effects"));
		for (int i = 0; i < _visualEffectCombo->count(); ++i) {
			const QString id = _visualEffectCombo->itemData(i).toString();
			if (id == QStringLiteral("off") || id == QStringLiteral("simple")) {
				_visualEffectCombo->setItemText(i, QCoreApplication::translate("MeetingUI", "Simple"));
			} else if (id == QStringLiteral("nebula")) {
				_visualEffectCombo->setItemText(i, QCoreApplication::translate("MeetingUI", "Nebula"));
			} else if (id == QStringLiteral("tide")) {
				_visualEffectCombo->setItemText(i, QCoreApplication::translate("MeetingUI", "Tide"));
			} else if (id == QStringLiteral("aurora")) {
				_visualEffectCombo->setItemText(i, QCoreApplication::translate("MeetingUI", "Aurora"));
			} else if (id == QStringLiteral("orbit")) {
				_visualEffectCombo->setItemText(i, QCoreApplication::translate("MeetingUI", "Orbit"));
			} else if (id == QStringLiteral("bokeh")) {
				_visualEffectCombo->setItemText(i, QCoreApplication::translate("MeetingUI", "Bokeh"));
			} else if (id == QStringLiteral("contours")) {
				_visualEffectCombo->setItemText(i, QCoreApplication::translate("MeetingUI", "Contours"));
			} else if (id == QStringLiteral("custom")) {
				_visualEffectCombo->setItemText(i, QCoreApplication::translate("MeetingUI", "Custom"));
			}
		}
	}
	if (_themeGalleryModel) {
		_themeGalleryModel->rebuild();
	}
	if (_themeGalleryView && _themeGalleryModel) {
		_themeGalleryView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Theme gallery"));
		_themeGalleryView->setAccessibleDescription(QCoreApplication::translate(
			"MeetingUI", "Choose a built-in ambient visual effect or custom theme package"));
		const int row = _themeGalleryModel->rowForMode(AppTheme::visualMode());
		const QModelIndex idx = _themeGalleryModel->index(row, 0);
		if (auto *sel = _themeGalleryView->selectionModel()) {
			const QSignalBlocker blocker(sel);
			if (idx.isValid()) {
				sel->setCurrentIndex(idx, QItemSelectionModel::ClearAndSelect);
			}
		}
	}
	if (_crashFallbackLabel) {
		_crashFallbackLabel->setText(QCoreApplication::translate(
			"MeetingUI",
			"A custom theme caused an unexpected exit on the previous launch and was safely reset to Nebula."));
	}
	if (_crashFallbackDismissBtn) {
		_crashFallbackDismissBtn->setText(QCoreApplication::translate("MeetingUI", "Acknowledge"));
		_crashFallbackDismissBtn->setAccessibleName(_crashFallbackDismissBtn->text());
	}
	if (_importThemeBtn) {
		_importThemeBtn->setText(QCoreApplication::translate("MeetingUI", "Import Theme..."));
		_importThemeBtn->setAccessibleName(_importThemeBtn->text());
		_importThemeBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Import .cohatheme or .json theme package"));
	}
	if (_pasteShareCodeBtn) {
		_pasteShareCodeBtn->setText(QCoreApplication::translate("MeetingUI", "Share Code..."));
		_pasteShareCodeBtn->setAccessibleName(_pasteShareCodeBtn->text());
		_pasteShareCodeBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Paste a cohatheme1: share code"));
	}
	if (_wallpaperToggleBtn) {
		_wallpaperToggleBtn->setText(QCoreApplication::translate("MeetingUI", "Local Wallpaper..."));
		_wallpaperToggleBtn->setAccessibleName(_wallpaperToggleBtn->text());
	}
	if (_clearCustomThemeBtn) {
		_clearCustomThemeBtn->setText(QCoreApplication::translate("MeetingUI", "Clear Custom"));
		_clearCustomThemeBtn->setAccessibleName(_clearCustomThemeBtn->text());
	}
	if (_shareCodeEdit) {
		_shareCodeEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Theme share code"));
	}
	if (_applyShareCodeBtn) {
		_applyShareCodeBtn->setText(QCoreApplication::translate("MeetingUI", "Apply"));
		_applyShareCodeBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Apply share code"));
	}
	if (_wallpaperTitleLabel) {
		_wallpaperTitleLabel->setText(QCoreApplication::translate("MeetingUI", "Local Wallpaper"));
	}
	if (_wallpaperPathEdit) {
		_wallpaperPathEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Wallpaper image path"));
		_wallpaperPathEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Choose PNG, JPG, or WebP image..."));
	}
	if (_wallpaperBrowseBtn) {
		_wallpaperBrowseBtn->setText(QCoreApplication::translate("MeetingUI", "Choose Image..."));
		_wallpaperBrowseBtn->setAccessibleName(_wallpaperBrowseBtn->text());
	}
	if (_wallpaperBlurLabel) {
		_wallpaperBlurLabel->setText(QCoreApplication::translate("MeetingUI", "Blur Radius"));
	}
	if (_wallpaperBlurSlider && _wallpaperBlurLabel) {
		_wallpaperBlurSlider->setAccessibleName(_wallpaperBlurLabel->text());
	}
	if (_wallpaperBrightnessLabel) {
		_wallpaperBrightnessLabel->setText(QCoreApplication::translate("MeetingUI", "Brightness"));
	}
	if (_wallpaperBrightnessSlider && _wallpaperBrightnessLabel) {
		_wallpaperBrightnessSlider->setAccessibleName(_wallpaperBrightnessLabel->text());
	}
	if (_wallpaperOverlayLabel) {
		_wallpaperOverlayLabel->setText(QCoreApplication::translate("MeetingUI", "Overlay Effect"));
	}
	if (_wallpaperOverlayCombo && _wallpaperOverlayLabel) {
		const QSignalBlocker blocker(_wallpaperOverlayCombo);
		_wallpaperOverlayCombo->setAccessibleName(_wallpaperOverlayLabel->text());
		if (_wallpaperOverlayCombo->count() >= 7) {
			_wallpaperOverlayCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "None"));
			_wallpaperOverlayCombo->setItemText(1, QCoreApplication::translate("MeetingUI", "Tide"));
			_wallpaperOverlayCombo->setItemText(2, QCoreApplication::translate("MeetingUI", "Nebula"));
			_wallpaperOverlayCombo->setItemText(3, QCoreApplication::translate("MeetingUI", "Aurora"));
			_wallpaperOverlayCombo->setItemText(4, QCoreApplication::translate("MeetingUI", "Orbit"));
			_wallpaperOverlayCombo->setItemText(5, QCoreApplication::translate("MeetingUI", "Bokeh"));
			_wallpaperOverlayCombo->setItemText(6, QCoreApplication::translate("MeetingUI", "Contours"));
		}
	}
	if (_wallpaperRepelCheck) {
		_wallpaperRepelCheck->setText(QCoreApplication::translate("MeetingUI", "Pointer repel"));
		_wallpaperRepelCheck->setAccessibleName(_wallpaperRepelCheck->text());
	}
	if (_applyWallpaperBtn) {
		_applyWallpaperBtn->setText(QCoreApplication::translate("MeetingUI", "Apply Wallpaper"));
		_applyWallpaperBtn->setAccessibleName(_applyWallpaperBtn->text());
	}
	if (_panelOpacityLabel) {
		_panelOpacityLabel->setText(QCoreApplication::translate("MeetingUI", "Panel Opacity"));
	}
	if (_panelOpacitySlider && _panelOpacityLabel) {
		_panelOpacitySlider->setAccessibleName(_panelOpacityLabel->text());
	}
	if (_languageCombo) {
		const QSignalBlocker blocker(_languageCombo);
		_languageCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Language"));
		if (_languageCombo->count() >= 1) {
			_languageCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Follow system"));
		}
		_languageCombo->setCurrentIndex(_languageCombo->findData(
			AppTranslation::languageId(AppTranslation::selectedLanguage())));
	}

	const QString immediateChangeHint = QCoreApplication::translate(
		"MeetingUI", "Changes apply immediately and are saved for the next launch.");
	if (auto *icon = findChild<QToolButton *>(QStringLiteral("settingsVisualEffectHintIcon"))) {
		icon->setAccessibleName(QCoreApplication::translate("MeetingUI", "Background effects"));
		setHintIcon(icon, QCoreApplication::translate("MeetingUI", "Background effects follow the theme and use fewer resources during meetings. Changes apply immediately."));
	}
	if (auto *icon = findChild<QToolButton *>(QStringLiteral("settingsLanguageHintIcon"))) {
		icon->setAccessibleName(QCoreApplication::translate("MeetingUI", "Language"));
		setHintIcon(icon, immediateChangeHint);
	}

	if (_participantNameDisplayCombo) {
		const QSignalBlocker blocker(_participantNameDisplayCombo);
		const QString nameTitle = QCoreApplication::translate("MeetingUI", "Participant names in meetings");
		const QString nameHint = QCoreApplication::translate("MeetingUI",
			"Auto shows names when the participant window's width × height is greater than 250000; otherwise, names appear on hover.");
		_participantNameDisplayCombo->setAccessibleName(nameTitle);
		_participantNameDisplayCombo->setAccessibleDescription(nameHint);
		if (_participantNameDisplayCombo->count() >= 3) {
			_participantNameDisplayCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Auto (default)"));
			_participantNameDisplayCombo->setItemText(1, QCoreApplication::translate("MeetingUI", "Always show"));
			_participantNameDisplayCombo->setItemText(2, QCoreApplication::translate("MeetingUI", "Show on hover"));
		}
		if (auto *icon = findChild<QToolButton *>(QStringLiteral("settingsParticipantNameDisplayHintIcon"))) {
			icon->setAccessibleName(nameTitle);
			setHintIcon(icon, nameHint);
		}
	}

	if (_continuousStatsSampling) {
		const QString statsHint = QCoreApplication::translate("MeetingUI",
			"Disabled by default to reduce periodic stats polling and track parsing overhead. Enable to populate real-time network and media stats in the telemetry panel.");
		_continuousStatsSampling->setAccessibleDescription(statsHint);
		if (auto *icon = findChild<QToolButton *>(QStringLiteral("settingsContinuousStatsSamplingHintIcon"))) {
			icon->setAccessibleName(_continuousStatsSampling->text());
			setHintIcon(icon, statsHint);
		}
	}

	if (_inMeetingVisualEffects) {
		const QString effectsHint = QCoreApplication::translate("MeetingUI",
			"Render theme background effects on the meeting top bar, bottom toolbar, and sidebars (excludes the video canvas). Disable to reduce GPU/CPU usage during meetings.");
		_inMeetingVisualEffects->setAccessibleDescription(effectsHint);
		if (auto *icon = findChild<QToolButton *>(QStringLiteral("settingsInMeetingVisualEffectsHintIcon"))) {
			icon->setAccessibleName(_inMeetingVisualEffects->text());
			setHintIcon(icon, effectsHint);
		}
	}

	if (_screenSharePresentationMode) {
		const QSignalBlocker blocker(_screenSharePresentationMode);
		const QString shareModeTitle = QCoreApplication::translate("MeetingUI", "Display Mode");
		const QString shareModeHint = QCoreApplication::translate("MeetingUI",
			"Smart minimizes the meeting window only when sharing the screen it resides on; dual-monitor sharing keeps the main window visible.");
		_screenSharePresentationMode->setAccessibleName(shareModeTitle);
		_screenSharePresentationMode->setAccessibleDescription(shareModeHint);
		if (_screenSharePresentationMode->count() >= 3) {
			_screenSharePresentationMode->setItemText(0, QCoreApplication::translate("MeetingUI", "Smart (Minimize on Shared Monitor)"));
			_screenSharePresentationMode->setItemText(1, QCoreApplication::translate("MeetingUI", "Always Minimize & Float Controls"));
			_screenSharePresentationMode->setItemText(2, QCoreApplication::translate("MeetingUI", "Keep Main Window"));
		}
		if (auto *icon = findChild<QToolButton *>(QStringLiteral("settingsScreenShareModeHintIcon"))) {
			icon->setAccessibleName(shareModeTitle);
			setHintIcon(icon, shareModeHint);
		}
	}

	if (_screenShareExcludeSelfWindows) {
		const QString excludeHint = QCoreApplication::translate("MeetingUI",
			"Keeps Cohavora meeting windows, floating toolbars, member video strips, and side panels invisible to remote viewers while keeping screen annotations visible.");
		_screenShareExcludeSelfWindows->setAccessibleDescription(excludeHint);
		if (auto *icon = findChild<QToolButton *>(QStringLiteral("settingsScreenShareExcludeHintIcon"))) {
			icon->setAccessibleName(_screenShareExcludeSelfWindows->text());
			setHintIcon(icon, excludeHint);
		}
	}

	if (_screenShareShowRegionBorder) {
		const QString borderHint = QCoreApplication::translate("MeetingUI",
			"Highlights the shared region with a green border while active and an orange border when paused.");
		_screenShareShowRegionBorder->setAccessibleDescription(borderHint);
		if (auto *icon = findChild<QToolButton *>(QStringLiteral("settingsScreenShareBorderHintIcon"))) {
			icon->setAccessibleName(_screenShareShowRegionBorder->text());
			setHintIcon(icon, borderHint);
		}
	}

	if (_screenShareFloatingVideoMode) {
		const QSignalBlocker blocker(_screenShareFloatingVideoMode);
		_screenShareFloatingVideoMode->setAccessibleName(QCoreApplication::translate("MeetingUI", "Floating Video View"));
		if (_screenShareFloatingVideoMode->count() >= 3) {
			_screenShareFloatingVideoMode->setItemText(0, QCoreApplication::translate("MeetingUI", "Thumbnail Strip"));
			_screenShareFloatingVideoMode->setItemText(1, QCoreApplication::translate("MeetingUI", "Active Speaker Only"));
			_screenShareFloatingVideoMode->setItemText(2, QCoreApplication::translate("MeetingUI", "Hidden"));
		}
	}
	updateScreenSharePresentationControls();

	// Video page
	if (_cameraCombo) {
		_cameraCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Camera"));
	}
	if (_speakerCombo) {
		_speakerCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Speaker"));
	}
	if (_microphoneCombo) {
		_microphoneCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Microphone"));
	}
	if (_resolutionCombo && _highDefinition) {
		_resolutionCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Camera resolution"));
		const QString resHint = QCoreApplication::translate(
			"MeetingUI", "Selects the device mode closest to 1920 × 1080 by default. Devices below 1080p use their highest available resolution.");
		_resolutionCombo->setAccessibleDescription(resHint);
		if (auto *icon = findChild<QToolButton *>(QStringLiteral("settingsResolutionHintIcon"))) {
			icon->setAccessibleName(_highDefinition->text());
			setHintIcon(icon, resHint);
		}
	}
	if (_cameraCombo && _cameraCombo->count() > 0) {
		if (!_videoDevicesReady) {
			_cameraCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Loading cameras..."));
		} else if (!_cameraCombo->isEnabled()) {
			_cameraCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "No camera available"));
		}
	}
	if (_videoDevicesReady) {
		rebuildResolutionChoices(_session.mediaPreferences());
	}
	if (_cameraCodecCombo) {
		_cameraCodecCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Camera codec"));
	}
	if (_screenShareCodecCombo) {
		_screenShareCodecCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Screen share codec"));
	}
	if (_videoEncoderCombo) {
		_videoEncoderCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Video encoder"));
	}
	if (_videoEncoderCapabilities) {
		_videoCodecChoicesDirty = true;
		const auto capsCopy = *_videoEncoderCapabilities;
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
		_videoEncoderCapabilities.reset();
#endif
		applyVideoEncoderCapabilities(capsCopy);
	} else {
		if (_videoEncoderCombo && _videoEncoderCombo->count() >= 2) {
			const QSignalBlocker blocker(_videoEncoderCombo);
			_videoEncoderCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Auto (prefer hardware)"));
			_videoEncoderCombo->setItemText(1, QCoreApplication::translate("MeetingUI", "Software"));
		}
		if (_cameraCodecCombo) {
			const QSignalBlocker blocker(_cameraCodecCombo);
			populateVideoCodecChoices(_cameraCodecCombo, false);
		}
		if (_screenShareCodecCombo) {
			const QSignalBlocker blocker(_screenShareCodecCombo);
			populateVideoCodecChoices(_screenShareCodecCombo, false, nullptr, true);
		}
	}
	if (_screenShareResolutionCombo) {
		const QSignalBlocker blocker(_screenShareResolutionCombo);
		const auto savedResolution = _session.mediaPreferences().screenShareResolution;
		const int currentRes = _screenShareResolutionCombo->currentData().isValid() &&
			!showingScreenShareResolutionFallback(*_screenShareResolutionCombo, savedResolution)
			? _screenShareResolutionCombo->currentData().toInt() : savedResolution;
		_screenShareResolutionCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Screen share resolution"));
		populateScreenShareResolutionChoices(*_screenShareResolutionCombo, screenShareDisplayPixelSize(screen()));
		selectScreenShareResolution(*_screenShareResolutionCombo, currentRes);
		updateScreenShareResolutionCeilingUi();
	}
	if (_receiveResolutionMatchCombo) {
		const QSignalBlocker blocker(_receiveResolutionMatchCombo);
		const QString matchLabel = QCoreApplication::translate("MeetingUI", "Simulcast resolution matching");
		_receiveResolutionMatchCombo->setAccessibleName(matchLabel);
		if (_receiveResolutionMatchCombo->count() >= 4) {
			_receiveResolutionMatchCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Auto (follow layout)"));
			_receiveResolutionMatchCombo->setItemText(1, QCoreApplication::translate("MeetingUI", "Match up (prefer clarity)"));
			_receiveResolutionMatchCombo->setItemText(2, QCoreApplication::translate("MeetingUI", "Match down (save bandwidth)"));
			_receiveResolutionMatchCombo->setItemText(3, QCoreApplication::translate("MeetingUI", "Nearest resolution"));
		}
		for (int i = 0; i < _receiveResolutionMatchCombo->count(); ++i) {
			const auto mode = livekit::ParseVideoResolutionMatch(
				_receiveResolutionMatchCombo->itemData(i).toString().toStdString());
			const auto description = receiveResolutionMatchHelp(mode);
			_receiveResolutionMatchCombo->setItemData(i,
				resolutionMatchToolTip(_receiveResolutionMatchCombo->itemText(i), description), Qt::ToolTipRole);
			_receiveResolutionMatchCombo->setItemData(i, description, Qt::AccessibleDescriptionRole);
		}
		syncResolutionMatchHelp(_receiveResolutionMatchCombo);
		const QString generalHelp = QCoreApplication::translate("MeetingUI",
			"Selects a receiving layer from the resolutions published by the other participant, using the actual display size and screen scaling.\n\n"
			"Applies to remote cameras and screen shares, including detached screen-share windows. Changes are saved and applied to the current meeting immediately; local publishing resolution is unchanged.\n\n"
			"All strategies follow the existing resolution limits. A single valid layer is used as-is. Without layer information, the display dimensions are requested and the server determines the received layer.\n\n"
			"Actual receiving quality also depends on published layers, network bandwidth and server scheduling.");
		const QString matchSummaryHelp = QCoreApplication::translate("MeetingUI",
			"Auto matches up for the main view and down for other views. Applies immediately to received camera and screen-share video. Actual quality depends on published layers and network conditions.");
		const QString combinedMatchHelp = matchSummaryHelp + QStringLiteral("\n\n") + generalHelp;
		if (auto *lbl = findChild<QLabel *>(QStringLiteral("receiveResolutionMatchLabel"))) {
			lbl->setAccessibleName(matchLabel);
			lbl->setAccessibleDescription(combinedMatchHelp);
		}
		if (auto *icon = findChild<QToolButton *>(QStringLiteral("receiveResolutionMatchHintIcon"))) {
			icon->setAccessibleName(matchLabel);
			setHintIcon(icon, combinedMatchHelp);
		}
	}

	// Audio page
	if (_microphoneLevel) {
		_microphoneLevel->setAccessibleName(QCoreApplication::translate("MeetingUI", "Microphone Input Level"));
	}
	if (_microphoneCombo && _microphoneCombo->count() > 0) {
		if (_microphoneCombo->itemData(0, kDevicePendingRole).toBool()) {
			_microphoneCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Testing microphone..."));
		} else if (!_microphoneCombo->isEnabled()) {
			_microphoneCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "No microphone detected"));
		} else if (_microphoneCombo->itemData(0, kDeviceIdRole).toString().isEmpty()) {
			_microphoneCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "System Default"));
		}
	}
	if (_speakerCombo && _speakerCombo->count() > 0) {
		if (_speakerCombo->itemData(0, kDevicePendingRole).toBool()) {
			_speakerCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Testing speaker..."));
		} else if (!_speakerCombo->isEnabled()) {
			_speakerCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "No speaker detected"));
		} else if (_speakerCombo->itemData(0, kDeviceIdRole).toString().isEmpty()) {
			_speakerCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "System Default"));
		}
	}
	setMicrophoneTestActive(_microphoneTestActive);
	setSpeakerTestActive(_speakerTestActive);
	if (_noiseSuppressionModeCombo) {
		const QSignalBlocker blocker(_noiseSuppressionModeCombo);
		_noiseSuppressionModeCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Noise Suppression Mode"));
		if (_noiseSuppressionModeCombo->count() >= 2) {
			_noiseSuppressionModeCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Standard (WebRTC APM High)"));
			_noiseSuppressionModeCombo->setItemText(1, QCoreApplication::translate("MeetingUI", "AI Enhanced (Plugin first, WebRTC VeryHigh fallback)"));
		}
	}
	updateNoiseSuppressionControls();
	updateAudioDenoiseAdvancedLabels();
	if (_audioDenoiseSchemaForm) {
		_audioDenoiseSchemaForm->retranslateUi();
	}
#ifndef Q_OS_WIN
	if (auto *icon = findChild<QToolButton *>(QStringLiteral("settingsAudioProcessingHintIcon"))) {
		icon->setAccessibleName(QCoreApplication::translate("MeetingUI", "Noise Reduction and Audio Enhancement"));
		setHintIcon(icon, QCoreApplication::translate("MeetingUI",
			"Audio processing changes take effect the next time you join a meeting."));
	}
	const QString testHint = QCoreApplication::translate("MeetingUI",
		"Audio device testing is not available on this platform yet.");
	if (_microphoneTestButton) _microphoneTestButton->setToolTip(testHint);
	if (_speakerTestButton) _speakerTestButton->setToolTip(testHint);
#endif

	// Security page
	if (_allE2ee) {
		const QString scopeHintText = QCoreApplication::translate(
			"MeetingUI", "All meetings also includes quick meetings, screen sharing, and meeting details.");
		_allE2ee->setAccessibleDescription(scopeHintText);
		if (auto *icon = findChild<QToolButton *>(QStringLiteral("settingsAllE2eeHintIcon"))) {
			icon->setAccessibleName(_allE2ee->text());
			setHintIcon(icon, scopeHintText);
		}
	}
	if (_e2eeKey) {
		_e2eeKey->setAccessibleName(QCoreApplication::translate("MeetingUI", "Encryption key"));
		const QStringList keyHintLines = {
			QCoreApplication::translate("MeetingUI", "Use the same encryption key as the other participants and share it through a trusted channel. Participant and connection metadata remain visible to the service."),
			QCoreApplication::translate("MeetingUI", "The encryption key is kept only in memory for this sign-in and cleared on sign-out."),
			QCoreApplication::translate("MeetingUI", "Changes apply the next time you create or join a meeting."),
			QCoreApplication::translate("MeetingUI", "Encrypted meetings support VP8 and H264. Auto uses VP8; select a supported codec in Settings for camera and screen sharing."),
		};
		if (auto *icon = findChild<QToolButton *>(QStringLiteral("settingsE2eeKeyHintIcon"))) {
			icon->setAccessibleName(QCoreApplication::translate("MeetingUI", "Encryption key"));
			setHintIcon(icon, keyHintLines.join(QLatin1Char('\n')));
		}
	}
	updateSecurityKeyControls();
	if (_pwdCurrentEdit) {
		_pwdCurrentEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Enter current password"));
	}
	if (_pwdNewEdit) {
		_pwdNewEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Enter new password (%1-%2 characters)")
			.arg(OpenMeeting::kMinPasswordLength).arg(OpenMeeting::kMaxPasswordLength));
	}
	if (_pwdConfirmEdit) {
		_pwdConfirmEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Re-enter new password"));
	}

	// Copilot page
	if (_copilotPage && _copilotPage->isControlsSynced()) {
		_copilotPage->syncControls();
	}

	// About page
	if (_aboutVersionLabel) {
		QString version = QCoreApplication::applicationVersion().trimmed();
		if (version.isEmpty()) {
			version = QCoreApplication::translate("MeetingUI", "Development Build");
		}
		_aboutVersionLabel->setText(QCoreApplication::translate("MeetingUI", "Version %1").arg(version));
	}
	if (_updateCheck) {
		_updateCheck->setAccessibleName(_updateCheck->text());
	}
	if (_diagnosticConsoleBtn) {
		_diagnosticConsoleBtn->setAccessibleName(_diagnosticConsoleBtn->text());
	}
	if (_updateService) {
		syncUpdateControls();
	}
	syncMinimumDialogSize();
}

void SettingsDialog::mousePressEvent(QMouseEvent *event) {
	Window::AppDialog::mousePressEvent(event);
}

void SettingsDialog::mouseMoveEvent(QMouseEvent *event) {
	Window::AppDialog::mouseMoveEvent(event);
}

void SettingsDialog::mouseReleaseEvent(QMouseEvent *event) {
	Window::AppDialog::mouseReleaseEvent(event);
}

} // namespace MeetingUI
