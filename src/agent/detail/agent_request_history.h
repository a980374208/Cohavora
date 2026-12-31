// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/agent/agent_types.h"
#include "src/agent/assistant_prompt.h"

#include <QtCore/QHash>
#include <QtCore/QStringList>
#include <optional>
#include <utility>

namespace OpenMeeting::detail {

// IDs are opaque and scoped to one completed assistant message. Transport
// fragments have already been assembled by index before reaching this point.
struct AgentToolCallBatch {
	QVector<AgentToolCall> calls;
	QHash<QString, int> byId;
};

[[nodiscard]] inline std::optional<AgentToolCallBatch> collectToolCalls(const QVector<AgentToolCall> &source) {
	AgentToolCallBatch batch{source, {}};
	int kept = 0;
	for (int i = 0; i < source.size(); ++i) {
		const auto &call = source.at(i);
		// Live responses get fresh IDs in takeResult(). Legacy empty IDs do
		// not identify a receipt and cannot be conflated with one another.
		if (!call.id.trimmed().isEmpty()) {
			const auto prior = batch.byId.constFind(call.id);
			if (prior != batch.byId.cend()) {
				if (batch.calls.at(prior.value()) != call) return std::nullopt;
				continue;
			}
			batch.byId.insert(call.id, kept);
		}
		if (kept != i) batch.calls[kept] = call;
		++kept;
	}
	if (kept != source.size()) batch.calls.resize(kept);
	return batch;
}

// A per-request projection. The chat session retains its original tool calls,
// attachments and text even when a particular request cannot include them.
struct AgentRequestHistory {
	static constexpr qint64 maxImageBytes = 8LL * 1024 * 1024;

	QVector<AgentChatMessage> messages;
	QVector<AgentContextChip> contextChips;
	bool simplePrompt = false;
	bool hasTypedTools = false;

	[[nodiscard]] static AgentRequestHistory plan(
			const QVector<AgentChatMessage> &history,
			int maxMessages,
			int toolRound,
			bool supportsVision) {
		using Role = AgentChatMessage::Role;
		using Status = AgentChatMessage::Status;
		// Each tool result points back to the assistant heading its indivisible
		// group. Only copy the messages which survive the context window.
		struct Entry {
			int source;
			int groupStart;
			bool failedReply = false;
		};
		QVector<Entry> entries;
		entries.reserve(history.size());
		QHash<int, QVector<AgentToolCall>> projectedCalls;
		int lastUser = -1;
		for (int i = 0; i < history.size(); ++i) {
			const auto &message = history.at(i);
			if (message.status != Status::Complete || message.role == Role::Tool) continue;
			const int start = entries.size();
			if (message.role == Role::User) {
				const bool failed = i + 1 < history.size()
					&& history.at(i + 1).role == Role::Assistant
					&& history.at(i + 1).status != Status::Complete;
				if (failed && !message.images.isEmpty() && message.content.trimmed().isEmpty()) continue;
				lastUser = start;
				entries.push_back({i, start, failed});
			} else if (message.role == Role::Assistant && !message.toolCalls.isEmpty()) {
				const int assistant = i;
				auto batch = collectToolCalls(message.toolCalls);
				if (batch && !batch->byId.isEmpty()) {
					auto &missing = batch->byId;
					entries.push_back({assistant, start});
					while (i + 1 < history.size()) {
						const auto &next = history.at(i + 1);
						if (next.status == Status::Complete && next.role != Role::Tool) break;
						++i;
						if (next.status == Status::Complete && missing.remove(next.toolCallId)) {
							entries.push_back({i, start});
						}
					}
					if (missing.isEmpty()) {
						if (batch->calls.size() != message.toolCalls.size()) {
							projectedCalls.insert(assistant, std::move(batch->calls));
						}
						continue;
					}
					entries.resize(start);
				}
				// Incomplete or conflicting exchanges can contribute only text.
				if (!message.content.trimmed().isEmpty()) {
					entries.push_back({assistant, start});
					projectedCalls.insert(assistant, QVector<AgentToolCall>{});
				}
			} else {
				entries.push_back({i, start});
			}
		}

		AgentRequestHistory result;
		if (entries.isEmpty()) return result;
		// The final group always fits. A continuation also needs the complete
		// active user turn, even when it exceeds the normal history budget.
		int first = entries.back().groupStart;
		while (first > 0 && entries.size() - entries.at(first - 1).groupStart <= maxMessages) {
			first = entries.at(first - 1).groupStart;
		}
		if (toolRound > 0 && lastUser >= 0 && lastUser < first) first = lastUser;
		if (lastUser >= first) {
			const auto &user = history.at(entries.at(lastUser).source);
			result.contextChips = user.contextChips;
			result.simplePrompt = user.images.isEmpty() && user.contextChips.isEmpty()
				&& assistantLocalOnlyPrompt(user.content);
		}
		result.messages.reserve(entries.size() - first);
		for (int i = first; i < entries.size(); ++i) {
			const auto &entry = entries.at(i);
			result.messages.push_back(history.at(entry.source));
			const auto calls = projectedCalls.constFind(entry.source);
			if (calls != projectedCalls.cend()) result.messages.back().toolCalls = calls.value();
			if (entry.groupStart != i) result.hasTypedTools = true;
		}
		ImageBudget budget;
		for (int i = entries.size() - 1; i >= first; --i) {
			auto &message = result.messages[i - first];
			if (message.role == Role::User && !message.images.isEmpty()) {
				budget.apply(message, !entries.at(i).failedReply && (i == lastUser || supportsVision));
			}
		}
		return result;
	}

private:
	struct ImageBudget {
		int turns = 3;
		int images = 6;
		qint64 bytes = maxImageBytes;

		void apply(AgentChatMessage &message, bool allowed) {
			QVector<AgentImageAttachment> kept;
			QStringList notes;
			for (const auto &image : std::as_const(message.images)) {
				const qint64 size = image.encodedBytes.size();
				if (allowed && turns > 0 && images > 0 && image.isValid() && size <= bytes) {
					kept.push_back(image);
					--images;
					bytes -= size;
				} else {
					notes.push_back(QStringLiteral("[Historical image attachment omitted: %1 (%2x%3)]")
						.arg(image.fileName.isEmpty() ? QStringLiteral("image") : image.fileName)
						.arg(image.width).arg(image.height));
				}
			}
			if (!kept.isEmpty()) --turns;
			message.images = std::move(kept);
			if (!notes.isEmpty()) {
				if (!message.content.trimmed().isEmpty()) message.content.append(QLatin1Char('\n'));
				message.content.append(notes.join(QLatin1Char('\n')));
			}
		}
	};
};

} // namespace OpenMeeting::detail
