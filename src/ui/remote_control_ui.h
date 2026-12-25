// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "src/core/remote_control/remote_control.h"
#include "src/telemetry/media_diagnostic_config.h"
#include <QtCore/QObject>
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
#include <QtCore/QByteArray>
#include <memory>
#endif
#include <QtCore/QPointer>
#include <QtCore/QRectF>
#include <QtWidgets/QWidget>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <vector>

class QPushButton;
class QLabel;
class QDialog;
class QTimer;
namespace OpenMeeting { class MeetingCoordinator; }
namespace MeetingUI {
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
class RemoteControlProbeWriter;
#endif
struct RemoteControlTarget {
    QString identity, track, name;
    // Include every remote desktop share; an unavailable viewport is not a
    // missing share (for example, while paging or showing the whiteboard).
    QPointer<QWidget> widget;
    QRectF content; // widget-local, logical pixels; actual displayed video
    // Independent visible viewport. Keep content complete for pointer mapping.
    std::optional<QRectF> inputClip;
    QRectF menuRect; // local UI; never forward these pointer events to the peer
    std::function<bool(const QPointF&)> ownsPoint;
};
class RemoteControlUi final : public QObject {
public:
    RemoteControlUi(QWidget* stage, OpenMeeting::MeetingCoordinator*,
        std::function<std::vector<RemoteControlTarget>()> targets,
        std::function<void(bool)> blockAnnotation,
        std::function<void(const QString&)> hostStatus = {});
    ~RemoteControlUi() override;
    void noteFrame(const QString& track);
    void refreshTargets();
    void raiseEntry();
    void setTileMenuMode(bool enabled) { tileMenuMode_ = enabled; refreshTargets(); syncTimerState(); }
    void setDialogParentProvider(std::function<QWidget*()> provider);
    bool canRequestTarget(const QString& identity, const QString& track) const;
    bool controlsTarget(const QString& identity, const QString& track) const;
    QString capabilityHint(bool host = false) const;
    void requestTarget(const QString& identity, const QString& track);
    void stop();
    bool active() const { return projection_.state != livekit::remote_control::State::Idle; }
    QWidget* statusBannerWidget() const;
    void setWaylandSafeHost(QWidget* host, std::function<void()> onVisibilityChanged);
    int waylandSafeTopHeight(int columnWidth) const;
    void layoutInWaylandSafeStrip(int columnX, int topY, int columnWidth);
protected:
    bool eventFilter(QObject*,QEvent*) override;
private:
    void showTargets();
    void activate();
    void pause(bool paused);
    void clearInput();
    void apply(livekit::remote_control::Projection);
    void tick();
    void syncTimerState();
    std::optional<RemoteControlTarget> target() const;
    QWidget* dialogParent() const;
    void positionEntry();
    void send(livekit::remote_control::Input);
    void sendShaped(const livekit::remote_control::Input&);
    void flushShaped(uint64_t nowMs);
    void showStatusBanner(const QString& text, const char* styleVariant);
    void hideStatusBanner();
    void positionStatusBanner();
    void updateSafety();
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    friend struct RemoteControlUiInspectionAccess;
    void configureProbe();
    void captureProbe();
#endif
    QPointer<QWidget> stage_;
    QPointer<QWidget> waylandSafeHost_;
    std::function<void()> waylandVisibilityChanged_;
    QPointer<QWidget> focusTarget_;
    QPointer<OpenMeeting::MeetingCoordinator> coordinator_;
    std::function<std::vector<RemoteControlTarget>()> targets_;
    std::function<void(bool)> blockAnnotation_;
    std::function<void(const QString&)> hostStatus_;
    std::function<QWidget*()> dialogParentProvider_;
    QPushButton* entry_ = nullptr;
    QPointer<QLabel> statusBanner_;
    QPointer<QDialog> consent_;
    QTimer* timer_ = nullptr;
    QTimer* statusBannerTimer_ = nullptr;
    livekit::remote_control::Projection projection_;
    std::shared_ptr<livekit::remote_control::Lease> frontendLease_;
    livekit::remote_control::ControllerInputShaper inputShaper_;
    uint64_t lastFrame_ = 0;
    bool tileMenuMode_ = false;
    bool pointerDown_ = false;
    bool pointerExitPaused_ = false;
    bool activationClick_ = false;
    bool activationPending_ = false;
    bool localPaused_ = false;
    bool meetingActive_ = false;
    std::set<unsigned> heldKeys_;
    std::set<int> heldButtons_;
    std::map<QString,uint64_t> recentFrames_;
    std::string cancelledRequest_;
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    std::unique_ptr<RemoteControlProbeWriter> probeWriter_;
    QString probeRunId_;
    QByteArray probeSemantic_;
    uint64_t probeLastWrite_ = 0, probeSequence_ = 0, probeRevision_ = 0;
#endif
};
}
