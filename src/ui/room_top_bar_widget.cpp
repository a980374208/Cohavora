// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/room_top_bar_widget.h"
#include "src/ui/detail/meeting_room_helpers.h"
#include "src/ui/meeting_layout_controls.h"
#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"
#include "src/ui/visual_mode.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"
#include "src/ui/telemetry_dialogs.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QClipboard>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QShowEvent>
#include <QtWidgets/QAccessibleWidget>
#include <QtWidgets/QApplication>
#include <QtWidgets/QMenu>
#include <QtWidgets/QToolTip>

#include <algorithm>
#include <cmath>

namespace MeetingUI {
using ColorRole = AppTheme::ColorRole;
using detail::themeColor;

class TopBarChromeCanvas final : public QWidget {
public:
	explicit TopBarChromeCanvas(RoomTopBarWidget *owner)
		: QWidget(owner), owner_(owner) {
		setObjectName(QStringLiteral("RoomTopBarChromeCanvas"));
		setAttribute(Qt::WA_TransparentForMouseEvents, true);
		setAttribute(Qt::WA_NoSystemBackground, true);
		setFocusPolicy(Qt::NoFocus);
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		Q_UNUSED(e);
		if (!owner_) return;
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setRenderHint(QPainter::TextAntialiasing);
		owner_->paintChrome(p);
	}

private:
	RoomTopBarWidget *owner_ = nullptr;
};

namespace {

class TopBarUiaProxyButton final : public QPushButton {
public:
	explicit TopBarUiaProxyButton(QWidget *parent)
		: QPushButton(parent) {
		setFlat(true);
		setAutoDefault(false);
		setFocusPolicy(Qt::TabFocus);
		setAttribute(Qt::WA_TransparentForMouseEvents, true);
		setAttribute(Qt::WA_NoSystemBackground, true);
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		Q_UNUSED(e);
		// The interactive Agent pill already has its own focus decoration.
		if (!hasFocus() || !testAttribute(Qt::WA_TransparentForMouseEvents)) return;
		QPainter painter(this);
		Style::Primitives::drawFocusRing(painter, QRectF(rect()).adjusted(1, 1, -1, -1),
			8.0, themeColor(ColorRole::Accent));
	}
};

class TopBarAccessibleDecoration final : public QAccessibleWidget {
public:
	explicit TopBarAccessibleDecoration(QWidget *widget)
		: QAccessibleWidget(widget, QAccessible::NoRole) {}
	int childCount() const override { return 0; }
	QAccessibleInterface *child(int) const override { return nullptr; }
	int indexOfChild(const QAccessibleInterface *) const override { return -1; }
	QAccessibleInterface *childAt(int, int) const override { return nullptr; }
	QRect rect() const override { return {}; }
	QAccessible::State state() const override {
		QAccessible::State s;
		s.invisible = true;
		return s;
	}
};

QAccessibleInterface *topBarDecorationFactory(const QString &, QObject *object) {
	if (auto *canvas = dynamic_cast<TopBarChromeCanvas *>(object)) {
		return new TopBarAccessibleDecoration(canvas);
	}
	return nullptr;
}

void ensureTopBarAccessibleFactory() {
	static const bool installed = [] {
		QAccessible::installFactory(topBarDecorationFactory);
		return true;
	}();
	Q_UNUSED(installed);
}

bool hasVisibleRoomEffect(const QWidget *widget) {
	if (!widget) return false;
	if (const auto *bg = widget->findChild<QWidget *>(
			QStringLiteral("cohavoraEffectBackground"), Qt::FindDirectChildrenOnly);
		bg && bg->isVisible()) {
		return true;
	}
	if (const auto *parent = widget->parentWidget()) {
		if (const auto *bg = parent->findChild<QWidget *>(
				QStringLiteral("cohavoraEffectBackground"), Qt::FindDirectChildrenOnly);
			bg && bg->isVisible()) {
			return true;
		}
	}
	return false;
}

} // namespace

RoomTopBarWidget::RoomTopBarWidget(QWidget *parent)
	: Ui::RpWidget(parent) {
	ensureTopBarAccessibleFactory();
	Style::setSurfaceRole(*this, Style::SurfaceRole::HeaderBar);
	AppTheme::observeChanges(*this, [this] { update(); });
	setMinimumHeight(44);
	setMouseTracking(true);
	setAttribute(Qt::WA_OpaquePaintEvent, false);
	_chromeCanvas = new TopBarChromeCanvas(this);
	const auto accessibleTool = [this](const char *id) {
		auto *button = new TopBarUiaProxyButton(this);
		button->setObjectName(QString::fromLatin1(id));
		button->installEventFilter(this);
		return button;
	};
	_uiaTelemetry = accessibleTool("meetingTelemetry");
	_uiaTelemetry->setAccessibleName(QCoreApplication::translate("MeetingUI", "Meeting telemetry"));
	connect(_uiaTelemetry, &QPushButton::clicked, this, &RoomTopBarWidget::telemetryDetailsRequested);
	_uiaMeetingId = accessibleTool("meetingCopyId");
	_uiaMeetingId->hide();
	connect(_uiaMeetingId, &QPushButton::clicked, this, &RoomTopBarWidget::copyMeetingId);
#if COHAVORA_SHOW_CONSOLE_BUTTON
	_uiaConsole = accessibleTool("meetingConsole");
	_uiaConsole->setAccessibleName(QCoreApplication::translate("MeetingUI", "Console"));
	connect(_uiaConsole, &QPushButton::clicked, this, [this] { _consoleStream.fire({}); });
	_uiaSimulate = accessibleTool("meetingSimulate");
	connect(_uiaSimulate, &QPushButton::clicked, this, [this] {
		showSimulateScenarioMenu(mapToGlobal(QPoint(_simulateRect.left(), _simulateRect.bottom() + 4)));
	});
#endif
	_agentButton = new TopBarUiaProxyButton(this);
	_agentButton->setAttribute(Qt::WA_TransparentForMouseEvents, false);
	_agentButton->setObjectName(QStringLiteral("meetingAgentMenuButton"));
	_agentButton->setAutoDefault(false);
	_agentButton->setFocusPolicy(Qt::StrongFocus);
	_agentButton->setCursor(Qt::PointingHandCursor);
	_agentButton->installEventFilter(this);
	connect(_agentButton, &QPushButton::clicked, this, [this] {
		_agentButton->setFocus(Qt::OtherFocusReason);
		emit agentMenuRequested(_agentButton->mapToGlobal(QPoint(0, _agentButton->height() + 3)));
	});
	_layoutButton = new MeetingLayoutButton(this);
	_layoutButton->installEventFilter(this);
	connect(_layoutButton, &QToolButton::clicked, this, &RoomTopBarWidget::layoutMenuRequested);
	_videoPageButton = new QToolButton(this);
	_videoPageButton->setObjectName(QStringLiteral("meetingVideoPageButton"));
	Style::setControlRole(*_videoPageButton, Style::ControlRole::Ghost);
	Style::setSizeVariant(*_videoPageButton, Style::SizeVariant::Compact);
	_videoPageButton->setFocusPolicy(Qt::StrongFocus);
	_videoPageButton->setCursor(Qt::PointingHandCursor);
	_videoPageButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
	_videoPageButton->installEventFilter(this);
	_videoPageButton->hide();
	connect(_videoPageButton, &QToolButton::clicked, this, [this] {
		emit videoPageJumpRequested(_videoPageButton);
	});
	_raisedHandsButton = new QPushButton(this);
	_raisedHandsButton->setObjectName(QStringLiteral("meetingRaisedHands"));
	_raisedHandsButton->installEventFilter(this);
	Style::setControlRole(*_raisedHandsButton, Style::ControlRole::Secondary);
	Style::setSizeVariant(*_raisedHandsButton, Style::SizeVariant::Compact);
	Style::setSemanticState(*_raisedHandsButton, Style::SemanticState::Warning);
	_raisedHandsButton->hide();
	connect(_raisedHandsButton, &QPushButton::clicked, this, &RoomTopBarWidget::raisedHandsRequested);
	_uiaMinimize = accessibleTool("meetingMinimize");
	_uiaMaximize = accessibleTool("meetingMaximize");
	_uiaClose = accessibleTool("meetingClose");
	connect(_uiaMinimize, &QPushButton::clicked, this, [this] { _minStream.fire({}); });
	connect(_uiaMaximize, &QPushButton::clicked, this, [this] { _maxStream.fire({}); });
	connect(_uiaClose, &QPushButton::clicked, this, [this] { _closeStream.fire({}); });
	updateWindowActionNames();
	QWidget::setTabOrder(_agentButton, _raisedHandsButton);
	QWidget::setTabOrder(_raisedHandsButton, _videoPageButton);
	QWidget::setTabOrder(_videoPageButton, _layoutButton);
#if COHAVORA_SHOW_CONSOLE_BUTTON
	QWidget::setTabOrder(_layoutButton, _uiaConsole);
	QWidget::setTabOrder(_uiaConsole, _uiaSimulate);
#endif
	syncChromeLayer();
}

void RoomTopBarWidget::setRaisedHandCount(int count) {
	if (_raisedHandCount == count) return;
	_raisedHandCount = count;
	if (count > 0) {
		_raisedHandsButton->setText(QCoreApplication::translate("MeetingUI", "Hands raised: %1").arg(count));
	}
	QResizeEvent ev(size(), size());
	resizeEvent(&ev);
	update();
}

void RoomTopBarWidget::showRaisedHandsNotice(const QString &name, int count) {
	if (!isVisible() || count <= 0) return;
	const QString message = count == 1
		? QCoreApplication::translate("MeetingUI", "%1 raised a hand").arg(name.toHtmlEscaped())
		: QCoreApplication::translate("MeetingUI", "%1 participants raised a hand").arg(count);
	const QPoint anchor = _raisedHandsButton->isVisible()
		? _raisedHandsButton->geometry().bottomLeft() : QPoint(14, height());
	QToolTip::showText(mapToGlobal(anchor), message, this, rect(), 4500);
}

void RoomTopBarWidget::updateDuration(int seconds) {
	_durationSeconds = seconds;
	update();
}

void RoomTopBarWidget::setActiveSpeaker(const QString &speakerName) {
	if (_speakerName == speakerName) return;
	_speakerName = speakerName;
	QResizeEvent ev(size(), size());
	resizeEvent(&ev);
	update();
}

void RoomTopBarWidget::setMeetingId(const QString &meetingId) {
	_meetingId = meetingId;
	if (auto *parent = parentWidget()) {
		QCoreApplication::postEvent(parent, new QResizeEvent(parent->size(), parent->size()));
	}
	QResizeEvent ev(size(), size());
	resizeEvent(&ev);
	update();
}

RoomTopBarWidget::SignalVisualState RoomTopBarWidget::resolvedSignalVisual() const {
	using livekit::telemetry::Availability;
	const bool statsSamplingEnabled = _telemetrySummary.hasData && _telemetrySummary.statsSamplingEnabled;
	if (statsSamplingEnabled) {
		const Availability availability = _telemetrySummary.availability;
		ColorRole role = ColorRole::TextMuted;
		if (availability == Availability::Valid) role = ColorRole::Success;
		else if (availability == Availability::WarmingUp) role = ColorRole::Accent;
		else if (availability == Availability::Stale) role = ColorRole::Warning;
		else if (availability == Availability::Timeout ||
			availability == Availability::Invalid ||
			availability == Availability::Unsupported) role = ColorRole::Danger;
		return {_telemetrySummary.activeBars(), static_cast<int>(role)};
	}
	switch (_localConnectionQuality) {
	case livekit::ConnectionQuality::Excellent:
		return {3, static_cast<int>(ColorRole::Success)};
	case livekit::ConnectionQuality::Good:
		return {2, static_cast<int>(ColorRole::Success)};
	case livekit::ConnectionQuality::Poor:
		return {1, static_cast<int>(ColorRole::Warning)};
	case livekit::ConnectionQuality::Lost:
		return {1, static_cast<int>(ColorRole::Danger)};
	case livekit::ConnectionQuality::Unknown:
		break;
	}
	if (_telemetrySummary.hasData && _telemetrySummary.availability != Availability::Unknown) {
		const Availability availability = _telemetrySummary.availability;
		ColorRole role = ColorRole::TextMuted;
		if (availability == Availability::Valid) role = ColorRole::Success;
		else if (availability == Availability::WarmingUp) role = ColorRole::Accent;
		else if (availability == Availability::Stale) role = ColorRole::Warning;
		else if (availability == Availability::Timeout ||
			availability == Availability::Invalid ||
			availability == Availability::Unsupported) role = ColorRole::Danger;
		return {_telemetrySummary.activeBars(), static_cast<int>(role)};
	}
	return {0, static_cast<int>(ColorRole::TextMuted)};
}

void RoomTopBarWidget::setLocalConnectionQuality(livekit::ConnectionQuality quality) {
	if (_localConnectionQuality == quality) {
		return;
	}
	const auto prevVisual = resolvedSignalVisual();
	_localConnectionQuality = quality;
	const auto nextVisual = resolvedSignalVisual();
	if (_hoverBtn == HoverBtn::Quality) {
		setToolTip(buildQualityTooltipText());
	}
	if (prevVisual != nextVisual) {
		update();
	}
}

void RoomTopBarWidget::setTelemetrySummary(const OpenMeeting::TopBarTelemetrySummary &summary) {
	if (summary.hasData && _telemetrySummary.hasData &&
		summary.sessionGeneration == _telemetrySummary.sessionGeneration &&
		summary.revision < _telemetrySummary.revision) {
		return;
	}
	const auto prevVisual = resolvedSignalVisual();
	_telemetrySummary = summary;
	_telemetrySnapshot.clear();
	const auto nextVisual = resolvedSignalVisual();
	if (_hoverBtn == HoverBtn::Quality) {
		setToolTip(buildQualityTooltipText());
	}
	if (prevVisual != nextVisual) {
		update();
	}
}

void RoomTopBarWidget::setTelemetrySnapshot(const QVariantMap &snapshot) {
	if (!snapshot.isEmpty() && !_telemetrySnapshot.isEmpty() &&
		snapshot.value(QStringLiteral("sessionGeneration")).toULongLong() ==
			_telemetrySnapshot.value(QStringLiteral("sessionGeneration")).toULongLong() &&
		snapshot.value(QStringLiteral("revision")).toULongLong() <
			_telemetrySnapshot.value(QStringLiteral("revision")).toULongLong()) {
		return;
	}
	OpenMeeting::TopBarTelemetrySummary next;
	if (!snapshot.isEmpty()) {
		next.hasData = true;
		next.sessionGeneration = snapshot.value(QStringLiteral("sessionGeneration")).toULongLong();
		next.revision = snapshot.value(QStringLiteral("revision")).toULongLong();
		next.availability = OpenMeeting::ParseTelemetryAvailability(
			snapshot.value(QStringLiteral("availability"), QStringLiteral("UNKNOWN")).toString());
		next.coverage = snapshot.value(QStringLiteral("coverage"), 0.0).toDouble();
		next.sampleAgeMs = snapshot.value(QStringLiteral("sampleAgeMs"), -1).toLongLong();
		next.statsSamplingEnabled = snapshot.value(QStringLiteral("statsSamplingEnabled"), false).toBool();
		next.reconnectVideoAvailability = OpenMeeting::ParseTelemetryAvailability(
			snapshot.value(QStringLiteral("reconnectVideoAvailability"), QStringLiteral("UNKNOWN")).toString());
		next.reconnectVideoRecovered = snapshot.value(QStringLiteral("reconnectVideoRecovered")).toULongLong();
		next.reconnectVideoExpected = snapshot.value(QStringLiteral("reconnectVideoExpected")).toULongLong();
	}
	const auto prevVisual = resolvedSignalVisual();
	_telemetrySnapshot = snapshot;
	_telemetrySummary = next;
	const auto nextVisual = resolvedSignalVisual();
	if (_hoverBtn == HoverBtn::Quality) {
		setToolTip(buildQualityTooltipText());
	}
	if (prevVisual != nextVisual) {
		update();
	}
}

void RoomTopBarWidget::setLayoutSelection(VideoViewMode mode, livekit::SpeakerLayout speakerLayout) {
	_currentViewMode = mode;
	static_cast<MeetingLayoutButton *>(_layoutButton)->setSelection(
		mode == VideoViewMode::Speaker || mode == VideoViewMode::Pip
			? livekit::VideoLayoutMode::Speaker : livekit::VideoLayoutMode::Grid,
		speakerLayout);
}

void RoomTopBarWidget::setVideoPageState(bool visible, uint32_t page, uint32_t count) {
	const uint32_t nextCount = std::max<uint32_t>(1u, count);
	const uint32_t nextPage = std::min(page, nextCount - 1u);
	const bool nextVisible = visible && nextCount > 1u;
	if (_videoPageVisible == nextVisible &&
		(!nextVisible || (_videoPageIndex == nextPage && _videoPageCount == nextCount))) {
		return;
	}
	const bool visibilityChanged = (_videoPageVisible != nextVisible);
	_videoPageVisible = nextVisible;
	_videoPageIndex = nextPage;
	_videoPageCount = nextCount;
	if (_videoPageButton) {
		if (nextVisible) {
			const QString label = QStringLiteral("%1 / %2").arg(nextPage + 1u).arg(nextCount);
			const QString shortcuts = MeetingVideoPager::pageShortcutDescription();
			_videoPageButton->setText(label);
			_videoPageButton->setAccessibleName(
				QCoreApplication::translate("MeetingUI", "Video page %1 of %2. Jump to page.")
					.arg(nextPage + 1u)
					.arg(nextCount));
			_videoPageButton->setAccessibleDescription(
				shortcuts + QLatin1Char(' ') +
				QCoreApplication::translate("MeetingUI", "Left or PageUp previous page, Right or PageDown next page."));
			_videoPageButton->setToolTip(_videoPageButton->accessibleName() + QLatin1Char('\n') + shortcuts);
		}
		_videoPageButton->setVisible(nextVisible);
	}
	if (visibilityChanged) {
		if (auto *parent = parentWidget()) {
			QCoreApplication::postEvent(parent, new QResizeEvent(parent->size(), parent->size()));
		}
	}
	QResizeEvent ev(size(), size());
	resizeEvent(&ev);
	update();
}

bool RoomTopBarWidget::eventFilter(QObject *watched, QEvent *event) {
	if (event && event->type() == QEvent::KeyPress) {
		const auto *key = static_cast<QKeyEvent *>(event);
		const auto plain = key->modifiers() == Qt::NoModifier || key->modifiers() == Qt::KeypadModifier;
		const bool enter = plain && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter);
		const bool menu = (plain && key->key() == Qt::Key_Menu) ||
			(key->modifiers() == Qt::ShiftModifier && key->key() == Qt::Key_F10);
		const bool dropdown = watched == _layoutButton || watched == _agentButton ||
			watched == _videoPageButton || watched == _uiaSimulate;
		if (key->isAutoRepeat() && (enter || menu || (plain && key->key() == Qt::Key_Space))) return true;
		if (enter || (dropdown && (menu || (plain && key->key() == Qt::Key_Down)))) {
			if (auto *button = qobject_cast<QAbstractButton *>(watched)) {
				if (!key->isAutoRepeat()) button->click();
				return true;
			}
		}
	}
	if (watched == _agentButton && event) {
		if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut
			|| event->type() == QEvent::Enter || event->type() == QEvent::Leave) {
			if (_chromeCanvas) _chromeCanvas->update();
		}
	}
	if (watched == _videoPageButton && event && event->type() == QEvent::KeyPress) {
		const auto *key = static_cast<QKeyEvent *>(event);
		if (key->modifiers() == Qt::NoModifier) {
			if (key->key() == Qt::Key_Left || key->key() == Qt::Key_PageUp) {
				if (_videoPageIndex > 0) emit videoPageStepRequested(-1);
				return true;
			}
			if (key->key() == Qt::Key_Right || key->key() == Qt::Key_PageDown) {
				if (_videoPageIndex + 1u < _videoPageCount) emit videoPageStepRequested(1);
				return true;
			}
		}
	}
	return Ui::RpWidget::eventFilter(watched, event);
}

void RoomTopBarWidget::setEncrypted(bool encrypted) {
	if (_encrypted != encrypted) {
		_encrypted = encrypted;
		QResizeEvent ev(size(), size());
		resizeEvent(&ev);
		update();
	}
}

void RoomTopBarWidget::setAgentStatus(
		bool online,
		const QString &state,
		const QString &agentName,
		int agentCount,
		bool localTranslatorActive,
		bool localAgentRoleActive) {
	const QString normalizedState = state.trimmed().toLower();
	const QString normalizedName = agentName.trimmed();
	const int normalizedCount = online ? std::max(1, agentCount) : 0;
	if (_agentOnline == online &&
		_agentState == normalizedState &&
		_agentName == normalizedName &&
		_agentCount == normalizedCount &&
		_localTranslatorActive == localTranslatorActive &&
		_localAgentRoleActive == localAgentRoleActive) {
		return;
	}
	_agentOnline = online;
	_agentState = normalizedState;
	_agentName = normalizedName;
	_agentCount = normalizedCount;
	_localTranslatorActive = localTranslatorActive;
	_localAgentRoleActive = localAgentRoleActive;
	QResizeEvent ev(size(), size());
	resizeEvent(&ev);
	updateGeometry();
	if (auto *parent = parentWidget()) {
		QCoreApplication::postEvent(parent, new QResizeEvent(parent->size(), parent->size()));
	}
	update();
}

QString RoomTopBarWidget::agentBadgeText() const {
	if (!_agentOnline) {
		if (_localTranslatorActive) {
			return QCoreApplication::translate("MeetingUI", "Local Translating");
		}
		return QCoreApplication::translate("MeetingUI", "Agent Offline");
	}
	QString label;
	if (_agentState == QStringLiteral("listening")) {
		label = QCoreApplication::translate("MeetingUI", "Agent Listening");
	} else if (_agentState == QStringLiteral("thinking")) {
		label = QCoreApplication::translate("MeetingUI", "Agent Thinking");
	} else if (_agentState == QStringLiteral("speaking")) {
		label = QCoreApplication::translate("MeetingUI", "Agent Speaking");
	} else if (_agentState == QStringLiteral("initializing")) {
		label = QCoreApplication::translate("MeetingUI", "Agent Starting");
	} else {
		label = QCoreApplication::translate("MeetingUI", "Agent Online");
	}
	if (_localAgentRoleActive) {
		label = QCoreApplication::translate("MeetingUI", "%1 (You)").arg(label);
	} else if (_agentCount > 1) {
		label = QStringLiteral("%1 (%2)").arg(label).arg(_agentCount);
	}
	return label;
}

QString RoomTopBarWidget::agentTooltipText() const {
	QString summary;
	if (_localAgentRoleActive) {
		summary = QCoreApplication::translate(
			"MeetingUI", "You are currently acting as the room transcription/translation Agent.");
	} else if (_agentOnline) {
		const QString base = agentBadgeText();
		summary = !_agentName.isEmpty()
			? QCoreApplication::translate("MeetingUI", "%1 - %2").arg(base, _agentName)
			: base;
	} else if (_localTranslatorActive) {
		summary = QCoreApplication::translate(
			"MeetingUI", "Local meeting translation is active (visible only to you).");
	} else {
		summary = QCoreApplication::translate(
			"MeetingUI", "No LiveKit Agent is currently online in this room.");
	}
	return summary + QLatin1Char('\n') + QCoreApplication::translate(
		"MeetingUI", "Click to manage live translation and room Agent role.");
}

void RoomTopBarWidget::setMaximized(bool maximized) {
	if (_maximized != maximized) {
		_maximized = maximized;
		updateWindowActionNames();
		update();
	}
}

void RoomTopBarWidget::updateWindowActionNames() {
	_uiaMeetingId->setAccessibleName(QCoreApplication::translate("MeetingUI", "Copy Meeting ID"));
	_uiaMinimize->setAccessibleName(QCoreApplication::translate("MeetingUI", "Minimize"));
	_uiaMaximize->setAccessibleName(_maximized ? QCoreApplication::translate("MeetingUI", "Restore")
	                                         : QCoreApplication::translate("MeetingUI", "Maximize"));
	_uiaClose->setAccessibleName(QCoreApplication::translate("MeetingUI", "Close"));
	if (_uiaSimulate) _uiaSimulate->setAccessibleName(QCoreApplication::translate("MeetingUI", "Simulate"));
}

bool RoomTopBarWidget::eventHook(QEvent *event) {
	const auto handled = Ui::RpWidget::eventHook(event);
	if (event->type() == QEvent::LanguageChange) {
		if (_uiaClose) updateWindowActionNames();
		if (_raisedHandCount > 0 && _raisedHandsButton) {
			_raisedHandsButton->setText(QCoreApplication::translate("MeetingUI", "Hands raised: %1").arg(_raisedHandCount));
		}
		if (_uiaTelemetry) {
			_uiaTelemetry->setAccessibleName(QCoreApplication::translate("MeetingUI", "Meeting telemetry"));
		}
#if COHAVORA_SHOW_CONSOLE_BUTTON
		if (_uiaConsole) {
			_uiaConsole->setAccessibleName(QCoreApplication::translate("MeetingUI", "Console"));
		}
#endif
	}
	if ((event->type() == QEvent::LayoutRequest || event->type() == QEvent::LanguageChange) && _layoutButton) {
		QResizeEvent resize(size(), size());
		resizeEvent(&resize);
		updateGeometry();
		if (auto *parent = parentWidget())
			QCoreApplication::postEvent(parent, new QResizeEvent(parent->size(), parent->size()));
		update();
	}
	return handled;
}

int RoomTopBarWidget::heightForWidth(int width) const {
	QFont f(QStringLiteral("Microsoft YaHei"));
	f.setPixelSize(12);
	const QFontMetrics metrics(f);
	_layoutButton->ensurePolished();
	const int pageBtnWidth = (_videoPageVisible && _videoPageButton)
		? (_videoPageButton->sizeHint().width() + 6)
		: 0;
	const int toolsWidth = _layoutButton->sizeHint().width() + pageBtnWidth
#if COHAVORA_SHOW_CONSOLE_BUTTON
		+ metrics.horizontalAdvance(QCoreApplication::translate("MeetingUI", "Console")) + 22
		+ metrics.horizontalAdvance(QCoreApplication::translate("MeetingUI", "Simulate")) + 22
#endif
		+ 132;
	const QString idSample = _meetingId.isEmpty() ? QStringLiteral("000-000-000") : _meetingId;
	const int pillWidth = 32 + metrics.horizontalAdvance(idSample) + 26 + 52 + (_encrypted ? 22 : 0);
	const int agentWidth = 33 + metrics.horizontalAdvance(agentBadgeText()) + 8;
	const int rowHeight = std::max(44, _layoutButton->sizeHint().height() + 14);
	return rowHeight * (width < toolsWidth + pillWidth + agentWidth + 40 ? 2 : 1);
}

void RoomTopBarWidget::resizeEvent(QResizeEvent *e) {
	Q_UNUSED(e);
	const int w = width();
	const int h = height();
	_layoutButton->ensurePolished();
	const auto layoutSize = _layoutButton->sizeHint();
	const int rowHeight = std::max(44, layoutSize.height() + 14);
	const bool twoRows = heightForWidth(w) > rowHeight;

	// Top-right rounded window control buttons (min/max/close)
	const int btnW = 36;
	const int btnH = 30;
	const int winY = (rowHeight - btnH) / 2;
	const int rightPad = 8;
	_closeRect = QRect(w - rightPad - btnW, winY, btnW, btnH);
	_maxRect = QRect(_closeRect.left() - btnW, winY, btnW, btnH);
	_minRect = QRect(_maxRect.left() - btnW, winY, btnW, btnH);
	_uiaMinimize->setGeometry(_minRect);
	_uiaMaximize->setGeometry(_maxRect);
	_uiaClose->setGeometry(_closeRect);

	int rightX = twoRows ? (w - 12) : (_minRect.left() - 14);
	const int rowY = (twoRows ? rowHeight : 0) + (rowHeight - 28) / 2;

	QFont btnFont(QStringLiteral("Microsoft YaHei"));
	btnFont.setPixelSize(12);
	const QFontMetrics metrics(btnFont);
	const auto buttonWidth = [&](const QString &text) { return metrics.horizontalAdvance(text) + 20; };

#if COHAVORA_SHOW_CONSOLE_BUTTON
	const int simulateW = buttonWidth(QCoreApplication::translate("MeetingUI", "Simulate"));
	_simulateRect = QRect(rightX - simulateW, rowY, simulateW, 28);
	_uiaSimulate->setGeometry(_simulateRect);
	rightX -= simulateW + 6;

	const int consoleW = buttonWidth(QCoreApplication::translate("MeetingUI", "Console"));
	_consoleRect = QRect(rightX - consoleW, rowY, consoleW, 28);
	_uiaConsole->setGeometry(_consoleRect);
	rightX -= consoleW + 6;
#else
	_simulateRect = QRect();
	_consoleRect = QRect();
#endif

	const int layoutW = layoutSize.width();
	_layoutRect = QRect(
		rightX - layoutW,
		(twoRows ? rowHeight : 0) + (rowHeight - layoutSize.height()) / 2,
		layoutW,
		layoutSize.height());
	_layoutButton->setGeometry(_layoutRect);
	rightX -= layoutW + 8;

	if (_videoPageVisible && _videoPageButton) {
		const QSize pageHint = _videoPageButton->sizeHint();
		const int pageW = std::max(54, pageHint.width());
		const int pageH = std::max(26, std::min(layoutSize.height(), pageHint.height()));
		_videoPageRect = QRect(
			rightX - pageW,
			(twoRows ? rowHeight : 0) + (rowHeight - pageH) / 2,
			pageW,
			pageH);
		_videoPageButton->setGeometry(_videoPageRect);
		_videoPageButton->show();
		rightX -= pageW + 8;
	} else {
		_videoPageRect = QRect();
		if (_videoPageButton) _videoPageButton->hide();
	}

	// Left unified meeting info pill: [ Signal Quality | Meeting ID + Copy | Duration | E2EE Shield ]
	const int pillY = (rowHeight - 30) / 2;
	const int pillLeft = 14;
	const int topRight = twoRows ? (_minRect.left() - 12) : (rightX - 8);
	const int handsWidth = _raisedHandCount > 0 ? _raisedHandsButton->sizeHint().width() : 0;
	const int handsReserve = handsWidth > 0 && topRight - pillLeft >= handsWidth + 156 ? handsWidth + 8 : 0;
	const int maxPillW = std::max(110, topRight - handsReserve - pillLeft - 36);

	QFont idFont(QStringLiteral("Microsoft YaHei"));
	idFont.setPixelSize(12);
	idFont.setBold(true);
	const QFontMetrics idFm(idFont);

	const int qualityW = 24;
	const int timeW = 48;
	const int shieldW = _encrypted ? 22 : 0;
	int idBlockW = 0;
	if (!_meetingId.isEmpty()) {
		const QString copiedText = QCoreApplication::translate("MeetingUI", "Copied");
		const int textW = std::max(idFm.horizontalAdvance(_meetingId), idFm.horizontalAdvance(copiedText));
		const int available = maxPillW - qualityW - timeW - shieldW - 22;
		if (available >= 36) idBlockW = std::min(textW + 24, available);
	}
	const int pillW = std::min(maxPillW, 10 + qualityW + (idBlockW > 0 ? idBlockW + 4 : 0) + timeW + shieldW + 8);
	_infoPillRect = QRect(pillLeft, pillY, pillW, 30);

	_qualityRect = QRect(_infoPillRect.left() + 6, _infoPillRect.top() + 3, qualityW, 24);
	_uiaTelemetry->setGeometry(_qualityRect);

	if (idBlockW > 0) {
		_meetingIdRect = QRect(_qualityRect.right() + 4, _infoPillRect.top() + 3, idBlockW, 24);
	} else {
		_meetingIdRect = QRect();
	}
	_uiaMeetingId->setGeometry(_meetingIdRect);
	_uiaMeetingId->setVisible(!_meetingIdRect.isEmpty());

	// 1e. LiveKit Agent online status pill (immediately to the right of the meeting info pill)
	const int agentLeft = _infoPillRect.right() + 8;
	const int agentRightLimit = topRight - handsReserve;
	const int availForAgent = agentRightLimit - agentLeft;
	const QString agentText = agentBadgeText();
	const int idealAgentW = 10 + 7 + 6 + metrics.horizontalAdvance(agentText) + 10;
	if (availForAgent >= 26) {
		const int agentW = std::min(availForAgent, idealAgentW);
		_agentPillRect = QRect(agentLeft, (rowHeight - 26) / 2, agentW, 26);
	} else {
		_agentPillRect = QRect();
	}

	// Center active speaker pill (drawn only when someone is speaking and space permits)
	_agentButton->setAccessibleName(agentText);
	_agentButton->setAccessibleDescription(agentTooltipText());
	_agentButton->setToolTip(agentTooltipText());
	_agentButton->setGeometry(_agentPillRect);
	_agentButton->setVisible(!_agentPillRect.isEmpty());

	int leftContentRight = _agentPillRect.isEmpty() ? _infoPillRect.right() : _agentPillRect.right();
	if (handsReserve > 0) {
		_raisedHandsButton->setGeometry(leftContentRight + 8, (rowHeight - 26) / 2, handsWidth, 26);
		_raisedHandsButton->show();
		leftContentRight = _raisedHandsButton->geometry().right();
	} else {
		_raisedHandsButton->hide();
	}
	const int leftBoundary = twoRows ? 14 : (leftContentRight + 10);
	const int rightButtonsLeft = rightX;
	const int availCenterW = rightButtonsLeft - leftBoundary - 12;
	if (!_speakerName.isEmpty() && availCenterW >= 120) {
		const int spW = std::min(availCenterW, 210);
		int spX = (w - spW) / 2;
		spX = std::max(leftBoundary, std::min(spX, rightButtonsLeft - spW));
		_speakerCapsuleRect = QRect(spX, (twoRows ? rowHeight : 0) + (rowHeight - 26) / 2, spW, 26);
	} else {
		_speakerCapsuleRect = QRect();
	}
	syncChromeLayer();
}

void RoomTopBarWidget::showEvent(QShowEvent *e) {
	Ui::RpWidget::showEvent(e);
	syncChromeLayer();
}

void RoomTopBarWidget::syncChromeLayer() {
	if (!_chromeCanvas) return;
	_chromeCanvas->setGeometry(rect());
	_chromeCanvas->lower();
	if (auto *bg = findChild<QWidget *>(QStringLiteral("cohavoraEffectBackground"), Qt::FindDirectChildrenOnly)) {
		bg->lower();
	}
	_chromeCanvas->update();
}

void RoomTopBarWidget::paintEvent(QPaintEvent *e) {
	Q_UNUSED(e);
	const bool roomFxOn = AppTheme::inMeetingVisualEffectsEnabled()
		&& AppTheme::visualMode() != AppTheme::VisualMode::Simple;
	if (roomFxOn && hasVisibleRoomEffect(this)) {
		return;
	}
	QPainter p(this);
	p.fillRect(rect(), themeColor(ColorRole::Surface));
	p.setPen(themeColor(ColorRole::Border));
	p.drawLine(0, height() - 1, width(), height() - 1);
}

void RoomTopBarWidget::paintChrome(QPainter &p) const {
	const int w = width();
	const int h = height();
	const auto gp = Style::resolveGlassPalette();
	const bool isDark = AppTheme::effectiveTheme() == AppTheme::Theme::Dark;
	const bool roomFxOn = AppTheme::inMeetingVisualEffectsEnabled()
		&& AppTheme::visualMode() != AppTheme::VisualMode::Simple;
	const bool effectActive = roomFxOn && hasVisibleRoomEffect(this);
	const auto hoveredGlass = [&](const QColor &base) {
		QColor c = isDark ? base.lighter(128) : base;
		c.setAlpha(std::min(255, base.alpha() + (isDark ? 28 : 34)));
		return c;
	};
	if (effectActive) {
		QColor veil = gp.headerBar;
		veil.setAlpha(isDark ? 64 : 88);
		p.fillRect(rect(), veil);
		p.setPen(gp.borderSubtle.isValid() ? gp.borderSubtle : themeColor(ColorRole::Border));
		p.drawLine(0, h - 1, w, h - 1);
	}

	// 1. Left unified meeting info pill
	if (!_infoPillRect.isEmpty()) {
		p.save();
		const bool idHovered = !_meetingIdRect.isEmpty() && _meetingIdRect.contains(mapFromGlobal(QCursor::pos()));
		if (effectActive) {
			Style::Primitives::drawGlassSurface(
				p, QRectF(_infoPillRect), 15.0,
				_copiedAnim ? themeColor(ColorRole::Success, 28) : gp.toolbar,
				_copiedAnim ? themeColor(ColorRole::Success) : gp.border,
				gp.highlightInner);
		} else {
			p.setPen(QPen(_copiedAnim ? themeColor(ColorRole::Success) : themeColor(ColorRole::Border), 1.0));
			p.setBrush(_copiedAnim ? themeColor(ColorRole::Success, 20) : themeColor(ColorRole::SurfaceAlt));
			p.drawRoundedRect(_infoPillRect, 15, 15);
		}

		// 1a. 3-bar signal quality indicator
		const auto signalVisual = resolvedSignalVisual();
		const QColor qualityColor = themeColor(static_cast<ColorRole>(signalVisual.colorRole));

		if (_hoverBtn == HoverBtn::Quality) {
			p.setPen(Qt::NoPen);
			p.setBrush(themeColor(ColorRole::Hover));
			p.drawRoundedRect(_qualityRect, 10, 10);
		}
		const int activeBars = signalVisual.bars;
		const int sigX = _qualityRect.left() + 6;
		const int sigY = _qualityRect.center().y() + 5;
		p.setPen(Qt::NoPen);
		for (int bar = 0; bar != 3; ++bar) {
			p.setBrush(bar < activeBars ? qualityColor : themeColor(ColorRole::Border));
			const int barHeight = 4 + bar * 3;
			p.drawRoundedRect(QRectF(sigX + bar * 4.5, sigY - barHeight, 2.5, barHeight), 1.0, 1.0);
		}

		// 1b. Meeting ID + outlined copy icon
		int cursorX = _qualityRect.right() + 4;
		if (!_meetingIdRect.isEmpty() && !_meetingId.isEmpty()) {
			if (idHovered && !_copiedAnim) {
				p.setPen(Qt::NoPen);
				p.setBrush(themeColor(ColorRole::Hover));
				p.drawRoundedRect(_meetingIdRect, 10, 10);
			}
			QFont idFont(QStringLiteral("Microsoft YaHei"));
			idFont.setPixelSize(12);
			idFont.setBold(true);
			p.setFont(idFont);
			const QColor idColor = _copiedAnim
				? themeColor(ColorRole::Success)
				: (idHovered ? themeColor(ColorRole::Accent) : themeColor(ColorRole::Text));
			p.setPen(idColor);
			const QString disp = _copiedAnim
				? QCoreApplication::translate("MeetingUI", "Copied")
				: QFontMetrics(idFont).elidedText(_meetingId, Qt::ElideRight, std::max(10, _meetingIdRect.width() - 22));
			p.drawText(_meetingIdRect.adjusted(6, 0, -18, 0), Qt::AlignVCenter | Qt::AlignLeft, disp);

			const QIcon copyIc = AppTheme::icon(
				_copiedAnim ? AppTheme::Icon::Check : AppTheme::Icon::Copy,
				_copiedAnim ? ColorRole::Success : (idHovered ? ColorRole::Accent : ColorRole::TextMuted));
			copyIc.paint(&p, QRect(_meetingIdRect.right() - 16, _meetingIdRect.center().y() - 6, 12, 12));
			cursorX = _meetingIdRect.right() + 4;
		}

		// 1c. Meeting duration timer MM:SS
		const int minutes = _durationSeconds / 60;
		const int secs = _durationSeconds % 60;
		const QString timeStr = QStringLiteral("%1:%2")
			.arg(minutes, 2, 10, QChar('0'))
			.arg(secs, 2, 10, QChar('0'));
		QFont timeFont(QStringLiteral("Microsoft YaHei"));
		timeFont.setPixelSize(12);
		p.setFont(timeFont);
		p.setPen(themeColor(ColorRole::TextSecondary));
		const int timeRight = _encrypted ? (_infoPillRect.right() - 26) : (_infoPillRect.right() - 8);
		if (timeRight > cursorX + 20) {
			p.drawText(QRect(cursorX, _infoPillRect.top(), timeRight - cursorX, _infoPillRect.height()),
				Qt::AlignCenter, timeStr);
		}

		// 1d. E2EE encryption shield badge
		if (_encrypted) {
			const QIcon shieldIc = AppTheme::icon(AppTheme::Icon::Shield, ColorRole::Accent);
			shieldIc.paint(&p, QRect(_infoPillRect.right() - 22, _infoPillRect.center().y() - 7, 14, 14));
		}
		p.restore();
	}

	// 1e. LiveKit Agent / local transcription & translation status pill (clickable to open hot-switch menu)
	if (!_agentPillRect.isEmpty()) {
		p.save();
		const bool pillActive = _agentOnline || _localTranslatorActive;
		const bool activeSpeechState = (_agentOnline &&
			(_agentState == QStringLiteral("speaking") || _agentState == QStringLiteral("thinking"))) ||
			(!_agentOnline && _localTranslatorActive);
		const ColorRole accentRole = !pillActive
			? ColorRole::TextMuted
			: (activeSpeechState ? ColorRole::Accent : ColorRole::Success);
		const bool hovered = _agentButton->underMouse() || _agentButton->hasFocus();
		const QColor pillBg = pillActive
			? themeColor(accentRole, hovered ? (effectActive ? 42 : 36) : (effectActive ? 26 : 22))
			: (effectActive
				? (hovered ? hoveredGlass(gp.toolbar) : gp.toolbar)
				: (hovered ? themeColor(ColorRole::Hover) : themeColor(ColorRole::SurfaceAlt)));
		const QColor pillBorder = pillActive
			? themeColor(accentRole, hovered ? 140 : 95)
			: (hovered ? themeColor(ColorRole::Accent, 110) : (effectActive ? gp.border : themeColor(ColorRole::Border)));
		if (effectActive) {
			Style::Primitives::drawGlassSurface(
				p, QRectF(_agentPillRect), 13.0, pillBg, pillBorder, gp.highlightInner);
		} else {
			p.setPen(QPen(pillBorder, 1.0));
			p.setBrush(pillBg);
			p.drawRoundedRect(_agentPillRect, 13, 13);
		}

		if (_agentButton->hasFocus()) {
			p.setPen(QPen(themeColor(ColorRole::Accent), 2.0));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(_agentPillRect.adjusted(1, 1, -1, -1), 12, 12);
		}

		// Status indicator dot
		p.setPen(Qt::NoPen);
		p.setBrush(themeColor(accentRole));
		const qreal dotX = _agentPillRect.left() + 10.0;
		const qreal dotY = _agentPillRect.center().y() - 3.0;
		p.drawEllipse(QRectF(dotX, dotY, 7.0, 7.0));

		QFont agentFont(QStringLiteral("Microsoft YaHei"));
		agentFont.setPixelSize(12);
		agentFont.setBold(pillActive);
		p.setFont(agentFont);
		p.setPen(pillActive ? themeColor(accentRole) : themeColor(ColorRole::TextSecondary));
		const QRect textRect = _agentPillRect.adjusted(23, 0, -9, 0);
		const QString elided = QFontMetrics(agentFont).elidedText(
			agentBadgeText(), Qt::ElideRight, std::max(10, textRect.width()));
		if (textRect.width() >= 12) p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, elided);
		p.restore();
	}

	// 2. Center: subtle active-speaker pill shown only while someone is speaking
	if (!_speakerCapsuleRect.isEmpty() && !_speakerName.isEmpty()) {
		p.save();
		p.setPen(Qt::NoPen);
		p.setBrush(themeColor(ColorRole::AccentSoft));
		p.drawRoundedRect(_speakerCapsuleRect, 13, 13);

		const QIcon micIc = AppTheme::icon(AppTheme::Icon::Microphone, ColorRole::Accent);
		micIc.paint(&p, QRect(_speakerCapsuleRect.left() + 8, _speakerCapsuleRect.center().y() - 6, 12, 12));

		QFont speakerFont(QStringLiteral("Microsoft YaHei"));
		speakerFont.setPixelSize(12);
		p.setFont(speakerFont);
		p.setPen(themeColor(ColorRole::Accent));
		const QString speakerText = QCoreApplication::translate("MeetingUI", "Speaking: %1").arg(_speakerName);
		const QString elided = QFontMetrics(speakerFont).elidedText(
			speakerText, Qt::ElideRight, std::max(10, _speakerCapsuleRect.width() - 32));
		p.drawText(_speakerCapsuleRect.adjusted(24, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, elided);
		p.restore();
	}

	// 3. Right compact tool buttons (no emoji)
	auto drawChipBtn = [&](const QRect &r, const QString &text, bool hovered, ColorRole fgRole) {
		if (r.isEmpty()) return;
		p.save();
		if (effectActive) {
			Style::Primitives::drawGlassSurface(
				p, QRectF(r), 13.0,
				hovered ? hoveredGlass(gp.toolbar) : gp.toolbar,
				hovered ? themeColor(ColorRole::Accent, 110) : gp.border,
				gp.highlightInner);
		} else {
			p.setPen(QPen(hovered ? themeColor(ColorRole::Border) : Qt::transparent, 1.0));
			p.setBrush(hovered ? themeColor(ColorRole::Hover) : themeColor(ColorRole::SurfaceAlt));
			p.drawRoundedRect(r, 13, 13);
		}
		QFont f(QStringLiteral("Microsoft YaHei"));
		f.setPixelSize(12);
		p.setFont(f);
		p.setPen(themeColor(fgRole));
		p.drawText(r, Qt::AlignCenter, text);
		p.restore();
	};

#if COHAVORA_SHOW_CONSOLE_BUTTON
	drawChipBtn(_consoleRect, QCoreApplication::translate("MeetingUI", "Console"),
		_hoverBtn == HoverBtn::Console, ColorRole::TextSecondary);
	drawChipBtn(_simulateRect, QCoreApplication::translate("MeetingUI", "Simulate"),
		_hoverBtn == HoverBtn::Simulate, ColorRole::TextSecondary);
#endif

	// Divider
	QRect rightMostTool = _layoutRect;
#if COHAVORA_SHOW_CONSOLE_BUTTON
	if (!_simulateRect.isEmpty()) {
		rightMostTool = _simulateRect;
	} else
#endif
	if (!_consoleRect.isEmpty()) {
		rightMostTool = _consoleRect;
	}
	if (!rightMostTool.isEmpty() && _minRect.left() > rightMostTool.right() + 6) {
		const int divX = _minRect.left() - 7;
		p.setPen(themeColor(ColorRole::Border));
		p.drawLine(divX, _minRect.center().y() - 8, divX, _minRect.center().y() + 8);
	}

	// 4. Rounded window control buttons (consistent with the new main window)
	p.save();
	const auto paintWinHover = [&p](const QRect &r, const QColor &fill) {
		QPainterPath path;
		path.addRoundedRect(r.adjusted(2, 2, -2, -2), 6, 6);
		p.fillPath(path, fill);
	};
	if (_hoverBtn == HoverBtn::Min) paintWinHover(_minRect, themeColor(ColorRole::Hover));
	if (_hoverBtn == HoverBtn::Max) paintWinHover(_maxRect, themeColor(ColorRole::Hover));
	if (_hoverBtn == HoverBtn::Close) paintWinHover(_closeRect, themeColor(ColorRole::Danger));

	p.setPen(QPen(themeColor(ColorRole::TextSecondary), 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	p.drawLine(_minRect.center().x() - 5, _minRect.center().y(), _minRect.center().x() + 5, _minRect.center().y());

	const QPoint mc = _maxRect.center();
	p.setBrush(Qt::NoBrush);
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

	p.setPen(QPen((_hoverBtn == HoverBtn::Close) ? themeColor(ColorRole::OnAccent) : themeColor(ColorRole::TextSecondary),
		1.35, Qt::SolidLine, Qt::RoundCap));
	const QPoint cc = _closeRect.center();
	p.drawLine(cc.x() - 4, cc.y() - 4, cc.x() + 4, cc.y() + 4);
	p.drawLine(cc.x() + 4, cc.y() - 4, cc.x() - 4, cc.y() + 4);
	p.restore();
}

QString RoomTopBarWidget::buildQualityTooltipText() const {
	using livekit::telemetry::Availability;
	const Availability availEnum = _telemetrySummary.hasData
		? _telemetrySummary.availability
		: Availability::Unknown;
	const QString availability = QString::fromLatin1(livekit::telemetry::AvailabilityName(availEnum));
	const auto age = _telemetrySummary.hasData ? _telemetrySummary.sampleAgeMs : -1;
	const bool statsSamplingEnabled = _telemetrySummary.hasData && _telemetrySummary.statsSamplingEnabled;
	QString tooltip;
	const auto localQualityLabel = [this]() -> QString {
		switch (_localConnectionQuality) {
		case livekit::ConnectionQuality::Excellent:
			return QCoreApplication::translate("MeetingUI", "Excellent");
		case livekit::ConnectionQuality::Good:
			return QCoreApplication::translate("MeetingUI", "Good");
		case livekit::ConnectionQuality::Poor:
			return QCoreApplication::translate("MeetingUI", "Poor");
		case livekit::ConnectionQuality::Lost:
			return QCoreApplication::translate("MeetingUI", "Lost");
		case livekit::ConnectionQuality::Unknown:
			break;
		}
		return QString();
	};
	if (!statsSamplingEnabled && age < 0) {
		const QString qualityLabel = localQualityLabel();
		if (!qualityLabel.isEmpty()) {
			tooltip = QCoreApplication::translate("MeetingUI", "Network quality: %1").arg(qualityLabel) +
				QStringLiteral("\n");
		}
		tooltip += QCoreApplication::translate(
			"MeetingUI",
			"Telemetry: Continuous stats sampling is off (enable in Settings)");
	} else {
		tooltip = age >= 0
			? QCoreApplication::translate("MeetingUI", "Telemetry: %1, age %2 ms")
				.arg(LocalizeTelemetryDisplayText(availability)).arg(age)
			: QCoreApplication::translate("MeetingUI", "Telemetry: %1")
				.arg(LocalizeTelemetryDisplayText(availability));
		if (!statsSamplingEnabled) {
			const QString qualityLabel = localQualityLabel();
			if (!qualityLabel.isEmpty()) {
				tooltip = QCoreApplication::translate("MeetingUI", "Network quality: %1").arg(qualityLabel) +
					QStringLiteral("\n") + tooltip;
			}
			tooltip += QStringLiteral("\n") + QCoreApplication::translate(
				"MeetingUI",
				"Continuous stats sampling is off (enable in Settings)");
		}
	}
	const Availability reconnectEnum = _telemetrySummary.hasData
		? _telemetrySummary.reconnectVideoAvailability
		: Availability::Unknown;
	if (reconnectEnum == Availability::WarmingUp ||
		reconnectEnum == Availability::Timeout) {
		const QString reconnectVideo = QString::fromLatin1(
			livekit::telemetry::AvailabilityName(reconnectEnum));
		tooltip += QStringLiteral("\n") +
			QCoreApplication::translate("MeetingUI", "Video recovery: %1 (%2/%3 stable)")
				.arg(LocalizeTelemetryDisplayText(reconnectVideo),
					 QString::number(_telemetrySummary.reconnectVideoRecovered),
					 QString::number(_telemetrySummary.reconnectVideoExpected));
	}
	return tooltip;
}

void RoomTopBarWidget::mouseMoveEvent(QMouseEvent *e) {
	const QPoint pos = e->pos();
	HoverBtn next = HoverBtn::None;

	if (_closeRect.contains(pos)) next = HoverBtn::Close;
	else if (_maxRect.contains(pos)) next = HoverBtn::Max;
	else if (_minRect.contains(pos)) next = HoverBtn::Min;
	else if (_qualityRect.contains(pos)) next = HoverBtn::Quality;
#if COHAVORA_SHOW_CONSOLE_BUTTON
	else if (_simulateRect.contains(pos)) next = HoverBtn::Simulate;
	else if (_consoleRect.contains(pos)) next = HoverBtn::Console;
#endif
	else if (_layoutRect.contains(pos)) next = HoverBtn::Layout;

	if (!_meetingIdRect.isEmpty() && _meetingIdRect.contains(pos)) {
		setCursor(Qt::PointingHandCursor);
		setToolTip(QCoreApplication::translate("MeetingUI", "Click to copy meeting ID: %1").arg(_meetingId));
	} else if (next == HoverBtn::Quality) {
		setCursor(Qt::PointingHandCursor);
		setToolTip(buildQualityTooltipText());
	} else if (next != HoverBtn::None) {
		setCursor(Qt::PointingHandCursor);
		setToolTip(QString());
	} else {
		setCursor(Qt::ArrowCursor);
		setToolTip(QString());
	}

	if (next != _hoverBtn) {
		_hoverBtn = next;
		update();
	}
}

bool RoomTopBarWidget::isWindowDragArea(const QPoint &position) const {
	return rect().contains(position) &&
		!_qualityRect.contains(position) && !_meetingIdRect.contains(position) &&
		!_agentPillRect.contains(position) &&
		(_raisedHandsButton->isHidden() || !_raisedHandsButton->geometry().contains(position)) &&
		!_minRect.contains(position) && !_maxRect.contains(position) &&
		!_closeRect.contains(position) && !_consoleRect.contains(position) &&
#if COHAVORA_SHOW_CONSOLE_BUTTON
		!_simulateRect.contains(position) &&
#endif
		!_videoPageRect.contains(position) &&
		!_layoutRect.contains(position);
}

void RoomTopBarWidget::copyMeetingId() {
	if (_meetingId.isEmpty() || _meetingIdRect.isEmpty()) return;
	const QPointer<RoomTopBarWidget> self(this);
	QApplication::clipboard()->setText(_meetingId);
	if (!self) return;
	_copiedAnim = true;
	update();
	QTimer::singleShot(1800, this, [this] {
		_copiedAnim = false;
		update();
	});
}

void RoomTopBarWidget::mousePressEvent(QMouseEvent *e) {
	if (e->button() == Qt::LeftButton) {
		if (!_meetingIdRect.isEmpty() && _meetingIdRect.contains(e->pos())) {
			copyMeetingId();
			return;
		}
		if (_qualityRect.contains(e->pos())) {
			emit telemetryDetailsRequested();
		} else if (_minRect.contains(e->pos())) {
			_minStream.fire({});
		} else if (_maxRect.contains(e->pos())) {
			_maxStream.fire({});
		} else if (_closeRect.contains(e->pos())) {
			_closeStream.fire({});
#if COHAVORA_SHOW_CONSOLE_BUTTON
		} else if (_consoleRect.contains(e->pos())) {
			_consoleStream.fire({});
		} else if (_simulateRect.contains(e->pos())) {
			showSimulateScenarioMenu(mapToGlobal(QPoint(_simulateRect.left(), _simulateRect.bottom() + 4)));
#endif
		} else if (_layoutRect.contains(e->pos())) {
			emit layoutMenuRequested();
		} else {
			emit windowDragRequested();
			e->accept();
			return;
		}
	}
	Ui::RpWidget::mousePressEvent(e);
}

#if COHAVORA_SHOW_CONSOLE_BUTTON
void RoomTopBarWidget::showSimulateScenarioMenu(const QPoint &globalPos) {
	if (auto *existing = findChild<QMenu *>(QStringLiteral("topSimulateScenarioMenu"))) {
		existing->close();
	}
	auto *menu = new QMenu(this);
	menu->setObjectName(QStringLiteral("topSimulateScenarioMenu"));
	menu->installEventFilter(this);
	menu->setAttribute(Qt::WA_DeleteOnClose);
	AppTheme::styleMenu(
		*menu,
		AppTheme::effectiveTheme() == AppTheme::Theme::Dark
			? AppTheme::Tone::Dark
			: AppTheme::Tone::Light);

	QAction *header = menu->addAction(QCoreApplication::translate("MeetingUI", "Simulate Scenario"));
	header->setEnabled(false);
	menu->addSeparator();

	struct ScenarioEntry {
		QString name;
		livekit::SimulateScenarioType type;
	};

	const std::vector<ScenarioEntry> entries = {
		{ QCoreApplication::translate("MeetingUI", "Signal reconnect"), livekit::SimulateScenarioType::SignalReconnect },
		{ QCoreApplication::translate("MeetingUI", "Full reconnect"), livekit::SimulateScenarioType::FullReconnect },
		{ QCoreApplication::translate("MeetingUI", "Speaker update"), livekit::SimulateScenarioType::SpeakerUpdate },
		{ QCoreApplication::translate("MeetingUI", "Node failure"), livekit::SimulateScenarioType::NodeFailure },
		{ QCoreApplication::translate("MeetingUI", "Server migration"), livekit::SimulateScenarioType::Migration },
		{ QCoreApplication::translate("MeetingUI", "Server disconnect"), livekit::SimulateScenarioType::ServerLeave },
		{ QCoreApplication::translate("MeetingUI", "Switch ICE candidate"), livekit::SimulateScenarioType::SwitchCandidate },
		{ QCoreApplication::translate("MeetingUI", "Rotate E2EE key"), livekit::SimulateScenarioType::E2eeKeyRatchet },
		{ QCoreApplication::translate("MeetingUI", "Update participant name"), livekit::SimulateScenarioType::ParticipantName },
		{ QCoreApplication::translate("MeetingUI", "Update participant metadata"), livekit::SimulateScenarioType::ParticipantMetadata },
		{ QCoreApplication::translate("MeetingUI", "Clear simulation"), livekit::SimulateScenarioType::Clear }
	};

	for (const auto &entry : entries) {
		QAction *act = menu->addAction(entry.name);
		connect(act, &QAction::triggered, this, [this, type = entry.type] {
			_simulateScenarioStream.fire_copy(type);
		});
	}

	connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
	menu->popup(globalPos);
}
#else
void RoomTopBarWidget::showSimulateScenarioMenu(const QPoint &globalPos) {
	Q_UNUSED(globalPos);
}
#endif

void RoomTopBarWidget::leaveEventHook(QEvent *e) {
	_hoverBtn = HoverBtn::None;
	update();
	Ui::RpWidget::leaveEventHook(e);
}

// ----------------------------------------------------
// RoomBottomBarWidget implementation
// ----------------------------------------------------


} // namespace MeetingUI
