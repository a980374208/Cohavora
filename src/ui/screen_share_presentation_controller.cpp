// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/screen_share_presentation_controller.h"

#include "src/ui/floating_live_caption_window.h"
#include "src/ui/floating_tool_panel_window.h"
#include "src/ui/screen_share_toolbar_window.h"

#include <QtCore/QMetaObject>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtWidgets/QWidget>

#include <algorithm>
#include <cmath>
#include <limits>

namespace MeetingUI {
namespace {

constexpr std::uint32_t kActiveBorderArgb = 0xEB22C55E;
constexpr std::uint32_t kPausedBorderArgb = 0xEBF59E0B;

QScreen *findScreenContainingPhysicalPoint(int physX, int physY) {
    QScreen *bestScreen = nullptr;
    int bestDistance = std::numeric_limits<int>::max();
    const QPoint target(physX, physY);

    for (QScreen *screen : QGuiApplication::screens()) {
        if (!screen) continue;
        const auto physical = Platform::QueryMonitorPhysicalBounds(screen->name());
        QRect bounds;
        if (physical.valid && physical.physicalWidth > 0 && physical.physicalHeight > 0) {
            bounds = QRect(physical.physicalLeft, physical.physicalTop,
                physical.physicalWidth, physical.physicalHeight);
        } else {
            const qreal dpr = std::max<qreal>(1.0, screen->devicePixelRatio());
            const QRect logical = screen->geometry();
            bounds = QRect(qRound(logical.x() * dpr), qRound(logical.y() * dpr),
                qRound(logical.width() * dpr), qRound(logical.height() * dpr));
        }
        if (bounds.contains(target)) {
            return screen;
        }
        const QPoint center = bounds.center();
        const int dist = (center - target).manhattanLength();
        if (dist < bestDistance) {
            bestDistance = dist;
            bestScreen = screen;
        }
    }
    return bestScreen;
}

bool isSharingOrSwitchingState(livekit::ScreenShareState state, bool switching, bool preserving) {
    if (state == livekit::ScreenShareState::Active) return true;
    if (switching || preserving) {
        return state == livekit::ScreenShareState::Stopping ||
            state == livekit::ScreenShareState::Starting ||
            state == livekit::ScreenShareState::AwaitingPermission;
    }
    return false;
}

} // namespace

ScreenSharePresentationController::ScreenSharePresentationController(HostHooks hooks, QObject *parent)
    : QObject(parent)
    , _hooks(std::move(hooks)) {
    _windowTrackTimer = new QTimer(this);
    _windowTrackTimer->setInterval(250);
    connect(_windowTrackTimer, &QTimer::timeout, this, &ScreenSharePresentationController::trackedWindowChanged);
}

ScreenSharePresentationController::~ScreenSharePresentationController() {
    shutdown(false);
}

void ScreenSharePresentationController::setEnabled(bool enabled) {
    if (_enabled == enabled) return;
    _enabled = enabled;
    evaluateState();
}

void ScreenSharePresentationController::setPreferences(const OpenMeeting::MediaPreferences &prefs) {
    const auto prevMode = _prefs.screenSharePresentationMode;
    const bool prevExclude = _prefs.screenShareExcludeSelfWindows;
    const bool prevShowVideo = _prefs.screenShareShowFloatingVideo;
    const auto prevVideoMode = _prefs.screenShareFloatingVideoMode;
    const bool wasFloating = _floatingModeActive;

    _prefs = prefs;
    if (prefs.screenSharePresentationMode != prevMode) {
        _userRestoredMainWindow = false;
    }
    if (prefs.screenShareShowFloatingVideo != prevShowVideo ||
        prefs.screenShareFloatingVideoMode != prevVideoMode) {
        _floatingVideoHiddenForSession = false;
        _sessionVideoModeOverride.reset();
    }
    if (_toolbar) {
        _toolbar->setAutoCollapseEnabled(_prefs.screenShareAutoCollapseToolbar);
    }
    evaluateState();
    syncCaptureExclusion();
    if (_floatingModeActive == wasFloating &&
        ((_floatingModeActive &&
          (prefs.screenShareShowFloatingVideo != prevShowVideo ||
           prefs.screenShareFloatingVideoMode != prevVideoMode)) ||
         prefs.screenShareExcludeSelfWindows != prevExclude)) {
        if (_hooks.onFloatingModeChanged) {
            _hooks.onFloatingModeChanged();
        }
    }
}

void ScreenSharePresentationController::onScreenShareSnapshot(const livekit::ScreenShareSnapshot &snapshot) {
    const auto prevState = _snapshot.state;
    _snapshot = snapshot;

    if (snapshot.switching_source && _floatingModeActive) {
        _preservingFloatingAcrossSwitch = true;
    } else if (snapshot.state == livekit::ScreenShareState::Active ||
               snapshot.state == livekit::ScreenShareState::Idle ||
               snapshot.state == livekit::ScreenShareState::Failed ||
               (snapshot.state == livekit::ScreenShareState::Stopping && !snapshot.switching_source)) {
        _preservingFloatingAcrossSwitch = false;
    }

    const bool enteredFreshShare = (snapshot.state == livekit::ScreenShareState::Active) &&
        ((prevState == livekit::ScreenShareState::Idle || prevState == livekit::ScreenShareState::Failed) ||
         (snapshot.run_id != _activeRunId && !_floatingModeActive));

    if (snapshot.state == livekit::ScreenShareState::Active) {
        if (enteredFreshShare) {
            _userRestoredMainWindow = false;
            _floatingVideoHiddenForSession = false;
            _liveCaptionDismissedForSession = false;
            _sessionVideoModeOverride.reset();
        }
        if (snapshot.run_id != 0) {
            _activeRunId = snapshot.run_id;
        }
    } else if (!isSharingOrSwitchingState(snapshot.state, snapshot.switching_source, _preservingFloatingAcrossSwitch)) {
        _activeRunId = 0;
        _userRestoredMainWindow = false;
        _floatingVideoHiddenForSession = false;
        _liveCaptionDismissedForSession = false;
        _sessionVideoModeOverride.reset();
    }

    evaluateState();
    if (enteredFreshShare && _toolbar) {
        _toolbar->resetElapsedTimer();
    }
}

void ScreenSharePresentationController::onMainWindowStateChanged() {
    if (_applyingMainWindowState || !_hooks.mainWindow) return;
    if (_floatingModeActive && !_hooks.mainWindow->isMinimized()) {
        // User restored the main meeting window from taskbar or window switcher.
        restoreMainWindowFromShare(true);
    }
}

void ScreenSharePresentationController::setMediaState(
    bool muted, bool videoEnabled, bool available, bool systemAudioAvailable) {
    if (_audioMuted == muted && _videoEnabled == videoEnabled && _mediaAvailable == available &&
        _systemAudioAvailable == systemAudioAvailable) return;
    _audioMuted = muted;
    _videoEnabled = videoEnabled;
    _mediaAvailable = available;
    _systemAudioAvailable = systemAudioAvailable;
    if (_toolbar) syncToolbarState();
}

void ScreenSharePresentationController::setEncrypted(bool encrypted) {
    _encrypted = encrypted;
    if (_toolbar) _toolbar->setEncrypted(encrypted);
}

void ScreenSharePresentationController::setAnnotationAvailable(bool available) {
    _annotationAvailable = available;
    if (_toolbar) _toolbar->setAnnotationAvailable(available);
}

void ScreenSharePresentationController::setAnnotationActive(bool active) {
    _annotationActive = active;
    if (_toolbar) _toolbar->setAnnotationActive(active);
}

void ScreenSharePresentationController::setRemoteControlActive(bool active, const QString &status) {
    _remoteControlActive = active;
    _remoteControlStatus = status;
    if (_toolbar) _toolbar->setRemoteControlActive(active, status);
}

void ScreenSharePresentationController::setParticipantCount(int count) {
    _participantCount = count;
    if (_toolbar) _toolbar->setParticipantCount(count);
}

void ScreenSharePresentationController::setRaisedHandCount(int count) {
    if (_raisedHandCount == count) return;
    _raisedHandCount = count;
    if (_toolbar) _toolbar->setRaisedHandCount(count);
}

void ScreenSharePresentationController::setChatUnreadCount(int count) {
    _chatUnreadCount = count;
    if (_toolbar) _toolbar->setChatUnreadCount(count);
}

void ScreenSharePresentationController::setLiveCaption(const QString &primary, const QString &secondary) {
    _captionPrimary = primary;
    _captionSecondary = secondary;
    syncFloatingCaptionVisibility();
}

void ScreenSharePresentationController::clearLiveCaption() {
    _captionPrimary.clear();
    _captionSecondary.clear();
    if (_captionWindow) _captionWindow->clearCaption();
}

void ScreenSharePresentationController::toggleFloatingToolPanel(
    int sidebarId,
    QWidget *sidebarWidget,
    const QString &title,
    QWidget *restoreParent) {
    if (!_floatingModeActive || !sidebarWidget || sidebarId == 0) return;
    if (_toolPanel && _toolPanel->isVisible() && _toolPanelSidebarId == sidebarId) {
        closeFloatingToolPanel(true);
        return;
    }

    if (!_toolPanel) {
        _toolPanel = std::make_unique<FloatingToolPanelWindow>(nullptr);
        if (_hooks.mainWindow) {
            _toolPanel->setAttribute(
                Qt::WA_DontShowOnScreen,
                _hooks.mainWindow->testAttribute(Qt::WA_DontShowOnScreen));
        }
        connect(_toolPanel.get(), &FloatingToolPanelWindow::closeRequested, this, [this] {
            closeFloatingToolPanel(true);
        });
        connect(_toolPanel.get(), &FloatingToolPanelWindow::restoreMainWindowRequested, this, [this] {
            restoreMainWindowFromShare(true);
        });
    }

    if (_toolPanel->hostedWidget() && _toolPanelSidebarId != 0 && _toolPanelSidebarId != sidebarId) {
        const int previousId = _toolPanelSidebarId;
        _toolPanel->takeHostedWidget();
        _toolPanelSidebarId = 0;
        if (_hooks.onDockSidebarBackToMain) _hooks.onDockSidebarBackToMain(previousId);
    }

    _toolPanelSidebarId = sidebarId;
    _toolPanel->setExcludeFromCapture(shouldExcludeSelfWindows());
    _toolPanel->setHostedWidget(sidebarWidget, title, restoreParent);
    _toolPanel->positionNear(_toolbar ? _toolbar->geometry() : QRect(), resolveSharedScreen());
    _toolPanel->show();
    _toolPanel->raise();
    _toolPanel->activateWindow();
    syncToolbarState();
}

void ScreenSharePresentationController::closeFloatingToolPanel(bool notifyHost) {
    const int prevId = _toolPanelSidebarId;
    _toolPanelSidebarId = 0;
    if (_toolPanel) {
        _toolPanel->takeHostedWidget();
        _toolPanel->hide();
    }
    if (notifyHost && prevId != 0 && _hooks.onDockSidebarBackToMain) {
        _hooks.onDockSidebarBackToMain(prevId);
    }
    syncToolbarState();
}

int ScreenSharePresentationController::floatingToolPanelSidebarId() const {
    return _toolPanel && _toolPanel->isVisible() ? _toolPanelSidebarId : 0;
}

bool ScreenSharePresentationController::hasFloatingToolPanel() const {
    return _toolPanel && _toolPanel->isVisible() && _toolPanelSidebarId != 0;
}

bool ScreenSharePresentationController::shouldExcludeSelfWindows() const {
    return _prefs.screenShareExcludeSelfWindows;
}

bool ScreenSharePresentationController::shouldShowFloatingVideo() const {
    return effectiveFloatingVideoMode() != OpenMeeting::ScreenShareFloatingVideoMode::Hidden;
}

bool ScreenSharePresentationController::isSingleSpeakerFloatingMode() const {
    return effectiveFloatingVideoMode() == OpenMeeting::ScreenShareFloatingVideoMode::ActiveSpeaker;
}

OpenMeeting::ScreenShareFloatingVideoMode ScreenSharePresentationController::effectiveFloatingVideoMode() const {
    if (!_floatingModeActive || _floatingVideoHiddenForSession) {
        return OpenMeeting::ScreenShareFloatingVideoMode::Hidden;
    }
    if (_sessionVideoModeOverride.has_value()) {
        return *_sessionVideoModeOverride;
    }
    if (!_prefs.screenShareShowFloatingVideo) {
        return OpenMeeting::ScreenShareFloatingVideoMode::Hidden;
    }
    return _prefs.screenShareFloatingVideoMode;
}

void ScreenSharePresentationController::setFloatingVideoHiddenForSession(bool hidden) {
    if (_floatingVideoHiddenForSession == hidden) return;
    _floatingVideoHiddenForSession = hidden;
    syncToolbarState();
    if (_hooks.onFloatingModeChanged) _hooks.onFloatingModeChanged();
}

void ScreenSharePresentationController::setFloatingVideoModeForSession(OpenMeeting::ScreenShareFloatingVideoMode mode) {
    if (mode == OpenMeeting::ScreenShareFloatingVideoMode::Hidden) {
        _floatingVideoHiddenForSession = true;
    } else {
        _floatingVideoHiddenForSession = false;
        _sessionVideoModeOverride = mode;
    }
    syncToolbarState();
    if (_hooks.onFloatingModeChanged) _hooks.onFloatingModeChanged();
}

QWidget *ScreenSharePresentationController::preferredDialogParent() const {
    if (!_hooks.mainWindow || (_hooks.mainWindow->isMinimized() || _floatingModeActive)) {
        if (_toolbar && _toolbar->isVisible()) return _toolbar.get();
        return nullptr;
    }
    return _hooks.mainWindow;
}

QScreen *ScreenSharePresentationController::sharedTargetScreen() const {
    return resolveSharedScreen();
}

void ScreenSharePresentationController::restoreMainWindowFromShare(bool dueToUserRestore) {
    if (dueToUserRestore) {
        _userRestoredMainWindow = true;
    }
    exitFloatingMode(true);
    if (dueToUserRestore && _hooks.mainWindow && _hooks.mainWindow->isMinimized()) {
        _hooks.mainWindow->setWindowState(_hooks.mainWindow->windowState() & ~Qt::WindowMinimized);
        _hooks.mainWindow->raise();
        _hooks.mainWindow->activateWindow();
    }
    syncBorderOverlay();
}

void ScreenSharePresentationController::shutdown(bool restoreMainWindow) {
    _preservingFloatingAcrossSwitch = false;
    _windowWatcher.reset();
    _watchedWindowId = 0;
    if (_windowTrackTimer) _windowTrackTimer->stop();
    if (_borderOverlay) {
        _borderOverlay->setVisible(false);
        _borderOverlay.reset();
    }
    if (_toolPanel) {
        const int dockedId = _toolPanelSidebarId;
        _toolPanelSidebarId = 0;
        _toolPanel->takeHostedWidget();
        _toolPanel->hide();
        if (dockedId != 0 && _hooks.onDockSidebarBackToMain) {
            _hooks.onDockSidebarBackToMain(dockedId);
        }
        _toolPanel.reset();
    }
    if (_captionWindow) {
        _captionWindow->hide();
        _captionWindow.reset();
    }
    if (_toolbar) {
        _toolbar->hide();
        _toolbar.reset();
    }
    if (restoreMainWindow && _mainWindowMinimizedByController && _hooks.mainWindow) {
        _applyingMainWindowState = true;
        if (_hooks.mainWindow->isMinimized()) {
            if (_savedMainStates.testFlag(Qt::WindowMaximized)) {
                _hooks.mainWindow->showMaximized();
            } else {
                _hooks.mainWindow->showNormal();
            }
            if (_savedMainGeometry.isValid() && !_savedMainStates.testFlag(Qt::WindowMaximized)) {
                _hooks.mainWindow->setGeometry(_savedMainGeometry);
            }
        }
        _applyingMainWindowState = false;
    }
    _mainWindowMinimizedByController = false;
    _floatingModeActive = false;
}

void ScreenSharePresentationController::evaluateState() {
    syncWindowBoundsWatcher();
    const bool desiredFloating = computeDesiredFloatingMode();
    if (desiredFloating != _floatingModeActive) {
        if (desiredFloating) {
            enterFloatingMode(true);
        } else {
            exitFloatingMode(true);
        }
    } else if (_floatingModeActive) {
        syncToolbarState();
    }
    syncBorderOverlay();
    syncFloatingCaptionVisibility();
    syncCaptureExclusion();
}

bool ScreenSharePresentationController::computeDesiredFloatingMode() const {
    if (!_enabled || _userRestoredMainWindow) return false;
    if (!isSharingOrSwitchingState(_snapshot.state, _snapshot.switching_source, _preservingFloatingAcrossSwitch)) {
        return false;
    }
    switch (_prefs.screenSharePresentationMode) {
    case OpenMeeting::ScreenSharePresentationMode::KeepMainWindow:
        return false;
    case OpenMeeting::ScreenSharePresentationMode::AlwaysFloating:
        return true;
    case OpenMeeting::ScreenSharePresentationMode::SmartMultiMonitor:
    default: {
        const auto screens = QGuiApplication::screens();
        if (screens.size() <= 1) return true;
        QScreen *mainScreen = _hooks.mainWindow ? _hooks.mainWindow->screen() : nullptr;
        QScreen *sharedScreen = resolveSharedScreen();
        if (!mainScreen || !sharedScreen) return true;
        return sharedScreen == mainScreen;
    }
    }
}

void ScreenSharePresentationController::enterFloatingMode(bool) {
    if (_floatingModeActive) return;
    _floatingModeActive = true;

    if (_hooks.mainWindow && !_hooks.mainWindow->isMinimized()) {
        _savedMainStates = _hooks.mainWindow->windowState();
        _savedMainGeometry = _hooks.mainWindow->normalGeometry();
        _mainWindowMinimizedByController = true;
        _applyingMainWindowState = true;
        _hooks.mainWindow->showMinimized();
        _applyingMainWindowState = false;
    }

    ensureToolbarCreated();
    syncToolbarState();
    if (_toolbar) {
        _toolbar->setTargetScreen(resolveSharedScreen());
        _toolbar->show();
        _toolbar->raise();
    }

    if (_hooks.onFloatingModeChanged) {
        _hooks.onFloatingModeChanged();
    }
}

void ScreenSharePresentationController::exitFloatingMode(bool restoreMainWindow) {
    if (!_floatingModeActive && !_mainWindowMinimizedByController) return;
    _floatingModeActive = false;

    closeFloatingToolPanel(true);
    if (_captionWindow) _captionWindow->hide();
    if (_toolbar) _toolbar->hide();

    if (restoreMainWindow && _mainWindowMinimizedByController && _hooks.mainWindow) {
        _applyingMainWindowState = true;
        if (_hooks.mainWindow->isMinimized()) {
            if (_savedMainStates.testFlag(Qt::WindowMaximized)) {
                _hooks.mainWindow->showMaximized();
            } else {
                _hooks.mainWindow->showNormal();
            }
            if (_savedMainGeometry.isValid() && !_savedMainStates.testFlag(Qt::WindowMaximized)) {
                _hooks.mainWindow->setGeometry(_savedMainGeometry);
            }
        }
        _hooks.mainWindow->raise();
        _hooks.mainWindow->activateWindow();
        _applyingMainWindowState = false;
    }
    _mainWindowMinimizedByController = false;

    if (_hooks.onToolbarGeometryChanged) {
        _hooks.onToolbarGeometryChanged(QRect());
    }
    if (_hooks.onFloatingModeChanged) {
        _hooks.onFloatingModeChanged();
    }
}

void ScreenSharePresentationController::ensureToolbarCreated() {
    if (_toolbar) return;
    _toolbar = std::make_unique<ScreenShareToolbarWindow>(nullptr);
    if (_hooks.mainWindow) {
        _toolbar->setAttribute(
            Qt::WA_DontShowOnScreen,
            _hooks.mainWindow->testAttribute(Qt::WA_DontShowOnScreen));
    }
    _toolbar->setAutoCollapseEnabled(_prefs.screenShareAutoCollapseToolbar);
    _toolbar->setExcludeFromCapture(shouldExcludeSelfWindows());

    connect(_toolbar.get(), &ScreenShareToolbarWindow::audioToggleRequested, this, [this] {
        if (_hooks.onAudioToggle) _hooks.onAudioToggle();
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::audioDeviceMenuRequested, this, [this](const QPoint &p) {
        if (_hooks.onAudioDeviceMenu) _hooks.onAudioDeviceMenu(p);
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::speakerDeviceMenuRequested, this, [this](const QPoint &p) {
        if (_hooks.onSpeakerDeviceMenu) _hooks.onSpeakerDeviceMenu(p);
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::videoToggleRequested, this, [this] {
        if (_hooks.onVideoToggle) _hooks.onVideoToggle();
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::videoDeviceMenuRequested, this, [this](const QPoint &p) {
        if (_hooks.onVideoDeviceMenu) _hooks.onVideoDeviceMenu(p);
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::pauseToggled, this, [this](bool paused) {
        if (_hooks.onPauseToggled) _hooks.onPauseToggled(paused);
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::switchShareRequested, this, [this] {
        if (_hooks.onSwitchShare) _hooks.onSwitchShare();
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::annotateToggled, this, [this](bool active) {
        if (_hooks.onAnnotateToggled) _hooks.onAnnotateToggled(active);
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::participantsRequested, this, [this] {
        if (_hooks.onParticipantsRequested) _hooks.onParticipantsRequested();
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::chatRequested, this, [this] {
        if (_hooks.onChatRequested) _hooks.onChatRequested();
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::copilotRequested, this, [this] {
        if (_hooks.onCopilotRequested) _hooks.onCopilotRequested();
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::systemAudioRequested, this, [this] {
        if (_hooks.onSystemAudioRequested) _hooks.onSystemAudioRequested();
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::shareQualityRequested, this, [this] {
        if (_hooks.onShareQualityRequested) _hooks.onShareQualityRequested();
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::stopRemoteControlRequested, this, [this] {
        if (_hooks.onStopRemoteControl) _hooks.onStopRemoteControl();
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::floatingVideoModeSelected, this,
        [this](OpenMeeting::ScreenShareFloatingVideoMode mode) {
            setFloatingVideoModeForSession(mode);
        });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::floatingVideoShowToggled, this, [this](bool show) {
        setFloatingVideoHiddenForSession(!show);
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::restoreMainWindowRequested, this, [this] {
        restoreMainWindowFromShare(true);
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::openShareSettingsRequested, this, [this] {
        if (_hooks.onOpenShareSettings) _hooks.onOpenShareSettings();
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::stopShareRequested, this, [this] {
        if (_hooks.onStopShare) _hooks.onStopShare();
    });
    connect(_toolbar.get(), &ScreenShareToolbarWindow::geometryChanged, this, [this](const QRect &rect) {
        if (_hooks.onToolbarGeometryChanged) _hooks.onToolbarGeometryChanged(rect);
    });
}

void ScreenSharePresentationController::syncToolbarState() {
    if (!_toolbar) return;
    _toolbar->setTargetScreen(resolveSharedScreen());
    _toolbar->setExcludeFromCapture(shouldExcludeSelfWindows());
    _toolbar->setAutoCollapseEnabled(_prefs.screenShareAutoCollapseToolbar);
    _toolbar->setPaused(_snapshot.paused);
    _toolbar->setSwitchingSource(_snapshot.switching_source || _preservingFloatingAcrossSwitch);
    _toolbar->setAudioState(_audioMuted, _mediaAvailable);
    _toolbar->setVideoState(_videoEnabled, _mediaAvailable);
    _toolbar->setEncrypted(_encrypted);
    _toolbar->setAnnotationAvailable(_annotationAvailable || _snapshot.annotation_binding.has_value());
    _toolbar->setAnnotationActive(_annotationActive);
    _toolbar->setRemoteControlActive(_remoteControlActive, _remoteControlStatus);
    _toolbar->setParticipantCount(_participantCount);
    _toolbar->setRaisedHandCount(_raisedHandCount);
    _toolbar->setChatUnreadCount(_chatUnreadCount);
    _toolbar->setActiveSidebar(floatingToolPanelSidebarId());
    const bool sysAudioAvail = _systemAudioAvailable && _snapshot.state == livekit::ScreenShareState::Active;
    const bool sysAudioActive = _snapshot.audio_state == livekit::ScreenShareAudioState::Active ||
        _snapshot.audio_state == livekit::ScreenShareAudioState::Starting;
    _toolbar->setSystemAudioState(
        sysAudioAvail,
        sysAudioActive,
        _snapshot.audio_muted,
        QString::fromStdString(_snapshot.audio_output_name));
    _toolbar->setFloatingVideoVisible(shouldShowFloatingVideo());
    _toolbar->setFloatingVideoMode(effectiveFloatingVideoMode());
}

void ScreenSharePresentationController::syncFloatingCaptionVisibility() {
    const bool shouldShow = _floatingModeActive &&
        !_liveCaptionDismissedForSession &&
        !_captionPrimary.trimmed().isEmpty();
    if (!shouldShow) {
        if (_captionWindow) _captionWindow->hide();
        return;
    }
    if (!_captionWindow) {
        _captionWindow = std::make_unique<FloatingLiveCaptionWindow>(nullptr);
        if (_hooks.mainWindow) {
            _captionWindow->setAttribute(
                Qt::WA_DontShowOnScreen,
                _hooks.mainWindow->testAttribute(Qt::WA_DontShowOnScreen));
        }
        connect(_captionWindow.get(), &FloatingLiveCaptionWindow::hideRequested, this, [this] {
            _liveCaptionDismissedForSession = true;
            if (_captionWindow) _captionWindow->hide();
        });
    }
    _captionWindow->setExcludeFromCapture(shouldExcludeSelfWindows());
    _captionWindow->setTargetScreen(resolveSharedScreen());
    _captionWindow->setCaption(_captionPrimary, _captionSecondary);
    if (!_captionWindow->isVisible()) {
        _captionWindow->show();
    }
}

void ScreenSharePresentationController::syncCaptureExclusion() {
    const bool exclude = shouldExcludeSelfWindows();
    if (_toolbar) _toolbar->setExcludeFromCapture(exclude);
    if (_toolPanel) _toolPanel->setExcludeFromCapture(exclude);
    if (_captionWindow) _captionWindow->setExcludeFromCapture(exclude);
}

void ScreenSharePresentationController::syncWindowBoundsWatcher() {
    const bool track = _enabled && _snapshot.state == livekit::ScreenShareState::Active &&
        _snapshot.source_kind == livekit::DesktopSourceKind::Window &&
        Platform::QueryShareOverlayCapabilities().windowRegionBorder;
    const auto id = track ? _snapshot.source_id : 0;
    if (_watchedWindowId == id) return;
    _windowWatcher.reset();
    _windowTrackTimer->stop();
    _trackedBounds = {};
    _trackedScreen.clear();
    _watchedWindowId = id;
    if (!id) return;

    readTrackedWindowBounds();
    QPointer<ScreenSharePresentationController> self(this);
    _windowWatcher = Platform::CreateWindowBoundsWatcher(id, [self, id] {
        if (self) QMetaObject::invokeMethod(self.data(), [self, id] {
            if (self && self->_watchedWindowId == id) self->trackedWindowChanged();
        }, Qt::QueuedConnection);
    });
    if (!_windowWatcher) _windowTrackTimer->start();
}

bool ScreenSharePresentationController::readTrackedWindowBounds() {
    const auto bounds = Platform::QueryTrackedWindowBounds(_watchedWindowId);
    if (bounds == _trackedBounds) return false;
    _trackedBounds = bounds;
    if (!bounds.visible || bounds.minimized || !bounds.valid) return false;
    auto *screen = findScreenContainingPhysicalPoint(
        bounds.physicalLeft + bounds.physicalWidth / 2,
        bounds.physicalTop + bounds.physicalHeight / 2);
    const bool changed = screen != _trackedScreen;
    _trackedScreen = screen;
    return changed;
}

void ScreenSharePresentationController::trackedWindowChanged() {
    if (!_watchedWindowId) return;
    if (readTrackedWindowBounds()) evaluateState();
    else syncBorderOverlay();
}

void ScreenSharePresentationController::syncBorderOverlay() {
    const auto caps = Platform::QueryShareOverlayCapabilities();
    const bool showBorder = _enabled &&
        _snapshot.state == livekit::ScreenShareState::Active &&
        _prefs.screenShareShowRegionBorder &&
        !_snapshot.system_border_active &&
        ((_snapshot.source_kind == livekit::DesktopSourceKind::Screen && caps.screenRegionBorder) ||
         (_snapshot.source_kind == livekit::DesktopSourceKind::Window && caps.windowRegionBorder));

    if (!showBorder) {
        if (_borderOverlay) _borderOverlay->setVisible(false);
        return;
    }

    if (!_borderOverlay) {
        _borderOverlay = Platform::CreateShareBorderOverlay();
        if (!_borderOverlay) return;
    }

    _borderOverlay->setColor(_snapshot.paused ? kPausedBorderArgb : kActiveBorderArgb);

    if (_snapshot.source_kind == livekit::DesktopSourceKind::Window) {
        const auto &tracked = _trackedBounds;
        if (!tracked.valid || !tracked.visible || tracked.minimized ||
            tracked.physicalWidth <= 8 || tracked.physicalHeight <= 8) {
            _borderOverlay->setVisible(false);
            return;
        }
        _borderOverlay->setGeometryPhysical(
            tracked.physicalLeft, tracked.physicalTop,
            tracked.physicalWidth, tracked.physicalHeight);
        _borderOverlay->setVisible(true);
        return;
    }

    if (_snapshot.annotation_binding &&
        _snapshot.annotation_binding->physical_width > 8 &&
        _snapshot.annotation_binding->physical_height > 8) {
        const auto &b = *_snapshot.annotation_binding;
        _borderOverlay->setGeometryPhysical(b.physical_x, b.physical_y, b.physical_width, b.physical_height);
        _borderOverlay->setVisible(true);
        return;
    }

    // A changed geometry invalidates annotation coordinates. Only the bound
    // display identity can locate the captured monitor in that interval.
    const auto phys = Platform::QueryMonitorPhysicalBounds(
        QString::fromStdWString(_snapshot.source_display_name));
    if (phys.valid && phys.physicalWidth > 8 && phys.physicalHeight > 8) {
        _borderOverlay->setGeometryPhysical(
            phys.physicalLeft, phys.physicalTop, phys.physicalWidth, phys.physicalHeight);
        _borderOverlay->setVisible(true);
        return;
    }
    _borderOverlay->setVisible(false);
}

QScreen *ScreenSharePresentationController::resolveSharedScreen() const {
    QScreen *fallback = _hooks.mainWindow ? _hooks.mainWindow->screen() : QGuiApplication::primaryScreen();
    if (_snapshot.source_kind == livekit::DesktopSourceKind::Screen &&
        _snapshot.annotation_binding &&
        _snapshot.annotation_binding->physical_width > 0 &&
        _snapshot.annotation_binding->physical_height > 0) {
        const auto &b = *_snapshot.annotation_binding;
        if (QScreen *s = findScreenContainingPhysicalPoint(
                b.physical_x + b.physical_width / 2,
                b.physical_y + b.physical_height / 2)) {
            return s;
        }
    }
    if (_snapshot.source_kind == livekit::DesktopSourceKind::Window && _trackedScreen)
        return _trackedScreen.data();
    if (_snapshot.source_kind == livekit::DesktopSourceKind::Screen && !_snapshot.source_display_name.empty()) {
        const auto name = QString::fromStdWString(_snapshot.source_display_name);
        for (auto *screen : QGuiApplication::screens()) {
            if (screen->name() == name) return screen;
        }
    }
    return fallback;
}

} // namespace MeetingUI
