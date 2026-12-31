// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/agent/agent_types.h"
#include "src/core/agent_core/followup_engine.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QStringList>

#include <algorithm>
#include <string>
#include <utility>

namespace OpenMeeting::detail {

// The coordinator owns the conversation and its turn counter. Keep only references
// to those live containers, never a cached message or a second copy of the chips.
class AgentFollowupSession final {
public:
	AgentFollowupSession(const QString &sessionId, const uint64_t &turn,
			QVector<AgentChatMessage> &messages, const QVector<AgentPendingToolAction> &pendingActions)
		: _sessionId(sessionId), _turn(turn), _messages(messages), _pendingActions(pendingActions) {}

	void recordToolResult(const QString &tool, const std::string &arguments, const QString &result) {
		_engine.RecordToolResult(_turn, tool.toStdString(), arguments, result.toStdString());
	}

	[[nodiscard]] QVector<AgentFollowupSuggestion> generate(
		int assistantMessageIndex, cohavora::agent_core::FollowupParseResult followups,
		const cohavora::agent_core::MeetingToolFilter &filter);

	enum class Click { Accepted, Stale, Denied };

	[[nodiscard]] Click recordClick(const AgentFollowupSuggestion &suggestion,
			const cohavora::agent_core::MeetingToolFilter &filter) {
		if (suggestion.prompt.trimmed().isEmpty()) return Click::Stale;
		const auto message = std::find_if(_messages.cbegin(), _messages.cend(), [&](const auto &item) {
			return item.id == suggestion.assistantMessageId;
		});
		if (message == _messages.cend() || !message->followups.contains(suggestion)) return Click::Stale;

		cohavora::agent_core::FollowupClickValidationRequest req;
		req.item_stamp.session_id = suggestion.sessionId.toStdString();
		req.item_stamp.assistant_message_id = suggestion.assistantMessageId.toStdString();
		req.item_stamp.turn_generation = suggestion.turnGen;
		req.item_stamp.meeting_generation = suggestion.meetingGen;
		req.item_stamp.auth_generation = suggestion.authGen;
		req.target_tool_id = suggestion.targetToolId.toStdString();
		req.required_args_json = suggestion.requiredArgsJson.toStdString();
		req.context_source = suggestion.contextSource.toStdString();
		req.canonical_intent = suggestion.intent.toStdString();
		req.effect = static_cast<cohavora::agent_core::FollowupEffect>(static_cast<int>(suggestion.effect));
		req.current_stamp = stamp(message->id);
		if (req.item_stamp != req.current_stamp) return Click::Stale;
		if (!_engine.ValidateClick(req, filter)) return Click::Denied;
		if (!suggestion.id.isEmpty()) {
			_engine.RecordInteraction(
				suggestion.id.toStdString(), cohavora::agent_core::FollowupInteractionEvent::Clicked);
		}
		return Click::Accepted;
	}

	// Retire facts before cancellation can synchronously call back into the coordinator.
	void replaceMeeting() {
		++_meetingGeneration;
		_engine.ClearSession();
	}

	[[nodiscard]] QStringList authorizationChanged() {
		++_authGeneration;
		return clearSuggestions();
	}

	[[nodiscard]] QStringList accountChanged() {
		_engine.ClearSession();
		return authorizationChanged();
	}

	void resetSession() {
		_engine.ClearSession();
		clearSuggestions();
	}

	QStringList clearSuggestions() {
		QStringList changed;
		for (int i = _messages.size() - 1; i >= 0; --i) {
			if (_messages.at(i).followups.isEmpty()) continue;
			_messages[i].followups.clear();
			changed.push_back(_messages.at(i).id);
		}
		return changed;
	}

private:
	[[nodiscard]] cohavora::agent_core::FollowupGenerationStamp stamp(const QString &messageId) const {
		return {_sessionId.toStdString(), messageId.toStdString(), _turn, _meetingGeneration, _authGeneration};
	}

	static std::pair<QString, QString> localizeFollowupTemplate(const QString &templateId, const QString &arg);

	const QString &_sessionId;
	const uint64_t &_turn;
	QVector<AgentChatMessage> &_messages;
	const QVector<AgentPendingToolAction> &_pendingActions;
	uint64_t _meetingGeneration = 1;
	uint64_t _authGeneration = 1;
	cohavora::agent_core::FollowupEngine _engine;
};

inline QVector<AgentFollowupSuggestion> AgentFollowupSession::generate(
		int assistantMessageIndex, cohavora::agent_core::FollowupParseResult followups,
		const cohavora::agent_core::MeetingToolFilter &filter) {
	if (assistantMessageIndex < 0 || assistantMessageIndex >= _messages.size()) {
		return {};
	}
	const auto &msg = _messages.at(assistantMessageIndex);
	if (msg.role != AgentChatMessage::Role::Assistant ||
		msg.status != AgentChatMessage::Status::Complete ||
		msg.content.trimmed().isEmpty()) {
		return {};
	}

	QString lastUserPrompt;
	for (int i = assistantMessageIndex; i >= 0; --i) {
		if (_messages.at(i).role == AgentChatMessage::Role::User) {
			lastUserPrompt = _messages.at(i).content.trimmed();
			break;
		}
	}

	bool hasPending = false;
	for (const auto &pa : _pendingActions) {
		if (pa.status == AgentPendingActionStatus::Pending) {
			hasPending = true;
			break;
		}
	}

	cohavora::agent_core::FollowupEvaluateRequest evalReq;
	evalReq.user_prompt = lastUserPrompt.toStdString();
	evalReq.assistant_content = msg.content.toStdString();
	evalReq.has_pending_confirmation = hasPending;
	evalReq.model_parse = std::move(followups);
	evalReq.stamp = stamp(msg.id);

	const auto evaluated = _engine.Evaluate(evalReq, filter);
	QVector<AgentFollowupSuggestion> out;
	out.reserve(static_cast<int>(evaluated.size()));
	for (const auto &d : evaluated) {
		QString label = QString::fromUtf8(d.label.data(), static_cast<int>(d.label.size()));
		QString prompt = QString::fromUtf8(d.prompt.data(), static_cast<int>(d.prompt.size()));
		if (d.origin == cohavora::agent_core::FollowupOrigin::RuleTemplate) {
			const auto loc = localizeFollowupTemplate(
				QString::fromUtf8(d.template_id.data(), static_cast<int>(d.template_id.size())),
				QString::fromUtf8(d.template_arg.data(), static_cast<int>(d.template_arg.size())));
			label = loc.first;
			prompt = loc.second;
		}
		if (label.trimmed().isEmpty() || prompt.trimmed().isEmpty()) {
			continue;
		}
		AgentFollowupSuggestion sug;
		sug.label = label.trimmed();
		sug.prompt = prompt;
		sug.id = QString::fromUtf8(d.id.data(), static_cast<int>(d.id.size()));
		sug.intent = QString::fromUtf8(d.canonical_intent.data(), static_cast<int>(d.canonical_intent.size()));
		sug.category = static_cast<int>(d.category);
		sug.submitMode = static_cast<AgentFollowupSubmitMode>(static_cast<int>(d.submit_mode));
		sug.effect = static_cast<AgentFollowupEffect>(static_cast<int>(d.effect));
		sug.primary = d.primary;
		sug.targetToolId = QString::fromUtf8(d.target_tool_id.data(), static_cast<int>(d.target_tool_id.size()));
		sug.requiredArgsJson = QString::fromUtf8(d.required_args_json.data(), static_cast<int>(d.required_args_json.size()));
		sug.contextSource = QString::fromUtf8(d.context_source.data(), static_cast<int>(d.context_source.size()));
		sug.sessionId = QString::fromUtf8(d.stamp.session_id.data(), static_cast<int>(d.stamp.session_id.size()));
		sug.assistantMessageId = QString::fromUtf8(d.stamp.assistant_message_id.data(), static_cast<int>(d.stamp.assistant_message_id.size()));
		sug.turnGen = d.stamp.turn_generation;
		sug.meetingGen = d.stamp.meeting_generation;
		sug.authGen = d.stamp.auth_generation;
		out.push_back(std::move(sug));
	}
	return out;
}

inline std::pair<QString, QString> AgentFollowupSession::localizeFollowupTemplate(const QString &templateId, const QString &arg) {
	if (templateId == QStringLiteral("tpl_continue_confirm")) {
		return {
			QCoreApplication::translate("MeetingUI", "Confirm & continue"),
			QCoreApplication::translate("MeetingUI", "Yes, please proceed with the action.")
		};
	}
	if (templateId == QStringLiteral("tpl_continue_modify_details")) {
		return {
			QCoreApplication::translate("MeetingUI", "Modify details"),
			QCoreApplication::translate("MeetingUI", "Please adjust the details before proceeding: ")
		};
	}
	if (templateId == QStringLiteral("tpl_recover_retry_tool")) {
		return {
			QCoreApplication::translate("MeetingUI", "Retry query"),
			QCoreApplication::translate("MeetingUI", "Please retry the previous query.")
		};
	}
	if (templateId == QStringLiteral("tpl_recover_e2ee_help")) {
		return {
			QCoreApplication::translate("MeetingUI", "How to authorize E2EE"),
			QCoreApplication::translate("MeetingUI", "Explain how to authorize AI context sharing in an encrypted meeting.")
		};
	}
	if (templateId == QStringLiteral("tpl_recover_load_more_schedule")) {
		return {
			QCoreApplication::translate("MeetingUI", "Show more meetings"),
			QCoreApplication::translate("MeetingUI", "List more of my upcoming scheduled meetings.")
		};
	}
	if (templateId == QStringLiteral("tpl_schedule_view_conflicts")) {
		return {
			QCoreApplication::translate("MeetingUI", "Inspect conflicts"),
			arg.isEmpty()
				? QCoreApplication::translate("MeetingUI", "Show details of the conflicting meetings in my schedule.")
				: QCoreApplication::translate("MeetingUI", "Show details of the %1 conflicting meeting overlap(s) in my schedule.").arg(arg)
		};
	}
	if (templateId == QStringLiteral("tpl_schedule_find_free_slot")) {
		return {
			QCoreApplication::translate("MeetingUI", "Find free slots"),
			QCoreApplication::translate("MeetingUI", "Find available free time slots in my schedule.")
		};
	}
	if (templateId == QStringLiteral("tpl_schedule_draft_reschedule")) {
		return {
			QCoreApplication::translate("MeetingUI", "Draft reschedule notice"),
			QCoreApplication::translate("MeetingUI", "Draft a reschedule notice for the conflicting meeting, proposing to move it to: ")
		};
	}
	if (templateId == QStringLiteral("tpl_schedule_book_meeting")) {
		return {
			QCoreApplication::translate("MeetingUI", "Schedule a meeting"),
			QCoreApplication::translate("MeetingUI", "Schedule a new meeting titled: ")
		};
	}
	if (templateId == QStringLiteral("tpl_schedule_view_week")) {
		return {
			QCoreApplication::translate("MeetingUI", "View week schedule"),
			QCoreApplication::translate("MeetingUI", "List all my scheduled meetings for this week.")
		};
	}
	if (templateId == QStringLiteral("tpl_schedule_check_after_tomorrow")) {
		return {
			QCoreApplication::translate("MeetingUI", "Check next few days"),
			QCoreApplication::translate("MeetingUI", "Check my scheduled meetings for the next three days.")
		};
	}
	if (templateId == QStringLiteral("tpl_schedule_summarize_priorities")) {
		return {
			QCoreApplication::translate("MeetingUI", "Summarize schedule priorities"),
			QCoreApplication::translate("MeetingUI", "Summarize the key priorities and preparation needed for my upcoming meetings.")
		};
	}
	if (templateId == QStringLiteral("tpl_net_mitigate_loss")) {
		return {
			QCoreApplication::translate("MeetingUI", "How to reduce packet loss"),
			QCoreApplication::translate("MeetingUI", "Based on the current telemetry, what concrete steps can I take to reduce packet loss and video stutter?")
		};
	}
	if (templateId == QStringLiteral("tpl_net_check_av_settings")) {
		return {
			QCoreApplication::translate("MeetingUI", "Check A/V settings"),
			QCoreApplication::translate("MeetingUI", "Show my current audio/video and encoder settings.")
		};
	}
	if (templateId == QStringLiteral("tpl_net_recheck_telemetry")) {
		return {
			QCoreApplication::translate("MeetingUI", "Recheck network"),
			QCoreApplication::translate("MeetingUI", "Recheck current audio/video telemetry and network quality.")
		};
	}
	if (templateId == QStringLiteral("tpl_net_check_participants_media")) {
		return {
			QCoreApplication::translate("MeetingUI", "Check participants media"),
			QCoreApplication::translate("MeetingUI", "List current meeting participants and their audio/video status.")
		};
	}
	if (templateId == QStringLiteral("tpl_net_explain_metrics")) {
		return {
			QCoreApplication::translate("MeetingUI", "Explain metrics"),
			QCoreApplication::translate("MeetingUI", "Explain what the current RTT, jitter, and bitrate metrics mean for call quality.")
		};
	}
	if (templateId == QStringLiteral("tpl_transcript_extract_actions")) {
		return {
			QCoreApplication::translate("MeetingUI", "Extract action items"),
			QCoreApplication::translate("MeetingUI", "Extract the key decisions and action items from the spoken meeting transcripts.")
		};
	}
	if (templateId == QStringLiteral("tpl_transcript_group_by_owner")) {
		return {
			QCoreApplication::translate("MeetingUI", "Group tasks by owner"),
			QCoreApplication::translate("MeetingUI", "Organize the tasks discussed in the spoken transcripts by owner.")
		};
	}
	if (templateId == QStringLiteral("tpl_transcript_open_questions")) {
		return {
			QCoreApplication::translate("MeetingUI", "List open questions"),
			QCoreApplication::translate("MeetingUI", "List unresolved questions from the spoken meeting transcripts.")
		};
	}
	if (templateId == QStringLiteral("tpl_chat_extract_actions")) {
		return {
			QCoreApplication::translate("MeetingUI", "Extract chat action items"),
			QCoreApplication::translate("MeetingUI", "Extract key decisions and action items from the meeting chat messages.")
		};
	}
	if (templateId == QStringLiteral("tpl_chat_unresolved_questions")) {
		return {
			QCoreApplication::translate("MeetingUI", "List unresolved chat topics"),
			QCoreApplication::translate("MeetingUI", "List unanswered questions or open items from the meeting chat.")
		};
	}
	if (templateId == QStringLiteral("tpl_tasks_prioritize")) {
		return {
			QCoreApplication::translate("MeetingUI", "Prioritize action items"),
			QCoreApplication::translate("MeetingUI", "Sort the extracted action items by priority and impact.")
		};
	}
	if (templateId == QStringLiteral("tpl_tasks_deadlines")) {
		return {
			QCoreApplication::translate("MeetingUI", "Organize deadlines"),
			QCoreApplication::translate("MeetingUI", "Organize the action items with owners and target deadlines.")
		};
	}
	if (templateId == QStringLiteral("tpl_tasks_group_by_owner")) {
		return {
			QCoreApplication::translate("MeetingUI", "Group by owner"),
			QCoreApplication::translate("MeetingUI", "Group the extracted action items by responsible person.")
		};
	}
	if (templateId == QStringLiteral("tpl_tasks_draft_notice")) {
		return {
			QCoreApplication::translate("MeetingUI", "Draft follow-up notice"),
			QCoreApplication::translate("MeetingUI", "Draft a concise post-meeting follow-up notice summarizing decisions and tasks for: ")
		};
	}
	if (templateId == QStringLiteral("tpl_prefs_explain_options")) {
		return {
			QCoreApplication::translate("MeetingUI", "Explain preference options"),
			QCoreApplication::translate("MeetingUI", "Explain how my current client and join-media preferences affect meetings.")
		};
	}
	if (templateId == QStringLiteral("tpl_prefs_adjust_join_media")) {
		return {
			QCoreApplication::translate("MeetingUI", "Adjust join media defaults"),
			QCoreApplication::translate("MeetingUI", "Update my join-media preferences to: ")
		};
	}
	if (templateId == QStringLiteral("tpl_participants_diagnose_av")) {
		return {
			QCoreApplication::translate("MeetingUI", "Diagnose A/V quality"),
			QCoreApplication::translate("MeetingUI", "Check current audio/video telemetry and network quality.")
		};
	}
	if (templateId == QStringLiteral("tpl_participants_summarize_chat")) {
		return {
			QCoreApplication::translate("MeetingUI", "Summarize meeting chat"),
			QCoreApplication::translate("MeetingUI", "Summarize the recent meeting chat messages.")
		};
	}
	return {};
}

} // namespace OpenMeeting::detail
