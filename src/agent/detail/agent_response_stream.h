// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/agent/agent_transport.h"
#include "src/core/agent_core/followup_stream_filter.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QUuid>

#include <algorithm>
#include <utility>

namespace OpenMeeting::detail {

// One transport response on the Qt thread. No message reference is retained
// across updates: a direct Qt slot can replace the meeting or start a new turn.
class AgentResponseStream final {
public:
	struct Result {
		QVector<AgentToolCall> calls;
		QVector<AgentThinkingBlock> thinking;
		cohavora::agent_core::FollowupParseResult followups;
	};

	AgentResponseStream(SessionGenerationToken token, bool allowTools, bool semanticFollowups)
		: _token(token), _allowTools(allowTools), _semanticFollowups(semanticFollowups) {}

	[[nodiscard]] const SessionGenerationToken &token() const { return _token; }

	// Only visible deltas need to wake the coalescing timer. The request
	// owner takes metadata after the last update has returned.
	[[nodiscard]] bool append(const AgentStreamDelta &delta) {
		if (!delta.reasoningDelta.isEmpty()) {
			if (!_thinkingTime.isValid()) _thinkingTime.start();
			_reasoning.append(delta.reasoningDelta);
		}
		if (delta.followupFiltered) {
			_filteredByTransport = true;
			_text.append(delta.textDelta);
			const auto status = static_cast<cohavora::agent_core::FollowupParseStatus>(delta.followupParseStatus);
			if (status == cohavora::agent_core::FollowupParseStatus::ValidList && !delta.followupPayloadJson.isEmpty()) {
				_result.followups = cohavora::agent_core::ParseFollowupPayloadJson(delta.followupPayloadJson.toStdString());
			} else {
				_result.followups = {};
				_result.followups.status = status;
			}
		} else if (_semanticFollowups && !delta.textDelta.isEmpty()) {
			const auto utf8 = delta.textDelta.toUtf8();
			std::string clean;
			_filter.Feed(std::string_view(utf8.constData(), static_cast<size_t>(utf8.size())), clean);
			if (!clean.empty()) _text.append(QString::fromStdString(clean));
		} else {
			_text.append(delta.textDelta);
		}
		if (_allowTools) _result.calls += delta.toolCalls;
		_result.thinking += delta.thinkingBlocks;
		return !_text.isEmpty() || !_reasoning.isEmpty();
	}

	void finishText() {
		if (_filteredByTransport || !_semanticFollowups) return;
		std::string tail;
		_filter.Flush(tail, _result.followups);
		_text.append(QString::fromStdString(tail));
	}

	bool flush(AgentChatMessage &message) {
		if (_text.isEmpty() && _reasoning.isEmpty()) return false;
		if (!_reasoning.isEmpty()) {
			message.reasoningContent.append(_reasoning);
			message.isThinkingActive = true;
			auto &parts = message.parts;
			auto prior = std::find_if(parts.rbegin(), parts.rend(), [](const auto &part) {
				return part.type == AgentResponsePart::Type::Thinking;
			});
			if (prior == parts.rend()) {
				AgentResponsePart part;
				part.type = AgentResponsePart::Type::Thinking;
				part.active = true;
				part.text = std::move(_reasoning);
				parts.push_back(std::move(part));
			} else {
				prior->text.append(_reasoning);
				prior->active = true;
			}
			_reasoning.clear();
		}
		if (!_text.isEmpty()) {
			if (message.isThinkingActive) finishThinking(message);
			message.content.append(_text);
			if (!message.parts.isEmpty() && message.parts.last().type == AgentResponsePart::Type::Markdown) {
				message.parts.last().text.append(_text);
			} else {
				AgentResponsePart part;
				part.type = AgentResponsePart::Type::Markdown;
				part.text = std::move(_text);
				message.parts.push_back(std::move(part));
			}
			_text.clear();
		}
		return true;
	}

	void finishThinking(AgentChatMessage &message) const {
		message.isThinkingActive = false;
		if (!message.reasoningContent.isEmpty() && message.thinkingDurationMs <= 0 && _thinkingTime.isValid()) {
			message.thinkingDurationMs = qMax<qint64>(1, _thinkingTime.elapsed());
		}
		for (auto &part : message.parts) {
			if (part.type == AgentResponsePart::Type::Thinking) {
				part.active = false;
				part.durationMs = message.thinkingDurationMs;
			}
		}
	}

	[[nodiscard]] Result takeResult() {
		for (auto &call : _result.calls) {
			if (call.id.trimmed().isEmpty()) call.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
		}
		return std::move(_result);
	}

private:
	const SessionGenerationToken _token;
	const bool _allowTools;
	const bool _semanticFollowups;
	bool _filteredByTransport = false;
	cohavora::agent_core::FollowupTagStreamFilter _filter;
	QString _text;
	QString _reasoning;
	QElapsedTimer _thinkingTime;
	Result _result;
};

} // namespace OpenMeeting::detail
