// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/effects/video_effects_dialog.h"

#include "src/media/camera_source_manager.h"
#include "src/media/video_effect_frame_interceptor.h"
#include "src/plugin/plugin_host.h"
#include "src/plugin/video/video_effect_pipeline.h"
#include "src/plugin/gpu/desktop_gpu_effect_renderer_adapter.h"
#include "src/render/local_video_render_input.h"
#include "src/render/qt_cpu_video_renderer.h"
#include "src/ui/app_icons.h"
#include "src/ui/frameless_dialog_frame.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEvent>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QSignalBlocker>
#include <QtCore/QTimer>
#include <QtGui/QFont>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QFrame>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <mutex>
#include <utility>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

constexpr int kDialogRadius = 12;
constexpr int kPreviewFirstFrameTimeoutMs = 5000;

void setFixedPixelFont(QWidget *w, int px, bool bold = false) {
    if (!w) {
        return;
    }
    QFont f = w->font();
    f.setPixelSize(px);
    f.setBold(bold);
    w->setFont(f);
}

QImage buildPresetGradientBackground(const QString &presetUri) {
    QColor start(QStringLiteral("#234e70"));
    QColor end(QStringLiteral("#4c86b5"));
    if (presetUri.contains(QStringLiteral("warm_office"))) {
        start = QColor(QStringLiteral("#6a4c3b"));
        end = QColor(QStringLiteral("#c28e6b"));
    } else if (presetUri.contains(QStringLiteral("mint_glass"))) {
        start = QColor(QStringLiteral("#1d5b4f"));
        end = QColor(QStringLiteral("#56ab91"));
    }
    QImage img(640, 360, QImage::Format_RGBA8888);
    QPainter p(&img);
    QLinearGradient grad(0, 0, img.width(), img.height());
    grad.setColorAt(0.0, start);
    grad.setColorAt(1.0, end);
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
            QFont f = font();
            f.setPixelSize(12);
            painter.setFont(f);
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
    : QDialog(parent)
    , _controller(controller
        ? std::move(controller)
        : std::make_shared<cohavora::plugin::VideoEffectController>()) {
    setObjectName(QStringLiteral("videoEffectsDialog"));
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint);
    setModal(false);

    _tone = Theme::effectiveTheme() == Theme::Theme::Dark
        ? Theme::Tone::Dark
        : Theme::Tone::Light;

    cohavora::plugin::PluginHost::Instance().RegisterBuiltinPlugins();

    buildUi();
    retranslateUi();
    applyThemeVisuals();
    updateActiveSummaryBadge();

    Theme::makeDialogAdaptive(*this, QSize(820, 560));
    setMinimumSize(680, 480);

    const QPointer<QWidget> titleBar(_titleBar);
    FramelessDialogFrameOptions frameOptions;
    frameOptions.radius = kDialogRadius;
    frameOptions.resizeMargin = 6;
    frameOptions.resizable = true;
    frameOptions.captionHitTest = [this, titleBar](QPoint point) {
        if (!titleBar || !titleBar->isVisibleTo(this)) {
            return false;
        }
        const QPoint local = titleBar->mapFrom(this, point);
        if (!titleBar->rect().contains(local)) {
            return false;
        }
        for (QWidget *child = titleBar->childAt(local); child && child != titleBar;
             child = child->parentWidget()) {
            if (qobject_cast<QAbstractButton *>(child) || child->focusPolicy() != Qt::NoFocus) {
                return false;
            }
        }
        return true;
    };
    installFramelessDialogFrame(*this, std::move(frameOptions));

    Theme::observeChanges(*this, [this]() {
        _tone = Theme::effectiveTheme() == Theme::Theme::Dark
            ? Theme::Tone::Dark
            : Theme::Tone::Light;
        applyThemeVisuals();
    });
}

VideoEffectsDialog::~VideoEffectsDialog() {
    stopPreview();
}

void VideoEffectsDialog::buildUi() {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // 1. Unified 48px Frameless Title Bar
    _titleBar = new QWidget(this);
    _titleBar->setObjectName(QStringLiteral("effectsDialogTitleBar"));
    _titleBar->setFixedHeight(48);
    auto *titleLayout = new QHBoxLayout(_titleBar);
    titleLayout->setContentsMargins(18, 0, 14, 0);
    titleLayout->setSpacing(10);

    _headerIconLabel = new QLabel(_titleBar);
    _headerIconLabel->setFixedSize(18, 18);
    _headerIconLabel->setAlignment(Qt::AlignCenter);
    titleLayout->addWidget(_headerIconLabel, 0, Qt::AlignVCenter);

    _titleLabel = new QLabel(_titleBar);
    setFixedPixelFont(_titleLabel, 15, true);
    titleLayout->addWidget(_titleLabel, 0, Qt::AlignVCenter);

    _activeBadgeLabel = new QLabel(_titleBar);
    _activeBadgeLabel->setObjectName(QStringLiteral("effectsStatusBadge"));
    setFixedPixelFont(_activeBadgeLabel, 11, false);
    _activeBadgeLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    _activeBadgeLabel->setFixedHeight(22);
    _activeBadgeLabel->setAlignment(Qt::AlignCenter);
    titleLayout->addWidget(_activeBadgeLabel, 0, Qt::AlignVCenter);

    titleLayout->addStretch(1);

    _closeButton = new QToolButton(_titleBar);
    _closeButton->setObjectName(QStringLiteral("effectsDialogCloseBtn"));
    _closeButton->setFixedSize(30, 30);
    _closeButton->setIconSize(QSize(14, 14));
    _closeButton->setCursor(Qt::PointingHandCursor);
    connect(_closeButton, &QToolButton::clicked, this, &QDialog::accept);
    titleLayout->addWidget(_closeButton);

    root->addWidget(_titleBar);

    // 2. Main Two-Column Content Area (Left: Live Preview, Right: Beauty/BG/Plugin Controls)
    auto *bodyWidget = new QWidget(this);
    auto *bodyLayout = new QHBoxLayout(bodyWidget);
    bodyLayout->setContentsMargins(18, 14, 18, 10);
    bodyLayout->setSpacing(16);

    // Left Column: Preview Card
    _previewCard = new QFrame(bodyWidget);
    _previewCard->setObjectName(QStringLiteral("effectsPreviewCard"));
    _previewCard->setMinimumWidth(330);
    _previewCard->setMaximumWidth(420);
    auto *previewCol = new QVBoxLayout(_previewCard);
    previewCol->setContentsMargins(14, 14, 14, 14);
    previewCol->setSpacing(10);

    _previewSurface = new EffectsLivePreviewSurface(_controller, _previewCard);
    previewCol->addWidget(_previewSurface, 1);

    _previewHintLabel = new QLabel(_previewCard);
    setFixedPixelFont(_previewHintLabel, 12, false);
    _previewHintLabel->setWordWrap(true);
    _previewHintLabel->hide();
    previewCol->addWidget(_previewHintLabel);

    auto *previewToolsRow = new QHBoxLayout();
    previewToolsRow->setContentsMargins(0, 2, 0, 0);
    previewToolsRow->setSpacing(8);

    _mirrorCheck = new QCheckBox(_previewCard);
    _mirrorCheck->setChecked(true);
    setFixedPixelFont(_mirrorCheck, 12, false);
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
    setFixedPixelFont(_resetAllBtn, 12, false);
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

    // 3. Footer Bar
    auto *footerBar = new QWidget(this);
    footerBar->setObjectName(QStringLiteral("effectsDialogFooter"));
    auto *footerLayout = new QHBoxLayout(footerBar);
    footerLayout->setContentsMargins(18, 8, 18, 14);
    footerLayout->setSpacing(12);

    _footerStatusLabel = new QLabel(footerBar);
    setFixedPixelFont(_footerStatusLabel, 12, false);
    _footerStatusLabel->setWordWrap(true);
    _footerStatusLabel->hide();
    footerLayout->addWidget(_footerStatusLabel, 1);

    footerLayout->addStretch(1);

    _doneButton = new QPushButton(footerBar);
    _doneButton->setObjectName(QStringLiteral("effectsDialogDoneBtn"));
    _doneButton->setCursor(Qt::PointingHandCursor);
    _doneButton->setFixedHeight(34);
    _doneButton->setMinimumWidth(96);
    _doneButton->setDefault(true);
    setFixedPixelFont(_doneButton, 13, true);
    connect(_doneButton, &QPushButton::clicked, this, &QDialog::accept);
    footerLayout->addWidget(_doneButton);

    root->addWidget(footerBar);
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
    _footerStatusLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
        .arg(Theme::color(isError ? Theme::ColorRole::Danger : Theme::ColorRole::TextSecondary).name()));
    _footerStatusLabel->setText(message);
    _footerStatusLabel->show();
}

void VideoEffectsDialog::done(int result) {
    stopPreview();
    QDialog::done(result);
}

void VideoEffectsDialog::changeEvent(QEvent *event) {
    QDialog::changeEvent(event);
    if (event && event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
}

void VideoEffectsDialog::hideEvent(QHideEvent *event) {
    QDialog::hideEvent(event);
    if (_previewSurface) {
        _previewSurface->setTimerPaused(true);
    }
}

void VideoEffectsDialog::showEvent(QShowEvent *event) {
    QDialog::showEvent(event);
    if (_previewSurface) {
        _previewSurface->setTimerPaused(false);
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
    const QColor accent = Theme::color(Theme::ColorRole::Accent);
    const QColor textMuted = Theme::color(Theme::ColorRole::TextSecondary);
    const QColor surfaceAlt = Theme::color(Theme::ColorRole::SurfaceAlt);
    const QColor border = Theme::color(Theme::ColorRole::Border);
    QColor fg = active ? accent : textMuted;
    QColor bg = surfaceAlt;
    QColor badgeBorder = border;
    if (active) {
        bg = accent;
        bg.setAlphaF(0.14);
        badgeBorder = accent;
        badgeBorder.setAlphaF(0.35);
    }
    _activeBadgeLabel->setStyleSheet(QStringLiteral(
        "QLabel { color: %1; background: %2; border: 1px solid %3; border-radius: 11px;"
        "  padding: 0px 9px; font-weight: %4; }")
        .arg(
            fg.name(QColor::HexArgb),
            bg.name(QColor::HexArgb),
            badgeBorder.name(QColor::HexArgb),
            active ? QStringLiteral("600") : QStringLiteral("500")));
}

void VideoEffectsDialog::applyThemeVisuals() {
    Theme::setTone(*this, _tone);
    Theme::applySurfacePalette(*this, _tone);
    Theme::styleChoiceControls(*this, _tone);

    if (_panel) {
        _panel->setTone(_tone);
    }
    if (_headerIconLabel) {
        _headerIconLabel->setPixmap(
            Theme::icon(Theme::Icon::Sparkle, Theme::ColorRole::Accent).pixmap(16, 16));
    }
    if (_closeButton) {
        _closeButton->setIcon(Theme::icon(Theme::Icon::Close, Theme::ColorRole::TextSecondary));
    }

    const QString winBg = Theme::color(Theme::ColorRole::Window).name();
    const QString surface = Theme::color(Theme::ColorRole::Surface).name();
    const QString border = Theme::color(Theme::ColorRole::Border).name();
    const QString hover = Theme::color(Theme::ColorRole::Hover).name();
    const QString text = Theme::color(Theme::ColorRole::Text).name();
    const QString textSec = Theme::color(Theme::ColorRole::TextSecondary).name();
    const QString accent = Theme::color(Theme::ColorRole::Accent).name();
    const QString accentHover = Theme::color(Theme::ColorRole::AccentHover).name();
    const QString onAccent = Theme::color(Theme::ColorRole::OnAccent).name();

    setStyleSheet(QStringLiteral(
        "QDialog#videoEffectsDialog { background: %1; color: %5; }"
        "QWidget#effectsDialogTitleBar { background: %2; border-bottom: 1px solid %3; }"
        "QWidget#effectsDialogFooter { background: %1; border-top: 1px solid %3; }"
        "QFrame#effectsPreviewCard { background: %2; border: 1px solid %3; border-radius: 10px; }"
        "QToolButton#effectsDialogCloseBtn { background: transparent; border: none; border-radius: 7px; }"
        "QToolButton#effectsDialogCloseBtn:hover { background: %4; }"
        "QPushButton#effectsResetAllBtn { background: %2; color: %5; border: 1px solid %3; border-radius: 8px; padding: 0 12px; }"
        "QPushButton#effectsResetAllBtn:hover { background: %4; border-color: %6; }"
        "QPushButton#effectsDialogDoneBtn { background: %6; color: %8; border: none; border-radius: 8px; padding: 0 18px; }"
        "QPushButton#effectsDialogDoneBtn:hover { background: %7; }")
        .arg(winBg, surface, border, hover, text, accent, accentHover, onAccent));

    if (_titleLabel) {
        _titleLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(text));
    }
    if (_previewHintLabel) {
        _previewHintLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(textSec));
    }
    updateActiveSummaryBadge();
}

void VideoEffectsDialog::retranslateUi() {
    const QString title = QCoreApplication::translate("MeetingUI", "Beauty & Video Effects");
    setWindowTitle(title);
    if (_titleLabel) {
        _titleLabel->setText(title);
    }
    if (_closeButton) {
        _closeButton->setToolTip(QCoreApplication::translate("MeetingUI", "Close"));
    }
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
