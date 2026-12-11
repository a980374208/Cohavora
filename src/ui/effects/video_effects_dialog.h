// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/plugin/video/video_effect_controller.h"
#include "src/ui/app_theme.h"
#include "src/ui/camera_device_discovery.h"
#include "src/ui/effects/video_effects_panel_widget.h"

#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtWidgets/QDialog>

#include <cstdint>
#include <memory>

class QCheckBox;
class QEvent;
class QFrame;
class QLabel;
class QPushButton;
class QToolButton;

namespace livekit {
class IVideoFrameInterceptor;
class VideoSource;
} // namespace livekit

namespace cohavora::plugin {
class VideoEffectPipeline;
} // namespace cohavora::plugin

namespace MeetingUI {

class EffectsLivePreviewSurface;

std::shared_ptr<livekit::IVideoFrameInterceptor> createDesktopVideoEffectFrameInterceptor(
    std::shared_ptr<cohavora::plugin::VideoEffectController> controller,
    std::shared_ptr<cohavora::plugin::VideoEffectPipeline> *outPipeline = nullptr);

void syncVideoEffectPipelineBackground(
    cohavora::plugin::VideoEffectPipeline *pipeline,
    const cohavora::plugin::VideoEffectConfig &config);

class VideoEffectsDialog final : public QDialog {
    Q_OBJECT
public:
    explicit VideoEffectsDialog(
        std::shared_ptr<cohavora::plugin::VideoEffectController> controller,
        QWidget *parent = nullptr);
    ~VideoEffectsDialog() override;

    [[nodiscard]] VideoEffectsPanelWidget *panel() const noexcept { return _panel; }
    [[nodiscard]] std::shared_ptr<cohavora::plugin::VideoEffectController> controller() const noexcept {
        return _controller;
    }

    // Bind an external pipeline (e.g. MeetingCoordinator::videoEffectPipeline() or
    // SettingsDialog's preview pipeline) so virtual background images stay synced.
    void setExternalPipeline(std::shared_ptr<cohavora::plugin::VideoEffectPipeline> pipeline);

    // Zero-conflict tap onto an already-capturing VideoSource (meeting camera ON or Settings preview ON).
    void attachExternalVideoSource(
        std::shared_ptr<livekit::VideoSource> source,
        const QString &captionHint = {});

    // Standalone local camera preview when meeting camera is OFF or Settings preview is inactive.
    void startStandaloneCameraPreview(
        const QString &preferredDeviceId = {},
        int width = 1280,
        int height = 720,
        int fps = 30,
        const QString &captionHint = {});

    void stopPreview();

    void setMirrored(bool mirrored);
    [[nodiscard]] bool isMirrored() const noexcept;

    void setE2eeRequired(bool required);
    void setImportInProgress(bool inProgress);
    [[nodiscard]] bool isImportInProgress() const noexcept;
    void showStatusFeedback(const QString &message, bool isError = false);

public slots:
    void done(int result) override;

signals:
    void configJsonChanged(const QString &configJson);
    void audioDenoiseModeChanged(
        MeetingUI::VideoEffectsPanelWidget::AudioDenoiseUiMode mode,
        const QString &pluginId);
    void importChvpackRequested(const QString &filePath);
    void pluginActivationRequested(const QString &pluginId, bool active);
    void catalogRefreshRequested();
    void mirrorChanged(bool mirrored);

protected:
    void changeEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void buildUi();
    void applyThemeVisuals();
    void retranslateUi();
    void updateActiveSummaryBadge();
    void syncPipelinesBackground();

    std::shared_ptr<cohavora::plugin::VideoEffectController> _controller;
    std::shared_ptr<cohavora::plugin::VideoEffectPipeline> _externalPipeline;
    CameraDeviceDiscovery::Request _cameraDiscoveryReq;
    std::uint64_t _discoveryGeneration = 0;

    AppTheme::Tone _tone = AppTheme::Tone::Light;

    QWidget *_titleBar = nullptr;
    QLabel *_headerIconLabel = nullptr;
    QLabel *_titleLabel = nullptr;
    QLabel *_activeBadgeLabel = nullptr;
    QToolButton *_closeButton = nullptr;

    QFrame *_previewCard = nullptr;
    EffectsLivePreviewSurface *_previewSurface = nullptr;
    QLabel *_previewHintLabel = nullptr;
    QCheckBox *_mirrorCheck = nullptr;
    QPushButton *_resetAllBtn = nullptr;

    VideoEffectsPanelWidget *_panel = nullptr;

    QLabel *_footerStatusLabel = nullptr;
    QPushButton *_doneButton = nullptr;
};

} // namespace MeetingUI
