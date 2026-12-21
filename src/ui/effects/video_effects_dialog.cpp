// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/effects/video_effects_dialog.h"

#include "src/media/camera_source_manager.h"
#include "src/media/video_effect_frame_interceptor.h"
#include "src/plugin/plugin_host.h"
#include "src/plugin/pack/model_pack_manager.h"
#include "src/plugin/builtin/builtin_video_effect_assets.h"
#include "src/plugin/video/video_effect_pipeline.h"
#include "src/plugin/gpu/desktop_gpu_effect_renderer_adapter.h"
#include "src/render/local_video_render_input.h"
#include "src/render/qt_cpu_video_renderer.h"
#include "src/ui/app_icons.h"
#include "src/ui/style/design_tokens.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEvent>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QSignalBlocker>
#include <QtCore/QStandardPaths>
#include <QtCore/QThreadPool>
#include <QtCore/QTimer>
#include <QtGui/QFont>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QShowEvent>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QFrame>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStyle>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <mutex>
#include <utility>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

constexpr int kDialogRadius = 12;
constexpr int kPreviewFirstFrameTimeoutMs = 5000;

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

class EffectsLivePreviewSurface final : public QWidget {
public:
    explicit EffectsLivePreviewSurface(
            std::shared_ptr<cohavora::plugin::VideoEffectController> controller,
            QWidget *parent = nullptr)
        : QWidget(parent)
        , _controller(std::move(controller)) {
        Style::setSurfaceRole(*this, Style::SurfaceRole::MediaCanvasExcluded);
        setMinimumSize(320, 200);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        _renderTimer.setInterval(33);
        connect(&_renderTimer, &QTimer::timeout, this, &EffectsLivePreviewSurface::renderLatestFrame);
        _statusText = QCoreApplication::translate("MeetingUI", "Preparing camera preview...");
    }

    ~EffectsLivePreviewSurface() override {
        stopAll();
    }

    void attachExternalSource(std::shared_ptr<livekit::VideoSource> source) {
        stopStandaloneCapture();
        ++_generation;
        _externalSource = std::move(source);
        _frame = {};
        if (!_externalSource) {
            _input.Attach(nullptr);
            _renderTimer.stop();
            setStatus(QCoreApplication::translate("MeetingUI", "Camera preview unavailable"), true);
            return;
        }
        _input.Attach(_externalSource);
        _firstFrameWait.start();
        setStatus(QCoreApplication::translate("MeetingUI", "Loading live video preview..."), false);
        if (isVisible()) {
            _renderTimer.start();
        }
    }

    void startStandalone(const QString &deviceId, int width, int height, int fps) {
        _externalSource.reset();
        const auto gen = ++_generation;
        _renderTimer.stop();
        _firstFrameWait.invalidate();
        _frame = {};

        if (deviceId.trimmed().isEmpty() || width <= 0 || height <= 0 || fps <= 0) {
            stopStandaloneCapture();
            setStatus(QCoreApplication::translate("MeetingUI", "No camera available for preview"), true);
            return;
        }

        if (!_standaloneSource) {
            _standaloneSource = std::make_shared<livekit::VideoSource>(1280, 720);
            _standaloneCamera = livekit::CameraSourceManager::Create(_standaloneSource);
        }
        if (!_standaloneSource->HasFrameInterceptor() && _controller) {
            auto interceptor = createDesktopVideoEffectFrameInterceptor(
                _controller, &_standalonePipeline);
            if (interceptor) {
                _standaloneSource->SetFrameInterceptor(std::move(interceptor));
            }
        }
        syncStandaloneBackground();

        _input.Attach(_standaloneSource);
        _input.TakeLatest();

        livekit::CameraCaptureConfig cfg;
        cfg.device_path = deviceId.toStdString();
        cfg.width = width;
        cfg.height = height;
        cfg.fps = fps;
        cfg.output_format = livekit::VideoBufferType::NV12;

        setStatus(QCoreApplication::translate("MeetingUI", "Starting camera preview..."), false);

        if (!_standaloneCamera->IsRunning()) {
            if (_standaloneCamera->Start(cfg)) {
                _firstFrameWait.start();
                if (isVisible()) {
                    _renderTimer.start();
                }
            } else {
                setStatus(
                    QCoreApplication::translate(
                        "MeetingUI",
                        "Unable to open the camera. Another application may be using it."),
                    true);
            }
            return;
        }

        QPointer<EffectsLivePreviewSurface> guard(this);
        _standaloneCamera->ReconfigureAsync(
            cfg,
            3000,
            [guard, gen](bool success, const std::string &err) {
                QMetaObject::invokeMethod(
                    qApp,
                    [guard, gen, success, err]() {
                        if (!guard || guard->_generation != gen) {
                            return;
                        }
                        if (success) {
                            guard->_input.TakeLatest();
                            guard->_firstFrameWait.start();
                            if (guard->isVisible()) {
                                guard->_renderTimer.start();
                            }
                        } else {
                            guard->stopStandaloneCapture();
                            guard->setStatus(
                                QCoreApplication::translate("MeetingUI", "Failed to switch camera preview: %1")
                                    .arg(QString::fromStdString(err)),
                                true);
                        }
                    },
                    Qt::QueuedConnection);
            });
    }

    void syncStandaloneBackground() {
        if (_standalonePipeline && _controller) {
            syncVideoEffectPipelineBackground(_standalonePipeline.get(), _controller->GetConfig());
        }
    }

    void stopAll() {
        ++_generation;
        _renderTimer.stop();
        _firstFrameWait.invalidate();
        _externalSource.reset();
        stopStandaloneCapture();
        _input.Attach(nullptr);
        _frame = {};
        update();
    }

    void setMirrored(bool mirrored) {
        if (_mirrored == mirrored) {
            return;
        }
        _mirrored = mirrored;
        update();
    }

    [[nodiscard]] bool isMirrored() const noexcept { return _mirrored; }

    void setTimerPaused(bool paused) {
        if (paused) {
            _renderTimer.stop();
        } else if (_externalSource || (_standaloneCamera && _standaloneCamera->IsRunning())) {
            if (!_renderTimer.isActive()) {
                _renderTimer.start();
            }
        }
    }

    void setStatusMessage(const QString &msg, bool isError) {
        setStatus(msg, isError);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

        QPainterPath clip;
        clip.addRoundedRect(QRectF(rect()), 8.0, 8.0);
        painter.setClipPath(clip);
        painter.fillRect(rect(), Theme::color(Theme::ColorRole::Letterbox));

        if (!_frame.isNull()) {
            const QSize target = _frame.size().scaled(size(), Qt::KeepAspectRatio);
            const QRect area(
                (width() - target.width()) / 2,
                (height() - target.height()) / 2,
                target.width(),
                target.height());
            if (_mirrored) {
                painter.save();
                painter.translate(area.left() + area.right(), 0);
                painter.scale(-1.0, 1.0);
                painter.drawImage(area, _frame);
                painter.restore();
            } else {
                painter.drawImage(area, _frame);
            }
        }

        if (!_statusText.isEmpty() && _frame.isNull()) {
            painter.setFont(Style::fontFor(Style::TypographyRole::Caption));
            painter.setPen(_statusError
                ? Theme::color(Theme::ColorRole::Danger)
                : Theme::color(Theme::ColorRole::TextSecondary));
            painter.drawText(
                rect().adjusted(20, 20, -20, -20),
                Qt::AlignCenter | Qt::TextWordWrap,
                _statusText);
        }
    }

private:
    void stopStandaloneCapture() {
        if (_standaloneCamera) {
            _standaloneCamera->Stop();
        }
        if (_standaloneSource) {
            _standaloneSource->ClearFrameInterceptor();
        }
        _standalonePipeline.reset();
    }

    void renderLatestFrame() {
        auto frame = _input.TakeLatest();
        QImage img = frame ? _renderer.Convert(*frame) : QImage();
        if (img.isNull()) {
            if (_firstFrameWait.isValid() && _firstFrameWait.hasExpired(kPreviewFirstFrameTimeoutMs)) {
                _firstFrameWait.invalidate();
                if (_frame.isNull()) {
                    setStatus(
                        QCoreApplication::translate("MeetingUI", "Camera preview did not receive a frame."),
                        true);
                }
            }
            return;
        }
        _firstFrameWait.invalidate();
        _frame = std::move(img);
        if (!_statusText.isEmpty()) {
            _statusText.clear();
            _statusError = false;
        }
        update();
    }

    void setStatus(const QString &msg, bool isError) {
        _statusText = msg;
        _statusError = isError;
        update();
    }

    std::shared_ptr<cohavora::plugin::VideoEffectController> _controller;
    std::shared_ptr<livekit::VideoSource> _externalSource;
    std::shared_ptr<livekit::VideoSource> _standaloneSource;
    std::shared_ptr<livekit::CameraSourceManager> _standaloneCamera;
    std::shared_ptr<cohavora::plugin::VideoEffectPipeline> _standalonePipeline;

    livekit::render::LocalVideoRenderInput _input;
    livekit::render::QtCpuVideoRenderer _renderer;
    QTimer _renderTimer;
    QElapsedTimer _firstFrameWait;
    std::uint64_t _generation = 0;
    QImage _frame;
    QString _statusText;
    bool _statusError = false;
    bool _mirrored = true;
};

VideoEffectsDialog::VideoEffectsDialog(
        std::shared_ptr<cohavora::plugin::VideoEffectController> controller,
        QWidget *parent)
    : AppDialog(parent, [] {
        Window::AppDialogOptions opts;
        opts.preferredSize = QSize(820, 560);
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
    setMinimumSize(680, 480);
    resize(820, 560);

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
    stopPreview();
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

    // Main Two-Column Content Area (Left: Live Preview, Right: Beauty/BG/Plugin Controls)
    auto *bodyWidget = new QWidget(bodyHost);
    bodyWidget->setAutoFillBackground(false);
    Style::setSurfaceRole(*bodyWidget, Style::SurfaceRole::ContentTransparent);
    auto *bodyLayout = new QHBoxLayout(bodyWidget);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(16);

    // Left Column: Preview Card
    _previewCard = new QFrame(bodyWidget);
    _previewCard->setObjectName(QStringLiteral("effectsPreviewCard"));
    Style::setSurfaceRole(*_previewCard, Style::SurfaceRole::Card);
    _previewCard->setMinimumWidth(330);
    _previewCard->setMaximumWidth(420);
    auto *previewCol = new QVBoxLayout(_previewCard);
    previewCol->setContentsMargins(14, 14, 14, 14);
    previewCol->setSpacing(10);

    _previewSurface = new EffectsLivePreviewSurface(_controller, _previewCard);
    previewCol->addWidget(_previewSurface, 1);

    _previewHintLabel = new QLabel(_previewCard);
    Style::setTypographyRole(*_previewHintLabel, Style::TypographyRole::Caption);
    Style::setSemanticState(*_previewHintLabel, Style::SemanticState::Muted);
    _previewHintLabel->setWordWrap(true);
    _previewHintLabel->hide();
    previewCol->addWidget(_previewHintLabel);

    auto *previewToolsRow = new QHBoxLayout();
    previewToolsRow->setContentsMargins(0, 2, 0, 0);
    previewToolsRow->setSpacing(8);

    _mirrorCheck = new QCheckBox(_previewCard);
    _mirrorCheck->setChecked(true);
    Style::setTypographyRole(*_mirrorCheck, Style::TypographyRole::Caption);
    connect(_mirrorCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (_previewSurface) {
            _previewSurface->setMirrored(checked);
        }
        emit mirrorChanged(checked);
    });
    previewToolsRow->addWidget(_mirrorCheck);
    previewToolsRow->addStretch(1);

    _resetAllBtn = new QPushButton(_previewCard);
    _resetAllBtn->setObjectName(QStringLiteral("effectsResetAllBtn"));
    _resetAllBtn->setCursor(Qt::PointingHandCursor);
    _resetAllBtn->setFixedHeight(30);
    Style::setControlRole(*_resetAllBtn, Style::ControlRole::Secondary);
    Style::setSizeVariant(*_resetAllBtn, Style::SizeVariant::Compact);
    Style::setTypographyRole(*_resetAllBtn, Style::TypographyRole::Caption);
    previewToolsRow->addWidget(_resetAllBtn);

    previewCol->addLayout(previewToolsRow);
    bodyLayout->addWidget(_previewCard, 4);

    // Right Column: VideoEffectsPanelWidget
    _panel = new VideoEffectsPanelWidget(bodyWidget);
    _panel->setObjectName(QStringLiteral("dialogVideoEffectsPanel"));
    _panel->setAudioSectionVisible(false);
    _panel->setTone(_tone);
    _panel->bindVideoEffectController(_controller.get());
    _panel->syncCatalogFromPluginHost();
    _panel->setCurrentSection(VideoEffectsPanelWidget::SectionTab::BeautyAndReshape);
    bodyLayout->addWidget(_panel, 5);

    connect(_resetAllBtn, &QPushButton::clicked, _panel, &VideoEffectsPanelWidget::resetAllEffects);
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

    root->addWidget(bodyWidget, 1);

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

void VideoEffectsDialog::attachExternalVideoSource(
        std::shared_ptr<livekit::VideoSource> source,
        const QString &captionHint) {
    ++_discoveryGeneration;
    _cameraDiscoveryReq.reset();
    if (_previewHintLabel) {
        _previewHintLabel->setText(captionHint);
        _previewHintLabel->setVisible(!captionHint.trimmed().isEmpty());
    }
    syncPipelinesBackground();
    if (_previewSurface) {
        _previewSurface->attachExternalSource(std::move(source));
    }
}

void VideoEffectsDialog::startStandaloneCameraPreview(
        const QString &preferredDeviceId,
        int width,
        int height,
        int fps,
        const QString &captionHint) {
    const auto gen = ++_discoveryGeneration;
    _cameraDiscoveryReq.reset();
    if (_previewHintLabel) {
        _previewHintLabel->setText(captionHint);
        _previewHintLabel->setVisible(!captionHint.trimmed().isEmpty());
    }
    syncPipelinesBackground();

    if (!preferredDeviceId.trimmed().isEmpty()) {
        if (_previewSurface) {
            _previewSurface->startStandalone(
                preferredDeviceId,
                width > 0 ? width : 1280,
                height > 0 ? height : 720,
                fps > 0 ? fps : 30);
        }
        return;
    }

    if (_previewSurface) {
        _previewSurface->setStatusMessage(
            QCoreApplication::translate("MeetingUI", "Detecting camera..."), false);
    }

    QPointer<VideoEffectsDialog> guard(this);
    _cameraDiscoveryReq = CameraDeviceDiscovery::Instance().request(
        [guard, gen, width, height, fps](const CameraDeviceDiscovery::Result &res) {
            QMetaObject::invokeMethod(
                qApp,
                [guard, gen, width, height, fps, res]() {
                    if (!guard || guard->_discoveryGeneration != gen || !guard->_previewSurface) {
                        return;
                    }
                    if (!res.succeeded || !res.devices || res.devices->empty()) {
                        guard->_previewSurface->startStandalone({}, 0, 0, 0);
                        return;
                    }
                    const auto &devs = *res.devices;
                    auto it = std::find_if(devs.begin(), devs.end(), [](const auto &d) {
                        return d.is_default;
                    });
                    if (it == devs.end()) {
                        it = devs.begin();
                    }
                    QString devId = QString::fromStdString(it->path);
                    if (devId.isEmpty()) {
                        devId = QString::fromStdString(it->name);
                    }
                    int targetW = width > 0 ? width : 1280;
                    int targetH = height > 0 ? height : 720;
                    int targetFps = fps > 0 ? fps : 30;
                    if (!it->capabilities.empty() && (width <= 0 || height <= 0)) {
                        const auto &cap = it->capabilities.front();
                        if (cap.width > 0 && cap.height > 0) {
                            targetW = cap.width;
                            targetH = cap.height;
                            targetFps = cap.max_fps > 0 ? std::min(30, cap.max_fps) : 30;
                        }
                    }
                    guard->_previewSurface->startStandalone(devId, targetW, targetH, targetFps);
                },
                Qt::QueuedConnection);
        });
}

void VideoEffectsDialog::stopPreview() {
    ++_discoveryGeneration;
    _cameraDiscoveryReq.reset();
    if (_previewSurface) {
        _previewSurface->stopAll();
    }
}

void VideoEffectsDialog::setMirrored(bool mirrored) {
    if (_mirrorCheck) {
        const QSignalBlocker b(_mirrorCheck);
        _mirrorCheck->setChecked(mirrored);
    }
    if (_previewSurface) {
        _previewSurface->setMirrored(mirrored);
    }
}

bool VideoEffectsDialog::isMirrored() const noexcept {
    return _previewSurface ? _previewSurface->isMirrored() : true;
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
    stopPreview();
    AppDialog::done(result);
}

void VideoEffectsDialog::changeEvent(QEvent *event) {
    AppDialog::changeEvent(event);
}

void VideoEffectsDialog::hideEvent(QHideEvent *event) {
    AppDialog::hideEvent(event);
    if (_previewSurface) {
        _previewSurface->setTimerPaused(true);
    }
}

void VideoEffectsDialog::showEvent(QShowEvent *event) {
    AppDialog::showEvent(event);
    if (_previewSurface) {
        _previewSurface->setTimerPaused(false);
    }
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
    if (_previewSurface) {
        _previewSurface->syncStandaloneBackground();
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
    if (_mirrorCheck) {
        _mirrorCheck->setText(QCoreApplication::translate("MeetingUI", "Mirror preview"));
    }
    if (_resetAllBtn) {
        _resetAllBtn->setText(QCoreApplication::translate("MeetingUI", "Reset All"));
    }
    if (_doneButton) {
        _doneButton->setText(QCoreApplication::translate("MeetingUI", "Done"));
    }
    updateActiveSummaryBadge();
}

} // namespace MeetingUI
