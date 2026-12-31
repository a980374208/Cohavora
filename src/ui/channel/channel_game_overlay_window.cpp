// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/channel_game_overlay_window.h"

#include "src/platform/game_overlay_support.h"
#include "src/platform/uia_window_cleanup.h"
#include "src/ui/contacts/initials_avatar_painter.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <QtGui/QScreen>

#include <algorithm>

namespace MeetingUI {

ChannelGameOverlayWindow::ChannelGameOverlayWindow(QWidget *anchorScreenOwner)
    : QWidget(nullptr,
              Qt::Tool |
                  Qt::FramelessWindowHint |
                  Qt::WindowStaysOnTopHint |
                  Qt::WindowDoesNotAcceptFocus) {
    setObjectName(QStringLiteral("channelGameOverlayWindow"));
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_QuitOnClose, false);
    setFocusPolicy(Qt::NoFocus);
    setAccessibleName(QCoreApplication::translate("MeetingUI", "Cohavora In-Game Voice Speaker Overlay"));

    recomputeBounds();
    positionOnTargetScreen(anchorScreenOwner);
    MeetingUI::Platform::configureGameOverlayWindow(this, /*clickThrough=*/true);
}

ChannelGameOverlayWindow::~ChannelGameOverlayWindow() {
    if (!_retired) {
        MeetingUI::Platform::DisconnectUiaForWidgetTree(this);
    }
}

void ChannelGameOverlayWindow::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    // Re-apply native click-through / extended styles once native window handle is realized
    MeetingUI::Platform::configureGameOverlayWindow(this, /*clickThrough=*/true);
}

void ChannelGameOverlayWindow::positionOnTargetScreen(const QWidget *anchorOwner) {
    QScreen *scr = (anchorOwner && anchorOwner->screen())
        ? anchorOwner->screen()
        : QGuiApplication::primaryScreen();
    if (!scr) {
        move(kDefaultLeftOffset, kDefaultTopOffset);
        return;
    }
    const QRect geo = scr->geometry();
    move(geo.left() + kDefaultLeftOffset, geo.top() + kDefaultTopOffset);
}

void ChannelGameOverlayWindow::setOverlayState(
        bool inVoiceChannel,
        const QString &channelName,
        int rttMs,
        std::vector<GameOverlaySpeakerItem> members) {
    if (_retired) return;

    // Keep at most 8 visible rows so overlay remains compact over full-screen games,
    // prioritizing actively speaking members first.
    std::stable_sort(members.begin(), members.end(), [](const auto &a, const auto &b) {
        if (a.speaking != b.speaking) return a.speaking;
        return false;
    });
    if (members.size() > 8) {
        members.resize(8);
    }

    if (_inVoice == inVoiceChannel &&
        _channelName == channelName &&
        _rttMs == rttMs &&
        _members == members) {
        return;
    }

    _inVoice = inVoiceChannel;
    _channelName = channelName;
    _rttMs = std::max(0, rttMs);
    _members = std::move(members);

    recomputeBounds();
    update();
}

void ChannelGameOverlayWindow::recomputeBounds() {
    const int widthPx = 224;
    const int headerH = 30;
    const int rowH = 28;
    const int rows = _inVoice ? std::max(1, static_cast<int>(_members.size())) : 0;
    const int totalH = headerH + (rows > 0 ? rows * rowH + 8 : 6);
    if (width() != widthPx || height() != totalH) {
        setFixedSize(widthPx, totalH);
    }
}

void ChannelGameOverlayWindow::retireOverlay() {
    if (_retired) return;
    _retired = true;
    disconnect(this, nullptr, nullptr, nullptr);
    hide();
    std::vector<GameOverlaySpeakerItem>{}.swap(_members);
    MeetingUI::Platform::DisconnectUiaForWidgetTree(this);
    MeetingUI::Platform::ScheduleUiaIdleCleanup();
    deleteLater();
}

void ChannelGameOverlayWindow::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal dpr = devicePixelRatioF();
    const QColor lime(0x7F, 0xE0, 0x20);
    const QColor danger(0xFF, 0x6B, 0x76);

    // Semi-transparent HUD capsule background
    const QRectF bgRect(0.5, 0.5, width() - 1.0, height() - 1.0);
    p.setPen(QPen(QColor(255, 255, 255, 38), 1.0));
    p.setBrush(QColor(14, 18, 25, 214));
    p.drawRoundedRect(bgRect, 11.0, 11.0);

    // Header capsule: speaker icon + voice channel name + RTT ping
    const QPixmap &spk = _icons.pixmap(
        ChannelUi::Glyph::Speaker, 13, _inVoice ? lime : QColor(148, 163, 184), dpr);
    p.drawPixmap(10, 9, spk);

    const QString pingText = _inVoice
        ? (_rttMs > 0 ? QStringLiteral("%1ms").arg(_rttMs) : QStringLiteral("RTC"))
        : QCoreApplication::translate("MeetingUI", "Not in Voice");
    p.setFont(ChannelUi::pixelFont(11, QFont::Bold));
    p.setPen(_inVoice ? lime : QColor(148, 163, 184));
    const QFontMetrics pfm(p.font());
    const int pingW = pfm.horizontalAdvance(pingText);
    p.drawText(QRect(width() - 10 - pingW, 4, pingW, 22), Qt::AlignVCenter | Qt::AlignRight, pingText);

    const QString headerTitle = _inVoice
        ? (_channelName.isEmpty() ? QCoreApplication::translate("MeetingUI", "Voice Channel") : _channelName)
        : QCoreApplication::translate("MeetingUI", "Cohavora Voice Idle");
    p.setFont(ChannelUi::pixelFont(12, QFont::Bold));
    p.setPen(QColor(248, 250, 252));
    const QFontMetrics hfm(p.font());
    const int titleMaxW = std::max(40, width() - 18 - pingW - 28);
    p.drawText(QRect(28, 4, titleMaxW, 22),
               Qt::AlignVCenter | Qt::AlignLeft,
               hfm.elidedText(headerTitle, Qt::ElideRight, titleMaxW));

    if (!_inVoice) {
        return;
    }

    p.setPen(QPen(QColor(255, 255, 255, 22), 1.0));
    p.drawLine(10, 29, width() - 10, 29);

    int y = 33;
    for (const auto &m : _members) {
        const QRect rowRect(8, y, width() - 16, 26);
        if (m.speaking) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(127, 224, 32, 32));
            p.drawRoundedRect(QRectF(rowRect), 6.0, 6.0);
        }

        const QRectF avRect(rowRect.left() + 4.0, rowRect.center().y() - 9.0, 18.0, 18.0);
        if (m.speaking) {
            p.setPen(QPen(lime, 1.8));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(avRect.adjusted(-1.5, -1.5, 1.5, 1.5));
        }
        InitialsAvatarPainter::paintAvatar(p, avRect, m.userId, m.displayName);

        int rightEdge = rowRect.right() - 4;
        // Side-by-side dual [MicMuted][Deafened] icons!
        const int audioW = ChannelUi::paintDualAudioStatusIcons(
            p,
            _icons,
            rightEdge,
            rowRect.center().y(),
            12,
            m.muted || m.deafened,
            m.deafened,
            danger,
            dpr);
        if (audioW > 0) {
            rightEdge -= (audioW + 4);
        }

        p.setFont(ChannelUi::pixelFont(12, m.speaking ? QFont::Bold : QFont::Medium));
        p.setPen(m.speaking ? Qt::white : QColor(203, 213, 225));
        const int textLeft = qRound(avRect.right() + 7.0);
        const int nameW = std::max(0, rightEdge - textLeft);
        const QFontMetrics nfm(p.font());
        p.drawText(QRect(textLeft, rowRect.top(), nameW, rowRect.height()),
                   Qt::AlignVCenter | Qt::AlignLeft,
                   nfm.elidedText(m.displayName, Qt::ElideRight, nameW));

        y += 28;
    }
}

} // namespace MeetingUI
