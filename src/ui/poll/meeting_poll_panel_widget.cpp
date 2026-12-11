// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/poll/meeting_poll_panel_widget.h"
#include "src/ui/whiteboard/accessible_combo_box.h"

#include "src/ui/app_icons.h"
#include "src/ui/poll/poll_draft_option_delegate.h"
#include "src/ui/poll/poll_draft_options_model.h"
#include "src/ui/poll/poll_item_delegate.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <QtGui/QFont>
#include <QtGui/QFontMetrics>
#include <QtGui/QHideEvent>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPen>
#include <QtGui/QResizeEvent>
#include <QtGui/QShowEvent>
#include <QtWidgets/QAbstractItemView>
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

struct VoterDetailRow {
    bool isSectionHeader = false;
    QString primary;
    QString secondary;
};

class VoterDetailListModel final : public QAbstractListModel {
public:
    explicit VoterDetailListModel(QObject *parent = nullptr)
        : QAbstractListModel(parent) {}

    void setRows(std::vector<VoterDetailRow> rows) {
        beginResetModel();
        _rows = std::move(rows);
        endResetModel();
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
        painter->restore();
    }
};

} // namespace

MeetingPollPanelWidget::MeetingPollPanelWidget(QWidget *parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("meetingPollPanelWidget"));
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
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(2, 0, 6, 0);
    root->setSpacing(0);

    _headerBar = new QWidget(this);
    _headerBar->setObjectName(QStringLiteral("pollPanelHeaderBar"));
    _headerBar->setFixedHeight(46);
    auto *hdrLayout = new QHBoxLayout(_headerBar);
    hdrLayout->setContentsMargins(14, 6, 8, 6);
    hdrLayout->setSpacing(6);

    _backBtn = new QToolButton(_headerBar);
    _backBtn->setObjectName(QStringLiteral("pollHeaderIconBtn"));
    _backBtn->setFixedSize(28, 28);
    _backBtn->setIconSize(QSize(14, 14));
    _backBtn->setCursor(Qt::PointingHandCursor);
    _backBtn->hide();
    connect(_backBtn, &QToolButton::clicked, this, [this]() {
        switchSubPage(SubPage::PollList);
    });
    hdrLayout->addWidget(_backBtn);

    _titleLabel = new QLabel(_headerBar);
    setFixedPixelFont(_titleLabel, 14, true);
    hdrLayout->addWidget(_titleLabel, 1);

    _createBtn = new QPushButton(_headerBar);
    _createBtn->setObjectName(QStringLiteral("pollHeaderCreateBtn"));
    _createBtn->setFixedHeight(28);
    _createBtn->setCursor(Qt::PointingHandCursor);
    setFixedPixelFont(_createBtn, 12, true);
    _createBtn->setVisible(_localIsAuthority);
    connect(_createBtn, &QPushButton::clicked, this, &MeetingPollPanelWidget::openCreatePollDialog);
    hdrLayout->addWidget(_createBtn);

    _windowModeBtn = new QToolButton(_headerBar);
    _windowModeBtn->setObjectName(QStringLiteral("pollHeaderIconBtn"));
    _windowModeBtn->setFixedSize(28, 28);
    _windowModeBtn->setIconSize(QSize(14, 14));
    _windowModeBtn->setCursor(Qt::PointingHandCursor);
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
    connect(_closeBtn, &QToolButton::clicked, this, &MeetingPollPanelWidget::closeRequested);
    hdrLayout->addWidget(_closeBtn);

    root->addWidget(_headerBar);

    _feedbackLabel = new QLabel(this);
    setFixedPixelFont(_feedbackLabel, 12);
    _feedbackLabel->setWordWrap(true);
    _feedbackLabel->setContentsMargins(12, 6, 12, 6);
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
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 6, 0, 6);
    layout->setSpacing(0);

    // Mandatory MVD QListView + MeetingPollModel + PollItemDelegate
    _model = new MeetingPollModel(this);
    _delegate = new PollItemDelegate(this);
    _listView = new QListView(page);
    _listView->setObjectName(QStringLiteral("meetingPollListView"));
    _listView->setModel(_model);
    _listView->setItemDelegate(_delegate);
    _listView->setFrameShape(QFrame::NoFrame);
    _listView->setSelectionMode(QAbstractItemView::NoSelection);
    _listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _listView->setResizeMode(QListView::Adjust);
    _listView->setMouseTracking(true);
    if (_listView->viewport()) {
        _listView->viewport()->setMouseTracking(true);
    }

    connect(_model, &MeetingPollModel::openUnvotedCountChanged,
            this, &MeetingPollPanelWidget::openUnvotedCountChanged);
    connect(_model, &MeetingPollModel::pollsUpdated, this, [this]() {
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
        resetVoterDetail();
        _detailPollId = pollId;
        refreshVoterRows();
        switchSubPage(SubPage::VoterDetail);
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
    auto *outer = new QVBoxLayout(page);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto *scroll = new QScrollArea(page);
    scroll->setObjectName(QStringLiteral("pollCreateScrollArea"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto *formHost = new QWidget(scroll);
    formHost->setObjectName(QStringLiteral("pollCreateFormHost"));
    auto *root = new QVBoxLayout(formHost);
    root->setContentsMargins(14, 12, 12, 12);
    root->setSpacing(10);

    _draftQuestionLabel = new QLabel(formHost);
    setFixedPixelFont(_draftQuestionLabel, 12, true);
    root->addWidget(_draftQuestionLabel);

    _draftTitleEdit = new QLineEdit(formHost);
    _draftTitleEdit->setObjectName(QStringLiteral("pollDraftTitleEdit"));
    _draftTitleEdit->setMaxLength(static_cast<int>(cohavora::poll::kMaxTitleCodepoints));
    _draftTitleEdit->setMinimumHeight(34);
    setFixedPixelFont(_draftTitleEdit, 13);
    root->addWidget(_draftTitleEdit);

    auto *optsHeader = new QHBoxLayout();
    optsHeader->setContentsMargins(0, 2, 0, 0);
    _draftOptionsLabel = new QLabel(formHost);
    setFixedPixelFont(_draftOptionsLabel, 12, true);
    optsHeader->addWidget(_draftOptionsLabel);
    optsHeader->addStretch(1);

    _draftAddOptionBtn = new QPushButton(formHost);
    _draftAddOptionBtn->setObjectName(QStringLiteral("pollSecondaryBtn"));
    _draftAddOptionBtn->setCursor(Qt::PointingHandCursor);
    _draftAddOptionBtn->setFixedHeight(26);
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
    setFixedPixelFont(_draftMinSpin, 12);
    boundsLayout->addWidget(_draftMinSpin);

    _draftMaxLabel = new QLabel(_draftMultiBoundsRow);
    setFixedPixelFont(_draftMaxLabel, 12);
    boundsLayout->addWidget(_draftMaxLabel);

    _draftMaxSpin = new QSpinBox(_draftMultiBoundsRow);
    _draftMaxSpin->setRange(1, 10);
    _draftMaxSpin->setValue(2);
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
    _draftDurationCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Duration"));
    for (int secs : {0, 60, 180, 300, 600, 900, 1800}) {
        _draftDurationCombo->addItem(QString(), secs);
    }
    durRow->addWidget(_draftDurationCombo, 1);
    root->addLayout(durRow);

    _draftAnonymousCheck = new QCheckBox(formHost);
    setFixedPixelFont(_draftAnonymousCheck, 12);
    root->addWidget(_draftAnonymousCheck);

    _draftAllowChangeCheck = new QCheckBox(formHost);
    setFixedPixelFont(_draftAllowChangeCheck, 12);
    root->addWidget(_draftAllowChangeCheck);

    _draftPublishOnCloseCheck = new QCheckBox(formHost);
    setFixedPixelFont(_draftPublishOnCloseCheck, 12);
    root->addWidget(_draftPublishOnCloseCheck);

    _draftErrorLabel = new QLabel(formHost);
    setFixedPixelFont(_draftErrorLabel, 12);
    _draftErrorLabel->setWordWrap(true);
    _draftErrorLabel->hide();
    root->addWidget(_draftErrorLabel);

    root->addStretch(1);
    scroll->setWidget(formHost);
    outer->addWidget(scroll, 1);

    auto *footer = new QWidget(page);
    footer->setObjectName(QStringLiteral("pollSubPageFooter"));
    auto *footerRow = new QHBoxLayout(footer);
    footerRow->setContentsMargins(14, 10, 12, 10);
    footerRow->setSpacing(8);
    footerRow->addStretch(1);

    _draftCancelBtn = new QPushButton(footer);
    _draftCancelBtn->setObjectName(QStringLiteral("pollSecondaryBtn"));
    _draftCancelBtn->setFixedHeight(32);
    _draftCancelBtn->setMinimumWidth(76);
    _draftCancelBtn->setCursor(Qt::PointingHandCursor);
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
    setFixedPixelFont(_draftSubmitBtn, 12, true);
    connect(_draftSubmitBtn, &QPushButton::clicked, this, &MeetingPollPanelWidget::submitCreateDraft);
    footerRow->addWidget(_draftSubmitBtn);

    outer->addWidget(footer);
    return page;
}

QWidget *MeetingPollPanelWidget::buildVoterDetailPage() {
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(10, 10, 8, 10);
    layout->setSpacing(8);

    _detailSubtitleLabel = new QLabel(page);
    setFixedPixelFont(_detailSubtitleLabel, 13, true);
    _detailSubtitleLabel->setWordWrap(true);
    _detailSubtitleLabel->setContentsMargins(4, 0, 4, 2);
    layout->addWidget(_detailSubtitleLabel);

    auto *detailModel = new VoterDetailListModel(this);
    auto *detailDelegate = new VoterDetailItemDelegate(this);
    _detailListView = new QListView(page);
    _detailListView->setObjectName(QStringLiteral("pollVoterDetailListView"));
    _detailListView->setModel(detailModel);
    _detailListView->setItemDelegate(detailDelegate);
    _detailListView->setFrameShape(QFrame::NoFrame);
    _detailListView->setSelectionMode(QAbstractItemView::NoSelection);
    _detailListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    layout->addWidget(_detailListView, 1);

    _detailMoreBtn = new QPushButton(page);
    _detailMoreBtn->setObjectName(QStringLiteral("pollPrimaryBtn"));
    _detailMoreBtn->setMinimumHeight(32);
    connect(_detailMoreBtn, &QPushButton::clicked, this, &MeetingPollPanelWidget::requestVoterPage);
    layout->addWidget(_detailMoreBtn, 0, Qt::AlignLeft);
    _detailMoreBtn->hide();

    return page;
}

void MeetingPollPanelWidget::switchSubPage(SubPage page) {
    if (_subPage == SubPage::VoterDetail && page != SubPage::VoterDetail) {
        resetVoterDetail();
    }
    _subPage = page;
    if (_pageStack) {
        _pageStack->setCurrentIndex(static_cast<int>(page));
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
    if (_subPage == SubPage::VoterDetail) {
        const auto poll = _model->findPoll(_detailPollId);
        if (!poll || poll->anonymous || !poll->countsVisible) {
            switchSubPage(SubPage::PollList);
        }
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
    if (!_detailLoading || requestId != _detailRequestId || pollId != _detailPollId) {
        return;
    }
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
    refreshVoterPageButton();
}

void MeetingPollPanelWidget::presentExportSaveDialog(
    const QString &pollId,
    cohavora::poll::PollExportFormat format,
    const QString &content) {
    const bool isCsv = format == cohavora::poll::PollExportFormat::Csv;
    const QString ext = isCsv ? QStringLiteral("csv") : QStringLiteral("json");
    const QString filter = isCsv
        ? QCoreApplication::translate("MeetingUI", "CSV Files (*.csv)")
        : QCoreApplication::translate("MeetingUI", "JSON Files (*.json)");
    const QString defaultName = QStringLiteral("poll_%1.%2")
        .arg(pollId.isEmpty() ? QStringLiteral("snapshot") : pollId, ext);

    const QString path = QFileDialog::getSaveFileName(
        this,
        QCoreApplication::translate("MeetingUI", "Export Poll Results"),
        defaultName,
        filter);
    if (path.isEmpty()) {
        return;
    }

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        showFeedback(QCoreApplication::translate("MeetingUI", "Failed to open export destination."), true);
        return;
    }

    QByteArray payload;
    if (isCsv) {
        payload.append("\xEF\xBB\xBF", 3);
    }
    payload.append(content.toUtf8());

    if (file.write(payload) != payload.size() || !file.commit()) {
        showFeedback(QCoreApplication::translate("MeetingUI", "Failed to save exported file."), true);
        return;
    }
    showFeedback(QCoreApplication::translate("MeetingUI", "Poll results exported."), false);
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
    const QColor fg = isError
        ? Theme::color(Theme::ColorRole::Danger)
        : Theme::color(Theme::ColorRole::Success);
    QColor bg = fg;
    bg.setAlpha(28);
    _feedbackLabel->setStyleSheet(QStringLiteral(
        "background: %1; color: %2; border-radius: 6px; padding: 6px 10px; margin: 4px 10px 0 10px;")
        .arg(bg.name(QColor::HexArgb), fg.name()));
    _feedbackLabel->setText(message);
    _feedbackLabel->show();
    if (_feedbackTimer) {
        _feedbackTimer->start();
    }
}

void MeetingPollPanelWidget::triggerExportMenu(const QString &pollId, const QPoint &globalPos) {
    QMenu menu(this);
    Theme::styleMenu(menu, _tone);

    QAction *jsonAction = menu.addAction(
        QCoreApplication::translate("MeetingUI", "Export as JSON (.json)"));
    QAction *csvAction = menu.addAction(
        QCoreApplication::translate("MeetingUI", "Export as CSV (.csv)"));

    QAction *chosen = menu.exec(globalPos);
    if (chosen == jsonAction) {
        triggerExportFormat(pollId, cohavora::poll::PollExportFormat::Json);
    } else if (chosen == csvAction) {
        triggerExportFormat(pollId, cohavora::poll::PollExportFormat::Csv);
    }
}

void MeetingPollPanelWidget::triggerExportFormat(
    const QString &pollId,
    cohavora::poll::PollExportFormat format) {
    if (_exportProvider) {
        QPointer<MeetingPollPanelWidget> self(this);
        _exportProvider(pollId, format, [self, pollId, format](std::optional<QString> exported) {
            if (!self) {
                return;
            }
            QMetaObject::invokeMethod(
                self.data(),
                [self, pollId, format, exported = std::move(exported)]() {
                    if (!self) {
                        return;
                    }
                    if (!exported.has_value() || exported->isEmpty()) {
                        self->showFeedback(
                            QCoreApplication::translate("MeetingUI", "Export snapshot is unavailable."),
                            true);
                        return;
                    }
                    self->presentExportSaveDialog(pollId, format, *exported);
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
    if (_subPage != SubPage::VoterDetail || _detailPollId.isEmpty() || _detailLoading ||
        (!_detailVoterIds.empty() && !_detailHasMore && !_detailFailed)) {
        return;
    }
    _detailLoading = true;
    _detailFailed = false;
    refreshVoterPageButton();
    emit detailRequested(_detailPollId, _detailOffset, ++_detailRequestId);
}

void MeetingPollPanelWidget::resetVoterDetail() {
    _detailPollId.clear();
    _detailVoterIds.clear();
    _detailOffset = 0;
    _detailLoading = false;
    _detailHasMore = false;
    _detailFailed = false;
    refreshVoterRows();
    refreshVoterPageButton();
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
                        QCoreApplication::translate("MeetingUI", "%1 votes").arg(voters.size())});
        for (const QString &identity : voters) {
            rows.push_back({false, _model->participantDisplayName(identity), {}});
        }
    }

    auto *scroll = _detailListView->verticalScrollBar();
    const int position = scroll->value();
    auto *model = static_cast<VoterDetailListModel *>(_detailListView->model());
    model->setRows(std::move(rows));
    _detailListView->doItemsLayout();
    scroll->setValue(position);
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

    const QString surface = Theme::color(Theme::ColorRole::Surface).name();
    const QString surfaceAlt = Theme::color(Theme::ColorRole::SurfaceAlt).name();
    const QString border = Theme::color(Theme::ColorRole::Border).name();
    const QString hover = Theme::color(Theme::ColorRole::Hover).name();
    const QString text = Theme::color(Theme::ColorRole::Text).name();
    const QString textSec = Theme::color(Theme::ColorRole::TextSecondary).name();
    const QString textMuted = Theme::color(Theme::ColorRole::TextMuted).name();
    const QString accent = Theme::color(Theme::ColorRole::Accent).name();
    const QString accentHover = Theme::color(Theme::ColorRole::AccentHover).name();
    const QString onAccent = Theme::color(Theme::ColorRole::OnAccent).name();

    setStyleSheet(QStringLiteral(
        "QWidget#meetingPollPanelWidget, QWidget#pollCreateFormHost { background: %1; color: %5; }"
        "QScrollArea#pollCreateScrollArea { background: transparent; border: none; }"
        "QWidget#pollPanelHeaderBar { background: %1; border-bottom: 1px solid %3; }"
        "QWidget#pollSubPageFooter { background: %1; border-top: 1px solid %3; }"
        "QListView#meetingPollListView, QListView#pollDraftOptionsListView, QListView#pollVoterDetailListView { background: transparent; border: none; outline: none; }"
        "QToolButton#pollHeaderIconBtn { background: transparent; border: none; border-radius: 6px; }"
        "QToolButton#pollHeaderIconBtn:hover { background: %4; }"
        "QPushButton#pollHeaderCreateBtn, QPushButton#pollPrimaryBtn {"
        "  background: %6; color: %8; border: none; border-radius: 7px; padding: 0 12px;"
        "}"
        "QPushButton#pollHeaderCreateBtn:hover, QPushButton#pollPrimaryBtn:hover { background: %7; }"
        "QPushButton#pollSecondaryBtn {"
        "  background: %2; color: %5; border: 1px solid %3; border-radius: 7px; padding: 0 10px;"
        "}"
        "QPushButton#pollSecondaryBtn:hover:enabled { background: %4; border-color: %6; }"
        "QPushButton#pollSecondaryBtn:disabled { background: %2; color: %9; border-color: %3; }"
        "QLineEdit#pollDraftTitleEdit {"
        "  background: %2; color: %5; border: 1px solid %3; border-radius: 8px; padding: 6px 10px;"
        "}"
        "QLineEdit#pollDraftTitleEdit:focus { border-color: %6; background: %1; }"
        "QSpinBox {"
        "  background: %2; color: %5; border: 1px solid %3; border-radius: 6px; padding: 3px 8px; min-height: 24px;"
        "}"
        "QSpinBox:focus { border-color: %6; }")
        .arg(surface, surfaceAlt, border, hover, text, accent, accentHover, onAccent, textMuted));

    if (_titleLabel) {
        _titleLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent; border: none;").arg(text));
    }
    if (_backBtn) {
        _backBtn->setIcon(Theme::icon(Theme::Icon::Back, Theme::ColorRole::TextSecondary));
    }
    if (_closeBtn) {
        _closeBtn->setIcon(Theme::icon(Theme::Icon::Close, Theme::ColorRole::TextSecondary));
    }
    if (_emptyLabel) {
        _emptyLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(textMuted));
    }
    if (_draftErrorLabel) {
        _draftErrorLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent;")
                .arg(Theme::color(Theme::ColorRole::Danger).name()));
    }
    if (_detailSubtitleLabel) {
        _detailSubtitleLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(text));
    }
    updateWindowModeButtonVisual();
    if (_leftEdgeShadowStrip) {
        _leftEdgeShadowStrip->update();
    }
}

void MeetingPollPanelWidget::retranslateUi() {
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
