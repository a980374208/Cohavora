// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#if defined(COHAVORA_ENABLE_AUTOMATION_WS)

#include "src/app/automation_host_bridge.h"

#include "src/core/call_invite_controller.h"
#include "src/core/contact_catalog_controller.h"
#include "src/core/meeting_catalog_controller.h"
#include "src/core/meeting_coordinator.h"
#include "src/e2ee/meeting_encryption.h"
#include "src/net/session_manager.h"
#include "src/platform/qt_path.h"
#include "src/core/room.h"
#include "src/telemetry/build_identity.h"
#include "src/telemetry/diagnostic_pipeline.h"
#include "src/telemetry/frame_trace_controller.h"
#include "src/telemetry/frame_trace_snapshot.h"
#include "src/telemetry/codec_timing_probe.h"
#include "src/telemetry/log_redaction.h"
#include "src/telemetry/perf_calibration_probe.h"
#include "src/telemetry/perf_probe_control.h"
#include "src/telemetry/telemetry_report.h"
#include "src/telemetry/thread_role_metrics.h"
#include "src/ui/app_theme.h"
#include "src/ui/app_translation.h"
#include "src/ui/login_dialog.h"
#include "src/ui/meeting_chat_sidebar_widget.h"
#include "src/ui/meeting_encryption_panel.h"
#include "src/ui/meeting_log_console.h"
#include "src/ui/meeting_main_window.h"
#include "src/ui/meeting_room_window.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QJsonObject>
#include <QtCore/QMetaObject>
#include <QtCore/QTimeZone>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtWidgets/QApplication>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <unordered_set>
#include <utility>
#include <vector>

namespace MeetingApp {
namespace {

using cohavora::automation::CompleteFn;
using cohavora::automation::EventSubscription;
using cohavora::automation::RequestOutcome;
using cohavora::automation::RequestStatusCode;

std::string HostPlatformName() {
#if defined(Q_OS_WIN)
	return "windows";
#elif defined(Q_OS_MACOS)
	return "macos";
#elif defined(Q_OS_LINUX)
	return "linux";
#else
	return "unknown";
#endif
}

std::string MeetingStateName(OpenMeeting::MeetingState state) {
	switch (state) {
	case OpenMeeting::MeetingState::Idle: return "Idle";
	case OpenMeeting::MeetingState::Validating: return "Validating";
	case OpenMeeting::MeetingState::FetchingCredentials: return "FetchingCredentials";
	case OpenMeeting::MeetingState::ConnectingRoom: return "ConnectingRoom";
	case OpenMeeting::MeetingState::StartingLocalMedia: return "StartingLocalMedia";
	case OpenMeeting::MeetingState::InMeeting: return "InMeeting";
	case OpenMeeting::MeetingState::Reconnecting: return "Reconnecting";
	case OpenMeeting::MeetingState::Leaving: return "Leaving";
	case OpenMeeting::MeetingState::Failed: return "Failed";
	}
	return "Unknown";
}

bool IsMeetingStateBusy(OpenMeeting::MeetingState state) noexcept {
	return state != OpenMeeting::MeetingState::Idle &&
		state != OpenMeeting::MeetingState::Failed;
}

std::string SessionPhaseName(cohavora::session::SessionPhase phase) {
	using P = cohavora::session::SessionPhase;
	switch (phase) {
	case P::Idle: return "Idle";
	case P::ConnectingRoom: return "ConnectingRoom";
	case P::RoomConnected: return "RoomConnected";
	case P::StartingLocalMedia: return "StartingLocalMedia";
	case P::InMeeting: return "InMeeting";
	case P::Reconnecting: return "Reconnecting";
	case P::RollingBack: return "RollingBack";
	case P::Leaving: return "Leaving";
	case P::Failed: return "Failed";
	}
	return "Unknown";
}

std::string StartupOutcomeName(cohavora::session::StartupOutcome outcome) {
	using O = cohavora::session::StartupOutcome;
	switch (outcome) {
	case O::Pending: return "Pending";
	case O::Committed: return "Committed";
	case O::DegradedPartialMedia: return "DegradedPartialMedia";
	case O::DegradedListenOnly: return "DegradedListenOnly";
	case O::Failed: return "Failed";
	case O::Cancelled: return "Cancelled";
	}
	return "Unknown";
}

std::string TrackStartupStateName(cohavora::session::TrackStartupState st) {
	using S = cohavora::session::TrackStartupState;
	switch (st) {
	case S::Skipped: return "Skipped";
	case S::Pending: return "Pending";
	case S::Ready: return "Ready";
	case S::PermissionDenied: return "PermissionDenied";
	case S::Failed: return "Failed";
	case S::Cancelled: return "Cancelled";
	}
	return "Unknown";
}

std::string ScreenShareStateName(livekit::ScreenShareState state) {
	using S = livekit::ScreenShareState;
	switch (state) {
	case S::Idle: return "Idle";
	case S::Starting: return "Starting";
	case S::Active: return "Active";
	case S::Stopping: return "Stopping";
	case S::Failed: return "Failed";
	case S::StopFailed: return "StopFailed";
	case S::AwaitingPermission: return "AwaitingPermission";
	}
	return "Unknown";
}

std::string ScreenShareAudioStateName(livekit::ScreenShareAudioState state) {
	using A = livekit::ScreenShareAudioState;
	switch (state) {
	case A::Disabled: return "Disabled";
	case A::Starting: return "Starting";
	case A::Active: return "Active";
	case A::Stopping: return "Stopping";
	case A::Failed: return "Failed";
	case A::StopFailed: return "StopFailed";
	}
	return "Unknown";
}

QString SystemAudioHintText(const livekit::SystemAudioCapabilities &caps) {
	if (caps.supports_output_selection) {
		return caps.available
			? QCoreApplication::translate("MeetingUI",
				"Shares other applications playing through the selected output. Cohavora and streams with no known application are excluded. Audio is independent of the selected screen or window.")
			: QCoreApplication::translate("MeetingUI",
				"System audio sharing is unavailable in this build. Video sharing is available.");
	}
	return caps.available
		? QCoreApplication::translate("MeetingUI",
			"Shares audio from other applications across playback devices. Cohavora meeting audio is excluded. Audio is independent of the selected screen or window.")
		: QCoreApplication::translate("MeetingUI",
			"System audio sharing requires Windows 10 (Build 20348) or Windows 11 with Windows Audio service available. Video sharing is available.");
}

std::string LayoutModeName(livekit::VideoLayoutMode mode) {
	switch (mode) {
	case livekit::VideoLayoutMode::Auto: return "auto";
	case livekit::VideoLayoutMode::Grid: return "grid";
	case livekit::VideoLayoutMode::Speaker: return "speaker";
	case livekit::VideoLayoutMode::PictureInPicture: return "pip";
	}
	return "auto";
}

std::string SpeakerLayoutName(livekit::SpeakerLayout layout) {
	switch (layout) {
	case livekit::SpeakerLayout::Right: return "right";
	case livekit::SpeakerLayout::Top: return "top";
	case livekit::SpeakerLayout::TopLeft: return "top-left";
	case livekit::SpeakerLayout::BottomLeft: return "bottom-left";
	case livekit::SpeakerLayout::Floating: return "floating";
	}
	return "right";
}

std::optional<livekit::SpeakerLayout> ParseSpeakerLayout(const std::string &raw) {
	if (raw == "right") return livekit::SpeakerLayout::Right;
	if (raw == "top") return livekit::SpeakerLayout::Top;
	if (raw == "top-left" || raw == "top_left") return livekit::SpeakerLayout::TopLeft;
	if (raw == "bottom-left" || raw == "bottom_left") return livekit::SpeakerLayout::BottomLeft;
	if (raw == "floating") return livekit::SpeakerLayout::Floating;
	return std::nullopt;
}

std::string ScreenShareResName(int res) {
	switch (res) {
	case 0: return "auto";
	case 1: return "720p";
	case 2: return "1080p";
	case 3: return "1440p";
	case 4: return "native";
	case 5: return "2160p";
	default: return "auto";
	}
}

std::optional<int> ParseScreenShareRes(const std::string &raw) {
	if (raw == "auto") return 0;
	if (raw == "720p") return 1;
	if (raw == "1080p") return 2;
	if (raw == "1440p") return 3;
	if (raw == "native") return 4;
	if (raw == "2160p" || raw == "4k") return 5;
	return std::nullopt;
}

nlohmann::json SerializePreferencesSnapshot(const OpenMeeting::SessionManager &session) {
	const auto &prefs = session.mediaPreferences();
	const auto &sec = session.meetingSecurityPreferences();
	return nlohmann::json{
		{"enableMicrophoneOnJoin", prefs.enableMicrophone},
		{"enableCameraOnJoin", prefs.enableVideo},
		{"enableSpeakerOnJoin", prefs.enableSpeaker},
		{"pushToTalkWhenMuted", prefs.pushToTalkWhenMuted},
		{"echoCancellation", prefs.echoCancellation},
		{"noiseSuppression", prefs.noiseSuppression},
		{"audioNoiseSuppressionMode", livekit::ToString(prefs.noiseSuppressionMode)},
		{"audioDenoisePluginId", prefs.audioDenoisePluginId.toStdString()},
		{"autoGainControl", prefs.autoGainControl},
		{"videoEffectConfigJson", prefs.videoEffectConfigJson.toStdString()},
		{"showDanmaku", prefs.showDanmaku},
		{"videoEncoderPreference", prefs.videoEncoderPreference.toStdString()},
		{"cameraVideoCodec", prefs.cameraVideoCodec.toStdString()},
		{"screenShareVideoCodec", prefs.screenShareVideoCodec.toStdString()},
		{"screenShareResolution", ScreenShareResName(prefs.screenShareResolution)},
		{"screenShareFps", prefs.screenShareFps},
		{"videoCaptureWidth", prefs.videoCaptureWidth},
		{"videoCaptureHeight", prefs.videoCaptureHeight},
		{"videoCaptureFps", prefs.videoCaptureFps},
		{"showActiveSpeaker", prefs.showActiveSpeaker},
		{"stayInMeetingWhenLocked", prefs.stayInMeetingWhenLocked},
		{"quitOnMainWindowClose", prefs.quitOnMainWindowClose},
		{"quickMeetingsE2ee", sec.quickMeetingsE2ee},
		{"screenShareE2ee", sec.screenShareE2ee},
		{"meetingDetailsE2ee", sec.meetingDetailsE2ee},
		{"allMeetingsE2ee", sec.allMeetingsE2ee},
		{"persistEncryptedMeetingHistory", sec.persistEncryptedMeetingHistory},
		{"hasMeetingEncryptionKey", session.hasMeetingEncryptionKey()},
		{"theme", MeetingUI::AppTheme::themeId(MeetingUI::AppTheme::selectedTheme()).toStdString()},
		{"language", MeetingUI::AppTranslation::languageId(MeetingUI::AppTranslation::selectedLanguage()).toStdString()},
	};
}

void ScrubQString(QString &value) noexcept {
	if (!value.isEmpty()) {
		value.fill(QChar(u'\0'));
		value.clear();
	}
}

void ScrubByteVector(std::vector<uint8_t> &value) noexcept {
	if (!value.empty()) {
		volatile uint8_t *p = value.data();
		for (std::size_t i = 0; i < value.size(); ++i) {
			p[i] = 0;
		}
	}
	std::vector<uint8_t>{}.swap(value);
}

bool HasJsonBool(const nlohmann::json &obj, const char *camel, const char *snake, bool &out) {
	if (obj.contains(camel) && obj[camel].is_boolean()) {
		out = obj[camel].get<bool>();
		return true;
	}
	if (snake && obj.contains(snake) && obj[snake].is_boolean()) {
		out = obj[snake].get<bool>();
		return true;
	}
	return false;
}

bool HasJsonString(const nlohmann::json &obj, const char *camel, const char *snake, std::string &out) {
	if (obj.contains(camel) && obj[camel].is_string()) {
		out = obj[camel].get<std::string>();
		return true;
	}
	if (snake && obj.contains(snake) && obj[snake].is_string()) {
		out = obj[snake].get<std::string>();
		return true;
	}
	return false;
}

bool HasJsonInt(const nlohmann::json &obj, const char *camel, const char *snake, int &out) {
	if (obj.contains(camel) && obj[camel].is_number_integer()) {
		out = obj[camel].get<int>();
		return true;
	}
	if (snake && obj.contains(snake) && obj[snake].is_number_integer()) {
		out = obj[snake].get<int>();
		return true;
	}
	return false;
}

nlohmann::json SerializeDemandPlan(const livekit::VideoDemandPlan &plan) {
	return nlohmann::json{
		{"coordinatorSession", plan.coordinator_session},
		{"viewRevision", plan.view_revision},
		{"policyRevision", plan.policy_revision},
		{"catalogRevision", plan.catalog_revision},
		{"mode", LayoutModeName(plan.mode)},
		{"speakerLayout", SpeakerLayoutName(plan.speaker_layout)},
		{"speakingOnly", plan.speaking_only},
		{"page", plan.page},
		{"pageSize", plan.page_size},
		{"pageCount", plan.page_count},
		{"visibleSeatCount", plan.visible_seats.size()},
		{"selectedVideoCount", plan.selected_video.size()},
		{"selectedAudioCount", plan.selected_audio.size()},
		{"floatingStripActive", plan.floating_strip_active},
		{"showLocalParticipant", plan.show_local_participant},
		{"showLocalScreenShare", plan.show_local_screen_share},
	};
}

const char *TimingMetricName(livekit::diagnostic::TimingMetric metric) noexcept {
	switch (metric) {
	case livekit::diagnostic::TimingMetric::JoinReady: return "join_ready";
	case livekit::diagnostic::TimingMetric::LeaveComplete: return "leave_complete";
	case livekit::diagnostic::TimingMetric::UiFirstPaint: return "ui_first_paint";
	}
	return "unknown";
}

const char *TimingSceneName(livekit::diagnostic::TimingScene scene) noexcept {
	switch (scene) {
	case livekit::diagnostic::TimingScene::Meeting: return "meeting";
	case livekit::diagnostic::TimingScene::Settings: return "settings";
	}
	return "unknown";
}

const char *TimingPhaseName(livekit::diagnostic::TimingPhase phase) noexcept {
	switch (phase) {
	case livekit::diagnostic::TimingPhase::Started: return "started";
	case livekit::diagnostic::TimingPhase::Bound: return "bound";
	case livekit::diagnostic::TimingPhase::Terminal: return "terminal";
	}
	return "unknown";
}

std::string FormatErrorCodeUtf8(const std::error_code &ec) {
	const std::string raw = ec.message();
#if defined(Q_OS_WIN)
	const QString text = QString::fromLocal8Bit(raw.data(), static_cast<int>(raw.size())).trimmed();
#else
	const QString text = QString::fromUtf8(raw.data(), static_cast<int>(raw.size())).trimmed();
#endif
	std::string summary = std::string(ec.category().name()) + ":" + std::to_string(ec.value());
	if (!text.isEmpty()) {
		const QByteArray utf8 = text.toUtf8();
		return std::string(utf8.constData(), static_cast<std::size_t>(utf8.size())) + " [" + summary + "]";
	}
	return summary;
}

bool WriteTextFileAtomically(
	const std::filesystem::path &targetPath,
	const std::string &content,
	std::string &errorOut) {
	std::error_code ec;
	if (targetPath.has_parent_path()) {
		std::filesystem::create_directories(targetPath.parent_path(), ec);
		if (ec) {
			errorOut = "Failed to create directory: " + FormatErrorCodeUtf8(ec);
			return false;
		}
	}
	auto tmpPath = targetPath;
	tmpPath += ".tmp";
	{
		std::ofstream ofs(tmpPath, std::ios::binary | std::ios::out | std::ios::trunc);
		if (!ofs.is_open()) {
			errorOut = "Failed to open temporary output file.";
			return false;
		}
		ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
		ofs.flush();
		if (!ofs.good()) {
			errorOut = "Failed to write temporary output file.";
			return false;
		}
	}
	ec.clear();
	std::filesystem::rename(tmpPath, targetPath, ec);
	if (ec) {
		std::error_code rmEc;
		std::filesystem::remove(targetPath, rmEc);
		ec.clear();
		std::filesystem::rename(tmpPath, targetPath, ec);
		if (ec) {
			std::filesystem::remove(tmpPath, rmEc);
			errorOut = "Failed to finalize output file: " + FormatErrorCodeUtf8(ec);
			return false;
		}
	}
	return true;
}

std::string SanitizeRunIdSegment(std::string_view runId) {
	std::string out;
	out.reserve((std::min)(runId.size(), std::size_t{32}));
	for (const char ch : runId) {
		const unsigned char u = static_cast<unsigned char>(ch);
		if ((u >= '0' && u <= '9') || (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || ch == '_' || ch == '-') {
			out.push_back(ch);
			if (out.size() >= 32) {
				break;
			}
		}
	}
	return out.empty() ? std::string("run") : out;
}

} // namespace

struct AutomationHostBridge::UiTimingRingBuffer final {
	struct Sample final {
		std::uint64_t event_sequence = 0;
		std::uint64_t monotonic_us = 0;
		std::uint64_t source_monotonic_us = 0;
		std::uint64_t begin_us = 0;
		std::uint64_t end_us = 0;
		livekit::diagnostic::TimingMetric metric = livekit::diagnostic::TimingMetric::JoinReady;
		livekit::diagnostic::TimingScene scene = livekit::diagnostic::TimingScene::Meeting;
		livekit::diagnostic::TimingPhase phase = livekit::diagnostic::TimingPhase::Started;
		livekit::diagnostic::Outcome outcome = livekit::diagnostic::Outcome::Unknown;
		bool audio_requested = false;
		bool video_requested = false;
		bool audio_ready = false;
		bool video_ready = false;
		std::array<char, 65> operation_id{};
		std::array<char, 65> anonymous_session_id{};
	};

	mutable std::mutex mutex;
	std::vector<Sample> entries;
	std::size_t write_index = 0;
	std::size_t count = 0;
	std::uint64_t total_captured = 0;
	std::uint64_t overwritten = 0;

	explicit UiTimingRingBuffer(std::size_t capacity)
		: entries(capacity) {}

	static Sample FromEvent(const livekit::diagnostic::Event &event) noexcept {
		Sample s;
		s.event_sequence = event.event_sequence;
		s.monotonic_us = event.monotonic_us;
		s.source_monotonic_us = event.source_monotonic_us;
		s.begin_us = event.interval_begin_us;
		s.end_us = event.interval_end_us;
		s.metric = event.timing_metric;
		s.scene = event.timing_scene;
		s.phase = event.timing_phase;
		s.outcome = event.outcome;
		s.audio_requested = event.timing_audio_requested;
		s.video_requested = event.timing_video_requested;
		s.audio_ready = event.timing_audio_ready;
		s.video_ready = event.timing_video_ready;
		s.operation_id = event.context.operation_id.bytes;
		s.anonymous_session_id = event.context.anonymous_session_id.bytes;
		return s;
	}

	void Push(const livekit::diagnostic::Event &event) noexcept {
		if (event.kind != livekit::diagnostic::EventKind::UiTiming) {
			return;
		}
		std::lock_guard<std::mutex> lock(mutex);
		if (entries.empty()) {
			return;
		}
		const std::size_t cap = entries.size();
		entries[write_index] = FromEvent(event);
		write_index = (write_index + 1u) % cap;
		++total_captured;
		if (count < cap) {
			++count;
		} else {
			++overwritten;
		}
	}

	void Release() noexcept {
		std::lock_guard<std::mutex> lock(mutex);
		write_index = 0;
		count = 0;
		decltype(entries){}.swap(entries);
	}
};

AutomationHostBridge::AutomationHostBridge(
	QApplication &app,
	std::shared_ptr<livekit::diagnostic::DiagnosticPipeline> diagnostics,
	std::shared_ptr<livekit::telemetry::TelemetryHistoryStore> telemetryHistory,
	std::function<bool()> shutdownPendingFn,
	bool headlessLaunch)
	: app_(&app)
	, diagnostics_(std::move(diagnostics))
	, telemetryHistory_(std::move(telemetryHistory))
	, shutdownPendingFn_(std::move(shutdownPendingFn))
	, headlessLaunch_(headlessLaunch) {
}

AutomationHostBridge::~AutomationHostBridge() {
	Stop();
}

bool AutomationHostBridge::Start(AutomationWsOptions &options, QString *errorOut) {
	if (options.status != AutomationWsOptionStatus::Enabled) {
		return false;
	}
	cohavora::automation::ServerConfig cfg;
	cfg.bind_address = "127.0.0.1";
	cfg.port = options.port;
	cfg.secret = std::move(options.secret);
	cfg.ready_file_path = options.readyFilePath.toUtf8().toStdString();
	options.clearSecret();

	installSessionObservers();
	installDiagnosticMirror();

	std::string err;
	const bool started = server_.Start(
		std::move(cfg),
		[this](std::string_view reqType, const nlohmann::json &reqData, CompleteFn complete) {
			handleRequest(reqType, reqData, std::move(complete));
		},
		&err);
	if (!started) {
		restoreDiagnosticMirror();
		sessionObserverContext_.reset();
		if (errorOut) {
			*errorOut = QString::fromStdString(err);
		}
		return false;
	}
	lastDiagnosticDrops_ = 0;
	lastRemoteVideoFirstFrames_ = 0;
	eventPollTimer_ = std::make_unique<QTimer>();
	eventPollTimer_->setInterval(500);
	QObject::connect(eventPollTimer_.get(), &QTimer::timeout, eventPollTimer_.get(), [this] {
		pollLowFreqEvents();
	});
	eventPollTimer_->start();
	return true;
}

void AutomationHostBridge::Stop() {
	livekit::telemetry::PerfProbeControl::Global().SetEnabled(false);
	if (eventPollTimer_) {
		eventPollTimer_->stop();
		eventPollTimer_.reset();
	}
	const bool wasAlive = alive_->exchange(false, std::memory_order_acq_rel);
	QThread *calibrationThreadToJoin = nullptr;
	{
		std::lock_guard<std::mutex> lock(calibrationMutex_);
		if (calibrationCancelFlag_) {
			calibrationCancelFlag_->store(true, std::memory_order_release);
		}
		calibrationThreadToJoin = calibrationThread_;
		calibrationThread_ = nullptr;
		calibration_running_ = false;
		calibrationCancelFlag_.reset();
	}
	if (calibrationThreadToJoin) {
		calibrationThreadToJoin->wait();
		delete calibrationThreadToJoin;
	}
	if (wasAlive && server_.IsRunning()) {
		server_.PublishEvent(EventSubscription::General, "AppShuttingDown", [] {
			return nlohmann::json{{"shuttingDown", true}};
		});
	}
	detachCoordinator();
	restoreDiagnosticMirror();
	sessionObserverContext_.reset();
	server_.Stop();
}

void AutomationHostBridge::installDiagnosticMirror() {
	if (!uiTimingRing_) {
		uiTimingRing_ = std::make_shared<UiTimingRingBuffer>(kMaxRetainedUiTimingEvents);
	}
	if (!diagnostics_ || diagnosticMirrorInstalled_) {
		return;
	}
	auto ring = uiTimingRing_;
	auto consoleMirror = MeetingUI::MeetingLogConsoleWindow::diagnosticMirror();
	diagnostics_->SetMirror([ring = std::move(ring), consoleMirror = std::move(consoleMirror)](
		const livekit::diagnostic::Event &event) {
		if (consoleMirror) {
			consoleMirror(event);
		}
		if (ring && event.kind == livekit::diagnostic::EventKind::UiTiming) {
			ring->Push(event);
		}
	});
	diagnosticMirrorInstalled_ = true;
}

void AutomationHostBridge::restoreDiagnosticMirror() {
	if (diagnostics_ && diagnosticMirrorInstalled_) {
		diagnostics_->SetMirror(MeetingUI::MeetingLogConsoleWindow::diagnosticMirror());
		diagnosticMirrorInstalled_ = false;
	}
	if (uiTimingRing_) {
		uiTimingRing_->Release();
		uiTimingRing_.reset();
	}
}

nlohmann::json AutomationHostBridge::buildUiTimingSamplesPayload(
	const nlohmann::json &requestData) const {
	std::string filterMetric;
	std::string filterPhase;
	std::string filterScene;
	std::string sessionId;
	int limit = 0;
	(void)HasJsonString(requestData, "metric", nullptr, filterMetric);
	(void)HasJsonString(requestData, "phase", nullptr, filterPhase);
	(void)HasJsonString(requestData, "scene", nullptr, filterScene);
	(void)HasJsonString(requestData, "sessionId", "session_id", sessionId);
	(void)HasJsonInt(requestData, "limit", nullptr, limit);

	std::vector<UiTimingRingBuffer::Sample> ordered;
	std::uint64_t totalCaptured = 0;
	std::uint64_t overwritten = 0;
	std::size_t capacity = kMaxRetainedUiTimingEvents;
	if (uiTimingRing_) {
		std::lock_guard<std::mutex> lock(uiTimingRing_->mutex);
		capacity = uiTimingRing_->entries.size();
		totalCaptured = uiTimingRing_->total_captured;
		overwritten = uiTimingRing_->overwritten;
		const std::size_t n = uiTimingRing_->count;
		ordered.reserve(n);
		if (n > 0 && capacity > 0) {
			const std::size_t start = (uiTimingRing_->write_index + capacity - n) % capacity;
			for (std::size_t i = 0; i < n; ++i) {
				ordered.push_back(uiTimingRing_->entries[(start + i) % capacity]);
			}
		}
	}

	// Merge any session-scoped timeline UiTiming events when a 32-char anonymous session id is requested.
	if (diagnostics_ && sessionId.size() == 32u) {
		std::unordered_set<std::uint64_t> seenSeq;
		seenSeq.reserve(ordered.size());
		for (const auto &s : ordered) {
			if (s.event_sequence != 0) {
				seenSeq.insert(s.event_sequence);
			}
		}
		const auto timeline = diagnostics_->RecentTimeline(sessionId);
		for (const auto &ev : timeline.events) {
			if (ev.kind != livekit::diagnostic::EventKind::UiTiming) {
				continue;
			}
			if (ev.event_sequence != 0 && seenSeq.count(ev.event_sequence) > 0) {
				continue;
			}
			ordered.push_back(UiTimingRingBuffer::FromEvent(ev));
		}
	}

	auto extractCString = [](const std::array<char, 65> &buf) -> std::string {
		const void *nul = std::memchr(buf.data(), '\0', buf.size());
		const std::size_t len = nul
			? static_cast<std::size_t>(static_cast<const char *>(nul) - buf.data())
			: buf.size();
		return std::string(buf.data(), len);
	};

	std::uint64_t joinReadyCount = 0;
	std::uint64_t leaveCompleteCount = 0;
	std::uint64_t uiFirstPaintCount = 0;
	std::uint64_t joinReadyTerminalCount = 0;
	std::uint64_t leaveCompleteTerminalCount = 0;
	std::uint64_t uiFirstPaintTerminalCount = 0;
	std::optional<std::uint64_t> latestJoinReadyElapsedUs;
	std::optional<std::uint64_t> latestLeaveCompleteElapsedUs;
	std::optional<std::uint64_t> latestUiFirstPaintElapsedUs;

	nlohmann::json samples = nlohmann::json::array();
	for (const auto &s : ordered) {
		const char *metricStr = TimingMetricName(s.metric);
		const char *sceneStr = TimingSceneName(s.scene);
		const char *phaseStr = TimingPhaseName(s.phase);
		const bool hasElapsed = (s.end_us != 0 && s.end_us >= s.begin_us);
		const std::uint64_t elapsedUs = hasElapsed ? (s.end_us - s.begin_us) : 0;

		if (s.metric == livekit::diagnostic::TimingMetric::JoinReady) {
			++joinReadyCount;
			if (s.phase == livekit::diagnostic::TimingPhase::Terminal) {
				++joinReadyTerminalCount;
				if (hasElapsed) latestJoinReadyElapsedUs = elapsedUs;
			}
		} else if (s.metric == livekit::diagnostic::TimingMetric::LeaveComplete) {
			++leaveCompleteCount;
			if (s.phase == livekit::diagnostic::TimingPhase::Terminal) {
				++leaveCompleteTerminalCount;
				if (hasElapsed) latestLeaveCompleteElapsedUs = elapsedUs;
			}
		} else if (s.metric == livekit::diagnostic::TimingMetric::UiFirstPaint) {
			++uiFirstPaintCount;
			if (s.phase == livekit::diagnostic::TimingPhase::Terminal) {
				++uiFirstPaintTerminalCount;
				if (hasElapsed) latestUiFirstPaintElapsedUs = elapsedUs;
			}
		}

		if (!filterMetric.empty() && filterMetric != metricStr) continue;
		if (!filterScene.empty() && filterScene != sceneStr) continue;
		if (!filterPhase.empty() && filterPhase != phaseStr) continue;

		nlohmann::json item{
			{"eventSequence", s.event_sequence},
			{"metric", metricStr},
			{"scene", sceneStr},
			{"phase", phaseStr},
			{"outcome", std::string(livekit::diagnostic::OutcomeName(s.outcome))},
			{"clockDomain", "process_steady_clock_us"},
			{"definitionVersion", "2026-10-16-v1"},
			{"beginUs", s.begin_us},
			{"endUs", s.end_us != 0 ? nlohmann::json(s.end_us) : nlohmann::json(nullptr)},
			{"elapsedUs", hasElapsed ? nlohmann::json(elapsedUs) : nlohmann::json(nullptr)},
			{"monotonicUs", s.monotonic_us},
			{"sourceMonotonicUs", s.source_monotonic_us},
			{"operationId", extractCString(s.operation_id)},
			{"anonymousSessionId", extractCString(s.anonymous_session_id)},
			{"audioRequested", s.audio_requested},
			{"videoRequested", s.video_requested},
			{"audioReady", s.audio_ready},
			{"videoReady", s.video_ready},
		};
		samples.push_back(std::move(item));
	}

	if (limit > 0 && samples.size() > static_cast<std::size_t>(limit)) {
		nlohmann::json tail = nlohmann::json::array();
		const std::size_t startIdx = samples.size() - static_cast<std::size_t>(limit);
		for (std::size_t i = startIdx; i < samples.size(); ++i) {
			tail.push_back(std::move(samples[i]));
		}
		samples = std::move(tail);
	}

	const std::string runId = diagnostics_ ? std::string(diagnostics_->run_id()) : std::string{};
	const std::uint64_t nowSteadyUs = static_cast<std::uint64_t>(
		std::chrono::duration_cast<std::chrono::microseconds>(
			std::chrono::steady_clock::now().time_since_epoch()).count());

	return nlohmann::json{
		{"ok", true},
		{"runId", runId},
		{"clockDomain", "process_steady_clock_us"},
		{"definitionVersion", "2026-10-16-v1"},
		{"readbackSteadyUs", nowSteadyUs},
		{"capacity", capacity},
		{"retainedCount", ordered.size()},
		{"returnedCount", samples.size()},
		{"totalCaptured", totalCaptured},
		{"overwritten", overwritten},
		{"summary", {
			{"counts", {
				{"join_ready", joinReadyCount},
				{"leave_complete", leaveCompleteCount},
				{"ui_first_paint", uiFirstPaintCount},
			}},
			{"terminalCounts", {
				{"join_ready", joinReadyTerminalCount},
				{"leave_complete", leaveCompleteTerminalCount},
				{"ui_first_paint", uiFirstPaintTerminalCount},
			}},
			{"latestTerminalElapsedUs", {
				{"join_ready", latestJoinReadyElapsedUs ? nlohmann::json(*latestJoinReadyElapsedUs) : nlohmann::json(nullptr)},
				{"leave_complete", latestLeaveCompleteElapsedUs ? nlohmann::json(*latestLeaveCompleteElapsedUs) : nlohmann::json(nullptr)},
				{"ui_first_paint", latestUiFirstPaintElapsedUs ? nlohmann::json(*latestUiFirstPaintElapsedUs) : nlohmann::json(nullptr)},
			}},
		}},
		{"samples", std::move(samples)},
	};
}

nlohmann::json AutomationHostBridge::writeSupportBundleArtifacts(
	const std::filesystem::path &targetDirectory,
	bool telemetryExported,
	const std::string &telemetryReason) const {
	const nlohmann::json timingPayload = buildUiTimingSamplesPayload(nlohmann::json::object());
	const std::size_t timingCount = timingPayload.contains("samples") && timingPayload["samples"].is_array()
		? timingPayload["samples"].size()
		: 0u;
	const std::string runId = diagnostics_ ? std::string(diagnostics_->run_id()) : std::string{};

	const std::filesystem::path timingPath = targetDirectory / "ui-timing-samples.json";
	const std::filesystem::path manifestPath = targetDirectory / "support-bundle-manifest.json";

	std::string writeErr;
	if (!WriteTextFileAtomically(timingPath, timingPayload.dump(2), writeErr)) {
		return nlohmann::json{
			{"ok", false},
			{"error", "Failed to write ui-timing-samples.json: " + writeErr},
		};
	}

	nlohmann::json diagCounters = nlohmann::json::object();
	if (diagnostics_) {
		const auto st = diagnostics_->GetStatus();
		diagCounters = {
			{"accepted", st.accepted},
			{"written", st.written},
			{"droppedOrdinary", st.dropped_ordinary},
			{"droppedCritical", st.dropped_critical},
			{"sinkFailures", st.sink_failures},
			{"lastCommittedSequence", st.last_committed_sequence},
		};
	}

	const std::string reportDirUtf8 = cohavora::platform::QStringFromPath(targetDirectory).toStdString();
	const std::string timingPathUtf8 = cohavora::platform::QStringFromPath(timingPath).toStdString();
	const std::string manifestPathUtf8 = cohavora::platform::QStringFromPath(manifestPath).toStdString();

	nlohmann::json manifest{
		{"schemaVersion", 1},
		{"bundleType", "support_bundle"},
		{"runId", runId},
		{"buildId", livekit::telemetry::CurrentExecutableBuildId()},
		{"platform", HostPlatformName()},
		{"pid", static_cast<std::int64_t>(QCoreApplication::applicationPid())},
		{"clockDomain", "process_steady_clock_us"},
		{"reportDirectory", reportDirUtf8},
		{"telemetryExported", telemetryExported},
		{"telemetryReason", telemetryReason},
		{"uiTimingSamplesPath", timingPathUtf8},
		{"uiTimingCount", timingCount},
		{"uiTimingSummary", timingPayload.value("summary", nlohmann::json::object())},
		{"diagnosticPipeline", std::move(diagCounters)},
	};

	if (!WriteTextFileAtomically(manifestPath, manifest.dump(2), writeErr)) {
		return nlohmann::json{
			{"ok", false},
			{"error", "Failed to write support-bundle-manifest.json: " + writeErr},
		};
	}

	return nlohmann::json{
		{"ok", true},
		{"reportDirectory", reportDirUtf8},
		{"manifestPath", manifestPathUtf8},
		{"uiTimingSamplesPath", timingPathUtf8},
		{"uiTimingCount", timingCount},
		{"telemetryExported", telemetryExported},
		{"reason", telemetryReason},
		{"runId", runId},
	};
}

void AutomationHostBridge::pollLowFreqEvents() {
	if (!alive_->load(std::memory_order_acquire) || !server_.IsRunning()) {
		return;
	}
	syncActiveCoordinator();
	std::uint64_t diagDroppedOrd = 0;
	std::uint64_t diagDroppedCrit = 0;
	std::uint64_t diagSinkFail = 0;
	std::uint64_t telQueueDrops = 0;
	std::uint64_t telPendingDrops = 0;
	if (diagnostics_) {
		const auto dst = diagnostics_->GetStatus();
		diagDroppedOrd = dst.dropped_ordinary;
		diagDroppedCrit = dst.dropped_critical;
		diagSinkFail = dst.sink_failures;
	}
	std::uint64_t remoteVideoFirst = lastRemoteVideoFirstFrames_;
	std::uint32_t lastW = 0;
	std::uint32_t lastH = 0;
	double lastSubFirstMs = 0.0;
	if (telemetryHistory_) {
		if (const auto tst = telemetryHistory_->Status()) {
			telQueueDrops = tst->queue_drops;
			telPendingDrops = tst->pending_records_dropped;
		}
		const auto records = telemetryHistory_->CurrentRecords();
		if (!records.empty() && records.back()) {
			const auto &snap = records.back()->snapshot;
			remoteVideoFirst = snap.remote_video_first_frames;
			lastW = snap.last_decoded_width;
			lastH = snap.last_decoded_height;
			lastSubFirstMs = snap.last_subscribe_to_first_render_ms;
		}
	}
	const std::uint64_t totalDrops = diagDroppedOrd + diagDroppedCrit + diagSinkFail + telQueueDrops + telPendingDrops;
	if (totalDrops > lastDiagnosticDrops_) {
		lastDiagnosticDrops_ = totalDrops;
		server_.PublishEvent(EventSubscription::General, "DiagnosticDropWarning", [&] {
			return nlohmann::json{
				{"droppedOrdinary", diagDroppedOrd},
				{"droppedCritical", diagDroppedCrit},
				{"sinkFailures", diagSinkFail},
				{"telemetryQueueDrops", telQueueDrops},
				{"telemetryPendingDrops", telPendingDrops},
			};
		});
	}
	if (remoteVideoFirst > lastRemoteVideoFirstFrames_) {
		lastRemoteVideoFirstFrames_ = remoteVideoFirst;
		server_.PublishEvent(EventSubscription::Tracks, "FirstVideoFrameRendered", [&] {
			return nlohmann::json{
				{"remoteVideoFirstFrames", remoteVideoFirst},
				{"lastDecodedWidth", lastW},
				{"lastDecodedHeight", lastH},
				{"lastSubscribeToFirstRenderMs", lastSubFirstMs},
			};
		});
	}
}

void AutomationHostBridge::setLoginDialog(MeetingUI::LoginDialog *dialog) {
	loginDialog_ = dialog;
}

void AutomationHostBridge::setMainWindow(MeetingUI::MeetingMainWindow *mainWindow) {
	mainWindow_ = mainWindow;
	syncActiveCoordinator();
}

void AutomationHostBridge::setQuitHandler(std::function<void()> handler) {
	quitHandler_ = std::move(handler);
}

OpenMeeting::MeetingCoordinator *AutomationHostBridge::resolveCoordinator() const {
	if (mainWindow_ && mainWindow_->_activeMeetingCoordinator) {
		return mainWindow_->_activeMeetingCoordinator.data();
	}
	if (auto *room = resolveRoomWindow()) {
		return room->_coordinator.get();
	}
	return observedCoordinator_.data();
}

MeetingUI::MeetingRoomWindow *AutomationHostBridge::resolveRoomWindow() const {
	if (mainWindow_) {
		if (auto *room = mainWindow_->findActiveMeetingRoomWindow()) {
			return room;
		}
	}
	for (QWidget *widget : QApplication::topLevelWidgets()) {
		if (auto *room = qobject_cast<MeetingUI::MeetingRoomWindow *>(widget)) {
			return room;
		}
	}
	return nullptr;
}

MeetingUI::LoginDialog *AutomationHostBridge::resolveLoginDialog() const {
	if (loginDialog_) {
		return loginDialog_.data();
	}
	return qobject_cast<MeetingUI::LoginDialog *>(QApplication::activeModalWidget());
}

void AutomationHostBridge::installSessionObservers() {
	if (sessionObserverContext_) {
		return;
	}
	sessionObserverContext_ = std::make_unique<QObject>();
	auto &session = OpenMeeting::SessionManager::instance();

	QObject::connect(&session, &OpenMeeting::SessionManager::loggedIn, sessionObserverContext_.get(),
		[this](const OpenMeeting::UserInfo &user) {
			server_.PublishEvent(EventSubscription::Auth, "AuthStateChanged", [&] {
				return nlohmann::json{
					{"loggedIn", true},
					{"userId", user.userId.toStdString()},
					{"nickname", user.nickname.toStdString()},
				};
			});
		});

	QObject::connect(&session, &OpenMeeting::SessionManager::loggedOut, sessionObserverContext_.get(),
		[this] {
			server_.PublishEvent(EventSubscription::Auth, "AuthStateChanged", [] {
				return nlohmann::json{{"loggedIn", false}};
			});
		});

	QObject::connect(&session, &OpenMeeting::SessionManager::sessionInvalidated, sessionObserverContext_.get(),
		[this](OpenMeeting::SessionInvalidationReason reason) {
			server_.PublishEvent(EventSubscription::Auth, "AuthStateChanged", [reason] {
				return nlohmann::json{
					{"loggedIn", false},
					{"invalidationReason", static_cast<int>(reason)},
				};
			});
		});

	QObject::connect(&session, &OpenMeeting::SessionManager::preferencesChanged, sessionObserverContext_.get(),
		[this](const OpenMeeting::MediaPreferences &) {
			server_.PublishEvent(EventSubscription::General, "ClientPreferencesChanged", [] {
				return SerializePreferencesSnapshot(OpenMeeting::SessionManager::instance());
			});
		});
}

void AutomationHostBridge::syncActiveCoordinator() {
	OpenMeeting::MeetingCoordinator *current = nullptr;
	if (mainWindow_ && mainWindow_->_activeMeetingCoordinator) {
		current = mainWindow_->_activeMeetingCoordinator.data();
	} else if (auto *room = resolveRoomWindow()) {
		current = room->_coordinator.get();
	}
	if (current != observedCoordinator_.data()) {
		attachCoordinator(current);
	}
	meetingBusy_->store(
		current != nullptr && IsMeetingStateBusy(current->state()),
		std::memory_order_release);
}

void AutomationHostBridge::detachCoordinator() {
	coordinatorObserverContext_.reset();
	observedCoordinator_.clear();
	lastStateDetail_.clear();
	meetingBusy_->store(false, std::memory_order_release);
}

void AutomationHostBridge::attachCoordinator(OpenMeeting::MeetingCoordinator *coordinator) {
	if (observedCoordinator_.data() == coordinator) {
		return;
	}
	detachCoordinator();
	if (!coordinator) {
		return;
	}
	observedCoordinator_ = coordinator;
	meetingBusy_->store(IsMeetingStateBusy(coordinator->state()), std::memory_order_release);
	coordinatorObserverContext_ = std::make_unique<QObject>();
	QObject *ctx = coordinatorObserverContext_.get();
	const QPointer<OpenMeeting::MeetingCoordinator> coordPtr(coordinator);

	QObject::connect(coordinator, &QObject::destroyed, ctx, [this] {
		detachCoordinator();
	});

	QObject::connect(coordinator, &OpenMeeting::MeetingCoordinator::stateChanged, ctx,
		[this, coordPtr](OpenMeeting::MeetingState newState, const QString &detail) {
			lastStateDetail_ = detail;
			meetingBusy_->store(IsMeetingStateBusy(newState), std::memory_order_release);
			server_.PublishEvent(EventSubscription::SessionLifecycle, "SessionLifecycleChanged", [&] {
				nlohmann::json payload{
					{"state", static_cast<int>(newState)},
					{"stateName", MeetingStateName(newState)},
					{"detail", detail.toStdString()},
				};
				if (coordPtr) {
					const auto snap = coordPtr->sessionLifecycleSnapshot();
					payload["meetingId"] = coordPtr->currentMeetingId().toStdString();
					payload["isMeetingReady"] = coordPtr->isMeetingReady();
					payload["sessionGeneration"] = snap.session_generation;
					payload["nativeRoomGeneration"] = snap.native_room_generation;
					payload["phase"] = SessionPhaseName(snap.phase);
					payload["startupOutcome"] = StartupOutcomeName(snap.startup_outcome);
					payload["startupCommitted"] = snap.startup_committed;
				}
				return payload;
			});
		});

	QObject::connect(coordinator, &OpenMeeting::MeetingCoordinator::meetingJoinedSuccessfully, ctx,
		[this, coordPtr](const QString &meetingId) {
			meetingBusy_->store(true, std::memory_order_release);
			server_.PublishEvent(EventSubscription::SessionLifecycle, "SessionLifecycleChanged", [&] {
				nlohmann::json payload{
					{"event", "meetingJoinedSuccessfully"},
					{"meetingId", meetingId.toStdString()},
					{"isMeetingReady", coordPtr ? coordPtr->isMeetingReady() : false},
				};
				if (coordPtr) {
					const auto snap = coordPtr->sessionLifecycleSnapshot();
					payload["phase"] = SessionPhaseName(snap.phase);
					payload["sessionGeneration"] = snap.session_generation;
					payload["nativeRoomGeneration"] = snap.native_room_generation;
				}
				return payload;
			});
		});

	QObject::connect(coordinator, &OpenMeeting::MeetingCoordinator::meetingLeft, ctx,
		[this] {
			meetingBusy_->store(false, std::memory_order_release);
			server_.PublishEvent(EventSubscription::SessionLifecycle, "SessionLifecycleChanged", [] {
				return nlohmann::json{
					{"event", "meetingLeft"},
					{"stateName", "Idle"},
					{"isMeetingReady", false},
				};
			});
		});

	QObject::connect(coordinator, &OpenMeeting::MeetingCoordinator::participantJoined, ctx,
		[this](const QString &identity, const QString &name) {
			server_.PublishEvent(EventSubscription::Participants, "ParticipantJoined", [&] {
				return nlohmann::json{
					{"identity", identity.toStdString()},
					{"name", name.toStdString()},
				};
			});
		});

	QObject::connect(coordinator, &OpenMeeting::MeetingCoordinator::participantLeft, ctx,
		[this](const QString &identity) {
			server_.PublishEvent(EventSubscription::Participants, "ParticipantLeft", [&] {
				return nlohmann::json{{"identity", identity.toStdString()}};
			});
		});

	QObject::connect(coordinator, &OpenMeeting::MeetingCoordinator::localTrackPublished, ctx,
		[this](const QString &trackSid, const QString &trackName, bool isVideo) {
			server_.PublishEvent(EventSubscription::Tracks, "LocalTrackStateChanged", [&] {
				return nlohmann::json{
					{"event", "published"},
					{"trackSid", trackSid.toStdString()},
					{"trackName", trackName.toStdString()},
					{"isVideo", isVideo},
				};
			});
		});

	QObject::connect(coordinator, &OpenMeeting::MeetingCoordinator::localAudioMuteChanged, ctx,
		[this](bool muted) {
			server_.PublishEvent(EventSubscription::Tracks, "LocalTrackStateChanged", [muted] {
				return nlohmann::json{
					{"event", "audioMuteChanged"},
					{"isVideo", false},
					{"muted", muted},
				};
			});
		});

	QObject::connect(coordinator, &OpenMeeting::MeetingCoordinator::localVideoEnableChanged, ctx,
		[this](bool enabled) {
			server_.PublishEvent(EventSubscription::Tracks, "LocalTrackStateChanged", [enabled] {
				return nlohmann::json{
					{"event", "videoEnableChanged"},
					{"isVideo", true},
					{"enabled", enabled},
				};
			});
		});

	QObject::connect(coordinator, &OpenMeeting::MeetingCoordinator::remoteVideoTrackAvailable, ctx,
		[this](const QString &identity, std::shared_ptr<livekit::Track> track) {
			server_.PublishEvent(EventSubscription::Tracks, "RemoteTrackSubscribed", [&] {
				return nlohmann::json{
					{"identity", identity.toStdString()},
					{"trackSid", track ? track->sid() : std::string{}},
					{"isVideo", true},
				};
			});
		});

	QObject::connect(coordinator, &OpenMeeting::MeetingCoordinator::screenShareChanged, ctx,
		[this](livekit::ScreenShareSnapshot snapshot) {
			server_.PublishEvent(EventSubscription::Tracks, "ScreenShareChanged", [&] {
				return nlohmann::json{
					{"state", ScreenShareStateName(snapshot.state)},
					{"runId", snapshot.run_id},
					{"trackSid", snapshot.track_sid},
					{"paused", snapshot.paused},
					{"audioState", static_cast<int>(snapshot.audio_state)},
				};
			});
		});

	QObject::connect(coordinator, &OpenMeeting::MeetingCoordinator::videoDemandPlanAccepted, ctx,
		[this](livekit::VideoDemandPlan plan) {
			server_.PublishEvent(EventSubscription::MediaPlan, "MediaPlanApplied", [&] {
				return SerializeDemandPlan(plan);
			});
		});

	QObject::connect(coordinator, &OpenMeeting::MeetingCoordinator::e2eeStateChanged, ctx,
		[this](const QString &participantIdentity, const QString &trackSid, livekit::EncryptionState state) {
			server_.PublishEvent(EventSubscription::E2ee, "E2eeStateChanged", [&] {
				return nlohmann::json{
					{"participantIdentity", participantIdentity.toStdString()},
					{"trackSid", trackSid.toStdString()},
					{"state", static_cast<int>(state)},
				};
			});
		});

	QObject::connect(coordinator, &OpenMeeting::MeetingCoordinator::encryptionKeyRecoveryFinished, ctx,
		[this](bool installed) {
			server_.PublishEvent(EventSubscription::E2ee, "E2eeKeyRecoveryResult", [installed] {
				return nlohmann::json{{"installed", installed}};
			});
		});
}

void AutomationHostBridge::handleRequest(
	std::string_view requestType,
	const nlohmann::json &requestData,
	CompleteFn complete) {
	if (!alive_->load(std::memory_order_acquire) || !app_) {
		complete(RequestOutcome::Failure(RequestStatusCode::ShuttingDown, "Application is shutting down."));
		return;
	}

	if (requestType == "PingUiThread") {
		const auto sentAt = std::chrono::steady_clock::now();
		auto alive = alive_;
		QPointer<QApplication> appGuard = app_;
		const bool queued = QMetaObject::invokeMethod(
			app_.data(),
			[this, alive, appGuard, sentAt, complete = std::move(complete)]() mutable {
				if (!alive->load(std::memory_order_acquire) || !appGuard) {
					complete(RequestOutcome::Failure(RequestStatusCode::ShuttingDown, "Application is shutting down."));
					return;
				}
				const double latencyMs = std::chrono::duration<double, std::milli>(
					std::chrono::steady_clock::now() - sentAt).count();
				const auto topWidgets = QApplication::topLevelWidgets();
				int visibleCount = 0;
				for (const QWidget *w : topWidgets) {
					if (w && w->isVisible()) {
						++visibleCount;
					}
				}
				complete(RequestOutcome::Success({
					{"uiThreadAlive", true},
					{"queueLatencyMs", latencyMs},
					{"activeModalWidget", QApplication::activeModalWidget() != nullptr},
					{"topLevelWindowCount", topWidgets.size()},
					{"visibleWindowCount", visibleCount},
				}));
			},
			Qt::QueuedConnection);
		if (!queued) {
			complete(RequestOutcome::Failure(RequestStatusCode::ShuttingDown, "Failed to post PingUiThread to Qt UI loop."));
		}
		return;
	}

	auto alive = alive_;
	QPointer<QApplication> appGuard = app_;
	const std::string reqTypeCopy(requestType);
	const bool queued = QMetaObject::invokeMethod(
		app_.data(),
		[this, alive, appGuard, reqTypeCopy, requestData, complete = std::move(complete)]() mutable {
			if (!alive->load(std::memory_order_acquire) || !appGuard) {
				complete(RequestOutcome::Failure(RequestStatusCode::ShuttingDown, "Application is shutting down."));
				return;
			}
			dispatchOnUiThread(reqTypeCopy, requestData, std::move(complete));
		},
		Qt::QueuedConnection);
	if (!queued) {
		complete(RequestOutcome::Failure(RequestStatusCode::ShuttingDown, "Failed to post request to Qt UI loop."));
	}
}

void AutomationHostBridge::dispatchOnUiThread(
	std::string_view requestType,
	const nlohmann::json &requestData,
	CompleteFn complete) {
	syncActiveCoordinator();
	auto &session = OpenMeeting::SessionManager::instance();

	if (requestType == "GetVersion") {
		complete(RequestOutcome::Success({
			{"appName", QCoreApplication::applicationName().toStdString()},
			{"appVersion", QCoreApplication::applicationVersion().toStdString()},
			{"rpcVersion", cohavora::automation::kProtocolRpcVersion},
			{"platform", HostPlatformName()},
			{"buildId", livekit::telemetry::CurrentExecutableBuildId()},
			{"pid", static_cast<std::int64_t>(QCoreApplication::applicationPid())},
			{"headless", headlessLaunch_},
		}));
		return;
	}

	if (requestType == "GetProcessDiagnostics") {
		bool historyEnabled = false;
		std::size_t reportCount = 0;
		std::uint64_t exportsSucceeded = 0;
		std::uint64_t queueDrops = 0;
		if (telemetryHistory_) {
			if (const auto status = telemetryHistory_->Status()) {
				historyEnabled = status->history_enabled;
				reportCount = status->reports.size();
				exportsSucceeded = status->exports_succeeded;
				queueDrops = status->queue_drops;
			}
		}
		complete(RequestOutcome::Success({
			{"runId", diagnostics_ ? std::string(diagnostics_->run_id()) : std::string{}},
			{"diagnosticPipelineActive", static_cast<bool>(diagnostics_)},
			{"telemetryHistoryEnabled", historyEnabled},
			{"telemetryReportCount", reportCount},
			{"telemetryExportsSucceeded", exportsSucceeded},
			{"telemetryQueueDrops", queueDrops},
			{"shutdownPending", shutdownPendingFn_ ? shutdownPendingFn_() : false},
			{"hasMainWindow", static_cast<bool>(mainWindow_)},
			{"hasActiveRoomWindow", resolveRoomWindow() != nullptr},
		}));
		return;
	}

	if (requestType == "GetUiTimingSamples") {
		complete(RequestOutcome::Success(buildUiTimingSamplesPayload(requestData)));
		return;
	}

	if (requestType == "ExportSupportBundle" || requestType == "ExportDiagnosticsBundle") {
		const bool isSupportBundle = (requestType == "ExportSupportBundle");
		if (!isSupportBundle && !telemetryHistory_) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Telemetry history store is unavailable."));
			return;
		}
		std::string destUtf8;
		if (!HasJsonString(requestData, "destinationDir", "destination_dir", destUtf8) || destUtf8.empty()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "destinationDir is required."));
			return;
		}
		const QString destQStr = QString::fromStdString(destUtf8).trimmed();
		if (!QDir::isAbsolutePath(destQStr)) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "destinationDir must be an absolute path."));
			return;
		}
		const std::filesystem::path destPath = cohavora::platform::PathFromQString(destQStr);

		std::string recordId;
		HasJsonString(requestData, "recordId", "record_id", recordId);
		std::int64_t firstUtcMs = 0;
		std::int64_t lastUtcMs = 0;
		if (requestData.contains("firstUtcMs") && requestData["firstUtcMs"].is_number_integer()) {
			firstUtcMs = requestData["firstUtcMs"].get<std::int64_t>();
		}
		if (requestData.contains("lastUtcMs") && requestData["lastUtcMs"].is_number_integer()) {
			lastUtcMs = requestData["lastUtcMs"].get<std::int64_t>();
		}

		bool hasTelemetryRecords = false;
		if (telemetryHistory_) {
			if (recordId.empty()) {
				if (const auto status = telemetryHistory_->Status(); status && !status->reports.empty()) {
					recordId = status->reports.front().record_id;
					hasTelemetryRecords = true;
				} else if (!telemetryHistory_->CurrentRecords().empty()) {
					hasTelemetryRecords = true;
				}
			} else {
				hasTelemetryRecords = true;
			}
		}

		const auto buildFallbackSupportDir = [&]() -> std::filesystem::path {
			const std::string runSeg = SanitizeRunIdSegment(
				diagnostics_ ? diagnostics_->run_id() : std::string_view("support"));
			return destPath / ("support-bundle-" + runSeg);
		};

		if (isSupportBundle && (!telemetryHistory_ || !hasTelemetryRecords)) {
			const std::string reason = telemetryHistory_ ? "no_records" : "telemetry_store_unavailable";
			const nlohmann::json bundleRes = writeSupportBundleArtifacts(
				buildFallbackSupportDir(), false, reason);
			if (!bundleRes.value("ok", false)) {
				complete(RequestOutcome::Failure(
					RequestStatusCode::InternalError,
					bundleRes.value("error", std::string("Support bundle export failed."))));
				return;
			}
			complete(RequestOutcome::Success(bundleRes));
			return;
		}

		struct ExportCompleteState {
			AutomationHostBridge *bridge;
			std::shared_ptr<std::atomic<bool>> alive;
			QPointer<QApplication> appGuard;
			std::filesystem::path fallbackDir;
			bool isSupportBundle;
			CompleteFn complete;
		};
		auto state = std::make_shared<ExportCompleteState>(ExportCompleteState{
			this, alive_, app_, buildFallbackSupportDir(), isSupportBundle, std::move(complete)});
		auto exportCallback = livekit::telemetry::TelemetryHistoryStore::ExportCallback(
			[state](livekit::telemetry::TelemetryExportResult result) {
				if (!state->alive->load(std::memory_order_acquire) || !state->appGuard) {
					state->complete(RequestOutcome::Failure(
						RequestStatusCode::ShuttingDown,
						"Application stopped during export."));
					return;
				}
				const bool queued = QMetaObject::invokeMethod(
					state->appGuard.data(),
					[state, result = std::move(result)]() mutable {
						if (!state->alive->load(std::memory_order_acquire)) {
							state->complete(RequestOutcome::Failure(
								RequestStatusCode::ShuttingDown,
								"Application stopped during export."));
							return;
						}
						if (!result.success) {
							if (state->isSupportBundle) {
								const nlohmann::json fallbackRes = state->bridge->writeSupportBundleArtifacts(
									state->fallbackDir,
									false,
									result.reason.empty() ? std::string("telemetry_export_unavailable") : result.reason);
								if (fallbackRes.value("ok", false)) {
									state->complete(RequestOutcome::Success(fallbackRes));
									return;
								}
							}
							state->complete(RequestOutcome::Failure(
								RequestStatusCode::InternalError,
								result.reason.empty() ? std::string("Diagnostic export failed.") : result.reason));
							return;
						}
						const nlohmann::json bundleRes = state->bridge->writeSupportBundleArtifacts(
							result.report_directory, true, result.reason);
						if (!bundleRes.value("ok", false)) {
							state->complete(RequestOutcome::Failure(
								RequestStatusCode::InternalError,
								bundleRes.value("error", std::string("Failed to write support bundle manifest."))));
							return;
						}
						state->complete(RequestOutcome::Success(bundleRes));
					},
					Qt::QueuedConnection);
				if (!queued) {
					state->complete(RequestOutcome::Failure(
						RequestStatusCode::ShuttingDown,
						"Failed to post export completion to Qt UI loop."));
				}
			});

		std::string frameTraceJson;
		if (!recordId.empty()) {
			if (auto *coordinator = resolveCoordinator()) {
				if (auto room = coordinator->room()) {
					frameTraceJson = room->FrameTraceSnapshotJson();
				}
			}
		}
		const bool accepted = recordId.empty()
			? telemetryHistory_->ExportCurrent(destPath, std::move(exportCallback))
			: telemetryHistory_->ExportReport(
				recordId,
				destPath,
				std::move(exportCallback),
				{},
				firstUtcMs,
				lastUtcMs,
				std::move(frameTraceJson));
		if (!accepted) {
			if (isSupportBundle) {
				const nlohmann::json fallbackRes = writeSupportBundleArtifacts(
					buildFallbackSupportDir(), false, "telemetry_export_rejected");
				if (fallbackRes.value("ok", false)) {
					state->complete(RequestOutcome::Success(fallbackRes));
					return;
				}
			}
			state->complete(RequestOutcome::Failure(
				RequestStatusCode::InvalidRequestState,
				"Telemetry history store rejected export request."));
		}
		return;
	}

	if (requestType == "SetFrameTraceConfig") {
		int modeVal = -1;
		if (!requestData.contains("mode") || requestData["mode"].is_null()) {
			modeVal = 0;
		} else if (requestData["mode"].is_number_integer() && !requestData["mode"].is_boolean()) {
			const int rawInt = requestData["mode"].get<int>();
			if (rawInt >= 0 && rawInt <= 2) {
				modeVal = rawInt;
			}
		} else if (requestData["mode"].is_string()) {
			const QString norm = QString::fromStdString(requestData["mode"].get<std::string>()).trimmed().toLower();
			if (norm == QStringLiteral("off") || norm == QStringLiteral("0")) {
				modeVal = 0;
			} else if (norm == QStringLiteral("normal") || norm == QStringLiteral("1")) {
				modeVal = 1;
			} else if (norm == QStringLiteral("diagnostic") || norm == QStringLiteral("diag") || norm == QStringLiteral("2")) {
				modeVal = 2;
			}
		}
		if (modeVal < 0 || modeVal > 2) {
			complete(RequestOutcome::Failure(
				RequestStatusCode::InvalidRequestField,
				"mode must be 0..2 or off/normal/diagnostic."));
			return;
		}

		bool enablePacketTrailer = (modeVal != 0);
		(void)HasJsonBool(requestData, "enablePacketTrailer", "enable_packet_trailer", enablePacketTrailer);

		int sampleIntervalMs = 0;
		(void)HasJsonInt(requestData, "sampleIntervalMs", "sample_interval_ms", sampleIntervalMs);
		int diagnosticDurationMs = 0;
		(void)HasJsonInt(requestData, "diagnosticDurationMs", "diagnostic_duration_ms", diagnosticDurationMs);
		int maxBytesPerSec = 0;
		(void)HasJsonInt(requestData, "maxBytesPerSec", "max_bytes_per_sec", maxBytesPerSec);
		if (sampleIntervalMs < 0 || diagnosticDurationMs < 0 || maxBytesPerSec < 0) {
			complete(RequestOutcome::Failure(
				RequestStatusCode::InvalidRequestField,
				"FrameTrace intervals and budget must be non-negative."));
			return;
		}

		bool sfuTrailerStripVerified = false;
		(void)HasJsonBool(
			requestData,
			"sfuTrailerStripVerified",
			"sfu_trailer_strip_verified",
			sfuTrailerStripVerified);

		std::vector<std::string> targetTrackSids;
		const char *targetsKey = nullptr;
		if (requestData.contains("targetTrackSids") && !requestData["targetTrackSids"].is_null()) {
			targetsKey = "targetTrackSids";
		} else if (requestData.contains("target_track_sids") && !requestData["target_track_sids"].is_null()) {
			targetsKey = "target_track_sids";
		}
		if (targetsKey) {
			const auto &arr = requestData[targetsKey];
			if (!arr.is_array() || arr.size() > livekit::telemetry::kMaxFrameTraceTargetTracks) {
				complete(RequestOutcome::Failure(
					RequestStatusCode::InvalidRequestField,
					"targetTrackSids must be an array of at most 2 track SIDs."));
				return;
			}
			for (const auto &item : arr) {
				if (!item.is_string()) {
					complete(RequestOutcome::Failure(
						RequestStatusCode::InvalidRequestField,
						"targetTrackSids must contain valid opaque track SIDs."));
					return;
				}
				const std::string sid = item.get<std::string>();
				if (!livekit::telemetry::IsValidFrameTraceTrackSid(sid)) {
					complete(RequestOutcome::Failure(
						RequestStatusCode::InvalidRequestField,
						"targetTrackSids must contain valid opaque track SIDs."));
					return;
				}
				targetTrackSids.push_back(sid);
			}
		}

		OpenMeeting::SetFrameTracePacketTrailerEnabledForNextSession(enablePacketTrailer);

		livekit::telemetry::FrameTraceConfig cfg;
		if (modeVal == 1) {
			cfg.mode = livekit::telemetry::FrameTraceMode::Normal;
		} else if (modeVal == 2) {
			cfg.mode = livekit::telemetry::FrameTraceMode::Diagnostic;
		} else {
			cfg.mode = livekit::telemetry::FrameTraceMode::Off;
		}
		cfg.sample_interval_ms = static_cast<std::uint32_t>(sampleIntervalMs);
		cfg.diagnostic_duration_ms = static_cast<std::uint32_t>(diagnosticDurationMs);
		cfg.max_bytes_per_sec = static_cast<std::uint32_t>(maxBytesPerSec);
		cfg.sfu_trailer_strip_verified = sfuTrailerStripVerified;
		cfg.target_track_sids = std::move(targetTrackSids);

		auto *coordinator = resolveCoordinator();
		auto room = coordinator ? coordinator->room() : nullptr;
		if (!room) {
			complete(RequestOutcome::Success({
				{"ok", true},
				{"status", 0},
				{"mode", modeVal},
				{"enablePacketTrailer", enablePacketTrailer},
				{"applied", false},
			}));
			return;
		}

		const bool applied = room->SetFrameTraceConfig(cfg);
		if (!applied) {
			complete(RequestOutcome::Failure(
				RequestStatusCode::InvalidRequestState,
				"Room::SetFrameTraceConfig rejected the configuration."));
			return;
		}
		complete(RequestOutcome::Success({
			{"ok", true},
			{"status", 0},
			{"mode", modeVal},
			{"enablePacketTrailer", enablePacketTrailer},
			{"applied", true},
		}));
		return;
	}

	if (requestType == "GetFrameTraceSnapshot") {
		auto *coordinator = resolveCoordinator();
		auto room = coordinator ? coordinator->room() : nullptr;
		if (!room) {
			complete(RequestOutcome::Success({
				{"ok", false},
				{"snapshot", nullptr},
			}));
			return;
		}
		auto sanitized = livekit::telemetry::frame_trace::SanitizeFrameTraceSnapshotJson(
			room->FrameTraceSnapshotJson());
		if (sanitized.is_null()) {
			complete(RequestOutcome::Failure(
				RequestStatusCode::InternalError,
				"Malformed FrameTrace snapshot JSON."));
			return;
		}
		complete(RequestOutcome::Success({
			{"ok", true},
			{"snapshot", std::move(sanitized)},
		}));
		return;
	}

	if (requestType == "telemetry.set_perf_probe_enabled" ||
		requestType == "SetPerfProbeEnabled") {
		if (!requestData.contains("enabled") || !requestData["enabled"].is_boolean()) {
			complete(RequestOutcome::Failure(
				RequestStatusCode::InvalidRequestField, "Field 'enabled' (bool) is required."));
			return;
		}
		const bool enable = requestData["enabled"].get<bool>();
		const bool reset = requestData.contains("reset") && requestData["reset"].is_boolean()
			? requestData["reset"].get<bool>()
			: enable;
		const bool prev = livekit::telemetry::PerfProbeControl::Global().SetEnabled(enable);
		if (enable && reset) {
			livekit::telemetry::ThreadRoleMetricsRegistry::Instance().ResetBaselines();
			livekit::telemetry::CodecTimingProbe::Global().Reset();
		}
		complete(RequestOutcome::Success({
			{"ok", true},
			{"enabled", enable},
			{"previousEnabled", prev},
		}));
		return;
	}

	if (requestType == "telemetry.get_perf_snapshot" ||
		requestType == "GetPerfSnapshot") {
		auto *coordinator = resolveCoordinator();
		const auto mState = coordinator ? coordinator->state() : OpenMeeting::MeetingState::Idle;
		const bool inMeeting = coordinator &&
			mState != OpenMeeting::MeetingState::Idle &&
			mState != OpenMeeting::MeetingState::Failed;
		const auto &topo = livekit::telemetry::ThreadRoleMetricsRegistry::Instance().Topology();
		nlohmann::json calJson = nullptr;
		if (const auto cal = livekit::telemetry::CachedPerfCalibrationReceipt()) {
			auto parsed = nlohmann::json::parse(
				livekit::telemetry::PerfCalibrationReceiptToJson(*cal), nullptr, false);
			if (!parsed.is_discarded()) {
				calJson = std::move(parsed);
			}
		}
		nlohmann::json snapJson = nullptr;
		bool hasSnapshot = false;
		if (telemetryHistory_) {
			const auto records = telemetryHistory_->CurrentRecords();
			if (!records.empty() && records.back()) {
				const auto &s = records.back()->snapshot;
				hasSnapshot = true;
				nlohmann::json rolesJson = nlohmann::json::object();
				for (std::size_t i = 0; i < livekit::telemetry::kThreadRoleCount; ++i) {
					const auto role = static_cast<livekit::telemetry::ThreadRole>(i);
					rolesJson[livekit::telemetry::ThreadRoleName(role)] = s.cpu_role_ms_per_s[i];
				}
				snapJson = {
					{"revision", s.revision},
					{"session_generation", s.session_generation},
					{"availability", livekit::telemetry::AvailabilityName(s.availability)},
					{"reason", s.reason},
					{"cpu_availability", livekit::telemetry::AvailabilityName(s.cpu_availability)},
					{"process_cpu_percent", s.process_cpu_percent},
					{"logical_processors", s.logical_processor_count},
					{"memory_availability", livekit::telemetry::AvailabilityName(s.memory_availability)},
					{"private_bytes", s.private_bytes},
					{"working_set_bytes", s.working_set_bytes},
					{"thread_count", s.process_thread_count},
					{"handle_count", s.process_handle_count},
					{"ui_lag_availability", livekit::telemetry::AvailabilityName(s.ui_lag_availability)},
					{"ui_lag_ms", s.last_ui_lag_ms},
					{"render_stall_availability", livekit::telemetry::AvailabilityName(s.render_stall_availability)},
					{"render_stall_ratio", s.render_stall_ratio},
					{"render_window_submit_fps", s.render_window_submit_fps},
					{"render_gpu_execution_availability", livekit::telemetry::AvailabilityName(s.render_gpu_execution_availability)},
					{"render_gpu_execution_reason", s.render_gpu_execution_reason},
					{"render_gpu_exec_samples", s.render_gpu_exec_samples},
					{"render_gpu_exec_p50_us", s.render_gpu_exec_p50_us},
					{"render_gpu_exec_p95_us", s.render_gpu_exec_p95_us},
					{"render_gpu_exec_max_us", s.render_gpu_exec_max_us},
					{"render_gpu_exec_disjoint_count", s.render_gpu_exec_disjoint_count},
					{"render_stage_availability", livekit::telemetry::AvailabilityName(s.render_stage_availability)},
					{"render_present_block_samples", s.render_present_block_samples},
					{"render_present_block_total_us", s.render_present_block_total_us},
					{"cpu_role_availability", livekit::telemetry::AvailabilityName(s.cpu_role_availability)},
					{"cpu_role_reason", s.cpu_role_reason},
					{"cpu_hot_thread_ms_per_s", s.cpu_hot_thread_ms_per_s},
					{"cpu_hot_thread_role", s.cpu_hot_thread_role},
					{"cpu_cycles_valid", s.cpu_cycles_valid},
					{"cpu_thread_cycles_ghz", s.cpu_thread_cycles_ghz},
					{"cpu_freq_availability", livekit::telemetry::AvailabilityName(s.cpu_freq_availability)},
					{"cpu_current_mhz", s.cpu_current_mhz},
					{"cpu_max_mhz", s.cpu_max_mhz},
					{"cpu_freq_ratio", s.cpu_freq_ratio},
					{"gpu_vram_availability", livekit::telemetry::AvailabilityName(s.gpu_vram_availability)},
					{"gpu_vram_reason", s.gpu_vram_reason},
					{"gpu_vram_bytes", s.gpu_vram_bytes},
					{"gpu_vram_budget_bytes", s.gpu_vram_budget_bytes},
					{"cpu_roles_ms_per_s", std::move(rolesJson)},
					{"codec_timing_availability", livekit::telemetry::AvailabilityName(s.codec_timing_availability)},
					{"codec_timing_reason", s.codec_timing_reason},
					{"codec_encode", {
						{"samples", s.codec_encode_samples},
						{"frame_p50_us", s.codec_encode_frame_p50_us},
						{"frame_p95_us", s.codec_encode_frame_p95_us},
						{"frame_max_us", s.codec_encode_frame_max_us},
						{"hw_active", s.codec_encode_hw_active},
						{"expected_hw", s.codec_encode_expected_hw},
						{"hw_fallback", s.codec_encode_hw_fallback},
						{"impl", s.codec_encode_impl},
					}},
					{"codec_decode", {
						{"samples", s.codec_decode_samples},
						{"frame_p50_us", s.codec_decode_frame_p50_us},
						{"frame_p95_us", s.codec_decode_frame_p95_us},
						{"frame_max_us", s.codec_decode_frame_max_us},
						{"hw_active", s.codec_decode_hw_active},
						{"expected_hw", s.codec_decode_expected_hw},
						{"hw_fallback", s.codec_decode_hw_fallback},
						{"impl", s.codec_decode_impl},
					}},
					{"remote_video_bindings", s.remote_video_bindings},
					{"active_local_publications", s.active_local_publications},
					{"last_decoded_width", s.last_decoded_width},
					{"last_decoded_height", s.last_decoded_height},
				};
			}
		}
		complete(RequestOutcome::Success({
			{"ok", true},
			{"perfProbeEnabled", livekit::telemetry::PerfProbeControl::Global().enabled()},
			{"inMeeting", inMeeting},
			{"meetingState", MeetingStateName(mState)},
			{"topology", {
				{"logical_cores", topo.logical_cores},
				{"p_cores", topo.p_cores},
				{"e_cores", topo.e_cores},
				{"hybrid_detected", topo.hybrid_detected},
				{"tier", topo.tier},
			}},
			{"calibration", std::move(calJson)},
			{"hasSnapshot", hasSnapshot},
			{"snapshot", std::move(snapJson)},
		}));
		return;
	}

	if (requestType == "telemetry.run_perf_calibration" ||
		requestType == "RunPerfCalibration") {
		auto *coordinator = resolveCoordinator();
		const bool busy = coordinator && IsMeetingStateBusy(coordinator->state());
		meetingBusy_->store(busy, std::memory_order_release);
		if (busy) {
			complete(RequestOutcome::Success({
				{"ok", false},
				{"status", "BUSY_IN_MEETING"},
			}));
			return;
		}
		if (!alive_->load(std::memory_order_acquire) || !app_ || !sessionObserverContext_) {
			complete(RequestOutcome::Failure(
				RequestStatusCode::ShuttingDown, "Application is shutting down."));
			return;
		}
		QThread *staleThread = nullptr;
		std::shared_ptr<std::atomic<bool>> cancelFlag;
		{
			std::lock_guard<std::mutex> lock(calibrationMutex_);
			if (calibration_running_) {
				complete(RequestOutcome::Success({
					{"ok", false},
					{"status", "ALREADY_RUNNING"},
				}));
				return;
			}
			staleThread = calibrationThread_;
			calibrationThread_ = nullptr;
			calibration_running_ = true;
			cancelFlag = std::make_shared<std::atomic<bool>>(false);
			calibrationCancelFlag_ = cancelFlag;
		}
		if (staleThread) {
			staleThread->wait();
			delete staleThread;
		}

		livekit::telemetry::PerfCalibrationOptions options;
		if (requestData.contains("runCpu") && requestData["runCpu"].is_boolean())
			options.run_cpu = requestData["runCpu"].get<bool>();
		if (requestData.contains("runGpu") && requestData["runGpu"].is_boolean())
			options.run_gpu = requestData["runGpu"].get<bool>();
		if (requestData.contains("runMedia") && requestData["runMedia"].is_boolean())
			options.run_media = requestData["runMedia"].get<bool>();

		auto alive = alive_;
		auto meetingBusy = meetingBusy_;
		options.is_busy_predicate = [alive, cancelFlag, meetingBusy]() -> bool {
			return !alive->load(std::memory_order_acquire) ||
				cancelFlag->load(std::memory_order_acquire) ||
				meetingBusy->load(std::memory_order_acquire);
		};

		struct CalibrationResultBox {
			livekit::telemetry::PerfCalibrationReceipt receipt;
			nlohmann::json parsed;
			bool completed = false;
		};
		auto resultBox = std::make_shared<CalibrationResultBox>();
		QPointer<QCoreApplication> appGuard(app_.data());
		auto completeShared = std::make_shared<CompleteFn>(std::move(complete));

		auto *worker = QThread::create(
			[appGuard, alive, cancelFlag, options = std::move(options), resultBox]() mutable {
				resultBox->receipt = livekit::telemetry::RunPerfCalibrationProbe(options);
				if (!alive->load(std::memory_order_acquire) ||
					cancelFlag->load(std::memory_order_acquire) ||
					!appGuard) {
					return;
				}
				resultBox->parsed = nlohmann::json::parse(
					livekit::telemetry::PerfCalibrationReceiptToJson(resultBox->receipt),
					nullptr,
					false);
				resultBox->completed = true;
			});
		if (!worker) {
			{
				std::lock_guard<std::mutex> lock(calibrationMutex_);
				calibration_running_ = false;
				calibrationCancelFlag_.reset();
			}
			(*completeShared)(RequestOutcome::Failure(
				RequestStatusCode::InternalError, "Failed to create calibration thread."));
			return;
		}
		{
			std::lock_guard<std::mutex> lock(calibrationMutex_);
			if (!alive_->load(std::memory_order_acquire)) {
				calibration_running_ = false;
				calibrationCancelFlag_.reset();
				delete worker;
				return;
			}
			calibrationThread_ = worker;
		}
		QObject::connect(
			worker,
			&QThread::finished,
			sessionObserverContext_.get(),
			[this, alive, cancelFlag, appGuard, worker, resultBox, completeShared]() {
				if (!alive->load(std::memory_order_acquire)) {
					return;
				}
				QThread *threadToDelete = nullptr;
				{
					std::lock_guard<std::mutex> lock(calibrationMutex_);
					if (calibrationThread_ == worker) {
						threadToDelete = calibrationThread_;
						calibrationThread_ = nullptr;
						calibration_running_ = false;
						calibrationCancelFlag_.reset();
					}
				}
				if (threadToDelete) {
					threadToDelete->wait();
					delete threadToDelete;
				}
				if (cancelFlag->load(std::memory_order_acquire) ||
					!appGuard ||
					!resultBox->completed) {
					return;
				}
				if (resultBox->parsed.is_discarded()) {
					(*completeShared)(RequestOutcome::Failure(
						RequestStatusCode::InternalError,
						"Failed to serialize calibration receipt."));
					return;
				}
				(*completeShared)(RequestOutcome::Success({
					{"ok", resultBox->receipt.status == "OK" || resultBox->receipt.status == "PARTIAL"},
					{"status", resultBox->receipt.status},
					{"receipt", std::move(resultBox->parsed)},
				}));
			},
			Qt::QueuedConnection);
		worker->start();
		return;
	}

	if (requestType == "RequestAppQuit") {
		complete(RequestOutcome::Success({
			{"ok", true},
			{"quitting", true},
		}));
		auto alive = alive_;
		QTimer::singleShot(0, app_.data(), [this, alive] {
			if (!alive->load(std::memory_order_acquire)) {
				return;
			}
			if (quitHandler_) {
				quitHandler_();
				return;
			}
			if (auto *dlg = resolveLoginDialog()) {
				dlg->reject();
				return;
			}
			if (auto *modal = QApplication::activeModalWidget()) {
				if (auto *dialog = qobject_cast<QDialog *>(modal)) {
					dialog->reject();
				} else {
					modal->close();
				}
			}
			QCoreApplication::quit();
		});
		return;
	}

	if (requestType == "GetAuthState") {
		const QString baseUrl = session.serverBaseUrl();
		complete(RequestOutcome::Success({
			{"loggedIn", session.isLoggedIn()},
			{"userId", session.userId().toStdString()},
			{"nickname", session.nickname().toStdString()},
			{"serverEndpointSummary", livekit::secure_log::EndpointSummary(baseUrl.toStdString())},
			{"allowInsecureHttp", session.allowInsecureHttp() || OpenMeeting::isDebugHttpTransportEnabled()},
			{"isAutoLogin", session.isAutoLogin()},
			{"isRememberSession", session.isRememberSession()},
			{"hasSavedSession", session.hasSavedSession()},
		}));
		return;
	}

	if (requestType == "Login") {
		std::string accountUtf8;
		std::string passwordUtf8;
		if (!HasJsonString(requestData, "account", "username", accountUtf8) || accountUtf8.empty() ||
			!HasJsonString(requestData, "password", nullptr, passwordUtf8) || passwordUtf8.empty()) {
			cohavora::automation::ScrubString(passwordUtf8);
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "account and password are required."));
			return;
		}
		if (session.isLoggedIn()) {
			cohavora::automation::ScrubString(passwordUtf8);
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Client is already signed in."));
			return;
		}
		bool allowInsecureHttp = false;
		if (HasJsonBool(requestData, "allowInsecureHttp", "allow_insecure_http", allowInsecureHttp)) {
			session.setAllowInsecureHttp(allowInsecureHttp);
		}
		std::string serviceUrlUtf8;
		if (HasJsonString(requestData, "serviceUrl", "service_url", serviceUrlUtf8) && !serviceUrlUtf8.empty()) {
			if (!session.setServerBaseUrl(QString::fromStdString(serviceUrlUtf8))) {
				cohavora::automation::ScrubString(passwordUtf8);
				complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Invalid or disallowed serviceUrl."));
				return;
			}
		}
		bool remember = false;
		bool autoLogin = false;
		HasJsonBool(requestData, "remember", nullptr, remember);
		HasJsonBool(requestData, "autoLogin", "auto_login", autoLogin);

		QString accountQ = QString::fromStdString(accountUtf8);
		QString passwordQ = QString::fromStdString(passwordUtf8);
		cohavora::automation::ScrubString(passwordUtf8);

		auto alive = alive_;
		auto sharedComplete = std::make_shared<CompleteFn>(std::move(complete));
		session.loginWithPassword(
			accountQ,
			passwordQ,
			remember,
			autoLogin,
			[this, alive, sharedComplete](bool success, const QString &errMsg) {
				if (!*sharedComplete) {
					return;
				}
				auto fn = std::move(*sharedComplete);
				if (!alive->load(std::memory_order_acquire)) {
					fn(RequestOutcome::Failure(RequestStatusCode::ShuttingDown, "Application is shutting down."));
					return;
				}
				if (!success) {
					fn(RequestOutcome::Failure(
						RequestStatusCode::InvalidRequestState,
						errMsg.isEmpty() ? std::string("Login failed.") : errMsg.toStdString()));
					return;
				}
				if (auto *dlg = resolveLoginDialog()) {
					dlg->accept();
				}
				const auto &sess = OpenMeeting::SessionManager::instance();
				fn(RequestOutcome::Success({
					{"ok", true},
					{"userId", sess.userId().toStdString()},
					{"nickname", sess.nickname().toStdString()},
				}));
			});
		ScrubQString(passwordQ);
		return;
	}

	if (requestType == "Logout") {
		if (!session.isLoggedIn()) {
			complete(RequestOutcome::Success({{"ok", true}, {"wasLoggedIn", false}}));
			return;
		}
		if (mainWindow_) {
			mainWindow_->closeMeetingWindows();
			MeetingUI::MeetingRoomWindow::closeStandaloneNotices();
			mainWindow_->hideLogConsole();
			mainWindow_->hide();
		}
		detachCoordinator();
		session.logout(true);
		if (mainWindow_) {
			QTimer::singleShot(0, mainWindow_.data(), [mw = mainWindow_] {
				if (mw) {
					mw->showLoginDialog();
				}
			});
		}
		complete(RequestOutcome::Success({{"ok", true}, {"wasLoggedIn", true}}));
		return;
	}

	if (requestType == "GetClientPreferences") {
		complete(RequestOutcome::Success(SerializePreferencesSnapshot(session)));
		return;
	}

	if (requestType == "SetClientPreferences") {
		auto prefs = session.mediaPreferences();
		bool mediaChanged = false;
		auto setMediaBool = [&](const char *camel, const char *snake, bool &field) {
			bool val = false;
			if (HasJsonBool(requestData, camel, snake, val)) {
				field = val;
				mediaChanged = true;
			}
		};
		setMediaBool("enableMicrophoneOnJoin", "enable_microphone_on_join", prefs.enableMicrophone);
		setMediaBool("enableCameraOnJoin", "enable_camera_on_join", prefs.enableVideo);
		setMediaBool("enableSpeakerOnJoin", "enable_speaker_on_join", prefs.enableSpeaker);
		setMediaBool("pushToTalkWhenMuted", "push_to_talk_when_muted", prefs.pushToTalkWhenMuted);
		setMediaBool("echoCancellation", "echo_cancellation", prefs.echoCancellation);
		setMediaBool("noiseSuppression", "noise_suppression", prefs.noiseSuppression);
		setMediaBool("autoGainControl", "auto_gain_control", prefs.autoGainControl);
		setMediaBool("showActiveSpeaker", "show_active_speaker", prefs.showActiveSpeaker);
		setMediaBool("showDanmaku", "show_danmaku", prefs.showDanmaku);
		setMediaBool("stayInMeetingWhenLocked", "stay_in_meeting_when_locked", prefs.stayInMeetingWhenLocked);
		setMediaBool("quitOnMainWindowClose", "quit_on_main_window_close", prefs.quitOnMainWindowClose);

		std::string strVal;
		if (HasJsonString(requestData, "videoEncoderPreference", "video_encoder_preference", strVal)) {
			prefs.videoEncoderPreference = OpenMeeting::normalizeVideoEncoderPreference(QString::fromStdString(strVal));
			mediaChanged = true;
		}
		if (HasJsonString(requestData, "cameraVideoCodec", "camera_video_codec", strVal)) {
			prefs.cameraVideoCodec = OpenMeeting::normalizeVideoCodecPreference(QString::fromStdString(strVal));
			mediaChanged = true;
		}
		if (HasJsonString(requestData, "screenShareVideoCodec", "screen_share_video_codec", strVal)) {
			prefs.screenShareVideoCodec = OpenMeeting::normalizeVideoCodecPreference(QString::fromStdString(strVal));
			mediaChanged = true;
		}
		if (HasJsonString(requestData, "screenShareResolution", "screen_share_resolution", strVal)) {
			if (const auto res = ParseScreenShareRes(strVal)) {
				prefs.screenShareResolution = *res;
				mediaChanged = true;
			}
		}
		int intVal = 0;
		if (HasJsonInt(requestData, "screenShareFps", "screen_share_fps", intVal)) {
			prefs.screenShareFps = std::clamp(intVal, 5, 60);
			mediaChanged = true;
		}
		if (HasJsonInt(requestData, "videoCaptureWidth", "video_capture_width", intVal) && intVal >= 0) {
			prefs.videoCaptureWidth = intVal;
			mediaChanged = true;
		}
		if (HasJsonInt(requestData, "videoCaptureHeight", "video_capture_height", intVal) && intVal >= 0) {
			prefs.videoCaptureHeight = intVal;
			mediaChanged = true;
		}
		if (HasJsonInt(requestData, "videoCaptureFps", "video_capture_fps", intVal)) {
			prefs.videoCaptureFps = std::clamp(intVal, 5, 60);
			mediaChanged = true;
		}
		if (HasJsonString(requestData, "audioNoiseSuppressionMode", "audio_noise_suppression_mode", strVal)) {
			prefs.noiseSuppressionMode = livekit::ParseNoiseSuppressionMode(strVal);
			prefs.noiseSuppression = (prefs.noiseSuppressionMode != livekit::NoiseSuppressionMode::Off);
			mediaChanged = true;
		}
		if (HasJsonString(requestData, "audioDenoisePluginId", "audio_denoise_plugin_id", strVal)) {
			prefs.audioDenoisePluginId = QString::fromStdString(strVal);
			mediaChanged = true;
		}
		if (HasJsonString(requestData, "videoEffectConfigJson", "video_effect_config_json", strVal)) {
			prefs.videoEffectConfigJson = QString::fromStdString(strVal);
			mediaChanged = true;
		}
		if (mediaChanged) {
			session.setMediaPreferences(prefs);
		}

		auto sec = session.meetingSecurityPreferences();
		bool secChanged = false;
		auto setSecBool = [&](const char *camel, const char *snake, bool &field) {
			bool val = false;
			if (HasJsonBool(requestData, camel, snake, val)) {
				field = val;
				secChanged = true;
			}
		};
		setSecBool("quickMeetingsE2ee", "quick_meetings_e2ee", sec.quickMeetingsE2ee);
		setSecBool("screenShareE2ee", "screen_share_e2ee", sec.screenShareE2ee);
		setSecBool("meetingDetailsE2ee", "meeting_details_e2ee", sec.meetingDetailsE2ee);
		setSecBool("allMeetingsE2ee", "all_meetings_e2ee", sec.allMeetingsE2ee);
		setSecBool("persistEncryptedMeetingHistory", "persist_encrypted_meeting_history", sec.persistEncryptedMeetingHistory);
		if (secChanged) {
			session.setMeetingSecurityPreferences(sec);
		}

		bool clearKey = false;
		if (HasJsonBool(requestData, "clearE2eeKey", "clear_e2ee_key", clearKey) && clearKey) {
			session.clearMeetingEncryptionKey();
		}
		if (HasJsonString(requestData, "theme", nullptr, strVal)) {
			MeetingUI::AppTheme::setTheme(MeetingUI::AppTheme::themeFromId(QString::fromStdString(strVal)));
		}
		if (HasJsonString(requestData, "language", nullptr, strVal)) {
			MeetingUI::AppTranslation::setLanguage(MeetingUI::AppTranslation::languageFromId(QString::fromStdString(strVal)));
		}
		complete(RequestOutcome::Success(SerializePreferencesSnapshot(session)));
		return;
	}

	if (requestType == "GetSessionState") {
		auto *coordinator = resolveCoordinator();
		auto *room = resolveRoomWindow();
		if (!coordinator) {
			complete(RequestOutcome::Success({
				{"hasActiveRoom", false},
				{"state", static_cast<int>(OpenMeeting::MeetingState::Idle)},
				{"stateName", "Idle"},
				{"stateString", "Idle"},
				{"meetingId", ""},
				{"isMeetingReady", false},
				{"isHost", false},
				{"participantCount", 0},
			}));
			return;
		}
		const auto snap = coordinator->sessionLifecycleSnapshot();
		const auto shareSnap = coordinator->screenShareSnapshot();
		nlohmann::json participantsArr = nlohmann::json::array();
		for (const auto &p : coordinator->participants()) {
			participantsArr.push_back({
				{"identity", p.identity.toStdString()},
				{"displayName", p.name.toStdString()},
				{"isLocal", p.isLocal},
				{"audioMuted", p.isAudioMuted},
				{"videoEnabled", p.isVideoEnabled},
				{"screenShareAudio", p.hasScreenShareAudio},
			});
		}
		nlohmann::json statePayload{
			{"hasActiveRoom", room != nullptr},
			{"state", static_cast<int>(coordinator->state())},
			{"stateName", MeetingStateName(coordinator->state())},
			{"stateString", coordinator->stateString().toStdString()},
			{"lastStateDetail", lastStateDetail_.toStdString()},
			{"meetingId", coordinator->currentMeetingId().toStdString()},
			{"isMeetingReady", coordinator->isMeetingReady()},
			{"isHost", coordinator->isHost()},
			{"participantCount", static_cast<int>(coordinator->participants().size())},
			{"participants", std::move(participantsArr)},
			{"localAudioMuted", coordinator->isLocalAudioMuted()},
			{"localVideoEnabled", coordinator->isLocalVideoEnabled()},
			{"screenShareState", ScreenShareStateName(shareSnap.state)},
			{"screenSharePaused", shareSnap.paused},
			{"screenShareAudioState", ScreenShareAudioStateName(shareSnap.audio_state)},
			{"screenShareAudioMuted", shareSnap.audio_muted},
			{"screenShareBanner", room ? room->_screenShareText.toStdString() : std::string{}},
			{"hasRecoverButton", (room && room->_encryptionPanel) ? room->_encryptionPanel->recoverButtonVisible() : coordinator->canRecoverEncryptionKey()},
			{"policyStatus", (room && room->_encryptionPanel) ? room->_encryptionPanel->policyStatusText().toStdString() : std::string{}},
			{"mediaStatus", (room && room->_encryptionPanel) ? room->_encryptionPanel->mediaStatusText().toStdString() : std::string{}},
			{"lifecycle", {
				{"sessionGeneration", snap.session_generation},
				{"nativeRoomGeneration", snap.native_room_generation},
				{"phase", SessionPhaseName(snap.phase)},
				{"startupOutcome", StartupOutcomeName(snap.startup_outcome)},
				{"audioState", TrackStartupStateName(snap.audio_state)},
				{"videoState", TrackStartupStateName(snap.video_state)},
				{"encryptionRequired", snap.encryption_required},
				{"roomPresentable", snap.room_presentable},
				{"startupCommitted", snap.startup_committed},
			}},
		};
		complete(RequestOutcome::Success(std::move(statePayload)));
		return;
	}

	if (requestType == "StartQuickMeeting" || requestType == "JoinMeeting") {
		if (!mainWindow_) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Main window is not available."));
			return;
		}
		std::optional<livekit::MeetingEncryptionRequest> encryptionOverride;
		std::string e2eeKeyUtf8;
		const bool hasKeyField = HasJsonString(requestData, "e2eeKey", "e2ee_key", e2eeKeyUtf8);
		bool e2eeRequired = true;
		const bool hasRequiredField = HasJsonBool(requestData, "e2eeRequired", "e2ee_required", e2eeRequired);
		if (hasKeyField && !e2eeKeyUtf8.empty()) {
			livekit::MeetingEncryptionRequest enc;
			if (hasRequiredField && !e2eeRequired) {
				cohavora::automation::ScrubString(e2eeKeyUtf8);
				complete(RequestOutcome::Failure(
					RequestStatusCode::InvalidRequestField,
					"e2eeKey requires e2eeRequired=true."));
				return;
			}
			std::vector<uint8_t> bytes(e2eeKeyUtf8.begin(), e2eeKeyUtf8.end());
			cohavora::automation::ScrubString(e2eeKeyUtf8);
			enc.mode = livekit::MeetingEncryptionMode::Required;
			enc.secret = livekit::MeetingSecretHandle::Create(bytes);
			ScrubByteVector(bytes);
			encryptionOverride = std::move(enc);
		} else if (hasRequiredField && !e2eeRequired) {
			livekit::MeetingEncryptionRequest enc;
			enc.mode = livekit::MeetingEncryptionMode::Off;
			encryptionOverride = std::move(enc);
		} else if (hasRequiredField && e2eeRequired) {
			livekit::MeetingEncryptionRequest enc;
			if (!session.applyRoomEncryptionPolicy(true, enc)) {
				complete(RequestOutcome::Failure(
					RequestStatusCode::InvalidRequestState,
					"Set an encryption key in Settings > Security before joining."));
				return;
			}
			encryptionOverride = std::move(enc);
		}

		QJsonObject res;
		if (requestType == "StartQuickMeeting") {
			std::string titleUtf8;
			HasJsonString(requestData, "title", nullptr, titleUtf8);
			int durationMinutes = 60;
			HasJsonInt(requestData, "durationMinutes", "duration_minutes", durationMinutes);
			res = mainWindow_->startLobbyQuickMeeting(
				QString::fromStdString(titleUtf8),
				durationMinutes,
				std::move(encryptionOverride));
		} else {
			std::string meetingIdUtf8;
			if (!HasJsonString(requestData, "meetingId", "meeting_id", meetingIdUtf8) || meetingIdUtf8.empty()) {
				complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "meetingId is required."));
				return;
			}
			std::string passwordUtf8;
			HasJsonString(requestData, "password", nullptr, passwordUtf8);
			std::string displayNameUtf8;
			HasJsonString(requestData, "displayName", "display_name", displayNameUtf8);
			res = mainWindow_->startLobbyJoinMeeting(
				QString::fromStdString(meetingIdUtf8),
				QString::fromStdString(passwordUtf8),
				QString::fromStdString(displayNameUtf8),
				std::move(encryptionOverride));
			cohavora::automation::ScrubString(passwordUtf8);
		}
		syncActiveCoordinator();
		if (!res.value(QStringLiteral("ok")).toBool()) {
			complete(RequestOutcome::Failure(
				RequestStatusCode::InvalidRequestState,
				res.value(QStringLiteral("error")).toString().toStdString()));
			return;
		}
		nlohmann::json out = nlohmann::json::object();
		for (auto it = res.constBegin(); it != res.constEnd(); ++it) {
			if (it.value().isBool()) out[it.key().toStdString()] = it.value().toBool();
			else if (it.value().isDouble()) out[it.key().toStdString()] = it.value().toDouble();
			else if (it.value().isString()) out[it.key().toStdString()] = it.value().toString().toStdString();
		}
		complete(RequestOutcome::Success(std::move(out)));
		return;
	}

	if (requestType == "LeaveMeeting" || requestType == "EndMeeting") {
		auto *room = resolveRoomWindow();
		auto *coordinator = resolveCoordinator();
		if (!room && !coordinator) {
			if (mainWindow_ && mainWindow_->_callInvite &&
				mainWindow_->_callInvite->state() != OpenMeeting::CallControllerState::Idle) {
				const bool cancelled = mainWindow_->_callInvite->cancelOutgoingCall();
				complete(RequestOutcome::Success({{"ok", cancelled}, {"cancelledCall", cancelled}, {"endedForAll", false}}));
				return;
			}
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "No active meeting to leave."));
			return;
		}
		const bool endForAll = (requestType == "EndMeeting");
		if (endForAll && (!coordinator || !coordinator->isHost())) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Only the host can end the meeting for everyone."));
			return;
		}
		const QPointer<MeetingUI::MeetingRoomWindow> roomGuard(room);
		std::shared_ptr<OpenMeeting::MeetingCoordinator> coordOwner;
		if (room && room->_coordinator) {
			coordOwner = room->_coordinator;
		}
		if (roomGuard) {
			roomGuard->beginLeaveTimingObservation();
			roomGuard->stopLiveKitSession(false);
		}
		if (!endForAll) {
			if (coordinator) {
				coordinator->leaveMeetingAsync(false);
			}
			if (roomGuard) {
				roomGuard->close();
			}
			complete(RequestOutcome::Success({{"ok", true}, {"endedForAll", false}}));
			return;
		}
		auto alive = alive_;
		auto sharedComplete = std::make_shared<CompleteFn>(std::move(complete));
		coordinator->leaveMeetingAsync(
			true,
			[alive, sharedComplete](bool ok, bool result, const OpenMeeting::HttpError &error) {
				if (!*sharedComplete) {
					return;
				}
				auto fn = std::move(*sharedComplete);
				if (!alive->load(std::memory_order_acquire)) {
					fn(RequestOutcome::Failure(RequestStatusCode::ShuttingDown, "Application is shutting down."));
					return;
				}
				if (!ok) {
					fn(RequestOutcome::Failure(
						RequestStatusCode::InvalidRequestState,
						error.message.isEmpty() ? std::string("EndMeeting failed.") : error.message.toStdString()));
					return;
				}
				fn(RequestOutcome::Success({{"ok", true}, {"endedForAll", result}}));
			});
		if (roomGuard) {
			roomGuard->close();
		}
		return;
	}

	if (requestType == "SetMicEnabled") {
		bool enabled = false;
		if (!HasJsonBool(requestData, "enabled", nullptr, enabled)) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Boolean 'enabled' is required."));
			return;
		}
		auto *room = resolveRoomWindow();
		auto *coordinator = resolveCoordinator();
		if (!room && !coordinator) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "No active meeting."));
			return;
		}
		if (room) {
			room->requestLocalMicrophone(!enabled);
		} else {
			coordinator->setLocalAudioMuted(!enabled);
		}
		complete(RequestOutcome::Success({
			{"ok", true},
			{"enabled", enabled},
			{"muted", coordinator ? coordinator->isLocalAudioMuted() : !enabled},
		}));
		return;
	}

	if (requestType == "SetCameraEnabled") {
		bool enabled = false;
		if (!HasJsonBool(requestData, "enabled", nullptr, enabled)) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Boolean 'enabled' is required."));
			return;
		}
		auto *room = resolveRoomWindow();
		auto *coordinator = resolveCoordinator();
		if (!room && !coordinator) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "No active meeting."));
			return;
		}
		if (room) {
			room->requestLocalCamera(enabled);
		} else {
			coordinator->setLocalVideoEnabled(enabled);
		}
		complete(RequestOutcome::Success({
			{"ok", true},
			{"enabled", enabled},
			{"effectiveEnabled", coordinator ? coordinator->isLocalVideoEnabled() : enabled},
		}));
		return;
	}

	if (requestType == "StartScreenShare") {
		auto *room = resolveRoomWindow();
		if (!room || !room->_coordinator) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "No active meeting room window."));
			return;
		}
		if (!room->_coordinator->canStartScreenShare()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Screen share cannot be started in the current state."));
			return;
		}
		bool shareAudio = false;
		HasJsonBool(requestData, "shareAudio", "share_audio", shareAudio);
		const auto audioCaps = room->_coordinator->systemAudioCapabilities();
		if (shareAudio && !audioCaps.available) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "System audio sharing is unavailable."));
			return;
		}
		room->requestDefaultScreenShare(shareAudio);
		complete(RequestOutcome::Success({
			{"ok", true},
			{"state", ScreenShareStateName(room->_coordinator->screenShareSnapshot().state)},
			{"shareAudioRequested", shareAudio},
			{"systemAudioSupported", audioCaps.available},
			{"requiresAudioOutputSelection", audioCaps.supports_output_selection},
			{"audioHintText", SystemAudioHintText(audioCaps).toStdString()},
			{"bannerText", room->_screenShareText.toStdString()},
		}));
		return;
	}

	if (requestType == "SetScreenSharePaused") {
		bool paused = false;
		if (!HasJsonBool(requestData, "paused", nullptr, paused)) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Boolean 'paused' is required."));
			return;
		}
		auto *room = resolveRoomWindow();
		auto *coordinator = resolveCoordinator();
		if (!coordinator || coordinator->state() != OpenMeeting::MeetingState::InMeeting) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "No active InMeeting session."));
			return;
		}
		if (room && room->_mediaIntentGeneration != 0 && room->_mediaIntent.snapshot().share_active) {
			room->_mediaIntent.SetUserSharePaused(room->_mediaIntentGeneration, paused);
		}
		coordinator->setScreenSharePaused(paused);
		complete(RequestOutcome::Success({
			{"ok", true},
			{"paused", paused},
			{"bannerText", room ? room->_screenShareText.toStdString() : std::string{}},
		}));
		return;
	}

	if (requestType == "ScreenShareAudioAction") {
		std::string op;
		if (!HasJsonString(requestData, "op", nullptr, op) || op.empty()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "'op' is required."));
			return;
		}
		auto *room = resolveRoomWindow();
		auto *coordinator = resolveCoordinator();
		if (!coordinator || coordinator->state() != OpenMeeting::MeetingState::InMeeting) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "No active InMeeting session."));
			return;
		}
		const auto snap = coordinator->screenShareSnapshot();
		const auto audioCaps = coordinator->systemAudioCapabilities();
		if (op == "mute") {
			coordinator->setScreenShareAudioMuted(true, snap.run_id, snap.audio_epoch);
		} else if (op == "unmute") {
			coordinator->setScreenShareAudioMuted(false, snap.run_id, snap.audio_epoch);
		} else if (op == "stop") {
			coordinator->stopScreenShareAudio(snap.run_id, snap.audio_epoch);
		} else if (op == "start") {
			if (!coordinator->isMeetingReady() || !coordinator->systemAudioSharingAvailable()) {
				complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "System audio sharing cannot be started now."));
				return;
			}
			livekit::ScreenShareAudioOptions audio;
			audio.enabled = true;
			std::string outputId;
			if (HasJsonString(requestData, "outputId", "output_id", outputId) && !outputId.empty()) {
				audio.output_id = outputId;
			}
			coordinator->startScreenShareAudio(std::move(audio), snap.run_id, snap.audio_epoch);
		} else {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Unsupported audio op: " + op));
			return;
		}
		complete(RequestOutcome::Success({
			{"ok", true},
			{"op", op},
			{"requiresAudioOutputSelection", audioCaps.supports_output_selection},
			{"audioHintText", SystemAudioHintText(audioCaps).toStdString()},
			{"bannerText", room ? room->_screenShareText.toStdString() : std::string{}},
		}));
		return;
	}

	if (requestType == "SendChatMessage") {
		std::string text;
		if (!HasJsonString(requestData, "text", nullptr, text) || text.empty()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Non-empty 'text' is required."));
			return;
		}
		auto *room = resolveRoomWindow();
		if (!room || !room->_chatSidebar) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "No active meeting chat sidebar."));
			return;
		}
		emit room->_chatSidebar->messageSent(QString::fromStdString(text));
		complete(RequestOutcome::Success({{"ok", true}}));
		return;
	}

	if (requestType == "GetChatMessages") {
		auto *room = resolveRoomWindow();
		if (!room || !room->_chatSidebar) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "No active meeting chat sidebar."));
			return;
		}
		nlohmann::json arr = nlohmann::json::array();
		for (const auto &msg : room->_chatSidebar->allMessages()) {
			QString line = msg.text;
			if (msg.type == OpenMeeting::ChatMessageType::File) {
				line = QStringLiteral("[File] %1 (%2)")
					.arg(msg.fileName, OpenMeeting::formatChatFileSize(msg.fileSize));
			} else if (msg.type == OpenMeeting::ChatMessageType::Image) {
				line = QStringLiteral("[Image] %1").arg(msg.fileName);
			}
			arr.push_back({
				{"id", msg.id.toStdString()},
				{"senderIdentity", msg.senderIdentity.toStdString()},
				{"senderName", msg.senderName.toStdString()},
				{"text", msg.text.toStdString()},
				{"fileName", msg.fileName.toStdString()},
				{"isMine", msg.isMine},
				{"displayLine", line.toStdString()},
			});
		}
		complete(RequestOutcome::Success({{"ok", true}, {"messages", std::move(arr)}}));
		return;
	}

	if (requestType == "BookMeeting") {
		if (!mainWindow_ || !mainWindow_->_meetingCatalog || !session.isLoggedIn()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Signed-in main window is required."));
			return;
		}
		if (mainWindow_->_meetingCatalog->isBookingInFlight()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Another meeting booking is already in progress."));
			return;
		}
		std::string titleUtf8;
		HasJsonString(requestData, "title", nullptr, titleUtf8);
		int durationMinutes = 60;
		HasJsonInt(requestData, "durationMinutes", "duration_minutes", durationMinutes);
		int delayMinutes = 5;
		HasJsonInt(requestData, "delayMinutes", "delay_minutes", delayMinutes);
		std::string passwordUtf8;
		HasJsonString(requestData, "password", nullptr, passwordUtf8);

		OpenMeeting::MeetingBookingRequest req;
		req.title = titleUtf8.empty()
			? QCoreApplication::translate("MeetingUI", "%1's Scheduled Meeting").arg(session.nickname())
			: QString::fromStdString(titleUtf8);
		req.scheduledTimeSeconds = QDateTime::currentSecsSinceEpoch() + static_cast<qint64>(std::max(1, delayMinutes)) * 60;
		req.meetingDurationSeconds = static_cast<qint64>(std::clamp(durationMinutes, 1, 7 * 24 * 60)) * 60;
		req.password = QString::fromStdString(passwordUtf8);
		cohavora::automation::ScrubString(passwordUtf8);
		const QByteArray sysTz = QTimeZone::systemTimeZoneId();
		req.timeZone = QTimeZone(sysTz).isValid() ? QString::fromUtf8(sysTz) : QStringLiteral("Asia/Shanghai");
		bool e2eeReq = session.meetingSecurityPreferences().allMeetingsE2ee;
		HasJsonBool(requestData, "e2eeRequired", "e2ee_required", e2eeReq);
		req.e2eeRequired = e2eeReq;

		auto *catalog = mainWindow_->_meetingCatalog;
		auto *guard = new QObject(catalog);
		auto alive = alive_;
		auto sharedComplete = std::make_shared<CompleteFn>(std::move(complete));
		QObject::connect(catalog, &OpenMeeting::MeetingCatalogController::writeStateChanged, guard,
			[alive, guard, catalog, sharedComplete]() {
				if (!*sharedComplete) return;
				const auto &wr = catalog->lastWriteResult();
				if (wr.kind != OpenMeeting::MeetingWriteKind::Book || wr.inFlight) return;
				auto fn = std::move(*sharedComplete);
				guard->deleteLater();
				if (!alive->load(std::memory_order_acquire)) {
					fn(RequestOutcome::Failure(RequestStatusCode::ShuttingDown, "Application is shutting down."));
					return;
				}
				if (!wr.success || wr.meetingId.isEmpty()) {
					fn(RequestOutcome::Failure(RequestStatusCode::InternalError,
						wr.error.message.isEmpty() ? std::string("BookMeeting failed.") : wr.error.message.toStdString()));
					return;
				}
				fn(RequestOutcome::Success({{"ok", true}, {"meetingId", wr.meetingId.toStdString()}}));
			});
		QObject::connect(catalog, &QObject::destroyed, guard, [guard, sharedComplete]() {
			if (*sharedComplete) {
				auto fn = std::move(*sharedComplete);
				fn(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Catalog destroyed before booking settled."));
			}
			guard->deleteLater();
		});
		if (!catalog->bookMeeting(req)) {
			if (*sharedComplete) {
				auto fn = std::move(*sharedComplete);
				const auto &wr = catalog->lastWriteResult();
				fn(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState,
					wr.error.message.isEmpty() ? std::string("Rejected BookMeeting request.") : wr.error.message.toStdString()));
			}
			guard->deleteLater();
		}
		return;
	}

	if (requestType == "StartVoiceCall") {
		if (!mainWindow_ || !mainWindow_->_callInvite || !session.isLoggedIn()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Signed-in main window is required."));
			return;
		}
		std::string calleeIdUtf8;
		HasJsonString(requestData, "calleeUserId", "callee_user_id", calleeIdUtf8);
		if (calleeIdUtf8.empty()) {
			std::string searchUtf8;
			HasJsonString(requestData, "searchQuery", "search_query", searchUtf8);
			std::string peerUtf8;
			HasJsonString(requestData, "peerPattern", "peer_pattern", peerUtf8);
			const QString needle = QString::fromStdString(!peerUtf8.empty() ? peerUtf8 : searchUtf8);
			if (!needle.isEmpty() && mainWindow_->_contactCatalog) {
				for (const auto &rel : mainWindow_->_contactCatalog->contacts()) {
					if (rel.targetUserId == needle || rel.effectiveDisplayName().contains(needle, Qt::CaseInsensitive) ||
						(rel.profile && rel.profile->account == needle)) {
						calleeIdUtf8 = rel.targetUserId.toStdString();
						break;
					}
				}
			}
		}
		if (calleeIdUtf8.empty()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "calleeUserId is required."));
			return;
		}
		std::string mediaStr = "audio";
		HasJsonString(requestData, "mediaType", "media_type", mediaStr);
		const auto mediaType = (mediaStr == "video")
			? OpenMeeting::CallMediaType::Video
			: OpenMeeting::CallMediaType::Audio;

		auto *callInvite = mainWindow_->_callInvite;
		auto *guard = new QObject(callInvite);
		auto alive = alive_;
		auto sharedComplete = std::make_shared<CompleteFn>(std::move(complete));
		QObject::connect(callInvite, &OpenMeeting::CallInviteController::outgoingCallRinging, guard,
			[alive, guard, sharedComplete](const OpenMeeting::CallSession &cs) {
				if (!*sharedComplete) return;
				auto fn = std::move(*sharedComplete);
				guard->deleteLater();
				if (!alive->load(std::memory_order_acquire)) {
					fn(RequestOutcome::Failure(RequestStatusCode::ShuttingDown, "Application is shutting down."));
					return;
				}
				fn(RequestOutcome::Success({
					{"ok", true},
					{"callId", cs.callId.toStdString()},
					{"meetingId", cs.meetingId.toStdString()},
					{"calleeUserId", cs.calleeUserId.toStdString()},
					{"state", "OutgoingRinging"},
				}));
			});
		QObject::connect(callInvite, &OpenMeeting::CallInviteController::errorMessage, guard,
			[guard, sharedComplete](const QString &msg) {
				if (!*sharedComplete) return;
				auto fn = std::move(*sharedComplete);
				guard->deleteLater();
				fn(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, msg.toStdString()));
			});
		QObject::connect(callInvite, &OpenMeeting::CallInviteController::callEnded, guard,
			[guard, sharedComplete](const QString &callId, OpenMeeting::CallEndReason reason) {
				if (!*sharedComplete) return;
				auto fn = std::move(*sharedComplete);
				guard->deleteLater();
				fn(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState,
					"Call ended early (reason=" + std::to_string(static_cast<int>(reason)) + ", callId=" + callId.toStdString() + ")"));
			});
		QObject::connect(callInvite, &QObject::destroyed, guard, [guard, sharedComplete]() {
			if (*sharedComplete) {
				auto fn = std::move(*sharedComplete);
				fn(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "CallInviteController destroyed."));
			}
			guard->deleteLater();
		});
		if (!callInvite->startDirectCall(QString::fromStdString(calleeIdUtf8), mediaType)) {
			if (*sharedComplete) {
				auto fn = std::move(*sharedComplete);
				fn(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "startDirectCall rejected."));
			}
			guard->deleteLater();
		}
		return;
	}

	if (requestType == "StopScreenShare") {
		auto *coordinator = resolveCoordinator();
		if (!coordinator) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "No active meeting."));
			return;
		}
		coordinator->stopScreenShare();
		complete(RequestOutcome::Success({
			{"ok", true},
			{"state", ScreenShareStateName(coordinator->screenShareSnapshot().state)},
		}));
		return;
	}

	if (requestType == "SetLayoutMode") {
		auto *room = resolveRoomWindow();
		if (!room) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "No active meeting room window."));
			return;
		}
		std::string modeStr;
		if (HasJsonString(requestData, "mode", nullptr, modeStr)) {
			if (modeStr == "grid") {
				room->_viewMode = MeetingUI::VideoViewMode::Grid;
				room->_pinnedTrackKey.reset();
				room->_pinnedLocalTarget.reset();
				room->_pinnedRenderKey.clear();
			} else if (modeStr == "speaker") {
				room->_viewMode = MeetingUI::VideoViewMode::Speaker;
			} else {
				complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "mode must be 'grid' or 'speaker'."));
				return;
			}
		}
		int pageSize = 0;
		if (HasJsonInt(requestData, "pageSize", "page_size", pageSize)) {
			if (pageSize != 4 && pageSize != 9 && pageSize != 16 && pageSize != 25 && pageSize != 49) {
				complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Unsupported pageSize."));
				return;
			}
			room->_videoPageSize = static_cast<uint32_t>(pageSize);
		}
		std::string speakerStr;
		if (HasJsonString(requestData, "speakerLayout", "speaker_layout", speakerStr)) {
			const auto parsed = ParseSpeakerLayout(speakerStr);
			if (!parsed) {
				complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Invalid speakerLayout."));
				return;
			}
			room->_speakerLayout = *parsed;
		}
		bool speakingOnly = false;
		if (HasJsonBool(requestData, "speakingOnly", "speaking_only", speakingOnly)) {
			room->_speakingOnly = speakingOnly;
		}
		room->_videoPage = 0;
		room->saveVideoLayoutPreferences();
		room->scheduleViewportIntent(true);
		complete(RequestOutcome::Success({
			{"ok", true},
			{"mode", room->_viewMode == MeetingUI::VideoViewMode::Grid ? "grid" : "speaker"},
			{"pageSize", room->_videoPageSize},
			{"speakerLayout", SpeakerLayoutName(room->_speakerLayout)},
			{"page", room->_videoPage},
		}));
		return;
	}

	if (requestType == "SetViewportPage") {
		auto *room = resolveRoomWindow();
		if (!room) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "No active meeting room window."));
			return;
		}
		const uint32_t pageCount = std::max<uint32_t>(1u, room->_acceptedVideoPlan.page_count);
		int targetPage = static_cast<int>(room->_videoPage);
		int explicitPage = 0;
		int delta = 0;
		if (HasJsonInt(requestData, "page", nullptr, explicitPage)) {
			targetPage = explicitPage;
		} else if (HasJsonInt(requestData, "delta", nullptr, delta)) {
			targetPage += delta;
		} else {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Provide 'page' or 'delta'."));
			return;
		}
		targetPage = std::clamp(targetPage, 0, static_cast<int>(pageCount - 1));
		room->_videoPage = static_cast<uint32_t>(targetPage);
		room->scheduleViewportIntent(true);
		complete(RequestOutcome::Success({
			{"ok", true},
			{"page", room->_videoPage},
			{"pageCount", pageCount},
		}));
		return;
	}

	if (requestType == "GetMediaPlanSnapshot") {
		auto *room = resolveRoomWindow();
		if (!room) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "No active meeting room window."));
			return;
		}
		complete(RequestOutcome::Success(SerializeDemandPlan(room->_acceptedVideoPlan)));
		return;
	}

	if (requestType == "GetTrackRenderStats") {
		auto *room = resolveRoomWindow();
		auto *coordinator = resolveCoordinator();
		if (!room && !coordinator) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "No active meeting."));
			return;
		}
		nlohmann::json out{
			{"localAudioLevel", coordinator ? coordinator->localAudioLevel() : 0.0f},
		};
		if (room) {
			const auto diag = room->renderDiagnostics();
			out["render"] = {
				{"requestedBackend", livekit::render::RenderBackendName(diag.requested_backend).toStdString()},
				{"actualBackend", livekit::render::RenderBackendName(diag.actual_backend).toStdString()},
				{"gpuFailure", livekit::render::RenderGpuFailureName(diag.gpu_failure).toStdString()},
				{"fallbackReason", livekit::render::RenderFallbackReasonName(diag.fallback_reason).toStdString()},
				{"usingGpuBackend", room->_usingGpuBackend.load(std::memory_order_acquire)},
				{"abiVersion", diag.abi_version},
				{"moduleVersion", diag.module_version},
			};
		}
		if (telemetryHistory_) {
			const auto records = telemetryHistory_->CurrentRecords();
			if (!records.empty() && records.back()) {
				const auto &snap = records.back()->snapshot;
				out["telemetry"] = {
					{"remoteVideoBindings", snap.remote_video_bindings},
					{"remoteVideoFirstFrames", snap.remote_video_first_frames},
					{"remoteAudioBindings", snap.remote_audio_bindings},
					{"remoteAudioFirstFrames", snap.remote_audio_first_frames},
					{"renderBindings", snap.render_bindings},
					{"uniqueRenderSubmits", snap.unique_render_submits},
					{"renderSubmitFps", snap.render_submit_fps},
					{"lastSubscribeToFirstRenderMs", snap.last_subscribe_to_first_render_ms},
					{"lastConnectToFirstDecodedMs", snap.last_connect_to_first_decoded_ms},
					{"lastDecodedWidth", snap.last_decoded_width},
					{"lastDecodedHeight", snap.last_decoded_height},
				};
			}
		}
		complete(RequestOutcome::Success(std::move(out)));
		return;
	}

	if (requestType == "GetE2eeState") {
		auto *coordinator = resolveCoordinator();
		auto *room = resolveRoomWindow();
		const auto &sec = session.meetingSecurityPreferences();
		complete(RequestOutcome::Success({
			{"hasGlobalKey", session.hasMeetingEncryptionKey()},
			{"requiresEncryption", coordinator ? coordinator->requiresEncryption() : false},
			{"canRecoverKey", coordinator ? coordinator->canRecoverEncryptionKey() : false},
			{"hasRecoverButton", (room && room->_encryptionPanel) ? room->_encryptionPanel->recoverButtonVisible() : (coordinator ? coordinator->canRecoverEncryptionKey() : false)},
			{"policyStatus", (room && room->_encryptionPanel) ? room->_encryptionPanel->policyStatusText().toStdString() : std::string{}},
			{"mediaStatus", (room && room->_encryptionPanel) ? room->_encryptionPanel->mediaStatusText().toStdString() : std::string{}},
			{"securityPreferences", {
				{"quickMeetingsE2ee", sec.quickMeetingsE2ee},
				{"screenShareE2ee", sec.screenShareE2ee},
				{"meetingDetailsE2ee", sec.meetingDetailsE2ee},
				{"allMeetingsE2ee", sec.allMeetingsE2ee},
			}},
		}));
		return;
	}

	if (requestType == "SetE2eeKey") {
		std::string keyUtf8;
		if (!HasJsonString(requestData, "key", "e2eeKey", keyUtf8) || keyUtf8.empty()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Non-empty 'key' is required."));
			return;
		}
		std::vector<uint8_t> bytes(keyUtf8.begin(), keyUtf8.end());
		cohavora::automation::ScrubString(keyUtf8);
		session.setMeetingEncryptionKey(std::move(bytes));
		complete(RequestOutcome::Success({
			{"ok", true},
			{"hasGlobalKey", session.hasMeetingEncryptionKey()},
		}));
		return;
	}

	if (requestType == "RotateE2eeKey") {
		std::string keyUtf8;
		if (!HasJsonString(requestData, "key", "e2eeKey", keyUtf8) || keyUtf8.empty()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Non-empty 'key' is required."));
			return;
		}
		auto *coordinator = resolveCoordinator();
		if (!coordinator || !coordinator->canRecoverEncryptionKey()) {
			cohavora::automation::ScrubString(keyUtf8);
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Meeting coordinator cannot recover encryption key in the current state."));
			return;
		}
		std::vector<uint8_t> bytes(keyUtf8.begin(), keyUtf8.end());
		cohavora::automation::ScrubString(keyUtf8);
		auto secret = livekit::MeetingSecretHandle::Create(bytes);
		ScrubByteVector(bytes);
		if (!secret || !secret->available()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InternalError, "Failed to allocate MeetingSecretHandle."));
			return;
		}

		auto *guard = new QObject(coordinator);
		auto alive = alive_;
		auto sharedComplete = std::make_shared<CompleteFn>(std::move(complete));
		QObject::connect(coordinator, &OpenMeeting::MeetingCoordinator::encryptionKeyRecoveryFinished, guard,
			[this, alive, guard, sharedComplete](bool installed) {
				if (!*sharedComplete) {
					return;
				}
				auto fn = std::move(*sharedComplete);
				guard->deleteLater();
				if (!alive->load(std::memory_order_acquire)) {
					fn(RequestOutcome::Failure(RequestStatusCode::ShuttingDown, "Application is shutting down."));
					return;
				}
				if (!installed) {
					fn(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "E2EE key recovery failed."));
					return;
				}
				auto *room = resolveRoomWindow();
				fn(RequestOutcome::Success({
					{"ok", true},
					{"installed", true},
					{"policyStatus", (room && room->_encryptionPanel) ? room->_encryptionPanel->policyStatusText().toStdString() : std::string{}},
					{"mediaStatus", (room && room->_encryptionPanel) ? room->_encryptionPanel->mediaStatusText().toStdString() : std::string{}},
				}));
			});
		QObject::connect(coordinator, &QObject::destroyed, guard,
			[guard, sharedComplete]() {
				if (*sharedComplete) {
					auto fn = std::move(*sharedComplete);
					fn(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Meeting coordinator destroyed before key recovery finished."));
				}
				guard->deleteLater();
			});
		coordinator->recoverEncryptionKey(std::move(secret));
		return;
	}

	if (requestType == "GetMediaEffectsState") {
		auto &session = OpenMeeting::SessionManager::instance();
		const auto &prefs = session.mediaPreferences();
		auto *coordinator = resolveCoordinator();
		nlohmann::json result{
			{"ok", true},
			{"noiseSuppression", prefs.noiseSuppression},
			{"audioNoiseSuppressionMode", livekit::ToString(prefs.noiseSuppressionMode)},
			{"audioDenoisePluginId", prefs.audioDenoisePluginId.toStdString()},
			{"videoEffectConfigJson", prefs.videoEffectConfigJson.toStdString()},
		};
		if (coordinator) {
			result["liveVideoEffectConfigJson"] = coordinator->videoEffectConfigJson().toStdString();
			auto plugins = nlohmann::json::parse(coordinator->listMediaPluginsJson().toStdString(), nullptr, false);
			if (!plugins.is_discarded()) {
				result["plugins"] = std::move(plugins);
			}
			result["audioDiagnostics"] = coordinator->audioSourceDiagnosticsSummary().toStdString();
			auto videoDiag = nlohmann::json::parse(coordinator->videoEffectDiagnosticsJson().toStdString(), nullptr, false);
			if (!videoDiag.is_discarded()) {
				result["videoDiagnostics"] = std::move(videoDiag);
			}
		}
		complete(RequestOutcome::Success(std::move(result)));
		return;
	}

	if (requestType == "OpenVideoEffectsDialog") {
		auto *room = resolveRoomWindow();
		if (!room) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Active meeting room window is required."));
			return;
		}
		room->showVideoEffectsDialog();
		complete(RequestOutcome::Success({{"ok", true}}));
		return;
	}

	if (requestType == "CloseVideoEffectsDialog") {
		auto *room = resolveRoomWindow();
		if (room) {
			room->retireVideoEffectsDialog(false);
		}
		complete(RequestOutcome::Success({{"ok", true}}));
		return;
	}

	if (requestType == "SetMediaEffects") {
		auto &session = OpenMeeting::SessionManager::instance();
		auto *coordinator = resolveCoordinator();
		std::string modeStr;
		std::string denoisePid;
		const bool hasMode = HasJsonString(requestData, "audioNoiseSuppressionMode", "noise_suppression_mode", modeStr);
		const bool hasDenoisePid = HasJsonString(requestData, "audioDenoisePluginId", "audio_denoise_plugin_id", denoisePid);
			if (hasMode || hasDenoisePid) {
			const auto mode = hasMode
				? livekit::ParseNoiseSuppressionMode(modeStr)
				: session.mediaPreferences().noiseSuppressionMode;
			const QString pid = hasDenoisePid
				? QString::fromStdString(denoisePid)
				: session.mediaPreferences().audioDenoisePluginId;
			session.setAudioDenoiseSelection(mode, pid);
			if (coordinator) {
				coordinator->applyAudioDenoiseMode(mode, pid);
			}
		}
		std::string effectJson;
		if (HasJsonString(requestData, "videoEffectConfigJson", "video_effect_config_json", effectJson)) {
			const QString qJson = QString::fromStdString(effectJson);
			session.setVideoEffectConfigJson(qJson);
			if (coordinator) {
				QString err;
				if (!coordinator->setVideoEffectConfigJson(qJson, &err)) {
					complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, err.toStdString()));
					return;
				}
			}
		}
		std::string pluginId;
		if (HasJsonString(requestData, "pluginId", "plugin_id", pluginId) && !pluginId.empty()) {
			bool active = false;
			if (!HasJsonBool(requestData, "pluginActive", "plugin_active", active)) {
				complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Boolean 'pluginActive' is required with 'pluginId'."));
				return;
			}
			if (!coordinator) {
				complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Active meeting coordinator is required."));
				return;
			}
			QString err;
			if (!coordinator->setMediaPluginActive(QString::fromStdString(pluginId), active, &err)) {
				complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, err.toStdString()));
				return;
			}
		}
		complete(RequestOutcome::Success({{"ok", true}}));
		return;
	}

	if (requestType == "ImportChvpack") {
		auto *coordinator = resolveCoordinator();
		if (!coordinator) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Active meeting coordinator is required."));
			return;
		}
		std::string path;
		if (!HasJsonString(requestData, "path", "chvpackPath", path) || path.empty()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Non-empty 'path' is required."));
			return;
		}
		QString packId;
		QString err;
		if (!coordinator->importChvpack(QString::fromStdString(path), &packId, &err)) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, err.toStdString()));
			return;
		}
		complete(RequestOutcome::Success({{"ok", true}, {"packId", packId.toStdString()}}));
		return;
	}

	if (requestType == "SendDanmaku") {
		auto *coordinator = resolveCoordinator();
		if (!coordinator || coordinator->state() != OpenMeeting::MeetingState::InMeeting) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Active meeting is required."));
			return;
		}
		std::string text;
		if (!HasJsonString(requestData, "text", "message", text) || text.empty()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Non-empty 'text' is required."));
			return;
		}
		cohavora::danmaku::DanmakuSendInput input;
		input.text = text;
		std::string style;
		if (HasJsonString(requestData, "style", nullptr, style)) {
			if (style == "top" || style == "top_pinned") input.style = cohavora::danmaku::DanmakuStyle::TopPinned;
		}
		int colorIdx = 0;
		if (HasJsonInt(requestData, "colorIndex", "color_index", colorIdx)) {
			input.color_index = std::clamp(colorIdx, 0, 7);
		}
		std::string tier;
		if (HasJsonString(requestData, "sizeTier", "size_tier", tier)) {
			if (tier == "large") input.size_tier = cohavora::danmaku::DanmakuSizeTier::Large;
		}
		coordinator->sendDanmaku(input);
		complete(RequestOutcome::Success({{"ok", true}}));
		return;
	}

	if (requestType == "SetDanmakuPolicy") {
		auto *coordinator = resolveCoordinator();
		if (!coordinator || coordinator->state() != OpenMeeting::MeetingState::InMeeting) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Active meeting is required."));
			return;
		}
		bool enabled = coordinator->danmakuPolicyEnabled();
		bool hostOnly = coordinator->danmakuHostOnly();
		(void)HasJsonBool(requestData, "enabled", nullptr, enabled);
		(void)HasJsonBool(requestData, "hostOnly", "host_only", hostOnly);
		coordinator->setDanmakuPolicy(enabled, hostOnly);
		complete(RequestOutcome::Success({{"ok", true}, {"enabled", enabled}, {"hostOnly", hostOnly}}));
		return;
	}

	if (requestType == "SetDanmakuVisible") {
		bool visible = true;
		if (!HasJsonBool(requestData, "visible", "showDanmaku", visible)) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Boolean 'visible' is required."));
			return;
		}
		OpenMeeting::SessionManager::instance().setShowDanmaku(visible);
		if (auto *coordinator = resolveCoordinator()) {
			coordinator->setDanmakuLocalVisible(visible);
		}
		complete(RequestOutcome::Success({{"ok", true}, {"visible", visible}}));
		return;
	}

	if (requestType == "GetPollState") {
		auto *coordinator = resolveCoordinator();
		if (!coordinator) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Active meeting coordinator is required."));
			return;
		}
		nlohmann::json stateJson = nlohmann::json::parse(coordinator->latestPollStateJson().toStdString(), nullptr, false);
		if (stateJson.is_discarded()) {
			stateJson = nlohmann::json::object();
		}
		complete(RequestOutcome::Success({
			{"ok", true},
			{"revision", coordinator->latestPollStateRevision()},
			{"state", std::move(stateJson)},
		}));
		return;
	}

	if (requestType == "CreatePoll") {
		auto *coordinator = resolveCoordinator();
		if (!coordinator || coordinator->state() != OpenMeeting::MeetingState::InMeeting) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Active meeting is required."));
			return;
		}
		std::string specJson;
		if (requestData.contains("createSpec") && requestData["createSpec"].is_object()) {
			specJson = requestData["createSpec"].dump();
		} else if (requestData.contains("title") && requestData.contains("options")) {
			specJson = requestData.dump();
		} else {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Either 'createSpec' object or 'title'+'options' is required."));
			return;
		}
		coordinator->createPoll(QString::fromStdString(specJson));
		complete(RequestOutcome::Success({{"ok", true}}));
		return;
	}

	if (requestType == "CastPollVote") {
		auto *coordinator = resolveCoordinator();
		if (!coordinator || coordinator->state() != OpenMeeting::MeetingState::InMeeting) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Active meeting is required."));
			return;
		}
		std::string pollId;
		if (!HasJsonString(requestData, "pollId", "poll_id", pollId) || pollId.empty()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Non-empty 'pollId' is required."));
			return;
		}
		const auto *arr = requestData.contains("optionIndices") ? &requestData["optionIndices"]
			: (requestData.contains("option_indices") ? &requestData["option_indices"] : nullptr);
		if (!arr || !arr->is_array() || arr->empty()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Non-empty 'optionIndices' array is required."));
			return;
		}
		std::vector<std::int32_t> indices;
		for (const auto &el : *arr) {
			if (!el.is_number_integer()) {
				complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "'optionIndices' must contain integers."));
				return;
			}
			indices.push_back(el.get<std::int32_t>());
		}
		coordinator->castPollVote(QString::fromStdString(pollId), indices);
		complete(RequestOutcome::Success({{"ok", true}}));
		return;
	}

	if (requestType == "ManagePoll") {
		auto *coordinator = resolveCoordinator();
		if (!coordinator || coordinator->state() != OpenMeeting::MeetingState::InMeeting) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Active meeting is required."));
			return;
		}
		std::string pollId;
		std::string actionStr;
		if (!HasJsonString(requestData, "pollId", "poll_id", pollId) || pollId.empty() ||
			!HasJsonString(requestData, "action", nullptr, actionStr) || actionStr.empty()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "'pollId' and 'action' are required."));
			return;
		}
		cohavora::poll::PollManageAction action = cohavora::poll::PollManageAction::Close;
		if (actionStr == "close") action = cohavora::poll::PollManageAction::Close;
		else if (actionStr == "publish") action = cohavora::poll::PollManageAction::Publish;
		else if (actionStr == "unpublish") action = cohavora::poll::PollManageAction::Unpublish;
		else if (actionStr == "cancel") action = cohavora::poll::PollManageAction::Cancel;
		else if (actionStr == "archive") action = cohavora::poll::PollManageAction::Archive;
		else {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Unsupported poll manage action: " + actionStr));
			return;
		}
		coordinator->managePoll(QString::fromStdString(pollId), action);
		complete(RequestOutcome::Success({{"ok", true}}));
		return;
	}

	if (requestType == "ExportPollSnapshot") {
		auto *coordinator = resolveCoordinator();
		if (!coordinator) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestState, "Active meeting coordinator is required."));
			return;
		}
		std::string pollId;
		if (!HasJsonString(requestData, "pollId", "poll_id", pollId) || pollId.empty()) {
			complete(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Non-empty 'pollId' is required."));
			return;
		}
		std::string formatStr = "json";
		(void)HasJsonString(requestData, "format", nullptr, formatStr);
		const auto format = (formatStr == "csv")
			? cohavora::poll::PollExportFormat::Csv
			: cohavora::poll::PollExportFormat::Json;
		auto sharedComplete = std::make_shared<CompleteFn>(std::move(complete));
		auto alive = alive_;
		coordinator->exportPollSnapshot(QString::fromStdString(pollId), format,
			[alive, sharedComplete](std::optional<QString> exported) {
				if (!*sharedComplete) return;
				auto fn = std::move(*sharedComplete);
				if (!alive->load(std::memory_order_acquire)) {
					fn(RequestOutcome::Failure(RequestStatusCode::ShuttingDown, "Application is shutting down."));
					return;
				}
				if (!exported.has_value()) {
					fn(RequestOutcome::Failure(RequestStatusCode::InvalidRequestField, "Poll export failed or poll not found."));
					return;
				}
				fn(RequestOutcome::Success({{"ok", true}, {"content", exported->toStdString()}}));
			});
		return;
	}

	complete(RequestOutcome::Failure(
		RequestStatusCode::UnsupportedRequestType,
		"Unsupported requestType: " + std::string(requestType)));
}

} // namespace MeetingApp

#endif // COHAVORA_ENABLE_AUTOMATION_WS
