// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/style/cohavora_style.h"

#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QEvent>
#include <QtCore/QVariant>
#include <QtGui/QPainter>
#include <QtGui/QPalette>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QAbstractScrollArea>
#include <QtWidgets/QAbstractSlider>
#include <QtWidgets/QAbstractSpinBox>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QFrame>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QInputDialog>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QProgressBar>
#include <QtWidgets/QProgressDialog>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QRadioButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QSlider>
#include <QtWidgets/QSplitter>
#include <QtWidgets/QStyleFactory>
#include <QtWidgets/QStyleOption>
#include <QtWidgets/QTabBar>
#include <QtWidgets/QTextEdit>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QWidget>
#include <algorithm>
#include <cmath>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#endif

namespace MeetingUI::Style {
namespace {

constexpr const char *kPropStyledFont = "cohavoraStyledFont";
constexpr const char *kPropStyledPalette = "cohavoraStyledPalette";
constexpr const char *kPropCheckInverted = "cohavoraCheckInverted";
constexpr const char *kPropFilterInstalled = "cohavoraEventFilter";

QColor lerpColor(const QColor &a, const QColor &b, qreal t) {
  const qreal k = std::clamp(t, 0.0, 1.0);
  const qreal inv = 1.0 - k;
  return QColor::fromRgbF(
      a.redF() * inv + b.redF() * k,
      a.greenF() * inv + b.greenF() * k,
      a.blueF() * inv + b.blueF() * k,
      a.alphaF() * inv + b.alphaF() * k);
}

QColor withAlpha(QColor c, qreal alpha) {
  c.setAlphaF(std::clamp(alpha, 0.0, 1.0));
  return c;
}

bool isPopupClass(const QWidget *widget) {
  if (!widget) {
    return false;
  }
  return qobject_cast<const QMenu *>(widget) != nullptr ||
         widget->inherits("QComboBoxPrivateContainer") ||
         widget->inherits("QTipLabel");
}

bool isInteractiveControl(const QWidget *widget) {
  if (!widget) {
    return false;
  }
  return qobject_cast<const QAbstractButton *>(widget) != nullptr ||
         qobject_cast<const QComboBox *>(widget) != nullptr ||
         qobject_cast<const QAbstractSlider *>(widget) != nullptr ||
         qobject_cast<const QScrollBar *>(widget) != nullptr ||
         qobject_cast<const QLineEdit *>(widget) != nullptr ||
         qobject_cast<const QAbstractSpinBox *>(widget) != nullptr ||
         qobject_cast<const QTabBar *>(widget) != nullptr;
}

bool isEmbeddedLineEdit(const QWidget *widget) {
  if (!widget || !qobject_cast<const QLineEdit *>(widget)) {
    return false;
  }
  const QWidget *parent = widget->parentWidget();
  return parent && (qobject_cast<const QComboBox *>(parent) != nullptr ||
                    qobject_cast<const QAbstractSpinBox *>(parent) != nullptr);
}

SizeVariant effectiveSizeVariant(const QWidget *widget) {
  if (!widget) {
    return SizeVariant::Normal;
  }
  if (widget->property(kPropSizeVariant).isValid()) {
    return sizeVariant(*widget);
  }
  if (widget->property("uiStyle").toByteArray() == "compact-choice") {
    return SizeVariant::Compact;
  }
  return SizeVariant::Normal;
}

ControlRole effectiveControlRole(const QWidget *widget) {
  if (!widget) {
    return ControlRole::Default;
  }
  if (widget->property(kPropControlRole).isValid()) {
    return controlRole(*widget);
  }
  const QByteArray legacyRole = widget->property("meetingUiRole").toByteArray();
  if (legacyRole == "primary") {
    return ControlRole::Primary;
  }
  if (legacyRole == "secondary") {
    return ControlRole::Secondary;
  }
  if (legacyRole == "danger") {
    return ControlRole::Danger;
  }
  if (legacyRole == "link") {
    return ControlRole::Link;
  }
  const QByteArray uiStyle = widget->property("uiStyle").toByteArray();
  if (uiStyle == "compact-choice") {
    return ControlRole::CompactChoice;
  }
  if (uiStyle == "meeting-room-window-pinbtn-2-active") {
    return ControlRole::Primary;
  }
  if (uiStyle == "meeting-main-window-closebtn") {
    return ControlRole::Ghost;
  }
  return ControlRole::Default;
}

SemanticState effectiveSemanticState(const QWidget *widget) {
  if (!widget) {
    return SemanticState::Normal;
  }
  if (widget->property(kPropSemanticState).isValid()) {
    return semanticState(*widget);
  }
  const QByteArray uiStyle = widget->property("uiStyle").toByteArray();
  if (uiStyle == "settings-dialog-audiostatus-2-active") {
    return SemanticState::Success;
  }
  if (uiStyle == "settings-dialog-audiostatus" ||
      uiStyle == "settings-dialog-previewmessage-active") {
    return SemanticState::Danger;
  }
  return SemanticState::Normal;
}

QColor colorForSemanticState(SemanticState state) {
  switch (state) {
  case SemanticState::Success:
    return AppTheme::color(AppTheme::ColorRole::Success);
  case SemanticState::Warning:
    return AppTheme::color(AppTheme::ColorRole::Warning);
  case SemanticState::Danger:
    return AppTheme::color(AppTheme::ColorRole::Danger);
  case SemanticState::Muted:
    return AppTheme::color(AppTheme::ColorRole::TextMuted);
  case SemanticState::Accent:
    return AppTheme::color(AppTheme::ColorRole::Accent);
  case SemanticState::Normal:
  default:
    return AppTheme::color(AppTheme::ColorRole::Text);
  }
}

void drawDirectionChevron(QPainter *painter, const QRectF &rect,
                          Qt::ArrowType arrow, const QColor &color) {
  if (!painter || rect.isEmpty()) {
    return;
  }
  if (arrow == Qt::UpArrow || arrow == Qt::DownArrow) {
    Primitives::drawChevron(*painter, rect, arrow == Qt::UpArrow, color);
    return;
  }
  painter->save();
  painter->setRenderHint(QPainter::Antialiasing, true);
  painter->setPen(
      QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  painter->setBrush(Qt::NoBrush);
  const qreal cx = rect.center().x();
  const qreal cy = rect.center().y();
  const qreal halfH = std::min(rect.width(), rect.height()) * 0.28;
  const qreal halfW = halfH * 0.55;
  if (arrow == Qt::LeftArrow) {
    const QPointF pts[3] = {{cx + halfW, cy - halfH},
                            {cx - halfW, cy},
                            {cx + halfW, cy + halfH}};
    painter->drawPolyline(pts, 3);
  } else if (arrow == Qt::RightArrow) {
    const QPointF pts[3] = {{cx - halfW, cy - halfH},
                            {cx + halfW, cy},
                            {cx - halfW, cy + halfH}};
    painter->drawPolyline(pts, 3);
  }
  painter->restore();
}

void drawCheckGlyph(QPainter *painter, const QRectF &rect, const QColor &color) {
  if (!painter || rect.isEmpty()) {
    return;
  }
  painter->save();
  painter->setRenderHint(QPainter::Antialiasing, true);
  painter->setPen(
      QPen(color, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  painter->setBrush(Qt::NoBrush);
  const qreal s = std::min(rect.width(), rect.height());
  const qreal left = rect.center().x() - s * 0.5;
  const qreal top = rect.center().y() - s * 0.5;
  const QPointF pts[3] = {
      {left + s * 0.22, top + s * 0.52},
      {left + s * 0.42, top + s * 0.72},
      {left + s * 0.78, top + s * 0.28},
  };
  painter->drawPolyline(pts, 3);
  painter->restore();
}

} // namespace

CohavoraStyle::CohavoraStyle()
    : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion"))),
      animator_(new StyleAnimator(this)) {}

CohavoraStyle::~CohavoraStyle() = default;

void CohavoraStyle::polish(QWidget *widget) {
  QProxyStyle::polish(widget);
  if (!widget) {
    return;
  }

  const SurfaceRole sr = surfaceRole(*widget);
  if (sr != SurfaceRole::None && sr != SurfaceRole::MediaCanvasExcluded) {
    widget->setAttribute(Qt::WA_StyledBackground, true);
    if (sr != SurfaceRole::WindowRoot) {
      widget->setAutoFillBackground(false);
    }
    if (sr == SurfaceRole::ContentTransparent) {
      if (auto *sa = qobject_cast<QScrollArea *>(widget)) {
        if (auto *vp = sa->viewport()) {
          vp->setAutoFillBackground(false);
        }
        if (auto *inner = sa->widget();
            inner && surfaceRole(*inner) == SurfaceRole::ContentTransparent) {
          inner->setAutoFillBackground(false);
        }
      }
    }
  }

  const TypographyRole tRole = typographyRole(*widget);
  const QFont &targetFont = fontFor(tRole);
  const bool hasStyledFont = widget->property(kPropStyledFont).isValid();
  if (!widget->testAttribute(Qt::WA_SetFont)) {
    bool ancestorExplicitFont = false;
    if (!widget->property(kPropTypographyRole).isValid()) {
      for (const QWidget *p = widget->parentWidget(); p; p = p->parentWidget()) {
        if (p->testAttribute(Qt::WA_SetFont) &&
            !p->property(kPropStyledFont).isValid()) {
          ancestorExplicitFont = true;
          break;
        }
      }
    }
    if (!ancestorExplicitFont) {
      widget->setProperty(kPropStyledFont, static_cast<int>(tRole));
      widget->setFont(targetFont);
    }
  } else if (hasStyledFont) {
    const auto prevRole =
        static_cast<TypographyRole>(widget->property(kPropStyledFont).toInt());
    if (prevRole != tRole) {
      const QFont &prevFont = fontFor(prevRole);
      const QFont cur = widget->font();
      const bool matchesPreviousStyle =
          (cur.pixelSize() == prevFont.pixelSize()) &&
          (cur.weight() == prevFont.weight());
      if (matchesPreviousStyle ||
          widget->property(kPropTypographyRole).isValid()) {
        widget->setProperty(kPropStyledFont, static_cast<int>(tRole));
        widget->setFont(targetFont);
      } else {
        widget->setProperty(kPropStyledFont, QVariant());
      }
    }
  }

  applySemanticPalette(widget);

  if (auto *header = qobject_cast<QHeaderView *>(widget)) {
    if (auto *vp = header->viewport()) {
      vp->setAutoFillBackground(false);
      vp->setAttribute(Qt::WA_OpaquePaintEvent, false);
    }
  }

  if (auto *btn = qobject_cast<QAbstractButton *>(widget)) {
    if (btn->isCheckable() &&
        animator_->peek(widget, StyleAnimator::Channel::Check, -1.0) < 0.0) {
      widget->setProperty(kPropCheckInverted, btn->isChecked());
    }
  }

  const bool interactive = isInteractiveControl(widget);
  const bool popup = isPopupClass(widget);
  if (interactive) {
    widget->setAttribute(Qt::WA_Hover, true);
  }
  if (interactive || popup || widget->property(kPropStyledPalette).toBool()) {
    if (!widget->property(kPropFilterInstalled).toBool()) {
      widget->setProperty(kPropFilterInstalled, true);
      widget->removeEventFilter(this);
      widget->installEventFilter(this);
    }
  }
}

void CohavoraStyle::unpolish(QWidget *widget) {
  if (!widget) {
    return;
  }
  animator_->detach(widget);
  if (widget->property(kPropFilterInstalled).toBool()) {
    widget->removeEventFilter(this);
    widget->setProperty(kPropFilterInstalled, QVariant());
  }
  QProxyStyle::unpolish(widget);
}

void CohavoraStyle::polish(QPalette &palette) {
  const auto assign = [&](QPalette::ColorRole target,
                          AppTheme::ColorRole source) {
    palette.setColor(QPalette::All, target, AppTheme::color(source));
  };
  assign(QPalette::Window, AppTheme::ColorRole::Window);
  assign(QPalette::WindowText, AppTheme::ColorRole::Text);
  assign(QPalette::Base, AppTheme::ColorRole::Surface);
  assign(QPalette::AlternateBase, AppTheme::ColorRole::SurfaceAlt);
  assign(QPalette::Text, AppTheme::ColorRole::Text);
  assign(QPalette::Button, AppTheme::ColorRole::SurfaceAlt);
  assign(QPalette::ButtonText, AppTheme::ColorRole::Text);
  assign(QPalette::Highlight, AppTheme::ColorRole::AccentSoft);
  assign(QPalette::HighlightedText, AppTheme::ColorRole::Accent);
  assign(QPalette::ToolTipBase, AppTheme::ColorRole::Surface);
  assign(QPalette::ToolTipText, AppTheme::ColorRole::Text);
  assign(QPalette::Link, AppTheme::ColorRole::Accent);
  assign(QPalette::LinkVisited, AppTheme::ColorRole::Success);
  assign(QPalette::Mid, AppTheme::ColorRole::Border);
  assign(QPalette::Dark, AppTheme::ColorRole::Border);
  assign(QPalette::Light, AppTheme::ColorRole::Surface);
  assign(QPalette::BrightText, AppTheme::ColorRole::Danger);

  const QColor muted = AppTheme::color(AppTheme::ColorRole::TextMuted);
  for (const auto role :
       {QPalette::WindowText, QPalette::Text, QPalette::ButtonText,
        QPalette::HighlightedText, QPalette::PlaceholderText}) {
    palette.setColor(QPalette::Disabled, role, muted);
  }
  palette.setColor(QPalette::Active, QPalette::PlaceholderText, muted);
  palette.setColor(QPalette::Inactive, QPalette::PlaceholderText, muted);
}

int CohavoraStyle::pixelMetric(PixelMetric metric, const QStyleOption *option,
                               const QWidget *widget) const {
  const ControlMetrics m = metricsFor(effectiveSizeVariant(widget));
  const ControlRole role = effectiveControlRole(widget);

  switch (metric) {
  case PM_ButtonMargin:
    return m.hPad;
  case PM_ButtonShiftHorizontal:
  case PM_ButtonShiftVertical:
    return 0;
  case PM_DefaultFrameWidth:
  case PM_SpinBoxFrameWidth:
  case PM_ComboBoxFrameWidth:
    return m.borderWidth;
  case PM_IndicatorWidth:
    if (role == ControlRole::Switch) {
      return 40;
    }
    return effectiveSizeVariant(widget) == SizeVariant::Compact
               ? 14
               : (effectiveSizeVariant(widget) == SizeVariant::Large ? 18 : 16);
  case PM_IndicatorHeight:
    if (role == ControlRole::Switch) {
      return 22;
    }
    return effectiveSizeVariant(widget) == SizeVariant::Compact
               ? 14
               : (effectiveSizeVariant(widget) == SizeVariant::Large ? 18 : 16);
  case PM_ExclusiveIndicatorWidth:
  case PM_ExclusiveIndicatorHeight:
    return effectiveSizeVariant(widget) == SizeVariant::Compact
               ? 14
               : (effectiveSizeVariant(widget) == SizeVariant::Large ? 18 : 16);
  case PM_CheckBoxLabelSpacing:
  case PM_RadioButtonLabelSpacing:
    return 8;
  case PM_ScrollBarExtent:
    return m.scrollBarWidth;
  case PM_ScrollBarSliderMin:
    return 24;
  case PM_SliderThickness:
    return std::max(m.sliderHandleSize + 6, 22);
  case PM_SliderControlThickness:
  case PM_SliderLength:
    return m.sliderHandleSize;
  case PM_ButtonIconSize:
    return m.iconSize;
  case PM_MenuPanelWidth:
    return 1;
  case PM_MenuHMargin:
  case PM_MenuVMargin:
    return 4;
  case PM_SubMenuOverlap:
    return -2;
  case PM_FocusFrameHMargin:
  case PM_FocusFrameVMargin:
    return m.focusWidth;
  case PM_SplitterWidth:
    return 4;
  case PM_TabBarTabHSpace:
    return 20;
  case PM_TabBarTabVSpace:
    return 10;
  case PM_TabBarTabOverlap:
    return 0;
  case PM_ToolTipLabelFrameWidth:
    return 6;
  default:
    return QProxyStyle::pixelMetric(metric, option, widget);
  }
}

QSize CohavoraStyle::sizeFromContents(ContentsType type,
                                      const QStyleOption *option,
                                      const QSize &contentsSize,
                                      const QWidget *widget) const {
  const ControlMetrics m = metricsFor(effectiveSizeVariant(widget));
  const ControlRole role = effectiveControlRole(widget);
  QSize sz = QProxyStyle::sizeFromContents(type, option, contentsSize, widget);

  switch (type) {
  case CT_PushButton: {
    const auto *btn = qstyleoption_cast<const QStyleOptionButton *>(option);
    const bool iconOnly =
        btn && btn->text.isEmpty() && !btn->icon.isNull();
    const bool isPill = widget && widget->property("cohavoraPill").toBool();
    const bool accentPill =
        widget && widget->property("cohavoraAccentPill").toBool();
    const auto *abstractBtn = qobject_cast<const QAbstractButton *>(widget);
    const bool mayPaintDemiBold =
        accentPill ||
        role == ControlRole::SegmentedTab ||
        (role == ControlRole::Secondary && abstractBtn && abstractBtn->isCheckable());
    int contentW = contentsSize.width();
    if (btn && !btn->text.isEmpty() && mayPaintDemiBold) {
      QFont boldFont = widget ? widget->font() : QApplication::font();
      boldFont.setWeight(QFont::DemiBold);
      const QFontMetrics boldFm(boldFont);
      const int boldTextW =
          boldFm.size(Qt::TextShowMnemonic, btn->text).width();
      int iconExtra = 0;
      if (!btn->icon.isNull()) {
        const QSize iconSz = btn->iconSize.isValid()
            ? btn->iconSize
            : QSize(m.iconSize, m.iconSize);
        iconExtra = iconSz.width() + 6;
      }
      contentW = std::max(contentW, boldTextW + iconExtra + 4);
    }
    const int extraPad = isPill ? (m.hPad + 4) : m.hPad;
    if (iconOnly || role == ControlRole::IconButton) {
      sz.setWidth(std::max(contentsSize.width() + 8, m.height));
    } else {
      sz.setWidth(std::max(sz.width(), contentW + extraPad * 2));
    }
    sz.setHeight(std::max(sz.height(), m.height));
    return sz;
  }
  case CT_ToolButton: {
    const auto *tb = qstyleoption_cast<const QStyleOptionToolButton *>(option);
    const bool hasText = tb && !tb->text.isEmpty() &&
                         tb->toolButtonStyle != Qt::ToolButtonIconOnly;
    sz.setWidth(hasText ? std::max(sz.width(), contentsSize.width() + m.hPad)
                        : std::max(sz.width(), m.height));
    sz.setHeight(std::max(sz.height(), m.height));
    return sz;
  }
  case CT_ComboBox:
    sz.setWidth(std::max(sz.width(), contentsSize.width() + m.hPad + 32));
    sz.setHeight(std::max(sz.height(), m.height));
    return sz;
  case CT_LineEdit:
    if (isEmbeddedLineEdit(widget)) {
      return sz;
    }
    sz.setWidth(std::max(sz.width(), contentsSize.width() + m.hPad * 2));
    sz.setHeight(std::max(sz.height(), m.height));
    return sz;
  case CT_SpinBox:
    sz.setWidth(std::max(sz.width(), contentsSize.width() + m.hPad + 32));
    sz.setHeight(std::max(sz.height(), m.height));
    return sz;
  case CT_CheckBox:
    if (role == ControlRole::Switch) {
      const auto *btn = qstyleoption_cast<const QStyleOptionButton *>(option);
      const bool noText = !btn || btn->text.isEmpty();
      if (noText) {
        return QSize(40, std::max(22, sz.height()));
      }
      sz.setWidth(std::max(sz.width(), 40 + 8 + contentsSize.width() + 4));
      sz.setHeight(std::max(sz.height(), std::max(24, contentsSize.height() + 4)));
      return sz;
    }
    sz.setHeight(std::max(sz.height(), 24));
    return sz;
  case CT_RadioButton:
    sz.setHeight(std::max(sz.height(), 24));
    return sz;
  case CT_MenuItem:
    if (const auto *mi = qstyleoption_cast<const QStyleOptionMenuItem *>(option)) {
      if (mi->menuItemType == QStyleOptionMenuItem::Separator) {
        return QSize(sz.width(), 11);
      }
      sz.setHeight(std::max(sz.height(), 32));
      sz.setWidth(sz.width() + 16);
    }
    return sz;
  case CT_TabBarTab:
    sz.setWidth(std::max(sz.width(), contentsSize.width() + m.hPad * 2));
    sz.setHeight(std::max(sz.height(), m.height));
    return sz;
  case CT_ProgressBar:
    if (const auto *pb =
            qstyleoption_cast<const QStyleOptionProgressBar *>(option)) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
      const bool horizontal = (pb->state & QStyle::State_Horizontal) != 0;
#else
      const bool horizontal = (pb->orientation == Qt::Horizontal);
#endif
      if (horizontal && !pb->textVisible) {
        sz.setHeight(8);
      }
    }
    return sz;
  case CT_ItemViewItem:
    if (widget && widget->window() &&
        widget->window()->inherits("QComboBoxPrivateContainer")) {
      sz.setHeight(std::max(sz.height(), 32));
    }
    return sz;
  case CT_HeaderSection:
    sz.setWidth(std::max(sz.width(), contentsSize.width() + 12));
    sz.setHeight(std::max(sz.height(), std::max(28, contentsSize.height() + 12)));
    return sz;
  default:
    return sz;
  }
}

QRect CohavoraStyle::subElementRect(SubElement element,
                                    const QStyleOption *option,
                                    const QWidget *widget) const {
  if (!option) {
    return {};
  }
  const ControlRole role = effectiveControlRole(widget);
  if (role == ControlRole::Switch) {
    const QRect r = option->rect;
    switch (element) {
    case SE_CheckBoxIndicator: {
      const int y = r.top() + (r.height() - 22) / 2;
      return visualRect(option->direction, r, QRect(r.left(), y, 40, 22));
    }
    case SE_CheckBoxContents:
      return visualRect(option->direction, r,
                        r.adjusted(40 + 8, 0, 0, 0));
    case SE_CheckBoxClickRect:
    case SE_CheckBoxFocusRect:
      return r;
    default:
      break;
    }
  }

  switch (element) {
  case SE_LineEditContents:
    if (isEmbeddedLineEdit(widget)) {
      return option->rect;
    }
    return option->rect.adjusted(
        metricsFor(effectiveSizeVariant(widget)).hPad, 2,
        -metricsFor(effectiveSizeVariant(widget)).hPad, -2);
  case SE_PushButtonContents: {
    const ControlMetrics m = metricsFor(effectiveSizeVariant(widget));
    const int pad = (option->rect.width() <= m.height + 4) ? 4 : m.hPad;
    return option->rect.adjusted(pad, 2, -pad, -2);
  }
  default:
    return QProxyStyle::subElementRect(element, option, widget);
  }
}

QRect CohavoraStyle::subControlRect(ComplexControl control,
                                    const QStyleOptionComplex *option,
                                    SubControl subControl,
                                    const QWidget *widget) const {
  if (!option) {
    return {};
  }
  const QRect r = option->rect;
  const ControlMetrics m = metricsFor(effectiveSizeVariant(widget));

  switch (control) {
  case CC_ComboBox: {
    const int arrowW = 30;
    switch (subControl) {
    case SC_ComboBoxFrame:
      return r;
    case SC_ComboBoxArrow:
      return visualRect(
          option->direction, r,
          QRect(r.right() - arrowW + 1, r.top() + 1, arrowW - 2,
                std::max(0, r.height() - 2)));
    case SC_ComboBoxEditField:
      return visualRect(option->direction, r,
                        r.adjusted(m.hPad, 2, -arrowW, -2));
    default:
      return QProxyStyle::subControlRect(control, option, subControl, widget);
    }
  }
  case CC_SpinBox: {
    const int btnW = 28;
    const int innerH = std::max(0, r.height() - 2);
    const int topH = innerH / 2;
    switch (subControl) {
    case SC_SpinBoxFrame:
      return r;
    case SC_SpinBoxUp:
      return visualRect(
          option->direction, r,
          QRect(r.right() - btnW + 1, r.top() + 1, btnW - 2, topH));
    case SC_SpinBoxDown:
      return visualRect(
          option->direction, r,
          QRect(r.right() - btnW + 1, r.top() + 1 + topH, btnW - 2,
                std::max(0, innerH - topH)));
    case SC_SpinBoxEditField:
      return visualRect(option->direction, r,
                        r.adjusted(m.hPad, 2, -(btnW + 2), -2));
    default:
      return QProxyStyle::subControlRect(control, option, subControl, widget);
    }
  }
  case CC_Slider: {
    const auto *sl = qstyleoption_cast<const QStyleOptionSlider *>(option);
    if (!sl) {
      return QProxyStyle::subControlRect(control, option, subControl, widget);
    }
    const bool horiz = (sl->orientation == Qt::Horizontal);
    const int handleSz = m.sliderHandleSize;
    if (subControl == SC_SliderGroove) {
      if (horiz) {
        return QRect(r.left(), r.center().y() - m.sliderTrackHeight / 2,
                     r.width(), m.sliderTrackHeight);
      }
      return QRect(r.center().x() - m.sliderTrackHeight / 2, r.top(),
                   m.sliderTrackHeight, r.height());
    }
    if (subControl == SC_SliderHandle) {
      const int span = std::max(1, (horiz ? r.width() : r.height()) - handleSz);
      const int pos = sliderPositionFromValue(
          sl->minimum, sl->maximum, sl->sliderPosition, span, sl->upsideDown);
      if (horiz) {
        return QRect(r.left() + pos, r.center().y() - handleSz / 2,
                     handleSz, handleSz);
      }
      return QRect(r.center().x() - handleSz / 2, r.top() + pos,
                   handleSz, handleSz);
    }
    return QProxyStyle::subControlRect(control, option, subControl, widget);
  }
  case CC_ScrollBar: {
    const auto *sb = qstyleoption_cast<const QStyleOptionSlider *>(option);
    if (!sb) {
      return QProxyStyle::subControlRect(control, option, subControl, widget);
    }
    if (subControl == SC_ScrollBarAddLine ||
        subControl == SC_ScrollBarSubLine ||
        subControl == SC_ScrollBarFirst ||
        subControl == SC_ScrollBarLast) {
      return {};
    }
    if (subControl == SC_ScrollBarGroove) {
      return r;
    }
    const bool vertical = (sb->orientation == Qt::Vertical);
    const int maxlen = vertical ? r.height() : r.width();
    int sliderlen = maxlen;
    if (sb->maximum > sb->minimum) {
      const qint64 range = static_cast<qint64>(sb->maximum) - sb->minimum;
      const qint64 total = range + sb->pageStep;
      sliderlen = total > 0
          ? static_cast<int>((static_cast<qint64>(maxlen) * sb->pageStep) / total)
          : maxlen;
      const int minlen = pixelMetric(PM_ScrollBarSliderMin, option, widget);
      sliderlen = std::clamp(sliderlen, std::min(minlen, maxlen), maxlen);
    }
    const int avail = std::max(0, maxlen - sliderlen);
    const int pos = (sb->maximum > sb->minimum)
        ? sliderPositionFromValue(sb->minimum, sb->maximum, sb->sliderPosition,
                                  avail, sb->upsideDown)
        : 0;
    if (subControl == SC_ScrollBarSlider) {
      return vertical ? QRect(r.left(), r.top() + pos, r.width(), sliderlen)
                      : QRect(r.left() + pos, r.top(), sliderlen, r.height());
    }
    if (subControl == SC_ScrollBarSubPage) {
      if (pos <= 0) {
        return {};
      }
      return vertical ? QRect(r.left(), r.top(), r.width(), pos)
                      : QRect(r.left(), r.top(), pos, r.height());
    }
    if (subControl == SC_ScrollBarAddPage) {
      const int start = pos + sliderlen;
      if (start >= maxlen) {
        return {};
      }
      return vertical
          ? QRect(r.left(), r.top() + start, r.width(), maxlen - start)
          : QRect(r.left() + start, r.top(), maxlen - start, r.height());
    }
    return {};
  }
  default:
    return QProxyStyle::subControlRect(control, option, subControl, widget);
  }
}

int CohavoraStyle::styleHint(StyleHint hint, const QStyleOption *option,
                             const QWidget *widget,
                             QStyleHintReturn *returnData) const {
  switch (hint) {
  case SH_Slider_AbsoluteSetButtons:
    return Qt::LeftButton;
  case SH_ComboBox_Popup:
    return 1;
  case SH_ComboBox_UseNativePopup:
    return 0;
  case SH_Menu_MouseTracking:
  case SH_ComboBox_ListMouseTracking:
    return 1;
  case SH_Widget_Animate:
    return AppTheme::animationsEnabled() ? 1 : 0;
  case SH_DialogButtonBox_ButtonsHaveIcons:
  case SH_EtchDisabledText:
  case SH_DitherDisabledText:
  case SH_ScrollBar_Transient:
    return 0;
  default:
    return QProxyStyle::styleHint(hint, option, widget, returnData);
  }
}

void CohavoraStyle::drawPrimitive(PrimitiveElement element,
                                  const QStyleOption *option, QPainter *painter,
                                  const QWidget *widget) const {
  if (!painter || !option) {
    return;
  }

  QWidget *mutableWidget = const_cast<QWidget *>(widget);
  const QRectF rect(option->rect);
  const bool enabled = option->state.testFlag(State_Enabled);
  const bool disabled = !enabled;
  const bool hovered = option->state.testFlag(State_MouseOver);
  const bool hasFocus = option->state.testFlag(State_HasFocus);
  const ControlMetrics m = metricsFor(effectiveSizeVariant(widget));
  const GlassPalette gp = resolveGlassPalette();

  switch (element) {
  case PE_Widget: {
    const SurfaceRole sr = widget ? surfaceRole(*widget) : SurfaceRole::None;
    if (sr == SurfaceRole::None || sr == SurfaceRole::MediaCanvasExcluded ||
        sr == SurfaceRole::ContentTransparent) {
      return;
    }
    switch (sr) {
    case SurfaceRole::WindowRoot:
      painter->fillRect(rect, gp.windowRoot);
      break;
    case SurfaceRole::HeaderBar:
      painter->fillRect(rect, gp.headerBar);
      painter->save();
      painter->setPen(QPen(gp.borderSubtle, 1.0));
      painter->drawLine(QPointF(rect.left(), rect.bottom() - 0.5),
                        QPointF(rect.right(), rect.bottom() - 0.5));
      painter->restore();
      break;
    case SurfaceRole::Sidebar:
      painter->fillRect(rect, gp.sidebar);
      painter->save();
      painter->setPen(QPen(gp.borderSubtle, 1.0));
      painter->drawLine(QPointF(rect.right() - 0.5, rect.top()),
                        QPointF(rect.right() - 0.5, rect.bottom()));
      painter->restore();
      break;
    case SurfaceRole::Card:
      Primitives::drawGlassSurface(*painter, rect, m.radius + 4.0, gp.card,
                                   gp.border, gp.highlightInner);
      break;
    case SurfaceRole::Banner: {
      const bool pill = widget && widget->property("cohavoraPill").toBool();
      const qreal r = pill ? (rect.height() * 0.5) : (m.radius + 1.0);
      Primitives::drawGlassSurface(*painter, rect, r, gp.banner,
                                   pill ? gp.border : gp.borderSubtle,
                                   gp.highlightInner);
      break;
    }
    case SurfaceRole::Toolbar:
      Primitives::drawGlassSurface(*painter, rect, m.radius + 2.0, gp.toolbar,
                                   gp.border, gp.highlightInner);
      break;
    case SurfaceRole::MessageBubble:
      Primitives::drawGlassSurface(*painter, rect, m.radius + 3.0,
                                   gp.messageBubble, gp.borderSubtle,
                                   gp.highlightInner);
      break;
    case SurfaceRole::InputField:
      Primitives::drawGlassSurface(*painter, rect, m.radius, gp.inputField,
                                   gp.border);
      break;
    case SurfaceRole::Popup:
      Primitives::drawGlassSurface(*painter, rect, m.radius + 1.0, gp.popup,
                                   gp.border, gp.highlightInner);
      break;
    case SurfaceRole::Scrim: {
      const QColor scrimFill =
          gp.scrim.alpha() > 0 ? gp.scrim : QColor(0, 0, 0, 96);
      painter->fillRect(rect, scrimFill);
      break;
    }
    default:
      break;
    }
    return;
  }

  case PE_Frame: {
    const SurfaceRole sr = widget ? surfaceRole(*widget) : SurfaceRole::None;
    if (sr != SurfaceRole::None && sr != SurfaceRole::MediaCanvasExcluded) {
      return;
    }
    if (widget && widget->inherits("QComboBoxPrivateContainer")) {
      const bool translucent =
          widget->testAttribute(Qt::WA_TranslucentBackground);
      Primitives::drawGlassSurface(*painter, rect, translucent ? 8.0 : 0.0,
                                   gp.popup, gp.border, gp.highlightInner);
      return;
    }
    if (const auto *frameOpt =
            qstyleoption_cast<const QStyleOptionFrame *>(option)) {
      if (frameOpt->lineWidth <= 0) {
        return;
      }
      const qreal radius =
          frameOpt->features.testFlag(QStyleOptionFrame::Rounded) ? m.radius
                                                                  : 0.0;
      Primitives::drawGlassSurface(*painter, rect, radius, QColor(),
                                   AppTheme::color(AppTheme::ColorRole::Border));
    }
    return;
  }

  case PE_FrameLineEdit:
    return;

  case PE_PanelLineEdit: {
    if (isEmbeddedLineEdit(widget)) {
      return;
    }
    const auto *frameOpt = qstyleoption_cast<const QStyleOptionFrame *>(option);
    if (frameOpt && frameOpt->lineWidth == 0) {
      return;
    }
    const bool readOnly = option->state.testFlag(State_ReadOnly);
    const qreal hoverT = animator_->progress(
        mutableWidget, StyleAnimator::Channel::Hover,
        (hovered && enabled) ? 1.0 : 0.0);
    const qreal focusT = animator_->progress(
        mutableWidget, StyleAnimator::Channel::Focus,
        (hasFocus && enabled) ? 1.0 : 0.0);

    const QColor surfaceAlt = AppTheme::color(AppTheme::ColorRole::SurfaceAlt);
    const QColor accent = AppTheme::color(AppTheme::ColorRole::Accent);
    const bool isDanger =
        widget && semanticState(*widget) == SemanticState::Danger;
    const QColor activeAccent =
        isDanger ? AppTheme::color(AppTheme::ColorRole::Danger) : accent;

    QColor fill = (disabled || readOnly) ? surfaceAlt : gp.inputField;
    if (hasFocus && enabled && !readOnly) {
      fill = lerpColor(gp.inputField,
                       AppTheme::color(AppTheme::ColorRole::Surface), focusT);
    }
    const QColor border = disabled
        ? AppTheme::color(AppTheme::ColorRole::Border)
        : (isDanger
               ? activeAccent
               : lerpColor(gp.border, activeAccent,
                           std::max(focusT, hoverT * 0.55)));

    Primitives::drawGlassSurface(*painter, rect, m.radius, fill, border);
    if (focusT > 0.01 && enabled) {
      Primitives::drawFocusRing(*painter, rect, m.radius, activeAccent,
                                focusT * 0.45);
    }
    return;
  }

  case PE_IndicatorCheckBox: {
    const bool checked = option->state.testFlag(State_On);
    const bool partial = option->state.testFlag(State_NoChange);
    const bool pressed = option->state.testFlag(State_Sunken);
    const bool active = checked || partial;
    const bool inverted =
        widget && widget->property(kPropCheckInverted).toBool();
    const qreal raw = animator_->progress(
        mutableWidget, StyleAnimator::Channel::Check,
        inverted ? (active ? 0.0 : 1.0) : (active ? 1.0 : 0.0));
    const qreal animT = inverted ? (1.0 - raw) : raw;

    if (effectiveControlRole(widget) == ControlRole::Switch) {
      Primitives::drawSwitch(*painter, rect, checked, hovered, pressed,
                             disabled, animT);
    } else {
      Primitives::drawCheckIndicator(*painter, rect, checked, partial, hovered,
                                     disabled, animT);
    }
    return;
  }

  case PE_IndicatorRadioButton: {
    const bool checked = option->state.testFlag(State_On);
    const bool inverted =
        widget && widget->property(kPropCheckInverted).toBool();
    const qreal raw = animator_->progress(
        mutableWidget, StyleAnimator::Channel::Check,
        inverted ? (checked ? 0.0 : 1.0) : (checked ? 1.0 : 0.0));
    const qreal animT = inverted ? (1.0 - raw) : raw;
    Primitives::drawRadioIndicator(*painter, rect, checked, hovered, disabled,
                                   animT);
    return;
  }

  case PE_IndicatorItemViewItemCheck: {
    const bool checked = option->state.testFlag(State_On);
    const bool partial = option->state.testFlag(State_NoChange);
    Primitives::drawCheckIndicator(*painter, rect, checked, partial, hovered,
                                   disabled, (checked || partial) ? 1.0 : 0.0);
    return;
  }

  case PE_FrameFocusRect:
    if (const auto *btn = qobject_cast<const QAbstractButton *>(widget)) {
      if (!option->state.testFlag(State_KeyboardFocusChange)) {
        return;
      }
      const QRectF targetRect = QRectF(btn->rect());
      const qreal radius = (targetRect.height() >= 26.0 &&
                            targetRect.width() > targetRect.height() * 1.8)
          ? (targetRect.height() * 0.5)
          : 6.0;
      Primitives::drawFocusRing(*painter, targetRect, radius,
                                AppTheme::color(AppTheme::ColorRole::Accent),
                                0.72);
      return;
    }
    if (option->state.testFlag(State_KeyboardFocusChange) || hasFocus) {
      Primitives::drawFocusRing(*painter, rect, 6.0,
                                AppTheme::color(AppTheme::ColorRole::Accent),
                                0.72);
    }
    return;

  case PE_PanelMenu: {
    const bool translucent =
        widget && widget->testAttribute(Qt::WA_TranslucentBackground);
    Primitives::drawGlassSurface(*painter, rect, translucent ? 8.0 : 0.0,
                                 gp.popup, gp.border, gp.highlightInner);
    return;
  }

  case PE_PanelTipLabel: {
    const bool translucent =
        widget && widget->testAttribute(Qt::WA_TranslucentBackground);
    Primitives::drawGlassSurface(*painter, rect, translucent ? 6.0 : 0.0,
                                 gp.popup, gp.border, gp.highlightInner);
    return;
  }

  case PE_PanelScrollAreaCorner:
    return;

  case PE_IndicatorArrowDown:
  case PE_IndicatorArrowUp:
  case PE_IndicatorArrowLeft:
  case PE_IndicatorArrowRight: {
    const Qt::ArrowType arrow = element == PE_IndicatorArrowUp
        ? Qt::UpArrow
        : (element == PE_IndicatorArrowDown
               ? Qt::DownArrow
               : (element == PE_IndicatorArrowLeft ? Qt::LeftArrow
                                                   : Qt::RightArrow));
    const QColor fg = disabled
        ? AppTheme::color(AppTheme::ColorRole::TextMuted)
        : (hovered ? AppTheme::color(AppTheme::ColorRole::Accent)
                   : AppTheme::color(AppTheme::ColorRole::TextSecondary));
    drawDirectionChevron(painter, rect, arrow, fg);
    return;
  }

  case PE_IndicatorMenuCheckMark: {
    const QColor fg = disabled
        ? AppTheme::color(AppTheme::ColorRole::TextMuted)
        : AppTheme::color(AppTheme::ColorRole::Accent);
    drawCheckGlyph(painter, rect, fg);
    return;
  }

  case PE_PanelItemViewItem: {
    const auto *vopt = qstyleoption_cast<const QStyleOptionViewItem *>(option);
    if (!vopt) {
      return;
    }
    if (vopt->backgroundBrush.style() != Qt::NoBrush) {
      painter->fillRect(rect, vopt->backgroundBrush);
    }
    const bool selected = vopt->state.testFlag(State_Selected);
    if (!selected && !hovered) {
      return;
    }
    const bool isComboPopup = widget && widget->window() &&
                              widget->window()->inherits("QComboBoxPrivateContainer");
    const QRectF pill = isComboPopup ? rect.adjusted(4.0, 1.0, -4.0, -1.0)
                                     : rect.adjusted(2.0, 1.0, -2.0, -1.0);
    const QColor fill = selected
        ? AppTheme::color(AppTheme::ColorRole::AccentSoft)
        : AppTheme::color(AppTheme::ColorRole::Hover);
    Primitives::drawPillSelection(*painter, pill, isComboPopup ? 6.0 : 5.0, fill);
    return;
  }

  case PE_FrameTabWidget:
    Primitives::drawGlassSurface(*painter, rect, m.radius, gp.card, gp.border,
                                 gp.highlightInner);
    return;

  case PE_FrameTabBarBase:
    painter->save();
    painter->setPen(QPen(gp.borderSubtle, 1.0));
    painter->drawLine(QPointF(rect.left(), rect.bottom() - 0.5),
                      QPointF(rect.right(), rect.bottom() - 0.5));
    painter->restore();
    return;

  case PE_PanelButtonBevel:
    if (widget && widget->inherits("QTableCornerButton")) {
      const QColor fill = AppTheme::color(AppTheme::ColorRole::SurfaceAlt);
      const QColor border = AppTheme::color(AppTheme::ColorRole::Border);
      painter->fillRect(rect, fill);
      painter->save();
      painter->setPen(QPen(border, 1.0));
      painter->drawLine(QPointF(rect.left(), rect.bottom() - 0.5),
                        QPointF(rect.right(), rect.bottom() - 0.5));
      painter->drawLine(QPointF(rect.right() - 0.5, rect.top()),
                        QPointF(rect.right() - 0.5, rect.bottom()));
      painter->restore();
      return;
    }
    QProxyStyle::drawPrimitive(element, option, painter, widget);
    return;

  default:
    QProxyStyle::drawPrimitive(element, option, painter, widget);
    return;
  }
}

void CohavoraStyle::drawControl(ControlElement element,
                                const QStyleOption *option, QPainter *painter,
                                const QWidget *widget) const {
  if (!painter || !option) {
    return;
  }

  QWidget *mutableWidget = const_cast<QWidget *>(widget);
  const QRectF rect(option->rect);
  const bool enabled = option->state.testFlag(State_Enabled);
  const bool disabled = !enabled;
  const bool hovered = option->state.testFlag(State_MouseOver);
  const bool pressed = option->state.testFlag(State_Sunken);
  const bool checked = option->state.testFlag(State_On);
  const bool hasFocus = option->state.testFlag(State_HasFocus);
  const ControlMetrics m = metricsFor(effectiveSizeVariant(widget));
  const ControlRole role = effectiveControlRole(widget);
  const GlassPalette gp = resolveGlassPalette();

  switch (element) {
  case CE_PushButton: {
    const auto *btn = qstyleoption_cast<const QStyleOptionButton *>(option);
    if (!btn) {
      return;
    }
    QStyleOptionButton sub = *btn;
    drawControl(CE_PushButtonBevel, &sub, painter, widget);
    sub.rect = subElementRect(SE_PushButtonContents, &sub, widget);
    drawControl(CE_PushButtonLabel, &sub, painter, widget);
    return;
  }

  case CE_PushButtonBevel: {
    const auto *btn = qstyleoption_cast<const QStyleOptionButton *>(option);
    const bool isFlat = btn && btn->features.testFlag(QStyleOptionButton::Flat);
    const bool isDefault =
        btn && btn->features.testFlag(QStyleOptionButton::DefaultButton);

    const qreal hoverT = animator_->progress(
        mutableWidget, StyleAnimator::Channel::Hover,
        (hovered && enabled) ? 1.0 : 0.0);
    const qreal pressT = (pressed && enabled)
        ? 1.0
        : animator_->progress(mutableWidget, StyleAnimator::Channel::Press, 0.0);
    const qreal focusT = animator_->progress(
        mutableWidget, StyleAnimator::Channel::Focus,
        (hasFocus && enabled) ? 1.0 : 0.0);

    const QColor accent = AppTheme::color(AppTheme::ColorRole::Accent);
    const QColor accentHover =
        AppTheme::color(AppTheme::ColorRole::AccentHover);
    const QColor accentPressed =
        AppTheme::color(AppTheme::ColorRole::AccentPressed);
    const QColor accentSoft = AppTheme::color(AppTheme::ColorRole::AccentSoft);
    const QColor hoverBg = AppTheme::color(AppTheme::ColorRole::Hover);
    const QColor pressedBg = AppTheme::color(AppTheme::ColorRole::Pressed);
    const QColor surface = AppTheme::color(AppTheme::ColorRole::Surface);
    const QColor surfaceAlt = AppTheme::color(AppTheme::ColorRole::SurfaceAlt);
    const QColor danger = AppTheme::color(AppTheme::ColorRole::Danger);
    const QColor successCol = AppTheme::color(AppTheme::ColorRole::Success);

    const bool isPill = widget && widget->property("cohavoraPill").toBool();
    const bool solidSegment =
        widget && widget->property("cohavoraSolidSegment").toBool();
    const bool accentPill =
        widget && widget->property("cohavoraAccentPill").toBool();

    QColor fill;
    QColor border;
    QColor innerHi;
    qreal radius = isPill ? (rect.height() * 0.5) : m.radius;

    if (role == ControlRole::Primary) {
      fill = disabled ? accentSoft
                      : lerpColor(lerpColor(accent, accentHover, hoverT),
                                  accentPressed, pressT);
      border = Qt::transparent;
    } else if (role == ControlRole::Danger) {
      const QColor dangerHover = danger.darker(110);
      const QColor dangerPressed = danger.darker(120);
      fill = disabled ? surfaceAlt
                      : lerpColor(lerpColor(danger, dangerHover, hoverT),
                                  dangerPressed, pressT);
      border = disabled ? gp.border : Qt::transparent;
    } else if (role == ControlRole::Success) {
      const QColor successHover = successCol.darker(110);
      const QColor successPressed = successCol.darker(120);
      fill = disabled ? surfaceAlt
                      : lerpColor(lerpColor(successCol, successHover, hoverT),
                                  successPressed, pressT);
      border = disabled ? gp.border : Qt::transparent;
    } else if (role == ControlRole::Ghost || role == ControlRole::IconButton ||
               isFlat) {
      const QColor base = checked ? accentSoft : QColor(0, 0, 0, 0);
      fill = disabled
          ? QColor(0, 0, 0, 0)
          : (checked ? base
                     : lerpColor(lerpColor(base, hoverBg, hoverT), pressedBg,
                                 pressT));
      border = checked ? accent : QColor(0, 0, 0, 0);
      if (role == ControlRole::IconButton &&
          std::abs(rect.width() - rect.height()) <= 2.0 &&
          rect.width() <= 40.0) {
        radius = std::min(rect.width(), rect.height()) * 0.5;
      }
    } else if (role == ControlRole::Link) {
      fill = (hoverT > 0.01 && enabled)
          ? withAlpha(accentSoft, 0.7 * hoverT)
          : QColor(0, 0, 0, 0);
      border = Qt::transparent;
    } else if (role == ControlRole::SegmentedTab) {
      if (solidSegment) {
        fill = checked
            ? (disabled ? accentSoft
                        : lerpColor(lerpColor(accent, accentHover, hoverT),
                                    accentPressed, pressT))
            : lerpColor(QColor(0, 0, 0, 0), withAlpha(hoverBg, 0.85), hoverT);
        border = Qt::transparent;
      } else {
        fill = checked ? surface : lerpColor(QColor(0, 0, 0, 0), hoverBg, hoverT);
        border = checked ? gp.border : QColor(0, 0, 0, 0);
        innerHi = checked ? gp.highlightInner : QColor();
      }
      radius = isPill ? (rect.height() * 0.5) : std::max<qreal>(4.0, m.radius - 2.0);
    } else if (accentPill) {
      const QColor base = disabled ? surfaceAlt : withAlpha(accentSoft, 0.92);
      fill = disabled
          ? surfaceAlt
          : lerpColor(lerpColor(base, hoverBg, hoverT * 0.45), pressedBg,
                      pressT);
      const QColor baseBorder =
          disabled ? gp.border : withAlpha(accent, checked ? 0.60 : 0.28);
      border = disabled ? gp.border
                        : lerpColor(baseBorder, accent,
                                    std::max(hoverT * 0.60, focusT));
      innerHi = disabled ? QColor() : gp.highlightInner;
    } else {
      const QColor base = disabled
          ? surfaceAlt
          : (checked ? withAlpha(accentSoft, 0.92) : gp.card);
      fill = disabled
          ? surfaceAlt
          : lerpColor(lerpColor(base, hoverBg, hoverT), pressedBg, pressT);
      const QColor baseBorder = (isDefault && !disabled)
          ? accent
          : (checked ? withAlpha(accent, 0.55) : gp.border);
      border = disabled ? gp.border
                        : lerpColor(baseBorder, accent,
                                    std::max(hoverT * 0.55, focusT));
      innerHi = disabled ? QColor() : gp.highlightInner;
    }

    Primitives::drawGlassSurface(*painter, rect, radius, fill, border, innerHi);
    const bool showFocusRing =
        (!solidSegment && role != ControlRole::IconButton) ||
        option->state.testFlag(State_KeyboardFocusChange);
    if (focusT > 0.01 && enabled && showFocusRing) {
      const QColor focusCol = role == ControlRole::Danger
          ? danger
          : (role == ControlRole::Success ? successCol : accent);
      Primitives::drawFocusRing(*painter, rect, radius, focusCol, focusT * 0.85);
    }
    return;
  }

  case CE_PushButtonLabel: {
    const auto *btn = qstyleoption_cast<const QStyleOptionButton *>(option);
    if (!btn) {
      return;
    }
    const bool solidSegment =
        widget && widget->property("cohavoraSolidSegment").toBool();
    const bool accentPill =
        widget && widget->property("cohavoraAccentPill").toBool();
    QColor fg;
    if (disabled) {
      fg = AppTheme::color(AppTheme::ColorRole::TextMuted);
    } else if (role == ControlRole::Primary || role == ControlRole::Danger ||
               role == ControlRole::Success) {
      fg = AppTheme::color(AppTheme::ColorRole::OnAccent);
    } else if (role == ControlRole::Link) {
      fg = hovered ? AppTheme::color(AppTheme::ColorRole::AccentHover)
                   : AppTheme::color(AppTheme::ColorRole::Accent);
    } else if (role == ControlRole::SegmentedTab) {
      if (solidSegment) {
        fg = checked ? AppTheme::color(AppTheme::ColorRole::OnAccent)
                     : (hovered ? AppTheme::color(AppTheme::ColorRole::Text)
                                : AppTheme::color(AppTheme::ColorRole::TextSecondary));
      } else {
        fg = checked ? AppTheme::color(AppTheme::ColorRole::Accent)
                     : AppTheme::color(AppTheme::ColorRole::TextSecondary);
      }
    } else if (accentPill) {
      fg = AppTheme::color(AppTheme::ColorRole::Accent);
    } else if (role == ControlRole::Ghost || role == ControlRole::IconButton) {
      fg = checked ? AppTheme::color(AppTheme::ColorRole::Accent)
                   : (hovered ? AppTheme::color(AppTheme::ColorRole::Text)
                              : AppTheme::color(AppTheme::ColorRole::TextSecondary));
    } else {
      const SemanticState sem =
          widget ? semanticState(*widget) : SemanticState::Normal;
      fg = checked
          ? AppTheme::color(AppTheme::ColorRole::Accent)
          : (sem != SemanticState::Normal
                 ? colorForSemanticState(sem)
                 : AppTheme::color(AppTheme::ColorRole::Text));
    }

    QRect contentRect = option->rect;
    const bool hasMenu = btn->features.testFlag(QStyleOptionButton::HasMenu);
    if (hasMenu && contentRect.width() > 16) {
      const QRect arrowRect(contentRect.right() - 14, contentRect.top(), 12,
                            contentRect.height());
      Primitives::drawChevron(*painter, arrowRect, false, fg);
      contentRect.adjust(0, 0, -14, 0);
    }

    const bool hasIcon = !btn->icon.isNull();
    const bool hasText = !btn->text.isEmpty();
    const QIcon::Mode iconMode = disabled
        ? QIcon::Disabled
        : ((role == ControlRole::Primary || role == ControlRole::Danger ||
            role == ControlRole::Success)
               ? QIcon::Selected
               : QIcon::Normal);
    const QIcon::State iconState = checked ? QIcon::On : QIcon::Off;

    if (hasIcon && !hasText) {
      const QSize iconSz = btn->iconSize.isValid()
          ? btn->iconSize
          : QSize(m.iconSize, m.iconSize);
      const QRect ir = alignedRect(option->direction, Qt::AlignCenter, iconSz,
                                   contentRect);
      btn->icon.paint(painter, ir, Qt::AlignCenter, iconMode, iconState);
      return;
    }

    painter->save();
    painter->setPen(fg);
    if ((role == ControlRole::SegmentedTab && checked) ||
        (accentPill && enabled) ||
        (role == ControlRole::Secondary && checked && enabled)) {
      QFont f = painter->font();
      f.setWeight(QFont::DemiBold);
      painter->setFont(f);
    }
    if (role == ControlRole::Link && hovered && enabled) {
      QFont f = painter->font();
      f.setUnderline(true);
      painter->setFont(f);
    }

    if (hasIcon && hasText) {
      const QSize iconSz = btn->iconSize.isValid()
          ? btn->iconSize
          : QSize(m.iconSize, m.iconSize);
      const int spacing = 6;
      const int textW =
          painter->fontMetrics().size(Qt::TextShowMnemonic, btn->text).width();
      const int totalW =
          std::min(contentRect.width(), iconSz.width() + spacing + textW);
      const int startX =
          contentRect.left() + std::max(0, (contentRect.width() - totalW) / 2);
      const QRect iconRect(
          startX,
          contentRect.top() + (contentRect.height() - iconSz.height()) / 2,
          iconSz.width(), iconSz.height());
      btn->icon.paint(painter, iconRect, Qt::AlignCenter, iconMode, iconState);
      const QRect textRect(iconRect.right() + 1 + spacing, contentRect.top(),
                           std::max(0, contentRect.right() - iconRect.right() - spacing + 1),
                           contentRect.height());
      painter->drawText(
          textRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextShowMnemonic,
          btn->text);
    } else if (hasText) {
      painter->drawText(
          contentRect, Qt::AlignCenter | Qt::TextShowMnemonic, btn->text);
    }
    painter->restore();
    return;
  }

  case CE_CheckBox:
  case CE_RadioButton: {
    const auto *btn = qstyleoption_cast<const QStyleOptionButton *>(option);
    if (!btn) {
      return;
    }
    const bool isCheck = (element == CE_CheckBox);
    QStyleOptionButton indOpt = *btn;
    indOpt.rect = subElementRect(
        isCheck ? SE_CheckBoxIndicator : SE_RadioButtonIndicator, btn, widget);
    drawPrimitive(isCheck ? PE_IndicatorCheckBox : PE_IndicatorRadioButton,
                  &indOpt, painter, widget);

    QStyleOptionButton lblOpt = *btn;
    lblOpt.rect = subElementRect(
        isCheck ? SE_CheckBoxContents : SE_RadioButtonContents, btn, widget);
    drawControl(isCheck ? CE_CheckBoxLabel : CE_RadioButtonLabel, &lblOpt,
                painter, widget);

    if (hasFocus && enabled &&
        option->state.testFlag(State_KeyboardFocusChange)) {
      QStyleOptionFocusRect focusOpt;
      focusOpt.QStyleOption::operator=(*btn);
      focusOpt.rect = subElementRect(
          isCheck ? SE_CheckBoxFocusRect : SE_RadioButtonFocusRect, btn,
          widget);
      drawPrimitive(PE_FrameFocusRect, &focusOpt, painter, widget);
    }
    return;
  }

  case CE_CheckBoxLabel:
  case CE_RadioButtonLabel: {
    const auto *btn = qstyleoption_cast<const QStyleOptionButton *>(option);
    if (!btn) {
      return;
    }
    if (btn->text.isEmpty() && btn->icon.isNull()) {
      return;
    }
    const QColor fg = disabled
        ? AppTheme::color(AppTheme::ColorRole::TextMuted)
        : AppTheme::color(AppTheme::ColorRole::Text);
    painter->save();
    painter->setPen(fg);
    QRect r = btn->rect;
    if (!btn->icon.isNull()) {
      const QSize iconSz = btn->iconSize.isValid()
          ? btn->iconSize
          : QSize(m.iconSize, m.iconSize);
      const QRect ir(r.left(), r.top() + (r.height() - iconSz.height()) / 2,
                     iconSz.width(), iconSz.height());
      btn->icon.paint(painter, ir, Qt::AlignCenter,
                      disabled ? QIcon::Disabled : QIcon::Normal);
      r.adjust(iconSz.width() + 6, 0, 0, 0);
    }
    if (!btn->text.isEmpty()) {
      painter->drawText(r, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextShowMnemonic,
                        btn->text);
    }
    painter->restore();
    return;
  }

  case CE_MenuItem: {
    const auto *mi = qstyleoption_cast<const QStyleOptionMenuItem *>(option);
    if (!mi) {
      return;
    }
    if (mi->menuItemType == QStyleOptionMenuItem::Separator) {
      painter->save();
      painter->setPen(QPen(gp.borderSubtle, 1.0));
      const qreal y = rect.center().y();
      painter->drawLine(QPointF(rect.left() + 10.0, y),
                        QPointF(rect.right() - 10.0, y));
      painter->restore();
      return;
    }
    if (mi->menuItemType == QStyleOptionMenuItem::Margin ||
        mi->menuItemType == QStyleOptionMenuItem::EmptyArea) {
      return;
    }
    if (mi->menuItemType == QStyleOptionMenuItem::Scroller ||
        mi->menuItemType == QStyleOptionMenuItem::TearOff) {
      QProxyStyle::drawControl(element, option, painter, widget);
      return;
    }

    const QMenu *menuWidget = qobject_cast<const QMenu *>(widget);
    const QAction *menuAction =
        menuWidget ? menuWidget->actionAt(option->rect.center()) : nullptr;
    const bool isDanger =
        menuAction && menuAction->property("cohavoraDanger").toBool();

    const bool selected = option->state.testFlag(State_Selected) && enabled;
    if (selected) {
      const QColor dangerSoft = Style::withOpacity(
          AppTheme::color(AppTheme::ColorRole::Danger),
          AppTheme::effectiveTheme() == AppTheme::Theme::Dark ? 0.22 : 0.12);
      Primitives::drawPillSelection(
          *painter, rect.adjusted(4.0, 1.0, -4.0, -1.0), 6.0,
          isDanger ? dangerSoft
                   : AppTheme::color(AppTheme::ColorRole::AccentSoft));
    }

    const QColor fg = disabled
        ? AppTheme::color(AppTheme::ColorRole::TextMuted)
        : (isDanger
               ? AppTheme::color(AppTheme::ColorRole::Danger)
               : (selected ? AppTheme::color(AppTheme::ColorRole::Accent)
                           : AppTheme::color(AppTheme::ColorRole::Text)));

    int xLeft = option->rect.left() + 12;
    const int xRight = option->rect.right() - 12;

    if (mi->menuHasCheckableItems ||
        mi->checkType != QStyleOptionMenuItem::NotCheckable) {
      const QRect checkRect(xLeft, option->rect.top() + (option->rect.height() - 16) / 2,
                            16, 16);
      if (mi->checked) {
        if (mi->checkType == QStyleOptionMenuItem::Exclusive) {
          Primitives::drawRadioIndicator(*painter, checkRect, true, selected,
                                         disabled, 1.0);
        } else {
          drawCheckGlyph(painter, checkRect, fg);
        }
      }
      xLeft += 22;
    }

    if (!mi->icon.isNull()) {
      const int iconDim = std::max(16, std::min(20, mi->maxIconWidth));
      const QRect iconRect(
          xLeft, option->rect.top() + (option->rect.height() - iconDim) / 2,
          iconDim, iconDim);
      mi->icon.paint(painter, iconRect, Qt::AlignCenter,
                     disabled ? QIcon::Disabled : QIcon::Normal,
                     mi->checked ? QIcon::On : QIcon::Off);
      xLeft += iconDim + 8;
    }

    int textRight = xRight;
    if (mi->menuItemType == QStyleOptionMenuItem::SubMenu) {
      const QRect arrowRect(xRight - 14, option->rect.top(), 14,
                            option->rect.height());
      drawDirectionChevron(painter, arrowRect, Qt::RightArrow, fg);
      textRight -= 18;
    }

    const int tabIdx = mi->text.indexOf(QLatin1Char('\t'));
    const QString label = tabIdx >= 0 ? mi->text.left(tabIdx) : mi->text;
    const QString shortcut =
        tabIdx >= 0 ? mi->text.mid(tabIdx + 1) : QString();

    painter->save();
    painter->setFont(mi->font);
    painter->setPen(fg);
    const int shortcutReserve = shortcut.isEmpty()
        ? 0
        : (painter->fontMetrics().horizontalAdvance(shortcut) + 12);
    const QRect labelRect(xLeft, option->rect.top(),
                          std::max(0, textRight - shortcutReserve - xLeft),
                          option->rect.height());
    painter->drawText(
        labelRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextShowMnemonic,
        label);

    if (!shortcut.isEmpty()) {
      painter->setPen(AppTheme::color(AppTheme::ColorRole::TextMuted));
      const QRect shortcutRect(xLeft, option->rect.top(),
                               std::max(0, textRight - xLeft),
                               option->rect.height());
      painter->drawText(shortcutRect, Qt::AlignVCenter | Qt::AlignRight,
                        shortcut);
    }
    painter->restore();
    return;
  }

  case CE_MenuEmptyArea:
    return;

  case CE_ProgressBar: {
    const auto *pb = qstyleoption_cast<const QStyleOptionProgressBar *>(option);
    if (!pb) {
      return;
    }
    QStyleOptionProgressBar sub = *pb;
    sub.rect = subElementRect(SE_ProgressBarGroove, pb, widget);
    drawControl(CE_ProgressBarGroove, &sub, painter, widget);
    sub.rect = subElementRect(SE_ProgressBarContents, pb, widget);
    drawControl(CE_ProgressBarContents, &sub, painter, widget);
    if (pb->textVisible) {
      sub.rect = subElementRect(SE_ProgressBarLabel, pb, widget);
      drawControl(CE_ProgressBarLabel, &sub, painter, widget);
    }
    return;
  }

  case CE_ProgressBarGroove: {
    const qreal radius = std::min<qreal>(rect.height(), 8.0) * 0.5;
    Primitives::drawPillSelection(
        *painter, rect, radius,
        AppTheme::color(AppTheme::ColorRole::SurfaceAlt));
    return;
  }

  case CE_ProgressBarContents: {
    const auto *pb = qstyleoption_cast<const QStyleOptionProgressBar *>(option);
    if (!pb) {
      return;
    }
    QColor chunkColor = AppTheme::color(AppTheme::ColorRole::Accent);
    if (disabled) {
      chunkColor = AppTheme::color(AppTheme::ColorRole::TextMuted);
    } else if (widget) {
      switch (semanticState(*widget)) {
      case SemanticState::Success:
        chunkColor = AppTheme::color(AppTheme::ColorRole::Success);
        break;
      case SemanticState::Warning:
        chunkColor = AppTheme::color(AppTheme::ColorRole::Warning);
        break;
      case SemanticState::Danger:
        chunkColor = AppTheme::color(AppTheme::ColorRole::Danger);
        break;
      default:
        break;
      }
    }
    const qreal radius = std::min<qreal>(rect.height(), 8.0) * 0.5;
    if (pb->minimum == 0 && pb->maximum == 0) {
      const qreal w = std::max<qreal>(12.0, rect.width() * 0.28);
      const QRectF indRect(rect.left(), rect.top(), std::min(w, rect.width()),
                           rect.height());
      Primitives::drawPillSelection(*painter, indRect, radius, chunkColor);
      return;
    }
    const qint64 span = static_cast<qint64>(pb->maximum) - pb->minimum;
    if (span <= 0 || pb->progress <= pb->minimum) {
      return;
    }
    const qreal ratio = std::clamp(
        static_cast<qreal>(pb->progress - pb->minimum) /
            static_cast<qreal>(span),
        0.0, 1.0);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const bool horizontal = (pb->state & QStyle::State_Horizontal) != 0;
#else
    const bool horizontal = (pb->orientation == Qt::Horizontal);
#endif
    const qreal fillLen =
        (horizontal ? rect.width() : rect.height()) *
        ratio;
    QRectF chunk = rect;
    if (horizontal) {
      if (pb->invertedAppearance) {
        chunk.setLeft(rect.right() - fillLen);
      } else {
        chunk.setWidth(fillLen);
      }
    } else {
      chunk.setTop(rect.bottom() - fillLen);
    }
    if (chunk.width() > 0.5 && chunk.height() > 0.5) {
      Primitives::drawPillSelection(*painter, chunk, radius, chunkColor);
    }
    return;
  }

  case CE_ProgressBarLabel: {
    const auto *pb = qstyleoption_cast<const QStyleOptionProgressBar *>(option);
    if (!pb || pb->text.isEmpty()) {
      return;
    }
    painter->save();
    painter->setPen(disabled ? AppTheme::color(AppTheme::ColorRole::TextMuted)
                             : AppTheme::color(AppTheme::ColorRole::Text));
    painter->drawText(rect, pb->textAlignment | Qt::AlignVCenter, pb->text);
    painter->restore();
    return;
  }

  case CE_TabBarTab: {
    const auto *tab = qstyleoption_cast<const QStyleOptionTab *>(option);
    if (!tab) {
      return;
    }
    drawControl(CE_TabBarTabShape, tab, painter, widget);
    drawControl(CE_TabBarTabLabel, tab, painter, widget);
    return;
  }

  case CE_TabBarTabShape: {
    const auto *tab = qstyleoption_cast<const QStyleOptionTab *>(option);
    if (!tab) {
      return;
    }
    const bool selected = tab->state.testFlag(State_Selected);
    const QRectF pill = rect.adjusted(2.0, 2.0, -2.0, -2.0);
    if (selected) {
      Primitives::drawPillSelection(
          *painter, pill, 7.0,
          AppTheme::color(AppTheme::ColorRole::AccentSoft));
      painter->save();
      painter->setPen(Qt::NoPen);
      painter->setBrush(AppTheme::color(AppTheme::ColorRole::Accent));
      const QRectF indicator(pill.left() + 8.0, pill.bottom() - 2.5,
                             std::max<qreal>(8.0, pill.width() - 16.0), 2.5);
      painter->drawRoundedRect(indicator, 1.25, 1.25);
      painter->restore();
    } else if (hovered && enabled) {
      Primitives::drawPillSelection(
          *painter, pill, 7.0, AppTheme::color(AppTheme::ColorRole::Hover));
    }
    return;
  }

  case CE_TabBarTabLabel: {
    const auto *tab = qstyleoption_cast<const QStyleOptionTab *>(option);
    if (!tab) {
      return;
    }
    const bool selected = tab->state.testFlag(State_Selected);
    const QColor fg = disabled
        ? AppTheme::color(AppTheme::ColorRole::TextMuted)
        : (selected ? AppTheme::color(AppTheme::ColorRole::Accent)
                    : (hovered ? AppTheme::color(AppTheme::ColorRole::Text)
                               : AppTheme::color(
                                     AppTheme::ColorRole::TextSecondary)));
    painter->save();
    painter->setPen(fg);
    if (selected) {
      painter->setFont(fontFor(TypographyRole::BodyMedium));
    }
    QRect textRect = subElementRect(SE_TabBarTabText, tab, widget);
    if (!tab->icon.isNull()) {
      const QSize iconSz = tab->iconSize.isValid()
          ? tab->iconSize
          : QSize(m.iconSize, m.iconSize);
      const QRect iconRect(
          option->rect.left() + 8,
          option->rect.top() + (option->rect.height() - iconSz.height()) / 2,
          iconSz.width(), iconSz.height());
      tab->icon.paint(painter, iconRect, Qt::AlignCenter,
                      disabled ? QIcon::Disabled : QIcon::Normal);
      textRect.setLeft(std::max(textRect.left(), iconRect.right() + 6));
    }
    painter->drawText(textRect, Qt::AlignCenter | Qt::TextShowMnemonic,
                      tab->text);
    painter->restore();
    return;
  }

  case CE_ToolButtonLabel: {
    const auto *tb = qstyleoption_cast<const QStyleOptionToolButton *>(option);
    if (!tb) {
      return;
    }
    const QColor fg = disabled
        ? AppTheme::color(AppTheme::ColorRole::TextMuted)
        : (checked ? AppTheme::color(AppTheme::ColorRole::Accent)
                   : (hovered ? AppTheme::color(AppTheme::ColorRole::Text)
                              : AppTheme::color(AppTheme::ColorRole::Text)));
    if (tb->features.testFlag(QStyleOptionToolButton::Arrow)) {
      drawDirectionChevron(painter, rect, tb->arrowType, fg);
      return;
    }

    const QIcon::Mode iconMode = disabled ? QIcon::Disabled : QIcon::Normal;
    const QIcon::State iconState = checked ? QIcon::On : QIcon::Off;
    const QSize iconSz = tb->iconSize.isValid()
        ? tb->iconSize
        : QSize(m.iconSize, m.iconSize);

    painter->save();
    painter->setFont(tb->font);
    painter->setPen(fg);

    if (tb->toolButtonStyle == Qt::ToolButtonIconOnly || tb->text.isEmpty()) {
      if (!tb->icon.isNull()) {
        const QRect ir = alignedRect(option->direction, Qt::AlignCenter, iconSz,
                                     option->rect);
        tb->icon.paint(painter, ir, Qt::AlignCenter, iconMode, iconState);
      } else if (!tb->text.isEmpty()) {
        painter->drawText(rect, Qt::AlignCenter | Qt::TextShowMnemonic,
                          tb->text);
      }
    } else if (tb->toolButtonStyle == Qt::ToolButtonTextOnly ||
               tb->icon.isNull()) {
      painter->drawText(rect, Qt::AlignCenter | Qt::TextShowMnemonic, tb->text);
    } else if (tb->toolButtonStyle == Qt::ToolButtonTextUnderIcon) {
      const int textH = painter->fontMetrics().height();
      const int totalH = iconSz.height() + 4 + textH;
      const int top = option->rect.top() +
          std::max(0, (option->rect.height() - totalH) / 2);
      const QRect ir(option->rect.left() + (option->rect.width() - iconSz.width()) / 2,
                     top, iconSz.width(), iconSz.height());
      tb->icon.paint(painter, ir, Qt::AlignCenter, iconMode, iconState);
      const QRect tr(option->rect.left() + 2, ir.bottom() + 4,
                     std::max(0, option->rect.width() - 4), textH);
      painter->drawText(tr, Qt::AlignCenter | Qt::TextShowMnemonic, tb->text);
    } else {
      const int spacing = 6;
      const int textW =
          painter->fontMetrics().size(Qt::TextShowMnemonic, tb->text).width();
      const int totalW =
          std::min(option->rect.width(), iconSz.width() + spacing + textW);
      const int startX =
          option->rect.left() + std::max(0, (option->rect.width() - totalW) / 2);
      const QRect ir(
          startX,
          option->rect.top() + (option->rect.height() - iconSz.height()) / 2,
          iconSz.width(), iconSz.height());
      tb->icon.paint(painter, ir, Qt::AlignCenter, iconMode, iconState);
      const QRect tr(ir.right() + 1 + spacing, option->rect.top(),
                     std::max(0, option->rect.right() - ir.right() - spacing),
                     option->rect.height());
      painter->drawText(
          tr, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextShowMnemonic,
          tb->text);
    }
    painter->restore();
    return;
  }

  case CE_ComboBoxLabel: {
    const auto *cb = qstyleoption_cast<const QStyleOptionComboBox *>(option);
    if (!cb || cb->editable) {
      return;
    }
    QRect editRect = subControlRect(CC_ComboBox, cb, SC_ComboBoxEditField, widget);
    const QColor fg = disabled
        ? AppTheme::color(AppTheme::ColorRole::TextMuted)
        : AppTheme::color(AppTheme::ColorRole::Text);
    painter->save();
    painter->setPen(fg);
    if (!cb->currentIcon.isNull()) {
      const QSize iconSz = cb->iconSize.isValid()
          ? cb->iconSize
          : QSize(m.iconSize, m.iconSize);
      const QRect ir(editRect.left(),
                     editRect.top() + (editRect.height() - iconSz.height()) / 2,
                     iconSz.width(), iconSz.height());
      cb->currentIcon.paint(painter, ir, Qt::AlignCenter,
                            disabled ? QIcon::Disabled : QIcon::Normal);
      editRect.adjust(iconSz.width() + 6, 0, 0, 0);
    }
    if (!cb->currentText.isEmpty() && editRect.width() > 0) {
      const QString elided = painter->fontMetrics().elidedText(
          cb->currentText, Qt::ElideRight, editRect.width());
      painter->drawText(editRect, Qt::AlignVCenter | Qt::AlignLeft, elided);
    }
    painter->restore();
    return;
  }

  case CE_ShapedFrame: {
    const SurfaceRole sr = widget ? surfaceRole(*widget) : SurfaceRole::None;
    if (sr != SurfaceRole::None && sr != SurfaceRole::MediaCanvasExcluded) {
      return;
    }
    if (const auto *frameOpt =
            qstyleoption_cast<const QStyleOptionFrame *>(option)) {
      if (frameOpt->frameShape == QFrame::HLine) {
        painter->save();
        painter->setPen(QPen(gp.borderSubtle, 1.0));
        const qreal y = rect.center().y();
        painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        painter->restore();
        return;
      }
      if (frameOpt->frameShape == QFrame::VLine) {
        painter->save();
        painter->setPen(QPen(gp.borderSubtle, 1.0));
        const qreal x = rect.center().x();
        painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
        painter->restore();
        return;
      }
    }
    drawPrimitive(PE_Frame, option, painter, widget);
    return;
  }

  case CE_Splitter: {
    const QColor line = hovered
        ? AppTheme::color(AppTheme::ColorRole::Accent)
        : AppTheme::color(AppTheme::ColorRole::Border);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setPen(Qt::NoPen);
    painter->setBrush(withAlpha(line, hovered ? 0.65 : 0.45));
    const bool horiz = option->state.testFlag(State_Horizontal);
    const QRectF grip = horiz
        ? QRectF(rect.center().x() - 12.0, rect.center().y() - 1.0, 24.0, 2.0)
        : QRectF(rect.center().x() - 1.0, rect.center().y() - 12.0, 2.0, 24.0);
    painter->drawRoundedRect(grip, 1.0, 1.0);
    painter->restore();
    return;
  }

  case CE_HeaderSection: {
    const auto *hdr = qstyleoption_cast<const QStyleOptionHeader *>(option);
    const QColor fill = AppTheme::color(AppTheme::ColorRole::SurfaceAlt);
    const QColor border = AppTheme::color(AppTheme::ColorRole::Border);
    painter->fillRect(rect, fill);
    painter->save();
    painter->setPen(QPen(border, 1.0));
    painter->drawLine(QPointF(rect.left(), rect.bottom() - 0.5),
                      QPointF(rect.right(), rect.bottom() - 0.5));
    if (!hdr || hdr->orientation == Qt::Horizontal) {
      painter->setPen(QPen(withAlpha(border, 0.55), 1.0));
      painter->drawLine(QPointF(rect.right() - 0.5, rect.top() + 4.0),
                        QPointF(rect.right() - 0.5, rect.bottom() - 4.0));
    }
    painter->restore();
    return;
  }

  case CE_HeaderEmptyArea: {
    const QColor fill = AppTheme::color(AppTheme::ColorRole::SurfaceAlt);
    const QColor border = AppTheme::color(AppTheme::ColorRole::Border);
    painter->fillRect(rect, fill);
    painter->save();
    painter->setPen(QPen(border, 1.0));
    painter->drawLine(QPointF(rect.left(), rect.bottom() - 0.5),
                      QPointF(rect.right(), rect.bottom() - 0.5));
    painter->restore();
    return;
  }

  case CE_HeaderLabel: {
    const auto *hdr = qstyleoption_cast<const QStyleOptionHeader *>(option);
    if (!hdr) {
      return;
    }
    QRect textRect = hdr->rect.adjusted(6, 0, -6, 0);
    if (textRect.isEmpty()) {
      return;
    }
    painter->save();
    const QColor fg = disabled
        ? AppTheme::color(AppTheme::ColorRole::TextMuted)
        : AppTheme::color(AppTheme::ColorRole::Text);
    painter->setPen(fg);
    if (!hdr->icon.isNull()) {
      const int iconExtent =
          std::min({16, textRect.height(), std::max(0, textRect.width())});
      if (iconExtent > 0) {
        const QSize iconSz(iconExtent, iconExtent);
        const bool alignRight = hdr->iconAlignment.testFlag(Qt::AlignRight);
        const QRect ir(
            alignRight ? (textRect.right() - iconSz.width() + 1)
                       : textRect.left(),
            textRect.top() + (textRect.height() - iconSz.height()) / 2,
            iconSz.width(), iconSz.height());
        hdr->icon.paint(painter, ir, Qt::AlignCenter,
                        disabled ? QIcon::Disabled : QIcon::Normal);
        if (alignRight) {
          textRect.adjust(0, 0, -(iconSz.width() + 6), 0);
        } else {
          textRect.adjust(iconSz.width() + 6, 0, 0, 0);
        }
      }
    }
    if (!hdr->text.isEmpty() && textRect.width() > 0) {
      Qt::Alignment align = hdr->textAlignment
          ? hdr->textAlignment
          : (Qt::AlignLeft | Qt::AlignVCenter);
      if ((align & Qt::AlignVertical_Mask) == 0) {
        align |= Qt::AlignVCenter;
      }
      if ((align & Qt::AlignHorizontal_Mask) == 0) {
        align |= Qt::AlignLeft;
      }
      const QString elided = painter->fontMetrics().elidedText(
          hdr->text, Qt::ElideRight, textRect.width());
      painter->drawText(textRect, int(align | Qt::TextSingleLine), elided);
    }
    painter->restore();
    return;
  }

  default:
    QProxyStyle::drawControl(element, option, painter, widget);
    return;
  }
}

void CohavoraStyle::drawComplexControl(ComplexControl control,
                                       const QStyleOptionComplex *option,
                                       QPainter *painter,
                                       const QWidget *widget) const {
  if (!painter || !option) {
    return;
  }

  QWidget *mutableWidget = const_cast<QWidget *>(widget);
  const QRectF rect(option->rect);
  const bool enabled = option->state.testFlag(State_Enabled);
  const bool disabled = !enabled;
  const bool hovered = option->state.testFlag(State_MouseOver);
  const bool pressed = option->state.testFlag(State_Sunken);
  const bool hasFocus = option->state.testFlag(State_HasFocus);
  const ControlMetrics m = metricsFor(effectiveSizeVariant(widget));
  const GlassPalette gp = resolveGlassPalette();

  switch (control) {
  case CC_ComboBox: {
    const auto *cb = qstyleoption_cast<const QStyleOptionComboBox *>(option);
    if (!cb) {
      return;
    }
    const bool popupOpen = cb->state.testFlag(State_On) ||
                           (cb->activeSubControls & SC_ComboBoxArrow && pressed);
    const qreal hoverT = animator_->progress(
        mutableWidget, StyleAnimator::Channel::Hover,
        (hovered && enabled) ? 1.0 : 0.0);
    const qreal focusT = animator_->progress(
        mutableWidget, StyleAnimator::Channel::Focus,
        ((hasFocus || popupOpen) && enabled) ? 1.0 : 0.0);

    const QColor accent = AppTheme::color(AppTheme::ColorRole::Accent);
    const QColor fill = disabled
        ? AppTheme::color(AppTheme::ColorRole::SurfaceAlt)
        : gp.inputField;
    const QColor border = disabled
        ? AppTheme::color(AppTheme::ColorRole::Border)
        : lerpColor(gp.border, accent, std::max(focusT, hoverT * 0.65));

    if (cb->frame) {
      Primitives::drawGlassSurface(*painter, rect, m.radius, fill, border);
    }

    if (cb->subControls.testFlag(SC_ComboBoxArrow)) {
      const QRect arrowRect =
          subControlRect(CC_ComboBox, cb, SC_ComboBoxArrow, widget);
      const bool arrowHovered =
          enabled && (popupOpen || (hovered && (cb->activeSubControls & SC_ComboBoxArrow)));
      if (arrowHovered) {
        Primitives::drawPillSelection(
            *painter, QRectF(arrowRect).adjusted(2.0, 2.0, -2.0, -2.0),
            std::max<qreal>(4.0, m.radius - 2.0),
            AppTheme::color(AppTheme::ColorRole::AccentSoft));
      }
      const QColor arrowColor = disabled
          ? AppTheme::color(AppTheme::ColorRole::TextMuted)
          : ((popupOpen || hovered)
                 ? accent
                 : AppTheme::color(AppTheme::ColorRole::TextSecondary));
      Primitives::drawChevron(*painter, arrowRect, popupOpen, arrowColor);
    }

    if (focusT > 0.01 && enabled && cb->frame) {
      Primitives::drawFocusRing(*painter, rect, m.radius, accent, focusT * 0.45);
    }
    return;
  }

  case CC_Slider: {
    const auto *sl = qstyleoption_cast<const QStyleOptionSlider *>(option);
    if (!sl) {
      return;
    }
    const bool horiz = (sl->orientation == Qt::Horizontal);
    const QRect groove = subControlRect(CC_Slider, sl, SC_SliderGroove, widget);
    const QRect handle = subControlRect(CC_Slider, sl, SC_SliderHandle, widget);
    const qreal hoverT = animator_->progress(
        mutableWidget, StyleAnimator::Channel::Hover,
        (hovered && enabled) ? 1.0 : 0.0);

    const int span = std::max(1, sl->maximum - sl->minimum);
    const qreal ratio = std::clamp(
        static_cast<qreal>(sl->sliderPosition - sl->minimum) /
            static_cast<qreal>(span),
        0.0, 1.0);

    const qreal halfHandle = m.sliderHandleSize * 0.5;
    QRectF visualGroove(groove);
    if (horiz && visualGroove.width() > m.sliderHandleSize) {
      visualGroove.adjust(halfHandle, 0.0, -halfHandle, 0.0);
    } else if (!horiz && visualGroove.height() > m.sliderHandleSize) {
      visualGroove.adjust(0.0, halfHandle, 0.0, -halfHandle);
    }

    Primitives::drawSlider(*painter, visualGroove, handle, ratio, horiz,
                           hovered,
                           pressed && (sl->activeSubControls & SC_SliderHandle),
                           disabled, hoverT);

    if (hasFocus && enabled &&
        option->state.testFlag(State_KeyboardFocusChange)) {
      Primitives::drawFocusRing(*painter, rect, 6.0,
                                AppTheme::color(AppTheme::ColorRole::Accent),
                                0.55);
    }
    return;
  }

  case CC_ScrollBar: {
    const auto *sb = qstyleoption_cast<const QStyleOptionSlider *>(option);
    if (!sb) {
      return;
    }
    const QRect groove =
        subControlRect(CC_ScrollBar, sb, SC_ScrollBarGroove, widget);
    const QRect thumb =
        subControlRect(CC_ScrollBar, sb, SC_ScrollBarSlider, widget);
    if (thumb.isEmpty()) {
      return;
    }
    const qreal hoverT = animator_->progress(
        mutableWidget, StyleAnimator::Channel::Hover,
        (hovered && enabled) ? 1.0 : 0.0);
    Primitives::drawScrollBar(
        *painter, groove, thumb, sb->orientation == Qt::Vertical, hovered,
        pressed && (sb->activeSubControls & SC_ScrollBarSlider), hoverT);
    return;
  }

  case CC_SpinBox: {
    const auto *sp = qstyleoption_cast<const QStyleOptionSpinBox *>(option);
    if (!sp) {
      return;
    }
    const qreal hoverT = animator_->progress(
        mutableWidget, StyleAnimator::Channel::Hover,
        (hovered && enabled) ? 1.0 : 0.0);
    const qreal focusT = animator_->progress(
        mutableWidget, StyleAnimator::Channel::Focus,
        (hasFocus && enabled) ? 1.0 : 0.0);
    const QColor accent = AppTheme::color(AppTheme::ColorRole::Accent);
    const QColor fill = disabled
        ? AppTheme::color(AppTheme::ColorRole::SurfaceAlt)
        : gp.inputField;
    const QColor border = disabled
        ? AppTheme::color(AppTheme::ColorRole::Border)
        : lerpColor(gp.border, accent, std::max(focusT, hoverT * 0.55));

    if (sp->frame) {
      Primitives::drawGlassSurface(*painter, rect, m.radius, fill, border);
    }

    const auto drawStepButton = [&](SubControl sc, bool isUp, bool stepEnabled) {
      const QRect btnRect = subControlRect(CC_SpinBox, sp, sc, widget);
      if (btnRect.isEmpty()) {
        return;
      }
      const bool active = enabled && stepEnabled &&
                          (sp->activeSubControls & sc);
      if (active && (hovered || pressed)) {
        Primitives::drawPillSelection(
            *painter, QRectF(btnRect).adjusted(1.0, 1.0, -1.0, -1.0), 4.0,
            AppTheme::color(pressed ? AppTheme::ColorRole::Pressed
                                    : AppTheme::ColorRole::AccentSoft));
      }
      const QColor arrowColor = (!enabled || !stepEnabled)
          ? AppTheme::color(AppTheme::ColorRole::TextMuted)
          : (active ? accent
                    : AppTheme::color(AppTheme::ColorRole::TextSecondary));
      Primitives::drawChevron(*painter, btnRect, isUp, arrowColor);
    };

    if (sp->buttonSymbols != QAbstractSpinBox::NoButtons) {
      if (sp->subControls.testFlag(SC_SpinBoxUp)) {
        drawStepButton(
            SC_SpinBoxUp, true,
            sp->stepEnabled.testFlag(QAbstractSpinBox::StepUpEnabled));
      }
      if (sp->subControls.testFlag(SC_SpinBoxDown)) {
        drawStepButton(
            SC_SpinBoxDown, false,
            sp->stepEnabled.testFlag(QAbstractSpinBox::StepDownEnabled));
      }
    }

    if (focusT > 0.01 && enabled && sp->frame) {
      Primitives::drawFocusRing(*painter, rect, m.radius, accent, focusT * 0.45);
    }
    return;
  }

  case CC_ToolButton: {
    const auto *tb = qstyleoption_cast<const QStyleOptionToolButton *>(option);
    if (!tb) {
      return;
    }
    const bool autoRaise = tb->state.testFlag(State_AutoRaise);
    const bool checked = tb->state.testFlag(State_On);
    const bool menuPopup =
        tb->features.testFlag(QStyleOptionToolButton::MenuButtonPopup);
    const qreal hoverT = animator_->progress(
        mutableWidget, StyleAnimator::Channel::Hover,
        (hovered && enabled) ? 1.0 : 0.0);
    const qreal pressT = (pressed && enabled)
        ? 1.0
        : animator_->progress(mutableWidget, StyleAnimator::Channel::Press, 0.0);

    const QColor accent = AppTheme::color(AppTheme::ColorRole::Accent);
    const QColor accentSoft = AppTheme::color(AppTheme::ColorRole::AccentSoft);
    const QColor hoverBg = AppTheme::color(AppTheme::ColorRole::Hover);
    const QColor pressedBg = AppTheme::color(AppTheme::ColorRole::Pressed);

    const QColor base = checked
        ? accentSoft
        : (autoRaise ? QColor(0, 0, 0, 0) : gp.card);
    const QColor fill = disabled
        ? (autoRaise ? QColor(0, 0, 0, 0)
                     : AppTheme::color(AppTheme::ColorRole::SurfaceAlt))
        : (checked ? base
                   : lerpColor(lerpColor(base, hoverBg, hoverT), pressedBg,
                               pressT));
    const QColor border = checked
        ? accent
        : (autoRaise ? QColor(0, 0, 0, 0) : gp.border);

    Primitives::drawGlassSurface(*painter, rect, m.radius, fill, border);

    QStyleOptionToolButton labelOpt = *tb;
    if (menuPopup && rect.width() > 18) {
      const QRect menuRect(option->rect.right() - 14, option->rect.top(), 14,
                           option->rect.height());
      Primitives::drawChevron(
          *painter, menuRect, false,
          disabled ? AppTheme::color(AppTheme::ColorRole::TextMuted)
                   : AppTheme::color(AppTheme::ColorRole::TextSecondary));
      labelOpt.rect.adjust(0, 0, -14, 0);
    }
    drawControl(CE_ToolButtonLabel, &labelOpt, painter, widget);
    return;
  }

  default:
    QProxyStyle::drawComplexControl(control, option, painter, widget);
    return;
  }
}

bool CohavoraStyle::eventFilter(QObject *watched, QEvent *event) {
  auto *w = qobject_cast<QWidget *>(watched);
  if (!w || !event) {
    return QProxyStyle::eventFilter(watched, event);
  }

  switch (event->type()) {
  case QEvent::Enter:
  case QEvent::Leave:
  case QEvent::HoverEnter:
  case QEvent::HoverLeave:
  case QEvent::FocusIn:
  case QEvent::FocusOut:
  case QEvent::MouseButtonPress:
  case QEvent::MouseButtonRelease:
    if (w->isVisible()) {
      w->update();
    }
    break;
  case QEvent::Hide:
  case QEvent::Close:
    animator_->detach(w);
    break;
  case QEvent::Show:
    if (isPopupClass(w)) {
      applySemanticPalette(w);
      applyPopupDecoration(w);
    }
    if (auto *btn = qobject_cast<QAbstractButton *>(w)) {
      if (btn->isCheckable() &&
          animator_->peek(w, StyleAnimator::Channel::Check, -1.0) < 0.0) {
        w->setProperty(kPropCheckInverted, btn->isChecked());
      }
    }
    break;
  case QEvent::WinIdChange:
    if (isPopupClass(w) && w->isVisible()) {
      applyPopupDecoration(w);
    }
    break;
  case QEvent::ApplicationPaletteChange:
    if (w->property(kPropStyledPalette).toBool()) {
      applySemanticPalette(w);
      w->update();
    }
    break;
  default:
    break;
  }

  return QProxyStyle::eventFilter(watched, event);
}

void CohavoraStyle::applySemanticPalette(QWidget *widget) const {
  if (!widget) {
    return;
  }

  const SemanticState sem = effectiveSemanticState(widget);
  const ControlRole cRole = effectiveControlRole(widget);
  const SurfaceRole sRole = surfaceRole(*widget);
  const bool isMenu = qobject_cast<const QMenu *>(widget) != nullptr;
  const bool isCombo = qobject_cast<const QComboBox *>(widget) != nullptr;
  const bool isLineEdit = qobject_cast<const QLineEdit *>(widget) != nullptr;
  const bool isSpinBox =
      qobject_cast<const QAbstractSpinBox *>(widget) != nullptr;
  const bool isItemView =
      qobject_cast<const QAbstractItemView *>(widget) != nullptr;
  const bool isHeaderView =
      qobject_cast<const QHeaderView *>(widget) != nullptr;
  const bool isTextEdit =
      qobject_cast<const QPlainTextEdit *>(widget) != nullptr ||
      qobject_cast<const QTextEdit *>(widget) != nullptr;
  const bool isStdDialog = qobject_cast<const QMessageBox *>(widget) != nullptr ||
                           qobject_cast<const QInputDialog *>(widget) != nullptr ||
                           qobject_cast<const QProgressDialog *>(widget) != nullptr;
  const bool isPopup = isPopupClass(widget);

  if (sem == SemanticState::Normal && cRole == ControlRole::Default &&
      sRole == SurfaceRole::None && !isMenu && !isCombo && !isLineEdit &&
      !isSpinBox && !isItemView && !isHeaderView && !isTextEdit &&
      !isStdDialog && !isPopup &&
      !widget->property(kPropStyledPalette).toBool()) {
    return;
  }

  QPalette pal = QApplication::palette();
  const QColor textCol = AppTheme::color(AppTheme::ColorRole::Text);
  const QColor mutedCol = AppTheme::color(AppTheme::ColorRole::TextMuted);
  const QColor surfaceCol = AppTheme::color(AppTheme::ColorRole::Surface);
  const QColor surfaceAltCol = AppTheme::color(AppTheme::ColorRole::SurfaceAlt);
  const QColor windowCol = AppTheme::color(AppTheme::ColorRole::Window);
  const QColor accentCol = AppTheme::color(AppTheme::ColorRole::Accent);
  const QColor accentSoftCol = AppTheme::color(AppTheme::ColorRole::AccentSoft);

  if (sem != SemanticState::Normal &&
      !(sRole == SurfaceRole::Banner && sem == SemanticState::Accent)) {
    const QColor semCol = colorForSemanticState(sem);
    pal.setColor(QPalette::All, QPalette::WindowText, semCol);
    pal.setColor(QPalette::All, QPalette::Text, semCol);
    pal.setColor(QPalette::All, QPalette::ButtonText, semCol);
  } else {
    pal.setColor(QPalette::All, QPalette::WindowText, textCol);
    pal.setColor(QPalette::All, QPalette::Text, textCol);
    pal.setColor(QPalette::All, QPalette::ButtonText, textCol);
  }

  if (cRole == ControlRole::Primary || cRole == ControlRole::Danger ||
      cRole == ControlRole::Success) {
    pal.setColor(QPalette::All, QPalette::ButtonText,
                 AppTheme::color(AppTheme::ColorRole::OnAccent));
  } else if (cRole == ControlRole::Link) {
    pal.setColor(QPalette::All, QPalette::ButtonText, accentCol);
  }

  pal.setColor(QPalette::All, QPalette::Highlight, accentSoftCol);
  pal.setColor(QPalette::All, QPalette::HighlightedText, accentCol);
  pal.setColor(QPalette::All, QPalette::ToolTipBase, surfaceCol);
  pal.setColor(QPalette::All, QPalette::ToolTipText, textCol);
  pal.setColor(QPalette::Active, QPalette::PlaceholderText, mutedCol);
  pal.setColor(QPalette::Inactive, QPalette::PlaceholderText, mutedCol);
  for (const auto role :
       {QPalette::WindowText, QPalette::Text, QPalette::ButtonText,
        QPalette::HighlightedText, QPalette::PlaceholderText}) {
    pal.setColor(QPalette::Disabled, role, mutedCol);
  }

  if (isMenu || isPopup || isStdDialog || sRole == SurfaceRole::Popup ||
      sRole == SurfaceRole::Card) {
    pal.setColor(QPalette::All, QPalette::Window, surfaceCol);
    pal.setColor(QPalette::All, QPalette::Base, surfaceCol);
  } else if (sRole == SurfaceRole::WindowRoot) {
    pal.setColor(QPalette::All, QPalette::Window, windowCol);
  }

  if (isLineEdit || isSpinBox || isCombo || isItemView || isTextEdit) {
    const bool transparentBase =
        isEmbeddedLineEdit(widget) ||
        (isItemView && sRole == SurfaceRole::ContentTransparent);
    pal.setColor(QPalette::All, QPalette::Base,
                 transparentBase ? QColor(Qt::transparent) : surfaceCol);
    pal.setColor(QPalette::All, QPalette::AlternateBase, surfaceAltCol);
    pal.setColor(QPalette::All, QPalette::Button, surfaceCol);
    if (isItemView && sRole == SurfaceRole::ContentTransparent) {
      pal.setColor(QPalette::All, QPalette::Window, QColor(Qt::transparent));
    }
  }
  if (isHeaderView) {
    pal.setColor(QPalette::All, QPalette::Window, surfaceAltCol);
    pal.setColor(QPalette::All, QPalette::Base, surfaceAltCol);
    pal.setColor(QPalette::All, QPalette::Button, surfaceAltCol);
    pal.setColor(QPalette::All, QPalette::ButtonText, textCol);
  }

  if (widget->property("meetingUiSurfacePalette").toBool()) {
    pal.setColor(QPalette::All, QPalette::Window, surfaceCol);
  }

  widget->setProperty(kPropStyledPalette, true);
  if (widget->palette() != pal) {
    widget->setPalette(pal);
  }
  if (isTextEdit || isItemView) {
    if (auto *scrollArea = qobject_cast<QAbstractScrollArea *>(widget)) {
      if (auto *vp = scrollArea->viewport()) {
        if (vp->palette() != pal) {
          vp->setPalette(pal);
        }
      }
    }
  }

  if (auto *combo = qobject_cast<QComboBox *>(widget)) {
    if (auto *view = combo->view()) {
      QPalette vp = view->palette();
      vp.setColor(QPalette::All, QPalette::Window, surfaceCol);
      vp.setColor(QPalette::All, QPalette::Base, surfaceCol);
      vp.setColor(QPalette::All, QPalette::Text, textCol);
      vp.setColor(QPalette::All, QPalette::Highlight, accentSoftCol);
      vp.setColor(QPalette::All, QPalette::HighlightedText, accentCol);
      view->setPalette(vp);
      if (auto *viewport = view->viewport()) {
        viewport->setPalette(vp);
      }
      if (auto *popupWin = view->window();
          popupWin && popupWin != combo->window() &&
          popupWin->windowFlags().testFlag(Qt::Popup)) {
        popupWin->setPalette(vp);
      }
    }
  }
}

void CohavoraStyle::applyPopupDecoration(QWidget *popup) const {
#if defined(Q_OS_WIN)
  if (!popup || !popup->isWindow()) {
    return;
  }
  if (popup->testAttribute(Qt::WA_TranslucentBackground) ||
      !popup->testAttribute(Qt::WA_WState_Created)) {
    return;
  }
  const auto handle = reinterpret_cast<HWND>(popup->internalWinId());
  if (!handle) {
    return;
  }
  DWORD preference = 2; // DWMWCP_ROUND
  DwmSetWindowAttribute(handle, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */,
                        &preference, sizeof(preference));
  BOOL dark =
      (AppTheme::effectiveTheme() == AppTheme::Theme::Dark) ? TRUE : FALSE;
  DwmSetWindowAttribute(handle, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark,
                        sizeof(dark));
#else
  Q_UNUSED(popup);
#endif
}

} // namespace MeetingUI::Style
