// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/plugin/video/video_effect_controller.h"
#include "src/ui/app_theme.h"
#include "src/ui/effects/video_effects_panel_widget.h"
#include "src/ui/window/app_dialog.h"

#include <QtCore/QString>

#include <memory>

class QEvent;
class QLabel;
class QPushButton;

namespace livekit {
class IVideoFrameInterceptor;
} // namespace livekit

namespace cohavora::plugin {
class VideoEffectPipeline;
} // namespace cohavora::plugin

namespace MeetingUI {

std::shared_ptr<livekit::IVideoFrameInterceptor> createDesktopVideoEffectFrameInterceptor(
    std::shared_ptr<cohavora::plugin::VideoEffectController> controller,
    std::shared_ptr<cohavora::plugin::VideoEffectPipeline> *outPipeline = nullptr);

void syncVideoEffectPipelineBackground(
    cohavora::plugin::VideoEffectPipeline *pipeline,
    const cohavora::plugin::VideoEffectConfig &config);

class VideoEffectsDialog final : public MeetingUI::Window::AppDialog {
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

protected:
    void changeEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void retranslateUi() override;

private:
    void buildUi();
    void applyThemeVisuals();
    void updateActiveSummaryBadge();
    void syncPipelinesBackground();

    std::shared_ptr<cohavora::plugin::VideoEffectController> _controller;
    std::shared_ptr<cohavora::plugin::VideoEffectPipeline> _externalPipeline;

    AppTheme::Tone _tone = AppTheme::Tone::Light;

    QLabel *_headerIconLabel = nullptr;
    QLabel *_activeBadgeLabel = nullptr;

    VideoEffectsPanelWidget *_panel = nullptr;

    QLabel *_footerStatusLabel = nullptr;
    QPushButton *_resetAllBtn = nullptr;
    QPushButton *_doneButton = nullptr;
};

} // namespace MeetingUI
