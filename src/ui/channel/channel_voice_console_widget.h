// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/platform/global_ptt_monitor.h"
#include "src/ui/channel/channel_ui_palette.h"

#include <QtCore/QPointer>
#include <QtWidgets/QFrame>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QWidget>

#include <memory>

namespace OpenMeeting {
class ChannelVoiceSessionController;
} // namespace OpenMeeting

namespace MeetingUI {

// Persistent 3-tier voice & device console fixed at the bottom of the 246px column
// across Friends, Text Channel (Fig.1), and Voice Stage (Fig.2) views.
class ChannelVoiceConsoleWidget final : public QWidget {
    Q_OBJECT
public:
    explicit ChannelVoiceConsoleWidget(OpenMeeting::ChannelVoiceSessionController *voiceSession,
                                       QWidget *parent = nullptr);
    ~ChannelVoiceConsoleWidget() override;

    MeetingUI::Platform::GlobalPttMonitor *pttMonitor() const noexcept { return _pttMonitor.get(); }
    bool isPushToTalkMode() const noexcept { return _pttModeEnabled; }
    void setPushToTalkMode(bool enabled);
    void setPttBinding(const MeetingUI::Platform::GlobalPttBinding &binding);

    void setGameOverlayActive(bool active);
    void setLocalSpeaking(bool speaking);
    void updateTelemetryMetrics(int rttMs,
                                double uplinkLossPct,
                                double downlinkLossPct,
                                const QString &codecSummary);

    void syncFromVoiceSession();
    void refreshTheme();
    void retranslateUi();

signals:
    void returnToVoiceStageRequested();
    void screenShareActionRequested();
    void openAudioSettingsRequested();
    void toggleGameOverlayRequested(bool enable);
    void telemetryMonitorRequested();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void loadPttPreferences();
    void savePttPreferencesIfDirty();
    void applyPttGate(bool pressed);
    void updateInputModeButtonText();
    void updatePttPermissionHint();
    void showRtcNodeDetailsPopover();
    void showPttKeyBindDialog();
    void showAudioDeviceContextMenu(bool isInput, QPushButton *anchorBtn, const QPoint &localPos);
    void syncCameraButtonVisibility();
    void syncCameraButtonState();
    void handleToggleAiDenoise();
    void handleToggleRecording();

    QPointer<OpenMeeting::ChannelVoiceSessionController> _voiceSession;
    std::unique_ptr<MeetingUI::Platform::GlobalPttMonitor> _pttMonitor;

    bool _pttModeEnabled = false;
    bool _pttCurrentlyHolding = false;
    bool _capturingPttKey = false;
    bool _persistedPttMode = false;
    int _persistedPttQtKey = Qt::Key_V;
    int _persistedPttMouseBtn = 0;

    bool _aiDenoiseEnabled = true;
    bool _gameOverlayActive = false;
    bool _localSpeaking = false;

    int _rttMs = 0;
    double _uplinkLossPct = 0.0;
    double _downlinkLossPct = 0.0;
    QString _codecSummary;

    // Tier 1: Node/RTT row + 3 equal-width tools
    QPushButton *_nodeLatencyBtn = nullptr;
    QPushButton *_aiDenoiseBtn = nullptr;
    QPushButton *_gameOverlayBtn = nullptr;
    QPushButton *_telemetryBtn = nullptr;

    // Tier 2: Active voice session panel (visible only when isInVoiceChannel() == true)
    QWidget *_tier2Container = nullptr;
    QPushButton *_activeChannelLinkBtn = nullptr;
    QPushButton *_disconnectVoiceBtn = nullptr;
    QPushButton *_screenShareBtn = nullptr;
    QPushButton *_cameraBtn = nullptr;
    QPushButton *_recordBtn = nullptr;

    // Tier 3: Input mode (Free Mic / PTT) + Audio Settings + Mic Mute + Deafen
    QLabel *_pttPermissionHintLabel = nullptr;
    QPushButton *_inputModeBtn = nullptr;
    QPushButton *_pttRebindArrowBtn = nullptr;
    QPushButton *_audioSettingsBtn = nullptr;
    QPushButton *_micMuteBtn = nullptr;
    QPushButton *_deafenBtn = nullptr;

    QPointer<QFrame> _rtcPopover;
    ChannelUi::IconBank _icons;
};

} // namespace MeetingUI
