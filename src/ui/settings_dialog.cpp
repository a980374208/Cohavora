// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/effect_background.h"
#include "src/ui/visual_mode.h"
#include "src/ui/whiteboard/accessible_combo_box.h"
#include <QtCore/QCoreApplication>
#include "src/ui/app_branding.h"
#include "src/ui/app_theme.h"
#include "src/ui/app_translation.h"
#include "src/ui/app_icons.h"
#include "src/ui/settings_dialog.h"
#include "src/platform/share_overlay_support.h"
#include "src/platform/uia_window_cleanup.h"
#include "src/ui/copilot_settings_page.h"
#include "src/ui/detail/settings_ui_helpers.h"
#include "src/ui/frameless_dialog_frame.h"
#include "src/ui/screen_share_quality_controls.h"
#include "src/update/update_service.h"
#include <QtWidgets/QFileDialog>

#include "src/core/room.h"
#include "src/core/session_shutdown_service.h"
#include "src/e2ee/meeting_encryption.h"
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
#include <QtCore/QMetaObject>
#include <QtCore/QSignalBlocker>
#include <QtCore/QPointer>
#include <QtCore/QThreadPool>
#include <QtCore/QTimer>
#include <QtCore/QVariant>
#include <QtCore/qscopeguard.h>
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
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QStackedLayout>
#include <QtWidgets/QStackedWidget>
#include <QtWidgets/QStyle>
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
constexpr auto kShadowMargin = 0;
constexpr auto kTitleBarHeight = 56;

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
	auto font = label->font();
	font.setPixelSize(18);
	font.setBold(true);
	label->setFont(font);
	label->setObjectName(QStringLiteral("pageTitle"));
	return label;
}

QLabel *makeSectionTitle(const QString &text, QWidget *parent) {
	auto *label = new QLabel(text, parent);
	auto font = label->font();
	font.setPixelSize(14);
	font.setBold(true);
	label->setFont(font);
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
		const QString groupTitle = index.data(kNavGroupHeaderRole).toString();
		if (!groupTitle.isEmpty()) {
			const int headerH = index.row() == 0 ? 22 : 28;
			const QRect headerRect(itemRect.left() + 10, itemRect.top() + (index.row() == 0 ? 2 : 8),
				itemRect.width() - 16, 18);
			QFont hf = option.font;
			hf.setPixelSize(11);
			hf.setBold(true);
			p->setFont(hf);
			p->setPen(AppTheme::color(AppTheme::ColorRole::TextMuted));
			p->drawText(headerRect, Qt::AlignLeft | Qt::AlignVCenter, groupTitle);
			itemRect.setTop(itemRect.top() + headerH + 2);
		}

		const bool selected = option.state.testFlag(QStyle::State_Selected);
		const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
		if (selected) {
			p->setPen(Qt::NoPen);
			p->setBrush(AppTheme::color(AppTheme::ColorRole::AccentSoft));
			p->drawRoundedRect(itemRect, 8, 8);
		} else if (hovered) {
			p->setPen(Qt::NoPen);
			p->setBrush(AppTheme::color(AppTheme::ColorRole::Hover));
			p->drawRoundedRect(itemRect, 8, 8);
		}

		const auto iconKind = static_cast<AppTheme::Icon>(index.data(kNavIconKindRole).toInt());
		const auto role = selected ? AppTheme::ColorRole::Accent : AppTheme::ColorRole::TextSecondary;
		const QIcon ic = AppTheme::icon(iconKind, role);
		const QRect iconRect(itemRect.left() + 10, itemRect.center().y() - 7, 15, 15);
		ic.paint(p, iconRect);

		QFont tf = option.font;
		tf.setPixelSize(13);
		tf.setBold(selected);
		p->setFont(tf);
		p->setPen(AppTheme::color(selected ? AppTheme::ColorRole::Accent : AppTheme::ColorRole::Text));
		const QRect textRect(iconRect.right() + 10, itemRect.top(), itemRect.right() - iconRect.right() - 16, itemRect.height());
		p->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, index.data(Qt::DisplayRole).toString());

		p->restore();
	}
};

namespace {

QIcon buildThemeSwatchIcon(AppTheme::Theme theme, qreal dpr) {
	const int size = 18;
	const qreal scale = std::max<qreal>(1.0, dpr);
	QPixmap pix(static_cast<int>(size * scale), static_cast<int>(size * scale));
	pix.setDevicePixelRatio(scale);
	pix.fill(Qt::transparent);

	QPainter p(&pix);
	p.setRenderHint(QPainter::Antialiasing);
	const QRectF r(0.5, 0.5, size - 1.0, size - 1.0);
	QPainterPath clip;
	clip.addRoundedRect(r, 5.0, 5.0);
	p.setClipPath(clip);

	if (theme == AppTheme::Theme::System) {
		p.fillRect(QRectF(0, 0, size / 2.0, size), QColor(QStringLiteral("#f5f7fa")));
		p.fillRect(QRectF(size / 2.0, 0, size / 2.0, size), QColor(QStringLiteral("#171a20")));
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(QStringLiteral("#0969da")));
		p.drawEllipse(QPointF(size / 2.0, size / 2.0), 3.2, 3.2);
	} else {
		QColor bg(QStringLiteral("#f5f7fa"));
		QColor accent(QStringLiteral("#0969da"));
		if (theme == AppTheme::Theme::Dark) {
			bg = QColor(QStringLiteral("#171a20"));
			accent = QColor(QStringLiteral("#65b5ff"));
		} else if (theme == AppTheme::Theme::Teal) {
			bg = QColor(QStringLiteral("#eaf4f0"));
			accent = QColor(QStringLiteral("#087f65"));
		}
		p.fillRect(r, bg);
		p.setPen(Qt::NoPen);
		p.setBrush(accent);
		p.drawEllipse(QPointF(size / 2.0, size / 2.0), 3.8, 3.8);
	}
	p.setClipping(false);
	p.setPen(QPen(AppTheme::color(AppTheme::ColorRole::Border), 1.0));
	p.setBrush(Qt::NoBrush);
	p.drawRoundedRect(r, 5.0, 5.0);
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
	: QDialog(parent)
	, _session(session)
	, _clickedAt(clickedAt)
	, _paintTiming(std::make_shared<livekit::diagnostic::UiTimingMeasurement>(
		livekit::diagnostic::TimingMetric::UiFirstPaint, livekit::diagnostic::TimingScene::Settings, clickedAt)) {
	setObjectName(QStringLiteral("settingsDialog"));
	setWindowTitle(QCoreApplication::translate("MeetingUI", "Settings"));
	setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint);
	setModal(true);
	AppTheme::setTone(
		*this,
		AppTheme::effectiveTheme() == AppTheme::Theme::Dark
			? AppTheme::Tone::Dark
			: AppTheme::Tone::Light);
	resize(820, 650);
	setMinimumSize(700, 540);
	buildUi();
	const QPointer<QWidget> titleBar = findChild<QWidget *>(QStringLiteral("titleBar"));
	const QPointer<QWidget> sidebarTitleBar = findChild<QWidget *>(QStringLiteral("sidebarTitleBar"));
	FramelessDialogFrameOptions frameOptions;
	frameOptions.radius = kSurfaceRadius;
	frameOptions.resizeMargin = 6;
	frameOptions.resizable = true;
	frameOptions.captionHitTest = [this, titleBar, sidebarTitleBar](QPoint point) {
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
	};
	installFramelessDialogFrame(*this, std::move(frameOptions));
	syncThemeControls();
	refreshDialogThemeVisuals();
	AppTheme::observeChanges(*this, [this] {
		syncThemeControls();
		refreshDialogThemeVisuals();
	});
	connect(_visualEffectCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		this, [this](int index) {
			if (index >= 0 && index < 3) AppTheme::setVisualMode(static_cast<AppTheme::VisualMode>(index));
		});
	_languageCombo->setCurrentIndex(_languageCombo->findData(
		AppTranslation::languageId(AppTranslation::selectedLanguage())));
	connect(_languageCombo, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
		this, [this](int index) {
			if (index < 0 || _updatingUi || _retranslating) return;
			const auto next = AppTranslation::languageFromId(_languageCombo->itemData(index).toString());
			if (next == AppTranslation::selectedLanguage()) return;
			AppTranslation::setLanguage(next);
			retranslateUi();
			emit languageChanged();
		});
	setPreferences(_session.mediaPreferences());
	syncSecurityControls();
	connectPreferenceControls();
	connectDeviceControllers();
	applyVideoEncoderCapabilities(livekit::GetVideoEncoderCapabilities());
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
	livekit::detail::RequestLinuxVideoEncoderCapabilityRefresh();
	{
#else
	if (!_videoEncoderCapabilitiesReady) {
#endif
		auto *capabilityTimer = new QTimer(this);
		capabilityTimer->setInterval(200);
		connect(capabilityTimer, &QTimer::timeout, this, [this, capabilityTimer] {
			if (_closed) { capabilityTimer->stop(); return; }
			const auto capabilities = livekit::GetVideoEncoderCapabilities();
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
			if (!capabilities.ready && !capabilities.probing)
				livekit::detail::RequestLinuxVideoEncoderCapabilityRefresh();
			if (_videoEncoderCapabilities && capabilities.revision <= _videoEncoderCapabilities->revision) return;
#else
			if (!capabilities.ready) return;
			capabilityTimer->stop();
#endif
			applyVideoEncoderCapabilities(capabilities);
		});
		capabilityTimer->start();
	}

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
			_effectsDialog->stopPreview();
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
		_effectsDialog->stopPreview();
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
	if (_effectsDialog) {
		_effectsDialog->stopPreview();
		_effectsDialog->close();
		_effectsDialog->deleteLater();
	}
	if (_copilotPage) _copilotPage->flushBeforeClose();
	if (_updateService) _updateService->cancel();
	clearSecurityEditor();
	cancelDeviceDiscovery();
	QDialog::done(result);
}

void SettingsDialog::cancelDeviceDiscovery() {
	_closed = true;
	if (_cameraCallbacks) _cameraCallbacks->Revoke();
	_cameraRequest.reset();
}

void SettingsDialog::changeEvent(QEvent *event) {
	if (event && event->type() == QEvent::LanguageChange) {
		retranslateUi();
	}
	QDialog::changeEvent(event);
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
		return QDialog::eventFilter(watched, event);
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
	return QDialog::eventFilter(watched, event);
}

void SettingsDialog::buildUi() {
	MeetingUI::AppTheme::setStyleVariant(*this, "settings-dialog-this");

	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(
		kShadowMargin,
		kShadowMargin,
		kShadowMargin,
		kShadowMargin);
	root->setSpacing(0);
	// Establish the final scroll/stylesheet ancestry before adding controls.
	// Moving populated pages through temporary parents repeatedly resolves
	// inherited QSS fonts and palettes for every descendant.
	AppTheme::makeDialogAdaptive(*this, QSize(820 + kShadowMargin * 2, 650 + kShadowMargin * 2));
	auto *content = root->parentWidget();

	auto *surface = new RoundedSurface(content);
	surface->setObjectName(QStringLiteral("settingsSurface"));
	surface->setProperty("linuxWindowFrameSurface", true);
	auto *surfaceLayout = new QHBoxLayout(surface);
	surfaceLayout->setContentsMargins(0, 0, 0, 0);
	surfaceLayout->setSpacing(0);
	root->addWidget(surface);

	// 1. Left category navigation rail (Plan 2: title + quick search + preference/advanced pill nav)
	auto *sidebar = new QFrame(surface);
	sidebar->setObjectName(QStringLiteral("settingsSidebar"));
	sidebar->setFixedWidth(206);
	auto *sidebarLayout = new QVBoxLayout(sidebar);
	sidebarLayout->setContentsMargins(0, 0, 0, 10);
	sidebarLayout->setSpacing(0);

	auto *sidebarTitleBar = new QWidget(sidebar);
	sidebarTitleBar->setObjectName(QStringLiteral("sidebarTitleBar"));
	sidebarTitleBar->setFixedHeight(kTitleBarHeight);
	auto *sidebarTitleLayout = new QHBoxLayout(sidebarTitleBar);
	sidebarTitleLayout->setContentsMargins(16, 0, 14, 0);
	sidebarTitleLayout->setSpacing(8);
	_sidebarTitleLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Settings"), sidebarTitleBar);
	_sidebarTitleLabel->setObjectName(QStringLiteral("settingsSidebarTitle"));
	_sidebarTitleLabel->setWordWrap(false);
	_sidebarTitleLabel->setProperty("keepSingleLine", true);
	sidebarTitleLayout->addWidget(_sidebarTitleLabel);
	sidebarTitleLayout->addStretch(1);
	sidebarLayout->addWidget(sidebarTitleBar);

	auto *searchWrap = new QWidget(sidebar);
	searchWrap->setObjectName(QStringLiteral("settingsSearchWrap"));
	auto *searchLayout = new QVBoxLayout(searchWrap);
	searchLayout->setContentsMargins(12, 4, 12, 8);
	searchLayout->setSpacing(0);
	_searchEdit = new QLineEdit(searchWrap);
	_searchEdit->setObjectName(QStringLiteral("settingsSearchInput"));
	_searchEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Search settings..."));
	_searchEdit->setClearButtonEnabled(true);
	_searchEdit->setFixedHeight(32);
	searchLayout->addWidget(_searchEdit);
	sidebarLayout->addWidget(searchWrap);

	_navigationModel = new SettingsNavModel(sidebar);
	_navigation = new QListView(sidebar);
	_navigation->viewport()->installEventFilter(this);
	_navigation->setObjectName(QStringLiteral("settingsNavigation"));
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

	// 2. Right main content pane (soft Window background hosting grouped rounded cards)
	auto *mainPane = new QWidget(surface);
	mainPane->setObjectName(QStringLiteral("settingsMainPane"));
	auto *mainPaneLayout = new QVBoxLayout(mainPane);
	mainPaneLayout->setContentsMargins(0, 0, 0, 0);
	mainPaneLayout->setSpacing(0);

	auto *titleBar = new QWidget(mainPane);
	titleBar->setObjectName(QStringLiteral("titleBar"));
	titleBar->setFixedHeight(kTitleBarHeight);
	auto *titleLayout = new QHBoxLayout(titleBar);
	titleLayout->setContentsMargins(20, 0, 12, 0);
	_pageHeaderLabel = new QLabel(QCoreApplication::translate("MeetingUI", "General"), titleBar);
	_pageHeaderLabel->setObjectName(QStringLiteral("dialogTitle"));
	titleLayout->addWidget(_pageHeaderLabel);
	auto *headerEffect = installHeaderEffect(titleBar, titleLayout);
	_closeButton = new QPushButton(titleBar);
	_closeButton->setObjectName(QStringLiteral("closeButton"));
	_closeButton->setIcon(AppTheme::icon(AppTheme::Icon::Close, AppTheme::ColorRole::TextSecondary));
	_closeButton->setToolTip(QCoreApplication::translate("MeetingUI", "Close"));
	_closeButton->setAccessibleName(_closeButton->toolTip());
	_closeButton->setCursor(Qt::PointingHandCursor);
	_closeButton->setFixedSize(28, 28);
	titleLayout->addWidget(_closeButton);
	connect(_closeButton, &QPushButton::clicked, this, &QDialog::accept);
	mainPaneLayout->addWidget(titleBar);

	_pages = new QStackedWidget(mainPane);
	_pages->setObjectName(QStringLiteral("settingsPages"));
	_pages->addWidget(buildGeneralPage());
	_pages->addWidget(buildVideoPage());
	_pages->addWidget(buildAudioPage());
	_pages->addWidget(buildSecurityPage());
	_pages->addWidget(buildCopilotPage());
	auto *about = buildAboutPage();
	_pages->addWidget(about);
	connect(_pages, &QStackedWidget::currentChanged, headerEffect, [this, about, headerEffect] {
		headerEffect->setVisible(_pages->currentWidget() != about);
	});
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
						if (chk->text().toLower().contains(needle)) { matched = true; break; }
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
	const QString textSec = AppTheme::color(AppTheme::ColorRole::TextSecondary).name();
	const QString text = AppTheme::color(AppTheme::ColorRole::Text).name();
	const QString hover = AppTheme::color(AppTheme::ColorRole::Hover).name();
	const QString border = AppTheme::color(AppTheme::ColorRole::Border).name();
	const QString surface = AppTheme::color(AppTheme::ColorRole::Surface).name();
	const QString surfaceAlt = AppTheme::color(AppTheme::ColorRole::SurfaceAlt).name();
	const QString textMuted = AppTheme::color(AppTheme::ColorRole::TextMuted).name();
	const QString accent = AppTheme::color(AppTheme::ColorRole::Accent).name();
	if (_audioDenoiseAdvancedToggleBtn) {
		_audioDenoiseAdvancedToggleBtn->setStyleSheet(QStringLiteral(
			"QPushButton { background: transparent; border: none; border-radius: 6px; padding: 4px 6px;"
			"  color: %1; font-size: 12px; font-weight: 600; text-align: left; }"
			"QPushButton:hover { background: %2; color: %3; }"
			"QPushButton:checked { color: %4; }")
			.arg(textSec, hover, text, accent));
	}
	if (_audioDenoiseResetBtn) {
		_audioDenoiseResetBtn->setStyleSheet(QStringLiteral(
			"QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px;"
			"  padding: 2px 10px; min-height: 26px; font-size: 12px; }"
			"QPushButton:hover:enabled { background: %4; border-color: %5; }"
			"QPushButton:disabled { background: %6; color: %7; border-color: %3; }")
			.arg(surface, text, border, hover, accent, surfaceAlt, textMuted));
	}
	if (_audioDenoiseAdvancedTitle) {
		_audioDenoiseAdvancedTitle->setStyleSheet(QStringLiteral(
			"color: %1; background: transparent; font-size: 12px; font-weight: 600;").arg(text));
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
	if (_navigation && _navigation->viewport()) {
		_navigation->viewport()->update();
	}
	update();
}

QWidget *SettingsDialog::buildGeneralPage() {
	auto *scroll = makeScrollablePage(_pages);
	auto *content = scroll->widget();
	auto *layout = static_cast<QVBoxLayout *>(content->layout());

	// Card 1: Appearance & Language (visual theme swatches + independent effects + language)
	_visualEffectCombo = createAccessibleComboBox(content);
	_visualEffectCombo->setObjectName(QStringLiteral("settingsVisualEffectCombo"));
	_visualEffectCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Background effects"));
	_visualEffectCombo->addItem(QCoreApplication::translate("MeetingUI", "Simple"), QStringLiteral("off"));
	_visualEffectCombo->addItem(QCoreApplication::translate("MeetingUI", "Nebula"), QStringLiteral("nebula"));
	_visualEffectCombo->addItem(QCoreApplication::translate("MeetingUI", "Moonlight"), QStringLiteral("moonlight"));
	_visualEffectCombo->setMinimumWidth(132);

	const auto immediateChangeHint = QCoreApplication::translate(
		"MeetingUI", "Changes apply immediately and are saved for the next launch.");
	auto *appearanceHeaderRight = new QWidget(content);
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
		btn->setIconSize(QSize(18, 18));
		btn->setIcon(buildThemeSwatchIcon(swatchSpecs[i].first, devicePixelRatioF()));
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
	_languageCombo->addItem(QCoreApplication::translate("MeetingUI", "Simplified Chinese"),
		AppTranslation::languageId(AppTranslation::Language::Chinese));
	_languageCombo->addItem(QCoreApplication::translate("MeetingUI", "English"),
		AppTranslation::languageId(AppTranslation::Language::English));
	languageLabel->setBuddy(_languageCombo);
	appearanceBody->addWidget(_languageCombo);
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
	_screenShareCapabilityHint->setVisible(false);
	shareBody->addWidget(_screenShareCapabilityHint);

	layout->addWidget(shareCard);
	updateScreenSharePresentationControls();

	layout->addStretch();
	return scroll;
}

void SettingsDialog::syncThemeControls() {
	const auto selected = AppTheme::selectedTheme();
	if (_visualEffectCombo) {
		const QSignalBlocker blocker(_visualEffectCombo);
		_visualEffectCombo->setCurrentIndex(static_cast<int>(AppTheme::visualMode()));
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
	bindTranslatedText(_openEffectsDialogBtn, QT_TRANSLATE_NOOP("MeetingUI", "Beauty"));
	connect(_openEffectsDialogBtn, &QPushButton::clicked, this, &SettingsDialog::openVideoEffectsDialog);
	cameraRow->addWidget(_openEffectsDialogBtn, 0, Qt::AlignVCenter);
	cameraBody->addLayout(cameraRow);

	_effectsSummaryLabel = new QLabel(cameraCard);
	_effectsSummaryLabel->setObjectName(QStringLiteral("hintLabel"));
	_effectsSummaryLabel->setWordWrap(true);
	_effectsSummaryLabel->hide();
	cameraBody->addWidget(_effectsSummaryLabel);

	_videoCamera = new QCheckBox(QCoreApplication::translate("MeetingUI", "Enable camera on joining"), cameraCard);
	bindTranslatedText(_videoCamera, QT_TRANSLATE_NOOP("MeetingUI", "Enable camera on joining"));
	cameraBody->addWidget(_videoCamera);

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
	advToggleRow->addWidget(_audioDenoiseAdvancedToggleBtn);
	advToggleRow->addStretch(1);
	enhanceBody->addLayout(advToggleRow);

	_audioDenoiseAdvancedBody = new QWidget(enhanceCard);
	_audioDenoiseAdvancedBody->setObjectName(QStringLiteral("audioDenoiseAdvancedBody"));
	auto *advBodyLayout = new QVBoxLayout(_audioDenoiseAdvancedBody);
	advBodyLayout->setContentsMargins(22, 4, 0, 2);
	advBodyLayout->setSpacing(8);

	auto *advHeaderRow = new QHBoxLayout();
	advHeaderRow->setContentsMargins(0, 0, 0, 0);
	advHeaderRow->setSpacing(8);
	_audioDenoiseAdvancedTitle = new QLabel(
		QCoreApplication::translate("MeetingUI", "AI Audio Denoise"), _audioDenoiseAdvancedBody);
	bindTranslatedText(_audioDenoiseAdvancedTitle, QT_TRANSLATE_NOOP("MeetingUI", "AI Audio Denoise"));
	_audioDenoiseResetBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Reset to Defaults"), _audioDenoiseAdvancedBody);
	_audioDenoiseResetBtn->setObjectName(QStringLiteral("audioDenoiseResetBtn"));
	_audioDenoiseResetBtn->setAutoDefault(false);
	_audioDenoiseResetBtn->setCursor(Qt::PointingHandCursor);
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
			MeetingUI::AppTheme::setStyleVariant(*_audioStatus, "settings-dialog-audiostatus");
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
			MeetingUI::AppTheme::setStyleVariant(*_audioStatus, success ? "settings-dialog-audiostatus-2-active" : "settings-dialog-audiostatus-2-normal");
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
			MeetingUI::AppTheme::setStyleVariant(*_audioStatus, "settings-dialog-audiostatus-3");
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
	AppTheme::setStyleVariant(*_e2eeKey, "meeting-main-window-this");
	keyBody->addWidget(_e2eeKey);

	auto *keyButtons = new QHBoxLayout();
	keyButtons->setSpacing(8);
	_e2eeSaveKey = new QPushButton(QCoreApplication::translate("MeetingUI", "Save key"), keyCard);
	_e2eeSaveKey->setObjectName(QStringLiteral("settingsE2eeSaveKey"));
	_e2eeSaveKey->setAutoDefault(false);
	bindTranslatedText(_e2eeSaveKey, QT_TRANSLATE_NOOP("MeetingUI", "Save key"));
	_e2eeClearKey = new QPushButton(QCoreApplication::translate("MeetingUI", "Clear key"), keyCard);
	_e2eeClearKey->setObjectName(QStringLiteral("settingsE2eeClearKey"));
	_e2eeClearKey->setAutoDefault(false);
	bindTranslatedText(_e2eeClearKey, QT_TRANSLATE_NOOP("MeetingUI", "Clear key"));
	keyButtons->addWidget(_e2eeSaveKey);
	keyButtons->addWidget(_e2eeClearKey);
	keyButtons->addStretch();
	keyBody->addLayout(keyButtons);

	_e2eeStatus = new QLabel(keyCard);
	_e2eeStatus->setObjectName(QStringLiteral("settingsE2eeStatus"));
	_e2eeStatus->setWordWrap(true);
	keyBody->addWidget(_e2eeStatus);
	layout->addWidget(keyCard);

	// Card 3: Account Password Security (collapsible; hidden in guest mode)
	QVBoxLayout *pwdBodyLayout = nullptr;
	_passwordToggleBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Change Login Password"), content);
	_passwordToggleBtn->setObjectName(QStringLiteral("secondaryButton"));
	_passwordToggleBtn->setCheckable(true);
	_passwordToggleBtn->setAutoDefault(false);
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
	bindTranslatedText(pwdHint, QT_TRANSLATE_NOOP("MeetingUI", "Verify your current password to set a new login password while keeping this session signed in."));
	pwdBodyLayout->addWidget(pwdHint);

	_passwordBody = new QWidget(pwdCard);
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
		AppTheme::setStyleVariant(*edit, "meeting-main-window-this");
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
	_pwdStatusLabel->hide();
	pwdForm->addRow(QString(), _pwdStatusLabel);

	auto *pwdActionRow = new QHBoxLayout();
	pwdActionRow->setSpacing(8);
	_pwdSubmitBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Update Password"), _passwordBody);
	_pwdSubmitBtn->setObjectName(QStringLiteral("primaryButton"));
	_pwdSubmitBtn->setAutoDefault(false);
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
	_quickE2ee->setChecked(value.quickMeetingsE2ee || value.allMeetingsE2ee);
	_screenShareE2ee->setChecked(value.screenShareE2ee || value.allMeetingsE2ee);
	_meetingDetailsE2ee->setChecked(value.meetingDetailsE2ee || value.allMeetingsE2ee);
	_allE2ee->setChecked(value.allMeetingsE2ee);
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
	AppTheme::setStyleVariant(*_e2eeStatus, hasKey
		? "settings-dialog-audiostatus-2-active" : "");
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
		AppTheme::setStyleVariant(*_e2eeStatus, "settings-dialog-audiostatus-3");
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
		AppTheme::setStyleVariant(*_pwdStatusLabel, "settings-dialog-audiostatus-3");
		_pwdStatusLabel->setText(OpenMeeting::passwordUpdateValidationMessage(validation));
		_pwdStatusLabel->show();
		return;
	}

	_updatingPassword = true;
	_pwdSubmitBtn->setEnabled(false);
	_pwdCurrentEdit->setEnabled(false);
	_pwdNewEdit->setEnabled(false);
	_pwdConfirmEdit->setEnabled(false);
	AppTheme::setStyleVariant(*_pwdStatusLabel, "settings-dialog-audiostatus");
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
				AppTheme::setStyleVariant(*self->_pwdStatusLabel, "settings-dialog-audiostatus-2");
				self->_pwdStatusLabel->setText(QCoreApplication::translate(
					"MeetingUI", "Login password updated. Keep your new password safe."));
				self->_pwdStatusLabel->show();
				self->accept();
			} else {
				AppTheme::setStyleVariant(*self->_pwdStatusLabel, "settings-dialog-audiostatus-3");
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
	MeetingUI::installEffect(aboutCard, MeetingUI::EffectScene::Panel);
	aboutBody->setContentsMargins(24, 28, 24, 28);
	aboutBody->setSpacing(12);

	auto *productName = new QLabel(QCoreApplication::applicationName(), aboutCard);
	if (productName->text().trimmed().isEmpty()) {
		productName->setText(AppBranding::name());
	}
	productName->setAlignment(Qt::AlignCenter);
	auto nameFont = productName->font();
	nameFont.setPixelSize(22);
	nameFont.setBold(true);
	productName->setFont(nameFont);
	aboutBody->addWidget(productName);

	auto version = QCoreApplication::applicationVersion().trimmed();
	if (version.isEmpty()) {
		version = QCoreApplication::translate("MeetingUI", "Development Build");
	}
	_aboutVersionLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Version %1").arg(version), aboutCard);
	_aboutVersionLabel->setObjectName(QStringLiteral("hintLabel"));
	_aboutVersionLabel->setAlignment(Qt::AlignCenter);
	aboutBody->addWidget(_aboutVersionLabel);

	_updateService = new Cohavora::Update::UpdateService(
		Cohavora::Update::UpdateService::BuildConfiguration(),
		QCoreApplication::applicationVersion(), this);
	_updateCheck = new QPushButton(QCoreApplication::translate("MeetingUI", "Check for Updates"), aboutCard);
	_updateCheck->setObjectName(QStringLiteral("secondaryButton"));
	_updateCheck->setAccessibleName(QCoreApplication::translate("MeetingUI", "Check for Updates"));
	_updateCheck->setMinimumWidth(220);
	bindTranslatedText(_updateCheck, QT_TRANSLATE_NOOP("MeetingUI", "Check for Updates"));
	aboutBody->addWidget(_updateCheck, 0, Qt::AlignHCenter);

	_diagnosticConsoleBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Diagnostic Logs..."), aboutCard);
	_diagnosticConsoleBtn->setObjectName(QStringLiteral("secondaryButton"));
	_diagnosticConsoleBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Diagnostic Logs..."));
	_diagnosticConsoleBtn->setMinimumWidth(220);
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
	aboutBody->addWidget(_updateStatus);
	_updateNotes = new QLabel(aboutCard);
	_updateNotes->setObjectName(QStringLiteral("hintLabel"));
	_updateNotes->setWordWrap(true);
	_updateNotes->setTextFormat(Qt::PlainText);
	_updateNotes->setTextInteractionFlags(Qt::TextSelectableByMouse);
	aboutBody->addWidget(_updateNotes);
	_updateProgress = new QProgressBar(aboutCard);
	_updateProgress->setRange(0, 100);
	_updateProgress->setTextVisible(false);
	aboutBody->addWidget(_updateProgress);
	auto *actions = new QHBoxLayout();
	_updateAction = new QPushButton(aboutCard);
	_updateAction->setObjectName(QStringLiteral("secondaryButton"));
	_updateCancel = new QPushButton(QCoreApplication::translate("MeetingUI", "Cancel"), aboutCard);
	_updateCancel->setObjectName(QStringLiteral("secondaryButton"));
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
			this, [this](int) {
				if (_updatingUi) return;
				updateScreenShareResolutionCeilingUi();
				commitPreferences();
			});
	}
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
	if (_videoDevicesReady) value.cameraDeviceId = selectedCameraDeviceId();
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

	// General settings remain editable while discovery is pending or failed.
	// Do not persist an empty selector over the user's saved device/format.
	if (_videoDevicesReady) {
		const auto format = selectedVideoFormat();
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
	if (!source && _cameraPreview) _cameraPreview->stopPreview();
	_meetingCameraSource = std::move(source);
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
			for (const auto &capability : device.capabilities) {
				if (capability.width <= 0 || capability.height <= 0) {
					continue;
				}
				auto existing = std::find_if(
					formats.begin(),
					formats.end(),
					[&](const VideoFormat &format) {
						return format.width == capability.width && format.height == capability.height;
					});
				const auto fps = capability.max_fps > 0
					? std::min(capability.max_fps, 30)
					: 30;
				if (existing == formats.end()) {
					formats.push_back({ capability.width, capability.height, fps });
				} else {
					existing->fps = std::max(existing->fps, fps);
				}
			}
			std::sort(formats.begin(), formats.end(), [](const VideoFormat &a, const VideoFormat &b) {
				const auto aPixels = static_cast<qint64>(a.width) * a.height;
				const auto bPixels = static_cast<qint64>(b.width) * b.height;
				if (aPixels != bPixels) {
					return aPixels < bPixels;
				}
				if (a.width != b.width) {
					return a.width < b.width;
				}
				return a.height < b.height;
			});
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
	rebuildResolutionChoices(value);
	_updatingUi = oldUpdating;

	if (_cameraCombo->isEnabled() && matchedSavedCamera) {
		const auto resolved = preferences();
		if (resolved.cameraDeviceId != value.cameraDeviceId
			|| resolved.videoCaptureWidth != value.videoCaptureWidth
			|| resolved.videoCaptureHeight != value.videoCaptureHeight
			|| resolved.videoCaptureFps != value.videoCaptureFps) {
			commitPreferences();
		}
	}
}

void SettingsDialog::rebuildResolutionChoices(
		const OpenMeeting::MediaPreferences &value) {
	const auto oldUpdating = _updatingUi;
	_updatingUi = true;
	_resolutionCombo->clear();
	const auto formats = _cameraFormats.value(selectedCameraDeviceId());
	for (const auto &format : formats) {
		_resolutionCombo->addItem(
			QCoreApplication::translate("MeetingUI", "%1 × %2  ·  %3 fps")
				.arg(format.width)
				.arg(format.height)
				.arg(format.fps));
		const auto index = _resolutionCombo->count() - 1;
		_resolutionCombo->setItemData(index, format.width, kWidthRole);
		_resolutionCombo->setItemData(index, format.height, kHeightRole);
		_resolutionCombo->setItemData(index, format.fps, kFpsRole);
	}

	if (formats.isEmpty()) {
		_resolutionCombo->addItem(QCoreApplication::translate("MeetingUI", "No resolution modes available"));
		_resolutionCombo->setEnabled(false);
		_highDefinition->setEnabled(false);
		_highDefinition->setChecked(false);
	} else {
		_highDefinition->setEnabled(true);
		if (!_highDefinition->isChecked()) {
			_highDefinition->setChecked(true);
		}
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
	if (formats.isEmpty()) {
		return -1;
	}
	constexpr auto targetWidth = 1920;
	constexpr auto targetHeight = 1080;
	const auto targetPixels = static_cast<qint64>(targetWidth) * targetHeight;
	auto maximumPixels = qint64(0);
	auto maximumIndex = 0;
	for (auto i = 0; i != formats.size(); ++i) {
		const auto pixels = static_cast<qint64>(formats[i].width) * formats[i].height;
		if (pixels > maximumPixels) {
			maximumPixels = pixels;
			maximumIndex = i;
		}
		if (formats[i].width == targetWidth && formats[i].height == targetHeight) {
			return i;
		}
	}
	if (maximumPixels < targetPixels) {
		return maximumIndex;
	}

	auto bestIndex = 0;
	auto bestDistance = std::numeric_limits<double>::max();
	for (auto i = 0; i != formats.size(); ++i) {
		const auto widthDelta = (formats[i].width - targetWidth) / static_cast<double>(targetWidth);
		const auto heightDelta = (formats[i].height - targetHeight) / static_cast<double>(targetHeight);
		const auto distance = widthDelta * widthDelta + heightDelta * heightDelta;
		if (distance < bestDistance) {
			bestDistance = distance;
			bestIndex = i;
		}
	}
	return bestIndex;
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

	const auto attachBestPreview = [this](VideoEffectsDialog *dlg) {
		if (!dlg) {
			return;
		}
		if (_cameraPreview) {
			dlg->setExternalPipeline(_cameraPreview->videoEffectPipeline());
		}
		dlg->setMirrored(!_mirrorEnabled || _mirrorEnabled->isChecked());
		if (_cameraPreview && _cameraPreview->isCapturing()) {
			dlg->attachExternalVideoSource(_cameraPreview->videoSource());
		} else {
			const auto fmt = selectedVideoFormat();
			dlg->startStandaloneCameraPreview(
				selectedCameraDeviceId(),
				fmt.width > 0 ? fmt.width : 1280,
				fmt.height > 0 ? fmt.height : 720,
				fmt.fps > 0 ? fmt.fps : 30);
		}
	};

	if (_effectsDialog) {
		_effectsDialog->setE2eeRequired(_session.meetingSecurityPreferences().allMeetingsE2ee);
		if (_effectsDialog->panel()) {
			_effectsDialog->panel()->syncCatalogFromPluginHost();
		}
		attachBestPreview(_effectsDialog);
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

	attachBestPreview(dlg);
	dlg->show();
	dlg->raise();
	dlg->activateWindow();
}

void SettingsDialog::commitPreferences() {
	if (_updatingUi) {
		return;
	}
	const auto value = preferences();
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
	const auto format = selectedVideoFormat();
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
	MeetingUI::AppTheme::setStyleVariant(*_previewMessage, error ? "settings-dialog-previewmessage-active" : "settings-dialog-previewmessage-normal");
	_previewMessage->setVisible(true);
	if (!_usingExternalPreview) {
		_cameraPreview->setVisible(false);
	}
}

void SettingsDialog::retranslateUi() {
	if (!_pages || _retranslating) {
		return;
	}
	const QScopedValueRollback<bool> retranslateGuard(_retranslating, true);
	const QScopedValueRollback<bool> updateGuard(_updatingUi, true);

	setWindowTitle(QCoreApplication::translate("MeetingUI", "Settings"));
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
	updateVideoEffectsSummaryUi();
	if (_visualEffectCombo) {
		const QSignalBlocker blocker(_visualEffectCombo);
		_visualEffectCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Background effects"));
		_visualEffectCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Simple"));
		_visualEffectCombo->setItemText(1, QCoreApplication::translate("MeetingUI", "Nebula"));
		_visualEffectCombo->setItemText(2, QCoreApplication::translate("MeetingUI", "Moonlight"));
	}
	if (_languageCombo) {
		const QSignalBlocker blocker(_languageCombo);
		_languageCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Language"));
		if (_languageCombo->count() >= 3) {
			_languageCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Follow system"));
			_languageCombo->setItemText(1, QCoreApplication::translate("MeetingUI", "Simplified Chinese"));
			_languageCombo->setItemText(2, QCoreApplication::translate("MeetingUI", "English"));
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
		const int currentRes = _screenShareResolutionCombo->currentData().isValid()
			? _screenShareResolutionCombo->currentData().toInt()
			: _session.mediaPreferences().screenShareResolution;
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
}

void SettingsDialog::mousePressEvent(QMouseEvent *event) {
#if !defined(Q_OS_WIN) && !defined(Q_OS_LINUX)
	const QRect titleBarRect(
		kShadowMargin,
		kShadowMargin,
		width() - kShadowMargin * 2,
		kTitleBarHeight);
	if (event->button() == Qt::LeftButton && titleBarRect.contains(event->pos())) {
		_dragging = true;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
#else
		_dragOffset = event->globalPos() - frameGeometry().topLeft();
#endif
		event->accept();
		return;
	}
#endif
	QDialog::mousePressEvent(event);
}

void SettingsDialog::mouseMoveEvent(QMouseEvent *event) {
#if !defined(Q_OS_WIN) && !defined(Q_OS_LINUX)
	if (_dragging && (event->buttons() & Qt::LeftButton)) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		move(event->globalPosition().toPoint() - _dragOffset);
#else
		move(event->globalPos() - _dragOffset);
#endif
		event->accept();
		return;
	}
#endif
	QDialog::mouseMoveEvent(event);
}

void SettingsDialog::mouseReleaseEvent(QMouseEvent *event) {
#if !defined(Q_OS_WIN) && !defined(Q_OS_LINUX)
	if (event->button() == Qt::LeftButton) {
		_dragging = false;
	}
#endif
	QDialog::mouseReleaseEvent(event);
}

} // namespace MeetingUI
