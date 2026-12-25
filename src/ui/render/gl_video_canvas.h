// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "video_canvas.h"
#include "render/backend_module.h"
#include <QtCore/QPointer>

class QWindow;
namespace livekit::render {
// UI owns layout/input and immutable snapshots. The render owner alone creates,
// uses and destroys the context/device and presents; UI never waits for a driver.
class GlVideoCanvas final : public VideoCanvas {
    Q_OBJECT
public:
    GlVideoCanvas(std::shared_ptr<BackendModule>, QWidget* parent = nullptr);
    ~GlVideoCanvas() override;
    bool rendererReady() const override { return initialized_ && !failed_; }
    bool rendererPending() const override { return !initialized_ && !failed_; }
    QString backendName() const override { return QStringLiteral("OpenGL"); }
    QPaintEngine* paintEngine() const override { return nullptr; }
    QString failureReason() const { return failure_reason_; }
    QString driverDescription() const { return driver_description_; }
    uint64_t presentedFrames() const { return presented_; }
    // GUI thread only. Keep Wayland roots alive until all native owners exit.
    static bool deferWaylandWindowDeletion(QWidget* root);
    static void drainWaylandOwners(std::function<void(bool)> complete);
signals:
    void framePresented();
protected:
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void requestRender() override;
    void releaseRenderer() override;
    void submitFrame(const std::string&, VideoRenderFrame::Ptr) override;
    void removeFrame(const std::string&) override;
    void clearBackend() override;
    void removeDecorationTexture(const std::string&) override;
    VideoFrameGeometry frameGeometry(const std::string&) const override;
    bool beginFrame(QSize&) override;
    void drawSolid(const VideoTileRect&, float, float, float) override;
    bool drawVideo(const VideoTileRect&) override;
    bool drawDecoration(const VideoTileRect&, const QImage&) override;
    bool endFrame() override;
    bool reportsSubmitAsynchronously() const override { return true; }
private:
    friend class ::ParticipantWindowInspectionAccess;
    class Surface;
    struct Resource {
        lk_render_resource_id id{};
        std::shared_ptr<CanvasFrame> frame;
        QImage image;
        qint64 source_cache_key = 0;
    };
    struct Scene;
    struct Worker;
    QWindow* windowSurface() const;
    bool ensureSurface();
    void onSurfaceDestroyed(Surface* surface);
    void syncSurfaceGeometry();
    void startWorker();
    void pollWorker();
    void fail(RenderGpuFailure);
    void addCommand(const VideoTileRect&, lk_render_resource_id, float = 1, float = 1, float = 1);
    // Private deterministic fault seam; no environment switch or ABI extension.
    void setBeforePresentHook(std::function<void()>);
    static bool workersIdleForInspection();
    bool scenePresentedForInspection() const;
    std::shared_ptr<BackendModule> module_;
    lk_render_frame_target target_{};
    QPointer<Surface> surface_;
    QTimer* watchdog_ = nullptr;
    std::shared_ptr<Worker> worker_;
    std::map<std::string, Resource> videos_, overlays_;
    std::shared_ptr<Scene> building_;
    std::vector<std::shared_ptr<Scene>> scene_pool_;
    uint64_t next_resource_ = 1, presented_ = 0, submitted_ = 0;
    bool initialized_ = false, failed_ = false;
    bool waiting_for_worker_slot_ = false;
    const bool wayland_surface_;
    QString failure_reason_, driver_description_;
};
}
