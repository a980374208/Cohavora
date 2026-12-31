// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/poll/meeting_poll_panel_widget.h"
#include "src/ui/whiteboard/accessible_combo_box.h"

#include "src/ui/app_icons.h"
#include "src/ui/poll/poll_draft_option_delegate.h"
#include "src/ui/poll/poll_draft_options_model.h"
#include "src/ui/poll/poll_item_delegate.h"
#include "src/ui/share_popup_privacy.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QMetaObject>
#include <QtCore/QPersistentModelIndex>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <QtGui/QFont>
#include <QtGui/QFontMetrics>
#include <QtGui/QHideEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QContextMenuEvent>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPalette>
#include <QtGui/QPen>
#include <QtGui/QResizeEvent>
#include <QtGui/QShowEvent>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QAccessibleWidget>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFrame>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListView>
#include <QtWidgets/QMenu>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QStackedWidget>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <utility>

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

class PollGlassTint final : public QWidget {
public:
    explicit PollGlassTint(QWidget *parent)
        : QWidget(parent) {
        setObjectName(QStringLiteral("PollGlassTint"));
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setFocusPolicy(Qt::NoFocus);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        const auto *parent = parentWidget();
        const auto *bg = parent
            ? parent->findChild<QWidget *>(QStringLiteral("cohavoraEffectBackground"), Qt::FindDirectChildrenOnly)
            : nullptr;
        if (!bg || !bg->isVisible()) {
            return;
        }
        QPainter p(this);
        p.fillRect(rect(), Style::resolveGlassPalette().sidebar);
    }
};

class PollLeftEdgeShadowStrip final : public QWidget {
public:
    explicit PollLeftEdgeShadowStrip(QWidget *parent)
        : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setFocusPolicy(Qt::NoFocus);
        setFixedWidth(10);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        if (width() <= 0 || height() <= 0) {
            return;
        }
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, false);
        const QColor borderColor = Theme::color(Theme::ColorRole::Border);
        p.setPen(QPen(borderColor, 1));
        p.drawLine(0, 0, 0, height());

        QLinearGradient shadow(1, 0, 9, 0);
        shadow.setColorAt(0.0, QColor(0, 0, 0, 36));
        shadow.setColorAt(1.0, QColor(0, 0, 0, 0));
        p.fillRect(QRect(1, 0, 8, height()), shadow);
    }
};

class PollAccessibleDecoration final : public QAccessibleWidget {
public:
    explicit PollAccessibleDecoration(QWidget *widget)
        : QAccessibleWidget(widget, QAccessible::NoRole) {}
    int childCount() const override { return 0; }
    QAccessibleInterface *child(int) const override { return nullptr; }
    int indexOfChild(const QAccessibleInterface *) const override { return -1; }
    QAccessibleInterface *childAt(int, int) const override { return nullptr; }
    QRect rect() const override { return {}; }
    QAccessible::State state() const override {
        QAccessible::State s;
        s.invisible = true;
        return s;
    }
};

QAccessibleInterface *pollDecorationFactory(const QString &, QObject *object) {
    if (auto *tint = dynamic_cast<PollGlassTint *>(object)) {
        return new PollAccessibleDecoration(tint);
    }
    if (auto *strip = dynamic_cast<PollLeftEdgeShadowStrip *>(object)) {
        return new PollAccessibleDecoration(strip);
    }
    return nullptr;
}

void ensurePollAccessibleFactory() {
    static const bool installed = [] {
        QAccessible::installFactory(pollDecorationFactory);
        return true;
    }();
    Q_UNUSED(installed);
}

class PollFeedbackBannerLabel final : public QLabel {
public:
    explicit PollFeedbackBannerLabel(QWidget *parent = nullptr)
        : QLabel(parent) {
        Style::setSurfaceRole(*this, Style::SurfaceRole::Banner);
        Style::setTypographyRole(*this, Style::TypographyRole::Caption);
        setContentsMargins(10, 6, 10, 6);
    }

    void setErrorState(bool isError) {
        isError_ = isError;
        Style::setSemanticState(*this,
            isError ? Style::SemanticState::Danger : Style::SemanticState::Success);
        QPalette pal = palette();
        pal.setColor(QPalette::WindowText,
            Theme::color(isError ? Theme::ColorRole::Danger : Theme::ColorRole::Success));
        setPalette(pal);
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QColor fg = Theme::color(isError_ ? Theme::ColorRole::Danger : Theme::ColorRole::Success);
        QColor bg = fg;
        bg.setAlpha(28);
        QColor border = fg;
        border.setAlpha(90);
        Style::Primitives::drawGlassSurface(
            p, QRectF(rect()).adjusted(10.0, 4.0, -10.0, 0.0), 6.0, bg, border);
        QLabel::paintEvent(event);
    }

private:
    bool isError_ = false;
};

bool currentPollFooter(const QPersistentModelIndex &footer, const QString &id) {
    return footer.isValid() && !id.isEmpty() &&
        footer.data(MeetingPollModel::RowKindRole).toInt() == static_cast<int>(PollRowKind::PollFooter) &&
        footer.data(MeetingPollModel::PollIdRole).toString() == id;
}

bool canShowVoters(const QPersistentModelIndex &footer, const QString &id) {
    return currentPollFooter(footer, id) && !footer.data(MeetingPollModel::AnonymousRole).toBool() &&
        footer.data(MeetingPollModel::CountsVisibleRole).toBool() &&
        footer.data(MeetingPollModel::TotalVotersRole).toInt() > 0;
}

struct VoterDetailRow {
    bool isSectionHeader = false;
    QString primary;
    QString secondary;
    std::size_t option = 0;
    QString voterId;
};

class VoterDetailListModel final : public QAbstractListModel {
public:
    explicit VoterDetailListModel(QObject *parent = nullptr)
        : QAbstractListModel(parent) {}

    int setRows(std::vector<VoterDetailRow> rows, int current) {
        int next = rows.empty() ? -1 : 0;
        if (current >= 0 && current < static_cast<int>(_rows.size())) {
            const auto &old = _rows[static_cast<std::size_t>(current)];
            const auto it = std::find_if(rows.begin(), rows.end(), [&](const auto &item) {
                return item.option == old.option && item.isSectionHeader == old.isSectionHeader &&
                    item.voterId == old.voterId;
            });
            if (it != rows.end()) next = static_cast<int>(it - rows.begin());
        }
        beginResetModel();
        _rows = std::move(rows);
        endResetModel();
        return next;
    }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(_rows.size());
    }

    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override {
        if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_rows.size())) {
            return {};
        }
        const VoterDetailRow &r = _rows[static_cast<std::size_t>(index.row())];
        if (role == Qt::DisplayRole) {
            return r.primary;
        }
        if (role == Qt::AccessibleTextRole) {
            return r.secondary.isEmpty() ? r.primary : r.primary + QStringLiteral(" · ") + r.secondary;
        }
        if (role == Qt::UserRole + 1) {
            return r.isSectionHeader;
        }
        if (role == Qt::UserRole + 2) {
            return r.secondary;
        }
        return {};
    }

private:
    std::vector<VoterDetailRow> _rows;
};

class VoterDetailItemDelegate final : public QStyledItemDelegate {
public:
    explicit VoterDetailItemDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent) {}

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const bool isHdr = index.data(Qt::UserRole + 1).toBool();
        return QSize(std::max(220, option.rect.width()), isHdr ? 34 : 36);
    }

    void paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const override {
        if (!painter || !index.isValid()) {
            return;
        }
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        painter->setRenderHint(QPainter::TextAntialiasing, true);

        const bool isHdr = index.data(Qt::UserRole + 1).toBool();
        const QString primary = index.data(Qt::DisplayRole).toString();
        const QString secondary = index.data(Qt::UserRole + 2).toString();

        QFont f = option.font;
        f.setPixelSize(isHdr ? 12 : 13);
        f.setBold(isHdr);
        painter->setFont(f);

        if (isHdr) {
            const QRect r = option.rect.adjusted(8, 5, -8, -2);
            painter->setPen(QPen(Theme::color(Theme::ColorRole::Border), 1.0));
            painter->setBrush(Theme::color(Theme::ColorRole::SurfaceAlt));
            painter->drawRoundedRect(r, 6, 6);
            painter->setPen(Theme::color(Theme::ColorRole::Text));
            painter->drawText(r.adjusted(10, 0, -64, 0), Qt::AlignVCenter | Qt::AlignLeft,
                painter->fontMetrics().elidedText(primary, Qt::ElideRight, std::max(40, r.width() - 74)));
            if (!secondary.isEmpty()) {
                painter->setPen(Theme::color(Theme::ColorRole::Accent));
                painter->drawText(r.adjusted(10, 0, -10, 0), Qt::AlignVCenter | Qt::AlignRight, secondary);
            }
        } else {
            const QRect r = option.rect.adjusted(16, 2, -14, -2);
            painter->setPen(Theme::color(Theme::ColorRole::Text));
            const QFontMetrics fm(f);
            painter->drawText(
                r,
                Qt::AlignVCenter | Qt::AlignLeft,
                fm.elidedText(primary, Qt::ElideRight, r.width()));
        }
        if (option.state.testFlag(QStyle::State_HasFocus)) {
            painter->setPen(QPen(Theme::color(Theme::ColorRole::Accent), 2.0));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(option.rect.adjusted(5, 1, -5, -1), 6, 6);
        }
        painter->restore();
    }
};

} // namespace

struct MeetingPollPanelWidget::ExportRequest {
    QPersistentModelIndex footer;
    QString pollId;
    bool countsVisible = footer.data(MeetingPollModel::CountsVisibleRole).toBool();
    bool named = !footer.data(MeetingPollModel::AnonymousRole).toBool();
    bool authority = footer.data(MeetingPollModel::LocalIsAuthorityRole).toBool();

    bool current() const {
        return currentPollFooter(footer, pollId) &&
            (!countsVisible || footer.data(MeetingPollModel::CountsVisibleRole).toBool()) &&
            (!named || !footer.data(MeetingPollModel::AnonymousRole).toBool()) &&
            (!authority || footer.data(MeetingPollModel::LocalIsAuthorityRole).toBool());
    }
};

MeetingPollPanelWidget::MeetingPollPanelWidget(QWidget *parent)
    : QWidget(parent) {
    ensurePollAccessibleFactory();
    setObjectName(QStringLiteral("meetingPollPanelWidget"));
    Style::setSurfaceRole(*this, Style::SurfaceRole::Sidebar);
    setMinimumWidth(320);
    _tone = Theme::effectiveTheme() == Theme::Theme::Dark
        ? Theme::Tone::Dark
        : Theme::Tone::Light;

    buildUi();
    retranslateUi();
    syncDraftOptionBounds();
    updateEmptyState();
    applyToneStyles();

    Theme::observeChanges(*this, [this]() {
        const auto nextTone = Theme::effectiveTheme() == Theme::Theme::Dark
            ? Theme::Tone::Dark
            : Theme::Tone::Light;
        setTone(nextTone);
    });
}

void MeetingPollPanelWidget::buildUi() {
    _glassTint = new PollGlassTint(this);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(2, 0, 6, 0);
    root->setSpacing(0);

    _headerBar = new QWidget(this);
    _headerBar->setObjectName(QStringLiteral("pollPanelHeaderBar"));
    Style::setSurfaceRole(*_headerBar, Style::SurfaceRole::HeaderBar);
    _headerBar->setFixedHeight(46);
    auto *hdrLayout = new QHBoxLayout(_headerBar);
    hdrLayout->setContentsMargins(14, 6, 8, 6);
    hdrLayout->setSpacing(6);

    _backBtn = new QToolButton(_headerBar);
    _backBtn->setObjectName(QStringLiteral("pollHeaderIconBtn"));
    _backBtn->setFixedSize(28, 28);
    _backBtn->setIconSize(QSize(14, 14));
    _backBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_backBtn, Style::ControlRole::IconButton);
    Style::setSizeVariant(*_backBtn, Style::SizeVariant::Compact);
    _backBtn->hide();
    connect(_backBtn, &QToolButton::clicked, this, [this]() {
        switchSubPage(SubPage::PollList);
    });
    hdrLayout->addWidget(_backBtn);

    _titleLabel = new QLabel(_headerBar);
    Style::setTypographyRole(*_titleLabel, Style::TypographyRole::Subtitle);
    setFixedPixelFont(_titleLabel, 14, true);
    hdrLayout->addWidget(_titleLabel, 1);

    _createBtn = new QPushButton(_headerBar);
    _createBtn->setObjectName(QStringLiteral("pollHeaderCreateBtn"));
    _createBtn->setFixedHeight(28);
    _createBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_createBtn, Style::ControlRole::Primary);
    Style::setSizeVariant(*_createBtn, Style::SizeVariant::Compact);
    setFixedPixelFont(_createBtn, 12, true);
    _createBtn->setVisible(_localIsAuthority);
    connect(_createBtn, &QPushButton::clicked, this, &MeetingPollPanelWidget::openCreatePollDialog);
    hdrLayout->addWidget(_createBtn);

    _windowModeBtn = new QToolButton(_headerBar);
    _windowModeBtn->setObjectName(QStringLiteral("pollHeaderIconBtn"));
    _windowModeBtn->setFixedSize(28, 28);
    _windowModeBtn->setIconSize(QSize(14, 14));
    _windowModeBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_windowModeBtn, Style::ControlRole::IconButton);
    Style::setSizeVariant(*_windowModeBtn, Style::SizeVariant::Compact);
    connect(_windowModeBtn, &QToolButton::clicked, this, [this]() {
        if (_embeddedMode) {
            emit detachWindowRequested();
        } else {
            emit embedWindowRequested();
        }
    });
    hdrLayout->addWidget(_windowModeBtn);

    _closeBtn = new QToolButton(_headerBar);
    _closeBtn->setObjectName(QStringLiteral("pollHeaderIconBtn"));
    _closeBtn->setFixedSize(28, 28);
    _closeBtn->setIconSize(QSize(14, 14));
    _closeBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_closeBtn, Style::ControlRole::IconButton);
    Style::setSizeVariant(*_closeBtn, Style::SizeVariant::Compact);
    connect(_closeBtn, &QToolButton::clicked, this, &MeetingPollPanelWidget::closeRequested);
    hdrLayout->addWidget(_closeBtn);

    root->addWidget(_headerBar);

    _feedbackLabel = new PollFeedbackBannerLabel(this);
    setFixedPixelFont(_feedbackLabel, 12);
    _feedbackLabel->setWordWrap(true);
    _feedbackLabel->setContentsMargins(16, 8, 16, 6);
    _feedbackLabel->hide();
    root->addWidget(_feedbackLabel);

    _feedbackTimer = new QTimer(this);
    _feedbackTimer->setSingleShot(true);
    _feedbackTimer->setInterval(3200);
    connect(_feedbackTimer, &QTimer::timeout, this, [this]() {
        if (_feedbackLabel) {
            _feedbackLabel->clear();
            _feedbackLabel->hide();
        }
    });

    _pageStack = new QStackedWidget(this);
    _pageStack->setAutoFillBackground(false);
    Style::setSurfaceRole(*_pageStack, Style::SurfaceRole::ContentTransparent);
    _pageStack->addWidget(buildListPage());
    _pageStack->addWidget(buildCreatePollPage());
    _pageStack->addWidget(buildVoterDetailPage());
    root->addWidget(_pageStack, 1);

    _leftEdgeShadowStrip = new PollLeftEdgeShadowStrip(this);
    _leftEdgeShadowStrip->raise();
    syncLeftEdgeShadowStrip();

    _countdownTimer = new QTimer(this);
    _countdownTimer->setInterval(1000);
    connect(_countdownTimer, &QTimer::timeout, this, [this]() {
        if (!isVisible() || !_model || !_model->hasActiveTimedOpenPoll()) {
            syncCountdownTimer();
            return;
        }
        _model->refreshOpenCountdowns();
    });

    _relayoutTimer = new QTimer(this);
    _relayoutTimer->setSingleShot(true);
    _relayoutTimer->setInterval(16);
    connect(_relayoutTimer, &QTimer::timeout, this, [this]() {
        if (_listView && _listView->model()) {
            _listView->doItemsLayout();
        }
    });
}

QWidget *MeetingPollPanelWidget::buildListPage() {
    auto *page = new QWidget(this);
    page->setAutoFillBackground(false);
    Style::setSurfaceRole(*page, Style::SurfaceRole::ContentTransparent);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 6, 0, 6);
    layout->setSpacing(0);

    // Mandatory MVD QListView + MeetingPollModel + PollItemDelegate
    _model = new MeetingPollModel(this);
    _delegate = new PollItemDelegate(this);
    _listView = new QListView(page);
    _listView->setObjectName(QStringLiteral("meetingPollListView"));
    _listView->installEventFilter(this);
    _listView->viewport()->installEventFilter(this);
    _listView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_listView, Style::SurfaceRole::ContentTransparent);
    _listView->setModel(_model);
    _listView->setItemDelegate(_delegate);
    _listView->setFrameShape(QFrame::NoFrame);
    _listView->setSelectionMode(QAbstractItemView::NoSelection);
    _listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _listView->setResizeMode(QListView::Adjust);
    _listView->setMouseTracking(true);
    if (_listView->viewport()) {
        _listView->viewport()->setAutoFillBackground(false);
        Style::setSurfaceRole(*_listView->viewport(), Style::SurfaceRole::ContentTransparent);
        _listView->viewport()->setMouseTracking(true);
    }

    connect(_model, &MeetingPollModel::openUnvotedCountChanged,
            this, &MeetingPollPanelWidget::openUnvotedCountChanged);
    connect(_model, &MeetingPollModel::pollsUpdated, this, [this]() {
        const QPointer<MeetingPollPanelWidget> self(this);
        if (_exportRequest && !_exportRequest->current()) retireExport();
        if (!self) return;
        if (_subPage == SubPage::VoterDetail && !canShowVoters(_detailFooter, _detailPollId))
            switchSubPage(SubPage::PollList);
        if (!self) return;
        updateEmptyState();
        syncCountdownTimer();
    });

    connect(_delegate, &PollItemDelegate::optionToggled, this, [this](const QString &pollId, int optionIndex) {
        _model->toggleDraftOption(pollId, optionIndex);
    });
    connect(_delegate, &PollItemDelegate::submitVoteRequested, this, [this](const QString &pollId) {
        if (!_model->canSubmitVote(pollId)) {
            return;
        }
        const auto selection = _model->draftSelection(pollId);
        if (!selection.empty()) {
            emit castVoteRequested(pollId, selection);
        }
    });
    connect(_delegate, &PollItemDelegate::manageActionRequested,
            this, &MeetingPollPanelWidget::managePollRequested);
    connect(_delegate, &PollItemDelegate::detailRequested, this, [this](const QString &pollId) {
        const QPointer<MeetingPollPanelWidget> self(this);
        const QPersistentModelIndex footer(footerFor(pollId));
        if (!canShowVoters(footer, pollId)) return;
        resetVoterDetail();
        if (!self || !canShowVoters(footer, pollId) || _subPage != SubPage::PollList) return;
        _detailFooter = footer;
        _detailPollId = pollId;
        refreshVoterRows();
        const auto current = [&] {
            return self && _detailFooter == footer && _detailPollId == pollId && canShowVoters(footer, pollId);
        };
        if (!current() || _subPage != SubPage::PollList) return;
        switchSubPage(SubPage::VoterDetail);
        if (!current() || _subPage != SubPage::VoterDetail) return;
        _detailListView->setFocus(Qt::OtherFocusReason);
        if (!current()) return;
        requestVoterPage();
    });
    connect(_delegate, &PollItemDelegate::exportRequested,
            this, &MeetingPollPanelWidget::triggerExportMenu);
    connect(_delegate, &PollItemDelegate::historyToggleRequested, _model, &MeetingPollModel::toggleHistoryExpanded);

    layout->addWidget(_listView, 1);

    _emptyLabel = new QLabel(page);
    setFixedPixelFont(_emptyLabel, 13);
    _emptyLabel->setAlignment(Qt::AlignCenter);
    _emptyLabel->setWordWrap(true);
    _emptyLabel->setContentsMargins(24, 32, 24, 32);
    layout->addWidget(_emptyLabel, 1);

    return page;
}

QWidget *MeetingPollPanelWidget::buildCreatePollPage() {
    auto *page = new QWidget(this);
    page->setAutoFillBackground(false);
    Style::setSurfaceRole(*page, Style::SurfaceRole::ContentTransparent);
    auto *outer = new QVBoxLayout(page);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto *scroll = new QScrollArea(page);
    scroll->setObjectName(QStringLiteral("pollCreateScrollArea"));
    scroll->setAutoFillBackground(false);
    Style::setSurfaceRole(*scroll, Style::SurfaceRole::ContentTransparent);
    if (auto *vp = scroll->viewport()) {
        vp->setAutoFillBackground(false);
        Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
    }
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto *formHost = new QWidget(scroll);
    formHost->setObjectName(QStringLiteral("pollCreateFormHost"));
    formHost->setAutoFillBackground(false);
    Style::setSurfaceRole(*formHost, Style::SurfaceRole::ContentTransparent);
    auto *root = new QVBoxLayout(formHost);
    root->setContentsMargins(14, 12, 12, 12);
    root->setSpacing(10);

    _draftQuestionLabel = new QLabel(formHost);
    Style::setTypographyRole(*_draftQuestionLabel, Style::TypographyRole::Caption);
    setFixedPixelFont(_draftQuestionLabel, 12, true);
    root->addWidget(_draftQuestionLabel);

    _draftTitleEdit = new QLineEdit(formHost);
    _draftTitleEdit->setObjectName(QStringLiteral("pollDraftTitleEdit"));
    _draftTitleEdit->setMaxLength(static_cast<int>(cohavora::poll::kMaxTitleCodepoints));
    _draftTitleEdit->setMinimumHeight(34);
    Style::setSurfaceRole(*_draftTitleEdit, Style::SurfaceRole::InputField);
    Style::setSizeVariant(*_draftTitleEdit, Style::SizeVariant::Normal);
    setFixedPixelFont(_draftTitleEdit, 13);
    root->addWidget(_draftTitleEdit);

    auto *optsHeader = new QHBoxLayout();
    optsHeader->setContentsMargins(0, 2, 0, 0);
    _draftOptionsLabel = new QLabel(formHost);
    Style::setTypographyRole(*_draftOptionsLabel, Style::TypographyRole::Caption);
    setFixedPixelFont(_draftOptionsLabel, 12, true);
    optsHeader->addWidget(_draftOptionsLabel);
    optsHeader->addStretch(1);

    _draftAddOptionBtn = new QPushButton(formHost);
    _draftAddOptionBtn->setObjectName(QStringLiteral("pollSecondaryBtn"));
    _draftAddOptionBtn->setCursor(Qt::PointingHandCursor);
    _draftAddOptionBtn->setFixedHeight(26);
    Style::setControlRole(*_draftAddOptionBtn, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_draftAddOptionBtn, Style::SizeVariant::Compact);
    setFixedPixelFont(_draftAddOptionBtn, 12, true);
    connect(_draftAddOptionBtn, &QPushButton::clicked, this, [this]() {
        if (!_draftOptionsModel || !_draftOptionsView) {
            return;
        }
        if (_draftOptionsModel->addOption()) {
            const int newRow = _draftOptionsModel->rowCount() - 1;
            const QModelIndex idx = _draftOptionsModel->index(newRow);
            _draftOptionsView->setCurrentIndex(idx);
            _draftOptionsView->edit(idx);
        }
    });
    optsHeader->addWidget(_draftAddOptionBtn);
    root->addLayout(optsHeader);

    // Mandatory MVD QListView + PollDraftOptionsModel + PollDraftOptionDelegate
    _draftOptionsModel = new PollDraftOptionsModel(this);
    _draftOptionsDelegate = new PollDraftOptionDelegate(this);
    _draftOptionsView = new QListView(formHost);
    _draftOptionsView->setObjectName(QStringLiteral("pollDraftOptionsListView"));
    _draftOptionsView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_draftOptionsView, Style::SurfaceRole::ContentTransparent);
    if (auto *vp = _draftOptionsView->viewport()) {
        vp->setAutoFillBackground(false);
        Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
    }
    _draftOptionsView->setModel(_draftOptionsModel);
    _draftOptionsView->setItemDelegate(_draftOptionsDelegate);
    _draftOptionsView->setFrameShape(QFrame::NoFrame);
    _draftOptionsView->setSelectionMode(QAbstractItemView::SingleSelection);
    _draftOptionsView->setEditTriggers(
        QAbstractItemView::CurrentChanged |
        QAbstractItemView::SelectedClicked |
        QAbstractItemView::DoubleClicked |
        QAbstractItemView::EditKeyPressed |
        QAbstractItemView::AnyKeyPressed);
    _draftOptionsView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _draftOptionsView->setUniformItemSizes(true);
    _draftOptionsView->setMinimumHeight(132);
    _draftOptionsView->setMaximumHeight(220);

    connect(_draftOptionsDelegate, &PollDraftOptionDelegate::removeRequested, this, [this](int row) {
        if (_draftOptionsModel) {
            _draftOptionsModel->removeOption(row);
        }
    });
    connect(_draftOptionsModel, &PollDraftOptionsModel::optionsChanged,
            this, &MeetingPollPanelWidget::syncDraftOptionBounds);
    root->addWidget(_draftOptionsView);

    auto *modeRow = new QHBoxLayout();
    modeRow->setSpacing(8);
    _draftModeLabel = new QLabel(formHost);
    setFixedPixelFont(_draftModeLabel, 12, true);
    modeRow->addWidget(_draftModeLabel);

    _draftChoiceModeCombo = createAccessibleComboBox(formHost);
    Style::setControlRole(*_draftChoiceModeCombo, Style::ControlRole::CompactChoice);
    Style::setSizeVariant(*_draftChoiceModeCombo, Style::SizeVariant::Compact);
    _draftChoiceModeCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Choice Mode"));
    _draftChoiceModeCombo->addItem(QString(), static_cast<int>(cohavora::poll::PollChoiceMode::SingleChoice));
    _draftChoiceModeCombo->addItem(QString(), static_cast<int>(cohavora::poll::PollChoiceMode::MultipleChoice));
    connect(_draftChoiceModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (!_draftChoiceModeCombo || !_draftMultiBoundsRow) {
            return;
        }
        const bool isMulti = _draftChoiceModeCombo->currentData().toInt() ==
            static_cast<int>(cohavora::poll::PollChoiceMode::MultipleChoice);
        _draftMultiBoundsRow->setVisible(isMulti);
        syncDraftOptionBounds();
    });
    modeRow->addWidget(_draftChoiceModeCombo, 1);
    root->addLayout(modeRow);

    _draftMultiBoundsRow = new QWidget(formHost);
    auto *boundsLayout = new QHBoxLayout(_draftMultiBoundsRow);
    boundsLayout->setContentsMargins(0, 0, 0, 0);
    boundsLayout->setSpacing(6);

    _draftMinLabel = new QLabel(_draftMultiBoundsRow);
    setFixedPixelFont(_draftMinLabel, 12);
    boundsLayout->addWidget(_draftMinLabel);

    _draftMinSpin = new QSpinBox(_draftMultiBoundsRow);
    _draftMinSpin->setRange(1, 10);
    _draftMinSpin->setValue(1);
    Style::setSurfaceRole(*_draftMinSpin, Style::SurfaceRole::InputField);
    Style::setSizeVariant(*_draftMinSpin, Style::SizeVariant::Compact);
    setFixedPixelFont(_draftMinSpin, 12);
    boundsLayout->addWidget(_draftMinSpin);

    _draftMaxLabel = new QLabel(_draftMultiBoundsRow);
    setFixedPixelFont(_draftMaxLabel, 12);
    boundsLayout->addWidget(_draftMaxLabel);

    _draftMaxSpin = new QSpinBox(_draftMultiBoundsRow);
    _draftMaxSpin->setRange(1, 10);
    _draftMaxSpin->setValue(2);
    Style::setSurfaceRole(*_draftMaxSpin, Style::SurfaceRole::InputField);
    Style::setSizeVariant(*_draftMaxSpin, Style::SizeVariant::Compact);
    setFixedPixelFont(_draftMaxSpin, 12);
    boundsLayout->addWidget(_draftMaxSpin);
    boundsLayout->addStretch(1);

    connect(_draftMinSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int val) {
        if (_draftMaxSpin && _draftMaxSpin->value() < val) {
            _draftMaxSpin->setValue(val);
        }
    });
    _draftMultiBoundsRow->hide();
    root->addWidget(_draftMultiBoundsRow);

    auto *visRow = new QHBoxLayout();
    visRow->setSpacing(8);
    _draftVisLabel = new QLabel(formHost);
    setFixedPixelFont(_draftVisLabel, 12, true);
    visRow->addWidget(_draftVisLabel);

    _draftVisibilityCombo = createAccessibleComboBox(formHost);
    Style::setControlRole(*_draftVisibilityCombo, Style::ControlRole::CompactChoice);
    Style::setSizeVariant(*_draftVisibilityCombo, Style::SizeVariant::Compact);
    _draftVisibilityCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Result Visibility"));
    _draftVisibilityCombo->addItem(QString(), static_cast<int>(cohavora::poll::PollResultVisibility::LivePublic));
    _draftVisibilityCombo->addItem(QString(), static_cast<int>(cohavora::poll::PollResultVisibility::AfterVote));
    _draftVisibilityCombo->addItem(QString(), static_cast<int>(cohavora::poll::PollResultVisibility::HostOnlyUntilPublished));
    visRow->addWidget(_draftVisibilityCombo, 1);
    root->addLayout(visRow);

    auto *durRow = new QHBoxLayout();
    durRow->setSpacing(8);
    _draftDurationLabel = new QLabel(formHost);
    setFixedPixelFont(_draftDurationLabel, 12, true);
    durRow->addWidget(_draftDurationLabel);

    _draftDurationCombo = createAccessibleComboBox(formHost);
    Style::setControlRole(*_draftDurationCombo, Style::ControlRole::CompactChoice);
    Style::setSizeVariant(*_draftDurationCombo, Style::SizeVariant::Compact);
    _draftDurationCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Duration"));
    for (int secs : {0, 60, 180, 300, 600, 900, 1800}) {
        _draftDurationCombo->addItem(QString(), secs);
    }
    durRow->addWidget(_draftDurationCombo, 1);
    root->addLayout(durRow);

    _draftAnonymousCheck = new QCheckBox(formHost);
    Style::setSizeVariant(*_draftAnonymousCheck, Style::SizeVariant::Compact);
    setFixedPixelFont(_draftAnonymousCheck, 12);
    root->addWidget(_draftAnonymousCheck);

    _draftAllowChangeCheck = new QCheckBox(formHost);
    Style::setSizeVariant(*_draftAllowChangeCheck, Style::SizeVariant::Compact);
    setFixedPixelFont(_draftAllowChangeCheck, 12);
    root->addWidget(_draftAllowChangeCheck);

    _draftPublishOnCloseCheck = new QCheckBox(formHost);
    Style::setSizeVariant(*_draftPublishOnCloseCheck, Style::SizeVariant::Compact);
    setFixedPixelFont(_draftPublishOnCloseCheck, 12);
    root->addWidget(_draftPublishOnCloseCheck);

    _draftErrorLabel = new QLabel(formHost);
    Style::setTypographyRole(*_draftErrorLabel, Style::TypographyRole::Caption);
    Style::setSemanticState(*_draftErrorLabel, Style::SemanticState::Danger);
    setFixedPixelFont(_draftErrorLabel, 12);
    _draftErrorLabel->setWordWrap(true);
    _draftErrorLabel->hide();
    root->addWidget(_draftErrorLabel);

    root->addStretch(1);
    scroll->setWidget(formHost);
    formHost->setAutoFillBackground(false);
    if (auto *vp = scroll->viewport()) {
        vp->setAutoFillBackground(false);
    }
    outer->addWidget(scroll, 1);

    auto *footer = new QWidget(page);
    footer->setObjectName(QStringLiteral("pollSubPageFooter"));
    Style::setSurfaceRole(*footer, Style::SurfaceRole::Toolbar);
    auto *footerRow = new QHBoxLayout(footer);
    footerRow->setContentsMargins(14, 10, 12, 10);
    footerRow->setSpacing(8);
    footerRow->addStretch(1);

    _draftCancelBtn = new QPushButton(footer);
    _draftCancelBtn->setObjectName(QStringLiteral("pollSecondaryBtn"));
    _draftCancelBtn->setFixedHeight(32);
    _draftCancelBtn->setMinimumWidth(76);
    _draftCancelBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_draftCancelBtn, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_draftCancelBtn, Style::SizeVariant::Compact);
    setFixedPixelFont(_draftCancelBtn, 12, true);
    connect(_draftCancelBtn, &QPushButton::clicked, this, [this]() {
        switchSubPage(SubPage::PollList);
    });
    footerRow->addWidget(_draftCancelBtn);

    _draftSubmitBtn = new QPushButton(footer);
    _draftSubmitBtn->setObjectName(QStringLiteral("pollPrimaryBtn"));
    _draftSubmitBtn->setFixedHeight(32);
    _draftSubmitBtn->setMinimumWidth(98);
    _draftSubmitBtn->setCursor(Qt::PointingHandCursor);
    Style::setControlRole(*_draftSubmitBtn, Style::ControlRole::Primary);
    Style::setSizeVariant(*_draftSubmitBtn, Style::SizeVariant::Compact);
    setFixedPixelFont(_draftSubmitBtn, 12, true);
    connect(_draftSubmitBtn, &QPushButton::clicked, this, &MeetingPollPanelWidget::submitCreateDraft);
    footerRow->addWidget(_draftSubmitBtn);

    outer->addWidget(footer);
    return page;
}

QWidget *MeetingPollPanelWidget::buildVoterDetailPage() {
    auto *page = new QWidget(this);
    page->setAutoFillBackground(false);
    Style::setSurfaceRole(*page, Style::SurfaceRole::ContentTransparent);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(10, 10, 8, 10);
    layout->setSpacing(8);

    _detailSubtitleLabel = new QLabel(page);
    Style::setTypographyRole(*_detailSubtitleLabel, Style::TypographyRole::BodyMedium);
    setFixedPixelFont(_detailSubtitleLabel, 13, true);
    _detailSubtitleLabel->setWordWrap(true);
    _detailSubtitleLabel->setContentsMargins(4, 0, 4, 2);
    layout->addWidget(_detailSubtitleLabel);

    auto *detailModel = new VoterDetailListModel(this);
    auto *detailDelegate = new VoterDetailItemDelegate(this);
    _detailListView = new QListView(page);
    _detailListView->setObjectName(QStringLiteral("pollVoterDetailListView"));
    _detailListView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_detailListView, Style::SurfaceRole::ContentTransparent);
    if (auto *vp = _detailListView->viewport()) {
        vp->setAutoFillBackground(false);
        Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
    }
    _detailListView->setModel(detailModel);
    _detailListView->setItemDelegate(detailDelegate);
    _detailListView->setFrameShape(QFrame::NoFrame);
    _detailListView->setSelectionMode(QAbstractItemView::NoSelection);
    _detailListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    layout->addWidget(_detailListView, 1);

    _detailMoreBtn = new QPushButton(page);
    _detailMoreBtn->setObjectName(QStringLiteral("pollPrimaryBtn"));
    Style::setControlRole(*_detailMoreBtn, Style::ControlRole::Primary);
    Style::setSizeVariant(*_detailMoreBtn, Style::SizeVariant::Compact);
    _detailMoreBtn->setMinimumHeight(32);
    _detailListView->installEventFilter(this);
    _detailMoreBtn->installEventFilter(this);
    _backBtn->installEventFilter(this);
    _windowModeBtn->installEventFilter(this);
    _closeBtn->installEventFilter(this);
    connect(_detailMoreBtn, &QPushButton::clicked, this, &MeetingPollPanelWidget::requestVoterPage);
    layout->addWidget(_detailMoreBtn, 0, Qt::AlignLeft);
    _detailMoreBtn->hide();

    return page;
}

QModelIndex MeetingPollPanelWidget::footerFor(const QString &pollId) const {
    if (pollId.isEmpty()) return {};
    for (int row = 0; row < _model->rowCount(); ++row) {
        const auto index = _model->index(row, 0);
        if (index.data(MeetingPollModel::RowKindRole).toInt() == static_cast<int>(PollRowKind::PollFooter) &&
            index.data(MeetingPollModel::PollIdRole).toString() == pollId) return index;
    }
    return {};
}

void MeetingPollPanelWidget::showPollActions(const QModelIndex &index) {
    const auto footer = footerFor(index.data(MeetingPollModel::PollIdRole).toString());
    if (!footer.isValid()) return;
    if (auto *visible = findChild<QMenu *>(QStringLiteral("pollActionsMenu")); visible && visible->isVisible()) return;
    const auto anchor = _listView->visualRect(index).intersected(_listView->viewport()->rect()).center();
    const auto pos = _listView->viewport()->mapToGlobal(anchor);
    auto *menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("pollActionsMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    Theme::styleMenu(*menu, _tone);
    _delegate->populateActions(*menu, footer, pos);
    if (!prepareSharePopup(*menu, window() && window()->property("cohavoraExcludeFromCapture").toBool())) {
        menu->deleteLater();
        return;
    }
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    // Do not preselect a destructive management action on keyboard entry.
    auto *initial = footer.data(MeetingPollModel::CanSubmitVoteRole).toBool()
        ? menu->actions().first() : menu->actions().last();
    const QPointer<QMenu> guard(menu);
    menu->popup(pos);
    if (guard && guard->isVisible()) guard->setActiveAction(initial);
}

bool MeetingPollPanelWidget::eventFilter(QObject *watched, QEvent *event) {
    const bool pollList = _subPage == SubPage::PollList && _listView &&
        (watched == _listView || watched == _listView->viewport());
    if (pollList && event->type() == QEvent::ContextMenu &&
        static_cast<QContextMenuEvent *>(event)->reason() == QContextMenuEvent::Keyboard) {
        showPollActions(_listView->currentIndex());
        return true;
    }
    if (event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (_subPage == SubPage::VoterDetail && key->key() == Qt::Key_Escape) {
            const QPointer<QListView> list(_listView);
            switchSubPage(SubPage::PollList);
            if (list) list->setFocus(Qt::BacktabFocusReason);
            return true;
        }
        const bool context = key->key() == Qt::Key_Menu ||
            (key->key() == Qt::Key_F10 && key->modifiers() == Qt::ShiftModifier);
        const bool activate = (key->modifiers() == Qt::NoModifier || key->modifiers() == Qt::KeypadModifier) &&
            (key->key() == Qt::Key_Space || key->key() == Qt::Key_Enter || key->key() == Qt::Key_Return);
        if (pollList && (context || activate)) {
            if (key->isAutoRepeat()) return true;
            const auto index = _listView->currentIndex();
            if (activate && _delegate->editorEvent(event, _model, {}, index)) return true;
            showPollActions(index);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void MeetingPollPanelWidget::revealPoll(const QString &pollId) {
    if (!_model || !_listView || pollId.isEmpty() || !_model->findPoll(pollId)) return;
    // The banner opens the result card. Voter details keep their own access checks.
    const QPointer<MeetingPollPanelWidget> self(this);
    switchSubPage(SubPage::PollList);
    if (!self) return;
    const auto header = [&] {
        for (int row = 0; row < _model->rowCount(); ++row) {
            const auto index = _model->index(row);
            if (index.data(MeetingPollModel::RowKindRole).toInt() == static_cast<int>(PollRowKind::PollHeader) &&
                index.data(MeetingPollModel::PollIdRole).toString() == pollId) return index;
        }
        return QModelIndex();
    };
    QPersistentModelIndex target(header());
    if (!target.isValid() && !_model->isHistoryExpanded() && _model->findPoll(pollId)) {
        _model->toggleHistoryExpanded();
        if (!self) return;
        target = header();
    }
    if (!target.isValid()) return;
    _listView->doItemsLayout();
    if (!self || !target.isValid() || _subPage != SubPage::PollList) return;
    _listView->setCurrentIndex(target);
    if (!self || !target.isValid() || _subPage != SubPage::PollList ||
        target != _listView->currentIndex() || target.data(MeetingPollModel::PollIdRole).toString() != pollId) return;
    _listView->scrollTo(target, QAbstractItemView::PositionAtTop);
    if (self && target.isValid() && target == _listView->currentIndex() && _subPage == SubPage::PollList) {
        _listView->setFocus(Qt::OtherFocusReason);
    }
}

void MeetingPollPanelWidget::switchSubPage(SubPage page) {
    const QPointer<MeetingPollPanelWidget> self(this);
    const auto previous = _subPage;
    _subPage = page;
    if (previous == SubPage::VoterDetail && page != SubPage::VoterDetail) {
        resetVoterDetail();
        if (!self || _subPage != page) return;
    }
    if (_pageStack) {
        _pageStack->setCurrentIndex(static_cast<int>(page));
        if (!self || _subPage != page) return;
    }
    if (_backBtn) {
        _backBtn->setVisible(page != SubPage::PollList);
    }
    if (_createBtn) {
        _createBtn->setVisible(_localIsAuthority && page == SubPage::PollList);
    }
    retranslateUi();
}

void MeetingPollPanelWidget::resetCreateDraftForm() {
    if (_draftTitleEdit) {
        _draftTitleEdit->clear();
    }
    if (_draftOptionsModel) {
        while (_draftOptionsModel->rowCount() > 2) {
            _draftOptionsModel->removeOption(_draftOptionsModel->rowCount() - 1);
        }
        for (int r = 0; r < _draftOptionsModel->rowCount(); ++r) {
            _draftOptionsModel->setData(_draftOptionsModel->index(r), QString(), Qt::EditRole);
        }
    }
    if (_draftChoiceModeCombo) {
        _draftChoiceModeCombo->setCurrentIndex(0);
    }
    if (_draftMultiBoundsRow) {
        _draftMultiBoundsRow->hide();
    }
    if (_draftMinSpin) {
        _draftMinSpin->setValue(1);
    }
    if (_draftMaxSpin) {
        _draftMaxSpin->setValue(2);
    }
    if (_draftVisibilityCombo) {
        _draftVisibilityCombo->setCurrentIndex(0);
    }
    if (_draftDurationCombo) {
        _draftDurationCombo->setCurrentIndex(0);
    }
    if (_draftAnonymousCheck) {
        _draftAnonymousCheck->setChecked(false);
    }
    if (_draftAllowChangeCheck) {
        _draftAllowChangeCheck->setChecked(false);
    }
    if (_draftPublishOnCloseCheck) {
        _draftPublishOnCloseCheck->setChecked(false);
    }
    if (_draftErrorLabel) {
        _draftErrorLabel->clear();
        _draftErrorLabel->hide();
    }
    syncDraftOptionBounds();
}

void MeetingPollPanelWidget::syncDraftOptionBounds() {
    if (!_draftOptionsModel) {
        return;
    }
    if (_draftAddOptionBtn) {
        _draftAddOptionBtn->setEnabled(_draftOptionsModel->canAddOption());
    }
    const int rowTotal = std::max(2, _draftOptionsModel->rowCount());
    if (_draftMinSpin) {
        _draftMinSpin->setMaximum(rowTotal);
    }
    if (_draftMaxSpin) {
        _draftMaxSpin->setMaximum(rowTotal);
    }
}

void MeetingPollPanelWidget::submitCreateDraft() {
    if (_draftSubmitBtn) {
        _draftSubmitBtn->setFocus(Qt::OtherFocusReason);
    }
    if (_draftErrorLabel) {
        _draftErrorLabel->hide();
    }

    cohavora::poll::PollCreateSpec spec;
    if (_draftTitleEdit) {
        const QByteArray utf8 = _draftTitleEdit->text().toUtf8();
        spec.title.assign(utf8.constData(), static_cast<std::size_t>(utf8.size()));
    }
    if (_draftOptionsModel) {
        const QStringList opts = _draftOptionsModel->nonEmptyOptions();
        spec.options.reserve(static_cast<std::size_t>(opts.size()));
        for (const QString &opt : opts) {
            const QByteArray utf8 = opt.toUtf8();
            spec.options.emplace_back(utf8.constData(), static_cast<std::size_t>(utf8.size()));
        }
    }

    spec.choice_mode = _draftChoiceModeCombo
        ? static_cast<cohavora::poll::PollChoiceMode>(_draftChoiceModeCombo->currentData().toInt())
        : cohavora::poll::PollChoiceMode::SingleChoice;
    if (spec.choice_mode == cohavora::poll::PollChoiceMode::MultipleChoice) {
        spec.min_choices = _draftMinSpin ? _draftMinSpin->value() : 1;
        spec.max_choices = _draftMaxSpin ? _draftMaxSpin->value() : 2;
    } else {
        spec.min_choices = 1;
        spec.max_choices = 1;
    }

    spec.anonymous = _draftAnonymousCheck && _draftAnonymousCheck->isChecked();
    spec.allow_change_vote = _draftAllowChangeCheck && _draftAllowChangeCheck->isChecked();
    spec.visibility = _draftVisibilityCombo
        ? static_cast<cohavora::poll::PollResultVisibility>(_draftVisibilityCombo->currentData().toInt())
        : cohavora::poll::PollResultVisibility::LivePublic;
    spec.duration_sec = _draftDurationCombo ? _draftDurationCombo->currentData().toInt() : 0;
    spec.publish_on_close = _draftPublishOnCloseCheck && _draftPublishOnCloseCheck->isChecked();

    std::string errCode;
    if (!cohavora::poll::ValidateAndNormalizeCreateSpec(spec, &errCode)) {
        QString msg;
        if (errCode == "invalid_title") {
            msg = QCoreApplication::translate("MeetingUI", "Please enter a valid poll question (1-200 characters).");
        } else if (errCode == "invalid_options_count" || errCode == "invalid_option") {
            msg = QCoreApplication::translate("MeetingUI", "Please provide 2 to 10 non-empty options (1-100 characters each).");
        } else {
            msg = QCoreApplication::translate("MeetingUI", "Please check your choice limits (%1).")
                .arg(QString::fromStdString(errCode));
        }
        if (_draftErrorLabel) {
            _draftErrorLabel->setText(msg);
            _draftErrorLabel->show();
        }
        return;
    }

    const std::string encoded = cohavora::poll::EncodePollCreateSpecJson(spec);
    const QString json = QString::fromUtf8(encoded.data(), static_cast<int>(encoded.size()));
    resetCreateDraftForm();
    switchSubPage(SubPage::PollList);
    if (!json.isEmpty()) {
        emit createPollRequested(json);
    }
}

void MeetingPollPanelWidget::setExportProvider(ExportSnapshotFn provider) {
    _exportProvider = std::move(provider);
}

void MeetingPollPanelWidget::setTone(AppTheme::Tone tone) {
    if (_tone == tone) {
        return;
    }
    _tone = tone;
    applyToneStyles();
}

void MeetingPollPanelWidget::setEmbeddedMode(bool embedded) {
    if (_embeddedMode == embedded) {
        return;
    }
    _embeddedMode = embedded;
    if (auto *root = qobject_cast<QVBoxLayout *>(layout())) {
        root->setContentsMargins(_embeddedMode ? 2 : 0, 0, _embeddedMode ? 6 : 2, 0);
    }
    syncLeftEdgeShadowStrip();
    updateWindowModeButtonVisual();
}

void MeetingPollPanelWidget::setWindowModeToggleVisible(bool visible) {
    _windowModeToggleVisible = visible;
    if (_windowModeBtn) {
        _windowModeBtn->setVisible(visible);
    }
}

void MeetingPollPanelWidget::updateParticipantNames(QHash<QString, QString> names) {
    if (_model->updateParticipantNames(std::move(names)) && _subPage == SubPage::VoterDetail) {
        refreshVoterRows();
    }
}

void MeetingPollPanelWidget::clear() {
    const QPointer<MeetingPollPanelWidget> self(this);
    retireExport();
    if (!self) return;
    _lastRevision = 0;
    _lastBannerPollId.clear();
    _lastBannerRev = 0;
    if (_model) {
        _model->clear();
    }
    if (_countdownTimer && _countdownTimer->isActive()) {
        _countdownTimer->stop();
    }
    if (_feedbackLabel) {
        _feedbackLabel->clear();
        _feedbackLabel->hide();
    }
    resetCreateDraftForm();
    switchSubPage(SubPage::PollList);
    updateEmptyState();
}

void MeetingPollPanelWidget::onStateJson(const QString &stateJson, quint64 revision) {
    if (!_model) {
        return;
    }
    if (revision > 0 && revision < _lastRevision) {
        return;
    }
    if (!_model->applyStateJson(stateJson)) {
        return;
    }
    if (revision > 0) {
        _lastRevision = revision;
    }
    if (const auto published = _model->latestPublishedPoll()) {
        if (published->pollId != _lastBannerPollId || published->revision > _lastBannerRev) {
            _lastBannerPollId = published->pollId;
            _lastBannerRev = published->revision;
            emit publishedPollBannerReady(*published);
        }
    }
}

void MeetingPollPanelWidget::onAuthorityChanged(const QString &, bool localIsAuthority) {
    _localIsAuthority = localIsAuthority;
    if (!_localIsAuthority && _subPage == SubPage::CreatePoll) {
        switchSubPage(SubPage::PollList);
    } else if (_createBtn) {
        _createBtn->setVisible(_localIsAuthority && _subPage == SubPage::PollList);
    }
    if (_model) {
        _model->setLocalAuthority(localIsAuthority, localIsAuthority);
    }
}

void MeetingPollPanelWidget::onActionResult(bool ok, const QString &errorCode, const QString &pollId) {
    if (ok) {
        if (_model && !pollId.isEmpty()) {
            _model->clearDraftSelection(pollId);
        }
        showFeedback(QCoreApplication::translate("MeetingUI", "Poll action completed."), false);
        return;
    }
    QString msg;
    if (errorCode == QLatin1String("deadline_passed") || errorCode == QLatin1String("poll_closed")) {
        msg = QCoreApplication::translate("MeetingUI", "This poll has already ended.");
    } else if (errorCode == QLatin1String("already_voted")) {
        msg = QCoreApplication::translate("MeetingUI", "You have already voted in this poll.");
    } else if (errorCode == QLatin1String("unauthorized")) {
        msg = QCoreApplication::translate("MeetingUI", "Only host or co-host can perform this action.");
    } else if (errorCode == QLatin1String("timeout")) {
        msg = QCoreApplication::translate("MeetingUI", "Request timed out. Please try again.");
    } else {
        msg = QCoreApplication::translate("MeetingUI", "Poll action failed (%1).")
            .arg(errorCode.isEmpty() ? QStringLiteral("error") : errorCode);
    }
    showFeedback(msg, true);
}

void MeetingPollPanelWidget::onDetailResult(
    quint64 requestId,
    bool ok,
    const QString &pollId,
    const QString &detailJson,
    const QString &errorCode) {
    if (!_detailLoading || requestId != _detailRequestId || pollId != _detailPollId ||
        !canShowVoters(_detailFooter, _detailPollId)) {
        return;
    }
    const QPointer<MeetingPollPanelWidget> self(this);
    _detailLoading = false;
    auto detail = ok ? cohavora::poll::DecodeSyncRpcResponse(detailJson.toStdString()) : std::nullopt;
    _detailFailed = !detail || !detail->ok || detail->detail_poll_id != pollId.toStdString() ||
        detail->detail_next_offset < _detailOffset ||
        (detail->detail_has_more && detail->detail_next_offset == _detailOffset) ||
        detail->detail_option_voters.empty();
    if (_detailFailed) {
        if (errorCode == QLatin1String("detail_unavailable")) {
            _detailVoterIds.clear();
            _detailOffset = 0;
            _detailHasMore = false;
            refreshVoterRows();
            if (!self || requestId != _detailRequestId || !canShowVoters(_detailFooter, pollId)) return;
        }
        onActionResult(false, errorCode.isEmpty() ? QStringLiteral("invalid_response") : errorCode, pollId);
    } else {
        _detailVoterIds.resize(detail->detail_option_voters.size());
        for (std::size_t i = 0; i < _detailVoterIds.size(); ++i) {
            auto &identities = _detailVoterIds[i];
            QSet<QString> seen(identities.cbegin(), identities.cend());
            for (const auto &voter : detail->detail_option_voters[i]) {
                const auto identity = QString::fromStdString(voter);
                if (!identity.isEmpty() && !seen.contains(identity)) {
                    seen.insert(identity);
                    identities.append(identity);
                }
            }
        }
        _detailOffset = detail->detail_next_offset;
        _detailHasMore = detail->detail_has_more;
        refreshVoterRows();
    }
    if (self && requestId == _detailRequestId) refreshVoterPageButton();
}

void MeetingPollPanelWidget::retireExport() {
    _exportRequest.reset();
    if (auto *dialog = findChild<QDialog *>(QStringLiteral("pollExportDialog"))) {
        dialog->reject();
    }
}

void MeetingPollPanelWidget::presentExportSaveDialog(
    const QString &pollId,
    cohavora::poll::PollExportFormat format,
    const QString &content) {
    const auto request = std::make_shared<ExportRequest>(ExportRequest{footerFor(pollId), pollId});
    if (!request->current()) return;
    if (auto *existing = findChild<QFileDialog *>(QStringLiteral("pollExportDialog"))) {
        existing->raise();
        existing->activateWindow();
        return;
    }
    _exportRequest = request;
    showExportDialog(request, format, content);
}

void MeetingPollPanelWidget::showExportDialog(
    std::shared_ptr<const ExportRequest> request,
    cohavora::poll::PollExportFormat format,
    const QString &content) {
    if (_exportRequest != request || !request->current()) return;
    const auto &pollId = request->pollId;
    const bool isCsv = format == cohavora::poll::PollExportFormat::Csv;
    const QString ext = isCsv ? QStringLiteral("csv") : QStringLiteral("json");
    const QString filter = isCsv
        ? QCoreApplication::translate("MeetingUI", "CSV Files (*.csv)")
        : QCoreApplication::translate("MeetingUI", "JSON Files (*.json)");
    const QString defaultName = QStringLiteral("poll_%1.%2")
        .arg(pollId.isEmpty() ? QStringLiteral("snapshot") : pollId, ext);

    auto *dlg = new QFileDialog(this, QCoreApplication::translate("MeetingUI", "Export Poll Results"));
    dlg->setObjectName(QStringLiteral("pollExportDialog"));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowModality(Qt::WindowModal);
    dlg->setOption(QFileDialog::DontUseNativeDialog);
    dlg->setAcceptMode(QFileDialog::AcceptSave);
    dlg->setNameFilter(filter);
    dlg->setDefaultSuffix(ext);
    dlg->selectFile(defaultName);
    Theme::setTone(*dlg, _tone);
    Theme::styleChoiceControls(*dlg, _tone);
    QPointer<MeetingPollPanelWidget> self(this);
    QPointer<QFileDialog> dlgGuard(dlg);
    connect(dlg, &QDialog::finished, this, [self, dlgGuard, request, isCsv, content](int result) {
        if (!self || !dlgGuard) return;
        dlgGuard->setObjectName(QString());
        if (!self || !dlgGuard || self->_exportRequest != request) return;
        self->_exportRequest.reset();
        if (result != QDialog::Accepted || !request->current()) return;
        const QStringList files = dlgGuard->selectedFiles();
        if (files.isEmpty()) {
            return;
        }
        QSaveFile file(files.front());
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly)) {
            self->showFeedback(QCoreApplication::translate("MeetingUI", "Failed to open export destination."), true);
            return;
        }
        QByteArray payload;
        if (isCsv) {
            payload.append("\xEF\xBB\xBF", 3);
        }
        payload.append(content.toUtf8());
        if (file.write(payload) != payload.size() || !file.commit()) {
            self->showFeedback(QCoreApplication::translate("MeetingUI", "Failed to save exported file."), true);
            return;
        }
        self->showFeedback(QCoreApplication::translate("MeetingUI", "Poll results exported."), false);
    });
    if (_exportRequest == request && request->current()) dlg->open();
    else dlg->deleteLater();
}

void MeetingPollPanelWidget::openCreatePollDialog() {
    if (_draftErrorLabel) {
        _draftErrorLabel->clear();
        _draftErrorLabel->hide();
    }
    switchSubPage(SubPage::CreatePoll);
    if (_draftTitleEdit) {
        _draftTitleEdit->setFocus(Qt::OtherFocusReason);
    }
}

void MeetingPollPanelWidget::paintEvent(QPaintEvent *event) {
    Q_UNUSED(event);
    QPainter p(this);
    p.fillRect(rect(), Theme::color(Theme::ColorRole::Surface));
}

void MeetingPollPanelWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    applyToneStyles();
    syncLeftEdgeShadowStrip();
    syncCountdownTimer();
}

void MeetingPollPanelWidget::hideEvent(QHideEvent *event) {
    QWidget::hideEvent(event);
    if (isHidden() && _subPage == SubPage::VoterDetail) {
        switchSubPage(SubPage::PollList);
    }
    if (_countdownTimer && _countdownTimer->isActive()) {
        _countdownTimer->stop();
    }
}

void MeetingPollPanelWidget::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    syncLeftEdgeShadowStrip();
    const int w = event ? event->size().width() : width();
    if (w != _lastLayoutWidth) {
        _lastLayoutWidth = w;
        if (_relayoutTimer) {
            _relayoutTimer->start();
        }
    }
}

void MeetingPollPanelWidget::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event && event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
}

void MeetingPollPanelWidget::syncLeftEdgeShadowStrip() {
    if (_glassTint) {
        _glassTint->setGeometry(rect());
        _glassTint->lower();
        if (auto *bg = findChild<QWidget *>(QStringLiteral("cohavoraEffectBackground"), Qt::FindDirectChildrenOnly)) {
            bg->lower();
        }
        _glassTint->update();
    }
    if (!_leftEdgeShadowStrip) {
        return;
    }
    _leftEdgeShadowStrip->setVisible(_embeddedMode);
    if (_embeddedMode) {
        _leftEdgeShadowStrip->setGeometry(0, 0, _leftEdgeShadowStrip->width(), height());
        _leftEdgeShadowStrip->raise();
    }
}

void MeetingPollPanelWidget::updateWindowModeButtonVisual() {
    if (!_windowModeBtn) {
        return;
    }
    _windowModeBtn->setVisible(_windowModeToggleVisible);
    if (_embeddedMode) {
        _windowModeBtn->setIcon(
            Theme::icon(Theme::Icon::LayoutFloating, Theme::ColorRole::TextSecondary));
        _windowModeBtn->setToolTip(
            QCoreApplication::translate("MeetingUI", "Open in separate window"));
    } else {
        _windowModeBtn->setIcon(
            Theme::icon(Theme::Icon::RestoreWindow, Theme::ColorRole::Accent));
        _windowModeBtn->setToolTip(
            QCoreApplication::translate("MeetingUI", "Embed in meeting window"));
    }
    _windowModeBtn->setAccessibleName(_windowModeBtn->toolTip());
}

void MeetingPollPanelWidget::updateEmptyState() {
    const bool hasRows = _model && _model->rowCount() > 0;
    if (_listView) {
        _listView->setVisible(hasRows);
    }
    if (_emptyLabel) {
        _emptyLabel->setVisible(!hasRows);
    }
}

void MeetingPollPanelWidget::syncCountdownTimer() {
    const bool needTick = isVisible() && _model && _model->hasActiveTimedOpenPoll();
    if (!_countdownTimer) {
        return;
    }
    if (needTick && !_countdownTimer->isActive()) {
        _countdownTimer->start();
    } else if (!needTick && _countdownTimer->isActive()) {
        _countdownTimer->stop();
    }
}

void MeetingPollPanelWidget::showFeedback(const QString &message, bool isError) {
    if (!_feedbackLabel || message.isEmpty()) {
        return;
    }
    if (auto *banner = static_cast<PollFeedbackBannerLabel *>(_feedbackLabel)) {
        banner->setErrorState(isError);
    }
    _feedbackLabel->setText(message);
    _feedbackLabel->show();
    if (_feedbackTimer) {
        _feedbackTimer->start();
    }
}

void MeetingPollPanelWidget::triggerExportMenu(const QString &pollId, const QPoint &globalPos) {
    const QPersistentModelIndex footer(footerFor(pollId));
    if (!footer.isValid()) return;
    if (auto *existing = findChild<QMenu *>(QStringLiteral("pollExportMenu"))) {
        existing->close();
    }
    auto *menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("pollExportMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    Theme::styleMenu(*menu, _tone);

    QAction *jsonAction = menu->addAction(
        QCoreApplication::translate("MeetingUI", "Export as JSON (.json)"));
    connect(jsonAction, &QAction::triggered, this, [this, pollId, footer]() {
        if (!footer.isValid() || footer.data(MeetingPollModel::PollIdRole).toString() != pollId) return;
        triggerExportFormat(pollId, cohavora::poll::PollExportFormat::Json);
    });
    QAction *csvAction = menu->addAction(
        QCoreApplication::translate("MeetingUI", "Export as CSV (.csv)"));
    connect(csvAction, &QAction::triggered, this, [this, pollId, footer]() {
        if (!footer.isValid() || footer.data(MeetingPollModel::PollIdRole).toString() != pollId) return;
        triggerExportFormat(pollId, cohavora::poll::PollExportFormat::Csv);
    });

    const bool excludeCapture = window() && window()->property("cohavoraExcludeFromCapture").toBool();
    if (!prepareSharePopup(*menu, excludeCapture)) {
        menu->deleteLater();
        return;
    }
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    const QPointer<QMenu> guard(menu);
    menu->popup(globalPos);
    if (guard && guard->isVisible()) guard->setActiveAction(jsonAction);
}

void MeetingPollPanelWidget::triggerExportFormat(
    const QString &pollId,
    cohavora::poll::PollExportFormat format) {
    if (_exportProvider) {
        if (auto *existing = findChild<QFileDialog *>(QStringLiteral("pollExportDialog"))) {
            existing->raise();
            existing->activateWindow();
            return;
        }
        QPointer<MeetingPollPanelWidget> self(this);
        const auto request = std::make_shared<ExportRequest>(ExportRequest{footerFor(pollId), pollId});
        if (!request->current()) return;
        _exportRequest = request;
        _exportProvider(pollId, format, [self, format, pending = std::weak_ptr<const ExportRequest>(request)](std::optional<QString> exported) {
            if (!self) {
                return;
            }
            QMetaObject::invokeMethod(
                self.data(),
                [self, format, pending, exported = std::move(exported)]() {
                    const auto active = pending.lock();
                    if (!self || !active || active != self->_exportRequest || !active->current() ||
                        self->findChild<QFileDialog *>(QStringLiteral("pollExportDialog"))) return;
                    if (!exported.has_value() || exported->isEmpty()) {
                        self->_exportRequest.reset();
                        self->showFeedback(
                            QCoreApplication::translate("MeetingUI", "Export snapshot is unavailable."),
                            true);
                        return;
                    }
                    self->showExportDialog(active, format, *exported);
                },
                Qt::QueuedConnection);
        });
        return;
    }

    if (_model) {
        if (const auto card = _model->findPoll(pollId)) {
            cohavora::poll::PollView view;
            view.poll_id = card->pollId.toStdString();
            view.revision = card->revision;
            view.title = card->title.toStdString();
            view.status = card->status;
            view.choice_mode = card->choiceMode;
            view.min_choices = card->minChoices;
            view.max_choices = card->maxChoices;
            view.anonymous = card->anonymous;
            view.allow_change_vote = card->allowChangeVote;
            view.visibility = card->visibility;
            view.publish_on_close = card->publishOnClose;
            view.created_at_ms = card->createdAtMs;
            view.deadline_ms = card->deadlineMs;
            if (!card->anonymous) {
                view.creator_identity = card->creatorIdentity.toStdString();
            }
            view.total_voters = card->totalVoters;
            view.total_votes = card->totalVotes;
            view.counts_visible = card->countsVisible;
            for (const PollOptionRowData &opt : card->options) {
                cohavora::poll::PollOptionView ov;
                ov.index = opt.index;
                ov.text = opt.text.toStdString();
                ov.count = opt.count;
                ov.percentage = opt.percentage;
                if (!card->anonymous && card->countsVisible) {
                    for (const QString &v : opt.voters) {
                        ov.voters.push_back(v.toStdString());
                    }
                }
                view.options.push_back(std::move(ov));
            }
            const std::string bytes = cohavora::poll::ExportPollSnapshot(view, format);
            presentExportSaveDialog(
                pollId,
                format,
                QString::fromUtf8(bytes.data(), static_cast<int>(bytes.size())));
            return;
        }
    }
    emit exportSnapshotRequested(pollId, format);
}

void MeetingPollPanelWidget::requestVoterPage() {
    if (_subPage != SubPage::VoterDetail || !canShowVoters(_detailFooter, _detailPollId) || _detailLoading ||
        (!_detailVoterIds.empty() && !_detailHasMore && !_detailFailed)) {
        return;
    }
    const QPointer<MeetingPollPanelWidget> self(this);
    const auto footer = _detailFooter;
    const auto pollId = _detailPollId;
    const auto requestId = ++_detailRequestId;
    _detailLoading = true;
    _detailFailed = false;
    refreshVoterPageButton();
    if (!self || !_detailLoading || requestId != _detailRequestId || _subPage != SubPage::VoterDetail ||
        _detailFooter != footer || _detailPollId != pollId || !canShowVoters(footer, pollId)) return;
    emit detailRequested(pollId, _detailOffset, requestId);
}

void MeetingPollPanelWidget::resetVoterDetail() {
    const QPointer<MeetingPollPanelWidget> self(this);
    _detailFooter = QPersistentModelIndex();
    _detailPollId.clear();
    _detailVoterIds.clear();
    _detailOffset = 0;
    _detailLoading = false;
    _detailHasMore = false;
    _detailFailed = false;
    refreshVoterRows();
    if (self) refreshVoterPageButton();
}

void MeetingPollPanelWidget::refreshVoterRows() {
    const auto poll = _model ? _model->findPoll(_detailPollId) : std::nullopt;
    const auto title = poll ? poll->title : QString();
    _detailSubtitleLabel->setText(title);
    _detailSubtitleLabel->setVisible(!title.isEmpty());

    std::vector<VoterDetailRow> rows;
    for (std::size_t i = 0; i < _detailVoterIds.size(); ++i) {
        const auto optionTitle = poll && i < poll->options.size()
            ? poll->options[i].text
            : QCoreApplication::translate("MeetingUI", "Option %1").arg(static_cast<int>(i + 1));
        const auto &voters = _detailVoterIds[i];
        rows.push_back({true, optionTitle,
                        QCoreApplication::translate("MeetingUI", "%1 votes").arg(voters.size()), i, {}});
        for (const QString &identity : voters) {
            rows.push_back({false, _model->participantDisplayName(identity), {}, i, identity});
        }
    }

    auto *scroll = _detailListView->verticalScrollBar();
    const int position = scroll->value();
    auto *model = static_cast<VoterDetailListModel *>(_detailListView->model());
    const QPointer<MeetingPollPanelWidget> self(this);
    const auto footer = _detailFooter;
    const int current = model->setRows(std::move(rows), _detailListView->currentIndex().row());
    if (!self || footer != _detailFooter) return;
    _detailListView->doItemsLayout();
    if (!self || footer != _detailFooter) return;
    scroll->setValue(position);
    if (self && current >= 0 && canShowVoters(footer, _detailPollId))
        _detailListView->setCurrentIndex(model->index(current, 0));
}

void MeetingPollPanelWidget::refreshVoterPageButton() {
    if (!_detailMoreBtn) return;
    _detailMoreBtn->setVisible(_detailLoading || _detailHasMore || _detailFailed);
    _detailMoreBtn->setEnabled(!_detailLoading);
    const auto label = _detailLoading ? QCoreApplication::translate("MeetingUI", "Loading voters…")
        : _detailFailed ? QCoreApplication::translate("MeetingUI", "Retry")
                        : QCoreApplication::translate("MeetingUI", "Load more voters");
    _detailMoreBtn->setText(label);
}

void MeetingPollPanelWidget::applyToneStyles() {
    Theme::setTone(*this, _tone);
    Theme::applySurfacePalette(*this, _tone);
    Theme::styleChoiceControls(*this, _tone);

    const QColor text = Theme::color(Theme::ColorRole::Text);
    const QColor textMuted = Theme::color(Theme::ColorRole::TextMuted);
    const QColor surfaceAlt = Theme::color(Theme::ColorRole::SurfaceAlt);

    const auto setLabelColor = [](QLabel *lbl, const QColor &c) {
        if (!lbl) return;
        QPalette pal = lbl->palette();
        pal.setColor(QPalette::WindowText, c);
        lbl->setPalette(pal);
    };

    setLabelColor(_titleLabel, text);
    setLabelColor(_emptyLabel, textMuted);
    setLabelColor(_draftErrorLabel, Theme::color(Theme::ColorRole::Danger));
    setLabelColor(_detailSubtitleLabel, text);
    setLabelColor(_draftQuestionLabel, text);
    setLabelColor(_draftOptionsLabel, text);
    setLabelColor(_draftModeLabel, text);
    setLabelColor(_draftMinLabel, text);
    setLabelColor(_draftMaxLabel, text);
    setLabelColor(_draftVisLabel, text);
    setLabelColor(_draftDurationLabel, text);

    for (QWidget *input : std::initializer_list<QWidget *>{_draftTitleEdit, _draftMinSpin, _draftMaxSpin}) {
        if (!input) continue;
        QPalette pal = input->palette();
        pal.setColor(QPalette::Base, surfaceAlt);
        pal.setColor(QPalette::Text, text);
        pal.setColor(QPalette::PlaceholderText, textMuted);
        input->setPalette(pal);
    }

    if (_backBtn) {
        _backBtn->setIcon(Theme::icon(Theme::Icon::Back, Theme::ColorRole::TextSecondary));
    }
    if (_closeBtn) {
        _closeBtn->setIcon(Theme::icon(Theme::Icon::Close, Theme::ColorRole::TextSecondary));
    }
    updateWindowModeButtonVisual();
    syncLeftEdgeShadowStrip();
    update();
}

void MeetingPollPanelWidget::retranslateUi() {
    if (_listView) _listView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Polls"));
    if (_detailListView) _detailListView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Poll Voters"));
    if (_titleLabel) {
        switch (_subPage) {
        case SubPage::PollList:
            _titleLabel->setText(QCoreApplication::translate("MeetingUI", "Polls"));
            break;
        case SubPage::CreatePoll:
            _titleLabel->setText(QCoreApplication::translate("MeetingUI", "Create Poll"));
            break;
        case SubPage::VoterDetail:
            _titleLabel->setText(QCoreApplication::translate("MeetingUI", "Poll Voters"));
            break;
        }
    }
    if (_backBtn) {
        _backBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Back"));
        _backBtn->setAccessibleName(_backBtn->toolTip());
    }
    if (_createBtn) {
        _createBtn->setText(QCoreApplication::translate("MeetingUI", "+ New Poll"));
    }
    refreshVoterPageButton();
    if (_closeBtn) {
        _closeBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Close"));
        _closeBtn->setAccessibleName(_closeBtn->toolTip());
    }
    updateWindowModeButtonVisual();

    if (_emptyLabel) {
        _emptyLabel->setText(QCoreApplication::translate(
            "MeetingUI",
            "No polls yet.\nThe host can launch a live poll during the meeting."));
    }

    if (_draftQuestionLabel) {
        _draftQuestionLabel->setText(QCoreApplication::translate("MeetingUI", "Question"));
    }
    if (_draftTitleEdit) {
        _draftTitleEdit->setPlaceholderText(
            QCoreApplication::translate("MeetingUI", "Enter poll question (1-200 characters)"));
    }
    if (_draftOptionsLabel) {
        _draftOptionsLabel->setText(QCoreApplication::translate("MeetingUI", "Options (2-10)"));
    }
    if (_draftAddOptionBtn) {
        _draftAddOptionBtn->setText(QCoreApplication::translate("MeetingUI", "+ Add Option"));
    }
    if (_draftModeLabel) {
        _draftModeLabel->setText(QCoreApplication::translate("MeetingUI", "Choice Mode"));
    }
    if (_draftChoiceModeCombo && _draftChoiceModeCombo->count() >= 2) {
        _draftChoiceModeCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Single Choice"));
        _draftChoiceModeCombo->setItemText(1, QCoreApplication::translate("MeetingUI", "Multiple Choice"));
    }
    if (_draftMinLabel) {
        _draftMinLabel->setText(QCoreApplication::translate("MeetingUI", "Min choices"));
    }
    if (_draftMaxLabel) {
        _draftMaxLabel->setText(QCoreApplication::translate("MeetingUI", "Max choices"));
    }
    if (_draftVisLabel) {
        _draftVisLabel->setText(QCoreApplication::translate("MeetingUI", "Result Visibility"));
    }
    if (_draftVisibilityCombo && _draftVisibilityCombo->count() >= 3) {
        _draftVisibilityCombo->setItemText(
            0, QCoreApplication::translate("MeetingUI", "Live results (all participants)"));
        _draftVisibilityCombo->setItemText(
            1, QCoreApplication::translate("MeetingUI", "After voting"));
        _draftVisibilityCombo->setItemText(
            2, QCoreApplication::translate("MeetingUI", "Host only until published"));
    }
    if (_draftDurationLabel) {
        _draftDurationLabel->setText(QCoreApplication::translate("MeetingUI", "Duration"));
    }
    if (_draftDurationCombo && _draftDurationCombo->count() >= 7) {
        _draftDurationCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Manual close"));
        _draftDurationCombo->setItemText(1, QCoreApplication::translate("MeetingUI", "1 minute"));
        _draftDurationCombo->setItemText(2, QCoreApplication::translate("MeetingUI", "3 minutes"));
        _draftDurationCombo->setItemText(3, QCoreApplication::translate("MeetingUI", "5 minutes"));
        _draftDurationCombo->setItemText(4, QCoreApplication::translate("MeetingUI", "10 minutes"));
        _draftDurationCombo->setItemText(5, QCoreApplication::translate("MeetingUI", "15 minutes"));
        _draftDurationCombo->setItemText(6, QCoreApplication::translate("MeetingUI", "30 minutes"));
    }
    if (_draftAnonymousCheck) {
        _draftAnonymousCheck->setText(QCoreApplication::translate("MeetingUI", "Anonymous poll"));
    }
    if (_draftAllowChangeCheck) {
        _draftAllowChangeCheck->setText(
            QCoreApplication::translate("MeetingUI", "Allow changing vote before poll ends"));
    }
    if (_draftPublishOnCloseCheck) {
        _draftPublishOnCloseCheck->setText(
            QCoreApplication::translate("MeetingUI", "Auto-publish results when poll closes"));
    }
    if (_draftCancelBtn) {
        _draftCancelBtn->setText(QCoreApplication::translate("MeetingUI", "Cancel"));
    }
    if (_draftSubmitBtn) {
        _draftSubmitBtn->setText(QCoreApplication::translate("MeetingUI", "Launch Poll"));
    }
}

} // namespace MeetingUI
