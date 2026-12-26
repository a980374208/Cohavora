// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/danmaku/danmaku_overlay_widget.h"

#include "src/ui/app_theme.h"

#if defined(_WIN32)
#include "src/platform/win/danmaku_overlay_support_win.h"
#elif defined(__linux__)
#include "src/platform/linux/danmaku_overlay_support_linux.h"
#endif

#include <QtCore/QEvent>
#include <QtCore/QtMath>
#include <QtGui/QColor>
#include <QtGui/QFont>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtGui/QPaintEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPen>
#include <QtGui/QScreen>
#include <QtGui/QWindow>
#include <QtCore/QTimer>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <utility>

namespace MeetingUI {
namespace {

constexpr int kNormalFontPx = 14;
constexpr int kLargeFontPx = 18;
constexpr int kOverlayTrackCount = 6;
constexpr int kStripTrackCount = 3;
constexpr int kOverlayLaneHeightPx = 30;
constexpr int kStripLaneHeightPx = 28;
constexpr int kStripHeightPx = 96;
constexpr int kStripHorizontalMarginPx = 16;
constexpr int kFrameIntervalMs = 16;

std::int64_t SteadyNowMs() noexcept {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::int64_t SystemNowMs() noexcept {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

QFont makeFixedDanmakuFont(cohavora::danmaku::DanmakuSizeTier tier, bool bold) {
    QFont font = QGuiApplication::font();
    font.setPixelSize(
        tier == cohavora::danmaku::DanmakuSizeTier::Large ? kLargeFontPx : kNormalFontPx);
    font.setBold(bold);
    return font;
}

} // namespace

DanmakuOverlayWidget::DanmakuOverlayWidget(
    QWidget *stageWidget,
    QWidget *ownerWindow,
    bool forceStripMode)
    : QWidget(
          resolveStripFallbackMode(forceStripMode) ? stageWidget : nullptr,
          resolveStripFallbackMode(forceStripMode)
              ? Qt::Widget
              : (Qt::Tool | Qt::FramelessWindowHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus))
    , _stripFallbackMode(resolveStripFallbackMode(forceStripMode)) {
    setObjectName(QStringLiteral("danmakuOverlayWidget"));
    configureWindowMode();

    _frameTimer = new QTimer(this);
    _frameTimer->setTimerType(Qt::PreciseTimer);
    _frameTimer->setInterval(kFrameIntervalMs);
    connect(_frameTimer, &QTimer::timeout, this, &DanmakuOverlayWidget::onFrameTick);

    setStageWidget(stageWidget, ownerWindow);
    hide();
}

DanmakuOverlayWidget::~DanmakuOverlayWidget() {
    _deleteScheduled = true;
    retire(false);
}

bool DanmakuOverlayWidget::resolveStripFallbackMode(bool forceStripMode) {
    if (forceStripMode) {
        return true;
    }
#if defined(_WIN32)
    return false;
#elif defined(__linux__)
    return Platform::DetectDanmakuLinuxBackend() != Platform::DanmakuLinuxBackend::X11PassThrough;
#else
    return true;
#endif
}

void DanmakuOverlayWidget::configureWindowMode() {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setFocusPolicy(Qt::NoFocus);
    if (!_stripFallbackMode) {
        setAttribute(Qt::WA_ShowWithoutActivating, true);
    }
}

void DanmakuOverlayWidget::setStageWidget(QWidget *stageWidget, QWidget *ownerWindow) {
    if (_retired) {
        return;
    }
    unobserveAll();
    _stageWidget = stageWidget;
    _ownerWindow = ownerWindow ? ownerWindow : (stageWidget ? stageWidget->window() : nullptr);

    if (_stripFallbackMode && parentWidget() != _stageWidget) {
        setParent(_stageWidget, Qt::Widget);
        configureWindowMode();
    }

    observeStageAndOwner();
    syncGeometry();
    applyPlatformOverlayAttributes();
}

void DanmakuOverlayWidget::setLocalVisible(bool visible) {
    if (_retired || _localVisible == visible) {
        return;
    }
    _localVisible = visible;
    if (!_localVisible) {
        clearSprites();
    } else {
        syncTimerAndVisibility();
    }
}

void DanmakuOverlayWidget::setSafeTopInset(int px) {
    const int clamped = std::max(0, px);
    if (_safeTopInsetPx == clamped) {
        return;
    }
    _safeTopInsetPx = clamped;
    syncGeometry();
}

void DanmakuOverlayWidget::setExcludeFromCapture(bool exclude) {
    _excludeFromCapture = exclude;
#if defined(_WIN32)
    if (!_stripFallbackMode && internalWinId()) {
        Platform::SetDanmakuOverlayExcludeFromCapture(winId(), _excludeFromCapture);
    }
#endif
}

void DanmakuOverlayWidget::setClockFn(ClockFn clockFn) {
    _clockFn = std::move(clockFn);
}

void DanmakuOverlayWidget::setGpuFrameSink(GpuFrameSink sink) {
    if (_gpuSinkActive && _gpuFrameSink) {
        _gpuFrameSink(QRect(), QImage());
    }
    _gpuSinkActive = false;
    _gpuFrameSink = std::move(sink);
    if (!_retired) {
        syncTimerAndVisibility();
    }
}

cohavora::danmaku::DanmakuViewport DanmakuOverlayWidget::currentViewport() const {
    cohavora::danmaku::DanmakuViewport vp;
    const QSize sz = size();
    vp.width_px = static_cast<std::uint32_t>(std::max(320, sz.width()));
    vp.height_px = static_cast<std::uint32_t>(std::max(96, sz.height()));
    vp.track_count = _stripFallbackMode ? kStripTrackCount : kOverlayTrackCount;
    vp.safe_top_inset_px = _stripFallbackMode ? 8u : static_cast<std::uint32_t>(std::max(0, _safeTopInsetPx));
    vp.duration_ms = cohavora::danmaku::kDefaultScrollDurationMs;
    return vp;
}

void DanmakuOverlayWidget::onItemLaunched(const cohavora::danmaku::DanmakuLaunchedItem &item) {
    if (_retired || !_localVisible || item.text.empty()) {
        return;
    }
    if (_sprites.size() >= cohavora::danmaku::kMaxActiveItems) {
        return;
    }

    QSizeF logicalSize;
    QPixmap spritePixmap = renderSpritePixmap(item, &logicalSize);
    if (spritePixmap.isNull()) {
        return;
    }

    ActiveSprite sprite;
    sprite.trackIndex = item.track_index;
    sprite.startTimeMs = item.start_time_ms;
    sprite.localMonoStartMs = SteadyNowMs();
    sprite.durationMs = item.duration_ms > 0
        ? item.duration_ms
        : (item.style == cohavora::danmaku::DanmakuStyle::TopPinned
               ? cohavora::danmaku::kTopPinnedDurationMs
               : cohavora::danmaku::kDefaultScrollDurationMs);
    sprite.logicalWidthPx = static_cast<float>(logicalSize.width());
    sprite.logicalHeightPx = static_cast<float>(logicalSize.height());
    sprite.style = item.style;
    sprite.speedPxPerSec = item.speed_px_per_sec;
    if (sprite.style == cohavora::danmaku::DanmakuStyle::Scroll && sprite.speedPxPerSec <= 0.0f) {
        const float durSec = static_cast<float>(sprite.durationMs) / 1000.0f;
        sprite.speedPxPerSec = (static_cast<float>(std::max(320, width())) + sprite.logicalWidthPx) / durSec;
    }
    sprite.pixmap = std::move(spritePixmap);

    _sprites.push_back(std::move(sprite));
    syncTimerAndVisibility();
    if (_stripFallbackMode && pushStripFrameToGpuSink()) {
        return;
    }
    if (isVisible()) {
        update();
    }
}

void DanmakuOverlayWidget::syncGeometry() {
    if (_retired || !_stageWidget) {
        return;
    }

    if (_stripFallbackMode) {
        const int stageW = _stageWidget->width();
        const int stageH = _stageWidget->height();
        if (stageW <= 0 || stageH <= 0) {
            return;
        }
        const int margin = std::min(kStripHorizontalMarginPx, std::max(0, stageW / 12));
        const int stripW = std::max(120, stageW - margin * 2);
        const int maxH = std::max(40, stageH - _safeTopInsetPx - 8);
        const int stripH = std::min(kStripHeightPx, maxH);
        const QRect targetRect(margin, std::max(4, _safeTopInsetPx), stripW, stripH);
        if (geometry() != targetRect) {
            setGeometry(targetRect);
        }
        if (isVisible()) {
            raise();
        }
    } else {
        const QPoint topLeftGlobal = _stageWidget->mapToGlobal(QPoint(0, 0));
        const QRect targetRect(topLeftGlobal, _stageWidget->size());
        if (targetRect.width() > 0 && targetRect.height() > 0) {
            if (windowHandle() && _ownerWindow && _ownerWindow->windowHandle()) {
                windowHandle()->setScreen(_ownerWindow->windowHandle()->screen());
            }
            if (geometry() != targetRect) {
                setGeometry(targetRect);
            }
        }
        if (isVisible() && _ownerWindow && _ownerWindow->internalWinId() && internalWinId()) {
#if defined(_WIN32)
            Platform::RaiseDanmakuOverlayAboveOwner(winId(), _ownerWindow->winId());
#elif defined(__linux__)
            if (!Platform::ApplyX11DanmakuOverlayMode(winId(), _ownerWindow->winId())) {
                _stripFallbackMode = true;
                setAttribute(Qt::WA_ShowWithoutActivating, false);
                if (_stageWidget && parentWidget() != _stageWidget) {
                    setParent(_stageWidget, Qt::Widget);
                } else {
                    setWindowFlags(Qt::Widget);
                }
                configureWindowMode();
                syncGeometry();
                return;
            }
#endif
        }
    }

    emitViewportIfChanged();
    syncTimerAndVisibility();
}

void DanmakuOverlayWidget::clearSprites() {
    if (_frameTimer && _frameTimer->isActive()) {
        _frameTimer->stop();
    }
    std::vector<ActiveSprite>{}.swap(_sprites);
    clearGpuSinkFrame();
    _stripFramePool = {};
    _stripFrameSlot = 0;
    if (isVisible()) {
        hide();
    }
}

void DanmakuOverlayWidget::retire(bool deleteSelf) {
    if (!_retired) {
        _retired = true;
        unobserveAll();
        if (_frameTimer) {
            _frameTimer->stop();
            QObject::disconnect(_frameTimer, &QTimer::timeout, this, nullptr);
        }
        std::vector<ActiveSprite>{}.swap(_sprites);
        clearGpuSinkFrame();
        _stripFramePool = {};
        _stripFrameSlot = 0;
        _gpuFrameSink = {};
        _clockFn = {};
        QObject::disconnect(this, &DanmakuOverlayWidget::viewportChanged, nullptr, nullptr);
        _stageWidget.clear();
        _ownerWindow.clear();
        hide();
#if defined(_WIN32)
        if (!_stripFallbackMode && internalWinId()) {
            Platform::DetachDanmakuOverlayOwner(internalWinId());
        }
#endif
    }
    if (deleteSelf && !_deleteScheduled) {
        _deleteScheduled = true;
        deleteLater();
    }
}

void DanmakuOverlayWidget::paintOverlayContent(QPainter &painter, int vpWidth, int vpHeight) const {
    painter.setRenderHint(QPainter::Antialiasing, true);

    if (_stripFallbackMode) {
        // Wayland / headless dark-glass top strip surface.
        painter.setPen(QPen(QColor(255, 255, 255, 36), 1.0));
        painter.setBrush(QColor(18, 22, 29, 200));
        painter.drawRoundedRect(QRectF(0, 0, vpWidth, vpHeight).adjusted(0.5, 0.5, -0.5, -0.5), 10.0, 10.0);
    }

    const std::int64_t epochNow = currentEpochMs();
    const std::int64_t monoNow = SteadyNowMs();
    const int laneCount = _stripFallbackMode ? kStripTrackCount : kOverlayTrackCount;
    const int laneHeight = _stripFallbackMode ? kStripLaneHeightPx : kOverlayLaneHeightPx;
    const int baseTop = _stripFallbackMode ? 6 : _safeTopInsetPx + 8;
    const float vpWidthF = static_cast<float>(vpWidth);

    for (const ActiveSprite &sprite : _sprites) {
        const std::int64_t elapsedMs = spriteElapsedMs(sprite, epochNow, monoNow);
        if (elapsedMs < 0 || elapsedMs >= static_cast<std::int64_t>(sprite.durationMs)) {
            continue;
        }
        qreal x = 0.0;
        qreal y = baseTop;
        if (sprite.style == cohavora::danmaku::DanmakuStyle::TopPinned) {
            x = std::max<qreal>(8.0, (vpWidthF - sprite.logicalWidthPx) * 0.5);
            y = baseTop;
        } else {
            const int lane = (laneCount > 0)
                ? ((sprite.trackIndex % laneCount) + laneCount) % laneCount
                : 0;
            const double elapsedSec = static_cast<double>(elapsedMs) / 1000.0;
            x = static_cast<qreal>(vpWidthF) - static_cast<qreal>(sprite.speedPxPerSec * elapsedSec);
            y = static_cast<qreal>(baseTop + lane * laneHeight) +
                std::max<qreal>(0.0, (laneHeight - sprite.logicalHeightPx) * 0.5);
        }
        painter.drawPixmap(QPointF(x, y), sprite.pixmap);
    }
}

bool DanmakuOverlayWidget::pushStripFrameToGpuSink() {
    if (!_stripFallbackMode || !_gpuFrameSink || _retired || !_localVisible || _sprites.empty()) {
        return false;
    }
    const QRect logicalRect = geometry();
    if (logicalRect.width() <= 0 || logicalRect.height() <= 0) {
        return false;
    }
    qreal dpr = _stageWidget ? _stageWidget->devicePixelRatioF() : devicePixelRatioF();
    if (dpr < 1.0) {
        dpr = 1.0;
    }
    const int targetW = std::max(1, qRound(logicalRect.width() * dpr));
    const int targetH = std::max(1, qRound(logicalRect.height() * dpr));
    QImage &frame = _stripFramePool[_stripFrameSlot];
    _stripFrameSlot = (_stripFrameSlot + 1) % _stripFramePool.size();
    if (frame.width() != targetW || frame.height() != targetH ||
        frame.format() != QImage::Format_RGBA8888_Premultiplied ||
        !frame.isDetached()) {
        frame = QImage(targetW, targetH, QImage::Format_RGBA8888_Premultiplied);
    }
    frame.setDevicePixelRatio(dpr);
    frame.fill(Qt::transparent);
    {
        QPainter painter(&frame);
        paintOverlayContent(painter, logicalRect.width(), logicalRect.height());
    }
    if (_gpuFrameSink(logicalRect, frame)) {
        _gpuSinkActive = true;
        if (isVisible()) {
            hide();
        }
        return true;
    }
    _gpuSinkActive = false;
    return false;
}

void DanmakuOverlayWidget::clearGpuSinkFrame() {
    if (_gpuSinkActive && _gpuFrameSink) {
        _gpuFrameSink(QRect(), QImage());
    }
    _gpuSinkActive = false;
}

void DanmakuOverlayWidget::paintEvent(QPaintEvent *) {
    if (_retired || !_localVisible || _sprites.empty() || _gpuSinkActive) {
        return;
    }

    QPainter painter(this);
    paintOverlayContent(painter, width(), height());
}

bool DanmakuOverlayWidget::eventFilter(QObject *watched, QEvent *event) {
    if (_retired || !event) {
        return QWidget::eventFilter(watched, event);
    }
    switch (event->type()) {
    case QEvent::Move:
    case QEvent::Resize:
    case QEvent::Show:
    case QEvent::Hide:
    case QEvent::WindowStateChange:
    case QEvent::ParentChange:
        if (watched == _stageWidget || watched == _ownerWindow ||
            std::any_of(_observedAncestors.begin(), _observedAncestors.end(), [watched](const auto &ptr) {
                return ptr.data() == watched;
            })) {
            syncGeometry();
        }
        break;
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
bool DanmakuOverlayWidget::nativeEvent(const QByteArray &eventType, void *message, qintptr *result) {
    long nativeResult = 0;
    if (handleNativePassThrough(message, &nativeResult)) {
        if (result) {
            *result = static_cast<qintptr>(nativeResult);
        }
        return true;
    }
    return QWidget::nativeEvent(eventType, message, result);
}

bool DanmakuOverlayWidget::handleNativePassThrough(void *message, long *result) {
#else
bool DanmakuOverlayWidget::nativeEvent(const QByteArray &eventType, void *message, long *result) {
#endif
#if defined(_WIN32)
    if (!_stripFallbackMode && Platform::HandleDanmakuOverlayNativeEvent(message, result)) {
        return true;
    }
#endif
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    (void)message;
    (void)result;
    return false;
#else
    return QWidget::nativeEvent(eventType, message, result);
#endif
}

void DanmakuOverlayWidget::applyPlatformOverlayAttributes() {
    if (_stripFallbackMode) {
        return;
    }
    if (!internalWinId()) {
        createWinId();
    }
    const WId overlayId = winId();
    const WId ownerId = (_ownerWindow && _ownerWindow->internalWinId()) ? _ownerWindow->winId() : 0;
#if defined(_WIN32)
    Platform::ApplyDanmakuOverlayWindow(overlayId, ownerId);
    if (_excludeFromCapture) {
        Platform::SetDanmakuOverlayExcludeFromCapture(overlayId, true);
    }
#elif defined(__linux__)
    if (!Platform::ApplyX11DanmakuOverlayMode(overlayId, ownerId)) {
        _stripFallbackMode = true;
        setAttribute(Qt::WA_ShowWithoutActivating, false);
        if (_stageWidget && parentWidget() != _stageWidget) {
            setParent(_stageWidget, Qt::Widget);
        } else {
            setWindowFlags(Qt::Widget);
        }
        configureWindowMode();
        syncGeometry();
    }
#else
    Q_UNUSED(overlayId);
    Q_UNUSED(ownerId);
#endif
}

void DanmakuOverlayWidget::observeStageAndOwner() {
    if (_stageWidget) {
        _stageWidget->installEventFilter(this);
        for (QWidget *w = _stageWidget->parentWidget(); w && w != _ownerWindow; w = w->parentWidget()) {
            w->installEventFilter(this);
            _observedAncestors.emplace_back(w);
        }
    }
    if (_ownerWindow && _ownerWindow != _stageWidget) {
        _ownerWindow->installEventFilter(this);
    }
}

void DanmakuOverlayWidget::unobserveAll() {
    if (_stageWidget) {
        _stageWidget->removeEventFilter(this);
    }
    if (_ownerWindow) {
        _ownerWindow->removeEventFilter(this);
    }
    for (const auto &ptr : _observedAncestors) {
        if (ptr) {
            ptr->removeEventFilter(this);
        }
    }
    _observedAncestors.clear();
}

bool DanmakuOverlayWidget::isStageActiveAndVisible() const {
    if (!_stageWidget || !_stageWidget->isVisible()) {
        return false;
    }
    if (_ownerWindow && (!_ownerWindow->isVisible() || _ownerWindow->isMinimized())) {
        return false;
    }
    return true;
}

void DanmakuOverlayWidget::onFrameTick() {
    if (_retired || !_localVisible || !isStageActiveAndVisible()) {
        syncTimerAndVisibility();
        return;
    }

    const std::int64_t epochNow = currentEpochMs();
    const std::int64_t monoNow = SteadyNowMs();

    _sprites.erase(
        std::remove_if(
            _sprites.begin(),
            _sprites.end(),
            [this, epochNow, monoNow](const ActiveSprite &sprite) {
                const std::int64_t elapsed = spriteElapsedMs(sprite, epochNow, monoNow);
                return elapsed >= static_cast<std::int64_t>(sprite.durationMs);
            }),
        _sprites.end());

    if (_sprites.empty()) {
        // Release unused capacity and immediately stop timer + hide when idle.
        std::vector<ActiveSprite>{}.swap(_sprites);
        syncTimerAndVisibility();
        return;
    }

    if (_stripFallbackMode && pushStripFrameToGpuSink()) {
        return;
    }
    if (!isVisible()) {
        show();
        if (_stripFallbackMode) {
            raise();
        }
    }
    update();
}

void DanmakuOverlayWidget::syncTimerAndVisibility() {
    const bool shouldBeActive =
        !_retired && _localVisible && !_sprites.empty() && isStageActiveAndVisible();

    if (!shouldBeActive) {
        if (_frameTimer && _frameTimer->isActive()) {
            _frameTimer->stop();
        }
        clearGpuSinkFrame();
        if (isVisible()) {
            hide();
        }
        return;
    }

    if (_stripFallbackMode && pushStripFrameToGpuSink()) {
        if (_frameTimer && !_frameTimer->isActive()) {
            _frameTimer->start();
        }
        return;
    }

    if (!isVisible()) {
        show();
        applyPlatformOverlayAttributes();
        if (_stripFallbackMode) {
            if (isVisible()) {
                raise();
            }
        } else if (_ownerWindow && _ownerWindow->internalWinId() && internalWinId()) {
#if defined(_WIN32)
            Platform::RaiseDanmakuOverlayAboveOwner(winId(), _ownerWindow->winId());
#endif
        }
    }
    if (_frameTimer && !_frameTimer->isActive()) {
        _frameTimer->start();
    }
}

std::int64_t DanmakuOverlayWidget::currentEpochMs() const {
    return _clockFn ? _clockFn() : SystemNowMs();
}

std::int64_t DanmakuOverlayWidget::spriteElapsedMs(
    const ActiveSprite &sprite,
    std::int64_t epochNow,
    std::int64_t monoNow) const {
    if (sprite.startTimeMs > 0 && std::abs(epochNow - sprite.startTimeMs) < 60000) {
        return std::max<std::int64_t>(0, epochNow - sprite.startTimeMs);
    }
    return std::max<std::int64_t>(0, monoNow - sprite.localMonoStartMs);
}

QPixmap DanmakuOverlayWidget::renderSpritePixmap(
    const cohavora::danmaku::DanmakuLaunchedItem &item,
    QSizeF *outLogicalSize) const {
    const bool isPinned = item.style == cohavora::danmaku::DanmakuStyle::TopPinned;
    const QFont textFont = makeFixedDanmakuFont(item.size_tier, isPinned || item.is_local);
    const QFontMetrics fm(textFont);

    const QString text = QString::fromUtf8(item.text.data(), static_cast<int>(item.text.size()));
    const int textW = std::max(8, fm.horizontalAdvance(text));
    const int textH = std::max(16, fm.height());

    const int padX = isPinned ? 12 : 8;
    const int padY = isPinned ? 4 : 3;
    const int logicalW = textW + padX * 2;
    const int logicalH = textH + padY * 2;
    if (outLogicalSize) {
        *outLogicalSize = QSizeF(logicalW, logicalH);
    }

    qreal dpr = devicePixelRatioF();
    if (dpr < 1.0) {
        dpr = 1.0;
    }

    QImage img(
        qCeil(logicalW * dpr),
        qCeil(logicalH * dpr),
        QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(dpr);
    img.fill(Qt::transparent);

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    p.setFont(textFont);

    const QRectF fullRect(0.5, 0.5, logicalW - 1.0, logicalH - 1.0);
    if (isPinned) {
        p.setPen(QPen(QColor(255, 255, 255, 70), 1.0));
        p.setBrush(QColor(15, 23, 42, 196));
        p.drawRoundedRect(fullRect, 8.0, 8.0);
    } else if (item.is_local) {
        p.setPen(QPen(QColor(45, 212, 191, 140), 1.0));
        p.setBrush(QColor(15, 23, 42, 110));
        p.drawRoundedRect(fullRect, 6.0, 6.0);
    }

    const QRect textRect(padX, padY, textW, textH);
    const auto hexSv = cohavora::danmaku::PaletteHexColor(item.color_index);
    const QColor fgColor(QString::fromLatin1(hexSv.data(), static_cast<int>(hexSv.size())));

    // Crisp dark outline pass so text stays legible over bright video frames.
    p.setPen(QColor(0, 0, 0, 215));
    constexpr std::array<QPoint, 4> kOutlineOffsets = {
        QPoint(-1, 0), QPoint(1, 0), QPoint(0, -1), QPoint(0, 1)
    };
    for (const QPoint &off : kOutlineOffsets) {
        p.drawText(textRect.translated(off), Qt::AlignVCenter | Qt::AlignLeft, text);
    }
    p.setPen(fgColor);
    p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, text);
    p.end();

    QPixmap pm = QPixmap::fromImage(std::move(img));
    pm.setDevicePixelRatio(dpr);
    return pm;
}

void DanmakuOverlayWidget::emitViewportIfChanged() {
    const auto vp = currentViewport();
    if (!_hasEmittedViewport ||
        vp.width_px != _lastEmittedViewport.width_px ||
        vp.height_px != _lastEmittedViewport.height_px ||
        vp.track_count != _lastEmittedViewport.track_count ||
        vp.safe_top_inset_px != _lastEmittedViewport.safe_top_inset_px ||
        vp.duration_ms != _lastEmittedViewport.duration_ms) {
        _lastEmittedViewport = vp;
        _hasEmittedViewport = true;
        emit viewportChanged(vp);
    }
}

} // namespace MeetingUI
