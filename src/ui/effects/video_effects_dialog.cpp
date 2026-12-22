// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/effects/video_effects_dialog.h"

#include "src/media/video_effect_frame_interceptor.h"
#include "src/plugin/plugin_host.h"
#include "src/plugin/pack/model_pack_manager.h"
#include "src/plugin/builtin/builtin_video_effect_assets.h"
#include "src/plugin/video/video_effect_pipeline.h"
#include "src/plugin/gpu/desktop_gpu_effect_renderer_adapter.h"
#include "src/ui/app_icons.h"
#include "src/ui/style/design_tokens.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QEvent>
#include <QtCore/QFileInfo>
#include <QtCore/QStandardPaths>
#include <QtCore/QThreadPool>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QShowEvent>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStyle>
#include <QtWidgets/QVBoxLayout>

#include <utility>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

constexpr int kDialogRadius = 12;

QImage buildPresetGradientBackground(const QString &presetUri) {
    QString presetKey = QStringLiteral("studio");
    if (presetUri.contains(QStringLiteral("warm_office"))) {
        presetKey = QStringLiteral("warm");
    } else if (presetUri.contains(QStringLiteral("mint_glass"))) {
        presetKey = QStringLiteral("nature");
    }
    const auto colors = Style::virtualBgPresetColors(presetKey);
    QImage img(640, 360, QImage::Format_RGBA8888);
    QPainter p(&img);
    QLinearGradient grad(0, 0, img.width(), img.height());
    grad.setColorAt(0.0, colors.start);
    grad.setColorAt(1.0, colors.end);
    p.fillRect(img.rect(), grad);
    return img;
}

} // namespace

std::shared_ptr<livekit::IVideoFrameInterceptor> createDesktopVideoEffectFrameInterceptor(
        std::shared_ptr<cohavora::plugin::VideoEffectController> controller,
        std::shared_ptr<cohavora::plugin::VideoEffectPipeline> *outPipeline) {
    if (outPipeline) {
        outPipeline->reset();
    }
    if (!controller) {
        return nullptr;
    }
    cohavora::plugin::PluginHost::Instance().RegisterBuiltinPlugins();
    const QString modelPacksDir =
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/model_packs");
    cohavora::plugin::ConfigureVisionPackEnvironmentForDirectory(modelPacksDir.toStdString());
    if (QDir(modelPacksDir).exists() &&
        !cohavora::plugin::ModelPackManager::Instance().HasVerifiedPack(
            cohavora::plugin::kBuiltinVisionEffectPackId, false)) {
        const std::string dirStr = modelPacksDir.toStdString();
        QThreadPool::globalInstance()->start([dirStr]() {
            (void)cohavora::plugin::ModelPackManager::Instance().RegisterPackDirectory(dirStr, false);
        });
    }
    auto pipeline = std::make_shared<cohavora::plugin::VideoEffectPipeline>(std::move(controller));
    auto renderer = std::make_shared<cohavora::plugin::DesktopGpuEffectRendererAdapter>();
    pipeline->SetRenderer(renderer);
    if (outPipeline) {
        *outPipeline = pipeline;
    }
    return std::make_shared<cohavora::media::SharedVideoEffectFrameInterceptor>(
        std::move(pipeline), std::move(renderer));
}

void syncVideoEffectPipelineBackground(
        cohavora::plugin::VideoEffectPipeline *pipeline,
        const cohavora::plugin::VideoEffectConfig &config) {
    if (!pipeline) {
        return;
    }
    if (config.virtual_background.mode != cohavora::plugin::VirtualBackgroundMode::Image ||
        config.virtual_background.image_path.empty()) {
        if (pipeline->HasBackgroundImage()) {
            pipeline->ClearBackgroundImage();
        }
        return;
    }

    const QString rawPath = QString::fromStdString(config.virtual_background.image_path).trimmed();
    std::string sourceKey;
    QFileInfo fi;
    if (rawPath.startsWith(QStringLiteral("preset://"))) {
        sourceKey = rawPath.toStdString();
    } else {
        fi.setFile(rawPath);
        if (!fi.exists() || !fi.isFile()) {
            if (pipeline->HasBackgroundImage()) {
                pipeline->ClearBackgroundImage();
            }
            return;
        }
        sourceKey = rawPath.toStdString()
            + "|" + std::to_string(fi.size())
            + "|" + std::to_string(fi.lastModified().toMSecsSinceEpoch());
    }
    if (pipeline->MatchesBackgroundSourceKey(sourceKey)) {
        return;
    }

    QImage rgba;
    if (rawPath.startsWith(QStringLiteral("preset://"))) {
        rgba = buildPresetGradientBackground(rawPath);
    } else {
        QImageReader reader(rawPath);
        reader.setAutoTransform(true);
        const QSize orig = reader.size();
        if (orig.isValid() && (orig.width() > 1280 || orig.height() > 720)) {
            reader.setScaledSize(orig.scaled(1280, 720, Qt::KeepAspectRatio));
        }
        const QImage loaded = reader.read();
        if (!loaded.isNull()) {
            rgba = loaded.convertToFormat(QImage::Format_RGBA8888);
        }
    }

    if (rgba.isNull()) {
        if (pipeline->HasBackgroundImage()) {
            pipeline->ClearBackgroundImage();
        }
        return;
    }
    pipeline->SetBackgroundImageRgba(
        rgba.constBits(),
        static_cast<uint32_t>(rgba.width()),
        static_cast<uint32_t>(rgba.height()),
        static_cast<uint32_t>(rgba.bytesPerLine()),
        sourceKey);
}

VideoEffectsDialog::VideoEffectsDialog(
        std::shared_ptr<cohavora::plugin::VideoEffectController> controller,
        QWidget *parent)
    : AppDialog(parent, [] {
        Window::AppDialogOptions opts;
        opts.preferredSize = QSize(500, 560);
        opts.cornerRadius = kDialogRadius;
        opts.resizable = true;
        opts.showCloseButton = true;
        opts.useBuiltInTitleBar = true;
        opts.adaptiveScroll = false;
        opts.enableEffectBackdrop = true;
        return opts;
    }())
    , _controller(controller
        ? std::move(controller)
        : std::make_shared<cohavora::plugin::VideoEffectController>()) {
    setObjectName(QStringLiteral("videoEffectsDialog"));
    setModal(false);
    setMinimumSize(440, 460);
    resize(500, 560);

    _tone = Theme::effectiveTheme() == Theme::Theme::Dark
        ? Theme::Tone::Dark
        : Theme::Tone::Light;

    cohavora::plugin::PluginHost::Instance().RegisterBuiltinPlugins();

    buildUi();
    retranslateUi();
    applyThemeVisuals();
    updateActiveSummaryBadge();

    Theme::observeChanges(*this, [this]() {
        _tone = Theme::effectiveTheme() == Theme::Theme::Dark
            ? Theme::Tone::Dark
            : Theme::Tone::Light;
        applyThemeVisuals();
    });
}

VideoEffectsDialog::~VideoEffectsDialog() {
    if (_panel) {
        _panel->bindVideoEffectController(nullptr);
    }
}

void VideoEffectsDialog::buildUi() {
    if (auto *titleBar = titleBarWidget()) {
        if (auto *titleLayout = qobject_cast<QHBoxLayout *>(titleBar->layout())) {
            _headerIconLabel = new QLabel(titleBar);
            _headerIconLabel->setFixedSize(18, 18);
            _headerIconLabel->setAlignment(Qt::AlignCenter);
            titleLayout->insertWidget(0, _headerIconLabel, 0, Qt::AlignVCenter);

            if (auto *titleLbl = titleBar->findChild<QLabel *>(QStringLiteral("appDialogTitleLabel"))) {
                titleLbl->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
            }
            titleLayout->setStretch(1, 0);

            _activeBadgeLabel = new QLabel(titleBar);
            _activeBadgeLabel->setObjectName(QStringLiteral("effectsStatusBadge"));
            Style::setSurfaceRole(*_activeBadgeLabel, Style::SurfaceRole::Banner);
            Style::setSizeVariant(*_activeBadgeLabel, Style::SizeVariant::Compact);
            Style::setTypographyRole(*_activeBadgeLabel, Style::TypographyRole::Caption);
            _activeBadgeLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
            _activeBadgeLabel->setFixedHeight(22);
            _activeBadgeLabel->setContentsMargins(9, 0, 9, 0);
            _activeBadgeLabel->setAlignment(Qt::AlignCenter);
            titleLayout->insertWidget(2, _activeBadgeLabel, 0, Qt::AlignVCenter);
            titleLayout->insertStretch(3, 1);
        }
    }

    auto *bodyHost = contentWidget();
    auto *root = contentLayout();
    root->setContentsMargins(18, 12, 18, 8);
    root->setSpacing(0);

    _panel = new VideoEffectsPanelWidget(bodyHost);
    _panel->setObjectName(QStringLiteral("dialogVideoEffectsPanel"));
    _panel->setAudioSectionVisible(false);
    _panel->setTone(_tone);
    _panel->bindVideoEffectController(_controller.get());
    _panel->syncCatalogFromPluginHost();
    _panel->setCurrentSection(VideoEffectsPanelWidget::SectionTab::BeautyAndReshape);
    root->addWidget(_panel, 1);

    connect(_panel, &VideoEffectsPanelWidget::configJsonChanged, this, [this](const QString &json) {
        syncPipelinesBackground();
        updateActiveSummaryBadge();
        emit configJsonChanged(json);
    });
    connect(_panel, &VideoEffectsPanelWidget::audioDenoiseModeChanged,
            this, &VideoEffectsDialog::audioDenoiseModeChanged);
    connect(_panel, &VideoEffectsPanelWidget::importChvpackRequested,
            this, &VideoEffectsDialog::importChvpackRequested);
    connect(_panel, &VideoEffectsPanelWidget::pluginActivationRequested,
            this, &VideoEffectsDialog::pluginActivationRequested);
    connect(_panel, &VideoEffectsPanelWidget::catalogRefreshRequested,
            this, &VideoEffectsDialog::catalogRefreshRequested);

    _resetAllBtn = addActionButton(QString(), Style::ControlRole::Secondary, false);
    _resetAllBtn->setObjectName(QStringLiteral("effectsResetAllBtn"));
    _resetAllBtn->setCursor(Qt::PointingHandCursor);
    _resetAllBtn->setFixedHeight(34);
    connect(_resetAllBtn, &QPushButton::clicked, _panel, &VideoEffectsPanelWidget::resetAllEffects);

    _doneButton = addActionButton(QString(), Style::ControlRole::Primary, true);
    _doneButton->setObjectName(QStringLiteral("effectsDialogDoneBtn"));
    _doneButton->setCursor(Qt::PointingHandCursor);
    _doneButton->setFixedHeight(34);
    _doneButton->setMinimumWidth(96);
    connect(_doneButton, &QPushButton::clicked, this, &QDialog::accept);

    if (QWidget *footerBar = _doneButton->parentWidget()) {
        _footerStatusLabel = new QLabel(footerBar);
        Style::setTypographyRole(*_footerStatusLabel, Style::TypographyRole::Caption);
        _footerStatusLabel->setWordWrap(true);
        _footerStatusLabel->hide();
        if (auto *footerLayout = qobject_cast<QHBoxLayout *>(footerBar->layout())) {
            footerLayout->insertWidget(0, _footerStatusLabel, 1);
        }
    }
}

void VideoEffectsDialog::setExternalPipeline(
        std::shared_ptr<cohavora::plugin::VideoEffectPipeline> pipeline) {
    _externalPipeline = std::move(pipeline);
    syncPipelinesBackground();
}

void VideoEffectsDialog::setE2eeRequired(bool required) {
    if (_panel) {
        _panel->setE2eeRequired(required);
    }
}

void VideoEffectsDialog::setImportInProgress(bool inProgress) {
    if (_panel) {
        _panel->setImportInProgress(inProgress);
    }
}

bool VideoEffectsDialog::isImportInProgress() const noexcept {
    return _panel && _panel->isImportInProgress();
}

void VideoEffectsDialog::showStatusFeedback(const QString &message, bool isError) {
    if (!_footerStatusLabel) {
        return;
    }
    if (message.trimmed().isEmpty()) {
        _footerStatusLabel->clear();
        _footerStatusLabel->hide();
        return;
    }
    Style::setSemanticState(*_footerStatusLabel,
        isError ? Style::SemanticState::Danger : Style::SemanticState::Muted);
    if (auto *s = _footerStatusLabel->style()) {
        s->unpolish(_footerStatusLabel);
        s->polish(_footerStatusLabel);
    }
    _footerStatusLabel->setText(message);
    _footerStatusLabel->show();
    _footerStatusLabel->update();
}

void VideoEffectsDialog::done(int result) {
    AppDialog::done(result);
}

void VideoEffectsDialog::changeEvent(QEvent *event) {
    AppDialog::changeEvent(event);
}

void VideoEffectsDialog::showEvent(QShowEvent *event) {
    AppDialog::showEvent(event);
    if (!event || !event->spontaneous()) {
        syncPipelinesBackground();
    }
    updateActiveSummaryBadge();
}

void VideoEffectsDialog::syncPipelinesBackground() {
    if (!_controller) {
        return;
    }
    const auto cfg = _controller->GetConfig();
    if (_externalPipeline) {
        syncVideoEffectPipelineBackground(_externalPipeline.get(), cfg);
    }
}

void VideoEffectsDialog::updateActiveSummaryBadge() {
    if (!_activeBadgeLabel || !_controller) {
        return;
    }
    const bool active = _controller->GetConfig().HasAnyActiveEffect();
    _activeBadgeLabel->setText(active
        ? QCoreApplication::translate("MeetingUI", "Effects On")
        : QCoreApplication::translate("MeetingUI", "Original Video"));
    Style::setSemanticState(*_activeBadgeLabel,
        active ? Style::SemanticState::Accent : Style::SemanticState::Muted);
    if (auto *s = _activeBadgeLabel->style()) {
        s->unpolish(_activeBadgeLabel);
        s->polish(_activeBadgeLabel);
    }
    _activeBadgeLabel->update();
}

void VideoEffectsDialog::applyThemeVisuals() {
    Theme::setTone(*this, _tone);
    Theme::styleChoiceControls(*this, _tone);

    if (_panel) {
        _panel->setTone(_tone);
    }
    if (_headerIconLabel) {
        _headerIconLabel->setPixmap(
            Theme::icon(Theme::Icon::Sparkle, Theme::ColorRole::Accent).pixmap(16, 16));
    }
    updateActiveSummaryBadge();
    update();
}

void VideoEffectsDialog::retranslateUi() {
    AppDialog::retranslateUi();
    const QString title = QCoreApplication::translate("MeetingUI", "Beauty & Video Effects");
    setDialogTitle(title);
    if (_resetAllBtn) {
        _resetAllBtn->setText(QCoreApplication::translate("MeetingUI", "Reset All"));
    }
    if (_doneButton) {
        _doneButton->setText(QCoreApplication::translate("MeetingUI", "Done"));
    }
    updateActiveSummaryBadge();
}

} // namespace MeetingUI
