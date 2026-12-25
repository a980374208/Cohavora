// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtWidgets/QWidget>
#include <QtCore/QTimer>
#include <QtCore/QPointer>
#include <QtCore/QPointF>
#include <QtGui/QImage>
#include "render/video_layout.h"
#include "render/video_render_frame.h"
#include "render/render_diagnostics.h"
#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

class ParticipantWindowInspectionAccess;

namespace livekit::render {
// Shared Qt host: layout, decorations, input and render scheduling. All calls
// are owner/UI-thread-only. Capture callbacks must use a frame mailbox instead.
// No native GPU handles in this interface; modules receive borrowed C ABI views.
class VideoCanvas : public QWidget {
    Q_OBJECT
public:
    explicit VideoCanvas(QWidget* parent = nullptr);
    ~VideoCanvas() override;
    virtual bool rendererReady() const = 0;
    virtual bool rendererPending() const { return false; }
    virtual QString backendName() const = 0;
    const RenderDiagnostics& renderDiagnostics() const noexcept { return *diagnostics_; }
    bool usesDx11() const noexcept { return diagnostics_->actual_backend == RenderBackend::Dx11; }
    void updateFrame(const std::string& key, VideoRenderFrame::Ptr frame);
    void updateI420Frame(const std::string& key, OwnedI420Frame::Ptr frame) {
        updateFrame(key, VideoRenderFrame::FromI420(std::move(frame)));
    }
    void removeUser(const std::string& key);
    void clearUsers();
    void shutdownRenderer();
    bool hasVideo(const std::string& key) const { return frameGeometry(key).available; }
    void setTilesLayout(const std::vector<VideoTileRect>& tiles);
    using DecorationPainter = std::function<QImage(const QSize&, bool, bool)>;
    using ToolTipProvider = std::function<QString()>;
    void setTileDecoration(const std::string& key, DecorationPainter painter, const QRect& pinRect,
                           ToolTipProvider toolTip = {});
    void updateTilePresentation(const std::string& key, bool hasVideo);
    void setStageOverlay(QWidget* widget);
    void setOverlayBannerImage(const QRect& logicalRect, QImage image);
    void clearOverlayBannerImage();
    void addRemoteInputExclusionWidget(QWidget* widget);
    void removeRemoteInputExclusionWidget(QWidget* widget);
    bool acceptsRemoteInputAt(const std::string& key, const QPointF& localPos) const;
    // Optional full-canvas viewing destination, in logical pixels.
    void setVideoDestination(const std::string& key, const QRectF& rect);
    QRectF videoContentRect(const std::string& key) const;
    void setRemoteInputKey(std::string key);
signals:
    void rendererInitialized();
    void rendererUnavailable();
    void tileDoubleClicked(const QString& key);
    void tilePinRequested(const QString& key);
protected:
    // Scenes share one upload per canvas. Only the render worker touches pixels
    // after publication. Geometry and telemetry remain available for repaints.
    struct CanvasFrame {
        explicit CanvasFrame(VideoRenderFrame::Ptr source)
            : geometry{int(source->view().width), int(source->view().height), source->view().rotation_degrees, true},
              metadata(source->presentationMetadata()), pixels(std::move(source)) {}
        const VideoFrameGeometry geometry;
        const RenderFrameMetadata::Ptr metadata;
        VideoRenderFrame::Ptr pixels;
        mutable std::atomic<bool> sampled_submitted{false};
    };
    void render();
    // Read only on the UI owner; render workers receive a copy in their scene.
    std::array<float, 4> stageClearColor() const;
    virtual void requestRender() { render(); }
    bool eventFilter(QObject*, QEvent*) override;
    bool event(QEvent*) override;
    void notifyRendererUnavailable();
    void stopRendering();
    void initializeModuleDiagnostics(RenderBackend backend, uint32_t abiVersion);
    void markRendererActive(QString driverDescription, uint32_t moduleVersion);
    void markRendererFailure(RenderGpuFailure failure, RenderFallbackReason fallback);
    virtual void submitFrame(const std::string&, VideoRenderFrame::Ptr) = 0;
    virtual void removeFrame(const std::string&) = 0;
    virtual void clearBackend() = 0;
    virtual void releaseRenderer() = 0;
    virtual void removeDecorationTexture(const std::string&) = 0;
    virtual VideoFrameGeometry frameGeometry(const std::string&) const = 0;
    virtual bool beginFrame(QSize& physicalSize) = 0;
    virtual void drawSolid(const VideoTileRect&, float r, float g, float b) = 0;
    virtual bool drawVideo(const VideoTileRect&) = 0;
    virtual bool drawDecoration(const VideoTileRect&, const QImage&) = 0;
    virtual bool endFrame() = 0;
    virtual bool reportsSubmitAsynchronously() const { return false; }
    virtual const char* submitMeasurementPoint() const {
        return "gpu_present";
    }
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
private:
    friend class ::ParticipantWindowInspectionAccess;
    std::string hitTest(const QPoint&, bool pinOnly = false) const;
    bool isPointInExclusionWidget(const QPoint&) const;
    QPoint pointerLocalPos() const;
    void updateHovered(const QPoint&);
    void updateTileToolTip();
    void cancelTileToolTip();
    bool canShowTileToolTip(const QPoint&) const;
    void scheduleTileToolTip(const QPoint&);
    void showTileToolTip();
    void scheduleCoalescedRender();
    void flushDirtyRender();
    int activeVideoTileCount() const noexcept;
    int adaptiveRenderIntervalMs() const;
    void syncFpsTimerInterval();
    struct Decoration {
        DecorationPainter painter;
        ToolTipProvider toolTip;
        QRect pinRect;
        qint64 cacheKey = 0;
    };
    QPointer<QWidget> stage_overlay_;
    QRect overlay_banner_rect_;
    QImage overlay_banner_image_;
    std::vector<QPointer<QWidget>> remote_input_exclusion_widgets_;
    QImage stage_image_;
    bool stage_dirty_ = true, painting_stage_ = false;
    std::vector<VideoTileRect> tiles_;
    std::map<std::string, QRectF> video_destinations_;
    std::map<std::string, Decoration> decorations_;
    std::map<std::string, RenderFrameMetadata::Ptr> telemetry_frames_;
    std::string hovered_tile_, pressed_pin_;
    std::optional<QPoint> hovered_point_;
    std::string remote_input_key_;
    QSize last_physical_size_;
    QTimer* fps_timer_ = nullptr;
    QTimer* coalesce_timer_ = nullptr;
    QTimer* tool_tip_timer_ = nullptr;
    std::string tool_tip_key_;
    QString visible_tool_tip_;
    std::atomic<bool> frame_dirty_{false};
    bool renderer_unavailable_emitted_ = false;
    uint64_t render_generation_ = 1;
    uint64_t coalesce_generation_ = 0;
    std::chrono::steady_clock::time_point last_render_steady_{};
    bool queued_render_pending_ = false;
    bool in_render_flush_ = false;
    bool rendering_stopped_ = false;
    bool surface_render_expected_ = false;
    RenderExpectationReason hidden_expectation_reason_ = RenderExpectationReason::SurfaceHidden;
    uint64_t layout_expectation_revision_ = 1;
    uint64_t cached_expectation_revision_ = 0;
    bool cached_surface_render_expected_ = false;
    RenderExpectationReason cached_hidden_reason_ = RenderExpectationReason::SurfaceHidden;
    QSize cached_expectation_size_;
    std::vector<std::string> visible_tile_keys_;
    std::vector<RenderFrameMetadata::Ptr> submitted_frames_scratch_;
    std::unique_ptr<RenderDiagnostics> diagnostics_;
    bool isTileVisible(const std::string& key) const noexcept;
    void updateRenderExpectations();
};

VideoCanvas* CreateVideoCanvas(QWidget* parent, RenderDiagnostics* initialDiagnostics = nullptr);
// Explicit application-directory injection for isolated loader/fallback execution.
VideoCanvas* CreateVideoCanvasFromDirectory(QWidget* parent, const QString& applicationDirectory,
    RenderDiagnostics* initialDiagnostics = nullptr);
} // namespace livekit::render
