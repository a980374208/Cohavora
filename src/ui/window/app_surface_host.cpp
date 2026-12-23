// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/window/app_surface_host.h"
#include "src/ui/app_theme.h"
#include "src/ui/effect_background.h"

#include <QtCore/QDynamicPropertyChangeEvent>
#include <QtCore/QEvent>
#include <QtCore/QFileInfo>
#include <QtCore/QList>
#include <QtCore/QMimeData>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QVariant>
#include <QtGui/QDragEnterEvent>
#include <QtGui/QDragMoveEvent>
#include <QtGui/QDropEvent>
#include <QtWidgets/QWidget>

#include <algorithm>
#include <array>
#include <utility>

namespace MeetingUI::Window {
namespace {

constexpr float kDefaultWindowCornerRadius = 12.0f;
constexpr int kIdleFreezeDelayMs = 5000;
constexpr char kExplicitOriginProperty[] = "cohavoraExplicitOrigin";

int g_highLoadMeetingCount = 0;
QList<AppSurfaceHost *> &allSurfaceHosts() {
  static QList<AppSurfaceHost *> hosts;
  return hosts;
}

EffectCoverage toEffectCoverage(SurfaceCoverage coverage) {
  return static_cast<EffectCoverage>(static_cast<int>(coverage));
}

bool isSupportedThemeDropSuffix(const QString &suffix) {
  static const std::array<QString, 6> kSupported = {
      QStringLiteral("cohatheme"),
      QStringLiteral("json"),
      QStringLiteral("webp"),
      QStringLiteral("png"),
      QStringLiteral("jpg"),
      QStringLiteral("jpeg"),
  };
  return std::find(kSupported.begin(), kSupported.end(), suffix) !=
         kSupported.end();
}

QString extractDroppableThemeFile(const QMimeData *mime) {
  if (!mime || !mime->hasUrls())
    return {};
  for (const QUrl &url : mime->urls()) {
    if (!url.isLocalFile())
      continue;
    const QString localFile = url.toLocalFile();
    if (localFile.isEmpty())
      continue;
    const QString suffix = QFileInfo(localFile).suffix().toLower();
    if (isSupportedThemeDropSuffix(suffix))
      return localFile;
  }
  return {};
}

} // namespace

void AppSurfaceHost::setGlobalHighLoadMeetingActive(bool active) {
  const int prev = g_highLoadMeetingCount;
  g_highLoadMeetingCount = active ? (prev + 1) : std::max(0, prev - 1);
  if ((prev > 0) == (g_highLoadMeetingCount > 0))
    return;
  const auto snapshot = allSurfaceHosts();
  for (AppSurfaceHost *host : snapshot) {
    if (host)
      host->evaluateIdleAutoFreeze();
  }
}

AppSurfaceHost::AppSurfaceHost(QWidget *hostWidget,
                               Cohavora::Effects::Scene scene,
                               SurfaceCoverage coverage,
                               QObject *parent)
    : QObject(parent ? parent : hostWidget),
      host_(hostWidget),
      scene_(scene),
      coverage_(coverage) {
  idleFreezeTimer_ = new QTimer(this);
  idleFreezeTimer_->setSingleShot(true);
  idleFreezeTimer_->setInterval(kIdleFreezeDelayMs);
  connect(idleFreezeTimer_, &QTimer::timeout, this, [this] {
    if (!host_ || coverage_ != SurfaceCoverage::FullWindow)
      return;
    QWidget *win = host_->window();
    if (g_highLoadMeetingCount > 0 && host_->isVisible() && win &&
        !win->isActiveWindow()) {
      idleAutoFrozen_ = true;
      syncEffectiveMediaFrozen();
    }
  });
  allSurfaceHosts().append(this);
  if (host_) {
    host_->installEventFilter(this);
    ensureLayer();
    syncLayout();
  }
  AppTheme::observeChanges(*this, [this] {
    if (followGlobalTheme_ && layer_) {
      setEffectPackage(layer_, AppTheme::activeThemePackage());
    }
  });
  evaluateIdleAutoFreeze();
}

AppSurfaceHost::~AppSurfaceHost() {
  allSurfaceHosts().removeOne(this);
  if (idleFreezeTimer_)
    idleFreezeTimer_->stop();
  if (host_) {
    host_->removeEventFilter(this);
    if (dropEnabled_) {
      host_->setAcceptDrops(false);
    }
  }
  retire();
}

void AppSurfaceHost::setScene(Cohavora::Effects::Scene scene) {
  if (scene_ == scene)
    return;
  scene_ = scene;
  if (layer_) {
    setEffectScene(layer_, scene_);
    syncLayout();
  }
}

void AppSurfaceHost::setCoverage(SurfaceCoverage coverage) {
  if (coverage_ == coverage)
    return;
  coverage_ = coverage;
  if (layer_) {
    setEffectCoverage(layer_, toEffectCoverage(coverage_));
    syncLayout();
  }
  evaluateIdleAutoFreeze();
}

void AppSurfaceHost::setBoundaryWidget(QWidget *boundary) {
  if (boundary_ == boundary)
    return;
  boundary_ = boundary;
  if (layer_) {
    setEffectBoundary(layer_, boundary_.data());
    syncLayout();
  }
}

void AppSurfaceHost::setCornerRadii(
    const Cohavora::Effects::CornerRadii &radii) {
  explicitRadii_ = radii;
  hasExplicitRadii_ = true;
  ensureLayer();
  applyCornerAndInset();
}

void AppSurfaceHost::setOriginInWindow(const QPoint &origin,
                                       const QSize &totalWindowSize) {
  ensureLayer();
  if (!layer_)
    return;
  if (!totalWindowSize.isValid() || totalWindowSize.isEmpty()) {
    layer_->setProperty(kExplicitOriginProperty, QVariant());
    syncLayout();
    return;
  }
  layer_->setProperty(kExplicitOriginProperty, true);
  Cohavora::Effects::SurfaceOrigin surfaceOrigin;
  surfaceOrigin.offsetX = static_cast<float>(origin.x());
  surfaceOrigin.offsetY = static_cast<float>(origin.y());
  surfaceOrigin.totalW = static_cast<float>(totalWindowSize.width());
  surfaceOrigin.totalH = static_cast<float>(totalWindowSize.height());
  setEffectOrigin(layer_, surfaceOrigin);
}

void AppSurfaceHost::setManualGeometry(const QRect &rect) {
  manualRect_ = rect;
  ensureLayer();
  if (layer_) {
    setEffectManualGeometry(layer_, manualRect_);
    syncLayout();
  }
}

void AppSurfaceHost::setEffectState(Cohavora::Effects::State state) {
  state_ = state;
  ensureLayer();
  if (layer_) {
    MeetingUI::setEffectState(layer_, state_);
  }
}

void AppSurfaceHost::setPointerReactionScale(float scale) {
  const float clamped = std::clamp(scale, 0.0f, 2.0f);
  if (pointerReactionScale_ == clamped)
    return;
  pointerReactionScale_ = clamped;
  if (layer_) {
    setEffectPointerReactionScale(layer_, pointerReactionScale_);
  }
}

void AppSurfaceHost::setMediaLoadFrozen(bool frozen) {
  if (mediaLoadFrozen_ == frozen)
    return;
  mediaLoadFrozen_ = frozen;
  syncEffectiveMediaFrozen();
}

void AppSurfaceHost::syncEffectiveMediaFrozen() {
  if (layer_) {
    setEffectMediaFrozen(layer_, mediaLoadFrozen_ || idleAutoFrozen_);
  }
}

void AppSurfaceHost::evaluateIdleAutoFreeze() {
  const bool eligible = coverage_ == SurfaceCoverage::FullWindow && host_ &&
                        host_->isVisible() && g_highLoadMeetingCount > 0;
  QWidget *win = eligible ? host_->window() : nullptr;
  const bool shouldWaitToFreeze = eligible && win && !win->isActiveWindow();
  if (shouldWaitToFreeze) {
    if (!idleAutoFrozen_ && idleFreezeTimer_ && !idleFreezeTimer_->isActive()) {
      idleFreezeTimer_->start();
    }
  } else {
    if (idleFreezeTimer_)
      idleFreezeTimer_->stop();
    if (idleAutoFrozen_) {
      idleAutoFrozen_ = false;
      syncEffectiveMediaFrozen();
    }
  }
}

void AppSurfaceHost::setCustomPackage(
    std::shared_ptr<const Cohavora::Effects::ThemePackage> pkg) {
  followGlobalTheme_ = false;
  customPackage_ = std::move(pkg);
  ensureLayer();
  if (layer_) {
    setEffectPackage(layer_, customPackage_);
  }
}

void AppSurfaceHost::setFollowGlobalTheme(bool follow) {
  if (followGlobalTheme_ == follow)
    return;
  followGlobalTheme_ = follow;
  if (layer_) {
    setEffectPackage(layer_, followGlobalTheme_ ? AppTheme::activeThemePackage()
                                                : customPackage_);
  }
}

void AppSurfaceHost::setDropEnabled(bool enabled) {
  if (dropEnabled_ == enabled)
    return;
  dropEnabled_ = enabled;
  if (host_) {
    host_->setAcceptDrops(enabled);
  }
}

void AppSurfaceHost::syncLayout() {
  ensureLayer();
  if (!host_ || !layer_)
    return;
  applyCornerAndInset();
  if (manualRect_.isValid() && !manualRect_.isEmpty()) {
    setEffectManualGeometry(layer_, manualRect_);
  }
  if (!layer_->property(kExplicitOriginProperty).toBool()) {
    if (QWidget *win = host_->window()) {
      const QPoint posInWin = layer_->mapTo(win, QPoint(0, 0));
      const QSize winSize = win->size();
      Cohavora::Effects::SurfaceOrigin origin;
      origin.offsetX = static_cast<float>(posInWin.x());
      origin.offsetY = static_cast<float>(posInWin.y());
      origin.totalW = static_cast<float>(std::max(0, winSize.width()));
      origin.totalH = static_cast<float>(std::max(0, winSize.height()));
      setEffectOrigin(layer_, origin);
    }
  }
  layer_->lower();
}

void AppSurfaceHost::retire() {
  if (layer_) {
    layer_->hide();
    layer_->deleteLater();
    layer_.clear();
  }
}

bool AppSurfaceHost::isFirstFrameSettled() const {
  return layer_ ? isEffectFirstFrameSettled(layer_) : true;
}

void AppSurfaceHost::observeFirstFrameSettled(QObject *context,
                                              std::function<void()> callback) {
  if (!callback)
    return;
  if (!layer_) {
    callback();
    return;
  }
  observeEffectFirstFrame(layer_, context, std::move(callback));
}

bool AppSurfaceHost::eventFilter(QObject *watched, QEvent *event) {
  if (watched != host_ || !host_ || !event)
    return QObject::eventFilter(watched, event);

  switch (event->type()) {
  case QEvent::Show:
    ensureLayer();
    if (layer_) {
      layer_->show();
      layer_->lower();
    }
    syncLayout();
    evaluateIdleAutoFreeze();
    break;
  case QEvent::Hide:
    if (layer_) {
      layer_->hide();
    }
    evaluateIdleAutoFreeze();
    break;
  case QEvent::WindowActivate:
  case QEvent::WindowDeactivate:
    evaluateIdleAutoFreeze();
    break;
  case QEvent::Resize:
  case QEvent::Move:
  case QEvent::WindowStateChange:
    syncLayout();
    break;
  case QEvent::DynamicPropertyChange: {
    const auto *propEvent =
        static_cast<const QDynamicPropertyChangeEvent *>(event);
    if (propEvent &&
        (propEvent->propertyName() == QByteArrayLiteral("framelessSquareBorder") ||
         propEvent->propertyName() == QByteArrayLiteral("nativeOpaqueFrameless"))) {
      applyCornerAndInset();
      syncLayout();
    }
    break;
  }
  case QEvent::DragEnter:
    if (dropEnabled_) {
      auto *dragEvent = static_cast<QDragEnterEvent *>(event);
      if (!extractDroppableThemeFile(dragEvent->mimeData()).isEmpty()) {
        dragEvent->acceptProposedAction();
        return true;
      }
    }
    break;
  case QEvent::DragMove:
    if (dropEnabled_) {
      auto *dragMove = static_cast<QDragMoveEvent *>(event);
      if (!extractDroppableThemeFile(dragMove->mimeData()).isEmpty()) {
        dragMove->acceptProposedAction();
        return true;
      }
    }
    break;
  case QEvent::Drop:
    if (dropEnabled_) {
      auto *dropEvent = static_cast<QDropEvent *>(event);
      const QString filePath =
          extractDroppableThemeFile(dropEvent->mimeData());
      if (!filePath.isEmpty()) {
        dropEvent->acceptProposedAction();
        emit themePackageDropped(filePath);
        return true;
      }
    }
    break;
  default:
    break;
  }
  return QObject::eventFilter(watched, event);
}

void AppSurfaceHost::ensureLayer() {
  if (!host_ || layer_)
    return;
  if (auto *existing = host_->findChild<QWidget *>(
          QStringLiteral("cohavoraEffectBackground"),
          Qt::FindDirectChildrenOnly)) {
    layer_ = existing;
    setEffectScene(layer_, scene_);
    setEffectCoverage(layer_, toEffectCoverage(coverage_));
    setEffectBoundary(layer_, boundary_.data());
  } else {
    layer_ = installSurfaceEffect(host_, scene_, toEffectCoverage(coverage_),
                                  boundary_.data());
  }
  if (layer_) {
    MeetingUI::setEffectState(layer_, state_);
    setEffectPointerReactionScale(layer_, pointerReactionScale_);
    setEffectMediaFrozen(layer_, mediaLoadFrozen_ || idleAutoFrozen_);
    setEffectPackage(layer_, followGlobalTheme_ ? AppTheme::activeThemePackage()
                                                : customPackage_);
    if (manualRect_.isValid() && !manualRect_.isEmpty()) {
      setEffectManualGeometry(layer_, manualRect_);
    }
    if (host_->isVisible()) {
      layer_->show();
    }
  }
}

void AppSurfaceHost::applyCornerAndInset() {
  if (!host_ || !layer_)
    return;
  QWidget *win = host_->window();
  const bool isTopLevel = host_->isWindow();
  const bool isMaximizedOrFull =
      win && (win->isMaximized() || win->isFullScreen());
  const bool squareBorder =
      host_->property("framelessSquareBorder").toBool();
  const bool opaqueTopLevel =
      isTopLevel && (host_->property("nativeOpaqueFrameless").toBool() ||
                     !host_->testAttribute(Qt::WA_TranslucentBackground));

  int inset = 0;
  Cohavora::Effects::CornerRadii radii{};
  if (isTopLevel) {
    if (isMaximizedOrFull) {
      inset = 0;
      radii = {};
    } else if (squareBorder) {
      inset = 1;
      radii = {};
    } else if (opaqueTopLevel) {
      inset = 0;
      radii = {};
    } else {
      inset = 0;
      radii = hasExplicitRadii_
                  ? explicitRadii_
                  : Cohavora::Effects::CornerRadii{
                        kDefaultWindowCornerRadius, kDefaultWindowCornerRadius,
                        kDefaultWindowCornerRadius, kDefaultWindowCornerRadius};
    }
  } else {
    inset = squareBorder ? 1 : 0;
    radii = hasExplicitRadii_ ? explicitRadii_
                              : Cohavora::Effects::CornerRadii{};
  }
  setEffectInset(layer_, inset);
  setEffectCorners(layer_, radii);
}

} // namespace MeetingUI::Window
