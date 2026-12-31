// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/agent/detail/meeting_tool_helpers.h"

#include <QtCore/QCoreApplication>

#include <functional>
#include <optional>
#include <utility>

namespace OpenMeeting::detail {

// One confirmed action on the controller thread. A backend may complete
// inside its start call. In that case the caller receives the final result
// directly, without a second notification or an intervening Running card.
class AgentActionReceipt final {
public:
	using Completion = std::function<void(const ToolExecutionOutcome &)>;

	explicit AgentActionReceipt(Completion completion) : _completion(std::move(completion)) {}
	AgentActionReceipt(const AgentActionReceipt &) = delete;
	AgentActionReceipt &operator=(const AgentActionReceipt &) = delete;

	// A lookup may finish twice, or after stop/session replacement. Consume
	// the right to submit before the write can synchronously reenter us.
	[[nodiscard]] bool claimContinuation(const QString &name, const std::function<bool()> &current) {
		if (_phase == Phase::Settled || std::exchange(_continued, true)) return false;
		if (!current || current()) return true;
		complete(tool_helpers::makeSimpleOutcome(tool_helpers::makeErrorResult(name,
			QCoreApplication::translate("MeetingUI", "Action expired because the meeting or account session changed."))));
		return false;
	}

	void complete(ToolExecutionOutcome result) {
		if (_phase == Phase::Settled) return;
		const auto phase = std::exchange(_phase, Phase::Settled);
		auto completion = std::move(_completion);
		result.asyncInFlight = false;
		if (phase == Phase::Starting) {
			_earlyResult = std::move(result);
		} else if (completion) {
			completion(result);
		}
	}

	[[nodiscard]] ToolExecutionOutcome started(const QString &name, QJsonObject payload = {},
			const QString &progress = {}) {
		if (_earlyResult) return std::move(*_earlyResult);
		Q_ASSERT(_phase == Phase::Starting);
		_phase = Phase::Waiting;
		payload.insert(QStringLiteral("inFlight"), true);
		auto result = tool_helpers::makeSimpleOutcome(tool_helpers::makeOkResult(name, payload),
			progress.isEmpty() ? QCoreApplication::translate("MeetingUI", "Submitting request...") : progress);
		result.asyncInFlight = true;
		return result;
	}

	// No correlated receipt exists. The command completed its submission;
	// neither the tool message nor the local response may assert delivery.
	[[nodiscard]] static ToolExecutionOutcome submitted(
			const QString &name, QJsonObject payload, const QString &summary) {
		payload.insert(QStringLiteral("status"), QStringLiteral("submitted"));
		payload.insert(QStringLiteral("submitted"), true);
		payload.insert(QStringLiteral("confirmed"), false);
		payload.insert(QStringLiteral("summary"), summary);
		return tool_helpers::makeSimpleOutcome(tool_helpers::makeOkResult(name, payload), summary, summary);
	}

	struct Projection {
		AgentResponsePart::ToolState state;
		QString pastTenseMessage;
		bool submittedOnly;
	};

	[[nodiscard]] static Projection project(AgentPendingToolAction &action, const ToolExecutionOutcome &outcome) {
		const auto &result = outcome.toolResult;
		const auto presentation = MeetingToolRegistry::describeToolInvocation(
			action.toolName, action.arguments, result.success);
		if (!result.success) {
			action.status = AgentPendingActionStatus::Failed;
			action.resultMessage = result.errorMessage.isEmpty()
				? QCoreApplication::translate("MeetingUI", "Operation failed.") : result.errorMessage;
			return {AgentResponsePart::ToolState::Failed, presentation.pastTenseMessage, false};
		}
		action.status = AgentPendingActionStatus::Executed;
		action.resultMessage = outcome.uiStatusMessage.isEmpty()
			? QCoreApplication::translate("MeetingUI", "Executed.") : outcome.uiStatusMessage;
		const auto payload = outcome.assistantFollowupMessage.isEmpty()
			? QJsonObject() : QJsonDocument::fromJson(result.content.toUtf8()).object();
		const bool submittedOnly = payload.value(QStringLiteral("status")).toString() == QStringLiteral("submitted") &&
			payload.value(QStringLiteral("submitted")).toBool() &&
			!payload.value(QStringLiteral("confirmed")).toBool(true);
		return {AgentResponsePart::ToolState::Completed, submittedOnly
			? QCoreApplication::translate("MeetingUI", "%1 (request submitted)").arg(action.title)
			: presentation.pastTenseMessage, submittedOnly};
	}

private:
	enum class Phase { Starting, Waiting, Settled };
	Phase _phase = Phase::Starting;
	bool _continued = false;
	Completion _completion;
	std::optional<ToolExecutionOutcome> _earlyResult;
};

} // namespace OpenMeeting::detail
