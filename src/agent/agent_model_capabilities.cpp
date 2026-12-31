// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/agent/agent_types.h"
#include "src/net/service_endpoint_policy.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QUrlQuery>
#include <QtNetwork/QHostAddress>

#include <algorithm>
#include <cstring>

namespace OpenMeeting {

AgentSpeechSourceMode agentSpeechSourceModeFromInt(int raw) {
	return raw == static_cast<int>(AgentSpeechSourceMode::CustomProfile)
		? AgentSpeechSourceMode::CustomProfile
		: AgentSpeechSourceMode::FollowChat;
}

bool isAgentLoopbackHost(const QString &host) {
	QString normalized = host.trimmed().toLower();
	if (normalized.startsWith(QLatin1Char('[')) && normalized.endsWith(QLatin1Char(']'))) {
		normalized = normalized.mid(1, normalized.size() - 2);
	}
	if (normalized == QStringLiteral("localhost") ||
		normalized.endsWith(QStringLiteral(".localhost"))) {
		return true;
	}
	QHostAddress address;
	if (!address.setAddress(normalized)) {
		return false;
	}
	if (address.isLoopback()) {
		return true;
	}
	// Handle IPv4-mapped IPv6 addresses like ::ffff:127.0.0.1
	bool ok = false;
	const quint32 ipv4 = address.toIPv4Address(&ok);
	if (ok && ((ipv4 & 0xff000000u) == 0x7f000000u)) {
		return true;
	}
	return false;
}

bool isValidCustomHeaderName(const QString &name) {
	const QString trimmed = name.trimmed();
	if (trimmed.isEmpty() || trimmed.size() > 128) {
		return false;
	}
	for (QChar ch : trimmed) {
		const ushort code = ch.unicode();
		if (code <= 0x20 || code >= 0x7f) {
			return false;
		}
		if (ch == QLatin1Char(':') || ch == QLatin1Char('\r') || ch == QLatin1Char('\n')) {
			return false;
		}
	}
	const QString lower = trimmed.toLower();
	if (lower == QStringLiteral("host") ||
		lower == QStringLiteral("content-length") ||
		lower == QStringLiteral("transfer-encoding") ||
		lower == QStringLiteral("connection")) {
		return false;
	}
	return true;
}

bool isValidCustomHeaderValue(const QString &value) {
	if (value.size() > 4096) {
		return false;
	}
	for (QChar ch : value) {
		const ushort code = ch.unicode();
		if (code == 0 || ch == QLatin1Char('\r') || ch == QLatin1Char('\n') || (code < 0x20 && code != '\t')) {
			return false;
		}
	}
	return true;
}

AgentEndpointDecision evaluateAgentEndpoint(const QString &urlText) {
	AgentEndpointDecision decision;
	const QString trimmed = urlText.trimmed();
	if (trimmed.isEmpty()) {
		decision.reason = QStringLiteral("Endpoint URL is required.");
		return decision;
	}

	const QUrl url(trimmed, QUrl::StrictMode);
	if (!url.isValid() || url.isRelative()) {
		decision.reason = QStringLiteral("Invalid endpoint URL syntax.");
		return decision;
	}

	const QString scheme = url.scheme().toLower();
	if (scheme != QStringLiteral("https") && scheme != QStringLiteral("http")) {
		decision.reason = QStringLiteral("Only http or https endpoints are supported.");
		return decision;
	}

	if (!url.userInfo().isEmpty()) {
		decision.reason = QStringLiteral("Credentials must not be embedded in the endpoint URL.");
		return decision;
	}

	if (url.hasQuery() || url.hasFragment()) {
		decision.reason = QStringLiteral("Endpoint URL must not include a query string or fragment.");
		return decision;
	}

	const QString host = url.host();
	if (host.isEmpty()) {
		decision.reason = QStringLiteral("Endpoint URL must specify a host.");
		return decision;
	}

	if (!hasSafeServicePath(url)) {
		decision.reason = QStringLiteral("Endpoint URL contains an unsafe path.");
		return decision;
	}

	const bool loopback = isAgentLoopbackHost(host);
	if (scheme == QStringLiteral("http") && !loopback && !isDebugHttpTransportEnabled()) {
		decision.reason = QStringLiteral("HTTPS is required for non-local agent endpoints.");
		return decision;
	}

	QUrl normalized = url;
	normalized.setScheme(scheme);
	normalized.setHost(host.toLower());
	if ((scheme == QStringLiteral("https") && normalized.port() == 443) ||
		(scheme == QStringLiteral("http") && normalized.port() == 80)) {
		normalized.setPort(-1);
	}
	QString clean = normalized.toString(QUrl::FullyEncoded);
	while (clean.endsWith(QLatin1Char('/')) && normalized.path() != QStringLiteral("/")) {
		clean.chop(1);
	}
	decision.allowed = true;
	decision.loopbackPlaintext = (scheme == QStringLiteral("http") && loopback);
	decision.normalizedUrl = QUrl(clean, QUrl::StrictMode);
	return decision;
}

AgentProtocolDialect agentProtocolDialectFromInt(int raw) {
	switch (raw) {
	case static_cast<int>(AgentProtocolDialect::OpenAiResponsesSse):
		return AgentProtocolDialect::OpenAiResponsesSse;
	case static_cast<int>(AgentProtocolDialect::CustomWebhookJson):
		return AgentProtocolDialect::CustomWebhookJson;
	case static_cast<int>(AgentProtocolDialect::AnthropicMessagesSse):
		return AgentProtocolDialect::AnthropicMessagesSse;
	case static_cast<int>(AgentProtocolDialect::GoogleGeminiSse):
		return AgentProtocolDialect::GoogleGeminiSse;
	case static_cast<int>(AgentProtocolDialect::OpenAiChatCompletionsSse):
	default:
		return AgentProtocolDialect::OpenAiChatCompletionsSse;
	}
}

AgentSpeechProtocolMode agentSpeechProtocolModeFromInt(int raw) {
	switch (raw) {
	case static_cast<int>(AgentSpeechProtocolMode::OpenAiTranscriptions):
		return AgentSpeechProtocolMode::OpenAiTranscriptions;
	case static_cast<int>(AgentSpeechProtocolMode::ChatInputAudio):
		return AgentSpeechProtocolMode::ChatInputAudio;
	case static_cast<int>(AgentSpeechProtocolMode::DashScopeMultimodal):
		return AgentSpeechProtocolMode::DashScopeMultimodal;
	case static_cast<int>(AgentSpeechProtocolMode::OpenAiRealtimeWs):
		return AgentSpeechProtocolMode::OpenAiRealtimeWs;
	case static_cast<int>(AgentSpeechProtocolMode::DashScopeInferenceWs):
		return AgentSpeechProtocolMode::DashScopeInferenceWs;
	case static_cast<int>(AgentSpeechProtocolMode::DashScopeQwenRealtimeWs):
		return AgentSpeechProtocolMode::DashScopeQwenRealtimeWs;
	case static_cast<int>(AgentSpeechProtocolMode::DeepgramWs):
		return AgentSpeechProtocolMode::DeepgramWs;
	case static_cast<int>(AgentSpeechProtocolMode::AssemblyAiV3Ws):
		return AgentSpeechProtocolMode::AssemblyAiV3Ws;
	case static_cast<int>(AgentSpeechProtocolMode::VolcengineBigModelWs):
		return AgentSpeechProtocolMode::VolcengineBigModelWs;
	case static_cast<int>(AgentSpeechProtocolMode::ElevenLabsScribeWs):
		return AgentSpeechProtocolMode::ElevenLabsScribeWs;
	case static_cast<int>(AgentSpeechProtocolMode::XaiSttWs):
		return AgentSpeechProtocolMode::XaiSttWs;
	case static_cast<int>(AgentSpeechProtocolMode::GeminiLiveWs):
		return AgentSpeechProtocolMode::GeminiLiveWs;
	case static_cast<int>(AgentSpeechProtocolMode::Auto):
	default:
		return AgentSpeechProtocolMode::Auto;
	}
}

bool isStreamingSpeechProtocol(AgentSpeechProtocolMode mode) {
	switch (mode) {
	case AgentSpeechProtocolMode::OpenAiRealtimeWs:
	case AgentSpeechProtocolMode::DashScopeInferenceWs:
	case AgentSpeechProtocolMode::DashScopeQwenRealtimeWs:
	case AgentSpeechProtocolMode::DeepgramWs:
	case AgentSpeechProtocolMode::AssemblyAiV3Ws:
	case AgentSpeechProtocolMode::VolcengineBigModelWs:
	case AgentSpeechProtocolMode::ElevenLabsScribeWs:
	case AgentSpeechProtocolMode::XaiSttWs:
	case AgentSpeechProtocolMode::GeminiLiveWs:
		return true;
	case AgentSpeechProtocolMode::Auto:
	case AgentSpeechProtocolMode::OpenAiTranscriptions:
	case AgentSpeechProtocolMode::ChatInputAudio:
	case AgentSpeechProtocolMode::DashScopeMultimodal:
	default:
		return false;
	}
}

QString defaultStreamingSpeechEndpoint(AgentSpeechProtocolMode mode) {
	switch (mode) {
	case AgentSpeechProtocolMode::OpenAiRealtimeWs:
		return QStringLiteral("wss://api.openai.com/v1/realtime?intent=transcription");
	case AgentSpeechProtocolMode::DashScopeInferenceWs:
		return QStringLiteral("wss://dashscope.aliyuncs.com/api-ws/v1/inference");
	case AgentSpeechProtocolMode::DashScopeQwenRealtimeWs:
		return QStringLiteral("wss://dashscope.aliyuncs.com/api-ws/v1/realtime?model=qwen3-asr-flash-realtime");
	case AgentSpeechProtocolMode::DeepgramWs:
		return QStringLiteral("wss://api.deepgram.com/v1/listen");
	case AgentSpeechProtocolMode::AssemblyAiV3Ws:
		return QStringLiteral("wss://streaming.assemblyai.com/v3/ws");
	case AgentSpeechProtocolMode::VolcengineBigModelWs:
		return QStringLiteral("wss://openspeech.bytedance.com/api/v3/sauc/bigmodel_async");
	case AgentSpeechProtocolMode::ElevenLabsScribeWs:
		return QStringLiteral("wss://api.elevenlabs.io/v1/speech-to-text/realtime");
	case AgentSpeechProtocolMode::XaiSttWs:
		return QStringLiteral("wss://api.x.ai/v1/stt");
	case AgentSpeechProtocolMode::GeminiLiveWs:
		return QStringLiteral("wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent");
	default:
		return {};
	}
}

QString defaultSpeechEndpoint(AgentSpeechProtocolMode mode) {
	switch (mode) {
	case AgentSpeechProtocolMode::OpenAiTranscriptions:
		return QStringLiteral("https://api.openai.com/v1/audio/transcriptions");
	case AgentSpeechProtocolMode::ChatInputAudio:
		return QStringLiteral("https://api.openai.com/v1/chat/completions");
	case AgentSpeechProtocolMode::DashScopeMultimodal:
		return QStringLiteral("https://dashscope.aliyuncs.com/api/v1/services/aigc/multimodal-generation/generation");
	case AgentSpeechProtocolMode::OpenAiRealtimeWs:
	case AgentSpeechProtocolMode::DashScopeInferenceWs:
	case AgentSpeechProtocolMode::DashScopeQwenRealtimeWs:
	case AgentSpeechProtocolMode::DeepgramWs:
	case AgentSpeechProtocolMode::AssemblyAiV3Ws:
	case AgentSpeechProtocolMode::VolcengineBigModelWs:
	case AgentSpeechProtocolMode::ElevenLabsScribeWs:
	case AgentSpeechProtocolMode::XaiSttWs:
	case AgentSpeechProtocolMode::GeminiLiveWs:
		return defaultStreamingSpeechEndpoint(mode);
	case AgentSpeechProtocolMode::Auto:
	default:
		return {};
	}
}

QString defaultSpeechProfileName(AgentSpeechProtocolMode mode) {
	switch (mode) {
	case AgentSpeechProtocolMode::OpenAiTranscriptions:
		return QStringLiteral("OpenAI Transcriptions");
	case AgentSpeechProtocolMode::ChatInputAudio:
		return QStringLiteral("OpenAI Chat Audio");
	case AgentSpeechProtocolMode::DashScopeMultimodal:
		return QCoreApplication::translate("MeetingUI", "DashScope Multimodal");
	case AgentSpeechProtocolMode::OpenAiRealtimeWs:
		return QStringLiteral("OpenAI Realtime");
	case AgentSpeechProtocolMode::DashScopeInferenceWs:
		return QCoreApplication::translate("MeetingUI", "DashScope Inference");
	case AgentSpeechProtocolMode::DashScopeQwenRealtimeWs:
		return QCoreApplication::translate("MeetingUI", "DashScope Qwen3 Realtime");
	case AgentSpeechProtocolMode::DeepgramWs:
		return QStringLiteral("Deepgram");
	case AgentSpeechProtocolMode::AssemblyAiV3Ws:
		return QStringLiteral("AssemblyAI");
	case AgentSpeechProtocolMode::VolcengineBigModelWs:
		return QCoreApplication::translate("MeetingUI", "Volcengine SAUC");
	case AgentSpeechProtocolMode::ElevenLabsScribeWs:
		return QStringLiteral("ElevenLabs");
	case AgentSpeechProtocolMode::XaiSttWs:
		return QStringLiteral("xAI Grok STT");
	case AgentSpeechProtocolMode::GeminiLiveWs:
		return QStringLiteral("Google Gemini Live");
	case AgentSpeechProtocolMode::Auto:
	default:
		return {};
	}
}

AgentReasoningEffort reasoningEffortFromInt(int raw) {
	switch (raw) {
	case static_cast<int>(AgentReasoningEffort::Low):
		return AgentReasoningEffort::Low;
	case static_cast<int>(AgentReasoningEffort::Medium):
		return AgentReasoningEffort::Medium;
	case static_cast<int>(AgentReasoningEffort::High):
		return AgentReasoningEffort::High;
	case static_cast<int>(AgentReasoningEffort::Extra):
		return AgentReasoningEffort::Extra;
	case static_cast<int>(AgentReasoningEffort::Default):
	default:
		return AgentReasoningEffort::Default;
	}
}

QString reasoningEffortToWire(AgentReasoningEffort effort) {
	switch (effort) {
	case AgentReasoningEffort::Low:
		return QStringLiteral("low");
	case AgentReasoningEffort::Medium:
		return QStringLiteral("medium");
	case AgentReasoningEffort::High:
		return QStringLiteral("high");
	case AgentReasoningEffort::Extra:
		return QStringLiteral("xhigh");
	case AgentReasoningEffort::Default:
	default:
		return {};
	}
}

QString reasoningEffortShortLabel(AgentReasoningEffort effort) {
	switch (effort) {
	case AgentReasoningEffort::Low:
		return QStringLiteral("Low");
	case AgentReasoningEffort::Medium:
		return QStringLiteral("Medium");
	case AgentReasoningEffort::High:
		return QStringLiteral("High");
	case AgentReasoningEffort::Extra:
		return QStringLiteral("Extra");
	case AgentReasoningEffort::Default:
	default:
		return {};
	}
}

// Alibaba Cloud Bailian/DashScope hostnames (including dedicated {WorkspaceId}.{region}.maas.aliyuncs.com domains).
bool isDashScopeAgentHost(const QString &host) {
	const QString clean = host.trimmed().toLower();
	return clean == QStringLiteral("dashscope.aliyuncs.com") ||
		clean == QStringLiteral("dashscope-intl.aliyuncs.com") ||
		clean == QStringLiteral("qianwenaiapi.com") ||
		clean.endsWith(QStringLiteral(".dashscope.aliyuncs.com")) ||
		clean.endsWith(QStringLiteral(".dashscope-intl.aliyuncs.com")) ||
		clean.endsWith(QStringLiteral(".maas.aliyuncs.com")) ||
		clean.endsWith(QStringLiteral(".qianwenaiapi.com"));
}

bool isDashScopeAgentHost(const QUrl &url) {
	return isDashScopeAgentHost(url.host());
}

bool isBailianPlanAgentHost(const QString &host) {
	const QString clean = host.trimmed().toLower();
	return isDashScopeAgentHost(clean) &&
		(clean.startsWith(QStringLiteral("token-plan.")) ||
		 clean.contains(QStringLiteral(".token-plan.")) ||
		 clean.startsWith(QStringLiteral("coding.")) ||
		 clean.startsWith(QStringLiteral("coding-intl.")) ||
		 clean.contains(QStringLiteral(".coding.")));
}

bool isBailianPlanAgentHost(const QUrl &url) {
	return isBailianPlanAgentHost(url.host());
}

bool isBailianPlanApiKey(const QString &apiKey) {
	return apiKey.trimmed().startsWith(QStringLiteral("sk-sp-"), Qt::CaseInsensitive);
}

bool isGroqAgentHost(const QString &host) {
	const QString clean = host.trimmed().toLower();
	return clean == QStringLiteral("groq.com") ||
		clean.endsWith(QStringLiteral(".groq.com"));
}

bool isGroqAgentHost(const QUrl &url) {
	return isGroqAgentHost(url.host());
}

bool isSiliconFlowAgentHost(const QString &host) {
	const QString clean = host.trimmed().toLower();
	return clean == QStringLiteral("siliconflow.cn") ||
		clean.endsWith(QStringLiteral(".siliconflow.cn")) ||
		clean == QStringLiteral("siliconflow.com") ||
		clean.endsWith(QStringLiteral(".siliconflow.com"));
}

bool isSiliconFlowAgentHost(const QUrl &url) {
	return isSiliconFlowAgentHost(url.host());
}

bool isOpenAiAgentHost(const QString &host) {
	const QString clean = host.trimmed().toLower();
	return clean == QStringLiteral("openai.com") ||
		clean.endsWith(QStringLiteral(".openai.com"));
}

bool isOpenAiAgentHost(const QUrl &url) {
	return isOpenAiAgentHost(url.host());
}

bool isGoogleGeminiAgentHost(const QString &host) {
	const QString clean = host.trimmed().toLower();
	return clean == QStringLiteral("generativelanguage.googleapis.com") ||
		clean.endsWith(QStringLiteral(".generativelanguage.googleapis.com"));
}

bool isGoogleGeminiAgentHost(const QUrl &url) {
	return isGoogleGeminiAgentHost(url.host());
}

bool isGeminiXHighThinkingModelId(const QString &modelId) {
	QString normalized = modelId.trimmed().toLower();
	const int slash = normalized.lastIndexOf(QLatin1Char('/'));
	if (slash >= 0 && slash + 1 < normalized.size()) {
		normalized = normalized.mid(slash + 1);
	}
	return normalized == QStringLiteral("gemini-4-neon") ||
		normalized.startsWith(QStringLiteral("gemini-4-neon-")) ||
		normalized == QStringLiteral("gemini-4-hydrogen") ||
		normalized.startsWith(QStringLiteral("gemini-4-hydrogen-"));
}

namespace {

QString normalizeGeminiModelBasenameLower(const QString &modelId) {
	QString normalized = modelId.trimmed().toLower();
	const int slash = normalized.lastIndexOf(QLatin1Char('/'));
	if (slash >= 0 && slash + 1 < normalized.size()) {
		normalized = normalized.mid(slash + 1);
	}
	return normalized;
}

} // namespace

bool isGeminiTranscribeModelId(const QString &modelId) {
	const QString normalized = normalizeGeminiModelBasenameLower(modelId);
	return normalized.startsWith(QStringLiteral("gemini-")) &&
		normalized.contains(QStringLiteral("-transcribe"));
}

bool isGeminiLiveTranscribeModelId(const QString &modelId) {
	const QString normalized = normalizeGeminiModelBasenameLower(modelId);
	if (!(normalized.startsWith(QStringLiteral("gemini-")) &&
		  normalized.contains(QStringLiteral("-transcribe")))) {
		return false;
	}
	return normalized.endsWith(QStringLiteral("-live")) ||
		normalized.contains(QStringLiteral("-live-")) ||
		normalized.contains(QStringLiteral("-realtime"));
}

bool isGeminiBatchTranscribeModelId(const QString &modelId) {
	return isGeminiTranscribeModelId(modelId) &&
		!isGeminiLiveTranscribeModelId(modelId);
}

bool isDeepgramAgentHost(const QString &host) {
	const QString clean = host.trimmed().toLower();
	if (clean == QStringLiteral("agent.deepgram.com") ||
		clean.startsWith(QStringLiteral("agent.")) ||
		clean == QStringLiteral("manage.deepgram.com") ||
		clean.startsWith(QStringLiteral("manage."))) {
		return false;
	}
	return clean == QStringLiteral("deepgram.com") ||
		clean.endsWith(QStringLiteral(".deepgram.com"));
}

bool isDeepgramAgentHost(const QUrl &url) {
	return isDeepgramAgentHost(url.host());
}

bool isAssemblyAiAgentHost(const QString &host) {
	const QString clean = host.trimmed().toLower();
	return clean == QStringLiteral("assemblyai.com") ||
		clean.endsWith(QStringLiteral(".assemblyai.com"));
}

bool isAssemblyAiAgentHost(const QUrl &url) {
	return isAssemblyAiAgentHost(url.host());
}

bool isAssemblyAiStreamingHost(const QString &host) {
	const QString clean = host.trimmed().toLower();
	return clean == QStringLiteral("streaming.assemblyai.com") ||
		(clean.endsWith(QStringLiteral(".assemblyai.com")) &&
		 clean.startsWith(QStringLiteral("streaming.")));
}

bool isAssemblyAiStreamingHost(const QUrl &url) {
	return isAssemblyAiStreamingHost(url.host());
}

bool isAssemblyAiLlmGatewayHost(const QString &host) {
	const QString clean = host.trimmed().toLower();
	return clean == QStringLiteral("llm-gateway.assemblyai.com") ||
		(clean.endsWith(QStringLiteral(".assemblyai.com")) &&
		 clean.startsWith(QStringLiteral("llm-gateway.")));
}

bool isAssemblyAiLlmGatewayHost(const QUrl &url) {
	return isAssemblyAiLlmGatewayHost(url.host());
}

bool isVolcengineArkHost(const QString &host) {
	const QString clean = host.trimmed().toLower();
	return clean == QStringLiteral("ark.volces.com") ||
		(clean.endsWith(QStringLiteral(".volces.com")) &&
		 (clean.startsWith(QStringLiteral("ark.")) ||
		  clean.startsWith(QStringLiteral("ark-")) ||
		  clean.contains(QStringLiteral(".ark."))));
}

bool isVolcengineArkHost(const QUrl &url) {
	return isVolcengineArkHost(url.host());
}

bool isVolcengineSpeechHost(const QString &host) {
	const QString clean = host.trimmed().toLower();
	if (isVolcengineArkHost(clean)) {
		return false;
	}
	return clean == QStringLiteral("openspeech.bytedance.com") ||
		clean.endsWith(QStringLiteral(".openspeech.bytedance.com")) ||
		clean == QStringLiteral("openspeech.volces.com") ||
		clean.endsWith(QStringLiteral(".openspeech.volces.com"));
}

bool isVolcengineSpeechHost(const QUrl &url) {
	return isVolcengineSpeechHost(url.host());
}

bool isElevenLabsAgentHost(const QString &host) {
	const QString clean = host.trimmed().toLower();
	return clean == QStringLiteral("elevenlabs.io") ||
		clean.endsWith(QStringLiteral(".elevenlabs.io"));
}

bool isElevenLabsAgentHost(const QUrl &url) {
	return isElevenLabsAgentHost(url.host());
}

bool isElevenLabsSingleUseToken(const QString &credential) {
	return credential.trimmed().startsWith(QStringLiteral("sutkn_"), Qt::CaseInsensitive);
}

bool isElevenLabsScribeModelId(const QString &modelId) {
	QString normalized = modelId.trimmed().toLower();
	const int slash = normalized.lastIndexOf(QLatin1Char('/'));
	if (slash >= 0 && slash + 1 < normalized.size()) {
		normalized = normalized.mid(slash + 1);
	}
	return normalized == QStringLiteral("scribe") ||
		normalized.startsWith(QStringLiteral("scribe_")) ||
		normalized.startsWith(QStringLiteral("scribe-"));
}

bool isElevenLabsScribeRealtimeModelId(const QString &modelId) {
	if (!isElevenLabsScribeModelId(modelId)) {
		return false;
	}
	const QString lower = modelId.trimmed().toLower();
	return lower.contains(QStringLiteral("realtime")) ||
		lower.contains(QStringLiteral("live"));
}

bool isElevenLabsScribeBatchModelId(const QString &modelId) {
	return isElevenLabsScribeModelId(modelId) &&
		!isElevenLabsScribeRealtimeModelId(modelId);
}

bool isXaiAgentHost(const QString &host) {
	const QString clean = host.trimmed().toLower();
	return clean == QStringLiteral("x.ai") ||
		clean.endsWith(QStringLiteral(".x.ai"));
}

bool isXaiAgentHost(const QUrl &url) {
	return isXaiAgentHost(url.host());
}

bool isXaiSttFormatSupportedLanguage(const QString &primaryLangLower) {
	const QString clean = primaryLangLower.trimmed().toLower();
	return clean == QStringLiteral("ar") ||
		clean == QStringLiteral("de") ||
		clean == QStringLiteral("en") ||
		clean == QStringLiteral("es") ||
		clean == QStringLiteral("fr") ||
		clean == QStringLiteral("ja") ||
		clean == QStringLiteral("pt") ||
		clean == QStringLiteral("ru") ||
		clean == QStringLiteral("sv") ||
		clean == QStringLiteral("vi") ||
		clean == QStringLiteral("zh");
}

QStringList parseXaiSttKeyterms(const QString &raw, int maxTotalChars) {
	QString normalized = raw;
	for (QChar &ch : normalized) {
		if (ch == QChar(0xFF0C) || ch == QLatin1Char(';') ||
			ch == QChar(0xFF1B) || ch == QLatin1Char('\r') || ch == QLatin1Char('\n')) {
			ch = QLatin1Char(',');
		}
	}
	QStringList out;
	QStringList seenLower;
	int totalChars = 0;
	const QStringList parts = normalized.split(QLatin1Char(','), Qt::SkipEmptyParts);
	for (const QString &part : parts) {
		QString term = part.trimmed();
		if (term.size() > 50) {
			term = term.left(50).trimmed();
		}
		if (term.isEmpty()) {
			continue;
		}
		const QString lower = term.toLower();
		if (seenLower.contains(lower)) {
			continue;
		}
		if (out.size() >= 100 || (maxTotalChars > 0 && totalChars + term.size() > maxTotalChars)) {
			break;
		}
		seenLower.push_back(lower);
		out.push_back(term);
		totalChars += term.size();
	}
	return out;
}

bool isSensitiveSpeechQueryParam(const QString &key) {
	const QString lower = key.trimmed().toLower();
	return lower == QStringLiteral("api_key") ||
		lower == QStringLiteral("apikey") ||
		lower == QStringLiteral("token") ||
		lower == QStringLiteral("access_token") ||
		lower == QStringLiteral("key") ||
		lower == QStringLiteral("secret") ||
		lower == QStringLiteral("authorization") ||
		lower == QStringLiteral("xi-api-key") ||
		lower == QStringLiteral("x-goog-api-key") ||
		lower == QStringLiteral("x-api-key") ||
		lower == QStringLiteral("x-api-access-key") ||
		lower == QStringLiteral("x-api-app-key");
}

AgentEndpointDecision evaluateAgentSpeechEndpoint(const QString &urlText) {
	AgentEndpointDecision decision;
	const QString trimmed = urlText.trimmed();
	if (trimmed.isEmpty()) {
		decision.reason = QStringLiteral("Endpoint URL is required.");
		return decision;
	}

	const QUrl url(trimmed, QUrl::StrictMode);
	if (!url.isValid() || url.isRelative()) {
		decision.reason = QStringLiteral("Invalid endpoint URL syntax.");
		return decision;
	}

	const QString scheme = url.scheme().toLower();
	const bool isHttp = (scheme == QStringLiteral("http") || scheme == QStringLiteral("https"));
	const bool isWs = (scheme == QStringLiteral("ws") || scheme == QStringLiteral("wss"));
	if (!isHttp && !isWs) {
		decision.reason = QStringLiteral("Only https, http (loopback), wss, or ws (loopback) endpoints are supported.");
		return decision;
	}

	if (!url.userInfo().isEmpty()) {
		decision.reason = QStringLiteral("Credentials must not be embedded in the endpoint URL.");
		return decision;
	}

	if (url.hasFragment()) {
		decision.reason = QStringLiteral("Endpoint URL must not include a fragment.");
		return decision;
	}

	if (url.hasQuery()) {
		const QUrlQuery query(url);
		const auto items = query.queryItems(QUrl::FullyDecoded);
		for (const auto &item : items) {
			if (isSensitiveSpeechQueryParam(item.first)) {
				decision.reason = QStringLiteral("Credentials must not be passed in URL query parameters.");
				return decision;
			}
		}
	}

	const QString host = url.host();
	if (host.isEmpty()) {
		decision.reason = QStringLiteral("Endpoint URL must specify a host.");
		return decision;
	}

	if (!hasSafeServicePath(url)) {
		decision.reason = QStringLiteral("Endpoint URL contains an unsafe path.");
		return decision;
	}

	const bool loopback = isAgentLoopbackHost(host);
	const bool plaintextScheme = (scheme == QStringLiteral("http") || scheme == QStringLiteral("ws"));
	if (plaintextScheme && !loopback && !isDebugHttpTransportEnabled()) {
		decision.reason = QStringLiteral("TLS (https/wss) is required for non-local speech endpoints.");
		return decision;
	}

	QUrl normalized = url;
	normalized.setScheme(scheme);
	normalized.setHost(host.toLower());
	if (((scheme == QStringLiteral("https") || scheme == QStringLiteral("wss")) && normalized.port() == 443) ||
		((scheme == QStringLiteral("http") || scheme == QStringLiteral("ws")) && normalized.port() == 80)) {
		normalized.setPort(-1);
	}
	QString clean = normalized.toString(QUrl::FullyEncoded);
	if (!normalized.hasQuery()) {
		while (clean.endsWith(QLatin1Char('/')) && normalized.path() != QStringLiteral("/")) {
			clean.chop(1);
		}
	}
	decision.allowed = true;
	decision.loopbackPlaintext = (plaintextScheme && loopback);
	decision.normalizedUrl = QUrl(clean, QUrl::StrictMode);
	return decision;
}

AgentSpeechProtocolMode resolveEffectiveSpeechProtocol(
		AgentSpeechProtocolMode configuredMode,
		const QString &sttBaseUrl,
		const QString &chatBaseUrl,
		const QString &modelId) {
	if (configuredMode != AgentSpeechProtocolMode::Auto) {
		return configuredMode;
	}

	const QString effectiveUrl = sttBaseUrl.trimmed().isEmpty()
		? chatBaseUrl.trimmed()
		: sttBaseUrl.trimmed();
	const QUrl url(effectiveUrl, QUrl::StrictMode);
	const QString scheme = url.isValid() ? url.scheme().toLower() : QString();
	const QString host = url.isValid() ? url.host().toLower() : QString();
	const QString path = url.isValid() ? url.path().toLower() : QString();
	const bool wsScheme = (scheme == QStringLiteral("wss") || scheme == QStringLiteral("ws"));

	QString model = modelId.trimmed().toLower();
	const int slash = model.lastIndexOf(QLatin1Char('/'));
	if (slash >= 0 && slash + 1 < model.size()) {
		model = model.mid(slash + 1);
	}

	if (isDeepgramAgentHost(host)) {
		return AgentSpeechProtocolMode::DeepgramWs;
	}
	if (isAssemblyAiStreamingHost(host) ||
		(wsScheme && isAssemblyAiAgentHost(host) && path.contains(QStringLiteral("/v3/ws")))) {
		return AgentSpeechProtocolMode::AssemblyAiV3Ws;
	}
	if (isVolcengineSpeechHost(host) || path.contains(QStringLiteral("/sauc/"))) {
		return AgentSpeechProtocolMode::VolcengineBigModelWs;
	}
	if (isElevenLabsScribeRealtimeModelId(model)) {
		return AgentSpeechProtocolMode::ElevenLabsScribeWs;
	}
	if (isElevenLabsAgentHost(host) || path.contains(QStringLiteral("/speech-to-text/realtime"))) {
		if (!wsScheme && !path.contains(QStringLiteral("/realtime")) && isElevenLabsScribeBatchModelId(model)) {
			return AgentSpeechProtocolMode::Auto;
		}
		return AgentSpeechProtocolMode::ElevenLabsScribeWs;
	}
	const bool isXaiSttPath = path == QStringLiteral("/v1/stt") ||
		path == QStringLiteral("/v1/stt/") ||
		path == QStringLiteral("/stt") ||
		path == QStringLiteral("/stt/");
	if (wsScheme && (isXaiSttPath ||
		(isXaiAgentHost(host) && !path.contains(QStringLiteral("/realtime"))))) {
		return AgentSpeechProtocolMode::XaiSttWs;
	}
	if (isGeminiLiveTranscribeModelId(model) ||
		path.contains(QStringLiteral("bidigeneratecontent"))) {
		return AgentSpeechProtocolMode::GeminiLiveWs;
	}
	if (isGoogleGeminiAgentHost(host)) {
		if (!wsScheme && isGeminiBatchTranscribeModelId(model)) {
			return AgentSpeechProtocolMode::Auto;
		}
		if (wsScheme || model.isEmpty() ||
			model.startsWith(QStringLiteral("gemini-live")) ||
			(model.startsWith(QStringLiteral("gemini-")) &&
			 (model.endsWith(QStringLiteral("-live")) ||
			  model.contains(QStringLiteral("-live-"))))) {
			return AgentSpeechProtocolMode::GeminiLiveWs;
		}
		return AgentSpeechProtocolMode::Auto;
	}
	if (isDashScopeAgentHost(host)) {
		if (path.contains(QStringLiteral("/api-ws/v1/inference")) ||
			model.startsWith(QStringLiteral("paraformer-realtime")) ||
			model.startsWith(QStringLiteral("fun-asr-realtime")) ||
			model.startsWith(QStringLiteral("gummy-realtime")) ||
			(model.contains(QStringLiteral("qwen")) &&
			 model.contains(QStringLiteral("asr")) &&
			 (model.contains(QStringLiteral("stream")) ||
			  model.endsWith(QStringLiteral("-message"))))) {
			return AgentSpeechProtocolMode::DashScopeInferenceWs;
		}
		if (path.contains(QStringLiteral("/api-ws/v1/realtime")) ||
			(model.contains(QStringLiteral("qwen")) &&
			 model.contains(QStringLiteral("asr")) &&
			 model.contains(QStringLiteral("realtime")))) {
			return AgentSpeechProtocolMode::DashScopeQwenRealtimeWs;
		}
		return AgentSpeechProtocolMode::Auto;
	}

	if (wsScheme && path.contains(QStringLiteral("/realtime"))) {
		return AgentSpeechProtocolMode::OpenAiRealtimeWs;
	}
	if (!model.contains(QStringLiteral("-diarize")) &&
		(model == QStringLiteral("gpt-4o-transcribe") ||
		 model == QStringLiteral("gpt-4o-mini-transcribe") ||
		 model.startsWith(QStringLiteral("gpt-4o-transcribe-")) ||
		 model.startsWith(QStringLiteral("gpt-4o-mini-transcribe-")) ||
		 model.contains(QStringLiteral("-live-transcribe")) ||
		 model.contains(QStringLiteral("-realtime-whisper")))) {
		return AgentSpeechProtocolMode::OpenAiRealtimeWs;
	}
	return AgentSpeechProtocolMode::Auto;
}

bool isGroqApiKey(const QString &apiKey) {
	return apiKey.trimmed().startsWith(QStringLiteral("gsk_"), Qt::CaseInsensitive);
}

AgentKeyEndpointMismatch evaluateKeyEndpointCompatibility(
		const QString &apiKey,
		const QString &endpointUrlOrHost) {
	const QString cleanKey = apiKey.trimmed();
	const QString rawTarget = endpointUrlOrHost.trimmed();
	if (cleanKey.isEmpty() || rawTarget.isEmpty()) {
		return AgentKeyEndpointMismatch::None;
	}
	QString host = rawTarget;
	if (rawTarget.contains(QStringLiteral("://"))) {
		const QUrl url(rawTarget);
		if (!url.isValid()) {
			return AgentKeyEndpointMismatch::None;
		}
		host = url.host();
	}
	host = host.trimmed().toLower();
	if (isGroqApiKey(cleanKey) && !isGroqAgentHost(host) && !isAgentLoopbackHost(host)) {
		return AgentKeyEndpointMismatch::GroqKeyOnNonGroqHost;
	}
	if (!isDashScopeAgentHost(host)) {
		return AgentKeyEndpointMismatch::None;
	}
	const bool planKey = isBailianPlanApiKey(cleanKey);
	const bool planHost = isBailianPlanAgentHost(host);
	if (planKey && !planHost) {
		return AgentKeyEndpointMismatch::BailianPlanKeyOnStandardHost;
	}
	if (!planKey && planHost && cleanKey.startsWith(QStringLiteral("sk-"), Qt::CaseInsensitive)) {
		return AgentKeyEndpointMismatch::StandardKeyOnBailianPlanHost;
	}
	return AgentKeyEndpointMismatch::None;
}

QString redactEmbeddedApiKeys(const QString &text) {
	if (text.isEmpty()) {
		return text;
	}
	auto isTokenChar = [](QChar ch) {
		return ch.isLetterOrNumber() || ch == QLatin1Char('_') || ch == QLatin1Char('-');
	};
	QString out;
	out.reserve(text.size());
	int i = 0;
	const int n = text.size();
	while (i < n) {
		const bool atBoundary = (i == 0) || !isTokenChar(text.at(i - 1));
		if (atBoundary) {
			const QStringView tail = QStringView(text).mid(i);
			int prefixLen = 0;
			if (tail.startsWith(QLatin1String("sk-"), Qt::CaseInsensitive) ||
				tail.startsWith(QLatin1String("sk_"), Qt::CaseInsensitive)) {
				prefixLen = 3;
			} else if (tail.startsWith(QLatin1String("gsk_"), Qt::CaseInsensitive) ||
					   tail.startsWith(QLatin1String("xai-"), Qt::CaseInsensitive) ||
					   tail.startsWith(QLatin1String("AIza"), Qt::CaseSensitive)) {
				prefixLen = 4;
			} else if (tail.startsWith(QLatin1String("sutkn_"), Qt::CaseInsensitive)) {
				prefixLen = 6;
			}
			if (prefixLen > 0) {
				int end = i + prefixLen;
				while (end < n && isTokenChar(text.at(end))) {
					++end;
				}
				if (end - (i + prefixLen) >= 12) {
					out.append(QStringLiteral("[redacted-key]"));
					i = end;
					continue;
				}
			}
		}
		out.append(text.at(i));
		++i;
	}
	return out;
}

QString agentSpeechModelKindToken(AgentSpeechModelKind kind) {
	switch (kind) {
	case AgentSpeechModelKind::SyncMultipart:
		return QStringLiteral("sync-multipart");
	case AgentSpeechModelKind::SyncChatInputAudio:
		return QStringLiteral("sync-chat-input-audio");
	case AgentSpeechModelKind::AsyncFiletrans:
		return QStringLiteral("async-filetrans");
	case AgentSpeechModelKind::RealtimeStream:
		return QStringLiteral("realtime-stream");
	case AgentSpeechModelKind::TtsOnly:
		return QStringLiteral("tts-only");
	case AgentSpeechModelKind::AudioUnderstanding:
		return QStringLiteral("audio-understanding");
	case AgentSpeechModelKind::NotSpeech:
	default:
		return QStringLiteral("not-speech");
	}
}

bool hasDeclaredAudioInputModality(const AgentModelCapabilities &caps) {
	if (caps.modalitySource != AgentModelCapabilitySource::ServerMetadata) {
		return false;
	}
	const bool audioIn = std::any_of(
		caps.inputModalities.cbegin(),
		caps.inputModalities.cend(),
		[](const QString &m) {
			return m == QStringLiteral("audio") || m == QStringLiteral("speech");
		});
	if (!audioIn) {
		return false;
	}
	if (caps.outputModalities.isEmpty()) {
		return true;
	}
	bool hasTextOut = false;
	bool hasAudioOut = false;
	for (const QString &m : caps.outputModalities) {
		if (m == QStringLiteral("text")) {
			hasTextOut = true;
		} else if (m == QStringLiteral("audio") || m == QStringLiteral("speech")) {
			hasAudioOut = true;
		}
	}
	return hasTextOut && !hasAudioOut;
}

// Single classification entry point for speech-recognition model families: transport mode, catalog visibility, and local microphone dictation eligibility.
// Catalog filtering, default model selection, and pre-request gating all read from here instead of maintaining separate name blacklists.
// endpointHost only affects protocol selection; unknown names fall back per endpoint so custom/self-hosted STT is not rejected locally.
AgentSpeechModelInfo classifySpeechModel(
		const QString &modelId,
		const QString &endpointHost,
		const AgentModelCapabilities &caps) {
	AgentSpeechModelInfo info;
	QString normalized = modelId.trimmed().toLower();
	if (normalized.isEmpty()) {
		return info;
	}
	const int slash = normalized.lastIndexOf(QLatin1Char('/'));
	if (slash >= 0 && slash + 1 < normalized.size()) {
		normalized = normalized.mid(slash + 1);
	}
	const bool dashscope = isDashScopeAgentHost(endpointHost);
	const bool volcengineArk = isVolcengineArkHost(endpointHost);
	const bool serverAudioToText = hasDeclaredAudioInputModality(caps);

	if ((normalized.contains(QStringLiteral("tts")) ||
		normalized.startsWith(QStringLiteral("cosyvoice")) ||
		normalized.startsWith(QStringLiteral("speech-")) ||
		normalized.contains(QStringLiteral("-speech")) ||
		normalized.startsWith(QStringLiteral("eleven_"))) &&
		!serverAudioToText) {
		info.kind = AgentSpeechModelKind::TtsOnly;
		return info;
	}

	const bool openAiTranscribe = normalized.startsWith(QStringLiteral("whisper")) ||
		normalized.contains(QStringLiteral("-whisper")) ||
		normalized.contains(QStringLiteral("-transcribe"));
	const bool qwenAsr = normalized.startsWith(QStringLiteral("qwen3-asr")) ||
		(normalized.contains(QStringLiteral("qwen")) && normalized.contains(QStringLiteral("asr")));
	const bool genericAsr = normalized.endsWith(QStringLiteral("-asr")) ||
		normalized.contains(QStringLiteral("-asr-")) ||
		normalized.startsWith(QStringLiteral("asr-"));
	// fun-asr / paraformer / sensevoice are async file-URL tasks only on DashScope hosts;
	// on non-DashScope compatible servers such as SiliconFlow, FunASR, and Xinference they are synchronous multipart ASR.
	const bool sharedAsrFamily = normalized.startsWith(QStringLiteral("fun-asr")) ||
		normalized.startsWith(QStringLiteral("paraformer")) ||
		normalized.startsWith(QStringLiteral("sensevoice"));
	const bool teleSpeechAsr = normalized == QStringLiteral("telespeechasr") ||
		normalized.startsWith(QStringLiteral("telespeechasr-")) ||
		normalized.startsWith(QStringLiteral("telespeech-asr"));
	const bool xaiStt = normalized == QStringLiteral("grok-stt") ||
		normalized.startsWith(QStringLiteral("grok-stt-")) ||
		normalized.startsWith(QStringLiteral("grok-voice-transcribe"));
	const bool elevenLabsScribe = isElevenLabsScribeModelId(normalized);
	const bool elevenLabsScribeRealtime = isElevenLabsScribeRealtimeModelId(normalized);
	const bool geminiTranscribe = isGeminiTranscribeModelId(normalized);
	const bool geminiLiveTranscribe = isGeminiLiveTranscribeModelId(normalized);
	const bool dashScopeAsyncOnly = dashscope && sharedAsrFamily;
	const bool dedicatedAsr = openAiTranscribe || qwenAsr || genericAsr ||
		sharedAsrFamily || teleSpeechAsr || xaiStt || elevenLabsScribe ||
		geminiTranscribe;

	// Dedicated realtime streaming ASR models may enter the speech model catalog for WebSocket streaming selection (catalogMember = dedicatedAsr),
	// while usableForDictation stays false to prevent explicit HTTP protocols from sending synchronous short-audio requests by mistake;
	// non-dedicated ASR realtime models (such as -livetranslate / -s2s- / omni-realtime) remain excluded from the catalog.
	if (normalized.contains(QStringLiteral("-realtime")) ||
		normalized.contains(QStringLiteral("_realtime")) ||
		normalized.contains(QStringLiteral("-live-transcribe")) ||
		normalized.contains(QStringLiteral("-stream")) ||
		normalized.startsWith(QStringLiteral("stream-")) ||
		elevenLabsScribeRealtime ||
		geminiLiveTranscribe ||
		(qwenAsr && normalized.endsWith(QStringLiteral("-message"))) ||
		normalized.contains(QStringLiteral("-s2s-")) ||
		normalized.contains(QStringLiteral("-livetranslate"))) {
		info.kind = AgentSpeechModelKind::RealtimeStream;
		info.dedicatedAsr = dedicatedAsr;
		info.catalogMember = dedicatedAsr;
		return info;
	}
	if (normalized.contains(QStringLiteral("-filetrans")) ||
		normalized.contains(QStringLiteral("-async")) ||
		dashScopeAsyncOnly) {
		info.kind = AgentSpeechModelKind::AsyncFiletrans;
		info.dedicatedAsr = true;
		return info;
	}

	const bool qwenAudioOrOmni = !qwenAsr &&
		(normalized == QStringLiteral("qwen-audio") ||
			normalized.startsWith(QStringLiteral("qwen-audio-")) ||
			normalized == QStringLiteral("qwen2-audio") ||
			normalized.startsWith(QStringLiteral("qwen2-audio-")) ||
			normalized.contains(QStringLiteral("-omni")) ||
			normalized.startsWith(QStringLiteral("omni-")));
	if (qwenAudioOrOmni && !serverAudioToText) {
		info.kind = AgentSpeechModelKind::AudioUnderstanding;
		return info;
	}

	const bool doubaoSeedAudio =
		normalized == QStringLiteral("doubao-seed-2-1-lite") ||
		normalized.startsWith(QStringLiteral("doubao-seed-2-1-lite-")) ||
		normalized == QStringLiteral("doubao-seed-2-0-lite") ||
		normalized.startsWith(QStringLiteral("doubao-seed-2-0-lite-")) ||
		normalized == QStringLiteral("doubao-seed-2-0-mini") ||
		normalized.startsWith(QStringLiteral("doubao-seed-2-0-mini-"));

	info.usableForDictation = true;
	info.dedicatedAsr = dedicatedAsr;
	info.catalogMember = info.dedicatedAsr || serverAudioToText || doubaoSeedAudio;

	if (openAiTranscribe || sharedAsrFamily || teleSpeechAsr || xaiStt || elevenLabsScribe) {
		info.kind = AgentSpeechModelKind::SyncMultipart;
	} else if (qwenAsr || qwenAudioOrOmni || doubaoSeedAudio ||
		((dashscope || volcengineArk) && (genericAsr || serverAudioToText))) {
		info.kind = AgentSpeechModelKind::SyncChatInputAudio;
	} else if (genericAsr || serverAudioToText) {
		info.kind = AgentSpeechModelKind::SyncMultipart;
	} else {
		info.kind = (dashscope || volcengineArk)
			? AgentSpeechModelKind::SyncChatInputAudio
			: AgentSpeechModelKind::SyncMultipart;
	}
	return info;
}

static QString fallbackDefaultSpeechModelForHost(const QString &hostLower) {
	if (isDeepgramAgentHost(hostLower)) {
		return QStringLiteral("nova-3");
	}
	if (isAssemblyAiStreamingHost(hostLower)) {
		return QStringLiteral("assemblyai-stt-3-7-realtime");
	}
	if (isVolcengineSpeechHost(hostLower)) {
		return QStringLiteral("bigmodel");
	}
	if (isVolcengineArkHost(hostLower)) {
		return QStringLiteral("doubao-seed-2-1-lite-260915");
	}
	if (isElevenLabsAgentHost(hostLower)) {
		return QStringLiteral("scribe_v3");
	}
	if (isXaiAgentHost(hostLower)) {
		return QStringLiteral("grok-voice-transcribe-2.0");
	}
	if (isGoogleGeminiAgentHost(hostLower)) {
		return QStringLiteral("gemini-3.5-transcribe");
	}
	if (isGroqAgentHost(hostLower)) {
		return QStringLiteral("whisper-large-v3-turbo");
	}
	if (isOpenAiAgentHost(hostLower)) {
		return QStringLiteral("gpt-transcribe");
	}
	if (isSiliconFlowAgentHost(hostLower)) {
		return QStringLiteral("FunAudioLLM/SenseVoiceSmall");
	}
	if (isDashScopeAgentHost(hostLower)) {
		return QStringLiteral("qwen3-asr-flash");
	}
	return QStringLiteral("whisper-1");
}

QString pickDefaultSpeechModelFromCatalog(
		const QStringList &catalog,
		const QString &hostLower,
		const QHash<QString, AgentModelCapabilities> &caps) {
	if (catalog.isEmpty()) return fallbackDefaultSpeechModelForHost(hostLower);
	const QStringList preferred = [&]() -> QStringList {
		if (isGroqAgentHost(hostLower)) {
			return {
				QStringLiteral("whisper-large-v3-turbo"),
				QStringLiteral("whisper-large-v3"),
			};
		}
		if (isSiliconFlowAgentHost(hostLower)) {
			return {
				QStringLiteral("FunAudioLLM/SenseVoiceSmall"),
				QStringLiteral("TeleAI/TeleSpeechASR"),
			};
		}
		if (isDashScopeAgentHost(hostLower)) {
			return {
				QStringLiteral("qwen3-asr-flash"),
			};
		}
		if (isVolcengineArkHost(hostLower)) {
			return {
				QStringLiteral("doubao-seed-2-1-lite-260915"),
				QStringLiteral("doubao-seed-2-0-lite-260428"),
				QStringLiteral("doubao-seed-2-0-mini-260428"),
			};
		}
		if (isXaiAgentHost(hostLower)) {
			return {
				QStringLiteral("grok-voice-transcribe-2.0"),
				QStringLiteral("grok-stt-2.0"),
				QStringLiteral("grok-stt"),
			};
		}
		if (isGoogleGeminiAgentHost(hostLower)) {
			return {
				QStringLiteral("gemini-3.5-transcribe"),
			};
		}
		return {
			QStringLiteral("gpt-transcribe"),
			QStringLiteral("gpt-4o-mini-transcribe"),
			QStringLiteral("gpt-4o-transcribe"),
			QStringLiteral("whisper-1"),
			QStringLiteral("whisper-large-v3-turbo"),
		};
	}();
	for (const QString &p : preferred) {
		for (const QString &m : catalog) {
			if (m.compare(p, Qt::CaseInsensitive) == 0 &&
				classifySpeechModel(m, hostLower, caps.value(m)).usableForDictation) {
				return m;
			}
		}
	}
	// Prefer dedicated synchronous recognition models; realtime streaming, async file transcription, and audio-understanding-only families are uniformly excluded by classifySpeechModel.
	for (const QString &m : catalog) {
		const AgentSpeechModelInfo info = classifySpeechModel(m, hostLower, caps.value(m));
		if (info.dedicatedAsr && info.usableForDictation) {
			return m;
		}
	}
	for (const QString &m : catalog) {
		const AgentSpeechModelInfo info = classifySpeechModel(m, hostLower, caps.value(m));
		if (info.catalogMember && info.usableForDictation) {
			return m;
		}
	}
	// When no usable synchronous dictation model exists in the catalog, never blindly pick the first item; fall back to a safe endpoint-specific default instead.
	return fallbackDefaultSpeechModelForHost(hostLower);
}

bool isSpeechSttAgentModelId(
		const QString &modelId,
		const QString &endpointHost) {
	return classifySpeechModel(modelId, endpointHost).catalogMember;
}

bool isNonChatAgentModelId(const QString &modelId) {
	QString normalized = modelId.trimmed().toLower();
	if (normalized.isEmpty()) {
		return false;
	}
	const int slash = normalized.lastIndexOf(QLatin1Char('/'));
	if (slash >= 0 && slash + 1 < normalized.size()) {
		normalized = normalized.mid(slash + 1);
	}

	// Embeddings & rerankers
	if (normalized.contains(QStringLiteral("embedding")) ||
		normalized.contains(QStringLiteral("rerank")) ||
		normalized.startsWith(QStringLiteral("bge-")) ||
		normalized.contains(QStringLiteral("-embed-")) ||
		normalized.endsWith(QStringLiteral("-embed"))) {
		return true;
	}

	// Image / video / music generation
	if (normalized.endsWith(QStringLiteral("-image")) ||
		normalized.contains(QStringLiteral("-image-")) ||
		normalized.startsWith(QStringLiteral("wanx")) ||
		normalized.startsWith(QStringLiteral("wan2.")) ||
		normalized.startsWith(QStringLiteral("z-image")) ||
		normalized.startsWith(QStringLiteral("dall-e")) ||
		normalized.startsWith(QStringLiteral("cogview")) ||
		normalized.startsWith(QStringLiteral("seedream")) ||
		normalized.startsWith(QStringLiteral("imagen")) ||
		normalized == QStringLiteral("veo") ||
		normalized.startsWith(QStringLiteral("veo-")) ||
		normalized == QStringLiteral("lyria") ||
		normalized.startsWith(QStringLiteral("lyria-"))) {
		return true;
	}

	// Gemini Live API / non-generateContent specialized models
	if (normalized == QStringLiteral("aqa") ||
		normalized.startsWith(QStringLiteral("gemini-live")) ||
		(normalized.startsWith(QStringLiteral("gemini-")) &&
			(normalized.endsWith(QStringLiteral("-live")) ||
			 normalized.contains(QStringLiteral("-live-")))) ||
		normalized.startsWith(QStringLiteral("deep-research-"))) {
		return true;
	}

	// Speech / ASR / TTS / Realtime audio-to-audio
	if (normalized.endsWith(QStringLiteral("-tts")) ||
		normalized.contains(QStringLiteral("-tts-")) ||
		normalized.startsWith(QStringLiteral("tts-")) ||
		normalized.endsWith(QStringLiteral("-asr")) ||
		normalized.contains(QStringLiteral("-asr-")) ||
		normalized.startsWith(QStringLiteral("asr-")) ||
		normalized.startsWith(QStringLiteral("fun-asr")) ||
		normalized.startsWith(QStringLiteral("cosyvoice")) ||
		normalized.startsWith(QStringLiteral("paraformer")) ||
		normalized.startsWith(QStringLiteral("sensevoice")) ||
		normalized.startsWith(QStringLiteral("scribe_")) ||
		normalized.startsWith(QStringLiteral("scribe-")) ||
		normalized.startsWith(QStringLiteral("eleven_")) ||
		normalized == QStringLiteral("telespeechasr") ||
		normalized.startsWith(QStringLiteral("telespeechasr-")) ||
		normalized.startsWith(QStringLiteral("telespeech-asr")) ||
		normalized.startsWith(QStringLiteral("speech-")) ||
		normalized.contains(QStringLiteral("-speech")) ||
		normalized.startsWith(QStringLiteral("whisper")) ||
		normalized.contains(QStringLiteral("-whisper")) ||
		normalized.contains(QStringLiteral("-transcribe")) ||
		normalized.startsWith(QStringLiteral("qwen3-asr")) ||
		normalized.contains(QStringLiteral("-realtime")) ||
		normalized.contains(QStringLiteral("-s2s-")) ||
		normalized == QStringLiteral("qwen-audio") ||
		normalized.startsWith(QStringLiteral("qwen-audio-")) ||
		normalized == QStringLiteral("qwen2-audio") ||
		normalized.startsWith(QStringLiteral("qwen2-audio-"))) {
		return true;
	}

	// Specialized OCR / MT / LiveTranslate
	if (normalized.endsWith(QStringLiteral("-ocr")) ||
		normalized.contains(QStringLiteral("-ocr-")) ||
		normalized.contains(QStringLiteral("-livetranslate")) ||
		normalized.startsWith(QStringLiteral("qwen-mt-"))) {
		return true;
	}

	return false;
}

QString detectSupportedAgentImageMimeByMagic(const QByteArray &bytes) {
	if (bytes.size() >= 8 && std::memcmp(bytes.constData(), "\x89PNG\r\n\x1a\n", 8) == 0) {
		return QStringLiteral("image/png");
	}
	if (bytes.size() >= 3 &&
		static_cast<unsigned char>(bytes[0]) == 0xFF &&
		static_cast<unsigned char>(bytes[1]) == 0xD8 &&
		static_cast<unsigned char>(bytes[2]) == 0xFF) {
		return QStringLiteral("image/jpeg");
	}
	if (bytes.size() >= 12 &&
		std::memcmp(bytes.constData(), "RIFF", 4) == 0 &&
		std::memcmp(bytes.constData() + 8, "WEBP", 4) == 0) {
		return QStringLiteral("image/webp");
	}
	if (bytes.size() >= 6 &&
		(std::memcmp(bytes.constData(), "GIF87a", 6) == 0 ||
		 std::memcmp(bytes.constData(), "GIF89a", 6) == 0)) {
		return QStringLiteral("image/gif");
	}
	return {};
}

bool inferVisionSupportByNormalizedId(const QString &normalized) {
	if (normalized.contains(QStringLiteral("-vl")) ||
		normalized.startsWith(QStringLiteral("vl-")) ||
		normalized.contains(QStringLiteral("_vl")) ||
		normalized.contains(QStringLiteral("vision")) ||
		normalized.contains(QStringLiteral("omni")) ||
		normalized.contains(QStringLiteral("multimodal")) ||
		normalized.contains(QStringLiteral("pixtral")) ||
		normalized.contains(QStringLiteral("llava")) ||
		normalized.contains(QStringLiteral("minicpm-v")) ||
		normalized.contains(QStringLiteral("internvl")) ||
		normalized.contains(QStringLiteral("molmo")) ||
		normalized.startsWith(QStringLiteral("qvq"))) {
		return true;
	}

	if (normalized.startsWith(QStringLiteral("gpt-4o")) ||
		normalized.startsWith(QStringLiteral("chatgpt-4o")) ||
		normalized.startsWith(QStringLiteral("gpt-4-turbo")) ||
		normalized.startsWith(QStringLiteral("gpt-4.1")) ||
		normalized.startsWith(QStringLiteral("gpt-4.5")) ||
		normalized.startsWith(QStringLiteral("gpt-5")) ||
		normalized == QStringLiteral("o1") ||
		(normalized.startsWith(QStringLiteral("o1-")) &&
			!normalized.startsWith(QStringLiteral("o1-mini")) &&
			!normalized.startsWith(QStringLiteral("o1-preview"))) ||
		normalized == QStringLiteral("o3") ||
		(normalized.startsWith(QStringLiteral("o3-")) &&
			!normalized.startsWith(QStringLiteral("o3-mini"))) ||
		normalized == QStringLiteral("o4") ||
		normalized.startsWith(QStringLiteral("o4-"))) {
		return true;
	}

	if (normalized.startsWith(QStringLiteral("gemini-1.5")) ||
		normalized.startsWith(QStringLiteral("gemini-2")) ||
		normalized.startsWith(QStringLiteral("gemini-3")) ||
		normalized.startsWith(QStringLiteral("gemini-4")) ||
		normalized.startsWith(QStringLiteral("gemini-pro-vision")) ||
		normalized.startsWith(QStringLiteral("gemma-3"))) {
		return true;
	}

	if (normalized.startsWith(QStringLiteral("claude-3")) ||
		normalized.startsWith(QStringLiteral("claude-4")) ||
		normalized.startsWith(QStringLiteral("claude-5")) ||
		normalized.startsWith(QStringLiteral("claude-sonnet-4")) ||
		normalized.startsWith(QStringLiteral("claude-opus-4")) ||
		normalized.startsWith(QStringLiteral("claude-haiku-4"))) {
		return true;
	}

	if (normalized.startsWith(QStringLiteral("glm-4v")) ||
		normalized.startsWith(QStringLiteral("glm-4.1v")) ||
		normalized.startsWith(QStringLiteral("glm-4.5v")) ||
		normalized.startsWith(QStringLiteral("glm-4.6v")) ||
		normalized.startsWith(QStringLiteral("glm-5v")) ||
		normalized.startsWith(QStringLiteral("qwen-vl")) ||
		normalized.startsWith(QStringLiteral("qwen2-vl")) ||
		normalized.startsWith(QStringLiteral("qwen2.5-vl")) ||
		normalized.startsWith(QStringLiteral("qwen3-vl")) ||
		normalized.startsWith(QStringLiteral("kimi-latest")) ||
		normalized.startsWith(QStringLiteral("kimi-k2.5")) ||
		normalized.startsWith(QStringLiteral("kimi-k3")) ||
		normalized.startsWith(QStringLiteral("step-1v")) ||
		normalized.startsWith(QStringLiteral("step-1o")) ||
		normalized.startsWith(QStringLiteral("step-3")) ||
		normalized.startsWith(QStringLiteral("doubao-seed-")) ||
		normalized.startsWith(QStringLiteral("grok-4"))) {
		return true;
	}

	return false;
}

int inferContextLengthByNormalizedId(const QString &normalized) {
	if (normalized.isEmpty()) {
		return 0;
	}
	if (normalized.startsWith(QStringLiteral("gemini-1.5")) ||
		normalized.startsWith(QStringLiteral("gemini-2")) ||
		normalized.startsWith(QStringLiteral("gemini-3")) ||
		normalized.startsWith(QStringLiteral("gemini-4"))) {
		return 1000000;
	}
	if (normalized.startsWith(QStringLiteral("gpt-4.1"))) {
		return 1047576;
	}
	if (normalized.startsWith(QStringLiteral("gpt-5"))) {
		return 400000;
	}
	if (normalized == QStringLiteral("o1") || normalized.startsWith(QStringLiteral("o1-")) ||
		normalized == QStringLiteral("o3") || normalized.startsWith(QStringLiteral("o3-")) ||
		normalized == QStringLiteral("o4") || normalized.startsWith(QStringLiteral("o4-"))) {
		return 200000;
	}
	if (normalized.startsWith(QStringLiteral("gpt-4o")) ||
		normalized.startsWith(QStringLiteral("chatgpt-4o")) ||
		normalized.startsWith(QStringLiteral("gpt-4-turbo")) ||
		normalized.startsWith(QStringLiteral("codex-"))) {
		return 128000;
	}
	if (normalized.startsWith(QStringLiteral("claude-3")) ||
		normalized.startsWith(QStringLiteral("claude-4")) ||
		normalized.startsWith(QStringLiteral("claude-5"))) {
		return 200000;
	}
	if (normalized.startsWith(QStringLiteral("doubao-seed-2-1"))) {
		return 1048576;
	}
	if (normalized.startsWith(QStringLiteral("doubao-seed-2-0")) ||
		normalized.startsWith(QStringLiteral("doubao-seed-1-6")) ||
		normalized.startsWith(QStringLiteral("doubao-seed-1-8"))) {
		return 262144;
	}
	if (normalized.startsWith(QStringLiteral("qwen3")) ||
		normalized.startsWith(QStringLiteral("qwen2.5")) ||
		normalized.startsWith(QStringLiteral("qwen-plus")) ||
		normalized.startsWith(QStringLiteral("qwen-max")) ||
		normalized.startsWith(QStringLiteral("qwen-turbo")) ||
		normalized.startsWith(QStringLiteral("qwq")) ||
		normalized.startsWith(QStringLiteral("glm-4")) ||
		normalized.startsWith(QStringLiteral("glm-5")) ||
		normalized.startsWith(QStringLiteral("kimi-"))) {
		return 131072;
	}
	if (normalized.startsWith(QStringLiteral("deepseek-"))) {
		return (normalized.contains(QStringLiteral("v3")) ||
			normalized.contains(QStringLiteral("v4")) ||
			normalized.contains(QStringLiteral("r1")) ||
			normalized.contains(QStringLiteral("reasoner")))
			? 131072
			: 65536;
	}
	if (normalized.startsWith(QStringLiteral("grok-3")) ||
		normalized.startsWith(QStringLiteral("grok-4"))) {
		return 131072;
	}
	return 0;
}

QString formatAgentContextWindowLabel(int tokens) {
	if (tokens <= 0) {
		return {};
	}
	if (tokens >= 1000000) {
		if (tokens % 1048576 == 0) {
			return QStringLiteral("%1M").arg(tokens / 1048576);
		}
		if (tokens % 1000000 == 0) {
			return QStringLiteral("%1M").arg(tokens / 1000000);
		}
		if (tokens >= 1047000 && tokens <= 1050000) {
			return QStringLiteral("1M");
		}
		return QStringLiteral("%1M").arg(QString::number(tokens / 1000000.0, 'f', 1));
	}
	if (tokens >= 1024) {
		if (tokens % 1024 == 0) {
			return QStringLiteral("%1K").arg(tokens / 1024);
		}
		return QStringLiteral("%1K").arg(qMax(1, qRound(tokens / 1000.0)));
	}
	return QString::number(tokens);
}

AgentModelCapabilities inferModelCapabilitiesById(const QString &modelId) {
	AgentModelCapabilities caps;
	caps.modelId = modelId.trimmed();
	if (caps.modelId.isEmpty() || isNonChatAgentModelId(caps.modelId)) {
		return caps;
	}

	QString normalized = caps.modelId.toLower();
	const int slash = normalized.lastIndexOf(QLatin1Char('/'));
	if (slash >= 0 && slash + 1 < normalized.size()) {
		normalized = normalized.mid(slash + 1);
	}
	if (normalized.startsWith(QStringLiteral("cmaas-"))) {
		normalized = normalized.mid(6);
	}

	const auto setSupported = [&](bool extra) {
		caps.supportsReasoningEffort = true;
		caps.source = AgentModelCapabilitySource::RuleInferred;
		caps.supportedEfforts = {
			AgentReasoningEffort::Low,
			AgentReasoningEffort::Medium,
			AgentReasoningEffort::High,
		};
		if (extra) {
			caps.supportedEfforts.push_back(AgentReasoningEffort::Extra);
		}
	};

	// OpenAI reasoning series: o1, o3, o4, gpt-5+, codex-mini
	if (normalized == QStringLiteral("o1") || normalized.startsWith(QStringLiteral("o1-")) ||
		normalized == QStringLiteral("o3") || normalized.startsWith(QStringLiteral("o3-")) ||
		normalized == QStringLiteral("o4") || normalized.startsWith(QStringLiteral("o4-")) ||
		normalized.startsWith(QStringLiteral("codex-"))) {
		setSupported(false);
	} else if (normalized.startsWith(QStringLiteral("gpt-5"))) {
		setSupported(true);
	} else if (normalized.startsWith(QStringLiteral("gemini-")) &&
		(normalized.contains(QStringLiteral("gemini-2.5")) ||
		 normalized.contains(QStringLiteral("gemini-3")) ||
		 normalized.contains(QStringLiteral("gemini-4")) ||
		 normalized.contains(QStringLiteral("thinking")))) {
		// Gemini 2.5+ / 3+ / 4+ / thinking variants
		setSupported(isGeminiXHighThinkingModelId(normalized));
	} else if (normalized.startsWith(QStringLiteral("claude-")) &&
		(normalized.contains(QStringLiteral("thinking")) ||
		 normalized.contains(QStringLiteral("3-7")) ||
		 normalized.contains(QStringLiteral("3.7")) ||
		 normalized.contains(QStringLiteral("-4")) ||
		 normalized.contains(QStringLiteral("4-")) ||
		 normalized.contains(QStringLiteral("4.")) ||
		 normalized.contains(QStringLiteral("-5")) ||
		 normalized.contains(QStringLiteral("5.")))) {
		// Claude 3.7 / 4+ / thinking variants
		setSupported(false);
	} else if (normalized.contains(QStringLiteral("deepseek-r1")) ||
		normalized.contains(QStringLiteral("deepseek-reasoner")) ||
		normalized.contains(QStringLiteral("deepseek-v3.2-think")) ||
		normalized.startsWith(QStringLiteral("deepseek-v4")) ||
		normalized.startsWith(QStringLiteral("qwq")) ||
		normalized.startsWith(QStringLiteral("qwen3")) ||
		normalized.contains(QStringLiteral("glm-z1")) ||
		normalized.startsWith(QStringLiteral("glm-4.5")) ||
		normalized.startsWith(QStringLiteral("glm-4.6")) ||
		normalized.startsWith(QStringLiteral("glm-4.7")) ||
		normalized.startsWith(QStringLiteral("glm-5")) ||
		normalized.startsWith(QStringLiteral("kimi-k2.5")) ||
		normalized.startsWith(QStringLiteral("kimi-k2.6")) ||
		normalized.startsWith(QStringLiteral("kimi-k2.7")) ||
		normalized.startsWith(QStringLiteral("kimi-k2.8")) ||
		normalized.startsWith(QStringLiteral("kimi-k3")) ||
		normalized.startsWith(QStringLiteral("minimax-m2.")) ||
		normalized.startsWith(QStringLiteral("minimax-m3")) ||
		normalized.startsWith(QStringLiteral("step-3.")) ||
		normalized.startsWith(QStringLiteral("step-5")) ||
		normalized.startsWith(QStringLiteral("mimo-v2.")) ||
		normalized.startsWith(QStringLiteral("ling-3.")) ||
		normalized.startsWith(QStringLiteral("doubao-seed-")) ||
		normalized.startsWith(QStringLiteral("grok-3-mini")) ||
		normalized.startsWith(QStringLiteral("grok-4")) ||
		normalized.contains(QStringLiteral("thinking"))) {
		// DeepSeek R1 / Reasoner / V3.2-think / V4, QwQ / Qwen3+, GLM Z1 / 4.5+ / 5+, Kimi K2.5+ / K3,
		// MiniMax M2.5+ / M3+, Step 3.7+ / 5+, MiMo V2.6+, Grok 3-mini / 4
		setSupported(false);
	}

	if (inferVisionSupportByNormalizedId(normalized)) {
		caps.supportsVision = true;
		caps.visionSource = AgentModelCapabilitySource::RuleInferred;
	}
	if (const int inferredCtx = inferContextLengthByNormalizedId(normalized); inferredCtx > 0) {
		caps.contextLengthTokens = inferredCtx;
		caps.contextLengthSource = AgentModelCapabilitySource::RuleInferred;
	}

	return caps;
}

} // namespace OpenMeeting
