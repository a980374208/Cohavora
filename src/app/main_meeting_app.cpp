// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <QtCore/QCoreApplication>
#include <cstdlib>
#if defined(COHAVORA_HAS_MIMALLOC)
#include <mimalloc-new-delete.h>
#endif
#include "src/platform/memory_trim.h"
#if defined(__linux__) && defined(__GLIBC__)
#include <malloc.h>
#endif
#include <QtCore/QDebug>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QVariantAnimation>
#include "base/basic_types.h"
#ifdef Q_OS_WIN
#include "base/platform/win/base_windows_winrt.h"
#endif
#include <QtWidgets/QApplication>
#include <QtWidgets/QDialog>
#include <QtWidgets/QFrame>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QVBoxLayout>
#include <QtGui/QFont>
#include <QtGui/QGuiApplication>
#include <QtGui/QIcon>
#include <QtGui/QHideEvent>
#include <QtGui/QPainter>
#include <QtGui/QSessionManager>
#include <QtCore/QDir>
#include <QtCore/QProcess>
#include <QtCore/QProcessEnvironment>
#include <QtCore/QStandardPaths>
#include <QtCore/QThreadPool>
#include <QtCore/QSettings>
#include "src/plugin/plugin_host.h"
#include "src/plugin/pack/model_pack_manager.h"
#include "src/plugin/builtin/builtin_video_effect_assets.h"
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
#include "src/ui/main_shell_window.h"
#include "src/ui/channel/channel_main_window.h"
#include "src/ui/meeting_main_window.h"
#include "src/ui/meeting_room_window.h"
#include "src/ui/render/module_video_canvas.h"
#include "src/ui/render/gl_video_canvas.h"
#include "src/ui/meeting_log_console.h"
#include "src/ui/frameless_dialog_frame.h"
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
#include "src/telemetry/thread_role_metrics.h"
#include "src/telemetry/diagnostic_pipeline.h"
#include "src/telemetry/diagnostic_spdlog_bridge.h"
#include "src/telemetry/log_redaction.h"
#include "src/ui/diagnostic_qt_bridge.h"

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <future>
#include <mutex>
#include "src/platform/qt_path.h"
#include <memory>
#include <QtCore/QMetaObject>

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
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
Q_IMPORT_PLUGIN(QModernWindowsStylePlugin)
#else
Q_IMPORT_PLUGIN(QWindowsVistaStylePlugin)
#endif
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

#if COHAVORA_ENABLE_DEBUG_OPTIONS || defined(COHAVORA_ENABLE_AUTOMATION_WS)
bool HasNonEmptyEnv(const char *name) {
	return !qEnvironmentVariableIsEmpty(name);
}
#endif

bool IsHeadlessPlatformName(const QString &name) {
	return name.compare(QStringLiteral("offscreen"), Qt::CaseInsensitive) == 0 ||
		name.compare(QStringLiteral("minimal"), Qt::CaseInsensitive) == 0 ||
		name.compare(QStringLiteral("minimalegl"), Qt::CaseInsensitive) == 0;
}

bool IsAutomatedOrHeadlessLaunch(bool debugEnabled, bool automationWsEnabled = false) {
	if (debugEnabled || automationWsEnabled) {
		return true;
	}
#if COHAVORA_ENABLE_DEBUG_OPTIONS
	if (HasNonEmptyEnv("LIVEKIT_UIA_DATA_ROOT") ||
		HasNonEmptyEnv("LIVEKIT_UIA_SETTINGS_ROOT") ||
		HasNonEmptyEnv("LIVEKIT_UIA_PILOT_PROBE")) {
		return true;
	}
#endif
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
	if (HasNonEmptyEnv("COHAVORA_AUTOMATION_WS_PORT")) {
		return true;
	}
#endif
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

#if COHAVORA_ENABLE_DEBUG_OPTIONS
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
#endif

} // namespace

#if defined(__linux__)
namespace {

class StartupShimmerBar final : public QWidget {
public:
	explicit StartupShimmerBar(QWidget *parent = nullptr)
		: QWidget(parent) {
		setFixedHeight(2);
		setAttribute(Qt::WA_TransparentForMouseEvents);
	}

protected:
	void showEvent(QShowEvent *event) override {
		QWidget::showEvent(event);
		if (MeetingUI::AppTheme::animationsEnabled()) {
			ensureAnim();
			if (_anim && _anim->state() != QAbstractAnimation::Running) {
				_anim->start();
			}
		}
	}

	void hideEvent(QHideEvent *event) override {
		if (_anim) {
			_anim->stop();
		}
		QWidget::hideEvent(event);
	}

	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		const int w = width();
		if (w <= 0) return;
		p.fillRect(rect(), MeetingUI::AppTheme::color(MeetingUI::AppTheme::ColorRole::Border));
		const QColor accent = MeetingUI::AppTheme::color(MeetingUI::AppTheme::ColorRole::Accent);
		const int bandW = std::max(48, w / 3);
		const double t = MeetingUI::AppTheme::animationsEnabled() ? _phase : 0.35;
		const double x = -bandW + (w + bandW) * t;
		QLinearGradient grad(x, 0, x + bandW, 0);
		QColor edge = accent;
		edge.setAlpha(0);
		grad.setColorAt(0.0, edge);
		grad.setColorAt(0.5, accent);
		grad.setColorAt(1.0, edge);
		p.fillRect(QRectF(x, 0, bandW, height()), grad);
	}

private:
	void ensureAnim() {
		if (_anim) return;
		_anim = new QVariantAnimation(this);
		_anim->setStartValue(0.0);
		_anim->setEndValue(1.0);
		_anim->setDuration(1100);
		_anim->setLoopCount(-1);
		connect(_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
			_phase = v.toDouble();
			update();
		});
	}

	QVariantAnimation *_anim = nullptr;
	double _phase = 0.0;
};

} // namespace
#endif

int RunMeetingApp(int argc, char *argv[]) {
	livekit::telemetry::ScopedThreadRoleRegistration uiMainRoleGuard(
		livekit::telemetry::ThreadRole::UiMain);
	livekit::RegisterDesktopMediaProviders();
	livekit::platform::EnsureOpenSslThreadCleanupRegistered();
	const bool nativeDebugRequested = MeetingApp::NativeDebugOptionEnabled(argc, argv);
	const bool nativeAutomationWsRequested = MeetingApp::NativeAutomationWsOptionEnabled(argc, argv);
#if COHAVORA_ENABLE_DEBUG_OPTIONS
	const auto debugStorage = MeetingApp::ResolveDebugStoragePaths(
		nativeDebugRequested,
		qEnvironmentVariable("LIVEKIT_UIA_DATA_ROOT"));
#else
	const MeetingApp::DebugStoragePaths debugStorage{};
#endif
	if (!debugStorage.valid) {
		ShowStartupFailureNotice(
			!IsAutomatedOrHeadlessLaunch(nativeDebugRequested, nativeAutomationWsRequested),
			QCoreApplication::translate("MeetingUI", "Startup Failed"),
			QCoreApplication::translate("MeetingUI", "Invalid or inaccessible local storage directory configuration."));
		return 2;
	}
	auto diagnostics = std::make_shared<livekit::diagnostic::DiagnosticPipeline>();
	struct AsyncBuildIdState final {
		std::mutex mutex;
		bool ready = false;
		bool active = false;
		std::string buildId;
		QCoreApplication *app = nullptr;
		std::function<void()> onReady;
	};
	auto buildIdState = std::make_shared<AsyncBuildIdState>();
	struct BuildIdFutureGuard final {
		std::future<void> future;
		~BuildIdFutureGuard() {
			if (future.valid()) future.wait();
		}
	} buildIdGuard{std::async(std::launch::async, [buildIdState] {
		std::string computed = livekit::telemetry::CurrentExecutableBuildId();
		QCoreApplication *target = nullptr;
		std::function<void()> callback;
		{
			std::lock_guard<std::mutex> lock(buildIdState->mutex);
			buildIdState->buildId = std::move(computed);
			buildIdState->ready = true;
			if (buildIdState->active && buildIdState->app && buildIdState->onReady) {
				target = buildIdState->app;
				callback = std::move(buildIdState->onReady);
			}
		}
		if (target && callback) {
			QMetaObject::invokeMethod(target, [buildIdState, callback = std::move(callback)]() mutable {
				{
					std::lock_guard<std::mutex> lock(buildIdState->mutex);
					if (!buildIdState->active) return;
				}
				callback();
			}, Qt::QueuedConnection);
		}
	})};
	const auto crashRoot = debugStorage.enabled ? debugStorage.crashEvidence
		: livekit::telemetry::CrashEvidenceProvider::DefaultRoot();
	const auto crashEnabled =
		livekit::telemetry::CrashEvidenceProvider::CollectionEnabled(crashRoot);
	auto crashScan = livekit::telemetry::CrashEvidenceProvider::Scan(
		crashRoot, crashEnabled);
	std::unique_ptr<livekit::telemetry::CrashEvidenceProvider> crashProvider;
	std::shared_ptr<livekit::telemetry::StabilityLedger> stabilityLedger;
	std::shared_ptr<livekit::telemetry::ScopedProcessRun> processRun;
	if (!crashRoot.empty()) {
		stabilityLedger = std::make_shared<livekit::telemetry::StabilityLedger>(
			crashRoot.parent_path() / L"telemetry" / L"stability-ledger-v1.json");
	}
	DiagnosticCloseGuard diagnosticClose{diagnostics};
	livekit::diagnostic::InstallBusinessPipeline(diagnostics);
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
#if COHAVORA_ENABLE_DEBUG_OPTIONS
	const bool debugSettingsValid = MeetingApp::ConfigureDebugSettingsRoot(
		debugLogin.debugEnabled,
		qEnvironmentVariable("LIVEKIT_UIA_SETTINGS_ROOT"));
#else
	const bool debugSettingsValid = true;
#endif
	if (debugLogin.status == MeetingApp::DebugLoginOptionStatus::Invalid ||
		automationWs.status == MeetingApp::AutomationWsOptionStatus::Invalid ||
		!debugSettingsValid) {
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
	cohavora::plugin::PluginHost::Instance().RegisterBuiltinPlugins();
	{
		const std::string resolvedModelPacksDir =
			cohavora::plugin::ResolveVisionModelPacksDirectory(
				(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
				 + QStringLiteral("/model_packs")).toStdString());
		const QString modelPacksDir = QString::fromStdString(resolvedModelPacksDir);
		cohavora::plugin::ConfigureVisionPackEnvironmentForDirectory(resolvedModelPacksDir);
		if (QDir(modelPacksDir).exists()) {
			const std::string dirStr = modelPacksDir.toStdString();
			QThreadPool::globalInstance()->start([dirStr]() {
				(void)cohavora::plugin::ModelPackManager::Instance().RegisterPackDirectory(dirStr, false);
			});
		}
	}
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
	if (!stabilityLedger) {
		const auto stabilityPath = QDir(
			QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
			.filePath(QStringLiteral("telemetry/stability-ledger-v1.json"));
		stabilityLedger = std::make_shared<livekit::telemetry::StabilityLedger>(
			cohavora::platform::PathFromQString(stabilityPath));
	}
	bool telemetryIdentityFinalized = false;
	const auto finalizeTelemetryIdentity = [&](bool waitIfPending) {
		if (telemetryIdentityFinalized) return;
		if (waitIfPending && buildIdGuard.future.valid()) {
			buildIdGuard.future.wait();
		}
		std::string buildId;
		{
			std::lock_guard<std::mutex> lock(buildIdState->mutex);
			if (!buildIdState->ready) return;
			buildId = buildIdState->buildId;
			buildIdState->onReady = nullptr;
		}
		telemetryIdentityFinalized = true;
		crashProvider = livekit::telemetry::CrashEvidenceProvider::Install(
			crashRoot, std::string(diagnostics->run_id()), buildId, crashEnabled);
		crashScan.recovery.provider_configured = crashProvider->installed();
		processRun = std::make_shared<livekit::telemetry::ScopedProcessRun>(
			stabilityLedger, std::move(crashScan.recovery),
			std::string(diagnostics->run_id()), buildId);
		livekit::telemetry::InstallStabilityLedger(stabilityLedger);
		if (!processRun->started()) {
			qWarning() << "The local stability ledger is unavailable.";
		}
		diagnostics->TryEmit(livekit::diagnostic::Event::Started(
			buildId, livekit::telemetry::CurrentExecutablePdbIdentity()));
	};
	struct BuildIdDispatchDisarm final {
		std::shared_ptr<AsyncBuildIdState> state;
		std::future<void> &future;
		~BuildIdDispatchDisarm() {
			{
				std::lock_guard<std::mutex> lock(state->mutex);
				state->active = false;
				state->app = nullptr;
				state->onReady = nullptr;
			}
			if (future.valid()) future.wait();
		}
	} buildIdDisarm{buildIdState, buildIdGuard.future};
	{
		std::lock_guard<std::mutex> lock(buildIdState->mutex);
		if (!buildIdState->ready) {
			buildIdState->active = true;
			buildIdState->app = &app;
			buildIdState->onReady = [&] { finalizeTelemetryIdentity(false); };
		}
	}
	finalizeTelemetryIdentity(false);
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
#if COHAVORA_ENABLE_DEBUG_OPTIONS
	const auto pilotPath = qEnvironmentVariable("LIVEKIT_UIA_PILOT_PROBE");
	const auto pilotRun = qEnvironmentVariable("LIVEKIT_UIA_RUN_ID");
	const auto probeCapacityContract = qEnvironmentVariable("LIVEKIT_UIA_PROBE_CAPACITY_CONTRACT");
	const auto probeCapacityMaximum = qEnvironmentVariable("LIVEKIT_UIA_PROBE_CAPACITY_MAXIMUM_BYTES");
	bool probeCapacityNumberValid = false;
	const auto probeCapacityBytes = probeCapacityMaximum.toULongLong(&probeCapacityNumberValid);
	if (debugLogin.debugEnabled && (!probeCapacityContract.isEmpty() || !probeCapacityMaximum.isEmpty()) &&
		(probeCapacityContract != QStringLiteral("b14_native_probe_evidence_capacity_v2") ||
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
#else
	const QString pilotRun;
#endif
	app.setWindowIcon(QIcon(QStringLiteral(":/meeting-ui/icons/cohavora.svg")));
	MeetingUI::AppTranslation::install(app,
		MeetingUI::AppTranslation::startupLocale(app.arguments()));
	// Keep LTR layout chrome across all locales (including Arabic with BiDi text).
	app.setLayoutDirection(Qt::LeftToRight);
	// Windows appends this value to owned top-level window captions. Resolve it
	// only after translators are installed so diagnostic titles stay localized.
	app.setApplicationDisplayName(MeetingUI::AppBranding::displayName());
#if COHAVORA_ENABLE_DEBUG_OPTIONS
	OpenMeeting::initializeServiceEndpointPolicy(
		debugLogin.debugEnabled);
#else
	OpenMeeting::initializeServiceEndpointPolicy(false);
#endif

	// Set UI abstraction layer Integration
	MeetingUI::MeetingUiIntegration integration(debugStorage.enabled
		? cohavora::platform::QStringFromPath(debugStorage.emojiCache) : QString());
	Ui::Integration::Set(&integration);

	// Defer Telegram Desktop lib_ui styles and Emoji initialization until the
	// authenticated main window opens so login startup avoids resolving unused fonts.
	bool desktopUiInitialized = false;
	const auto ensureDesktopUiInitialized = [&] {
		if (desktopUiInitialized) return;
		desktopUiInitialized = true;
		style::StartManager(100);
		Ui::Emoji::Init();
	};
	struct DesktopUiLifecycleGuard {
		bool &initialized;
		~DesktopUiLifecycleGuard() {
			if (initialized) {
				Ui::Emoji::Clear();
				style::StopManager();
			}
		}
	} uiLifecycleGuard{desktopUiInitialized};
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
		finalizeTelemetryIdentity(true);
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
	int startupExitCode = 0;
	const QString appExecutablePath = QCoreApplication::applicationFilePath();
	const QStringList safeRestartArguments = [](QStringList rawArgs) {
		QStringList filtered;
		for (int i = 1; i < rawArgs.size(); ++i) {
			const QString &arg = rawArgs.at(i);
			if (arg == QStringLiteral("--automation-ws-port") ||
				arg == QStringLiteral("--automation-ws-ready-file") ||
				arg == QStringLiteral("-u") ||
				arg == QStringLiteral("--username") ||
				arg == QStringLiteral("-p") ||
				arg == QStringLiteral("--password")) {
				if (i + 1 < rawArgs.size()) {
					auto &secretVal = rawArgs[i + 1];
					secretVal.fill(QChar(u'\0'));
					secretVal.clear();
				}
				++i; // Skip the paired transient value token
				continue;
			}
			if (arg.startsWith(QStringLiteral("--automation-ws-port=")) ||
				arg.startsWith(QStringLiteral("--automation-ws-ready-file=")) ||
				arg.startsWith(QStringLiteral("--username=")) ||
				arg.startsWith(QStringLiteral("--password="))) {
				auto &secretVal = rawArgs[i];
				secretVal.fill(QChar(u'\0'));
				secretVal.clear();
				continue;
			}
			filtered.append(arg);
		}
		return filtered;
	}(QCoreApplication::arguments());
	bool restartAfterShutdown = false;
#if COHAVORA_ENABLE_DEBUG_OPTIONS
	if (debugLogin.status == MeetingApp::DebugLoginOptionStatus::Enabled) {
		const bool loggedIn = LoginWithDebugCredentials(
			session, debugLogin.account, debugLogin.password);
		debugLogin.clearPassword();
		if (!loggedIn) {
			qCritical() << "Automated debug sign-in failed or timed out.";
			diagnosticClose.reason = livekit::diagnostic::ShutdownReason::LoginRejected;
			startupExitCode = 3;
		}
	}
#endif

	std::unique_ptr<MeetingUI::MainShellWindowInterface> mainWindow;
	MeetingUI::MeetingMainWindow *meetingMainWindowPtr = nullptr;
	QPointer<MeetingUI::LoginDialog> startupLogin;
#if defined(__linux__)
	QPointer<QTimer> startupLoadingTimer;
	QPointer<QWidget> startupLoadingCard;
#endif
	bool startupFinished = false;
	bool startupStopped = false;
	const auto dismissStartupLoading = [&] {
#if defined(__linux__)
		if (startupLoadingTimer) {
			startupLoadingTimer->stop();
			startupLoadingTimer->deleteLater();
			startupLoadingTimer = nullptr;
		}
		if (startupLoadingCard) {
			startupLoadingCard->close();
			startupLoadingCard->deleteLater();
			startupLoadingCard = nullptr;
		}
#endif
	};

	app.setQuitOnLastWindowClosed(false);
	MeetingApp::AsyncShutdownGuard shutdownGuard(app,
		[&](std::function<void()> finished) {
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
			if (automationBridge) {
				automationBridge->Stop();
			}
#endif
			startupStopped = true;
			finalizeTelemetryIdentity(true);
			dismissStartupLoading();
			if (startupLogin) startupLogin->reject();
			shutdownService.CloseHeapMaintenanceAdmission();
			// Close producers before closing cleanup admission. Meeting windows
			// are heap-owned, WA_DeleteOnClose widgets; explicitly destroy any
			// remaining hidden ones so their coordinators cannot enqueue later.
			if (mainWindow) {
				mainWindow->prepareForQuit();
				if (auto *winWidget = mainWindow->asWidget()) {
					winWidget->close();
				}
			}
			auto finalizeStep = std::make_shared<std::function<void()>>();
			std::weak_ptr<std::function<void()>> weakFinalize = finalizeStep;
			*finalizeStep = [&, finished = std::move(finished), weakFinalize]() mutable {
				const auto *curThread = QThread::currentThread();
				if (curThread && curThread->loopLevel() > 1) {
					if (auto *popup = QApplication::activePopupWidget()) {
						popup->close();
					}
					if (auto *modal = QApplication::activeModalWidget()) {
						if (auto *dialog = qobject_cast<QDialog *>(modal)) {
							dialog->reject();
						} else {
							modal->close();
						}
					}
					for (auto *topWidget : QApplication::topLevelWidgets()) {
						if (auto *dlg = qobject_cast<QDialog *>(topWidget)) {
							if (dlg->isVisible() || dlg->isModal()) {
								dlg->reject();
							}
						}
					}
					if (auto locked = weakFinalize.lock()) {
						QTimer::singleShot(10, &app, [locked] { (*locked)(); });
					}
					return;
				}

				// Deleting a room can also destroy other top-level widgets in the snapshot.
				QList<QPointer<MeetingUI::MeetingRoomWindow>> rooms;
				for (auto* widget : QApplication::topLevelWidgets()) {
					if (auto* room = qobject_cast<MeetingUI::MeetingRoomWindow*>(widget)) {
						rooms.append(QPointer<MeetingUI::MeetingRoomWindow>(room));
					}
				}
				for (const auto& room : rooms) {
					if (room) {
						room->close();
#ifdef Q_OS_LINUX
						if (livekit::render::GlVideoCanvas::deferWaylandWindowDeletion(room.data())) continue;
#endif
						delete room.data();
					}
				}
				meetingMainWindowPtr = nullptr;
				mainWindow.reset();
				MeetingUI::MeetingRoomWindow::closeStandaloneNotices();
				MeetingUI::MeetingLogConsoleWindow::DestroyInstance();
				// Drain all active DX11/module and OpenGL render owners across every
				// desktop platform before exiting app.exec() so worker threads never
				// race ~QApplication or static telemetry/CRT destructors.
#ifdef Q_OS_LINUX
				constexpr int kShutdownStepCount = 4;
#else
				constexpr int kShutdownStepCount = 3;
#endif
				auto remaining = std::make_shared<std::atomic<int>>(kShutdownStepCount);
				auto sawRetainedFailure = std::make_shared<std::atomic<bool>>(false);
				auto completeStep = [remaining, sawRetainedFailure, finished = std::move(finished)](bool retainedFailure) mutable {
					if (retainedFailure) {
						sawRetainedFailure->store(true, std::memory_order_release);
					}
					if (remaining->fetch_sub(1, std::memory_order_acq_rel) == 1) {
						if (sawRetainedFailure->load(std::memory_order_acquire)) {
							std::_Exit(1);
						}
						if (finished) finished();
					}
				};
#ifdef Q_OS_LINUX
				session.shutdownCredentialsAsync([completeStep]() mutable { completeStep(false); });
#endif
				livekit::render::ModuleVideoCanvas::drainRenderOwners(completeStep);
				livekit::render::GlVideoCanvas::drainWaylandOwners(completeStep);
				using DrainOutcome = OpenMeeting::SessionShutdownService::DrainOutcome;
				shutdownService.DrainWithOutcomeAsync([&, completeStep](DrainOutcome initialOutcome) mutable {
					const bool hadRetainedFailure = (initialOutcome != DrainOutcome::DrainedClean);
					shutdownService.SubmitCleanup(
						[history = std::move(telemetryHistory), run = std::move(processRun),
						 diagnostics, hadRetainedFailure]() mutable {
							// All final session snapshots have entered the history queue.
							const auto historyClose = history->Close();
							if (hadRetainedFailure ||
							    historyClose.state != livekit::telemetry::TelemetryCloseState::Completed) {
								diagnostics->TryEmit(livekit::diagnostic::Event::Issue(
									livekit::diagnostic::IssueCode::NativeCleanupFailed));
							}
							livekit::telemetry::InstallTelemetryHistoryStore({});
							history.reset();
							run.reset();
							livekit::telemetry::InstallStabilityLedger({});
							diagnostics->Close(livekit::diagnostic::ShutdownReason::UserExit);
						});
					if (hadRetainedFailure) {
						// Retained native owners remain safely isolated in failedJobs; once
						// the final telemetry/diagnostic flush finishes, terminate cleanly
						// without running static destructors over unsafe resources.
						shutdownService.DrainWithOutcomeAsync([completeStep](DrainOutcome) mutable {
							completeStep(true);
						});
					} else {
						shutdownService.ShutdownAsync([completeStep]() mutable {
							completeStep(false);
						});
					}
				});
			};
			(*finalizeStep)();
		}, [&] {
			// Prepare main shell for quit and reject active popups/modals without
			// deleting their parent while nested exec() frames are still unwinding.
			if (startupLogin) {
				startupLogin->reject();
			}
			if (mainWindow) {
				mainWindow->prepareForQuit();
				if (auto *winWidget = mainWindow->asWidget()) {
					winWidget->close();
				}
			}
			if (auto *popup = QApplication::activePopupWidget()) {
				popup->close();
			}
			if (auto* modal = QApplication::activeModalWidget()) {
				if (auto* dialog = qobject_cast<QDialog*>(modal)) dialog->reject();
				else modal->close();
			}
			for (auto *topWidget : QApplication::topLevelWidgets()) {
				if (auto *dlg = qobject_cast<QDialog *>(topWidget)) {
					if (dlg->isVisible() || dlg->isModal()) {
						dlg->reject();
					}
				}
			}
		});
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
	if (automationBridge) {
		automationBridge->setQuitHandler([&] { shutdownGuard.Request(); });
	}
#endif
	QObject::connect(&app, &QGuiApplication::commitDataRequest, &app,
		[&](QSessionManager &) {
			if (mainWindow) {
				mainWindow->setSessionEndPending(true);
			}
		}, Qt::DirectConnection);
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

	const auto showAuthenticatedMain = [&] {
		dismissStartupLoading();
		if (startupStopped || startupFinished || !session.isLoggedIn()) return;
		startupFinished = true;
		if (pilotProbe) {
			// Bind the native authenticated account to the independent receiver
			// without exporting the account ID or relying on a display-name override.
			const auto fingerprint = QCryptographicHash::hash(
				(pilotRun + QLatin1Char(':') + session.userId()).toUtf8(),
				QCryptographicHash::Sha256).toHex().toStdString();
			pilotParticipant->store(
				std::make_shared<const std::string>(fingerprint),
				std::memory_order_release);
		}
		ensureDesktopUiInitialized();
		if (session.activeWorkspaceMode() == OpenMeeting::WorkspaceMode::Channel) {
			meetingMainWindowPtr = nullptr;
			mainWindow = std::make_unique<MeetingUI::ChannelMainWindow>();
		} else {
			auto meetingWindow = std::make_unique<MeetingUI::MeetingMainWindow>();
			meetingMainWindowPtr = meetingWindow.get();
			mainWindow = std::move(meetingWindow);
		}
		mainWindow->setQuitRequestedHandler([&] { shutdownGuard.Request(); });
		mainWindow->setRestartRequestedHandler([&] {
			restartAfterShutdown = true;
			shutdownGuard.Request();
		});
		mainWindow->setSkipSpontaneousCloseConfirmation(
			IsAutomatedOrHeadlessLaunch(debugLogin.debugEnabled, nativeAutomationWsRequested));
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
		if (automationBridge) {
			automationBridge->setMainWindow(meetingMainWindowPtr);
		}
#endif
		if (auto *winWidget = mainWindow->asWidget()) {
			if (IsAutomatedOrHeadlessLaunch(debugLogin.debugEnabled, nativeAutomationWsRequested)) {
				winWidget->show();
			} else {
				MeetingUI::AppTheme::showWithFade(*winWidget, 140);
			}
		}
	};
	std::function<void()> showStartupLogin;
	showStartupLogin = [&] {
		dismissStartupLoading();
		if (startupStopped || startupFinished || startupLogin) return;
		startupLogin = new MeetingUI::LoginDialog(session);
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
		if (automationBridge) {
			automationBridge->setLoginDialog(startupLogin);
		}
#endif
		startupLogin->setAttribute(Qt::WA_DeleteOnClose);
		QObject::connect(startupLogin, &QDialog::accepted, &app, [&] {
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
			if (automationBridge) {
				automationBridge->setLoginDialog(nullptr);
			}
#endif
			if (session.isLoggedIn()) {
				showAuthenticatedMain();
				return;
			}
			if (!IsAutomatedOrHeadlessLaunch(debugLogin.debugEnabled, nativeAutomationWsRequested)) {
				QMessageBox::warning(
					nullptr,
					QCoreApplication::translate("MeetingUI", "Sign-In Incomplete"),
					QCoreApplication::translate("MeetingUI", "Your sign-in session could not be established. Please sign in again."));
			}
			if (startupLogin) startupLogin->deleteLater();
			startupLogin = nullptr;
			QTimer::singleShot(0, &app, showStartupLogin);
		});
		QObject::connect(startupLogin, &QDialog::rejected, &app, [&] {
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
			if (automationBridge) {
				automationBridge->setLoginDialog(nullptr);
			}
#endif
			shutdownGuard.Request();
		});
		if (IsAutomatedOrHeadlessLaunch(debugLogin.debugEnabled, nativeAutomationWsRequested)) {
			startupLogin->open();
		} else {
			const bool fadePrepared = MeetingUI::AppTheme::prepareWindowFadeIn(*startupLogin);
			startupLogin->open();
			if (fadePrepared) {
				MeetingUI::AppTheme::startWindowFadeInWhenReady(*startupLogin, 140);
			}
		}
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
#if defined(__linux__)
		if (!IsAutomatedOrHeadlessLaunch(debugLogin.debugEnabled, nativeAutomationWsRequested)) {
			startupLoadingTimer = new QTimer(&app);
			startupLoadingTimer->setSingleShot(true);
			QObject::connect(startupLoadingTimer, &QTimer::timeout, &app, [&] {
				if (startupFinished || startupStopped || startupLogin || startupLoadingCard ||
					IsAutomatedOrHeadlessLaunch(debugLogin.debugEnabled, nativeAutomationWsRequested)) {
					return;
				}
				auto *card = new QWidget(nullptr, Qt::Window | Qt::FramelessWindowHint);
				card->setObjectName(QStringLiteral("startupLoadingCard"));
				card->setWindowTitle(MeetingUI::AppBranding::displayName());
				card->setAttribute(Qt::WA_QuitOnClose, false);
				card->setFixedSize(320, 128);

				auto *rootLayout = new QVBoxLayout(card);
				rootLayout->setContentsMargins(0, 0, 0, 0);

				auto *surface = new QFrame(card);
				surface->setObjectName(QStringLiteral("startupLoadingSurface"));
				surface->setProperty("linuxWindowFrameSurface", true);
				surface->setStyleSheet(QStringLiteral(
					"QFrame#startupLoadingSurface { background-color: %1; border: none; }")
					.arg(MeetingUI::AppTheme::color(MeetingUI::AppTheme::ColorRole::Surface).name()));
				rootLayout->addWidget(surface);

				auto *bodyLayout = new QVBoxLayout(surface);
				bodyLayout->setContentsMargins(24, 24, 24, 24);
				bodyLayout->setSpacing(10);
				bodyLayout->addStretch(1);

				auto *brandLabel = new QLabel(MeetingUI::AppBranding::displayName(), surface);
				brandLabel->setAlignment(Qt::AlignCenter);
				QFont brandFont = QApplication::font();
				brandFont.setPixelSize(16);
				brandFont.setBold(true);
				brandLabel->setFont(brandFont);
				brandLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
					.arg(MeetingUI::AppTheme::color(MeetingUI::AppTheme::ColorRole::Text).name()));
				bodyLayout->addWidget(brandLabel);

				auto *statusLabel = new QLabel(
					QCoreApplication::translate("MeetingUI", "Restoring sign-in session..."),
					surface);
				statusLabel->setAlignment(Qt::AlignCenter);
				statusLabel->setWordWrap(true);
				QFont statusFont = QApplication::font();
				statusFont.setPixelSize(13);
				statusLabel->setFont(statusFont);
				statusLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
					.arg(MeetingUI::AppTheme::color(MeetingUI::AppTheme::ColorRole::TextSecondary).name()));
				bodyLayout->addWidget(statusLabel);

				bodyLayout->addStretch(1);

				auto *shimmer = new StartupShimmerBar(surface);
				bodyLayout->addWidget(shimmer);

				MeetingUI::installFramelessDialogFrame(*card, {
					.radius = 14,
					.resizable = false,
					.captionHitTest = [](QPoint) { return true; },
				});
				MeetingUI::AppTheme::centerOnScreen(*card);
				startupLoadingCard = card;
				MeetingUI::AppTheme::showWithFade(*card, 140);
			});
			startupLoadingTimer->start(120);
		}
		session.restoreSavedSessionAsync([&] {
			if (startupStopped || startupFinished) return;
			if (!session.hasSavedSession() || !session.isAutoLogin()) {
				showStartupLogin();
				return;
			}
			session.resumeSavedSessionAsync(true, std::nullopt, [&](bool restored) {
				if (startupStopped || startupFinished) return;
				if (restored && session.isLoggedIn()) showAuthenticatedMain();
				else showStartupLogin();
			});
		});
#else
		session.resumeSavedSession(true);
		if (session.isLoggedIn() && session.isAutoLogin()) {
			showAuthenticatedMain();
		} else {
			showStartupLogin();
		}
#endif
	});

	const int result = app.exec();
	const bool probeEvidenceComplete = !pilotProbe || pilotProbe->Finish();

	livekit::WebRTCManager::Instance().Deinitialize();

	if (result == 0 && startupExitCode != 0) return startupExitCode;
	if (result == 0 && !probeEvidenceComplete) return 5;
	if (restartAfterShutdown && result == 0 && !appExecutablePath.isEmpty()) {
		QProcess proc;
		proc.setProgram(appExecutablePath);
		proc.setArguments(safeRestartArguments);
		auto env = QProcessEnvironment::systemEnvironment();
		env.remove(QStringLiteral("COHAVORA_AUTOMATION_WS_PORT"));
		env.remove(QStringLiteral("COHAVORA_AUTOMATION_WS_SECRET"));
		env.remove(QStringLiteral("COHAVORA_AUTOMATION_WS_READY_FILE"));
		proc.setProcessEnvironment(env);
		if (!proc.startDetached()) {
			qWarning() << "Failed to start detached Cohavora instance for workspace mode switch.";
		}
	}
	return result;
}

int main(int argc, char *argv[]) {
	cohavora::platform::InitializeAllocatorRuntime();
#if defined(__linux__) && defined(__GLIBC__)
	if (!std::getenv("MALLOC_ARENA_MAX")) {
		::mallopt(M_ARENA_MAX, 4);
	}
#endif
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
