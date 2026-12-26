// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#if defined(COHAVORA_ENABLE_AUTOMATION_WS)

#include "src/app/automation_ws_options.h"
#include "src/automation/automation_ws_server.h"

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QVector>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

class QApplication;
class QThread;
class QTimer;

namespace livekit::diagnostic {
class DiagnosticPipeline;
}

namespace livekit::telemetry {
class TelemetryHistoryStore;
}

namespace OpenMeeting {
class MeetingCoordinator;
}

namespace MeetingUI {
class LoginDialog;
class MeetingMainWindow;
class MeetingRoomWindow;
}

namespace MeetingApp {

class AutomationHostBridge final {
public:
	AutomationHostBridge(
		QApplication &app,
		std::shared_ptr<livekit::diagnostic::DiagnosticPipeline> diagnostics,
		std::shared_ptr<livekit::telemetry::TelemetryHistoryStore> telemetryHistory,
		std::function<bool()> shutdownPendingFn,
		bool headlessLaunch);
	~AutomationHostBridge();

	AutomationHostBridge(const AutomationHostBridge &) = delete;
	AutomationHostBridge &operator=(const AutomationHostBridge &) = delete;

	bool Start(AutomationWsOptions &options, QString *errorOut = nullptr);
	void Stop();

	void setLoginDialog(MeetingUI::LoginDialog *dialog);
	void setMainWindow(MeetingUI::MeetingMainWindow *mainWindow);
	void setQuitHandler(std::function<void()> handler);

	[[nodiscard]] bool isRunning() const noexcept {
		return server_.IsRunning();
	}
	[[nodiscard]] std::uint16_t boundPort() const noexcept {
		return server_.BoundPort();
	}

	static constexpr std::size_t kMaxRetainedUiTimingEvents = 512;

private:
	struct UiTimingRingBuffer;

	void handleRequest(
		std::string_view requestType,
		const nlohmann::json &requestData,
		cohavora::automation::CompleteFn complete);

	void dispatchOnUiThread(
		std::string_view requestType,
		const nlohmann::json &requestData,
		cohavora::automation::CompleteFn complete);

	void installSessionObservers();
	void installDiagnosticMirror();
	void restoreDiagnosticMirror();
	void syncActiveCoordinator();
	void attachCoordinator(OpenMeeting::MeetingCoordinator *coordinator);
	void detachCoordinator();
	void pollLowFreqEvents();
	nlohmann::json buildUiTimingSamplesPayload(const nlohmann::json &requestData) const;
	nlohmann::json writeSupportBundleArtifacts(
		const std::filesystem::path &targetDirectory,
		bool telemetryExported,
		const std::string &telemetryReason) const;

	OpenMeeting::MeetingCoordinator *resolveCoordinator() const;
	MeetingUI::MeetingRoomWindow *resolveRoomWindow() const;
	MeetingUI::LoginDialog *resolveLoginDialog() const;

	cohavora::automation::AutomationWsServer server_;
	std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
	QPointer<QApplication> app_;
	QPointer<MeetingUI::LoginDialog> loginDialog_;
	QPointer<MeetingUI::MeetingMainWindow> mainWindow_;
	QPointer<OpenMeeting::MeetingCoordinator> observedCoordinator_;

	std::shared_ptr<livekit::diagnostic::DiagnosticPipeline> diagnostics_;
	std::shared_ptr<livekit::telemetry::TelemetryHistoryStore> telemetryHistory_;
	std::shared_ptr<UiTimingRingBuffer> uiTimingRing_;
	bool diagnosticMirrorInstalled_ = false;
	std::function<bool()> shutdownPendingFn_;
	std::function<void()> quitHandler_;
	bool headlessLaunch_ = false;

	std::unique_ptr<QObject> sessionObserverContext_;
	std::unique_ptr<QObject> coordinatorObserverContext_;
	std::unique_ptr<QTimer> eventPollTimer_;
	QString lastStateDetail_;
	std::uint64_t lastDiagnosticDrops_ = 0;
	std::uint64_t lastRemoteVideoFirstFrames_ = 0;

	std::mutex calibrationMutex_;
	QThread *calibrationThread_ = nullptr;
	bool calibration_running_ = false;
	std::shared_ptr<std::atomic<bool>> calibrationCancelFlag_;
	std::shared_ptr<std::atomic<bool>> meetingBusy_ = std::make_shared<std::atomic<bool>>(false);
};

} // namespace MeetingApp

#endif // COHAVORA_ENABLE_AUTOMATION_WS
