// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/agent/streaming_asr_session.h"

#include "src/agent/streaming_asr_adapters.h"
#include "src/rtc/audio_resampler.h"

#include <algorithm>
#include <cmath>

namespace OpenMeeting {

std::vector<int16_t> resamplePcm16Mono(
		const int16_t *samples,
		size_t sampleCount,
		int inputSampleRate,
		int targetSampleRate) {
	return livekit::AudioResampler::resampleBuffer(
		samples, sampleCount, inputSampleRate, targetSampleRate, 1);
}

StreamingAsrIoRuntime &StreamingAsrIoRuntime::instance() {
	static StreamingAsrIoRuntime runtime;
	return runtime;
}

StreamingAsrIoRuntime::StreamingAsrIoRuntime()
	: _sslCtx(asio::ssl::context::tls_client) {
	_sslCtx.set_default_verify_paths();
	_sslCtx.set_verify_mode(asio::ssl::verify_peer);
}

StreamingAsrIoRuntime::~StreamingAsrIoRuntime() {
	_workGuard.reset();
	_ioCtx.stop();
	if (_worker.joinable()) {
		_worker.join();
	}
}

void StreamingAsrIoRuntime::ensureStarted() {
	std::call_once(_startOnce, [this] {
		_workGuard.emplace(asio::make_work_guard(_ioCtx));
		_worker = std::thread([this] {
			_ioCtx.run();
		});
	});
}

std::unique_ptr<IStreamingAsrSession> createStreamingAsrSession(const StreamingAsrConfig &config) {
	std::shared_ptr<BaseWsStreamingAsrSession> inner;
	switch (config.protocol) {
	case AgentSpeechProtocolMode::OpenAiRealtimeWs:
	case AgentSpeechProtocolMode::DashScopeQwenRealtimeWs:
		inner = std::make_shared<OpenAiRealtimeAsrSession>(config);
		break;
	case AgentSpeechProtocolMode::DashScopeInferenceWs:
		inner = std::make_shared<DashScopeInferenceAsrSession>(config);
		break;
	case AgentSpeechProtocolMode::DeepgramWs:
		inner = std::make_shared<DeepgramAsrSession>(config);
		break;
	case AgentSpeechProtocolMode::AssemblyAiV3Ws:
		inner = std::make_shared<AssemblyAiV3AsrSession>(config);
		break;
	case AgentSpeechProtocolMode::VolcengineBigModelWs:
		inner = std::make_shared<VolcengineSaucAsrSession>(config);
		break;
	case AgentSpeechProtocolMode::ElevenLabsScribeWs:
		inner = std::make_shared<ElevenLabsScribeAsrSession>(config);
		break;
	case AgentSpeechProtocolMode::XaiSttWs:
		inner = std::make_shared<XaiSttAsrSession>(config);
		break;
	case AgentSpeechProtocolMode::GeminiLiveWs:
		inner = std::make_shared<GeminiLiveAsrSession>(config);
		break;
	default:
		return nullptr;
	}
	return std::make_unique<StreamingAsrSessionHandle>(std::move(inner));
}

} // namespace OpenMeeting
