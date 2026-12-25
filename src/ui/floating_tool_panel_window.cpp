// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/floating_tool_panel_window.h"

#include "src/platform/share_overlay_support.h"
#include "src/platform/uia_window_cleanup.h"
#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QCloseEvent>
#include <QtGui/QGuiApplication>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QScreen>
#include <QtGui/QWindow>
#include <QtWidgets/QFrame>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {

namespace {

class ToolPanelGlassSurface final : public QFrame {
public:
    explicit ToolPanelGlassSurface(QWidget *parent = nullptr) : QFrame(parent) {
        Style::setSurfaceRole(*this, Style::SurfaceRole::Sidebar);
        setAttribute(Qt::WA_NoSystemBackground, true);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto gp = Style::resolveGlassPalette();
        QColor fill = AppTheme::color(AppTheme::ColorRole::Surface);
        fill.setAlpha(AppTheme::effectiveTheme() == AppTheme::Theme::Dark ? 242 : 248);
        Style::Primitives::drawGlassSurface(
            p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10.0,
            fill, AppTheme::color(AppTheme::ColorRole::Border), gp.highlightInner);
    }
};

} // namespace

FloatingToolPanelWindow::FloatingToolPanelWindow(QWidget *parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint) {
    setObjectName(QStringLiteral("floatingToolPanelWindow"));
    setAttribute(Qt::WA_TranslucentBackground);
    setMinimumSize(320, 420);
    resize(360, 500);
    AppTheme::markStyleMigrated(*this);
    Style::setSurfaceRole(*this, Style::SurfaceRole::ContentTransparent);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(6, 6, 6, 6);
    outer->setSpacing(0);

    _surface = new ToolPanelGlassSurface(this);
    _surface->setObjectName(QStringLiteral("floatingToolPanelSurface"));
    outer->addWidget(_surface);

    auto *root = new QVBoxLayout(_surface);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    _header = new QWidget(_surface);
    _header->setObjectName(QStringLiteral("floatingToolPanelHeader"));
    Style::setSurfaceRole(*_header, Style::SurfaceRole::HeaderBar);
    _header->setFixedHeight(36);
    auto *headerLayout = new QHBoxLayout(_header);
    headerLayout->setContentsMargins(12, 4, 8, 4);
    headerLayout->setSpacing(6);

    _titleLabel = new QLabel(_header);
    _titleLabel->setObjectName(QStringLiteral("floatingToolPanelTitle"));
    Style::setTypographyRole(*_titleLabel, Style::TypographyRole::Subtitle);
    headerLayout->addWidget(_titleLabel, 1);

    _restoreButton = new QToolButton(_header);
    _restoreButton->setObjectName(QStringLiteral("floatingToolPanelRestore"));
    Style::setControlRole(*_restoreButton, Style::ControlRole::IconButton);
    Style::setSizeVariant(*_restoreButton, Style::SizeVariant::Compact);
    _restoreButton->setFixedSize(26, 26);
    _restoreButton->setCursor(Qt::PointingHandCursor);
    _restoreButton->setToolTip(QCoreApplication::translate("MeetingUI", "Restore Main Window"));
    _restoreButton->setAccessibleName(_restoreButton->toolTip());
    connect(_restoreButton, &QToolButton::clicked, this, &FloatingToolPanelWindow::restoreMainWindowRequested);
    headerLayout->addWidget(_restoreButton);

    _closeButton = new QToolButton(_header);
    _closeButton->setObjectName(QStringLiteral("floatingToolPanelClose"));
    Style::setControlRole(*_closeButton, Style::ControlRole::IconButton);
    Style::setSizeVariant(*_closeButton, Style::SizeVariant::Compact);
    _closeButton->setFixedSize(26, 26);
    _closeButton->setCursor(Qt::PointingHandCursor);
    _closeButton->setToolTip(QCoreApplication::translate("MeetingUI", "Close"));
    _closeButton->setAccessibleName(_closeButton->toolTip());
    connect(_closeButton, &QToolButton::clicked, this, &FloatingToolPanelWindow::closeRequested);
    headerLayout->addWidget(_closeButton);

    root->addWidget(_header);

    auto *bodyHost = new QWidget(_surface);
    _bodyLayout = new QVBoxLayout(bodyHost);
    _bodyLayout->setContentsMargins(0, 0, 0, 0);
    _bodyLayout->setSpacing(0);
    root->addWidget(bodyHost, 1);

    AppTheme::observeChanges(*this, [this] { refreshTheme(); });
    refreshTheme();
}

FloatingToolPanelWindow::~FloatingToolPanelWindow() {
    takeHostedWidget();
    Platform::DisconnectUiaForWidgetTree(this);
    Platform::ScheduleUiaIdleCleanup();
}

void FloatingToolPanelWindow::setHostedWidget(QWidget *widget, const QString &title, QWidget *restoreParent) {
    if (_hostedWidget && _hostedWidget != widget) {
        takeHostedWidget();
    }
    if (_titleLabel) {
        _titleLabel->setText(title);
    }
    setWindowTitle(title);

    if (!widget || !_bodyLayout) return;
    _restoreParent = restoreParent;
    if (_hostedWidget != widget) {
        _hostedWidget = widget;
        widget->setParent(_surface);
        _bodyLayout->addWidget(widget);
    }
    widget->show();
    if (width() < std::max(320, widget->minimumWidth() + 12)) {
        resize(std::clamp(widget->minimumWidth() + 16, 320, 560), height());
    }
}

QWidget *FloatingToolPanelWindow::takeHostedWidget() {
    QWidget *taken = _hostedWidget;
    if (!taken) {
        _restoreParent = nullptr;
        return nullptr;
    }
    if (_bodyLayout) {
        _bodyLayout->removeWidget(taken);
    }
    taken->hide();
    if (_restoreParent) {
        taken->setParent(_restoreParent);
    }
    _hostedWidget = nullptr;
    _restoreParent = nullptr;
    return taken;
}

void FloatingToolPanelWindow::setExcludeFromCapture(bool exclude) {
    _excludeFromCapture = exclude;
    if (internalWinId() != 0 || isVisible()) {
        Platform::SetWindowExcludeFromCapture(winId(), _excludeFromCapture);
    }
}

void FloatingToolPanelWindow::positionNear(const QRect &anchorRect, QScreen *screen) {
    if (_hasPlacedOnce) return;
    QScreen *target = screen
        ? screen
        : (anchorRect.isValid() ? QGuiApplication::screenAt(anchorRect.center()) : QGuiApplication::primaryScreen());
    if (!target) return;
    const QRect area = target->availableGeometry();
    const int x = anchorRect.isValid()
        ? std::clamp(anchorRect.right() - width(), area.left(), std::max(area.left(), area.right() - width() + 1))
        : std::max(area.left(), area.right() - width() - 16);
    const int y = anchorRect.isValid()
        ? std::clamp(anchorRect.bottom() + 8, area.top(), std::max(area.top(), area.bottom() - height() + 1))
        : (area.top() + 56);
    move(x, y);
    _hasPlacedOnce = true;
}

void FloatingToolPanelWindow::refreshTheme() {
    if (_surface) {
        _surface->update();
    }
    if (_restoreButton) {
        _restoreButton->setIcon(AppTheme::icon(AppTheme::Icon::RestoreWindow));
    }
    if (_closeButton) {
        _closeButton->setIcon(AppTheme::icon(AppTheme::Icon::Close));
    }
}

void FloatingToolPanelWindow::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    Platform::ApplyFloatingOverlayWindowStyle(winId(), /*noActivate=*/false, /*topMost=*/true);
    Platform::SetWindowExcludeFromCapture(winId(), _excludeFromCapture);
}

void FloatingToolPanelWindow::mousePressEvent(QMouseEvent *event) {
    if (event && event->button() == Qt::LeftButton && _header && _header->geometry().contains(event->pos())) {
        _dragging = true;
        _dragStartGlobal = event->globalPos();
        _dragStartPos = pos();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void FloatingToolPanelWindow::mouseMoveEvent(QMouseEvent *event) {
    if (_dragging && event) {
        _hasPlacedOnce = true;
        if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"), Qt::CaseInsensitive)) {
            if (QWindow *win = windowHandle(); win && win->startSystemMove()) {
                _dragging = false;
                event->accept();
                return;
            }
        }
        move(_dragStartPos + (event->globalPos() - _dragStartGlobal));
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void FloatingToolPanelWindow::mouseReleaseEvent(QMouseEvent *event) {
    if (_dragging && event && event->button() == Qt::LeftButton) {
        _dragging = false;
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void FloatingToolPanelWindow::closeEvent(QCloseEvent *event) {
    event->ignore();
    emit closeRequested();
}

} // namespace MeetingUI
