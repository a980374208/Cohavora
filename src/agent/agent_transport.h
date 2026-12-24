// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/agent/agent_types.h"
#include "src/core/agent_core/openai_stream_parser.h"

#include <QtCore/QByteArray>
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QVector>

#include <functional>
#include <memory>

namespace OpenMeeting {

struct SseEvent {
	QString event;
	QByteArray data;
	QString id;
};

// Incremental Server-Sent Events parser handling chunk boundaries across
// CRLF/LF/CR newlines, comment lines, multi-line data fields, and [DONE].
class SseEventFramer final {
public:
	static constexpr qsizetype kMaxBufferBytes = 2 * 1024 * 1024;
	static constexpr qsizetype kMaxEventBytes = 1 * 1024 * 1024;

	[[nodiscard]] bool feed(const QByteArray &chunk, QVector<SseEvent> &outEvents, QString *errorOut = nullptr);
	void flush(QVector<SseEvent> &outEvents);
	void reset();

private:
	cohavora::agent_core::SseEventFramer _core{
		static_cast<size_t>(kMaxBufferBytes),
		static_cast<size_t>(kMaxEventBytes)};
};

struct AgentChatRequest {
	AgentProfile profile;
	QString apiKey;
	QVector<AgentChatMessage> messages;
	std::optional<AgentMeetingContext> meetingContext;
	QString explicitContextPrompt;
	AgentChatMode mode = AgentChatMode::Agent;
	QVector<AgentToolDefinition> tools;
	bool stream = true;
	bool enableFollowupExtraction = false;
	QString responseLanguage;
	bool includeLocalTimeContext = false;
	bool finalAnswerOnly = false;
	bool toolBudgetExhausted = false;
};

struct AgentStreamDelta {
	QString textDelta;
	QString reasoningDelta;
	bool isDone = false;
	QString finishReason;
	QString safeError;
	QVector<AgentToolCall> toolCalls;
	QVector<AgentThinkingBlock> thinkingBlocks;
	bool followupFiltered = false;
	int followupParseStatus = 0;
	QString followupPayloadJson;
};

class AgentRequestHandle : public QObject {
	Q_OBJECT
public:
	using QObject::QObject;
	~AgentRequestHandle() override = default;

	virtual void cancel() = 0;

signals:
	void deltaReceived(const OpenMeeting::AgentStreamDelta &delta);
	void finished(bool success, const QString &safeError);
};

class AgentModelListHandle : public QObject {
	Q_OBJECT
public:
	using QObject::QObject;
	~AgentModelListHandle() override = default;

	virtual void cancel() = 0;
	[[nodiscard]] virtual QHash<QString, AgentModelCapabilities> modelCapabilities() const { return {}; }
	[[nodiscard]] virtual QStringList speechModels() const { return {}; }
	[[nodiscard]] virtual int filteredNonChatCount() const { return 0; }

signals:
	void finished(bool success, const QStringList &models, const QString &safeError);
};

class IAgentTransport {
public:
	virtual ~IAgentTransport() = default;

	virtual AgentRequestHandle *sendChat(const AgentChatRequest &request, QObject *parent = nullptr) = 0;

	// Lightweight probe using current profile + key. Runs outside generation lock.
	virtual AgentRequestHandle *probe(
		const AgentProfile &profile,
		const QString &apiKey,
		QObject *parent = nullptr) = 0;

	virtual AgentModelListHandle *listModels(
		const AgentProfile &profile,
		const QString &apiKey,
		QObject *parent = nullptr) = 0;
};

} // namespace OpenMeeting
