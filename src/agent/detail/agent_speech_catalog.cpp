// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/agent/detail/agent_speech_catalog.h"

namespace OpenMeeting::speech_catalog {
namespace {

QString endpointHostLower(const QString &baseUrl) {
	const AgentEndpointDecision ep = evaluateAgentSpeechEndpoint(baseUrl);
	return ep.allowed ? ep.normalizedUrl.host().toLower() : QString();
}

QString defaultModelForProtocol(AgentSpeechProtocolMode proto) {
	switch (proto) {
	case AgentSpeechProtocolMode::OpenAiRealtimeWs:
		return QStringLiteral("gpt-live-transcribe");
	case AgentSpeechProtocolMode::DashScopeInferenceWs:
		return QStringLiteral("paraformer-realtime-v2");
	case AgentSpeechProtocolMode::DashScopeQwenRealtimeWs:
		return QStringLiteral("qwen3-asr-flash-realtime");
	case AgentSpeechProtocolMode::DeepgramWs:
		return QStringLiteral("nova-3");
	case AgentSpeechProtocolMode::AssemblyAiV3Ws:
		return QStringLiteral("assemblyai-stt-3-7-realtime");
	case AgentSpeechProtocolMode::VolcengineBigModelWs:
		return QStringLiteral("bigmodel");
	case AgentSpeechProtocolMode::ElevenLabsScribeWs:
		return QStringLiteral("scribe_v3_live");
	case AgentSpeechProtocolMode::XaiSttWs:
		return QStringLiteral("grok-voice-transcribe-2.0");
	case AgentSpeechProtocolMode::GeminiLiveWs:
		return QStringLiteral("gemini-3.5-transcribe-live");
	default:
		return {};
	}
}

QStringList suggestedModelsForStreamingProtocol(AgentSpeechProtocolMode proto) {
	switch (proto) {
	case AgentSpeechProtocolMode::OpenAiRealtimeWs:
		return {
			QStringLiteral("gpt-live-transcribe"),
			QStringLiteral("gpt-realtime-whisper"),
			QStringLiteral("gpt-4o-transcribe"),
			QStringLiteral("gpt-4o-mini-transcribe"),
			QStringLiteral("whisper-1"),
		};
	case AgentSpeechProtocolMode::DashScopeInferenceWs:
		return {
			QStringLiteral("paraformer-realtime-v2"),
			QStringLiteral("fun-asr-realtime"),
			QStringLiteral("paraformer-realtime-8k-v2"),
		};
	case AgentSpeechProtocolMode::DashScopeQwenRealtimeWs:
		return {
			QStringLiteral("qwen3-asr-flash-realtime"),
		};
	case AgentSpeechProtocolMode::DeepgramWs:
		return {
			QStringLiteral("nova-3"),
			QStringLiteral("nova-2"),
		};
	case AgentSpeechProtocolMode::AssemblyAiV3Ws:
		return {
			QStringLiteral("assemblyai-stt-3-7-realtime"),
			QStringLiteral("assemblyai-stt-3-7-realtime-agent"),
			QStringLiteral("universal-3-6-pro"),
			QStringLiteral("u3-rt-pro"),
			QStringLiteral("universal-streaming-multilingual"),
		};
	case AgentSpeechProtocolMode::VolcengineBigModelWs:
		return {
			QStringLiteral("bigmodel"),
		};
	case AgentSpeechProtocolMode::ElevenLabsScribeWs:
		return {
			QStringLiteral("scribe_v3_live"),
			QStringLiteral("scribe_v2_realtime"),
		};
	case AgentSpeechProtocolMode::XaiSttWs:
		return {
			QStringLiteral("grok-voice-transcribe-2.0"),
		};
	case AgentSpeechProtocolMode::GeminiLiveWs:
		return {
			QStringLiteral("gemini-3.5-transcribe-live"),
		};
	default:
		return {};
	}
}

bool modelMatchesStreamingProtocol(const QString &modelId, AgentSpeechProtocolMode proto) {
	QString model = modelId.trimmed().toLower();
	if (model.isEmpty()) {
		return false;
	}
	const int slash = model.lastIndexOf(QLatin1Char('/'));
	if (slash >= 0 && slash + 1 < model.size()) {
		model = model.mid(slash + 1);
	}
	const bool dashInf = model.startsWith(QStringLiteral("paraformer-realtime")) ||
		model.startsWith(QStringLiteral("fun-asr-realtime")) ||
		model.startsWith(QStringLiteral("gummy-realtime")) ||
		(model.contains(QStringLiteral("qwen")) &&
		 model.contains(QStringLiteral("asr")) &&
		 (model.contains(QStringLiteral("stream")) ||
		  model.endsWith(QStringLiteral("-message"))));
	const bool dashQwen = model.contains(QStringLiteral("qwen")) &&
		model.contains(QStringLiteral("asr")) &&
		model.contains(QStringLiteral("realtime"));
	switch (proto) {
	case AgentSpeechProtocolMode::DashScopeInferenceWs:
		return dashInf;
	case AgentSpeechProtocolMode::DashScopeQwenRealtimeWs:
		return dashQwen;
	case AgentSpeechProtocolMode::OpenAiRealtimeWs: {
		if (!model.contains(QStringLiteral("-diarize")) &&
			(model == QStringLiteral("gpt-4o-transcribe") ||
			 model.startsWith(QStringLiteral("gpt-4o-transcribe-")) ||
			 model == QStringLiteral("gpt-4o-mini-transcribe") ||
			 model.startsWith(QStringLiteral("gpt-4o-mini-transcribe-")) ||
			 model.contains(QStringLiteral("-live-transcribe")) ||
			 model.contains(QStringLiteral("-realtime-whisper")) ||
			 model == QStringLiteral("whisper-1"))) {
			return true;
		}
		if (!dashInf && !dashQwen &&
			!isElevenLabsScribeRealtimeModelId(model) &&
			!isGeminiLiveTranscribeModelId(model)) {
			const AgentSpeechModelInfo info = classifySpeechModel(modelId);
			return info.kind == AgentSpeechModelKind::RealtimeStream && info.dedicatedAsr;
		}
		return false;
	}
	case AgentSpeechProtocolMode::DeepgramWs:
		return model.startsWith(QStringLiteral("nova-")) ||
			model == QStringLiteral("nova") ||
			model == QStringLiteral("enhanced") ||
			model.startsWith(QStringLiteral("enhanced-")) ||
			model == QStringLiteral("base") ||
			model.startsWith(QStringLiteral("base-"));
	case AgentSpeechProtocolMode::AssemblyAiV3Ws:
		return model.startsWith(QStringLiteral("assemblyai-stt-")) ||
			model.startsWith(QStringLiteral("universal-")) ||
			model.startsWith(QStringLiteral("u3-")) ||
			model.startsWith(QStringLiteral("whisper-rt"));
	case AgentSpeechProtocolMode::VolcengineBigModelWs:
		return model.contains(QStringLiteral("bigmodel")) ||
			model.contains(QStringLiteral("seedasr"));
	case AgentSpeechProtocolMode::ElevenLabsScribeWs:
		return model.startsWith(QStringLiteral("scribe")) &&
			(model.contains(QStringLiteral("realtime")) ||
			 model.contains(QStringLiteral("live")));
	case AgentSpeechProtocolMode::XaiSttWs:
		return model == QStringLiteral("grok-stt") ||
			model.startsWith(QStringLiteral("grok-stt-")) ||
			model.startsWith(QStringLiteral("grok-voice-transcribe"));
	case AgentSpeechProtocolMode::GeminiLiveWs:
		return isGeminiLiveTranscribeModelId(model) ||
			model.startsWith(QStringLiteral("gemini-live")) ||
			(model.startsWith(QStringLiteral("gemini-")) &&
			 (model.endsWith(QStringLiteral("-live")) ||
			  model.contains(QStringLiteral("-live-"))));
	default:
		return false;
	}
}

} // namespace

bool isStandardDashScopeHost(const QUrl &url) {
	return isDashScopeAgentHost(url) && !isBailianPlanAgentHost(url);
}

bool isSameSpeechOrigin(const QString &urlA, const QString &urlB) {
	const AgentEndpointDecision epA = evaluateAgentSpeechEndpoint(urlA);
	const AgentEndpointDecision epB = evaluateAgentSpeechEndpoint(urlB);
	if (!epA.allowed || !epB.allowed) {
		return false;
	}
	auto schemeSecure = [](const QUrl &u) {
		const QString s = u.scheme().toLower();
		return s == QStringLiteral("https") || s == QStringLiteral("wss");
	};
	auto effectivePort = [&](const QUrl &u) {
		const int p = u.port(-1);
		return (p > 0) ? p : (schemeSecure(u) ? 443 : 80);
	};
	return schemeSecure(epA.normalizedUrl) == schemeSecure(epB.normalizedUrl) &&
		epA.normalizedUrl.host().compare(epB.normalizedUrl.host(), Qt::CaseInsensitive) == 0 &&
		effectivePort(epA.normalizedUrl) == effectivePort(epB.normalizedUrl);
}

QStringList suggestedSpeechModelsForEndpoint(
		const QString &sttBaseUrl,
		const QString &chatBaseUrl,
		const QStringList &chatCachedSpeechModels,
		const QStringList &externalCachedSpeechModels,
		AgentSpeechProtocolMode protocolMode) {
	const QString cleanStt = sttBaseUrl.trimmed();
	const QString cleanChat = chatBaseUrl.trimmed();
	const AgentSpeechProtocolMode urlAutoProto = resolveEffectiveSpeechProtocol(
		AgentSpeechProtocolMode::Auto, cleanStt, cleanChat, QString());
	const AgentSpeechProtocolMode effectiveStreamingProto = isStreamingSpeechProtocol(protocolMode)
		? protocolMode
		: ((protocolMode == AgentSpeechProtocolMode::Auto && isStreamingSpeechProtocol(urlAutoProto))
			? urlAutoProto
			: AgentSpeechProtocolMode::Auto);

	QString effectiveUrl = cleanStt.isEmpty() ? cleanChat : cleanStt;
	if (cleanStt.isEmpty() && isStreamingSpeechProtocol(effectiveStreamingProto)) {
		if (effectiveStreamingProto == AgentSpeechProtocolMode::DashScopeInferenceWs ||
			effectiveStreamingProto == AgentSpeechProtocolMode::DashScopeQwenRealtimeWs) {
			effectiveUrl = isStandardDashScopeHost(QUrl(cleanChat))
				? cleanChat
				: defaultStreamingSpeechEndpoint(effectiveStreamingProto);
		} else if (effectiveStreamingProto == AgentSpeechProtocolMode::XaiSttWs) {
			effectiveUrl = isXaiAgentHost(QUrl(cleanChat))
				? cleanChat
				: defaultStreamingSpeechEndpoint(effectiveStreamingProto);
		} else if (effectiveStreamingProto == AgentSpeechProtocolMode::GeminiLiveWs) {
			const QUrl parsedChat(cleanChat);
			effectiveUrl = (isGoogleGeminiAgentHost(parsedChat) || isAgentLoopbackHost(parsedChat.host()))
				? cleanChat
				: defaultStreamingSpeechEndpoint(effectiveStreamingProto);
		} else if (effectiveStreamingProto == AgentSpeechProtocolMode::OpenAiRealtimeWs) {
			effectiveUrl = !cleanChat.isEmpty()
				? cleanChat
				: defaultStreamingSpeechEndpoint(effectiveStreamingProto);
		} else {
			effectiveUrl = defaultStreamingSpeechEndpoint(effectiveStreamingProto);
		}
	}

	const bool externalEndpoint = !cleanStt.isEmpty()
		? !isSameSpeechOrigin(cleanStt, cleanChat)
		: (isStreamingSpeechProtocol(effectiveStreamingProto) &&
			(effectiveUrl.isEmpty() || !isSameSpeechOrigin(effectiveUrl, cleanChat)));
	const QStringList &discovered = externalEndpoint
		? externalCachedSpeechModels
		: chatCachedSpeechModels;
	const QString host = endpointHostLower(effectiveUrl);

	if (isStreamingSpeechProtocol(effectiveStreamingProto)) {
		QStringList filtered;
		for (const QString &m : discovered) {
			if (modelMatchesStreamingProtocol(m, effectiveStreamingProto)) {
				filtered.push_back(m);
			}
		}
		if (protocolMode == AgentSpeechProtocolMode::Auto &&
			effectiveStreamingProto == AgentSpeechProtocolMode::GeminiLiveWs) {
			for (const QString &m : discovered) {
				if (isGeminiBatchTranscribeModelId(m) && !filtered.contains(m)) {
					filtered.push_back(m);
				}
			}
		}
		if (!filtered.isEmpty()) {
			return filtered;
		}
		if (protocolMode == AgentSpeechProtocolMode::Auto &&
			effectiveStreamingProto == AgentSpeechProtocolMode::GeminiLiveWs) {
			return {
				QStringLiteral("gemini-3.5-transcribe-live"),
				QStringLiteral("gemini-3.5-transcribe"),
			};
		}
		const QStringList protoModels = suggestedModelsForStreamingProtocol(effectiveStreamingProto);
		if (!protoModels.isEmpty()) {
			return protoModels;
		}
	} else if (protocolMode != AgentSpeechProtocolMode::Auto) {
		QStringList filtered;
		for (const QString &m : discovered) {
			if (classifySpeechModel(m, host).usableForDictation) {
				filtered.push_back(m);
			}
		}
		if (!discovered.isEmpty()) {
			return filtered;
		}
		if (!externalEndpoint && host.isEmpty()) {
			return {};
		}
	} else {
		if (!discovered.isEmpty()) {
			return discovered;
		}
		if (!externalEndpoint && host.isEmpty()) {
			return {};
		}
	}

	if (isGroqAgentHost(host)) {
		return {
			QStringLiteral("whisper-large-v3-turbo"),
			QStringLiteral("whisper-large-v3"),
		};
	}
	if (isOpenAiAgentHost(host)) {
		return {
			QStringLiteral("gpt-transcribe"),
			QStringLiteral("gpt-live-transcribe"),
			QStringLiteral("gpt-4o-mini-transcribe"),
			QStringLiteral("gpt-4o-transcribe"),
			QStringLiteral("whisper-1"),
		};
	}
	if (isSiliconFlowAgentHost(host)) {
		return {
			QStringLiteral("FunAudioLLM/SenseVoiceSmall"),
			QStringLiteral("TeleAI/TeleSpeechASR"),
		};
	}
	if (isDashScopeAgentHost(host)) {
		return {
			QStringLiteral("qwen3-asr-flash"),
		};
	}
	if (isVolcengineArkHost(host)) {
		return {
			QStringLiteral("doubao-seed-2-1-lite-260915"),
			QStringLiteral("doubao-seed-2-0-lite-260428"),
			QStringLiteral("doubao-seed-2-0-mini-260428"),
		};
	}
	if (isXaiAgentHost(host)) {
		return {
			QStringLiteral("grok-voice-transcribe-2.0"),
		};
	}
	if (isElevenLabsAgentHost(host)) {
		return {
			QStringLiteral("scribe_v3"),
			QStringLiteral("scribe_v2"),
		};
	}
	if (isGoogleGeminiAgentHost(host)) {
		return {
			QStringLiteral("gemini-3.5-transcribe"),
		};
	}
	return {
		QStringLiteral("whisper-1"),
		QStringLiteral("gpt-transcribe"),
		QStringLiteral("whisper-large-v3-turbo"),
		QStringLiteral("gpt-4o-mini-transcribe"),
		QStringLiteral("gpt-4o-transcribe"),
	};
}

QString resolveDefaultSpeechModelForEndpoint(
		const QString &sttBaseUrl,
		const QString &chatBaseUrl,
		const QStringList &chatCachedSpeechModels,
		const QHash<QString, AgentModelCapabilities> &modelCaps,
		const QStringList &externalCachedSpeechModels,
		const QHash<QString, AgentModelCapabilities> &externalModelCaps,
		AgentSpeechProtocolMode protocolMode) {
	if (isStreamingSpeechProtocol(protocolMode)) {
		const QString protoDefault = defaultModelForProtocol(protocolMode);
		if (!protoDefault.isEmpty()) {
			return protoDefault;
		}
	}
	const QString cleanStt = sttBaseUrl.trimmed();
	if (protocolMode == AgentSpeechProtocolMode::Auto) {
		const AgentSpeechProtocolMode urlAutoProto = resolveEffectiveSpeechProtocol(
			AgentSpeechProtocolMode::Auto, cleanStt, chatBaseUrl, QString());
		if (isStreamingSpeechProtocol(urlAutoProto)) {
			const QString protoDefault = defaultModelForProtocol(urlAutoProto);
			if (!protoDefault.isEmpty()) {
				return protoDefault;
			}
		}
	}
	if (!cleanStt.isEmpty() && !isSameSpeechOrigin(cleanStt, chatBaseUrl)) {
		return pickDefaultSpeechModelFromCatalog(
			externalCachedSpeechModels, endpointHostLower(cleanStt), externalModelCaps);
	}
	return pickDefaultSpeechModelFromCatalog(
		chatCachedSpeechModels, endpointHostLower(chatBaseUrl), modelCaps);
}

} // namespace OpenMeeting::speech_catalog
