// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/floating_live_caption_window.h"

#include "src/platform/share_overlay_support.h"
#include "src/platform/uia_window_cleanup.h"
#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPalette>
#include <QtGui/QScreen>
#include <QtGui/QShowEvent>
#include <QtGui/QWindow>
#include <QtWidgets/QFrame>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QToolButton>

#include <algorithm>

namespace MeetingUI {

namespace {

class LiveCaptionGlassSurface final : public QFrame {
public:
    explicit LiveCaptionGlassSurface(QWidget *parent = nullptr) : QFrame(parent) {
        Style::setSurfaceRole(*this, Style::SurfaceRole::Popup);
        setAttribute(Qt::WA_NoSystemBackground, true);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto gp = Style::resolveGlassPalette();
        QColor fill = AppTheme::color(AppTheme::ColorRole::Surface);
        fill.setAlpha(AppTheme::effectiveTheme() == AppTheme::Theme::Dark ? 228 : 242);
        Style::Primitives::drawGlassSurface(
            p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10.0,
            fill, gp.border, gp.highlightInner);
    }
};

} // namespace

FloatingLiveCaptionWindow::FloatingLiveCaptionWindow(QWidget *parent)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus) {
    setObjectName(QStringLiteral("floatingLiveCaptionWindow"));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    AppTheme::markStyleMigrated(*this);
    Style::setSurfaceRole(*this, Style::SurfaceRole::ContentTransparent);

    auto *outer = new QHBoxLayout(this);
    outer->setContentsMargins(6, 4, 6, 4);
    outer->setSpacing(0);

    _surface = new LiveCaptionGlassSurface(this);
    _surface->setObjectName(QStringLiteral("floatingLiveCaptionSurface"));
    outer->addWidget(_surface);

    auto *row = new QHBoxLayout(_surface);
    row->setContentsMargins(14, 8, 10, 8);
    row->setSpacing(8);

    _textLabel = new QLabel(_surface);
    _textLabel->setObjectName(QStringLiteral("floatingLiveCaptionLabel"));
    Style::setTypographyRole(*_textLabel, Style::TypographyRole::Body);
    _textLabel->setAlignment(Qt::AlignCenter);
    _textLabel->setTextFormat(Qt::PlainText);
    _textLabel->setWordWrap(false);
    row->addWidget(_textLabel, 1);

    _closeButton = new QToolButton(_surface);
    _closeButton->setObjectName(QStringLiteral("floatingLiveCaptionClose"));
    Style::setControlRole(*_closeButton, Style::ControlRole::IconButton);
    Style::setSizeVariant(*_closeButton, Style::SizeVariant::Compact);
    _closeButton->setFixedSize(22, 22);
    _closeButton->setFocusPolicy(Qt::NoFocus);
    _closeButton->setCursor(Qt::PointingHandCursor);
    refreshUiText();
    connect(_closeButton, &QToolButton::clicked, this, &FloatingLiveCaptionWindow::hideRequested);
    row->addWidget(_closeButton);

    const auto syncTheme = [this] {
        if (_textLabel) {
            QPalette pal = _textLabel->palette();
            pal.setColor(QPalette::WindowText, AppTheme::color(AppTheme::ColorRole::Text));
            _textLabel->setPalette(pal);
        }
        if (_closeButton) {
            _closeButton->setIcon(AppTheme::icon(AppTheme::Icon::Close, AppTheme::ColorRole::TextSecondary));
        }
        if (_surface) _surface->update();
    };
    AppTheme::observeChanges(*this, syncTheme);
    syncTheme();
}

FloatingLiveCaptionWindow::~FloatingLiveCaptionWindow() {
    Platform::DisconnectUiaForWidgetTree(this);
    Platform::ScheduleUiaIdleCleanup();
}

void FloatingLiveCaptionWindow::setCaption(const QString &primary, const QString &secondary) {
    _primary = primary.trimmed();
    _secondary = secondary.trimmed();
    if (_primary.isEmpty()) {
        clearCaption();
        return;
    }

    QScreen *screen = _targetScreen ? _targetScreen.data() : QGuiApplication::primaryScreen();
    const int maxBarW = screen ? std::clamp(screen->availableGeometry().width() - 80, 320, 760) : 640;
    const int maxTextW = std::max(180, maxBarW - 64);

    if (_textLabel) {
        const QFontMetrics fm(_textLabel->font());
        if (_secondary.isEmpty()) {
            _textLabel->setText(fm.elidedText(_primary, Qt::ElideLeft, maxTextW));
            _textLabel->setAccessibleName(_primary);
        } else {
            const QString line1 = fm.elidedText(_primary, Qt::ElideLeft, maxTextW);
            const QString line2 = fm.elidedText(_secondary, Qt::ElideLeft, maxTextW);
            _textLabel->setText(line1 + QLatin1Char('\n') + line2);
            _textLabel->setAccessibleName(_primary + QLatin1Char(' ') + _secondary);
        }
    }
    setMaximumWidth(maxBarW);
    adjustSize();
    repositionOnScreen();
}

void FloatingLiveCaptionWindow::clearCaption() {
    _primary.clear();
    _secondary.clear();
    if (_textLabel) _textLabel->clear();
    hide();
}

void FloatingLiveCaptionWindow::setTargetScreen(QScreen *screen) {
    if (_targetScreen == screen) return;
    _targetScreen = screen;
    if (!_customPosition && isVisible()) {
        repositionOnScreen();
    }
}

void FloatingLiveCaptionWindow::setExcludeFromCapture(bool exclude) {
    _excludeFromCapture = exclude;
    if (internalWinId() != 0 || isVisible()) {
        Platform::SetWindowExcludeFromCapture(winId(), _excludeFromCapture);
    }
}

void FloatingLiveCaptionWindow::repositionOnScreen() {
    QScreen *screen = _targetScreen ? _targetScreen.data() : QGuiApplication::primaryScreen();
    if (!screen) return;
    const QRect area = screen->availableGeometry();
    if (_customPosition) {
        move(std::clamp(x(), area.left(), std::max(area.left(), area.right() - width() + 1)),
             std::clamp(y(), area.top(), std::max(area.top(), area.bottom() - height() + 1)));
        return;
    }
    const int xPos = area.left() + (area.width() - width()) / 2;
    const int yPos = std::max(area.top() + 16, area.bottom() - height() - 28);
    move(xPos, yPos);
}

void FloatingLiveCaptionWindow::refreshUiText() {
    const QString windowName = QCoreApplication::translate("MeetingUI", "Live Translation");
    if (accessibleName() != windowName) {
        setAccessibleName(windowName);
    }
    if (_closeButton) {
        const QString hideTip = QCoreApplication::translate("MeetingUI", "Hide");
        if (_closeButton->toolTip() != hideTip) {
            _closeButton->setToolTip(hideTip);
        }
        if (_closeButton->accessibleName() != _closeButton->toolTip()) {
            _closeButton->setAccessibleName(_closeButton->toolTip());
        }
    }
}

void FloatingLiveCaptionWindow::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    Platform::ApplyFloatingOverlayWindowStyle(winId(), /*noActivate=*/true, /*topMost=*/true);
    Platform::SetWindowExcludeFromCapture(winId(), _excludeFromCapture);
    repositionOnScreen();
    if (event && !event->spontaneous()) {
        AppTheme::startWindowFadeIn(*this, 140);
    }
}

void FloatingLiveCaptionWindow::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event && event->type() == QEvent::LanguageChange) {
        refreshUiText();
    }
}

void FloatingLiveCaptionWindow::mousePressEvent(QMouseEvent *event) {
    if (event && event->button() == Qt::LeftButton) {
        _dragging = true;
        _dragStartGlobal = event->globalPos();
        _dragStartPos = pos();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void FloatingLiveCaptionWindow::mouseMoveEvent(QMouseEvent *event) {
    if (_dragging && event) {
        const QPoint delta = event->globalPos() - _dragStartGlobal;
        if (delta.manhattanLength() > 4) {
            _customPosition = true;
            if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"), Qt::CaseInsensitive)) {
                if (QWindow *win = windowHandle(); win && win->startSystemMove()) {
                    _dragging = false;
                    event->accept();
                    return;
                }
            }
            move(_dragStartPos + delta);
        }
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void FloatingLiveCaptionWindow::mouseReleaseEvent(QMouseEvent *event) {
    if (_dragging && event && event->button() == Qt::LeftButton) {
        _dragging = false;
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

} // namespace MeetingUI
