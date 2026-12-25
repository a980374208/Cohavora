// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "whiteboard_canvas.h"
#include "src/media/screen_binding.h"

#include <QtCore/QPoint>
#include <QtCore/QPointer>
#include <QtWidgets/QWidget>

#include <array>

class QAbstractButton;
class QFrame;
class QLabel;
class QPushButton;
class QScreen;

namespace MeetingUI {
class InkColorPicker;
class AnnotationOverlayWindow final : public QWidget {
    Q_OBJECT
public:
    explicit AnnotationOverlayWindow(livekit::ScreenBinding binding,
                                     bool showWindows = true);
    ~AnnotationOverlayWindow() override;

    const livekit::ScreenBinding &binding() const { return binding_; }
    WhiteboardCanvas *canvas() const { return canvas_; }
    bool desktopMode() const { return desktopMode_; }
    bool interactionEnabled() const { return interactionEnabled_; }
    QWidget *toolbar() const { return toolbar_; }

    void setDesktopMode(bool desktopMode);
    void setTopBarOffset(int yOffset);
    void setInteractionEnabled(bool enabled);
    void closeOverlay();

signals:
    void closeRequested();
    void bindingInvalidated();

protected:
    bool event(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;
#else
    bool nativeEvent(const QByteArray &eventType, void *message, long *result) override;
#endif

private:
    QScreen *resolveScreen() const;
    void createToolbar(QScreen *screen, bool showWindows);
    void positionToolbar(QScreen *screen);
    void toggleToolbarCollapsed();
    void updateToolbarIcons();
    void invalidateBinding();
    void exportLayer();
    void dismissToolbarPopups();
    void updateToolbarState();

    livekit::ScreenBinding binding_;
    livekit::whiteboard::Document document_;
    WhiteboardCanvas *canvas_ = nullptr;
    QWidget *toolbar_ = nullptr;
    QFrame *toolbarCapsule_ = nullptr;
    QLabel *dragHandle_ = nullptr;
    QWidget *toolbarControls_ = nullptr;
    InkColorPicker *colors_ = nullptr;
    QPushButton *drawMode_ = nullptr;
    QPushButton *undo_ = nullptr;
    QPushButton *redo_ = nullptr;
    QPushButton *clear_ = nullptr;
    QPushButton *export_ = nullptr;
    QPushButton *collapse_ = nullptr;
    QPushButton *close_ = nullptr;
    std::array<QPushButton *, 9> toolButtons_{};
    QLabel *status_ = nullptr;
    QPointer<QScreen> screen_;
    int topBarOffset_ = 12;
    bool desktopMode_ = false;
    bool desktopModePending_ = false;
    bool interactionEnabled_ = true;
    bool invalidated_ = false;
    bool toolbarCollapsed_ = false;
    bool toolbarUserPositioned_ = false;
    bool toolbarDragging_ = false;
    QPoint toolbarDragStartGlobal_;
    QPoint toolbarDragStartPos_;
};
}
