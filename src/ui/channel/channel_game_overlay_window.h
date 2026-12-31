// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/ui/channel/channel_ui_palette.h"

#include <QtCore/QString>
#include <QtWidgets/QWidget>

#include <vector>

namespace MeetingUI {

struct GameOverlaySpeakerItem {
    QString userId;
    QString displayName;
    bool speaking = false;
    bool muted = false;
    bool deafened = false;

    bool operator==(const GameOverlaySpeakerItem &) const = default;
};

// In-game click-through speaker overlay positioned at top: 108px, left: 18px.
// Lazily instantiated only when "游戏 Overlay" is enabled, and cleanly retired
// via retireOverlay() (disconnect -> hide -> DisconnectUiaForWidgetTree -> deleteLater).
class ChannelGameOverlayWindow final : public QWidget {
    Q_OBJECT
public:
    static constexpr int kDefaultLeftOffset = 18;
    static constexpr int kDefaultTopOffset = 108;

    explicit ChannelGameOverlayWindow(QWidget *anchorScreenOwner = nullptr);
    ~ChannelGameOverlayWindow() override;

    void setOverlayState(bool inVoiceChannel,
                         const QString &channelName,
                         int rttMs,
                         std::vector<GameOverlaySpeakerItem> members);

    void positionOnTargetScreen(const QWidget *anchorOwner);
    void retireOverlay();

protected:
    void showEvent(QShowEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void recomputeBounds();

    bool _inVoice = false;
    QString _channelName;
    int _rttMs = 0;
    std::vector<GameOverlaySpeakerItem> _members;
    bool _retired = false;
    ChannelUi::IconBank _icons;
};

} // namespace MeetingUI
