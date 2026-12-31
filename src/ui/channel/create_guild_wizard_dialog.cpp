// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/create_guild_wizard_dialog.h"

#include "src/core/guild/guild_catalog_controller.h"
#include "src/net/session_manager.h"
#include "src/ui/app_translation.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QBuffer>
#include <QtCore/QCoreApplication>
#include <QtCore/QIODevice>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtGui/QFontMetrics>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QGridLayout>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {

namespace {

class WizardGuildIconBadge final : public QWidget {
public:
    explicit WizardGuildIconBadge(QWidget *parent = nullptr)
        : QWidget(parent) {
        setFixedSize(44, 44);
    }

    void setPreview(const QImage &img, const QString &fallbackText, const QColor &bgColor) {
        _image = img;
        _fallbackText = fallbackText;
        _bgColor = bgColor;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const auto pal = ChannelUi::resolvePalette();
        const QRectF r = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
        if (!_image.isNull()) {
            QPainterPath clip;
            clip.addRoundedRect(r, 11.0, 11.0);
            p.setClipPath(clip);
            p.drawImage(r, _image);
            p.setClipping(false);
        } else {
            p.setPen(Qt::NoPen);
            p.setBrush(_bgColor.isValid() ? _bgColor : pal.lime);
            p.drawRoundedRect(r, 11.0, 11.0);
            p.setFont(ChannelUi::pixelFont(16, QFont::Bold));
            p.setPen(Qt::white);
            p.drawText(r, Qt::AlignCenter, _fallbackText.isEmpty() ? QStringLiteral("S") : _fallbackText);
        }
        p.setPen(QPen(pal.borderSubtle, 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 11.0, 11.0);
    }

private:
    QImage _image;
    QString _fallbackText;
    QColor _bgColor;
};

} // namespace

// ---------------------------------------------------------------------------
// TemplatePreviewListModel & TemplatePreviewDelegate (100% MVD)
// ---------------------------------------------------------------------------

TemplatePreviewListModel::TemplatePreviewListModel(QObject *parent)
    : QAbstractListModel(parent) {}

int TemplatePreviewListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(_rows.size());
}

Qt::ItemFlags TemplatePreviewListModel::flags(const QModelIndex &) const {
    return Qt::ItemIsEnabled;
}

const TemplatePreviewRow *TemplatePreviewListModel::rowAt(int row) const {
    if (row < 0 || row >= static_cast<int>(_rows.size())) {
        return nullptr;
    }
    return &_rows[static_cast<size_t>(row)];
}

QVariant TemplatePreviewListModel::data(const QModelIndex &index, int role) const {
    const auto *r = rowAt(index.row());
    if (!r) return {};
    if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) {
        return r->subtitle.isEmpty() ? r->title : QStringLiteral("%1 — %2").arg(r->title, r->subtitle);
    }
    return {};
}

void TemplatePreviewListModel::setRows(std::vector<TemplatePreviewRow> rows) {
    if (_rows == rows) {
        return;
    }
    const int oldSize = static_cast<int>(_rows.size());
    const int newSize = static_cast<int>(rows.size());
    const int common = std::min(oldSize, newSize);

    int firstChanged = -1;
    int lastChanged = -1;
    for (int i = 0; i < common; ++i) {
        if (!(_rows[static_cast<size_t>(i)] == rows[static_cast<size_t>(i)])) {
            _rows[static_cast<size_t>(i)] = rows[static_cast<size_t>(i)];
            if (firstChanged < 0) {
                firstChanged = i;
            }
            lastChanged = i;
        }
    }
    if (firstChanged >= 0) {
        emit dataChanged(index(firstChanged, 0), index(lastChanged, 0));
    }

    if (newSize > oldSize) {
        beginInsertRows(QModelIndex(), oldSize, newSize - 1);
        _rows.reserve(static_cast<size_t>(newSize));
        for (int i = oldSize; i < newSize; ++i) {
            _rows.push_back(std::move(rows[static_cast<size_t>(i)]));
        }
        endInsertRows();
    } else if (newSize < oldSize) {
        beginRemoveRows(QModelIndex(), newSize, oldSize - 1);
        _rows.resize(static_cast<size_t>(newSize));
        endRemoveRows();
    }
}

TemplatePreviewDelegate::TemplatePreviewDelegate(TemplatePreviewListModel *model, QObject *parent)
    : QStyledItemDelegate(parent)
    , _model(model) {}

QSize TemplatePreviewDelegate::sizeHint(
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    const auto *r = _model ? _model->rowAt(index.row()) : nullptr;
    const int w = std::max(200, option.rect.width());
    if (!r) return QSize(w, 26);

    switch (r->kind) {
    case TemplatePreviewRow::Kind::SectionTitle:
        return QSize(w, 30);
    case TemplatePreviewRow::Kind::CategoryHeader:
        return QSize(w, 24);
    case TemplatePreviewRow::Kind::TextChannel:
    case TemplatePreviewRow::Kind::VoiceChannel:
        return QSize(w, 26);
    case TemplatePreviewRow::Kind::RoleItem:
        return QSize(w, 48);
    }
    return QSize(w, 26);
}

void TemplatePreviewDelegate::paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    if (!painter || !_model) return;
    const auto *row = _model->rowAt(index.row());
    if (!row) return;

    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    const QRect r = option.rect;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    switch (row->kind) {
    case TemplatePreviewRow::Kind::SectionTitle: {
        painter->setFont(ChannelUi::pixelFont(13, QFont::Bold));
        painter->setPen(pal.textPrimary);
        painter->drawText(r.adjusted(4, 4, -4, 0), Qt::AlignVCenter | Qt::AlignLeft, row->title);
        break;
    }
    case TemplatePreviewRow::Kind::CategoryHeader: {
        painter->setFont(ChannelUi::pixelFont(11, QFont::DemiBold));
        painter->setPen(pal.textMuted);
        painter->drawText(r.adjusted(8, 2, -4, 0), Qt::AlignVCenter | Qt::AlignLeft,
                          QStringLiteral("▾ %1").arg(row->title));
        break;
    }
    case TemplatePreviewRow::Kind::TextChannel:
    case TemplatePreviewRow::Kind::VoiceChannel: {
        const auto glyph = (row->kind == TemplatePreviewRow::Kind::VoiceChannel)
            ? ChannelUi::Glyph::Speaker
            : ChannelUi::Glyph::Hash;
        const QPixmap &ico = _icons.pixmap(glyph, 13, pal.textSecondary, dpr);
        painter->drawPixmap(r.left() + 14, r.center().y() - 6, ico);

        painter->setFont(ChannelUi::pixelFont(12, QFont::Medium));
        painter->setPen(pal.textPrimary);
        painter->drawText(r.adjusted(32, 0, -6, 0), Qt::AlignVCenter | Qt::AlignLeft, row->title);
        break;
    }
    case TemplatePreviewRow::Kind::RoleItem: {
        const QColor dotCol = ChannelUi::parseHexColor(row->colorHex, pal.lime);
        const QFont pillFont = ChannelUi::pixelFont(11, QFont::Bold);
        painter->setFont(pillFont);
        const QFontMetrics pfm(pillFont);
        const int pillW = pfm.horizontalAdvance(row->title) + 24;
        const QRectF pillRect(r.left() + 6.0, r.top() + 4.0, pillW, 20.0);

        painter->setPen(QPen(pal.borderSubtle, 1.0));
        painter->setBrush(pal.cardAltBg);
        painter->drawRoundedRect(pillRect, 10.0, 10.0);

        painter->setPen(Qt::NoPen);
        painter->setBrush(dotCol);
        painter->drawEllipse(QPointF(pillRect.left() + 10.0, pillRect.center().y()), 4.0, 4.0);

        painter->setPen(pal.textPrimary);
        painter->drawText(pillRect.adjusted(18.0, 0, -4.0, 0), Qt::AlignVCenter | Qt::AlignLeft, row->title);

        painter->setFont(ChannelUi::pixelFont(11, QFont::Normal));
        painter->setPen(pal.textMuted);
        const QFontMetrics dfm(painter->font());
        const QRect descRect(r.left() + 8, r.top() + 26, std::max(0, r.width() - 14), 18);
        painter->drawText(descRect, Qt::AlignVCenter | Qt::AlignLeft,
                          dfm.elidedText(row->subtitle, Qt::ElideRight, descRect.width()));
        break;
    }
    }

    if ((option.state & QStyle::State_HasFocus) != 0) {
        Style::Primitives::drawFocusRing(*painter, QRectF(r.adjusted(2, 1, -2, -1)), 6.0, pal.lime);
    }

    painter->restore();
}

// ---------------------------------------------------------------------------
// CreateGuildWizardDialog
// ---------------------------------------------------------------------------

CreateGuildWizardDialog::CreateGuildWizardDialog(
        OpenMeeting::GuildCatalogController *guildCatalog,
        QWidget *parent)
    : AppDialog(parent, [] {
          MeetingUI::Window::AppDialogOptions opts;
          opts.preferredSize = QSize(710, 520);
          opts.resizable = false;
          opts.showCloseButton = true;
          return opts;
      }())
    , _guildCatalog(guildCatalog) {
    setObjectName(QStringLiteral("channelCreateGuildWizardDialog"));
    setDialogTitle(QCoreApplication::translate("MeetingUI", "Choose Server Template"));
    setFooterVisible(false);

    parseTemplatesCatalog();

    auto *root = contentLayout();
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    _stepStack = new QStackedWidget(contentWidget());
    root->addWidget(_stepStack, 1);

    // =======================================================================
    // Step 0: Two-Column "Choose Server Template" (Left: Free + 2x3 Grid + Join Link; Right: Live Preview)
    // =======================================================================
    _templateStepPage = new QWidget(_stepStack);
    auto *step0Col = new QVBoxLayout(_templateStepPage);
    step0Col->setContentsMargins(22, 14, 22, 16);
    step0Col->setSpacing(12);

    auto *twoColRow = new QHBoxLayout();
    twoColRow->setSpacing(20);

    // Left Column
    auto *leftCol = new QVBoxLayout();
    leftCol->setSpacing(10);

    _step0TitleLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Choose Server Template"), _templateStepPage);
    _step0TitleLbl->setFont(ChannelUi::pixelFont(20, QFont::Bold));
    leftCol->addWidget(_step0TitleLbl);

    _step0DescLbl = new QLabel(
        QCoreApplication::translate(
            "MeetingUI",
            "A server is your persistent hangout where you and friends can drop in anytime for voice chat, screen sharing, and text messaging."),
        _templateStepPage);
    _step0DescLbl->setWordWrap(true);
    _step0DescLbl->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    leftCol->addWidget(_step0DescLbl);

    // Top "Create from Scratch" card
    _freeTemplateBtn = new QPushButton(
        QCoreApplication::translate("MeetingUI", "Create from Scratch"),
        _templateStepPage);
    _freeTemplateBtn->setObjectName(QStringLiteral("wizardTemplateFreeBtn"));
    _freeTemplateBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Create from Scratch"));
    _freeTemplateBtn->setFixedHeight(48);
    _freeTemplateBtn->setCursor(Qt::PointingHandCursor);
    connect(_freeTemplateBtn, &QPushButton::clicked, this, [this] {
        selectTemplateByKey(QStringLiteral("free"));
    });
    leftCol->addWidget(_freeTemplateBtn);

    _step0SubTitleLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Or Pick a Preset Template"), _templateStepPage);
    _step0SubTitleLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    leftCol->addWidget(_step0SubTitleLbl);

    // 2x3 Grid of 5 preset templates
    auto *grid = new QGridLayout();
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(8);

    struct PresetUiMeta {
        QString key;
        QString label;
    };
    const PresetUiMeta presetCards[] = {
        {QStringLiteral("friends_play"), QCoreApplication::translate("MeetingUI", "Gaming with Friends")},
        {QStringLiteral("clan_guild"), QCoreApplication::translate("MeetingUI", "Clan / Guild")},
        {QStringLiteral("community"), QCoreApplication::translate("MeetingUI", "Grow a Community")},
        {QStringLiteral("fan_club"), QCoreApplication::translate("MeetingUI", "Fan Club")},
        {QStringLiteral("study_hub"), QCoreApplication::translate("MeetingUI", "Study Hub")},
    };

    for (int i = 0; i < 5; ++i) {
        const auto &pm = presetCards[i];
        auto *btn = new QPushButton(pm.label, _templateStepPage);
        btn->setObjectName(QStringLiteral("wizardTemplateBtn_%1").arg(pm.key));
        btn->setAccessibleName(pm.label);
        btn->setFixedHeight(58);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, k = pm.key] {
            selectTemplateByKey(k);
        });
        _presetButtons.emplace_back(pm.key, btn);
        grid->addWidget(btn, i / 3, i % 3);
    }
    leftCol->addLayout(grid);
    leftCol->addStretch(1);

    _goJoinLinkBtn = new QPushButton(
        QCoreApplication::translate("MeetingUI", "Have an invite code or server ID? Join directly ›"),
        _templateStepPage);
    _goJoinLinkBtn->setObjectName(QStringLiteral("wizardGoJoinInviteBtn"));
    _goJoinLinkBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Join Existing Server by Invite Code or ID"));
    _goJoinLinkBtn->setCursor(Qt::PointingHandCursor);
    _goJoinLinkBtn->setFlat(true);
    _goJoinLinkBtn->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    connect(_goJoinLinkBtn, &QPushButton::clicked, this, &CreateGuildWizardDialog::goToJoinInviteStep);
    leftCol->addWidget(_goJoinLinkBtn);

    twoColRow->addLayout(leftCol, 5);

    // Right Column: Live Template Channels & Roles Preview (100% MVD QListView)
    _rightPreviewFrame = new QFrame(_templateStepPage);
    _rightPreviewFrame->setObjectName(QStringLiteral("wizardRightPreviewCard"));
    auto *rightLay = new QVBoxLayout(_rightPreviewFrame);
    rightLay->setContentsMargins(12, 10, 12, 10);

    _previewListView = new QListView(_rightPreviewFrame);
    _previewListView->setObjectName(QStringLiteral("wizardTemplatePreviewListView"));
    _previewListView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Selected Server Template Channels and Roles Preview"));
    _previewListView->setFrameShape(QFrame::NoFrame);
    _previewListView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _previewListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _previewListView->setSelectionMode(QAbstractItemView::NoSelection);
    _previewListView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _previewListView->setUniformItemSizes(false);
    _previewListView->viewport()->setAutoFillBackground(false);

    _previewModel = new TemplatePreviewListModel(_previewListView);
    _previewDelegate = new TemplatePreviewDelegate(_previewModel, _previewListView);
    _previewListView->setModel(_previewModel);
    _previewListView->setItemDelegate(_previewDelegate);
    rightLay->addWidget(_previewListView, 1);

    twoColRow->addWidget(_rightPreviewFrame, 4);
    step0Col->addLayout(twoColRow, 1);

    // Footer Row
    auto *foot0 = new QHBoxLayout();
    foot0->addStretch(1);
    _cancelStep0Btn = new QPushButton(QCoreApplication::translate("MeetingUI", "Cancel"), _templateStepPage);
    _cancelStep0Btn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Cancel"));
    _cancelStep0Btn->setFixedHeight(34);
    _cancelStep0Btn->setCursor(Qt::PointingHandCursor);
    _cancelStep0Btn->setFont(ChannelUi::pixelFont(13, QFont::Medium));
    connect(_cancelStep0Btn, &QPushButton::clicked, this, &QDialog::reject);
    foot0->addWidget(_cancelStep0Btn);

    _chooseTemplateBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Next"), _templateStepPage);
    _chooseTemplateBtn->setObjectName(QStringLiteral("wizardChooseTemplateNextBtn"));
    _chooseTemplateBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Choose This Server Template"));
    _chooseTemplateBtn->setFixedHeight(34);
    _chooseTemplateBtn->setCursor(Qt::PointingHandCursor);
    _chooseTemplateBtn->setFont(ChannelUi::pixelFont(13, QFont::Bold));
    connect(_chooseTemplateBtn, &QPushButton::clicked, this, &CreateGuildWizardDialog::goToCustomizeStep);
    foot0->addWidget(_chooseTemplateBtn);

    step0Col->addLayout(foot0);
    _stepStack->addWidget(_templateStepPage);

    // =======================================================================
    // Step 1: Customize Server Name & Create
    // =======================================================================
    _customizeStepPage = new QWidget(_stepStack);
    auto *step1Col = new QVBoxLayout(_customizeStepPage);
    step1Col->setContentsMargins(28, 22, 28, 18);
    step1Col->setSpacing(12);

    _customizeHeaderLabel = new QLabel(_customizeStepPage);
    _customizeHeaderLabel->setFont(ChannelUi::pixelFont(16, QFont::Bold));
    step1Col->addWidget(_customizeHeaderLabel);

    _customizeSummaryLabel = new QLabel(_customizeStepPage);
    _customizeSummaryLabel->setWordWrap(true);
    _customizeSummaryLabel->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    step1Col->addWidget(_customizeSummaryLabel);

    _iconFieldLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Server Icon (Optional)"), _customizeStepPage);
    _iconFieldLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    step1Col->addWidget(_iconFieldLbl);

    auto *iconRow = new QHBoxLayout();
    iconRow->setSpacing(10);
    _iconPreviewBadge = new WizardGuildIconBadge(_customizeStepPage);
    iconRow->addWidget(_iconPreviewBadge, 0, Qt::AlignVCenter);

    _uploadIconBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Upload Image..."), _customizeStepPage);
    _uploadIconBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Upload Server Icon Image"));
    _uploadIconBtn->setFixedHeight(32);
    _uploadIconBtn->setCursor(Qt::PointingHandCursor);
    _uploadIconBtn->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    connect(_uploadIconBtn, &QPushButton::clicked, this, &CreateGuildWizardDialog::pickCustomGuildIcon);
    iconRow->addWidget(_uploadIconBtn, 0, Qt::AlignVCenter);

    _clearIconBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Use Text"), _customizeStepPage);
    _clearIconBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Reset Server Icon to Text"));
    _clearIconBtn->setFixedHeight(32);
    _clearIconBtn->setCursor(Qt::PointingHandCursor);
    _clearIconBtn->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    _clearIconBtn->setEnabled(false);
    connect(_clearIconBtn, &QPushButton::clicked, this, &CreateGuildWizardDialog::clearCustomGuildIcon);
    iconRow->addWidget(_clearIconBtn, 0, Qt::AlignVCenter);
    iconRow->addStretch(1);
    step1Col->addLayout(iconRow);

    _nameFieldLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Server Name"), _customizeStepPage);
    _nameFieldLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    step1Col->addWidget(_nameFieldLbl);

    _guildNameEdit = new QLineEdit(_customizeStepPage);
    _guildNameEdit->setObjectName(QStringLiteral("wizardGuildNameEdit"));
    _guildNameEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Name"));
    _guildNameEdit->setFixedHeight(38);
    _guildNameEdit->setMaxLength(64);
    _guildNameEdit->setFont(ChannelUi::pixelFont(13, QFont::Normal));
    connect(_guildNameEdit, &QLineEdit::textChanged, this, [this](const QString &) { updateIconPreview(); });
    step1Col->addWidget(_guildNameEdit);

    _regionFieldLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Node Label (Optional)"), _customizeStepPage);
    _regionFieldLbl->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    step1Col->addWidget(_regionFieldLbl);

    _regionTagEdit = new QLineEdit(QCoreApplication::translate("MeetingUI", "Self-Hosted Node"), _customizeStepPage);
    _regionTagEdit->setObjectName(QStringLiteral("wizardRegionTagEdit"));
    _regionTagEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Node Label"));
    _regionTagEdit->setFixedHeight(38);
    _regionTagEdit->setMaxLength(32);
    _regionTagEdit->setFont(ChannelUi::pixelFont(13, QFont::Normal));
    step1Col->addWidget(_regionTagEdit);

    _createErrorLabel = new QLabel(_customizeStepPage);
    _createErrorLabel->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    _createErrorLabel->setWordWrap(true);
    step1Col->addWidget(_createErrorLabel);
    step1Col->addStretch(1);

    auto *foot1 = new QHBoxLayout();
    _backFromCreateBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "← Back to Templates"), _customizeStepPage);
    _backFromCreateBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Back to Templates"));
    _backFromCreateBtn->setFixedHeight(34);
    _backFromCreateBtn->setCursor(Qt::PointingHandCursor);
    _backFromCreateBtn->setFlat(true);
    _backFromCreateBtn->setFont(ChannelUi::pixelFont(13, QFont::Medium));
    connect(_backFromCreateBtn, &QPushButton::clicked, this, [this] {
        setDialogTitle(QCoreApplication::translate("MeetingUI", "Choose Server Template"));
        _stepStack->setCurrentWidget(_templateStepPage);
    });
    foot1->addWidget(_backFromCreateBtn);
    foot1->addStretch(1);

    _confirmCreateBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Create Now"), _customizeStepPage);
    _confirmCreateBtn->setObjectName(QStringLiteral("wizardConfirmCreateGuildBtn"));
    _confirmCreateBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Create Server Now"));
    _confirmCreateBtn->setFixedHeight(36);
    _confirmCreateBtn->setCursor(Qt::PointingHandCursor);
    _confirmCreateBtn->setFont(ChannelUi::pixelFont(13, QFont::Bold));
    connect(_confirmCreateBtn, &QPushButton::clicked, this, &CreateGuildWizardDialog::submitCreateGuild);
    connect(_guildNameEdit, &QLineEdit::returnPressed, this, &CreateGuildWizardDialog::submitCreateGuild);
    foot1->addWidget(_confirmCreateBtn);
    step1Col->addLayout(foot1);

    _stepStack->addWidget(_customizeStepPage);

    // =======================================================================
    // Step 2: Join Existing Server by Invite Code or ID
    // =======================================================================
    _joinStepPage = new QWidget(_stepStack);
    auto *step2Col = new QVBoxLayout(_joinStepPage);
    step2Col->setContentsMargins(28, 22, 28, 18);
    step2Col->setSpacing(12);

    _joinTitleLbl = new QLabel(QCoreApplication::translate("MeetingUI", "Join Existing Server"), _joinStepPage);
    _joinTitleLbl->setFont(ChannelUi::pixelFont(16, QFont::Bold));
    step2Col->addWidget(_joinTitleLbl);

    _joinHintLbl = new QLabel(
        QCoreApplication::translate("MeetingUI", "Enter the server invite code or server ID shared by a friend:"),
        _joinStepPage);
    _joinHintLbl->setWordWrap(true);
    _joinHintLbl->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    step2Col->addWidget(_joinHintLbl);

    _inviteCodeEdit = new QLineEdit(_joinStepPage);
    _inviteCodeEdit->setObjectName(QStringLiteral("wizardInviteCodeEdit"));
    _inviteCodeEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Invite Code or Server ID"));
    _inviteCodeEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "e.g. INV-893201 or server ID"));
    _inviteCodeEdit->setFixedHeight(38);
    _inviteCodeEdit->setFont(ChannelUi::pixelFont(13, QFont::Normal));
    step2Col->addWidget(_inviteCodeEdit);

    _joinErrorLabel = new QLabel(_joinStepPage);
    _joinErrorLabel->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    _joinErrorLabel->setWordWrap(true);
    step2Col->addWidget(_joinErrorLabel);
    step2Col->addStretch(1);

    auto *foot2 = new QHBoxLayout();
    _backFromJoinBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "← Back to Templates"), _joinStepPage);
    _backFromJoinBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Back to Templates"));
    _backFromJoinBtn->setFixedHeight(34);
    _backFromJoinBtn->setCursor(Qt::PointingHandCursor);
    _backFromJoinBtn->setFlat(true);
    _backFromJoinBtn->setFont(ChannelUi::pixelFont(13, QFont::Medium));
    connect(_backFromJoinBtn, &QPushButton::clicked, this, [this] {
        setDialogTitle(QCoreApplication::translate("MeetingUI", "Choose Server Template"));
        _stepStack->setCurrentWidget(_templateStepPage);
    });
    foot2->addWidget(_backFromJoinBtn);
    foot2->addStretch(1);

    _confirmJoinBtn = new QPushButton(QCoreApplication::translate("MeetingUI", "Join Server"), _joinStepPage);
    _confirmJoinBtn->setObjectName(QStringLiteral("wizardConfirmJoinGuildBtn"));
    _confirmJoinBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Confirm Join Server"));
    _confirmJoinBtn->setFixedHeight(36);
    _confirmJoinBtn->setCursor(Qt::PointingHandCursor);
    _confirmJoinBtn->setFont(ChannelUi::pixelFont(13, QFont::Bold));
    connect(_confirmJoinBtn, &QPushButton::clicked, this, &CreateGuildWizardDialog::submitJoinByInvite);
    connect(_inviteCodeEdit, &QLineEdit::returnPressed, this, &CreateGuildWizardDialog::submitJoinByInvite);
    foot2->addWidget(_confirmJoinBtn);
    step2Col->addLayout(foot2);

    _stepStack->addWidget(_joinStepPage);

    selectTemplateByKey(QStringLiteral("free"));
    applyTheme();
    AppTheme::observeChanges(*this, [this] { applyTheme(); });

    auto &session = OpenMeeting::SessionManager::instance();
    connect(&session, &OpenMeeting::SessionManager::authenticationReset,
            this, [this](quint64) { reject(); });
    connect(&session, &OpenMeeting::SessionManager::sessionInvalidated,
            this, [this](OpenMeeting::SessionInvalidationReason) { reject(); });
    connect(&session, &OpenMeeting::SessionManager::loggedOut,
            this, &QDialog::reject);
}

void CreateGuildWizardDialog::applyTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const QString primaryColorQss = QStringLiteral("color: %1;").arg(pal.textPrimary.name());
    const QString secondaryColorQss = QStringLiteral("color: %1;").arg(pal.textSecondary.name());
    const QString mutedColorQss = QStringLiteral("color: %1;").arg(pal.textMuted.name());
    const QString dangerColorQss = QStringLiteral("color: %1;").arg(pal.danger.name());
    const QString inputQss = QStringLiteral(
        "QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 8px; padding: 0 12px; }")
        .arg(ChannelUi::qss(pal.inputBg), pal.textPrimary.name(), ChannelUi::qss(pal.border));
    const QString primaryBtnQss = QStringLiteral(
        "QPushButton { background: %1; color: %2; border: none; border-radius: 8px; padding: 0 24px; }"
        "QPushButton:hover { background: %3; }")
        .arg(pal.lime.name(), pal.limeInk.name(), pal.limeHover.name());

    if (_step0TitleLbl) _step0TitleLbl->setStyleSheet(primaryColorQss);
    if (_step0DescLbl) _step0DescLbl->setStyleSheet(secondaryColorQss);
    if (_step0SubTitleLbl) _step0SubTitleLbl->setStyleSheet(mutedColorQss);
    if (_goJoinLinkBtn) {
        _goJoinLinkBtn->setStyleSheet(QStringLiteral(
            "QPushButton { color: %1; background: transparent; border: none; text-align: left; padding: 4px 0; }"
            "QPushButton:hover { color: %2; }")
            .arg(pal.accent.name(), pal.lime.name()));
    }
    if (_rightPreviewFrame) {
        _rightPreviewFrame->setStyleSheet(QStringLiteral(
            "QFrame#wizardRightPreviewCard { background: %1; border: 1px solid %2; border-radius: 12px; }")
            .arg(ChannelUi::qss(pal.cardBg), ChannelUi::qss(pal.borderSubtle)));
    }
    if (_cancelStep0Btn) {
        _cancelStep0Btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 8px; padding: 0 18px; }"
            "QPushButton:hover { background: %4; }")
            .arg(ChannelUi::qss(pal.cardBg), pal.textPrimary.name(), ChannelUi::qss(pal.border), ChannelUi::qss(pal.hoverBg)));
    }
    if (_chooseTemplateBtn) _chooseTemplateBtn->setStyleSheet(primaryBtnQss);
    if (_customizeHeaderLabel) _customizeHeaderLabel->setStyleSheet(primaryColorQss);
    if (_customizeSummaryLabel) _customizeSummaryLabel->setStyleSheet(secondaryColorQss);
    if (_iconFieldLbl) _iconFieldLbl->setStyleSheet(primaryColorQss);
    const QString secBtnQss = QStringLiteral(
        "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 0 12px; }"
        "QPushButton:hover { background: %4; }"
        "QPushButton:disabled { color: %5; border-color: %6; }")
        .arg(ChannelUi::qss(pal.cardBg), pal.textPrimary.name(), ChannelUi::qss(pal.border),
             ChannelUi::qss(pal.hoverBg), pal.textMuted.name(), ChannelUi::qss(pal.borderSubtle));
    if (_uploadIconBtn) _uploadIconBtn->setStyleSheet(secBtnQss);
    if (_clearIconBtn) _clearIconBtn->setStyleSheet(secBtnQss);
    if (_nameFieldLbl) _nameFieldLbl->setStyleSheet(primaryColorQss);
    if (_regionFieldLbl) _regionFieldLbl->setStyleSheet(primaryColorQss);
    if (_guildNameEdit) _guildNameEdit->setStyleSheet(inputQss);
    if (_regionTagEdit) _regionTagEdit->setStyleSheet(inputQss);
    if (_createErrorLabel) _createErrorLabel->setStyleSheet(dangerColorQss);
    if (_backFromCreateBtn) _backFromCreateBtn->setStyleSheet(secondaryColorQss);
    if (_confirmCreateBtn) _confirmCreateBtn->setStyleSheet(primaryBtnQss);
    if (_joinTitleLbl) _joinTitleLbl->setStyleSheet(primaryColorQss);
    if (_joinHintLbl) _joinHintLbl->setStyleSheet(secondaryColorQss);
    if (_inviteCodeEdit) _inviteCodeEdit->setStyleSheet(inputQss);
    if (_joinErrorLabel) _joinErrorLabel->setStyleSheet(dangerColorQss);
    if (_backFromJoinBtn) _backFromJoinBtn->setStyleSheet(secondaryColorQss);
    if (_confirmJoinBtn) _confirmJoinBtn->setStyleSheet(primaryBtnQss);

    refreshTemplateSelectionStyles();
    if (_previewListView && _previewListView->viewport()) {
        _previewListView->viewport()->update();
    }
    update();
}

void CreateGuildWizardDialog::parseTemplatesCatalog() {
    _templates.clear();
    const QString lang = AppTranslation::effectiveLanguage() == AppTranslation::Language::English
        ? QStringLiteral("en")
        : QStringLiteral("zh");
    const QByteArray jsonBytes = OpenMeeting::GuildCatalogController::templatesCatalogJson(lang).toUtf8();
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes);
    if (!doc.isObject()) {
        return;
    }

    const QJsonObject root = doc.object();
    const QJsonArray globalRoles = root.value(QStringLiteral("managementRoles")).toArray();
    const QJsonArray tplArray = root.value(QStringLiteral("templates")).toArray();

    for (const QJsonValue &tv : tplArray) {
        if (!tv.isObject()) continue;
        const QJsonObject tobj = tv.toObject();
        ParsedTemplate pt;
        pt.key = tobj.value(QStringLiteral("key")).toString();
        pt.displayTitle = tobj.value(QStringLiteral("name")).toString();
        pt.description = tobj.value(QStringLiteral("description")).toString();
        pt.iconText = tobj.value(QStringLiteral("iconText")).toString();
        pt.iconColor = tobj.value(QStringLiteral("iconColor")).toString();

        const QJsonArray chArr = tobj.value(QStringLiteral("channels")).toArray();
        for (const QJsonValue &cv : chArr) {
            if (!cv.isObject()) continue;
            const QJsonObject cobj = cv.toObject();
            ParsedChannel ch;
            ch.kind = cobj.value(QStringLiteral("kind")).toString();
            ch.category = cobj.value(QStringLiteral("category")).toString();
            ch.name = cobj.value(QStringLiteral("name")).toString();
            ch.topic = cobj.value(QStringLiteral("topic")).toString();
            pt.channels.push_back(std::move(ch));
        }

        const QJsonArray rolesArr = tobj.contains(QStringLiteral("managementRoles"))
            ? tobj.value(QStringLiteral("managementRoles")).toArray()
            : globalRoles;
        for (const QJsonValue &rv : rolesArr) {
            if (!rv.isObject()) continue;
            const QJsonObject robj = rv.toObject();
            ParsedRole r;
            r.key = robj.value(QStringLiteral("key")).toString();
            r.name = robj.value(QStringLiteral("name")).toString();
            r.colorHex = robj.value(QStringLiteral("colorHex")).toString();
            r.description = robj.value(QStringLiteral("description")).toString();
            pt.roles.push_back(std::move(r));
        }
        _templates.push_back(std::move(pt));
    }
}

void CreateGuildWizardDialog::selectTemplateByKey(const QString &key) {
    _selectedTemplateKey = key;
    refreshTemplateSelectionStyles();

    auto it = std::find_if(_templates.begin(), _templates.end(),
                           [&](const auto &t) { return t.key == key; });
    if (it == _templates.end() && !_templates.empty()) {
        it = _templates.begin();
    }
    if (it == _templates.end()) {
        return;
    }

    std::vector<TemplatePreviewRow> rows;
    rows.push_back({TemplatePreviewRow::Kind::SectionTitle,
                    QCoreApplication::translate("MeetingUI", "Template Channels"), {}, {}});

    QString lastCategory;
    for (const auto &ch : it->channels) {
        if (!ch.category.isEmpty() && ch.category != lastCategory) {
            lastCategory = ch.category;
            rows.push_back({TemplatePreviewRow::Kind::CategoryHeader, ch.category, {}, {}});
        }
        const auto rowKind = (ch.kind == QStringLiteral("voice"))
            ? TemplatePreviewRow::Kind::VoiceChannel
            : TemplatePreviewRow::Kind::TextChannel;
        rows.push_back({rowKind, ch.name, ch.topic, {}});
    }

    rows.push_back({TemplatePreviewRow::Kind::SectionTitle,
                    QCoreApplication::translate("MeetingUI", "Template Roles"), {}, {}});
    for (const auto &role : it->roles) {
        rows.push_back({TemplatePreviewRow::Kind::RoleItem,
                        role.name, role.description, role.colorHex});
    }

    _previewModel->setRows(std::move(rows));
}

void CreateGuildWizardDialog::refreshTemplateSelectionStyles() {
    const auto pal = ChannelUi::resolvePalette();
    auto styleCard = [&](QPushButton *btn, bool selected) {
        if (!btn) return;
        btn->setFont(ChannelUi::pixelFont(12, selected ? QFont::Bold : QFont::DemiBold));
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: %3px solid %4; border-radius: 10px; padding: 0 10px; }"
            "QPushButton:hover { background: %5; }")
            .arg(selected ? ChannelUi::qss(pal.limeSoft) : ChannelUi::qss(pal.cardBg),
                 pal.textPrimary.name())
            .arg(selected ? 2 : 1)
            .arg(selected ? pal.lime.name() : ChannelUi::qss(pal.border),
                 ChannelUi::qss(pal.hoverBg)));
    };

    styleCard(_freeTemplateBtn, _selectedTemplateKey == QStringLiteral("free"));
    for (const auto &[key, btn] : _presetButtons) {
        styleCard(btn, _selectedTemplateKey == key);
    }
}

void CreateGuildWizardDialog::goToCustomizeStep() {
    auto it = std::find_if(_templates.begin(), _templates.end(),
                           [&](const auto &t) { return t.key == _selectedTemplateKey; });
    const QString tplName = (it != _templates.end())
        ? it->displayTitle
        : QCoreApplication::translate("MeetingUI", "Custom");

    setDialogTitle(QCoreApplication::translate("MeetingUI", "Customize Your Server"));
    _customizeHeaderLabel->setText(
        QCoreApplication::translate("MeetingUI", "Create Server from \"%1\"").arg(tplName));

    int textCnt = 0;
    int voiceCnt = 0;
    if (it != _templates.end()) {
        for (const auto &c : it->channels) {
            if (c.kind == QStringLiteral("voice")) ++voiceCnt;
            else ++textCnt;
        }
    }
    _customizeSummaryLabel->setText(
        QCoreApplication::translate("MeetingUI", "Initializes %1 text channels, %2 voice channels, and full role permissions.")
            .arg(textCnt)
            .arg(voiceCnt));

    const QString selfNick = OpenMeeting::SessionManager::instance().nickname().trimmed();
    const QString recommended = selfNick.isEmpty()
        ? QCoreApplication::translate("MeetingUI", "%1 Server").arg(tplName)
        : QCoreApplication::translate("MeetingUI", "%1's %2").arg(selfNick, tplName);
    _guildNameEdit->setText(recommended);
    _guildNameEdit->selectAll();
    updateIconPreview();
    _createErrorLabel->clear();

    _stepStack->setCurrentWidget(_customizeStepPage);
    _guildNameEdit->setFocus();
}

void CreateGuildWizardDialog::goToJoinInviteStep() {
    setDialogTitle(QCoreApplication::translate("MeetingUI", "Join Existing Server"));
    _joinErrorLabel->clear();
    _stepStack->setCurrentWidget(_joinStepPage);
    _inviteCodeEdit->setFocus();
}

void CreateGuildWizardDialog::pickCustomGuildIcon() {
    auto &session = OpenMeeting::SessionManager::instance();
    if (!session.isLoggedIn()) return;
    const QPointer<CreateGuildWizardDialog> self(this);
    const quint64 expectedAuthGen = session.authGeneration();
    const QString filePath = QFileDialog::getOpenFileName(
        this,
        QCoreApplication::translate("MeetingUI", "Select Server Icon Image"),
        QString(),
        QCoreApplication::translate("MeetingUI", "Images (*.png *.jpg *.jpeg *.webp)"));
    if (!self || !session.isLoggedIn() || session.authGeneration() != expectedAuthGen) {
        return;
    }
    if (filePath.isEmpty()) return;

    QImageReader reader(filePath);
    reader.setAutoTransform(true);
    const QImage img = reader.read();
    if (img.isNull() || img.width() <= 0 || img.height() <= 0) {
        if (_createErrorLabel) {
            _createErrorLabel->setText(QCoreApplication::translate("MeetingUI", "Failed to read the selected image file."));
        }
        return;
    }

    const int side = std::min(img.width(), img.height());
    const QRect crop((img.width() - side) / 2, (img.height() - side) / 2, side, side);
    const QImage scaled = img.copy(crop).scaled(
        256, 256, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

    QByteArray encoded;
    QString mimeType = QStringLiteral("image/png");
    {
        QBuffer buf(&encoded);
        buf.open(QIODevice::WriteOnly);
        scaled.save(&buf, "PNG");
    }
    if (encoded.size() > 512 * 1024) {
        encoded.clear();
        QBuffer buf(&encoded);
        buf.open(QIODevice::WriteOnly);
        scaled.save(&buf, "JPEG", 90);
        mimeType = QStringLiteral("image/jpeg");
    }

    if (_uploadIconBtn) _uploadIconBtn->setEnabled(false);
    if (_createErrorLabel) _createErrorLabel->clear();
    session.httpClient().uploadMedia(
        encoded, mimeType, scaled.width(), scaled.height(),
        [self, expectedAuthGen, scaled](bool ok, const OpenMeeting::UploadedMediaInfo &info, const OpenMeeting::HttpError &err) {
            auto &sess = OpenMeeting::SessionManager::instance();
            if (!self || !sess.isLoggedIn() || sess.authGeneration() != expectedAuthGen) {
                return;
            }
            if (self->_uploadIconBtn) self->_uploadIconBtn->setEnabled(true);
            if (!ok || info.url.trimmed().isEmpty()) {
                if (self->_createErrorLabel) {
                    self->_createErrorLabel->setText(
                        err.message.isEmpty()
                            ? QCoreApplication::translate("MeetingUI", "Failed to upload server icon.")
                            : err.message);
                }
                return;
            }
            self->_uploadedIconUrl = info.url.trimmed();
            if (self->_clearIconBtn) self->_clearIconBtn->setEnabled(true);
            if (auto *badge = static_cast<WizardGuildIconBadge *>(self->_iconPreviewBadge)) {
                badge->setPreview(scaled, self->_guildNameEdit ? self->_guildNameEdit->text().trimmed().left(1).toUpper() : QString(), QColor());
            }
        });
}

void CreateGuildWizardDialog::clearCustomGuildIcon() {
    _uploadedIconUrl.clear();
    if (_clearIconBtn) _clearIconBtn->setEnabled(false);
    updateIconPreview();
}

void CreateGuildWizardDialog::updateIconPreview() {
    if (!_uploadedIconUrl.isEmpty()) return;
    if (auto *badge = static_cast<WizardGuildIconBadge *>(_iconPreviewBadge)) {
        auto it = std::find_if(_templates.begin(), _templates.end(),
                               [&](const auto &t) { return t.key == _selectedTemplateKey; });
        const QColor bg = (it != _templates.end())
            ? ChannelUi::parseHexColor(it->iconColor, ChannelUi::resolvePalette().lime)
            : ChannelUi::resolvePalette().lime;
        const QString txt = _guildNameEdit ? _guildNameEdit->text().trimmed().left(1).toUpper() : QString();
        badge->setPreview(QImage(), txt, bg);
    }
}

void CreateGuildWizardDialog::submitCreateGuild() {
    if (!_guildCatalog) return;
    const QString name = _guildNameEdit->text().trimmed();
    if (name.isEmpty()) {
        _createErrorLabel->setText(QCoreApplication::translate("MeetingUI", "Please enter a server name."));
        return;
    }

    auto it = std::find_if(_templates.begin(), _templates.end(),
                           [&](const auto &t) { return t.key == _selectedTemplateKey; });
    OpenMeeting::CreateGuildRequest req;
    req.name = name;
    req.templateKey = _selectedTemplateKey;
    req.regionTag = _regionTagEdit->text().trimmed();
    if (it != _templates.end()) {
        req.iconColor = it->iconColor;
    }
    req.iconText = name.left(1).toUpper();
    if (!_uploadedIconUrl.isEmpty()) {
        req.iconUrl = _uploadedIconUrl;
    }

    _confirmCreateBtn->setEnabled(false);
    _createErrorLabel->clear();

    QPointer<CreateGuildWizardDialog> self(this);
    _guildCatalog->createGuild(
        req,
        [self](bool ok, const OpenMeeting::GuildSnapshot &created, const OpenMeeting::HttpError &err) {
            if (!self) return;
            self->_confirmCreateBtn->setEnabled(true);
            if (!ok || created.guildId.isEmpty()) {
                self->_createErrorLabel->setText(
                    err.message.isEmpty()
                        ? QCoreApplication::translate("MeetingUI", "Failed to create server. Please try again later.")
                        : err.message);
                return;
            }
            emit self->guildCreatedOrJoined(created.guildId);
            self->accept();
        });
}

void CreateGuildWizardDialog::submitJoinByInvite() {
    if (!_guildCatalog) return;
    QString raw = _inviteCodeEdit->text().trimmed();
    if (raw.isEmpty()) {
        _joinErrorLabel->setText(QCoreApplication::translate("MeetingUI", "Please enter an invite code or server ID."));
        return;
    }
    const int slashIdx = raw.lastIndexOf(QLatin1Char('/'));
    if (slashIdx >= 0 && slashIdx + 1 < raw.size()) {
        raw = raw.mid(slashIdx + 1).trimmed();
    }

    _confirmJoinBtn->setEnabled(false);
    _joinErrorLabel->clear();

    QPointer<CreateGuildWizardDialog> self(this);
    _guildCatalog->joinGuildByInvite(
        raw,
        [self](bool ok, const OpenMeeting::GuildSnapshot &joined, const OpenMeeting::HttpError &err) {
            if (!self) return;
            self->_confirmJoinBtn->setEnabled(true);
            if (!ok || joined.guildId.isEmpty()) {
                self->_joinErrorLabel->setText(
                    err.message.isEmpty()
                        ? QCoreApplication::translate("MeetingUI", "Invite code is invalid or expired.")
                        : err.message);
                return;
            }
            emit self->guildCreatedOrJoined(joined.guildId);
            self->accept();
        });
}

} // namespace MeetingUI
