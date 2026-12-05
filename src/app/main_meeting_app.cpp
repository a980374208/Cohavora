// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include "base/basic_types.h"
#ifdef Q_OS_WIN
#include "base/platform/win/base_windows_winrt.h"
#endif
#include <QtWidgets/QApplication>
#include <QtWidgets/QDialog>
#include <QtWidgets/QMessageBox>
#include <QtGui/QIcon>
#include <QtCore/QDir>
#include <QtCore/QStandardPaths>
#include <QtCore/QSettings>
#include <QtCore/QCryptographicHash>
#include <QtPlugin>
#include "crl/crl.h"
#include <rpl/rpl.h>
#include "ui/emoji_config.h"
#include "ui/style/style_core.h"
#include "src/ui/meeting_ui_integration.h"
#include "src/ui/app_theme.h"
#include "src/ui/app_branding.h"
#include "src/ui/app_translation.h"
#include "src/ui/meeting_main_window.h"
#include "src/ui/meeting_room_window.h"
#include "src/ui/meeting_log_console.h"
#include "src/ui/login_dialog.h"
#include "src/net/service_endpoint_policy.h"
#include "src/net/session_manager.h"
#include "src/media/desktop_media_providers.h"
#include "src/rtc/webrtc_manager.h"
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
#include "src/rtc/linux/linux_encoder_capability_controller.h"
#endif
#include "src/platform/system_hardware_info.h"
#include "src/platform/openssl_thread_cleanup.h"
#include "src/platform/uia_window_cleanup.h"
#include "src/app/automation_host_bridge.h"
#include "src/app/automation_ws_options.h"
#include "src/app/debug_login_options.h"
#include "src/app/debug_storage_paths.h"
#include "src/app/pilot_diagnostics_probe.h"
#include "src/app/async_shutdown_guard.h"
#include "src/core/session_shutdown_service.h"
#include "src/telemetry/stability_ledger.h"
#include "src/telemetry/crash_evidence_provider.h"
#include "src/telemetry/build_identity.h"
#include "src/telemetry/telemetry_report.h"
#include "src/telemetry/diagnostic_pipeline.h"
#include "src/telemetry/diagnostic_spdlog_bridge.h"
#include "src/telemetry/log_redaction.h"
#include "src/ui/diagnostic_qt_bridge.h"

#include <atomic>
#include <cstdio>
#include <filesystem>
#include "src/platform/qt_path.h"
#include <memory>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

// Statically linked Qt must explicitly import platform and image plugins
// Linux plugins are selected by qt5_import_plugins in CMake.
#ifdef Q_OS_WIN
Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin)
Q_IMPORT_PLUGIN(QWindowsVistaStylePlugin)
Q_IMPORT_PLUGIN(QSvgPlugin)
Q_IMPORT_PLUGIN(QSvgIconPlugin)
Q_IMPORT_PLUGIN(QJpegPlugin)
Q_IMPORT_PLUGIN(QGifPlugin)
Q_IMPORT_PLUGIN(QICOPlugin)
#endif

namespace crl {
rpl::producer<> on_main_update_requests() {
	return rpl::never<>();
}
} // namespace crl

namespace {

constexpr auto kDebugLoginTimeout = 30000;

struct DebugLoginCompletion {
	bool completed = false;
	bool success = false;
};

struct DiagnosticCloseGuard final {
	std::shared_ptr<livekit::diagnostic::DiagnosticPipeline> pipeline;
	livekit::diagnostic::ShutdownReason reason =
		livekit::diagnostic::ShutdownReason::UserExit;
	~DiagnosticCloseGuard() { if (pipeline) pipeline->Close(reason); }
};

bool HasNonEmptyEnv(const char *name) {
	return !qEnvironmentVariableIsEmpty(name);
}

bool IsHeadlessPlatformName(const QString &name) {
	return name.compare(QStringLiteral("offscreen"), Qt::CaseInsensitive) == 0 ||
		name.compare(QStringLiteral("minimal"), Qt::CaseInsensitive) == 0 ||
		name.compare(QStringLiteral("minimalegl"), Qt::CaseInsensitive) == 0;
}

bool IsAutomatedOrHeadlessLaunch(bool debugEnabled, bool automationWsEnabled = false) {
	if (debugEnabled ||
		automationWsEnabled ||
		HasNonEmptyEnv("LIVEKIT_UIA_DATA_ROOT") ||
		HasNonEmptyEnv("LIVEKIT_UIA_SETTINGS_ROOT") ||
		HasNonEmptyEnv("LIVEKIT_UIA_PILOT_PROBE") ||
		HasNonEmptyEnv("COHAVORA_AUTOMATION_WS_PORT")) {
		return true;
	}
	if (IsHeadlessPlatformName(qEnvironmentVariable("QT_QPA_PLATFORM"))) {
		return true;
	}
	if (QCoreApplication::instance()) {
		return IsHeadlessPlatformName(QGuiApplication::platformName());
	}
	return false;
}

void ShowStartupFailureNotice(bool interactive, const QString &title, const QString &message) {
	std::fprintf(stderr, "%s: %s\n", title.toUtf8().constData(), message.toUtf8().constData());
	if (!interactive) {
		return;
	}
	if (qobject_cast<QApplication *>(QCoreApplication::instance())) {
		QMessageBox::critical(nullptr, title, message);
		return;
	}
#ifdef Q_OS_WIN
	const auto wideTitle = title.toStdWString();
	const auto wideMessage = message.toStdWString();
	::MessageBoxW(nullptr, wideMessage.c_str(), wideTitle.c_str(),
		MB_OK | MB_ICONERROR | MB_TOPMOST);
#endif
}

class SafeApplication final : public QApplication {
public:
	SafeApplication(
			int &argc,
			char **argv,
			std::shared_ptr<livekit::diagnostic::DiagnosticPipeline> diagnostics,
			bool interactive)
		: QApplication(argc, argv)
		, diagnostics_(std::move(diagnostics))
		, interactive_(interactive) {}

	bool notify(QObject *receiver, QEvent *event) override {
		try {
			return QApplication::notify(receiver, event);
		} catch (...) {
			const auto summary = livekit::secure_log::ExceptionSummary("qt_event_loop");
			if (diagnostics_) {
				auto issue = livekit::diagnostic::Event::Issue(
					livekit::diagnostic::IssueCode::SessionHandlerFailed);
				issue.thread_role = livekit::diagnostic::ThreadRole::Ui;
				diagnostics_->TryEmit(issue);
			}
			qCritical().noquote() << "[App] Unhandled exception in Qt event loop:"
			                      << QString::fromStdString(summary);
			if (interactive_ && !IsAutomatedOrHeadlessLaunch(false) &&
				!alertVisible_.exchange(true)) {
				QTimer::singleShot(0, this, [this] {
					auto *notice = new QMessageBox(
						QMessageBox::Critical,
						QCoreApplication::translate("MeetingUI", "Unexpected Application Error"),
						QCoreApplication::translate(
							"MeetingUI",
							"An unexpected error interrupted the current action. If the issue persists, please restart Cohavora."),
						QMessageBox::Ok,
						nullptr);
					notice->setObjectName(QStringLiteral("applicationUnexpectedError"));
					notice->setProperty("meetingStandaloneNotice", true);
					notice->setAttribute(Qt::WA_DeleteOnClose);
					notice->setAttribute(Qt::WA_QuitOnClose, false);
					notice->setWindowModality(Qt::NonModal);
					MeetingUI::AppTheme::setTone(*notice, MeetingUI::AppTheme::Tone::Light);
					QObject::connect(notice, &QObject::destroyed, this, [this] {
						alertVisible_.store(false);
					});
					notice->show();
					notice->raise();
					notice->activateWindow();
				});
			}
			return false;
		}
	}

private:
	std::shared_ptr<livekit::diagnostic::DiagnosticPipeline> diagnostics_;
	bool interactive_ = true;
	std::atomic<bool> alertVisible_{false};
};

bool LoginWithDebugCredentials(
		OpenMeeting::SessionManager &session,
		const QString &account,
		const QString &password) {
	QEventLoop loop;
	QTimer timeout;
	timeout.setSingleShot(true);
	const auto completion = std::make_shared<DebugLoginCompletion>();
	const QPointer<QEventLoop> loopGuard(&loop);

	QObject::connect(&timeout, &QTimer::timeout, &loop, [&] {
		session.cancelPendingLogin();
		loop.quit();
	});
	session.loginWithPassword(
		account,
		password,
		false,
		false,
		[completion, loopGuard](bool success, const QString &) {
			completion->completed = true;
			completion->success = success;
			if (loopGuard) loopGuard->quit();
		});

	if (!completion->completed) {
		timeout.start(kDebugLoginTimeout);
		loop.exec();
	}
	return completion->completed && completion->success;
}

} // namespace

int RunMeetingApp(int argc, char *argv[]) {
	livekit::RegisterDesktopMediaProviders();
	livekit::platform::EnsureOpenSslThreadCleanupRegistered();
	const bool nativeDebugRequested = MeetingApp::NativeDebugOptionEnabled(argc, argv);
	const bool nativeAutomationWsRequested = MeetingApp::NativeAutomationWsOptionEnabled(argc, argv);
	const auto debugStorage = MeetingApp::ResolveDebugStoragePaths(
		nativeDebugRequested,
		qEnvironmentVariable("LIVEKIT_UIA_DATA_ROOT"));
	if (!debugStorage.valid) {
		ShowStartupFailureNotice(
			!IsAutomatedOrHeadlessLaunch(nativeDebugRequested, nativeAutomationWsRequested),
			QCoreApplication::translate("MeetingUI", "Startup Failed"),
			QCoreApplication::translate("MeetingUI", "Invalid or inaccessible local storage directory configuration."));
		return 2;
	}
	auto diagnostics = std::make_shared<livekit::diagnostic::DiagnosticPipeline>();
	const auto buildId = livekit::telemetry::CurrentExecutableBuildId();
	const auto crashRoot = debugStorage.enabled ? debugStorage.crashEvidence
		: livekit::telemetry::CrashEvidenceProvider::DefaultRoot();
	const auto crashEnabled =
		livekit::telemetry::CrashEvidenceProvider::CollectionEnabled(crashRoot);
	auto crashScan = livekit::telemetry::CrashEvidenceProvider::Scan(
		crashRoot, crashEnabled);
	auto crashProvider = livekit::telemetry::CrashEvidenceProvider::Install(
		crashRoot, std::string(diagnostics->run_id()), buildId, crashEnabled);
	crashScan.recovery.provider_configured = crashProvider->installed();
	std::shared_ptr<livekit::telemetry::StabilityLedger> stabilityLedger;
	std::shared_ptr<livekit::telemetry::ScopedProcessRun> processRun;
	if (!crashRoot.empty()) {
		stabilityLedger = std::make_shared<livekit::telemetry::StabilityLedger>(
			crashRoot.parent_path() / L"telemetry" / L"stability-ledger-v1.json");
		processRun = std::make_shared<livekit::telemetry::ScopedProcessRun>(
			stabilityLedger, crashScan.recovery,
			std::string(diagnostics->run_id()), buildId);
		livekit::telemetry::InstallStabilityLedger(stabilityLedger);
	}
	DiagnosticCloseGuard diagnosticClose{diagnostics};
	livekit::diagnostic::InstallBusinessPipeline(diagnostics);
	diagnostics->TryEmit(livekit::diagnostic::Event::Started(
		buildId, livekit::telemetry::CurrentExecutablePdbIdentity()));
	if (!livekit::diagnostic::InstallSafeSpdlogAdapter(diagnostics)) {
		ShowStartupFailureNotice(
			!IsAutomatedOrHeadlessLaunch(debugStorage.enabled),
			QCoreApplication::translate("MeetingUI", "Startup Failed"),
			QCoreApplication::translate("MeetingUI", "Unable to initialize the application logging system. Cohavora will now exit."));
		return 4;
	}
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
	QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
	QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif
	// Native GPU surfaces must not turn the surrounding raster UI into HWNDs.
	QApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);

	// Initialize CRL (Concurrency & Reactive Library)
	crl::details::init();

#ifdef Q_OS_LINUX
    // Qt 5 otherwise prefers Xcb on GNOME even in a native Wayland session.
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM") &&
        !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") &&
        qEnvironmentVariable("XDG_SESSION_TYPE") == QStringLiteral("wayland")) {
        qputenv("QT_QPA_PLATFORM", "wayland");
    }
#endif
	SafeApplication app(argc, argv, diagnostics,
		!IsAutomatedOrHeadlessLaunch(nativeDebugRequested, nativeAutomationWsRequested));
	MeetingUI::Platform::ScopedUiaWindowCleanup uiaWindowCleanup(app);

#ifdef Q_OS_WIN
	// Capture can be the first WinRT caller on a worker thread; initialize the
	// desktop toolkit's dynamic WinRT imports before meeting actions start.
	if (!base::WinRT::Supported()) {
		qCritical() << "Required Windows Runtime APIs are unavailable.";
		ShowStartupFailureNotice(
			!IsAutomatedOrHeadlessLaunch(debugStorage.enabled),
			QCoreApplication::translate("MeetingUI", "Startup Failed"),
			QCoreApplication::translate("MeetingUI", "Required Windows Runtime APIs are unavailable on this system. Please update Windows and try again."));
		return 4;
	}
#endif
	app.setOrganizationName(QStringLiteral("Cohavora"));
	app.setApplicationName(MeetingUI::AppBranding::name());
#if defined(__linux__)
    app.setDesktopFileName(QStringLiteral("org.cohavora.Cohavora"));
#endif
	app.setApplicationVersion(QStringLiteral(COHAVORA_VERSION));
#ifdef Q_OS_LINUX
    // The application owns this dedicated data directory. Tighten existing
    // directories as well as new ones before any normal diagnostic writer.
    const auto appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (appData.isEmpty() || !QDir().mkpath(appData)) {
        ShowStartupFailureNotice(
            !IsAutomatedOrHeadlessLaunch(debugStorage.enabled),
            QCoreApplication::translate("MeetingUI", "Startup Failed"),
            QCoreApplication::translate("MeetingUI", "Unable to access the application data directory. Check directory permissions and try again."));
        return 2;
    }
    const auto appDataPath = cohavora::platform::PathFromQString(appData);
    MeetingApp::debug_storage_detail::Directory appDataDirectory{
        ::open(appDataPath.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)};
    struct stat appDataInfo{};
    if (appDataDirectory.fd < 0 || ::fstat(appDataDirectory.fd, &appDataInfo) != 0 ||
        appDataInfo.st_uid != ::geteuid() || ::fchmod(appDataDirectory.fd, 0700) != 0) {
        ShowStartupFailureNotice(
            !IsAutomatedOrHeadlessLaunch(debugStorage.enabled),
            QCoreApplication::translate("MeetingUI", "Startup Failed"),
            QCoreApplication::translate("MeetingUI", "Unable to secure the application data directory. Check directory permissions and try again."));
        return 2;
    }
#endif

	auto debugLogin = MeetingApp::ParseDebugLoginOptions(app.arguments());
	auto automationWs = MeetingApp::ParseAutomationWsOptions(
		app.arguments(), debugLogin.debugEnabled);
	if (debugLogin.status == MeetingApp::DebugLoginOptionStatus::Invalid ||
		automationWs.status == MeetingApp::AutomationWsOptionStatus::Invalid ||
		!MeetingApp::ConfigureDebugSettingsRoot(debugLogin.debugEnabled,
			qEnvironmentVariable("LIVEKIT_UIA_SETTINGS_ROOT"))) {
		automationWs.clearSecret();
		qCritical() << "Invalid debug options, automation WS options, or settings root.";
		diagnosticClose.reason = livekit::diagnostic::ShutdownReason::LoginRejected;
		ShowStartupFailureNotice(
			!IsAutomatedOrHeadlessLaunch(debugLogin.debugEnabled, nativeAutomationWsRequested),
			QCoreApplication::translate("MeetingUI", "Startup Failed"),
			automationWs.status == MeetingApp::AutomationWsOptionStatus::Invalid
				? automationWs.error
				: QCoreApplication::translate("MeetingUI", "Invalid startup options or configuration root. Cohavora will now exit."));
		return 2;
	}
	MeetingUI::DiagnosticQtBridge diagnosticQtBridge(diagnostics);
	const auto diagnosticRoot = debugStorage.enabled
		? cohavora::platform::QStringFromPath(debugStorage.diagnostics) : QDir(
		QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
		.filePath(QStringLiteral("diagnostics"));
	if (!MeetingUI::MeetingLogConsoleWindow::ConfigureStorageRoots(
		cohavora::platform::PathFromQString(diagnosticRoot), crashRoot)) {
		ShowStartupFailureNotice(
			!IsAutomatedOrHeadlessLaunch(debugLogin.debugEnabled),
			QCoreApplication::translate("MeetingUI", "Startup Failed"),
			QCoreApplication::translate("MeetingUI", "Unable to initialize local diagnostic storage. Check available disk space and permissions, then try again."));
		return 2;
	}
	QSettings diagnosticSettings;
	const bool requestedLogRetention = diagnosticSettings.value(
		QStringLiteral("diagnostics/historyEnabled"), true).toBool();
	diagnostics->SetRetentionEnabled(
		diagnosticSettings.status() == QSettings::NoError && requestedLogRetention);
	diagnostics->StartWriter(cohavora::platform::PathFromQString(diagnosticRoot));
	if (!processRun) {
		const auto stabilityPath = QDir(
			QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
			.filePath(QStringLiteral("telemetry/stability-ledger-v1.json"));
		stabilityLedger = std::make_shared<livekit::telemetry::StabilityLedger>(
			cohavora::platform::PathFromQString(stabilityPath));
		processRun = std::make_shared<livekit::telemetry::ScopedProcessRun>(
			stabilityLedger, std::move(crashScan.recovery),
			std::string(diagnostics->run_id()), buildId);
		livekit::telemetry::InstallStabilityLedger(stabilityLedger);
	}
	if (!processRun->started()) {
		qWarning() << "The local stability ledger is unavailable.";
	}
	const auto telemetryRoot = debugStorage.enabled
		? cohavora::platform::QStringFromPath(debugStorage.telemetryReports) : QDir(
		QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
		.filePath(QStringLiteral("telemetry/reports"));
	auto telemetryHistory =
		std::make_shared<livekit::telemetry::TelemetryHistoryStore>(
			cohavora::platform::PathFromQString(telemetryRoot),
			std::string(diagnostics->run_id()),
			cohavora::platform::PathFromQString(diagnosticRoot));
	livekit::telemetry::InstallTelemetryHistoryStore(telemetryHistory);
	telemetryHistory->SetHistoryEnabled(
		QSettings().value(QStringLiteral("telemetry/historyEnabled"), true).toBool());
	std::unique_ptr<MeetingApp::PilotDiagnosticsProbe> pilotProbe;
	auto pilotParticipant = std::make_shared<std::atomic<std::shared_ptr<const std::string>>>();
	auto& shutdownService = OpenMeeting::SessionShutdownService::Instance();
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
	livekit::detail::RequestLinuxVideoEncoderCapabilityRefresh();
#endif
	// Driver discovery can initialize native sessions. Keep it off the UI thread;
	// settings read the published snapshot without waiting for a driver.
	shutdownService.Submit([] {
		livekit::platform::LogSystemHardwareInfo();
#if !defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
		livekit::ProbeVideoEncoderCapabilities();
		const auto capabilities = livekit::GetVideoEncoderCapabilities();
		using livekit::diagnostic::Event;
		using livekit::diagnostic::EmitBusinessEvent;
		EmitBusinessEvent(Event::EncoderCapability(0x1002,
			capabilities.amf.h264, capabilities.amf.h265));
		EmitBusinessEvent(Event::EncoderCapability(0x10de,
			capabilities.nvenc.h264, capabilities.nvenc.h265));
		EmitBusinessEvent(Event::EncoderCapability(0x8086,
			capabilities.qsv.h264, capabilities.qsv.h265));
#endif
	});
	const auto pilotPath = qEnvironmentVariable("LIVEKIT_UIA_PILOT_PROBE");
	const auto pilotRun = qEnvironmentVariable("LIVEKIT_UIA_RUN_ID");
	const auto probeCapacityContract = qEnvironmentVariable("LIVEKIT_UIA_PROBE_CAPACITY_CONTRACT");
	const auto probeCapacityMaximum = qEnvironmentVariable("LIVEKIT_UIA_PROBE_CAPACITY_MAXIMUM_BYTES");
	bool probeCapacityNumberValid = false;
	const auto probeCapacityBytes = probeCapacityMaximum.toULongLong(&probeCapacityNumberValid);
	if (debugLogin.debugEnabled && (!probeCapacityContract.isEmpty() || !probeCapacityMaximum.isEmpty()) &&
		((probeCapacityContract != QStringLiteral("b14_native_probe_evidence_capacity_v1") &&
		  probeCapacityContract != QStringLiteral("b14_native_probe_evidence_capacity_v2")) ||
		 !probeCapacityNumberValid || probeCapacityBytes <= 131072 || probeCapacityBytes > 8589934592ull ||
		 pilotPath.isEmpty())) {
		qCritical() << "Automated probe evidence capacity configuration is invalid.";
		return 5;
	}
	// This intervention is opt-in and belongs only to a bounded diagnostic run.
	// It is never enabled by the normal PILOT/formal runner.
	const auto heapOptimizeGeneration =
		qEnvironmentVariable("LIVEKIT_UIA_HEAP_OPTIMIZE_RELEASED_GENERATION");
	const auto heapDiagnosticAction = qEnvironmentVariable("LIVEKIT_UIA_HEAP_OPTIMIZE_ACTION");
	const bool heapDiagnosticActionValid = heapDiagnosticAction.isEmpty() ||
		heapDiagnosticAction == QStringLiteral("observe") || heapDiagnosticAction == QStringLiteral("optimize");
	if (debugLogin.debugEnabled && !pilotPath.isEmpty() && pilotRun.size() == 32 &&
		std::all_of(pilotRun.begin(), pilotRun.end(), [](QChar c) {
			return (c >= QLatin1Char('0') && c <= QLatin1Char('9')) ||
				(c >= QLatin1Char('a') && c <= QLatin1Char('f')); })) {
		livekit::telemetry::SetFineRenderStatisticsEnabled(true);
		pilotProbe = std::make_unique<MeetingApp::PilotDiagnosticsProbe>(
			cohavora::platform::PathFromQString(pilotPath), pilotRun.toStdString(),
			telemetryHistory, diagnostics, cohavora::platform::PathFromQString(telemetryRoot),
			cohavora::platform::PathFromQString(diagnosticRoot),
			[&shutdownService] { return shutdownService.pending(); },
			[pilotParticipant] { return pilotParticipant->load(std::memory_order_acquire); },
			qEnvironmentVariable("LIVEKIT_UIA_GPU_BUDGET_PROBE") == QStringLiteral("1"),
			heapOptimizeGeneration == QStringLiteral("3") && heapDiagnosticActionValid ? 3 : 0,
			qEnvironmentVariable("LIVEKIT_UIA_HEAP_PAGE_JOURNAL") == QStringLiteral("1"),
			heapDiagnosticAction == QStringLiteral("observe") ? product_heap_diagnostic::Action::Observe :
				product_heap_diagnostic::Action::Optimize,
			[&shutdownService] {
				const auto observation = shutdownService.heapMaintenanceObservation();
				return MeetingApp::HeapMaintenanceSnapshot{
					observation.attempts, observation.result.platformAvailable,
					observation.result.succeeded, observation.result.error,
					observation.result.callbackThrew, observation.elapsedMicroseconds};
			}, probeCapacityBytes, probeCapacityContract.toStdString());
	}
	app.setWindowIcon(QIcon(QStringLiteral(":/meeting-ui/icons/cohavora.svg")));
	MeetingUI::AppTranslation::install(app,
		MeetingUI::AppTranslation::startupLocale(app.arguments()));
	// Windows appends this value to owned top-level window captions. Resolve it
	// only after translators are installed so diagnostic titles stay localized.
	app.setApplicationDisplayName(MeetingUI::AppBranding::displayName());
	OpenMeeting::initializeServiceEndpointPolicy(
		debugLogin.debugEnabled);

	// Set UI abstraction layer Integration
	MeetingUI::MeetingUiIntegration integration(debugStorage.enabled
		? cohavora::platform::QStringFromPath(debugStorage.emojiCache) : QString());
	Ui::Integration::Set(&integration);

	// Initialize Telegram Desktop lib_ui styles and Emoji lookup system
	style::StartManager(100);
	Ui::Emoji::Init();
	struct DesktopUiLifecycleGuard {
		~DesktopUiLifecycleGuard() {
			Ui::Emoji::Clear();
			style::StopManager();
		}
	} uiLifecycleGuard;
	if (!QFile::exists(QStringLiteral(":/meeting-ui/styles/widgets.qss")) ||
		!QFile::exists(QStringLiteral(":/meeting-ui/styles/application.qss"))) {
		ShowStartupFailureNotice(
			!IsAutomatedOrHeadlessLaunch(debugLogin.debugEnabled),
			QCoreApplication::translate("MeetingUI", "Startup Failed"),
			QCoreApplication::translate("MeetingUI", "Application theme resources are missing or corrupted. Please reinstall Cohavora."));
		return 4;
	}
	MeetingUI::AppTheme::install(app);

	// Initialize session and user authentication
	auto &session = OpenMeeting::SessionManager::instance();
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
	std::unique_ptr<MeetingApp::AutomationHostBridge> automationBridge;
	if (automationWs.status == MeetingApp::AutomationWsOptionStatus::Enabled) {
		automationBridge = std::make_unique<MeetingApp::AutomationHostBridge>(
			app,
			diagnostics,
			telemetryHistory,
			[&shutdownService] { return shutdownService.pending(); },
			IsHeadlessPlatformName(QGuiApplication::platformName()));
		QString wsError;
		if (!automationBridge->Start(automationWs, &wsError)) {
			automationWs.clearSecret();
			qCritical() << "Failed to start automation WS server:" << wsError;
			ShowStartupFailureNotice(
				!IsAutomatedOrHeadlessLaunch(debugLogin.debugEnabled, nativeAutomationWsRequested),
				QCoreApplication::translate("MeetingUI", "Startup Failed"),
				wsError.isEmpty() ? QStringLiteral("Failed to start automation WS server.") : wsError);
			return 2;
		}
	}
#endif
	automationWs.clearSecret();
#if defined(__linux__)
    int startupExitCode = 0;
#endif
	if (debugLogin.status == MeetingApp::DebugLoginOptionStatus::Enabled) {
		const bool loggedIn = LoginWithDebugCredentials(
			session, debugLogin.account, debugLogin.password);
		debugLogin.clearPassword();
		if (!loggedIn) {
			qCritical() << "Automated debug sign-in failed or timed out.";
			diagnosticClose.reason = livekit::diagnostic::ShutdownReason::LoginRejected;
#if defined(__linux__)
            // The credential owner now exists; keep the dispatcher alive
            // through the same async shutdown barrier as ordinary exit.
            startupExitCode = 3;
#else
			return 3;
#endif
		}
	}
#if !defined(__linux__)
    else {
        session.resumeSavedSession(true);
    }

	// Only a successfully restored, explicitly enabled session skips login.
	while (!session.isLoggedIn() ||
		(debugLogin.status != MeetingApp::DebugLoginOptionStatus::Enabled &&
		 !session.isAutoLogin())) {
		MeetingUI::LoginDialog loginDlg;
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
		if (automationBridge) {
			automationBridge->setLoginDialog(&loginDlg);
		}
#endif
		const int loginExecResult = loginDlg.exec();
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
		if (automationBridge) {
			automationBridge->setLoginDialog(nullptr);
		}
#endif
		if (loginExecResult != QDialog::Accepted) {
			// User explicitly dismissed the login dialog; exit the application directly
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
			if (automationBridge) {
				automationBridge->Stop();
			}
#endif
			return !pilotProbe || pilotProbe->Finish() ? 0 : 5;
		}
		if (session.isLoggedIn()) {
			break;
		}
		if (!IsAutomatedOrHeadlessLaunch(debugLogin.debugEnabled, nativeAutomationWsRequested)) {
			QMessageBox::warning(
				nullptr,
				QCoreApplication::translate("MeetingUI", "Sign-In Incomplete"),
				QCoreApplication::translate("MeetingUI", "Your sign-in session could not be established. Please sign in again."));
		}
	}

	if (pilotProbe) {
		// Bind the native authenticated account to the independent receiver
		// without exporting the account ID or relying on a display-name override.
		const auto fingerprint = QCryptographicHash::hash(
			(pilotRun + QLatin1Char(':') + session.userId()).toUtf8(),
			QCryptographicHash::Sha256).toHex().toStdString();
		pilotParticipant->store(std::make_shared<const std::string>(fingerprint),
			std::memory_order_release);
	}
	// Create and show the modern meeting main window
	auto mainWindow = std::make_unique<MeetingUI::MeetingMainWindow>();
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
	if (automationBridge) {
		automationBridge->setMainWindow(mainWindow.get());
	}
#endif
	mainWindow->show();
#else
    std::unique_ptr<MeetingUI::MeetingMainWindow> mainWindow;
    QPointer<MeetingUI::LoginDialog> startupLogin;
    bool startupFinished = false;
    bool startupStopped = false;
#endif
	app.setQuitOnLastWindowClosed(false);
	MeetingApp::AsyncShutdownGuard shutdownGuard(app,
		[&](std::function<void()> finished) {
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
			if (automationBridge) {
				automationBridge->Stop();
			}
#endif
#if defined(__linux__)
            startupStopped = true;
            if (startupLogin) startupLogin->reject();
#endif
			shutdownService.CloseHeapMaintenanceAdmission();
			// Close producers before closing cleanup admission. Meeting windows
			// are heap-owned, WA_DeleteOnClose widgets; explicitly destroy any
			// remaining hidden ones so their coordinators cannot enqueue later.
			if (mainWindow) {
				mainWindow->prepareForQuit();
				mainWindow->close();
			}
			for (auto* widget : QApplication::topLevelWidgets()) {
				if (auto* room = qobject_cast<MeetingUI::MeetingRoomWindow*>(widget)) {
					room->close();
					delete room;
				}
			}
			mainWindow.reset();
			MeetingUI::MeetingRoomWindow::closeStandaloneNotices();
			MeetingUI::MeetingLogConsoleWindow::DestroyInstance();
#ifdef Q_OS_LINUX
            // Both completions run on Qt. Secret Service drains on its own
            // owner/reaper, never on the serial native media cleanup queue.
            auto remaining = std::make_shared<int>(2);
            auto drained = [remaining, finished = std::move(finished)]() mutable {
                if (--*remaining == 0 && finished) finished();
            };
            session.shutdownCredentialsAsync(drained);
#else
            auto drained = std::move(finished);
#endif
			shutdownService.DrainAsync([&, drained]() mutable {
				shutdownService.SubmitCleanup(
					[history = std::move(telemetryHistory), run = std::move(processRun),
					 diagnostics]() mutable {
						// All final session snapshots have entered the history queue.
						const auto historyClose = history->Close();
                        if (historyClose.state != livekit::telemetry::TelemetryCloseState::Completed) {
                            diagnostics->TryEmit(livekit::diagnostic::Event::Issue(
                                livekit::diagnostic::IssueCode::NativeCleanupFailed));
                        }
						livekit::telemetry::InstallTelemetryHistoryStore({});
						history.reset();
						run.reset();
						livekit::telemetry::InstallStabilityLedger({});
						diagnostics->Close(livekit::diagnostic::ShutdownReason::UserExit);
					});
				shutdownService.ShutdownAsync(drained);
			});
		}, [] {
			// Reject the current modal without deleting its parent. The guard
			// resumes shutdown only after all nested exec() calls have returned.
			if (auto* modal = QApplication::activeModalWidget()) {
				if (auto* dialog = qobject_cast<QDialog*>(modal)) dialog->reject();
				else modal->close();
			}
		});
#if !defined(__linux__)
	if (mainWindow) {
		mainWindow->setQuitRequestedHandler([&] { shutdownGuard.Request(); });
	}
#endif
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
	if (automationBridge) {
		automationBridge->setQuitHandler([&] { shutdownGuard.Request(); });
	}
#endif
	QObject::connect(&app, &QGuiApplication::lastWindowClosed,
		&shutdownGuard, [&] {
            shutdownGuard.RequestIfStillNeeded([&] {
                if (mainWindow && mainWindow->isMinimizedToTray()) return false;
                // Reauthentication temporarily closes the last visible dialog
                // before its caller shows the main window again.
                for (auto *window : QApplication::topLevelWidgets()) {
                    if (!window->parentWidget() && window->isVisible() &&
                        window->testAttribute(Qt::WA_QuitOnClose)) return false;
                }
                return true;
            });
        });

#if defined(__linux__)
    const auto showAuthenticatedMain = [&] {
        if (startupStopped || startupFinished || !session.isLoggedIn()) return;
        startupFinished = true;
        if (pilotProbe) {
            const auto fingerprint = QCryptographicHash::hash(
                (pilotRun + QLatin1Char(':') + session.userId()).toUtf8(),
                QCryptographicHash::Sha256).toHex().toStdString();
            pilotParticipant->store(std::make_shared<const std::string>(fingerprint), std::memory_order_release);
        }
        mainWindow = std::make_unique<MeetingUI::MeetingMainWindow>();
        mainWindow->setQuitRequestedHandler([&] { shutdownGuard.Request(); });
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
        if (automationBridge) {
            automationBridge->setMainWindow(mainWindow.get());
        }
#endif
        mainWindow->show();
    };
    std::function<void()> showStartupLogin;
    showStartupLogin = [&] {
        if (startupStopped || startupFinished || startupLogin) return;
        startupLogin = new MeetingUI::LoginDialog(session);
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
        if (automationBridge) {
            automationBridge->setLoginDialog(startupLogin);
        }
#endif
        startupLogin->setAttribute(Qt::WA_DeleteOnClose);
        QObject::connect(startupLogin, &QDialog::accepted, &app, [&] {
            if (session.isLoggedIn()) {
                showAuthenticatedMain();
                return;
            }
            if (!IsAutomatedOrHeadlessLaunch(debugLogin.debugEnabled)) {
                QMessageBox::warning(
                    nullptr,
                    QCoreApplication::translate("MeetingUI", "Sign-In Incomplete"),
                    QCoreApplication::translate("MeetingUI", "Your sign-in session could not be established. Please sign in again."));
            }
            if (startupLogin) startupLogin->deleteLater();
            startupLogin = nullptr;
            QTimer::singleShot(0, &app, showStartupLogin);
        });
        QObject::connect(startupLogin, &QDialog::rejected, &app, [&] { shutdownGuard.Request(); });
        startupLogin->open(); // No nested exec()/wait while Secret Service runs.
    };
    QTimer::singleShot(0, &app, [&] {
        if (startupExitCode != 0) {
            shutdownGuard.Request();
            return;
        }
        if (debugLogin.status == MeetingApp::DebugLoginOptionStatus::Enabled && session.isLoggedIn()) {
            showAuthenticatedMain();
            return;
        }
        session.restoreSavedSessionAsync([&] {
            if (!session.hasSavedSession() || !session.isAutoLogin()) {
                showStartupLogin();
                return;
            }
            session.resumeSavedSessionAsync(true, std::nullopt, [&](bool restored) {
                if (restored && session.isLoggedIn()) showAuthenticatedMain();
                else showStartupLogin();
            });
        });
    });
#endif

	const int result = app.exec();
	const bool probeEvidenceComplete = !pilotProbe || pilotProbe->Finish();

	livekit::WebRTCManager::Instance().Deinitialize();

#if defined(__linux__)
    if (result == 0 && startupExitCode != 0) return startupExitCode;
#endif
	return result == 0 && !probeEvidenceComplete ? 5 : result;
}

int main(int argc, char *argv[]) {
	try {
		return RunMeetingApp(argc, argv);
	} catch (...) {
		ShowStartupFailureNotice(
			!IsAutomatedOrHeadlessLaunch(MeetingApp::NativeDebugOptionEnabled(argc, argv)),
			QCoreApplication::translate("MeetingUI", "Startup Failed"),
			QCoreApplication::translate("MeetingUI", "Cohavora encountered an unexpected error and needs to close."));
		return 1;
	}
}
