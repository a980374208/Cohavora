// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/visual_mode.h"
#include "effect_background.h"
#include "src/ui/app_theme.h"
#include <QtCore/QElapsedTimer>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QOpenGLExtraFunctions>
#include <QtGui/QPainter>
#include <QtWidgets/QAccessibleWidget>
#include <QtWidgets/QApplication>
#include <QtWidgets/QBoxLayout>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QOpenGLWidget>

#include "src/visual_effects/renderer.h"

namespace MeetingUI {
namespace {
using namespace Cohavora::Effects;
using Role = AppTheme::ColorRole;
Color colorOf(Role role) { return Color::rgb(AppTheme::color(role).rgb()); }

class Surface;
class Scheduler final : public QObject {
public:
  QTimer timer;
  QElapsedTimer clock;
  QList<Surface *> clients;
  QHash<QOpenGLContextGroup *, Renderer::Cache> caches;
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
std::shared_ptr<Scheduler> scheduler() {
  // GUI-thread only. No GL resource or timer outlives the last surface.
  static std::weak_ptr<Scheduler> current;
  auto s = current.lock();
  if (!s) {
    s = std::make_shared<Scheduler>();
    current = s;
  }
  return s;
}

class Surface final : public QOpenGLWidget {
public:
  explicit Surface(QWidget *parent, Scene scene) : QOpenGLWidget(parent) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    setObjectName("cohavoraEffectSurface");
    motion.frame.scene = scene;
#ifdef COHAVORA_HAS_LINUX_WINDOW_FRAME
    if (scene == Scene::Login) {
      auto fmt = format();
      fmt.setAlphaBufferSize(8);
      setFormat(fmt);
    }
#endif
    owner->clients.append(this);
  }
  ~Surface() override {
    owner->clients.removeOne(this);
    owner->wake();
    cleanup();
  }
  void showEvent(QShowEvent *e) override {
    QOpenGLWidget::showEvent(e);
    QTimer::singleShot(0, this, [this] {
      if (isVisible() && !size().isEmpty() && !isValid())
        hide();
    });
  }
  void cleanup() {
    disconnect(lost);
    if (!ready)
      return;
    ready = false;
    makeCurrent();
    if (QOpenGLContext::currentContext() == context()) {
      auto *gl = context()->extraFunctions();
      if (vao)
        gl->glDeleteVertexArrays(1, &vao);
      renderer.release(*gl);
      doneCurrent();
    } else
      renderer = Renderer{};
    vao = 0;
    auto group = context()->shareGroup();
    if (owner->caches.value(group).expired())
      owner->caches.remove(group);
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
      QTimer::singleShot(0, this, [this] { hide(); });
      return;
    }
    if (core)
      gl->glGenVertexArrays(1, &vao);
    lost = connect(
        ctx, &QOpenGLContext::aboutToBeDestroyed, this, [this] { cleanup(); },
        Qt::DirectConnection);
    owner->wake();
  }
  void paintGL() override {
    if (!ready)
      return;
    auto *gl = context()->extraFunctions();
    if (vao)
      gl->glBindVertexArray(vao);
    motion.frame.mode = AppTheme::visualMode();
    float moonX = -1.f, moonY = 0.f, moonRadius = 0.f;
    if (titleRow && titleRow->parentWidget()) {
      // Map from the title row to the shared header, not to a sibling.
      auto *item = titleRow->itemAt(gapIndex);
      if (item && item->spacerItem()) {
        const auto rect = item->geometry();
        const auto *bar = titleRow->parentWidget();
        const auto pos = bar->mapTo(parentWidget()->parentWidget(),
            QPoint(rect.center().x(), bar->height() / 2));
        moonX = pos.x();
        moonY = pos.y();
        moonRadius = std::min(16.f, rect.width() / 4.6f);
      }
    }
    // Qt composites the GL texture separately from the Linux raster frame.
    float topRadius = 0.f;
#ifdef COHAVORA_HAS_LINUX_WINDOW_FRAME
    if (motion.frame.scene == Scene::Login && !window()->isMaximized() &&
        !window()->isFullScreen())
      topRadius = std::max(0, kLoginFrameRadius - parentWidget()->y());
#endif
    renderer.draw(
        *gl, motion.frame,
        Palette::resolve(colorOf(motion.frame.scene == Scene::Home ? Role::Window : Role::Surface),
                         colorOf(Role::Accent)),
        width(), height(), float(animationMs % 3600000) / 1000, moonX, moonY,
        moonRadius, topRadius, float(devicePixelRatioF()));
    if (vao)
      gl->glBindVertexArray(0);
  }
  void wake() {
    next = 0;
    owner->wake();
    update();
  }
  QPointer<QBoxLayout> titleRow;
  int gapIndex = -1;
  Motion motion;
  std::shared_ptr<Scheduler> owner = scheduler();
  QPoint lastPointer;
  qint64 movedAt = 0;
  qint64 next = 0, last = 0;
  qint64 animationMs = 0;
  double homeDeadline = 0;
  bool ready = false, throttled = false;

private:
  Renderer renderer;
  GLuint vao = 0;
  QMetaObject::Connection lost;
};
void Scheduler::tick() {
  const auto now = clock.elapsed();
  int delay = 1000;
  bool again = false;
  bool ai = false;
  for (auto *s : clients)
    if (s->isVisible() && !s->window()->isMinimized() &&
        s->motion.frame.state == State::Processing)
      ai = true;
  for (auto *s : clients) {
    if (!s->ready || !s->isVisible() || s->window()->isMinimized())
      continue;
    auto &f = s->motion.frame;
    if (s->throttled != ai) {
      s->throttled = ai;
      s->next = 0;
    }
    if (s->next < 0)
      continue;
    if (now >= s->next) {
      if (s->next > 0)
        s->motion.observeDelay(float(now - s->next));
      const QPoint p = s->mapFromGlobal(QCursor::pos());
      const bool interactive =
          s->rect().contains(p) && s->window()->isActiveWindow();
      s->motion.point(float(p.x()) / std::max(1, s->width()),
                      float(p.y()) / std::max(1, s->height()), interactive);
      const bool home = f.scene == Scene::Home;
      // Keep pointer easing and shader time together. Don't replay time spent
      // minimized, suspended for AI, or blocked by a long UI operation.
      const auto delta = std::min<qint64>(now - s->last,
          home && f.quality == Quality::High ? 50 : 100);
      s->animationMs = home ? s->animationMs + delta : now;
      s->motion.advance(float(delta) / 1000);
      s->last = now;
      int fps = f.fps(ai);
      if (f.scene == Scene::Home || f.scene == Scene::Panel) {
        if (interactive && s->lastPointer != p) {
          s->lastPointer = p;
          s->movedAt = now;
        }
        if (!s->window()->isActiveWindow())
          fps = 0;
        else if (now - s->movedAt > 500)
          fps = std::min(fps, home ? profile(f.scene, false).idleFps : 8);
      }
      if (f.scene == Scene::Login && !interactive &&
          qobject_cast<QLineEdit *>(QApplication::focusWidget()))
        fps = std::min(fps, 8);
      s->update();
      if (!fps) {
        s->next = -1;
        continue;
      }
      if (home) {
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
  Background(QWidget *host, Scene scene, QWidget *boundary)
      : QWidget(host), scene_(scene), boundary_(boundary) {
    setObjectName("cohavoraEffectBackground");
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    lower();
    host->installEventFilter(this);
    if (boundary)
      boundary->installEventFilter(this);
    AppTheme::observeChanges(*this, [this] {
      if (isVisible()) {
        refresh();
        update();
      }
    });
    fit();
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

protected:
  void fit() {
    if (scene_ == Scene::Home) // Workspace layout owns the area below banners.
      return;
    const int available = boundary_ ? boundary_->y() : parentWidget()->height();
    if (scene_ == Scene::Hero) {
      setGeometry(0, 0, parentWidget()->width(), titleRow ? available : std::min(available, 148));
      return;
    }
    const int bottom = scene_ == Scene::Panel ? std::min(available, 128) : available;
    const int inset = scene_ == Scene::Panel ? 8 : 1;
    setGeometry(inset, inset, std::max(0, parentWidget()->width() - 2 * inset),
                std::max(0, bottom - inset - 1));
  }
  bool eventFilter(QObject *, QEvent *e) override {
    if (e->type() == QEvent::Resize || e->type() == QEvent::Move ||
        e->type() == QEvent::LayoutRequest)
      fit();
    if (surface_ && (e->type() == QEvent::Enter || e->type() == QEvent::Leave ||
                     e->type() == QEvent::WindowActivate ||
                     e->type() == QEvent::WindowDeactivate ||
                     e->type() == QEvent::WindowStateChange))
      surface_->wake();
    return false;
  }
  void showEvent(QShowEvent *) override {
    fit();
    refresh();
  }
  void refresh() {
    if (AppTheme::visualMode() == Mode::Simple || !AppTheme::animationsEnabled()) {
      retire();
      return;
    }
    if (!surface_) {
      surface_ = new Surface(this, scene_);
      surface_->titleRow = titleRow;
      surface_->gapIndex = gapIndex;
      surface_->setGeometry(rect());
      surface_->motion.change(state_);
      // Opening an existing document is not a new generation result.
      if (state_ == State::Completed)
        surface_->motion.frame.elapsed = 1.f;
      surface_->show();
    }
    if (surface_)
      surface_->wake();
  }
  void hideEvent(QHideEvent *) override { retire(); }
  void retire() {
    if (surface_) {
      auto *retired = surface_;
      surface_ = nullptr;
      retired->hide();
      retired->deleteLater();
    }
  }
  void resizeEvent(QResizeEvent *) override {
    if (surface_)
      surface_->setGeometry(rect());
  }
  void paintEvent(QPaintEvent *) override {
    if (AppTheme::visualMode() == Mode::Simple) return;
    QPainter p(this);
    QLinearGradient g(0, 0, 0, height());
    auto a = AppTheme::color(Role::Accent);
    a.setAlpha(32);
    g.setColorAt(0, a);
    a.setAlpha(0);
    g.setColorAt(1, a);
    p.fillRect(rect(), g);
  }

private:
  Scene scene_;
  State state_ = State::Idle;
  QPointer<QWidget> boundary_;
  Surface *surface_ = nullptr;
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
  return nullptr;
}
} // namespace
QWidget *installEffect(QWidget *host, EffectScene scene, QWidget *boundary) {
  static const bool installed = [] {
    QAccessible::installFactory(decorationFactory);
    return true;
  }();
  Q_UNUSED(installed);
  return new Background(host, scene, boundary);
}
QWidget *installHeaderEffect(QWidget *host, QBoxLayout *row) {
  const int gap = row->count();
  row->addStretch(1);
  auto *layer = static_cast<Background *>(installEffect(host, Scene::Hero));
  layer->titleRow = row;
  layer->gapIndex = gap;
  return layer;
}
void setEffectState(QWidget *host, EffectState state) {
  if (!host)
    return;
  auto *layer = host->findChild<QWidget *>("cohavoraEffectBackground",
                                           Qt::FindDirectChildrenOnly);
  if (layer)
    static_cast<Background *>(layer)->change(state);
}
} // namespace MeetingUI
