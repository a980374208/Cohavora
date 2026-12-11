// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/screen_share_session.h"
#include "src/net/session_manager.h"
#include "src/platform/share_overlay_support.h"
#include "src/ui/floating_member_list_window.h"

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QRect>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

class QScreen;
class QTimer;
class QWidget;

namespace MeetingUI {

class FloatingLiveCaptionWindow;
class FloatingToolPanelWindow;
class ScreenShareToolbarWindow;

class ScreenSharePresentationController final : public QObject {
    Q_OBJECT
public:
    struct HostHooks {
        QWidget *mainWindow = nullptr;
        std::function<void()> onFloatingModeChanged;
        std::function<void(const QRect &toolbarRect)> onToolbarGeometryChanged;
        std::function<void(int sidebarId)> onDockSidebarBackToMain;
        std::function<void()> onAudioToggle;
        std::function<void(const QPoint &globalPos)> onAudioDeviceMenu;
        std::function<void(const QPoint &globalPos)> onSpeakerDeviceMenu;
        std::function<void()> onVideoToggle;
        std::function<void(const QPoint &globalPos)> onVideoDeviceMenu;
        std::function<void(bool paused)> onPauseToggled;
        std::function<void()> onSwitchShare;
        std::function<void(bool active)> onAnnotateToggled;
        std::function<void()> onParticipantsRequested;
        std::function<void()> onChatRequested;
        std::function<void()> onCopilotRequested;
        std::function<void()> onSystemAudioRequested;
        std::function<void()> onShareQualityRequested;
        std::function<void()> onStopRemoteControl;
        std::function<void()> onStopShare;
        std::function<void()> onOpenShareSettings;
    };

    explicit ScreenSharePresentationController(HostHooks hooks, QObject *parent = nullptr);
    ~ScreenSharePresentationController() override;

    void setEnabled(bool enabled);
    bool isEnabled() const { return _enabled; }

    void setPreferences(const OpenMeeting::MediaPreferences &prefs);
    const OpenMeeting::MediaPreferences &preferences() const { return _prefs; }

    void onScreenShareSnapshot(const livekit::ScreenShareSnapshot &snapshot);
    void onMainWindowStateChanged();

    void setMediaState(bool muted, bool videoEnabled, bool available, bool systemAudioAvailable);
    void setEncrypted(bool encrypted);
    void setAnnotationAvailable(bool available);
    void setAnnotationActive(bool active);
    void setRemoteControlActive(bool active, const QString &status = {});
    void setParticipantCount(int count);
    void setRaisedHandCount(int count);
    void setChatUnreadCount(int count);
    void setLiveCaption(const QString &primary, const QString &secondary = {});
    void clearLiveCaption();

    // Floating sidebar/tool panel routing while main window is minimized
    void toggleFloatingToolPanel(int sidebarId, QWidget *sidebarWidget, const QString &title, QWidget *restoreParent);
    void closeFloatingToolPanel(bool notifyHost = true);
    int floatingToolPanelSidebarId() const;
    bool hasFloatingToolPanel() const;

    // Floating video controls & queries
    bool isFloatingModeActive() const { return _floatingModeActive; }
    bool isMainWindowMinimizedByController() const { return _mainWindowMinimizedByController; }
    bool shouldExcludeSelfWindows() const;
    bool shouldHideFloatingVideoFromShare() const { return _floatingModeActive; }
    bool shouldShowFloatingVideo() const;
    bool isSingleSpeakerFloatingMode() const;
    OpenMeeting::ScreenShareFloatingVideoMode effectiveFloatingVideoMode() const;
    void setFloatingVideoHiddenForSession(bool hidden);
    void setFloatingVideoModeForSession(OpenMeeting::ScreenShareFloatingVideoMode mode);

    QWidget *preferredDialogParent() const;
    QScreen *sharedTargetScreen() const;
    ScreenShareToolbarWindow *toolbarWindow() const { return _toolbar.get(); }
    FloatingToolPanelWindow *toolPanelWindow() const { return _toolPanel.get(); }
    FloatingLiveCaptionWindow *captionWindow() const { return _captionWindow.get(); }

    void restoreMainWindowFromShare(bool dueToUserRestore = true);
    void shutdown(bool restoreMainWindow = false);

private:
    void evaluateState();
    bool computeDesiredFloatingMode() const;
    void enterFloatingMode(bool resetSessionUi);
    void exitFloatingMode(bool restoreMainWindow);
    void ensureToolbarCreated();
    void syncToolbarState();
    void syncFloatingCaptionVisibility();
    void syncBorderOverlay();
    void syncWindowBoundsWatcher();
    bool readTrackedWindowBounds();
    void trackedWindowChanged();
    void syncCaptureExclusion();
    QScreen *resolveSharedScreen() const;

    HostHooks _hooks;
    bool _enabled = true;
    OpenMeeting::MediaPreferences _prefs;
    livekit::ScreenShareSnapshot _snapshot;

    bool _floatingModeActive = false;
    bool _preservingFloatingAcrossSwitch = false;
    bool _userRestoredMainWindow = false;
    bool _mainWindowMinimizedByController = false;
    bool _applyingMainWindowState = false;
    Qt::WindowStates _savedMainStates = Qt::WindowNoState;
    QRect _savedMainGeometry;

    bool _floatingVideoHiddenForSession = false;
    std::optional<OpenMeeting::ScreenShareFloatingVideoMode> _sessionVideoModeOverride;
    bool _liveCaptionDismissedForSession = false;

    uint64_t _activeRunId = 0;
    intptr_t _watchedWindowId = 0;
    Platform::TrackedWindowBounds _trackedBounds;
    QPointer<QScreen> _trackedScreen;
    int _toolPanelSidebarId = 0;

    bool _audioMuted = false;
    bool _mediaAvailable = false;
    bool _systemAudioAvailable = false;
    bool _videoEnabled = false;
    bool _encrypted = false;
    bool _annotationAvailable = false;
    bool _annotationActive = false;
    bool _remoteControlActive = false;
    QString _remoteControlStatus;
    int _participantCount = 0;
    int _raisedHandCount = 0;
    int _chatUnreadCount = 0;
    QString _captionPrimary;
    QString _captionSecondary;

    std::unique_ptr<ScreenShareToolbarWindow> _toolbar;
    std::unique_ptr<FloatingToolPanelWindow> _toolPanel;
    std::unique_ptr<FloatingLiveCaptionWindow> _captionWindow;
    std::unique_ptr<Platform::ShareBorderOverlay> _borderOverlay;
    std::unique_ptr<Platform::WindowBoundsWatcher> _windowWatcher;
    QTimer *_windowTrackTimer = nullptr;
};

} // namespace MeetingUI
