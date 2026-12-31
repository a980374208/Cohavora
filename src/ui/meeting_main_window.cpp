// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/meeting_auto_share.h"
#include <QtCore/QCoreApplication>
#include "src/ui/app_branding.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"
#include "src/ui/window/app_surface_host.h"
#include "src/ui/meeting_main_window.h"
#include "src/ui/active_sessions_dialog.h"
#include "src/ui/app_theme.h"
#include "src/ui/app_translation.h"
#include "src/ui/translation_pack_downloader.h"
#include "src/ui/visual_mode.h"
#include "src/update/update_service.h"
#include "src/ui/app_icons.h"
#include "src/ui/meeting_log_console.h"
#include "src/ui/meeting_room_window.h"
#include "src/ui/meeting_booking_dialog.h"
#include "src/ui/meeting_detail_dialog.h"
#include "src/ui/meeting_list_dialog.h"
#include "src/ui/login_dialog.h"
#include "src/platform/uia_window_cleanup.h"
#include "src/ui/settings_dialog.h"
#include "src/ui/ui_timing_observer.h"
#include "src/ui/telemetry_dialogs.h"
#include "src/core/call_invite_controller.h"
#include "src/core/contact_catalog_controller.h"
#include "src/core/meeting_catalog_controller.h"
#include "src/core/meeting_coordinator.h"
#include "src/core/presence_watch_controller.h"
#include "src/media/desktop_capture.h"
#include "src/net/server_error_messages.h"
#include "src/net/session_manager.h"
#include "src/net/user_event_stream_client.h"
#include "src/ui/call/incoming_call_window.h"
#include "src/ui/call/outgoing_call_overlay.h"
#include "src/ui/system_tray_controller.h"
#include "src/ui/contacts/contacts_page_widget.h"
#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/contacts/user_profile_dialog.h"
#include "src/telemetry/telemetry_report.h"
#include "styles/style_widgets.h"
#include <openssl/crypto.h>
#include <QtCore/QDate>
#include <QtCore/QEasingCurve>
#include <QtCore/QFileInfo>
#include <QtCore/QLocale>
#include <QtCore/QOperatingSystemVersion>
#include <QtCore/QPointer>
#include <QtCore/QSettings>
#include <QtCore/QThreadPool>
#include <QtCore/QTimer>
#include <QtCore/QVariantAnimation>
#include <QtCore/qscopeguard.h>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QInputDialog>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QMenu>
#include <QtCore/qglobal.h>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QtGui/QAction>
#else
#include <QtWidgets/QAction>
#endif
#include <QtWidgets/QApplication>
#include <QtWidgets/QProgressDialog>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QScrollBar>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPixmap>
#include <QtGui/QResizeEvent>
#include <QtGui/QFont>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <algorithm>
#include <cmath>

#ifdef Q_OS_LINUX
#include "src/ui/linux_window_frame.h"
#endif

#if defined(Q_OS_WIN)
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#endif

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

void populateCopilotConfig(
		MeetingRoomWindow::Config &config,
		MeetingMainWindow *mainWin,
		const std::shared_ptr<OpenMeeting::AgentCoordinator> &agentCoordinator,
		OpenMeeting::ContactCatalogController *contacts = nullptr,
		OpenMeeting::PresenceWatchController *presence = nullptr,
		OpenMeeting::CallInviteController *callInvite = nullptr) {
	config.agentCoordinator = agentCoordinator;
	config.contacts = contacts;
	config.presence = presence;
	config.callInvite = callInvite;
	config.trayController = mainWin ? mainWin->systemTrayController() : nullptr;
	QPointer<MeetingMainWindow> owner(mainWin);
	config.openCopilotSettings = [owner](QWidget *dialogParent) {
		if (owner) {
			owner->openCopilotSettings(dialogParent);
		}
	};
	config.openSettingsPage = [owner](int pageIndex, int subTabIndex, QWidget *dialogParent) {
		if (owner) {
			owner->openSettingsAtPage(pageIndex, dialogParent, subTabIndex);
		}
	};
}

QString resolveCurrentUserAccountOrId(
		const OpenMeeting::SessionManager &session,
		const OpenMeeting::ContactCatalogController *catalog) {
	if (!session.isGuestSession()) {
		if (catalog) {
			if (const auto &self = catalog->selfProfile();
				self && !self->account.trimmed().isEmpty()) {
				return self->account.trimmed();
			}
			if (const auto cached = catalog->findProfile(session.userId());
				cached && !cached->account.trimmed().isEmpty()) {
				return cached->account.trimmed();
			}
		}
		const QString saved = session.savedAccount().trimmed();
		if (!saved.isEmpty()) {
			return saved;
		}
	}
	return session.userId().trimmed();
}

class BrandBadgeWidget final : public QWidget {
public:
	explicit BrandBadgeWidget(QWidget *parent = nullptr)
		: QWidget(parent) {
		setFixedSize(26, 26);
		setAttribute(Qt::WA_TransparentForMouseEvents);
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		p.setBrush(Theme::color(Theme::ColorRole::Accent));
		p.drawRoundedRect(rect(), 7, 7);
		const QIcon ic = Theme::icon(Theme::Icon::Video, Theme::ColorRole::OnAccent);
		ic.paint(&p, rect().adjusted(5, 5, -5, -5));
	}
};

class CopilotOverlayScrim final : public QWidget {
public:
	CopilotOverlayScrim(QWidget *parent, std::function<void()> onDismiss)
		: QWidget(parent)
		, onDismiss_(std::move(onDismiss)) {
		setObjectName(QStringLiteral("copilotOverlayScrim"));
		setFocusPolicy(Qt::NoFocus);
		setAttribute(Qt::WA_NoSystemBackground, true);
		setAttribute(Qt::WA_TranslucentBackground, true);
		Theme::observeChanges(*this, [this] { update(); });
	}

	void setAppearance(qreal progress, int bottomLeftRadius) {
		const qreal clampedProgress = std::clamp(progress, 0.0, 1.0);
		const int clampedRadius = std::max(0, bottomLeftRadius);
		if (std::abs(progress_ - clampedProgress) < 1e-4 &&
			bottomLeftRadius_ == clampedRadius) {
			return;
		}
		progress_ = clampedProgress;
		bottomLeftRadius_ = clampedRadius;
		update();
	}

protected:
	void mousePressEvent(QMouseEvent *e) override {
		if (e && e->button() == Qt::LeftButton) {
			e->accept();
			if (onDismiss_) {
				onDismiss_();
			}
			return;
		}
		QWidget::mousePressEvent(e);
	}

	void paintEvent(QPaintEvent *) override {
		const int w = width();
		const int h = height();
		if (w <= 0 || h <= 0) {
			return;
		}
		const qreal maxAlpha = (Theme::effectiveTheme() == Theme::Theme::Dark) ? 0.32 : 0.16;
		const qreal alpha = std::clamp(progress_, 0.0, 1.0) * maxAlpha;
		if (alpha <= 0.0) {
			return;
		}
		QColor scrimColor(0, 0, 0);
		scrimColor.setAlphaF(static_cast<float>(alpha));

		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, bottomLeftRadius_ > 0);
		const int r = std::min({ bottomLeftRadius_, w / 2, h / 2 });
		if (r > 0) {
			QPainterPath path;
			path.moveTo(w, 0);
			path.lineTo(0, 0);
			path.lineTo(0, h - r);
			path.arcTo(0, h - r * 2, r * 2, r * 2, 180, 90);
			path.lineTo(w, h);
			path.closeSubpath();
			p.fillPath(path, scrimColor);
		} else {
			p.fillRect(rect(), scrimColor);
		}
	}

private:
	std::function<void()> onDismiss_;
	qreal progress_ = 0.0;
	int bottomLeftRadius_ = 0;
};

QIcon buildAccountAvatarIcon(const QString &nickname, bool loggedIn, qreal dpr) {
	const int logical = 22;
	const qreal scale = std::max<qreal>(1.0, dpr);
	QPixmap pix(static_cast<int>(logical * scale), static_cast<int>(logical * scale));
	pix.setDevicePixelRatio(scale);
	pix.fill(Qt::transparent);

	QPainter p(&pix);
	p.setRenderHint(QPainter::Antialiasing);
	p.setRenderHint(QPainter::TextAntialiasing);

	const QRectF avatarRect(0.5, 0.5, logical - 1.0, logical - 1.0);
	p.setPen(Qt::NoPen);
	p.setBrush(Theme::color(loggedIn ? Theme::ColorRole::Accent : Theme::ColorRole::TextMuted));
	p.drawEllipse(avatarRect);

	const QString trimmed = nickname.trimmed();
	const QString initial = trimmed.isEmpty()
		? QStringLiteral("?")
		: trimmed.left(1).toUpper();
	p.setFont(Style::fontFor(Style::TypographyRole::Caption));
	p.setPen(Theme::color(Theme::ColorRole::OnAccent));
	p.drawText(avatarRect, Qt::AlignCenter, initial);

	// Bottom-right online indicator dot
	const QRectF dotRect(logical - 7.5, logical - 7.5, 7.0, 7.0);
	p.setBrush(Theme::color(loggedIn ? Theme::ColorRole::Success : Theme::ColorRole::Border));
	p.setPen(QPen(Theme::color(Theme::ColorRole::SurfaceAlt), 1.4));
	p.drawEllipse(dotRect);

	return QIcon(pix);
}

void repolishWidget(QWidget *w) {
	if (!w) return;
	w->style()->unpolish(w);
	w->style()->polish(w);
	w->update();
}

} // namespace

// ----------------------------------------------------
// WindowControlsWidget top-right window control buttons
// ----------------------------------------------------

WindowControlsWidget::WindowControlsWidget(QWidget *parent)
	: Ui::RpWidget(parent) {
	setFixedSize(114, 32);
	setMouseTracking(true);
	setAttribute(Qt::WA_OpaquePaintEvent, false);
}

void WindowControlsWidget::setMaximized(bool maximized) {
	if (_maximized != maximized) {
		_maximized = maximized;
		update();
	}
}

void WindowControlsWidget::paintEvent(QPaintEvent *e) {
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);

	const int h = height();
	const int btnW = 38;

	_minRect = QRect(0, 0, btnW, h);
	_maxRect = QRect(btnW, 0, btnW, h);
	_closeRect = QRect(btnW * 2, 0, btnW, h);

	const auto paintHover = [&p](const QRect &r, const QColor &fill) {
		QPainterPath path;
		path.addRoundedRect(r.adjusted(2, 2, -2, -2), 6, 6);
		p.fillPath(path, fill);
	};

	// Minimize button
	if (_hoverBtn == HoverBtn::Min) {
		paintHover(_minRect, Theme::color(Theme::ColorRole::Hover));
	}
	p.setPen(QPen(Theme::color(Theme::ColorRole::TextSecondary), 1.3, Qt::SolidLine, Qt::RoundCap));
	p.drawLine(_minRect.center().x() - 5, _minRect.center().y(), _minRect.center().x() + 5, _minRect.center().y());

	// Maximize / restore button
	if (_hoverBtn == HoverBtn::Max) {
		paintHover(_maxRect, Theme::color(Theme::ColorRole::Hover));
	}
	p.setPen(QPen(Theme::color(Theme::ColorRole::TextSecondary), 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	p.setBrush(Qt::NoBrush);
	const QPoint mc = _maxRect.center();
	if (_maximized) {
		p.drawRoundedRect(QRectF(mc.x() - 5.0, mc.y() - 3.0, 8.0, 8.0), 1.2, 1.2);
		QPainterPath back;
		back.moveTo(mc.x() - 3.0, mc.y() - 3.0);
		back.lineTo(mc.x() - 3.0, mc.y() - 5.0);
		back.lineTo(mc.x() + 5.0, mc.y() - 5.0);
		back.lineTo(mc.x() + 5.0, mc.y() + 3.0);
		back.lineTo(mc.x() + 3.0, mc.y() + 3.0);
		p.drawPath(back);
	} else {
		p.drawRoundedRect(QRectF(mc.x() - 5.0, mc.y() - 5.0, 10.0, 10.0), 1.5, 1.5);
	}

	// Close button
	if (_hoverBtn == HoverBtn::Close) {
		paintHover(_closeRect, Theme::color(Theme::ColorRole::Danger));
		p.setPen(QPen(Theme::color(Theme::ColorRole::OnAccent), 1.4, Qt::SolidLine, Qt::RoundCap));
	} else {
		p.setPen(QPen(Theme::color(Theme::ColorRole::TextSecondary), 1.3, Qt::SolidLine, Qt::RoundCap));
	}
	const int ccx = _closeRect.center().x();
	const int ccy = _closeRect.center().y();
	p.drawLine(ccx - 4, ccy - 4, ccx + 4, ccy + 4);
	p.drawLine(ccx + 4, ccy - 4, ccx - 4, ccy + 4);
}

void WindowControlsWidget::mouseMoveEvent(QMouseEvent *e) {
	const QPoint pos = e->pos();
	HoverBtn next = HoverBtn::None;
	if (_minRect.contains(pos)) next = HoverBtn::Min;
	else if (_maxRect.contains(pos)) next = HoverBtn::Max;
	else if (_closeRect.contains(pos)) next = HoverBtn::Close;

	if (next != _hoverBtn) {
		_hoverBtn = next;
		update();
	}
}

void WindowControlsWidget::mousePressEvent(QMouseEvent *e) {
	if (e->button() == Qt::LeftButton) {
		if (_minRect.contains(e->pos())) {
			_minClicks.fire({});
		} else if (_maxRect.contains(e->pos())) {
			_maxClicks.fire({});
		} else if (_closeRect.contains(e->pos())) {
			_closeClicks.fire({});
		}
	}
}

void WindowControlsWidget::leaveEventHook(QEvent *e) {
	_hoverBtn = HoverBtn::None;
	update();
	Ui::RpWidget::leaveEventHook(e);
}

// ----------------------------------------------------
// JoinMeetingDialog join-meeting dialog
// ----------------------------------------------------

JoinMeetingDialog::JoinMeetingDialog(
		QWidget *parent,
		const QString &initialMeetingId,
		std::optional<OpenMeeting::MeetingSettings> meetingSettings,
		OpenMeeting::SessionManager *session)
	: MeetingUI::Window::AppDialog(parent, [] {
		MeetingUI::Window::AppDialogOptions opts;
		opts.preferredSize = QSize(460, 560);
		opts.cornerRadius = 14;
		opts.resizable = false;
		opts.showMinimizeButton = false;
		opts.showMaximizeButton = false;
		opts.showCloseButton = true;
		opts.useBuiltInTitleBar = true;
		opts.adaptiveScroll = true;
		opts.enableEffectBackdrop = true;
		opts.effectScene = Cohavora::Effects::Scene::Panel;
		opts.coverage = MeetingUI::Window::SurfaceCoverage::FullWindow;
		return opts;
	}())
	, _meetingSettings(std::move(meetingSettings))
	, _session(session ? session : &OpenMeeting::SessionManager::instance()) {
	setDialogTitle(QCoreApplication::translate("MeetingUI", "Join Meeting"));
	setObjectName(QStringLiteral("joinMeetingDialog"));

	MeetingUI::AppTheme::setStyleVariant(*this, "meeting-main-window-this");

	_closeBtn = findChild<QPushButton *>(QStringLiteral("appDialogCloseButton"));
	if (_closeBtn) _closeBtn->setAutoDefault(false);
	auto *container = contentWidget();
	auto *mainLayout = contentLayout();
	mainLayout->setContentsMargins(28, 12, 28, 20);
	mainLayout->setSpacing(12);

	// Meeting ID input field
	auto idLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Meeting ID"), container);
	MeetingUI::AppTheme::setStyleVariant(*idLabel, "meeting-main-window-idlabel");
	Style::setTypographyRole(*idLabel, Style::TypographyRole::BodyMedium);
	mainLayout->addWidget(idLabel);

	_meetingIdInput = new QLineEdit(container);
	_meetingIdInput->setObjectName(QStringLiteral("joinMeetingId"));
	_meetingIdInput->setAccessibleName(idLabel->text());
	_meetingIdInput->setPlaceholderText(QCoreApplication::translate("MeetingUI", "9-digit meeting ID (e.g. 847-123-456)"));
	_meetingIdInput->setText(initialMeetingId);
	_meetingIdInput->setReadOnly(!initialMeetingId.trimmed().isEmpty());
	mainLayout->addWidget(_meetingIdInput);

	// Meeting password input field
	auto pwdLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Meeting Password (Optional)"), container);
	MeetingUI::AppTheme::setStyleVariant(*pwdLabel, "meeting-main-window-pwdlabel");
	Style::setTypographyRole(*pwdLabel, Style::TypographyRole::BodyMedium);
	mainLayout->addWidget(pwdLabel);

	_passwordInput = new QLineEdit(container);
	_passwordInput->setObjectName(QStringLiteral("joinPassword"));
	_passwordInput->setAccessibleName(pwdLabel->text());
	_passwordInput->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Enter the password if required"));
	_passwordInput->setEchoMode(QLineEdit::Password);
	mainLayout->addWidget(_passwordInput);

	// Display name input field
	auto nameLabel = new QLabel(QCoreApplication::translate("MeetingUI", "Display Name"), container);
	MeetingUI::AppTheme::setStyleVariant(*nameLabel, "meeting-main-window-namelabel");
	Style::setTypographyRole(*nameLabel, Style::TypographyRole::BodyMedium);
	mainLayout->addWidget(nameLabel);

	_displayNameInput = new QLineEdit(container);
	_displayNameInput->setObjectName(QStringLiteral("joinDisplayName"));
	_displayNameInput->setAccessibleName(nameLabel->text());
	_displayNameInput->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Name shown in the meeting"));
	_displayNameInput->setText(_session->nickname());
	mainLayout->addWidget(_displayNameInput);

	// Pre-join audio/video settings
	auto optLayout = new QHBoxLayout();
	_audioMuteBox = new QCheckBox(QCoreApplication::translate("MeetingUI", "Enable microphone on joining"), container);
	_audioMuteBox->setObjectName(QStringLiteral("joinMicrophone"));
	_audioMuteBox->setChecked(_session->mediaPreferences().enableMicrophone);
	_videoMuteBox = new QCheckBox(QCoreApplication::translate("MeetingUI", "Enable camera on joining"), container);
	_videoMuteBox->setObjectName(QStringLiteral("joinCamera"));
	_videoMuteBox->setChecked(_session->mediaPreferences().enableVideo);
	optLayout->addWidget(_audioMuteBox);
	optLayout->addWidget(_videoMuteBox);
	mainLayout->addLayout(optLayout);

	_meetingPolicyLabel = new QLabel(container);
	_meetingPolicyLabel->setWordWrap(true);
	_meetingPolicyLabel->setTextFormat(Qt::PlainText);
	MeetingUI::AppTheme::setStyleVariant(*_meetingPolicyLabel, "meeting-main-window-meetingpolicylabel");
	Style::setTypographyRole(*_meetingPolicyLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_meetingPolicyLabel, Style::SemanticState::Warning);
	if (_meetingSettings && _meetingSettings->disableCameraOnJoin &&
		_meetingSettings->disableMicrophoneOnJoin) {
		_meetingPolicyLabel->setText(QCoreApplication::translate("MeetingUI", "This meeting requires your camera and microphone to be off when joining. Your personal preferences above are still saved."));
	} else if (_meetingSettings && _meetingSettings->disableCameraOnJoin) {
		_meetingPolicyLabel->setText(QCoreApplication::translate("MeetingUI", "This meeting requires your camera to be off when joining. Your personal preferences above are still saved."));
	} else if (_meetingSettings && _meetingSettings->disableMicrophoneOnJoin) {
		_meetingPolicyLabel->setText(QCoreApplication::translate("MeetingUI", "This meeting requires your microphone to be off when joining. Your personal preferences above are still saved."));
	} else {
		_meetingPolicyLabel->hide();
	}
	mainLayout->addWidget(_meetingPolicyLabel);

	_encryptionToggleBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "⚙ Encryption / Security Settings ▾"), container);
	_encryptionToggleBtn->setObjectName(QStringLiteral("joinEncryptionToggle"));
	_encryptionToggleBtn->setAutoDefault(false);
	_encryptionToggleBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Encryption / Security Settings"));
	Style::setControlRole(*_encryptionToggleBtn, Style::ControlRole::Link);
	Style::setSizeVariant(*_encryptionToggleBtn, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_encryptionToggleBtn, Style::TypographyRole::Caption);
	mainLayout->addWidget(_encryptionToggleBtn);
	_encryptionWidget = new QWidget(container);
	_encryptionWidget->setObjectName(QStringLiteral("joinEncryptionWidget"));
	Style::setSurfaceRole(*_encryptionWidget, Style::SurfaceRole::ContentTransparent);
	_encryptionWidget->setAutoFillBackground(false);
	auto encryptionLayout = new QVBoxLayout(_encryptionWidget);
	encryptionLayout->setContentsMargins(0, 2, 0, 2);
	encryptionLayout->setSpacing(8);
	_encryptionRequired = new QCheckBox(QCoreApplication::translate("MeetingUI", "Require end-to-end encryption for this session"), _encryptionWidget);
	_encryptionRequired->setObjectName(QStringLiteral("e2eeRequired"));
	encryptionLayout->addWidget(_encryptionRequired);
	auto encryptionInfo = new QLabel(QCoreApplication::translate("MeetingUI", "Use the same encryption key as the other participants. Share it through a trusted channel. The key is not saved. Participant and connection metadata remain visible to the service."), _encryptionWidget);
	encryptionInfo->setWordWrap(true);
	Style::setTypographyRole(*encryptionInfo, Style::TypographyRole::Caption);
	Style::setSemanticState(*encryptionInfo, Style::SemanticState::Muted);
	encryptionLayout->addWidget(encryptionInfo);
	auto encryptionProfile = new QLabel(QCoreApplication::translate("MeetingUI", "Encrypted meetings support VP8 and H264. Auto uses VP8; select a supported codec in Settings for camera and screen sharing."), _encryptionWidget);
	encryptionProfile->setWordWrap(true);
	Style::setTypographyRole(*encryptionProfile, Style::TypographyRole::Caption);
	Style::setSemanticState(*encryptionProfile, Style::SemanticState::Muted);
	encryptionLayout->addWidget(encryptionProfile);
	_encryptionKeyInput = new QLineEdit(_encryptionWidget);
	_encryptionKeyInput->setObjectName(QStringLiteral("e2eeKeyInput"));
	_encryptionKeyInput->setAccessibleName(QCoreApplication::translate("MeetingUI", "Encryption key"));
	_encryptionKeyInput->setPlaceholderText(QCoreApplication::translate("MeetingUI", "ASCII encryption key (not the meeting password)"));
	_encryptionKeyInput->setEchoMode(QLineEdit::Password);
	_encryptionKeyInput->setInputMethodHints(Qt::ImhHiddenText | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText);
	_encryptionKeyInput->setContextMenuPolicy(Qt::NoContextMenu);
	_encryptionKeyInput->setMaxLength(4097);
	_encryptionKeyInput->setEnabled(false);
	encryptionLayout->addWidget(_encryptionKeyInput);
	_encryptionWidget->hide();
	mainLayout->addWidget(_encryptionWidget);
	_encryptionError = new QLabel(container);
	_encryptionError->setObjectName(QStringLiteral("e2eeInputError"));
	_encryptionError->setWordWrap(true);
	AppTheme::setStyleVariant(*_encryptionError, "meeting-main-window-meetingpolicylabel");
	Style::setTypographyRole(*_encryptionError, Style::TypographyRole::Caption);
	Style::setSemanticState(*_encryptionError, Style::SemanticState::Danger);
	mainLayout->addWidget(_encryptionError);
	connect(_encryptionToggleBtn, &QPushButton::clicked, this, [this] {
		const bool expanded = _encryptionWidget->isHidden();
		_encryptionWidget->setVisible(expanded);
		_encryptionToggleBtn->setText(QCoreApplication::translate("MeetingUI", expanded ? "⚙ Encryption / Security Settings ▴" : "⚙ Encryption / Security Settings ▾"));
		scheduleFormFit();
	});
	connect(_encryptionRequired, &QCheckBox::toggled, this, [this](bool required) {
		if (required) livekit::MarkSensitiveMemoryUsed();
		_encryptionKeyInput->setEnabled(required && !_globalEncryption && !_isLoading);
		if (!required) clearEncryptionEditor();
		revokeEncryptionRequest();
		if (!_globalEncryption) {
			_encryptionError->clear();
			_encryptionError->hide();
		}
		scheduleFormFit();
	});
	connect(_session, &OpenMeeting::SessionManager::meetingSecurityPreferencesChanged, this, [this] {
		// Revalidate pending admission against the current usable defaults.
		revokeEncryptionRequest();
		clearEncryptionEditor();
		updateEncryptionDefaults();
	});
	connect(_session, &OpenMeeting::SessionManager::authenticationReset, this, [this] { reject(); });

	// Collapsible manual/advanced direct connection settings
	const bool forceDirectManual = _session && _session->isLocalOnlyGuestSession();
	_manualToggleBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI",
			forceDirectManual ? "⚙ Advanced LiveKit Connection ▴" : "⚙ Advanced LiveKit Connection ▾"),
		container);
	_manualToggleBtn->setObjectName("linkBtn");
	_manualToggleBtn->setAutoDefault(false);
	_manualToggleBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Advanced LiveKit Connection"));
	Style::setControlRole(*_manualToggleBtn, Style::ControlRole::Link);
	Style::setSizeVariant(*_manualToggleBtn, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_manualToggleBtn, Style::TypographyRole::Caption);
	connect(_manualToggleBtn, &QPushButton::clicked, this, &JoinMeetingDialog::toggleManualServer);
	mainLayout->addWidget(_manualToggleBtn);
	_manualToggleBtn->setVisible(forceDirectManual || initialMeetingId.trimmed().isEmpty());

	_manualWidget = new QWidget(container);
	Style::setSurfaceRole(*_manualWidget, Style::SurfaceRole::ContentTransparent);
	_manualWidget->setAutoFillBackground(false);
	auto manLayout = new QVBoxLayout(_manualWidget);
	manLayout->setContentsMargins(0, 2, 0, 2);
	manLayout->setSpacing(4);

	_serverUrlInput = new QLineEdit(_manualWidget);
	_serverUrlInput->setObjectName(QStringLiteral("joinServerUrl"));
	_serverUrlInput->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server URL"));
	_serverUrlInput->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Server URL (e.g. ws://127.0.0.1:7880)"));
	_serverUrlInput->setText("ws://127.0.0.1:7880");

	_tokenInput = new QLineEdit(_manualWidget);
	_tokenInput->setObjectName(QStringLiteral("joinToken"));
	_tokenInput->setAccessibleName(QCoreApplication::translate("MeetingUI", "Custom LiveKit Token"));
	_tokenInput->setPlaceholderText(QCoreApplication::translate("MeetingUI",
		forceDirectManual ? "Custom LiveKit Token" : "Custom LiveKit Token (Optional)"));

	manLayout->addWidget(_serverUrlInput);
	manLayout->addWidget(_tokenInput);
	_manualWidget->setVisible(forceDirectManual);
	mainLayout->addWidget(_manualWidget);
	updateEncryptionDefaults();

	// Status / error message
	_statusLabel = new QLabel(container);
	_statusLabel->setObjectName(QStringLiteral("joinStatus"));
	MeetingUI::AppTheme::setStyleVariant(*_statusLabel, "meeting-main-window-statuslabel");
	Style::setTypographyRole(*_statusLabel, Style::TypographyRole::Caption);
	_statusLabel->setAlignment(Qt::AlignCenter);
	_statusLabel->setWordWrap(true);
	_statusLabel->setMinimumHeight(32);
	_statusLabel->setVisible(false);
	mainLayout->addWidget(_statusLabel);

	// Bottom button bar
	_cancelBtn = addActionButton(
		QCoreApplication::translate("MeetingUI", "Cancel"),
		Style::ControlRole::Secondary,
		false);
	_cancelBtn->setObjectName("cancelBtn");
	_cancelBtn->setAutoDefault(false);
	_joinBtn = addActionButton(
		QCoreApplication::translate("MeetingUI", "Join Meeting"),
		Style::ControlRole::Primary,
		true);
	_joinBtn->setObjectName("joinBtn");

	connect(_cancelBtn, &QPushButton::clicked, this, &MeetingUI::Window::AppDialog::reject);
	connect(_joinBtn, &QPushButton::clicked, this, &JoinMeetingDialog::onJoinClicked);
}

JoinMeetingDialog::~JoinMeetingDialog() {
	MeetingUI::Platform::DisconnectUiaForWidgetTree(this);
	clearEncryptionEditor();
	revokeEncryptionRequest();
	MeetingUI::Platform::ScheduleUiaIdleCleanup();
}

void JoinMeetingDialog::showEvent(QShowEvent *e) {
	const bool firstExplicitShow = !_initialFitDone && (!e || !e->spontaneous());
	if (firstExplicitShow) {
		_initialFitDone = true;
		fitFormToScreen();
	}
	MeetingUI::Window::AppDialog::showEvent(e);
	if (firstExplicitShow && _session && _session->isLocalOnlyGuestSession() &&
		_tokenInput && _tokenInput->isVisible()) {
		_tokenInput->setFocus();
	}
	scheduleFormFit();
}

void JoinMeetingDialog::scheduleFormFit() {
	if (!isVisible() || _formFitPending) return;
	_formFitPending = true;
	// Measure after visibility and wrapped-text changes reach the inner layout.
	QTimer::singleShot(0, this, [this] {
		_formFitPending = false;
		if (isVisible()) fitFormToScreen();
	});
}

void JoinMeetingDialog::fitFormToScreen() {
#ifdef Q_OS_LINUX
	if (isMaximized() || isFullScreen()) return;
#endif
	auto *scroll = findChild<QScrollArea *>(QStringLiteral("adaptiveDialogScroll"));
	if (!scroll || !scroll->widget()) return;
	auto *content = scroll->widget();
	auto *card = contentWidget();
	if (!content->layout() || !card || !card->layout()) return;
	auto *titleBar = titleBarWidget();
	auto *footerBar = findChild<QWidget *>(QStringLiteral("appDialogFooterBar"));
	const int titleBarH = (titleBar && titleBar->isVisibleTo(this))
		? std::max({titleBar->height(), titleBar->minimumHeight(), titleBar->sizeHint().height()})
		: 0;
	const int footerBarH = (footerBar && footerBar->isVisibleTo(this))
		? std::max({footerBar->height(), footerBar->minimumHeight(), footerBar->sizeHint().height()})
		: 0;
	const int chromeH = titleBarH + footerBarH;
	auto *targetScreen = screen();
	const auto available = targetScreen
		? targetScreen->availableGeometry().adjusted(16, 32, -16, -32)
		: QRect(pos(), QSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX));
	const auto applyDensity = [&](bool compact) {
		card->layout()->setContentsMargins(compact ? 20 : 28, compact ? 8 : 12,
			compact ? 20 : 28, compact ? 12 : 20);
		card->layout()->setSpacing(compact ? 8 : 12);
		for (auto *childLayout : content->findChildren<QLayout *>()) {
			childLayout->invalidate();
			childLayout->activate();
		}
		content->layout()->invalidate();
		content->layout()->activate();
	};
	const auto measuredSize = [&](int scrollBarWidth) {
		auto *form = content->layout();
		const auto minimum = form->totalMinimumSize();
		const int width = qMin(available.width(), qMax(460, minimum.width()) + scrollBarWidth);
		const int formWidth = qMax(1, width - scrollBarWidth);
		const int height = form->hasHeightForWidth()
			? form->totalHeightForWidth(formWidth) : form->totalSizeHint().height();
		return QSize(width, qMax(minimum.height(), height) + chromeH);
	};
	applyDensity(false);
	auto desired = measuredSize(0);
	if (desired.height() > available.height()) {
		applyDensity(true);
		desired = measuredSize(0);
	}
	if (desired.height() > available.height()) {
		desired = measuredSize(scroll->verticalScrollBar()->sizeHint().width());
	}
	desired.setHeight(qMin(available.height(), qMax(560, desired.height())));
	if (size() != desired) resize(desired);
	if (targetScreen) {
		move(qBound(available.left(), x(), available.right() - width() + 1),
			qBound(available.top(), y(), available.bottom() - height() + 1));
	}
}

void JoinMeetingDialog::clearEncryptionEditor() {
	if (!_encryptionKeyInput) return;
	_encryptionKeyInput->setText(QString(_encryptionKeyInput->text().size(), QChar(0)));
	_encryptionKeyInput->clear();
}

void JoinMeetingDialog::revokeEncryptionRequest() {
	if (_encryptionRequest) _encryptionRequest->Revoke();
	_encryptionRequest.reset();
}

void JoinMeetingDialog::updateEncryptionDefaults() {
	const bool previousGlobal = _globalEncryption;
	_globalEncryption = _session->meetingSecurityPreferences().allMeetingsE2ee &&
		_session->hasMeetingEncryptionKey();
	_encryptionToggleBtn->setEnabled(!_globalEncryption && !_isLoading);
	_encryptionToggleBtn->setToolTip(_globalEncryption ? QCoreApplication::translate("MeetingUI", "End-to-end encryption for all meetings is enabled in Settings.") : QString());
	if (_globalEncryption || previousGlobal) {
		revokeEncryptionRequest();
		clearEncryptionEditor();
		_encryptionRequired->setChecked(_globalEncryption);
		_encryptionWidget->hide();
		_encryptionToggleBtn->setText(QCoreApplication::translate("MeetingUI", "⚙ Encryption / Security Settings ▾"));
	}
	_encryptionRequired->setEnabled(!_globalEncryption && !_isLoading);
	_encryptionKeyInput->setEnabled(!_globalEncryption && !_isLoading && _encryptionRequired->isChecked());
	_encryptionError->setText(_globalEncryption ? QCoreApplication::translate("MeetingUI",
		"Using the encryption key configured for all meetings in Settings.") : QString());
	_encryptionError->setVisible(_globalEncryption);
	scheduleFormFit();
}

bool JoinMeetingDialog::prepareEncryptionRequest() {
	livekit::MeetingEncryptionRequest request;
	try {
		if (_globalEncryption) {
			request = _session->meetingEncryptionRequest(OpenMeeting::MeetingEncryptionEntry::JoinMeeting);
		} else if (_encryptionRequired->isChecked()) {
			auto text = _encryptionKeyInput->text();
			auto bytes = text.toUtf8();
			text.fill(QChar(0));
			const auto cleanup = qScopeGuard([&] {
				if (!bytes.isEmpty()) OPENSSL_cleanse(bytes.data(), static_cast<size_t>(bytes.size()));
			});
			request.mode = livekit::MeetingEncryptionMode::Required;
			request.secret = livekit::MeetingSecretHandle::Create(std::vector<uint8_t>(bytes.begin(), bytes.end()));
		}
		request.Validate();
	} catch (const livekit::EncryptionRequestException &) {
		if (_joinTiming) _joinTiming->Finish(livekit::diagnostic::Outcome::Failure);
		if (_pageTiming) _pageTiming->Finish(livekit::diagnostic::Outcome::Failure);
		revokeEncryptionRequest();
		_encryptionError->setText(QCoreApplication::translate("MeetingUI",
			_globalEncryption
				? "Set an encryption key in Settings > Security before joining."
				: "Enter 1 to 4096 printable ASCII characters. Unicode keys are not supported."));
		_encryptionError->show();
		if (!_globalEncryption) {
			_encryptionWidget->show();
			_encryptionToggleBtn->setText(QCoreApplication::translate("MeetingUI", "⚙ Encryption / Security Settings ▴"));
			_encryptionKeyInput->setFocus();
		}
		scheduleFormFit();
		return false;
	}
	revokeEncryptionRequest();
	_encryptionRequest = std::move(request);
	if (!_globalEncryption) {
		_encryptionError->clear();
		_encryptionError->hide();
	}
	scheduleFormFit();
	return true;
}

std::optional<livekit::MeetingEncryptionRequest> JoinMeetingDialog::takeEncryptionRequest() {
	return std::exchange(_encryptionRequest, std::nullopt);
}

void JoinMeetingDialog::setMeetingPassword(const QString &password) {
	_passwordInput->setText(password);
}

void JoinMeetingDialog::accept() {
	if (!_encryptionRequest && !prepareEncryptionRequest()) return;
	clearEncryptionEditor();
	MeetingUI::Window::AppDialog::accept();
}

void JoinMeetingDialog::toggleManualServer() {
	bool isVisible = _manualWidget->isVisible();
	_manualWidget->setVisible(!isVisible);
	_manualToggleBtn->setText(!isVisible ? QCoreApplication::translate("MeetingUI", "⚙ Advanced LiveKit Connection ▴") : QCoreApplication::translate("MeetingUI", "⚙ Advanced LiveKit Connection ▾"));
	scheduleFormFit();
}

void JoinMeetingDialog::reject() {
	if (_pageTiming) _pageTiming->Finish(livekit::diagnostic::Outcome::Cancelled);
	if (_joinTiming) _joinTiming->Finish(livekit::diagnostic::Outcome::Cancelled);
	_isCancelled = true;
	_isLoading = false;
	clearEncryptionEditor();
	revokeEncryptionRequest();
	MeetingUI::Window::AppDialog::reject();
}

void JoinMeetingDialog::closeEvent(QCloseEvent *e) {
	if (_joinTiming) _joinTiming->Finish(livekit::diagnostic::Outcome::Cancelled);
	if (_pageTiming) _pageTiming->Finish(livekit::diagnostic::Outcome::Cancelled);
	_isCancelled = true;
	_isLoading = false;
	clearEncryptionEditor();
	revokeEncryptionRequest();
	MeetingUI::Window::AppDialog::closeEvent(e);
}

void JoinMeetingDialog::setLoading(bool loading, const QString &statusText) {
	_isLoading = loading;
	if (_joinBtn) _joinBtn->setEnabled(!loading);
	if (_cancelBtn) _cancelBtn->setEnabled(!loading);
	if (_closeBtn) _closeBtn->setEnabled(!loading);
	if (_meetingIdInput) _meetingIdInput->setEnabled(!loading);
	if (_passwordInput) _passwordInput->setEnabled(!loading);
	if (_displayNameInput) _displayNameInput->setEnabled(!loading);
	if (_manualToggleBtn) _manualToggleBtn->setEnabled(!loading);
	if (_manualWidget) _manualWidget->setEnabled(!loading);
	if (_encryptionToggleBtn) _encryptionToggleBtn->setEnabled(!loading && !_globalEncryption);
	if (_encryptionWidget) _encryptionWidget->setEnabled(!loading && !_globalEncryption);

	if (loading) {
		if (_joinBtn) _joinBtn->setText(QCoreApplication::translate("MeetingUI", "Joining..."));
		if (_statusLabel) {
			MeetingUI::AppTheme::setStyleVariant(*_statusLabel, "meeting-main-window-statuslabel-2");
			Style::setSemanticState(*_statusLabel, Style::SemanticState::Accent);
			_statusLabel->setText(statusText.isEmpty() ? QCoreApplication::translate("MeetingUI", "Processing join request...") : statusText);
			_statusLabel->setVisible(true);
		}
	} else {
		if (_joinBtn) _joinBtn->setText(QCoreApplication::translate("MeetingUI", "Join Meeting"));
	}
	scheduleFormFit();
}

void JoinMeetingDialog::showError(const QString &msg) {
	if (_pageTiming) _pageTiming->Finish(livekit::diagnostic::Outcome::Failure);
	if (_joinTiming) _joinTiming->Finish(livekit::diagnostic::Outcome::Failure);
	if (!_statusLabel) return;
	MeetingUI::AppTheme::setStyleVariant(*_statusLabel, "meeting-main-window-statuslabel-3");
	Style::setSemanticState(*_statusLabel, Style::SemanticState::Danger);
	_statusLabel->setText(msg);
	_statusLabel->setVisible(!msg.isEmpty());
	scheduleFormFit();
}

void JoinMeetingDialog::onJoinClicked() {
	if (_isLoading) return;
	_joinTiming = std::make_shared<livekit::diagnostic::UiTimingMeasurement>(
		livekit::diagnostic::TimingMetric::JoinReady, livekit::diagnostic::TimingScene::Meeting);
	_pageTiming = std::make_shared<livekit::diagnostic::UiTimingMeasurement>(
		livekit::diagnostic::TimingMetric::UiFirstPaint, livekit::diagnostic::TimingScene::Meeting);

	// 1. Check whether advanced manual direct connection mode is enabled
	_isManualConnection = _manualWidget && _manualWidget->isVisible()
		&& _tokenInput && !_tokenInput->text().trimmed().isEmpty();
	if (_isManualConnection) {
		_resolvedServerUrl = _serverUrlInput ? _serverUrlInput->text().trimmed() : QString();
		_resolvedToken = _tokenInput ? _tokenInput->text().trimmed() : QString();
		_cleanMeetingId = _meetingIdInput ? _meetingIdInput->text().trimmed() : QString();
		if (_cleanMeetingId.isEmpty()) {
			_cleanMeetingId = "livekit_room";
		}
		if (_resolvedServerUrl.isEmpty()) {
			showError(QCoreApplication::translate("MeetingUI", "Enter a LiveKit server URL for a direct connection"));
			return;
		}
		if (!prepareEncryptionRequest()) return;
		persistMediaPreferences();
		accept();
		return;
	}

	if (_session && _session->isLocalOnlyGuestSession()) {
		if (_manualWidget && !_manualWidget->isVisible()) {
			toggleManualServer();
		}
		showError(QCoreApplication::translate("MeetingUI",
			"Offline guest mode requires a LiveKit Server URL and Custom LiveKit Token, or reconnect when the business server is reachable."));
		if (_tokenInput) _tokenInput->setFocus();
		return;
	}

	// 2. Standard meeting join flow
	QString rawId = _meetingIdInput ? _meetingIdInput->text().trimmed() : QString();
	_cleanMeetingId = rawId;
	_cleanMeetingId.remove('-').remove(' ');

	if (_cleanMeetingId.isEmpty()) {
		showError(QCoreApplication::translate("MeetingUI", "Enter a valid meeting ID"));
		if (_meetingIdInput) _meetingIdInput->setFocus();
		return;
	}
	if (!prepareEncryptionRequest()) return;

	const QString password = _passwordInput ? _passwordInput->text() : QString();
	auto &session = *_session;

	setLoading(true, QCoreApplication::translate("MeetingUI", "Checking meeting access..."));

	QPointer<JoinMeetingDialog> self = this;

	// Phase 1: Join meeting validation (prefer inline LiveKit credentials when provided)
	session.httpClient().joinMeetingWithCredentials(_cleanMeetingId, password, [self](bool ok, const OpenMeeting::LiveKitAuthInfo &joinAuth, const OpenMeeting::HttpError &err) {
		if (!self || self->_isCancelled) {
			return;
		}
		if (!ok) {
			self->revokeEncryptionRequest();
			self->setLoading(false);
			if (err.message.contains("user already in meeting", Qt::CaseInsensitive) || err.code == 200001) {
				self->showError(QCoreApplication::translate("MeetingUI", "This account is already in the meeting. Use Guest Access or sign in with another account to join."));
			} else {
				self->showError(QCoreApplication::translate("MeetingUI", "Meeting access check failed: %1").arg(OpenMeeting::localizedServerErrorMessage(err, QCoreApplication::translate("MeetingUI", "The meeting does not exist or the network is unreachable"))));
			}
			return;
		}

		auto finalizeCredentials = [self](const OpenMeeting::LiveKitAuthInfo &auth) {
			self->setLoading(false);
			if (!self->_encryptionRequest ||
				!self->_session->applyRoomEncryptionPolicy(auth.e2eeRequired, *self->_encryptionRequest)) {
				self->revokeEncryptionRequest();
				self->showError(QCoreApplication::translate("MeetingUI",
					"Unable to confirm encryption policy or obtain the required meeting key."));
				return;
			}
			self->_resolvedServerUrl = auth.url;
			self->_resolvedToken = auth.token;

			self->persistMediaPreferences();
			self->accept();
		};

		if (!joinAuth.url.isEmpty() && !joinAuth.token.isEmpty()) {
			finalizeCredentials(joinAuth);
			return;
		}

		self->setLoading(true, QCoreApplication::translate("MeetingUI", "Requesting LiveKit credentials..."));

		// Phase 2 fallback: Exchange for LiveKit token and URL when join_meeting omits inline credentials
		auto &sess = *self->_session;
		sess.httpClient().getMeetingToken(self->_cleanMeetingId, [self, finalizeCredentials](bool tokenOk, const OpenMeeting::LiveKitAuthInfo &auth, const OpenMeeting::HttpError &tokenErr) {
			if (!self || self->_isCancelled) {
				return;
			}
			if (!tokenOk || auth.url.isEmpty() || auth.token.isEmpty()) {
				self->setLoading(false);
				self->revokeEncryptionRequest();
				self->showError(QCoreApplication::translate("MeetingUI", "Unable to obtain credentials: %1").arg(OpenMeeting::localizedServerErrorMessage(tokenErr, QCoreApplication::translate("MeetingUI", "Invalid credentials response"))));
				return;
			}
			finalizeCredentials(auth);
		});
	});
}

void JoinMeetingDialog::persistMediaPreferences() {
	auto &session = *_session;
	if (_audioMuteBox) session.setEnableMicrophone(_audioMuteBox->isChecked());
	if (_videoMuteBox) session.setEnableVideo(_videoMuteBox->isChecked());
}

QString JoinMeetingDialog::serverUrl() const {
	return _resolvedServerUrl;
}

QString JoinMeetingDialog::token() const {
	return _resolvedToken;
}

QString JoinMeetingDialog::meetingId() const {
	return _cleanMeetingId;
}

QString JoinMeetingDialog::password() const {
	return _passwordInput ? _passwordInput->text().trimmed() : QString();
}

QString JoinMeetingDialog::displayName() const {
	const QString name = _displayNameInput ? _displayNameInput->text().trimmed() : QString();
	return name.isEmpty() ? QCoreApplication::translate("MeetingUI", "Participant") : name;
}

bool JoinMeetingDialog::isAudioMuted() const {
	return _audioMuteBox && !_audioMuteBox->isChecked();
}

bool JoinMeetingDialog::isVideoMuted() const {
	return _videoMuteBox && !_videoMuteBox->isChecked();
}

void JoinMeetingDialog::mousePressEvent(QMouseEvent *e) {
	MeetingUI::Window::AppDialog::mousePressEvent(e);
}

void JoinMeetingDialog::mouseMoveEvent(QMouseEvent *e) {
	MeetingUI::Window::AppDialog::mouseMoveEvent(e);
}

// ----------------------------------------------------
// MeetingMainWindow main window (based on TDeskTop native WindowHelper architecture)
// ----------------------------------------------------

MeetingMainWindow::MeetingMainWindow(QWidget *parent)
	: Ui::RpWidget(parent) {
	setObjectName("MeetingMainWindow");
	Style::setSurfaceRole(*this, Style::SurfaceRole::WindowRoot);
	AppTheme::markStyleMigrated(*this);
	setWindowTitle(AppBranding::displayName());
	resize(1040, 660);
	setMinimumSize(900, 580);
	if (!parent) {
		AppTheme::centerOnScreen(*this);
	}
	setMouseTracking(true);

	// Frameless window while preserving native system window behavior
	setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint | Qt::WindowMinMaxButtonsHint);

	auto &session = OpenMeeting::SessionManager::instance();
	_meetingCatalog = new OpenMeeting::MeetingCatalogController(session, this);
	_agentCoordinator = std::make_shared<OpenMeeting::AgentCoordinator>(session);
	_agentCoordinator->attachCatalog(_meetingCatalog);
	setupContactsAndCallRuntime();
	OpenMeeting::AgentHostSettingsBridge hostBridge;
	hostBridge.getTheme = []() {
		return AppTheme::themeId(AppTheme::selectedTheme());
	};
	hostBridge.setTheme = [](const QString &themeId) {
		AppTheme::setTheme(AppTheme::themeFromId(themeId));
		return true;
	};
	hostBridge.getVisualEffectMode = []() {
		return AppTheme::visualModeId(AppTheme::visualMode());
	};
	hostBridge.setVisualEffectMode = [](const QString &modeId) {
		const QString norm = modeId.trimmed().toLower();
		if (norm == QStringLiteral("custom")) {
			return false;
		}
		AppTheme::setVisualMode(AppTheme::visualModeFromId(norm));
		return true;
	};
	hostBridge.getPanelOpacityPercent = []() {
		return std::clamp(72 + Style::previewGlassOpacityDelta(), 40, 100);
	};
	hostBridge.setPanelOpacityPercent = [](int percent) {
		const int clamped = std::clamp(percent, 40, 100);
		const int delta = clamped - 72;
		Style::setPreviewGlassOpacityDelta(delta);
		QSettings settings;
		const QString key = QStringLiteral("ui/panelOpacityDelta");
		if (!settings.contains(key) || settings.value(key).toInt() != delta) {
			settings.setValue(key, delta);
		}
		AppTheme::notifyGlassOpacityChanged();
		return true;
	};
	hostBridge.getLanguage = []() {
		return AppTranslation::languageId(AppTranslation::selectedLanguage());
	};
	hostBridge.getEffectiveLanguage = []() {
		return AppTranslation::languageId(AppTranslation::effectiveLanguage());
	};
	hostBridge.setLanguage = [mainWinOwner = QPointer<MeetingMainWindow>(this)](const QString &langId) {
		const auto lang = AppTranslation::languageFromId(langId);
		AppTranslation::setLanguage(lang);
		QApplication::setLayoutDirection(Qt::LeftToRight);
		if (mainWinOwner && mainWinOwner->_translationDownloader) {
			const auto effective = AppTranslation::effectiveLanguage();
			if (!AppTranslation::isLanguageAvailableLocally(effective)) {
				mainWinOwner->_translationDownloader->setServerBaseUrl(
					OpenMeeting::SessionManager::instance().serverBaseUrl());
				mainWinOwner->_translationDownloader->ensureLanguageAvailable(effective);
			}
		}
		return true;
	};
	const auto ensureUpdateService = [this]() -> Cohavora::Update::UpdateService * {
		if (!_updateService) {
			_updateService = new Cohavora::Update::UpdateService(
				Cohavora::Update::UpdateService::BuildConfiguration(),
				QCoreApplication::applicationVersion(),
				this);
			connect(_updateService, &Cohavora::Update::UpdateService::installerStarted, this, [this] {
				enableInstallerQuitBypass();
			});
		}
		return _updateService;
	};
	const auto describeUpdateState = [ensureUpdateService]() -> QJsonObject {
		auto *svc = ensureUpdateService();
		using State = Cohavora::Update::State;
		using Error = Cohavora::Update::Error;
		auto stateName = [](State s) {
			switch (s) {
			case State::Idle: return QStringLiteral("idle");
			case State::Checking: return QStringLiteral("checking");
			case State::UpToDate: return QStringLiteral("up_to_date");
			case State::Available: return QStringLiteral("available");
			case State::Downloading: return QStringLiteral("downloading");
			case State::Ready: return QStringLiteral("ready");
			case State::Verifying: return QStringLiteral("verifying");
			case State::InstallerStarted: return QStringLiteral("installer_started");
			case State::Failed: return QStringLiteral("failed");
			case State::Exported: return QStringLiteral("exported");
			}
			return QStringLiteral("idle");
		};
		auto errorName = [](Error e) {
			switch (e) {
			case Error::None: return QStringLiteral("none");
			case Error::NotConfigured: return QStringLiteral("not_configured");
			case Error::InvalidConfiguration: return QStringLiteral("invalid_configuration");
			case Error::Network: return QStringLiteral("network");
			case Error::InvalidManifest: return QStringLiteral("invalid_manifest");
			case Error::Disk: return QStringLiteral("disk");
			case Error::Integrity: return QStringLiteral("integrity");
			case Error::Launch: return QStringLiteral("launch");
			}
			return QStringLiteral("none");
		};
		QJsonObject obj;
		obj.insert(QStringLiteral("appName"), QCoreApplication::applicationName().trimmed().isEmpty()
			? AppBranding::name() : QCoreApplication::applicationName());
		const QString ver = QCoreApplication::applicationVersion().trimmed();
		obj.insert(QStringLiteral("currentVersion"), ver.isEmpty() ? QStringLiteral("Development Build") : ver);
		obj.insert(QStringLiteral("checksConfigured"), svc->checksConfigured());
		obj.insert(QStringLiteral("state"), stateName(svc->state()));
		obj.insert(QStringLiteral("error"), errorName(svc->error()));
		if (!svc->release().version.isEmpty()) {
			obj.insert(QStringLiteral("availableVersion"), svc->release().version);
		}
		if (!svc->release().notes.isEmpty()) {
			obj.insert(QStringLiteral("releaseNotes"), svc->release().notes);
		}
		return obj;
	};
	hostBridge.getAppUpdateStatus = describeUpdateState;
	hostBridge.performAppUpdateAction = [ensureUpdateService, describeUpdateState](const QString &action) -> QJsonObject {
		auto *svc = ensureUpdateService();
		using State = Cohavora::Update::State;
		if (action == QStringLiteral("check")) {
			svc->check();
			QJsonObject res = describeUpdateState();
			res.insert(QStringLiteral("ok"), true);
			return res;
		}
		if (action == QStringLiteral("download")) {
			if (svc->state() != State::Available) {
				QJsonObject err;
				err.insert(QStringLiteral("ok"), false);
				err.insert(QStringLiteral("error"), QStringLiteral("No downloadable update is currently available. Check for updates first."));
				return err;
			}
			svc->download();
			QJsonObject res = describeUpdateState();
			res.insert(QStringLiteral("ok"), true);
			return res;
		}
		if (action == QStringLiteral("install")) {
			if (svc->state() != State::Ready) {
				QJsonObject err;
				err.insert(QStringLiteral("ok"), false);
				err.insert(QStringLiteral("error"), QStringLiteral("Update package is not downloaded/verified yet."));
				return err;
			}
			const bool started = svc->launchInstaller();
			QJsonObject res = describeUpdateState();
			res.insert(QStringLiteral("ok"), started);
			if (!started) {
				res.insert(QStringLiteral("error"), QStringLiteral("Failed to start installer."));
			}
			return res;
		}
		if (action == QStringLiteral("cancel")) {
			svc->cancel();
			QJsonObject res = describeUpdateState();
			res.insert(QStringLiteral("ok"), true);
			return res;
		}
		QJsonObject err;
		err.insert(QStringLiteral("ok"), false);
		err.insert(QStringLiteral("error"), QStringLiteral("Unsupported update action."));
		return err;
	};
	const QPointer<MeetingMainWindow> mainWinOwner(this);
	hostBridge.joinMeetingFromLobby = [mainWinOwner](
			const QString &meetingId,
			const QString &password,
			const QString &displayName) -> QJsonObject {
		if (!mainWinOwner) {
			QJsonObject res;
			res.insert(QStringLiteral("ok"), false);
			res.insert(QStringLiteral("error"), QStringLiteral("Main window is no longer available."));
			return res;
		}
		return mainWinOwner->startLobbyJoinMeeting(meetingId, password, displayName);
	};
	hostBridge.startQuickMeetingFromLobby = [mainWinOwner](
			const QString &title,
			int durationMinutes) -> QJsonObject {
		if (!mainWinOwner) {
			QJsonObject res;
			res.insert(QStringLiteral("ok"), false);
			res.insert(QStringLiteral("error"), QStringLiteral("Main window is no longer available."));
			return res;
		}
		return mainWinOwner->startLobbyQuickMeeting(title, durationMinutes);
	};
	_agentCoordinator->setHostSettingsBridge(std::move(hostBridge));
	initLayout();
	initSystemTray();
#ifdef Q_OS_LINUX
	installLinuxWindowFrame(*this, {
		.radius = kWindowCornerRadius,
		.xcbClientShadow = true,
		.captionHitTest = [this](QPoint position) {
			return isTitleBarDragPosition(position);
		},
	});
#endif
	connect(&session,
	        &OpenMeeting::SessionManager::sessionInvalidated,
	        this,
	        &MeetingMainWindow::onSessionInvalidated,
	        Qt::QueuedConnection);
	connect(_meetingCatalog, &OpenMeeting::MeetingCatalogController::detailChanged,
		this, [this] { handlePendingMeetingEntryDetail(); });
	connect(&session, &OpenMeeting::SessionManager::authenticationReset,
		this, [this](quint64) {
			clearPendingMeetingEntry();
			InitialsAvatarPainter::clearAvatarCache();
			if (_eventStream) _eventStream->stop();
			dismissIncomingCallUi();
			if (_outgoingCallOverlay) _outgoingCallOverlay->dismiss();
			_activeMeetingCoordinator = nullptr;
			if (_trayController) _trayController->updateInMeetingState(false);
			if (_presenceWatch) _presenceWatch->setLocalInMeeting(false);
			syncActiveMeetingBanner();
			syncMultiDeviceBanner();
			syncGuestWorkspaceMode();
			syncAccountBadge();
			syncJoinPresets();
			updateContactsNavBadge();
		});
	connect(&session, &OpenMeeting::SessionManager::loggedIn,
		this, [this](const OpenMeeting::UserInfo &) {
			const auto &sess = OpenMeeting::SessionManager::instance();
			syncGuestWorkspaceMode();
			syncAccountBadge();
			syncJoinPresets();
			syncMultiDeviceBanner();
			if (!sess.isGuestSession()) {
				startEventStreamForSession();
				if (_contactCatalog) _contactCatalog->refreshAll();
			}
		});
	connect(&session, &OpenMeeting::SessionManager::activeSessionsChanged,
		this, [this](const QList<OpenMeeting::ActiveSessionInfo> &) {
			syncMultiDeviceBanner();
		});
	connect(&session, &OpenMeeting::SessionManager::currentUserProfileChanged,
		this, [this](const OpenMeeting::UserInfo &) {
			syncAccountBadge();
		});
	connect(&session, &OpenMeeting::SessionManager::loggedOut,
		this, [this] {
			InitialsAvatarPainter::clearAvatarCache();
			if (_eventStream) _eventStream->stop();
			dismissIncomingCallUi();
			if (_outgoingCallOverlay) _outgoingCallOverlay->dismiss();
			_activeMeetingCoordinator = nullptr;
			if (_trayController) _trayController->updateInMeetingState(false);
			if (_presenceWatch) _presenceWatch->setLocalInMeeting(false);
			syncActiveMeetingBanner();
			syncMultiDeviceBanner();
			syncGuestWorkspaceMode();
			syncAccountBadge();
			syncJoinPresets();
			updateContactsNavBadge();
		});
	connect(&session, &OpenMeeting::SessionManager::preferencesChanged,
		this, [this](const OpenMeeting::MediaPreferences &) {
			syncJoinPresets();
		});
	connect(&session, &OpenMeeting::SessionManager::meetingSecurityPreferencesChanged,
		this, [this] {
			syncJoinPresets();
		});
	connect(&session, &OpenMeeting::SessionManager::workspaceModeConfigurationChanged,
		this, [this] {
			syncSettingsRestartIndicator();
		});
	Theme::observeChanges(*this, [this] {
		refreshThemeVisuals();
	});
}

MeetingMainWindow::~MeetingMainWindow() {
	if (_closeConfirmBox) {
		disconnect(_closeConfirmBox, nullptr, this, nullptr);
		_closeConfirmBox->reject();
		_closeConfirmBox->deleteLater();
		_closeConfirmBox = nullptr;
	}
	if (_restartConfirmBox) {
		disconnect(_restartConfirmBox, nullptr, this, nullptr);
		_restartConfirmBox->reject();
		_restartConfirmBox->deleteLater();
		_restartConfirmBox = nullptr;
	}
	closeSettingsDialog();
	if (_incomingCallWindow) {
		disconnect(_incomingCallWindow, nullptr, this, nullptr);
		_incomingCallWindow->dismiss();
		_incomingCallWindow->close();
		MeetingUI::Platform::DisconnectUiaForWidgetTree(_incomingCallWindow);
		delete _incomingCallWindow;
		_incomingCallWindow = nullptr;
		MeetingUI::Platform::ScheduleUiaIdleCleanup();
	}
	if (_reauthLoginDialog) {
		disconnect(_reauthLoginDialog, nullptr, this, nullptr);
		_reauthLoginDialog->close();
		_reauthLoginDialog->deleteLater();
		_reauthLoginDialog = nullptr;
	}
	clearPendingMeetingEntry();
	MeetingRoomWindow::closeStandaloneNotices();
}

void MeetingMainWindow::setQuitRequestedHandler(std::function<void()> handler) {
	_quitRequestedHandler = std::move(handler);
}

void MeetingMainWindow::setRestartRequestedHandler(std::function<void()> handler) {
	_restartRequestedHandler = std::move(handler);
}

void MeetingMainWindow::setSkipSpontaneousCloseConfirmation(bool skip) {
	_skipSpontaneousCloseConfirmation = skip;
}

void MeetingMainWindow::setSessionEndPending(bool pending) {
	_sessionEndPending = pending;
}

void MeetingMainWindow::enableInstallerQuitBypass() {
	_forceQuit = true;
	_minimizedToTray = false;
	if (_closeConfirmBox) {
		_closeConfirmBox->reject();
	}
}

void MeetingMainWindow::prepareForQuit() {
	_forceQuit = true;
	_sessionEndPending = false;
	_minimizedToTray = false;
	if (_closeConfirmBox) {
		_closeConfirmBox->reject();
	}
	if (_restartConfirmBox) {
		_restartConfirmBox->reject();
	}
	closeSettingsDialog();
	if (_incomingCallWindow) {
		disconnect(_incomingCallWindow, nullptr, this, nullptr);
		_incomingCallWindow->dismiss();
		_incomingCallWindow->close();
		MeetingUI::Platform::DisconnectUiaForWidgetTree(_incomingCallWindow);
		delete _incomingCallWindow;
		_incomingCallWindow = nullptr;
		MeetingUI::Platform::ScheduleUiaIdleCleanup();
	}
	if (_reauthLoginDialog) {
		disconnect(_reauthLoginDialog, nullptr, this, nullptr);
		_reauthLoginDialog->close();
		_reauthLoginDialog->deleteLater();
		_reauthLoginDialog = nullptr;
	}
	if (_trayController) {
		_trayController->setTrayVisible(false);
	}
}

void MeetingMainWindow::restoreFromTray() {
	_minimizedToTray = false;
	show();
	if (isMinimized()) {
		showNormal();
	}
	raise();
	activateWindow();
}

void MeetingMainWindow::initSystemTray() {
	if (_trayController) {
		return;
	}
	_trayController = new SystemTrayController(this);
	connect(_trayController, &SystemTrayController::showMainWindowRequested, this, [this] {
		restoreFromTray();
	});
	connect(_trayController, &SystemTrayController::returnToMeetingRequested, this, [this] {
		if (auto *room = findActiveMeetingRoomWindow()) {
			room->show();
			if (room->isMinimized()) {
				room->showNormal();
			}
			room->raise();
			room->activateWindow();
		} else {
			restoreFromTray();
		}
	});
	connect(_trayController, &SystemTrayController::toggleMuteRequested, this, [this] {
		if (auto *room = findActiveMeetingRoomWindow()) {
			room->toggleLocalAudioMute();
		} else if (_activeMeetingCoordinator &&
				   _activeMeetingCoordinator->state() == OpenMeeting::MeetingState::InMeeting) {
			_activeMeetingCoordinator->setLocalAudioMuted(
				!_activeMeetingCoordinator->isLocalAudioMuted());
		}
	});
	connect(_trayController, &SystemTrayController::openSettingsRequested, this, [this] {
		restoreFromTray();
		openSettingsAtPage(static_cast<int>(SettingsDialog::Page::General), this);
	});
	connect(_trayController, &SystemTrayController::quitRequested, this, [this] {
		prepareForQuit();
		if (_quitRequestedHandler) {
			_quitRequestedHandler();
		} else {
			close();
		}
	});
	connect(_trayController, &SystemTrayController::notificationActivated, this,
		[this](Platform::DesktopNotificationCategory category, const QString &) {
			if (category == Platform::DesktopNotificationCategory::IncomingCall) {
				restoreFromTray();
				if (_incomingCallWindow && _incomingCallWindow->isVisible()) {
					_incomingCallWindow->raise();
					_incomingCallWindow->activateWindow();
				}
				return;
			}
			if (auto *room = findActiveMeetingRoomWindow()) {
				room->show();
				if (room->isMinimized()) {
					room->showNormal();
				}
				room->raise();
				room->activateWindow();
				if (category == Platform::DesktopNotificationCategory::ChatMessage) {
					room->openChatSidebar();
				}
			} else {
				restoreFromTray();
			}
		});
	connect(_trayController, &SystemTrayController::notificationActionTriggered, this,
		[this](Platform::DesktopNotificationCategory category,
		       const QString &correlationId,
		       const QString &actionKey) {
			if (category == Platform::DesktopNotificationCategory::IncomingCall) {
				if (_callInvite && _callInvite->activeCall() &&
					!correlationId.isEmpty() &&
					!correlationId.startsWith(QStringLiteral("incoming-call-")) &&
					_callInvite->activeCall()->callId != correlationId) {
					return;
				}
				if (actionKey == QStringLiteral("accept")) {
					if (_callInvite) {
						_callInvite->acceptIncomingCall();
					}
				} else if (actionKey == QStringLiteral("decline")) {
					if (_callInvite) {
						_callInvite->rejectIncomingCall();
					}
				} else {
					restoreFromTray();
					if (_incomingCallWindow && _incomingCallWindow->isVisible()) {
						_incomingCallWindow->raise();
						_incomingCallWindow->activateWindow();
					}
				}
				return;
			}
			if (actionKey == QStringLiteral("default")) {
				restoreFromTray();
			}
		});
}

MeetingRoomWindow *MeetingMainWindow::findActiveMeetingRoomWindow() const {
	for (QWidget *widget : QApplication::topLevelWidgets()) {
		if (auto *room = qobject_cast<MeetingRoomWindow *>(widget)) {
			return room;
		}
	}
	return nullptr;
}

QJsonObject MeetingMainWindow::startLobbyJoinMeeting(
		const QString &meetingId,
		const QString &password,
		const QString &displayName,
		std::optional<livekit::MeetingEncryptionRequest> encryptionOverride) {
	QJsonObject res;
	auto &sess = OpenMeeting::SessionManager::instance();
	if (!sess.isLoggedIn()) {
		res.insert(QStringLiteral("ok"), false);
		res.insert(QStringLiteral("error"), QStringLiteral("Please sign in before joining a meeting."));
		return res;
	}
	if (sess.isLocalOnlyGuestSession()) {
		res.insert(QStringLiteral("ok"), false);
		res.insert(QStringLiteral("error"), QStringLiteral("Offline guest mode requires a LiveKit Server URL and Custom LiveKit Token, or reconnect when the business server is reachable."));
		return res;
	}
	const QString cleanId = meetingId.trimmed();
	if (cleanId.isEmpty()) {
		res.insert(QStringLiteral("ok"), false);
		res.insert(QStringLiteral("error"), QStringLiteral("Meeting ID is required."));
		return res;
	}
	auto reservation = _meetingEntryGuard.tryAcquire();
	if (!reservation) {
		res.insert(QStringLiteral("ok"), false);
		res.insert(QStringLiteral("error"), QStringLiteral("A meeting is already open or a request is in progress."));
		return res;
	}
	livekit::MeetingEncryptionRequest encryption;
	if (encryptionOverride.has_value()) {
		encryption = std::move(*encryptionOverride);
	} else {
		try {
			encryption = sess.meetingEncryptionRequest(OpenMeeting::MeetingEncryptionEntry::JoinMeeting);
		} catch (const livekit::EncryptionRequestException &) {
			res.insert(QStringLiteral("ok"), false);
			res.insert(QStringLiteral("error"), QStringLiteral("Set an encryption key in Settings > Security before joining."));
			return res;
		}
	}
	auto preferences = sess.mediaPreferences();
	if (_meetingCatalog) {
		for (const auto &m : _meetingCatalog->upcomingState().meetings) {
			if (m.meetingId == cleanId) {
				preferences.enableMicrophone = preferences.enableMicrophone && !m.settings.disableMicrophoneOnJoin;
				preferences.enableVideo = preferences.enableVideo && !m.settings.disableCameraOnJoin;
				break;
			}
		}
	}
	const QString effectiveDisplayName = displayName.trimmed().isEmpty()
		? sess.nickname()
		: displayName.trimmed();
	MeetingRoomWindow::Config config;
	config.meetingId = cleanId;
	config.displayName = effectiveDisplayName;
	config.audioMuted = !preferences.enableMicrophone;
	config.videoEnabled = preferences.enableVideo;
	config.invitationMode = InvitationMode::BusinessMeetingId;
	populateCopilotConfig(config, this, _agentCoordinator,
		_contactCatalog, _presenceWatch, _callInvite);

	auto coordinator = OpenMeeting::MeetingCoordinator::create();
	bindMeetingCatalog(coordinator.get());
	if (!coordinator->pageTiming()) {
		coordinator->observePageTiming(std::make_shared<livekit::diagnostic::UiTimingMeasurement>(
			livekit::diagnostic::TimingMetric::UiFirstPaint, livekit::diagnostic::TimingScene::Meeting));
	}
	auto *roomWindow = new MeetingRoomWindow(config, coordinator);
	reservation->setParent(roomWindow);
	reservation.release();
	roomWindow->setAttribute(Qt::WA_DeleteOnClose);
	prepareSettingsForMeetingRoom(roomWindow);
	roomWindow->show();
	const auto authGeneration = sess.authGeneration();
	roomWindow->prepareMediaAndJoin([coordinator, cleanId, password, effectiveDisplayName,
		preferences, authGeneration, sessionManager = &sess,
		window = QPointer<MeetingRoomWindow>(roomWindow), encryption = std::move(encryption)]() mutable {
		if (!sessionManager->isLoggedIn() || sessionManager->authGeneration() != authGeneration) {
			encryption.Revoke();
			if (window) window->close();
			return;
		}
		coordinator->joinMeetingAsync(cleanId, password, effectiveDisplayName,
			preferences, std::move(encryption));
	});
	res.insert(QStringLiteral("ok"), true);
	res.insert(QStringLiteral("mode"), QStringLiteral("join"));
	res.insert(QStringLiteral("meetingId"), cleanId);
	res.insert(QStringLiteral("joining"), true);
	return res;
}

QJsonObject MeetingMainWindow::startLobbyQuickMeeting(
		const QString &title,
		int durationMinutes,
		std::optional<livekit::MeetingEncryptionRequest> encryptionOverride) {
	QJsonObject res;
	auto &sess = OpenMeeting::SessionManager::instance();
	if (!sess.isLoggedIn()) {
		res.insert(QStringLiteral("ok"), false);
		res.insert(QStringLiteral("error"), QStringLiteral("Please sign in before starting a quick meeting."));
		return res;
	}
	if (sess.isLocalOnlyGuestSession()) {
		res.insert(QStringLiteral("ok"), false);
		res.insert(QStringLiteral("error"), QStringLiteral("Offline guest mode requires a LiveKit Server URL and Custom LiveKit Token, or reconnect when the business server is reachable."));
		return res;
	}
	auto reservation = _meetingEntryGuard.tryAcquire();
	if (!reservation) {
		res.insert(QStringLiteral("ok"), false);
		res.insert(QStringLiteral("error"), QStringLiteral("A meeting is already open or a request is in progress."));
		return res;
	}
	livekit::MeetingEncryptionRequest encryption;
	if (encryptionOverride.has_value()) {
		encryption = std::move(*encryptionOverride);
	} else {
		try {
			encryption = sess.meetingEncryptionRequest(OpenMeeting::MeetingEncryptionEntry::QuickMeeting);
		} catch (const livekit::EncryptionRequestException &) {
			res.insert(QStringLiteral("ok"), false);
			res.insert(QStringLiteral("error"), QStringLiteral("Set an encryption key in Settings > Security before joining."));
			return res;
		}
	}
	const auto preferences = sess.mediaPreferences();
	const QString effectiveTitle = title.trimmed().isEmpty()
		? QCoreApplication::translate("MeetingUI", "%1's Instant Meeting").arg(sess.nickname())
		: title.trimmed().left(128);
	const int clampedMins = qBound(15, durationMinutes, 480);

	MeetingRoomWindow::Config config;
	config.displayName = sess.nickname();
	config.audioMuted = !preferences.enableMicrophone;
	config.videoEnabled = preferences.enableVideo;
	config.invitationMode = InvitationMode::BusinessMeetingId;
	populateCopilotConfig(config, this, _agentCoordinator,
		_contactCatalog, _presenceWatch, _callInvite);

	auto coordinator = OpenMeeting::MeetingCoordinator::create();
	bindMeetingCatalog(coordinator.get());
	if (!coordinator->pageTiming()) {
		coordinator->observePageTiming(std::make_shared<livekit::diagnostic::UiTimingMeasurement>(
			livekit::diagnostic::TimingMetric::UiFirstPaint, livekit::diagnostic::TimingScene::Meeting));
	}
	auto *roomWindow = new MeetingRoomWindow(config, coordinator);
	reservation->setParent(roomWindow);
	reservation.release();
	roomWindow->setAttribute(Qt::WA_DeleteOnClose);
	prepareSettingsForMeetingRoom(roomWindow);
	roomWindow->show();
	const auto authGeneration = sess.authGeneration();
	roomWindow->prepareMediaAndJoin([coordinator, effectiveTitle, clampedMins, preferences,
		authGeneration, sessionManager = &sess,
		window = QPointer<MeetingRoomWindow>(roomWindow), encryption = std::move(encryption)]() mutable {
		if (!sessionManager->isLoggedIn() || sessionManager->authGeneration() != authGeneration) {
			encryption.Revoke();
			if (window) window->close();
			return;
		}
		coordinator->createAndJoinQuickMeetingAsync(effectiveTitle, clampedMins * 60,
			preferences, std::move(encryption));
	});
	res.insert(QStringLiteral("ok"), true);
	res.insert(QStringLiteral("mode"), QStringLiteral("quick_meeting"));
	res.insert(QStringLiteral("title"), effectiveTitle);
	res.insert(QStringLiteral("durationMinutes"), clampedMins);
	res.insert(QStringLiteral("starting"), true);
	return res;
}

void MeetingMainWindow::showEvent(QShowEvent *e) {
	Ui::RpWidget::showEvent(e);
	_minimizedToTray = false;
	if (_trayController) {
		_trayController->setTrayVisible(true);
	}
	setupNativeWindow();
	syncHeaderDate();
	syncGuestWorkspaceMode();
	syncAccountBadge();
	syncJoinPresets();
}

void MeetingMainWindow::closeEvent(QCloseEvent *e) {
	const auto &prefs = OpenMeeting::SessionManager::instance().mediaPreferences();
	if (!_forceQuit &&
		!_closeConfirmed &&
		!_sessionEndPending &&
		OpenMeeting::SessionManager::instance().isLoggedIn() &&
		!prefs.quitOnMainWindowClose) {
		initSystemTray();
		if (!_trayController || !_trayController->setTrayVisible(true)) {
			_minimizedToTray = false;
			e->ignore();
			confirmMainWindowClose();
			return;
		}
		_minimizedToTray = true;
		if (!_trayMinimizedTipShown) {
			_trayMinimizedTipShown = true;
			Platform::DesktopNotificationRequest req;
			req.id = QStringLiteral("tray-minimized");
			req.title = AppBranding::name();
			req.body = QCoreApplication::translate(
				"MeetingUI",
				"Cohavora has minimized to the system tray and will keep receiving calls and notifications.");
			req.category = Platform::DesktopNotificationCategory::Generic;
			req.timeoutMs = 4000;
			_trayController->notify(req);
		}
		e->ignore();
		hide();
		return;
	}
	if (e && e->spontaneous() && !_forceQuit && !_closeConfirmed && !_sessionEndPending &&
		!_skipSpontaneousCloseConfirmation && isVisible() &&
		!QCoreApplication::closingDown()) {
		e->ignore();
		confirmMainWindowClose();
		return;
	}
	_minimizedToTray = false;
	_closeConfirmed = false;
	if (_closeConfirmBox) {
		_closeConfirmBox->reject();
	}
	closeSettingsDialog();
	clearPendingMeetingEntry();
	if (_eventStream) _eventStream->stop();
	dismissIncomingCallUi();
	if (_outgoingCallOverlay) _outgoingCallOverlay->dismiss();
	closeMeetingWindows();
	MeetingRoomWindow::closeStandaloneNotices();
	hideLogConsole();
	if (_trayController) _trayController->setTrayVisible(false);
	Ui::RpWidget::closeEvent(e);
}

void MeetingMainWindow::setupNativeWindow() {
#if defined(Q_OS_WIN)
	_handle = testAttribute(Qt::WA_WState_Created)
		? reinterpret_cast<HWND>(internalWinId())
		: reinterpret_cast<HWND>(winId());
	if (!_handle) return;

	// 1. Set WS_CAPTION | WS_THICKFRAME so Windows enables 8-way edge resizing and Aero Snap
	LONG_PTR style = GetWindowLongPtr(_handle, GWL_STYLE);
	SetWindowLongPtr(_handle, GWL_STYLE, style | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);

	// 2. Enable DWM frame extension for native Windows smooth shadow rendering
	MARGINS margins = { 1, 1, 1, 1 };
	DwmExtendFrameIntoClientArea(_handle, &margins);

	// 3. Enable Windows 11 DWM native antialiased rounded corners
	DWORD preference = 2; // DWMWCP_ROUND
	DwmSetWindowAttribute(_handle, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &preference, sizeof(preference));

	const bool squareFallback =
		QOperatingSystemVersion::current() < QOperatingSystemVersion(QOperatingSystemVersion::Windows, 10, 0, 22000);
	setProperty("nativeOpaqueFrameless", true);
	setProperty("framelessSquareBorder", squareFallback);

	SetWindowPos(_handle, nullptr, 0, 0, 0, 0,
		SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
#endif
}

void MeetingMainWindow::initLayout() {
	// 1. Integrated top title bar
	_headerBar = new QWidget(this);
	_headerBar->setObjectName(QStringLiteral("mainHeaderBar"));
	Style::setSurfaceRole(*_headerBar, Style::SurfaceRole::HeaderBar);
	_headerBar->setAutoFillBackground(false);
	auto *headerLayout = new QHBoxLayout(_headerBar);
	headerLayout->setContentsMargins(18, 0, 8, 0);
	headerLayout->setSpacing(8);

	_brandBadge = new BrandBadgeWidget(_headerBar);
	headerLayout->addWidget(_brandBadge);

	auto *brandTitle = new QLabel(AppBranding::name(), _headerBar);
	brandTitle->setObjectName(QStringLiteral("mainBrandTitle"));
	Style::setTypographyRole(*brandTitle, Style::TypographyRole::Subtitle);
	brandTitle->setAttribute(Qt::WA_TransparentForMouseEvents);
	headerLayout->addWidget(brandTitle, 0, Qt::AlignVCenter);

	auto *brandDivider = new QFrame(_headerBar);
	brandDivider->setObjectName(QStringLiteral("mainHeaderDivider"));
	brandDivider->setFrameShape(QFrame::VLine);
	brandDivider->setFixedSize(1, 12);
	headerLayout->addWidget(brandDivider, 0, Qt::AlignVCenter);

	_dateBadge = new QLabel(_headerBar);
	_dateBadge->setObjectName(QStringLiteral("mainDateBadge"));
	Style::setTypographyRole(*_dateBadge, Style::TypographyRole::Caption);
	Style::setSemanticState(*_dateBadge, Style::SemanticState::Muted);
	_dateBadge->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	_dateBadge->setAttribute(Qt::WA_TransparentForMouseEvents);
	headerLayout->addWidget(_dateBadge, 0, Qt::AlignVCenter);

	headerLayout->addStretch(1);

	_mainNavCapsule = new QFrame(_headerBar);
	_mainNavCapsule->setObjectName(QStringLiteral("mainNavCapsule"));
	_mainNavCapsule->setProperty("cohavoraPill", true);
	Style::setSurfaceRole(*_mainNavCapsule, Style::SurfaceRole::Banner);
	Style::setSizeVariant(*_mainNavCapsule, Style::SizeVariant::Compact);
	_mainNavCapsule->setFixedHeight(32);
	auto *navLayout = new QHBoxLayout(_mainNavCapsule);
	navLayout->setContentsMargins(3, 3, 3, 3);
	navLayout->setSpacing(2);

	_navMeetingsButton = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Meetings"), _mainNavCapsule);
	_navMeetingsButton->setObjectName(QStringLiteral("mainNavMeetings"));
	_navMeetingsButton->setProperty("cohavoraPill", true);
	_navMeetingsButton->setProperty("cohavoraSolidSegment", true);
	Style::setControlRole(*_navMeetingsButton, Style::ControlRole::SegmentedTab);
	Style::setSizeVariant(*_navMeetingsButton, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_navMeetingsButton, Style::TypographyRole::Caption);
	_navMeetingsButton->setCheckable(true);
	_navMeetingsButton->setChecked(true);
	_navMeetingsButton->setCursor(Qt::PointingHandCursor);
	_navMeetingsButton->setFixedHeight(26);
	_navMeetingsButton->setMinimumWidth(68);
	connect(_navMeetingsButton, &QPushButton::clicked, this, [this] {
		switchMainTab(false);
	});
	navLayout->addWidget(_navMeetingsButton);

	_navContactsButton = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Contacts"), _mainNavCapsule);
	_navContactsButton->setObjectName(QStringLiteral("mainNavContacts"));
	_navContactsButton->setProperty("cohavoraPill", true);
	_navContactsButton->setProperty("cohavoraSolidSegment", true);
	Style::setControlRole(*_navContactsButton, Style::ControlRole::SegmentedTab);
	Style::setSizeVariant(*_navContactsButton, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_navContactsButton, Style::TypographyRole::Caption);
	_navContactsButton->setCheckable(true);
	_navContactsButton->setCursor(Qt::PointingHandCursor);
	_navContactsButton->setFixedHeight(26);
	_navContactsButton->setMinimumWidth(68);
	connect(_navContactsButton, &QPushButton::clicked, this, [this] {
		switchMainTab(true);
	});
	navLayout->addWidget(_navContactsButton);
	headerLayout->addWidget(_mainNavCapsule, 0, Qt::AlignVCenter);

	headerLayout->addStretch(1);

	_copilotButton = new QPushButton(QStringLiteral("Copilot"), _headerBar);
	_copilotButton->setObjectName(QStringLiteral("mainCopilot"));
	_copilotButton->setProperty("cohavoraPill", true);
	_copilotButton->setProperty("cohavoraAccentPill", true);
	Style::setControlRole(*_copilotButton, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_copilotButton, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_copilotButton, Style::TypographyRole::Caption);
	Style::setSemanticState(*_copilotButton, Style::SemanticState::Accent);
	_copilotButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "AI Copilot"));
	_copilotButton->setToolTip(QCoreApplication::translate("MeetingUI", "AI Copilot"));
	_copilotButton->setCheckable(true);
	_copilotButton->setCursor(Qt::PointingHandCursor);
	_copilotButton->setFixedHeight(30);
	_copilotButton->setIconSize(QSize(14, 14));
	connect(_copilotButton, &QPushButton::clicked, this, [this] {
		toggleCopilotDrawer();
	});
	headerLayout->addWidget(_copilotButton);

	_settingsButton = new QPushButton(_headerBar);
	_settingsButton->setObjectName(QStringLiteral("mainSettings"));
	Style::setControlRole(*_settingsButton, Style::ControlRole::IconButton);
	Style::setSizeVariant(*_settingsButton, Style::SizeVariant::Compact);
	_settingsButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "Settings"));
	_settingsButton->setToolTip(QCoreApplication::translate("MeetingUI", "Settings"));
	_settingsButton->setCursor(Qt::PointingHandCursor);
	_settingsButton->setFixedSize(30, 30);
	_settingsButton->setIconSize(QSize(16, 16));
	connect(_settingsButton, &QPushButton::clicked, this, [this] {
		openSettingsAtPage(static_cast<int>(SettingsDialog::Page::General), this);
	});
	headerLayout->addWidget(_settingsButton);

	_accountButton = new QPushButton(_headerBar);
	_accountButton->setObjectName(QStringLiteral("mainAccountMenu"));
	_accountButton->setProperty("cohavoraPill", true);
	Style::setControlRole(*_accountButton, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_accountButton, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_accountButton, Style::TypographyRole::Caption);
	_accountButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "Account menu"));
	_accountButton->setCursor(Qt::PointingHandCursor);
	_accountButton->setFixedHeight(30);
	_accountButton->setMaximumWidth(168);
	_accountButton->setIconSize(QSize(22, 22));
	connect(_accountButton, &QPushButton::clicked, this, [this] {
		showAccountMenu();
	});
	headerLayout->addWidget(_accountButton);

	auto *headerDivider = new QFrame(_headerBar);
	headerDivider->setObjectName(QStringLiteral("mainHeaderDivider"));
	headerDivider->setFrameShape(QFrame::VLine);
	headerDivider->setFixedSize(1, 16);
	headerLayout->addWidget(headerDivider);

	_windowControls = new WindowControlsWidget(_headerBar);
	headerLayout->addWidget(_windowControls);

	// Window control button events
	_windowControls->minimizeClicked() | rpl::on_next([this] {
		showMinimized();
	}, lifetime());

	_windowControls->maximizeClicked() | rpl::on_next([this] {
		if (isMaximized()) {
			showNormal();
		} else {
			showMaximized();
		}
	}, lifetime());

	_windowControls->closeClicked() | rpl::on_next([this] {
		requestUserClose();
	}, lifetime());

	// 2. Full-window continuous effect backdrop + centered main workspace column
	_homeBackdrop = new Window::AppSurfaceHost(
		this,
		Cohavora::Effects::Scene::FullWindow,
		Window::SurfaceCoverage::FullWindow,
		this);
	_homeBackdrop->setDropEnabled(true);
	connect(_homeBackdrop, &Window::AppSurfaceHost::themePackageDropped, this, [this](const QString &filePath) {
		const QString ext = QFileInfo(filePath).suffix().toLower();
		const bool isImage =
			ext == QStringLiteral("webp") || ext == QStringLiteral("png") ||
			ext == QStringLiteral("jpg") || ext == QStringLiteral("jpeg");
		const uint64_t reqId = AppTheme::beginCustomThemeRequest();
		const QPointer<MeetingMainWindow> selfGuard(this);
		QCoreApplication *app = QCoreApplication::instance();
		if (!app) {
			return;
		}
		QThreadPool::globalInstance()->start([app, selfGuard, reqId, filePath, isImage] {
			auto preparedWp = isImage
				? std::make_shared<AppTheme::PreparedLocalWallpaper>(AppTheme::prepareLocalWallpaper(filePath))
				: nullptr;
			auto preparedTheme = !isImage
				? std::make_shared<AppTheme::PreparedThemeFile>(AppTheme::prepareThemeFromFile(filePath))
				: nullptr;
			QMetaObject::invokeMethod(app, [selfGuard, reqId, filePath, isImage, preparedWp, preparedTheme] {
				if (!selfGuard || reqId != AppTheme::currentCustomThemeRequestId()) {
					return;
				}
				const Cohavora::Effects::ValidationResult result = isImage
					? AppTheme::commitPreparedLocalWallpaper(std::move(*preparedWp), reqId)
					: AppTheme::commitPreparedThemeFile(std::move(*preparedTheme), reqId);
				if (result.errorCode == "STALE_REQUEST") {
					return;
				}
				if (result.ok) {
					selfGuard->refreshThemeVisuals();
					if (selfGuard->_homeBackdrop) {
						selfGuard->_homeBackdrop->syncLayout();
					}
					selfGuard->showThemeImportToast(
						QCoreApplication::translate("MeetingUI", "Theme applied: %1")
							.arg(QFileInfo(filePath).fileName()),
						false);
				} else {
					const QString detail = QString::fromStdString(result.safeMessage).trimmed();
					selfGuard->showThemeImportToast(
						detail.isEmpty()
							? QCoreApplication::translate("MeetingUI", "Failed to import dropped theme.")
							: detail,
						true);
				}
			}, Qt::QueuedConnection);
		});
	});
	_centerColumn = new QWidget(this);
	_centerColumn->setObjectName(QStringLiteral("mainCenterColumn"));
	Style::setSurfaceRole(*_centerColumn, Style::SurfaceRole::ContentTransparent);
	_centerColumn->setAutoFillBackground(false);
	auto *centerLayout = new QVBoxLayout(_centerColumn);
	centerLayout->setContentsMargins(0, 0, 0, 0);
	centerLayout->setSpacing(12);

	// Layer 1: Primary command row (start instant meeting + inline meeting ID quick join)
	auto *commandRow = new QHBoxLayout();
	commandRow->setContentsMargins(0, 0, 0, 0);
	commandRow->setSpacing(10);

	_quickMeetingButton = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Start Instant Meeting"), _centerColumn);
	_quickMeetingButton->setObjectName(QStringLiteral("mainQuickMeeting"));
	Style::setControlRole(*_quickMeetingButton, Style::ControlRole::Primary);
	Style::setSizeVariant(*_quickMeetingButton, Style::SizeVariant::Large);
	Style::setTypographyRole(*_quickMeetingButton, Style::TypographyRole::BodyMedium);
	_quickMeetingButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "Start Meeting"));
	_quickMeetingButton->setCursor(Qt::PointingHandCursor);
	_quickMeetingButton->setFixedHeight(44);
	_quickMeetingButton->setIconSize(QSize(16, 16));
	connect(_quickMeetingButton, &QPushButton::clicked, this, [this] {
		onCardClicked(ActionCardType::QuickMeeting);
	});
	commandRow->addWidget(_quickMeetingButton);

	_joinInputBox = new QFrame(_centerColumn);
	_joinInputBox->setObjectName(QStringLiteral("mainJoinInputBox"));
	Style::setSurfaceRole(*_joinInputBox, Style::SurfaceRole::InputField);
	Style::setSizeVariant(*_joinInputBox, Style::SizeVariant::Large);
	_joinInputBox->setFixedHeight(44);
	auto *joinBoxLayout = new QHBoxLayout(_joinInputBox);
	joinBoxLayout->setContentsMargins(14, 5, 6, 5);
	joinBoxLayout->setSpacing(8);

	_meetingIdInput = new QLineEdit(_joinInputBox);
	_meetingIdInput->setObjectName(QStringLiteral("mainMeetingIdInput"));
	_meetingIdInput->setFrame(false);
	Style::setSurfaceRole(*_meetingIdInput, Style::SurfaceRole::ContentTransparent);
	Style::setTypographyRole(*_meetingIdInput, Style::TypographyRole::Body);
	_meetingIdInput->setAutoFillBackground(false);
	_meetingIdInput->setPlaceholderText(
		QCoreApplication::translate("MeetingUI", "Enter 9-digit meeting ID to join, or click Join..."));
	_meetingIdInput->setClearButtonEnabled(true);
	_meetingIdInput->installEventFilter(this);
	connect(_meetingIdInput, &QLineEdit::returnPressed, this, [this] {
		triggerInlineJoin();
	});
	joinBoxLayout->addWidget(_meetingIdInput, 1);

	_joinMeetingButton = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Join"), _joinInputBox);
	_joinMeetingButton->setObjectName(QStringLiteral("mainJoinMeeting"));
	_joinMeetingButton->setProperty("cohavoraPill", true);
	_joinMeetingButton->setProperty("cohavoraAccentPill", true);
	Style::setControlRole(*_joinMeetingButton, Style::ControlRole::Secondary);
	Style::setSemanticState(*_joinMeetingButton, Style::SemanticState::Accent);
	Style::setSizeVariant(*_joinMeetingButton, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_joinMeetingButton, Style::TypographyRole::BodyMedium);
	_joinMeetingButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "Join Meeting"));
	_joinMeetingButton->setCursor(Qt::PointingHandCursor);
	_joinMeetingButton->setFixedHeight(32);
	connect(_joinMeetingButton, &QPushButton::clicked, this, [this] {
		triggerInlineJoin();
	});
	joinBoxLayout->addWidget(_joinMeetingButton);

	commandRow->addWidget(_joinInputBox, 1);
	centerLayout->addLayout(commandRow);

	// Layer 2: Secondary action row (schedule meeting / share screen + all meetings)
	auto *secondaryRow = new QHBoxLayout();
	secondaryRow->setContentsMargins(0, 0, 0, 0);
	secondaryRow->setSpacing(8);

	_scheduleMeetingButton = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Schedule Meeting"), _centerColumn);
	_scheduleMeetingButton->setObjectName(QStringLiteral("mainScheduleMeeting"));
	Style::setControlRole(*_scheduleMeetingButton, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_scheduleMeetingButton, Style::SizeVariant::Normal);
	Style::setTypographyRole(*_scheduleMeetingButton, Style::TypographyRole::Caption);
	_scheduleMeetingButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "Schedule Meeting"));
	_scheduleMeetingButton->setCursor(Qt::PointingHandCursor);
	_scheduleMeetingButton->setFixedHeight(34);
	_scheduleMeetingButton->setIconSize(QSize(14, 14));
	connect(_scheduleMeetingButton, &QPushButton::clicked, this, [this] {
		onCardClicked(ActionCardType::ScheduleMeeting);
	});
	secondaryRow->addWidget(_scheduleMeetingButton);

	_shareScreenButton = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Share Screen"), _centerColumn);
	_shareScreenButton->setObjectName(QStringLiteral("mainShareScreen"));
	Style::setControlRole(*_shareScreenButton, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_shareScreenButton, Style::SizeVariant::Normal);
	Style::setTypographyRole(*_shareScreenButton, Style::TypographyRole::Caption);
	_shareScreenButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "Share Screen"));
	_shareScreenButton->setCursor(Qt::PointingHandCursor);
	_shareScreenButton->setFixedHeight(34);
	_shareScreenButton->setIconSize(QSize(14, 14));
#if defined(Q_OS_LINUX)
	if (!livekit::DesktopCaptureSupported()) {
		const auto reason = QCoreApplication::translate("MeetingUI", "Screen sharing is not available on this platform yet.");
		_shareScreenButton->setToolTip(reason);
		_shareScreenButton->setAccessibleDescription(reason);
		_shareScreenButton->setEnabled(false);
	}
#endif
	connect(_shareScreenButton, &QPushButton::clicked, this, [this] {
		onCardClicked(ActionCardType::ShareScreen);
	});
	secondaryRow->addWidget(_shareScreenButton);

	secondaryRow->addStretch(1);

	_allMeetingsButton = new QPushButton(
		QCoreApplication::translate("MeetingUI", "All Meetings"), _centerColumn);
	_allMeetingsButton->setObjectName(QStringLiteral("mainAllMeetings"));
	Style::setControlRole(*_allMeetingsButton, Style::ControlRole::Link);
	Style::setSizeVariant(*_allMeetingsButton, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_allMeetingsButton, Style::TypographyRole::Caption);
	_allMeetingsButton->setCursor(Qt::PointingHandCursor);
	_allMeetingsButton->setLayoutDirection(Qt::RightToLeft);
	_allMeetingsButton->setFixedHeight(32);
	_allMeetingsButton->setIconSize(QSize(13, 13));
	connect(_allMeetingsButton, &QPushButton::clicked, this, [this] {
		showMeetingListDialog();
	});
	secondaryRow->addWidget(_allMeetingsButton);

	centerLayout->addLayout(secondaryRow);

	// Layer 3: Wide schedule card
	_scheduleWidget = new ScheduleWidget(_centerColumn);
	_scheduleWidget->setShowAllMeetingsAction(false);
	centerLayout->addWidget(_scheduleWidget, 1);

	// Layer 4: Standalone bottom join-preset status strip (single row on wide screens / auto-switches to two rows on narrow screens to prevent text clipping)
	_presetStrip = new QFrame(_centerColumn);
	_presetStrip->setObjectName(QStringLiteral("mainPresetStrip"));
	Style::setSurfaceRole(*_presetStrip, Style::SurfaceRole::Toolbar);
	Style::setSizeVariant(*_presetStrip, Style::SizeVariant::Normal);
	_presetStrip->setFixedHeight(44);
	_presetOuterLayout = new QVBoxLayout(_presetStrip);
	_presetOuterLayout->setContentsMargins(14, 7, 10, 7);
	_presetOuterLayout->setSpacing(0);

	_presetTopRow = new QHBoxLayout();
	_presetTopRow->setContentsMargins(0, 0, 0, 0);
	_presetTopRow->setSpacing(8);
	_presetOuterLayout->addLayout(_presetTopRow);

	_presetBottomRow = new QHBoxLayout();
	_presetBottomRow->setContentsMargins(0, 0, 0, 0);
	_presetBottomRow->setSpacing(8);
	_presetOuterLayout->addLayout(_presetBottomRow);

	_presetLabel = new QLabel(
		QCoreApplication::translate("MeetingUI", "Join Presets"), _presetStrip);
	_presetLabel->setObjectName(QStringLiteral("mainPresetLabel"));
	Style::setTypographyRole(*_presetLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_presetLabel, Style::SemanticState::Muted);
	_presetLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	_presetTopRow->addWidget(_presetLabel, 0, Qt::AlignVCenter);

	_presetMicButton = new QPushButton(_presetStrip);
	_presetMicButton->setObjectName(QStringLiteral("mainPresetMic"));
	Style::setControlRole(*_presetMicButton, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_presetMicButton, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_presetMicButton, Style::TypographyRole::Caption);
	_presetMicButton->setCheckable(true);
	_presetMicButton->setCursor(Qt::PointingHandCursor);
	_presetMicButton->setFixedHeight(28);
	_presetMicButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	_presetMicButton->setIconSize(QSize(13, 13));
	connect(_presetMicButton, &QPushButton::clicked, this, [this] {
		auto &session = OpenMeeting::SessionManager::instance();
		session.setEnableMicrophone(!session.mediaPreferences().enableMicrophone);
	});
	_presetTopRow->addWidget(_presetMicButton, 0, Qt::AlignVCenter);

	_presetCameraButton = new QPushButton(_presetStrip);
	_presetCameraButton->setObjectName(QStringLiteral("mainPresetCamera"));
	Style::setControlRole(*_presetCameraButton, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_presetCameraButton, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_presetCameraButton, Style::TypographyRole::Caption);
	_presetCameraButton->setCheckable(true);
	_presetCameraButton->setCursor(Qt::PointingHandCursor);
	_presetCameraButton->setFixedHeight(28);
	_presetCameraButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	_presetCameraButton->setIconSize(QSize(13, 13));
	connect(_presetCameraButton, &QPushButton::clicked, this, [this] {
		auto &session = OpenMeeting::SessionManager::instance();
		session.setEnableVideo(!session.mediaPreferences().enableVideo);
	});
	_presetTopRow->addWidget(_presetCameraButton, 0, Qt::AlignVCenter);

	_presetE2eeButton = new QPushButton(_presetStrip);
	_presetE2eeButton->setObjectName(QStringLiteral("mainPresetE2ee"));
	Style::setControlRole(*_presetE2eeButton, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_presetE2eeButton, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_presetE2eeButton, Style::TypographyRole::Caption);
	_presetE2eeButton->setCursor(Qt::PointingHandCursor);
	_presetE2eeButton->setFixedHeight(28);
	_presetE2eeButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	_presetE2eeButton->setIconSize(QSize(13, 13));
	connect(_presetE2eeButton, &QPushButton::clicked, this, [this] {
		openSettingsAtPage(static_cast<int>(SettingsDialog::Page::Security), this);
	});
	_presetTopRow->addWidget(_presetE2eeButton, 0, Qt::AlignVCenter);

	_presetTopRow->addStretch(1);

	_moreSettingsButton = new QPushButton(
		QCoreApplication::translate("MeetingUI", "More Settings"), _presetStrip);
	_moreSettingsButton->setObjectName(QStringLiteral("mainMoreSettings"));
	Style::setControlRole(*_moreSettingsButton, Style::ControlRole::Ghost);
	Style::setSizeVariant(*_moreSettingsButton, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_moreSettingsButton, Style::TypographyRole::Caption);
	_moreSettingsButton->setCursor(Qt::PointingHandCursor);
	_moreSettingsButton->setLayoutDirection(Qt::RightToLeft);
	_moreSettingsButton->setFixedHeight(28);
	_moreSettingsButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	_moreSettingsButton->setIconSize(QSize(13, 13));
	connect(_moreSettingsButton, &QPushButton::clicked, this, [this] {
		openSettingsAtPage(static_cast<int>(SettingsDialog::Page::General), this);
	});
	_presetTopRow->addWidget(_moreSettingsButton, 0, Qt::AlignVCenter);

	centerLayout->addWidget(_presetStrip);

	// _contactsPage and _copilotSidebar are instantiated lazily on first demand
	// via ensureContactsPage() and ensureCopilotSidebar().

	// Meeting directory entry
	_scheduleWidget->allMeetingsClicked() | rpl::on_next([this] {
		showMeetingListDialog();
	}, lifetime());

	_scheduleWidget->addScheduleClicked() | rpl::on_next([this] {
		showBookingDialog();
	}, lifetime());

	_scheduleWidget->refreshClicked() | rpl::on_next([this] {
		if (!OpenMeeting::SessionManager::instance().isGuestSession() &&
			!_meetingCatalog->upcomingState().refreshing) {
			_meetingCatalog->refreshUpcoming();
		}
	}, lifetime());

	_scheduleWidget->meetingClicked() | rpl::on_next([this](const QString &meetingId) {
		showMeetingDetail(meetingId);
	}, lifetime());

	connect(_meetingCatalog, &OpenMeeting::MeetingCatalogController::upcomingChanged,
		this, [this] { syncSchedule(); });

	syncHeaderDate();
	syncGuestWorkspaceMode();
	syncAccountBadge();
	syncJoinPresets();
	refreshThemeVisuals();
	Theme::setStyleVariant(*_headerBar, "main-home-window");
	Theme::setStyleVariant(*_centerColumn, "main-home-window");
	winIdValue() | rpl::on_next([this](WId wid) {
		if (wid != 0 && testAttribute(Qt::WA_WState_Created)) {
			setupNativeWindow();
		}
	}, lifetime());
	syncSchedule();
	updateContactsNavBadge();
	_translationDownloader = new TranslationPackDownloader(
		OpenMeeting::SessionManager::instance().serverBaseUrl(), this);
	connect(_translationDownloader, &TranslationPackDownloader::languageReady,
		this, [this](AppTranslation::Language, bool downloaded) {
			if (downloaded) {
				retranslateUi();
			}
		});
	{
		const auto effective = AppTranslation::effectiveLanguage();
		if (!AppTranslation::isLanguageAvailableLocally(effective)) {
			_translationDownloader->ensureLanguageAvailable(effective);
		}
	}
	if (OpenMeeting::SessionManager::instance().isLoggedIn() &&
		!OpenMeeting::SessionManager::instance().isGuestSession()) {
		_meetingCatalog->refreshUpcoming();
		startEventStreamForSession();
		if (_contactCatalog) _contactCatalog->refreshAll();
	}
}

ContactsPageWidget *MeetingMainWindow::ensureContactsPage() {
	if (_contactsPage) {
		return _contactsPage;
	}
	_contactsPage = new ContactsPageWidget(
		*_contactCatalog, *_presenceWatch, OpenMeeting::SessionManager::instance(), this);
	_contactsPage->hide();
	connect(_contactsPage, &ContactsPageWidget::voiceCallRequested, this, [this](const QString &userId) {
		if (_callInvite) {
			_callInvite->startDirectCall(userId, OpenMeeting::CallMediaType::Audio);
		}
	});
	connect(_contactsPage, &ContactsPageWidget::videoCallRequested, this, [this](const QString &userId) {
		if (_callInvite) {
			_callInvite->startDirectCall(userId, OpenMeeting::CallMediaType::Video);
		}
	});
	connect(_contactsPage, &ContactsPageWidget::scheduleMeetingWithContactRequested, this, [this](const QString &userId) {
		showBookingDialog({userId});
	});
	_contactsPage->retranslateUi();
	return _contactsPage;
}

OpenMeeting::CopilotSidebarWidget *MeetingMainWindow::ensureCopilotSidebar() {
	if (_copilotSidebar) {
		return _copilotSidebar;
	}
	_copilotSidebar = new OpenMeeting::CopilotSidebarWidget(_agentCoordinator.get(), this);
	_copilotSidebar->setLeftEdgeShadowEnabled(true);
	_copilotSidebar->setExpanded(_copilotExpanded);
	_copilotSidebar->hide();
	connect(_copilotSidebar, &OpenMeeting::CopilotSidebarWidget::closeRequested, this, [this] {
		toggleCopilotDrawer(false);
	});
	connect(_copilotSidebar, &OpenMeeting::CopilotSidebarWidget::expandToggleRequested, this, [this] {
		_copilotExpanded = !_copilotExpanded;
		if (_copilotSidebar) {
			_copilotSidebar->setExpanded(_copilotExpanded);
		}
		if (_copilotVisible) {
			animateCopilotWidthTo(copilotDrawerWidth(contentsRect().width()));
		}
	});
	connect(_copilotSidebar, &OpenMeeting::CopilotSidebarWidget::openSettingsRequested, this, [this] {
		openCopilotSettings(this);
	});
	connect(_copilotSidebar, &OpenMeeting::CopilotSidebarWidget::openSettingsPageRequested, this, [this](int pageIndex, int subTabIndex) {
		openSettingsAtPage(pageIndex, this, subTabIndex);
	});
	return _copilotSidebar;
}

QFrame *MeetingMainWindow::ensureActiveMeetingBanner() {
	if (_activeMeetingBanner) {
		return _activeMeetingBanner;
	}
	_activeMeetingBanner = new QFrame(this);
	_activeMeetingBanner->setObjectName(QStringLiteral("mainActiveMeetingBanner"));
	Style::setSurfaceRole(*_activeMeetingBanner, Style::SurfaceRole::Banner);
	Style::setSemanticState(*_activeMeetingBanner, Style::SemanticState::Accent);
	_activeMeetingBanner->setAutoFillBackground(false);
	_activeMeetingBanner->setFixedHeight(kActiveMeetingBannerHeight);
	_activeMeetingBanner->hide();

	auto *row = new QHBoxLayout(_activeMeetingBanner);
	row->setContentsMargins(18, 0, 18, 0);
	row->setSpacing(8);

	_activeMeetingIconLabel = new QLabel(_activeMeetingBanner);
	_activeMeetingIconLabel->setFixedSize(16, 16);
	_activeMeetingIconLabel->setAlignment(Qt::AlignCenter);
	row->addWidget(_activeMeetingIconLabel, 0, Qt::AlignVCenter);

	_activeMeetingBannerLabel = new QLabel(_activeMeetingBanner);
	_activeMeetingBannerLabel->setObjectName(QStringLiteral("mainActiveMeetingLabel"));
	Style::setTypographyRole(*_activeMeetingBannerLabel, Style::TypographyRole::BodyMedium);
	row->addWidget(_activeMeetingBannerLabel, 1, Qt::AlignVCenter);

	_activeMeetingReturnBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Return to Meeting"),
		_activeMeetingBanner);
	_activeMeetingReturnBtn->setObjectName(QStringLiteral("mainReturnToMeetingButton"));
	Style::setControlRole(*_activeMeetingReturnBtn, Style::ControlRole::Primary);
	Style::setSizeVariant(*_activeMeetingReturnBtn, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_activeMeetingReturnBtn, Style::TypographyRole::Caption);
	_activeMeetingReturnBtn->setCursor(Qt::PointingHandCursor);
	_activeMeetingReturnBtn->setFixedHeight(24);
	connect(_activeMeetingReturnBtn, &QPushButton::clicked, this, [this] {
		if (auto *room = findActiveMeetingRoomWindow()) {
			room->show();
			if (room->isMinimized()) {
				room->showNormal();
			}
			room->raise();
			room->activateWindow();
		}
	});
	row->addWidget(_activeMeetingReturnBtn, 0, Qt::AlignVCenter);

	applyActiveMeetingBannerTheme();
	return _activeMeetingBanner;
}

void MeetingMainWindow::applyActiveMeetingBannerTheme() {
	if (!_activeMeetingBanner) {
		return;
	}
	_activeMeetingBannerThemeRev = AppTheme::revision();
	Style::setSurfaceRole(*_activeMeetingBanner, Style::SurfaceRole::Banner);
	Style::setSemanticState(*_activeMeetingBanner, Style::SemanticState::Accent);
	repolishWidget(_activeMeetingBanner);
	if (_activeMeetingIconLabel) {
		_activeMeetingIconLabel->setPixmap(
			Theme::icon(Theme::Icon::Video, Theme::ColorRole::Accent).pixmap(14, 14));
	}
	if (_activeMeetingBannerLabel) {
		Style::setTypographyRole(*_activeMeetingBannerLabel, Style::TypographyRole::BodyMedium);
		repolishWidget(_activeMeetingBannerLabel);
	}
	if (_activeMeetingReturnBtn) {
		Style::setControlRole(*_activeMeetingReturnBtn, Style::ControlRole::Primary);
		Style::setSizeVariant(*_activeMeetingReturnBtn, Style::SizeVariant::Compact);
		Style::setTypographyRole(*_activeMeetingReturnBtn, Style::TypographyRole::Caption);
		repolishWidget(_activeMeetingReturnBtn);
	}
}

void MeetingMainWindow::syncActiveMeetingBanner() {
	const bool inActiveMeeting = _activeMeetingCoordinator &&
		(_activeMeetingCoordinator->state() == OpenMeeting::MeetingState::InMeeting ||
		 _activeMeetingCoordinator->state() == OpenMeeting::MeetingState::Reconnecting);
	if (!inActiveMeeting) {
		if (_activeMeetingBanner && !_activeMeetingBanner->isHidden()) {
			_activeMeetingBanner->hide();
			layoutMainWorkspace();
			update();
		}
		return;
	}

	ensureActiveMeetingBanner();
	if (_activeMeetingBannerThemeRev != AppTheme::revision()) {
		applyActiveMeetingBannerTheme();
	}

	const QString rawName = _activeMeetingCoordinator->meetingDetail().meetingName.trimmed();
	const QString cleanTitle = rawName.isEmpty()
		? _activeMeetingCoordinator->currentMeetingId()
		: rawName;
	const QString statusText =
		(_activeMeetingCoordinator->state() == OpenMeeting::MeetingState::Reconnecting)
			? QCoreApplication::translate("MeetingUI", "Reconnecting · %1").arg(cleanTitle)
			: QCoreApplication::translate("MeetingUI", "In Meeting · %1").arg(cleanTitle);
	if (_activeMeetingBannerLabel && _activeMeetingBannerLabel->text() != statusText) {
		_activeMeetingBannerLabel->setText(statusText);
	}
	const QString returnText = QCoreApplication::translate("MeetingUI", "Return to Meeting");
	if (_activeMeetingReturnBtn && _activeMeetingReturnBtn->text() != returnText) {
		_activeMeetingReturnBtn->setText(returnText);
	}
	if (_activeMeetingBanner->isHidden()) {
		_activeMeetingBanner->show();
		layoutMainWorkspace();
		update();
	}
}

QFrame *MeetingMainWindow::ensureMultiDeviceBanner() {
	if (_multiDeviceBanner) {
		return _multiDeviceBanner;
	}
	_multiDeviceBanner = new QFrame(this);
	_multiDeviceBanner->setObjectName(QStringLiteral("mainMultiDeviceBanner"));
	_multiDeviceBanner->setFixedHeight(kMultiDeviceBannerHeight);
	Style::setSurfaceRole(*_multiDeviceBanner, Style::SurfaceRole::Banner);
	_multiDeviceBanner->setAutoFillBackground(false);
	_multiDeviceBanner->hide();

	auto *row = new QHBoxLayout(_multiDeviceBanner);
	row->setContentsMargins(18, 0, 18, 0);
	row->setSpacing(8);

	_multiDeviceIconLabel = new QLabel(_multiDeviceBanner);
	_multiDeviceIconLabel->setFixedSize(16, 16);
	_multiDeviceIconLabel->setAlignment(Qt::AlignCenter);
	row->addWidget(_multiDeviceIconLabel, 0, Qt::AlignVCenter);

	_multiDeviceBannerLabel = new QLabel(_multiDeviceBanner);
	_multiDeviceBannerLabel->setObjectName(QStringLiteral("mainMultiDeviceLabel"));
	Style::setTypographyRole(*_multiDeviceBannerLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_multiDeviceBannerLabel, Style::SemanticState::Muted);
	row->addWidget(_multiDeviceBannerLabel, 1, Qt::AlignVCenter);

	_multiDeviceManageBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Manage Devices"),
		_multiDeviceBanner);
	_multiDeviceManageBtn->setObjectName(QStringLiteral("mainManageDevicesButton"));
	Style::setControlRole(*_multiDeviceManageBtn, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_multiDeviceManageBtn, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_multiDeviceManageBtn, Style::TypographyRole::Caption);
	Style::setSemanticState(*_multiDeviceManageBtn, Style::SemanticState::Accent);
	_multiDeviceManageBtn->setCursor(Qt::PointingHandCursor);
	_multiDeviceManageBtn->setFixedHeight(22);
	connect(_multiDeviceManageBtn, &QPushButton::clicked, this, [this] {
		openActiveSessionsDialog();
	});
	row->addWidget(_multiDeviceManageBtn, 0, Qt::AlignVCenter);

	applyMultiDeviceBannerTheme();
	return _multiDeviceBanner;
}

void MeetingMainWindow::applyMultiDeviceBannerTheme() {
	if (!_multiDeviceBanner) {
		return;
	}
	_multiDeviceBannerThemeRev = AppTheme::revision();
	Style::setSurfaceRole(*_multiDeviceBanner, Style::SurfaceRole::Banner);
	repolishWidget(_multiDeviceBanner);
	if (_multiDeviceIconLabel) {
		_multiDeviceIconLabel->setPixmap(
			Theme::icon(Theme::Icon::Shield, Theme::ColorRole::Accent).pixmap(14, 14));
	}
	if (_multiDeviceBannerLabel) {
		Style::setTypographyRole(*_multiDeviceBannerLabel, Style::TypographyRole::Caption);
		Style::setSemanticState(*_multiDeviceBannerLabel, Style::SemanticState::Muted);
		repolishWidget(_multiDeviceBannerLabel);
	}
	if (_multiDeviceManageBtn) {
		Style::setControlRole(*_multiDeviceManageBtn, Style::ControlRole::Secondary);
		Style::setSizeVariant(*_multiDeviceManageBtn, Style::SizeVariant::Compact);
		Style::setTypographyRole(*_multiDeviceManageBtn, Style::TypographyRole::Caption);
		Style::setSemanticState(*_multiDeviceManageBtn, Style::SemanticState::Accent);
		repolishWidget(_multiDeviceManageBtn);
	}
}

void MeetingMainWindow::syncMultiDeviceBanner() {
	auto &session = OpenMeeting::SessionManager::instance();
	const int otherCount = session.otherOnlineSessionsCount();
	if (otherCount <= 0 || !session.isLoggedIn() || session.isGuestSession()) {
		if (_multiDeviceBanner && !_multiDeviceBanner->isHidden()) {
			_multiDeviceBanner->hide();
			layoutMainWorkspace();
			update();
		}
		return;
	}

	ensureMultiDeviceBanner();
	if (_multiDeviceBannerThemeRev != AppTheme::revision()) {
		applyMultiDeviceBannerTheme();
	}

	QStringList platforms;
	const QString currentSid = session.currentSessionId();
	for (const auto &item : session.activeSessions()) {
		if (item.isCurrent || (!currentSid.isEmpty() && item.sessionId == currentSid) || !item.online) {
			continue;
		}
		const QString label = MeetingUI::ActiveSessionItemDelegate::platformDisplayName(item.platform);
		if (!platforms.contains(label)) {
			platforms.append(label);
		}
	}
	const QString bannerText = platforms.isEmpty()
		? QCoreApplication::translate("MeetingUI", "Signed in on %1 other device(s).").arg(otherCount)
		: QCoreApplication::translate("MeetingUI", "Also signed in on %1 other device(s): %2")
			.arg(otherCount)
			.arg(platforms.join(QStringLiteral(", ")));
	if (_multiDeviceBannerLabel && _multiDeviceBannerLabel->text() != bannerText) {
		_multiDeviceBannerLabel->setText(bannerText);
	}
	const QString btnText = QCoreApplication::translate("MeetingUI", "Manage Devices");
	if (_multiDeviceManageBtn && _multiDeviceManageBtn->text() != btnText) {
		_multiDeviceManageBtn->setText(btnText);
	}
	if (_multiDeviceBanner->isHidden()) {
		_multiDeviceBanner->show();
		layoutMainWorkspace();
		update();
	}
}

void MeetingMainWindow::openActiveSessionsDialog() {
	auto &session = OpenMeeting::SessionManager::instance();
	if (!session.isLoggedIn() || session.isGuestSession()) {
		return;
	}
	MeetingUI::ActiveSessionsDialog dlg(session, this);
	dlg.exec();
}

QFrame *MeetingMainWindow::ensureIncomingCallBanner() {
	if (_incomingCallBanner) {
		return _incomingCallBanner;
	}
	_incomingCallBanner = new QFrame(this);
	_incomingCallBanner->setObjectName(QStringLiteral("mainIncomingCallBanner"));
	Style::setSurfaceRole(*_incomingCallBanner, Style::SurfaceRole::Banner);
	_incomingCallBanner->setAutoFillBackground(false);
	_incomingCallBanner->setFixedHeight(kIncomingCallBannerHeight);
	_incomingCallBanner->hide();

	auto *row = new QHBoxLayout(_incomingCallBanner);
	row->setContentsMargins(18, 0, 18, 0);
	row->setSpacing(10);

	_incomingCallIconLabel = new QLabel(_incomingCallBanner);
	_incomingCallIconLabel->setFixedSize(18, 18);
	_incomingCallIconLabel->setAlignment(Qt::AlignCenter);
	row->addWidget(_incomingCallIconLabel, 0, Qt::AlignVCenter);

	_incomingCallCallerLabel = new QLabel(_incomingCallBanner);
	Style::setTypographyRole(*_incomingCallCallerLabel, Style::TypographyRole::BodyMedium);
	row->addWidget(_incomingCallCallerLabel, 0, Qt::AlignVCenter);

	_incomingCallSubtitleLabel = new QLabel(_incomingCallBanner);
	Style::setTypographyRole(*_incomingCallSubtitleLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_incomingCallSubtitleLabel, Style::SemanticState::Muted);
	row->addWidget(_incomingCallSubtitleLabel, 0, Qt::AlignVCenter);

	row->addStretch(1);

	_incomingCallCountdownLabel = new QLabel(_incomingCallBanner);
	Style::setTypographyRole(*_incomingCallCountdownLabel, Style::TypographyRole::Caption);
	Style::setSemanticState(*_incomingCallCountdownLabel, Style::SemanticState::Muted);
	row->addWidget(_incomingCallCountdownLabel, 0, Qt::AlignVCenter);

	_incomingCallDeclineBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Decline"),
		_incomingCallBanner);
	_incomingCallDeclineBtn->setObjectName(QStringLiteral("mainIncomingCallDecline"));
	Style::setControlRole(*_incomingCallDeclineBtn, Style::ControlRole::Danger);
	Style::setSizeVariant(*_incomingCallDeclineBtn, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_incomingCallDeclineBtn, Style::TypographyRole::Caption);
	_incomingCallDeclineBtn->setCursor(Qt::PointingHandCursor);
	_incomingCallDeclineBtn->setFixedHeight(28);
	connect(_incomingCallDeclineBtn, &QPushButton::clicked, this, [this] {
		if (_callInvite) {
			_callInvite->rejectIncomingCall();
		}
	});
	row->addWidget(_incomingCallDeclineBtn, 0, Qt::AlignVCenter);

	_incomingCallAcceptBtn = new QPushButton(
		QCoreApplication::translate("MeetingUI", "Accept"),
		_incomingCallBanner);
	_incomingCallAcceptBtn->setObjectName(QStringLiteral("mainIncomingCallAccept"));
	Style::setControlRole(*_incomingCallAcceptBtn, Style::ControlRole::Success);
	Style::setSizeVariant(*_incomingCallAcceptBtn, Style::SizeVariant::Compact);
	Style::setTypographyRole(*_incomingCallAcceptBtn, Style::TypographyRole::Caption);
	_incomingCallAcceptBtn->setCursor(Qt::PointingHandCursor);
	_incomingCallAcceptBtn->setFixedHeight(28);
	connect(_incomingCallAcceptBtn, &QPushButton::clicked, this, [this] {
		if (_callInvite) {
			_callInvite->acceptIncomingCall();
		}
	});
	row->addWidget(_incomingCallAcceptBtn, 0, Qt::AlignVCenter);

	applyIncomingCallBannerTheme();
	return _incomingCallBanner;
}

void MeetingMainWindow::applyIncomingCallBannerTheme() {
	if (!_incomingCallBanner) {
		return;
	}
	_incomingCallBannerThemeRev = AppTheme::revision();
	Style::setSurfaceRole(*_incomingCallBanner, Style::SurfaceRole::Banner);
	repolishWidget(_incomingCallBanner);
	if (_incomingCallCallerLabel) {
		Style::setTypographyRole(*_incomingCallCallerLabel, Style::TypographyRole::BodyMedium);
		repolishWidget(_incomingCallCallerLabel);
	}
	if (_incomingCallSubtitleLabel) {
		Style::setTypographyRole(*_incomingCallSubtitleLabel, Style::TypographyRole::Caption);
		Style::setSemanticState(*_incomingCallSubtitleLabel, Style::SemanticState::Muted);
		repolishWidget(_incomingCallSubtitleLabel);
	}
	if (_incomingCallCountdownLabel) {
		Style::setTypographyRole(*_incomingCallCountdownLabel, Style::TypographyRole::Caption);
		Style::setSemanticState(*_incomingCallCountdownLabel, Style::SemanticState::Muted);
		repolishWidget(_incomingCallCountdownLabel);
	}
	if (_incomingCallDeclineBtn) {
		Style::setControlRole(*_incomingCallDeclineBtn, Style::ControlRole::Danger);
		Style::setSizeVariant(*_incomingCallDeclineBtn, Style::SizeVariant::Compact);
		Style::setTypographyRole(*_incomingCallDeclineBtn, Style::TypographyRole::Caption);
		repolishWidget(_incomingCallDeclineBtn);
	}
	if (_incomingCallAcceptBtn) {
		Style::setControlRole(*_incomingCallAcceptBtn, Style::ControlRole::Success);
		Style::setSizeVariant(*_incomingCallAcceptBtn, Style::SizeVariant::Compact);
		Style::setTypographyRole(*_incomingCallAcceptBtn, Style::TypographyRole::Caption);
		repolishWidget(_incomingCallAcceptBtn);
	}
	if (_incomingCallIconLabel) {
		const bool audioCall = _callInvite && _callInvite->activeCall() &&
			_callInvite->activeCall()->mode == OpenMeeting::CallMode::Direct &&
			_callInvite->activeCall()->mediaType == OpenMeeting::CallMediaType::Audio;
		_incomingCallIconLabel->setPixmap(
			Theme::icon(audioCall ? Theme::Icon::Audio : Theme::Icon::Video, Theme::ColorRole::Accent)
				.pixmap(16, 16));
	}
}

void MeetingMainWindow::syncIncomingCallBanner() {
	if (!_callInvite ||
		_callInvite->state() != OpenMeeting::CallControllerState::IncomingRinging ||
		!_callInvite->activeCall().has_value()) {
		if (_incomingCallBanner && !_incomingCallBanner->isHidden()) {
			_incomingCallBanner->hide();
			layoutMainWorkspace();
			update();
		}
		return;
	}

	const auto callSession = *_callInvite->activeCall();
	ensureIncomingCallBanner();
	if (_incomingCallBannerThemeRev != AppTheme::revision()) {
		applyIncomingCallBannerTheme();
	} else if (_incomingCallIconLabel) {
		const bool audioCall = callSession.mode == OpenMeeting::CallMode::Direct &&
			callSession.mediaType == OpenMeeting::CallMediaType::Audio;
		_incomingCallIconLabel->setPixmap(
			Theme::icon(audioCall ? Theme::Icon::Audio : Theme::Icon::Video, Theme::ColorRole::Accent)
				.pixmap(16, 16));
	}

	const QString catalogName = _contactCatalog
		? _contactCatalog->displayNameForUser(callSession.callerUserId)
		: QString();
	const QString rawCaller = !catalogName.trimmed().isEmpty()
		? catalogName.trimmed()
		: (!callSession.callerNickname.trimmed().isEmpty()
			? callSession.callerNickname.trimmed()
			: callSession.callerUserId);
	if (_incomingCallCallerLabel) {
		_incomingCallCallerLabel->setText(rawCaller);
	}

	QString subtitle;
	if (callSession.mode == OpenMeeting::CallMode::MeetingInvite) {
		subtitle = callSession.meetingTitle.trimmed().isEmpty()
			? QCoreApplication::translate("MeetingUI", "Inviting you to a meeting")
			: QCoreApplication::translate("MeetingUI", "Inviting you to: %1")
				  .arg(callSession.meetingTitle.trimmed());
	} else if (callSession.mediaType == OpenMeeting::CallMediaType::Audio) {
		subtitle = QCoreApplication::translate("MeetingUI", "Incoming voice call");
	} else {
		subtitle = QCoreApplication::translate("MeetingUI", "Incoming video call");
	}
	if (callSession.e2eeRequired) {
		subtitle += QCoreApplication::translate("MeetingUI", " · E2EE");
	}
	if (_incomingCallSubtitleLabel) {
		_incomingCallSubtitleLabel->setText(subtitle);
	}
	if (_incomingCallCountdownLabel) {
		_incomingCallCountdownLabel->setText(
			QCoreApplication::translate("MeetingUI", "Ringing... %1s")
				.arg(std::max(0, _callInvite->remainingSeconds())));
	}
	if (_incomingCallDeclineBtn) {
		_incomingCallDeclineBtn->setText(QCoreApplication::translate("MeetingUI", "Decline"));
	}
	if (_incomingCallAcceptBtn) {
		_incomingCallAcceptBtn->setText(QCoreApplication::translate("MeetingUI", "Accept"));
	}

	if (_incomingCallBanner->isHidden()) {
		_incomingCallBanner->show();
		layoutMainWorkspace();
		update();
	}
}

void MeetingMainWindow::dismissIncomingCallUi() {
	if (_incomingCallWindow) {
		_incomingCallWindow->dismiss();
	}
	if (!_activeIncomingCallNotificationId.isEmpty()) {
		if (_trayController) {
			_trayController->dismissNotification(_activeIncomingCallNotificationId);
		}
		_activeIncomingCallNotificationId.clear();
	}
	if (_incomingCallBanner && !_incomingCallBanner->isHidden()) {
		_incomingCallBanner->hide();
		layoutMainWorkspace();
		update();
	}
}

bool MeetingMainWindow::eventFilter(QObject *watched, QEvent *event) {
	if (watched == _meetingIdInput && _joinInputBox) {
		if (event->type() == QEvent::FocusIn) {
			_joinInputBox->setProperty("focused", true);
			repolishWidget(_joinInputBox);
		} else if (event->type() == QEvent::FocusOut) {
			_joinInputBox->setProperty("focused", false);
			repolishWidget(_joinInputBox);
		}
	}
	return Ui::RpWidget::eventFilter(watched, event);
}

void MeetingMainWindow::syncHeaderDate() {
	if (!_dateBadge) return;
	const QDate today = QDate::currentDate();
	const QString monthDay = QCoreApplication::translate("MeetingUI", "%1/%2")
		.arg(today.month()).arg(today.day());
	const QString weekday = QLocale().dayName(today.dayOfWeek(), QLocale::ShortFormat);
	_dateBadge->setText(QStringLiteral("%1 · %2").arg(monthDay, weekday));
}

void MeetingMainWindow::syncAccountBadge() {
	if (!_accountButton) return;
	const auto &session = OpenMeeting::SessionManager::instance();
	const bool loggedIn = session.isLoggedIn();
	const QString accountOrId = loggedIn
		? resolveCurrentUserAccountOrId(session, _contactCatalog)
		: QString();
	const QString nick = session.nickname().trimmed();
	const QString displayName = loggedIn
		? (nick.isEmpty() ? accountOrId : nick)
		: QCoreApplication::translate("MeetingUI", "Not Signed In");
	const QFontMetrics fm(_accountButton->font());
	_accountButton->setText(fm.elidedText(displayName, Qt::ElideRight, 112));
	_accountButton->setToolTip(loggedIn
		? QCoreApplication::translate("MeetingUI", "Current User: %1 (%2)").arg(displayName, accountOrId)
		: QCoreApplication::translate("MeetingUI", "Not Signed In"));
	const qreal dpr = devicePixelRatioF();
	const AvatarCacheKey nextKey{
		displayName,
		loggedIn,
		qRound(dpr * 100.0),
		static_cast<int>(AppTheme::effectiveTheme()),
	};
	if (_cachedAvatarIcon.isNull() || !(_cachedAvatarKey == nextKey)) {
		_cachedAvatarKey = nextKey;
		_cachedAvatarIcon = buildAccountAvatarIcon(displayName, loggedIn, dpr);
	}
	_accountButton->setIcon(_cachedAvatarIcon);
}

void MeetingMainWindow::syncSettingsRestartIndicator() {
	if (!_settingsButton) return;
	const bool restartPending =
		OpenMeeting::SessionManager::instance().isWorkspaceModeRestartPending();
	const QString baseLabel = QCoreApplication::translate("MeetingUI", "Settings");
	const QString tipText = restartPending
		? QCoreApplication::translate("MeetingUI", "Settings (Restart pending to switch to Channel Mode)")
		: baseLabel;
	_settingsButton->setAccessibleName(baseLabel);
	_settingsButton->setAccessibleDescription(tipText);
	_settingsButton->setToolTip(tipText);
	_settingsButton->setIconSize(restartPending ? QSize(18, 18) : QSize(16, 16));

	const SettingsIconCacheKey nextKey{
		qRound(devicePixelRatioF() * 100.0),
		static_cast<int>(AppTheme::effectiveTheme()),
		restartPending,
	};
	if (_cachedSettingsIcon.isNull() || !(_cachedSettingsIconKey == nextKey)) {
		_cachedSettingsIconKey = nextKey;
		_cachedSettingsIcon = Theme::settingsButtonIcon(restartPending, devicePixelRatioF());
	}
	_settingsButton->setIcon(_cachedSettingsIcon);
}

void MeetingMainWindow::requestWorkspaceModeRestart() {
	const bool inMeeting = (findActiveMeetingRoomWindow() != nullptr) ||
		(_activeMeetingCoordinator &&
			(_activeMeetingCoordinator->state() == OpenMeeting::MeetingState::InMeeting ||
			 _activeMeetingCoordinator->state() == OpenMeeting::MeetingState::Reconnecting ||
			 _activeMeetingCoordinator->state() == OpenMeeting::MeetingState::ConnectingRoom ||
			 _activeMeetingCoordinator->state() == OpenMeeting::MeetingState::StartingLocalMedia));
	if (!inMeeting) {
		prepareForQuit();
		if (_restartRequestedHandler) {
			_restartRequestedHandler();
		} else if (_quitRequestedHandler) {
			_quitRequestedHandler();
		} else {
			close();
		}
		return;
	}

	if (_restartConfirmBox) {
		if (_restartConfirmBox->isMinimized()) {
			_restartConfirmBox->showNormal();
		}
		_restartConfirmBox->raise();
		_restartConfirmBox->activateWindow();
		return;
	}

	const QPointer<QWidget> prevFocus = focusWidget();
	const QString title = QCoreApplication::translate("MeetingUI", "Switch to Channel Mode");
	const QString body = QCoreApplication::translate(
		"MeetingUI",
		"Leave the current meeting and restart immediately to switch to Channel Mode?");
	QWidget *modalParent = _settingsDialog && _settingsDialog->isVisible()
		? static_cast<QWidget *>(_settingsDialog.data())
		: static_cast<QWidget *>(this);
	auto *box = new QMessageBox(QMessageBox::Question, title, body, QMessageBox::NoButton, modalParent);
	box->setObjectName(QStringLiteral("workspaceModeRestartConfirmation"));
	box->setAttribute(Qt::WA_DeleteOnClose, true);
	box->setWindowModality(Qt::WindowModal);
	box->setTextFormat(Qt::PlainText);
	box->setAccessibleName(body);
	box->setAccessibleDescription(body);
	const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
		? AppTheme::Tone::Dark
		: AppTheme::Tone::Light;
	AppTheme::setTone(*box, tone);
	auto *cancelBtn = box->addButton(
		QCoreApplication::translate("MeetingUI", "Cancel"), QMessageBox::RejectRole);
	cancelBtn->setObjectName(QStringLiteral("workspaceRestartCancel"));
	auto *restartBtn = box->addButton(
		QCoreApplication::translate("MeetingUI", "Leave & Restart"), QMessageBox::DestructiveRole);
	restartBtn->setObjectName(QStringLiteral("workspaceRestartConfirm"));
	box->setDefaultButton(cancelBtn);
	box->setEscapeButton(cancelBtn);
	_restartConfirmBox = box;

	QPointer<MeetingMainWindow> self(this);
	QPointer<QMessageBox> boxGuard(box);
	connect(box, &QMessageBox::finished, this, [self, boxGuard, restartBtn, prevFocus](int) {
		if (!self) return;
		if (self->_restartConfirmBox == boxGuard) {
			self->_restartConfirmBox = nullptr;
		}
		if (boxGuard && boxGuard->clickedButton() == restartBtn) {
			self->prepareForQuit();
			if (self->_restartRequestedHandler) {
				self->_restartRequestedHandler();
			} else if (self->_quitRequestedHandler) {
				self->_quitRequestedHandler();
			} else {
				self->close();
			}
			return;
		}
		if (prevFocus && prevFocus->isVisible() && prevFocus->isEnabled()) {
			prevFocus->setFocus(Qt::OtherFocusReason);
		}
	});
	box->open();
}

void MeetingMainWindow::syncGuestWorkspaceMode() {
	const auto &session = OpenMeeting::SessionManager::instance();
	const bool hideContactsForGuest = session.isLoggedIn() && session.isGuestSession();
	if (hideContactsForGuest && _showingContactsTab) {
		switchMainTab(false);
	}
	if (_navContactsButton) {
		_navContactsButton->setVisible(!hideContactsForGuest);
	}
}

void MeetingMainWindow::syncJoinPresets() {
	const auto &session = OpenMeeting::SessionManager::instance();
	const auto &media = session.mediaPreferences();
	const auto &sec = session.meetingSecurityPreferences();
	const bool hasKey = session.hasMeetingEncryptionKey();

	if (_presetMicButton) {
		_presetMicButton->setChecked(media.enableMicrophone);
		Style::setSemanticState(*_presetMicButton,
			media.enableMicrophone ? Style::SemanticState::Accent : Style::SemanticState::Normal);
		_presetMicButton->setText(media.enableMicrophone
			? QCoreApplication::translate("MeetingUI", "Mic: On")
			: QCoreApplication::translate("MeetingUI", "Mic: Off"));
		_presetMicButton->setToolTip(QCoreApplication::translate("MeetingUI", "Click to toggle default microphone state on joining"));
		_presetMicButton->setIcon(Theme::icon(
			media.enableMicrophone ? Theme::Icon::Microphone : Theme::Icon::MicrophoneOff,
			media.enableMicrophone ? Theme::ColorRole::Accent : Theme::ColorRole::TextMuted));
	}

	if (_presetCameraButton) {
		_presetCameraButton->setChecked(media.enableVideo);
		Style::setSemanticState(*_presetCameraButton,
			media.enableVideo ? Style::SemanticState::Accent : Style::SemanticState::Normal);
		_presetCameraButton->setText(media.enableVideo
			? QCoreApplication::translate("MeetingUI", "Camera: On")
			: QCoreApplication::translate("MeetingUI", "Camera: Off"));
		_presetCameraButton->setToolTip(QCoreApplication::translate("MeetingUI", "Click to toggle default camera state on joining"));
		_presetCameraButton->setIcon(Theme::icon(
			media.enableVideo ? Theme::Icon::Video : Theme::Icon::VideoOff,
			media.enableVideo ? Theme::ColorRole::Accent : Theme::ColorRole::TextMuted));
	}

	if (_presetE2eeButton) {
		const bool anyEnabled = sec.allMeetingsE2ee || sec.quickMeetingsE2ee ||
			sec.screenShareE2ee || sec.meetingDetailsE2ee;
		QString tone = QStringLiteral("neutral");
		Theme::ColorRole iconRole = Theme::ColorRole::TextSecondary;
		Style::SemanticState e2eeState = Style::SemanticState::Normal;
		if (anyEnabled && !hasKey) {
			tone = QStringLiteral("warning");
			iconRole = Theme::ColorRole::Warning;
			e2eeState = Style::SemanticState::Warning;
			_presetE2eeButton->setText(QCoreApplication::translate("MeetingUI", "Encryption: Key Needed"));
		} else if (sec.allMeetingsE2ee) {
			tone = QStringLiteral("active");
			iconRole = Theme::ColorRole::Accent;
			e2eeState = Style::SemanticState::Accent;
			_presetE2eeButton->setText(QCoreApplication::translate("MeetingUI", "Encryption: On"));
		} else if (anyEnabled) {
			tone = QStringLiteral("active");
			iconRole = Theme::ColorRole::Accent;
			e2eeState = Style::SemanticState::Accent;
			_presetE2eeButton->setText(QCoreApplication::translate("MeetingUI", "Encryption: Custom"));
		} else {
			_presetE2eeButton->setText(QCoreApplication::translate("MeetingUI", "Encryption: On Demand"));
		}
		_presetE2eeButton->setToolTip(QCoreApplication::translate("MeetingUI", "Open security and end-to-end encryption settings"));
		_presetE2eeButton->setProperty("presetTone", tone);
		Style::setSemanticState(*_presetE2eeButton, e2eeState);
		_presetE2eeButton->setIcon(Theme::icon(Theme::Icon::Shield, iconRole));
		repolishWidget(_presetE2eeButton);
	}

	if (!_showingContactsTab && _centerColumn && !_centerColumn->isHidden() && _centerColumn->width() > 0) {
		updatePresetStripLayout(_centerColumn->width());
	}
}

void MeetingMainWindow::updatePresetStripLayout(int availableWidth) {
	if (!_presetStrip || !_presetOuterLayout || !_presetTopRow || !_presetBottomRow ||
		!_presetLabel || !_presetMicButton || !_presetCameraButton ||
		!_presetE2eeButton || !_moreSettingsButton) {
		return;
	}
	const int singleRowNeeded = 24
		+ _presetLabel->sizeHint().width()
		+ _presetMicButton->sizeHint().width()
		+ _presetCameraButton->sizeHint().width()
		+ _presetE2eeButton->sizeHint().width()
		+ _moreSettingsButton->sizeHint().width()
		+ 8 * 5
		+ 12;
	const bool wantTwoRow = availableWidth > 0 && availableWidth < singleRowNeeded;
	if (wantTwoRow == _presetCompactTwoRow) {
		return;
	}
	_presetCompactTwoRow = wantTwoRow;

	auto clearRow = [](QHBoxLayout *row) {
		while (QLayoutItem *item = row->takeAt(0)) {
			delete item;
		}
	};
	clearRow(_presetTopRow);
	clearRow(_presetBottomRow);

	if (_presetCompactTwoRow) {
		_presetOuterLayout->setContentsMargins(14, 8, 10, 10);
		_presetOuterLayout->setSpacing(6);
		_presetTopRow->addWidget(_presetLabel, 0, Qt::AlignVCenter);
		_presetTopRow->addStretch(1);
		_presetTopRow->addWidget(_moreSettingsButton, 0, Qt::AlignVCenter);

		_presetBottomRow->addWidget(_presetMicButton, 0, Qt::AlignVCenter);
		_presetBottomRow->addWidget(_presetCameraButton, 0, Qt::AlignVCenter);
		_presetBottomRow->addWidget(_presetE2eeButton, 0, Qt::AlignVCenter);
		_presetBottomRow->addStretch(1);
		_presetStrip->setFixedHeight(78);
	} else {
		_presetOuterLayout->setContentsMargins(14, 7, 10, 7);
		_presetOuterLayout->setSpacing(0);
		_presetTopRow->addWidget(_presetLabel, 0, Qt::AlignVCenter);
		_presetTopRow->addWidget(_presetMicButton, 0, Qt::AlignVCenter);
		_presetTopRow->addWidget(_presetCameraButton, 0, Qt::AlignVCenter);
		_presetTopRow->addWidget(_presetE2eeButton, 0, Qt::AlignVCenter);
		_presetTopRow->addStretch(1);
		_presetTopRow->addWidget(_moreSettingsButton, 0, Qt::AlignVCenter);
		_presetStrip->setFixedHeight(44);
	}
}

void MeetingMainWindow::refreshThemeVisuals() {
	if (_copilotButton) {
		_copilotButton->setChecked(_copilotVisible);
		Style::setControlRole(*_copilotButton,
			_copilotVisible ? Style::ControlRole::Primary : Style::ControlRole::Secondary);
		Style::setSemanticState(*_copilotButton,
			_copilotVisible ? Style::SemanticState::Normal : Style::SemanticState::Accent);
		_copilotButton->setIcon(Theme::icon(
			Theme::Icon::Sparkle,
			_copilotVisible ? Theme::ColorRole::OnAccent : Theme::ColorRole::Accent));
	}
	if (_settingsButton) {
		syncSettingsRestartIndicator();
	}
	if (_quickMeetingButton) {
		_quickMeetingButton->setIcon(Theme::icon(Theme::Icon::Video, Theme::ColorRole::OnAccent));
	}
	if (_scheduleMeetingButton) {
		_scheduleMeetingButton->setIcon(Theme::icon(Theme::Icon::Calendar, Theme::ColorRole::TextSecondary));
	}
	if (_shareScreenButton) {
		_shareScreenButton->setIcon(Theme::icon(Theme::Icon::ScreenShare, Theme::ColorRole::TextSecondary));
	}
	if (_allMeetingsButton) {
		_allMeetingsButton->setIcon(Theme::icon(Theme::Icon::ChevronRight, Theme::ColorRole::Accent));
	}
	if (_moreSettingsButton) {
		_moreSettingsButton->setIcon(Theme::icon(Theme::Icon::ChevronRight, Theme::ColorRole::TextSecondary));
	}
	if (_brandBadge) _brandBadge->update();
	if (_windowControls) _windowControls->update();
	if (_activeMeetingBanner && !_activeMeetingBanner->isHidden()) applyActiveMeetingBannerTheme();
	if (_multiDeviceBanner && !_multiDeviceBanner->isHidden()) applyMultiDeviceBannerTheme();
	if (_incomingCallBanner && !_incomingCallBanner->isHidden()) applyIncomingCallBannerTheme();
	syncAccountBadge();
	syncJoinPresets();
	update();
}

void MeetingMainWindow::showThemeImportToast(const QString &message, bool isError) {
	if (message.trimmed().isEmpty()) {
		return;
	}
	if (!_themeToastLabel) {
		_themeToastLabel = new QLabel(this);
		_themeToastLabel->setObjectName(QStringLiteral("mainThemeImportToast"));
		_themeToastLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
		Style::setSurfaceRole(*_themeToastLabel, Style::SurfaceRole::Popup);
		Style::setTypographyRole(*_themeToastLabel, Style::TypographyRole::Caption);
		_themeToastLabel->setAlignment(Qt::AlignCenter);
		_themeToastLabel->setContentsMargins(14, 6, 14, 6);
	}
	Style::setSemanticState(*_themeToastLabel,
		isError ? Style::SemanticState::Danger : Style::SemanticState::Success);
	_themeToastLabel->setText(message);
	_themeToastLabel->adjustSize();
	const QSize toastSize = _themeToastLabel->sizeHint().boundedTo(QSize(std::max(160, width() - 48), 64));
	const int toastX = std::max(16, (width() - toastSize.width()) / 2);
	const int toastY = kHeaderHeight + 12;
	_themeToastLabel->setGeometry(toastX, toastY, toastSize.width(), toastSize.height());
	_themeToastLabel->show();
	_themeToastLabel->raise();

	if (!_themeToastTimer) {
		_themeToastTimer = new QTimer(this);
		_themeToastTimer->setSingleShot(true);
		connect(_themeToastTimer, &QTimer::timeout, this, [this] {
			if (_themeToastLabel) {
				_themeToastLabel->hide();
			}
		});
	}
	_themeToastTimer->start(3500);
}

void MeetingMainWindow::showAccountMenu() {
	auto &session = OpenMeeting::SessionManager::instance();
	auto *menu = new QMenu(this);
	menu->setAttribute(Qt::WA_DeleteOnClose);
	AppTheme::styleMenu(
		*menu,
		AppTheme::effectiveTheme() == AppTheme::Theme::Dark
			? AppTheme::Tone::Dark
			: AppTheme::Tone::Light);
	const QString accountOrId = session.isLoggedIn()
		? resolveCurrentUserAccountOrId(session, _contactCatalog)
		: QString();
	const QString nick = session.nickname().trimmed();
	const QString displayName = nick.isEmpty() ? accountOrId : nick;
	QString statusStr;
	if (!session.isLoggedIn()) {
		statusStr = QCoreApplication::translate("MeetingUI", "Not Signed In");
	} else if (session.isLocalOnlyGuestSession()) {
		statusStr = QCoreApplication::translate("MeetingUI", "Current User: %1 (Offline Direct-Token Guest)").arg(displayName);
	} else {
		statusStr = QCoreApplication::translate("MeetingUI", "Current User: %1 (%2)").arg(displayName, accountOrId);
	}
	menu->addAction(statusStr)->setEnabled(false);
	menu->addSeparator();

	if (session.isLoggedIn() && !session.isGuestSession() && _contactCatalog) {
		auto *profileAction = menu->addAction(QCoreApplication::translate("MeetingUI", "Personal Profile..."));
		profileAction->setObjectName(QStringLiteral("mainPersonalProfile"));
		connect(profileAction, &QAction::triggered, this, [this] {
			if (!_contactCatalog) return;
			MeetingUI::UserProfileDialog dlg(*_contactCatalog, OpenMeeting::SessionManager::instance(), this);
			dlg.exec();
		}, Qt::QueuedConnection);
		const int count = session.activeSessions().size();
		auto *devicesAction = menu->addAction(
			count > 0
				? QCoreApplication::translate("MeetingUI", "Signed-in Devices (%1)...").arg(count)
				: QCoreApplication::translate("MeetingUI", "Signed-in Devices..."));
		devicesAction->setObjectName(QStringLiteral("mainSignedInDevices"));
		connect(devicesAction, &QAction::triggered, this, [this] {
			openActiveSessionsDialog();
		}, Qt::QueuedConnection);
		menu->addSeparator();
	}

	auto *switchAction = menu->addAction(QCoreApplication::translate("MeetingUI", "Switch Account / Sign In"));
	auto *logoutAction = menu->addAction(QCoreApplication::translate("MeetingUI", "Sign Out"));
	const auto reportCount = livekit::telemetry::InstalledTelemetryHistoryStore()
		? livekit::telemetry::InstalledTelemetryHistoryStore()->Status()->reports.size()
		: 0;
	auto *telemetryAction = menu->addAction(
		AppTheme::icon(AppTheme::Icon::Details),
		QCoreApplication::translate("MeetingUI", "Telemetry reports on this device (%1)")
			.arg(reportCount));
	telemetryAction->setObjectName(QStringLiteral("mainPostMeetingTelemetry"));

	connect(telemetryAction, &QAction::triggered, this, [this] {
		OpenPostMeetingTelemetryDialog(this);
	}, Qt::QueuedConnection);
	connect(switchAction, &QAction::triggered, this,
		[this] { handleUserLogout(); }, Qt::QueuedConnection);
	connect(logoutAction, &QAction::triggered, this,
		[this] { handleUserLogout(); }, Qt::QueuedConnection);

	const QPoint anchor = _accountButton
		? _accountButton->mapToGlobal(QPoint(0, _accountButton->height() + 6))
		: mapToGlobal(QPoint(width() - 220, kHeaderHeight + 4));
	menu->popup(anchor);
}

void MeetingMainWindow::triggerInlineJoin() {
	const QString rawId = _meetingIdInput ? _meetingIdInput->text().trimmed() : QString();
	beginMeetingEntry(rawId);
}

bool MeetingMainWindow::isTitleBarDragPosition(const QPoint &pos) const {
	if (!contentsRect().contains(pos) || pos.y() >= contentsRect().top() + kHeaderHeight) {
		return false;
	}
	QWidget *hit = childAt(pos);
	while (hit && hit != this) {
		if (hit == _windowControls ||
			qobject_cast<QAbstractButton *>(hit) ||
			qobject_cast<QLineEdit *>(hit)) {
			return false;
		}
		hit = hit->parentWidget();
	}
	return true;
}

void MeetingMainWindow::requestUserClose() {
	if (_forceQuit || _closeConfirmed || _sessionEndPending) {
		close();
		return;
	}
	const auto &prefs = OpenMeeting::SessionManager::instance().mediaPreferences();
	if (OpenMeeting::SessionManager::instance().isLoggedIn() && !prefs.quitOnMainWindowClose) {
		close();
		return;
	}
	confirmMainWindowClose();
}

void MeetingMainWindow::confirmMainWindowClose() {
	if (_closeConfirmBox) {
		if (_closeConfirmBox->isMinimized()) {
			_closeConfirmBox->showNormal();
		}
		_closeConfirmBox->raise();
		_closeConfirmBox->activateWindow();
		return;
	}
	const QPointer<QWidget> prevFocus = focusWidget();
	const bool inMeeting = (findActiveMeetingRoomWindow() != nullptr) ||
		(_activeMeetingCoordinator &&
			(_activeMeetingCoordinator->state() == OpenMeeting::MeetingState::InMeeting ||
			 _activeMeetingCoordinator->state() == OpenMeeting::MeetingState::Reconnecting));
	const QString title = QCoreApplication::translate("MeetingUI", "Quit %1").arg(AppBranding::name());
	const QString body = inMeeting
		? QCoreApplication::translate("MeetingUI", "You are currently in a meeting. Are you sure you want to quit %1?").arg(AppBranding::name())
		: QCoreApplication::translate("MeetingUI", "Are you sure you want to quit %1?").arg(AppBranding::name());
	auto *box = new QMessageBox(QMessageBox::Question, title, body, QMessageBox::NoButton, this);
	box->setObjectName(QStringLiteral("mainCloseConfirmation"));
	box->setAttribute(Qt::WA_DeleteOnClose, true);
	box->setWindowModality(Qt::WindowModal);
	box->setTextFormat(Qt::PlainText);
	box->setAccessibleName(body);
	box->setAccessibleDescription(body);
	auto *cancelBtn = box->addButton(
		QCoreApplication::translate("MeetingUI", "Cancel"), QMessageBox::RejectRole);
	cancelBtn->setObjectName(QStringLiteral("mainCloseCancel"));
	auto *quitBtn = box->addButton(
		QCoreApplication::translate("MeetingUI", "Quit"), QMessageBox::DestructiveRole);
	quitBtn->setObjectName(QStringLiteral("mainCloseConfirm"));
	box->setDefaultButton(cancelBtn);
	box->setEscapeButton(cancelBtn);
	_closeConfirmBox = box;
	QPointer<MeetingMainWindow> self(this);
	QPointer<QMessageBox> boxGuard(box);
	connect(box, &QMessageBox::finished, this, [self, boxGuard, quitBtn, prevFocus](int) {
		if (!self) {
			return;
		}
		if (self->_closeConfirmBox == boxGuard) {
			self->_closeConfirmBox = nullptr;
		}
		if (boxGuard && boxGuard->clickedButton() == quitBtn) {
			self->_closeConfirmed = true;
			if (self->_quitRequestedHandler) {
				self->prepareForQuit();
				self->_quitRequestedHandler();
			} else {
				self->close();
			}
			return;
		}
		if (prevFocus && self->isVisible() &&
			(prevFocus == self.data() || self->isAncestorOf(prevFocus)) &&
			prevFocus->isVisible() && prevFocus->isEnabled()) {
			prevFocus->setFocus(Qt::OtherFocusReason);
		}
	});
	box->open();
}

void MeetingMainWindow::handleUserLogout() {
	if (_sessionInvalidationDialogActive || _reauthLoginDialog) return;
	_sessionInvalidationDialogActive = true;
	const auto reset = qScopeGuard([this] { _sessionInvalidationDialogActive = false; });
	_minimizedToTray = false;
	if (_closeConfirmBox) {
		_closeConfirmBox->reject();
	}
	closeSettingsDialog();
	closeMeetingWindows();
	MeetingRoomWindow::closeStandaloneNotices();
	hideLogConsole();
	OpenMeeting::SessionManager::instance().logout();
	showLoginDialog();
}

void MeetingMainWindow::showLoginDialog() {
	// The main window is unavailable while no account is authenticated. The
	// login dialog has no parent so the hidden main window is never exposed.
	if (_closeConfirmBox) {
		_closeConfirmBox->reject();
	}
	closeSettingsDialog();
	hide();
	if (OpenMeeting::SessionManager::instance().isLoggedIn()) {
		syncGuestWorkspaceMode();
		syncAccountBadge();
		syncJoinPresets();
		if (!OpenMeeting::SessionManager::instance().isGuestSession()) {
			if (_meetingCatalog) _meetingCatalog->refreshUpcoming();
			startEventStreamForSession();
			if (_contactCatalog) _contactCatalog->refreshAll();
		} else {
			syncSchedule();
		}
		show();
		raise();
		activateWindow();
		return;
	}
	if (_reauthLoginDialog) {
		_reauthLoginDialog->show();
		_reauthLoginDialog->raise();
		_reauthLoginDialog->activateWindow();
		return;
	}

	auto *loginDlg = new LoginDialog(OpenMeeting::SessionManager::instance());
	loginDlg->setAttribute(Qt::WA_DeleteOnClose);
	_reauthLoginDialog = loginDlg;
	connect(loginDlg, &QDialog::accepted, this, [this] {
		_reauthLoginDialog = nullptr;
		if (OpenMeeting::SessionManager::instance().isLoggedIn()) {
			syncGuestWorkspaceMode();
			syncAccountBadge();
			syncJoinPresets();
			if (!OpenMeeting::SessionManager::instance().isGuestSession()) {
				if (_meetingCatalog) _meetingCatalog->refreshUpcoming();
				startEventStreamForSession();
				if (_contactCatalog) _contactCatalog->refreshAll();
			} else {
				syncSchedule();
			}
			show();
			raise();
			activateWindow();
			return;
		}
		QMessageBox::warning(
			nullptr,
			QCoreApplication::translate("MeetingUI", "Sign-In Incomplete"),
			QCoreApplication::translate("MeetingUI", "Your sign-in session could not be established. Please sign in again."));
		QTimer::singleShot(0, this, [this] {
			if (!_forceQuit) {
				showLoginDialog();
			}
		});
	});
	connect(loginDlg, &QDialog::rejected, this, [this] {
		_reauthLoginDialog = nullptr;
		if (_forceQuit) {
			return;
		}
		close();
		if (!_minimizedToTray && _quitRequestedHandler) {
			_quitRequestedHandler();
		}
	});
	loginDlg->open();
}

void MeetingMainWindow::closeMeetingWindows() {
	clearPendingMeetingEntry();
	const auto topLevelWidgets = QApplication::topLevelWidgets();
	for (QWidget *widget : topLevelWidgets) {
		if (auto *roomWindow = qobject_cast<MeetingRoomWindow *>(widget)) {
			roomWindow->close();
		}
	}
}

void MeetingMainWindow::hideLogConsole() {
	const auto topLevelWidgets = QApplication::topLevelWidgets();
	for (QWidget *widget : topLevelWidgets) {
		if (auto *console = qobject_cast<MeetingLogConsoleWindow *>(widget)) {
			console->hide();
		}
	}
}

void MeetingMainWindow::onSessionInvalidated(OpenMeeting::SessionInvalidationReason reason) {
	if (_sessionInvalidationDialogActive ||
		_reauthLoginDialog ||
		OpenMeeting::SessionManager::instance().isLoggedIn()) {
		return;
	}
	_sessionInvalidationDialogActive = true;
	const auto reset = qScopeGuard([this] { _sessionInvalidationDialogActive = false; });
	_minimizedToTray = false;
	if (_closeConfirmBox) {
		_closeConfirmBox->reject();
	}
	closeSettingsDialog();
	hide();
	hideLogConsole();

	const auto &reasonRef = reason;
	qWarning() << "[UI] Show session invalidation dialog, reason="
	           << static_cast<int>(reasonRef);

	// sessionInvalidated uses QueuedConnection across objects, so delivery order cannot be relied on
	// to run meeting windows before this window. Synchronously close all top-level meeting windows
	// before showing the global sign-in dialog so media and Room lifetimes converge first without duplicate per-meeting dialogs.
	for (QWidget *widget : QApplication::topLevelWidgets()) {
		auto *roomWindow = qobject_cast<MeetingRoomWindow *>(widget);
		if (roomWindow) {
			roomWindow->onSessionInvalidated(reasonRef);
		}
	}
	MeetingRoomWindow::closeStandaloneNotices();

	QString title = QCoreApplication::translate("MeetingUI", "Session Expired");
	QString body = QCoreApplication::translate("MeetingUI", "Your session has expired. Please sign in again.");
	if (reasonRef == OpenMeeting::SessionInvalidationReason::DuplicatedLogin) {
		title = QCoreApplication::translate("MeetingUI", "Account Signed Out");
		body = QCoreApplication::translate("MeetingUI", "Your account signed in on another device. This client has been signed out.");
	} else if (reasonRef == OpenMeeting::SessionInvalidationReason::PasswordChanged) {
		title = QCoreApplication::translate("MeetingUI", "Password Changed");
		body = QCoreApplication::translate("MeetingUI", "Your password was changed. Please sign in again with your new password.");
	} else if (reasonRef == OpenMeeting::SessionInvalidationReason::AccountDisabled) {
		title = QCoreApplication::translate("MeetingUI", "Account Disabled");
		body = QCoreApplication::translate("MeetingUI", "This account has been disabled by an administrator.");
	} else if (reasonRef == OpenMeeting::SessionInvalidationReason::TokenRevoked) {
		title = QCoreApplication::translate("MeetingUI", "Device Signed Out");
		body = QCoreApplication::translate("MeetingUI", "This device session was revoked. Please sign in again.");
	} else if (reasonRef == OpenMeeting::SessionInvalidationReason::RefreshExpired) {
		title = QCoreApplication::translate("MeetingUI", "Session Expired");
		body = QCoreApplication::translate("MeetingUI", "Your long-lived sign-in session has expired. Please sign in again.");
	}
	QMessageBox::warning(nullptr, title, body);

	// SessionManager already cleared the token and local user settings via logout(false) before emitting
	// sessionInvalidated; this only returns the user to a UI where they can re-authenticate.
	showLoginDialog();
}

void MeetingMainWindow::onCardClicked(ActionCardType type) {
#if defined(Q_OS_LINUX)
	// Reject the action before reserving entry or creating a meeting, including
	// invocations that do not originate from the disabled home-screen card.
	if (type == ActionCardType::ShareScreen && !livekit::DesktopCaptureSupported()) return;
#endif
	if (type == ActionCardType::JoinMeeting) {
		beginMeetingEntry();
		return;
	}

	if (type == ActionCardType::QuickMeeting || type == ActionCardType::ShareScreen) {
		// Reserve before modal dialogs: joining also sends HTTP from its dialog.
		auto meetingReservation = _meetingEntryGuard.tryAcquire();
		if (!meetingReservation) {
			QMessageBox::information(this, QCoreApplication::translate("MeetingUI", "Meeting Busy"),
				QCoreApplication::translate("MeetingUI", "A meeting is already open or a request is in progress. Finish or close it before trying again."));
			return;
		}
		openQuickMeeting(std::move(meetingReservation), type == ActionCardType::ShareScreen);
		return;
	}
	if (type == ActionCardType::ScheduleMeeting) {
		showBookingDialog();
	}
}

void MeetingMainWindow::openQuickMeeting(
		std::unique_ptr<QObject> reservation, bool startScreenShare) {
	auto &session = OpenMeeting::SessionManager::instance();
	if (!session.isLoggedIn()) {
		LoginDialog loginDlg(this);
		if (loginDlg.exec() != QDialog::Accepted) return;
		if (!session.isLoggedIn()) {
			QMessageBox::warning(
				this,
				QCoreApplication::translate("MeetingUI", "Sign-In Incomplete"),
				QCoreApplication::translate("MeetingUI", "Your sign-in session could not be established. Please sign in again."));
			return;
		}
	}
	if (session.isLocalOnlyGuestSession()) {
		QMessageBox::information(
			this,
			QCoreApplication::translate("MeetingUI", "Business Server Offline"),
			QCoreApplication::translate("MeetingUI",
				"The business server was unreachable when entering guest mode. Reconnect from Switch Account / Sign In to start a Quick Meeting, or use Join Meeting > Advanced LiveKit Connection with a token."));
		return;
	}

	livekit::MeetingEncryptionRequest encryption;
	try {
		encryption = session.meetingEncryptionRequest(startScreenShare
			? OpenMeeting::MeetingEncryptionEntry::ScreenShare
			: OpenMeeting::MeetingEncryptionEntry::QuickMeeting);
	} catch (const livekit::EncryptionRequestException &) {
		QMessageBox::warning(this, QCoreApplication::translate("MeetingUI", "Meeting Encryption"),
			QCoreApplication::translate("MeetingUI", "Set an encryption key in Settings > Security before joining."));
		return;
	}
	auto coordinator = OpenMeeting::MeetingCoordinator::create();
	bindMeetingCatalog(coordinator.get());
	const auto prefs = session.mediaPreferences();

	MeetingRoomWindow::Config config;
	config.displayName = session.nickname();
	config.audioMuted = !prefs.enableMicrophone;
	config.videoEnabled = prefs.enableVideo;
	config.invitationMode = InvitationMode::BusinessMeetingId;
	populateCopilotConfig(config, this, _agentCoordinator, _contactCatalog, _presenceWatch, _callInvite);

	if (!coordinator->pageTiming()) coordinator->observePageTiming(std::make_shared<livekit::diagnostic::UiTimingMeasurement>(
		livekit::diagnostic::TimingMetric::UiFirstPaint, livekit::diagnostic::TimingScene::Meeting));
	auto *roomWindow = new MeetingRoomWindow(config, coordinator);
	reservation->setParent(roomWindow);
	reservation.release();
	roomWindow->setAttribute(Qt::WA_DeleteOnClose);
	prepareSettingsForMeetingRoom(roomWindow);
	if (startScreenShare) {
        ArmAutomaticScreenShare(coordinator.get(), roomWindow, [roomWindow] {
            roomWindow->requestDefaultScreenShare();
        });
	}
	const auto title = QCoreApplication::translate("MeetingUI", "%1's Instant Meeting").arg(session.nickname());
	roomWindow->show();
	roomWindow->prepareMediaAndJoin([coordinator, title, prefs, encryption = std::move(encryption)]() mutable {
		coordinator->createAndJoinQuickMeetingAsync(title, 3600, prefs, std::move(encryption));
	});
}

void MeetingMainWindow::beginMeetingEntry(
		const QString &meetingId,
		std::optional<OpenMeeting::MeetingSettings> meetingSettings,
		bool requireFreshDetail,
		bool shareScreenAfterJoin) {
	auto reservation = _meetingEntryGuard.tryAcquire();
	if (!reservation) {
		QMessageBox::information(this, QCoreApplication::translate("MeetingUI", "Meeting Busy"),
			QCoreApplication::translate("MeetingUI", "A meeting is already open or a request is in progress. Finish or close it before trying again."));
		return;
	}

	if (!requireFreshDetail) {
		openJoinMeetingDialog(
			std::move(reservation), meetingId, std::move(meetingSettings), shareScreenAfterJoin);
		return;
	}

	_pendingMeetingReservation = std::move(reservation);
	_pendingMeetingId = meetingId;
	_pendingShareScreen = shareScreenAfterJoin;
	const auto generation = ++_pendingMeetingEntryGeneration;
	auto *progress = new QProgressDialog(
		QCoreApplication::translate("MeetingUI", "Loading the latest meeting details..."),
		QCoreApplication::translate("MeetingUI", "Cancel"), 0, 0, this);
	progress->setWindowTitle(QCoreApplication::translate("MeetingUI", "Preparing to Join"));
	progress->setWindowModality(Qt::WindowModal);
	progress->setAutoClose(false);
	progress->setAutoReset(false);
	progress->setMinimumDuration(0);
	progress->setAttribute(Qt::WA_DeleteOnClose);
	_pendingMeetingProgress = progress;
	connect(progress, &QProgressDialog::canceled, this, [this, generation] {
		if (generation == _pendingMeetingEntryGeneration) clearPendingMeetingEntry();
	});
	progress->show();
	_meetingCatalog->loadMeetingDetail(meetingId);
}

void MeetingMainWindow::openJoinMeetingDialog(
		std::unique_ptr<QObject> reservation,
		const QString &meetingId,
		std::optional<OpenMeeting::MeetingSettings> meetingSettings,
		bool shareScreenAfterJoin,
		const QString &initialPassword) {
	JoinMeetingDialog dialog(this, meetingId, meetingSettings);
	dialog.setMeetingPassword(initialPassword);
	if (dialog.exec() != QDialog::Accepted) return;
	if (dialog.serverUrl().isEmpty() || dialog.token().isEmpty()) {
		QMessageBox::warning(this, QCoreApplication::translate("MeetingUI", "Unable to Join Meeting"),
			QCoreApplication::translate("MeetingUI", "Meeting credentials are incomplete. Please try again."));
		return;
	}

	auto encryption = dialog.takeEncryptionRequest();
	if (!encryption) {
		QMessageBox::warning(
			this,
			QCoreApplication::translate("MeetingUI", "Unable to Join Meeting"),
			QCoreApplication::translate("MeetingUI", "Meeting encryption settings could not be prepared. Please try again."));
		return;
	}
	auto coordinator = OpenMeeting::MeetingCoordinator::create();
	coordinator->observeJoinTiming(dialog.takeJoinTiming());
	coordinator->observePageTiming(dialog.takePageTiming());
	auto preferences = OpenMeeting::SessionManager::instance().mediaPreferences();
	preferences.enableMicrophone = !dialog.isAudioMuted();
	preferences.enableVideo = !dialog.isVideoMuted();

	MeetingRoomWindow::Config config;
	config.serverUrl = dialog.serverUrl();
	config.token = dialog.token();
	config.meetingId = dialog.meetingId();
	config.displayName = dialog.displayName();
	config.audioMuted = dialog.isAudioMuted() ||
		(meetingSettings && meetingSettings->disableMicrophoneOnJoin);
	config.videoEnabled = !dialog.isVideoMuted() &&
		(!meetingSettings || !meetingSettings->disableCameraOnJoin);
	preferences.enableMicrophone = !config.audioMuted;
	preferences.enableVideo = config.videoEnabled;
	if (auto sample = coordinator->joinTiming())
		sample->Media(!config.audioMuted, config.videoEnabled, false, false);
	if (!dialog.isManualConnection()) bindMeetingCatalog(coordinator.get());
	config.invitationMode = dialog.isManualConnection()
		? InvitationMode::Disabled
		: InvitationMode::BusinessMeetingId;
	populateCopilotConfig(config, this, _agentCoordinator, _contactCatalog, _presenceWatch, _callInvite);

	if (!coordinator->pageTiming()) coordinator->observePageTiming(std::make_shared<livekit::diagnostic::UiTimingMeasurement>(
		livekit::diagnostic::TimingMetric::UiFirstPaint, livekit::diagnostic::TimingScene::Meeting));
	auto *roomWindow = new MeetingRoomWindow(config, coordinator);
	reservation->setParent(roomWindow);
	reservation.release();
	roomWindow->setAttribute(Qt::WA_DeleteOnClose);
	prepareSettingsForMeetingRoom(roomWindow);
	if (shareScreenAfterJoin) {
        ArmAutomaticScreenShare(coordinator.get(), roomWindow, [roomWindow] {
            roomWindow->requestDefaultScreenShare();
        });
	}
	roomWindow->show();
	roomWindow->prepareMediaAndJoin([coordinator, config, preferences, encryption = std::move(*encryption)]() mutable {
		coordinator->connectDirectlyAsync(
			config.serverUrl, config.token, config.meetingId, config.displayName, preferences, std::move(encryption));
	});
}

void MeetingMainWindow::handlePendingMeetingEntryDetail() {
	if (!_pendingMeetingReservation || _pendingMeetingId.isEmpty()) return;
	const auto &state = _meetingCatalog->detailState();
	if (state.meetingId != _pendingMeetingId || state.refreshing) return;

	if (state.state == OpenMeeting::MeetingCatalogLoadState::Ready &&
		state.error.code == 0 && state.detail &&
		state.detail->record.meetingId == _pendingMeetingId) {
		const auto status = state.detail->record.status;
		if (status != OpenMeeting::MeetingStatus::Scheduled &&
			status != OpenMeeting::MeetingStatus::InProgress) {
			clearPendingMeetingEntry();
			QMessageBox::information(this, QCoreApplication::translate("MeetingUI", "Unable to Join Meeting"),
				QCoreApplication::translate("MeetingUI", "This meeting cannot be joined in its current state."));
			return;
		}

		auto reservation = std::move(_pendingMeetingReservation);
		const auto meetingId = _pendingMeetingId;
		const auto settings = state.detail->record.settings;
		const auto initialPassword = state.detail->password;
		const bool shareScreen = _pendingShareScreen;
		clearPendingMeetingEntry();
		openJoinMeetingDialog(
			std::move(reservation), meetingId, settings, shareScreen, initialPassword);
		return;
	}

	clearPendingMeetingEntry();
	QMessageBox::warning(this, QCoreApplication::translate("MeetingUI", "Unable to Read Meeting"),
		QCoreApplication::translate("MeetingUI", "Unable to get the latest meeting details. Check your network and try again."));
}

void MeetingMainWindow::clearPendingMeetingEntry() {
	++_pendingMeetingEntryGeneration;
	_pendingMeetingReservation.reset();
	_pendingMeetingId.clear();
	_pendingShareScreen = false;
	if (_pendingMeetingProgress) {
		disconnect(_pendingMeetingProgress, nullptr, this, nullptr);
		_pendingMeetingProgress->close();
		_pendingMeetingProgress = nullptr;
	}
}

void MeetingMainWindow::showBookingDialog(const QStringList &preselectedInvitees) {
	auto &session = OpenMeeting::SessionManager::instance();
	if (!session.isLoggedIn()) {
		QMessageBox::information(this, QCoreApplication::translate("MeetingUI", "Sign-In Required"),
			QCoreApplication::translate("MeetingUI", "Sign in to schedule a meeting."));
		return;
	}
	if (session.isGuestSession()) {
		QMessageBox::information(this, QCoreApplication::translate("MeetingUI", "Account Required"),
			QCoreApplication::translate("MeetingUI", "Guest sessions can join meetings or start a Quick Meeting. Sign in with an account to schedule meetings."));
		return;
	}
	MeetingBookingDialog dialog(*_meetingCatalog, session, this, _contactCatalog, _presenceWatch);
	if (!preselectedInvitees.isEmpty()) {
		dialog.setPreselectedInvitees(preselectedInvitees);
	}
	dialog.exec();
}

void MeetingMainWindow::showMeetingListDialog() {
	auto &session = OpenMeeting::SessionManager::instance();
	if (!session.isLoggedIn()) {
		QMessageBox::information(this, QCoreApplication::translate("MeetingUI", "Sign-In Required"),
			QCoreApplication::translate("MeetingUI", "Sign in to view the meeting list."));
		return;
	}
	if (session.isGuestSession()) {
		QMessageBox::information(this, QCoreApplication::translate("MeetingUI", "Account Required"),
			QCoreApplication::translate("MeetingUI", "Meeting schedule history requires a signed-in account."));
		return;
	}
	MeetingListDialog dialog(*_meetingCatalog, session, this);
	const auto resetConn = connect(&session, &OpenMeeting::SessionManager::authenticationReset,
		&dialog, &QDialog::reject);
	QString requestedJoinMeetingId;
	std::optional<OpenMeeting::MeetingCatalogDetail> pendingDetailJoin;
	quint64 pendingDetailAuthGeneration = 0;
	connect(&dialog, &MeetingListDialog::meetingActivated,
		this, [this, &dialog, &session, &pendingDetailJoin, &pendingDetailAuthGeneration](const QString &meetingId) {
			if (meetingId.isEmpty() || !session.isLoggedIn()) return;
			const auto authGeneration = session.authGeneration();
			MeetingDetailDialog detailDialog(
				meetingId,
				*_meetingCatalog,
				session,
				&dialog,
				_contactCatalog,
				_presenceWatch,
				_agentCoordinator.get());
			if (detailDialog.exec() != QDialog::Accepted || !session.isLoggedIn() ||
				session.authGeneration() != authGeneration) {
				return;
			}
			if (const auto detail = detailDialog.detailForJoin()) {
				pendingDetailJoin = *detail;
				pendingDetailAuthGeneration = authGeneration;
				dialog.accept();
			}
		});
	connect(&dialog, &MeetingListDialog::joinRequested,
		this, [&dialog, &requestedJoinMeetingId](const QString &meetingId) {
			requestedJoinMeetingId = meetingId;
			dialog.accept();
		});
	dialog.exec();
	disconnect(resetConn);
	if (pendingDetailJoin.has_value()) {
		joinMeetingFromCatalogDetail(*pendingDetailJoin, pendingDetailAuthGeneration);
		return;
	}
	if (!requestedJoinMeetingId.isEmpty()) {
		beginMeetingEntry(requestedJoinMeetingId, std::nullopt, true);
	}
}

void MeetingMainWindow::showMeetingDetail(const QString &meetingId) {
	if (meetingId.isEmpty()) return;
	auto &session = OpenMeeting::SessionManager::instance();
	const auto authGeneration = session.authGeneration();
	MeetingDetailDialog dialog(
		meetingId,
		*_meetingCatalog,
		session,
		this,
		_contactCatalog,
		_presenceWatch,
		_agentCoordinator.get());
	if (dialog.exec() != QDialog::Accepted || !session.isLoggedIn() ||
		session.authGeneration() != authGeneration) return;
	if (const auto detail = dialog.detailForJoin()) {
		joinMeetingFromCatalogDetail(*detail, authGeneration);
	}
}

void MeetingMainWindow::joinMeetingFromCatalogDetail(
		const OpenMeeting::MeetingCatalogDetail &detail,
		quint64 authGeneration) {
	auto &session = OpenMeeting::SessionManager::instance();
	if (!session.isLoggedIn() || session.authGeneration() != authGeneration) {
		return;
	}
	auto reservation = _meetingEntryGuard.tryAcquire();
	if (!reservation) {
		QMessageBox::information(this, QCoreApplication::translate("MeetingUI", "Meeting Busy"),
			QCoreApplication::translate("MeetingUI", "A meeting is already open or a request is in progress. Finish or close it before trying again."));
		return;
	}
	if (detail.record.hasPassword && detail.password.trimmed().isEmpty()) {
		openJoinMeetingDialog(
			std::move(reservation),
			detail.record.meetingId,
			detail.record.settings,
			false);
		return;
	}

	livekit::MeetingEncryptionRequest encryption;
	try {
		encryption = session.meetingEncryptionRequest(OpenMeeting::MeetingEncryptionEntry::MeetingDetails);
	} catch (const livekit::EncryptionRequestException &) {
		QMessageBox::warning(this, QCoreApplication::translate("MeetingUI", "Meeting Encryption"),
			QCoreApplication::translate("MeetingUI", "Set an encryption key in Settings > Security before joining."));
		return;
	}
	auto preferences = session.mediaPreferences();
	preferences.enableMicrophone = preferences.enableMicrophone &&
		!detail.record.settings.disableMicrophoneOnJoin;
	preferences.enableVideo = preferences.enableVideo &&
		!detail.record.settings.disableCameraOnJoin;
	MeetingRoomWindow::Config config;
	config.meetingId = detail.record.meetingId;
	config.displayName = session.nickname();
	config.audioMuted = !preferences.enableMicrophone;
	config.videoEnabled = preferences.enableVideo;
	config.invitationMode = InvitationMode::BusinessMeetingId;
	populateCopilotConfig(config, this, _agentCoordinator, _contactCatalog, _presenceWatch, _callInvite);

	auto coordinator = OpenMeeting::MeetingCoordinator::create();
	bindMeetingCatalog(coordinator.get());
	if (!coordinator->pageTiming()) coordinator->observePageTiming(std::make_shared<livekit::diagnostic::UiTimingMeasurement>(
		livekit::diagnostic::TimingMetric::UiFirstPaint, livekit::diagnostic::TimingScene::Meeting));
	auto *roomWindow = new MeetingRoomWindow(config, coordinator);
	reservation->setParent(roomWindow);
	reservation.release();
	roomWindow->setAttribute(Qt::WA_DeleteOnClose);
	prepareSettingsForMeetingRoom(roomWindow);
	roomWindow->show();
	roomWindow->prepareMediaAndJoin([coordinator, config, preferences,
		password = detail.password, authGeneration, sessionManager = &session,
		window = QPointer<MeetingRoomWindow>(roomWindow), encryption = std::move(encryption)]() mutable {
		if (!sessionManager->isLoggedIn() || sessionManager->authGeneration() != authGeneration) {
			encryption.Revoke();
			if (window) window->close();
			if (!sessionManager->isSessionInvalidating()) {
				MeetingRoomWindow::showStandaloneNotice(
					QStringLiteral("meetingOperationError"),
					QMessageBox::Warning,
					QCoreApplication::translate("MeetingUI", "Sign-In Required"),
					QCoreApplication::translate("MeetingUI", "Your account session changed before joining the meeting. Please sign in and try again."));
			}
			return;
		}
		coordinator->joinMeetingAsync(config.meetingId, password, config.displayName,
			preferences, std::move(encryption));
	});
}

void MeetingMainWindow::bindMeetingCatalog(OpenMeeting::MeetingCoordinator *coordinator) {
	using namespace OpenMeeting;
	// QPointer is already null in destroyed(). Keep a separate identity for the
	// binding so a late signal cannot release or update its successor.
	const auto previous = _meetingCatalogBinding.lock();
	const bool replacingActive = _activeMeetingCoordinator && previous && previous->active;
	const auto binding = std::make_shared<MeetingCatalogBinding>();
	_meetingCatalogBinding = binding;
	_activeMeetingCoordinator = coordinator;
	auto &session = SessionManager::instance();
	const auto authGeneration = session.authGeneration();
	const auto userId = session.userId();
	const auto service = session.serverBaseUrl();
	const QPointer<MeetingCatalogController> catalog(_meetingCatalog);
	const QPointer<PresenceWatchController> presence(_presenceWatch);
	const QPointer<MeetingMainWindow> mainWin(this);
	const QPointer<MeetingCoordinator> owner(coordinator);
	const auto currentBinding = [mainWin, owner, binding] {
		return mainWin && mainWin->_meetingCatalogBinding.lock() == binding &&
			mainWin->_activeMeetingCoordinator == owner;
	};
	const auto currentAccount = [authGeneration, userId, service] {
		const auto &session = SessionManager::instance();
		return session.isLoggedIn() && !session.isGuestSession() &&
			session.authGeneration() == authGeneration &&
			session.userId() == userId && session.serverBaseUrl() == service;
	};
	const auto clearProjection = [mainWin, catalog, presence, currentAccount](
			const std::shared_ptr<MeetingCatalogBinding> &expected) {
		if (!mainWin || mainWin->_meetingCatalogBinding.lock() != expected ||
			(expected && expected->active) || !currentAccount()) return;
		if (presence) presence->setLocalInMeeting(false);
		// A synchronous presence listener may bind a new room. Until it commits,
		// the catalog still holds the outgoing room's projection.
		const auto catalogUnclaimed = [&] {
			if (!mainWin || !catalog || !currentAccount()) return false;
			const auto current = mainWin->_meetingCatalogBinding.lock();
			return !current || !current->active;
		};
		if (catalogUnclaimed()) catalog->clearActiveMeeting();
		if (catalogUnclaimed()) catalog->refreshUpcoming();
	};
	const auto project = [catalog, presence, owner, binding, currentBinding, currentAccount] {
		if (!currentBinding() || !catalog || !owner || !currentAccount()) return;
		const auto &detail = owner->meetingDetail();
		const auto meetingId = owner->currentMeetingId();
		auto &active = binding->active;
		if (meetingId.isEmpty()) return;
		// InMeeting can expose remote media before the startup transaction commits.
		if (!owner->isMeetingReady() && !(owner->state() == MeetingState::Reconnecting &&
			active && active->meetingId == meetingId)) return;
		if (active && active->meetingId == meetingId &&
			active->title == detail.meetingName &&
			active->creatorUserId == detail.creatorUserId &&
			active->hostUserId == detail.effectiveHostUserId() &&
			active->startTimeSeconds == detail.startTime) return;
		MeetingRecord record;
		for (const auto &existing : catalog->upcomingState().meetings) {
			if (existing.meetingId == meetingId) { record = existing; break; }
		}
		record.meetingId = meetingId;
		record.title = detail.meetingName;
		record.creatorUserId = detail.creatorUserId;
		record.hostUserId = detail.effectiveHostUserId();
		record.status = MeetingStatus::InProgress;
		record.rawStatus = meetingStatusToWire(record.status);
		record.startTimeSeconds = detail.startTime;
		active = record;
		catalog->setActiveMeeting(record);
		if (presence && currentBinding() && currentAccount()) presence->setLocalInMeeting(true, meetingId);
		if (catalog && currentBinding() && currentAccount()) catalog->refreshUpcoming();
	};
	const auto syncTray = [mainWin, owner, currentBinding] {
		if (!currentBinding() || !owner) return;
		mainWin->syncActiveMeetingBanner();
		if (!currentBinding() || !owner || !mainWin->_trayController) return;
		if (owner->state() != MeetingState::InMeeting && owner->state() != MeetingState::Reconnecting) {
			mainWin->_trayController->updateInMeetingState(false);
			return;
		}
		const QString title = owner->meetingDetail().meetingName.trimmed().isEmpty()
			? owner->currentMeetingId()
			: owner->meetingDetail().meetingName.trimmed();
		mainWin->_trayController->updateInMeetingState(
			true,
			title,
			owner->isLocalAudioMuted(),
			owner->state() == MeetingState::InMeeting);
	};
	const auto update = [project, syncTray] {
		project();
		syncTray();
	};
	connect(coordinator, &MeetingCoordinator::meetingJoinedSuccessfully, this,
		[update](const QString &) { update(); });
	connect(coordinator, &MeetingCoordinator::hostRoleChanged, this,
		[update](const QString &, const QString &) { update(); });
	// Metadata can arrive after the join signal (or be cleared on reconnect).
	connect(coordinator, &MeetingCoordinator::meetingDetailUpdated, this,
		[update](const MeetingDetail &) { update(); });
	connect(coordinator, &MeetingCoordinator::stateChanged, this,
		[syncTray](MeetingState, const QString &) { syncTray(); });
	connect(coordinator, &MeetingCoordinator::localAudioMuteChanged, this,
		[syncTray](bool) { syncTray(); });
	const auto finish = [mainWin, binding, currentBinding, clearProjection] {
		if (!currentBinding()) return;
		mainWin->_meetingCatalogBinding.reset();
		mainWin->_activeMeetingCoordinator = nullptr;
		if (std::exchange(binding->active, std::nullopt)) clearProjection({});
		if (!mainWin || !mainWin->_meetingCatalogBinding.expired()) return;
		mainWin->syncActiveMeetingBanner();
		if (mainWin && mainWin->_meetingCatalogBinding.expired() && mainWin->_trayController) {
			mainWin->_trayController->updateInMeetingState(false);
		}
	};
	connect(coordinator, &MeetingCoordinator::meetingLeft, this, finish);
	connect(coordinator, &QObject::destroyed, this, finish);
	if (replacingActive) {
		previous->active.reset();
		clearProjection(binding);
	}
	syncTray();
}

void MeetingMainWindow::syncSchedule() {
	if (_scheduleWidget && _meetingCatalog) {
		_scheduleWidget->setCurrentUserId(OpenMeeting::SessionManager::instance().userId());
		_scheduleWidget->setMeetingState(_meetingCatalog->upcomingState());
	}
}

void MeetingMainWindow::setupContactsAndCallRuntime() {
	auto &session = OpenMeeting::SessionManager::instance();
	_eventStream = new OpenMeeting::UserEventStreamClient(session, this);
	_contactCatalog = new OpenMeeting::ContactCatalogController(session, this);
	_presenceWatch = new OpenMeeting::PresenceWatchController(session, *_contactCatalog, *_eventStream, this);
	_callInvite = new OpenMeeting::CallInviteController(session, *_eventStream, this);

	if (_agentCoordinator) {
		_agentCoordinator->attachContacts(_contactCatalog, _presenceWatch, _callInvite);
	}

	connect(_eventStream, &OpenMeeting::UserEventStreamClient::syncSeqAdvanced, this, [this](qint64 seq) {
		if (_contactCatalog) _contactCatalog->advanceSyncSeq(seq);
	});
	connect(_eventStream, &OpenMeeting::UserEventStreamClient::contactRelationUpdated, this, [this](const QJsonObject &payload) {
		if (_contactCatalog) _contactCatalog->applyRelationEvent(payload);
	});
	connect(_eventStream, &OpenMeeting::UserEventStreamClient::contactRequestReceived, this, [this](const QJsonObject &payload) {
		if (_contactCatalog) _contactCatalog->applyRequestReceivedEvent(payload);
	});
	connect(_eventStream, &OpenMeeting::UserEventStreamClient::contactRequestHandled, this, [this](const QJsonObject &payload) {
		if (_contactCatalog) _contactCatalog->applyRequestHandledEvent(payload);
	});
	connect(_eventStream, &OpenMeeting::UserEventStreamClient::orgTreeUpdated, this, [this](qint64 treeVersion) {
		if (_contactCatalog) _contactCatalog->applyOrgTreeUpdatedEvent(treeVersion);
	});
	connect(_eventStream, &OpenMeeting::UserEventStreamClient::syncResetRequired, this, [this] {
		if (_contactCatalog) _contactCatalog->handleSyncResetRequired();
	});
	connect(_eventStream, &OpenMeeting::UserEventStreamClient::meetingInvited, this, [this](const QJsonObject &) {
		if (_meetingCatalog) _meetingCatalog->refreshUpcoming();
	});
	const auto mapWsInvalidation = [](const QString &reason, OpenMeeting::SessionInvalidationReason fallback) {
		const QString r = reason.trimmed().toLower();
		if (r == QStringLiteral("password_changed")) return OpenMeeting::SessionInvalidationReason::PasswordChanged;
		if (r == QStringLiteral("account_disabled")) return OpenMeeting::SessionInvalidationReason::AccountDisabled;
		if (r == QStringLiteral("refresh_expired")) return OpenMeeting::SessionInvalidationReason::RefreshExpired;
		if (r == QStringLiteral("token_revoked") || r == QStringLiteral("reuse_detected") ||
			r == QStringLiteral("admin_kick") || r == QStringLiteral("token_invalid") ||
			r == QStringLiteral("logout")) {
			return OpenMeeting::SessionInvalidationReason::TokenRevoked;
		}
		if (r == QStringLiteral("token_expired")) return OpenMeeting::SessionInvalidationReason::TokenExpired;
		if (r == QStringLiteral("duplicated_login")) return OpenMeeting::SessionInvalidationReason::DuplicatedLogin;
		return fallback;
	};
	connect(_eventStream, &OpenMeeting::UserEventStreamClient::sessionKicked, this, [mapWsInvalidation](const QString &reason) {
		OpenMeeting::SessionManager::instance().invalidateSession(
			mapWsInvalidation(reason, OpenMeeting::SessionInvalidationReason::DuplicatedLogin));
	});
	connect(_eventStream, &OpenMeeting::UserEventStreamClient::sessionAuthRejected, this, [mapWsInvalidation](const QString &reason) {
		OpenMeeting::SessionManager::instance().invalidateSession(
			mapWsInvalidation(reason, OpenMeeting::SessionInvalidationReason::TokenExpired));
	});

	connect(_contactCatalog, &OpenMeeting::ContactCatalogController::pendingRequestCountChanged, this, [this](qint64) {
		updateContactsNavBadge();
	});
	connect(_contactCatalog, &OpenMeeting::ContactCatalogController::selfProfileChanged, this, [this] {
		syncAccountBadge();
	});

	_callInvite->setEntryArbitrationHooks(
		[this]() { return _meetingEntryGuard.tryAcquire(); },
		[this]() {
			if (!_activeMeetingCoordinator) return false;
			const auto st = _activeMeetingCoordinator->state();
			return st == OpenMeeting::MeetingState::InMeeting ||
				st == OpenMeeting::MeetingState::Reconnecting ||
				st == OpenMeeting::MeetingState::ConnectingRoom ||
				st == OpenMeeting::MeetingState::StartingLocalMedia;
		},
		[this]() {
			return _activeMeetingCoordinator ? _activeMeetingCoordinator->currentMeetingId() : QString();
		},
		[this]() {
			return _activeMeetingCoordinator ? _activeMeetingCoordinator->requiresEncryption() : false;
		},
		[this](OpenMeeting::CallJoinHandoff &&handoff) {
			joinCallMeeting(std::move(handoff));
		});
	_callInvite->setInviteRoomProvider([this] {
		return _activeMeetingCoordinator ? _activeMeetingCoordinator->room() : nullptr;
	});

	connect(_callInvite, &OpenMeeting::CallInviteController::incomingCallRinging,
		this, [this](const OpenMeeting::CallSession &callSession) {
			if (!_incomingCallWindow) {
				_incomingCallWindow = new IncomingCallWindow();
				connect(_incomingCallWindow, &IncomingCallWindow::acceptClicked, this, [this] {
					if (_callInvite) _callInvite->acceptIncomingCall();
				});
				connect(_incomingCallWindow, &IncomingCallWindow::rejectClicked, this, [this] {
					if (_callInvite) _callInvite->rejectIncomingCall();
				});
			}
			_incomingCallWindow->presentCall(callSession, _callInvite->remainingSeconds());
			syncIncomingCallBanner();

			const QString nextNotifId = QStringLiteral("incoming-call-%1").arg(callSession.callId);
			if (!_activeIncomingCallNotificationId.isEmpty() &&
				_activeIncomingCallNotificationId != nextNotifId &&
				_trayController) {
				_trayController->dismissNotification(_activeIncomingCallNotificationId);
				_activeIncomingCallNotificationId.clear();
			}
			const bool isWayland = QGuiApplication::platformName().contains(
				QStringLiteral("wayland"), Qt::CaseInsensitive);
			if (_trayController && (isWayland || !isVisible() || isMinimized() || !isActiveWindow())) {
				const QString catalogCaller = _contactCatalog
					? _contactCatalog->displayNameForUser(callSession.callerUserId)
					: QString();
				const QString effectiveCaller = !catalogCaller.trimmed().isEmpty()
					? catalogCaller.trimmed()
					: (!callSession.callerNickname.trimmed().isEmpty()
						? callSession.callerNickname.trimmed()
						: callSession.callerUserId);
				Platform::DesktopNotificationRequest req;
				req.id = nextNotifId;
				req.title = QCoreApplication::translate("MeetingUI", "Incoming Meeting Call");
				req.body = QCoreApplication::translate("MeetingUI", "%1 is inviting you to join a meeting.")
					.arg(effectiveCaller);
				req.category = Platform::DesktopNotificationCategory::IncomingCall;
				req.timeoutMs = std::max(10000, _callInvite->remainingSeconds() * 1000);
				req.actions = {
					{QStringLiteral("accept"), QCoreApplication::translate("MeetingUI", "Accept")},
					{QStringLiteral("decline"), QCoreApplication::translate("MeetingUI", "Decline")},
				};
				if (_trayController->notify(req, callSession.callId)) {
					_activeIncomingCallNotificationId = req.id;
				}
			}
		});

	connect(_callInvite, &OpenMeeting::CallInviteController::outgoingCallRinging,
		this, [this](const OpenMeeting::CallSession &callSession) {
			if (!_outgoingCallOverlay) {
				_outgoingCallOverlay = new OutgoingCallOverlay(this);
				connect(_outgoingCallOverlay, &OutgoingCallOverlay::cancelClicked, this, [this] {
					if (_callInvite) _callInvite->cancelOutgoingCall();
				});
			}
			const QString calleeName = _contactCatalog
				? _contactCatalog->displayNameForUser(callSession.calleeUserId)
				: callSession.calleeUserId;
			_outgoingCallOverlay->presentOutgoing(callSession, calleeName, _callInvite->remainingSeconds());
		});

	connect(_callInvite, &OpenMeeting::CallInviteController::countdownTick, this, [this](int remaining) {
		if (_incomingCallWindow && _incomingCallWindow->isVisible()) {
			_incomingCallWindow->updateCountdown(remaining);
		}
		if (_outgoingCallOverlay && _outgoingCallOverlay->isVisible()) {
			_outgoingCallOverlay->updateCountdown(remaining);
		}
		if (_incomingCallBanner && !_incomingCallBanner->isHidden() && _incomingCallCountdownLabel) {
			_incomingCallCountdownLabel->setText(
				QCoreApplication::translate("MeetingUI", "Ringing... %1s")
					.arg(std::max(0, remaining)));
		}
	});

	connect(_callInvite, &OpenMeeting::CallInviteController::stateChanged,
		this, [this](OpenMeeting::CallControllerState state, const std::optional<OpenMeeting::CallSession> &) {
			if (state != OpenMeeting::CallControllerState::IncomingRinging) {
				dismissIncomingCallUi();
			}
			if (state == OpenMeeting::CallControllerState::Idle ||
				state == OpenMeeting::CallControllerState::HandingOffToMeeting) {
				if (_outgoingCallOverlay) _outgoingCallOverlay->dismiss();
			}
		});

	connect(_callInvite, &OpenMeeting::CallInviteController::callEnded,
		this, [this](const QString &, OpenMeeting::CallEndReason reason) {
			dismissIncomingCallUi();
			if (_outgoingCallOverlay) _outgoingCallOverlay->dismiss();
			if (reason == OpenMeeting::CallEndReason::Busy) {
				QMessageBox::information(this, QCoreApplication::translate("MeetingUI", "Call Busy"),
					QCoreApplication::translate("MeetingUI", "The callee is currently in another meeting or call."));
			} else if (reason == OpenMeeting::CallEndReason::Rejected) {
				QMessageBox::information(this, QCoreApplication::translate("MeetingUI", "Call Declined"),
					QCoreApplication::translate("MeetingUI", "The call was declined."));
			} else if (reason == OpenMeeting::CallEndReason::Timeout) {
				QMessageBox::information(this, QCoreApplication::translate("MeetingUI", "No Answer"),
					QCoreApplication::translate("MeetingUI", "The call was not answered in time."));
			}
		});

	connect(_callInvite, &OpenMeeting::CallInviteController::errorMessage,
		this, [this](const QString &msg) {
			if (!msg.isEmpty()) {
				QMessageBox::information(this, QCoreApplication::translate("MeetingUI", "Call"), msg);
			}
		});
}

void MeetingMainWindow::startEventStreamForSession() {
	auto &session = OpenMeeting::SessionManager::instance();
	if (!_eventStream || !session.isLoggedIn() || session.isGuestSession()) return;
	if (_contactCatalog) {
		_eventStream->setInitialSinceSeq(_contactCatalog->syncSeq());
	}
	_eventStream->start();
}

void MeetingMainWindow::switchMainTab(bool showContacts) {
	if (showContacts && OpenMeeting::SessionManager::instance().isLoggedIn() &&
		OpenMeeting::SessionManager::instance().isGuestSession()) {
		if (_navMeetingsButton) _navMeetingsButton->setChecked(true);
		if (_navContactsButton) _navContactsButton->setChecked(false);
		return;
	}
	if (_showingContactsTab == showContacts) return;
	_showingContactsTab = showContacts;
	if (showContacts) {
		ensureContactsPage();
	}
	if (_navMeetingsButton) _navMeetingsButton->setChecked(!showContacts);
	if (_navContactsButton) _navContactsButton->setChecked(showContacts);
	if (_centerColumn) _centerColumn->setVisible(!showContacts);
	if (_contactsPage) _contactsPage->setVisible(showContacts);
	if (showContacts && _contactCatalog && OpenMeeting::SessionManager::instance().isLoggedIn()) {
		if (_contactCatalog->contacts().empty() && _contactCatalog->departments().empty()) {
			_contactCatalog->refreshAll();
		}
	}
	layoutMainWorkspace();
	update();
}

void MeetingMainWindow::updateContactsNavBadge() {
	if (!_navContactsButton) return;
	const qint64 count = _contactCatalog ? _contactCatalog->pendingRequestCount() : 0;
	if (count > 0) {
		_navContactsButton->setText(QCoreApplication::translate("MeetingUI", "Contacts (%1)").arg(count));
	} else {
		_navContactsButton->setText(QCoreApplication::translate("MeetingUI", "Contacts"));
	}
}

void MeetingMainWindow::joinCallMeeting(OpenMeeting::CallJoinHandoff &&handoff) {
	auto &session = OpenMeeting::SessionManager::instance();
	const auto expectedAuthGen = session.authGeneration();
	if (!session.isLoggedIn() || handoff.liveKit.url.isEmpty() || handoff.liveKit.token.isEmpty()) {
		handoff.entryReservation.reset();
		return;
	}
	if (!handoff.entryReservation) {
		handoff.entryReservation = _meetingEntryGuard.tryAcquire();
		if (!handoff.entryReservation) {
			QMessageBox::information(this, QCoreApplication::translate("MeetingUI", "Meeting Busy"),
				QCoreApplication::translate("MeetingUI", "A meeting is already open or a request is in progress."));
			return;
		}
	}

	livekit::MeetingEncryptionRequest encryption;
	try {
		if (handoff.confirmedKey) {
			encryption.mode = livekit::MeetingEncryptionMode::Required;
			encryption.secret = std::move(handoff.confirmedKey);
			encryption.Validate();
		} else {
			encryption = session.meetingEncryptionRequest(OpenMeeting::MeetingEncryptionEntry::JoinMeeting);
		}
	} catch (const livekit::EncryptionRequestException &) {
		handoff.entryReservation.reset();
		QMessageBox::warning(this, QCoreApplication::translate("MeetingUI", "Meeting Encryption"),
			QCoreApplication::translate("MeetingUI", "Set an encryption key in Settings > Security before joining."));
		return;
	}

    if (!handoff.session.encryptionPolicyKnown && !handoff.session.e2eeRequired &&
        encryption.mode != livekit::MeetingEncryptionMode::Required) {
        handoff.entryReservation.reset();
        QMessageBox::warning(
            this,
            QCoreApplication::translate("MeetingUI", "Meeting Encryption"),
            QCoreApplication::translate("MeetingUI", "Unable to confirm the meeting encryption policy."));
        return;
    }
    if (handoff.session.e2eeRequired && session.hasMeetingEncryptionKey() &&
        encryption.mode != livekit::MeetingEncryptionMode::Required)
        session.applyRoomEncryptionPolicy(true, encryption);

	if (handoff.session.e2eeRequired && encryption.mode != livekit::MeetingEncryptionMode::Required) {
		QInputDialog keyDialog(this);
		keyDialog.setObjectName(QStringLiteral("callJoinE2eeKeyDialog"));
		keyDialog.setWindowTitle(QCoreApplication::translate("MeetingUI", "End-to-End Encryption Key"));
		keyDialog.setLabelText(QCoreApplication::translate(
			"MeetingUI",
			"This meeting requires end-to-end encryption. Enter the shared ASCII encryption key:"));
		keyDialog.setInputMode(QInputDialog::TextInput);
		keyDialog.setTextEchoMode(QLineEdit::Password);
		Theme::setTone(keyDialog, Theme::effectiveTheme() == Theme::Theme::Dark ? Theme::Tone::Dark : Theme::Tone::Light);
		const auto resetConn = connect(&session, &OpenMeeting::SessionManager::authenticationReset,
			&keyDialog, &QDialog::reject);
		const int dlgRes = keyDialog.exec();
		disconnect(resetConn);
		QString key = keyDialog.textValue();
		keyDialog.setTextValue(QString());
		auto bytes = key.toUtf8();
		key.fill(QChar(0));
		const auto cleanse = qScopeGuard([&] {
			if (!bytes.isEmpty()) OPENSSL_cleanse(bytes.data(), static_cast<size_t>(bytes.size()));
		});
		if (!session.isLoggedIn() || session.authGeneration() != expectedAuthGen) {
			handoff.entryReservation.reset();
			return;
		}
		if (dlgRes != QDialog::Accepted || bytes.isEmpty()) {
			handoff.entryReservation.reset();
			return;
		}
		try {
			encryption.mode = livekit::MeetingEncryptionMode::Required;
			encryption.secret = livekit::MeetingSecretHandle::Create(
				std::vector<uint8_t>(bytes.begin(), bytes.end()));
			encryption.Validate();
		} catch (const livekit::EncryptionRequestException &) {
			handoff.entryReservation.reset();
			QMessageBox::warning(this, QCoreApplication::translate("MeetingUI", "Invalid Encryption Key"),
				QCoreApplication::translate("MeetingUI", "Enter 1 to 4096 printable ASCII characters."));
			return;
		}
	}

	if (!session.isLoggedIn() || session.authGeneration() != expectedAuthGen) {
		encryption.Revoke();
		handoff.entryReservation.reset();
		return;
	}

	const auto preferences = OpenMeeting::resolveCallJoinMediaPreferences(
		session.mediaPreferences(), handoff);

	MeetingRoomWindow::Config config;
	config.serverUrl = handoff.liveKit.url;
	config.token = handoff.liveKit.token;
	config.meetingId = handoff.session.meetingId;
	config.displayName = session.nickname();
	config.audioMuted = !preferences.enableMicrophone;
	config.videoEnabled = preferences.enableVideo;
	config.invitationMode = (handoff.session.mode == OpenMeeting::CallMode::Direct)
		? InvitationMode::Disabled
		: InvitationMode::BusinessMeetingId;
	populateCopilotConfig(config, this, _agentCoordinator, _contactCatalog, _presenceWatch, _callInvite);

	auto coordinator = OpenMeeting::MeetingCoordinator::create();
	bindMeetingCatalog(coordinator.get());
	if (!coordinator->pageTiming()) {
		coordinator->observePageTiming(std::make_shared<livekit::diagnostic::UiTimingMeasurement>(
			livekit::diagnostic::TimingMetric::UiFirstPaint, livekit::diagnostic::TimingScene::Meeting));
	}
	auto *roomWindow = new MeetingRoomWindow(config, coordinator);
	handoff.entryReservation->setParent(roomWindow);
	handoff.entryReservation.release();
	roomWindow->setAttribute(Qt::WA_DeleteOnClose);
	prepareSettingsForMeetingRoom(roomWindow);
	roomWindow->show();

	roomWindow->prepareMediaAndJoin([coordinator, config, preferences, expectedAuthGen,
		sessionManager = &session, window = QPointer<MeetingRoomWindow>(roomWindow),
		encryption = std::move(encryption)]() mutable {
		if (!sessionManager->isLoggedIn() || sessionManager->authGeneration() != expectedAuthGen) {
			encryption.Revoke();
			if (window) window->close();
			return;
		}
		coordinator->connectDirectlyAsync(
			config.serverUrl, config.token, config.meetingId, config.displayName, preferences, std::move(encryption));
	});
}

int MeetingMainWindow::copilotDrawerWidth(int totalWidth) const {
	const int maxAllowed = std::max(280, totalWidth - 480);
	if (_copilotExpanded) {
		return std::min(maxAllowed, std::min(560, std::max(380, totalWidth / 2)));
	}
	return std::min(maxAllowed, std::min(360, std::max(300, totalWidth / 3)));
}

bool MeetingMainWindow::shouldUseCopilotOverlay(int totalWidth, int drawerWidth) const {
	return (totalWidth - drawerWidth) < kMinDockedMainWidth;
}

void MeetingMainWindow::animateCopilotWidthTo(int targetWidth) {
	const int clampedTarget = std::max(0, targetWidth);
	if (!isVisible() || !_copilotSidebar) {
		if (_copilotWidthAnim) {
			_copilotWidthAnim->stop();
		}
		_animatedCopilotWidth = clampedTarget;
		_copilotAnimSurfaceWidth = clampedTarget;
		layoutMainWorkspace();
		update();
		return;
	}

	if (!_copilotWidthAnim) {
		_copilotWidthAnim = new QVariantAnimation(this);
		_copilotWidthAnim->setDuration(140);
		_copilotWidthAnim->setEasingCurve(QEasingCurve::OutCubic);
		connect(_copilotWidthAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
			_animatedCopilotWidth = value.toInt();
			layoutMainWorkspace();
			update();
		});
		connect(_copilotWidthAnim, &QVariantAnimation::finished, this, [this] {
			_animatedCopilotWidth = _copilotVisible ? copilotDrawerWidth(contentsRect().width()) : 0;
			_copilotAnimSurfaceWidth = _animatedCopilotWidth;
			layoutMainWorkspace();
			update();
		});
	}

	const int startWidth = (_copilotWidthAnim->state() == QAbstractAnimation::Running)
		? _animatedCopilotWidth
		: (_copilotSidebar->isHidden() ? 0 : _animatedCopilotWidth);
	if (startWidth == clampedTarget) {
		_copilotWidthAnim->stop();
		_animatedCopilotWidth = clampedTarget;
		_copilotAnimSurfaceWidth = clampedTarget;
		layoutMainWorkspace();
		update();
		return;
	}

	_copilotWidthAnim->stop();
	_copilotAnimSurfaceWidth = std::max(startWidth, clampedTarget);
	_animatedCopilotWidth = startWidth;
	if (clampedTarget > 0) {
		const int bodyTop = contentsRect().top() + kHeaderHeight
			+ ((_incomingCallBanner && !_incomingCallBanner->isHidden()) ? kIncomingCallBannerHeight : 0)
			+ ((_activeMeetingBanner && !_activeMeetingBanner->isHidden()) ? kActiveMeetingBannerHeight : 0)
			+ ((_multiDeviceBanner && !_multiDeviceBanner->isHidden()) ? kMultiDeviceBannerHeight : 0);
		_copilotSidebar->setGeometry(
			contentsRect().right() + 1 - startWidth,
			bodyTop,
			_copilotAnimSurfaceWidth,
			std::max(0, contentsRect().bottom() + 1 - bodyTop));
		if (_copilotSidebar->isHidden()) {
			_copilotSidebar->show();
		}
		_copilotSidebar->raise();
	}
	_copilotWidthAnim->setStartValue(startWidth);
	_copilotWidthAnim->setEndValue(clampedTarget);
	_copilotWidthAnim->start();
	layoutMainWorkspace();
	update();
}

void MeetingMainWindow::toggleCopilotDrawer(std::optional<bool> visible) {
	const bool nextVisible = visible.value_or(!_copilotVisible);
	if (_copilotVisible == nextVisible) {
		return;
	}
	if (nextVisible) {
		ensureCopilotSidebar();
	}
	_copilotVisible = nextVisible;
	if (_copilotButton) {
		_copilotButton->setChecked(_copilotVisible);
		Style::setControlRole(*_copilotButton,
			_copilotVisible ? Style::ControlRole::Primary : Style::ControlRole::Secondary);
		Style::setSemanticState(*_copilotButton,
			_copilotVisible ? Style::SemanticState::Normal : Style::SemanticState::Accent);
		_copilotButton->setIcon(Theme::icon(
			Theme::Icon::Sparkle,
			_copilotVisible ? Theme::ColorRole::OnAccent : Theme::ColorRole::Accent));
	}
	animateCopilotWidthTo(_copilotVisible ? copilotDrawerWidth(contentsRect().width()) : 0);
	if (_copilotVisible && _meetingCatalog &&
		OpenMeeting::SessionManager::instance().isLoggedIn() &&
		!OpenMeeting::SessionManager::instance().isGuestSession() &&
		!_meetingCatalog->upcomingState().hasSnapshot && !_meetingCatalog->upcomingState().refreshing) {
		_meetingCatalog->refreshUpcoming();
	}
	if (_copilotVisible && _copilotSidebar) {
		_copilotSidebar->focusInput();
	}
}

void MeetingMainWindow::closeSettingsDialog() {
	_settingsBoundRoom = nullptr;
	if (!_settingsDialog) {
		return;
	}
	QPointer<SettingsDialog> dlg = _settingsDialog;
	_settingsDialog = nullptr;
	disconnect(dlg, nullptr, this, nullptr);
	dlg->dismissOwnedPopupsAndModals();
	dlg->reject();
	if (dlg) {
		dlg->deleteLater();
	}
}

void MeetingMainWindow::bindSettingsDialogToRoom(SettingsDialog *dialog, MeetingRoomWindow *room) {
	if (!dialog || !room) {
		return;
	}
	if (_settingsBoundRoom == room) {
		dialog->setMeetingCameraSource(room->meetingCameraPreviewSource());
		return;
	}
	if (_settingsBoundRoom) {
		disconnect(dialog, &SettingsDialog::cameraSelectionChanged,
			_settingsBoundRoom.data(), &MeetingRoomWindow::applyMeetingCameraSettings);
		disconnect(_settingsBoundRoom.data(), &MeetingRoomWindow::meetingCameraPreviewSourceChanged,
			dialog, nullptr);
		disconnect(_settingsBoundRoom.data(), &QObject::destroyed, dialog, nullptr);
	}
	_settingsBoundRoom = room;
	dialog->setMeetingCameraSource(room->meetingCameraPreviewSource());
	connect(dialog, &SettingsDialog::cameraSelectionChanged,
		room, &MeetingRoomWindow::applyMeetingCameraSettings, Qt::UniqueConnection);
	QPointer<SettingsDialog> dlgGuard(dialog);
	QPointer<MeetingRoomWindow> roomGuard(room);
	connect(room, &MeetingRoomWindow::meetingCameraPreviewSourceChanged, dialog, [dlgGuard, roomGuard] {
		if (!dlgGuard || !roomGuard) {
			return;
		}
		dlgGuard->setMeetingCameraSource(roomGuard->meetingCameraPreviewSource());
	});
	QPointer<MeetingMainWindow> self(this);
	connect(room, &QObject::destroyed, dialog, [self, dlgGuard, roomGuard] {
		if (self && self->_settingsBoundRoom == roomGuard) {
			self->_settingsBoundRoom = nullptr;
		}
		if (!dlgGuard) return;
		dlgGuard->setMeetingCameraSource({});
	});
}

void MeetingMainWindow::prepareSettingsForMeetingRoom(MeetingRoomWindow *room) {
	if (!_settingsDialog || !room) {
		return;
	}
	_settingsDialog->setMeetingCameraSource({});
	bindSettingsDialogToRoom(_settingsDialog.data(), room);
}

void MeetingMainWindow::openSettingsAtPage(int pageIndex, QWidget *dialogParent, int copilotSubTab) {
	const auto targetPage = static_cast<SettingsDialog::Page>(pageIndex);
	auto *room = qobject_cast<MeetingRoomWindow *>(dialogParent);
	if (!room) room = findActiveMeetingRoomWindow();
	if (_settingsDialog) {
		if (room) {
			bindSettingsDialogToRoom(_settingsDialog.data(), room);
		}
		_settingsDialog->showPage(targetPage);
		if (targetPage == SettingsDialog::Page::Copilot && copilotSubTab >= 0) {
			_settingsDialog->setCopilotSubTab(copilotSubTab);
		}
		if (_settingsDialog->isMinimized()) {
			_settingsDialog->showNormal();
		}
		_settingsDialog->show();
		_settingsDialog->raise();
		_settingsDialog->activateWindow();
		return;
	}
	const auto clickedAt = CameraDeviceDiscovery::Clock::now();
	// Top-level modeless SettingsDialog (parent = nullptr, objectName = "settingsDialog")
	// so users can keep interacting with the main window and active meeting window.
	auto *dialog = new SettingsDialog(OpenMeeting::SessionManager::instance(), nullptr, clickedAt);
	dialog->setAttribute(Qt::WA_DeleteOnClose, true);
	dialog->setAttribute(Qt::WA_QuitOnClose, false);
	dialog->setModal(false);
	dialog->setWindowModality(Qt::NonModal);
	dialog->setAgentCoordinator(_agentCoordinator.get());
	_settingsDialog = dialog;
	if (room) {
		bindSettingsDialogToRoom(dialog, room);
	}
	dialog->showPage(targetPage);
	if (targetPage == SettingsDialog::Page::Copilot && copilotSubTab >= 0) {
		dialog->setCopilotSubTab(copilotSubTab);
	}
	connect(dialog, &SettingsDialog::diagnosticConsoleRequested, this, [] {
		MeetingLogConsoleWindow::Instance().show();
		MeetingLogConsoleWindow::Instance().raise();
		MeetingLogConsoleWindow::Instance().activateWindow();
	});
	connect(dialog, &SettingsDialog::installerStarted, this, [this] {
		// Installer is running: never block user/installer-triggered close with
		// close confirmation or minimize-to-tray, while keeping SettingsDialog
		// readable until Cohavora closes.
		enableInstallerQuitBypass();
	});
	connect(dialog, &SettingsDialog::restartApplicationRequested, this, [this] {
		requestWorkspaceModeRestart();
	});
	connect(dialog, &QDialog::finished, this, [this](int) {
		_settingsBoundRoom = nullptr;
		syncJoinPresets();
		syncAccountBadge();
	});
	QWidget *anchor = (dialogParent && dialogParent->isVisible())
		? dialogParent->window()
		: (isVisible() ? this : nullptr);
	if (anchor) {
		const QRect anchorGeo = anchor->frameGeometry();
		QPoint targetPos = anchorGeo.center() - QPoint(dialog->width() / 2, dialog->height() / 2);
		QScreen *scr = anchor->screen() ? anchor->screen() : QGuiApplication::primaryScreen();
		if (scr) {
			const QRect avail = scr->availableGeometry();
			const int maxX = std::max(avail.left(), avail.right() - dialog->width() + 1);
			const int maxY = std::max(avail.top(), avail.bottom() - dialog->height() + 1);
			targetPos.setX(std::clamp(targetPos.x(), avail.left(), maxX));
			targetPos.setY(std::clamp(targetPos.y(), avail.top(), maxY));
		}
		dialog->move(targetPos);
	}
	dialog->show();
	dialog->raise();
	dialog->activateWindow();
}

void MeetingMainWindow::openCopilotSettings(QWidget *dialogParent) {
	openSettingsAtPage(static_cast<int>(SettingsDialog::Page::Copilot), dialogParent);
}

void MeetingMainWindow::retranslateUi() {
	if (_copilotButton) {
		_copilotButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "AI Copilot"));
		_copilotButton->setToolTip(QCoreApplication::translate("MeetingUI", "AI Copilot"));
	}
	if (_settingsButton) {
		syncSettingsRestartIndicator();
	}
	if (_accountButton) {
		_accountButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "Account menu"));
	}
	if (_quickMeetingButton) {
		_quickMeetingButton->setText(QCoreApplication::translate("MeetingUI", "Start Instant Meeting"));
		_quickMeetingButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "Start Meeting"));
	}
	if (_meetingIdInput) {
		_meetingIdInput->setPlaceholderText(
			QCoreApplication::translate("MeetingUI", "Enter 9-digit meeting ID to join, or click Join..."));
	}
	if (_joinMeetingButton) {
		_joinMeetingButton->setText(QCoreApplication::translate("MeetingUI", "Join"));
		_joinMeetingButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "Join Meeting"));
	}
	if (_scheduleMeetingButton) {
		_scheduleMeetingButton->setText(QCoreApplication::translate("MeetingUI", "Schedule Meeting"));
		_scheduleMeetingButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "Schedule Meeting"));
	}
	if (_shareScreenButton) {
		_shareScreenButton->setText(QCoreApplication::translate("MeetingUI", "Share Screen"));
		_shareScreenButton->setAccessibleName(QCoreApplication::translate("MeetingUI", "Share Screen"));
	}
	if (_allMeetingsButton) {
		_allMeetingsButton->setText(QCoreApplication::translate("MeetingUI", "All Meetings"));
	}
	if (_presetLabel) {
		_presetLabel->setText(QCoreApplication::translate("MeetingUI", "Join Presets"));
	}
	if (_moreSettingsButton) {
		_moreSettingsButton->setText(QCoreApplication::translate("MeetingUI", "More Settings"));
	}
	if (_navMeetingsButton) {
		_navMeetingsButton->setText(QCoreApplication::translate("MeetingUI", "Meetings"));
	}
	updateContactsNavBadge();
	if (_contactsPage) {
		_contactsPage->retranslateUi();
	}
	if (_activeMeetingBanner && !_activeMeetingBanner->isHidden()) {
		syncActiveMeetingBanner();
	}
	if (_multiDeviceBanner && !_multiDeviceBanner->isHidden()) {
		syncMultiDeviceBanner();
	}
	if (_incomingCallBanner && !_incomingCallBanner->isHidden()) {
		syncIncomingCallBanner();
	}
	syncHeaderDate();
	syncAccountBadge();
	syncJoinPresets();
	syncSchedule();
	update();
}

void MeetingMainWindow::changeEvent(QEvent *e) {
	Ui::RpWidget::changeEvent(e);
	if (e->type() == QEvent::WindowStateChange) {
		if (_windowControls) {
			_windowControls->setMaximized(isMaximized() || isFullScreen());
		}
		update();
	} else if (e->type() == QEvent::LanguageChange) {
		retranslateUi();
	}
}

void MeetingMainWindow::resizeEvent(QResizeEvent *e) {
	Q_UNUSED(e);
	layoutMainWorkspace();
}

void MeetingMainWindow::keyPressEvent(QKeyEvent *e) {
	if (e && e->key() == Qt::Key_Escape && _copilotVisible && _copilotOverlayActive) {
		toggleCopilotDrawer(false);
		e->accept();
		return;
	}
	Ui::RpWidget::keyPressEvent(e);
}

void MeetingMainWindow::layoutMainWorkspace() {
	const auto body = contentsRect();
	const int w = body.width();
	const int h = body.height();
	const int borderInset = (isMaximized() || isFullScreen()) ? 0 : 1;
	const bool squareBorder = property("framelessSquareBorder").toBool();
	const int headerInset = (squareBorder ? borderInset : 0);

	// Integrated top title bar
	if (_headerBar) {
		_headerBar->setGeometry(
			body.x() + headerInset,
			body.y() + headerInset,
			std::max(0, w - headerInset * 2),
			std::max(0, kHeaderHeight - headerInset));
	}

	int bodyTop = body.y() + kHeaderHeight;
	if (_incomingCallBanner && !_incomingCallBanner->isHidden()) {
		_incomingCallBanner->setGeometry(
			body.x() + borderInset,
			bodyTop,
			std::max(0, w - borderInset * 2),
			kIncomingCallBannerHeight);
		bodyTop += kIncomingCallBannerHeight;
	}
	if (_activeMeetingBanner && !_activeMeetingBanner->isHidden()) {
		_activeMeetingBanner->setGeometry(
			body.x() + borderInset,
			bodyTop,
			std::max(0, w - borderInset * 2),
			kActiveMeetingBannerHeight);
		bodyTop += kActiveMeetingBannerHeight;
	}
	if (_multiDeviceBanner && !_multiDeviceBanner->isHidden()) {
		_multiDeviceBanner->setGeometry(
			body.x() + borderInset,
			bodyTop,
			std::max(0, w - borderInset * 2),
			kMultiDeviceBannerHeight);
		bodyTop += kMultiDeviceBannerHeight;
	}

	// Optional right-hand Copilot drawer + left-side centered main workspace
	const int bodyH = std::max(0, body.y() + h - bodyTop);
	const bool animRunning = _copilotWidthAnim &&
		_copilotWidthAnim->state() == QAbstractAnimation::Running;
	const int targetDrawerW = copilotDrawerWidth(w);
	int copilotW = 0;
	if (animRunning) {
		copilotW = std::clamp(_animatedCopilotWidth, 0, w);
	} else if (_copilotVisible && _copilotSidebar) {
		copilotW = targetDrawerW;
		_animatedCopilotWidth = targetDrawerW;
	} else {
		_animatedCopilotWidth = 0;
	}
	const bool wantOverlay = shouldUseCopilotOverlay(w, targetDrawerW);
	const bool drawerShowing = _copilotVisible || (animRunning && copilotW > 0);
	_copilotOverlayActive = wantOverlay && drawerShowing;
	const int mainAreaW = _copilotOverlayActive ? w : std::max(0, w - copilotW);

	if (_homeBackdrop) {
		const bool busy = animRunning || (_activeMeetingBanner && !_activeMeetingBanner->isHidden());
		_homeBackdrop->setEffectState(busy
			? Cohavora::Effects::State::Suspended
			: Cohavora::Effects::State::Idle);
		_homeBackdrop->syncLayout();
	}

	if (_centerColumn) {
		_centerColumn->setVisible(!_showingContactsTab);
		if (!_showingContactsTab) {
			const int sidePad = mainAreaW >= 620 ? 32 : 16;
			const int topPad = 24;
			const int bottomPad = 24;
			const int colW = std::min(kMaxColumnWidth, std::max(0, mainAreaW - sidePad * 2));
			const int colX = (mainAreaW - colW) / 2;
			const int colH = std::max(0, bodyH - topPad - bottomPad);
			_centerColumn->setGeometry(body.x() + colX, bodyTop + topPad, colW, colH);
			updatePresetStripLayout(colW);
		}
	}

	if (_contactsPage) {
		_contactsPage->setVisible(_showingContactsTab);
		if (_showingContactsTab) {
			_contactsPage->setGeometry(body.x() + borderInset, bodyTop, std::max(0, mainAreaW - borderInset), bodyH);
		}
	}

	if (_copilotOverlayActive && copilotW > 0) {
		if (!_copilotOverlayScrim) {
			_copilotOverlayScrim = new CopilotOverlayScrim(
				this,
				[this] { toggleCopilotDrawer(false); });
		}
		const qreal progress = targetDrawerW > 0
			? std::clamp(static_cast<qreal>(copilotW) / targetDrawerW, 0.0, 1.0)
			: 1.0;
		const bool nativeOpaque = property("nativeOpaqueFrameless").toBool() ||
			!testAttribute(Qt::WA_TranslucentBackground);
		const int bottomLeftRadius = (isMaximized() || isFullScreen() || nativeOpaque)
			? 0
			: kWindowCornerRadius;
		auto *scrim = static_cast<CopilotOverlayScrim *>(_copilotOverlayScrim);
		scrim->setAppearance(progress, bottomLeftRadius);
		scrim->setGeometry(
			body.x() + borderInset,
			bodyTop,
			std::max(0, w - copilotW - borderInset),
			std::max(0, bodyH - borderInset));
		if (scrim->isHidden()) {
			scrim->show();
		}
		scrim->raise();
	} else if (_copilotOverlayScrim && !_copilotOverlayScrim->isHidden()) {
		_copilotOverlayScrim->hide();
	}

	if (_copilotSidebar) {
		if (drawerShowing) {
			const int surfaceW = animRunning
				? std::max(targetDrawerW, _copilotAnimSurfaceWidth)
				: targetDrawerW;
			_copilotSidebar->setGeometry(body.x() + w - copilotW, bodyTop, surfaceW, bodyH);
			if (_copilotSidebar->isHidden()) {
				_copilotSidebar->show();
			}
			if (auto *leftShadow = findChild<QWidget *>(
					QStringLiteral("CopilotLeftEdgeShadow"),
					Qt::FindDirectChildrenOnly)) {
				if (!leftShadow->isHidden()) {
					leftShadow->raise();
				}
			}
			_copilotSidebar->raise();
		} else if (!_copilotSidebar->isHidden()) {
			_copilotSidebar->hide();
		}
	}

	if (_themeToastLabel && !_themeToastLabel->isHidden()) {
		const QSize toastSize = _themeToastLabel->sizeHint().boundedTo(QSize(std::max(160, w - 48), 64));
		_themeToastLabel->setGeometry(
			body.x() + std::max(16, (w - toastSize.width()) / 2),
			bodyTop + 12,
			toastSize.width(),
			toastSize.height());
		_themeToastLabel->raise();
	}
}

void MeetingMainWindow::paintEvent(QPaintEvent *e) {
	Q_UNUSED(e);
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);

	const auto body = contentsRect();
	const int w = body.width();
	const int h = body.height();
	const bool squareFallback = property("framelessSquareBorder").toBool();
	const bool nativeOpaque = property("nativeOpaqueFrameless").toBool() ||
		!testAttribute(Qt::WA_TranslucentBackground);
	const int radius = (isMaximized() || isFullScreen() || squareFallback || nativeOpaque)
		? 0
		: kWindowCornerRadius;
	const auto gp = Style::resolveGlassPalette();

	p.translate(body.topLeft());
	// 1. Main rounded window background
	QPainterPath windowPath;
	if (radius > 0) {
		windowPath.addRoundedRect(QRectF(0, 0, w, h), radius, radius);
		p.fillPath(windowPath, gp.windowRoot);
	} else {
		p.fillRect(QRect(0, 0, w, h), gp.windowRoot);
	}

	// 2. Integrated top title bar Glass cap and thin bottom divider
	p.save();
	if (radius > 0) {
		p.setClipPath(windowPath);
	}
	p.fillRect(QRect(0, 0, w, kHeaderHeight), gp.headerBar);
	p.setPen(gp.borderSubtle);
	p.drawLine(0, kHeaderHeight - 1, w, kHeaderHeight - 1);
	p.restore();

	// 3. Subtle 1px window outline stroke when not maximized
	if (radius > 0) {
		p.setPen(QPen(gp.border, 1.0));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(QRectF(0.5, 0.5, w - 1.0, h - 1.0), radius, radius);
	} else if (squareFallback && !isMaximized() && !isFullScreen()) {
		p.setPen(QPen(gp.border, 1.0));
		p.setBrush(Qt::NoBrush);
		p.drawRect(QRectF(0.5, 0.5, w - 1.0, h - 1.0));
	}
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
bool MeetingMainWindow::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
#else
bool MeetingMainWindow::nativeEvent(const QByteArray &eventType, void *message, long *result)
#endif
{
#if defined(Q_OS_WIN)
	auto msg = reinterpret_cast<MSG*>(message);
	if (!msg) {
		return Ui::RpWidget::nativeEvent(eventType, message, result);
	}
	HWND handle = msg->hwnd ? msg->hwnd : _handle;

	switch (msg->message) {
	case WM_QUERYENDSESSION: {
		setSessionEndPending(true);
	} break;

	case WM_ENDSESSION: {
		if (msg->wParam != FALSE) {
			prepareForQuit();
		} else {
			setSessionEndPending(false);
		}
	} break;

	case WM_NCCALCSIZE: {
		if (msg->wParam == TRUE) {
			// Remove default Windows system frame so the client area fills the entire window
			*result = 0;
			return true;
		}
	} break;

	case WM_NCHITTEST: {
		if (!handle) {
			break;
		}
		POINT p{ GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam) };
		ScreenToClient(handle, &p);

		const qreal ratio = devicePixelRatioF();
		const int x = static_cast<int>(p.x / ratio);
		const int y = static_cast<int>(p.y / ratio);

		const int w = width();
		const int h = height();
		const int border = 8; // 8px edge border hit zone for system resize

		if (!isMaximized() && !isFullScreen()) {
			const bool left = (x < border);
			const bool right = (x >= w - border);
			const bool top = (y < border);
			const bool bottom = (y >= h - border);

			if (top && left) { *result = HTTOPLEFT; return true; }
			if (top && right) { *result = HTTOPRIGHT; return true; }
			if (bottom && left) { *result = HTBOTTOMLEFT; return true; }
			if (bottom && right) { *result = HTBOTTOMRIGHT; return true; }
			if (left) { *result = HTLEFT; return true; }
			if (right) { *result = HTRIGHT; return true; }
			if (top) { *result = HTTOP; return true; }
			if (bottom) { *result = HTBOTTOM; return true; }
		}

		if (isTitleBarDragPosition(QPoint(x, y))) {
			*result = HTCAPTION;
			return true;
		}

		*result = HTCLIENT;
		return true;
	} break;
	}
#endif
	return Ui::RpWidget::nativeEvent(eventType, message, result);
}

} // namespace MeetingUI
