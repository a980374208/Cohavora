// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/danmaku/danmaku_runtime.h"

#include <QtCore/QPointer>
#include <QtGui/QImage>
#include <QtGui/QPixmap>
#include <QtWidgets/QWidget>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

class QEvent;
class QPaintEvent;
class QTimer;

namespace MeetingUI {

// Desktop stage danmaku renderer (Locked Decision C1=A):
// - Windows: GWLP_HWNDPARENT owned layered pass-through window (no HWND_TOPMOST).
// - Linux X11: Qt::Tool + XShape ShapeInput click-through window.
// - Linux Wayland / Headless: in-window stage top dark-glass strip fallback.
//
// Heap & Font Guards:
// - Discrete fixed pixelSize fonts (14px Normal / 18px Large), zero pointSizeF() math.
// - Pre-renders each item into a QPixmap sprite once on launch; zero per-frame text shaping.
// - Automatically stops its 60fps timer and hides when idle/empty/hidden.
class DanmakuOverlayWidget final : public QWidget {
    Q_OBJECT
public:
    using ClockFn = std::function<std::int64_t()>;
    using GpuFrameSink = std::function<bool(const QRect &stageRect, const QImage &image)>;

    explicit DanmakuOverlayWidget(
        QWidget *stageWidget,
        QWidget *ownerWindow = nullptr,
        bool forceStripMode = false);
    ~DanmakuOverlayWidget() override;

    void setStageWidget(QWidget *stageWidget, QWidget *ownerWindow = nullptr);
    void setLocalVisible(bool visible);
    [[nodiscard]] bool localVisible() const noexcept { return _localVisible; }
    [[nodiscard]] bool isStripFallbackMode() const noexcept { return _stripFallbackMode; }

    void setSafeTopInset(int px);
    [[nodiscard]] int safeTopInset() const noexcept { return _safeTopInsetPx; }

    void setExcludeFromCapture(bool exclude);
    void setClockFn(ClockFn clockFn);
    void setGpuFrameSink(GpuFrameSink sink);

    [[nodiscard]] cohavora::danmaku::DanmakuViewport currentViewport() const;
    [[nodiscard]] std::size_t activeSpriteCount() const noexcept { return _sprites.size(); }

    void onItemLaunched(const cohavora::danmaku::DanmakuLaunchedItem &item);
    void syncGeometry();
    void clearSprites();
    void retire(bool deleteSelf = false);

signals:
    void viewportChanged(const cohavora::danmaku::DanmakuViewport &viewport);

protected:
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;
    bool handleNativePassThrough(void *message, long *result);
#else
    bool nativeEvent(const QByteArray &eventType, void *message, long *result) override;
#endif

private:
    struct ActiveSprite {
        std::int32_t trackIndex = 0;
        std::int64_t startTimeMs = 0;
        std::int64_t localMonoStartMs = 0;
        std::uint32_t durationMs = cohavora::danmaku::kDefaultScrollDurationMs;
        float speedPxPerSec = 0.0f;
        float logicalWidthPx = 0.0f;
        float logicalHeightPx = 0.0f;
        cohavora::danmaku::DanmakuStyle style = cohavora::danmaku::DanmakuStyle::Scroll;
        QPixmap pixmap;
    };

    static bool resolveStripFallbackMode(bool forceStripMode);
    void configureWindowMode();
    void applyPlatformOverlayAttributes();
    void observeStageAndOwner();
    void unobserveAll();
    bool isStageActiveAndVisible() const;
    void onFrameTick();
    void syncTimerAndVisibility();
    std::int64_t currentEpochMs() const;
    std::int64_t spriteElapsedMs(const ActiveSprite &sprite, std::int64_t epochNow, std::int64_t monoNow) const;
    QPixmap renderSpritePixmap(const cohavora::danmaku::DanmakuLaunchedItem &item, QSizeF *outLogicalSize) const;
    void paintOverlayContent(QPainter &painter, int vpWidth, int vpHeight) const;
    bool pushStripFrameToGpuSink();
    void clearGpuSinkFrame();
    void emitViewportIfChanged();

    bool _stripFallbackMode = false;
    bool _gpuSinkActive = false;
    bool _localVisible = true;
    bool _retired = false;
    bool _deleteScheduled = false;
    bool _excludeFromCapture = false;
    int _safeTopInsetPx = 8;

    QPointer<QWidget> _stageWidget;
    QPointer<QWidget> _ownerWindow;
    std::vector<QPointer<QWidget>> _observedAncestors;

    QTimer *_frameTimer = nullptr;
    ClockFn _clockFn;
    GpuFrameSink _gpuFrameSink;
    std::array<QImage, 2> _stripFramePool;
    std::size_t _stripFrameSlot = 0;
    std::vector<ActiveSprite> _sprites;
    cohavora::danmaku::DanmakuViewport _lastEmittedViewport{};
    bool _hasEmittedViewport = false;
};

} // namespace MeetingUI
