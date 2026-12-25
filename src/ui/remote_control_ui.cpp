// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "remote_control_ui.h"
#include "remote_control_key_mapping.h"
#include "src/core/meeting_coordinator.h"
#include "src/ui/app_theme.h"
#include "src/ui/native_child_geometry.h"
#include <QtCore/QCoreApplication>
#include <QtGui/QGuiApplication>
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
#include "remote_control_probe_writer.h"
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <iterator>
#ifdef _WIN32
#include <windows.h>
#endif
#endif
#include <QtCore/QTimer>
#include <QtGui/QFontMetrics>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QWheelEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDialog>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace MeetingUI {
namespace rc = livekit::remote_control;
namespace {
QString rcText(const char* sourceText) {
    return QCoreApplication::translate("MeetingUI", sourceText);
}
bool SelectableTarget(const RemoteControlTarget& target) {
    if (!target.widget || !target.widget->isVisible() ||
        target.content.width() <= 1 || target.content.height() <= 1) return false;
    // A clipped thumbnail can expose its border while the fitted desktop is
    // entirely hidden. Input admission uses visible content; pointer mapping
    // continues to use the complete video rectangle.
    return !target.inputClip || !target.content.intersected(*target.inputClip).isEmpty();
}
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
const char* ProbeState(rc::State state) {
    switch (state) {
    case rc::State::Idle: return "idle";
    case rc::State::Requesting: return "requesting";
    case rc::State::AwaitingConsent: return "awaiting_consent";
    case rc::State::AwaitingReady: return "awaiting_ready";
    case rc::State::Controlling: return "controlling";
    case rc::State::Controlled: return "controlled";
    case rc::State::AwaitingActivation: return "awaiting_activation";
    }
    return "unknown";
}
const char* ProbeReason(rc::Reason reason) {
    switch (reason) {
    case rc::Reason::None: return "none";
    case rc::Reason::Declined: return "declined";
    case rc::Reason::Cancelled: return "cancelled";
    case rc::Reason::Timeout: return "timeout";
    case rc::Reason::Unavailable: return "unavailable";
    case rc::Reason::PeerChanged: return "peer_changed";
    case rc::Reason::InputStopped: return "input_stopped";
    case rc::Reason::Transport: return "transport";
    case rc::Reason::Protocol: return "protocol";
    case rc::Reason::Busy: return "busy";
    }
    return "unknown";
}
#ifdef _WIN32
struct ProbeMonitor {
    QString name;
    RECT physical{};
    bool found = false;
};
struct ProbePhysicalDpi {
    DPI_AWARENESS_CONTEXT previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ~ProbePhysicalDpi() { if (previous) SetThreadDpiAwarenessContext(previous); }
};
BOOL CALLBACK FindProbeMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM parameter) {
    auto& match = *reinterpret_cast<ProbeMonitor*>(parameter);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, reinterpret_cast<MONITORINFO*>(&info)) &&
        match.name.compare(QString::fromWCharArray(info.szDevice), Qt::CaseInsensitive) == 0) {
        match.physical = info.rcMonitor;
        match.found = true;
        return FALSE;
    }
    return TRUE;
}
#endif
QJsonObject ProbeCoordinates(const MeetingUI::RemoteControlTarget& target) {
    QJsonObject result{{"coordinate_status", "BLOCKED"}, {"coordinate_error", "target_unavailable"},
                       {"physical_rect", QJsonValue::Null}};
    if (!target.widget || target.content.width() <= 1 || target.content.height() <= 1) return result;
    const auto origin = target.widget->mapToGlobal(QPoint(0, 0));
    const QRectF global(QPointF(origin) + target.content.topLeft(), target.content.size());
    if (!QRectF(target.widget->rect()).contains(target.content)) {
        result["coordinate_error"] = "target_outside_widget";
        return result;
    }
    const auto* screen = QGuiApplication::screenAt(global.center().toPoint());
    if (!screen || !QRectF(screen->geometry()).contains(global)) {
        result["coordinate_error"] = "target_spans_screens";
        return result;
    }
#ifdef _WIN32
    ProbeMonitor monitor{screen->name()};
    {
        // Keep the monitor query in the same physical coordinate space as the
        // native input owner, without changing the UI's persistent DPI context.
        const ProbePhysicalDpi physicalDpi;
        if (!physicalDpi.previous) {
            result["coordinate_error"] = "physical_dpi_context_unavailable";
            return result;
        }
        EnumDisplayMonitors(nullptr, nullptr, FindProbeMonitor, reinterpret_cast<LPARAM>(&monitor));
    }
    const auto dpr = screen->devicePixelRatio();
    const auto logical = screen->geometry();
    const auto nativeWidth = monitor.physical.right - monitor.physical.left;
    const auto nativeHeight = monitor.physical.bottom - monitor.physical.top;
    if (!monitor.found || !std::isfinite(dpr) || dpr <= 0 ||
        std::abs(target.widget->devicePixelRatioF() - dpr) > 0.01 ||
        std::abs(logical.width() * dpr - nativeWidth) > 2 ||
        std::abs(logical.height() * dpr - nativeHeight) > 2) {
        result["coordinate_error"] = "monitor_dpi_mapping_unverified";
        return result;
    }
    // Qt's global screen positions need not be scaled like their sizes. Anchor
    // each conversion at the matched native monitor origin, including negatives.
    const auto left = monitor.physical.left + std::lround((global.left() - logical.left()) * dpr);
    const auto top = monitor.physical.top + std::lround((global.top() - logical.top()) * dpr);
    const auto right = monitor.physical.left + std::lround((global.right() - logical.left()) * dpr);
    const auto bottom = monitor.physical.top + std::lround((global.bottom() - logical.top()) * dpr);
    if (right <= left || bottom <= top || left < monitor.physical.left || top < monitor.physical.top ||
        right > monitor.physical.right || bottom > monitor.physical.bottom) {
        result["coordinate_error"] = "physical_rect_outside_monitor";
        return result;
    }
    result["coordinate_status"] = "READY";
    result["coordinate_error"] = "none";
    result["physical_rect"] = QJsonObject{{"x", int(left)}, {"y", int(top)},
        {"width", int(right - left)}, {"height", int(bottom - top)}};
#else
    result["coordinate_error"] = "platform_unsupported";
#endif
    return result;
}
#endif
} // namespace
RemoteControlUi::RemoteControlUi(QWidget* stage, OpenMeeting::MeetingCoordinator* coordinator,
        std::function<std::vector<RemoteControlTarget>()> targets, std::function<void(bool)> annotation,
        std::function<void(const QString&)> hostStatus)
    : QObject(stage), stage_(stage), coordinator_(coordinator), targets_(std::move(targets)),
      blockAnnotation_(std::move(annotation)), hostStatus_(std::move(hostStatus)) {
    meetingActive_ = coordinator && coordinator->state() == OpenMeeting::MeetingState::InMeeting;
    if (coordinator) projection_.capabilities = coordinator->remoteControlCapabilities();
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    configureProbe();
#endif
    entry_ = new QPushButton(rcText("Remote control"),stage);
    const bool isWayland = QGuiApplication::platformName().startsWith(
        QLatin1String("wayland"), Qt::CaseInsensitive);
    // Match the paging overlay on Windows/X11: stack above the native GPU surface
    // without promoting the stage/chrome. On Wayland, never set WA_NativeWindow on
    // child widgets (which would create unmapped subsurfaces).
    if (!isWayland) {
        new NativeChildGeometry(*entry_);
        entry_->setAttribute(Qt::WA_NativeWindow);
    }
    entry_->setObjectName(QStringLiteral("remoteControlRequest"));
    AppTheme::setTone(*entry_,AppTheme::Tone::Dark);
    AppTheme::setStyleVariant(*entry_,"meeting-stage-action");
    statusBanner_ = new QLabel(stage);
    if (!isWayland) {
        new NativeChildGeometry(*statusBanner_);
        statusBanner_->setAttribute(Qt::WA_NativeWindow);
    }
    statusBanner_->setAttribute(Qt::WA_ShowWithoutActivating);
    statusBanner_->setFocusPolicy(Qt::NoFocus);
    statusBanner_->setObjectName(QStringLiteral("remoteControlStatusBanner"));
    statusBanner_->setAlignment(Qt::AlignCenter);
    statusBanner_->setWordWrap(true);
    statusBanner_->setTextFormat(Qt::PlainText);
    statusBanner_->hide();
    statusBannerTimer_ = new QTimer(this);
    statusBannerTimer_->setSingleShot(true);
    statusBannerTimer_->setInterval(3500);
    connect(statusBannerTimer_,&QTimer::timeout,this,[this] { hideStatusBanner(); });
    connect(entry_,&QPushButton::clicked,this,[this] { showTargets(); });
    connect(coordinator,&OpenMeeting::MeetingCoordinator::remoteControlChanged,this,
        [this](rc::Projection p) { apply(std::move(p)); });
    connect(coordinator,&OpenMeeting::MeetingCoordinator::stateChanged,this,
        [this](OpenMeeting::MeetingState state,const QString&) {
            meetingActive_ = state == OpenMeeting::MeetingState::InMeeting;
            if (state != OpenMeeting::MeetingState::InMeeting) { stop(); apply({}); }
            else { refreshTargets(); syncTimerState(); }
        });
    timer_ = new QTimer(this); timer_->setInterval(16);
    connect(timer_,&QTimer::timeout,this,[this] { tick(); });
    syncTimerState();
    qApp->installEventFilter(this); positionEntry();
}
RemoteControlUi::~RemoteControlUi() {
    qApp->removeEventFilter(this);
    if (statusBannerTimer_) statusBannerTimer_->stop();
    if (frontendLease_) frontendLease_->valid = false;
    if (coordinator_) coordinator_->stopRemoteControl();
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    probeWriter_.reset();
#endif
    delete consent_.data(); delete statusBanner_.data(); delete entry_;
}
QWidget* RemoteControlUi::statusBannerWidget() const {
    return statusBanner_.data();
}
void RemoteControlUi::setWaylandSafeHost(QWidget* host, std::function<void()> onVisibilityChanged) {
    waylandSafeHost_ = host;
    waylandVisibilityChanged_ = std::move(onVisibilityChanged);
    if (waylandSafeHost_) {
        if (entry_ && entry_->parentWidget() != waylandSafeHost_) {
            const bool vis = !entry_->isHidden();
            entry_->setParent(waylandSafeHost_);
            entry_->setVisible(vis);
        }
        if (statusBanner_ && statusBanner_->parentWidget() != waylandSafeHost_) {
            const bool vis = !statusBanner_->isHidden();
            statusBanner_->setParent(waylandSafeHost_);
            statusBanner_->setVisible(vis);
        }
    }
}
int RemoteControlUi::waylandSafeTopHeight(int columnWidth) const {
    if (!waylandSafeHost_) return 0;
    int needed = 0;
    if (statusBanner_ && !statusBanner_->isHidden()) {
        const int maxWidth = std::clamp(columnWidth - 32, 160, 480);
        const QSize hint = statusBanner_->sizeHint();
        const int w = std::min(maxWidth, std::max(160, hint.width()));
        const int h = std::max({32, hint.height(), statusBanner_->heightForWidth(w)});
        needed = std::max(needed, h + 12);
    }
    if (entry_ && !entry_->isHidden()) {
        needed = std::max(needed, std::max(28, entry_->sizeHint().height()) + 12);
    }
    return needed;
}
void RemoteControlUi::layoutInWaylandSafeStrip(int columnX, int topY, int columnWidth) {
    if (!waylandSafeHost_) return;
    if (statusBanner_ && !statusBanner_->isHidden()) {
        const int maxWidth = std::clamp(columnWidth - 32, 160, 480);
        statusBanner_->setMaximumWidth(maxWidth);
        const QSize hint = statusBanner_->sizeHint();
        const int w = std::min(maxWidth, std::max(160, hint.width()));
        const int h = std::max({32, hint.height(), statusBanner_->heightForWidth(w)});
        const int x = columnX + std::max(8, (columnWidth - w) / 2);
        statusBanner_->setGeometry(x, topY + 6, w, h);
        statusBanner_->raise();
    }
    if (entry_ && !entry_->isHidden()) {
        entry_->adjustSize();
        entry_->move(columnX + std::max(8, columnWidth - entry_->width() - 12), topY + 6);
        entry_->raise();
    }
}
void RemoteControlUi::hideStatusBanner() {
    if (statusBannerTimer_) statusBannerTimer_->stop();
    if (statusBanner_ && !statusBanner_->isHidden()) {
        statusBanner_->hide();
        if (waylandSafeHost_ && waylandVisibilityChanged_) {
            waylandVisibilityChanged_();
        }
    }
}
void RemoteControlUi::positionStatusBanner() {
    if (!statusBanner_ || statusBanner_->isHidden()) return;
    if (waylandSafeHost_) {
        if (waylandVisibilityChanged_) waylandVisibilityChanged_();
        return;
    }
    if (!stage_) return;
    const int maxWidth = std::clamp(stage_->width() - 32, 160, 480);
    statusBanner_->setMaximumWidth(maxWidth);
    const QSize hint = statusBanner_->sizeHint();
    const int w = std::min(maxWidth, std::max(160, hint.width()));
    const int h = std::max({32, hint.height(), statusBanner_->heightForWidth(w)});
    const int x = std::max(8, (stage_->width() - w) / 2);
    statusBanner_->setGeometry(x, 16, w, h);
    statusBanner_->raise();
}
void RemoteControlUi::showStatusBanner(const QString& text, const char* styleVariant) {
    if (!stage_ || !statusBanner_ || text.isEmpty()) return;
    AppTheme::setTone(*statusBanner_, AppTheme::Tone::Dark);
    AppTheme::setStyleVariant(*statusBanner_, styleVariant);
    if (statusBanner_->text() != text) statusBanner_->setText(text);
    statusBanner_->show();
    positionStatusBanner();
    if (statusBannerTimer_) statusBannerTimer_->start(3500);
}
void RemoteControlUi::setDialogParentProvider(std::function<QWidget*()> provider) {
    dialogParentProvider_ = std::move(provider);
}

QWidget* RemoteControlUi::dialogParent() const {
    if (dialogParentProvider_) {
        return dialogParentProvider_();
    }
    return stage_ ? stage_->window() : nullptr;
}

void RemoteControlUi::positionEntry() {
    if (waylandSafeHost_) {
        if (waylandVisibilityChanged_) waylandVisibilityChanged_();
        return;
    }
    if (!stage_) return;
    entry_->adjustSize(); entry_->move(std::max(8,stage_->width()-entry_->width()-12),12);
    raiseEntry();
}
void RemoteControlUi::raiseEntry() {
    refreshTargets();
    if (!entry_->isHidden()) entry_->raise();
}
void RemoteControlUi::refreshTargets() {
    const bool host = projection_.state == rc::State::AwaitingReady || projection_.state == rc::State::Controlled;
    bool hasRemoteDesktop = false;
    if (coordinator_ && meetingActive_ && !host) {
        const auto targets = targets_();
        hasRemoteDesktop = std::any_of(targets.begin(), targets.end(), [](const auto& candidate) {
            return !candidate.identity.isEmpty() && !candidate.track.isEmpty();
        });
    }
    const bool shouldShow = hasRemoteDesktop && !tileMenuMode_;
    const bool changed = entry_->isHidden() == shouldShow;
    entry_->setVisible(shouldShow);
    entry_->setEnabled(active() || (coordinator_ && projection_.capabilities.canControl() && coordinator_->remoteControlAvailable()));
    if (!active() && !capabilityHint().isEmpty()) entry_->setToolTip(capabilityHint());
    if (changed && waylandSafeHost_ && waylandVisibilityChanged_) {
        waylandVisibilityChanged_();
    }
}
QString RemoteControlUi::capabilityHint(bool host) const {
    const auto& local = projection_.capabilities;
    const auto status = host ? local.host.status : local.controller.status;
    switch (status) {
    case rc::CapabilityStatus::Available: return {};
    case rc::CapabilityStatus::UnsupportedKeyboardMapping:
        return rcText("Physical keyboard mapping on X11 is not verified yet, so remote control cannot start. Please switch to a Wayland session.");
    case rc::CapabilityStatus::HostSafetyUnavailable:
        return rcText("This device cannot be controlled remotely right now: full safety guarantees for local input priority, reliable release, and background emergency stop are unavailable.");
    case rc::CapabilityStatus::UnsupportedWindowSystem:
        return rcText("The current window system does not support secure remote control.");
    case rc::CapabilityStatus::UnsupportedPlatform:
        return rcText("The current platform does not support secure remote control.");
    }
    return rcText("The current platform does not support secure remote control.");
}
bool RemoteControlUi::canRequestTarget(const QString& identity, const QString& track) const {
    if (!coordinator_ || !projection_.capabilities.canControl() ||
        !coordinator_->remoteControlAvailable() || !meetingActive_ || active()) return false;
    for (const auto& person : coordinator_->participants())
        if (person.isLocal && !person.permissions.can_publish_data) return false;
    for (const auto& candidate : targets_())
        if (candidate.identity == identity && candidate.track == track && SelectableTarget(candidate)) return true;
    return false;
}
bool RemoteControlUi::controlsTarget(const QString& identity, const QString& track) const {
    return active() && projection_.peer == identity.toStdString() && projection_.track == track.toStdString();
}
void RemoteControlUi::requestTarget(const QString& identity, const QString& track) {
    if (!canRequestTarget(identity, track)) return;
    hideStatusBanner();
    if (frontendLease_) frontendLease_->valid = false;
    frontendLease_ = std::make_shared<rc::Lease>();
    frontendLease_->current = [] { return true; };
    frontendLease_->deadline = rc::NowMs() + rc::LeaseMs;
    projection_.track = track.toStdString(); lastFrame_ = recentFrames_[track];
    coordinator_->requestRemoteControl(identity, track, frontendLease_);
    syncTimerState();
}
std::optional<RemoteControlTarget> RemoteControlUi::target() const {
    for (auto t : targets_()) if (t.track.toStdString() == projection_.track &&
        t.identity.toStdString() == projection_.peer && SelectableTarget(t)) return t;
    return {};
}
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
void RemoteControlUi::configureProbe() {
    try {
    // Match the existing product diagnostic opt-in. Environment variables alone
    // never enable a probe in an ordinary product session.
    if (!QCoreApplication::arguments().contains(QStringLiteral("--debug"))) return;
    const auto path = qEnvironmentVariable("LIVEKIT_UIA_REMOTE_CONTROL_PROBE");
    const auto run = qEnvironmentVariable("LIVEKIT_UIA_RUN_ID");
    if (path.isEmpty() || run.size() != 32 ||
        !std::all_of(run.begin(), run.end(), [](QChar c) {
            return (c >= QLatin1Char('0') && c <= QLatin1Char('9')) ||
                   (c >= QLatin1Char('a') && c <= QLatin1Char('f'));
        })) return;
    // Syntactic checks only: even metadata queries can block on a UNC sink.
    if (!QDir::isAbsolutePath(path) || path.size() > 32'767) return;
    probeWriter_ = RemoteControlProbeWriter::Create([path](const QByteArray& bytes) {
        const QFileInfo destination(path);
        if (destination.isDir() || destination.isSymLink() ||
            !QDir(destination.absolutePath()).exists()) return;
        QSaveFile output(destination.absoluteFilePath());
        output.setDirectWriteFallback(false);
        if (output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size()) output.commit();
    });
    probeRunId_ = run;
    syncTimerState();
    } catch (...) { }
}
void RemoteControlUi::captureProbe() {
    if (!probeWriter_) return;
    const auto now = rc::NowMs();
    if (probeLastWrite_ && now >= probeLastWrite_ && now - probeLastWrite_ < 100) return;
    probeLastWrite_ = now;
    try {
        const auto hash = [this](const std::string& value) {
            return value.empty() ? QString() : QString::fromLatin1(QCryptographicHash::hash(
                probeRunId_.toUtf8() + ':' + QByteArray::fromStdString(value), QCryptographicHash::Sha256).toHex());
        };
        std::optional<RemoteControlTarget> current;
        const auto allTargets = targets_();
        std::vector<RemoteControlTarget> targets;
        std::copy_if(allTargets.begin(), allTargets.end(), std::back_inserter(targets), SelectableTarget);
        QString binding = QStringLiteral("none");
        for (const auto& candidate : targets) {
            if (projection_.state != rc::State::Idle && candidate.identity.toStdString() == projection_.peer &&
                candidate.track.toStdString() == projection_.track && candidate.widget) {
                current = candidate;
                binding = QStringLiteral("active_projection");
                break;
            }
        }
        if (!current && projection_.state == rc::State::Idle && targets.size() == 1) {
            current = targets.front();
            binding = QStringLiteral("single_visible_target");
        }
        auto* window = stage_ ? stage_->window() : nullptr;
        auto frameTime = lastFrame_;
        if (current) {
            const auto frame = recentFrames_.find(current->track);
            frameTime = frame != recentFrames_.end() ? frame->second : 0;
        }
        QJsonObject viewport{{"available", current.has_value()},
            {"binding", binding},
            {"target_peer_hash", current ? hash(current->identity.toStdString()) : QString()},
            {"target_track_hash", current ? hash(current->track.toStdString()) : QString()},
            {"visible", current && current->widget->isVisible()},
            {"focused", current && current->widget->hasFocus()},
            {"foreground", window && QApplication::activeWindow() == window},
            {"minimized", window && window->isMinimized()},
            {"recent_frame", frameTime != 0 && now >= frameTime && now - frameTime <= 2000},
            {"frame_age_ms", frameTime && now >= frameTime ? QJsonValue(double(now - frameTime)) : QJsonValue(QJsonValue::Null)},
            {"coordinate_status", "BLOCKED"}, {"coordinate_error", "target_unavailable"},
            {"physical_rect", QJsonValue::Null}};
        if (current) {
            const auto coordinates = ProbeCoordinates(*current);
            for (auto i = coordinates.begin(); i != coordinates.end(); ++i) viewport[i.key()] = i.value();
        }
        QJsonObject payload{{"schema", 1}, {"scope", "P18_ORDINARY_DESKTOP_READ_ONLY"},
            {"run_id", probeRunId_}, {"pid", double(QCoreApplication::applicationPid())},
            {"state", ProbeState(projection_.state)}, {"reason", ProbeReason(projection_.reason)},
            {"input_paused", projection_.inputPaused}, {"controller_paused", projection_.controllerPaused},
            {"local_paused", localPaused_}, {"input_epoch", double(projection_.inputEpoch)},
            {"peer_hash", hash(projection_.peer)}, {"track_hash", hash(projection_.track)},
            {"share_width", projection_.width}, {"share_height", projection_.height},
            {"target_count", int(targets.size())}, {"viewport", viewport}};
        auto semanticPayload = payload;
        auto semanticViewport = viewport;
        semanticViewport.remove(QStringLiteral("frame_age_ms"));
        semanticPayload["viewport"] = semanticViewport;
        const auto semantic = QJsonDocument(semanticPayload).toJson(QJsonDocument::Compact);
        if (semantic != probeSemantic_) {
            ++probeRevision_;
            probeSemantic_ = semantic;
        }
        payload["revision"] = double(probeRevision_);
        payload["sequence"] = double(probeSequence_ + 1);
        payload["monotonic_ms"] = double(now);
        const auto bytes = QJsonDocument(payload).toJson(QJsonDocument::Compact);
        // Sequence numbers identify admitted observations. Latest-value
        // replacement or a failed sink can leave gaps, never a success claim.
        if (probeWriter_->TrySubmit(bytes))
            ++probeSequence_;
    } catch (...) {
        // The optional observer cannot change authorization, input, or session
        // transitions. Missing/stale output is rejected by its external reader.
    }
}
#endif
void RemoteControlUi::showTargets() {
    if (!coordinator_ || active()) { stop(); return; }
    refreshTargets();
    if (entry_->isHidden()) return;
    auto* menu = new QMenu(entry_); menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setObjectName(QStringLiteral("remoteControlTargets"));
    AppTheme::styleMenu(*menu,AppTheme::Tone::Dark);
    int targetIndex = 0;
    int unavailableIndex = 0;
    for (const auto& t : targets_()) {
        auto* action = menu->addAction(rcText("Request control of %1's shared screen").arg(t.name));
        const auto selectable = canRequestTarget(t.identity,t.track);
        action->setObjectName(selectable ? QStringLiteral("remoteControlTarget%1").arg(targetIndex++)
            : QStringLiteral("remoteControlUnavailableTarget%1").arg(unavailableIndex++));
        action->setEnabled(selectable);
        connect(action,&QAction::triggered,this,[this,t] {
            requestTarget(t.identity,t.track);
        });
    }
    if (menu->isEmpty()) menu->addAction(rcText("No visible remote screen share is available"))->setEnabled(false);
    if (const auto hint = capabilityHint(true); !hint.isEmpty()) menu->addAction(hint)->setEnabled(false);
    menu->popup(entry_->mapToGlobal(QPoint(0,entry_->height())));
}
void RemoteControlUi::activate() {
    if (!coordinator_ || activationPending_ || projection_.state != rc::State::AwaitingActivation) return;
    const auto t = target();
    const auto now = rc::NowMs();
    if (!t || !lastFrame_ || now-lastFrame_ > 2000 || !stage_ || !stage_->window() ||
        stage_->window()->isMinimized() || QApplication::activeWindow() != stage_->window()) {
        entry_->setToolTip(rcText("Request accepted. Return to the meeting and wait for the shared screen to be ready to start automatically; click to end this authorization."));
        return;
    }
    t->widget->setFocusPolicy(Qt::StrongFocus); t->widget->setFocus(Qt::OtherFocusReason);
    focusTarget_ = t->widget;
    if (t->widget->hasFocus()) {
        activationPending_ = true;
        coordinator_->activateRemoteControl(projection_.grant);
    }
}
void RemoteControlUi::clearInput() {
    inputShaper_.reset(); pointerDown_ = false; heldKeys_.clear(); heldButtons_.clear();
}
void RemoteControlUi::pause(bool paused) {
    if (projection_.state != rc::State::Controlling || localPaused_ == paused) return;
    localPaused_ = paused; clearInput();
    if (coordinator_) coordinator_->pauseRemoteControl(paused,projection_.grant);
    entry_->setToolTip(paused ? rcText("Input paused. Return to the shared screen to resume automatically; authorization remains active.") : rcText("Waiting for the remote host to resume input."));
}
void RemoteControlUi::apply(rc::Projection p) {
    if (p.state == rc::State::Idle && p.reason == rc::Reason::None && coordinator_)
        p.capabilities = coordinator_->remoteControlCapabilities();
    if (!p.request.empty() && p.request == cancelledRequest_ && p.state != rc::State::Idle) {
        if (coordinator_) coordinator_->stopRemoteControl();
        if (projection_.state == rc::State::Idle) syncTimerState();
        return;
    }
    const auto previous = projection_.state;
    if (p.state != rc::State::AwaitingActivation || p.grant != projection_.grant) activationPending_ = false;
    if (p.inputPaused || p.inputEpoch != projection_.inputEpoch || p.state != projection_.state) clearInput();
    if (p.state != rc::State::Idle) hideStatusBanner();
    projection_ = p;
    if (consent_ && (p.state != rc::State::AwaitingConsent ||
        consent_->property("requestId").toString().toStdString() != p.request)) {
        consent_->deleteLater(); consent_.clear();
    }
    const bool host = p.state == rc::State::AwaitingReady || p.state == rc::State::Controlled;
    blockAnnotation_(host);
    refreshTargets();
    if (!host && hostStatus_) hostStatus_({});
    entry_->setText(active() ? rcText("End remote control") : rcText("Remote control"));
    if (p.state == rc::State::Idle) {
        activationClick_ = false; localPaused_ = false; pointerExitPaused_ = false; focusTarget_.clear();
        if (frontendLease_) frontendLease_->valid = false;
        frontendLease_.reset();
        const QString idleTip = [&]() -> QString {
            switch (p.reason) {
            case rc::Reason::None:
                return capabilityHint();
            case rc::Reason::Declined:
                return rcText("The other participant declined your remote control request.");
            case rc::Reason::Busy:
                return rcText("The other participant is already in another remote control session.");
            case rc::Reason::Timeout:
                return rcText("Remote control timed out.");
            case rc::Reason::Unavailable:
                if (p.hosting) return capabilityHint(true);
                if (!capabilityHint().isEmpty()) return capabilityHint();
                return rcText("The other participant is sharing a single window or is currently unavailable for remote control.");
            case rc::Reason::PeerChanged:
                return rcText("Remote control ended because the screen share or participant changed.");
            case rc::Reason::InputStopped:
                return rcText("Remote control stopped because input injection could not continue.");
            case rc::Reason::Transport:
                return rcText("Remote control disconnected due to a network error.");
            case rc::Reason::Protocol:
                return rcText("Remote control stopped due to a protocol error.");
            case rc::Reason::Cancelled:
                return rcText("Remote control ended.");
            }
            return rcText("Remote control ended. Request authorization again if needed.");
        }();
        entry_->setToolTip(idleTip);
        if (!p.hosting && p.reason != rc::Reason::None && stage_ &&
            (previous != rc::State::Idle || p.reason == rc::Reason::Unavailable)) {
            const char* variant = (p.reason == rc::Reason::Cancelled)
                ? "meeting-room-window-recoverybanner"
                : (p.reason == rc::Reason::Unavailable || p.reason == rc::Reason::Transport ||
                   p.reason == rc::Reason::Protocol || p.reason == rc::Reason::InputStopped)
                    ? "meeting-room-window-recoverybanner-4"
                    : "meeting-room-window-recoverybanner-2";
            showStatusBanner(idleTip, variant);
        }
        syncTimerState();
        positionEntry();
        return;
    }
    QString name = QString::fromStdString(p.peer);
    if (coordinator_) for (const auto& participant : coordinator_->participants())
        if (participant.identity == name && !participant.name.isEmpty()) { name = participant.name; break; }
    if (p.state == rc::State::AwaitingConsent && !consent_) {
        auto* dialog = new QDialog(dialogParent(),Qt::Dialog | Qt::WindowStaysOnTopHint); consent_ = dialog;
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setObjectName(QStringLiteral("remoteControlConsent"));
        dialog->setProperty("requestId",QString::fromStdString(p.request));
        dialog->setWindowTitle(rcText("Allow remote control?"));
        dialog->setAccessibleName(dialog->windowTitle());
        AppTheme::setTone(*dialog,AppTheme::Tone::Dark);
        AppTheme::setStyleVariant(*dialog,"standard-dialog");
        const QString trimmedName = name.size() > 128 ? name.left(128) : name;
        const QString displayName = dialog->fontMetrics().elidedText(trimmedName, Qt::ElideMiddle, 240);
        auto* outer = new QVBoxLayout(dialog);
        auto* label = new QLabel(rcText("%1 is requesting to control your shared desktop.\n"
            "Local keyboard and mouse input always takes priority; remote control resumes after all local inputs are released and idle for 1 second.\n"
            "Click \"Stop Control\" on the share bar or press Ctrl+Alt+F12 to end authorization.\n"
            "Only standard desktop windows are supported; elevated or secure desktops are not supported.").arg(displayName),dialog);
        label->setTextFormat(Qt::PlainText); label->setWordWrap(true); outer->addWidget(label);
        auto* row = new QHBoxLayout; outer->addLayout(row);
        auto* deny = new QPushButton(rcText("Decline"),dialog); deny->setDefault(true); row->addWidget(deny);
        deny->setObjectName(QStringLiteral("remoteControlDeny"));
        auto* allow = new QPushButton(rcText("Allow"),dialog); allow->setAutoDefault(false);
        allow->setObjectName(QStringLiteral("remoteControlAllow"));
        allow->setProperty("meetingUiRole", "primary");
        row->addWidget(allow);
        connect(deny,&QPushButton::clicked,dialog,&QDialog::reject);
        connect(allow,&QPushButton::clicked,dialog,&QDialog::accept);
        connect(dialog,&QDialog::finished,this,[this,id = QString::fromStdString(p.request)](int result) {
            if (!coordinator_) return;
            if (result == QDialog::Accepted) blockAnnotation_(true);
            coordinator_->respondRemoteControl(id,result == QDialog::Accepted);
        });
        AppTheme::makeDialogAdaptive(*dialog, QSize(480, 200));
        dialog->setMaximumWidth(600);
        dialog->show(); dialog->raise();
    }
    if (p.state == rc::State::AwaitingActivation) {
        entry_->setToolTip(rcText("Request accepted. Control will start automatically once the screen is ready; click to end this authorization."));
        activate();
    } else if (host) {
        if (hostStatus_) hostStatus_(p.state == rc::State::AwaitingReady
            ? rcText("Allowed %1; waiting for them to start (15s)").arg(name)
            : p.controllerPaused ? rcText("%1 paused input · waiting for them to return to the shared screen").arg(name)
            : p.inputPaused ? rcText("Remote input paused · resumes automatically after local input stops · Ctrl+Alt+F12 to exit")
            : rcText("%1 is controlling your desktop · local input has priority · Ctrl+Alt+F12 to exit").arg(name));
    } else if (p.state == rc::State::Controlling) {
        entry_->setToolTip(localPaused_ ? rcText("Input paused. Return to the shared screen to resume automatically; authorization remains active.")
            : p.inputPaused ? rcText("Remote host paused input; control resumes automatically when ready.")
            : rcText("Controlling %1 · Ctrl+Alt+F12 to exit").arg(name));
        if (previous != rc::State::Controlling) if (auto t = target()) {
            t->widget->setFocusPolicy(Qt::StrongFocus); t->widget->setFocus(Qt::OtherFocusReason);
            focusTarget_ = t->widget;
        }
    } else entry_->setToolTip(rcText("Waiting for confirmation (cancels automatically after 15s)"));
    syncTimerState();
    positionEntry();
}
void RemoteControlUi::stop() {
    hideStatusBanner();
    if (frontendLease_) frontendLease_->valid = false;
    frontendLease_.reset();
    cancelledRequest_ = projection_.request;
    clearInput(); activationClick_ = false; activationPending_ = false;
    localPaused_ = false; pointerExitPaused_ = false; focusTarget_.clear();
    if (coordinator_) coordinator_->stopRemoteControl();
    // Local UI stops immediately; delayed projection cannot emit more inputs.
    projection_.state = rc::State::Idle;
    entry_->setText(rcText("Remote control")); refreshTargets(); syncTimerState(); blockAnnotation_(false);
    if (consent_) { consent_->deleteLater(); consent_.clear(); }
    if (hostStatus_) hostStatus_({});
}
void RemoteControlUi::noteFrame(const QString& track) {
    const bool inserted = recentFrames_.find(track) == recentFrames_.end();
    recentFrames_[track] = rc::NowMs();
    if (recentFrames_.size() > 128) {
        const auto oldest = std::min_element(recentFrames_.begin(),recentFrames_.end(),
            [](const auto& a,const auto& b) { return a.second < b.second; });
        recentFrames_.erase(oldest);
    }
    if (track.toStdString() == projection_.track) lastFrame_ = rc::NowMs();
    if (inserted && !active() && !tileMenuMode_) refreshTargets();
}
void RemoteControlUi::send(rc::Input i) {
    if (coordinator_ && projection_.state == rc::State::Controlling && !localPaused_ && !projection_.inputPaused)
        coordinator_->sendRemoteControlInput(i,projection_.grant,projection_.inputEpoch);
}
void RemoteControlUi::sendShaped(const rc::Input& input) {
    if (!coordinator_ || projection_.state != rc::State::Controlling || localPaused_ || projection_.inputPaused)
        return;
    const bool softBackpressure = !coordinator_->canSendNonCriticalRemoteInput();
    const auto batch = inputShaper_.offer(input, rc::NowMs(), softBackpressure);
    for (size_t idx = 0; idx < batch.count; ++idx) {
        send(batch.items[idx]);
    }
}
void RemoteControlUi::flushShaped(uint64_t nowMs) {
    if (!coordinator_ || projection_.state != rc::State::Controlling || localPaused_ ||
        projection_.inputPaused || !inputShaper_.hasPending()) {
        return;
    }
    const bool softBackpressure = !coordinator_->canSendNonCriticalRemoteInput();
    const auto batch = inputShaper_.flush(nowMs, softBackpressure);
    for (size_t idx = 0; idx < batch.count; ++idx) {
        send(batch.items[idx]);
    }
}
void RemoteControlUi::syncTimerState() {
    if (!timer_) return;
    bool probeActive = false;
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    probeActive = probeWriter_ != nullptr;
#endif
    if (active() || probeActive) {
        if (timer_->interval() != 16) timer_->setInterval(16);
        if (!timer_->isActive()) timer_->start();
        return;
    }
    if (!meetingActive_ || tileMenuMode_) {
        if (timer_->isActive()) timer_->stop();
        return;
    }
    if (timer_->interval() != 250) timer_->setInterval(250);
    if (!timer_->isActive()) timer_->start();
}
void RemoteControlUi::tick() {
    refreshTargets();
    updateSafety();
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    captureProbe();
#endif
}
void RemoteControlUi::updateSafety() {
    const auto now = rc::NowMs();
    const bool controller = projection_.state == rc::State::Requesting ||
        projection_.state == rc::State::AwaitingActivation || projection_.state == rc::State::Controlling;
    if (frontendLease_ && controller && !frontendLease_->permits(now)) { stop(); return; }
    if (projection_.state == rc::State::Requesting || projection_.state == rc::State::AwaitingActivation) {
        if (frontendLease_) frontendLease_->deadline = now + rc::LeaseMs;
        if (projection_.state == rc::State::AwaitingActivation) activate();
        return;
    }
    if (projection_.state != rc::State::Controlling) return;
    // A live UI keeps the authorization lease while minimized/in another app.
    // Input admission, including release of held remote keys, is separate.
    if (frontendLease_) frontendLease_->deadline = now + rc::LeaseMs;
    const auto t = target();
    if (!t || !lastFrame_ || now-lastFrame_ > 2000 || !stage_ || !stage_->window() ||
        QApplication::activeWindow() != stage_->window() ||
        stage_->window()->isMinimized() || !t->widget->hasFocus()) { pause(true); return; }
    if (projection_.width < 2 || projection_.height < 2 ||
        std::abs(t->content.width()/t->content.height()*projection_.height/projection_.width-1.0) > 0.02) {
        stop(); return;
    }
    if (pointerExitPaused_ && QApplication::mouseButtons() == Qt::NoButton) {
        pointerExitPaused_ = false;
    }
    if (!pointerExitPaused_) pause(false);
    flushShaped(now);
}
bool RemoteControlUi::eventFilter(QObject* watched,QEvent* event) {
    if (watched == stage_ && (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
        positionEntry();
        if (statusBanner_ && statusBanner_->isVisible()) positionStatusBanner();
    }
    if (projection_.state != rc::State::Controlling && projection_.state != rc::State::AwaitingActivation) return false;
    if (projection_.state == rc::State::Controlling &&
        ((watched == focusTarget_ && (event->type() == QEvent::FocusOut || event->type() == QEvent::Hide)) ||
         (stage_ && watched == stage_->window() && (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Hide ||
          (event->type() == QEvent::WindowStateChange && stage_->window()->isMinimized()))))) {
        pause(true); return false;
    }
    const auto t = target();
    if (!t || watched != t->widget) return false;
    const auto ownsPoint = [&](const QPointF& point) {
        return !t->ownsPoint || t->ownsPoint(point);
    };
    const auto insideInputClip = [&](const QPointF& point) {
        if (!t->inputClip) return true;
        const auto& clip = *t->inputClip;
        // Layout extents use an exclusive right/bottom edge, including when a
        // partial card ends immediately above another strip.
        return clip.width() > 0 && clip.height() > 0 &&
            point.x() >= clip.left() && point.x() < clip.right() &&
            point.y() >= clip.top() && point.y() < clip.bottom();
    };
    const bool pointer = event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonPress ||
        event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::MouseButtonDblClick;
    if (tileMenuMode_ && pointer && t->menuRect.contains(static_cast<QMouseEvent*>(event)->localPos())) {
        inputShaper_.reset();
        if (pointerDown_ || event->type() == QEvent::MouseButtonPress) pause(true);
        return false;
    }
    // The activation click is local UI intent, not an application click on
    // the remote desktop. Consume its matching release even if Ready arrived.
    if (activationClick_) {
        if (event->type() == QEvent::MouseButtonRelease) activationClick_ = false;
        if (event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::MouseMove) return true;
    }
    if (projection_.state == rc::State::AwaitingActivation) {
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick) {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (!ownsPoint(mouse->localPos())) return false;
            if (event->type() == QEvent::MouseButtonPress && mouse->button() == Qt::LeftButton &&
                t->content.contains(mouse->localPos()) && insideInputClip(mouse->localPos())) {
                activationClick_ = true; activate();
            }
            return true;
        }
        return false;
    }
    if (localPaused_) {
        if (event->type() == QEvent::MouseButtonPress) {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (!ownsPoint(mouse->localPos())) return false;
            if (mouse->button() == Qt::LeftButton && t->content.contains(mouse->localPos()) &&
                insideInputClip(mouse->localPos())) {
                pointerExitPaused_ = false;
                activationClick_ = true; t->widget->setFocus(Qt::MouseFocusReason); tick();
            }
            return true;
        }
        if (event->type() == QEvent::MouseButtonDblClick) {
            return ownsPoint(static_cast<QMouseEvent*>(event)->localPos());
        }
        if (event->type() == QEvent::MouseButtonRelease) {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->buttons() == Qt::NoButton && QApplication::mouseButtons() == Qt::NoButton) {
                pointerExitPaused_ = false;
            }
            return ownsPoint(mouse->localPos());
        }
    }
    if (event->type() == QEvent::ShortcutOverride) { event->accept(); return true; }
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_F12 && key->modifiers().testFlag(Qt::ControlModifier) &&
            key->modifiers().testFlag(Qt::AltModifier)) { stop(); return true; }
        if (localPaused_ || projection_.inputPaused) return true;
        if (key->isAutoRepeat() && event->type() == QEvent::KeyRelease) return true;
        const uint32_t keyToken = (projection_.capabilities.controllerKeys == rc::NativeKeyEncoding::UsbHid)
            ? key->nativeVirtualKey() : key->nativeScanCode();
        if ((key->isAutoRepeat() || event->type() == QEvent::KeyRelease) && !heldKeys_.contains(keyToken)) return true;
        const auto input = RemoteControlKey(projection_.capabilities.controllerKeys,
            key->nativeScanCode(), key->nativeVirtualKey(), event->type() == QEvent::KeyPress);
        if (input) {
            if (input->down) heldKeys_.insert(keyToken); else heldKeys_.erase(keyToken);
            sendShaped(*input);
        }
        return true;
    }
    const bool mouse = event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonPress ||
        event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::MouseButtonDblClick;
    if (!mouse && event->type() != QEvent::Wheel) return false;
    const auto point = mouse ? static_cast<QMouseEvent*>(event)->localPos() : static_cast<QWheelEvent*>(event)->position();
    if (!ownsPoint(point)) {
        if (pointerDown_) {
            pointerExitPaused_ = true;
            pause(true);
            return true;
        }
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick) {
            inputShaper_.reset();
        }
        return false;
    }
    if (localPaused_ || projection_.inputPaused) return event->type() != QEvent::MouseMove;
    if (!insideInputClip(point)) {
        if (pointerDown_) { pointerExitPaused_ = true; pause(true); }
        return true;
    }
    const auto normalized = rc::NormalizePointer(point.x(),point.y(),t->content.left(),t->content.top(),
        t->content.width(),t->content.height());
    if (!normalized) {
        if (pointerDown_) { pointerExitPaused_ = true; pause(true); }
        return true;
    }
    rc::Input i;
    i.x = uint16_t(normalized->x); i.y = uint16_t(normalized->y);
    if (event->type() == QEvent::Wheel) {
        const int delta = static_cast<QWheelEvent*>(event)->angleDelta().y();
        if (delta == 0) return true;
        i.kind = rc::InputKind::Wheel; i.code = std::clamp(delta,-1200,1200);
    } else if (event->type() != QEvent::MouseMove) {
        const auto* m = static_cast<QMouseEvent*>(event);
        i.kind = rc::InputKind::Button;
        i.code = m->button() == Qt::LeftButton ? 1 : m->button() == Qt::RightButton ? 2 : m->button() == Qt::MiddleButton ? 3 : 0;
        i.down = event->type() != QEvent::MouseButtonRelease;
        if (i.code == 0) return true;
        if (i.down && heldButtons_.contains(i.code)) return true;
        if (!i.down && !heldButtons_.contains(i.code)) return true;
        if (i.down) heldButtons_.insert(i.code); else heldButtons_.erase(i.code);
        pointerDown_ = !heldButtons_.empty();
    }
    if (event->type() == QEvent::MouseMove && !pointerDown_ && static_cast<QMouseEvent*>(event)->buttons() != Qt::NoButton) return true;
    if (!i.valid()) return true;
    sendShaped(i);
    return event->type() != QEvent::MouseMove;
}
} // namespace MeetingUI
