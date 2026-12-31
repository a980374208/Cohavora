// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/channel_voice_console_widget.h"

#include "src/core/guild/channel_voice_session_controller.h"
#include "src/media/audio_device_enumerator.h"
#include "src/net/session_manager.h"
#include "src/platform/game_overlay_support.h"
#include "src/ui/app_theme.h"
#include "src/ui/window/app_dialog.h"

#include <QtCore/QPointer>
#include <QtCore/QSignalBlocker>
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QSettings>
#include <QtCore/QStandardPaths>
#include <QtCore/qscopeguard.h>
#include <QtGui/QActionGroup>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QApplication>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMenu>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QTextEdit>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {

namespace {

QString formatCapturedKeyName(int qtKey) {
    switch (qtKey) {
    case Qt::Key_Control:
#if defined(Q_OS_MACOS)
        return QStringLiteral("Command");
#else
        return QStringLiteral("Ctrl");
#endif
    case Qt::Key_Shift:
        return QStringLiteral("Shift");
    case Qt::Key_Alt:
#if defined(Q_OS_MACOS)
        return QStringLiteral("Option");
#else
        return QStringLiteral("Alt");
#endif
    case Qt::Key_AltGr:
        return QStringLiteral("AltGr");
    case Qt::Key_Meta:
    case Qt::Key_Super_L:
    case Qt::Key_Super_R:
#if defined(Q_OS_MACOS)
        return QStringLiteral("Control");
#elif defined(Q_OS_WIN)
        return QStringLiteral("Win");
#else
        return QStringLiteral("Super");
#endif
    case Qt::Key_CapsLock:
        return QStringLiteral("Caps Lock");
    case Qt::Key_Space:
        return QStringLiteral("Space");
    case Qt::Key_Tab:
    case Qt::Key_Backtab:
        return QStringLiteral("Tab");
    case Qt::Key_QuoteLeft:
    case Qt::Key_AsciiTilde:
        return QStringLiteral("`");
    default:
        break;
    }
    return QKeySequence(qtKey).toString(QKeySequence::NativeText);
}

class PttCaptureDialog final : public MeetingUI::Window::AppDialog {
public:
    explicit PttCaptureDialog(const QString &currentBindingText, QWidget *parent = nullptr)
        : AppDialog(parent, [] {
              MeetingUI::Window::AppDialogOptions opts;
              opts.preferredSize = QSize(384, 248);
              opts.resizable = false;
              return opts;
          }()) {
        setObjectName(QStringLiteral("channelPttCaptureDialog"));
        setDialogTitle(QCoreApplication::translate("MeetingUI", "Set Push-to-Talk (PTT) Hotkey"));
        setFocusPolicy(Qt::StrongFocus);

        auto *lay = contentLayout();
        lay->setContentsMargins(20, 16, 20, 12);
        lay->setSpacing(10);

        auto *hint = new QLabel(
            QCoreApplication::translate("MeetingUI", "Press any keyboard key or mouse side button (e.g. V, F4, Mouse 4):"),
            contentWidget());
        hint->setWordWrap(true);
        hint->setFont(ChannelUi::pixelFont(13, QFont::Normal));
        lay->addWidget(hint);

        _previewLabel = new QLabel(currentBindingText, contentWidget());
        _previewLabel->setAlignment(Qt::AlignCenter);
        _previewLabel->setFixedHeight(44);
        _previewLabel->setFont(ChannelUi::pixelFont(16, QFont::Bold));
        lay->addWidget(_previewLabel);

        _cancelBtn = addActionButton(QCoreApplication::translate("MeetingUI", "Cancel"), Style::ControlRole::Secondary, false);
        _cancelBtn->setAutoDefault(true);
        connect(_cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

        _okBtn = addActionButton(QCoreApplication::translate("MeetingUI", "Save Hotkey"), Style::ControlRole::Primary, true);
        connect(_okBtn, &QPushButton::clicked, this, &QDialog::accept);

        applyTheme();
        AppTheme::observeChanges(*this, [this] { applyTheme(); });
        setFocus();
    }

    MeetingUI::Platform::GlobalPttBinding capturedBinding() const noexcept { return _binding; }
    bool hasCaptured() const noexcept { return _captured; }

protected:
    void keyPressEvent(QKeyEvent *event) override {
        if (!event || event->isAutoRepeat()) {
            return;
        }
        if (event->key() == Qt::Key_Escape) {
            reject();
            return;
        }
        if (event->key() == Qt::Key_Space ||
            event->key() == Qt::Key_Return ||
            event->key() == Qt::Key_Enter) {
            if (auto *btn = qobject_cast<QPushButton *>(focusWidget())) {
                if (btn == _cancelBtn || btn == _okBtn) {
                    AppDialog::keyPressEvent(event);
                    return;
                }
            }
        }
        _binding.qtKey = event->key();
        _binding.nativeScanOrVk = 0; // derive from qtKey
        _binding.mouseButton = 0;
        _captured = true;
        const QString text = formatCapturedKeyName(event->key());
        if (!text.isEmpty()) {
            _previewLabel->setText(text);
        }
        event->accept();
    }

    void mousePressEvent(QMouseEvent *event) override {
        if (event && (event->button() == Qt::BackButton || event->button() == Qt::ForwardButton ||
                      event->button() == Qt::MiddleButton)) {
            _binding.qtKey = 0;
            _binding.nativeScanOrVk = 0;
            _binding.mouseButton = static_cast<int>(event->button());
            _captured = true;
            const QString label = event->button() == Qt::BackButton
                ? QCoreApplication::translate("MeetingUI", "Mouse 4")
                : (event->button() == Qt::ForwardButton
                    ? QCoreApplication::translate("MeetingUI", "Mouse 5")
                    : QCoreApplication::translate("MeetingUI", "Mouse 3"));
            _previewLabel->setText(label);
            event->accept();
            return;
        }
        AppDialog::mousePressEvent(event);
    }

private:
    void applyTheme() {
        const auto pal = ChannelUi::resolvePalette();
        if (_previewLabel) {
            _previewLabel->setStyleSheet(QStringLiteral(
                "background: %1; color: %2; border: 1px solid %3; border-radius: 8px;")
                .arg(ChannelUi::qss(pal.cardAltBg), pal.lime.name(), pal.lime.name()));
        }
        update();
    }

    QLabel *_previewLabel = nullptr;
    QPushButton *_cancelBtn = nullptr;
    QPushButton *_okBtn = nullptr;
    MeetingUI::Platform::GlobalPttBinding _binding{};
    bool _captured = false;
};

} // namespace

ChannelVoiceConsoleWidget::ChannelVoiceConsoleWidget(
        OpenMeeting::ChannelVoiceSessionController *voiceSession,
        QWidget *parent)
    : QWidget(parent)
    , _voiceSession(voiceSession)
    , _pttMonitor(MeetingUI::Platform::GlobalPttMonitor::create(nullptr)) {
    setObjectName(QStringLiteral("channelVoiceConsoleWidget"));

    const auto &prefs = OpenMeeting::SessionManager::instance().mediaPreferences();
    _aiDenoiseEnabled = prefs.noiseSuppression &&
        prefs.noiseSuppressionMode != livekit::NoiseSuppressionMode::Off;

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 8, 10, 10);
    root->setSpacing(7);

    // -----------------------------------------------------------------------
    // Tier 1: RTC Node / Latency Row + 3 Equal-Width Tool Buttons
    // -----------------------------------------------------------------------
    _nodeLatencyBtn = new QPushButton(this);
    _nodeLatencyBtn->setObjectName(QStringLiteral("channelConsoleNodeLatencyBtn"));
    _nodeLatencyBtn->setFixedHeight(26);
    _nodeLatencyBtn->setCursor(Qt::PointingHandCursor);
    connect(_nodeLatencyBtn, &QPushButton::clicked, this, [this] {
        showRtcNodeDetailsPopover();
    });
    root->addWidget(_nodeLatencyBtn);

    auto *toolRow = new QHBoxLayout();
    toolRow->setContentsMargins(0, 0, 0, 0);
    toolRow->setSpacing(6);

    _aiDenoiseBtn = new QPushButton(this);
    _aiDenoiseBtn->setObjectName(QStringLiteral("channelConsoleAiDenoiseBtn"));
    _aiDenoiseBtn->setFixedHeight(28);
    _aiDenoiseBtn->setCursor(Qt::PointingHandCursor);
    connect(_aiDenoiseBtn, &QPushButton::clicked, this, [this] {
        handleToggleAiDenoise();
    });
    toolRow->addWidget(_aiDenoiseBtn, 1);

    _gameOverlayBtn = new QPushButton(this);
    _gameOverlayBtn->setObjectName(QStringLiteral("channelConsoleGameOverlayBtn"));
    _gameOverlayBtn->setFixedHeight(28);
    _gameOverlayBtn->setAttribute(Qt::WA_AlwaysShowToolTips, true);
    const bool overlaySupported = MeetingUI::Platform::isGameOverlayClickThroughSupported();
    _gameOverlayBtn->setEnabled(overlaySupported);
    _gameOverlayBtn->setCursor(overlaySupported ? Qt::PointingHandCursor : Qt::ArrowCursor);
    connect(_gameOverlayBtn, &QPushButton::clicked, this, [this] {
        if (!MeetingUI::Platform::isGameOverlayClickThroughSupported()) {
            return;
        }
        emit toggleGameOverlayRequested(!_gameOverlayActive);
    });
    toolRow->addWidget(_gameOverlayBtn, 1);

    _telemetryBtn = new QPushButton(this);
    _telemetryBtn->setObjectName(QStringLiteral("channelConsoleTelemetryBtn"));
    _telemetryBtn->setFixedHeight(28);
    _telemetryBtn->setCursor(Qt::PointingHandCursor);
    connect(_telemetryBtn, &QPushButton::clicked, this, &ChannelVoiceConsoleWidget::telemetryMonitorRequested);
    toolRow->addWidget(_telemetryBtn, 1);

    root->addLayout(toolRow);

    // -----------------------------------------------------------------------
    // Tier 2: Active Voice Channel Controls (hidden when not in voice channel)
    // -----------------------------------------------------------------------
    _tier2Container = new QWidget(this);
    _tier2Container->setObjectName(QStringLiteral("channelConsoleActiveVoicePanel"));
    auto *tier2Layout = new QVBoxLayout(_tier2Container);
    tier2Layout->setContentsMargins(0, 4, 0, 2);
    tier2Layout->setSpacing(6);

    auto *tier2Sep = new QFrame(_tier2Container);
    tier2Sep->setFixedHeight(1);
    tier2Layout->addWidget(tier2Sep);

    auto *voiceHeadRow = new QHBoxLayout();
    voiceHeadRow->setContentsMargins(0, 0, 0, 0);
    voiceHeadRow->setSpacing(6);

    _activeChannelLinkBtn = new QPushButton(_tier2Container);
    _activeChannelLinkBtn->setObjectName(QStringLiteral("channelConsoleActiveChannelBtn"));
    _activeChannelLinkBtn->setFixedHeight(26);
    _activeChannelLinkBtn->setCursor(Qt::PointingHandCursor);
    connect(_activeChannelLinkBtn, &QPushButton::clicked,
            this, &ChannelVoiceConsoleWidget::returnToVoiceStageRequested);
    voiceHeadRow->addWidget(_activeChannelLinkBtn, 1);

    _disconnectVoiceBtn = new QPushButton(_tier2Container);
    _disconnectVoiceBtn->setObjectName(QStringLiteral("channelConsoleDisconnectBtn"));
    _disconnectVoiceBtn->setFixedSize(26, 26);
    _disconnectVoiceBtn->setCursor(Qt::PointingHandCursor);
    connect(_disconnectVoiceBtn, &QPushButton::clicked, this, [this] {
        if (_voiceSession) {
            _voiceSession->leaveVoiceChannel(true);
        }
    });
    voiceHeadRow->addWidget(_disconnectVoiceBtn, 0);
    tier2Layout->addLayout(voiceHeadRow);

    auto *shareRow = new QHBoxLayout();
    shareRow->setContentsMargins(0, 0, 0, 0);
    shareRow->setSpacing(5);

    _screenShareBtn = new QPushButton(_tier2Container);
    _screenShareBtn->setObjectName(QStringLiteral("channelConsoleScreenShareBtn"));
    _screenShareBtn->setFixedHeight(30);
    _screenShareBtn->setCursor(Qt::PointingHandCursor);
    connect(_screenShareBtn, &QPushButton::clicked,
            this, &ChannelVoiceConsoleWidget::screenShareActionRequested);
    shareRow->addWidget(_screenShareBtn, 1);

    _cameraBtn = new QPushButton(_tier2Container);
    _cameraBtn->setObjectName(QStringLiteral("channelConsoleCameraBtn"));
    _cameraBtn->setFixedSize(30, 30);
    _cameraBtn->setCheckable(true);
    _cameraBtn->setCursor(Qt::PointingHandCursor);
    _cameraBtn->setHidden(!OpenMeeting::SessionManager::instance().mediaPreferences().showChannelCameraButton);
    // UI Automation Toggle changes the checked state without emitting clicked.
    // One handler covers the mouse, keyboard and accessibility paths.
    connect(_cameraBtn, &QPushButton::toggled, this, [this] {
        if (_voiceSession) {
            const QPointer<ChannelVoiceConsoleWidget> guard(this);
            _voiceSession->setCameraEnabled(!_voiceSession->isCameraRequested());
            if (guard) syncCameraButtonState();
        }
    });
    shareRow->addWidget(_cameraBtn, 0);

    _recordBtn = new QPushButton(_tier2Container);
    _recordBtn->setObjectName(QStringLiteral("channelConsoleRecordBtn"));
    _recordBtn->setFixedSize(30, 30);
    _recordBtn->setCursor(Qt::PointingHandCursor);
    connect(_recordBtn, &QPushButton::clicked, this, [this] {
        handleToggleRecording();
    });
    shareRow->addWidget(_recordBtn, 0);

    tier2Layout->addLayout(shareRow);
    _tier2Container->hide();
    root->addWidget(_tier2Container);

    // -----------------------------------------------------------------------
    // Tier 3: Input Mode (Free-Mic / PTT) + Audio Settings + Mic Mute + Deafen
    // -----------------------------------------------------------------------
    auto *tier3Sep = new QFrame(this);
    tier3Sep->setFixedHeight(1);
    root->addWidget(tier3Sep);

    auto *audioRow = new QHBoxLayout();
    audioRow->setContentsMargins(0, 0, 0, 0);
    audioRow->setSpacing(4);

    _inputModeBtn = new QPushButton(this);
    _inputModeBtn->setObjectName(QStringLiteral("channelConsoleInputModeBtn"));
    _inputModeBtn->setFixedHeight(28);
    _inputModeBtn->setCursor(Qt::PointingHandCursor);
    _inputModeBtn->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(_inputModeBtn, &QPushButton::clicked, this, [this] {
        setPushToTalkMode(!_pttModeEnabled);
    });
    connect(_inputModeBtn, &QWidget::customContextMenuRequested, this, [this](const QPoint &) {
        showPttKeyBindDialog();
    });
    audioRow->addWidget(_inputModeBtn, 1);

    _pttRebindArrowBtn = new QPushButton(this);
    _pttRebindArrowBtn->setObjectName(QStringLiteral("channelConsolePttRebindBtn"));
    _pttRebindArrowBtn->setFixedSize(20, 28);
    _pttRebindArrowBtn->setCursor(Qt::PointingHandCursor);
    connect(_pttRebindArrowBtn, &QPushButton::clicked, this, [this] {
        showPttKeyBindDialog();
    });
    audioRow->addWidget(_pttRebindArrowBtn, 0);

    _audioSettingsBtn = new QPushButton(this);
    _audioSettingsBtn->setObjectName(QStringLiteral("channelConsoleAudioSettingsBtn"));
    _audioSettingsBtn->setFixedSize(28, 28);
    _audioSettingsBtn->setCursor(Qt::PointingHandCursor);
    connect(_audioSettingsBtn, &QPushButton::clicked,
            this, &ChannelVoiceConsoleWidget::openAudioSettingsRequested);
    audioRow->addWidget(_audioSettingsBtn, 0);

    _micMuteBtn = new QPushButton(this);
    _micMuteBtn->setObjectName(QStringLiteral("channelConsoleMicMuteBtn"));
    _micMuteBtn->setFixedSize(28, 28);
    _micMuteBtn->setCursor(Qt::PointingHandCursor);
    _micMuteBtn->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(_micMuteBtn, &QPushButton::clicked, this, [this] {
        if (_voiceSession) {
            _voiceSession->toggleMicMute();
        }
    });
    connect(_micMuteBtn, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        showAudioDeviceContextMenu(/*isInput=*/true, _micMuteBtn, pos);
    });
    audioRow->addWidget(_micMuteBtn, 0);

    _deafenBtn = new QPushButton(this);
    _deafenBtn->setObjectName(QStringLiteral("channelConsoleDeafenBtn"));
    _deafenBtn->setFixedSize(28, 28);
    _deafenBtn->setCursor(Qt::PointingHandCursor);
    _deafenBtn->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(_deafenBtn, &QPushButton::clicked, this, [this] {
        if (_voiceSession) {
            _voiceSession->toggleDeafen();
        }
    });
    connect(_deafenBtn, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        showAudioDeviceContextMenu(/*isInput=*/false, _deafenBtn, pos);
    });
    audioRow->addWidget(_deafenBtn, 0);

    root->addLayout(audioRow);

    _pttPermissionHintLabel = new QLabel(this);
    _pttPermissionHintLabel->setObjectName(QStringLiteral("channelConsolePttPermissionHintLabel"));
    _pttPermissionHintLabel->setWordWrap(true);
    _pttPermissionHintLabel->setFont(ChannelUi::pixelFont(10, QFont::Normal));
    _pttPermissionHintLabel->hide();
    root->addWidget(_pttPermissionHintLabel);

    // Wire GlobalPttMonitor
    loadPttPreferences();
    if (_pttMonitor) {
        connect(_pttMonitor.get(), &MeetingUI::Platform::GlobalPttMonitor::pttPressed,
                this, [this] { applyPttGate(true); });
        connect(_pttMonitor.get(), &MeetingUI::Platform::GlobalPttMonitor::pttReleased,
                this, [this] { applyPttGate(false); });
        connect(_pttMonitor.get(), &MeetingUI::Platform::GlobalPttMonitor::capabilityChanged,
                this, [this](MeetingUI::Platform::GlobalPttCapability) {
                    updateInputModeButtonText();
                    updatePttPermissionHint();
                });
    }

    // Wire VoiceSession signals
    if (_voiceSession) {
        connect(_voiceSession.data(), &QObject::destroyed, this, [this] {
            _voiceSession.clear();
            syncCameraButtonState();
        });
        connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::stateChanged,
                this, [this](OpenMeeting::ChannelVoiceState) { syncFromVoiceSession(); });
        connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::activeVoiceChannelChanged,
                this, [this](const QString &, const QString &) { syncFromVoiceSession(); });
        connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::selfAudioStateChanged,
                this, [this](bool, bool, bool) { syncFromVoiceSession(); });
        connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::screenShareChanged,
                this, [this](const livekit::ScreenShareSnapshot &) { syncFromVoiceSession(); });
        connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::cameraRequestChanged,
                this, [this] { syncFromVoiceSession(); });
        connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::cameraEnabledChanged,
                this, [this](bool) { syncFromVoiceSession(); });
        connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::localRecordingStateChanged,
                this, [this](int, const QString &, const QString &) { syncFromVoiceSession(); });
    }

    // Wire SessionManager preference updates (e.g. show/hide camera button live)
    connect(&OpenMeeting::SessionManager::instance(), &OpenMeeting::SessionManager::preferencesChanged,
            this, [this](const OpenMeeting::MediaPreferences &prefs) {
                syncCameraButtonVisibility();
                if (!prefs.showChannelCameraButton && _voiceSession && _voiceSession->isCameraRequested()) {
                    _voiceSession->setCameraEnabled(false);
                }
            });

    retranslateUi();
    syncFromVoiceSession();
    refreshTheme();
}

ChannelVoiceConsoleWidget::~ChannelVoiceConsoleWidget() {
    if (_rtcPopover) {
        _rtcPopover->hide();
        MeetingUI::Platform::DisconnectUiaForWidgetTree(_rtcPopover);
        MeetingUI::Platform::ScheduleUiaIdleCleanup();
        _rtcPopover->deleteLater();
        _rtcPopover = nullptr;
    }
    if (_pttMonitor) {
        _pttMonitor->setEnabled(false);
    }
}

void ChannelVoiceConsoleWidget::loadPttPreferences() {
    QSettings s;
    _pttModeEnabled = s.value(QStringLiteral("channelVoice/pttEnabled"), false).toBool();
    const int qtKey = s.value(QStringLiteral("channelVoice/pttQtKey"), static_cast<int>(Qt::Key_V)).toInt();
    const int mouseBtn = s.value(QStringLiteral("channelVoice/pttMouseButton"), 0).toInt();
    _persistedPttMode = _pttModeEnabled;
    _persistedPttQtKey = qtKey;
    _persistedPttMouseBtn = mouseBtn;

    if (_pttMonitor) {
        MeetingUI::Platform::GlobalPttBinding b;
        b.qtKey = qtKey;
        b.nativeScanOrVk = 0;
        b.mouseButton = mouseBtn;
        _pttMonitor->setBinding(b);
        _pttMonitor->setEnabled(_pttModeEnabled);
    }
}

void ChannelVoiceConsoleWidget::savePttPreferencesIfDirty() {
    const int curKey = _pttMonitor ? _pttMonitor->binding().qtKey : _persistedPttQtKey;
    const int curMouse = _pttMonitor ? _pttMonitor->binding().mouseButton : _persistedPttMouseBtn;
    if (_pttModeEnabled == _persistedPttMode &&
        curKey == _persistedPttQtKey &&
        curMouse == _persistedPttMouseBtn) {
        return; // Dirty-check guard: skip constructing QSettings when unchanged!
    }
    _persistedPttMode = _pttModeEnabled;
    _persistedPttQtKey = curKey;
    _persistedPttMouseBtn = curMouse;

    QSettings s;
    s.setValue(QStringLiteral("channelVoice/pttEnabled"), _pttModeEnabled);
    s.setValue(QStringLiteral("channelVoice/pttQtKey"), curKey);
    s.setValue(QStringLiteral("channelVoice/pttMouseButton"), curMouse);
}

void ChannelVoiceConsoleWidget::setPushToTalkMode(bool enabled) {
    if (_pttModeEnabled == enabled) {
        return;
    }
    _pttModeEnabled = enabled;
    _pttCurrentlyHolding = false;
    if (_pttMonitor) {
        _pttMonitor->setEnabled(enabled);
    }
    if (_voiceSession && _voiceSession->isInVoiceChannel()) {
        if (enabled && !_voiceSession->isSelfMuted()) {
            // In PTT mode, gate microphone closed while key is not held
            auto st = _voiceSession->selfAudioState();
            st.self_muted = true;
            _voiceSession->setSelfAudioState(st);
        }
    }
    savePttPreferencesIfDirty();
    updateInputModeButtonText();
    updatePttPermissionHint();
    refreshTheme();
}

void ChannelVoiceConsoleWidget::setPttBinding(const MeetingUI::Platform::GlobalPttBinding &binding) {
    if (_pttMonitor) {
        _pttMonitor->setBinding(binding);
    }
    savePttPreferencesIfDirty();
    updateInputModeButtonText();
    updatePttPermissionHint();
}

void ChannelVoiceConsoleWidget::applyPttGate(bool pressed) {
    if (!_pttModeEnabled || _capturingPttKey) {
        return;
    }
    if (pressed && !_pttCurrentlyHolding &&
        _pttMonitor && _pttMonitor->binding().mouseButton == 0 &&
        QGuiApplication::applicationState() == Qt::ApplicationActive &&
        QApplication::activeWindow() != nullptr) {
        if (QWidget *fw = QApplication::focusWidget(); fw && fw->isEnabled()) {
            bool typingInEditable = false;
            if (const auto *le = qobject_cast<const QLineEdit *>(fw)) {
                typingInEditable = !le->isReadOnly();
            } else if (const auto *pte = qobject_cast<const QPlainTextEdit *>(fw)) {
                typingInEditable = !pte->isReadOnly();
            } else if (const auto *te = qobject_cast<const QTextEdit *>(fw)) {
                typingInEditable = !te->isReadOnly();
            }
            if (typingInEditable) {
                return;
            }
        }
    }
    if (!pressed && !_pttCurrentlyHolding) {
        if (_voiceSession && _voiceSession->isInVoiceChannel() &&
            !_voiceSession->isSelfDeafened() && !_voiceSession->isSelfMuted()) {
            auto st = _voiceSession->selfAudioState();
            st.self_muted = true;
            _voiceSession->setSelfAudioState(st);
        }
        return;
    }
    _pttCurrentlyHolding = pressed;
    if (_voiceSession && _voiceSession->isInVoiceChannel() && !_voiceSession->isSelfDeafened()) {
        auto st = _voiceSession->selfAudioState();
        st.self_muted = !pressed;
        _voiceSession->setSelfAudioState(st);
    }
    updateInputModeButtonText();
    refreshTheme();
}

void ChannelVoiceConsoleWidget::setGameOverlayActive(bool active) {
    if (_gameOverlayActive == active) {
        return;
    }
    _gameOverlayActive = active;
    refreshTheme();
}

void ChannelVoiceConsoleWidget::setLocalSpeaking(bool speaking) {
    if (_localSpeaking == speaking) {
        return;
    }
    _localSpeaking = speaking;
    updateInputModeButtonText();
    refreshTheme();
}

void ChannelVoiceConsoleWidget::updateTelemetryMetrics(
        int rttMs,
        double uplinkLossPct,
        double downlinkLossPct,
        const QString &codecSummary) {
    _rttMs = std::max(0, rttMs);
    _uplinkLossPct = std::max(0.0, uplinkLossPct);
    _downlinkLossPct = std::max(0.0, downlinkLossPct);
    _codecSummary = codecSummary;
    syncFromVoiceSession();
}

void ChannelVoiceConsoleWidget::updateInputModeButtonText() {
    if (!_inputModeBtn) return;
    if (_localSpeaking || (_pttModeEnabled && _pttCurrentlyHolding)) {
        _inputModeBtn->setText(QCoreApplication::translate("MeetingUI", "Speaking..."));
        return;
    }
    if (_pttModeEnabled) {
        QString keyText = _pttMonitor ? _pttMonitor->bindingDisplayText().trimmed() : QString();
        if (keyText.isEmpty()) {
            keyText = QStringLiteral("V");
        }
        _inputModeBtn->setText(QCoreApplication::translate("MeetingUI", "Push-to-Talk (%1)").arg(keyText));
    } else {
        _inputModeBtn->setText(QCoreApplication::translate("MeetingUI", "Voice Activity"));
    }
}

void ChannelVoiceConsoleWidget::updatePttPermissionHint() {
    if (!_pttPermissionHintLabel) {
        return;
    }
#if defined(Q_OS_MACOS)
    const bool needMacHint = _pttModeEnabled && _pttMonitor &&
        _pttMonitor->capability() == MeetingUI::Platform::GlobalPttCapability::WindowFocusedOnly;
    if (needMacHint) {
        const QString hintText = QCoreApplication::translate(
            "MeetingUI",
            "Grant Input Monitoring permission in System Settings > Privacy & Security for global Push-to-Talk.");
        if (_pttPermissionHintLabel->text() != hintText) {
            _pttPermissionHintLabel->setText(hintText);
            _pttPermissionHintLabel->setAccessibleName(hintText);
        }
        if (_pttPermissionHintLabel->isHidden()) {
            _pttPermissionHintLabel->show();
        }
        return;
    }
#endif
    if (!_pttPermissionHintLabel->isHidden()) {
        _pttPermissionHintLabel->hide();
    }
}

void ChannelVoiceConsoleWidget::syncFromVoiceSession() {
    const bool inVoice = _voiceSession && _voiceSession->isInVoiceChannel();

    if (_nodeLatencyBtn) {
        if (inVoice) {
            const QString pingStr = _rttMs > 0
                ? QStringLiteral("%1ms").arg(_rttMs)
                : QCoreApplication::translate("MeetingUI", "Connecting");
            _nodeLatencyBtn->setText(
                QCoreApplication::translate("MeetingUI", "LiveKit · Self-Hosted  %1").arg(pingStr));
        } else {
            _nodeLatencyBtn->setText(QCoreApplication::translate("MeetingUI", "LiveKit · Self-Hosted  Idle"));
        }
    }

    if (_tier2Container) {
        _tier2Container->setVisible(inVoice);
    }
    syncCameraButtonVisibility();
    syncCameraButtonState();

    // Skip updating hidden Tier 2 texts/styles to obey Heap Guard (zero hidden layout/font churn)
    if (inVoice && _tier2Container) {
        const QString chName = _voiceSession->activeChannelName().trimmed().isEmpty()
            ? QCoreApplication::translate("MeetingUI", "Voice Channel")
            : _voiceSession->activeChannelName();
        const QFontMetrics fm(_activeChannelLinkBtn->font());
        _activeChannelLinkBtn->setText(fm.elidedText(chName, Qt::ElideRight, 155));

        const bool sharing = _voiceSession->isScreenSharing();
        _screenShareBtn->setText(sharing
            ? QCoreApplication::translate("MeetingUI", "Stop Sharing")
            : QCoreApplication::translate("MeetingUI", "Screen Share"));
    }

    updateInputModeButtonText();
    updatePttPermissionHint();
    refreshTheme();
}

void ChannelVoiceConsoleWidget::syncCameraButtonState() {
    if (!_cameraBtn) return;
    const bool active = _voiceSession && _voiceSession->isCameraEnabled();
    const bool requested = _voiceSession && _voiceSession->isCameraRequested();
    const auto action = active ? QCoreApplication::translate("MeetingUI", "Turn Off Camera")
        : requested ? QCoreApplication::translate("MeetingUI", "Cancel camera startup")
                    : QCoreApplication::translate("MeetingUI", "Turn On Camera");
    _cameraBtn->setAccessibleName(action);
    _cameraBtn->setToolTip(action);
    {
        const QSignalBlocker projecting(_cameraBtn);
        _cameraBtn->setChecked(active);
    }
    _cameraBtn->setEnabled(requested || (_voiceSession && _voiceSession->canStartCamera()));
}

void ChannelVoiceConsoleWidget::syncCameraButtonVisibility() {
    if (!_cameraBtn) {
        return;
    }
    const bool showCam = OpenMeeting::SessionManager::instance().mediaPreferences().showChannelCameraButton;
    if (_cameraBtn->isHidden() == showCam) {
        _cameraBtn->setHidden(!showCam);
    }
}

void ChannelVoiceConsoleWidget::handleToggleAiDenoise() {
    auto &session = OpenMeeting::SessionManager::instance();
    auto prefs = session.mediaPreferences();
    _aiDenoiseEnabled = !_aiDenoiseEnabled;
    prefs.noiseSuppression = _aiDenoiseEnabled;
    if (_aiDenoiseEnabled && prefs.noiseSuppressionMode == livekit::NoiseSuppressionMode::Off) {
        prefs.noiseSuppressionMode = livekit::NoiseSuppressionMode::AiEnhanced;
    }
    session.setMediaPreferences(prefs);
    if (_voiceSession && _voiceSession->coordinator()) {
        _voiceSession->coordinator()->applyAudioDenoiseMode(
            _aiDenoiseEnabled ? prefs.noiseSuppressionMode : livekit::NoiseSuppressionMode::Off,
            prefs.audioDenoisePluginId);
    }
    refreshTheme();
}

void ChannelVoiceConsoleWidget::handleToggleRecording() {
    if (!_voiceSession || !_voiceSession->isInVoiceChannel()) {
        return;
    }
    if (_voiceSession->isLocalRecordingActive()) {
        _voiceSession->stopLocalRecording();
    } else {
        QString baseDir = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
        if (baseDir.isEmpty()) {
            baseDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        }
        QDir dir(baseDir + QStringLiteral("/CohavoraRecordings"));
        dir.mkpath(QStringLiteral("."));
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
        const QString outPath = dir.filePath(QStringLiteral("channel_voice_%1.wav").arg(stamp));
        _voiceSession->startLocalRecording(outPath);
    }
    syncFromVoiceSession();
}

void ChannelVoiceConsoleWidget::showRtcNodeDetailsPopover() {
    if (_rtcPopover) {
        _rtcPopover->hide();
        MeetingUI::Platform::DisconnectUiaForWidgetTree(_rtcPopover);
        MeetingUI::Platform::ScheduleUiaIdleCleanup();
        _rtcPopover->deleteLater();
        _rtcPopover = nullptr;
        return;
    }
    const auto pal = ChannelUi::resolvePalette();
    auto *pop = new ChannelUi::ChannelPopupFrame(this);
    pop->setObjectName(QStringLiteral("channelRtcNodeDetailsPopover"));
    pop->setAccessibleName(QCoreApplication::translate("MeetingUI", "RTC Live Connection Quality Popover"));
    pop->setCornerRadius(10.0);
    pop->setFixedWidth(268);

    auto *lay = new QVBoxLayout(pop);
    lay->setContentsMargins(18, 16, 18, 16);
    lay->setSpacing(6);

    auto *title = new QLabel(QCoreApplication::translate("MeetingUI", "RTC Live Connection Quality"), pop);
    title->setFont(ChannelUi::pixelFont(13, QFont::Bold));
    title->setStyleSheet(QStringLiteral("color: %1; border: none; background: transparent;").arg(pal.textPrimary.name()));
    lay->addWidget(title);

    const bool inVoice = _voiceSession && _voiceSession->isInVoiceChannel();
    const QString statusLine = inVoice
        ? QCoreApplication::translate("MeetingUI", "Channel: %1\nRound-Trip Time (RTT): %2 ms\nUplink Loss: %3%   Downlink Loss: %4%\nCodec: %5")
              .arg(_voiceSession->activeChannelName())
              .arg(_rttMs)
              .arg(QString::number(_uplinkLossPct, 'f', 1))
              .arg(QString::number(_downlinkLossPct, 'f', 1))
              .arg(_codecSummary.isEmpty() ? QStringLiteral("Opus 48kHz / WebRTC") : _codecSummary)
        : QCoreApplication::translate("MeetingUI", "Currently idle (no active audio/video connection).\nDouble-click any voice channel to join the LiveKit node instantly.");

    auto *body = new QLabel(statusLine, pop);
    body->setWordWrap(true);
    body->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    body->setStyleSheet(QStringLiteral("color: %1; border: none;").arg(pal.textSecondary.name()));
    lay->addWidget(body);

    _rtcPopover = pop;
    pop->adjustSize();
    const QPoint globalPos = _nodeLatencyBtn->mapToGlobal(QPoint(0, -pop->height() - 6));
    pop->move(globalPos);
    pop->show();
}

void ChannelVoiceConsoleWidget::showPttKeyBindDialog() {
    if (_pttCurrentlyHolding) {
        applyPttGate(false);
    }
    const QPointer<ChannelVoiceConsoleWidget> self(this);
    _capturingPttKey = true;
    const auto restoreGuard = qScopeGuard([self] {
        if (self) {
            self->_capturingPttKey = false;
        }
    });

    const QString curText = _pttMonitor && !_pttMonitor->bindingDisplayText().isEmpty()
        ? _pttMonitor->bindingDisplayText()
        : QStringLiteral("V");
    ChannelUi::ScopedHeapDialog<PttCaptureDialog> dlg(curText, window());
    if (dlg.exec() == QDialog::Accepted && self && dlg && dlg->hasCaptured()) {
        setPttBinding(dlg->capturedBinding());
        if (!_pttModeEnabled) {
            setPushToTalkMode(true);
        }
    }
}

void ChannelVoiceConsoleWidget::showAudioDeviceContextMenu(
        bool isInput,
        QPushButton *anchorBtn,
        const QPoint &localPos) {
    if (!anchorBtn) return;

    auto &session = OpenMeeting::SessionManager::instance();
    const auto prefs = session.mediaPreferences();
    const QString savedId = isInput ? prefs.microphoneDeviceId : prefs.speakerDeviceId;

    std::vector<livekit::AudioCaptureDeviceInfo> devices;
    try {
        devices = isInput
            ? livekit::AudioDeviceEnumerator::EnumerateInputDevices()
            : livekit::AudioDeviceEnumerator::EnumerateOutputDevices();
    } catch (...) {
        devices.clear();
    }

    bool savedExistsInList = false;
    if (!savedId.isEmpty()) {
        for (const auto &d : devices) {
            if (!d.id.empty() && QString::fromStdString(d.id) == savedId) {
                savedExistsInList = true;
                break;
            }
        }
    }

    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose, true);
    menu->setObjectName(isInput
        ? QStringLiteral("channelConsoleInputDeviceMenu")
        : QStringLiteral("channelConsoleOutputDeviceMenu"));
    const auto tone = AppTheme::effectiveTheme() == AppTheme::Theme::Dark
        ? AppTheme::Tone::Dark : AppTheme::Tone::Light;
    AppTheme::styleMenu(*menu, tone);

    auto *headerAct = menu->addAction(isInput
        ? QCoreApplication::translate("MeetingUI", "Input Device (Microphone)")
        : QCoreApplication::translate("MeetingUI", "Output Device (Speaker)"));
    headerAct->setEnabled(false);
    menu->addSeparator();

    auto *group = new QActionGroup(menu);
    group->setExclusive(true);

    auto *defaultAct = menu->addAction(
        QCoreApplication::translate("MeetingUI", "Default Device (System Default)"));
    defaultAct->setCheckable(true);
    defaultAct->setChecked(savedId.isEmpty() || !savedExistsInList);
    group->addAction(defaultAct);
    connect(defaultAct, &QAction::triggered, this, [isInput] {
        auto &s = OpenMeeting::SessionManager::instance();
        auto nextPrefs = s.mediaPreferences();
        if (isInput) {
            nextPrefs.microphoneDeviceId.clear();
        } else {
            nextPrefs.speakerDeviceId.clear();
        }
        s.setMediaPreferences(nextPrefs);
    });

    bool addedConcrete = false;
    for (const auto &dev : devices) {
        const QString devId = QString::fromStdString(dev.id);
        if (devId.isEmpty()) continue;
        if (!addedConcrete) {
            menu->addSeparator();
            addedConcrete = true;
        }
        QString label = QString::fromStdString(dev.name).trimmed();
        if (label.isEmpty()) {
            label = QCoreApplication::translate("MeetingUI", "Unnamed Device");
        }
        if (dev.is_default) {
            label += QStringLiteral(" ") + QCoreApplication::translate("MeetingUI", "(System Default)");
        }
        auto *act = menu->addAction(label);
        act->setCheckable(true);
        act->setChecked(!savedId.isEmpty() && savedId == devId);
        group->addAction(act);
        connect(act, &QAction::triggered, this, [isInput, devId] {
            auto &s = OpenMeeting::SessionManager::instance();
            auto nextPrefs = s.mediaPreferences();
            if (isInput) {
                nextPrefs.microphoneDeviceId = devId;
            } else {
                nextPrefs.speakerDeviceId = devId;
            }
            s.setMediaPreferences(nextPrefs);
        });
    }

    if (!addedConcrete) {
        auto *noneAct = menu->addAction(isInput
            ? QCoreApplication::translate("MeetingUI", "No microphone detected")
            : QCoreApplication::translate("MeetingUI", "No speaker detected"));
        noneAct->setEnabled(false);
    }

    menu->addSeparator();
    auto *moreAct = menu->addAction(
        QCoreApplication::translate("MeetingUI", "Audio & Device Settings..."));
    connect(moreAct, &QAction::triggered,
            this, &ChannelVoiceConsoleWidget::openAudioSettingsRequested);

    const QPoint popupPos = anchorBtn->rect().contains(localPos)
        ? anchorBtn->mapToGlobal(localPos)
        : anchorBtn->mapToGlobal(QPoint(0, -menu->sizeHint().height() - 4));
    menu->popup(popupPos);
}

void ChannelVoiceConsoleWidget::refreshTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = devicePixelRatioF();
    const bool inVoice = _voiceSession && _voiceSession->isInVoiceChannel();
    const bool deafened = _voiceSession && _voiceSession->isSelfDeafened();
    // Dual red active rule: when deafened is enabled, BOTH mic mute & deafen buttons show red active state!
    const bool micMuted = (_voiceSession && _voiceSession->isEffectiveMicMuted()) || deafened;

    if (_nodeLatencyBtn) {
        _nodeLatencyBtn->setFont(ChannelUi::pixelFont(12, QFont::Medium));
        _nodeLatencyBtn->setIcon(QIcon(_icons.pixmap(
            ChannelUi::Glyph::SignalBars, 13, inVoice ? pal.success : pal.textMuted, dpr)));
        _nodeLatencyBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 0 8px; text-align: left; outline: none; }"
            "QPushButton:hover { background: %4; }"
            "QPushButton:pressed { background: %5; }")
            .arg(ChannelUi::qss(pal.cardBg),
                 inVoice ? pal.success.name() : pal.textSecondary.name(),
                 ChannelUi::qss(pal.borderSubtle),
                 ChannelUi::qss(pal.hoverBg),
                 ChannelUi::qss(pal.selectedBg)));
    }

    auto styleToolBtn = [&](QPushButton *btn, ChannelUi::Glyph glyph, bool active) {
        if (!btn) return;
        const QColor fg = active ? pal.lime : pal.textSecondary;
        btn->setIcon(QIcon(_icons.pixmap(glyph, 14, fg, dpr)));
        btn->setIconSize(QSize(14, 14));
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; border: 1px solid %2; border-radius: 6px; outline: none; }"
            "QPushButton:hover { background: %3; }"
            "QPushButton:pressed { background: %4; }")
            .arg(active ? ChannelUi::qss(pal.limeSoft) : ChannelUi::qss(pal.cardBg),
                 active ? pal.lime.name() : ChannelUi::qss(pal.borderSubtle),
                 ChannelUi::qss(pal.hoverBg),
                 ChannelUi::qss(pal.selectedBg)));
    };

    const bool overlaySupported = MeetingUI::Platform::isGameOverlayClickThroughSupported();
    styleToolBtn(_aiDenoiseBtn, ChannelUi::Glyph::ShieldAi, _aiDenoiseEnabled);
    if (_gameOverlayBtn) {
        _gameOverlayBtn->setEnabled(overlaySupported);
        _gameOverlayBtn->setCursor(overlaySupported ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (overlaySupported) {
            styleToolBtn(_gameOverlayBtn, ChannelUi::Glyph::OverlayLayers, _gameOverlayActive);
        } else {
            _gameOverlayBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::OverlayLayers, 14, pal.textMuted, dpr)));
            _gameOverlayBtn->setIconSize(QSize(14, 14));
            _gameOverlayBtn->setStyleSheet(QStringLiteral(
                "QPushButton { background: %1; border: 1px solid %2; border-radius: 6px; outline: none; }")
                .arg(ChannelUi::qss(pal.cardAltBg), ChannelUi::qss(pal.borderSubtle)));
        }
    }
    styleToolBtn(_telemetryBtn, ChannelUi::Glyph::ActivityPulse, false);

    if (inVoice && _tier2Container) {
        _activeChannelLinkBtn->setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
        _activeChannelLinkBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::SignalBars, 14, pal.success, dpr)));
        _activeChannelLinkBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: transparent; color: %1; border: none; text-align: left; padding: 0 4px; outline: none; }"
            "QPushButton:hover { color: %2; }"
            "QPushButton:pressed { color: %3; }")
            .arg(pal.textPrimary.name(), pal.lime.name(), pal.limeHover.name()));

        _disconnectVoiceBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::PowerOff, 14, pal.danger, dpr)));
        _disconnectVoiceBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; border: none; border-radius: 6px; outline: none; }"
            "QPushButton:hover { background: %2; }"
            "QPushButton:pressed { background: %3; }")
            .arg(ChannelUi::qss(pal.dangerSoft),
                 ChannelUi::qss(Style::withOpacity(pal.danger, 0.28)),
                 ChannelUi::qss(Style::withOpacity(pal.danger, 0.38))));

        const bool sharing = _voiceSession->isScreenSharing();
        _screenShareBtn->setFont(ChannelUi::pixelFont(12, QFont::Bold));
        _screenShareBtn->setIcon(QIcon(_icons.pixmap(
            ChannelUi::Glyph::ScreenShare, 14, sharing ? Qt::white : pal.limeInk, dpr)));
        _screenShareBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 7px; padding: 0 8px; outline: none; }"
            "QPushButton:hover { background: %3; }"
            "QPushButton:pressed { background: %4; }")
            .arg(sharing ? pal.danger.name() : pal.lime.name(),
                 sharing ? QStringLiteral("#ffffff") : pal.limeInk.name(),
                 sharing ? pal.danger.darker(110).name() : pal.limeHover.name(),
                 sharing ? pal.danger.darker(122).name() : pal.lime.darker(112).name()));

        const bool camOn = _voiceSession->isCameraEnabled();
        styleToolBtn(_cameraBtn, camOn ? ChannelUi::Glyph::CameraOn : ChannelUi::Glyph::CameraOff, camOn);

        const bool recOn = _voiceSession->isLocalRecordingActive();
        _recordBtn->setIcon(QIcon(_icons.pixmap(
            ChannelUi::Glyph::RecordDot, 14, recOn ? pal.danger : pal.textSecondary, dpr)));
        _recordBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; border: 1px solid %2; border-radius: 6px; outline: none; }"
            "QPushButton:hover { background: %3; }"
            "QPushButton:pressed { background: %4; }")
            .arg(recOn ? ChannelUi::qss(pal.dangerSoft) : ChannelUi::qss(pal.cardBg),
                 recOn ? pal.danger.name() : ChannelUi::qss(pal.borderSubtle),
                 ChannelUi::qss(pal.hoverBg),
                 ChannelUi::qss(pal.selectedBg)));
    }

    const bool speakingHighlight = _localSpeaking || (_pttModeEnabled && _pttCurrentlyHolding);
    if (_inputModeBtn) {
        const QColor speakSoft = Style::withOpacity(pal.success, pal.dark ? 0.22 : 0.14);
        _inputModeBtn->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
        _inputModeBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 0 8px; outline: none; }"
            "QPushButton:hover { background: %4; }"
            "QPushButton:pressed { background: %5; }")
            .arg(speakingHighlight ? ChannelUi::qss(speakSoft) : ChannelUi::qss(pal.cardBg),
                 speakingHighlight ? pal.success.name() : pal.textPrimary.name(),
                 speakingHighlight ? pal.success.name() : ChannelUi::qss(pal.borderSubtle),
                 ChannelUi::qss(pal.hoverBg),
                 ChannelUi::qss(pal.selectedBg)));
    }
    if (_pttRebindArrowBtn) {
        _pttRebindArrowBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::ChevronDown, 11, pal.textMuted, dpr)));
        _pttRebindArrowBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; border: 1px solid %2; border-radius: 5px; outline: none; }"
            "QPushButton:hover { background: %3; }"
            "QPushButton:pressed { background: %4; }")
            .arg(ChannelUi::qss(pal.cardBg), ChannelUi::qss(pal.borderSubtle),
                 ChannelUi::qss(pal.hoverBg), ChannelUi::qss(pal.selectedBg)));
    }
    styleToolBtn(_audioSettingsBtn, ChannelUi::Glyph::Sliders, false);

    auto styleAudioMuteBtn = [&](QPushButton *btn, ChannelUi::Glyph glyph, bool redActive) {
        if (!btn) return;
        btn->setIcon(QIcon(_icons.pixmap(glyph, 15, redActive ? pal.danger : pal.textPrimary, dpr)));
        btn->setIconSize(QSize(15, 15));
        const QColor hoverBg = redActive
            ? Style::withOpacity(pal.danger, pal.dark ? 0.28 : 0.18)
            : pal.hoverBg;
        const QColor pressedBg = redActive
            ? Style::withOpacity(pal.danger, pal.dark ? 0.38 : 0.26)
            : pal.selectedBg;
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; border: 1px solid %2; border-radius: 6px; outline: none; }"
            "QPushButton:hover { background: %3; }"
            "QPushButton:pressed { background: %4; }")
            .arg(redActive ? ChannelUi::qss(pal.dangerSoft) : ChannelUi::qss(pal.cardBg),
                 redActive ? pal.danger.name() : ChannelUi::qss(pal.borderSubtle),
                 ChannelUi::qss(hoverBg),
                 ChannelUi::qss(pressedBg)));
    };

    styleAudioMuteBtn(
        _micMuteBtn,
        micMuted ? ChannelUi::Glyph::MicMuted : ChannelUi::Glyph::MicOpen,
        micMuted);
    styleAudioMuteBtn(
        _deafenBtn,
        deafened ? ChannelUi::Glyph::Deafened : ChannelUi::Glyph::HeadsetOpen,
        deafened);

    if (_pttPermissionHintLabel && !_pttPermissionHintLabel->isHidden()) {
        _pttPermissionHintLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent; padding: 2px 2px 0 2px;")
                .arg(pal.warning.name()));
    }

    update();
}

void ChannelVoiceConsoleWidget::retranslateUi() {
    setAccessibleName(QCoreApplication::translate("MeetingUI", "Three-Tier Voice and Device Console"));
    if (_nodeLatencyBtn) {
        _nodeLatencyBtn->setToolTip(QCoreApplication::translate("MeetingUI", "View RTC node latency, packet loss, and codec details"));
        _nodeLatencyBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "RTC Node and Latency Details"));
    }
    if (_aiDenoiseBtn) {
        _aiDenoiseBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Toggle AI Noise Suppression"));
        _aiDenoiseBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "AI Noise Suppression"));
    }
    if (_gameOverlayBtn) {
        const bool overlaySupported = MeetingUI::Platform::isGameOverlayClickThroughSupported();
        QString overlayTip;
        if (!overlaySupported) {
            const QString platformName = QGuiApplication::platformName().toLower();
            overlayTip = platformName.contains(QStringLiteral("wayland"))
                ? QCoreApplication::translate("MeetingUI", "In-game click-through overlay is not supported on Wayland yet")
                : QCoreApplication::translate("MeetingUI", "In-game click-through overlay is not supported in this display environment");
        } else {
#if defined(Q_OS_WIN)
            overlayTip = QCoreApplication::translate("MeetingUI", "Toggle In-Game Speaker Overlay (supports windowed and borderless fullscreen games)");
#else
            overlayTip = QCoreApplication::translate("MeetingUI", "Toggle In-Game Speaker Overlay");
#endif
        }
        _gameOverlayBtn->setToolTip(overlayTip);
        _gameOverlayBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Game Overlay Window"));
    }
    if (_telemetryBtn) {
        _telemetryBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Resource and Audio/Video Telemetry Monitor"));
        _telemetryBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Resource and Telemetry Monitor"));
    }
    if (_activeChannelLinkBtn) {
        _activeChannelLinkBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Return to Voice Channel and Screen Share Stage"));
        _activeChannelLinkBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Return to Active Voice Channel Stage"));
    }
    if (_disconnectVoiceBtn) {
        _disconnectVoiceBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Disconnect from Voice Channel"));
        _disconnectVoiceBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Disconnect Voice Channel"));
    }
    if (_screenShareBtn) {
        _screenShareBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Screen Share"));
    }
    syncCameraButtonState();
    if (_recordBtn) {
        _recordBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Start or Stop Local Voice Recording"));
        _recordBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Toggle Local Recording"));
    }
    if (_inputModeBtn) {
        _inputModeBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Click to switch Voice Activity / Push-to-Talk; right-click to rebind hotkey"));
        _inputModeBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Switch Voice Input Mode"));
    }
    if (_pttRebindArrowBtn) {
        _pttRebindArrowBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Change Push-to-Talk Hotkey"));
        _pttRebindArrowBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Change Push-to-Talk Hotkey"));
    }
    if (_audioSettingsBtn) {
        _audioSettingsBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Open Audio and Device Settings"));
        _audioSettingsBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Audio Settings"));
    }
    if (_micMuteBtn) {
        _micMuteBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Mute / Unmute Microphone (right-click to select input device)"));
        _micMuteBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Toggle Microphone Mute"));
    }
    if (_deafenBtn) {
        _deafenBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Deafen Audio (also mutes microphone; right-click to select output device)"));
        _deafenBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Toggle Deafen"));
    }
    updatePttPermissionHint();
}

void ChannelVoiceConsoleWidget::paintEvent(QPaintEvent *) {
    QPainter p(this);
    const auto pal = ChannelUi::resolvePalette();
    p.fillRect(rect(), pal.consoleBg);
    p.setPen(pal.borderSubtle);
    p.drawLine(0, 0, width(), 0);
}

} // namespace MeetingUI
