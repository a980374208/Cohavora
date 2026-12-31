// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/agent/meeting_tool_registry.h"
#include "src/core/meeting_coordinator.h"

#include <QtCore/QPointer>

#include <functional>
#include <utility>

namespace OpenMeeting::detail {

// Lives on the coordinator's Qt thread. One attachment owns the signal
// subscriptions, meeting data and consent; none survive replacement.
class AgentMeetingContextOwner final {
public:
	AgentMeetingContextOwner() = default;
	AgentMeetingContextOwner(const AgentMeetingContextOwner &) = delete;
	AgentMeetingContextOwner &operator=(const AgentMeetingContextOwner &) = delete;
	~AgentMeetingContextOwner() { disconnectMeeting(); }

	[[nodiscard]] MeetingCoordinator *meeting() const { return _meeting.data(); }
	[[nodiscard]] uint64_t attachment() const { return _attachment; }
	[[nodiscard]] bool active() const { return _meeting && _meeting->state() != MeetingState::Idle; }
	[[nodiscard]] bool encrypted() const { return active() && _meeting->requiresEncryption(); }
	[[nodiscard]] bool host() const {
		return _meeting && _meeting->state() == MeetingState::InMeeting && _meeting->isHost();
	}

	void bind(MeetingCoordinator *meeting, QObject *receiver,
			const std::function<void()> &ended, const std::function<void()> &changed) {
		++_attachment;
		disconnectMeeting();
		_meeting = meeting;
		clearData();
		if (!meeting) return;

		for (const auto &item : meeting->recentTranscripts()) record(item);
		// disconnect() cannot withdraw an already queued Qt delivery. destroyed()
		// must still close its own binding after Qt has cleared the QPointer.
		const auto current = [this, id = _attachment] { return _attachment == id; };
		const auto finish = [current, ended] { if (current()) ended(); };
		_connections.push_back(QObject::connect(meeting, &MeetingCoordinator::sessionStopping, receiver, finish));
		_connections.push_back(QObject::connect(meeting, &MeetingCoordinator::meetingLeft, receiver, finish));
		_connections.push_back(QObject::connect(meeting, &QObject::destroyed, receiver, finish));
		_connections.push_back(QObject::connect(meeting, &MeetingCoordinator::stateChanged, receiver,
			[current, changed] { if (current()) changed(); }));
		_connections.push_back(QObject::connect(meeting, &MeetingCoordinator::chatMessageReceived, receiver,
			[this, current](const QString &, const QString &sender, const QString &text, int64_t) {
				if (current() && _meeting) recordChat(sender, text, false);
			}));
		_connections.push_back(QObject::connect(meeting, &MeetingCoordinator::transcriptionReceived, receiver,
			[this, current](const MeetingTranscriptItem &item) {
				if (current() && _meeting) record(item);
			}));
	}

	void clearData() {
		authorize(false);
		_chat.clear();
		_transcripts.clear();
		_telemetry.clear();
	}
	void authorize(bool allow) {
		_authorized = allow && _meeting;
		_authorizedMeetingId = _authorized ? _meeting->currentMeetingId() : QString();
	}
	[[nodiscard]] bool authorized() const {
		return !encrypted() || (_authorized && _authorizedMeetingId == _meeting->currentMeetingId());
	}

	[[nodiscard]] SessionGenerationToken token(quint64 authGeneration) const {
		if (!active()) return {authGeneration, 0, 0};
		// The roster retains its generation even with no visible participants
		// and can advance before the reconnect lifecycle reports ready.
		return {authGeneration, _attachment, _meeting->nativeRoomGeneration()};
	}
	[[nodiscard]] bool current(const SessionGenerationToken &origin, quint64 authGeneration) const {
		return origin.authGeneration == authGeneration &&
			(!origin.coordinatorSession || origin == token(authGeneration));
	}
	[[nodiscard]] static bool meetingScope(AgentToolScope scope) {
		return scope == AgentToolScope::ActiveMeeting || scope == AgentToolScope::MeetingHost;
	}
	[[nodiscard]] bool permitsCall(const SessionGenerationToken &origin, const AgentToolDefinition &tool) const {
		return origin.coordinatorSession || (!meetingScope(tool.scope) && (!active() || !liveWrite(tool.name)));
	}
	// These tools are registered as client/account actions, but may also
	// inspect or change live media or invite a contact into a specific room.
	[[nodiscard]] static bool bindsMeeting(const AgentPendingToolAction &action) {
		return meetingScope(action.scope) || liveWrite(action.toolName) ||
			(action.toolName == QStringLiteral("get_media_effects_state") && action.generationToken.coordinatorSession);
	}
	[[nodiscard]] bool accepts(const AgentPendingToolAction &action, quint64 authGeneration) const {
		if (!bindsMeeting(action)) return action.generationToken.authGeneration == authGeneration;
		return action.generationToken == token(authGeneration) &&
			(!meetingScope(action.scope) || action.generationToken.coordinatorSession != 0);
	}

	[[nodiscard]] AgentMeetingContext overview() const {
		AgentMeetingContext ctx;
		if (!active()) return ctx;
		ctx.inMeeting = true;
		ctx.meetingId = _meeting->currentMeetingId();
		ctx.meetingName = _meeting->meetingDetail().meetingName;
		ctx.encryptedMeeting = _meeting->requiresEncryption();
		ctx.e2eeContextAuthorized = authorized();
		for (const auto &participant : _meeting->participants()) {
			if (!participant.isAgent) ++ctx.participantCount;
		}
		ctx.micMuted = _meeting->isLocalAudioMuted();
		ctx.cameraEnabled = _meeting->isLocalVideoEnabled();
		ctx.screenSharing = _meeting->screenShareSnapshot().state == livekit::ScreenShareState::Active;
		return ctx;
	}
	void project(AgentToolViewContext &ctx) const {
		ctx.meetingOverview = overview();
		ctx.meeting = meeting();
		ctx.recentChat = &_chat;
		ctx.recentTranscripts = &_transcripts;
		ctx.telemetrySnapshot = &_telemetry;
		ctx.canShareMeetingData = ctx.meetingOverview.inMeeting && ctx.meetingOverview.e2eeContextAuthorized;
	}

	void recordChat(const QString &sender, const QString &text, bool isLocal) {
		if (text.trimmed().isEmpty()) return;
		AgentMeetingChatEntry entry;
		entry.senderName = sender.trimmed().isEmpty() ? QStringLiteral("Participant") : sender.trimmed();
		entry.text = text;
		entry.isLocal = isLocal;
		entry.timestamp = QDateTime::currentDateTime();
		_chat.push_back(std::move(entry));
		if (_chat.size() > kMaxChatEntries) _chat.removeFirst();
	}
	void recordTranscript(AgentMeetingTranscriptEntry entry) {
		if (entry.text.trimmed().isEmpty()) return;
		if (entry.speakerName.trimmed().isEmpty()) {
			entry.speakerName = entry.speakerIdentity.trimmed().isEmpty()
				? QStringLiteral("Participant") : entry.speakerIdentity.trimmed();
		}
		if (entry.timestampMs <= 0) entry.timestampMs = QDateTime::currentMSecsSinceEpoch();
		if (!entry.segmentId.isEmpty()) {
			for (auto &prior : _transcripts) {
				if (prior.segmentId == entry.segmentId && prior.speakerIdentity == entry.speakerIdentity) {
					prior = std::move(entry);
					return;
				}
			}
		}
		_transcripts.push_back(std::move(entry));
		if (_transcripts.size() > kMaxTranscriptEntries) _transcripts.removeFirst();
	}
	[[nodiscard]] const QVector<AgentMeetingTranscriptEntry> &transcripts() const { return _transcripts; }
	void updateTelemetry(const QVariantMap &snapshot) { _telemetry = snapshot; }

private:
	static bool liveWrite(const QString &name) {
		return name == QStringLiteral("set_media_effects") || name == QStringLiteral("call_contact");
	}
	void record(const MeetingTranscriptItem &item) {
		AgentMeetingTranscriptEntry entry;
		entry.segmentId = item.segmentId;
		entry.speakerIdentity = item.speakerIdentity;
		entry.speakerName = item.speakerName;
		entry.text = item.text;
		entry.language = item.language;
		entry.timestampMs = item.timestampMs;
		entry.isFinal = item.isFinal;
		entry.isLocalSpeaker = item.isLocalSpeaker;
		entry.isAgentGenerated = item.isAgentGenerated;
		recordTranscript(std::move(entry));
	}
	void disconnectMeeting() {
		for (const auto &connection : std::as_const(_connections)) QObject::disconnect(connection);
		_connections.clear();
	}

	static constexpr int kMaxChatEntries = 50;
	static constexpr int kMaxTranscriptEntries = 100;
	QPointer<MeetingCoordinator> _meeting;
	QVector<QMetaObject::Connection> _connections;
	uint64_t _attachment = 0;
	bool _authorized = false;
	QString _authorizedMeetingId;
	QVector<AgentMeetingChatEntry> _chat;
	QVector<AgentMeetingTranscriptEntry> _transcripts;
	QVariantMap _telemetry;
};

} // namespace OpenMeeting::detail
