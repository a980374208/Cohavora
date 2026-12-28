// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/screen_share_toolbar_window.h"

#include "src/platform/share_overlay_support.h"
#include "src/platform/uia_window_cleanup.h"
#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"
#include "src/ui/share_popup_privacy.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QTimer>
#include <QtGui/QCursor>
#include <QtGui/QGuiApplication>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QScreen>
#include <QtGui/QWindow>
#include <QtCore/qglobal.h>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QtGui/QActionGroup>
#else
#include <QtWidgets/QActionGroup>
#endif
#include <QtWidgets/QFrame>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMenu>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStyle>
#include <QtWidgets/QToolButton>

#include <algorithm>

namespace MeetingUI {
namespace {

constexpr int kIdleCollapseDelayMs = 3500;
constexpr int kTopSnapThresholdPx = 24;

QString shareUiText(const char *source) {
    return QCoreApplication::translate("MeetingUI", source);
}

QString shareKeyboardControlHint() {
    return QCoreApplication::translate(
        "MeetingUI",
        "Floating screen share toolbar does not take focus while sharing; restore the main meeting window via the taskbar or Alt+Tab for full keyboard control.");
}

void syncToolTipAndAccessible(
        QWidget *widget,
        const QString &accessibleName,
        const QString &toolTip = {},
        const QString &accessibleDescription = {}) {
    if (!widget) return;
    if (!toolTip.isNull() && widget->toolTip() != toolTip) {
        widget->setToolTip(toolTip);
    }
    if (widget->accessibleName() != accessibleName) {
        widget->setAccessibleName(accessibleName);
    }
    if (!accessibleDescription.isNull() && widget->accessibleDescription() != accessibleDescription) {
        widget->setAccessibleDescription(accessibleDescription);
    }
}

QToolButton *makeToolbarButton(const char *objectName, QWidget *parent) {
    auto *btn = new QToolButton(parent);
    btn->setObjectName(QString::fromLatin1(objectName));
    btn->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    btn->setIconSize(QSize(18, 18));
    btn->setMinimumSize(50, 42);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setFocusPolicy(Qt::NoFocus);
    Style::setControlRole(*btn, Style::ControlRole::IconButton);
    Style::setSizeVariant(*btn, Style::SizeVariant::Compact);
    return btn;
}

QToolButton *makeChevronButton(const char *tooltip, QWidget *parent) {
    auto *btn = new QToolButton(parent);
    btn->setObjectName(QStringLiteral("screenShareDeviceChevron"));
    btn->setIcon(AppTheme::icon(AppTheme::Icon::ChevronDown));
    btn->setIconSize(QSize(12, 12));
    btn->setFixedSize(16, 40);
    btn->setToolTip(QCoreApplication::translate("MeetingUI", tooltip));
    btn->setAccessibleName(btn->toolTip());
    btn->setCursor(Qt::PointingHandCursor);
    btn->setFocusPolicy(Qt::NoFocus);
    Style::setControlRole(*btn, Style::ControlRole::IconButton);
    Style::setSizeVariant(*btn, Style::SizeVariant::Compact);
    return btn;
}

class ShareToolbarCapsuleFrame final : public QFrame {
public:
    explicit ShareToolbarCapsuleFrame(QWidget *parent = nullptr) : QFrame(parent) {
        Style::setSurfaceRole(*this, Style::SurfaceRole::Toolbar);
        setAttribute(Qt::WA_NoSystemBackground, true);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto gp = Style::resolveGlassPalette();
        const qreal radius = property("collapsed").toBool() ? 14.0 : 12.0;
        Style::Primitives::drawGlassSurface(
            p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius,
            gp.popup, gp.border, gp.highlightInner);
    }
};

class ShareStatusPillFrame final : public QFrame {
public:
    explicit ShareStatusPillFrame(QWidget *parent = nullptr) : QFrame(parent) {
        Style::setSurfaceRole(*this, Style::SurfaceRole::Card);
        setAttribute(Qt::WA_NoSystemBackground, true);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const bool paused = property("paused").toBool();
        const QColor border = paused
            ? AppTheme::color(AppTheme::ColorRole::Warning)
            : AppTheme::color(AppTheme::ColorRole::Border);
        QColor fill = AppTheme::color(AppTheme::ColorRole::SurfaceAlt);
        fill.setAlpha(200);
        Style::Primitives::drawGlassSurface(
            p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10.0, fill, border);
    }
};

QPixmap makeStatusDotPixmap(qreal dpr, bool paused) {
    const qreal scale = std::max<qreal>(1.0, dpr);
    QPixmap pm(qRound(8 * scale), qRound(8 * scale));
    pm.setDevicePixelRatio(scale);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(AppTheme::color(paused ? AppTheme::ColorRole::Warning : AppTheme::ColorRole::Success));
    p.drawEllipse(QRectF(0.5, 0.5, 7.0, 7.0));
    p.end();
    return pm;
}

} // namespace

ScreenShareToolbarWindow::ScreenShareToolbarWindow(QWidget *parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint) {
    setObjectName(QStringLiteral("screenShareToolbarWindow"));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    AppTheme::markStyleMigrated(*this);
    Style::setSurfaceRole(*this, Style::SurfaceRole::ContentTransparent);
    _canDockTopEdge = Platform::QueryShareOverlayCapabilities().topEdgeFloatingDock;

    buildUi();

    _elapsedTimer = new QTimer(this);
    _elapsedTimer->setInterval(1000);
    connect(_elapsedTimer, &QTimer::timeout, this, &ScreenShareToolbarWindow::refreshElapsedTime);

    _idleCollapseTimer = new QTimer(this);
    _idleCollapseTimer->setSingleShot(true);
    _idleCollapseTimer->setInterval(kIdleCollapseDelayMs);
    connect(_idleCollapseTimer, &QTimer::timeout, this, [this] {
        if (!_autoCollapseEnabled || _pinned || _paused || _menuOpen || _dragging || !_canDockTopEdge) {
            return;
        }
        if (underMouse() || frameGeometry().adjusted(-8, -8, 8, 12).contains(QCursor::pos())) {
            _idleCollapseTimer->start();
            return;
        }
        setCollapsedState(true);
    });

    AppTheme::observeChanges(*this, [this] { refreshTheme(); });
    refreshTheme();
    refreshStatusUi();
    refreshControlsUi();
}

ScreenShareToolbarWindow::~ScreenShareToolbarWindow() {
	MeetingUI::Platform::DisconnectUiaForWidgetTree(this);
}

void ScreenShareToolbarWindow::buildUi() {
    auto *outer = new QHBoxLayout(this);
    outer->setContentsMargins(6, 4, 6, 8);
    outer->setSpacing(0);

    _capsule = new ShareToolbarCapsuleFrame(this);
    _capsule->setObjectName(QStringLiteral("screenShareToolbarCapsule"));
    outer->addWidget(_capsule);

    _capsuleLayout = new QHBoxLayout(_capsule);
    _capsuleLayout->setContentsMargins(10, 6, 10, 6);
    _capsuleLayout->setSpacing(6);

    _statusPill = new ShareStatusPillFrame(_capsule);
    _statusPill->setObjectName(QStringLiteral("screenShareStatusPill"));
    auto *pillLayout = new QHBoxLayout(_statusPill);
    pillLayout->setContentsMargins(8, 4, 8, 4);
    pillLayout->setSpacing(6);

    _statusDot = new QLabel(_statusPill);
    _statusDot->setObjectName(QStringLiteral("screenShareStatusDot"));
    _statusDot->setFixedSize(8, 8);
    pillLayout->addWidget(_statusDot);

    _encryptIcon = new QLabel(_statusPill);
    _encryptIcon->setObjectName(QStringLiteral("screenShareEncryptIcon"));
    _encryptIcon->setFixedSize(14, 14);
    _encryptIcon->setVisible(false);
    pillLayout->addWidget(_encryptIcon);

    _statusLabel = new QLabel(_statusPill);
    _statusLabel->setObjectName(QStringLiteral("screenShareStatusLabel"));
    Style::setTypographyRole(*_statusLabel, Style::TypographyRole::Caption);
    pillLayout->addWidget(_statusLabel);

    _elapsedLabel = new QLabel(_statusPill);
    _elapsedLabel->setObjectName(QStringLiteral("screenShareElapsedLabel"));
    Style::setTypographyRole(*_elapsedLabel, Style::TypographyRole::Caption);
    Style::setSemanticState(*_elapsedLabel, Style::SemanticState::Muted);
    pillLayout->addWidget(_elapsedLabel);

    _collapsedChevron = new QLabel(_statusPill);
    _collapsedChevron->setFixedSize(12, 12);
    _collapsedChevron->setVisible(false);
    pillLayout->addWidget(_collapsedChevron);

    _capsuleLayout->addWidget(_statusPill);

    _expandedControls = new QWidget(_capsule);
    auto *ctrlLayout = new QHBoxLayout(_expandedControls);
    ctrlLayout->setContentsMargins(0, 0, 0, 0);
    ctrlLayout->setSpacing(2);

    _audioButton = makeToolbarButton("shareToolbarAudio", _expandedControls);
    connect(_audioButton, &QToolButton::clicked, this, &ScreenShareToolbarWindow::audioToggleRequested);
    ctrlLayout->addWidget(_audioButton);

    _audioChevron = makeChevronButton("Select microphone or speaker", _expandedControls);
    connect(_audioChevron, &QToolButton::clicked, this, [this] {
        if (_audioChevron) {
            emit audioDeviceMenuRequested(_audioChevron->mapToGlobal(QPoint(0, _audioChevron->height())));
        }
    });
    ctrlLayout->addWidget(_audioChevron);

    _videoButton = makeToolbarButton("shareToolbarVideo", _expandedControls);
    connect(_videoButton, &QToolButton::clicked, this, &ScreenShareToolbarWindow::videoToggleRequested);
    ctrlLayout->addWidget(_videoButton);

    _videoChevron = makeChevronButton("Select camera", _expandedControls);
    connect(_videoChevron, &QToolButton::clicked, this, [this] {
        if (_videoChevron) {
            emit videoDeviceMenuRequested(_videoChevron->mapToGlobal(QPoint(0, _videoChevron->height())));
        }
    });
    ctrlLayout->addWidget(_videoChevron);

    _pauseButton = makeToolbarButton("shareToolbarPause", _expandedControls);
    connect(_pauseButton, &QToolButton::clicked, this, [this] {
        emit pauseToggled(!_paused);
    });
    ctrlLayout->addWidget(_pauseButton);

    _switchButton = makeToolbarButton("shareToolbarSwitch", _expandedControls);
    connect(_switchButton, &QToolButton::clicked, this, &ScreenShareToolbarWindow::switchShareRequested);
    ctrlLayout->addWidget(_switchButton);

    _annotateButton = makeToolbarButton("shareToolbarAnnotate", _expandedControls);
    _annotateButton->setCheckable(true);
    connect(_annotateButton, &QToolButton::clicked, this, [this](bool checked) {
        emit annotateToggled(checked);
    });
    ctrlLayout->addWidget(_annotateButton);

    _participantsButton = makeToolbarButton("shareToolbarParticipants", _expandedControls);
    _participantsButton->setCheckable(true);
    connect(_participantsButton, &QToolButton::clicked, this, &ScreenShareToolbarWindow::participantsRequested);
    ctrlLayout->addWidget(_participantsButton);

    _chatButton = makeToolbarButton("shareToolbarChat", _expandedControls);
    _chatButton->setCheckable(true);
    connect(_chatButton, &QToolButton::clicked, this, &ScreenShareToolbarWindow::chatRequested);
    ctrlLayout->addWidget(_chatButton);

    _moreButton = makeToolbarButton("shareToolbarMore", _expandedControls);
    connect(_moreButton, &QToolButton::clicked, this, &ScreenShareToolbarWindow::showMoreMenu);
    ctrlLayout->addWidget(_moreButton);

    _pinButton = makeToolbarButton("shareToolbarPin", _expandedControls);
    _pinButton->setCheckable(true);
    connect(_pinButton, &QToolButton::clicked, this, [this](bool checked) {
        _pinned = checked;
        if (_pinned) cancelIdleCollapse();
        else scheduleIdleCollapse();
        refreshControlsUi();
    });
    ctrlLayout->addWidget(_pinButton);

    ctrlLayout->addSpacing(4);

    _stopButton = new QPushButton(shareUiText("End Share"), _expandedControls);
    _stopButton->setObjectName(QStringLiteral("screenShareStopButton"));
    Style::setControlRole(*_stopButton, Style::ControlRole::Danger);
    Style::setSizeVariant(*_stopButton, Style::SizeVariant::Compact);
    _stopButton->setCursor(Qt::PointingHandCursor);
    _stopButton->setFocusPolicy(Qt::NoFocus);
    connect(_stopButton, &QPushButton::clicked, this, &ScreenShareToolbarWindow::stopShareRequested);
    ctrlLayout->addWidget(_stopButton);

    _capsuleLayout->addWidget(_expandedControls);
}

void ScreenShareToolbarWindow::resetElapsedTimer() {
    _shareClock.restart();
    refreshElapsedTime();
}

void ScreenShareToolbarWindow::setTargetScreen(QScreen *screen) {
    const bool screenChanged = (_targetScreen != screen);
    _targetScreen = screen;
    if (screenChanged && !_customPosition) {
        updatePositionForScreen(true);
    } else if (screenChanged) {
        updatePositionForScreen(false);
    }
}

void ScreenShareToolbarWindow::setExcludeFromCapture(bool exclude) {
    _excludeFromCapture = exclude;
    if (internalWinId() != 0 || isVisible()) {
        Platform::SetWindowExcludeFromCapture(winId(), _excludeFromCapture);
    }
}

void ScreenShareToolbarWindow::setAutoCollapseEnabled(bool enabled) {
    _autoCollapseEnabled = enabled;
    if (!_autoCollapseEnabled) {
        cancelIdleCollapse();
        if (_collapsed) setCollapsedState(false);
    } else {
        scheduleIdleCollapse();
    }
}

void ScreenShareToolbarWindow::setPaused(bool paused) {
    if (_paused == paused) return;
    _paused = paused;
    if (_paused) {
        cancelIdleCollapse();
        if (_collapsed) setCollapsedState(false);
    } else {
        scheduleIdleCollapse();
    }
    repolishCapsule();
    refreshStatusUi();
    refreshControlsUi();
}

void ScreenShareToolbarWindow::setSwitchingSource(bool switching) {
    if (_switching == switching) return;
    _switching = switching;
    refreshStatusUi();
    refreshControlsUi();
}

void ScreenShareToolbarWindow::setAudioState(bool muted, bool available) {
    _audioMuted = muted;
    _audioAvailable = available;
    refreshControlsUi();
}

void ScreenShareToolbarWindow::setVideoState(bool enabled, bool available) {
    _videoEnabled = enabled;
    _videoAvailable = available;
    refreshControlsUi();
}

void ScreenShareToolbarWindow::setEncrypted(bool encrypted) {
    if (_encrypted == encrypted) return;
    _encrypted = encrypted;
    refreshStatusUi();
}

void ScreenShareToolbarWindow::setAnnotationAvailable(bool available) {
    _annotationAvailable = available;
    refreshControlsUi();
}

void ScreenShareToolbarWindow::setAnnotationActive(bool active) {
    _annotationActive = active;
    refreshControlsUi();
}

void ScreenShareToolbarWindow::setRemoteControlActive(bool active, const QString &status) {
    _remoteControlActive = active;
    _remoteControlStatus = status;
    refreshStatusUi();
    refreshControlsUi();
}

void ScreenShareToolbarWindow::setParticipantCount(int count) {
    _participantCount = std::max(0, count);
    refreshControlsUi();
}

void ScreenShareToolbarWindow::setRaisedHandCount(int count) {
    if (_raisedHandCount == count) return;
    _raisedHandCount = count;
    refreshControlsUi();
}

void ScreenShareToolbarWindow::setChatUnreadCount(int count) {
    _chatUnreadCount = std::max(0, count);
    refreshControlsUi();
}

void ScreenShareToolbarWindow::setActiveSidebar(int sidebarId) {
    _activeSidebar = sidebarId;
    refreshControlsUi();
}

void ScreenShareToolbarWindow::setSystemAudioState(bool available, bool active, bool muted, const QString &outputName) {
    _systemAudioAvailable = available;
    _systemAudioActive = active;
    _systemAudioMuted = muted;
    _systemAudioName = outputName;
}

void ScreenShareToolbarWindow::setFloatingVideoVisible(bool visible) {
    _floatingVideoVisible = visible;
}

void ScreenShareToolbarWindow::setFloatingVideoMode(OpenMeeting::ScreenShareFloatingVideoMode mode) {
    _floatingVideoMode = mode;
}

QRect ScreenShareToolbarWindow::occupiedScreenGeometry() const {
    return isVisible() ? geometry() : QRect();
}

void ScreenShareToolbarWindow::expandNow() {
    cancelIdleCollapse();
    if (_collapsed) setCollapsedState(false);
    scheduleIdleCollapse();
}

void ScreenShareToolbarWindow::collapseNow() {
    if (_autoCollapseEnabled && !_pinned && !_paused && !_menuOpen && _canDockTopEdge) {
        setCollapsedState(true);
    }
}

void ScreenShareToolbarWindow::setCollapsedState(bool collapsed) {
    if (_collapsed == collapsed) return;
    const QPoint prevCenter(frameGeometry().center().x(), frameGeometry().top());
    _collapsed = collapsed;
    if (_expandedControls) {
        _expandedControls->setVisible(!collapsed);
    }
    if (_collapsedChevron) {
        _collapsedChevron->setVisible(collapsed);
    }
    repolishCapsule();
    adjustSize();
    if (isVisible()) {
        QScreen *screen = _targetScreen ? _targetScreen.data() : QGuiApplication::screenAt(prevCenter);
        if (!screen) screen = QGuiApplication::primaryScreen();
        if (screen) {
            const QRect bounds = screen->geometry();
            const int x = std::clamp(prevCenter.x() - width() / 2,
                bounds.left(), std::max(bounds.left(), bounds.right() - width() + 1));
            const int y = collapsed
                ? bounds.top()
                : (_customPosition ? std::clamp(prevCenter.y(), bounds.top(), std::max(bounds.top(), bounds.bottom() - height() + 1))
                                   : bounds.top() + 8);
            move(x, y);
        }
        emit geometryChanged(geometry());
    }
}

void ScreenShareToolbarWindow::repolishCapsule() {
    if (_capsule) {
        _capsule->setProperty("collapsed", _collapsed);
        _capsule->style()->unpolish(_capsule);
        _capsule->style()->polish(_capsule);
    }
    if (_statusPill) {
        _statusPill->setProperty("paused", _paused);
        _statusPill->style()->unpolish(_statusPill);
        _statusPill->style()->polish(_statusPill);
    }
    if (_statusDot) {
        _statusDot->setProperty("paused", _paused);
        _statusDot->setPixmap(makeStatusDotPixmap(_statusDot->devicePixelRatioF(), _paused));
        _statusDot->update();
    }
}

void ScreenShareToolbarWindow::refreshStatusUi() {
    const QString toolbarName = shareUiText("Screen Share Controls");
    const QString keyboardHint = shareKeyboardControlHint();
    syncToolTipAndAccessible(this, toolbarName, QString(), keyboardHint);
    syncToolTipAndAccessible(_capsule, toolbarName, QString(), keyboardHint);

    if (_statusLabel) {
        if (_switching) {
            _statusLabel->setText(shareUiText("Switching..."));
        } else if (_paused) {
            _statusLabel->setText(shareUiText("Sharing Paused"));
        } else {
            _statusLabel->setText(shareUiText("You are sharing"));
        }
        syncToolTipAndAccessible(_statusPill, _statusLabel->text(), QString(), keyboardHint);
    }
    if (_encryptIcon) {
        _encryptIcon->setVisible(_encrypted);
        if (_encrypted) {
            const QString encText = shareUiText("End-to-end encrypted");
            _encryptIcon->setPixmap(AppTheme::icon(AppTheme::Icon::Shield).pixmap(14, 14));
            syncToolTipAndAccessible(_encryptIcon, encText, encText);
        } else {
            syncToolTipAndAccessible(_encryptIcon, QString(), QStringLiteral(""));
        }
    }
}

void ScreenShareToolbarWindow::refreshElapsedTime() {
    if (_elapsedLabel) {
        if (!_shareClock.isValid()) {
            _elapsedLabel->setText(QStringLiteral("00:00"));
        } else {
            const qint64 secs = _shareClock.elapsed() / 1000;
            const qint64 h = secs / 3600;
            const qint64 m = (secs % 3600) / 60;
            const qint64 s = secs % 60;
            _elapsedLabel->setText(h > 0
                ? QStringLiteral("%1:%2:%3")
                    .arg(h)
                    .arg(m, 2, 10, QLatin1Char('0'))
                    .arg(s, 2, 10, QLatin1Char('0'))
                : QStringLiteral("%1:%2")
                    .arg(m, 2, 10, QLatin1Char('0'))
                    .arg(s, 2, 10, QLatin1Char('0')));
        }
    }
}

void ScreenShareToolbarWindow::refreshControlsUi() {
    const QString keyboardHint = shareKeyboardControlHint();

    if (_audioButton) {
        _audioButton->setEnabled(_audioAvailable);
        _audioButton->setIcon(AppTheme::icon(
            _audioMuted ? AppTheme::Icon::MicrophoneOff : AppTheme::Icon::Microphone,
            _audioMuted ? AppTheme::ColorRole::Danger : AppTheme::ColorRole::Text));
        const QString audioLabel = _audioMuted ? shareUiText("Unmute") : shareUiText("Mute");
        _audioButton->setText(audioLabel);
        syncToolTipAndAccessible(_audioButton, audioLabel, audioLabel);
        _audioButton->setProperty("dangerState", _audioMuted);
        _audioButton->style()->unpolish(_audioButton);
        _audioButton->style()->polish(_audioButton);
    }
    if (_audioChevron) {
        _audioChevron->setEnabled(_audioAvailable);
        const QString audioDeviceTip = shareUiText("Select microphone or speaker");
        syncToolTipAndAccessible(_audioChevron, audioDeviceTip, audioDeviceTip);
    }

    if (_videoButton) {
        _videoButton->setEnabled(_videoAvailable);
        _videoButton->setIcon(AppTheme::icon(
            _videoEnabled ? AppTheme::Icon::Video : AppTheme::Icon::VideoOff,
            _videoEnabled ? AppTheme::ColorRole::Text : AppTheme::ColorRole::Danger));
        const QString videoLabel = _videoEnabled ? shareUiText("Stop Video") : shareUiText("Start Video");
        _videoButton->setText(videoLabel);
        syncToolTipAndAccessible(_videoButton, videoLabel, videoLabel);
    }
    if (_videoChevron) {
        _videoChevron->setEnabled(_videoAvailable);
        const QString videoDeviceTip = shareUiText("Select camera");
        syncToolTipAndAccessible(_videoChevron, videoDeviceTip, videoDeviceTip);
    }

    if (_pauseButton) {
        _pauseButton->setEnabled(!_switching);
        _pauseButton->setIcon(AppTheme::icon(
            _paused ? AppTheme::Icon::Play : AppTheme::Icon::Pause));
        const QString pauseLabel = _paused ? shareUiText("Resume") : shareUiText("Pause");
        const QString pauseDesc = _paused ? shareUiText("Resume screen sharing") : shareUiText("Pause screen sharing");
        _pauseButton->setText(pauseLabel);
        _pauseButton->setChecked(_paused);
        syncToolTipAndAccessible(_pauseButton, pauseLabel, pauseDesc, pauseDesc);
    }

    if (_switchButton) {
        _switchButton->setEnabled(!_switching);
        _switchButton->setIcon(AppTheme::icon(AppTheme::Icon::SwitchScreen));
        const QString switchLabel = shareUiText("New Share");
        _switchButton->setText(switchLabel);
        syncToolTipAndAccessible(_switchButton, switchLabel, switchLabel);
    }

    if (_annotateButton) {
        _annotateButton->setVisible(_annotationAvailable || _annotationActive);
        _annotateButton->setChecked(_annotationActive);
        _annotateButton->setIcon(AppTheme::icon(AppTheme::Icon::Annotate,
            _annotationActive ? AppTheme::ColorRole::Accent : AppTheme::ColorRole::Text));
        const QString annotateLabel = shareUiText("Annotate");
        const QString annotateDesc = shareUiText("Annotate the shared screen");
        _annotateButton->setText(annotateLabel);
        syncToolTipAndAccessible(_annotateButton, annotateLabel, annotateDesc, annotateDesc);
    }

    if (_participantsButton) {
        _participantsButton->setChecked(_activeSidebar == 1);
        _participantsButton->setIcon(AppTheme::icon(AppTheme::Icon::Details));
        const QString participantsLabel = _raisedHandCount > 0
            ? QCoreApplication::translate("MeetingUI", "Hands raised: %1").arg(_raisedHandCount)
            : _participantCount > 0
            ? QStringLiteral("%1 (%2)").arg(shareUiText("Participants")).arg(_participantCount)
            : shareUiText("Participants");
        _participantsButton->setText(participantsLabel);
        syncToolTipAndAccessible(_participantsButton, participantsLabel, participantsLabel);
    }

    if (_chatButton) {
        _chatButton->setChecked(_activeSidebar == 2);
        _chatButton->setIcon(AppTheme::icon(AppTheme::Icon::ChatMode));
        const QString chatLabel = _chatUnreadCount > 0
            ? QStringLiteral("%1 (%2)").arg(shareUiText("Chat")).arg(_chatUnreadCount)
            : shareUiText("Chat");
        _chatButton->setText(chatLabel);
        syncToolTipAndAccessible(_chatButton, chatLabel, chatLabel);
    }

    if (_moreButton) {
        _moreButton->setIcon(AppTheme::icon(AppTheme::Icon::MoreHorizontal));
        const QString moreLabel = shareUiText("More");
        _moreButton->setText(moreLabel);
        syncToolTipAndAccessible(_moreButton, moreLabel, moreLabel);
    }

    if (_pinButton) {
        _pinButton->setVisible(_canDockTopEdge);
        _pinButton->setChecked(_pinned);
        _pinButton->setIcon(AppTheme::icon(AppTheme::Icon::Pin,
            _pinned ? AppTheme::ColorRole::Accent : AppTheme::ColorRole::Text));
        const QString pinLabel = _pinned ? shareUiText("Pinned") : shareUiText("Pin");
        const QString pinDesc = shareUiText("Auto-collapse floating toolbar when idle");
        _pinButton->setText(pinLabel);
        syncToolTipAndAccessible(_pinButton, pinLabel, pinLabel, pinDesc);
    }

    if (_stopButton) {
        const QString stopLabel = shareUiText("End Share");
        _stopButton->setText(stopLabel);
        syncToolTipAndAccessible(_stopButton, stopLabel, stopLabel, keyboardHint);
    }
    if (_collapsedChevron) {
        _collapsedChevron->setPixmap(AppTheme::icon(AppTheme::Icon::ChevronDown).pixmap(12, 12));
        syncToolTipAndAccessible(_collapsedChevron, shareUiText("Screen Share Controls"));
    }

    adjustSize();
    if (isVisible()) {
        updatePositionForScreen(false);
    }
}

void ScreenShareToolbarWindow::refreshTheme() {
    repolishCapsule();
    refreshStatusUi();
    refreshControlsUi();
}

void ScreenShareToolbarWindow::showMoreMenu() {
    if (!_moreButton) return;
    _menuOpen = true;
    cancelIdleCollapse();

    auto *menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("screenShareToolbarMoreMenu"));
    AppTheme::styleMenu(*menu,
        AppTheme::effectiveTheme() == AppTheme::Theme::Dark
            ? AppTheme::Tone::Dark
            : AppTheme::Tone::Light);
    connect(menu, &QObject::destroyed, this, [this] {
        _menuOpen = false;
        scheduleIdleCollapse();
    });
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);

    auto *copilotAction = menu->addAction(
        AppTheme::icon(AppTheme::Icon::Sparkle),
        shareUiText("AI Copilot"));
    copilotAction->setCheckable(true);
    copilotAction->setChecked(_activeSidebar == 3);
    connect(copilotAction, &QAction::triggered, this, &ScreenShareToolbarWindow::copilotRequested);

    if (_systemAudioAvailable) {
        const QString label = _systemAudioActive
            ? (_systemAudioName.isEmpty()
                ? shareUiText("System Audio Settings...")
                : QStringLiteral("%1 (%2)").arg(shareUiText("System Audio"), _systemAudioName))
            : shareUiText("Share Computer Sound...");
        auto *audioAction = menu->addAction(AppTheme::icon(AppTheme::Icon::Audio), label);
        connect(audioAction, &QAction::triggered, this, &ScreenShareToolbarWindow::systemAudioRequested);
    }

    auto *qualityAction = menu->addAction(
        AppTheme::icon(AppTheme::Icon::Settings),
        shareUiText("Screen Share Quality..."));
    connect(qualityAction, &QAction::triggered, this, &ScreenShareToolbarWindow::shareQualityRequested);

    auto *speakerMenuAction = menu->addAction(
        AppTheme::icon(AppTheme::Icon::Audio),
        shareUiText("Select Speaker..."));
    connect(speakerMenuAction, &QAction::triggered, this, [this] {
        if (_moreButton) {
            emit speakerDeviceMenuRequested(_moreButton->mapToGlobal(QPoint(0, _moreButton->height())));
        }
    });

    if (_remoteControlActive) {
        menu->addSeparator();
        auto *rcAction = menu->addAction(
            AppTheme::icon(AppTheme::Icon::Stop, AppTheme::ColorRole::Danger),
            _remoteControlStatus.isEmpty()
                ? shareUiText("Stop Remote Control")
                : QStringLiteral("%1 (%2)").arg(shareUiText("Stop Remote Control"), _remoteControlStatus));
        connect(rcAction, &QAction::triggered, this, &ScreenShareToolbarWindow::stopRemoteControlRequested);
    }

    menu->addSeparator();
    auto *videoMenu = menu->addMenu(shareUiText("Floating Video Window"));
    auto *videoGroup = new QActionGroup(videoMenu);
    const auto addVideoMode = [&](const QString &label, OpenMeeting::ScreenShareFloatingVideoMode mode) {
        auto *act = videoMenu->addAction(label);
        act->setCheckable(true);
        act->setChecked(_floatingVideoVisible && _floatingVideoMode == mode);
        videoGroup->addAction(act);
        connect(act, &QAction::triggered, this, [this, mode] {
            emit floatingVideoModeSelected(mode);
        });
    };
    addVideoMode(shareUiText("Thumbnail Strip"), OpenMeeting::ScreenShareFloatingVideoMode::ThumbnailStrip);
    addVideoMode(shareUiText("Active Speaker Only"), OpenMeeting::ScreenShareFloatingVideoMode::ActiveSpeaker);
    addVideoMode(shareUiText("Hidden"), OpenMeeting::ScreenShareFloatingVideoMode::Hidden);

    menu->addSeparator();
    auto *restoreAction = menu->addAction(
        AppTheme::icon(AppTheme::Icon::RestoreWindow),
        shareUiText("Restore Main Window"));
    connect(restoreAction, &QAction::triggered, this, &ScreenShareToolbarWindow::restoreMainWindowRequested);

    auto *settingsAction = menu->addAction(
        AppTheme::icon(AppTheme::Icon::Settings),
        shareUiText("Screen Share Display Settings..."));
    connect(settingsAction, &QAction::triggered, this, &ScreenShareToolbarWindow::openShareSettingsRequested);

    if (!prepareSharePopup(*menu, _excludeFromCapture)) {
        menu->deleteLater();
        return;
    }
    menu->popup(_moreButton->mapToGlobal(QPoint(0, _moreButton->height())));
}

void ScreenShareToolbarWindow::scheduleIdleCollapse() {
    if (!_idleCollapseTimer) return;
    if (_autoCollapseEnabled && !_pinned && !_paused && !_menuOpen && !_dragging && _canDockTopEdge && isVisible()) {
        _idleCollapseTimer->start();
    } else {
        _idleCollapseTimer->stop();
    }
}

void ScreenShareToolbarWindow::cancelIdleCollapse() {
    if (_idleCollapseTimer) _idleCollapseTimer->stop();
}

void ScreenShareToolbarWindow::updatePositionForScreen(bool forceRecenter) {
    QScreen *screen = _targetScreen ? _targetScreen.data() : QGuiApplication::screenAt(frameGeometry().center());
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return;

    const QRect bounds = screen->geometry();
    if (forceRecenter || (!_customPosition && pos().isNull())) {
        const int x = bounds.left() + (bounds.width() - width()) / 2;
        const int y = _collapsed ? bounds.top() : (bounds.top() + 8);
        move(x, y);
        return;
    }

    const int clampedX = std::clamp(x(), bounds.left(), std::max(bounds.left(), bounds.right() - width() + 1));
    const int clampedY = std::clamp(y(), bounds.top(), std::max(bounds.top(), bounds.bottom() - height() + 1));
    if (clampedX != x() || clampedY != y()) {
        move(clampedX, clampedY);
    }
}

void ScreenShareToolbarWindow::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    Platform::ApplyFloatingOverlayWindowStyle(winId(), /*noActivate=*/true, /*topMost=*/true);
    Platform::SetWindowExcludeFromCapture(winId(), _excludeFromCapture);
    if (_elapsedTimer && !_elapsedTimer->isActive()) {
        if (!_shareClock.isValid()) _shareClock.start();
        refreshElapsedTime();
        _elapsedTimer->start();
    }
    updatePositionForScreen(!_customPosition);
    emit geometryChanged(geometry());
    scheduleIdleCollapse();
}

void ScreenShareToolbarWindow::hideEvent(QHideEvent *event) {
    cancelIdleCollapse();
    if (_elapsedTimer) _elapsedTimer->stop();
    QWidget::hideEvent(event);
    emit geometryChanged(QRect());
}

void ScreenShareToolbarWindow::moveEvent(QMoveEvent *event) {
    QWidget::moveEvent(event);
    if (isVisible()) {
        emit geometryChanged(geometry());
    }
}

void ScreenShareToolbarWindow::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    if (isVisible()) {
        emit geometryChanged(geometry());
    }
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
void ScreenShareToolbarWindow::enterEvent(QEnterEvent *event) {
#else
void ScreenShareToolbarWindow::enterEvent(QEvent *event) {
#endif
    QWidget::enterEvent(event);
    cancelIdleCollapse();
    if (_collapsed) {
        setCollapsedState(false);
    }
}

void ScreenShareToolbarWindow::leaveEvent(QEvent *event) {
    QWidget::leaveEvent(event);
    scheduleIdleCollapse();
}

void ScreenShareToolbarWindow::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event && event->type() == QEvent::LanguageChange) {
        refreshStatusUi();
        refreshControlsUi();
    }
}

void ScreenShareToolbarWindow::mousePressEvent(QMouseEvent *event) {
    if (event && event->button() == Qt::LeftButton) {
        if (_collapsed) {
            expandNow();
            event->accept();
            return;
        }
        _dragging = true;
        _dragStartGlobal = event->globalPos();
        _dragStartPos = pos();
        cancelIdleCollapse();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void ScreenShareToolbarWindow::mouseMoveEvent(QMouseEvent *event) {
    if (_dragging && event) {
        const QPoint delta = event->globalPos() - _dragStartGlobal;
        if (delta.manhattanLength() > 4) {
            _customPosition = true;
            if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"), Qt::CaseInsensitive)) {
                if (QWindow *win = windowHandle(); win && win->startSystemMove()) {
                    _dragging = false;
                    event->accept();
                    return;
                }
            }
            move(_dragStartPos + delta);
        }
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void ScreenShareToolbarWindow::mouseReleaseEvent(QMouseEvent *event) {
    if (_dragging && event && event->button() == Qt::LeftButton) {
        _dragging = false;
        if (_canDockTopEdge) {
            if (QScreen *screen = QGuiApplication::screenAt(frameGeometry().center())) {
                const int topY = screen->geometry().top();
                if (std::abs(y() - topY) <= kTopSnapThresholdPx) {
                    move(x(), topY + 8);
                    _customPosition = false;
                }
            }
        }
        scheduleIdleCollapse();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

} // namespace MeetingUI
