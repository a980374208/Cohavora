// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/window/app_dialog.h"

#include "src/platform/uia_window_cleanup.h"
#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"
#include "src/ui/frameless_dialog_frame.h"
#include "src/ui/style/design_tokens.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDynamicPropertyChangeEvent>
#include <QtCore/QEvent>
#include <QtGui/QHideEvent>
#include <QtGui/QIconEngine>
#include <QtGui/QKeyEvent>
#include <QtGui/QPaintEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPalette>
#include <QtGui/QScreen>
#include <QtGui/QShowEvent>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QApplication>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLayout>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <utility>

namespace MeetingUI::Window {
namespace {

constexpr int kTitleBarHeight = 40;
constexpr int kChromeButtonSize = 28;
constexpr int kChromeIconSize = 14;
constexpr int kResizeMargin = 6;

class MinimizeIconEngine final : public QIconEngine {
public:
  QIconEngine *clone() const override { return new MinimizeIconEngine(); }

  void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode,
             QIcon::State) override {
    painter->save();
    const int side = std::min(rect.width(), rect.height());
    painter->translate(rect.x() + (rect.width() - side) / 2.0,
                       rect.y() + (rect.height() - side) / 2.0);
    painter->scale(side / 24.0, side / 24.0);
    painter->setRenderHint(QPainter::Antialiasing, true);
    const QColor color =
        mode == QIcon::Selected
            ? AppTheme::color(AppTheme::ColorRole::OnAccent)
            : (mode == QIcon::Disabled
                   ? AppTheme::color(AppTheme::ColorRole::TextMuted)
                   : QApplication::palette().color(QPalette::Active,
                                                   QPalette::WindowText));
    painter->setPen(
        QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->drawLine(QPointF(6.0, 12.0), QPointF(18.0, 12.0));
    painter->restore();
  }

  QPixmap pixmap(const QSize &size, QIcon::Mode mode,
                 QIcon::State state) override {
    QPixmap result(size);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    paint(&painter, QRect(QPoint(), size), mode, state);
    return result;
  }
};

class BorderInsetWatcher final : public QObject {
public:
  explicit BorderInsetWatcher(QWidget &dialog,
                              std::function<void()> onBorderChanged)
      : QObject(&dialog),
        dialog_(&dialog),
        onBorderChanged_(std::move(onBorderChanged)) {
    dialog.installEventFilter(this);
  }

protected:
  bool eventFilter(QObject *watched, QEvent *event) override {
    if (watched == dialog_ && event &&
        event->type() == QEvent::DynamicPropertyChange) {
      const auto *prop =
          static_cast<const QDynamicPropertyChangeEvent *>(event);
      if (prop &&
          prop->propertyName() == QByteArrayLiteral("framelessSquareBorder")) {
        if (onBorderChanged_)
          onBorderChanged_();
      }
    }
    return QObject::eventFilter(watched, event);
  }

private:
  QPointer<QWidget> dialog_;
  std::function<void()> onBorderChanged_;
};

} // namespace

AppDialog::AppDialog(QWidget *parent, AppDialogOptions options)
    : QDialog(parent), options_(options) {
  Style::setSurfaceRole(*this, Style::SurfaceRole::WindowRoot);
  AppTheme::markStyleMigrated(*this);

  Qt::WindowFlags flags = windowFlags();
  flags &= ~Qt::WindowContextHelpButtonHint;
  flags |= Qt::FramelessWindowHint;
  if (options_.showMinimizeButton)
    flags |= Qt::WindowMinimizeButtonHint;
  else
    flags &= ~Qt::WindowMinimizeButtonHint;
  if (options_.showMaximizeButton)
    flags |= Qt::WindowMaximizeButtonHint;
  else
    flags &= ~Qt::WindowMaximizeButtonHint;
  setWindowFlags(flags);
  setSizeGripEnabled(false);
  setObjectName(QStringLiteral("appDialog"));

  if (options_.enableEffectBackdrop) {
    surfaceHost_ = new AppSurfaceHost(this, options_.effectScene,
                                      options_.coverage, this);
    const float r = static_cast<float>(std::max(0, options_.cornerRadius));
    surfaceHost_->setCornerRadii({r, r, r, r});
  }

  auto *rootLayout = new QVBoxLayout(this);
  rootLayout->setContentsMargins(0, 0, 0, 0);
  rootLayout->setSpacing(0);

  if (options_.useBuiltInTitleBar) {
    titleBar_ = new QWidget(this);
    titleBar_->setObjectName(QStringLiteral("appDialogTitleBar"));
    Style::setSurfaceRole(*titleBar_, Style::SurfaceRole::HeaderBar);
    titleBar_->setFixedHeight(kTitleBarHeight);

    auto *titleLayout = new QHBoxLayout(titleBar_);
    titleLayout->setContentsMargins(16, 0, 8, 0);
    titleLayout->setSpacing(4);

    titleLabel_ = new QLabel(titleBar_);
    titleLabel_->setObjectName(QStringLiteral("appDialogTitleLabel"));
    Style::setTypographyRole(*titleLabel_, Style::TypographyRole::Subtitle);
    titleLabel_->setFont(Style::fontFor(Style::TypographyRole::Subtitle));
    titleLabel_->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    titleLabel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    titleLayout->addWidget(titleLabel_, 1);

    auto makeChromeButton = [this](const QString &objName) {
      auto *btn = new QPushButton(titleBar_);
      btn->setObjectName(objName);
      Style::setControlRole(*btn, Style::ControlRole::IconButton);
      Style::setSizeVariant(*btn, Style::SizeVariant::Compact);
      btn->setFixedSize(kChromeButtonSize, kChromeButtonSize);
      btn->setIconSize(QSize(kChromeIconSize, kChromeIconSize));
      btn->setAutoDefault(false);
      btn->setDefault(false);
      btn->setFocusPolicy(Qt::TabFocus);
      btn->setCursor(Qt::PointingHandCursor);
      return btn;
    };

    if (options_.showMinimizeButton) {
      minButton_ = makeChromeButton(QStringLiteral("appDialogMinButton"));
      minButton_->setIcon(QIcon(new MinimizeIconEngine()));
      connect(minButton_, &QPushButton::clicked, this, &QWidget::showMinimized);
      titleLayout->addWidget(minButton_, 0, Qt::AlignVCenter);
    }

    if (options_.showMaximizeButton) {
      maxButton_ = makeChromeButton(QStringLiteral("appDialogMaxButton"));
      maxButton_->setIcon(AppTheme::icon(AppTheme::Icon::Expand));
      connect(maxButton_, &QPushButton::clicked, this, [this] {
        if (isMaximized()) {
          showNormal();
        } else {
          showMaximized();
        }
      });
      titleLayout->addWidget(maxButton_, 0, Qt::AlignVCenter);
    }

    if (options_.showCloseButton) {
      closeButton_ = makeChromeButton(QStringLiteral("appDialogCloseButton"));
      closeButton_->setIcon(AppTheme::icon(AppTheme::Icon::Close));
      connect(closeButton_, &QPushButton::clicked, this, &QWidget::close);
      titleLayout->addWidget(closeButton_, 0, Qt::AlignVCenter);
    }

    rootLayout->addWidget(titleBar_, 0);
  }

  contentContainer_ = new QWidget(this);
  contentContainer_->setObjectName(
      options_.adaptiveScroll ? QStringLiteral("adaptiveDialogContent")
                              : QStringLiteral("appDialogContent"));
  contentContainer_->setAutoFillBackground(false);
  Style::setSurfaceRole(*contentContainer_,
                        Style::SurfaceRole::ContentTransparent);

  contentLayout_ = new QVBoxLayout(contentContainer_);
  contentLayout_->setContentsMargins(20, 16, 20, 16);
  contentLayout_->setSpacing(12);

  if (options_.adaptiveScroll) {
    auto *scrollArea = new QScrollArea(this);
    scrollArea->setObjectName(QStringLiteral("adaptiveDialogScroll"));
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFocusPolicy(Qt::NoFocus);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scrollArea->setAutoFillBackground(false);
    Style::setSurfaceRole(*scrollArea, Style::SurfaceRole::ContentTransparent);
    if (auto *vp = scrollArea->viewport()) {
      vp->setAutoFillBackground(false);
      Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
    }
    scrollArea->setWidget(contentContainer_);
    contentContainer_->setAutoFillBackground(false);
    if (auto *vp = scrollArea->viewport()) {
      vp->setAutoFillBackground(false);
    }
    rootLayout->addWidget(scrollArea, 1);
  } else {
    rootLayout->addWidget(contentContainer_, 1);
  }

  footerBar_ = new QWidget(this);
  footerBar_->setObjectName(QStringLiteral("appDialogFooterBar"));
  footerBar_->setAutoFillBackground(false);
  Style::setSurfaceRole(*footerBar_, Style::SurfaceRole::ContentTransparent);

  footerLayout_ = new QHBoxLayout(footerBar_);
  footerLayout_->setContentsMargins(20, 8, 20, 16);
  footerLayout_->setSpacing(10);
  footerLayout_->addStretch(1);
  footerBar_->setVisible(false);
  rootLayout->addWidget(footerBar_, 0);

  const QSize targetSize =
      (options_.preferredSize.isValid() && !options_.preferredSize.isEmpty())
          ? options_.preferredSize
          : QSize(540, 440);
  setMinimumSize(std::min(280, targetSize.width()),
                 std::min(180, targetSize.height()));
  resize(targetSize);

  const QPointer<AppDialog> selfGuard(this);
  const QPointer<QWidget> titleBarGuard(titleBar_);
  FramelessDialogFrameOptions frameOptions;
  frameOptions.radius = std::max(0, options_.cornerRadius);
  frameOptions.resizable = options_.resizable;
  frameOptions.resizeMargin = options_.resizable ? kResizeMargin : 0;
  frameOptions.captionHitTest = [selfGuard, titleBarGuard](QPoint point) {
    if (!selfGuard) {
      return false;
    }
    if (selfGuard->captionHitTestOverride_) {
      return selfGuard->captionHitTestOverride_(point);
    }
    if (!titleBarGuard || !titleBarGuard->isVisibleTo(selfGuard)) {
      return false;
    }
    const QPoint local = titleBarGuard->mapFrom(selfGuard, point);
    if (!titleBarGuard->rect().contains(local)) {
      return false;
    }
    for (QWidget *hit = titleBarGuard->childAt(local);
         hit && hit != titleBarGuard; hit = hit->parentWidget()) {
      if (qobject_cast<QAbstractButton *>(hit) ||
          hit->focusPolicy() != Qt::NoFocus) {
        return false;
      }
    }
    return true;
  };
  installFramelessDialogFrame(*this, std::move(frameOptions));

  auto syncBorderInset = [this, rootLayout] {
    const bool square = property("framelessSquareBorder").toBool() &&
                        !isMaximized() && !isFullScreen();
    const int inset = square ? 1 : 0;
    rootLayout->setContentsMargins(inset, inset, inset, inset);
    if (surfaceHost_)
      surfaceHost_->syncLayout();
  };
  syncBorderInset();
  new BorderInsetWatcher(*this, syncBorderInset);

  AppTheme::observeChanges(*this, [this] {
    if (titleBar_)
      titleBar_->update();
    for (auto *btn : {minButton_, maxButton_, closeButton_}) {
      if (btn)
        btn->update();
    }
    update();
  });

  retranslateUi();
}

AppDialog::~AppDialog() {
  restorePreviousFocus();
  MeetingUI::Platform::DisconnectUiaForWidgetTree(this);
  MeetingUI::Platform::ScheduleUiaIdleCleanup();
}

void AppDialog::setDialogTitle(const QString &title) {
  setWindowTitle(title);
  syncTitleBarText();
}

void AppDialog::setCaptionHitTestOverride(std::function<bool(QPoint)> hitTest) {
  captionHitTestOverride_ = std::move(hitTest);
}

QPushButton *AppDialog::addActionButton(const QString &text,
                                        Style::ControlRole role,
                                        bool isDefault) {
  auto *button = new QPushButton(text, footerBar_);
  Style::setControlRole(*button, role);
  button->setAccessibleName(text);
  button->setCursor(Qt::PointingHandCursor);
  button->setAutoDefault(isDefault);
  button->setDefault(isDefault);
  if (footerLayout_)
    footerLayout_->addWidget(button);
  if (footerBar_ && !footerBar_->isVisible())
    footerBar_->setVisible(true);
  return button;
}

void AppDialog::setFooterVisible(bool visible) {
  if (footerBar_)
    footerBar_->setVisible(visible);
}

void AppDialog::retranslateUi() {
  if (minButton_) {
    const QString text = QCoreApplication::translate("MeetingUI", "Minimize");
    minButton_->setToolTip(text);
    minButton_->setAccessibleName(text);
  }
  if (maxButton_) {
    const QString text =
        isMaximized() ? QCoreApplication::translate("MeetingUI", "Restore")
                      : QCoreApplication::translate("MeetingUI", "Maximize");
    maxButton_->setToolTip(text);
    maxButton_->setAccessibleName(text);
    maxButton_->setIcon(AppTheme::icon(
        isMaximized() ? AppTheme::Icon::RestoreWindow : AppTheme::Icon::Expand));
  }
  if (closeButton_) {
    const QString text = QCoreApplication::translate("MeetingUI", "Close");
    closeButton_->setToolTip(text);
    closeButton_->setAccessibleName(text);
  }
  syncTitleBarText();
}

void AppDialog::changeEvent(QEvent *event) {
  QDialog::changeEvent(event);
  if (!event)
    return;
  switch (event->type()) {
  case QEvent::LanguageChange:
    retranslateUi();
    break;
  case QEvent::WindowTitleChange:
    syncTitleBarText();
    break;
  case QEvent::WindowStateChange: {
    const bool square = property("framelessSquareBorder").toBool() &&
                        !isMaximized() && !isFullScreen();
    const int inset = square ? 1 : 0;
    if (auto *root = layout())
      root->setContentsMargins(inset, inset, inset, inset);
    if (maxButton_) {
      const QString text =
          isMaximized() ? QCoreApplication::translate("MeetingUI", "Restore")
                        : QCoreApplication::translate("MeetingUI", "Maximize");
      maxButton_->setToolTip(text);
      maxButton_->setAccessibleName(text);
      maxButton_->setIcon(AppTheme::icon(
          isMaximized() ? AppTheme::Icon::RestoreWindow
                        : AppTheme::Icon::Expand));
    }
    break;
  }
  default:
    break;
  }
}

void AppDialog::keyPressEvent(QKeyEvent *event) {
  if (event && event->key() == Qt::Key_Escape &&
      event->modifiers() == Qt::NoModifier) {
    reject();
    event->accept();
    return;
  }
  QDialog::keyPressEvent(event);
}

void AppDialog::paintEvent(QPaintEvent *event) {
  Q_UNUSED(event);
  const QRect body = contentsRect();
  if (body.isEmpty())
    return;
  QPainter p(this);
  const bool squareFallback = property("framelessSquareBorder").toBool();
  const bool nativeOpaque = property("nativeOpaqueFrameless").toBool() ||
                            !testAttribute(Qt::WA_TranslucentBackground);
  const int radius =
      (isMaximized() || isFullScreen() || squareFallback || nativeOpaque)
          ? 0
          : std::max(0, options_.cornerRadius);
  const Style::GlassPalette gp = Style::resolveGlassPalette();
  if (radius > 0) {
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath windowPath;
    windowPath.addRoundedRect(QRectF(body), radius, radius);
    p.fillPath(windowPath, gp.windowRoot);
  } else {
    p.fillRect(body, gp.windowRoot);
  }
  if (squareFallback && !isMaximized() && !isFullScreen()) {
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(gp.border, 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
  }
}

void AppDialog::showEvent(QShowEvent *event) {
  if (!event || !event->spontaneous()) {
    if (QWidget *focused = QApplication::focusWidget()) {
      if (focused != this && !this->isAncestorOf(focused)) {
        previousFocus_ = focused;
      }
    }
    if (options_.adaptiveScroll) {
      if (auto *scr = screen() ? screen() : QGuiApplication::primaryScreen()) {
        const QSize limit = scr->availableGeometry().size() - QSize(32, 64);
        if (limit.width() > 0 && limit.height() > 0 &&
            (width() > limit.width() || height() > limit.height())) {
          resize(size().boundedTo(limit));
        }
      }
    }
  }
  QDialog::showEvent(event);
  if (surfaceHost_) {
    surfaceHost_->syncLayout();
    if (auto *layer = surfaceHost_->effectLayer())
      layer->lower();
  }
}

void AppDialog::hideEvent(QHideEvent *event) {
  QDialog::hideEvent(event);
  if (!event || !event->spontaneous()) {
    restorePreviousFocus();
  }
}

void AppDialog::syncTitleBarText() {
  const QString title = windowTitle();
  if (titleLabel_)
    titleLabel_->setText(title);
  if (accessibleName().isEmpty() && !title.isEmpty())
    setAccessibleName(title);
}

void AppDialog::restorePreviousFocus() {
  QPointer<QWidget> target = previousFocus_;
  previousFocus_.clear();
  if (!isModal()) {
    QWidget *active = QApplication::activeWindow();
    if (active && active != this)
      return;
  }
  if (!target || !target->isVisible() || !target->isEnabled())
    return;
  QWidget *targetWin = target->window();
  if (!targetWin || !targetWin->isVisible())
    return;
  if (targetWin != this && !targetWin->isActiveWindow())
    targetWin->activateWindow();
  target->setFocus(Qt::OtherFocusReason);
}

} // namespace MeetingUI::Window
