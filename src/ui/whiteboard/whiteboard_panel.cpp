// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <QtWidgets/QDialogButtonBox>
#include "whiteboard_panel.h"
#include "accessible_combo_box.h"
#include "ink_color_picker.h"
#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"
#include "src/core/whiteboard/whiteboard_runtime.h"
#include <QtCore/QEvent>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QSignalBlocker>
#include <QtCore/QThread>
#include <QtCore/QUuid>
#include <QtGui/QPainter>
#include <QtGui/QResizeEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QButtonGroup>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFrame>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QVBoxLayout>
#include <algorithm>
#include <memory>

namespace MeetingUI {
namespace wb = livekit::whiteboard;
namespace {
constexpr std::array<AppTheme::Icon, 10> ToolIcons{
    AppTheme::Icon::WbPen,
    AppTheme::Icon::WbHighlighter,
    AppTheme::Icon::WbLine,
    AppTheme::Icon::WbRectangle,
    AppTheme::Icon::WbEllipse,
    AppTheme::Icon::WbArrow,
    AppTheme::Icon::WbText,
    AppTheme::Icon::WbEraser,
    AppTheme::Icon::WbLaser,
    AppTheme::Icon::WbPan,
};

// Qt creates the overwrite box internally. Scope this observer to the live save
// dialog; leave QFileDialog's validation, confirmation and accept logic intact.
class ExportConfirmationAccessibility final : public QObject {
public:
    explicit ExportConfirmationAccessibility(QFileDialog &dialog)
        : QObject(&dialog), dialog_(dialog) {
        qApp->installEventFilter(this);
    }
    ~ExportConfirmationAccessibility() override { qApp->removeEventFilter(this); }
protected:
    bool eventFilter(QObject *object, QEvent *event) override {
        if (event->type() == QEvent::Show) {
            auto *box = qobject_cast<QMessageBox *>(object);
            bool owned = false;
            for (auto *parent = object->parent(); parent; parent = parent->parent()) {
                if (parent == &dialog_) { owned = true; break; }
            }
            if (box && owned &&
                box->standardButtons() == (QMessageBox::Yes | QMessageBox::No)) {
                box->setObjectName(QStringLiteral("whiteboardOverwriteConfirmation"));
                box->button(QMessageBox::Yes)->setObjectName(QStringLiteral("whiteboardOverwriteConfirm"));
                box->button(QMessageBox::No)->setObjectName(QStringLiteral("whiteboardOverwriteCancel"));
                AppTheme::setTone(*box, AppTheme::Tone::Light);
            }
        }
        return false;
    }
private:
    QFileDialog &dialog_;
};

class WbGlassCapsule final : public QFrame {
public:
    explicit WbGlassCapsule(QWidget *parent = nullptr) : QFrame(parent) {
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

class WbDividerLine final : public QFrame {
public:
    explicit WbDividerLine(QWidget *parent = nullptr) : QFrame(parent) {}
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), AppTheme::color(AppTheme::ColorRole::Border));
    }
};

QFrame *makeCapsule(QWidget *parent, const char *name) {
    auto *frame = new WbGlassCapsule(parent);
    frame->setObjectName(QString::fromLatin1(name));
    frame->setProperty("wbCapsule", true);
    return frame;
}

QFrame *makeDivider(bool vertical, QWidget *parent) {
    auto *divider = new WbDividerLine(parent);
    divider->setProperty("wbDivider", true);
    if (vertical) divider->setFixedSize(1, 18);
    else divider->setFixedHeight(1);
    return divider;
}

QPushButton *makeIconButton(QBoxLayout *row, const QString &tooltip, const char *name,
                            int boxSize, int iconPx, QWidget *parent) {
    auto *result = new QPushButton(parent);
    result->setObjectName(QString::fromLatin1(name));
    result->setProperty("wbIconBtn", true);
    Style::setControlRole(*result, Style::ControlRole::IconButton);
    Style::setSizeVariant(*result, Style::SizeVariant::Compact);
    result->setFixedSize(boxSize, boxSize);
    result->setIconSize({iconPx, iconPx});
    result->setCursor(Qt::PointingHandCursor);
    result->setToolTip(tooltip);
    result->setAccessibleName(tooltip);
    row->addWidget(result);
    return result;
}

QPushButton *makeCompactButton(QBoxLayout *row, const QString &text, const char *name, QWidget *parent) {
    auto *result = new QPushButton(text, parent);
    result->setObjectName(QString::fromLatin1(name));
    result->setProperty("wbCompactBtn", true);
    Style::setControlRole(*result, Style::ControlRole::Secondary);
    Style::setSizeVariant(*result, Style::SizeVariant::Compact);
    result->setCursor(Qt::PointingHandCursor);
    row->addWidget(result);
    return result;
}

QSize measureWidget(QWidget *widget) {
    if (!widget) return {};
    widget->ensurePolished();
    if (auto *layout = widget->layout()) layout->activate();
    return widget->sizeHint();
}
} // namespace

WhiteboardPanel::WhiteboardPanel(QWidget *parent)
    : QWidget(parent), document_(QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString()) {
    setObjectName(QStringLiteral("localWhiteboard"));
    AppTheme::setTone(*this, AppTheme::Tone::Light);
    Style::setSurfaceRole(*this, Style::SurfaceRole::WindowRoot);

    canvas_ = new WhiteboardCanvas(document_, this);

    // Top-left identity & visibility badge capsule
    topLeftBar_ = makeCapsule(this, "whiteboardTopLeftBar");
    auto *topLeftLayout = new QHBoxLayout(topLeftBar_);
    topLeftLayout->setContentsMargins(10, 4, 10, 4);
    topLeftLayout->setSpacing(6);
    title_ = new QLabel(tr("Local whiteboard"), topLeftBar_);
    title_->setObjectName(QStringLiteral("whiteboardTitle"));
    Style::setTypographyRole(*title_, Style::TypographyRole::BodyMedium);
    topLeftLayout->addWidget(title_);
    mode_ = new QLabel(tr("Only visible to you"), topLeftBar_);
    mode_->setObjectName(QStringLiteral("whiteboardLocalNotice"));
    Style::setTypographyRole(*mode_, Style::TypographyRole::Caption);
    Style::setSemanticState(*mode_, Style::SemanticState::Muted);
    topLeftLayout->addWidget(mode_);

    // Top-center style & history capsule
    optionsBar_ = makeCapsule(this, "whiteboardOptionsBar");
    auto *options = new QHBoxLayout(optionsBar_);
    options->setContentsMargins(8, 4, 8, 4);
    options->setSpacing(3);
    colors_ = new InkColorPicker(QStringLiteral("whiteboardInkColor"), canvas_->inkColor(), optionsBar_);
    options->addWidget(colors_);
    connect(colors_, &InkColorPicker::colorSelected, canvas_, &WhiteboardCanvas::setInkColor);
    options->addWidget(makeDivider(true, optionsBar_));
    auto *width = new QSpinBox(optionsBar_);
    width->setObjectName(QStringLiteral("whiteboardInkWidth"));
    Style::setSurfaceRole(*width, Style::SurfaceRole::InputField);
    Style::setSizeVariant(*width, Style::SizeVariant::Compact);
    width->setRange(1, 32);
    width->setValue(4);
    width->setFixedWidth(54);
    width->setSuffix(QStringLiteral("px"));
    width->setToolTip(tr("Ink width"));
    width->setAccessibleName(tr("Ink width"));
    options->addWidget(width);
    connect(width, qOverload<int>(&QSpinBox::valueChanged), canvas_, &WhiteboardCanvas::setInkWidth);
    auto *font = new QSpinBox(optionsBar_);
    font->setObjectName(QStringLiteral("whiteboardTextSize"));
    Style::setSurfaceRole(*font, Style::SurfaceRole::InputField);
    Style::setSizeVariant(*font, Style::SizeVariant::Compact);
    font->setRange(8, 96);
    font->setValue(28);
    font->setFixedWidth(56);
    font->setSuffix(QStringLiteral("pt"));
    font->setToolTip(tr("Text size"));
    font->setAccessibleName(tr("Text size"));
    options->addWidget(font);
    connect(font, qOverload<int>(&QSpinBox::valueChanged), canvas_, &WhiteboardCanvas::setTextSize);
    options->addWidget(makeDivider(true, optionsBar_));
    undo_ = makeIconButton(options, tr("Undo"), "whiteboardUndo", 28, 15, optionsBar_);
    redo_ = makeIconButton(options, tr("Redo"), "whiteboardRedo", 28, 15, optionsBar_);
    undo_->setToolTip(tr("Undo your last created object (Ctrl+Z)"));
    redo_->setToolTip(tr("Redo your last undone object (Ctrl+Y)"));
    connect(undo_, &QPushButton::clicked, this, [this] { canvas_->execute(wb::CommandKind::Undo); });
    connect(redo_, &QPushButton::clicked, this, [this] { canvas_->execute(wb::CommandKind::Redo); });
    clear_ = makeIconButton(options, tr("Clear page"), "whiteboardClear", 28, 15, optionsBar_);
    clear_->setProperty("wbDangerBtn", true);
    Style::setSemanticState(*clear_, Style::SemanticState::Danger);
    connect(clear_, &QPushButton::clicked, this, &WhiteboardPanel::confirmClear);

    // Top-right collaboration & close capsule
    topRightBar_ = makeCapsule(this, "whiteboardTopRightBar");
    auto *topRightLayout = new QHBoxLayout(topRightBar_);
    topRightLayout->setContentsMargins(6, 4, 6, 4);
    topRightLayout->setSpacing(4);
    lock_ = makeIconButton(topRightLayout, tr("Lock board"), "whiteboardLock", 28, 15, topRightBar_);
    lock_->setCheckable(true);
    lock_->hide();
    connect(lock_, &QPushButton::toggled, this, &WhiteboardPanel::lockRequested);
    writers_ = makeCompactButton(topRightLayout, tr("Participants can draw"), "whiteboardWriters", topRightBar_);
    writers_->setCheckable(true);
    writers_->setChecked(true);
    writers_->hide();
    connect(writers_, &QPushButton::toggled, this, &WhiteboardPanel::writersOpenRequested);
    back_ = makeCompactButton(topRightLayout, tr("Back to meeting"), "whiteboardClose", topRightBar_);
    back_->setIconSize({14, 14});
    connect(back_, &QPushButton::clicked, this, [this] { canvas_->cancelInput(); emit closeRequested(); });

    // Left vertical tool rail capsule
    toolRail_ = makeCapsule(this, "whiteboardToolRail");
    auto *tools = new QVBoxLayout(toolRail_);
    tools->setContentsMargins(6, 6, 6, 6);
    tools->setSpacing(2);
    const QStringList names{tr("Pen"), tr("Highlighter"), tr("Line"), tr("Rectangle"), tr("Ellipse"),
        tr("Arrow"), tr("Text"), tr("Eraser"), tr("Laser"), tr("Pan")};
    const char *const toolNames[]{"whiteboardToolPen", "whiteboardToolHighlighter",
        "whiteboardToolLine", "whiteboardToolRectangle", "whiteboardToolEllipse",
        "whiteboardToolArrow", "whiteboardToolText", "whiteboardToolEraser",
        "whiteboardToolLaser", "whiteboardToolPan"};
    auto *group = new QButtonGroup(this);
    for (int i = 0; i < names.size(); ++i) {
        if (i == 2 || i == 6) tools->addWidget(makeDivider(false, toolRail_));
        auto *item = makeIconButton(tools, names[i], toolNames[i], 30, 16, toolRail_);
        item->setProperty("toolId", i);
        item->setCheckable(true);
        item->setChecked(i == 0);
        if (i == 7) item->setToolTip(tr("Erase whole objects (cannot be undone)"));
        if (i == 8) item->setToolTip(tr("Temporary pointer; not included in exports"));
        group->addButton(item, i);
        toolButtons_[i] = item;
        connect(item, &QPushButton::clicked, this, [this, i] { canvas_->setTool(static_cast<WhiteboardCanvas::Tool>(i)); });
    }

    // Bottom-left page navigation & import capsule
    pageBar_ = makeCapsule(this, "whiteboardPageBar");
    auto *pageLayout = new QHBoxLayout(pageBar_);
    pageLayout->setContentsMargins(6, 4, 6, 4);
    pageLayout->setSpacing(4);
    pages_ = createAccessibleWhiteboardComboBox(pageBar_);
    pages_->setObjectName(QStringLiteral("whiteboardPages"));
    Style::setControlRole(*pages_, Style::ControlRole::CompactChoice);
    Style::setSizeVariant(*pages_, Style::SizeVariant::Compact);
    pages_->setAccessibleName(tr("Page"));
    pages_->setMinimumWidth(96);
    pages_->setMaximumWidth(150);
    pageLayout->addWidget(pages_);
    connect(pages_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        if (index >= 0) canvas_->execute(wb::CommandKind::SelectPage, pages_->itemData(index).toString().toStdString());
    });
    addPage_ = makeIconButton(pageLayout, tr("Add page"), "whiteboardAddPage", 28, 15, pageBar_);
    addPage_->setShortcut(QKeySequence::New);
    connect(addPage_, &QPushButton::clicked, this, [this] { canvas_->execute(wb::CommandKind::AddPage); });
    import_ = makeIconButton(pageLayout, tr("Import image"), "whiteboardImportImage", 28, 15, pageBar_);
    import_->setShortcut(QKeySequence::Open);
    import_->setToolTip(tr("Import PNG or JPEG as a new image page (Ctrl+O)"));
    connect(import_, &QPushButton::clicked, this, &WhiteboardPanel::importImage);

    // Bottom-center compact status pill
    statusBar_ = makeCapsule(this, "whiteboardStatusBar");
    auto *statusLayout = new QHBoxLayout(statusBar_);
    statusLayout->setContentsMargins(10, 4, 10, 4);
    statusLayout->setSpacing(0);
    status_ = new QLabel(tr("Content is kept only for this meeting window. Export before leaving."), statusBar_);
    status_->setObjectName(QStringLiteral("whiteboardStatus"));
    Style::setTypographyRole(*status_, Style::TypographyRole::Caption);
    Style::setSemanticState(*status_, Style::SemanticState::Muted);
    status_->setWordWrap(false);
    status_->setToolTip(status_->text());
    statusLayout->addWidget(status_);
    connect(canvas_, &WhiteboardCanvas::notice, this, [this](const QString &text) { setStatusText(text); });
    connect(canvas_, &WhiteboardCanvas::documentChanged, this, &WhiteboardPanel::refreshControls);

    // Bottom-right zoom, fit & export capsule
    viewBar_ = makeCapsule(this, "whiteboardViewBar");
    auto *viewLayout = new QHBoxLayout(viewBar_);
    viewLayout->setContentsMargins(6, 4, 6, 4);
    viewLayout->setSpacing(4);
    zoom_ = createAccessibleWhiteboardComboBox(viewBar_);
    zoom_->setObjectName(QStringLiteral("whiteboardZoom"));
    Style::setControlRole(*zoom_, Style::ControlRole::CompactChoice);
    Style::setSizeVariant(*zoom_, Style::SizeVariant::Compact);
    zoom_->setAccessibleName(tr("Zoom relative to page fit"));
    zoom_->setMinimumWidth(84);
    for (const auto percent : {50, 75, 100, 125, 150, 200}) zoom_->addItem(QString::number(percent) + '%', percent / 100.0);
    zoom_->setCurrentIndex(2);
    viewLayout->addWidget(zoom_);
    connect(zoom_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { canvas_->setZoom(zoom_->currentData().toDouble()); });
    connect(canvas_, &WhiteboardCanvas::zoomChanged, this, [this](double value) {
        const QSignalBlocker blocker(zoom_);
        int index = zoom_->findText(QString::number(qRound(value * 100)) + '%');
        if (index < 0) {
            if (zoom_->count() > 6) zoom_->removeItem(6);
            zoom_->addItem(QString::number(qRound(value * 100)) + '%', value);
            index = 6;
        }
        zoom_->setCurrentIndex(index);
    });
    fit_ = makeIconButton(viewLayout, tr("Fit page"), "whiteboardFit", 28, 15, viewBar_);
    fit_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_0));
    connect(fit_, &QPushButton::clicked, canvas_, &WhiteboardCanvas::fitPage);
    export_ = makeIconButton(viewLayout, tr("Export PNG"), "whiteboardExport", 28, 15, viewBar_);
    export_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));
    connect(export_, &QPushButton::clicked, this, &WhiteboardPanel::exportPng);

    AppTheme::styleChoiceControls(*this, AppTheme::Tone::Light);
    updateThemeIcons();
    AppTheme::observeChanges(*this, [this] {
        AppTheme::styleChoiceControls(*this, AppTheme::Tone::Light);
        updateThemeIcons();
        layoutFloatingBars();
    });
    refreshControls();
    layoutFloatingBars();
}

WhiteboardPanel::~WhiteboardPanel() {
    // The bounded export owns a page copy and no widgets. Join before releasing
    // the QThread wrapper; no UI event or session callback is awaited here.
    if (exportWorker_) exportWorker_->wait();
    if (importWorker_) importWorker_->wait();
    if (decodeWorker_) decodeWorker_->wait();
}
void WhiteboardPanel::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    layoutFloatingBars();
}

void WhiteboardPanel::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    layoutFloatingBars();
}

void WhiteboardPanel::setStatusText(const QString &text) {
    if (!status_) return;
    status_->setText(text);
    status_->setToolTip(text);
    layoutFloatingBars();
}

void WhiteboardPanel::updateThemeIcons() {
    for (int i = 0; i < static_cast<int>(toolButtons_.size()); ++i) {
        if (toolButtons_[i]) toolButtons_[i]->setIcon(AppTheme::icon(ToolIcons[i]));
    }
    if (undo_) undo_->setIcon(AppTheme::icon(AppTheme::Icon::WbUndo));
    if (redo_) redo_->setIcon(AppTheme::icon(AppTheme::Icon::WbRedo));
    if (clear_) clear_->setIcon(AppTheme::icon(AppTheme::Icon::Trash));
    if (lock_) lock_->setIcon(AppTheme::icon(AppTheme::Icon::WbLock));
    if (back_) back_->setIcon(AppTheme::icon(AppTheme::Icon::Back));
    if (addPage_) addPage_->setIcon(AppTheme::icon(AppTheme::Icon::Plus));
    if (import_) import_->setIcon(AppTheme::icon(AppTheme::Icon::WbImage));
    if (fit_) fit_->setIcon(AppTheme::icon(AppTheme::Icon::WbFit));
    if (export_) export_->setIcon(AppTheme::icon(AppTheme::Icon::WbExport));
}

void WhiteboardPanel::layoutFloatingBars() {
    if (!canvas_) return;
    const int w = width();
    const int h = height();
    canvas_->setGeometry(0, 0, w, h);
    if (w <= 0 || h <= 0) return;

    constexpr int margin = 10;
    constexpr int gap = 8;

    const QSize leftSz = measureWidget(topLeftBar_);
    const QSize optSz = measureWidget(optionsBar_);
    const QSize rightSz = measureWidget(topRightBar_);

    int topRowBottom = margin;
    if (w >= leftSz.width() + optSz.width() + rightSz.width() + margin * 2 + gap * 2) {
        const int rowH = std::max({leftSz.height(), optSz.height(), rightSz.height()});
        if (topLeftBar_) {
            topLeftBar_->show();
            topLeftBar_->setGeometry(margin, margin + (rowH - leftSz.height()) / 2, leftSz.width(), leftSz.height());
        }
        if (topRightBar_) {
            topRightBar_->setGeometry(w - margin - rightSz.width(), margin + (rowH - rightSz.height()) / 2,
                                      rightSz.width(), rightSz.height());
        }
        if (optionsBar_) {
            const int minX = margin + leftSz.width() + gap;
            const int maxX = w - margin - rightSz.width() - gap - optSz.width();
            const int centeredX = (w - optSz.width()) / 2;
            optionsBar_->setGeometry(std::clamp(centeredX, minX, std::max(minX, maxX)),
                                     margin + (rowH - optSz.height()) / 2, optSz.width(), optSz.height());
            if (auto *l = optionsBar_->layout()) l->activate();
        }
        topRowBottom = margin + rowH;
    } else {
        const int avail = std::max(80, w - margin * 2);
        const int rightW = std::min(rightSz.width(), avail);
        const int leftAvail = std::max(0, avail - rightW - gap);
        const int row1H = std::max(leftAvail >= 80 ? leftSz.height() : 0, rightSz.height());
        if (topRightBar_) {
            topRightBar_->setGeometry(w - margin - rightW, margin + (row1H - rightSz.height()) / 2,
                                      rightW, rightSz.height());
        }
        if (topLeftBar_) {
            if (leftAvail >= 80) {
                topLeftBar_->show();
                const int leftW = std::min(leftSz.width(), leftAvail);
                topLeftBar_->setGeometry(margin, margin + (row1H - leftSz.height()) / 2, leftW, leftSz.height());
            } else {
                topLeftBar_->hide();
            }
        }
        const int row2Y = margin + row1H + 6;
        if (optionsBar_) {
            const int optW = std::min(optSz.width(), avail);
            const int optX = std::max(margin, (w - optW) / 2);
            optionsBar_->setGeometry(optX, row2Y, optW, optSz.height());
            if (auto *l = optionsBar_->layout()) l->activate();
            topRowBottom = row2Y + optSz.height();
        } else {
            topRowBottom = margin + row1H;
        }
    }

    const QSize pageSz = measureWidget(pageBar_);
    const QSize viewSz = measureWidget(viewBar_);
    const QSize statusSz = measureWidget(statusBar_);
    const int botH = std::max(pageSz.height(), viewSz.height());
    const int botY = std::max(topRowBottom + 6, h - margin - botH);

    if (w >= pageSz.width() + viewSz.width() + margin * 2 + gap) {
        if (pageBar_) {
            pageBar_->setGeometry(margin, botY + (botH - pageSz.height()) / 2, pageSz.width(), pageSz.height());
        }
        if (viewBar_) {
            viewBar_->setGeometry(w - margin - viewSz.width(), botY + (botH - viewSz.height()) / 2,
                                  viewSz.width(), viewSz.height());
        }
        if (statusBar_) {
            const int minX = (pageBar_ ? pageBar_->geometry().right() + 1 : margin) + gap;
            const int maxX = (viewBar_ ? viewBar_->geometry().left() : w - margin) - gap;
            const int statusAvail = maxX - minX;
            if (statusAvail >= 120 && status_ && !status_->text().isEmpty()) {
                const int sw = std::min(statusSz.width(), statusAvail);
                const int sx = std::clamp((w - sw) / 2, minX, maxX - sw);
                statusBar_->show();
                statusBar_->setGeometry(sx, botY + (botH - statusSz.height()) / 2, sw, statusSz.height());
            } else {
                statusBar_->hide();
            }
        }
    } else {
        const int avail = std::max(80, w - margin * 2);
        const int pageW = std::min(pageSz.width(), avail);
        const int viewW = std::min(viewSz.width(), avail);
        if (viewBar_) {
            viewBar_->setGeometry(w - margin - viewW, botY + (botH - viewSz.height()) / 2, viewW, viewSz.height());
        }
        if (pageBar_) {
            const int pageY = std::max(topRowBottom + 6, botY - pageSz.height() - 6);
            pageBar_->setGeometry(margin, pageY, pageW, pageSz.height());
        }
        if (statusBar_) statusBar_->hide();
    }

    if (toolRail_) {
        const QSize railSz = measureWidget(toolRail_);
        const int minY = topRowBottom + 8;
        const int maxY = std::max(minY, botY - railSz.height() - 8);
        const int centeredY = (topRowBottom + botY - railSz.height()) / 2;
        const int railY = std::clamp(centeredY, minY, maxY);
        toolRail_->setGeometry(margin, railY, railSz.width(), railSz.height());
    }

    for (QWidget *bar : {static_cast<QWidget *>(toolRail_), static_cast<QWidget *>(topLeftBar_),
                         static_cast<QWidget *>(optionsBar_), static_cast<QWidget *>(topRightBar_),
                         static_cast<QWidget *>(pageBar_), static_cast<QWidget *>(statusBar_),
                         static_cast<QWidget *>(viewBar_)}) {
        if (bar) bar->raise();
    }
}

void WhiteboardPanel::refreshControls() {
    colors_->setEnabled(canEdit_);
    const auto actor = localActor_.isEmpty() ? document_.owner() : localActor_.toStdString();
    undo_->setEnabled(canEdit_ && (collaborative_ || document_.canUndo(actor)));
    redo_->setEnabled(canEdit_ && (collaborative_ || document_.canRedo(actor)));
    const bool canManagePages = !collaborative_ || canAdmin_;
    addPage_->setEnabled(canEdit_ && canManagePages && document_.pages().size() < wb::Document::MaxPages);
    import_->setEnabled(canManagePages && !importWorker_);
    clear_->setEnabled(canEdit_ && canManagePages);
    pages_->setEnabled(canManagePages);
    const QSignalBlocker blocker(pages_);
    pages_->clear();
    int number = 0;
    for (const auto &page : document_.pages()) {
        ++number;
        QString label = page.backgroundAssetId.empty() ? tr("Page %1").arg(number) : tr("Image %1").arg(number);
        if (!page.backgroundAssetId.empty() && !canvas_->hasBackgroundImage(page.backgroundAssetId))
            label = tr("%1 (loading)").arg(label);
        pages_->addItem(label, QString::fromStdString(page.id));
    }
    pages_->setCurrentIndex(static_cast<int>(document_.activePageIndex()));
    layoutFloatingBars();
}

void WhiteboardPanel::enableCollaboration() {
    if (collaborative_) return;
    collaborative_ = true;
    canEdit_ = false;
    projectedCanEdit_ = false;
    title_->setText(tr("Collaborative whiteboard"));
    mode_->setText(tr("Connecting..."));
    canvas_->setEditingEnabled(false);
    canvas_->setCommandHandler([this](const wb::Command &command) {
        emit commandProposed(command);
        return wb::Result{wb::Status::NoChange, {}};
    });
    refreshControls();
}

void WhiteboardPanel::applyProjection(
    const QByteArray &snapshot, quint64 sequence, int collaborationState,
    const QString &authorityIdentity, const QString &localActor, bool locked,
    bool writersOpen, bool canEdit, bool canAdmin, const QVariantMap &assets,
    const QString &status) {
    enableCollaboration();
    const auto restored = wb::Document::fromJson(
        std::string_view(snapshot.constData(), static_cast<std::size_t>(snapshot.size())));
    if (!restored) {
        setStatusText(tr("The whiteboard state could not be restored."));
        canEdit_ = false;
        canvas_->setEditingEnabled(false);
        refreshControls();
        return;
    }
    document_ = *restored;
    for (auto it = assets.begin(); it != assets.end(); ++it)
        assetBytes_.insert(it.key(), it.value());
    localActor_ = localActor;
    canvas_->setActor(localActor.toStdString());
    canvas_->refreshFromDocument();
    projectedCanEdit_ = canEdit;
    canAdmin_ = canAdmin;
    updateEditingState();
    {
        const QSignalBlocker lockBlocker(lock_);
        const QSignalBlocker writersBlocker(writers_);
        lock_->setChecked(locked);
        writers_->setChecked(writersOpen);
    }
    lock_->setVisible(canAdmin_);
    writers_->setVisible(canAdmin_);
    using State = wb::CollaborationState;
    const auto state = static_cast<State>(collaborationState);
    QString stateText = state == State::Ready ? (locked ? tr("Locked") : tr("Synced")) :
        state == State::Synchronizing ? tr("Synchronizing...") :
        state == State::ReadOnly ? tr("Connection interrupted - read-only") :
        state == State::Frozen ? tr("Host left - board frozen") : tr("Whiteboard closed");
    mode_->setText(tr("Host controlled"));
    mode_->setToolTip(tr("Authority: %1").arg(authorityIdentity));
    if (!document_.page().backgroundAssetId.empty() &&
        !canvas_->hasBackgroundImage(document_.page().backgroundAssetId))
        stateText = tr("Loading image - read-only");
    setStatusText(tr("%1 - revision %2").arg(stateText).arg(sequence));
    if (!status.isEmpty() && state != State::Ready) status_->setToolTip(status);
    ensureActiveBackground();
    refreshControls();
}
void WhiteboardPanel::confirmClear() {
    canvas_->cancelInput();
    if (auto *existing = findChild<QMessageBox *>(QStringLiteral("whiteboardClearConfirmation"))) {
        existing->raise();
        existing->activateWindow();
        return;
    }
    auto *box = new QMessageBox(QMessageBox::Question, tr("Clear page"),
        tr("Remove all objects on this page? This cannot be undone."),
        QMessageBox::Yes | QMessageBox::Cancel, this);
    box->setObjectName(QStringLiteral("whiteboardClearConfirmation"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowModality(Qt::WindowModal);
    box->button(QMessageBox::Yes)->setObjectName(QStringLiteral("whiteboardClearConfirm"));
    box->button(QMessageBox::Cancel)->setObjectName(QStringLiteral("whiteboardClearCancel"));
    box->setDefaultButton(QMessageBox::Cancel);
    box->setMinimumSize(460, 180);
    AppTheme::setTone(*box, AppTheme::Tone::Light);
    QPointer<WhiteboardPanel> self(this);
    connect(box, &QMessageBox::finished, this, [self](int result) {
        if (self && self->canvas_ && result == QMessageBox::Yes) {
            self->canvas_->execute(wb::CommandKind::Clear);
        }
    });
    box->open();
}
void WhiteboardPanel::exportPng() {
    if (exportWorker_) return;
    if (auto *existing = findChild<QFileDialog *>(QStringLiteral("whiteboardExportDialog"))) {
        existing->raise();
        existing->activateWindow();
        return;
    }
    canvas_->cancelInput();
    auto *dialog = new QFileDialog(this, tr("Export current page"));
    dialog->setObjectName(QStringLiteral("whiteboardExportDialog"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowModality(Qt::WindowModal);
    new ExportConfirmationAccessibility(*dialog);
    dialog->setOption(QFileDialog::DontUseNativeDialog);
    dialog->setAcceptMode(QFileDialog::AcceptSave);
    dialog->setNameFilter(tr("PNG image (*.png)"));
    if (auto *buttons = dialog->findChild<QDialogButtonBox *>()) {
        if (auto *accept = buttons->button(QDialogButtonBox::Save))
            accept->setObjectName(QStringLiteral("whiteboardFileAccept"));
        if (auto *cancel = buttons->button(QDialogButtonBox::Cancel))
            cancel->setObjectName(QStringLiteral("whiteboardFileCancel"));
    }
    dialog->setDefaultSuffix(QStringLiteral("png"));
    dialog->selectFile(QStringLiteral("whiteboard-page-%1.png").arg(document_.activePageIndex() + 1));
    AppTheme::setTone(*dialog, AppTheme::Tone::Light);
    AppTheme::styleChoiceControls(*dialog, AppTheme::Tone::Light);
    AppTheme::makeDialogAdaptive(*dialog, {760, 520});
    QPointer<WhiteboardPanel> self(this);
    QPointer<QFileDialog> dlgGuard(dialog);
    connect(dialog, &QDialog::finished, this, [self, dlgGuard](int result) {
        if (!self || self->exportWorker_ || !dlgGuard || result != QDialog::Accepted) return;
        const QStringList files = dlgGuard->selectedFiles();
        if (files.isEmpty()) return;
        const auto path = files.front();
        const auto page = self->document_.page();
        const auto background = self->canvas_->currentBackgroundImage();
        auto succeeded = std::make_shared<bool>(false);
        self->export_->setEnabled(false);
        self->setStatusText(self->tr("Exporting page..."));
        self->exportWorker_ = QThread::create([page, background, path, succeeded] {
            try {
                const auto image = WhiteboardRendering::renderPage(page, background);
                QSaveFile file(path);
                *succeeded = !image.isNull() && file.open(QIODevice::WriteOnly) && image.save(&file, "PNG") && file.commit();
            } catch (...) { *succeeded = false; }
        });
        self->exportWorker_->setParent(self);
        connect(self->exportWorker_, &QThread::finished, self, [self, succeeded] {
            if (!self || !self->exportWorker_) return;
            self->exportWorker_->wait();
            self->exportWorker_->deleteLater();
            self->exportWorker_ = nullptr;
            self->export_->setEnabled(true);
            self->setStatusText(*succeeded ? self->tr("Page exported.") : self->tr("Export failed. Check the destination and try again."));
        });
        self->exportWorker_->start();
    });
    dialog->open();
}

void WhiteboardPanel::importImage() {
    if (importWorker_ || (collaborative_ && !canAdmin_)) return;
    if (auto *existingReplace = findChild<QMessageBox *>(QStringLiteral("whiteboardReplaceConfirmation"))) {
        existingReplace->raise();
        existingReplace->activateWindow();
        return;
    }
    if (auto *existingImport = findChild<QFileDialog *>(QStringLiteral("whiteboardImportDialog"))) {
        existingImport->raise();
        existingImport->activateWindow();
        return;
    }
    canvas_->cancelInput();
    const bool replaceCurrent = document_.pages().size() >= wb::Document::MaxPages;
    QPointer<WhiteboardPanel> self(this);
    auto openImportFilePicker = [self, replaceCurrent]() {
        if (!self || self->importWorker_ || (self->collaborative_ && !self->canAdmin_)) return;
        auto *dialog = new QFileDialog(self, self->tr("Import image page"));
        dialog->setObjectName(QStringLiteral("whiteboardImportDialog"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowModality(Qt::WindowModal);
        dialog->setOption(QFileDialog::DontUseNativeDialog);
        dialog->setAcceptMode(QFileDialog::AcceptOpen);
        dialog->setFileMode(QFileDialog::ExistingFile);
        dialog->setNameFilter(self->tr("PNG or JPEG image (*.png *.jpg *.jpeg)"));
        if (auto *buttons = dialog->findChild<QDialogButtonBox *>()) {
            if (auto *accept = buttons->button(QDialogButtonBox::Open))
                accept->setObjectName(QStringLiteral("whiteboardFileAccept"));
            if (auto *cancel = buttons->button(QDialogButtonBox::Cancel))
                cancel->setObjectName(QStringLiteral("whiteboardFileCancel"));
        }
        AppTheme::setTone(*dialog, AppTheme::Tone::Light);
        AppTheme::styleChoiceControls(*dialog, AppTheme::Tone::Light);
        AppTheme::makeDialogAdaptive(*dialog, {760, 520});
        QPointer<QFileDialog> dlgGuard(dialog);
        connect(dialog, &QDialog::finished, self, [self, dlgGuard, replaceCurrent](int result) {
            if (!self || self->importWorker_ || (self->collaborative_ && !self->canAdmin_)) return;
            if (!dlgGuard || result != QDialog::Accepted) return;
            const QStringList files = dlgGuard->selectedFiles();
            if (files.isEmpty()) return;
            const auto path = files.front();
            const auto decoded = std::make_shared<WhiteboardImageResult>();
            self->import_->setEnabled(false);
            self->setStatusText(self->tr("Importing image..."));
            self->importWorker_ = QThread::create([path, decoded] {
                *decoded = loadAndNormalizeWhiteboardImage(path);
            });
            self->importWorker_->setParent(self);
            connect(self->importWorker_, &QThread::finished, self, [self, decoded, replaceCurrent] {
                if (!self || !self->importWorker_) return;
                self->importWorker_->wait();
                self->importWorker_->deleteLater();
                self->importWorker_ = nullptr;
                if (!decoded->ok()) {
                    self->setStatusText(self->imageErrorText(decoded->error));
                    self->refreshControls();
                    return;
                }
                self->canvas_->setBackgroundImage(decoded->asset.id, decoded->image);
                const auto pageId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                if (self->collaborative_) {
                    if (!self->canAdmin_) {
                        self->setStatusText(self->tr("Only the host can import image pages."));
                        self->refreshControls();
                        return;
                    }
                    const QByteArray png(decoded->asset.bytes.data(), static_cast<int>(decoded->asset.bytes.size()));
                    emit self->imageProposed(png, QString::fromStdString(decoded->asset.id),
                        static_cast<int>(decoded->asset.width), static_cast<int>(decoded->asset.height),
                        pageId, replaceCurrent);
                    self->setStatusText(self->tr("Uploading image page..."));
                } else {
                    const auto res = self->canvas_->applyImagePage(decoded->asset.id,
                        decoded->asset.width, decoded->asset.height, pageId.toStdString(), replaceCurrent);
                    self->setStatusText(res.changed() ? self->tr("Image page imported.") :
                        self->tr("The image page could not be added."));
                }
                self->refreshControls();
            });
            self->importWorker_->start();
        });
        dialog->open();
    };

    if (replaceCurrent) {
        auto *box = new QMessageBox(QMessageBox::Warning, tr("Replace background"),
            tr("The page limit is reached. Importing will replace the current background and remove all annotations on this page."),
            QMessageBox::Yes | QMessageBox::Cancel, this);
        box->setObjectName(QStringLiteral("whiteboardReplaceConfirmation"));
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setWindowModality(Qt::WindowModal);
        box->button(QMessageBox::Yes)->setObjectName(QStringLiteral("whiteboardReplaceConfirm"));
        box->button(QMessageBox::Cancel)->setObjectName(QStringLiteral("whiteboardReplaceCancel"));
        box->setDefaultButton(QMessageBox::Cancel);
        box->setMinimumSize(500, 210);
        AppTheme::setTone(*box, AppTheme::Tone::Light);
        connect(box, &QMessageBox::finished, this, [openImportFilePicker](int result) mutable {
            if (result == QMessageBox::Yes) {
                openImportFilePicker();
            }
        });
        box->open();
        return;
    }
    openImportFilePicker();
}

void WhiteboardPanel::ensureActiveBackground() {
    const auto &id = document_.page().backgroundAssetId;
    if (id.empty() || canvas_->hasBackgroundImage(id) || decodeWorker_ ||
        failedAssets_.contains(QString::fromStdString(id))) {
        updateEditingState();
        return;
    }
    const auto key = QString::fromStdString(id);
    const auto encoded = assetBytes_.value(key).toByteArray();
    if (encoded.isEmpty()) {
        updateEditingState();
        return;
    }
    const auto decoded = std::make_shared<WhiteboardImageResult>();
    decodingAssetId_ = key;
    decodeWorker_ = QThread::create([key, encoded, decoded] {
        *decoded = decodeWhiteboardAssetBytes(key, encoded);
    });
    decodeWorker_->setParent(this);
    connect(decodeWorker_, &QThread::finished, this, [this, decoded, key] {
        decodeWorker_->wait();
        decodeWorker_->deleteLater();
        decodeWorker_ = nullptr;
        decodingAssetId_.clear();
        bool dimensionsMatch = decoded->ok();
        if (dimensionsMatch) {
            for (const auto &page : document_.pages()) {
                if (page.backgroundAssetId != decoded->asset.id) continue;
                if (qRound(page.width) != decoded->image.width() ||
                    qRound(page.height) != decoded->image.height()) dimensionsMatch = false;
            }
        }
        if (dimensionsMatch) {
            canvas_->setBackgroundImage(decoded->asset.id, decoded->image);
        } else {
            failedAssets_.insert(key);
            setStatusText(tr("The image background failed integrity validation."));
        }
        updateEditingState();
        ensureActiveBackground();
        refreshControls();
    });
    decodeWorker_->start();
    updateEditingState();
}

void WhiteboardPanel::updateEditingState() {
    const auto &id = document_.page().backgroundAssetId;
    const bool backgroundReady = id.empty() || canvas_->hasBackgroundImage(id);
    canEdit_ = projectedCanEdit_ && backgroundReady;
    canvas_->setEditingEnabled(canEdit_);
}

QString WhiteboardPanel::imageErrorText(WhiteboardImageError error) const {
    switch (error) {
    case WhiteboardImageError::InputTooLarge:
        return tr("The image file exceeds the 8 MiB limit.");
    case WhiteboardImageError::UnsupportedFormat:
        return tr("Only PNG and JPEG image content is supported.");
    case WhiteboardImageError::InvalidDimensions:
        return tr("The image dimensions are unsupported (320x180 to 4096x4096, at most 16 MP).");
    case WhiteboardImageError::OutputTooLarge:
        return tr("The standardized PNG exceeds the 8 MiB limit.");
    case WhiteboardImageError::IntegrityFailed:
        return tr("The image failed integrity validation.");
    case WhiteboardImageError::DecodeFailed:
        return tr("The image could not be decoded.");
    default:
        return tr("The image file could not be read.");
    }
}
} // namespace MeetingUI
