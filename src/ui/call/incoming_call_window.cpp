// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/call/incoming_call_window.h"

#include "src/ui/app_theme.h"
#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/frameless_dialog_frame.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QEasingCurve>
#include <QtCore/QTimer>
#include <QtCore/QVariantAnimation>
#include <QtGui/QGuiApplication>
#include <QtGui/QHideEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QPainter>
#include <QtGui/QScreen>

#include <algorithm>
#include <cmath>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QApplication>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>

#include <utility>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

class WaylandRevealVeil final : public QWidget {
public:
    explicit WaylandRevealVeil(QWidget *parent = nullptr)
        : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
    }

    void setOpacity(double opacity) {
        _opacity = std::clamp(opacity, 0.0, 1.0);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        if (_opacity <= 0.001) return;
        QPainter p(this);
        QColor fill = Theme::color(Theme::ColorRole::Surface);
        fill.setAlphaF(_opacity);
        p.fillRect(rect(), fill);
    }

private:
    double _opacity = 0.0;
};

} // namespace

IncomingCallWindow::IncomingCallWindow(QWidget *parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("IncomingCallWindow"));
    setWindowTitle(QCoreApplication::translate("MeetingUI", "Incoming Call"));
    const bool isWayland = QGuiApplication::platformName().contains(QStringLiteral("wayland"), Qt::CaseInsensitive);
    Qt::WindowFlags flags = Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint;
    if (!isWayland) {
        flags |= Qt::Tool | Qt::WindowDoesNotAcceptFocus;
    }
    setWindowFlags(flags);
    setAttribute(Qt::WA_ShowWithoutActivating, !isWayland);
    setFixedSize(360, 146);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);
    _rootLayout = root;

    auto *topRow = new QHBoxLayout();
    topRow->setSpacing(12);
    _avatarLabel = new QLabel(this);
    _avatarLabel->setFixedSize(48, 48);
    topRow->addWidget(_avatarLabel);

    auto *infoCol = new QVBoxLayout();
    infoCol->setSpacing(3);
    _callerLabel = new QLabel(this);
    QFont nameFont = _callerLabel->font();
    nameFont.setPixelSize(15);
    nameFont.setBold(true);
    _callerLabel->setFont(nameFont);
    infoCol->addWidget(_callerLabel);

    _subtitleLabel = new QLabel(this);
    QFont subFont = _subtitleLabel->font();
    subFont.setPixelSize(12);
    _subtitleLabel->setFont(subFont);
    infoCol->addWidget(_subtitleLabel);

    _countdownLabel = new QLabel(this);
    QFont cdFont = _countdownLabel->font();
    cdFont.setPixelSize(11);
    _countdownLabel->setFont(cdFont);
    infoCol->addWidget(_countdownLabel);

    topRow->addLayout(infoCol, 1);
    root->addLayout(topRow);

    auto *btnRow = new QHBoxLayout();
    btnRow->setSpacing(10);
    _rejectBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Decline"), this);
    _rejectBtn->setCursor(Qt::PointingHandCursor);
    _rejectBtn->setFixedHeight(34);
    connect(_rejectBtn, &QPushButton::clicked, this, &IncomingCallWindow::rejectClicked);
    btnRow->addWidget(_rejectBtn, 1);

    _acceptBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Accept"), this);
    _acceptBtn->setCursor(Qt::PointingHandCursor);
    _acceptBtn->setFixedHeight(34);
    connect(_acceptBtn, &QPushButton::clicked, this, &IncomingCallWindow::acceptClicked);
    btnRow->addWidget(_acceptBtn, 1);
    root->addLayout(btnRow);

    FramelessDialogFrameOptions frameOptions;
    frameOptions.radius = 12;
    frameOptions.resizable = false;
    frameOptions.toolPopup = true;
    frameOptions.captionHitTest = [this](QPoint point) {
        if (!rect().contains(point)) return false;
        for (auto *child = childAt(point); child && child != this; child = child->parentWidget()) {
            if (qobject_cast<QAbstractButton *>(child) || child->focusPolicy() != Qt::NoFocus) {
                return false;
            }
        }
        return true;
    };
    installFramelessDialogFrame(*this, std::move(frameOptions));
    applyThemeStyles();
    Theme::observeChanges(*this, [this] { applyThemeStyles(); });
}

void IncomingCallWindow::applyThemeStyles() {
    const QColor textCol = Theme::color(Theme::ColorRole::Text);
    const QColor mutedCol = Theme::color(Theme::ColorRole::TextSecondary);
    if (_callerLabel) {
        _callerLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(textCol.name()));
    }
    if (_subtitleLabel) {
        _subtitleLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(mutedCol.name()));
    }
    if (_countdownLabel) {
        _countdownLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(mutedCol.name()));
    }
    if (_acceptBtn) {
        const QColor base = Theme::color(Theme::ColorRole::Success);
        _acceptBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: #ffffff; border: none; border-radius: 7px; font-weight: 600; }"
            "QPushButton:hover { background: %2; }")
            .arg(base.name(), base.darker(110).name()));
    }
    if (_rejectBtn) {
        const QColor base = Theme::color(Theme::ColorRole::Danger);
        _rejectBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: #ffffff; border: none; border-radius: 7px; font-weight: 600; }"
            "QPushButton:hover { background: %2; }")
            .arg(base.name(), base.darker(110).name()));
    }
    if (_avatarLabel && (!_session.callerUserId.isEmpty() || !_session.callerNickname.isEmpty())) {
        const QString callerName = _session.callerNickname.trimmed().isEmpty()
            ? _session.callerUserId
            : _session.callerNickname.trimmed();
        const QIcon avatarIcon = InitialsAvatarPainter::buildAvatarIcon(
            _session.callerUserId, callerName, 48, devicePixelRatioF(), OpenMeeting::PresenceStatus::Online);
        _avatarLabel->setPixmap(avatarIcon.pixmap(48, 48));
    }
    update();
}

void IncomingCallWindow::presentCall(const OpenMeeting::CallSession &session, int remainingSeconds) {
    _session = session;
    const QString callerName = session.callerNickname.trimmed().isEmpty()
        ? session.callerUserId : session.callerNickname.trimmed();
    _callerLabel->setText(callerName);

    const QIcon avatarIcon = InitialsAvatarPainter::buildAvatarIcon(
        session.callerUserId, callerName, 48, devicePixelRatioF(), OpenMeeting::PresenceStatus::Online);
    _avatarLabel->setPixmap(avatarIcon.pixmap(48, 48));

    QString subtitle;
    if (session.mode == OpenMeeting::CallMode::MeetingInvite) {
        subtitle = session.meetingTitle.trimmed().isEmpty()
            ? QCoreApplication::translate("MeetingUI", "Inviting you to a meeting")
            : QCoreApplication::translate("MeetingUI", "Inviting you to: %1").arg(session.meetingTitle);
    } else if (session.mediaType == OpenMeeting::CallMediaType::Audio) {
        subtitle = QCoreApplication::translate("MeetingUI", "Incoming voice call");
    } else {
        subtitle = QCoreApplication::translate("MeetingUI", "Incoming video call");
    }
    if (session.e2eeRequired) {
        subtitle += QCoreApplication::translate("MeetingUI", " · E2EE");
    }
    _subtitleLabel->setText(subtitle);
    updateCountdown(remainingSeconds);
    applyThemeStyles();

    positionAtScreenCorner();
    startEntranceAndPulse();
    raise();
    QApplication::alert(this, 0);
}

void IncomingCallWindow::updateCountdown(int remainingSeconds) {
    _countdownLabel->setText(QCoreApplication::translate("MeetingUI", "Ringing... %1s").arg(std::max(0, remainingSeconds)));
}

void IncomingCallWindow::dismiss() {
    stopAnimations();
    hide();
}

void IncomingCallWindow::hideEvent(QHideEvent *event) {
    stopAnimations();
    QWidget::hideEvent(event);
}

void IncomingCallWindow::stopAnimations() {
    if (_pulseTimer) {
        _pulseTimer->stop();
    }
    if (_slideAnim) {
        _slideAnim->stop();
    }
    if (_waylandRevealAnim) {
        _waylandRevealAnim->stop();
    }
    if (_waylandVeil) {
        _waylandVeil->hide();
    }
    if (_rootLayout) {
        _rootLayout->setContentsMargins(18, 16, 18, 16);
    }
}

QRect IncomingCallWindow::pulseDirtyRect() const {
    if (!_avatarLabel) {
        return {};
    }
    const QPoint center = _avatarLabel->mapTo(this, _avatarLabel->rect().center());
    return QRect(center.x() - 42, center.y() - 42, 84, 84).intersected(rect());
}

void IncomingCallWindow::startEntranceAndPulse() {
    stopAnimations();
    const bool animate = AppTheme::animationsEnabled();
    const bool isWayland = QGuiApplication::platformName().contains(QStringLiteral("wayland"), Qt::CaseInsensitive);
    if (animate) {
        _pulseClock.restart();
        if (!_pulseTimer) {
            _pulseTimer = new QTimer(this);
            _pulseTimer->setInterval(33);
            connect(_pulseTimer, &QTimer::timeout, this, [this] {
                if (!isVisible()) {
                    _pulseTimer->stop();
                    return;
                }
                const QRect dirty = pulseDirtyRect();
                if (!dirty.isEmpty()) {
                    update(dirty);
                }
            });
        }
        _pulseTimer->start();
    }
    if (!animate) {
        show();
        return;
    }
    if (isWayland) {
        if (!_waylandVeil) {
            _waylandVeil = new WaylandRevealVeil(this);
        }
        auto *veil = static_cast<WaylandRevealVeil *>(_waylandVeil);
        veil->setGeometry(rect());
        veil->setOpacity(0.85);
        veil->show();
        veil->raise();
        if (_rootLayout) {
            _rootLayout->setContentsMargins(22, 20, 22, 20);
        }
        show();
        if (!_waylandRevealAnim) {
            _waylandRevealAnim = new QVariantAnimation(this);
            _waylandRevealAnim->setDuration(140);
            _waylandRevealAnim->setEasingCurve(QEasingCurve::OutCubic);
            connect(_waylandRevealAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
                if (!isVisible()) {
                    _waylandRevealAnim->stop();
                    return;
                }
                const double p = std::clamp(v.toDouble(), 0.0, 1.0);
                const int inset = static_cast<int>(std::lround(4.0 * (1.0 - p)));
                if (_rootLayout) {
                    _rootLayout->setContentsMargins(18 + inset, 16 + inset, 18 + inset, 16 + inset);
                }
                if (auto *vWidget = static_cast<WaylandRevealVeil *>(_waylandVeil)) {
                    vWidget->setGeometry(rect());
                    vWidget->setOpacity(0.85 * (1.0 - p));
                }
            });
            connect(_waylandRevealAnim, &QVariantAnimation::finished, this, [this] {
                if (_waylandVeil) _waylandVeil->hide();
                if (_rootLayout) _rootLayout->setContentsMargins(18, 16, 18, 16);
            });
        }
        _waylandRevealAnim->setStartValue(0.0);
        _waylandRevealAnim->setEndValue(1.0);
        _waylandRevealAnim->start();
        return;
    }
    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        const QRect avail = screen->availableGeometry();
        const int targetX = avail.right() - width() - 20;
        const int targetY = avail.bottom() - height() - 20;
        move(targetX, targetY + 24);
        AppTheme::prepareWindowFadeIn(*this);
        show();
        AppTheme::startWindowFadeIn(*this, 180);
        if (!_slideAnim) {
            _slideAnim = new QVariantAnimation(this);
            _slideAnim->setDuration(200);
            _slideAnim->setEasingCurve(QEasingCurve::OutCubic);
            connect(_slideAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
                if (!isVisible()) {
                    _slideAnim->stop();
                    return;
                }
                move(x(), v.toInt());
            });
        }
        _slideAnim->setStartValue(targetY + 24);
        _slideAnim->setEndValue(targetY);
        _slideAnim->start();
        return;
    }
    AppTheme::showWithFade(*this, 180);
}

void IncomingCallWindow::positionAtScreenCorner() {
    if (QGuiApplication::platformName().contains(QStringLiteral("wayland"), Qt::CaseInsensitive)) {
        return;
    }
    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        const QRect avail = screen->availableGeometry();
        move(avail.right() - width() - 20, avail.bottom() - height() - 20);
    }
}

void IncomingCallWindow::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.fillRect(rect(), Theme::color(Theme::ColorRole::Surface));
    const auto *cornerOverlay = findChild<QWidget *>(
        QStringLiteral("linuxWindowCornerOverlay"),
        Qt::FindDirectChildrenOnly);
    if (!cornerOverlay || !cornerOverlay->isVisible()) {
        p.setRenderHint(QPainter::Antialiasing, false);
        QColor borderCol = Theme::color(Theme::ColorRole::Border);
        if (!property("framelessSquareBorder").toBool()) {
            borderCol.setAlpha(140);
        }
        p.setPen(QPen(borderCol, 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
    }
    if (_pulseTimer && _pulseTimer->isActive() && _avatarLabel && AppTheme::animationsEnabled()) {
        p.setRenderHint(QPainter::Antialiasing, true);
        const QPoint center = _avatarLabel->mapTo(this, _avatarLabel->rect().center());
        const qint64 elapsed = _pulseClock.elapsed();
        const QColor accent = Theme::color(Theme::ColorRole::Accent);
        for (int i = 0; i < 2; ++i) {
            const double progress = std::fmod((elapsed + i * 900) / 1800.0, 1.0);
            const double radius = 24.0 + 16.0 * progress;
            QColor ring = accent;
            ring.setAlphaF(std::max(0.0, 0.38 * (1.0 - progress)));
            p.setPen(QPen(ring, 1.6));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QPointF(center), radius, radius);
        }
    }
}

void IncomingCallWindow::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        emit rejectClicked();
        return;
    }
    QWidget::keyPressEvent(event);
}

} // namespace MeetingUI
