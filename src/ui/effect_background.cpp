// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/visual_mode.h"
#include "effect_background.h"
#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"

#include <QtCore/QByteArray>
#include <QtCore/QChildEvent>
#include <QtCore/QElapsedTimer>
#include <QtCore/QPointer>
#include <QtCore/QSettings>
#include <QtCore/QTimer>
#include <QtGui/QImage>
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
#include <QtWidgets/QRhiWidget>
#else
#include <QtGui/QOpenGLExtraFunctions>
#include <QtWidgets/QOpenGLWidget>
#endif
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtWidgets/QAccessibleWidget>
#include <QtWidgets/QApplication>
#include <QtWidgets/QBoxLayout>
#include <QtWidgets/QLineEdit>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <utility>
#include <vector>

#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
#include "src/visual_effects/rhi_renderer.h"
static void ensureEffectQsbResources() {
  static const bool registered = [] {
    Q_INIT_RESOURCE(effect_qsb_shaders);
    return true;
  }();
  Q_UNUSED(registered);
}
#else
#include "src/visual_effects/renderer.h"
#endif

namespace MeetingUI {
namespace {
using namespace Cohavora::Effects;
using Role = AppTheme::ColorRole;

constexpr char kPendingCustomThemeKey[] = "ui/pendingCustomTheme";
constexpr int kMaxPosterWidth = 3840;
constexpr int kMaxPosterHeight = 2160;
constexpr size_t kMaxGuardHashes = 32;

Color colorOf(Role role) { return Color::rgb(AppTheme::color(role).rgb()); }

bool isWindowBaseScene(Scene scene) {
  return scene == Scene::Home || scene == Scene::FullWindow ||
         scene == Scene::RoomPerimeter;
}

bool isSubduedScene(Scene scene) {
  return scene == Scene::FullSidebar || scene == Scene::Assistant ||
         scene == Scene::Minutes;
}

bool hasAnyCornerRadius(const CornerRadii &c) {
  return c.topLeft > 0.f || c.topRight > 0.f || c.bottomRight > 0.f ||
         c.bottomLeft > 0.f;
}

bool cornersEqual(const CornerRadii &a, const CornerRadii &b) {
  return a.topLeft == b.topLeft && a.topRight == b.topRight &&
         a.bottomRight == b.bottomRight && a.bottomLeft == b.bottomLeft;
}

bool originsEqual(const SurfaceOrigin &a, const SurfaceOrigin &b) {
  return a.offsetX == b.offsetX && a.offsetY == b.offsetY &&
         a.totalW == b.totalW && a.totalH == b.totalH;
}

QPainterPath roundedCornersPath(const QRectF &r, const CornerRadii &c) {
  QPainterPath path;
  const qreal maxR = std::max<qreal>(0.0, std::min(r.width(), r.height()) * 0.5);
  const qreal tl = std::clamp(static_cast<qreal>(c.topLeft), 0.0, maxR);
  const qreal tr = std::clamp(static_cast<qreal>(c.topRight), 0.0, maxR);
  const qreal br = std::clamp(static_cast<qreal>(c.bottomRight), 0.0, maxR);
  const qreal bl = std::clamp(static_cast<qreal>(c.bottomLeft), 0.0, maxR);
  if (tl <= 0.0 && tr <= 0.0 && br <= 0.0 && bl <= 0.0) {
    path.addRect(r);
    return path;
  }
  if (tl == tr && tl == br && tl == bl) {
    path.addRoundedRect(r, tl, tl);
    return path;
  }
  path.moveTo(r.left() + tl, r.top());
  path.lineTo(r.right() - tr, r.top());
  if (tr > 0.0) {
    path.arcTo(QRectF(r.right() - 2.0 * tr, r.top(), 2.0 * tr, 2.0 * tr), 90.0, -90.0);
  }
  path.lineTo(r.right(), r.bottom() - br);
  if (br > 0.0) {
    path.arcTo(QRectF(r.right() - 2.0 * br, r.bottom() - 2.0 * br, 2.0 * br, 2.0 * br),
               0.0, -90.0);
  }
  path.lineTo(r.left() + bl, r.bottom());
  if (bl > 0.0) {
    path.arcTo(QRectF(r.left(), r.bottom() - 2.0 * bl, 2.0 * bl, 2.0 * bl), 270.0, -90.0);
  }
  path.lineTo(r.left(), r.top() + tl);
  if (tl > 0.0) {
    path.arcTo(QRectF(r.left(), r.top(), 2.0 * tl, 2.0 * tl), 180.0, -90.0);
  }
  path.closeSubpath();
  return path;
}

using Sha256Digest = std::array<uint8_t, 32>;

struct CustomThemeGuardState {
  std::vector<Sha256Digest> verifiedHashes;
  std::vector<Sha256Digest> blockedHashes;
  std::vector<Sha256Digest> inFlightHashes;
  std::vector<Sha256Digest> swappedHashes;
  bool fallbackScheduled = false;
  bool quitCleanupConnected = false;
};

CustomThemeGuardState &guardState() {
  static CustomThemeGuardState state;
  return state;
}

bool containsHash(const std::vector<Sha256Digest> &list, const Sha256Digest &hash) {
  return std::find(list.begin(), list.end(), hash) != list.end();
}

void pushBoundedHash(std::vector<Sha256Digest> &list, const Sha256Digest &hash) {
  if (containsHash(list, hash))
    return;
  if (list.size() >= kMaxGuardHashes)
    list.erase(list.begin());
  list.push_back(hash);
}

void removeHash(std::vector<Sha256Digest> &list, const Sha256Digest &hash) {
  list.erase(std::remove(list.begin(), list.end(), hash), list.end());
}

QString encodePendingHash(const Sha256Digest &hash) {
  return QString::fromLatin1(
      QByteArray(reinterpret_cast<const char *>(hash.data()),
                 static_cast<int>(hash.size()))
          .toHex());
}

bool decodePendingHash(const QVariant &value, Sha256Digest &out) {
  if (value.type() == QVariant::ByteArray) {
    const QByteArray raw = value.toByteArray();
    if (raw.size() == 32) {
      std::memcpy(out.data(), raw.constData(), 32);
      return true;
    }
  }
  const QByteArray hex = value.toString().trimmed().toLatin1().toLower();
  if (hex.size() != 64)
    return false;
  const QByteArray decoded = QByteArray::fromHex(hex);
  if (decoded.size() != 32 || decoded.toHex() != hex)
    return false;
  std::memcpy(out.data(), decoded.constData(), 32);
  return true;
}

void scheduleCustomThemeFallback() {
  auto &state = guardState();
  if (state.fallbackScheduled || AppTheme::visualMode() != Mode::Custom)
    return;
  state.fallbackScheduled = true;
  QTimer::singleShot(0, qApp, [] {
    guardState().fallbackScheduled = false;
    if (AppTheme::visualMode() == Mode::Custom)
      AppTheme::setVisualMode(Mode::Nebula);
  });
}

bool checkAndHandleLeftoverPending(const Sha256Digest &hash) {
  auto &state = guardState();
  if (containsHash(state.blockedHashes, hash))
    return true;
  if (containsHash(state.verifiedHashes, hash))
    return false;
  if (containsHash(state.inFlightHashes, hash))
    return false;
  QSettings settings;
  Sha256Digest pending{};
  if (decodePendingHash(settings.value(QLatin1String(kPendingCustomThemeKey)), pending) &&
      pending == hash) {
    pushBoundedHash(state.blockedHashes, hash);
    settings.remove(QLatin1String(kPendingCustomThemeKey));
    settings.sync();
    scheduleCustomThemeFallback();
    return true;
  }
  return false;
}

void clearPendingSettingIfMatches(const std::vector<Sha256Digest> &hashes) {
  if (hashes.empty())
    return;
  QSettings settings;
  Sha256Digest pending{};
  if (decodePendingHash(settings.value(QLatin1String(kPendingCustomThemeKey)), pending) &&
      containsHash(hashes, pending)) {
    settings.remove(QLatin1String(kPendingCustomThemeKey));
    settings.sync();
  }
}

void armCustomThemePendingGuard(const Sha256Digest &hash) {
  auto &state = guardState();
  if (containsHash(state.blockedHashes, hash) ||
      containsHash(state.verifiedHashes, hash) ||
      containsHash(state.inFlightHashes, hash)) {
    return;
  }
  pushBoundedHash(state.inFlightHashes, hash);
  QSettings settings;
  const QString hex = encodePendingHash(hash);
  if (settings.value(QLatin1String(kPendingCustomThemeKey)).toString() != hex) {
    settings.setValue(QLatin1String(kPendingCustomThemeKey), hex);
    settings.sync();
  }
  if (!state.quitCleanupConnected && qApp) {
    state.quitCleanupConnected = true;
    QObject::connect(qApp, &QCoreApplication::aboutToQuit, [] {
      auto &st = guardState();
      std::vector<Sha256Digest> toClear;
      toClear.reserve(st.swappedHashes.size() + st.inFlightHashes.size());
      toClear.insert(toClear.end(), st.swappedHashes.begin(), st.swappedHashes.end());
      toClear.insert(toClear.end(), st.inFlightHashes.begin(), st.inFlightHashes.end());
      if (!toClear.empty()) {
        clearPendingSettingIfMatches(toClear);
      }
      st.swappedHashes.clear();
      st.inFlightHashes.clear();
    });
  }
}

void markCustomThemeVerified(const Sha256Digest &hash) {
  auto &state = guardState();
  removeHash(state.inFlightHashes, hash);
  removeHash(state.swappedHashes, hash);
  pushBoundedHash(state.verifiedHashes, hash);
  clearPendingSettingIfMatches({hash});
}

class Surface;
class Scheduler final : public QObject {
public:
  QTimer timer;
  QElapsedTimer clock;
  QList<Surface *> clients;
#if QT_VERSION < QT_VERSION_CHECK(6, 7, 0)
  QHash<QOpenGLContextGroup *, Renderer::Cache> caches;
#endif
  Scheduler() {
    clock.start();
    timer.setSingleShot(true);
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer, &QTimer::timeout, this, [this] { tick(); });
  }
  void wake() {
    if (!timer.isActive() || timer.remainingTime() > 16)
      timer.start(0);
  }
  void tick();
};
int g_activeMediaStreamLoad = 0;
std::weak_ptr<Scheduler> g_currentScheduler;

Quality capQualityByMediaLoad(Quality q, int activeStreams) noexcept {
  if (q >= Quality::Static)
    return q;
  if (activeStreams >= 4)
    return std::max(q, Quality::Low);
  if (activeStreams >= 2)
    return std::max(q, Quality::Medium);
  return q;
}

std::shared_ptr<Scheduler> scheduler() {
  // GUI-thread only. No GL resource or timer outlives the last surface.
  auto s = g_currentScheduler.lock();
  if (!s) {
    s = std::make_shared<Scheduler>();
    g_currentScheduler = s;
  }
  return s;
}

void wakeSchedulerIfAlive() {
  if (auto s = g_currentScheduler.lock())
    s->wake();
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
class Surface final : public QRhiWidget {
public:
  explicit Surface(QWidget *parent, Scene scene) : QRhiWidget(nullptr) {
    ensureEffectQsbResources();
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    setObjectName("cohavoraEffectSurface");
    motion.frame.scene = scene;
#ifdef Q_OS_WIN
    setApi(QRhiWidget::Api::Direct3D11);
#endif
    if (parent)
      setParent(parent);
    owner->clients.append(this);
    connect(this, &QRhiWidget::frameSubmitted, this, [this] { onFrameSwapped(); });
    connect(this, &QRhiWidget::renderFailed, this, [this] {
      ready = false;
      renderFailedFlag = true;
      notifyParentSettled();
      QTimer::singleShot(0, this, [this] {
        if (!ready)
          hide();
      });
    });
  }
  ~Surface() override {
    owner->clients.removeOne(this);
    owner->wake();
    cleanup();
  }
  void cleanup() {
    owner->clients.removeOne(this);
    ready = false;
    renderer.release();
    firstFrameDrawn = false;
    customPackageDirty = customPackage != nullptr;
  }
  void releaseResources() override {
    ready = false;
    renderer.release();
    firstFrameDrawn = false;
    customPackageDirty = customPackage != nullptr;
  }
  Mode resolvedMode() const {
    if (customPackage && !customPackageBlocked)
      return Mode::Custom;
    const Mode globalMode = AppTheme::visualMode();
    return globalMode == Mode::Custom ? Mode::Nebula : globalMode;
  }
  bool hasCustomMultiLayerPipeline() const noexcept {
    return renderer.hasCustomMultiLayerPipeline();
  }
  bool isStaticCustomTheme() const noexcept {
    return resolvedMode() == Mode::Custom && customPackage &&
           !customPackageBlocked && renderer.hasCustomMultiLayerPipeline() &&
           !isThemePackageTimeAnimated(*customPackage);
  }
  void setCustomPackage(std::shared_ptr<const ThemePackage> pkg, bool blocked) {
    if (customPackage == pkg && customPackageBlocked == blocked)
      return;
    customPackage = std::move(pkg);
    customPackageBlocked = blocked;
    customPackageDirty = true;
    pendingVerifyActive = false;
    verifyTimerScheduled = false;
    wake();
  }
  void onFrameSwapped() {
    if (!pendingVerifyActive)
      return;
    const Sha256Digest hash = pendingVerifyHash;
    pendingVerifyActive = false;
    auto &guard = guardState();
    if (!containsHash(guard.inFlightHashes, hash))
      return;
    pushBoundedHash(guard.swappedHashes, hash);
    if (!verifyTimerScheduled && qApp) {
      verifyTimerScheduled = true;
      QTimer::singleShot(300, qApp, [hash] { markCustomThemeVerified(hash); });
    }
  }
  void initialize(QRhiCommandBuffer *cb) override {
    (void)cb;
    ready = renderer.initialize(rhi());
    if (!ready) {
      qWarning("Visual effect QRhi unavailable");
      renderFailedFlag = true;
      notifyParentSettled();
      QTimer::singleShot(0, this, [this] { hide(); });
      return;
    }
    if (!renderer.hasCustomMultiLayerPipeline()) {
      qWarning("Visual effect custom multi-layer QRhi shader pipeline unavailable");
    }
    customPackageDirty = (customPackage != nullptr && !customPackageBlocked);
    owner->wake();
    update();
  }
  void render(QRhiCommandBuffer *cb) override {
    if (!ready)
      return;
    QElapsedTimer paintTimer;
    paintTimer.start();

    const ThemePackage *activePkg =
        (customPackage && !customPackageBlocked) ? customPackage.get() : nullptr;
    if (activePkg) {
      const Sha256Digest activeHash = effectivePackageHash(*activePkg);
      auto &guard = guardState();
      if (!containsHash(guard.verifiedHashes, activeHash)) {
        armCustomThemePendingGuard(activeHash);
      }
    }
    if (customPackageDirty || renderer.needsCustomTextureReupload(activePkg)) {
      renderer.setCustomPackage(activePkg);
      customPackageDirty = false;
    }

    motion.frame.mode = resolvedMode();

    const float reactScale = std::clamp(pointerReactionScale, 0.f, 2.f);
    Frame scaledFrame = motion.frame;
#ifdef COHAVORA_VISUAL_REGRESSION
    const bool visualRegressionFixed =
        qApp && qApp->property("cohavoraVisualTimeMs").isValid();
    if (!visualRegressionFixed) {
      scaledFrame.quality =
          capQualityByMediaLoad(scaledFrame.quality, g_activeMediaStreamLoad);
    }
#else
    scaledFrame.quality =
        capQualityByMediaLoad(scaledFrame.quality, g_activeMediaStreamLoad);
#endif
    scaledFrame.influence *= reactScale;
    std::array<TrailPoint, Motion::kMaxTrailPoints> scaledTrail = motion.trail;
    for (auto &tp : scaledTrail) {
      tp.strength *= reactScale;
    }

    DrawOptions opts;
    opts.dpr = float(devicePixelRatioF());
    opts.corners = corners;
    opts.origin = origin;
    opts.trail = scaledTrail.data();
    opts.trailCount = static_cast<int>(scaledTrail.size());
    opts.trailReachScale = motion.trailReachScale;
    opts.globalIntensity = isSubduedScene(motion.frame.scene) ? 0.65f : 1.0f;

    const auto palette = Palette::resolve(
        colorOf(isWindowBaseScene(motion.frame.scene) ? Role::Window : Role::Surface),
        colorOf(Role::Accent));
    float seconds = float(animationMs % 3600000) / 1000.f;
#ifdef COHAVORA_VISUAL_REGRESSION
    const auto fixedTime = qApp->property("cohavoraVisualTimeMs");
    if (fixedTime.isValid()) {
      seconds = fixedTime.toInt() / 1000.f;
      scaledFrame.elapsed = seconds;
      scaledFrame.x = scaledFrame.y = .5f;
      scaledFrame.influence = 0.f;
      scaledFrame.recoveryBlend = 1.f;
      scaledTrail.fill({});
      if (property("cohavoraPaintedMs") != fixedTime)
        setProperty("cohavoraPaintedMs", fixedTime);
    }
#endif
    renderer.drawWithOptions(rhi(), cb, renderTarget(), sampleCount(),
                             scaledFrame, palette, float(width()),
                             float(height()), seconds, opts);

    if (activePkg) {
      const Sha256Digest activeHash = effectivePackageHash(*activePkg);
      auto &guard = guardState();
      if (!containsHash(guard.verifiedHashes, activeHash) &&
          containsHash(guard.inFlightHashes, activeHash)) {
        pendingVerifyHash = activeHash;
        pendingVerifyActive = true;
        pushBoundedHash(guard.swappedHashes, activeHash);
      }
    }

    const bool wasFirstFrame = !firstFrameDrawn;
    firstFrameDrawn = true;
    lastPaintCostMs = float(paintTimer.nsecsElapsed()) / 1000000.f;
    if (wasFirstFrame)
      notifyParentSettled();
  }
  void wake() {
    next = 0;
    owner->wake();
    update();
  }
  bool canWakeFromInput() const noexcept {
    if (isStaticCustomTheme() && firstFrameDrawn &&
        !customPackageDirty && !pendingVerifyActive)
      return false;
    if (motion.frame.quality == Quality::Disabled)
      return false;
    if (motion.frame.quality == Quality::Static) {
      if (g_activeMediaStreamLoad > 0 || motion.isStaticPermanentlyLatched())
        return false;
      const float pendingSec =
          (last > 0)
              ? float(std::max<qint64>(0, owner->clock.elapsed() - last)) / 1000.f
              : 0.f;
      return motion.canRecoverFromStaticAfter(pendingSec);
    }
    return true;
  }
  QPointer<QBoxLayout> titleRow;
  int gapIndex = -1;
  Motion motion;
  CornerRadii corners{};
  SurfaceOrigin origin{};
  float pointerReactionScale = 1.0f;
  std::shared_ptr<const ThemePackage> customPackage;
  Sha256Digest pendingVerifyHash{};
  bool pendingVerifyActive = false;
  bool verifyTimerScheduled = false;
  bool customPackageBlocked = false;
  bool customPackageDirty = false;
  std::shared_ptr<Scheduler> owner = scheduler();
  QPoint lastPointer;
  qint64 movedAt = 0;
  qint64 next = 0, last = 0;
  qint64 animationMs = 0;
  double homeDeadline = 0;
  float lastPaintCostMs = 0.f;
  void notifyParentSettled() {
    if (onFirstFrameSettled)
      onFirstFrameSettled();
  }
  std::function<void()> onFirstFrameSettled;
  bool ready = false, throttled = false, firstFrameDrawn = false,
       renderFailedFlag = false;

private:
  RhiRenderer renderer;
};
#else
class Surface final : public QOpenGLWidget {
public:
  explicit Surface(QWidget *parent, Scene scene) : QOpenGLWidget(parent) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    setObjectName("cohavoraEffectSurface");
    motion.frame.scene = scene;
#ifdef COHAVORA_HAS_LINUX_WINDOW_FRAME
    if (scene == Scene::Login || scene == Scene::FullWindow ||
        scene == Scene::RoomPerimeter || scene == Scene::FullSidebar) {
      auto fmt = format();
      fmt.setAlphaBufferSize(8);
      setFormat(fmt);
    }
#endif
    owner->clients.append(this);
    connect(this, &QOpenGLWidget::frameSwapped, this, [this] { onFrameSwapped(); });
  }
  ~Surface() override {
    owner->clients.removeOne(this);
    owner->wake();
    cleanup();
  }
  void showEvent(QShowEvent *e) override {
    QOpenGLWidget::showEvent(e);
    QTimer::singleShot(0, this, [this] {
      if (isVisible() && !size().isEmpty() && !isValid()) {
        renderFailedFlag = true;
        notifyParentSettled();
        hide();
      }
    });
  }
  void cleanup() {
    disconnect(lost);
    owner->clients.removeOne(this);
    if (!ready)
      return;
    ready = false;
    if (auto *ctx = context()) {
      makeCurrent();
      if (QOpenGLContext::currentContext() == ctx) {
        auto *gl = ctx->extraFunctions();
        if (vao)
          gl->glDeleteVertexArrays(1, &vao);
        renderer.release(*gl);
        doneCurrent();
      } else {
        renderer = Renderer{};
      }
      auto group = ctx->shareGroup();
      if (owner->caches.value(group).expired())
        owner->caches.remove(group);
    } else {
      renderer = Renderer{};
    }
    vao = 0;
    firstFrameDrawn = false;
    customPackageDirty = customPackage != nullptr;
  }
  Mode resolvedMode() const {
    if (customPackage && !customPackageBlocked)
      return Mode::Custom;
    const Mode globalMode = AppTheme::visualMode();
    return globalMode == Mode::Custom ? Mode::Nebula : globalMode;
  }
  bool hasCustomMultiLayerPipeline() const noexcept {
    return renderer.hasCustomMultiLayerPipeline();
  }
  bool isStaticCustomTheme() const noexcept {
    return resolvedMode() == Mode::Custom && customPackage &&
           !customPackageBlocked && renderer.hasCustomMultiLayerPipeline() &&
           !isThemePackageTimeAnimated(*customPackage);
  }
  void setCustomPackage(std::shared_ptr<const ThemePackage> pkg, bool blocked) {
    if (customPackage == pkg && customPackageBlocked == blocked)
      return;
    customPackage = std::move(pkg);
    customPackageBlocked = blocked;
    customPackageDirty = true;
    pendingVerifyActive = false;
    verifyTimerScheduled = false;
    wake();
  }
  void onFrameSwapped() {
    if (!pendingVerifyActive)
      return;
    const Sha256Digest hash = pendingVerifyHash;
    pendingVerifyActive = false;
    auto &guard = guardState();
    if (!containsHash(guard.inFlightHashes, hash))
      return;
    pushBoundedHash(guard.swappedHashes, hash);
    if (!verifyTimerScheduled && qApp) {
      verifyTimerScheduled = true;
      QTimer::singleShot(300, qApp, [hash] { markCustomThemeVerified(hash); });
    }
  }
  void initializeGL() override {
    auto *ctx = context();
    const bool core = !ctx->isOpenGLES() &&
                      ctx->format().profile() == QSurfaceFormat::CoreProfile;
    auto *gl = ctx->extraFunctions();
    ready = renderer.initialize(*gl, owner->caches[ctx->shareGroup()], core);
    if (!ready) {
      qWarning("Visual effect unavailable, stage=%d", int(renderer.stage));
      owner->caches.remove(ctx->shareGroup());
      renderFailedFlag = true;
      notifyParentSettled();
      QTimer::singleShot(0, this, [this] { hide(); });
      return;
    }
    if (!renderer.hasCustomMultiLayerPipeline()) {
      qWarning("Visual effect custom multi-layer shader pipeline failed to compile/link");
    }
    if (core)
      gl->glGenVertexArrays(1, &vao);
    customPackageDirty = (customPackage != nullptr && !customPackageBlocked);
    lost = connect(
        ctx, &QOpenGLContext::aboutToBeDestroyed, this, [this] { cleanup(); },
        Qt::DirectConnection);
    owner->wake();
    update();
  }
  void paintGL() override {
    if (!ready)
      return;
    QElapsedTimer paintTimer;
    paintTimer.start();
    auto *gl = context()->extraFunctions();
    if (vao)
      gl->glBindVertexArray(vao);

    const ThemePackage *activePkg =
        (customPackage && !customPackageBlocked) ? customPackage.get() : nullptr;
    if (activePkg) {
      const Sha256Digest activeHash = effectivePackageHash(*activePkg);
      auto &guard = guardState();
      if (!containsHash(guard.verifiedHashes, activeHash)) {
        armCustomThemePendingGuard(activeHash);
      }
    }
    if (customPackageDirty || renderer.needsCustomTextureReupload(activePkg)) {
      renderer.setCustomPackage(*gl, activePkg);
      customPackageDirty = false;
    }

    motion.frame.mode = resolvedMode();

    const float reactScale = std::clamp(pointerReactionScale, 0.f, 2.f);
    Frame scaledFrame = motion.frame;
#ifdef COHAVORA_VISUAL_REGRESSION
    const bool visualRegressionFixed =
        qApp && qApp->property("cohavoraVisualTimeMs").isValid();
    if (!visualRegressionFixed) {
      scaledFrame.quality =
          capQualityByMediaLoad(scaledFrame.quality, g_activeMediaStreamLoad);
    }
#else
    scaledFrame.quality =
        capQualityByMediaLoad(scaledFrame.quality, g_activeMediaStreamLoad);
#endif
    scaledFrame.influence *= reactScale;
    std::array<TrailPoint, Motion::kMaxTrailPoints> scaledTrail = motion.trail;
    for (auto &tp : scaledTrail) {
      tp.strength *= reactScale;
    }

    DrawOptions opts;
    opts.dpr = float(devicePixelRatioF());
    opts.corners = corners;
#ifdef COHAVORA_HAS_LINUX_WINDOW_FRAME
    if (motion.frame.scene == Scene::Login && window() &&
        !window()->isMaximized() && !window()->isFullScreen() &&
        opts.corners.topLeft <= 0.f && opts.corners.topRight <= 0.f &&
        parentWidget()) {
      const float topRadius =
          float(std::max(0, kLoginFrameRadius - parentWidget()->y()));
      opts.corners.topLeft = topRadius;
      opts.corners.topRight = topRadius;
    }
#endif
    opts.origin = origin;
    opts.trail = scaledTrail.data();
    opts.trailCount = static_cast<int>(scaledTrail.size());
    opts.trailReachScale = motion.trailReachScale;
    opts.globalIntensity = isSubduedScene(motion.frame.scene) ? 0.65f : 1.0f;

    const auto palette = Palette::resolve(
        colorOf(isWindowBaseScene(motion.frame.scene) ? Role::Window : Role::Surface),
        colorOf(Role::Accent));
    float seconds = float(animationMs % 3600000) / 1000.f;
#ifdef COHAVORA_VISUAL_REGRESSION
    // Only the private desktop fixture sets this property. Freeze both time
    // and pointer inputs so grabbing the widget never advances the scene.
    const auto fixedTime = qApp->property("cohavoraVisualTimeMs");
    if (fixedTime.isValid()) {
      seconds = fixedTime.toInt() / 1000.f;
      scaledFrame.elapsed = seconds;
      scaledFrame.x = scaledFrame.y = .5f;
      scaledFrame.influence = 0.f;
      scaledFrame.recoveryBlend = 1.f;
      scaledTrail.fill({});
      if (property("cohavoraPaintedMs") != fixedTime)
        setProperty("cohavoraPaintedMs", fixedTime);
    }
#endif
    renderer.drawWithOptions(
        *gl, scaledFrame, palette, float(width()), float(height()), seconds, opts);

    if (activePkg) {
      const Sha256Digest activeHash = effectivePackageHash(*activePkg);
      auto &guard = guardState();
      if (!containsHash(guard.verifiedHashes, activeHash) &&
          containsHash(guard.inFlightHashes, activeHash)) {
        pendingVerifyHash = activeHash;
        pendingVerifyActive = true;
        pushBoundedHash(guard.swappedHashes, activeHash);
      }
    }

    if (vao)
      gl->glBindVertexArray(0);
    const bool wasFirstFrame = !firstFrameDrawn;
    firstFrameDrawn = true;
    lastPaintCostMs = float(paintTimer.nsecsElapsed()) / 1000000.f;
    if (wasFirstFrame)
      notifyParentSettled();
  }
  void wake() {
    next = 0;
    owner->wake();
    update();
  }
  bool canWakeFromInput() const noexcept {
    if (isStaticCustomTheme() && firstFrameDrawn &&
        !customPackageDirty && !pendingVerifyActive)
      return false;
    if (motion.frame.quality == Quality::Disabled)
      return false;
    if (motion.frame.quality == Quality::Static) {
      if (g_activeMediaStreamLoad > 0 || motion.isStaticPermanentlyLatched())
        return false;
      const float pendingSec =
          (last > 0)
              ? float(std::max<qint64>(0, owner->clock.elapsed() - last)) / 1000.f
              : 0.f;
      return motion.canRecoverFromStaticAfter(pendingSec);
    }
    return true;
  }
  QPointer<QBoxLayout> titleRow;
  int gapIndex = -1;
  Motion motion;
  CornerRadii corners{};
  SurfaceOrigin origin{};
  float pointerReactionScale = 1.0f;
  std::shared_ptr<const ThemePackage> customPackage;
  Sha256Digest pendingVerifyHash{};
  bool pendingVerifyActive = false;
  bool verifyTimerScheduled = false;
  bool customPackageBlocked = false;
  bool customPackageDirty = false;
  std::shared_ptr<Scheduler> owner = scheduler();
  QPoint lastPointer;
  qint64 movedAt = 0;
  qint64 next = 0, last = 0;
  qint64 animationMs = 0;
  double homeDeadline = 0;
  float lastPaintCostMs = 0.f;
  void notifyParentSettled() {
    if (onFirstFrameSettled)
      onFirstFrameSettled();
  }
  std::function<void()> onFirstFrameSettled;
  bool ready = false, throttled = false, firstFrameDrawn = false,
       renderFailedFlag = false;

private:
  Renderer renderer;
  GLuint vao = 0;
  QMetaObject::Connection lost;
};
#endif

void Scheduler::tick() {
  const auto now = clock.elapsed();
  int delay = 1000;
  bool again = false;
  bool ai = false;
  for (auto *s : clients)
    if (s->isVisible() && s->window() && !s->window()->isMinimized() &&
        s->motion.frame.state == State::Processing)
      ai = true;
  for (auto *s : clients) {
    if (!s->ready || !s->isVisible() || !s->window() || s->window()->isMinimized())
      continue;
    auto &f = s->motion.frame;
    f.mode = s->resolvedMode();
    if (s->throttled != ai) {
      s->throttled = ai;
      s->next = 0;
    }
    if (s->next < 0)
      continue;
    if (now >= s->next) {
      const bool wasStaticBeforeTick = (f.quality == Quality::Static);
      const float wallDeltaSec =
          (s->last > 0 && now > s->last) ? float(now - s->last) / 1000.f : 0.f;
      const float delayMs = (s->next > 0) ? float(now - s->next) : 0.f;
      const float paintMs = std::exchange(s->lastPaintCostMs, 0.f);
      if (s->next > 0 || paintMs > 0.f)
        s->motion.observeDelay(std::max(delayMs, paintMs));
      const QPoint p = s->mapFromGlobal(QCursor::pos());
      const bool interactive =
          s->rect().contains(p) && s->window()->isActiveWindow();
      s->motion.point(float(p.x()) / std::max(1, s->width()),
                      float(p.y()) / std::max(1, s->height()), interactive);
      const bool continuousClock =
          (f.scene == Scene::Home || f.scene == Scene::FullWindow ||
           f.scene == Scene::FullSidebar || f.scene == Scene::RoomPerimeter);
      // Keep pointer easing and shader time together. Don't replay time spent
      // minimized, suspended for AI, or blocked by a long UI operation.
      const auto delta = std::min<qint64>(now - s->last,
          continuousClock && f.quality == Quality::High ? 50 : 100);
      s->animationMs = continuousClock ? s->animationMs + delta : now;
      s->motion.advance(float(delta) / 1000);
      s->last = now;
      const bool activeThrottled =
          (continuousClock || f.scene == Scene::Panel);
      if (wasStaticBeforeTick && f.quality == Quality::Static &&
          !s->isStaticCustomTheme()) {
        const bool canRecover =
            !ai && g_activeMediaStreamLoad == 0 &&
            (s->window()->isActiveWindow() || !activeThrottled);
        s->motion.tryRecoverFromStatic(wallDeltaSec, canRecover);
      }
      int fps = f.fps(ai);
      if (activeThrottled) {
        if (interactive && s->lastPointer != p) {
          s->lastPointer = p;
          s->movedAt = now;
        }
        if (!s->window()->isActiveWindow() && f.state != State::Processing)
          fps = 0;
        else if (now - s->movedAt > 500 && f.state == State::Idle) {
          fps = std::min(fps, continuousClock ? profile(f.scene, false).idleFps : 8);
          if (continuousClock && now - s->movedAt > 4000 && f.influence <= .003f)
            fps = std::min(fps, 15);
        }
      }
      if (f.state != State::Processing) {
        if (g_activeMediaStreamLoad >= 4)
          fps = std::min(fps, 10);
        else if (g_activeMediaStreamLoad >= 2)
          fps = std::min(fps, 12);
        else if (g_activeMediaStreamLoad >= 1)
          fps = std::min(fps, 20);
      }
      if (f.scene == Scene::Login && !interactive &&
          qobject_cast<QLineEdit *>(QApplication::focusWidget()))
        fps = std::min(fps, 8);
      if (s->isStaticCustomTheme() && s->firstFrameDrawn &&
          !s->customPackageDirty && !s->pendingVerifyActive)
        fps = 0;
      s->update();
      if (!fps) {
        s->next = -1;
        continue;
      }
      if (continuousClock) {
        // Preserve fractional 16.67/33.33 ms periods across timer wakes.
        // Rebase late frames instead of scheduling a burst of catch-up draws.
        const double period = 1000.0 / fps;
        if (!s->next || now - s->homeDeadline > period * .5)
          s->homeDeadline = now;
        s->homeDeadline += period;
        s->next = qRound64(s->homeDeadline);
      } else {
        s->next = now + 1000 / fps;
      }
    }
    delay = std::min(delay, int(s->next - now));
    again = true;
  }
  if (again)
    timer.start(std::max(1, delay));
}

class Background final : public QWidget {
public:
  Background(QWidget *host, Scene scene, EffectCoverage coverage,
             QWidget *boundary, bool legacyGeometry)
      : QWidget(host),
        scene_(scene),
        coverage_(coverage),
        boundary_(boundary),
        legacyGeometry_(legacyGeometry) {
    setObjectName("cohavoraEffectBackground");
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    lower();
    host->installEventFilter(this);
    if (boundary && boundary != host)
      boundary->installEventFilter(this);
    syncTopWindowFilter();
    AppTheme::observeChanges(*this, [this] {
      if (isVisible()) {
        refresh();
        update();
      }
    });
    fit();
  }
  ~Background() override {
    firstFrameListeners_.clear();
    retire();
  }

  bool isFirstFrameSettled() const {
    if (AppTheme::visualMode() == Mode::Simple ||
        !AppTheme::animationsEnabled() || mediaFrozen_ ||
        window()->testAttribute(Qt::WA_DontShowOnScreen)) {
      return true;
    }
    return surface_ && (surface_->firstFrameDrawn || surface_->renderFailedFlag);
  }

  void observeFirstFrame(QObject *context, std::function<void()> callback) {
    if (!callback)
      return;
    if (isFirstFrameSettled()) {
      callback();
      return;
    }
    std::erase_if(firstFrameListeners_, [](const auto &listener) {
      return listener.context.isNull();
    });
    firstFrameListeners_.push_back(
        FirstFrameListener{QPointer<QObject>(context), std::move(callback)});
  }

  void scheduleNotifyFirstFrameSettled() {
    if (firstFrameListeners_.empty() || notifyScheduled_)
      return;
    notifyScheduled_ = true;
    QPointer<Background> self(this);
    QTimer::singleShot(0, this, [self] {
      if (!self)
        return;
      self->notifyScheduled_ = false;
      // A queued notification may outlive the surface that posted it.
      if (self->isFirstFrameSettled())
        self->flushFirstFrameListeners();
    });
  }

  void flushFirstFrameListeners() {
    if (firstFrameListeners_.empty())
      return;
    auto listeners = std::move(firstFrameListeners_);
    firstFrameListeners_.clear();
    for (auto &listener : listeners) {
      if (listener.context && listener.callback)
        listener.callback();
    }
  }

  QPointer<QBoxLayout> titleRow;
  int gapIndex = -1;

  void change(State state) {
    if (state_ == state)
      return;
    state_ = state;
    if (surface_) {
      surface_->motion.change(state);
      surface_->wake();
    }
  }

  void setScene(Scene scene) {
    if (scene_ == scene)
      return;
    scene_ = scene;
    if (surface_) {
      surface_->motion.frame.scene = scene_;
      surface_->wake();
    }
    fit();
    update();
  }

  void setCoverage(EffectCoverage coverage) {
    legacyGeometry_ = false;
    if (coverage_ == coverage)
      return;
    coverage_ = coverage;
    fit();
    update();
  }

  void setBoundary(QWidget *boundary) {
    if (boundary_ == boundary)
      return;
    if (boundary_ && boundary_ != parentWidget() && boundary_ != topWindow_)
      boundary_->removeEventFilter(this);
    boundary_ = boundary;
    if (boundary_ && boundary_ != parentWidget() && boundary_ != topWindow_)
      boundary_->installEventFilter(this);
    fit();
  }

  void setCorners(const CornerRadii &radii) {
    if (cornersEqual(corners_, radii))
      return;
    corners_ = radii;
    if (surface_) {
      surface_->corners = corners_;
      surface_->update();
    }
    update();
  }

  const CornerRadii &corners() const { return corners_; }

  void setOrigin(const SurfaceOrigin &origin) {
    if (originsEqual(origin_, origin))
      return;
    origin_ = origin;
    if (surface_) {
      surface_->origin = origin_;
      surface_->update();
    }
    if (customPackage_ && (!surface_ || !surface_->ready || mediaFrozen_))
      update();
  }

  void setInset(int inset) {
    inset = std::max(0, inset);
    legacyGeometry_ = false;
    if (inset_ == inset)
      return;
    inset_ = inset;
    fit();
  }

  void setPointerReactionScale(float scale) {
    scale = std::clamp(scale, 0.f, 2.f);
    if (pointerReactionScale_ == scale)
      return;
    pointerReactionScale_ = scale;
    if (surface_) {
      surface_->pointerReactionScale = pointerReactionScale_;
      surface_->update();
    }
    update();
  }

  float pointerReactionScale() const { return pointerReactionScale_; }

  void setManualGeometry(const QRect &rect) {
    legacyGeometry_ = false;
    if (rect.isValid() && !rect.isEmpty()) {
      hasManualGeometry_ = true;
      manualRect_ = rect;
    } else {
      hasManualGeometry_ = false;
      manualRect_ = QRect{};
    }
    fit();
  }

  void setPackage(std::shared_ptr<const ThemePackage> pkg) {
    if (customPackage_ == pkg)
      return;
    customPackage_ = std::move(pkg);
    releasePosterImage();
    customPackageBlocked_ = false;
    if (customPackage_) {
      const auto hash = effectivePackageHash(*customPackage_);
      customPackageBlocked_ = checkAndHandleLeftoverPending(hash);
    }
    if (surface_)
      surface_->setCustomPackage(customPackageBlocked_ ? nullptr : customPackage_,
                                 customPackageBlocked_);
    update();
  }

  void setMediaFrozen(bool frozen) {
    if (mediaFrozen_ == frozen)
      return;
    mediaFrozen_ = frozen;
    if (mediaFrozen_) {
      retireSurfaceOnly();
      scheduleNotifyFirstFrameSettled();
    } else if (isVisible()) {
      refresh();
    }
    update();
  }

protected:
  void syncTopWindowFilter() {
    QWidget *win = window();
    if (win == topWindow_)
      return;
    if (topWindow_ && topWindow_ != parentWidget() && topWindow_ != boundary_)
      topWindow_->removeEventFilter(this);
    topWindow_ = win;
    if (topWindow_ && topWindow_ != parentWidget() && topWindow_ != boundary_)
      topWindow_->installEventFilter(this);
  }

  bool isWindowBackdrop() const {
    return isWindowBaseScene(scene_) ||
           (!legacyGeometry_ && coverage_ == EffectCoverage::FullWindow);
  }

  void releasePosterImage() {
    posterImage_ = QImage{};
    posterDecodedAttempted_ = false;
  }

  void ensurePosterImage() {
    if (posterDecodedAttempted_ || !customPackage_ || customPackageBlocked_ ||
        customPackage_->posterWebp.empty())
      return;
    posterDecodedAttempted_ = true;
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    if (decodeWebpToRgbaBounded(customPackage_->posterWebp.data(),
                                customPackage_->posterWebp.size(),
                                kMaxPosterWidth, kMaxPosterHeight, rgba, w, h) &&
        w > 0 && h > 0 &&
        rgba.size() >= static_cast<size_t>(w) * static_cast<size_t>(h) * 4u) {
      QImage img(w, h, QImage::Format_RGBA8888);
      if (!img.isNull()) {
        const size_t rowBytes = static_cast<size_t>(w) * 4u;
        for (int y = 0; y < h; ++y) {
          std::memcpy(img.scanLine(y),
                      rgba.data() + static_cast<size_t>(y) * rowBytes, rowBytes);
        }
        posterImage_ = std::move(img);
      }
    }
    decltype(rgba){}.swap(rgba);
  }

  void fit() {
    if (!parentWidget())
      return;
    if (legacyGeometry_) {
      if (scene_ == Scene::Home) // Workspace layout owns the area below banners.
        return;
      const int available = boundary_ ? boundary_->y() : parentWidget()->height();
      if (scene_ == Scene::Hero) {
        setGeometry(0, 0, parentWidget()->width(),
                    titleRow ? available : std::min(available, 148));
        return;
      }
      const int bottom = scene_ == Scene::Panel ? std::min(available, 128) : available;
      const int inset = scene_ == Scene::Panel ? 8 : 1;
      setGeometry(inset, inset, std::max(0, parentWidget()->width() - 2 * inset),
                  std::max(0, bottom - inset - 1));
      return;
    }
    if (hasManualGeometry_) {
      setGeometry(manualRect_);
      return;
    }
    const int available = boundary_ ? boundary_->y() : parentWidget()->height();
    const int pad = std::max(0, inset_);
    if (coverage_ == EffectCoverage::Header) {
      const int h = titleRow ? available
                             : (boundary_ ? available
                                          : (scene_ == Scene::Hero ? std::min(available, 148)
                                                                   : available));
      setGeometry(pad, pad, std::max(0, parentWidget()->width() - 2 * pad),
                  std::max(0, h - pad));
      return;
    }
    setGeometry(pad, pad, std::max(0, parentWidget()->width() - 2 * pad),
                std::max(0, available - 2 * pad));
  }

  bool eventFilter(QObject *watched, QEvent *e) override {
    if (watched == parentWidget()) {
      switch (e->type()) {
      case QEvent::ParentChange:
      case QEvent::WinIdChange:
        syncTopWindowFilter();
        break;
      case QEvent::ChildAdded: {
        auto *ce = static_cast<QChildEvent *>(e);
        if (ce->child() && ce->child() != this && ce->child()->isWidgetType())
          lower();
        break;
      }
      case QEvent::Resize:
      case QEvent::Move:
      case QEvent::LayoutRequest:
        fit();
        break;
      case QEvent::Enter:
      case QEvent::Leave:
        if (surface_ && surface_->canWakeFromInput())
          surface_->wake();
        break;
      case QEvent::HoverMove:
      case QEvent::MouseMove:
        if (surface_ && surface_->canWakeFromInput() &&
            (surface_->next < 0 ||
             surface_->owner->clock.elapsed() - surface_->movedAt > 500))
          surface_->wake();
        break;
      case QEvent::WindowActivate:
      case QEvent::WindowDeactivate:
        if (surface_)
          surface_->wake();
        break;
      case QEvent::WindowStateChange:
        refresh();
        if (surface_)
          surface_->wake();
        break;
      default:
        break;
      }
      return false;
    }
    if (watched == boundary_) {
      if (e->type() == QEvent::Resize || e->type() == QEvent::Move ||
          e->type() == QEvent::LayoutRequest)
        fit();
      return false;
    }
    if (watched == topWindow_) {
      if (e->type() == QEvent::WindowStateChange) {
        refresh();
        if (surface_)
          surface_->wake();
      } else if (surface_ && (e->type() == QEvent::WindowActivate ||
                              e->type() == QEvent::WindowDeactivate)) {
        surface_->wake();
      }
    }
    return false;
  }

  void showEvent(QShowEvent *) override {
    syncTopWindowFilter();
    lower();
    fit();
    refresh();
  }

  void refresh() {
    const QWidget *topWin = window();
    const bool minimized = topWin && topWin->isMinimized();
    const bool offscreenHidden = topWin && topWin->testAttribute(Qt::WA_DontShowOnScreen);
    if (!isVisible() || minimized || offscreenHidden ||
        AppTheme::visualMode() == Mode::Simple ||
        !AppTheme::animationsEnabled()) {
      retire();
      if (isFirstFrameSettled()) {
        scheduleNotifyFirstFrameSettled();
      }
      return;
    }
    if (mediaFrozen_) {
      retireSurfaceOnly();
      scheduleNotifyFirstFrameSettled();
      return;
    }
    if (!surface_ && !creatingSurface_) {
      creatingSurface_ = true;
      auto *created = new Surface(this, scene_);
      creatingSurface_ = false;
      const QWidget *postWin = window();
      if (!isVisible() || (postWin && postWin->isMinimized()) ||
          (postWin && postWin->testAttribute(Qt::WA_DontShowOnScreen)) ||
          AppTheme::visualMode() == Mode::Simple ||
          !AppTheme::animationsEnabled() || mediaFrozen_) {
        created->cleanup();
        created->hide();
        created->deleteLater();
        if (isFirstFrameSettled()) {
          scheduleNotifyFirstFrameSettled();
        }
        return;
      }
      surface_ = created;
      QPointer<Background> self(this);
      surface_->onFirstFrameSettled = [self] {
        if (self)
          self->scheduleNotifyFirstFrameSettled();
      };
      surface_->titleRow = titleRow;
      surface_->gapIndex = gapIndex;
      surface_->corners = corners_;
      surface_->origin = origin_;
      surface_->pointerReactionScale = pointerReactionScale_;
      surface_->setGeometry(rect());
      surface_->motion.change(state_);
      // Opening an existing document is not a new generation result.
      if (state_ == State::Completed)
        surface_->motion.frame.elapsed = 1.f;
      if (customPackage_ && !customPackageBlocked_) {
        const auto hash = effectivePackageHash(*customPackage_);
        customPackageBlocked_ = checkAndHandleLeftoverPending(hash);
      }
      surface_->setCustomPackage(customPackageBlocked_ ? nullptr : customPackage_,
                                 customPackageBlocked_);
      surface_->show();
    }
    if (surface_)
      surface_->wake();
  }

  void hideEvent(QHideEvent *) override { retire(); }

  void retireSurfaceOnly() {
    if (surface_) {
      auto *retired = surface_;
      surface_ = nullptr;
      retired->onFirstFrameSettled = {};
      retired->cleanup();
      retired->hide();
      retired->deleteLater();
    }
  }

  void retire() {
    retireSurfaceOnly();
    releasePosterImage();
  }

  void resizeEvent(QResizeEvent *) override {
    if (surface_)
      surface_->setGeometry(rect());
  }

  void paintEvent(QPaintEvent *) override {
    if (AppTheme::visualMode() == Mode::Simple)
      return;
    QPainter p(this);
    if (hasAnyCornerRadius(corners_)) {
      p.setRenderHint(QPainter::Antialiasing, true);
      p.setClipPath(roundedCornersPath(QRectF(rect()), corners_));
    }
    const bool glReady = surface_ && surface_->ready &&
                         surface_->firstFrameDrawn && surface_->isVisible();
    if (customPackage_ && !customPackageBlocked_ && (!glReady || mediaFrozen_)) {
      ensurePosterImage();
      if (!posterImage_.isNull()) {
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QSizeF targetSize =
            (origin_.totalW > 0.f && origin_.totalH > 0.f)
                ? QSizeF(origin_.totalW, origin_.totalH)
                : QSizeF(rect().size());
        const QPointF offset =
            (origin_.totalW > 0.f && origin_.totalH > 0.f)
                ? QPointF(-origin_.offsetX, -origin_.offsetY)
                : QPointF(0.0, 0.0);
        const QSizeF scaled = QSizeF(posterImage_.size())
                                  .scaled(targetSize, Qt::KeepAspectRatioByExpanding);
        const QRectF destRect(
            offset.x() + (targetSize.width() - scaled.width()) * 0.5,
            offset.y() + (targetSize.height() - scaled.height()) * 0.5,
            scaled.width(), scaled.height());
        p.drawImage(destRect, posterImage_);
        return;
      }
      const QColor fallbackColor = QColor::fromRgba(customPackage_->backgroundRgb);
      if (fallbackColor.isValid() && fallbackColor.alpha() > 0) {
        p.fillRect(rect(), fallbackColor);
        return;
      }
    }
    const QColor baseBg = AppTheme::color(
        isWindowBaseScene(scene_) ? Role::Window : Role::Surface);
    p.fillRect(rect(), baseBg);
    const qreal w = std::max<qreal>(1.0, width());
    const qreal h = std::max<qreal>(1.0, height());
    const QColor accent = AppTheme::color(Role::Accent);
    const bool isDark = AppTheme::effectiveTheme() == AppTheme::Theme::Dark;
    const QColor partner(
        std::clamp(static_cast<int>(accent.red() * 0.58 + 41), 0, 255),
        std::clamp(static_cast<int>(accent.green() * 1.12 + 66), 0, 255),
        std::clamp(static_cast<int>(accent.blue() * 0.86 + 66), 0, 255));
    QRadialGradient g0(QPointF(w * 0.08, h * 0.24), std::max(w, h) * 0.55);
    QColor c0 = accent;
    c0.setAlpha(isDark ? 46 : 36);
    g0.setColorAt(0.0, c0);
    c0.setAlpha(0);
    g0.setColorAt(1.0, c0);
    p.fillRect(rect(), g0);
    QRadialGradient g1(QPointF(w * 0.92, h * 0.48), std::max(w, h) * 0.50);
    QColor c1 = partner;
    c1.setAlpha(isDark ? 40 : 32);
    g1.setColorAt(0.0, c1);
    c1.setAlpha(0);
    g1.setColorAt(1.0, c1);
    p.fillRect(rect(), g1);
  }

private:
  Scene scene_;
  EffectCoverage coverage_;
  State state_ = State::Idle;
  QPointer<QWidget> boundary_;
  QPointer<QWidget> topWindow_;
  Surface *surface_ = nullptr;
  CornerRadii corners_{};
  SurfaceOrigin origin_{};
  QRect manualRect_;
  int inset_ = 0;
  float pointerReactionScale_ = 1.0f;
  bool legacyGeometry_ = true;
  bool hasManualGeometry_ = false;
  bool mediaFrozen_ = false;
  bool creatingSurface_ = false;
  bool customPackageBlocked_ = false;
  bool posterDecodedAttempted_ = false;
  struct FirstFrameListener {
    QPointer<QObject> context;
    std::function<void()> callback;
  };
  bool notifyScheduled_ = false;
  std::vector<FirstFrameListener> firstFrameListeners_;
  std::shared_ptr<const ThemePackage> customPackage_;
  QImage posterImage_;
};

// A decorative subtree has no controls. Keep it out of screen reader navigation
// even when Qt creates a new GL child after the window is restored.
class AccessibleDecoration final : public QAccessibleWidget {
public:
  explicit AccessibleDecoration(QWidget *widget)
      : QAccessibleWidget(widget, QAccessible::NoRole) {}
  int childCount() const override { return 0; }
  QAccessibleInterface *child(int) const override { return nullptr; }
  int indexOfChild(const QAccessibleInterface *) const override { return -1; }
  QAccessibleInterface *childAt(int, int) const override { return nullptr; }
  QRect rect() const override { return {}; }
  QAccessible::State state() const override {
    QAccessible::State state;
    state.invisible = true;
    return state;
  }
};

QAccessibleInterface *decorationFactory(const QString &, QObject *object) {
  if (auto *layer = dynamic_cast<Background *>(object))
    return new AccessibleDecoration(layer);
  if (auto *surface = dynamic_cast<Surface *>(object))
    return new AccessibleDecoration(surface);
  return nullptr;
}

void ensureAccessibleFactory() {
  static const bool installed = [] {
    QAccessible::installFactory(decorationFactory);
    return true;
  }();
  Q_UNUSED(installed);
}

EffectCoverage defaultCoverageForScene(EffectScene scene) {
  switch (scene) {
  case Scene::Hero:
    return EffectCoverage::Header;
  case Scene::Panel:
    return EffectCoverage::Panel;
  case Scene::FullWindow:
    return EffectCoverage::FullWindow;
  case Scene::FullSidebar:
    return EffectCoverage::FullSidebar;
  case Scene::RoomPerimeter:
    return EffectCoverage::RoomPerimeter;
  default:
    return EffectCoverage::Header;
  }
}

Background *findBackground(QWidget *hostOrLayer) {
  if (!hostOrLayer)
    return nullptr;
  if (auto *direct = dynamic_cast<Background *>(hostOrLayer))
    return direct;
  return dynamic_cast<Background *>(
      hostOrLayer->findChild<QWidget *>("cohavoraEffectBackground",
                                        Qt::FindDirectChildrenOnly));
}

const Background *findBackground(const QWidget *hostOrLayer) {
  if (!hostOrLayer)
    return nullptr;
  if (const auto *direct = dynamic_cast<const Background *>(hostOrLayer))
    return direct;
  return dynamic_cast<const Background *>(
      hostOrLayer->findChild<QWidget *>("cohavoraEffectBackground",
                                        Qt::FindDirectChildrenOnly));
}
} // namespace

QWidget *installEffect(QWidget *host, EffectScene scene, QWidget *boundary) {
  if (!host)
    return nullptr;
  ensureAccessibleFactory();
  return new Background(host, scene, defaultCoverageForScene(scene), boundary,
                        true);
}

QWidget *installHeaderEffect(QWidget *host, QBoxLayout *row) {
  if (!host || !row)
    return nullptr;
  const int gap = row->count();
  row->addStretch(1);
  auto *layer = static_cast<Background *>(installEffect(host, Scene::Hero));
  layer->titleRow = row;
  layer->gapIndex = gap;
  return layer;
}

void setEffectState(QWidget *host, EffectState state) {
  if (auto *bg = findBackground(host))
    bg->change(state);
}

QWidget *installSurfaceEffect(QWidget *host, EffectScene scene,
                              EffectCoverage coverage, QWidget *boundary) {
  if (!host)
    return nullptr;
  ensureAccessibleFactory();
  return new Background(host, scene, coverage, boundary, false);
}

void setEffectScene(QWidget *host, EffectScene scene) {
  if (auto *bg = findBackground(host))
    bg->setScene(scene);
}

void setEffectCoverage(QWidget *host, EffectCoverage coverage) {
  if (auto *bg = findBackground(host))
    bg->setCoverage(coverage);
}

void setEffectBoundary(QWidget *host, QWidget *boundary) {
  if (auto *bg = findBackground(host))
    bg->setBoundary(boundary);
}

void setEffectCorners(QWidget *host,
                      const Cohavora::Effects::CornerRadii &radii) {
  if (auto *bg = findBackground(host))
    bg->setCorners(radii);
}

Cohavora::Effects::CornerRadii effectCorners(const QWidget *host) {
  if (const auto *bg = findBackground(host))
    return bg->corners();
  return {};
}

void setEffectOrigin(QWidget *host,
                     const Cohavora::Effects::SurfaceOrigin &origin) {
  if (auto *bg = findBackground(host))
    bg->setOrigin(origin);
}

void setEffectPackage(QWidget *host,
                      std::shared_ptr<const Cohavora::Effects::ThemePackage> pkg) {
  if (auto *bg = findBackground(host))
    bg->setPackage(std::move(pkg));
}

void setEffectMediaFrozen(QWidget *host, bool frozen) {
  if (auto *bg = findBackground(host))
    bg->setMediaFrozen(frozen);
}

void setEffectManualGeometry(QWidget *host, const QRect &rect) {
  if (auto *bg = findBackground(host))
    bg->setManualGeometry(rect);
}

void setEffectInset(QWidget *host, int inset) {
  if (auto *bg = findBackground(host))
    bg->setInset(inset);
}

void setEffectPointerReactionScale(QWidget *host, float scale) {
  if (auto *bg = findBackground(host))
    bg->setPointerReactionScale(scale);
}

float effectPointerReactionScale(const QWidget *host) {
  if (const auto *bg = findBackground(host))
    return bg->pointerReactionScale();
  return 1.0f;
}

void adjustEffectGlobalMediaStreamLoad(int deltaActiveStreams) {
  const int prev = g_activeMediaStreamLoad;
  const int next = std::max(0, prev + deltaActiveStreams);
  if (next == prev)
    return;
  g_activeMediaStreamLoad = next;
  if (auto s = g_currentScheduler.lock()) {
    if (prev > 0 && next == 0) {
      const qint64 now = s->clock.elapsed();
      for (auto *client : s->clients) {
        if (!client || client->motion.frame.quality != Quality::Static)
          continue;
        const float pendingSec =
            (client->last > 0 && now > client->last)
                ? float(now - client->last) / 1000.f
                : 0.f;
        if (client->motion.canRecoverFromStaticAfter(pendingSec))
          client->next = 0;
      }
    }
    s->wake();
  }
}

int effectGlobalMediaStreamLoad() { return g_activeMediaStreamLoad; }

bool isEffectFirstFrameSettled(const QWidget *host) {
  if (const auto *bg = findBackground(host))
    return bg->isFirstFrameSettled();
  return true;
}

void observeEffectFirstFrame(QWidget *host, QObject *context,
                             std::function<void()> callback) {
  if (!callback)
    return;
  if (auto *bg = findBackground(host)) {
    bg->observeFirstFrame(context, std::move(callback));
    return;
  }
  callback();
}
} // namespace MeetingUI
