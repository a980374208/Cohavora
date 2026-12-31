// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/agent/agent_types.h"

// Pure selection over an endpoint and immutable model snapshots. Network
// requests, cache ownership and profile changes stay with the coordinator.
namespace OpenMeeting::speech_catalog {

[[nodiscard]] bool isStandardDashScopeHost(const QUrl &url);
[[nodiscard]] bool isSameSpeechOrigin(const QString &urlA, const QString &urlB);
[[nodiscard]] QStringList suggestedSpeechModelsForEndpoint(
		const QString &sttBaseUrl,
		const QString &chatBaseUrl,
		const QStringList &chatCachedSpeechModels,
		const QStringList &externalCachedSpeechModels,
		AgentSpeechProtocolMode protocolMode);
[[nodiscard]] QString resolveDefaultSpeechModelForEndpoint(
		const QString &sttBaseUrl,
		const QString &chatBaseUrl,
		const QStringList &chatCachedSpeechModels,
		const QHash<QString, AgentModelCapabilities> &modelCaps,
		const QStringList &externalCachedSpeechModels,
		const QHash<QString, AgentModelCapabilities> &externalModelCaps,
		AgentSpeechProtocolMode protocolMode);

} // namespace OpenMeeting::speech_catalog
