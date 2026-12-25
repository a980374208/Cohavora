// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/effects/video_effects_panel_widget.h"
#include "src/ui/whiteboard/accessible_combo_box.h"

#include "src/plugin/plugin_host.h"
#include "src/plugin/plugin_safe_mode.h"
#include "src/ui/app_icons.h"
#include "src/ui/effects/plugin_catalog_delegate.h"
#include "src/ui/effects/virtual_bg_item_delegate.h"
#include "src/ui/style/design_tokens.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QFileInfo>
#include <QtCore/QPointer>
#include <QtCore/QScopedValueRollback>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QFrame>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QSlider>
#include <QtWidgets/QStackedWidget>
#include <QtWidgets/QStyle>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <utility>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

constexpr int kSliderScale = 100;

QFrame *makeCardFrame(QWidget *parent) {
    auto *card = new QFrame(parent);
    card->setObjectName(QStringLiteral("settingsCard"));
    card->setFrameShape(QFrame::StyledPanel);
    Style::setSurfaceRole(*card, Style::SurfaceRole::Card);
    return card;
}

} // namespace

VideoEffectsPanelWidget::VideoEffectsPanelWidget(QWidget *parent)
    : QWidget(parent) {
    _tone = Theme::effectiveTheme() == Theme::Theme::Dark
        ? Theme::Tone::Dark
        : Theme::Tone::Light;

    if (auto *app = QCoreApplication::instance()) {
        connect(app, &QCoreApplication::aboutToQuit, this, &VideoEffectsPanelWidget::clearCachedIcons);
    }

    buildUi();
    retranslateUi();
    syncControlsFromConfig();
    applyToneStyles();

    Theme::observeChanges(*this, [this]() {
        const auto nextTone = Theme::effectiveTheme() == Theme::Theme::Dark
            ? Theme::Tone::Dark
            : Theme::Tone::Light;
        setTone(nextTone);
    });
}

VideoEffectsPanelWidget::~VideoEffectsPanelWidget() {
    clearCachedIcons();
}

void VideoEffectsPanelWidget::buildUi() {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(10);

    // Segmented section bar
    auto *tabRow = new QHBoxLayout();
    tabRow->setContentsMargins(0, 0, 0, 0);
    tabRow->setSpacing(6);

    for (std::size_t i = 0; i < _tabButtons.size(); ++i) {
        auto *btn = new QPushButton(this);
        btn->setCheckable(true);
        btn->setObjectName(QStringLiteral("settingsThemeSwatch"));
        btn->setMinimumHeight(32);
        btn->setIconSize(QSize(15, 15));
        Style::setControlRole(*btn, Style::ControlRole::SegmentedTab);
        Style::setTypographyRole(*btn, Style::TypographyRole::BodyMedium);
        _tabButtons[i] = btn;
        tabRow->addWidget(btn, 1);
        connect(btn, &QPushButton::clicked, this, [this, i]() {
            setCurrentSection(static_cast<SectionTab>(i));
        });
    }
    root->addLayout(tabRow);

    _pages = new QStackedWidget(this);
    _pages->setAutoFillBackground(false);
    Style::setSurfaceRole(*_pages, Style::SurfaceRole::ContentTransparent);
    _pages->addWidget(buildBackgroundPage());
    _pages->addWidget(buildBeautyReshapePage());
    _pages->addWidget(buildAudioPluginsPage());
    root->addWidget(_pages, 1);

    setCurrentSection(SectionTab::Background);
}

QWidget *VideoEffectsPanelWidget::buildBackgroundPage() {
    auto *page = new QWidget(this);
    page->setAutoFillBackground(false);
    Style::setSurfaceRole(*page, Style::SurfaceRole::ContentTransparent);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    auto *card = makeCardFrame(page);
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(12, 12, 12, 12);
    cardLayout->setSpacing(10);

    _bgModel = new VirtualBgListModel(this);
    _bgDelegate = new VirtualBgItemDelegate(this);

    _bgListView = new QListView(card);
    _bgListView->setObjectName(QStringLiteral("bgListView"));
    _bgListView->setModel(_bgModel);
    _bgListView->setItemDelegate(_bgDelegate);
    _bgListView->setViewMode(QListView::IconMode);
    _bgListView->setFlow(QListView::LeftToRight);
    _bgListView->setWrapping(true);
    _bgListView->setResizeMode(QListView::Adjust);
    _bgListView->setMovement(QListView::Static);
    _bgListView->setUniformItemSizes(true);
    _bgListView->setSpacing(6);
    _bgListView->setSelectionMode(QAbstractItemView::SingleSelection);
    _bgListView->setMouseTracking(true);
    _bgListView->setFrameShape(QFrame::NoFrame);
    _bgListView->setMinimumHeight(180);
    _bgListView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_bgListView, Style::SurfaceRole::ContentTransparent);
    if (auto *vp = _bgListView->viewport()) {
        vp->setAutoFillBackground(false);
        Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
    }
    cardLayout->addWidget(_bgListView, 1);

    connect(_bgModel, &VirtualBgListModel::selectionChanged, this, &VideoEffectsPanelWidget::onBgItemSelected);
    connect(_bgDelegate, &VirtualBgItemDelegate::customImagePickerRequested, this, &VideoEffectsPanelWidget::handleCustomImagePickerTrigger);
    connect(_bgDelegate, &VirtualBgItemDelegate::removeCustomImageRequested, this, [this](const QString &itemId) {
        if (_bgModel) {
            _bgModel->removeCustomImageById(itemId);
        }
    });

    auto *btnRow = new QHBoxLayout();
    btnRow->setContentsMargins(0, 0, 0, 0);
    btnRow->setSpacing(8);

    _addBgButton = new QPushButton(card);
    _addBgButton->setObjectName(QStringLiteral("secondaryButton"));
    Style::setControlRole(*_addBgButton, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_addBgButton, Style::SizeVariant::Compact);
    Style::setTypographyRole(*_addBgButton, Style::TypographyRole::Caption);
    connect(_addBgButton, &QPushButton::clicked, this, &VideoEffectsPanelWidget::handleCustomImagePickerTrigger);

    _removeBgButton = new QPushButton(card);
    _removeBgButton->setObjectName(QStringLiteral("secondaryButton"));
    Style::setControlRole(*_removeBgButton, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_removeBgButton, Style::SizeVariant::Compact);
    Style::setTypographyRole(*_removeBgButton, Style::TypographyRole::Caption);
    _removeBgButton->setEnabled(false);
    connect(_removeBgButton, &QPushButton::clicked, this, [this]() {
        if (const auto *sel = _bgModel ? _bgModel->selectedItem() : nullptr) {
            if (sel->isCustom) {
                _bgModel->removeCustomImageById(sel->id);
            }
        }
    });

    btnRow->addWidget(_addBgButton);
    btnRow->addWidget(_removeBgButton);
    btnRow->addStretch(1);
    cardLayout->addLayout(btnRow);

    _blurStrengthRow = createSliderRow(
        card,
        QString(),
        0.0f,
        1.0f,
        false,
        [this](float val) {
            if (_updatingUi) {
                return;
            }
            _config.virtual_background.blur_strength = val;
            emitConfigUpdated();
        });
    _edgeFeatherRow = createSliderRow(
        card,
        QString(),
        0.0f,
        1.0f,
        false,
        [this](float val) {
            if (_updatingUi) {
                return;
            }
            _config.virtual_background.edge_feather = val;
            emitConfigUpdated();
        });

    cardLayout->addWidget(_blurStrengthRow.slider->parentWidget());
    cardLayout->addWidget(_edgeFeatherRow.slider->parentWidget());

    _bgHintLabel = new QLabel(card);
    Style::setTypographyRole(*_bgHintLabel, Style::TypographyRole::Caption);
    Style::setSemanticState(*_bgHintLabel, Style::SemanticState::Muted);
    _bgHintLabel->setWordWrap(true);
    cardLayout->addWidget(_bgHintLabel);

    layout->addWidget(card, 1);
    return page;
}

QWidget *VideoEffectsPanelWidget::buildBeautyReshapePage() {
    _beautyScroll = new QScrollArea(this);
    _beautyScroll->setWidgetResizable(true);
    _beautyScroll->setFrameShape(QFrame::NoFrame);
    _beautyScroll->setObjectName(QStringLiteral("settingsScrollArea"));
    if (auto *vp = _beautyScroll->viewport()) {
        vp->setAutoFillBackground(false);
        Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
    }

    auto *container = new QWidget(_beautyScroll);
    container->setObjectName(QStringLiteral("settingsScrollContent"));
    container->setAutoFillBackground(false);
    Style::setSurfaceRole(*container, Style::SurfaceRole::ContentTransparent);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, 0, 4, 0);
    layout->setSpacing(10);

    // Card 1: Skin Beauty
    _beautyCard = makeCardFrame(container);
    auto *bLayout = new QVBoxLayout(_beautyCard);
    bLayout->setContentsMargins(12, 12, 12, 12);
    bLayout->setSpacing(8);

    auto *bHeader = new QHBoxLayout();
    _beautyCardTitle = new QLabel(_beautyCard);
    _beautyCardTitle->setObjectName(QStringLiteral("settingsCardTitle"));
    Style::setTypographyRole(*_beautyCardTitle, Style::TypographyRole::BodyMedium);
    _resetBeautyButton = new QPushButton(_beautyCard);
    _resetBeautyButton->setObjectName(QStringLiteral("secondaryButton"));
    Style::setControlRole(*_resetBeautyButton, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_resetBeautyButton, Style::SizeVariant::Compact);
    Style::setTypographyRole(*_resetBeautyButton, Style::TypographyRole::Caption);
    connect(_resetBeautyButton, &QPushButton::clicked, this, &VideoEffectsPanelWidget::resetBeauty);
    bHeader->addWidget(_beautyCardTitle, 1);
    bHeader->addWidget(_resetBeautyButton);
    bLayout->addLayout(bHeader);

    _beautyEnabledCheck = new QCheckBox(_beautyCard);
    Style::setTypographyRole(*_beautyEnabledCheck, Style::TypographyRole::Caption);
    connect(_beautyEnabledCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (_updatingUi) {
            return;
        }
        _config.beauty.enabled = checked;
        emitConfigUpdated();
    });
    bLayout->addWidget(_beautyEnabledCheck);

    auto *lutPresetRow = new QHBoxLayout();
    lutPresetRow->setContentsMargins(0, 0, 0, 0);
    lutPresetRow->setSpacing(8);
    _lutPresetLabel = new QLabel(_beautyCard);
    Style::setTypographyRole(*_lutPresetLabel, Style::TypographyRole::Caption);
    _lutPresetCombo = createAccessibleComboBox(_beautyCard);
    _lutPresetLabel->setBuddy(_lutPresetCombo);
    _lutPresetCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Filter Preset"));
    _lutPresetCombo->addItem(QString(), QString());
    _lutPresetCombo->addItem(QString(), QStringLiteral("natural"));
    _lutPresetCombo->addItem(QString(), QStringLiteral("clear"));
    _lutPresetCombo->addItem(QString(), QStringLiteral("warm"));
    connect(_lutPresetCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (_updatingUi || idx < 0) {
            return;
        }
        const QString presetId = _lutPresetCombo->itemData(idx).toString();
        _config.beauty.lut_id = presetId.toStdString();
        if (_lutStrengthRow.slider) {
            _lutStrengthRow.slider->setEnabled(!presetId.isEmpty());
        }
        if (!presetId.isEmpty()) {
            if (_config.beauty.lut_strength <= 1e-4f) {
                _config.beauty.lut_strength = 0.65f;
                QScopedValueRollback<bool> guard(_updatingUi, true);
                setSliderRowValue(_lutStrengthRow, _config.beauty.lut_strength);
            }
            if (!_config.beauty.enabled) {
                _config.beauty.enabled = true;
                if (_beautyEnabledCheck) {
                    QScopedValueRollback<bool> guard(_updatingUi, true);
                    _beautyEnabledCheck->setChecked(true);
                }
            }
        } else if (_config.beauty.lut_strength > 1e-4f) {
            _config.beauty.lut_strength = 0.0f;
            QScopedValueRollback<bool> guard(_updatingUi, true);
            setSliderRowValue(_lutStrengthRow, 0.0f);
        }
        emitConfigUpdated();
    });
    lutPresetRow->addWidget(_lutPresetLabel);
    lutPresetRow->addWidget(_lutPresetCombo, 1);
    bLayout->addLayout(lutPresetRow);

    const auto autoEnableBeautyIfNeeded = [this](float v) {
        if (v > 1e-4f && !_config.beauty.enabled) {
            _config.beauty.enabled = true;
            if (_beautyEnabledCheck) {
                QScopedValueRollback<bool> guard(_updatingUi, true);
                _beautyEnabledCheck->setChecked(true);
            }
        }
    };
    _smoothRow = createSliderRow(_beautyCard, QString(), 0.0f, 1.0f, false, [this, autoEnableBeautyIfNeeded](float v) {
        if (_updatingUi) return;
        _config.beauty.smooth = v;
        autoEnableBeautyIfNeeded(v);
        emitConfigUpdated();
    });
    _whitenRow = createSliderRow(_beautyCard, QString(), 0.0f, 1.0f, false, [this, autoEnableBeautyIfNeeded](float v) {
        if (_updatingUi) return;
        _config.beauty.whiten = v;
        autoEnableBeautyIfNeeded(v);
        emitConfigUpdated();
    });
    _rosinessRow = createSliderRow(_beautyCard, QString(), 0.0f, 1.0f, false, [this, autoEnableBeautyIfNeeded](float v) {
        if (_updatingUi) return;
        _config.beauty.rosiness = v;
        autoEnableBeautyIfNeeded(v);
        emitConfigUpdated();
    });
    _sharpenRow = createSliderRow(_beautyCard, QString(), 0.0f, 1.0f, false, [this, autoEnableBeautyIfNeeded](float v) {
        if (_updatingUi) return;
        _config.beauty.sharpen = v;
        autoEnableBeautyIfNeeded(v);
        emitConfigUpdated();
    });
    _lutStrengthRow = createSliderRow(_beautyCard, QString(), 0.0f, 1.0f, false, [this, autoEnableBeautyIfNeeded](float v) {
        if (_updatingUi) return;
        _config.beauty.lut_strength = v;
        autoEnableBeautyIfNeeded(v);
        emitConfigUpdated();
    });
    _backlightRow = createSliderRow(_beautyCard, QString(), 0.0f, 1.0f, false, [this, autoEnableBeautyIfNeeded](float v) {
        if (_updatingUi) return;
        _config.beauty.backlight = v;
        autoEnableBeautyIfNeeded(v);
        emitConfigUpdated();
    });
    _underEyeRow = createSliderRow(_beautyCard, QString(), 0.0f, 1.0f, false, [this, autoEnableBeautyIfNeeded](float v) {
        if (_updatingUi) return;
        _config.beauty.under_eye = v;
        autoEnableBeautyIfNeeded(v);
        emitConfigUpdated();
    });

    _fineRetouchLabel = new QLabel(_beautyCard);
    Style::setTypographyRole(*_fineRetouchLabel, Style::TypographyRole::Caption);
    Style::setSemanticState(*_fineRetouchLabel, Style::SemanticState::Muted);

    _teethWhitenRow = createSliderRow(_beautyCard, QString(), 0.0f, 1.0f, false, [this, autoEnableBeautyIfNeeded](float v) {
        if (_updatingUi) return;
        _config.beauty.teeth_whiten = v;
        autoEnableBeautyIfNeeded(v);
        emitConfigUpdated();
    });
    _eyeBrightenRow = createSliderRow(_beautyCard, QString(), 0.0f, 1.0f, false, [this, autoEnableBeautyIfNeeded](float v) {
        if (_updatingUi) return;
        _config.beauty.eye_brighten = v;
        autoEnableBeautyIfNeeded(v);
        emitConfigUpdated();
    });
    _nasolabialRow = createSliderRow(_beautyCard, QString(), 0.0f, 1.0f, false, [this, autoEnableBeautyIfNeeded](float v) {
        if (_updatingUi) return;
        _config.beauty.nasolabial = v;
        autoEnableBeautyIfNeeded(v);
        emitConfigUpdated();
    });

    _videoDiagLabel = new QLabel(_beautyCard);
    Style::setTypographyRole(*_videoDiagLabel, Style::TypographyRole::Caption);
    Style::setSemanticState(*_videoDiagLabel, Style::SemanticState::Muted);
    _videoDiagLabel->setWordWrap(true);
    _videoDiagLabel->hide();

    bLayout->addWidget(_smoothRow.slider->parentWidget());
    bLayout->addWidget(_whitenRow.slider->parentWidget());
    bLayout->addWidget(_rosinessRow.slider->parentWidget());
    bLayout->addWidget(_sharpenRow.slider->parentWidget());
    bLayout->addWidget(_lutStrengthRow.slider->parentWidget());
    bLayout->addWidget(_backlightRow.slider->parentWidget());
    bLayout->addWidget(_underEyeRow.slider->parentWidget());
    bLayout->addWidget(_fineRetouchLabel);
    bLayout->addWidget(_teethWhitenRow.slider->parentWidget());
    bLayout->addWidget(_eyeBrightenRow.slider->parentWidget());
    bLayout->addWidget(_nasolabialRow.slider->parentWidget());
    bLayout->addWidget(_videoDiagLabel);
    layout->addWidget(_beautyCard);

    // Card 2: 8-Dim Facial Reshape
    _reshapeCard = makeCardFrame(container);
    auto *rLayout = new QVBoxLayout(_reshapeCard);
    rLayout->setContentsMargins(12, 12, 12, 12);
    rLayout->setSpacing(8);

    auto *rHeader = new QHBoxLayout();
    _reshapeCardTitle = new QLabel(_reshapeCard);
    _reshapeCardTitle->setObjectName(QStringLiteral("settingsCardTitle"));
    Style::setTypographyRole(*_reshapeCardTitle, Style::TypographyRole::BodyMedium);
    _resetReshapeButton = new QPushButton(_reshapeCard);
    _resetReshapeButton->setObjectName(QStringLiteral("secondaryButton"));
    Style::setControlRole(*_resetReshapeButton, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_resetReshapeButton, Style::SizeVariant::Compact);
    Style::setTypographyRole(*_resetReshapeButton, Style::TypographyRole::Caption);
    connect(_resetReshapeButton, &QPushButton::clicked, this, &VideoEffectsPanelWidget::resetReshape);
    rHeader->addWidget(_reshapeCardTitle, 1);
    rHeader->addWidget(_resetReshapeButton);
    rLayout->addLayout(rHeader);

    auto *rModeRow = new QHBoxLayout();
    _reshapeEnabledCheck = new QCheckBox(_reshapeCard);
    Style::setTypographyRole(*_reshapeEnabledCheck, Style::TypographyRole::Caption);
    connect(_reshapeEnabledCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (_updatingUi) return;
        _config.reshape.enabled = checked;
        emitConfigUpdated();
    });

    _maxFacesLabel = new QLabel(_reshapeCard);
    Style::setTypographyRole(*_maxFacesLabel, Style::TypographyRole::Caption);
    _maxFacesCombo = createAccessibleComboBox(_reshapeCard);
    _maxFacesCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Face Target"));
    _maxFacesCombo->addItem(QString(), 1);
    _maxFacesCombo->addItem(QString(), 2);
    connect(_maxFacesCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (_updatingUi || idx < 0) return;
        _config.reshape.max_faces = static_cast<uint32_t>(_maxFacesCombo->itemData(idx).toInt());
        emitConfigUpdated();
    });

    rModeRow->addWidget(_reshapeEnabledCheck, 1);
    rModeRow->addWidget(_maxFacesLabel);
    rModeRow->addWidget(_maxFacesCombo);
    rLayout->addLayout(rModeRow);

    const auto autoEnableReshapeIfNeeded = [this](float v) {
        if (std::fabs(v) > 1e-4f && !_config.reshape.enabled) {
            _config.reshape.enabled = true;
            if (_reshapeEnabledCheck) {
                QScopedValueRollback<bool> guard(_updatingUi, true);
                _reshapeEnabledCheck->setChecked(true);
            }
        }
    };
    _slimFaceRow = createSliderRow(_reshapeCard, QString(), 0.0f, 1.0f, false, [this, autoEnableReshapeIfNeeded](float v) {
        if (_updatingUi) return;
        _config.reshape.params.slim_face = v;
        autoEnableReshapeIfNeeded(v);
        emitConfigUpdated();
    });
    _jawSlimRow = createSliderRow(_reshapeCard, QString(), 0.0f, 1.0f, false, [this, autoEnableReshapeIfNeeded](float v) {
        if (_updatingUi) return;
        _config.reshape.params.jaw_slim = v;
        autoEnableReshapeIfNeeded(v);
        emitConfigUpdated();
    });
    _chinLengthRow = createSliderRow(_reshapeCard, QString(), -1.0f, 1.0f, true, [this, autoEnableReshapeIfNeeded](float v) {
        if (_updatingUi) return;
        _config.reshape.params.chin_length = v;
        autoEnableReshapeIfNeeded(v);
        emitConfigUpdated();
    });
    _eyeEnlargeRow = createSliderRow(_reshapeCard, QString(), 0.0f, 1.0f, false, [this, autoEnableReshapeIfNeeded](float v) {
        if (_updatingUi) return;
        _config.reshape.params.eye_enlarge = v;
        autoEnableReshapeIfNeeded(v);
        emitConfigUpdated();
    });
    _noseSlimRow = createSliderRow(_reshapeCard, QString(), 0.0f, 1.0f, false, [this, autoEnableReshapeIfNeeded](float v) {
        if (_updatingUi) return;
        _config.reshape.params.nose_slim = v;
        autoEnableReshapeIfNeeded(v);
        emitConfigUpdated();
    });
    _mouthWidthRow = createSliderRow(_reshapeCard, QString(), -1.0f, 1.0f, true, [this, autoEnableReshapeIfNeeded](float v) {
        if (_updatingUi) return;
        _config.reshape.params.mouth_width = v;
        autoEnableReshapeIfNeeded(v);
        emitConfigUpdated();
    });
    _foreheadRow = createSliderRow(_reshapeCard, QString(), -1.0f, 1.0f, true, [this, autoEnableReshapeIfNeeded](float v) {
        if (_updatingUi) return;
        _config.reshape.params.forehead = v;
        autoEnableReshapeIfNeeded(v);
        emitConfigUpdated();
    });
    _browLiftRow = createSliderRow(_reshapeCard, QString(), -1.0f, 1.0f, true, [this, autoEnableReshapeIfNeeded](float v) {
        if (_updatingUi) return;
        _config.reshape.params.brow_lift = v;
        autoEnableReshapeIfNeeded(v);
        emitConfigUpdated();
    });

    rLayout->addWidget(_slimFaceRow.slider->parentWidget());
    rLayout->addWidget(_jawSlimRow.slider->parentWidget());
    rLayout->addWidget(_chinLengthRow.slider->parentWidget());
    rLayout->addWidget(_eyeEnlargeRow.slider->parentWidget());
    rLayout->addWidget(_noseSlimRow.slider->parentWidget());
    rLayout->addWidget(_mouthWidthRow.slider->parentWidget());
    rLayout->addWidget(_foreheadRow.slider->parentWidget());
    rLayout->addWidget(_browLiftRow.slider->parentWidget());
    layout->addWidget(_reshapeCard);

    _resetAllButton = new QPushButton(container);
    _resetAllButton->setObjectName(QStringLiteral("secondaryButton"));
    Style::setControlRole(*_resetAllButton, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_resetAllButton, Style::SizeVariant::Compact);
    Style::setTypographyRole(*_resetAllButton, Style::TypographyRole::Caption);
    connect(_resetAllButton, &QPushButton::clicked, this, &VideoEffectsPanelWidget::resetAllEffects);
    layout->addWidget(_resetAllButton);
    layout->addStretch(1);

    _beautyScroll->setWidget(container);
    container->setAutoFillBackground(false);
    if (auto *vp = _beautyScroll->viewport()) {
        vp->setAutoFillBackground(false);
    }
    return _beautyScroll;
}

QWidget *VideoEffectsPanelWidget::buildAudioPluginsPage() {
    _pluginsScroll = new QScrollArea(this);
    _pluginsScroll->setWidgetResizable(true);
    _pluginsScroll->setFrameShape(QFrame::NoFrame);
    _pluginsScroll->setObjectName(QStringLiteral("settingsScrollArea"));
    if (auto *vp = _pluginsScroll->viewport()) {
        vp->setAutoFillBackground(false);
        Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
    }

    auto *container = new QWidget(_pluginsScroll);
    container->setObjectName(QStringLiteral("settingsScrollContent"));
    container->setAutoFillBackground(false);
    Style::setSurfaceRole(*container, Style::SurfaceRole::ContentTransparent);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, 0, 4, 0);
    layout->setSpacing(10);

    // Card 1: AI Audio Denoise Mode
    _audioCard = makeCardFrame(container);
    auto *aLayout = new QVBoxLayout(_audioCard);
    aLayout->setContentsMargins(12, 12, 12, 12);
    aLayout->setSpacing(8);

    _audioCardTitle = new QLabel(_audioCard);
    _audioCardTitle->setObjectName(QStringLiteral("settingsCardTitle"));
    Style::setTypographyRole(*_audioCardTitle, Style::TypographyRole::BodyMedium);
    aLayout->addWidget(_audioCardTitle);

    auto *aModeRow = new QHBoxLayout();
    _audioModeLabel = new QLabel(_audioCard);
    Style::setTypographyRole(*_audioModeLabel, Style::TypographyRole::Caption);
    _audioModeCombo = createAccessibleComboBox(_audioCard);
    _audioModeCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Denoise Engine"));
    _audioModeCombo->addItem(QString(), static_cast<int>(AudioDenoiseUiMode::Off));
    _audioModeCombo->addItem(QString(), static_cast<int>(AudioDenoiseUiMode::Rnnoise));
    _audioModeCombo->addItem(QString(), static_cast<int>(AudioDenoiseUiMode::Gtcrn));
    _audioModeCombo->addItem(QString(), static_cast<int>(AudioDenoiseUiMode::Plugin));
    _audioModeCombo->setCurrentIndex(static_cast<int>(AudioDenoiseUiMode::Gtcrn));

    connect(_audioModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (_updatingUi || idx < 0) {
            return;
        }
        _audioMode = static_cast<AudioDenoiseUiMode>(_audioModeCombo->itemData(idx).toInt());
        emit audioDenoiseModeChanged(_audioMode, _audioPluginId);
    });

    aModeRow->addWidget(_audioModeLabel);
    aModeRow->addWidget(_audioModeCombo, 1);
    aLayout->addLayout(aModeRow);

    _audioDiagLabel = new QLabel(_audioCard);
    Style::setTypographyRole(*_audioDiagLabel, Style::TypographyRole::Caption);
    Style::setSemanticState(*_audioDiagLabel, Style::SemanticState::Muted);
    _audioDiagLabel->setWordWrap(true);
    _audioDiagLabel->hide();
    aLayout->addWidget(_audioDiagLabel);
    layout->addWidget(_audioCard);

    // Card 2: Plugin & .chvpack Catalog MVD
    _pluginCard = makeCardFrame(container);
    auto *pLayout = new QVBoxLayout(_pluginCard);
    pLayout->setContentsMargins(12, 12, 12, 12);
    pLayout->setSpacing(8);

    auto *pHeader = new QHBoxLayout();
    _pluginCardTitle = new QLabel(_pluginCard);
    _pluginCardTitle->setObjectName(QStringLiteral("settingsCardTitle"));
    Style::setTypographyRole(*_pluginCardTitle, Style::TypographyRole::BodyMedium);

    _e2eeBadgeLabel = new QLabel(_pluginCard);
    Style::setSurfaceRole(*_e2eeBadgeLabel, Style::SurfaceRole::Banner);
    Style::setSizeVariant(*_e2eeBadgeLabel, Style::SizeVariant::Compact);
    Style::setTypographyRole(*_e2eeBadgeLabel, Style::TypographyRole::Caption);
    _e2eeBadgeLabel->setContentsMargins(6, 2, 6, 2);

    _importPackButton = new QPushButton(_pluginCard);
    _importPackButton->setObjectName(QStringLiteral("secondaryButton"));
    _importPackButton->setIconSize(QSize(14, 14));
    Style::setControlRole(*_importPackButton, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_importPackButton, Style::SizeVariant::Compact);
    Style::setTypographyRole(*_importPackButton, Style::TypographyRole::Caption);
    connect(_importPackButton, &QPushButton::clicked, this, &VideoEffectsPanelWidget::handleImportChvpackTrigger);

    _refreshCatalogButton = new QPushButton(_pluginCard);
    _refreshCatalogButton->setObjectName(QStringLiteral("secondaryButton"));
    _refreshCatalogButton->setIconSize(QSize(14, 14));
    Style::setControlRole(*_refreshCatalogButton, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_refreshCatalogButton, Style::SizeVariant::Compact);
    Style::setTypographyRole(*_refreshCatalogButton, Style::TypographyRole::Caption);
    connect(_refreshCatalogButton, &QPushButton::clicked, this, [this]() {
        emit catalogRefreshRequested();
        syncCatalogFromPluginHost();
    });

    pHeader->addWidget(_pluginCardTitle, 1);
    pHeader->addWidget(_e2eeBadgeLabel);
    pHeader->addWidget(_importPackButton);
    pHeader->addWidget(_refreshCatalogButton);
    pLayout->addLayout(pHeader);

    _pluginModel = new PluginCatalogModel(this);
    _pluginDelegate = new PluginCatalogDelegate(this);

    _pluginListView = new QListView(_pluginCard);
    _pluginListView->setObjectName(QStringLiteral("pluginListView"));
    _pluginListView->setModel(_pluginModel);
    _pluginListView->setItemDelegate(_pluginDelegate);
    _pluginListView->setSelectionMode(QAbstractItemView::SingleSelection);
    _pluginListView->setMouseTracking(true);
    _pluginListView->setFrameShape(QFrame::NoFrame);
    _pluginListView->setMinimumHeight(148);
    _pluginListView->setAutoFillBackground(false);
    Style::setSurfaceRole(*_pluginListView, Style::SurfaceRole::ContentTransparent);
    if (auto *vp = _pluginListView->viewport()) {
        vp->setAutoFillBackground(false);
        Style::setSurfaceRole(*vp, Style::SurfaceRole::ContentTransparent);
    }
    pLayout->addWidget(_pluginListView);

    _pluginStatusLabel = new QLabel(_pluginCard);
    Style::setTypographyRole(*_pluginStatusLabel, Style::TypographyRole::Caption);
    Style::setSemanticState(*_pluginStatusLabel, Style::SemanticState::Warning);
    _pluginStatusLabel->setWordWrap(true);
    _pluginStatusLabel->hide();
    pLayout->addWidget(_pluginStatusLabel);

    connect(_pluginListView->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this]() {
        onPluginSelectionChanged();
    });
    connect(_pluginModel, &PluginCatalogModel::pluginActiveToggled, this, [this](const QString &pluginId, bool active) {
        if (isVisible()) {
            _pluginStatusLabel->hide();
        }
        emit pluginActivationRequested(pluginId, active);
        if (_bgModel) {
            const int row = _pluginModel->rowForPluginId(pluginId);
            const auto *item = _pluginModel->itemAt(row);
            const bool isVideoCap = item && (item->capabilitiesMask & COHAVORA_PLUGIN_CAP_VIDEO_EFFECT) != 0;
            if (isVideoCap) {
                if (active) {
                    _bgModel->setActivePluginEntry(pluginId, item->displayName, true);
                } else if (QString::fromStdString(_config.external_plugin.active_plugin_id) == pluginId) {
                    _bgModel->clearActivePluginEntry();
                }
            }
        }
    });
    connect(_pluginModel, &PluginCatalogModel::pluginToggleBlocked, this, [this](const QString &, const QString &reason) {
        if (!reason.isEmpty() && isVisible()) {
            _pluginStatusLabel->setText(reason);
            _pluginStatusLabel->show();
        }
    });

    layout->addWidget(_pluginCard);

    // Card 3: JSON Schema Dynamic Parameter Form
    _schemaCard = makeCardFrame(container);
    auto *sLayout = new QVBoxLayout(_schemaCard);
    sLayout->setContentsMargins(12, 12, 12, 12);
    sLayout->setSpacing(8);

    _schemaCardTitle = new QLabel(_schemaCard);
    _schemaCardTitle->setObjectName(QStringLiteral("settingsCardTitle"));
    Style::setTypographyRole(*_schemaCardTitle, Style::TypographyRole::BodyMedium);
    sLayout->addWidget(_schemaCardTitle);

    _schemaForm = new EffectsSchemaFormWidget(_schemaCard);
    sLayout->addWidget(_schemaForm);

    connect(_schemaForm, &EffectsSchemaFormWidget::valuesChanged, this, [this](const QString &valuesJson) {
        if (_updatingUi || _selectedSchemaPluginId.isEmpty()) {
            return;
        }
        emit pluginParamsChanged(_selectedSchemaPluginId, valuesJson);
        if (_selectedSchemaPluginId == QLatin1String("builtin.video_effect")) {
            if (setConfigJson(valuesJson)) {
                emitConfigUpdated();
            }
        } else if (_selectedSchemaPluginId == QString::fromStdString(_config.external_plugin.active_plugin_id)) {
            _config.external_plugin.plugin_params_json = valuesJson.toStdString();
            emitConfigUpdated();
        }
    });

    layout->addWidget(_schemaCard);
    layout->addStretch(1);

    _pluginsScroll->setWidget(container);
    container->setAutoFillBackground(false);
    if (auto *vp = _pluginsScroll->viewport()) {
        vp->setAutoFillBackground(false);
    }
    return _pluginsScroll;
}

VideoEffectsPanelWidget::SliderRow VideoEffectsPanelWidget::createSliderRow(
    QWidget *parent,
    const QString &label,
    float minVal,
    float maxVal,
    bool signedRange,
    const std::function<void(float)> &onChanged) {
    auto *rowWidget = new QWidget(parent);
    auto *vLayout = new QVBoxLayout(rowWidget);
    vLayout->setContentsMargins(0, 0, 0, 0);
    vLayout->setSpacing(3);

    auto *top = new QHBoxLayout();
    top->setContentsMargins(0, 0, 0, 0);

    auto *titleLbl = new QLabel(label, rowWidget);
    Style::setTypographyRole(*titleLbl, Style::TypographyRole::Caption);

    auto *valLbl = new QLabel(rowWidget);
    Style::setTypographyRole(*valLbl, Style::TypographyRole::Caption);
    valLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    top->addWidget(titleLbl, 1);
    top->addWidget(valLbl);
    vLayout->addLayout(top);

    auto *slider = new QSlider(Qt::Horizontal, rowWidget);
    slider->setRange(
        signedRange ? -kSliderScale : static_cast<int>(std::lround(minVal * kSliderScale)),
        static_cast<int>(std::lround(maxVal * kSliderScale)));
    titleLbl->setBuddy(slider);
    if (!label.isEmpty()) {
        slider->setAccessibleName(label);
    }
    vLayout->addWidget(slider);

    SliderRow row{titleLbl, valLbl, slider, minVal, maxVal, signedRange};

    connect(slider, &QSlider::valueChanged, this, [valLbl, minVal, maxVal, onChanged](int raw) {
        const float val = std::clamp(static_cast<float>(raw) / static_cast<float>(kSliderScale), minVal, maxVal);
        const int pct = static_cast<int>(std::lround(val * 100.0f));
        valLbl->setText(QString::number(pct) + QLatin1Char('%'));
        if (onChanged) {
            onChanged(val);
        }
    });

    return row;
}

void VideoEffectsPanelWidget::setSliderRowValue(const SliderRow &row, float value) {
    if (!row.slider || !row.valueLabel) {
        return;
    }
    const float clamped = std::clamp(value, row.minValue, row.maxValue);
    const int raw = static_cast<int>(std::lround(clamped * static_cast<float>(kSliderScale)));
    row.slider->setValue(raw);
    const int pct = static_cast<int>(std::lround(clamped * 100.0f));
    row.valueLabel->setText(QString::number(pct) + QLatin1Char('%'));
}

void VideoEffectsPanelWidget::setConfig(const cohavora::plugin::VideoEffectConfig &config) {
    _config = config;
    _config.ClampAndNormalize();
    syncControlsFromConfig();
}

bool VideoEffectsPanelWidget::setConfigJson(const QString &json) {
    cohavora::plugin::VideoEffectController tmp;
    tmp.SetConfig(_config);
    if (!tmp.SetConfigJson(json.toStdString())) {
        return false;
    }
    setConfig(tmp.GetConfig());
    return true;
}

QString VideoEffectsPanelWidget::configJson() const {
    cohavora::plugin::VideoEffectController tmp;
    tmp.SetConfig(_config);
    return QString::fromStdString(tmp.GetConfigJson());
}

void VideoEffectsPanelWidget::bindVideoEffectController(cohavora::plugin::VideoEffectController *controller) {
    _controller = controller;
    if (_controller) {
        setConfig(_controller->GetConfig());
    }
}

void VideoEffectsPanelWidget::setConfigChangeCallback(ConfigJsonCallback callback) {
    _configCallback = std::move(callback);
}

void VideoEffectsPanelWidget::setSchemaProvider(SchemaProviderFn provider) {
    _schemaProvider = std::move(provider);
}

void VideoEffectsPanelWidget::setPresetVirtualBackgrounds(const std::vector<VirtualBgItem> &presets) {
    if (_bgModel) {
        _bgModel->resetWithDefaults(presets);
        syncControlsFromConfig();
    }
}

void VideoEffectsPanelWidget::addCustomVirtualBackground(const QString &filePath, const QString &title) {
    if (!_bgModel) {
        return;
    }
    const int row = _bgModel->upsertCustomImage(filePath, title);
    if (row >= 0) {
        _bgModel->selectRow(row);
    }
}

livekit::NoiseSuppressionMode VideoEffectsPanelWidget::ResolveNoiseSuppressionMode(
    AudioDenoiseUiMode mode,
    const QString &pluginId) noexcept {
    switch (mode) {
    case AudioDenoiseUiMode::Off:
        return livekit::NoiseSuppressionMode::Off;
    case AudioDenoiseUiMode::Rnnoise:
        return pluginId.trimmed().isEmpty()
            ? livekit::NoiseSuppressionMode::Standard
            : livekit::NoiseSuppressionMode::AiEnhanced;
    case AudioDenoiseUiMode::Gtcrn:
    case AudioDenoiseUiMode::Plugin:
        return livekit::NoiseSuppressionMode::AiEnhanced;
    }
    return livekit::NoiseSuppressionMode::AiEnhanced;
}

VideoEffectsPanelWidget::AudioDenoiseUiMode VideoEffectsPanelWidget::ToAudioDenoiseUiMode(
    bool noiseSuppressionEnabled,
    livekit::NoiseSuppressionMode mode,
    const QString &pluginId) noexcept {
    if (!noiseSuppressionEnabled || mode == livekit::NoiseSuppressionMode::Off) {
        return AudioDenoiseUiMode::Off;
    }
    if (!pluginId.trimmed().isEmpty()) {
        return AudioDenoiseUiMode::Plugin;
    }
    return mode == livekit::NoiseSuppressionMode::Standard
        ? AudioDenoiseUiMode::Rnnoise
        : AudioDenoiseUiMode::Gtcrn;
}

void VideoEffectsPanelWidget::setAudioDenoiseMode(AudioDenoiseUiMode mode, const QString &pluginId) {
    _audioMode = mode;
    _audioPluginId = pluginId;
    if (_audioModeCombo) {
        QScopedValueRollback<bool> guard(_updatingUi, true);
        const int idx = _audioModeCombo->findData(static_cast<int>(mode));
        if (idx >= 0) {
            _audioModeCombo->setCurrentIndex(idx);
        }
    }
}

void VideoEffectsPanelWidget::setAudioDiagnosticsSummary(const QString &summary) {
    _pendingAudioDiagnostics = summary.trimmed();
    if (!_audioDiagLabel) {
        return;
    }
    if (!isVisible()) {
        _pendingUiSync = true;
        return;
    }
    if (_pendingAudioDiagnostics.isEmpty()) {
        _audioDiagLabel->hide();
    } else {
        _audioDiagLabel->setText(_pendingAudioDiagnostics);
        _audioDiagLabel->show();
    }
}

void VideoEffectsPanelWidget::setVideoDiagnosticsSummary(const QString &summary) {
    _pendingVideoDiagnostics = summary.trimmed();
    if (!_videoDiagLabel) {
        return;
    }
    if (!isVisible()) {
        _pendingUiSync = true;
        return;
    }
    if (_pendingVideoDiagnostics.isEmpty()) {
        _videoDiagLabel->hide();
    } else {
        _videoDiagLabel->setText(_pendingVideoDiagnostics);
        _videoDiagLabel->show();
    }
}

void VideoEffectsPanelWidget::setCatalogJson(
    const QString &catalogJson,
    bool globalSafeMode,
    const QStringList &quarantinedPluginIds) {
    _lastCatalogJson = catalogJson;
    _lastCatalogSafeMode = globalSafeMode;
    _lastCatalogQuarantinedIds = quarantinedPluginIds;
    if (!_pluginModel) {
        return;
    }
    _pluginModel->setExcludeAudioOnlyPlugins(!_audioSectionVisible);
    _pluginModel->loadFromCatalogJson(catalogJson, globalSafeMode, quarantinedPluginIds);
    if (_pluginListView && _pluginModel->rowCount() > 0 && !_pluginListView->currentIndex().isValid()) {
        _pluginListView->setCurrentIndex(_pluginModel->index(0, 0));
    }
    if (!_pluginListView || _pluginModel->rowCount() == 0 || !_pluginListView->currentIndex().isValid()) {
        onPluginSelectionChanged();
    }
}

void VideoEffectsPanelWidget::syncCatalogFromPluginHost() {
    auto &host = cohavora::plugin::PluginHost::Instance();
    host.RegisterBuiltinPlugins();
    const auto safeStatus = cohavora::plugin::PluginSafeMode::Instance().GetStatus();

    QStringList quarantined;
    for (const auto &entry : safeStatus.entries) {
        if (entry.quarantined) {
            quarantined.push_back(QString::fromStdString(entry.plugin_id));
        }
    }
    const QString json = QString::fromStdString(host.ListCatalogJson());
    setCatalogJson(json, safeStatus.safe_mode_active, quarantined);
}

void VideoEffectsPanelWidget::setSelectedPluginSchemaJson(
    const QString &pluginId,
    const QString &schemaJson,
    const QString &currentParamsJson) {
    _selectedSchemaPluginId = pluginId;
    if (_schemaForm) {
        _schemaForm->setSchemaJson(schemaJson, currentParamsJson);
    }
}

void VideoEffectsPanelWidget::setE2eeRequired(bool required) {
    _e2eeRequired = required;
    if (_pluginModel) {
        _pluginModel->setE2eeRequired(required);
    }
    if (!isVisible()) {
        _pendingUiSync = true;
        return;
    }
    if (_e2eeBadgeLabel) {
        _e2eeBadgeLabel->setText(required
            ? QCoreApplication::translate("MeetingUI", "E2EE Required")
            : QCoreApplication::translate("MeetingUI", "Standard Room"));
        Style::setSemanticState(*_e2eeBadgeLabel,
            required ? Style::SemanticState::Accent : Style::SemanticState::Muted);
        if (auto *s = _e2eeBadgeLabel->style()) {
            s->unpolish(_e2eeBadgeLabel);
            s->polish(_e2eeBadgeLabel);
        }
        _e2eeBadgeLabel->update();
    }
}

void VideoEffectsPanelWidget::setCurrentSection(SectionTab tab) {
    const int idx = std::clamp(static_cast<int>(tab), 0, 2);
    if (_pages) {
        _pages->setCurrentIndex(idx);
    }
    for (std::size_t i = 0; i < _tabButtons.size(); ++i) {
        if (_tabButtons[i]) {
            _tabButtons[i]->setChecked(static_cast<int>(i) == idx);
        }
    }
}

VideoEffectsPanelWidget::SectionTab VideoEffectsPanelWidget::currentSection() const {
    return static_cast<SectionTab>(_pages ? _pages->currentIndex() : 0);
}

void VideoEffectsPanelWidget::setAudioSectionVisible(bool visible) {
    if (_audioSectionVisible == visible) {
        return;
    }
    _audioSectionVisible = visible;
    if (_audioCard) {
        _audioCard->setVisible(visible);
    }
    if (_pluginModel) {
        _pluginModel->setExcludeAudioOnlyPlugins(!visible);
        if (!_lastCatalogJson.isEmpty()) {
            setCatalogJson(_lastCatalogJson, _lastCatalogSafeMode, _lastCatalogQuarantinedIds);
        }
    }
    onPluginSelectionChanged();
    retranslateUi();
}

void VideoEffectsPanelWidget::resetBeauty() {
    _config.beauty = cohavora::plugin::SkinBeautyConfig{};
    syncControlsFromConfig();
    emitConfigUpdated();
}

void VideoEffectsPanelWidget::resetReshape() {
    _config.reshape = cohavora::plugin::FaceReshapeConfig{};
    syncControlsFromConfig();
    emitConfigUpdated();
}

void VideoEffectsPanelWidget::resetAllEffects() {
    _config = cohavora::plugin::VideoEffectConfig{};
    syncControlsFromConfig();
    emitConfigUpdated();
}

void VideoEffectsPanelWidget::syncControlsFromConfig() {
    QScopedValueRollback<bool> guard(_updatingUi, true);

    if (_bgModel) {
        if (_config.external_plugin.active && !_config.external_plugin.active_plugin_id.empty()) {
            const QString pid = QString::fromStdString(_config.external_plugin.active_plugin_id);
            _bgModel->setActivePluginEntry(pid, pid, true);
        }
        VirtualBgItemKind bgKind = VirtualBgItemKind::Off;
        switch (_config.virtual_background.mode) {
            case cohavora::plugin::VirtualBackgroundMode::Off:
                bgKind = VirtualBgItemKind::Off;
                break;
            case cohavora::plugin::VirtualBackgroundMode::Blur:
                bgKind = VirtualBgItemKind::Blur;
                break;
            case cohavora::plugin::VirtualBackgroundMode::Image:
                bgKind = VirtualBgItemKind::Image;
                break;
            case cohavora::plugin::VirtualBackgroundMode::Plugin:
                bgKind = VirtualBgItemKind::Plugin;
                break;
        }
        _bgModel->selectByMode(
            bgKind,
            QString::fromStdString(_config.virtual_background.image_path),
            QString::fromStdString(_config.external_plugin.active_plugin_id));

        if (_removeBgButton) {
            const auto *sel = _bgModel->selectedItem();
            _removeBgButton->setEnabled(sel && sel->isCustom);
        }
    }

    setSliderRowValue(_blurStrengthRow, _config.virtual_background.blur_strength);
    setSliderRowValue(_edgeFeatherRow, _config.virtual_background.edge_feather);
    const bool isBlur = _config.virtual_background.mode == cohavora::plugin::VirtualBackgroundMode::Blur;
    const bool hasSeg = _config.RequiresPortraitSegmentation();
    if (_blurStrengthRow.slider) {
        _blurStrengthRow.slider->setEnabled(isBlur);
    }
    if (_edgeFeatherRow.slider) {
        _edgeFeatherRow.slider->setEnabled(hasSeg);
    }

    if (_beautyEnabledCheck) {
        _beautyEnabledCheck->setChecked(_config.beauty.enabled);
    }
    if (_lutPresetCombo) {
        const QString lutKey = QString::fromStdString(_config.beauty.lut_id).trimmed().toLower();
        const int idx = _lutPresetCombo->findData(lutKey);
        _lutPresetCombo->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    if (_lutStrengthRow.slider) {
        _lutStrengthRow.slider->setEnabled(!_config.beauty.lut_id.empty());
    }
    setSliderRowValue(_smoothRow, _config.beauty.smooth);
    setSliderRowValue(_whitenRow, _config.beauty.whiten);
    setSliderRowValue(_rosinessRow, _config.beauty.rosiness);
    setSliderRowValue(_sharpenRow, _config.beauty.sharpen);
    setSliderRowValue(_lutStrengthRow, _config.beauty.lut_strength);
    setSliderRowValue(_backlightRow, _config.beauty.backlight);
    setSliderRowValue(_underEyeRow, _config.beauty.under_eye);
    setSliderRowValue(_teethWhitenRow, _config.beauty.teeth_whiten);
    setSliderRowValue(_eyeBrightenRow, _config.beauty.eye_brighten);
    setSliderRowValue(_nasolabialRow, _config.beauty.nasolabial);

    if (_reshapeEnabledCheck) {
        _reshapeEnabledCheck->setChecked(_config.reshape.enabled);
    }
    if (_maxFacesCombo) {
        const int idx = _maxFacesCombo->findData(static_cast<int>(_config.reshape.max_faces));
        if (idx >= 0) {
            _maxFacesCombo->setCurrentIndex(idx);
        }
    }
    setSliderRowValue(_slimFaceRow, _config.reshape.params.slim_face);
    setSliderRowValue(_jawSlimRow, _config.reshape.params.jaw_slim);
    setSliderRowValue(_chinLengthRow, _config.reshape.params.chin_length);
    setSliderRowValue(_eyeEnlargeRow, _config.reshape.params.eye_enlarge);
    setSliderRowValue(_noseSlimRow, _config.reshape.params.nose_slim);
    setSliderRowValue(_mouthWidthRow, _config.reshape.params.mouth_width);
    setSliderRowValue(_foreheadRow, _config.reshape.params.forehead);
    setSliderRowValue(_browLiftRow, _config.reshape.params.brow_lift);
}

void VideoEffectsPanelWidget::emitConfigUpdated() {
    _config.ClampAndNormalize();
    if (_controller) {
        _controller->SetConfig(_config);
    }
    const QString json = configJson();
    if (_configCallback) {
        _configCallback(json);
    }
    emit configChanged(_config);
    emit configJsonChanged(json);
}

void VideoEffectsPanelWidget::onBgItemSelected(const VirtualBgItem &item) {
    if (_removeBgButton) {
        _removeBgButton->setEnabled(item.isCustom);
    }
    if (_updatingUi) {
        return;
    }

    switch (item.kind) {
        case VirtualBgItemKind::Off:
            _config.virtual_background.mode = cohavora::plugin::VirtualBackgroundMode::Off;
            break;
        case VirtualBgItemKind::Blur:
            _config.virtual_background.mode = cohavora::plugin::VirtualBackgroundMode::Blur;
            break;
        case VirtualBgItemKind::Image:
            _config.virtual_background.mode = cohavora::plugin::VirtualBackgroundMode::Image;
            _config.virtual_background.image_path = item.imagePath.toStdString();
            break;
        case VirtualBgItemKind::Plugin:
            _config.virtual_background.mode = cohavora::plugin::VirtualBackgroundMode::Plugin;
            if (!item.pluginId.isEmpty()) {
                _config.external_plugin.active_plugin_id = item.pluginId.toStdString();
                _config.external_plugin.active = true;
            }
            break;
        case VirtualBgItemKind::AddCustom:
            return;
    }

    if (_blurStrengthRow.slider) {
        _blurStrengthRow.slider->setEnabled(
            _config.virtual_background.mode == cohavora::plugin::VirtualBackgroundMode::Blur);
    }
    if (_edgeFeatherRow.slider) {
        _edgeFeatherRow.slider->setEnabled(_config.RequiresPortraitSegmentation());
    }

    emitConfigUpdated();
}

void VideoEffectsPanelWidget::handleCustomImagePickerTrigger() {
    emit customBackgroundImageRequested();
    if (!_handleFilePickersInternally) {
        return;
    }
    if (auto *existing = findChild<QFileDialog *>(QStringLiteral("effectsBgImagePicker"))) {
        existing->raise();
        existing->activateWindow();
        return;
    }
    const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark ? Theme::Tone::Dark : Theme::Tone::Light;
    auto *dlg = new QFileDialog(
        this,
        QCoreApplication::translate("MeetingUI", "Select Background Image"));
    dlg->setObjectName(QStringLiteral("effectsBgImagePicker"));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowModality(Qt::WindowModal);
    dlg->setOption(QFileDialog::DontUseNativeDialog);
    dlg->setAcceptMode(QFileDialog::AcceptOpen);
    dlg->setFileMode(QFileDialog::ExistingFile);
    dlg->setNameFilter(QCoreApplication::translate("MeetingUI", "Images (*.png *.jpg *.jpeg *.webp *.bmp)"));
    Theme::setTone(*dlg, tone);
    Theme::styleChoiceControls(*dlg, tone);
    QPointer<VideoEffectsPanelWidget> self(this);
    QPointer<QFileDialog> dlgGuard(dlg);
    connect(dlg, &QDialog::finished, this, [self, dlgGuard](int result) {
        if (!self || !dlgGuard || result != QDialog::Accepted) return;
        const QStringList files = dlgGuard->selectedFiles();
        if (!files.isEmpty() && !files.front().isEmpty()) {
            self->addCustomVirtualBackground(files.front());
            emit self->customBackgroundImageSelected(files.front());
        }
    });
    dlg->open();
}

void VideoEffectsPanelWidget::setImportInProgress(bool inProgress) {
    _importInProgress = inProgress;
    if (_importPackButton) {
        _importPackButton->setEnabled(!inProgress);
    }
}

void VideoEffectsPanelWidget::handleImportChvpackTrigger() {
    if (_importInProgress) {
        return;
    }
    if (!_handleFilePickersInternally) {
        emit importChvpackRequested(QString());
        return;
    }
    if (auto *existing = findChild<QFileDialog *>(QStringLiteral("effectsChvpackPicker"))) {
        existing->raise();
        existing->activateWindow();
        return;
    }
    const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark ? Theme::Tone::Dark : Theme::Tone::Light;
    auto *dlg = new QFileDialog(
        this,
        QCoreApplication::translate("MeetingUI", "Import Effect / Model Pack (.chvpack)"));
    dlg->setObjectName(QStringLiteral("effectsChvpackPicker"));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowModality(Qt::WindowModal);
    dlg->setOption(QFileDialog::DontUseNativeDialog);
    dlg->setAcceptMode(QFileDialog::AcceptOpen);
    dlg->setFileMode(QFileDialog::ExistingFile);
    dlg->setNameFilter(QCoreApplication::translate("MeetingUI", "Cohavora Packs (*.chvpack);;All Files (*.*)"));
    Theme::setTone(*dlg, tone);
    Theme::styleChoiceControls(*dlg, tone);
    QPointer<VideoEffectsPanelWidget> self(this);
    QPointer<QFileDialog> dlgGuard(dlg);
    connect(dlg, &QDialog::finished, this, [self, dlgGuard](int result) {
        if (!self || self->_importInProgress || !dlgGuard || result != QDialog::Accepted) return;
        const QStringList files = dlgGuard->selectedFiles();
        if (!files.isEmpty() && !files.front().isEmpty()) {
            emit self->importChvpackRequested(files.front());
        }
    });
    dlg->open();
}

void VideoEffectsPanelWidget::onPluginSelectionChanged() {
    if (!_pluginListView || !_pluginModel) {
        return;
    }
    const QModelIndex idx = _pluginListView->currentIndex();
    const auto *item = _pluginModel->itemAt(idx.row());
    if (!item) {
        _selectedSchemaPluginId.clear();
        if (_schemaForm) {
            _schemaForm->clearSchema();
        }
        if (_schemaCard && !_audioSectionVisible) {
            _schemaCard->hide();
        }
        return;
    }

    _selectedSchemaPluginId = item->pluginId;
    emit pluginSchemaRequested(item->pluginId);

    QString schemaJson;
    if (_schemaProvider) {
        schemaJson = _schemaProvider(item->pluginId);
    } else if (item->pluginId == QLatin1String("builtin.video_effect")) {
        if (_controller) {
            schemaJson = QString::fromStdString(_controller->ExportPropertiesSchemaJson());
        } else {
            cohavora::plugin::VideoEffectController tmp;
            tmp.SetConfig(_config);
            schemaJson = QString::fromStdString(tmp.ExportPropertiesSchemaJson());
        }
    } else {
        std::string rawSchema;
        if (cohavora::plugin::PluginHost::Instance().GetSchemaJson(
                item->pluginId.toStdString(), rawSchema) == COHAVORA_PLUGIN_OK) {
            schemaJson = QString::fromStdString(rawSchema);
        }
    }

    if (!schemaJson.isEmpty() && _schemaForm) {
        const QString paramsJson = (item->pluginId == QLatin1String("builtin.video_effect"))
            ? configJson()
            : QString::fromStdString(_config.external_plugin.plugin_params_json);
        _schemaForm->setSchemaJson(schemaJson, paramsJson);
    } else if (_schemaForm) {
        _schemaForm->clearSchema();
    }
    if (_schemaCard) {
        if (!_audioSectionVisible) {
            _schemaCard->setVisible(_schemaForm && _schemaForm->hasProperties());
        } else {
            _schemaCard->show();
        }
    }
}

void VideoEffectsPanelWidget::rebuildCachedIcons() {
    if (_iconCacheBuilt && _iconCacheTone == _tone) {
        return;
    }
    const auto role = Theme::ColorRole::Text;
    _iconCache[static_cast<std::size_t>(CachedIconSlot::Background)] =
        Theme::icon(Theme::Icon::WbImage, role);
    _iconCache[static_cast<std::size_t>(CachedIconSlot::Beauty)] =
        Theme::icon(Theme::Icon::Sparkle, role);
    _iconCache[static_cast<std::size_t>(CachedIconSlot::Plugins)] =
        Theme::icon(Theme::Icon::Settings, role);
    _iconCache[static_cast<std::size_t>(CachedIconSlot::Refresh)] =
        Theme::icon(Theme::Icon::Refresh, role);
    _iconCache[static_cast<std::size_t>(CachedIconSlot::Import)] =
        Theme::icon(Theme::Icon::Plus, role);
    _iconCacheTone = _tone;
    _iconCacheBuilt = true;
}

void VideoEffectsPanelWidget::clearCachedIcons() {
    for (auto &icon : _iconCache) {
        icon = QIcon();
    }
    _iconCacheBuilt = false;
}

void VideoEffectsPanelWidget::setTone(AppTheme::Tone tone) {
    _tone = tone;
    if (!isVisible()) {
        _pendingUiSync = true;
        return;
    }
    applyToneStyles();
}

void VideoEffectsPanelWidget::applyToneStyles() {
    if (!isVisible()) {
        _pendingUiSync = true;
        return;
    }
    rebuildCachedIcons();

    if (_tabButtons[0]) {
        _tabButtons[0]->setIcon(_iconCache[static_cast<std::size_t>(CachedIconSlot::Background)]);
    }
    if (_tabButtons[1]) {
        _tabButtons[1]->setIcon(_iconCache[static_cast<std::size_t>(CachedIconSlot::Beauty)]);
    }
    if (_tabButtons[2]) {
        _tabButtons[2]->setIcon(_iconCache[static_cast<std::size_t>(CachedIconSlot::Plugins)]);
    }
    if (_importPackButton) {
        _importPackButton->setIcon(_iconCache[static_cast<std::size_t>(CachedIconSlot::Import)]);
    }
    if (_refreshCatalogButton) {
        _refreshCatalogButton->setIcon(_iconCache[static_cast<std::size_t>(CachedIconSlot::Refresh)]);
    }

    Theme::setTone(*this, _tone);
    Theme::styleChoiceControls(*this, _tone);

    if (_schemaForm) {
        _schemaForm->setTone(_tone);
    }
    setE2eeRequired(_e2eeRequired);
    if (_bgListView && _bgListView->viewport()) {
        _bgListView->viewport()->update();
    }
    if (_pluginListView && _pluginListView->viewport()) {
        _pluginListView->viewport()->update();
    }
    update();

    if (_audioDiagLabel) {
        if (_pendingAudioDiagnostics.isEmpty()) {
            _audioDiagLabel->hide();
        } else {
            _audioDiagLabel->setText(_pendingAudioDiagnostics);
            _audioDiagLabel->show();
        }
    }
    if (_videoDiagLabel) {
        if (_pendingVideoDiagnostics.isEmpty()) {
            _videoDiagLabel->hide();
        } else {
            _videoDiagLabel->setText(_pendingVideoDiagnostics);
            _videoDiagLabel->show();
        }
    }
}

void VideoEffectsPanelWidget::retranslateUi() {
    if (_tabButtons[0]) {
        _tabButtons[0]->setText(QCoreApplication::translate("MeetingUI", "Background"));
    }
    if (_tabButtons[1]) {
        _tabButtons[1]->setText(QCoreApplication::translate("MeetingUI", "Beauty & Reshape"));
    }
    if (_tabButtons[2]) {
        _tabButtons[2]->setText(_audioSectionVisible
            ? QCoreApplication::translate("MeetingUI", "Audio & Plugins")
            : QCoreApplication::translate("MeetingUI", "Effect Plugins"));
    }

    if (_addBgButton) {
        _addBgButton->setText(QCoreApplication::translate("MeetingUI", "Add Image..."));
    }
    if (_removeBgButton) {
        _removeBgButton->setText(QCoreApplication::translate("MeetingUI", "Remove Selected"));
    }
    const auto setRowLabel = [](SliderRow &row, const QString &text) {
        if (row.titleLabel) {
            row.titleLabel->setText(text);
        }
        if (row.slider) {
            row.slider->setAccessibleName(text);
        }
    };
    setRowLabel(_blurStrengthRow, QCoreApplication::translate("MeetingUI", "Blur Strength"));
    setRowLabel(_edgeFeatherRow, QCoreApplication::translate("MeetingUI", "Edge Feather"));
    if (_bgHintLabel) {
        _bgHintLabel->setText(QCoreApplication::translate(
            "MeetingUI",
            "Portrait segmentation and facial reshape share the same deformed mask to prevent edge haloing."));
    }

    if (_beautyCardTitle) {
        _beautyCardTitle->setText(QCoreApplication::translate("MeetingUI", "Skin Beauty"));
    }
    if (_resetBeautyButton) {
        _resetBeautyButton->setText(QCoreApplication::translate("MeetingUI", "Reset Beauty"));
    }
    if (_beautyEnabledCheck) {
        _beautyEnabledCheck->setText(QCoreApplication::translate("MeetingUI", "Enable Skin Beauty"));
    }
    if (_lutPresetLabel) {
        _lutPresetLabel->setText(QCoreApplication::translate("MeetingUI", "Filter Preset"));
    }
    if (_lutPresetCombo) {
        _lutPresetCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Filter Preset"));
        _lutPresetCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Original"));
        _lutPresetCombo->setItemText(1, QCoreApplication::translate("MeetingUI", "Natural"));
        _lutPresetCombo->setItemText(2, QCoreApplication::translate("MeetingUI", "Clear", "video filter preset"));
        _lutPresetCombo->setItemText(3, QCoreApplication::translate("MeetingUI", "Warm"));
    }
    setRowLabel(_smoothRow, QCoreApplication::translate("MeetingUI", "Smooth"));
    setRowLabel(_whitenRow, QCoreApplication::translate("MeetingUI", "Whiten"));
    setRowLabel(_rosinessRow, QCoreApplication::translate("MeetingUI", "Rosiness"));
    setRowLabel(_sharpenRow, QCoreApplication::translate("MeetingUI", "Sharpen"));
    setRowLabel(_lutStrengthRow, QCoreApplication::translate("MeetingUI", "Filter Strength"));
    setRowLabel(_backlightRow, QCoreApplication::translate("MeetingUI", "Backlight"));
    setRowLabel(_underEyeRow, QCoreApplication::translate("MeetingUI", "Under-Eye"));
    if (_fineRetouchLabel) {
        _fineRetouchLabel->setText(QCoreApplication::translate("MeetingUI", "Fine Retouch"));
    }
    setRowLabel(_teethWhitenRow, QCoreApplication::translate("MeetingUI", "Teeth Whiten"));
    setRowLabel(_eyeBrightenRow, QCoreApplication::translate("MeetingUI", "Eye Brighten"));
    setRowLabel(_nasolabialRow, QCoreApplication::translate("MeetingUI", "Nasolabial"));

    if (_reshapeCardTitle) {
        _reshapeCardTitle->setText(QCoreApplication::translate("MeetingUI", "8-Dim Facial Reshape"));
    }
    if (_resetReshapeButton) {
        _resetReshapeButton->setText(QCoreApplication::translate("MeetingUI", "Reset Reshape"));
    }
    if (_reshapeEnabledCheck) {
        _reshapeEnabledCheck->setText(QCoreApplication::translate("MeetingUI", "Enable Facial Reshape"));
    }
    if (_maxFacesLabel) {
        _maxFacesLabel->setText(QCoreApplication::translate("MeetingUI", "Face Target"));
    }
    if (_maxFacesCombo) {
        _maxFacesCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Face Target"));
        _maxFacesCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Primary Speaker (1 Face)"));
        _maxFacesCombo->setItemText(1, QCoreApplication::translate("MeetingUI", "Up to 2 Faces"));
    }
    setRowLabel(_slimFaceRow, QCoreApplication::translate("MeetingUI", "Slim Face"));
    setRowLabel(_jawSlimRow, QCoreApplication::translate("MeetingUI", "Jaw Slim (V-Face)"));
    setRowLabel(_chinLengthRow, QCoreApplication::translate("MeetingUI", "Chin Length"));
    setRowLabel(_eyeEnlargeRow, QCoreApplication::translate("MeetingUI", "Eye Enlarge"));
    setRowLabel(_noseSlimRow, QCoreApplication::translate("MeetingUI", "Nose Slim"));
    setRowLabel(_mouthWidthRow, QCoreApplication::translate("MeetingUI", "Mouth Width"));
    setRowLabel(_foreheadRow, QCoreApplication::translate("MeetingUI", "Forehead"));
    setRowLabel(_browLiftRow, QCoreApplication::translate("MeetingUI", "Brow Lift"));
    if (_resetAllButton) {
        _resetAllButton->setText(QCoreApplication::translate("MeetingUI", "Reset All Video Effects"));
    }

    if (_audioCardTitle) {
        _audioCardTitle->setText(QCoreApplication::translate("MeetingUI", "AI Audio Denoise"));
    }
    if (_audioModeLabel) {
        _audioModeLabel->setText(QCoreApplication::translate("MeetingUI", "Denoise Engine"));
    }
    if (_audioModeCombo) {
        _audioModeCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Denoise Engine"));
        _audioModeCombo->setItemText(0, QCoreApplication::translate("MeetingUI", "Off"));
        _audioModeCombo->setItemText(1, QCoreApplication::translate("MeetingUI", "RNNoise (Built-in Fallback)"));
        _audioModeCombo->setItemText(2, QCoreApplication::translate("MeetingUI", "GTCRN (AI Enhanced)"));
        _audioModeCombo->setItemText(3, QCoreApplication::translate("MeetingUI", "External Plugin"));
    }

    if (_pluginCardTitle) {
        _pluginCardTitle->setText(QCoreApplication::translate("MeetingUI", "Plugins & Model Packs"));
    }
    if (_importPackButton) {
        _importPackButton->setText(QCoreApplication::translate("MeetingUI", "Import .chvpack..."));
    }
    if (_refreshCatalogButton) {
        _refreshCatalogButton->setText(QCoreApplication::translate("MeetingUI", "Refresh"));
    }
    if (_schemaCardTitle) {
        _schemaCardTitle->setText(QCoreApplication::translate("MeetingUI", "Plugin Parameters"));
    }
    if (_schemaForm) {
        _schemaForm->retranslateUi();
    }
}

void VideoEffectsPanelWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if (_pendingUiSync) {
        _pendingUiSync = false;
        retranslateUi();
        applyToneStyles();
    }
}

void VideoEffectsPanelWidget::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event && event->type() == QEvent::LanguageChange) {
        if (!isVisible()) {
            _pendingUiSync = true;
            return;
        }
        retranslateUi();
        setE2eeRequired(_e2eeRequired);
    }
}

} // namespace MeetingUI
