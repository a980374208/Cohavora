// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/media/uplink_noise_suppressor.h"
#include "src/plugin/video/video_effect_controller.h"
#include "src/ui/app_theme.h"
#include "src/ui/effects/effects_schema_form_widget.h"
#include "src/ui/effects/plugin_catalog_model.h"
#include "src/ui/effects/virtual_bg_list_model.h"

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtGui/QIcon>
#include <QtWidgets/QWidget>

#include <array>
#include <functional>
#include <vector>

class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QListView;
class QPushButton;
class QScrollArea;
class QSlider;
class QStackedWidget;

namespace MeetingUI {

class PluginCatalogDelegate;
class VirtualBgItemDelegate;

class VideoEffectsPanelWidget final : public QWidget {
    Q_OBJECT
public:
    enum class SectionTab {
        Background = 0,
        BeautyAndReshape = 1,
        AudioAndPlugins = 2,
    };

    enum class AudioDenoiseUiMode {
        Off = 0,
        Rnnoise = 1,
        Gtcrn = 2,
        Plugin = 3,
    };

    using ConfigJsonCallback = std::function<void(const QString &configJson)>;
    using SchemaProviderFn = std::function<QString(const QString &pluginId)>;

    explicit VideoEffectsPanelWidget(QWidget *parent = nullptr);
    ~VideoEffectsPanelWidget() override;

    // Video effect configuration (C++ struct + JSON bridge).
    void setConfig(const cohavora::plugin::VideoEffectConfig &config);
    cohavora::plugin::VideoEffectConfig config() const { return _config; }
    bool setConfigJson(const QString &json);
    QString configJson() const;

    // Optional direct controller / callback bindings for W3B-DT.
    void bindVideoEffectController(cohavora::plugin::VideoEffectController *controller);
    void setConfigChangeCallback(ConfigJsonCallback callback);
    void setSchemaProvider(SchemaProviderFn provider);

    // Virtual background items.
    void setPresetVirtualBackgrounds(const std::vector<VirtualBgItem> &presets);
    void addCustomVirtualBackground(const QString &filePath, const QString &title = {});

    // AI Audio Denoise mode.
    static livekit::NoiseSuppressionMode ResolveNoiseSuppressionMode(
        AudioDenoiseUiMode mode,
        const QString &pluginId = {}) noexcept;
    static AudioDenoiseUiMode ToAudioDenoiseUiMode(
        bool noiseSuppressionEnabled,
        livekit::NoiseSuppressionMode mode,
        const QString &pluginId = {}) noexcept;
    void setAudioDenoiseMode(AudioDenoiseUiMode mode, const QString &pluginId = {});
    AudioDenoiseUiMode audioDenoiseMode() const { return _audioMode; }
    void setAudioDiagnosticsSummary(const QString &summary);
    void setVideoDiagnosticsSummary(const QString &summary);
    void setImportInProgress(bool inProgress);
    bool isImportInProgress() const noexcept { return _importInProgress; }

    // Plugin catalog & JSON Schema dynamic form.
    void setCatalogJson(
        const QString &catalogJson,
        bool globalSafeMode = false,
        const QStringList &quarantinedPluginIds = {});
    void syncCatalogFromPluginHost();
    void setSelectedPluginSchemaJson(
        const QString &pluginId,
        const QString &schemaJson,
        const QString &currentParamsJson = {});
    void setE2eeRequired(bool required);
    bool isE2eeRequired() const { return _e2eeRequired; }

    // Section switching & presentation.
    void setCurrentSection(SectionTab tab);
    SectionTab currentSection() const;
    void setAudioSectionVisible(bool visible);
    bool isAudioSectionVisible() const noexcept { return _audioSectionVisible; }
    void setTone(AppTheme::Tone tone);
    void setHandleFilePickersInternally(bool enabled) { _handleFilePickersInternally = enabled; }

    VirtualBgListModel *virtualBgModel() const { return _bgModel; }
    PluginCatalogModel *pluginCatalogModel() const { return _pluginModel; }
    EffectsSchemaFormWidget *schemaFormWidget() const { return _schemaForm; }

public slots:
    void resetBeauty();
    void resetReshape();
    void resetAllEffects();

signals:
    void configChanged(const cohavora::plugin::VideoEffectConfig &config);
    void configJsonChanged(const QString &configJson);
    void audioDenoiseModeChanged(
        MeetingUI::VideoEffectsPanelWidget::AudioDenoiseUiMode mode,
        const QString &pluginId);
    void pluginActivationRequested(const QString &pluginId, bool active);
    void pluginParamsChanged(const QString &pluginId, const QString &paramsJson);
    void pluginSchemaRequested(const QString &pluginId);
    void catalogRefreshRequested();
    void importChvpackRequested(const QString &filePath);
    void customBackgroundImageRequested();
    void customBackgroundImageSelected(const QString &filePath);

protected:
    void showEvent(QShowEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    struct SliderRow {
        QLabel *titleLabel = nullptr;
        QLabel *valueLabel = nullptr;
        QSlider *slider = nullptr;
        float minValue = 0.0f;
        float maxValue = 1.0f;
        bool signedRange = false;
    };

    enum class CachedIconSlot : std::size_t {
        Background = 0,
        Beauty = 1,
        Plugins = 2,
        Refresh = 3,
        Import = 4,
        Count = 5,
    };

    void buildUi();
    QWidget *buildBackgroundPage();
    QWidget *buildBeautyReshapePage();
    QWidget *buildAudioPluginsPage();
    SliderRow createSliderRow(
        QWidget *parent,
        const QString &label,
        float minVal,
        float maxVal,
        bool signedRange,
        const std::function<void(float)> &onChanged);
    void setSliderRowValue(const SliderRow &row, float value);

    void syncControlsFromConfig();
    void emitConfigUpdated();
    void onBgItemSelected(const VirtualBgItem &item);
    void handleCustomImagePickerTrigger();
    void handleImportChvpackTrigger();
    void onPluginSelectionChanged();
    void rebuildCachedIcons();
    void clearCachedIcons();
    void applyToneStyles();
    void retranslateUi();

    cohavora::plugin::VideoEffectConfig _config{};
    cohavora::plugin::VideoEffectController *_controller = nullptr;
    ConfigJsonCallback _configCallback;
    SchemaProviderFn _schemaProvider;
    AudioDenoiseUiMode _audioMode = AudioDenoiseUiMode::Gtcrn;
    QString _audioPluginId;
    QString _selectedSchemaPluginId;
    QString _pendingAudioDiagnostics;
    QString _pendingVideoDiagnostics;
    QString _lastCatalogJson;
    bool _lastCatalogSafeMode = false;
    QStringList _lastCatalogQuarantinedIds;
    bool _e2eeRequired = false;
    bool _audioSectionVisible = true;
    bool _updatingUi = false;
    bool _pendingUiSync = false;
    bool _handleFilePickersInternally = true;
    bool _importInProgress = false;
    AppTheme::Tone _tone = AppTheme::Tone::Light;

    std::array<QIcon, static_cast<std::size_t>(CachedIconSlot::Count)> _iconCache;
    bool _iconCacheBuilt = false;
    AppTheme::Tone _iconCacheTone = AppTheme::Tone::Light;

    // Header segmented tabs
    std::array<QPushButton *, 3> _tabButtons{};
    QStackedWidget *_pages = nullptr;

    // Page 1: Virtual Background
    QListView *_bgListView = nullptr;
    VirtualBgListModel *_bgModel = nullptr;
    VirtualBgItemDelegate *_bgDelegate = nullptr;
    SliderRow _blurStrengthRow{};
    SliderRow _edgeFeatherRow{};
    QPushButton *_addBgButton = nullptr;
    QPushButton *_removeBgButton = nullptr;
    QLabel *_bgHintLabel = nullptr;

    // Page 2: Beauty & 8-Dim Reshape
    QScrollArea *_beautyScroll = nullptr;
    QFrame *_beautyCard = nullptr;
    QLabel *_beautyCardTitle = nullptr;
    QCheckBox *_beautyEnabledCheck = nullptr;
    QLabel *_lutPresetLabel = nullptr;
    QComboBox *_lutPresetCombo = nullptr;
    SliderRow _smoothRow{};
    SliderRow _whitenRow{};
    SliderRow _rosinessRow{};
    SliderRow _sharpenRow{};
    SliderRow _lutStrengthRow{};
    SliderRow _backlightRow{};
    SliderRow _underEyeRow{};
    QLabel *_fineRetouchLabel = nullptr;
    SliderRow _teethWhitenRow{};
    SliderRow _eyeBrightenRow{};
    SliderRow _nasolabialRow{};
    QLabel *_videoDiagLabel = nullptr;
    QPushButton *_resetBeautyButton = nullptr;

    QFrame *_reshapeCard = nullptr;
    QLabel *_reshapeCardTitle = nullptr;
    QCheckBox *_reshapeEnabledCheck = nullptr;
    QLabel *_maxFacesLabel = nullptr;
    QComboBox *_maxFacesCombo = nullptr;
    SliderRow _slimFaceRow{};
    SliderRow _jawSlimRow{};
    SliderRow _chinLengthRow{};
    SliderRow _eyeEnlargeRow{};
    SliderRow _noseSlimRow{};
    SliderRow _mouthWidthRow{};
    SliderRow _foreheadRow{};
    SliderRow _browLiftRow{};
    QPushButton *_resetReshapeButton = nullptr;
    QPushButton *_resetAllButton = nullptr;

    // Page 3: Audio Denoise & Plugins
    QScrollArea *_pluginsScroll = nullptr;
    QFrame *_audioCard = nullptr;
    QLabel *_audioCardTitle = nullptr;
    QLabel *_audioModeLabel = nullptr;
    QComboBox *_audioModeCombo = nullptr;
    QLabel *_audioDiagLabel = nullptr;

    QFrame *_pluginCard = nullptr;
    QLabel *_pluginCardTitle = nullptr;
    QLabel *_e2eeBadgeLabel = nullptr;
    QPushButton *_importPackButton = nullptr;
    QPushButton *_refreshCatalogButton = nullptr;
    QListView *_pluginListView = nullptr;
    PluginCatalogModel *_pluginModel = nullptr;
    PluginCatalogDelegate *_pluginDelegate = nullptr;
    QLabel *_pluginStatusLabel = nullptr;

    QFrame *_schemaCard = nullptr;
    QLabel *_schemaCardTitle = nullptr;
    EffectsSchemaFormWidget *_schemaForm = nullptr;
};

} // namespace MeetingUI
