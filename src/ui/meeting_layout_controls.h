// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/video_demand_types.h"

#include <QtCore/QPointer>
#include <QtWidgets/QWidget>
#include <QtWidgets/QToolButton>
#include <array>
#include <cstdint>
#include <functional>

class QAbstractButton;
class QCheckBox;
class QHideEvent;
class QLabel;
class QLineEdit;
class QPaintEvent;
class QScrollArea;
class QTimer;
class QToolButton;
class QVariantAnimation;
class QWindow;

namespace MeetingUI {

// The label remains real QToolButton text for keyboard/UIA. The styled button
// supplies its content size; the custom chevron adds one reserved column.
class MeetingLayoutButton final : public QToolButton {
public:
    explicit MeetingLayoutButton(QWidget *parent = nullptr);
    void setSelection(livekit::VideoLayoutMode mode, livekit::SpeakerLayout speakerLayout);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void refreshCaption();
    void requestGeometryUpdate();
    int arrowColumnWidth() const;
    livekit::VideoLayoutMode mode_ = livekit::VideoLayoutMode::Grid;
    livekit::SpeakerLayout speakerLayout_ = livekit::SpeakerLayout::Right;
    QIcon arrow_;
};

// Both surfaces are UI-owned and emit requests only. The accepted policy plan
// remains the source of truth for the stage and the page indicator.
class MeetingLayoutPopup final : public QWidget {
public:
    explicit MeetingLayoutPopup(QWidget *parent = nullptr);

    void setSelection(livekit::VideoLayoutMode mode,
                      livekit::SpeakerLayout speakerLayout,
                      uint32_t gridCapacity,
                      bool speakingOnly);
    void showAnchored(QWidget *anchor);

    std::function<void(livekit::VideoLayoutMode, livekit::SpeakerLayout)> layoutSelected;
    std::function<void(uint32_t)> gridCapacitySelected;
    std::function<void(bool)> speakingOnlyChanged;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void refreshSelection();
    void showCapacityPopup();
    void scrollCards(int direction);
    void revealSelection();

    livekit::VideoLayoutMode mode_ = livekit::VideoLayoutMode::Grid;
    livekit::SpeakerLayout speakerLayout_ = livekit::SpeakerLayout::Right;
    uint32_t gridCapacity_ = 9;
    QAbstractButton *gridCard_ = nullptr;
    QToolButton *capacityButton_ = nullptr;
    QCheckBox *speakingOnly_ = nullptr;
    QScrollArea *speakerScroll_ = nullptr;
    QToolButton *previousCards_ = nullptr;
    QToolButton *nextCards_ = nullptr;
    std::array<QAbstractButton *, 5> speakerCards_{};
    QWidget *capacityPopup_ = nullptr;
    std::array<QToolButton *, 3> capacityOptions_{};
};

class MeetingVideoPager final : public QWidget {
public:
    explicit MeetingVideoPager(QWidget *parent = nullptr, bool floatingOverlay = false);
    ~MeetingVideoPager() override;

    bool isFloatingOverlay() const { return floatingOverlay_; }
    void bindOverlayTarget(QWidget *anchorWidget, QWidget *ownerWindow = nullptr);
    void setOverlayActive(bool active);
    void setBottomOffset(int bottomOffsetPx);
    void setExcludeFromCapture(bool exclude);
    void syncOverlayGeometry();
    void syncOverlayZOrder();
    void peek(int durationMs = 2000);
    void retire();

    void setPage(uint32_t page, uint32_t count);
    void openJumpPopup(QWidget *anchor = nullptr);
    static QString pageShortcutDescription();
    std::function<void(uint32_t)> pageRequested;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void hideEvent(QHideEvent *event) override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    void enterEvent(QEnterEvent *event) override;
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;
#else
    void enterEvent(QEvent *event) override;
    bool nativeEvent(const QByteArray &eventType, void *message, long *result) override;
#endif
    void leaveEvent(QEvent *event) override;

private:
    void showJumpPopup();
    void submitJump();
    void observeTarget();
    void unobserveTarget();
    void ensureScreenConnected();
    bool isOverlayTargetReady() const;
    bool isPointInHotZone(const QPoint &globalPos) const;
    bool isPointInPager(const QPoint &globalPos) const;
    bool isPointInJumpPopup(const QPoint &globalPos) const;
    bool hasPagerFocus() const;
    bool isJumpPopupVisible() const;
    bool shouldStayVisible(const QPoint &globalPos) const;
    void reveal(bool fromPeek, int peekDurationMs = 0);
    void scheduleHide(int delayMs = 650);
    void startFade(double targetOpacity, int durationMs);
    void applyPlatformWindowStyle();
    void applyCaptureExclusion();

    bool floatingOverlay_ = false;
    bool overlayActive_ = false;
    bool appFilterInstalled_ = false;
    bool retired_ = false;
    bool excludeFromCapture_ = false;
    bool peekActive_ = false;
    bool pendingPeek_ = false;
    int pendingPeekDurationMs_ = 2000;
    bool hasInitializedPage_ = false;
    int bottomOffsetPx_ = 12;
    double targetOpacity_ = 0.0;
    uint32_t page_ = 0;
    uint32_t count_ = 1;
    QPointer<QWidget> anchorWidget_;
    QPointer<QWidget> ownerWindow_;
    QPointer<QWidget> jumpReturnFocus_;
    QPointer<QWindow> connectedScreenWindow_;
    std::vector<QPointer<QWidget>> observedAncestors_;
    QTimer *hideTimer_ = nullptr;
    QVariantAnimation *fadeAnim_ = nullptr;
    QToolButton *previous_ = nullptr;
    QToolButton *indicator_ = nullptr;
    QToolButton *next_ = nullptr;
    QWidget *jumpPopup_ = nullptr;
    QLineEdit *jumpInput_ = nullptr;
    QLabel *jumpRange_ = nullptr;
    QLabel *jumpError_ = nullptr;
};

} // namespace MeetingUI
