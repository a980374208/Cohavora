// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "gl_video_canvas.h"
#include "video_surface_input.h"
#include "render/canvas_render_timing.h"
#include "render/api/render_backend_gpu_timing.h"
#include "render/api/render_backend_module_info.h"
#include "telemetry/perf_probe_control.h"
#include "telemetry/thread_role_metrics.h"
#if defined(Q_OS_WIN)
#include "render/native_screen_preview_win.h"
#endif
#include <QtGui/QWindow>
#include <QtGui/QGuiApplication>
#include <QtGui/QOpenGLContext>
#include <QtGui/QOpenGLExtraFunctions>
#include <QtGui/QMouseEvent>
#include <QtCore/QCoreApplication>
#include <QtCore/QPointer>
#include <QtCore/QThread>
#include <QtCore/QDebug>
#include <QtWidgets/QApplication>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <utility>

#if defined(__linux__) && defined(__GLIBC__)
#include <malloc.h>
#endif

namespace livekit::render {
namespace {
using Clock = std::chrono::steady_clock;
int64_t Now() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }
RenderGpuFailure FailureFromCode(const QString& value, lk_render_result result) {
    if (result == LK_RENDER_DEVICE_LOST) return RenderGpuFailure::DeviceLost;
    if (result == LK_RENDER_SURFACE_LOST) return RenderGpuFailure::SurfaceLost;
    if (result == LK_RENDER_OUT_OF_MEMORY) return RenderGpuFailure::OutOfMemory;
    if (value == QStringLiteral("context-create-failed")) return RenderGpuFailure::ContextCreateFailed;
    if (value == QStringLiteral("graphics-reset")) return RenderGpuFailure::GraphicsReset;
    if (value == QStringLiteral("make-current-failed")) return RenderGpuFailure::MakeCurrentFailed;
    if (value == QStringLiteral("device-create-failed")) return RenderGpuFailure::DeviceCreateFailed;
    if (value == QStringLiteral("resize-failed")) return RenderGpuFailure::SurfaceLost;
    if (value == QStringLiteral("render-owner-exception")) return RenderGpuFailure::RenderOwnerException;
    return value.isEmpty() ? RenderGpuFailure::None : RenderGpuFailure::ModuleDeviceFailed;
}
std::atomic<unsigned> activeWorkers{0};
std::atomic<bool> presentationQuarantined{false};
struct OwnerActivity {
    std::atomic<int64_t> busySince{0};
    std::atomic<bool> retired{false};
};
std::mutex workerActivityMutex;
std::vector<std::weak_ptr<OwnerActivity>> workerActivities;
constexpr int64_t kPresentTimeoutMs = 2000, kStartupTimeoutMs = 5000;
constexpr size_t kMaxResources = 128;
// A Wayland child surface cannot be reparented while EGL is using it. Retain
// the entire Qt window tree, including its native parent, until the last
// render thread finishes. All of this bookkeeping lives on the GUI thread.
bool drainingWayland = false;
class WaylandRootGuard final : public QObject {
public:
    static WaylandRootGuard* find(QWidget* root) {
        for (auto* child : root->children()) {
            if (auto* guard = dynamic_cast<WaylandRootGuard*>(child)) return guard;
        }
        return nullptr;
    }
    static WaylandRootGuard* acquire(QWidget* root) {
        auto* guard = find(root);
        if (!guard) guard = new WaylandRootGuard(root);
        ++guard->owners_;
        return guard;
    }
    bool deferDeletion() {
        if (!owners_) return false;
        if (!deletePending_) {
            deletePending_ = true;
            if (auto* canvas = qobject_cast<GlVideoCanvas*>(root_)) canvas->shutdownRenderer();
            for (auto* canvas : root_->findChildren<GlVideoCanvas*>()) {
                canvas->shutdownRenderer();
            }
        }
        return true;
    }
    void release() {
        if (--owners_ || !deletePending_) return;
        // A filtered DeferredDelete may leave Qt's deleteLater flag set.
        // Resume the deletion on a fresh GUI turn, outside any nested dialog.
        scheduleDeletion(0);
    }
private:
    explicit WaylandRootGuard(QWidget* root) : QObject(root), root_(root) {
        root->installEventFilter(this);
    }
    bool eventFilter(QObject*, QEvent* event) override {
        return event->type() == QEvent::DeferredDelete && deferDeletion();
    }
    void scheduleDeletion(int delay) {
        QTimer::singleShot(delay, qApp, [guard = QPointer<WaylandRootGuard>(this)] {
            if (!guard || guard->owners_) return;
            if (guard->thread()->loopLevel() > 1) {
                guard->scheduleDeletion(10);
                return;
            }
            delete guard->root_;
        });
    }
    QWidget* const root_;
    unsigned owners_ = 0;
    bool deletePending_ = false;
};
void TrackWorkerActivity(const std::shared_ptr<OwnerActivity>& activity) {
    std::lock_guard lock(workerActivityMutex);
    workerActivities.emplace_back(activity);
}
bool RetiredOwnerTimedOut(int64_t now) {
    std::lock_guard lock(workerActivityMutex);
    bool timedOut = false;
    for (auto it = workerActivities.begin(); it != workerActivities.end();) {
        if (const auto activity = it->lock()) {
            const auto busy = activity->busySince.load(std::memory_order_acquire);
            timedOut = timedOut || (activity->retired.load(std::memory_order_acquire) &&
                busy && now - busy > kPresentTimeoutMs);
            ++it;
        } else {
            it = workerActivities.erase(it);
        }
    }
    return timedOut;
}
}
struct GlVideoCanvas::Scene {
    uint64_t sequence = 0;
    lk_render_frame_target target{};
    std::array<float, 4> clear_color{};
    std::string measurement_point;
    std::vector<Resource> resources;
    std::vector<lk_render_draw_command> commands;
};
struct GlVideoCanvas::Worker {
    explicit Worker(bool useWayland) : wayland(useWayland) {}
    const bool wayland;
    std::mutex mutex;
    std::condition_variable wake;
    bool in_surface_op = false; // guarded by mutex
    // Complete snapshots, not deltas: replacement cannot lose removals/uploads.
    // At most one pending and one executing scene; no lock encloses driver work.
    std::shared_ptr<Scene> pending;
    std::vector<std::shared_ptr<Scene>> recycled;
    std::function<void()> beforePresent;
    QString driver, failure;
    uint32_t moduleVersion = 0;
    lk_render_result failureResult = LK_RENDER_OK;
    std::atomic<bool> stop{false}, exposed{false};
    bool clearUploaded = false;
    bool finished = false; // GUI thread only
    // Kept separately so a successor waiting for the serialized ANGLE slot can
    // still distinguish a slow retirement from a driver owner that timed out.
    std::shared_ptr<OwnerActivity> activity = std::make_shared<OwnerActivity>();
    std::atomic<uint64_t> presented{0};
    std::atomic<uint64_t> presentedScene{0};
    int64_t started = Now(); // GUI-owned first-presentation deadline.
    void failed(const char* reason, lk_render_result result = LK_RENDER_OK) {
        std::lock_guard<std::mutex> lock(mutex);
        failure = QString::fromLatin1(reason);
        failureResult = result;
    }
    static lk_render_gl_proc LK_RENDER_CALL Proc(void* user, const char* name) {
        return reinterpret_cast<lk_render_gl_proc>(static_cast<QOpenGLContext*>(user)->getProcAddress(name));
    }
    void run(QWindow* surface, QSurfaceFormat format, std::shared_ptr<BackendModule> module) {
        struct SurfaceOpGuard {
            Worker* self;
            bool active = false;
            void enter() {
                std::lock_guard<std::mutex> lock(self->mutex);
                self->in_surface_op = true;
                active = true;
            }
            void leave() {
                if (!active) return;
                std::lock_guard<std::mutex> lock(self->mutex);
                self->in_surface_op = false;
                active = false;
            }
            ~SurfaceOpGuard() { leave(); }
        };

        // The native surface exists before this thread starts. Only GL surface
        // operations run here; all QWidget/QWindow mutations stay on the UI.
        QOpenGLContext context;
        context.setFormat(format);
        activity->busySince.store(Now());
        if (!context.create()) { failed("context-create-failed"); return; }
        {
            SurfaceOpGuard init_op{this};
            {
                std::unique_lock<std::mutex> lock(mutex);
                if (wayland && !exposed.load()) {
                    activity->busySince.store(0);
                    wake.wait(lock, [&] { return stop.load() || exposed.load(); });
                    activity->busySince.store(Now());
                }
                if (stop.load()) return;
                in_surface_op = true;
                init_op.active = true;
            }
            if (!context.makeCurrent(surface)) { failed("make-current-failed"); return; }
        }
        static std::atomic<uint64_t> generation{1};
        const auto contextGeneration = generation.fetch_add(1);
        auto* gl = context.extraFunctions();
        gl->initializeOpenGLFunctions();
        {
            const auto version = reinterpret_cast<const char*>(gl->glGetString(GL_VERSION));
            const auto renderer = reinterpret_cast<const char*>(gl->glGetString(GL_RENDERER));
            std::lock_guard<std::mutex> lock(mutex);
            driver = QString::fromLatin1(version ? version : "unknown") + " / " + QString::fromLatin1(renderer ? renderer : "unknown");
        }
        using ResetStatus = unsigned (LK_RENDER_GL_CALL*)();
        ResetStatus resetStatus = nullptr;
        if (context.hasExtension("GL_KHR_robustness")) {
            resetStatus = reinterpret_cast<ResetStatus>(context.getProcAddress(context.isOpenGLES() ? "glGetGraphicsResetStatusKHR" : "glGetGraphicsResetStatus"));
        } else if (context.hasExtension("GL_ARB_robustness")) {
            resetStatus = reinterpret_cast<ResetStatus>(context.getProcAddress("glGetGraphicsResetStatusARB"));
        } else if (context.hasExtension("GL_EXT_robustness")) {
            resetStatus = reinterpret_cast<ResetStatus>(context.getProcAddress("glGetGraphicsResetStatusEXT"));
        }
        std::unique_ptr<BackendDevice> device;
        struct UploadedResource {
            uint64_t key = 0;
            lk_render_resource_id id{};
            std::shared_ptr<CanvasFrame> frame;
            qint64 imageCacheKey = 0;
            uint64_t seen_stamp = 0;
        };
        std::vector<UploadedResource> uploaded;
        uploaded.reserve(kMaxResources);
        std::vector<uint64_t> submitted_resource_ids;
        submitted_resource_ids.reserve(kMaxResources);
        uint64_t live_stamp = 0;
        const auto find_uploaded = [&](uint64_t key) -> UploadedResource* {
            for (auto& entry : uploaded) {
                if (entry.key == key) return &entry;
            }
            return nullptr;
        };
        std::shared_ptr<Scene> scene;
        bool lost = false;
        bool moduleInfoQueried = false;
        const auto healthy = [&] {
            if (!context.isValid() || (resetStatus && resetStatus() != GL_NO_ERROR)) {
                lost = true; failed("graphics-reset"); return false;
            }
            return true;
        };
        activity->busySince.store(0);
        lk_render_gpu_timing_api_v1 gpu_timing_api{};
        bool gpu_timing_active = false;
        while (!stop.load()) {
            std::function<void()> hook;
            bool clear = false;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait_for(lock, std::chrono::milliseconds(250), [&] {
                    return stop.load() || bool(pending) || (clearUploaded && (!wayland || exposed.load()));
                });
                if (stop.load()) break;
                if (clearUploaded && (!wayland || exposed.load())) {
                    clear = std::exchange(clearUploaded, false);
                    recycled.clear();
                    if (!pending) scene.reset();
                }
                if (pending) {
                    if (scene) {
                        scene->resources.clear();
                        scene->commands.clear();
                        if (!clear && recycled.size() < 4) {
                            recycled.push_back(std::move(scene));
                        } else {
                            scene.reset();
                        }
                    }
                    scene = std::exchange(pending, {});
                }
                hook = beforePresent;
            }
            activity->busySince.store(Now());
            // Poll even with a static video; never present an unexposed window.
            if (!healthy()) break;
            if (clear && device && !uploaded.empty()) {
                SurfaceOpGuard clear_op{this};
                bool canClear = false;
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    if (!stop.load() && (!wayland || exposed.load())) {
                        in_surface_op = true;
                        clear_op.active = true;
                        canClear = true;
                    }
                }
                if (canClear) {
                    if (!context.makeCurrent(surface)) { lost = true; failed("make-current-failed"); break; }
                    for (auto& entry : uploaded) device->Remove(entry.id);
                    uploaded.clear();
                } else {
                    std::lock_guard<std::mutex> lock(mutex);
                    clearUploaded = true;
                }
            }
            SurfaceOpGuard frame_op{this};
            {
                std::lock_guard<std::mutex> lock(mutex);
                if (stop.load() || !scene || !exposed.load()) {
                    activity->busySince.store(0);
                    continue;
                }
                in_surface_op = true;
                frame_op.active = true;
            }
            if (!context.makeCurrent(surface)) { lost = true; failed("make-current-failed"); break; }
            if (!healthy()) break;
            auto target = scene->target;
            target.context_generation = contextGeneration;
            target.gl_draw_fbo = context.defaultFramebufferObject();
            if (!device) {
                const lk_render_gl_binding binding{sizeof(binding), 0, contextGeneration, &context, Proc};
                const lk_render_create_info info{sizeof(info), LK_RENDER_SURFACE_HOST_GL, &binding, sizeof(binding), uint32_t(kMaxResources), target.surface_generation};
                lk_render_result result;
                device = module->Create(info, result);
                if (!device) { lost = true; failed("device-create-failed", result); break; }
                gpu_timing_api = {};
                gpu_timing_active = false;
                if (device->QueryExtension(LK_RENDER_EXT_GPU_TIMING, LK_RENDER_GPU_TIMING_V1,
                        sizeof(gpu_timing_api), &gpu_timing_api) != LK_RENDER_OK ||
                    gpu_timing_api.struct_size < sizeof(gpu_timing_api) ||
                    !gpu_timing_api.supported || !gpu_timing_api.device ||
                    !gpu_timing_api.set_enabled || !gpu_timing_api.poll_timing) {
                    gpu_timing_api = {};
                }
            }
            auto result = device->Resize(target);
            if (result != LK_RENDER_OK) {
                lost = true;
                failed("resize-failed", result);
                break;
            }
            ++live_stamp;
            for (const auto& resource : scene->resources) {
                if (auto* entry = find_uploaded(resource.id.value)) {
                    entry->seen_stamp = live_stamp;
                }
            }
            for (size_t i = 0; i < uploaded.size();) {
                if (uploaded[i].seen_stamp != live_stamp) {
                    device->Remove(uploaded[i].id);
                    uploaded[i] = std::move(uploaded.back());
                    uploaded.pop_back();
                } else {
                    ++i;
                }
            }
            for (const auto& resource : scene->resources) {
                auto* existing = find_uploaded(resource.id.value);
                if (existing && existing->frame == resource.frame && existing->imageCacheKey == resource.image.cacheKey()) continue;
                if (resource.frame) {
                    if (!resource.frame->pixels) continue;
                    const auto upload_started_at = Clock::now();
                    const VideoRenderFrame* source_pixels = resource.frame->pixels.get();
                    VideoRenderFrame::Ptr mapped_pixels;
#if defined(Q_OS_WIN)
                    if ((source_pixels->view().plane_count == 0 || !source_pixels->view().planes[0].data) &&
                        source_pixels->nativePreview()) {
                        mapped_pixels = source_pixels->nativePreview()->ReadPixels();
                        source_pixels = mapped_pixels.get();
                    }
#endif
                    if (!source_pixels || source_pixels->view().plane_count == 0 ||
                        !source_pixels->view().planes[0].data) {
                        result = LK_RENDER_INVALID_ARGUMENT;
                        break;
                    }
                    result = device->Upload(resource.id, source_pixels->view());
                    resource.frame->pixels->NotifyRenderStage(
                        "opengl_upload_cpu_submit",
                        std::chrono::duration_cast<std::chrono::microseconds>(
                            Clock::now() - upload_started_at));
                } else {
                    const auto& image = resource.image;
                    lk_render_frame_view view{};
                    view.struct_size = sizeof(view); view.format = LK_RENDER_RGBA8;
                    view.width = image.width(); view.height = image.height(); view.plane_count = 1;
                    view.alpha_mode = LK_RENDER_ALPHA_PREMULTIPLIED;
                    view.planes[0] = {image.constBits(), uint64_t(image.sizeInBytes()), uint32_t(image.bytesPerLine()), view.width, view.height, 0};
                    result = device->Upload(resource.id, view, true);
                }
                if (result != LK_RENDER_OK) break;
                if (resource.frame) resource.frame->pixels.reset();
                if (existing) {
                    existing->id = resource.id;
                    existing->frame = resource.frame;
                    existing->imageCacheKey = resource.image.cacheKey();
                    existing->seen_stamp = live_stamp;
                } else {
                    uploaded.push_back({resource.id.value, resource.id, resource.frame, resource.image.cacheKey(), live_stamp});
                }
            }
            if (gpu_timing_api.set_enabled) {
                const bool want_gpu_timing =
                    telemetry::PerfProbeControl::Global().enabled();
                if (want_gpu_timing != gpu_timing_active) {
                    if (gpu_timing_api.set_enabled(
                            gpu_timing_api.device, want_gpu_timing ? 1u : 0u) == LK_RENDER_OK) {
                        gpu_timing_active = want_gpu_timing;
                    } else if (want_gpu_timing) {
                        gpu_timing_api = {};
                        gpu_timing_active = false;
                    }
                }
            }
            std::chrono::microseconds render_duration{-1};
            if (result == LK_RENDER_OK) {
                const lk_render_scene_view view{sizeof(view), uint32_t(scene->commands.size()),
                    scene->commands.data(), {scene->clear_color[0], scene->clear_color[1],
                        scene->clear_color[2], scene->clear_color[3]}};
                const auto render_started_at = Clock::now();
                result = device->Render(target, view);
                render_duration = std::chrono::duration_cast<std::chrono::microseconds>(
                    Clock::now() - render_started_at);
            }
            if (result != LK_RENDER_OK) {
                lost = true;
                failed("module-device-failed", result);
                break;
            }
            if (!healthy() || stop.load()) break;
            if (hook) hook(); // Deterministic blocking injection at the present boundary.
            if (stop.load()) break;
            const auto swap_started_at = Clock::now();
            context.swapBuffers(surface);
            const auto swap_duration = std::chrono::duration_cast<std::chrono::microseconds>(
                Clock::now() - swap_started_at);
            if (!healthy() || stop.load()) break;
            submitted_resource_ids.clear();
            for (const auto& command : scene->commands) {
                if (command.resource.value != 0) {
                    submitted_resource_ids.push_back(command.resource.value);
                }
            }
            std::sort(submitted_resource_ids.begin(), submitted_resource_ids.end());
            const auto submitted_at = Clock::now();
            CanvasRenderTimingBatch canvas_timing;
            for (const auto& resource : scene->resources) {
                if (resource.frame && resource.frame->metadata &&
                    std::binary_search(submitted_resource_ids.begin(), submitted_resource_ids.end(), resource.id.value)) {
                    canvas_timing.Add(*resource.frame->metadata);
                    resource.frame->metadata->NotifyRendered(
                        scene->measurement_point.c_str(), submitted_at);
                }
            }
            canvas_timing.Notify(CanvasRenderStage::DrawSubmit, render_duration);
            canvas_timing.Notify(CanvasRenderStage::PresentBlock, swap_duration);
            if (gpu_timing_active && gpu_timing_api.poll_timing) {
                for (int q = 0; q < 4; ++q) {
                    lk_render_gpu_timing_sample_v1 sample{};
                    sample.struct_size = sizeof(sample);
                    if (gpu_timing_api.poll_timing(gpu_timing_api.device, &sample) != LK_RENDER_OK ||
                        !sample.valid) {
                        break;
                    }
                    if (sample.disjoint) {
                        canvas_timing.NotifyGpuDisjoint();
                    } else if (sample.gpu_exec_us >= 0) {
                        canvas_timing.Notify(
                            CanvasRenderStage::GpuExec,
                            std::chrono::microseconds(sample.gpu_exec_us));
                    }
                }
            }
            if (!moduleInfoQueried) {
                moduleInfoQueried = true;
                lk_render_module_info_v1 moduleInfo{};
                if (device->QueryExtension(LK_RENDER_EXT_MODULE_INFO, LK_RENDER_MODULE_INFO_V1,
                        sizeof(moduleInfo), &moduleInfo) == LK_RENDER_OK &&
                        moduleInfo.struct_size == sizeof(moduleInfo) &&
                        moduleInfo.abi_version == LK_RENDER_ABI_V1 && !moduleInfo.reserved) {
                    std::lock_guard<std::mutex> lock(mutex);
                    moduleVersion = moduleInfo.module_version;
                }
            }
            presented.fetch_add(1);
            presentedScene.store(scene->sequence);
            activity->busySince.store(0);
        }
        // Cleanup can also block in a driver. Its owner stays alive, and UI
        // retirement never waits for this code or terminates its thread.
        activity->busySince.store(Now());
        scene.reset();
        {
            std::lock_guard<std::mutex> lock(mutex);
            pending.reset();
            recycled.clear();
        }
        uploaded.clear();
        if (device) {
            gpu_timing_api = {};
            gpu_timing_active = false;
            device->Reset(lost ? LK_RENDER_DESTROY_ABANDON_GL : LK_RENDER_DESTROY_RELEASE);
        }
        device.reset();
        {
            SurfaceOpGuard done_op{this};
            done_op.enter();
            context.doneCurrent();
        }
        activity->busySince.store(0);
    }
};

class GlVideoCanvas::Surface final : public QWindow {
public:
    explicit Surface(GlVideoCanvas* host) : host_(host) {
        setSurfaceType(QSurface::OpenGLSurface);
        QSurfaceFormat format;
        const bool es = QOpenGLContext::openGLModuleType() == QOpenGLContext::LibGLES;
        format.setRenderableType(es ? QSurfaceFormat::OpenGLES : QSurfaceFormat::OpenGL);
#if defined(Q_OS_MACOS)
        format.setVersion(4, 1);
#else
        format.setVersion(3, es ? 0 : 3);
#endif
        if (!es) format.setProfile(QSurfaceFormat::CoreProfile);
        format.setOption(QSurfaceFormat::ResetNotification);
        format.setRedBufferSize(8); format.setGreenBufferSize(8); format.setBlueBufferSize(8); format.setAlphaBufferSize(8);
        format.setDepthBufferSize(0); format.setStencilBufferSize(0); format.setSamples(0);
        if (host_->wayland_surface_) format.setSwapInterval(0);
        setFormat(format);
        if (host_->wayland_surface_) observeGeometry();
    }
    ~Surface() override {
        for (const auto& widget : geometry_observers_) {
            if (widget) widget->removeEventFilter(this);
        }
        geometry_observers_.clear();
        if (auto* host = host_.data()) {
            host_ = nullptr;
            host->onSurfaceDestroyed(this);
        }
    }
    void detachHost() {
        for (const auto& widget : geometry_observers_) {
            if (widget) widget->removeEventFilter(this);
        }
        geometry_observers_.clear();
        host_ = nullptr;
    }
    void retire() {
        detachHost();
        hide(); setParent(nullptr); QObject::setParent(nullptr);
    }
protected:
    bool eventFilter(QObject*, QEvent* event) override {
        if (!host_) return false;
        if (event->type() == QEvent::ParentChange) observeGeometry();
        switch (event->type()) {
        case QEvent::Show:
        case QEvent::Move:
        case QEvent::Resize:
        case QEvent::ParentChange:
        case QEvent::WinIdChange:
            host_->syncSurfaceGeometry();
            break;
        default:
            break;
        }
        return false;
    }
    void exposeEvent(QExposeEvent*) override { if (host_) host_->requestRender(); }
    void resizeEvent(QResizeEvent*) override {
        if (auto* host = host_.data()) {
            QTimer::singleShot(0, host, [host = QPointer<GlVideoCanvas>(host)] {
                if (host) host->requestRender();
            });
        }
    }
    bool event(QEvent* e) override {
        if (auto* host = host_.data()) {
            if (ForwardVideoSurfaceInput(host, e)) {
                setCursor(host->cursor());
                return true;
            }
        }
        return QWindow::event(e);
    }
private:
    void observeGeometry() {
        for (const auto& widget : geometry_observers_) {
            if (widget) widget->removeEventFilter(this);
        }
        geometry_observers_.clear();
        for (auto* widget = static_cast<QWidget*>(host_.data()); widget; widget = widget->parentWidget()) {
            widget->installEventFilter(this);
            geometry_observers_.emplace_back(widget);
        }
    }
    QPointer<GlVideoCanvas> host_;
    std::vector<QPointer<QWidget>> geometry_observers_;
};

GlVideoCanvas::GlVideoCanvas(std::shared_ptr<BackendModule> module, QWidget* parent)
    : VideoCanvas(parent)
    , module_(std::move(module))
    , wayland_surface_(QGuiApplication::platformName().startsWith(QStringLiteral("wayland"), Qt::CaseInsensitive)) {
    initializeModuleDiagnostics(RenderBackend::OpenGL, module_ ? module_->abiVersion() : 0);
    static std::atomic<uint64_t> surfaceGeneration{1};
    target_.struct_size = sizeof(target_);
    target_.surface_generation = surfaceGeneration.fetch_add(1);
    // Qt 5 Wayland shares the top-level backing store; an intermediate native
    // QWidget has no buffer and would leave its GL subsurface unmapped.
    if (!wayland_surface_) setAttribute(Qt::WA_NativeWindow);
    setAttribute(Qt::WA_NoSystemBackground);
    surface_ = new Surface(this);
    watchdog_ = new QTimer(this);
    watchdog_->setInterval(25);
    connect(watchdog_, &QTimer::timeout, this, &GlVideoCanvas::pollWorker);
    connect(this, &VideoCanvas::rendererUnavailable, this, [this] { failed_ = true; releaseRenderer(); });
}
QWindow* GlVideoCanvas::windowSurface() const { return surface_.data(); }
bool GlVideoCanvas::deferWaylandWindowDeletion(QWidget* root) {
    auto* guard = root ? WaylandRootGuard::find(root) : nullptr;
    return guard && guard->deferDeletion();
}
void GlVideoCanvas::drainWaylandOwners(std::function<void(bool)> complete) {
    drainingWayland = true;
    for (auto* widget : QApplication::allWidgets()) {
        if (auto* canvas = qobject_cast<GlVideoCanvas*>(widget)) canvas->shutdownRenderer();
    }
    if (!activeWorkers.load()) {
        if (complete) complete(false);
        return;
    }
    auto* timer = new QTimer(qApp);
    connect(timer, &QTimer::timeout, timer, [timer, deadline = Now() + kStartupTimeoutMs,
            complete = std::move(complete)] {
        const bool retained = activeWorkers.load() != 0;
        if (retained && Now() < deadline) return;
        timer->stop();
        timer->deleteLater();
        if (complete) complete(retained);
    });
    timer->start(20);
}
bool GlVideoCanvas::ensureSurface() {
    if (failed_) return false;
    if (!surface_) {
        if (worker_) {
            fail(RenderGpuFailure::SurfaceLost);
            return false;
        }
        surface_ = new Surface(this);
    }
    return surface_ != nullptr;
}
void GlVideoCanvas::onSurfaceDestroyed(Surface* surface) {
    if (surface_ != surface) return;
    surface_ = nullptr;
    if (failed_) return;
    if (worker_) {
        fail(RenderGpuFailure::SurfaceLost);
        return;
    }
    if (isVisible()) {
        QTimer::singleShot(0, this, [self = QPointer<GlVideoCanvas>(this)] {
            if (!self || self->failed_ || self->worker_ || !self->isVisible()) return;
            if (!self->ensureSurface()) return;
            if (self->wayland_surface_) self->window()->winId();
            else self->winId();
            self->syncSurfaceGeometry();
            if (self->failed_ || !self->surface_) return;
            if (!self->surface_->isVisible()) self->surface_->show();
            self->requestRender();
        });
    }
}
void GlVideoCanvas::syncSurfaceGeometry() {
    if (failed_) return;
    if (!surface_ && !isVisible()) return;
    const bool recreated = !surface_;
    if (!ensureSurface()) return;
    auto* root = window();
    if (!root) return;
    auto* parent = wayland_surface_ ? root->windowHandle() : windowHandle();
    if (!parent) return;
    if (surface_->parent() != parent) {
        // Reparenting recreates the native surface. Never do that under a live
        // render owner; its normal retirement keeps the old surface pinned.
        if (worker_) { fail(RenderGpuFailure::SurfaceLost); return; }
        surface_->setParent(parent);
    }
    surface_->setGeometry(wayland_surface_
        ? QRect(mapTo(root, QPoint()), size()) : rect());
    if (recreated && isVisible() && !surface_->isVisible()) {
        surface_->show();
    }
}
GlVideoCanvas::~GlVideoCanvas() {
    stopRendering();
    QPointer<Surface> ownedSurface = worker_ ? QPointer<Surface>{} : surface_;
    releaseRenderer();
    if (ownedSurface) {
        ownedSurface->retire();
        delete ownedSurface.data();
    }
}
void GlVideoCanvas::startWorker() {
    if (worker_ || failed_ || !surface_ || !surface_->isExposed()) return;
    if (drainingWayland) return;
    // Qt 5's Windows EGL plugin inherits the base capability's constant false
    // (qwindowsopenglcontext.h), unlike WGL's override. Our bundled ANGLE path
    // uses one unshared context created/used/destroyed on ONE render owner; it
    // never migrates a GUI context or invokes Qt's threaded widget compositor.
    // Serialize that path process-wide rather than enabling concurrent EGL owners.
    bool isolatedEgl = false;
#if defined(Q_OS_WIN) && defined(QT_OPENGL_ES_2)
    isolatedEgl = QOpenGLContext::openGLModuleType() == QOpenGLContext::LibGLES;
#endif
    if (presentationQuarantined.load(std::memory_order_acquire)) {
        fail(RenderGpuFailure::PresentationTimeout); return;
    }
    if (!isolatedEgl && !QOpenGLContext::supportsThreadedOpenGL()) {
        fail(RenderGpuFailure::ThreadedGlUnavailable); return;
    }
    if (activeWorkers.load(std::memory_order_acquire) >= (isolatedEgl ? 1u : 4u)) {
        waiting_for_worker_slot_ = true;
        watchdog_->start();
        if (RetiredOwnerTimedOut(Now())) {
            presentationQuarantined.store(true, std::memory_order_release);
            fail(RenderGpuFailure::PresentationTimeout);
        }
        return;
    }
    waiting_for_worker_slot_ = false;
    surface_->create();
    worker_ = std::make_shared<Worker>(wayland_surface_);
    auto state = worker_;
    TrackWorkerActivity(state->activity);
    auto* surface = surface_.data();
    QPointer<Surface> surfaceGuard(surface);
    auto* thread = QThread::create([state, surface, format = surface->format(), module = module_] {
        telemetry::ScopedThreadRoleRegistration role_guard(telemetry::ThreadRole::RenderOwner);
        try { state->run(surface, format, module); }
        catch (...) {
            state->activity->busySince.store(0);
            state->failed("render-owner-exception");
        }
#if defined(__linux__) && defined(__GLIBC__)
        ::malloc_trim(0);
#endif
    });
    activeWorkers.fetch_add(1);
    const QPointer<WaylandRootGuard> rootGuard = wayland_surface_
        ? WaylandRootGuard::acquire(window()) : nullptr;
    // No completion callback references a canvas. GUI cleanup runs only after
    // both retirement and owner exit; a stuck owner pins its surface/module.
    connect(thread, &QThread::finished, qApp, [thread, surfaceGuard, state, rootGuard] {
        state->finished = true;
        activeWorkers.fetch_sub(1);
        if (state->stop.load() && surfaceGuard) {
            surfaceGuard->retire();
            surfaceGuard->deleteLater();
        }
        if (rootGuard) rootGuard->release();
        thread->deleteLater();
    });
    thread->start();
    watchdog_->start();
}
void GlVideoCanvas::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    if (!ensureSurface()) return;
    if (wayland_surface_) window()->winId();
    else winId(); // Create the raster host handle on UI before parenting the GL child.
    syncSurfaceGeometry();
    if (failed_ || !surface_) return;
    surface_->show(); requestRender();
}
void GlVideoCanvas::hideEvent(QHideEvent* e) {
    QWidget::hideEvent(e);
    if (worker_) worker_->exposed.store(false, std::memory_order_release);
    if (wayland_surface_ && worker_) {
        std::lock_guard<std::mutex> lock(worker_->mutex);
        if (worker_->in_surface_op) return; // pollWorker retries without blocking the GUI.
    }
    if (surface_) surface_->hide();
}
void GlVideoCanvas::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    syncSurfaceGeometry();
    requestRender();
}
void GlVideoCanvas::paintEvent(QPaintEvent*) {
    requestRender();
}
void GlVideoCanvas::requestRender() {
    if (failed_ || !surface_) return;
    startWorker();
    if (worker_) {
        const bool exposed = isVisible() && surface_ && surface_->isExposed();
        const bool previously_exposed = worker_->exposed.exchange(exposed);
        if (wayland_surface_ && exposed && !previously_exposed) {
            std::lock_guard<std::mutex> lock(worker_->mutex);
            worker_->wake.notify_one();
        }
        if (exposed && !previously_exposed && !initialized_) {
            // A hidden surface deliberately cannot present. Start a fresh
            // first-frame deadline when it becomes presentable again.
            worker_->started = Now();
        }
        render();
    }
}
void GlVideoCanvas::pollWorker() {
    if (failed_) return;
    if (!worker_) {
        if (waiting_for_worker_slot_) requestRender();
        return;
    }
    QString failure;
    lk_render_result failureResult = LK_RENDER_OK;
    uint32_t moduleVersion = 0;
    bool canHide = false;
    {
        std::lock_guard<std::mutex> lock(worker_->mutex);
        failure = worker_->failure;
        failureResult = worker_->failureResult;
        driver_description_ = worker_->driver;
        moduleVersion = worker_->moduleVersion;
        canHide = wayland_surface_ && !worker_->in_surface_op;
    }
    if (canHide && !isVisible() && surface_ && surface_->isVisible()) {
        surface_->hide();
        return;
    }
    const auto busy = worker_->activity->busySince.load(std::memory_order_acquire);
    const auto frames = worker_->presented.load(std::memory_order_acquire);
    if (!failure.isEmpty()) { fail(FailureFromCode(failure, failureResult)); return; }
    if (busy && Now() - busy > (initialized_ ? kPresentTimeoutMs : kStartupTimeoutMs)) {
        presentationQuarantined.store(true);
        fail(RenderGpuFailure::PresentationTimeout); return;
    }
    // The first swap may already have completed while the GUI dispatcher was
    // busy. Its published frame wins over an expired first-frame deadline.
    if (!initialized_ && !frames && worker_->exposed.load() &&
        Now() - worker_->started > kStartupTimeoutMs) {
        fail(RenderGpuFailure::RendererStartupTimeout); return;
    }
    if (frames > presented_) {
        presented_ = frames;
        if (!initialized_) {
            initialized_ = true;
            markRendererActive(driver_description_, moduleVersion);
            emit rendererInitialized();
        }
        if (!failed_) emit framePresented();
    }
}
void GlVideoCanvas::fail(RenderGpuFailure failure) {
    if (failed_) return;
    failure_reason_ = RenderGpuFailureName(failure);
    const bool initialization = !initialized_;
    const bool lost = failure == RenderGpuFailure::GraphicsReset ||
        failure == RenderGpuFailure::DeviceLost || failure == RenderGpuFailure::MakeCurrentFailed;
    markRendererFailure(failure, lost ? RenderFallbackReason::GpuDeviceLost :
        failure == RenderGpuFailure::PresentationTimeout ? RenderFallbackReason::GpuRuntimeFailed :
        initialization ? RenderFallbackReason::GpuInitializationFailed :
                         RenderFallbackReason::GpuRuntimeFailed);
    qWarning().noquote() << "OpenGL fallback:" << RenderDiagnosticsSafeSummary(renderDiagnostics());
    failed_ = true;
    releaseRenderer();
    notifyRendererUnavailable();
}
void GlVideoCanvas::releaseRenderer() {
    failed_ = true; initialized_ = false; waiting_for_worker_slot_ = false;
    watchdog_->stop();
    if (worker_) {
        worker_->activity->retired.store(true, std::memory_order_release);
        worker_->exposed.store(false, std::memory_order_release);
        worker_->stop.store(true);
        std::shared_ptr<Scene> dropped_pending;
        std::vector<std::shared_ptr<Scene>> dropped_recycled;
        {
            std::lock_guard<std::mutex> lock(worker_->mutex);
            dropped_pending = std::exchange(worker_->pending, {});
            dropped_recycled = std::exchange(worker_->recycled, {});
        }
        worker_->wake.notify_one();
        // WaylandRootGuard holds the native parent through QThread::finished.
        // Do not hide, reparent or delete a surface under an in-flight EGL call.
        if (surface_) {
            if (wayland_surface_ && !worker_->finished) {
                surface_->detachHost();
            } else {
                surface_->retire();
                if (worker_->finished) surface_->deleteLater();
            }
            surface_ = nullptr;
        }
        worker_.reset();
    } else if (surface_) {
        surface_->retire();
        surface_->deleteLater();
        surface_ = nullptr;
    }
    clearBackend();
    module_.reset();
}
void GlVideoCanvas::submitFrame(const std::string& key, VideoRenderFrame::Ptr frame) {
    if (!videos_.count(key) && videos_.size() + overlays_.size() >= kMaxResources) { fail(RenderGpuFailure::ResourceLimit); return; }
    auto& resource = videos_[key];
    if (!resource.id.value) resource.id = {next_resource_++, target_.surface_generation};
    resource.frame = std::make_shared<CanvasFrame>(std::move(frame));
}
void GlVideoCanvas::removeFrame(const std::string& key) { videos_.erase(key); }
void GlVideoCanvas::removeDecorationTexture(const std::string& key) { overlays_.erase(key); }
void GlVideoCanvas::clearBackend() {
    videos_.clear();
    overlays_.clear();
    building_.reset();
    std::vector<std::shared_ptr<Scene>>{}.swap(scene_pool_);
    if (worker_) {
        std::shared_ptr<Scene> dropped_pending;
        std::vector<std::shared_ptr<Scene>> dropped_recycled;
        {
            std::lock_guard<std::mutex> lock(worker_->mutex);
            dropped_pending = std::exchange(worker_->pending, {});
            dropped_recycled = std::exchange(worker_->recycled, {});
            worker_->clearUploaded = true;
        }
        worker_->wake.notify_one();
    }
}
VideoFrameGeometry GlVideoCanvas::frameGeometry(const std::string& key) const {
    const auto it = videos_.find(key);
    if (it == videos_.end() || !it->second.frame) return {};
    return it->second.frame->geometry;
}
bool GlVideoCanvas::beginFrame(QSize& pixels) {
    if (failed_ || !worker_ || !surface_) return false;
    const auto dpr = surface_->devicePixelRatio();
    pixels = QSize(qRound(surface_->width()*dpr), qRound(surface_->height()*dpr));
    if (!scene_pool_.empty()) {
        building_ = std::move(scene_pool_.back());
        scene_pool_.pop_back();
        building_->resources.clear();
        building_->commands.clear();
    } else {
        building_ = std::make_shared<Scene>();
    }
    building_->target = target_;
    building_->clear_color = stageClearColor();
    building_->sequence = ++submitted_;
    building_->measurement_point = "opengl_swap_buffers";
    building_->target.pixel_width = pixels.width(); building_->target.pixel_height = pixels.height();
    building_->resources.reserve(videos_.size() + overlays_.size());
    building_->commands.reserve((videos_.size() + overlays_.size()) * 3u + 4u);
    for (const auto& [_, resource] : videos_) building_->resources.push_back(resource);
    return true;
}
void GlVideoCanvas::addCommand(const VideoTileRect& tile, lk_render_resource_id id, float r, float g, float b) {
    const auto clip = tile.clip.value_or(VideoClipRect{0, 0,
        int(building_->target.pixel_width), int(building_->target.pixel_height)});
    if (tile.width <= 0 || tile.height <= 0 || clip.width <= 0 || clip.height <= 0) return;
    building_->commands.push_back({id, {tile.x, tile.y, uint32_t(tile.width), uint32_t(tile.height)},
        {clip.x, clip.y, uint32_t(clip.width), uint32_t(clip.height)}, {r, g, b, 1}});
}
void GlVideoCanvas::drawSolid(const VideoTileRect& tile, float r, float g, float b) { addCommand(tile, {}, r, g, b); }
bool GlVideoCanvas::drawVideo(const VideoTileRect& tile) {
    if (!building_) return false;
    addCommand(tile, videos_.at(tile.identity).id);
    return true;
}
bool GlVideoCanvas::drawDecoration(const VideoTileRect& tile, const QImage& input) {
    if (failed_ || !building_) return false;
    if (!overlays_.count(tile.identity) && videos_.size() + overlays_.size() >= kMaxResources) {
        fail(RenderGpuFailure::ResourceLimit);
        return false;
    }
    auto& overlay = overlays_[tile.identity];
    if (!overlay.id.value) overlay.id = {next_resource_++, target_.surface_generation};
    const qint64 in_key = input.cacheKey();
    if (overlay.image.isNull() || overlay.source_cache_key != in_key) {
        overlay.image = (input.format() == QImage::Format_RGBA8888_Premultiplied)
            ? input
            : input.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
        overlay.source_cache_key = in_key;
    }
    Resource resource;
    resource.id = overlay.id;
    resource.image = overlay.image;
    resource.source_cache_key = overlay.source_cache_key;
    building_->resources.push_back(std::move(resource));
    addCommand(tile, overlay.id);
    return !failed_;
}
bool GlVideoCanvas::endFrame() {
    if (failed_ || !worker_ || building_->commands.size() > 65536) return false;
    std::shared_ptr<Scene> previous;
    {
        std::lock_guard<std::mutex> lock(worker_->mutex);
        previous = std::exchange(worker_->pending, std::exchange(building_, {}));
        while (!worker_->recycled.empty() && scene_pool_.size() < 4) {
            scene_pool_.push_back(std::move(worker_->recycled.back()));
            worker_->recycled.pop_back();
        }
        worker_->recycled.clear();
    }
    worker_->wake.notify_one();
    if (previous) {
        previous->resources.clear();
        previous->commands.clear();
        if (scene_pool_.size() < 4) {
            scene_pool_.push_back(std::move(previous));
        }
    }
    return true;
}
void GlVideoCanvas::setBeforePresentHook(std::function<void()> hook) {
    std::lock_guard<std::mutex> lock(worker_->mutex);
    worker_->beforePresent = std::move(hook);
}
bool GlVideoCanvas::workersIdleForInspection() { return activeWorkers.load() == 0; }
bool GlVideoCanvas::scenePresentedForInspection() const { return worker_ && worker_->presentedScene.load() >= submitted_; }
}
