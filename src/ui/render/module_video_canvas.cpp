// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "module_video_canvas.h"
#include "video_surface_input.h"
#include "render/canvas_render_timing.h"
#include "telemetry/perf_probe_control.h"
#include "telemetry/thread_role_metrics.h"
#include "render/api/render_backend_dx11_native.h"
#include "render/api/render_backend_dx11_texture.h"
#include "render/api/render_backend_gpu_timing.h"
#include "render/api/render_backend_module_info.h"
#include <QtGui/QWindow>
#include <QtGui/QResizeEvent>
#include <QtGui/QShowEvent>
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
#if defined(Q_OS_WIN)
#include "render/api/render_backend_dx11_presentation.h"
#include "render/native_screen_preview_win.h"
#include "telemetry/dxgi_presentation_win.h"
#include "telemetry/sampled_frame_trace.h"
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>
#endif

namespace livekit::render {
namespace {
int64_t Now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
constexpr size_t kMaxResources = 128, kMaxCommands = 65536;
constexpr int64_t kPresentTimeoutMs = 1000, kStartupTimeoutMs = 5000;
std::atomic<unsigned> activeWorkers{0};
std::atomic<bool> presentationQuarantined{false};
bool drainingOwners = false;
RenderGpuFailure Failure(lk_render_result result, bool creation = false) {
    switch (result) {
    case LK_RENDER_DEVICE_LOST: return RenderGpuFailure::DeviceLost;
    case LK_RENDER_SURFACE_LOST: return RenderGpuFailure::SurfaceLost;
    case LK_RENDER_OUT_OF_MEMORY: return RenderGpuFailure::OutOfMemory;
    default: return creation ? RenderGpuFailure::DeviceCreateFailed : RenderGpuFailure::ModuleDeviceFailed;
    }
}
uint32_t ModuleVersion(BackendDevice& device) {
    lk_render_module_info_v1 info{};
    return device.QueryExtension(LK_RENDER_EXT_MODULE_INFO, LK_RENDER_MODULE_INFO_V1,
        sizeof(info), &info) == LK_RENDER_OK && info.struct_size == sizeof(info) &&
        info.abi_version == LK_RENDER_ABI_V1 && !info.reserved ? info.module_version : 0;
}
lk_render_result UploadVideoFrame(BackendDevice& device, lk_render_resource_id id,
        const VideoRenderFrame& frame, [[maybe_unused]] const lk_render_dx11_texture_api& api) {
#if defined(Q_OS_WIN)
    if (const auto& native = frame.nativePreview()) {
        if (api.import_nv12) {
            lk_render_dx11_retirement ticket{};
            const auto result = api.import_nv12(api.device, id, &native->view(), &ticket);
            if (result == LK_RENDER_OK) {
                native->RecordRead(ticket);
                return ticket.fence && ticket.value ? LK_RENDER_OK : LK_RENDER_FATAL;
            }
            if (result != LK_RENDER_UNSUPPORTED) return result;
        }
        const auto mapped = native->ReadPixels();
        return mapped ? device.Upload(id, mapped->view()) : LK_RENDER_FATAL;
    }
#endif
    return device.Upload(id, frame.view());
}

QString Dx11DriverDescription(BackendDevice& device) {
#if defined(Q_OS_WIN)
    lk_render_dx11_native_v1 native{};
    if (device.QueryExtension(LK_RENDER_EXT_DX11_NATIVE, LK_RENDER_DX11_NATIVE_V1,
            sizeof(native), &native) != LK_RENDER_OK) return QStringLiteral("DX11");
    auto* d3d = reinterpret_cast<ID3D11Device*>(native.device);
    if (!d3d) return QStringLiteral("DX11");
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgi;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC description{};
    if (FAILED(d3d->QueryInterface(IID_PPV_ARGS(&dxgi))) ||
        FAILED(dxgi->GetAdapter(adapter.GetAddressOf())) || FAILED(adapter->GetDesc(&description)))
        return QStringLiteral("DX11");
    return QStringLiteral("DX11 / ") + QString::fromWCharArray(description.Description);
#else
    return QStringLiteral("DX11");
#endif
}
}

struct ModuleVideoCanvas::Scene {
    uint64_t sequence = 0;
    lk_render_frame_target target{};
    std::array<float, 4> clear_color{};
    std::string measurement_point;
    std::vector<Resource> resources;
    std::vector<lk_render_draw_command> commands;
};
struct ModuleVideoCanvas::Worker {
    std::mutex mutex;
    std::condition_variable wake;
    // Complete snapshots: dropping a scene cannot drop a removal.
    // One pending and one executing scene; never hold this mutex in the driver.
    std::shared_ptr<Scene> pending;
    std::vector<std::shared_ptr<Scene>> recycled;
    std::function<void(BackendDevice&)> testTask;
    QString driver;
    uint32_t moduleVersion = 0;
    std::atomic<RenderGpuFailure> failure{RenderGpuFailure::None};
    std::atomic<bool> stop{false}, exposed{false};
    bool clearUploaded = false;
    std::atomic<int64_t> busySince{0};
    std::atomic<uint64_t> presentedScene{0};
    const int64_t started = Now();
    // UI only. Completion can precede retirement on a failed device.
    bool finished = false;
    QPointer<QWindow> retiredSurface;

    void run(uintptr_t hwnd, uint64_t generation, const std::shared_ptr<BackendModule>& module) {
        // Every native call, including device creation, queries and destruction,
        // stays on this owner. Only a borrowed, pinned HWND crosses threads.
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
        const auto sweep_dead_resources = [&](const Scene& active_scene) {
            ++live_stamp;
            for (const auto& resource : active_scene.resources) {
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
        };
        try {
            busySince.store(Now());
            const lk_render_win32_binding binding{sizeof(binding), 0, hwnd};
            const lk_render_create_info info{sizeof(info), LK_RENDER_SURFACE_WIN32, &binding,
                sizeof(binding), uint32_t(kMaxResources), generation};
            lk_render_result result;
            device = module->Create(info, result);
            if (!device) {
                failure.store(Failure(result, true));
            } else {
                lk_render_dx11_texture_api texture_api{};
                lk_render_gpu_timing_api_v1 gpu_timing_api{};
                bool gpu_timing_active = false;
                if (device->QueryExtension(LK_RENDER_EXT_GPU_TIMING, LK_RENDER_GPU_TIMING_V1,
                        sizeof(gpu_timing_api), &gpu_timing_api) != LK_RENDER_OK ||
                    gpu_timing_api.struct_size < sizeof(gpu_timing_api) ||
                    !gpu_timing_api.supported || !gpu_timing_api.device ||
                    !gpu_timing_api.set_enabled || !gpu_timing_api.poll_timing) {
                    gpu_timing_api = {};
                }
#if defined(Q_OS_WIN)
                lk_render_dx11_presentation_api_v1 presentation_api{};
                if (device->QueryExtension(LK_RENDER_EXT_DX11_TEXTURE, LK_RENDER_DX11_TEXTURE_V1,
                        sizeof(texture_api), &texture_api) != LK_RENDER_OK ||
                    texture_api.struct_size != sizeof(texture_api) || texture_api.reserved || !texture_api.device)
                    texture_api = {};
                if (device->QueryExtension(LK_RENDER_EXT_DX11_PRESENTATION, LK_RENDER_DX11_PRESENTATION_V1,
                        sizeof(presentation_api), &presentation_api) != LK_RENDER_OK ||
                    presentation_api.struct_size != sizeof(presentation_api) || !presentation_api.device)
                    presentation_api = {};
#endif
                auto description = Dx11DriverDescription(*device);
#if defined(Q_OS_WIN)
                if (presentation_api.device) {
                    if (presentation_api.swap_model == LK_RENDER_DX11_SWAP_FLIP_DISCARD)
                        description += QStringLiteral(" [flip_discard]");
                    else if (presentation_api.swap_model == LK_RENDER_DX11_SWAP_FLIP_SEQUENTIAL)
                        description += QStringLiteral(" [flip_sequential]");
                }
                telemetry::DxgiPresentationQueue pending_present;
                const auto emit_resolution = [](const telemetry::DxgiPresentationQueue::Resolution& r) noexcept {
                    if (!telemetry::sampled::recorder.Active()) return;
                    if (r.status == telemetry::PresentationStatus::Confirmed) {
                        const bool sync_matched =
                            r.present_refresh_count != 0 &&
                            r.present_refresh_count == r.sync_refresh_count &&
                            r.sync_us > 0;
                        telemetry::sampled::recorder.Write(
                            telemetry::sampled::Point::DisplayConfirmed,
                            r.token,
                            r.present_id,
                            r.present_refresh_count,
                            sync_matched ? r.sync_us : 0,
                            sync_matched ? 1u : 0u);
                    } else {
                        telemetry::sampled::recorder.Write(
                            telemetry::sampled::Point::DisplayUnavailable,
                            r.token,
                            static_cast<std::uint32_t>(r.status),
                            r.stream);
                    }
                };
                const auto poll_pending = [&]() noexcept {
                    if (pending_present.Empty()) return;
                    if (!telemetry::sampled::recorder.Active()) {
                        pending_present.Clear(telemetry::PresentationStatus::Reset, [](const auto&) {});
                        return;
                    }
                    if (device && presentation_api.poll_frame_statistics) {
                        lk_render_dx11_frame_stats_v1 stats{};
                        stats.struct_size = sizeof(stats);
                        if (presentation_api.poll_frame_statistics(presentation_api.device, &stats) == LK_RENDER_OK) {
                            pending_present.ApplyStatistics(
                                static_cast<HRESULT>(stats.query_hr),
                                telemetry::FrameStatisticsSample{
                                    stats.present_count,
                                    stats.present_refresh_count,
                                    stats.sync_refresh_count,
                                    stats.sync_us},
                                emit_resolution);
                        }
                    }
                    pending_present.Expire(
                        telemetry::sampled::Now(),
                        telemetry::DxgiPresentationQueue::kDefaultTimeoutUs,
                        emit_resolution);
                };
#endif
                const auto version = ModuleVersion(*device);
                { std::lock_guard lock(mutex); driver = description; moduleVersion = version; }
                busySince.store(0);
                std::shared_ptr<Scene> prev_scene;
                while (!stop.load()) {
                    std::shared_ptr<Scene> scene;
                    bool clear = false;
                    std::function<void(BackendDevice&)> task;
                    {
                        std::unique_lock lock(mutex);
                        if (prev_scene) {
                            prev_scene->resources.clear();
                            prev_scene->commands.clear();
                            if (!stop.load() && !clearUploaded && recycled.size() < 4) {
                                recycled.push_back(std::move(prev_scene));
                            } else {
                                prev_scene.reset();
                            }
                        }
#if defined(Q_OS_WIN)
                        if (pending_present.Empty()) {
                            wake.wait(lock, [&] { return stop.load() || bool(pending) || clearUploaded; });
                        } else {
                            wake.wait_for(lock, std::chrono::milliseconds(16),
                                [&] { return stop.load() || bool(pending) || clearUploaded; });
                        }
#else
                        wake.wait(lock, [&] { return stop.load() || bool(pending) || clearUploaded; });
#endif
                        if (stop.load()) break;
                        clear = std::exchange(clearUploaded, false);
                        if (clear) recycled.clear();
                        scene = std::exchange(pending, {});
                        task = std::exchange(testTask, {});
                    }
#if defined(Q_OS_WIN)
                    poll_pending();
#endif
                    if (clear) {
                        for (auto& resource : uploaded) device->Remove(resource.id);
                        uploaded.clear();
                    }
                    if (!scene) continue;
                    if (!exposed.load()) {
                        if (scene->target.surface_generation == generation) {
                            sweep_dead_resources(*scene);
                        }
                        prev_scene = std::move(scene);
                        continue;
                    }
                    if (scene->target.surface_generation != generation) {
                        prev_scene = std::move(scene);
                        continue;
                    }
                    busySince.store(Now());
                    result = device->Resize(scene->target);
                    if (result == LK_RENDER_NOT_READY) {
                        busySince.store(0);
                        prev_scene = std::move(scene);
                        continue;
                    }
                    if (result != LK_RENDER_OK) {
#if defined(Q_OS_WIN)
                        pending_present.Clear(telemetry::PresentationStatus::Reset, emit_resolution);
#endif
                        failure.store(Failure(result));
                        break;
                    }
                    sweep_dead_resources(*scene);
                    for (const auto& resource : scene->resources) {
                        if (stop.load()) break;
                        auto* existing = find_uploaded(resource.id.value);
                        if (existing && existing->frame == resource.frame &&
                            existing->imageCacheKey == resource.image.cacheKey()) continue;
                        if (resource.frame) {
                            if (!resource.frame->pixels) continue;
                            const auto upload_started_at = std::chrono::steady_clock::now();
                            result = UploadVideoFrame(*device, resource.id, *resource.frame->pixels, texture_api);
                            resource.frame->pixels->NotifyRenderStage(
                                "dx11_upload_cpu_submit",
                                std::chrono::duration_cast<std::chrono::microseconds>(
                                    std::chrono::steady_clock::now() - upload_started_at));
                        } else {
                            const auto& image = resource.image;
                            lk_render_frame_view view{};
                            view.struct_size = sizeof(view); view.format = LK_RENDER_RGBA8;
                            view.width = image.width(); view.height = image.height(); view.plane_count = 1;
                            view.alpha_mode = LK_RENDER_ALPHA_PREMULTIPLIED;
                            view.planes[0] = {image.constBits(), uint64_t(image.sizeInBytes()),
                                uint32_t(image.bytesPerLine()), view.width, view.height, 0};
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
                    if (stop.load()) break;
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
                    std::chrono::microseconds render_present_duration{-1};
                    if (result == LK_RENDER_OK) {
                        const lk_render_scene_view view{sizeof(view), uint32_t(scene->commands.size()),
                            scene->commands.data(), {scene->clear_color[0], scene->clear_color[1],
                                scene->clear_color[2], scene->clear_color[3]}};
                        const auto render_started_at = std::chrono::steady_clock::now();
                        result = device->Render(scene->target, view); // Includes Present.
                        render_present_duration =
                            std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now() - render_started_at);
                    }
                    // Publish failure BEFORE destruction: driver cleanup can hang too.
                    if (result != LK_RENDER_OK) {
#if defined(Q_OS_WIN)
                        pending_present.Clear(telemetry::PresentationStatus::Reset, emit_resolution);
#endif
                        failure.store(Failure(result));
                        break;
                    }
                    if (stop.load()) break;
#if defined(Q_OS_WIN)
                    lk_render_dx11_present_info_v1 present_info{};
                    present_info.struct_size = sizeof(present_info);
                    const bool has_present_info = presentation_api.get_last_present &&
                        presentation_api.get_last_present(presentation_api.device, &present_info) == LK_RENDER_OK;
#endif
                    submitted_resource_ids.clear();
                    for (const auto& command : scene->commands) {
                        if (command.resource.value != 0) {
                            submitted_resource_ids.push_back(command.resource.value);
                        }
                    }
                    std::sort(submitted_resource_ids.begin(), submitted_resource_ids.end());
                    const auto submitted_at = std::chrono::steady_clock::now();
                    CanvasRenderTimingBatch canvas_timing;
                    for (const auto& resource : scene->resources) {
                        if (resource.frame && resource.frame->metadata &&
                            std::binary_search(submitted_resource_ids.begin(), submitted_resource_ids.end(), resource.id.value)) {
                            canvas_timing.Add(*resource.frame->metadata);
                            resource.frame->metadata->NotifyRendered(
                                scene->measurement_point.c_str(), submitted_at);
#if defined(Q_OS_WIN)
                            const auto& pkt_meta = resource.frame->metadata->packet_metadata;
                            if (telemetry::sampled::recorder.Active() && pkt_meta && pkt_meta->frame_id &&
                                !resource.frame->sampled_submitted.exchange(true, std::memory_order_acq_rel)) {
                                const auto token = *pkt_meta->frame_id;
                                const auto stream_id = static_cast<std::uint32_t>(resource.id.value);
                                if (has_present_info && present_info.present_hr == DXGI_STATUS_OCCLUDED) {
                                    telemetry::sampled::recorder.Write(
                                        telemetry::sampled::Point::DisplayUnavailable,
                                        token,
                                        static_cast<std::uint32_t>(telemetry::PresentationStatus::Occluded),
                                        stream_id);
                                } else if (!has_present_info || !presentation_api.supports_frame_statistics ||
                                           present_info.present_count == 0) {
                                    telemetry::sampled::recorder.Write(
                                        telemetry::sampled::Point::DisplayUnavailable,
                                        token,
                                        static_cast<std::uint32_t>(telemetry::PresentationStatus::Unsupported),
                                        stream_id);
                                } else if (!pending_present.Enqueue(
                                               present_info.present_count, token, stream_id,
                                               telemetry::sampled::Now())) {
                                    telemetry::sampled::recorder.Write(
                                        telemetry::sampled::Point::DisplayUnavailable,
                                        token,
                                        static_cast<std::uint32_t>(telemetry::PresentationStatus::Superseded),
                                        stream_id);
                                }
                            }
#endif
                        }
                    }
#if defined(Q_OS_WIN)
                    if (has_present_info && present_info.draw_submit_us >= 0 && present_info.present_block_us >= 0) {
                        canvas_timing.Notify(
                            CanvasRenderStage::DrawSubmit,
                            std::chrono::microseconds(present_info.draw_submit_us));
                        canvas_timing.Notify(
                            CanvasRenderStage::PresentBlock,
                            std::chrono::microseconds(present_info.present_block_us));
                    } else {
                        canvas_timing.Notify(
                            CanvasRenderStage::PresentBlock, render_present_duration);
                    }
                    poll_pending();
#else
                    // The frozen DX11 module ABI exposes Render+Present as one call.
                    canvas_timing.Notify(
                        CanvasRenderStage::PresentBlock, render_present_duration);
#endif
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
                    if (task) task(*device);
                    if (stop.load()) break;
                    presentedScene.store(scene->sequence);
                    busySince.store(0);
                    prev_scene = std::move(scene);
                }
                prev_scene.reset();
#if defined(Q_OS_WIN)
                pending_present.Clear(telemetry::PresentationStatus::Reset, emit_resolution);
#endif
            }
        } catch (...) {
            failure.store(RenderGpuFailure::RenderOwnerException);
        }
        busySince.store(Now());
        {
            std::lock_guard lock(mutex);
            pending.reset();
            recycled.clear();
        }
        uploaded.clear();
        device.reset(); // Owner only; surface/module stay pinned if this blocks.
    }
};

class ModuleVideoCanvas::Surface final : public QWindow {
public:
    explicit Surface(ModuleVideoCanvas* host) : host_(host) { setSurfaceType(QSurface::RasterSurface); }
    void retire() {
        host_ = nullptr;
        hide();
        // The canvas HWND is about to go away. Preserve this separate HWND and
        // detach its Qt/native parent before destroying any ancestor QWidget.
        setParent(nullptr);
        QObject::setParent(nullptr);
    }
protected:
    void exposeEvent(QExposeEvent*) override { if (host_) host_->requestRender(); }
    void resizeEvent(QResizeEvent*) override {
        if (host_) QTimer::singleShot(0, host_, [host = host_] { host->requestRender(); });
    }
    bool event(QEvent* e) override {
        if (ForwardVideoSurfaceInput(host_, e)) {
            // Synchronous input delivery can shut down the host and retire us.
            if (host_) setCursor(host_->cursor());
            return true;
        }
        return QWindow::event(e);
    }
private:
    ModuleVideoCanvas* host_;
};

ModuleVideoCanvas::ModuleVideoCanvas(std::shared_ptr<BackendModule> module, QWidget* parent)
    : VideoCanvas(parent), module_(std::move(module)) {
    initializeModuleDiagnostics(module_->info().backend_kind == LK_RENDER_BACKEND_DX11
        ? RenderBackend::Dx11 : RenderBackend::OpenGL, module_->abiVersion());
    if (module_->info().surface_kind == LK_RENDER_SURFACE_WIN32) {
        setAttribute(Qt::WA_PaintOnScreen);
        setAttribute(Qt::WA_NativeWindow);
        setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_OpaquePaintEvent);
        surface_ = new Surface(this);
    }
    static std::atomic<uint64_t> generation{1};
    target_.struct_size = sizeof(target_);
    target_.surface_generation = generation.fetch_add(1);
    watchdog_ = new QTimer(this);
    watchdog_->setInterval(25);
    connect(watchdog_, &QTimer::timeout, this, &ModuleVideoCanvas::pollWorker);
    connect(this, &VideoCanvas::rendererUnavailable, this, [this] { releaseRenderer(); });
}
ModuleVideoCanvas::~ModuleVideoCanvas() {
    stopRendering();
    // A never-started canvas may be destroyed after the event loop has stopped.
    if (!worker_) delete std::exchange(surface_, nullptr);
    releaseRenderer();
}
QString ModuleVideoCanvas::backendName() const { return QStringLiteral("DX11"); }
QWindow* ModuleVideoCanvas::windowSurface() const { return surface_; }
void ModuleVideoCanvas::drainRenderOwners(std::function<void(bool)> done) {
    drainingOwners = true;
    for (auto* widget : QApplication::allWidgets()) {
        if (auto* canvas = dynamic_cast<ModuleVideoCanvas*>(widget)) {
            canvas->shutdownRenderer();
        }
    }
    if (!activeWorkers.load()) {
        if (done) done(false);
        return;
    }
    auto* timer = new QTimer(qApp);
    connect(timer, &QTimer::timeout, timer, [timer, deadline = Now() + kStartupTimeoutMs,
            done = std::move(done)] {
        const bool retained = activeWorkers.load() != 0;
        if (retained && Now() < deadline) return;
        timer->stop();
        timer->deleteLater();
        if (done) done(retained);
    });
    timer->start(20);
}
void ModuleVideoCanvas::startWorker() {
    if (worker_ || failed_ || !surface_ || !module_ || drainingOwners) return;
    // Cap owners even when teardown hangs, and do not create more devices after
    // a timeout. A stranded owner is never terminated or joined from the UI.
    if (presentationQuarantined.load() || activeWorkers.load() >= 4) {
        fail(RenderGpuFailure::PresentationTimeout); return;
    }
    surface_->create();
    const auto hwnd = uintptr_t(surface_->winId());
    worker_ = std::make_shared<Worker>();
    auto state = worker_;
    auto* owner = QThread::create([state, hwnd, generation = target_.surface_generation, module = module_] {
        telemetry::ScopedThreadRoleRegistration role_guard(telemetry::ThreadRole::RenderOwner);
        state->run(hwnd, generation, module);
    });
    activeWorkers.fetch_add(1);
    connect(owner, &QThread::finished, qApp, [owner, state] {
        state->finished = true;
        activeWorkers.fetch_sub(1);
        if (state->retiredSurface) state->retiredSurface->deleteLater();
        owner->deleteLater();
    });
    owner->start();
    watchdog_->start();
}
void ModuleVideoCanvas::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    if (failed_ || !surface_) return;
    winId();
    surface_->setParent(windowHandle());
    surface_->setGeometry(rect()); surface_->show();
    requestRender();
}
void ModuleVideoCanvas::hideEvent(QHideEvent* e) {
    QWidget::hideEvent(e);
    if (worker_) worker_->exposed.store(false);
    if (surface_) surface_->hide();
}
void ModuleVideoCanvas::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    if (!failed_ && surface_) surface_->setGeometry(rect());
    requestRender();
}
void ModuleVideoCanvas::paintEvent(QPaintEvent*) { requestRender(); }
void ModuleVideoCanvas::requestRender() {
    if (failed_ || !surface_ || !isVisible()) return;
    startWorker();
    if (worker_) { worker_->exposed.store(true); render(); }
}
void ModuleVideoCanvas::pollWorker() {
    if (failed_ || !worker_) return;
    const auto failure = worker_->failure.load();
    if (failure != RenderGpuFailure::None) { fail(failure); return; }
    const auto busy = worker_->busySince.load();
    if (busy && Now() - busy > (initialized_ ? kPresentTimeoutMs : kStartupTimeoutMs)) {
        presentationQuarantined.store(true);
        fail(initialized_ ? RenderGpuFailure::PresentationTimeout : RenderGpuFailure::RendererStartupTimeout);
        return;
    }
    if (!initialized_ && Now() - worker_->started > kStartupTimeoutMs) {
        presentationQuarantined.store(true);
        fail(RenderGpuFailure::RendererStartupTimeout); return;
    }
    if (!initialized_ && worker_->presentedScene.load()) {
        QString driver;
        uint32_t version;
        { std::lock_guard lock(worker_->mutex); driver = worker_->driver; version = worker_->moduleVersion; }
        initialized_ = true;
        markRendererActive(std::move(driver), version);
        emit rendererInitialized();
    }
}
void ModuleVideoCanvas::fail(RenderGpuFailure failure) {
    if (failed_) return;
    markRendererFailure(failure, !initialized_ ? RenderFallbackReason::GpuInitializationFailed :
        failure == RenderGpuFailure::DeviceLost ? RenderFallbackReason::GpuDeviceLost :
                                                 RenderFallbackReason::GpuRuntimeFailed);
    qWarning().noquote() << "DX11 fallback:" << RenderDiagnosticsSafeSummary(renderDiagnostics());
    releaseRenderer();
    notifyRendererUnavailable();
}
void ModuleVideoCanvas::releaseRenderer() {
    failed_ = true; initialized_ = false;
    watchdog_->stop();
    // Unpublish before hide/reparent can dispatch more window events. A
    // quarantined startup has a surface but no owner to acknowledge its stop.
    auto worker = std::move(worker_);
    auto* surface = std::exchange(surface_, nullptr);
    if (worker) {
        worker->stop.store(true);
        std::shared_ptr<Scene> pending;
        std::vector<std::shared_ptr<Scene>> recycled;
        {
            std::lock_guard lock(worker->mutex);
            pending = std::exchange(worker->pending, {});
            recycled = std::exchange(worker->recycled, {});
        }
        worker->wake.notify_one();
    }
    clearBackend();
    module_.reset();
    if (surface) {
        surface->retire();
        if (worker && !worker->finished) worker->retiredSurface = surface;
        else surface->deleteLater();
    }
}
lk_render_resource_id ModuleVideoCanvas::NewId() { return {next_resource_++, target_.surface_generation}; }
void ModuleVideoCanvas::submitFrame(const std::string& key, VideoRenderFrame::Ptr frame) {
    if (failed_) return;
    if (!videos_.count(key) && videos_.size() + overlays_.size() >= kMaxResources) {
        fail(RenderGpuFailure::ResourceLimit); return;
    }
    auto& video = videos_[key];
    if (!video.id.value) video.id = NewId();
    video.frame = std::make_shared<CanvasFrame>(std::move(frame));
}
void ModuleVideoCanvas::removeFrame(const std::string& key) { videos_.erase(key); }
void ModuleVideoCanvas::removeDecorationTexture(const std::string& key) { overlays_.erase(key); }
void ModuleVideoCanvas::clearBackend() {
    videos_.clear();
    overlays_.clear();
    building_.reset();
    std::vector<std::shared_ptr<Scene>>{}.swap(scene_pool_);
    if (worker_) {
        std::shared_ptr<Scene> dropped_pending;
        std::vector<std::shared_ptr<Scene>> dropped_recycled;
        {
            std::lock_guard lock(worker_->mutex);
            dropped_pending = std::exchange(worker_->pending, {});
            dropped_recycled = std::exchange(worker_->recycled, {});
            worker_->clearUploaded = true;
        }
        worker_->wake.notify_one();
    }
}
VideoFrameGeometry ModuleVideoCanvas::frameGeometry(const std::string& key) const {
    const auto it = videos_.find(key);
    if (it == videos_.end() || !it->second.frame) return {};
    return it->second.frame->geometry;
}
bool ModuleVideoCanvas::beginFrame(QSize& pixels) {
    if (failed_) return false;
    if (!worker_ || !surface_) return true;
#if defined(Q_OS_WIN)
    RECT rect{};
    if (!GetClientRect(reinterpret_cast<HWND>(surface_->winId()), &rect)) {
        fail(RenderGpuFailure::SurfaceLost); return false;
    }
    pixels = QSize(rect.right - rect.left, rect.bottom - rect.top);
#endif
    if (pixels.isEmpty()) return true;
    if (!scene_pool_.empty()) {
        building_ = std::move(scene_pool_.back());
        scene_pool_.pop_back();
        building_->resources.clear();
        building_->commands.clear();
    } else {
        building_ = std::make_shared<Scene>();
    }
    building_->clear_color = stageClearColor();
    building_->sequence = ++submitted_;
    building_->target = target_;
    building_->measurement_point = "dx11_module_present";
    building_->target.pixel_width = pixels.width(); building_->target.pixel_height = pixels.height();
    building_->resources.reserve(videos_.size() + overlays_.size());
    building_->commands.reserve((videos_.size() + overlays_.size()) * 3u + 4u);
    for (const auto& [_, resource] : videos_) building_->resources.push_back(resource);
    return true;
}
void ModuleVideoCanvas::AddCommand(const VideoTileRect& tile, lk_render_resource_id id, float r, float g, float b) {
    if (failed_ || !building_) return;
    if (building_->commands.size() >= kMaxCommands) { fail(RenderGpuFailure::ResourceLimit); return; }
    const auto clip = tile.clip.value_or(VideoClipRect{0, 0,
        int(building_->target.pixel_width), int(building_->target.pixel_height)});
    if (tile.width <= 0 || tile.height <= 0 || clip.width <= 0 || clip.height <= 0) return;
    building_->commands.push_back({id, {tile.x, tile.y, uint32_t(tile.width), uint32_t(tile.height)},
        {clip.x, clip.y, uint32_t(clip.width), uint32_t(clip.height)}, {r, g, b, 1}});
}
void ModuleVideoCanvas::drawSolid(const VideoTileRect& tile, float r, float g, float b) { AddCommand(tile, {}, r, g, b); }
bool ModuleVideoCanvas::drawVideo(const VideoTileRect& tile) {
    if (failed_ || !building_) return false;
    AddCommand(tile, videos_.at(tile.identity).id);
    return !failed_;
}
bool ModuleVideoCanvas::drawDecoration(const VideoTileRect& tile, const QImage& input) {
    if (failed_ || !building_) return false;
    if (!overlays_.count(tile.identity) && videos_.size() + overlays_.size() >= kMaxResources) {
        fail(RenderGpuFailure::ResourceLimit); return false;
    }
    auto& overlay = overlays_[tile.identity];
    if (!overlay.id.value) overlay.id = NewId();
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
    AddCommand(tile, overlay.id);
    return !failed_;
}
bool ModuleVideoCanvas::submitGpuOverlaySprite(const std::string& key, const VideoTileRect& tile, const QImage& sprite) {
    VideoTileRect keyed = tile;
    keyed.identity = key;
    return drawDecoration(keyed, sprite);
}
void ModuleVideoCanvas::removeGpuOverlaySprite(const std::string& key) {
    removeDecorationTexture(key);
}
bool ModuleVideoCanvas::endFrame() {
    if (failed_ || !worker_ || !building_) return false;
    std::shared_ptr<Scene> previous;
    {
        std::lock_guard lock(worker_->mutex);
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
void ModuleVideoCanvas::runOnOwnerForInspection(std::function<void(BackendDevice&)> task) {
    Q_ASSERT(worker_ && !failed_);
    { std::lock_guard lock(worker_->mutex); Q_ASSERT(!worker_->testTask); worker_->testTask = std::move(task); }
    requestRender();
}
bool ModuleVideoCanvas::scenePresentedForInspection() const { return worker_ && worker_->presentedScene.load() >= submitted_; }
bool ModuleVideoCanvas::workersIdleForInspection() { return activeWorkers.load() == 0; }
} // namespace livekit::render
