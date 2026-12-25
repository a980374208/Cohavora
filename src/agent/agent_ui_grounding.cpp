// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/agent/agent_ui_grounding.h"

#include "src/core/agent_core/ui_grounding_core.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QJsonDocument>

#include <nlohmann/json.hpp>

#include <array>

namespace OpenMeeting {
namespace {

using cohavora::agent_core::BuildClientPreferencesUiDetailsJson;
using cohavora::agent_core::BuildUiNavigationGuidePrompt;
using cohavora::agent_core::FormatPreferenceDisplayWithParam;
using cohavora::agent_core::UiGroundingPlatform;

QString uiTr(const char *source) {
	return QCoreApplication::translate("MeetingUI", source);
}

QString roomTr(const char *source) {
	return QCoreApplication::translate("MeetingRoomWindow", source);
}

QString tileTr(const char *source) {
	return QCoreApplication::translate("MeetingUI::MeetingRoomWindow", source);
}

QString wbTr(const char *source) {
	return QCoreApplication::translate("MeetingUI::WhiteboardPanel", source);
}

QString annoTr(const char *source) {
	return QCoreApplication::translate("MeetingUI::AnnotationOverlayWindow", source);
}

QString wbCanvasTr(const char *source) {
	return QCoreApplication::translate("MeetingUI::WhiteboardCanvas", source);
}

std::string buildDesktopLabelsJson(bool includeNavigationLabels) {
	nlohmann::json labels = nlohmann::json::object();
	const auto putUi = [&](const char *key) {
		labels[key] = uiTr(key).toUtf8().toStdString();
	};
	const auto putPrefixed = [&](const char *key, const QString &val) {
		labels[key] = val.toUtf8().toStdString();
	};

	// Preference choice & path labels used by both uiDetails and navigation guide
	static constexpr const char *const kPreferenceUiKeys[] = {
		"Enabled", "Disabled", "Auto",
		"System", "Light", "Dark", "Teal",
		"Follow system",
		"Auto (default)", "Always show", "Show on hover",
		"Mirror only my preview", "Mirror for all participants",
		"Auto (follow layout)", "Match up (prefer clarity)",
		"Match down (save bandwidth)", "Nearest resolution",
		"Auto (prefer hardware)", "Software",
		"Auto (prefer hardware H.264)",
		"Auto (prefer hardware H.264 / VP9)",
		"Auto (up to 2K)", "720p", "1080p", "1440p (2K)", "2160p (4K)", "Native (up to 4K)",
		"Smart (Minimize on Shared Monitor)", "Always Minimize & Float Controls", "Keep Main Window",
		"Thumbnail Strip", "Active Speaker Only", "Hidden",
		"Settings", "General", "Video", "Audio", "Security", "Copilot", "About",
		"Theme", "Language", "Participant names in meetings",
		"Appearance & Language", "Background effects", "Panel Opacity",
		"Enable dynamic background effects in meetings",
		"Simple", "Nebula", "Tide", "Aurora", "Orbit", "Bokeh", "Contours", "Custom",
		"Enable camera on joining", "Enable microphone on joining", "Use computer audio when joining",
		"Quit when the main window is closed", "Show the active speaker",
		"Show live captions", "Continuously collect WebRTC stats every second",
		"Stay in the meeting when the screen is locked",
		"Screen Sharing Display", "Display Mode",
		"Exclude Cohavora windows from shared screen",
		"Show colored border around shared screen or window",
		"Auto-collapse floating toolbar when idle",
		"Show floating video window while main window is minimized",
		"Floating Video View",
		"Publishing codec", "Video encoder", "Camera codec", "Screen share codec",
		"Screen share resolution", "Screen share frame rate",
		"Receive quality & Mirror", "Simulcast resolution matching", "Mirror Video",
		"Camera", "Camera & Preview", "HD Camera Quality",
		"Hold Space to temporarily unmute",
		"Noise Reduction and Audio Enhancement",
		"Noise Suppression Mode",
		"Standard (WebRTC APM High)",
		"AI Enhanced (Plugin first, WebRTC VeryHigh fallback)",
		"Echo cancellation (AEC)", "Noise suppression (ANS)", "Automatic gain control (AGC)",
		"End-to-end encryption (E2EE)",
		"Encrypt quick meetings", "Encrypt screen sharing",
		"Encrypt meetings joined from meeting details", "Encrypt all meetings",
		"Save encrypted meeting history locally",
		"Models & Chat", "Display Name", "Temperature", "Max Context Messages",
		"Input & Output Devices", "Speaker", "Microphone",
		"In-Meeting", "Show Danmaku", "Hide Danmaku",
	};
	for (const char *key : kPreferenceUiKeys) {
		putUi(key);
	}
	putPrefixed("fx.simple", uiTr("Simple"));
	putPrefixed("fx.nebula", uiTr("Nebula"));
	putPrefixed("fx.tide", uiTr("Tide"));
	putPrefixed("fx.aurora", uiTr("Aurora"));
	putPrefixed("fx.orbit", uiTr("Orbit"));
	putPrefixed("fx.bokeh", uiTr("Bokeh"));
	putPrefixed("fx.contours", uiTr("Contours"));
	putPrefixed("fx.custom", uiTr("Custom"));

	if (includeNavigationLabels) {
		static constexpr const char *const kNavigationUiKeys[] = {
			"Personal Profile...", "Signed-in Devices...", "Telemetry reports on this device",
			"Switch Account / Sign In", "Sign Out",
			"Meetings", "Contacts", "Schedule Meeting", "Share Screen", "All Meetings", "Meeting Details",
			"Return to Meeting", "Manage Devices", "Meeting Password", "Recurrence",
			"Chat History", "Transcript & Minutes", "Live Transcript", "Structured Minutes",
			"AI Copilot", "Account menu", "Start Instant Meeting", "Join",
			"Invitees", "Select Contacts...", "End-to-end encryption (E2EE) for this meeting",
			"Default Join Preferences", "Upcoming Meetings", "Refresh", "Join Presets", "More Settings",
			"Account", "Employee No.", "Department", "Job Title",
			"Nickname", "Email", "Phone", "Bio",
			"Personal Profile", "Edit Personal Profile", "Save Changes",
			"Account Security", "Change Login Password",
			"My Employee No. & Organization History (Only Visible to You)",
			"Add External Contact...", "New Contact Group...", "Refresh Contacts",
			"Org Tree", "Starred", "My Contacts", "Rename Group...", "Delete Group", "Blocked",
			"Remark", "Voice Call", "Video Call", "Add Contact", "Unblock",
			"☆ Star", "Assign to Group", "Block Contact", "Unblock Contact", "Remove from Contacts",
			"Search", "More actions", "Requests", "Add External Contact", "Send Request",
			"Contact Requests", "Accept", "Decline", "Lead", "Own dept only",
			"Join Meeting", "Meeting ID", "Meeting Password (Optional)",
			"Require end-to-end encryption for this session",
			"Encryption / Security Settings", "Advanced LiveKit Connection",
			"Model Name", "Reasoning Effort", "Refresh Available Models", "Configure Endpoint & API Key...",
			"New Chat", "Clear Conversation", "Export Conversation (.md)", "Copilot Settings...",
			"+ New Chat", "Rename...", "Delete", "Export .md",
			"New chat", "Open Copilot settings", "Expand panel width", "Restore default panel width",
			"Conversation History", "Attach image...", "Dictation", "Allow",
			"Interactive (Agent tools)", "Ask (Read-only Q&A)",
			"Manual permissions (confirm actions)", "Confirm all tools (strict)",
			"Allow schedule & contacts reading in this chat",
			"Search settings...", "Preferences", "Advanced & Integrations",
			"Import Theme...", "Share Code...", "Local Wallpaper...", "Clear Custom",
			"Meeting Display & Window", "Beauty", "Beauty & Video Effects",
			"Beauty & Video Effects...", "Background", "Beauty & Reshape", "Effect Plugins",
			"Advanced Settings", "AI Audio Denoise",
			"Test Speaker",
			"Cohavora Sign In", "Account Sign-In", "Create Account", "Guest Access",
			"Continue", "Remember sign-in", "Sign in automatically", "Server Settings",
			"Meeting service:", "Registration service:", "Allow insecure HTTP (debug)",
			"Upcoming and Active", "My Past Meetings", "View Details",
			"Server URL", "Custom LiveKit Token", "Switch Profile", "Conversations",
			"Pointer repel", "Apply Wallpaper", "Save installation package",
			"Start Local Recording", "Act as Room Agent (Broadcast Captions)",
			"Translation Target", "Translation & Copilot Settings...",
		};
		for (const char *key : kNavigationUiKeys) {
			putUi(key);
		}
		putPrefixed("Open Transcript & Minutes", uiTr("Open Transcript && Minutes").replace(QStringLiteral("&&"), QStringLiteral("&")));
		static constexpr const char *const kMoreNavigationUiKeys[] = {
			"Test Microphone", "Audio Behavior",
			"Encryption key", "Save key", "Clear key",
			"Active Profile", "Protocol Dialect", "Base URL / Endpoint",
			"API Key / Bearer Token", "Save Key", "Clear Key", "Test Connection",
			"Persist encrypted API key on this device (DPAPI / Keyring)",
			"Refresh Models", "Save Copilot chat history locally per account", "Clear Saved History",
			"System Prompt", "Connect Timeout", "Idle Timeout",
			"Speech Endpoint URL (HTTP / WSS)", "Speech API Key", "Recognition Protocol",
			"Speech Model", "Auto-Send Pause", "VAD Threshold", "VAD Silence Split",
			"Target Language", "Translation Profile", "Translation Model Override",
			"Translation Prompt", "Max Concurrent Streaming Connections", "Idle Stream Release",
			"Advanced Acoustic & Recognition", "Advanced Translation & Streaming",
			"Speech & Dictation (ASR)", "Live Translation & Agent",
			"Connection & Model", "Advanced Runtime & Privacy", "Custom Headers",
			"Speech Source", "Recognition Language", "Recognition Prompt",
			"Enable local meeting transcription/translation on join",
			"Working Mode", "Caption Style",
			"Reuse existing room Agent captions instead of running local API",
			"Include my own microphone speech in local translation",
			"Translate captions to target language (uses Copilot model)",
			"Check for Updates", "Download Update", "Start Installer", "Cancel", "Diagnostic Logs...",
			"Meeting Telemetry · Live", "Full Metrics, Export & History...", "Reports",
			"Hands raised", "Agent Offline", "Local Translating", "Agent Online",
			"Console", "Simulate", "Simulate Scenario",
			"Mute", "Unmute", "Enable Speaker", "Start Video", "Stop Video",
			"Stop Sharing", "Select a Source to Share", "Screen", "Window",
			"Share quality", "Share system audio", "Pause", "Resume",
			"New Share", "End Share", "Send Danmaku", "Polls",
		};
		for (const char *key : kMoreNavigationUiKeys) {
			putUi(key);
		}
		static constexpr const char *const kRoomActionKeys[] = {
			"Annotate", "Shared audio", "Invite", "Copy Meeting ID Invitation",
			"Invite Contacts...", "More", "Raise Hand", "Lower Hand",
			"Keypad (DTMF)...", "Local Recording", "Participants", "Chat",
			"Send to:", "Everyone", "Recall", "Search", "Export",
			"Whiteboard", "End Meeting", "Leave Only", "End for Everyone", "Leave Meeting",
			"Mute Participant", "Request Unmute", "Turn Off Participant Video", "Request Camera On",
			"Transfer Host", "Remove from Meeting",
			"Mute Myself", "Enable Microphone", "Turn Off Camera", "Turn On Camera",
			"Draw on shared screen", "Undo my annotation", "Clear my annotations",
		};
		for (const char *key : kRoomActionKeys) {
			putUi(key);
		}
		static constexpr const char *const kMoreRoomActionKeys[] = {
			"Mute All", "Lower All Hands",
		};
		for (const char *key : kMoreRoomActionKeys) {
			putUi(key);
		}

		putPrefixed("room:Right member list", roomTr("Right member list"));
		putPrefixed("room:Top member list", roomTr("Top member list"));
		putPrefixed("room:Upper L", roomTr("Upper L"));
		putPrefixed("room:Lower L", roomTr("Lower L"));
		putPrefixed("room:Floating list", roomTr("Floating list"));
		putPrefixed("room:%1 per screen", roomTr("%1 per screen"));
		putPrefixed("room:Layout", roomTr("Layout"));
		putPrefixed("room:Gallery", roomTr("Gallery"));
		putPrefixed("room:Speaker layouts", roomTr("Speaker layouts"));
		putPrefixed("room:Show only speaking people in the member list",
			roomTr("Show only speaking people in the member list"));
		putPrefixed("room:Video pages", roomTr("Video pages"));
		putPrefixed("room:Previous video page", roomTr("Previous video page"));
		putPrefixed("room:Next video page", roomTr("Next video page"));
		putPrefixed("room:Jump to page", roomTr("Jump to page"));
		putPrefixed("room:Stop Control", roomTr("Stop Control"));
		putPrefixed("anno:Draw", annoTr("Draw"));
		putPrefixed("anno:Desktop mode", annoTr("Desktop mode"));
		putPrefixed("wb:Undo", wbTr("Undo"));
		putPrefixed("wb:Redo", wbTr("Redo"));
		putPrefixed("wbcanvas:Apply text", wbCanvasTr("Apply text"));

		putPrefixed("wb:Pen", wbTr("Pen"));
		putPrefixed("wb:Highlighter", wbTr("Highlighter"));
		putPrefixed("wb:Line", wbTr("Line"));
		putPrefixed("wb:Rectangle", wbTr("Rectangle"));
		putPrefixed("wb:Ellipse", wbTr("Ellipse"));
		putPrefixed("wb:Arrow", wbTr("Arrow"));
		putPrefixed("wb:Text", wbTr("Text"));
		putPrefixed("wb:Eraser", wbTr("Eraser"));
		putPrefixed("wb:Laser", wbTr("Laser"));
		putPrefixed("wb:Pan", wbTr("Pan"));
		putPrefixed("wb:Add page", wbTr("Add page"));
		putPrefixed("wb:Import image", wbTr("Import image"));
		putPrefixed("wb:Fit page", wbTr("Fit page"));
		putPrefixed("wb:Export PNG", wbTr("Export PNG"));
		putPrefixed("wb:Clear page", wbTr("Clear page"));
		putPrefixed("wb:Lock board", wbTr("Lock board"));
		putPrefixed("wb:Participants can draw", wbTr("Participants can draw"));
		putPrefixed("wb:Local whiteboard", wbTr("Local whiteboard"));
		putPrefixed("wb:Collaborative whiteboard", wbTr("Collaborative whiteboard"));

		putPrefixed("tile:Lock this view", tileTr("Lock this view"));
		putPrefixed("tile:Unlock this view", tileTr("Unlock this view"));
		putPrefixed("tile:Stop receiving all other video", tileTr("Stop receiving all other video"));
		putPrefixed("tile:Resume receiving other video", tileTr("Resume receiving other video"));
		putPrefixed("tile:Open in separate window", tileTr("Open in separate window"));
		putPrefixed("tile:Remote control", tileTr("Remote control"));
		putPrefixed("tile:End remote control", tileTr("End remote control"));
		putPrefixed("tile:For my layout", tileTr("For my layout"));
	}

	return labels.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

QString lookupPreferenceChoice(const char *key, const QString &rawParam) {
	nlohmann::json payload;
	payload[key] = rawParam.toUtf8().toStdString();
	const std::string detailsJson = BuildClientPreferencesUiDetailsJson(
		UiGroundingPlatform::Desktop,
		payload.dump(),
		buildDesktopLabelsJson(false));
	const QJsonObject details = QJsonDocument::fromJson(QByteArray::fromStdString(detailsJson)).object();
	const QString label = details.value(QLatin1String(key)).toObject()
		.value(QStringLiteral("currentLabel")).toString();
	return label.isEmpty() ? rawParam.trimmed() : label;
}

} // namespace

QString localizedBooleanSettingLabel(bool enabled) {
	return uiTr(enabled ? "Enabled" : "Disabled");
}

QString localizedThemeLabel(const QString &themeId) {
	return lookupPreferenceChoice("theme", themeId);
}

QString localizedVisualEffectModeLabel(const QString &modeId) {
	return lookupPreferenceChoice("visualEffectMode", modeId);
}

QString localizedNoiseSuppressionModeLabel(const QString &modeId) {
	return lookupPreferenceChoice("audioNoiseSuppressionMode", modeId);
}

QString localizedLanguageLabel(const QString &langId) {
	return lookupPreferenceChoice("language", langId);
}

QString localizedParticipantNameDisplayLabel(const QString &mode) {
	return lookupPreferenceChoice("participantNameDisplay", mode);
}

QString localizedMirrorModeLabel(const QString &mode) {
	return lookupPreferenceChoice("mirrorMode", mode);
}

QString localizedReceiveResolutionMatchLabel(const QString &mode) {
	return lookupPreferenceChoice("receiveResolutionMatch", mode);
}

QString localizedVideoEncoderLabel(const QString &encoderPref) {
	return lookupPreferenceChoice("videoEncoderPreference", encoderPref);
}

QString localizedVideoCodecLabel(const QString &codec) {
	return lookupPreferenceChoice("cameraVideoCodec", codec);
}

QString localizedScreenShareVideoCodecLabel(const QString &codec) {
	return lookupPreferenceChoice("screenShareVideoCodec", codec);
}

QString localizedScreenShareResolutionLabel(const QString &resPreset) {
	return lookupPreferenceChoice("screenShareResolution", resPreset);
}

QString localizedScreenSharePresentationModeLabel(const QString &mode) {
	return lookupPreferenceChoice("screenSharePresentationMode", mode);
}

QString localizedScreenShareFloatingVideoModeLabel(const QString &mode) {
	return lookupPreferenceChoice("screenShareFloatingVideoMode", mode);
}

QString formatPreferenceDisplayWithParam(
		const QString &displayLabel,
		const QString &rawParam) {
	return QString::fromStdString(FormatPreferenceDisplayWithParam(
		displayLabel.toUtf8().toStdString(),
		rawParam.toUtf8().toStdString()));
}

QJsonObject buildClientPreferencesUiDetails(const QJsonObject &rawPrefsPayload) {
	const QByteArray rawJson = QJsonDocument(rawPrefsPayload).toJson(QJsonDocument::Compact);
	const std::string detailsJson = BuildClientPreferencesUiDetailsJson(
		UiGroundingPlatform::Desktop,
		std::string_view(rawJson.constData(), static_cast<size_t>(rawJson.size())),
		buildDesktopLabelsJson(false));
	return QJsonDocument::fromJson(QByteArray::fromStdString(detailsJson)).object();
}

QString buildClientUiNavigationGuidePrompt() {
	const bool showConsole =
#if COHAVORA_SHOW_CONSOLE_BUTTON
		true;
#else
		false;
#endif
	const std::string prompt = BuildUiNavigationGuidePrompt(
		UiGroundingPlatform::Desktop,
		buildDesktopLabelsJson(true),
		showConsole);
	return QString::fromStdString(prompt);
}

} // namespace OpenMeeting
