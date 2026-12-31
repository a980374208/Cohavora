// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "annotation_overlay_window.h"
#include "ink_color_picker.h"

#include "src/platform/annotation_window_support.h"
#include "src/platform/uia_window_cleanup.h"
#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QSaveFile>
#include <QtCore/QSignalBlocker>
#include <QtCore/QUuid>
#include <QtGui/QGuiApplication>
#include <QtGui/QContextMenuEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QResizeEvent>
#include <QtGui/QScreen>
#include <QtGui/QWindow>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QApplication>
#include <QtWidgets/QButtonGroup>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFrame>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace MeetingUI {
namespace wb = livekit::whiteboard;
namespace {
constexpr std::array<AppTheme::Icon, 9> AnnotationToolIcons{
    AppTheme::Icon::WbPen,
    AppTheme::Icon::WbHighlighter,
    AppTheme::Icon::WbLine,
    AppTheme::Icon::WbRectangle,
    AppTheme::Icon::WbEllipse,
    AppTheme::Icon::WbArrow,
    AppTheme::Icon::WbText,
    AppTheme::Icon::WbEraser,
    AppTheme::Icon::WbLaser,
};

QString normalizedDisplayName(QString name) {
    name = name.trimmed().toUpper();
    if (name.startsWith(QStringLiteral("\\\\.\\"))) name.remove(0, 4);
    return name;
}

class AnnotationCapsuleFrame final : public QFrame {
public:
    explicit AnnotationCapsuleFrame(QWidget *parent = nullptr) : QFrame(parent) {
        Style::setSurfaceRole(*this, Style::SurfaceRole::Toolbar);
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto gp = Style::resolveGlassPalette();
        Style::Primitives::drawGlassSurface(
            p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10.0,
            gp.toolbar, gp.border, gp.highlightInner);
    }
};

class AnnotationDividerLine final : public QFrame {
public:
    explicit AnnotationDividerLine(QWidget *parent = nullptr) : QFrame(parent) {}
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), AppTheme::color(AppTheme::ColorRole::Border));
    }
};

QFrame *toolbarDivider(QWidget *parent) {
    auto *line = new AnnotationDividerLine(parent);
    line->setProperty("wbDivider", true);
    line->setFixedSize(1, 18);
    return line;
}

QPushButton *toolButton(QHBoxLayout *layout, const QString &tooltip, const char *name, QWidget *parent) {
    auto *button = new QPushButton(parent);
    button->setObjectName(QString::fromLatin1(name));
    button->setProperty("wbIconBtn", true);
    Style::setControlRole(*button, Style::ControlRole::IconButton);
    Style::setSizeVariant(*button, Style::SizeVariant::Compact);
    button->setFixedSize(28, 28);
    button->setIconSize({15, 15});
    button->setCursor(Qt::PointingHandCursor);
    button->setToolTip(tooltip);
    button->setAccessibleName(tooltip);
    layout->addWidget(button);
    return button;
}
}

AnnotationOverlayWindow::AnnotationOverlayWindow(
        livekit::ScreenBinding binding, bool showWindows)
    : QWidget(nullptr, Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint)
    , binding_(std::move(binding))
    , document_("annotation-" + binding_.share_session_id, "local",
                binding_.canonical_width, binding_.canonical_height) {
    setObjectName(QStringLiteral("annotationOverlayWindow"));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);

    screen_ = resolveScreen();
    if (!screen_) throw std::invalid_argument("annotation screen binding is unavailable");
    createWinId();
    if (windowHandle()) windowHandle()->setScreen(screen_);
    setGeometry(screen_->geometry());

    canvas_ = new WhiteboardCanvas(document_, this);
    canvas_->setOverlayMode(true);
    canvas_->installEventFilter(this);
    canvas_->setGeometry(rect());

    createToolbar(screen_, showWindows);
    const auto invalidate = [this] { invalidateBinding(); };
    connect(screen_, &QScreen::geometryChanged, this, invalidate);
    connect(screen_, &QScreen::logicalDotsPerInchChanged, this, invalidate);
    connect(screen_, &QScreen::orientationChanged, this, invalidate);
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, [this](QScreen *removed) {
        if (removed == screen_) invalidateBinding();
    });

    if (showWindows) {
        show();
        raise();
        toolbar_->show();
        toolbar_->raise();
    }
    setDesktopMode(false);
}

AnnotationOverlayWindow::~AnnotationOverlayWindow() {
    dismissToolbarPopups();
    MeetingUI::Platform::DisconnectUiaForWidgetTree(this);
    canvas_->cancelInput();
    if (toolbar_) {
        MeetingUI::Platform::DisconnectUiaForWidgetTree(toolbar_);
        toolbar_->hide();
        delete toolbar_;
        toolbar_ = nullptr;
    }
    MeetingUI::Platform::ScheduleUiaIdleCleanup();
}

QScreen *AnnotationOverlayWindow::resolveScreen() const {
    QScreen *result = nullptr;
    const auto wanted = normalizedDisplayName(QString::fromStdString(binding_.display_name));
    for (auto *candidate : QGuiApplication::screens()) {
        if (normalizedDisplayName(candidate->name()) != wanted) continue;
        if (result) return nullptr;
        result = candidate;
    }
    if (!result || binding_.physical_width <= 0 || binding_.physical_height <= 0) return nullptr;
    const auto geometry = result->geometry();
    if (geometry.width() <= 0 || geometry.height() <= 0) return nullptr;
    const double physicalRatio = static_cast<double>(binding_.physical_width) /
        binding_.physical_height;
    const double logicalRatio = static_cast<double>(geometry.width()) / geometry.height();
    return std::abs(physicalRatio - logicalRatio) <= 0.02 ? result : nullptr;
}

void AnnotationOverlayWindow::createToolbar(QScreen *screen, bool showWindows) {
    // Keep the controls in the overlay's native owner chain. Independent
    // TOPMOST windows can be reordered behind the full-screen input surface.
    toolbar_ = new QWidget(this,
        Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint);
    toolbar_->setObjectName(QStringLiteral("annotationToolbar"));
    toolbar_->setAttribute(Qt::WA_TranslucentBackground);
    toolbar_->setAttribute(Qt::WA_NoSystemBackground);

    auto *outer = new QHBoxLayout(toolbar_);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    toolbarCapsule_ = new AnnotationCapsuleFrame(toolbar_);
    toolbarCapsule_->setObjectName(QStringLiteral("annotationToolbarCapsule"));
    toolbarCapsule_->setProperty("wbCapsule", true);
    outer->addWidget(toolbarCapsule_);

    auto *row = new QHBoxLayout(toolbarCapsule_);
    row->setContentsMargins(8, 5, 8, 5);
    row->setSpacing(3);

    dragHandle_ = new QLabel(toolbarCapsule_);
    dragHandle_->setObjectName(QStringLiteral("annotationDragHandle"));
    dragHandle_->setFixedSize(14, 24);
    dragHandle_->setAlignment(Qt::AlignCenter);
    dragHandle_->setCursor(Qt::SizeAllCursor);
    dragHandle_->setToolTip(tr("Drag to move"));
    row->addWidget(dragHandle_);

    drawMode_ = toolButton(row, tr("Draw"), "annotationDrawMode", toolbarCapsule_);
    drawMode_->setCheckable(true);
    drawMode_->setChecked(true);
    drawMode_->setToolTip(tr("Switch between drawing and operating the shared desktop. Right-click the annotation canvas or press Esc to enter desktop mode."));
    connect(drawMode_, &QPushButton::toggled, this,
            [this](bool checked) { setDesktopMode(!checked); });

    toolbarControls_ = new QWidget(toolbarCapsule_);
    auto *controls = new QHBoxLayout(toolbarControls_);
    controls->setContentsMargins(0, 0, 0, 0);
    controls->setSpacing(3);

    controls->addWidget(toolbarDivider(toolbarControls_));

    const QStringList names{tr("Pen"), tr("Highlighter"), tr("Line"), tr("Rectangle"),
        tr("Ellipse"), tr("Arrow"), tr("Text"), tr("Eraser"), tr("Laser")};
    auto *group = new QButtonGroup(toolbar_);
    for (int index = 0; index < names.size(); ++index) {
        auto *button = toolButton(controls, names[index], "annotationTool", toolbarControls_);
        button->setCheckable(true);
        button->setChecked(index == 0);
        button->setProperty("toolId", index);
        group->addButton(button, index);
        toolButtons_[index] = button;
        connect(button, &QPushButton::clicked, this, [this, index] {
            canvas_->setTool(static_cast<WhiteboardCanvas::Tool>(index));
            setDesktopMode(false);
        });
    }

    controls->addWidget(toolbarDivider(toolbarControls_));

    colors_ = new InkColorPicker(QStringLiteral("annotationInkColor"), canvas_->inkColor(), toolbarControls_);
    controls->addWidget(colors_);
    connect(colors_, &InkColorPicker::colorSelected, canvas_, &WhiteboardCanvas::setInkColor);

    controls->addWidget(toolbarDivider(toolbarControls_));

    auto *width = new QSpinBox(toolbarControls_);
    Style::setSurfaceRole(*width, Style::SurfaceRole::InputField);
    Style::setSizeVariant(*width, Style::SizeVariant::Compact);
    width->setRange(1, 32);
    width->setValue(4);
    width->setFixedWidth(54);
    width->setSuffix(QStringLiteral("px"));
    width->setToolTip(tr("Ink width"));
    width->setAccessibleName(tr("Ink width"));
    controls->addWidget(width);
    connect(width, qOverload<int>(&QSpinBox::valueChanged), canvas_, &WhiteboardCanvas::setInkWidth);

    auto *font = new QSpinBox(toolbarControls_);
    Style::setSurfaceRole(*font, Style::SurfaceRole::InputField);
    Style::setSizeVariant(*font, Style::SizeVariant::Compact);
    font->setRange(8, 96);
    font->setValue(28);
    font->setFixedWidth(56);
    font->setSuffix(QStringLiteral("pt"));
    font->setToolTip(tr("Text size"));
    font->setAccessibleName(tr("Text size"));
    controls->addWidget(font);
    connect(font, qOverload<int>(&QSpinBox::valueChanged), canvas_, &WhiteboardCanvas::setTextSize);

    controls->addWidget(toolbarDivider(toolbarControls_));

    undo_ = toolButton(controls, tr("Undo"), "annotationUndo", toolbarControls_);
    redo_ = toolButton(controls, tr("Redo"), "annotationRedo", toolbarControls_);
    clear_ = toolButton(controls, tr("Clear"), "annotationClear", toolbarControls_);
    clear_->setProperty("wbDangerBtn", true);
    Style::setSemanticState(*clear_, Style::SemanticState::Danger);
    connect(undo_, &QPushButton::clicked, this, [this] { canvas_->execute(wb::CommandKind::Undo); });
    connect(redo_, &QPushButton::clicked, this, [this] { canvas_->execute(wb::CommandKind::Redo); });
    connect(clear_, &QPushButton::clicked, this, [this] {
        if (toolbar_) {
            if (auto *existing = toolbar_->findChild<QMessageBox *>(QStringLiteral("annotationClearConfirm"))) {
                existing->raise();
                existing->activateWindow();
                return;
            }
        }
        auto *box = new QMessageBox(QMessageBox::Question, tr("Clear annotations"),
            tr("Remove all annotations from the shared screen?"),
            QMessageBox::Yes | QMessageBox::Cancel, toolbar_);
        box->setObjectName(QStringLiteral("annotationClearConfirm"));
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setWindowModality(Qt::WindowModal);
        box->setDefaultButton(QMessageBox::Cancel);
        box->setMinimumSize(460, 180);
        AppTheme::setTone(*box, AppTheme::Tone::Light);
        QPointer<AnnotationOverlayWindow> self(this);
        connect(box, &QMessageBox::finished, this, [self](int result) {
            if (self && result == QMessageBox::Yes && self->canvas_) {
                self->canvas_->execute(wb::CommandKind::Clear);
            }
        });
        box->open();
    });

    export_ = toolButton(controls, tr("Export layer"), "annotationExport", toolbarControls_);
    connect(export_, &QPushButton::clicked, this, &AnnotationOverlayWindow::exportLayer);

    row->addWidget(toolbarControls_);

    status_ = new QLabel(toolbarCapsule_);
    status_->setObjectName(QStringLiteral("annotationStatus"));
    Style::setTypographyRole(*status_, Style::TypographyRole::Caption);
    Style::setSemanticState(*status_, Style::SemanticState::Muted);
    row->addWidget(status_);

    collapse_ = toolButton(row, tr("Collapse toolbar"), "annotationCollapse", toolbarCapsule_);
    connect(collapse_, &QPushButton::clicked, this, &AnnotationOverlayWindow::toggleToolbarCollapsed);

    close_ = toolButton(row, tr("Close annotations"), "annotationClose", toolbarCapsule_);
    close_->setProperty("wbDangerBtn", true);
    Style::setSemanticState(*close_, Style::SemanticState::Danger);
    connect(close_, &QPushButton::clicked, this, [this] {
        closeOverlay();
        emit closeRequested();
    });

    toolbar_->installEventFilter(this);
    toolbarCapsule_->installEventFilter(this);
    dragHandle_->installEventFilter(this);

    AppTheme::setTone(*toolbar_, AppTheme::Tone::Light);
    AppTheme::styleChoiceControls(*toolbar_, AppTheme::Tone::Light);
    updateToolbarIcons();
    AppTheme::observeChanges(*toolbar_, [this] {
        updateToolbarIcons();
        positionToolbar(screen_ ? screen_.data() : resolveScreen());
    });
    updateToolbarState();
    positionToolbar(screen);
    if (!showWindows) toolbar_->hide();
}

void AnnotationOverlayWindow::positionToolbar(QScreen *screen) {
    if (!toolbar_ || !screen) return;
    const auto target = screen->geometry();
    toolbar_->ensurePolished();
    if (auto *layout = toolbar_->layout()) layout->activate();
    const auto preferred = toolbar_->layout()->sizeHint();
    const int width = std::min(preferred.width(), std::max(240, target.width() - 24));
    const int height = preferred.height();
    if (toolbarUserPositioned_) {
        const int clampedX = std::clamp(toolbar_->x(), target.left() + 6,
            std::max(target.left() + 6, target.right() - width - 5));
        const int clampedY = std::clamp(toolbar_->y(), target.top() + 6,
            std::max(target.top() + 6, target.bottom() - height - 5));
        toolbar_->setGeometry(clampedX, clampedY, width, height);
    } else {
        toolbar_->setGeometry(target.left() + (target.width() - width) / 2,
            target.top() + topBarOffset_, width, height);
    }
}

void AnnotationOverlayWindow::toggleToolbarCollapsed() {
    toolbarCollapsed_ = !toolbarCollapsed_;
    if (toolbarControls_) toolbarControls_->setVisible(!toolbarCollapsed_);
    if (colors_ && toolbarCollapsed_) colors_->closePalette();
    if (collapse_) {
        const auto tip = toolbarCollapsed_ ? tr("Expand toolbar") : tr("Collapse toolbar");
        collapse_->setToolTip(tip);
        collapse_->setAccessibleName(tip);
        collapse_->setIcon(AppTheme::icon(toolbarCollapsed_ ? AppTheme::Icon::Expand : AppTheme::Icon::Collapse));
    }
    positionToolbar(screen_ ? screen_.data() : resolveScreen());
}

void AnnotationOverlayWindow::updateToolbarIcons() {
    if (dragHandle_) dragHandle_->setPixmap(AppTheme::icon(AppTheme::Icon::WbDragHandle).pixmap(14, 16));
    if (drawMode_) {
        drawMode_->setIcon(AppTheme::icon(
            desktopMode_ ? AppTheme::Icon::WbCursor : AppTheme::Icon::Annotate));
    }
    for (int i = 0; i < static_cast<int>(toolButtons_.size()); ++i) {
        if (toolButtons_[i]) toolButtons_[i]->setIcon(AppTheme::icon(AnnotationToolIcons[i]));
    }
    if (undo_) undo_->setIcon(AppTheme::icon(AppTheme::Icon::WbUndo));
    if (redo_) redo_->setIcon(AppTheme::icon(AppTheme::Icon::WbRedo));
    if (clear_) clear_->setIcon(AppTheme::icon(AppTheme::Icon::Trash));
    if (export_) export_->setIcon(AppTheme::icon(AppTheme::Icon::WbExport));
    if (collapse_) {
        collapse_->setIcon(AppTheme::icon(toolbarCollapsed_ ? AppTheme::Icon::Expand : AppTheme::Icon::Collapse));
    }
    if (close_) close_->setIcon(AppTheme::icon(AppTheme::Icon::Close));
}

void AnnotationOverlayWindow::setTopBarOffset(int yOffset) {
    const int normalized = std::max(12, yOffset);
    if (topBarOffset_ == normalized) return;
    topBarOffset_ = normalized;
    positionToolbar(resolveScreen());
}

void AnnotationOverlayWindow::setDesktopMode(bool desktopMode) {
    if (colors_) colors_->closePalette();
    desktopModePending_ = false;
    desktopMode_ = desktopMode || !interactionEnabled_;
    canvas_->cancelInput();
    // Desktop mode controls native pointer routing, not the authorization of
    // toolbar commands such as undo, redo and clear.
    canvas_->setEditingEnabled(interactionEnabled_);
    canvas_->setOverlayInputSurface(interactionEnabled_ && !desktopMode_);
    Platform::ApplyAnnotationWindowMode(winId(), desktopMode_);
    if (drawMode_) {
        const QSignalBlocker blocker(drawMode_);
        drawMode_->setChecked(!desktopMode_ && interactionEnabled_);
    }
    updateToolbarState();
    if (!desktopMode_) canvas_->setFocus(Qt::OtherFocusReason);
    if (toolbar_ && toolbar_->isVisible()) toolbar_->raise();
}

void AnnotationOverlayWindow::setInteractionEnabled(bool enabled) {
    if (invalidated_ && enabled) return;
    if (interactionEnabled_ == enabled) return;
    interactionEnabled_ = enabled;
    setDesktopMode(!enabled || desktopMode_);
    updateToolbarState();
}

void AnnotationOverlayWindow::updateToolbarState() {
    if (!toolbar_) return;
    colors_->setEnabled(interactionEnabled_);
    for (auto *button : toolbar_->findChildren<QAbstractButton *>()) {
        if (button == close_ || button == export_ || button == collapse_) continue;
        if (colors_ && colors_->isAncestorOf(button)) continue;
        button->setEnabled(interactionEnabled_);
    }
    for (auto *spin : toolbar_->findChildren<QSpinBox *>()) spin->setEnabled(interactionEnabled_);
    if (status_) status_->setText(interactionEnabled_
        ? (desktopMode_ ? tr("Desktop mode") : tr("Drawing on shared screen"))
        : tr("Paused while reconnecting"));
    if (drawMode_) {
        drawMode_->setIcon(AppTheme::icon(
            desktopMode_ ? AppTheme::Icon::WbCursor : AppTheme::Icon::Annotate));
    }
    positionToolbar(screen_ ? screen_.data() : resolveScreen());
}

void AnnotationOverlayWindow::dismissToolbarPopups() {
    if (colors_) colors_->closePalette();
    const auto dismissFor = [](QWidget *root) {
        if (!root) return;
        const auto menus = root->findChildren<QMenu *>();
        for (QMenu *menu : menus) {
            if (menu && menu->isVisible()) menu->close();
        }
        const auto dialogs = root->findChildren<QDialog *>();
        for (QDialog *dlg : dialogs) {
            if (dlg && (dlg->isVisible() || dlg->isModal())) dlg->reject();
        }
    };
    dismissFor(toolbar_);
    dismissFor(this);
}

void AnnotationOverlayWindow::closeOverlay() {
    dismissToolbarPopups();
    canvas_->cancelInput();
    setDesktopMode(true);
    hide();
    if (toolbar_) toolbar_->hide();
}

void AnnotationOverlayWindow::invalidateBinding() {
    if (invalidated_) return;
    invalidated_ = true;
    setInteractionEnabled(false);
    closeOverlay();
    emit bindingInvalidated();
}

void AnnotationOverlayWindow::exportLayer() {
    canvas_->cancelInput();
    if (toolbar_) {
        if (auto *existing = toolbar_->findChild<QFileDialog *>(QStringLiteral("annotationExportDialog"))) {
            existing->raise();
            existing->activateWindow();
            return;
        }
    }
    auto *dialog = new QFileDialog(toolbar_, tr("Export annotation layer"));
    dialog->setObjectName(QStringLiteral("annotationExportDialog"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowModality(Qt::WindowModal);
    dialog->setOption(QFileDialog::DontUseNativeDialog);
    dialog->setAcceptMode(QFileDialog::AcceptSave);
    dialog->setNameFilter(tr("PNG image (*.png)"));
    dialog->setDefaultSuffix(QStringLiteral("png"));
    AppTheme::setTone(*dialog, AppTheme::Tone::Light);
    AppTheme::styleChoiceControls(*dialog, AppTheme::Tone::Light);
    QPointer<AnnotationOverlayWindow> self(this);
    QPointer<QFileDialog> dlgGuard(dialog);
    connect(dialog, &QDialog::finished, this, [self, dlgGuard](int result) {
        if (!self || !self->canvas_ || !dlgGuard || result != QDialog::Accepted) return;
        const QStringList files = dlgGuard->selectedFiles();
        if (files.isEmpty()) return;
        QSaveFile output(files.front());
        const auto image = self->canvas_->exportImage();
        if (!output.open(QIODevice::WriteOnly) || !image.save(&output, "PNG") || !output.commit()) {
            auto *warn = new QMessageBox(QMessageBox::Warning,
                self->tr("Export annotation layer"),
                self->tr("Unable to export the annotation layer."),
                QMessageBox::Ok,
                self->toolbar_ ? self->toolbar_ : self.data());
            warn->setAttribute(Qt::WA_DeleteOnClose);
            warn->setWindowModality(Qt::WindowModal);
            AppTheme::setTone(*warn, AppTheme::Tone::Light);
            warn->open();
        }
    });
    dialog->open();
}

void AnnotationOverlayWindow::resizeEvent(QResizeEvent *event) {
    canvas_->setGeometry(rect());
    QWidget::resizeEvent(event);
}

void AnnotationOverlayWindow::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        setDesktopMode(true);
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

bool AnnotationOverlayWindow::event(QEvent *event) {
    if (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Hide)
        desktopModePending_ = false;
    return QWidget::event(event);
}

bool AnnotationOverlayWindow::eventFilter(QObject *watched, QEvent *event) {
    if (toolbar_ && (watched == toolbar_ || watched == toolbarCapsule_ || watched == dragHandle_)) {
        const auto type = event->type();
        if (type == QEvent::Hide || type == QEvent::WindowDeactivate) {
            toolbarDragging_ = false;
        } else if (type == QEvent::MouseButtonPress) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::LeftButton) {
                QWidget *hit = toolbar_->childAt(toolbar_->mapFromGlobal(mouse->globalPos()));
                bool interactive = false;
                for (QWidget *cur = hit; cur && cur != toolbar_; cur = cur->parentWidget()) {
                    if (qobject_cast<QAbstractButton *>(cur) ||
                        qobject_cast<QSpinBox *>(cur) ||
                        qobject_cast<QAbstractItemView *>(cur)) {
                        interactive = true;
                        break;
                    }
                }
                if (!interactive) {
                    toolbarDragging_ = true;
                    toolbarDragStartGlobal_ = mouse->globalPos();
                    toolbarDragStartPos_ = toolbar_->pos();
                    return true;
                }
            }
        } else if (type == QEvent::MouseMove && toolbarDragging_) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            const QPoint delta = mouse->globalPos() - toolbarDragStartGlobal_;
            if (delta.manhattanLength() >= 2) {
                toolbarUserPositioned_ = true;
                if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"), Qt::CaseInsensitive)) {
                    if (QWindow *win = toolbar_->windowHandle(); win && win->startSystemMove()) {
                        toolbarDragging_ = false;
                        return true;
                    }
                }
                QPoint nextPos = toolbarDragStartPos_ + delta;
                if (QScreen *target = screen_ ? screen_.data() : resolveScreen()) {
                    const QRect area = target->geometry().adjusted(6, 6, -6, -6);
                    nextPos.setX(std::clamp(nextPos.x(), area.left(),
                        std::max(area.left(), area.right() - toolbar_->width() + 1)));
                    nextPos.setY(std::clamp(nextPos.y(), area.top(),
                        std::max(area.top(), area.bottom() - toolbar_->height() + 1)));
                }
                toolbar_->move(nextPos);
            }
            return true;
        } else if (type == QEvent::MouseButtonRelease && toolbarDragging_) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::LeftButton) {
                toolbarDragging_ = false;
                return true;
            }
        }
        return false;
    }
    if (watched == canvas_) {
        const auto type = event->type();
        if (type == QEvent::FocusOut || type == QEvent::UngrabMouse || type == QEvent::Hide)
            desktopModePending_ = false;
        if (type == QEvent::ContextMenu) {
            auto *context = static_cast<QContextMenuEvent *>(event);
            if (context->reason() == QContextMenuEvent::Mouse && !canvas_->childAt(context->pos())) {
                event->accept();
                return true;
            }
        }
        if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick ||
            type == QEvent::MouseButtonRelease || type == QEvent::MouseMove) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (!desktopMode_ && interactionEnabled_ &&
                (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick) &&
                mouse->button() == Qt::RightButton && !canvas_->childAt(mouse->pos())) {
                canvas_->cancelInput();
                desktopModePending_ = true;
            }
            if (desktopModePending_) {
                // Consume the complete gesture before disabling the HWND. In a
                // left/right chord, no release may leak to the shared desktop.
                event->accept();
                if (type == QEvent::MouseButtonRelease && mouse->buttons() == Qt::NoButton)
                    setDesktopMode(true);
                return true;
            }
        }
    }
    if (watched == canvas_ && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape) {
            setDesktopMode(true);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
bool AnnotationOverlayWindow::nativeEvent(
        const QByteArray &eventType, void *message, qintptr *result) {
    long nativeResult = 0;
    if (Platform::HandleAnnotationNativeEvent(message, &nativeResult, desktopMode_)) {
        if (result) *result = static_cast<qintptr>(nativeResult);
        return true;
    }
    return QWidget::nativeEvent(eventType, message, result);
}
#else
bool AnnotationOverlayWindow::nativeEvent(
        const QByteArray &eventType, void *message, long *result) {
    if (Platform::HandleAnnotationNativeEvent(message, result, desktopMode_)) return true;
    return QWidget::nativeEvent(eventType, message, result);
}
#endif
}
