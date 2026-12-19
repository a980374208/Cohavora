// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/call/outgoing_call_overlay.h"

#include "src/ui/app_theme.h"
#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/style/design_tokens.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QTimer>
#include <QtGui/QHideEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

OutgoingCallOverlay::OutgoingCallOverlay(QWidget *parent)
    : AppDialog(parent, [] {
        Window::AppDialogOptions opts;
        opts.preferredSize = QSize(320, 230);
        opts.cornerRadius = 12;
        opts.resizable = false;
        opts.showCloseButton = false;
        opts.useBuiltInTitleBar = false;
        opts.adaptiveScroll = false;
        opts.enableEffectBackdrop = true;
        return opts;
    }()) {
    setObjectName(QStringLiteral("outgoingCallOverlay"));
    setWindowTitle(QCoreApplication::translate("MeetingUI", "Calling"));
    setWindowFlags(windowFlags() | Qt::WindowStaysOnTopHint);
    setModal(false);
    setFixedSize(320, 230);

    auto *body = contentWidget();
    auto *root = contentLayout();
    root->setContentsMargins(24, 24, 24, 24);
    root->setSpacing(12);
    root->setAlignment(Qt::AlignCenter);

    _avatarLabel = new QLabel(body);
    _avatarLabel->setFixedSize(64, 64);
    _avatarLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(_avatarLabel, 0, Qt::AlignHCenter);

    _nameLabel = new QLabel(body);
    Style::setTypographyRole(*_nameLabel, Style::TypographyRole::Title);
    _nameLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(_nameLabel);

    _statusLabel = new QLabel(body);
    Style::setTypographyRole(*_statusLabel, Style::TypographyRole::Caption);
    Style::setSemanticState(*_statusLabel, Style::SemanticState::Muted);
    _statusLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(_statusLabel);

    root->addSpacing(6);

    _cancelBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Cancel Call"), body);
    _cancelBtn->setCursor(Qt::PointingHandCursor);
    _cancelBtn->setFixedSize(140, 36);
    Style::setControlRole(*_cancelBtn, Style::ControlRole::Danger);
    connect(_cancelBtn, &QPushButton::clicked, this, &OutgoingCallOverlay::cancelClicked);
    root->addWidget(_cancelBtn, 0, Qt::AlignHCenter);
}

void OutgoingCallOverlay::presentOutgoing(
        const OpenMeeting::CallSession &session, const QString &calleeDisplayName, int remainingSeconds) {
    const QString name = calleeDisplayName.trimmed().isEmpty()
        ? (session.calleeNickname.trimmed().isEmpty() ? session.calleeUserId : session.calleeNickname)
        : calleeDisplayName.trimmed();
    _nameLabel->setText(name);
    const QIcon icon = InitialsAvatarPainter::buildAvatarIcon(
        session.calleeUserId, name, 64, devicePixelRatioF(), OpenMeeting::PresenceStatus::Online);
    _avatarLabel->setPixmap(icon.pixmap(64, 64));
    updateCountdown(remainingSeconds);

    AppTheme::setTone(*this, Theme::effectiveTheme() == Theme::Theme::Dark
        ? Theme::Tone::Dark : Theme::Tone::Light);
    stopPulse();
    if (AppTheme::animationsEnabled()) {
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
    AppTheme::showWithFade(*this, 160);
    raise();
}

void OutgoingCallOverlay::updateCountdown(int remainingSeconds) {
    _statusLabel->setText(QCoreApplication::translate("MeetingUI", "Waiting for answer... %1s")
        .arg(std::max(0, remainingSeconds)));
}

void OutgoingCallOverlay::dismiss() {
    stopPulse();
    hide();
}

void OutgoingCallOverlay::hideEvent(QHideEvent *event) {
    stopPulse();
    AppDialog::hideEvent(event);
}

void OutgoingCallOverlay::stopPulse() {
    if (_pulseTimer) {
        _pulseTimer->stop();
    }
}

QRect OutgoingCallOverlay::pulseDirtyRect() const {
    if (!_avatarLabel) {
        return {};
    }
    const QPoint center = _avatarLabel->mapTo(this, _avatarLabel->rect().center());
    return QRect(center.x() - 56, center.y() - 56, 112, 112).intersected(rect());
}

void OutgoingCallOverlay::paintEvent(QPaintEvent *event) {
    AppDialog::paintEvent(event);
    if (!_pulseTimer || !_pulseTimer->isActive() || !_avatarLabel || !AppTheme::animationsEnabled()) {
        return;
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QPoint center = _avatarLabel->mapTo(this, _avatarLabel->rect().center());
    const qint64 elapsed = _pulseClock.elapsed();
    const QColor accent = AppTheme::color(AppTheme::ColorRole::Accent);
    for (int i = 0; i < 2; ++i) {
        const double progress = std::fmod((elapsed + i * 900) / 1800.0, 1.0);
        const double radius = 32.0 + 18.0 * progress;
        QColor ring = accent;
        ring.setAlphaF(std::max(0.0, 0.38 * (1.0 - progress)));
        p.setPen(QPen(ring, 1.8));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(center), radius, radius);
    }
}

void OutgoingCallOverlay::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        emit cancelClicked();
        return;
    }
    AppDialog::keyPressEvent(event);
}

} // namespace MeetingUI
