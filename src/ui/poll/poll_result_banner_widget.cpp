// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/poll/poll_result_banner_widget.h"

#include "src/ui/app_icons.h"
#include "src/ui/app_theme.h"
#include "src/ui/native_child_geometry.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QFont>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QPainter>
#include <QtGui/QPalette>
#include <QtWidgets/QFrame>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

void setFixedPixelFont(QWidget *w, int px, bool bold = false) {
    if (!w) {
        return;
    }
    QFont f = w->font();
    f.setPixelSize(px);
    f.setBold(bold);
    w->setFont(f);
}

class PollResultGlassSurface final : public QFrame {
public:
    explicit PollResultGlassSurface(QWidget *parent = nullptr)
        : QFrame(parent) {
        Style::setSurfaceRole(*this, Style::SurfaceRole::Popup);
        setAttribute(Qt::WA_NoSystemBackground, true);
    }

protected:
    void paintEvent(QPaintEvent *event) override {
        Q_UNUSED(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto gp = Style::resolveGlassPalette();
        const bool isDark = Theme::effectiveTheme() == Theme::Theme::Dark;
        QColor fill = Theme::color(Theme::ColorRole::Surface);
        fill.setAlpha(isDark ? 236 : 246);
        Style::Primitives::drawGlassSurface(
            p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10.0,
            fill, Theme::color(Theme::ColorRole::Border), gp.highlightInner);
    }
};

} // namespace

PollResultBannerWidget::PollResultBannerWidget(QWidget *parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("pollResultBannerWidget"));
    // On X11/Windows, use WA_NativeWindow + NativeChildGeometry to float above
    // native video subsurfaces; on Wayland share the top-level backing store.
    if (!QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
        new NativeChildGeometry(*this);
        setAttribute(Qt::WA_NativeWindow);
    }
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);

    buildUi();
    retranslateUi();
    applyThemeVisuals();
    Theme::observeChanges(*this, [this]() { applyThemeVisuals(); });
    hide();
}

void PollResultBannerWidget::buildUi() {
    auto *outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    _surface = new PollResultGlassSurface(this);
    _surface->setObjectName(QStringLiteral("pollResultBannerSurface"));
    _surface->setFrameShape(QFrame::NoFrame);
    outer->addWidget(_surface);

    auto *row = new QHBoxLayout(_surface);
    row->setContentsMargins(14, 9, 10, 9);
    row->setSpacing(10);

    auto *textCol = new QVBoxLayout();
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(2);

    _titleLabel = new QLabel(_surface);
    Style::setTypographyRole(*_titleLabel, Style::TypographyRole::BodyMedium);
    setFixedPixelFont(_titleLabel, 13, true);
    _titleLabel->setTextFormat(Qt::PlainText);
    textCol->addWidget(_titleLabel);

    _summaryLabel = new QLabel(_surface);
    Style::setTypographyRole(*_summaryLabel, Style::TypographyRole::Caption);
    Style::setSemanticState(*_summaryLabel, Style::SemanticState::Muted);
    setFixedPixelFont(_summaryLabel, 12, false);
    _summaryLabel->setTextFormat(Qt::PlainText);
    textCol->addWidget(_summaryLabel);

    row->addLayout(textCol, 1);

    _viewBtn = new QPushButton(_surface);
    Style::setControlRole(*_viewBtn, Style::ControlRole::Primary);
    Style::setSizeVariant(*_viewBtn, Style::SizeVariant::Compact);
    setFixedPixelFont(_viewBtn, 12, true);
    _viewBtn->setFixedHeight(28);
    _viewBtn->setFocusPolicy(Qt::StrongFocus);
    _viewBtn->installEventFilter(this);
    _viewBtn->setCursor(Qt::PointingHandCursor);
    connect(_viewBtn, &QPushButton::clicked, this, [this]() {
        const QString pid = _pollId;
        const QPointer<PollResultBannerWidget> self(this);
        clearBanner();
        if (self && self->_pollId.isEmpty() && !pid.isEmpty()) {
            emit viewPollRequested(pid);
        }
    });
    row->addWidget(_viewBtn);

    _closeBtn = new QToolButton(_surface);
    Style::setControlRole(*_closeBtn, Style::ControlRole::IconButton);
    Style::setSizeVariant(*_closeBtn, Style::SizeVariant::Compact);
    _closeBtn->setFixedSize(24, 24);
    _closeBtn->setIconSize(QSize(13, 13));
    _closeBtn->setFocusPolicy(Qt::StrongFocus);
    _closeBtn->installEventFilter(this);
    _closeBtn->setCursor(Qt::PointingHandCursor);
    connect(_closeBtn, &QToolButton::clicked, this, [this]() {
        const QString pid = _pollId;
        const QPointer<PollResultBannerWidget> self(this);
        clearBanner();
        if (self && self->_pollId.isEmpty() && !pid.isEmpty()) {
            emit dismissed(pid);
        }
    });
    row->addWidget(_closeBtn);

    _autoHideTimer = new QTimer(this);
    _autoHideTimer->setSingleShot(true);
    connect(_autoHideTimer, &QTimer::timeout, this, &PollResultBannerWidget::clearBanner);
}

bool PollResultBannerWidget::eventFilter(QObject *watched, QEvent *event) {
    if ((watched == _viewBtn || watched == _closeBtn) && event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if ((key->modifiers() == Qt::NoModifier || key->modifiers() == Qt::KeypadModifier) &&
            (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter ||
             key->key() == Qt::Key_Space || key->key() == Qt::Key_Escape)) {
            if (!key->isAutoRepeat() && !_pollId.isEmpty()) {
                if (watched == _viewBtn && key->key() != Qt::Key_Escape) _viewBtn->click();
                else _closeBtn->click();
            }
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void PollResultBannerWidget::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event && event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
}

void PollResultBannerWidget::retranslateUi() {
    if (_viewBtn) {
        _viewBtn->setText(QCoreApplication::translate("MeetingUI", "View Results"));
    }
    if (_closeBtn) {
        _closeBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Dismiss"));
        _closeBtn->setAccessibleName(_closeBtn->toolTip());
    }
}

void PollResultBannerWidget::applyThemeVisuals() {
    const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark
        ? Theme::Tone::Dark
        : Theme::Tone::Light;
    Theme::applySurfacePalette(*this, tone);

    if (_surface) {
        _surface->update();
    }
    if (_titleLabel) {
        QPalette pal = _titleLabel->palette();
        pal.setColor(QPalette::WindowText, Theme::color(Theme::ColorRole::Text));
        _titleLabel->setPalette(pal);
    }
    if (_summaryLabel) {
        QPalette pal = _summaryLabel->palette();
        pal.setColor(QPalette::WindowText, Theme::color(Theme::ColorRole::TextSecondary));
        _summaryLabel->setPalette(pal);
    }
    if (_closeBtn) {
        _closeBtn->setIcon(Theme::icon(Theme::Icon::Close, Theme::ColorRole::TextSecondary));
    }
}

void PollResultBannerWidget::showPublishedPoll(const PollCardData &poll, int autoHideMs) {
    if (poll.pollId.isEmpty() || poll.status != cohavora::poll::PollStatus::Published) {
        clearBanner();
        return;
    }

    _pollId = poll.pollId;

    const PollOptionRowData *winner = nullptr;
    for (const PollOptionRowData &opt : poll.options) {
        if (!winner || opt.count > winner->count) {
            winner = &opt;
        }
    }

    const QFontMetrics titleFm(_titleLabel->font());
    const QString titleText = QCoreApplication::translate("MeetingUI", "Poll Result: %1")
        .arg(titleFm.elidedText(poll.title, Qt::ElideRight, 340));
    if (_titleLabel->text() != titleText) {
        _titleLabel->setText(titleText);
    }

    QString summaryText;
    if (winner && poll.countsVisible) {
        const QFontMetrics sumFm(_summaryLabel->font());
        summaryText = QCoreApplication::translate("MeetingUI", "Leading: %1 (%2%, %3 voted)")
            .arg(sumFm.elidedText(winner->text, Qt::ElideRight, 200))
            .arg(QString::number(winner->percentage, 'f', 0))
            .arg(poll.totalVoters);
    } else {
        summaryText = QCoreApplication::translate("MeetingUI", "%1 participants voted")
            .arg(poll.totalVoters);
    }
    if (_summaryLabel->text() != summaryText) {
        _summaryLabel->setText(summaryText);
    }

    adjustSize();
    const bool wasVisible = isVisible();
    if (!wasVisible) {
        show();
    }
    raise();
    if (!wasVisible) {
        emit visibilityStateChanged(true);
    }

    if (_autoHideTimer) {
        if (autoHideMs > 0) {
            _autoHideTimer->start(autoHideMs);
        } else {
            _autoHideTimer->stop();
        }
    }
}

void PollResultBannerWidget::clearBanner() {
    if (_autoHideTimer && _autoHideTimer->isActive()) {
        _autoHideTimer->stop();
    }
    _pollId.clear();
    if (isVisible()) {
        hide();
        emit visibilityStateChanged(false);
    }
}

void PollResultBannerWidget::repositionInStage(QWidget *stage, int topOffsetPx) {
    if (!stage) {
        return;
    }
    if (parentWidget() != stage) {
        setParent(stage);
    }
    repositionInColumn(0, stage->width(), topOffsetPx);
}

void PollResultBannerWidget::repositionInColumn(int columnX, int columnWidth, int topOffsetPx) {
    const int maxW = std::clamp(columnWidth - 32, 260, 540);
    setMaximumWidth(maxW);
    adjustSize();
    const QSize sz = sizeHint().boundedTo(QSize(maxW, 120));
    const int x = columnX + std::max(12, (columnWidth - sz.width()) / 2);
    const int y = std::max(4, topOffsetPx);
    setGeometry(x, y, sz.width(), sz.height());
    if (isVisible()) {
        raise();
    }
}

} // namespace MeetingUI
