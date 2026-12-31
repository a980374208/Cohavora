// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/agent/agent_types.h"

#include <optional>

namespace OpenMeeting::detail {

// An absent or deleted profile uses the active service. A configured profile
// with an invalid endpoint or model must not redirect transcripts elsewhere.
[[nodiscard]] inline std::optional<AgentProfile> selectTranslationTarget(
		const AgentProfile &active,
		std::optional<AgentProfile> selected,
		const QString &modelOverride) {
	if (!selected) selected = active;
	const auto model = modelOverride.trimmed();
	if (!model.isEmpty()) selected->model = model;
	if (selected->model.trimmed().isEmpty() || !evaluateAgentEndpoint(selected->baseUrl).allowed) {
		return std::nullopt;
	}
	return selected;
}

} // namespace OpenMeeting::detail
