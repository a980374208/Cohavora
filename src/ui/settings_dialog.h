// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "src/telemetry/ui_timing_measurement.h"

#include "src/net/session_manager.h"
#include "src/ui/camera_device_discovery.h"
#include "src/ui/window/app_dialog.h"

#include <QtCore/QHash>
#include <QtCore/QPoint>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QVector>
#include <array>
#include <memory>
#include <vector>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QFileDialog;
class QFrame;
class QHideEvent;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QListView;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QShowEvent;
class QSlider;
class QStackedWidget;
class QTimer;
class QToolButton;

namespace OpenMeeting {
template <typename T> class QtCallbackGate;
class AgentCoordinator;
}
namespace livekit { class VideoSource; struct VideoEncoderCapabilities; }
namespace cohavora::plugin { class VideoEffectController; }
namespace Cohavora::Update { class UpdateService; }

namespace MeetingUI {

class AudioDeviceTestController;
class CameraPreviewWidget;
class CopilotSettingsPage;
class EffectsSchemaFormWidget;
class SettingsNavModel;
class ThemeGalleryModel;
class TranslationPackDownloader;
class VideoEffectsDialog;

class SettingsDialog final : public MeetingUI::Window::AppDialog {
	Q_OBJECT

public:
	enum class Page {
		General = 0,
		Video,
		Audio,
		Security,
		Copilot,
		About,
	};

	void setAgentCoordinator(OpenMeeting::AgentCoordinator *coordinator);

	explicit SettingsDialog(
		OpenMeeting::SessionManager &session,
		QWidget *parent = nullptr,
		CameraDeviceDiscovery::Clock::time_point clickedAt = CameraDeviceDiscovery::Clock::now());
	~SettingsDialog() override;

	OpenMeeting::MediaPreferences preferences() const;
	QString selectedCameraDeviceId() const;
	QString selectedMicrophoneDeviceId() const;
	QString selectedSpeakerDeviceId() const;
	QWidget *videoPreviewHost() const;

	void showPage(Page page);
	Page currentPage() const;
	void setCopilotSubTab(int index);
	int currentCopilotSubTab() const;
	void setPreferences(const OpenMeeting::MediaPreferences &preferences);
	void setVideoPreviewWidget(QWidget *previewWidget);
	void setMeetingCameraSource(std::shared_ptr<livekit::VideoSource> source);
	[[nodiscard]] std::shared_ptr<livekit::VideoSource> meetingCameraSource() const { return _meetingCameraSource.lock(); }
	void dismissOwnedPopupsAndModals();

public slots:
	void done(int result) override;
	void refreshDevices();
	void setMicrophoneLevel(float normalizedLevel);
	void setMicrophoneTestActive(bool active);
	void setSpeakerTestActive(bool active);
	void setVideoPreviewMessage(const QString &message, bool error = false);

signals:
	void preferencesEdited(const OpenMeeting::MediaPreferences &preferences);
	void cameraSelectionChanged(
		const QString &deviceId,
		int captureWidth,
		int captureHeight,
		int captureFps);
	void cameraPreviewRequested(
		const QString &deviceId,
		int captureWidth,
		int captureHeight,
		int captureFps);
	void cameraPreviewStopped();
	void microphoneSelectionChanged(const QString &deviceId);
	void speakerSelectionChanged(const QString &deviceId);
	void microphoneTestStarted(const QString &deviceId);
	void microphoneTestStopped();
	void speakerTestRequested(const QString &deviceId);
	void languageChanged();
	void diagnosticConsoleRequested();
	void installerStarted();
	void restartApplicationRequested();

protected:
	bool event(QEvent *event) override;
	void closeEvent(QCloseEvent *event) override;
	void changeEvent(QEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	void retranslateUi() override;
	bool eventFilter(QObject *watched, QEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;

private:
	friend class SettingsDialogInspectionAccess;
	struct VideoFormat {
		int width = 0;
		int height = 0;
		int fps = 0;
	};
	struct RetranslateBinding {
		QPointer<QWidget> widget;
		const char *key = nullptr;
	};

	void buildUi();
	void syncMinimumDialogSize();
	void bindTranslatedText(QWidget *widget, const char *key);
	void bindCardTitle(QFrame *card, const char *key);
	void refreshEncoderCapabilitiesIfVisible();
	void applyVideoEncoderCapabilities(const livekit::VideoEncoderCapabilities &capabilities);
	void syncVideoCodecChoices(const QString &cameraCodec, const QString &screenShareCodec);
	void updateScreenShareResolutionCeilingUi();
	QWidget *buildGeneralPage();
	QWidget *buildVideoPage();
	QWidget *buildAudioPage();
	QWidget *buildSecurityPage();
	QWidget *buildCopilotPage();
	QWidget *buildAboutPage();
	void syncWorkspaceModeControls();
	void syncUpdateControls();
	void syncThemeControls();
	void handleDroppedThemeFile(const QString &filePath);
	void importWallpaperFromPath(const QString &imagePath);
	void setCustomThemeFeedback(const QString &message, Style::SemanticState state);
	void syncNavigationHeader();
	void filterNavigation(const QString &query);
	void selectNavigationRow(int row);
	int currentNavigationRow() const;
	void refreshDialogThemeVisuals();
	void syncSecurityControls();
	void commitSecurityPreferences();
	void updateSecurityKeyControls();
	void saveSecurityKey();
	void clearSecurityEditor();
	void handleChangePassword();
	void syncAccountPasswordCard();
	void connectPreferenceControls();
	void connectDeviceControllers();
	void prepareDevicePlaceholders();
	void startDeviceDiscovery(bool forceRefresh);
	void applyVideoDevices(const CameraDeviceDiscovery::Devices &devices);
	void cancelDeviceDiscovery();
	void rebuildResolutionChoices(const OpenMeeting::MediaPreferences &preferences);
	int defaultFormatIndex(const QVector<VideoFormat> &formats) const;
	VideoFormat selectedVideoFormat() const;
	void syncJoinPreferenceControls(QCheckBox *source);
	void updateMirrorControls();
	void updateHighDefinitionControls();
	void updateScreenSharePresentationControls();
	void updateNoiseSuppressionControls();
	void updateAudioDenoiseAdvancedLabels();
	void installAudioDenoiseSchemaEventFilters();
	void openVideoEffectsDialog();
	void updateVideoEffectsSummaryUi();
	void commitPreferences(bool screenShareResolutionChosen = false);
	void emitCameraSelection();
	void requestPreviewIfVisible();
	[[nodiscard]] bool hasActiveOwnedModalOrPopup() const;
	void scheduleDeferredSelfDelete(int delayMs);

	OpenMeeting::SessionManager &_session;
	CameraDeviceDiscovery *_cameraDiscovery = &CameraDeviceDiscovery::Instance();
	CameraDeviceDiscovery::Request _cameraRequest;
	std::shared_ptr<OpenMeeting::QtCallbackGate<SettingsDialog>> _cameraCallbacks;
	CameraDeviceDiscovery::Clock::time_point _clickedAt;
	std::shared_ptr<livekit::diagnostic::UiTimingMeasurement> _paintTiming;
	bool _firstPaintScheduled = false;
	bool _firstPaintReported = false;
	bool _forceDeviceRefresh = false;
	bool _videoDevicesReady = false;
	bool _videoEncoderCapabilitiesReady = false;
	std::shared_ptr<const livekit::VideoEncoderCapabilities> _videoEncoderCapabilities;
	QString _videoCodecBackend;
	bool _videoCodecChoicesDirty = true;
	QPointer<QFileDialog> _importThemeFileDialog;
	QPointer<QFileDialog> _wallpaperFileDialog;
	bool _deferredSelfDeletePending = false;
	bool _closed = false;
	QListView *_navigation = nullptr;
	SettingsNavModel *_navigationModel = nullptr;
	QStackedWidget *_pages = nullptr;
	QLabel *_pageHeaderLabel = nullptr;
	QLabel *_sidebarTitleLabel = nullptr;
	QLabel *_aboutVersionLabel = nullptr;
	QLineEdit *_searchEdit = nullptr;
	QPushButton *_closeButton = nullptr;
	std::array<QPushButton *, 4> _themeSwatchButtons{};
	std::vector<RetranslateBinding> _textBindings;
	bool _retranslating = false;

	QComboBox *_visualEffectCombo = nullptr;
	QLabel *_workspaceModeDescLabel = nullptr;
	QPushButton *_workspaceMeetingModeBtn = nullptr;
	QPushButton *_workspaceChannelModeBtn = nullptr;
	QFrame *_workspaceModeRestartBanner = nullptr;
	QLabel *_workspaceModeRestartLabel = nullptr;
	QPushButton *_workspaceModeRestartBtn = nullptr;
	ThemeGalleryModel *_themeGalleryModel = nullptr;
	QListView *_themeGalleryView = nullptr;
	QFrame *_crashFallbackBanner = nullptr;
	QLabel *_crashFallbackLabel = nullptr;
	QPushButton *_crashFallbackDismissBtn = nullptr;
	QPushButton *_importThemeBtn = nullptr;
	QPushButton *_pasteShareCodeBtn = nullptr;
	QPushButton *_wallpaperToggleBtn = nullptr;
	QPushButton *_clearCustomThemeBtn = nullptr;
	QWidget *_shareCodeRow = nullptr;
	QLineEdit *_shareCodeEdit = nullptr;
	QPushButton *_applyShareCodeBtn = nullptr;
	QFrame *_wallpaperPanel = nullptr;
	QLabel *_wallpaperTitleLabel = nullptr;
	QLineEdit *_wallpaperPathEdit = nullptr;
	QPushButton *_wallpaperBrowseBtn = nullptr;
	QLabel *_wallpaperBlurLabel = nullptr;
	QSlider *_wallpaperBlurSlider = nullptr;
	QLabel *_wallpaperBlurValueLabel = nullptr;
	QLabel *_wallpaperBrightnessLabel = nullptr;
	QSlider *_wallpaperBrightnessSlider = nullptr;
	QLabel *_wallpaperBrightnessValueLabel = nullptr;
	QLabel *_wallpaperOverlayLabel = nullptr;
	QComboBox *_wallpaperOverlayCombo = nullptr;
	QCheckBox *_wallpaperRepelCheck = nullptr;
	QPushButton *_applyWallpaperBtn = nullptr;
	uint64_t _activeThemeImportJobId = 0;
	QLabel *_panelOpacityLabel = nullptr;
	QSlider *_panelOpacitySlider = nullptr;
	QLabel *_panelOpacityValueLabel = nullptr;
	QTimer *_capabilityTimer = nullptr;
	QTimer *_panelOpacityPersistTimer = nullptr;
	QLabel *_customThemeStatusLabel = nullptr;
	QComboBox *_languageCombo = nullptr;
	QLabel *_languageStatusLabel = nullptr;
	TranslationPackDownloader *_translationDownloader = nullptr;
	QComboBox *_participantNameDisplayCombo = nullptr;
	QCheckBox *_generalCamera = nullptr;
	QCheckBox *_generalMicrophone = nullptr;
	QCheckBox *_generalSpeaker = nullptr;
	QCheckBox *_quitOnClose = nullptr;
	QCheckBox *_showActiveSpeaker = nullptr;
	QCheckBox *_showLiveCaptions = nullptr;
	QCheckBox *_stayWhenLocked = nullptr;
	QCheckBox *_continuousStatsSampling = nullptr;
	QCheckBox *_inMeetingVisualEffects = nullptr;
	QComboBox *_screenSharePresentationMode = nullptr;
	QCheckBox *_screenShareExcludeSelfWindows = nullptr;
	QCheckBox *_screenShareShowRegionBorder = nullptr;
	QCheckBox *_screenShareAutoCollapseToolbar = nullptr;
	QCheckBox *_screenShareShowFloatingVideo = nullptr;
	QComboBox *_screenShareFloatingVideoMode = nullptr;
	QLabel *_screenShareCapabilityHint = nullptr;

	QFrame *_previewHost = nullptr;
	QLabel *_previewMessage = nullptr;
	CameraPreviewWidget *_cameraPreview = nullptr;
	std::weak_ptr<livekit::VideoSource> _meetingCameraSource;
	QComboBox *_cameraCombo = nullptr;
	QComboBox *_resolutionCombo = nullptr;
	QComboBox *_cameraCodecCombo = nullptr;
	QComboBox *_screenShareCodecCombo = nullptr;
	QComboBox *_videoEncoderCombo = nullptr;
	QToolButton *_videoEncoderHintIcon = nullptr;
	QComboBox *_screenShareResolutionCombo = nullptr;
	QLabel *_screenShareResolutionHint = nullptr;
	QComboBox *_screenShareFpsCombo = nullptr;
	QComboBox *_receiveResolutionMatchCombo = nullptr;
	QCheckBox *_videoCamera = nullptr;
	QCheckBox *_showChannelCameraBtn = nullptr;
	QCheckBox *_highDefinition = nullptr;
	QCheckBox *_mirrorEnabled = nullptr;
	QRadioButton *_localMirror = nullptr;
	QRadioButton *_remoteMirror = nullptr;
	QLabel *_effectsSummaryLabel = nullptr;
	QPushButton *_openEffectsDialogBtn = nullptr;
	QPointer<VideoEffectsDialog> _effectsDialog;
	std::shared_ptr<cohavora::plugin::VideoEffectController> _effectsController;
	QString _audioDenoisePluginId;
	QString _audioDenoiseOptionsJson;
	QString _audioDenoiseSchemaJson;

	QComboBox *_speakerCombo = nullptr;
	QComboBox *_microphoneCombo = nullptr;
	QPushButton *_speakerTestButton = nullptr;
	QPushButton *_microphoneTestButton = nullptr;
	QProgressBar *_microphoneLevel = nullptr;
	QLabel *_audioStatus = nullptr;
	QCheckBox *_audioMicrophone = nullptr;
	QCheckBox *_audioSpeaker = nullptr;
	QCheckBox *_pushToTalk = nullptr;
	QCheckBox *_echoCancellation = nullptr;
	QCheckBox *_noiseSuppression = nullptr;
	QComboBox *_noiseSuppressionModeCombo = nullptr;
	QLabel *_noiseSuppressionBackendHint = nullptr;
	QCheckBox *_autoGainControl = nullptr;
	QPushButton *_audioDenoiseAdvancedToggleBtn = nullptr;
	QWidget *_audioDenoiseAdvancedBody = nullptr;
	QLabel *_audioDenoiseAdvancedTitle = nullptr;
	QLabel *_audioDenoiseAdvancedHint = nullptr;
	QPushButton *_audioDenoiseResetBtn = nullptr;
	EffectsSchemaFormWidget *_audioDenoiseSchemaForm = nullptr;
	AudioDeviceTestController *_audioTestController = nullptr;

	QCheckBox *_quickE2ee = nullptr;
	QCheckBox *_screenShareE2ee = nullptr;
	QCheckBox *_meetingDetailsE2ee = nullptr;
	QCheckBox *_allE2ee = nullptr;
	QCheckBox *_persistEncryptedHistory = nullptr;
	QLineEdit *_e2eeKey = nullptr;
	QPushButton *_e2eeSaveKey = nullptr;
	QPushButton *_e2eeClearKey = nullptr;
	QWidget *_passwordCard = nullptr;
	QPushButton *_passwordToggleBtn = nullptr;
	QWidget *_passwordBody = nullptr;
	QLineEdit *_pwdCurrentEdit = nullptr;
	QLineEdit *_pwdNewEdit = nullptr;
	QLineEdit *_pwdConfirmEdit = nullptr;
	QLabel *_pwdStatusLabel = nullptr;
	QPushButton *_pwdSubmitBtn = nullptr;
	bool _updatingPassword = false;

	CopilotSettingsPage *_copilotPage = nullptr;
	QLabel *_e2eeStatus = nullptr;
	Cohavora::Update::UpdateService *_updateService = nullptr;
	QPushButton *_updateCheck = nullptr;
	QPushButton *_diagnosticConsoleBtn = nullptr;
	QPushButton *_updateAction = nullptr;
	QPushButton *_updateCancel = nullptr;
	QLabel *_updateStatus = nullptr;
	QLabel *_updateNotes = nullptr;
	QProgressBar *_updateProgress = nullptr;

	QHash<QString, QVector<VideoFormat>> _cameraFormats;
	bool _usingExternalPreview = false;
	bool _updatingUi = false;
	bool _microphoneTestActive = false;
	bool _speakerTestActive = false;
	bool _dragging = false;
	QPoint _dragOffset;
};

} // namespace MeetingUI
