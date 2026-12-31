// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/agent/meeting_translator_service.h"

#include "src/agent/agent_coordinator.h"
#include "src/agent/openai_compatible_transport.h"
#include "src/media/audio_vad.h"
#include "src/rtc/audio_resampler.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QThread>

#include <algorithm>
#include <cmath>
#include <limits>

namespace OpenMeeting {
namespace {

constexpr int kTargetSampleRate = 16000;
constexpr int kMaxInFlightStt = 2;
constexpr int kMaxInFlightTranslate = 2;
constexpr size_t kMaxQueuedSttJobs = 6;
constexpr size_t kMaxQueuedTranslateJobs = 8;
constexpr int kMaxConsecutiveAuthFailures = 3;

constexpr size_t kStreamPreRollSamples = 4000;        // 250 ms @ 16 kHz
constexpr size_t kStreamWakePendingMaxSamples = 16000; // 1.0 s guard while wake hops thread
constexpr size_t kStreamWakeSpeechSamples = 960;       // 60 ms continuous speech
constexpr qint64 kStreamInterimThrottleMs = 250;       // 250 ms UI/broadcast throttle
constexpr int kStreamIdleCheckIntervalMs = 1000;
constexpr int kStreamDrainTimeoutMs = 1500;

DictationVadSegmenter::Config makeMeetingVadConfig(float thresholdDb, int silenceCommitMs) {
	DictationVadSegmenter::Config cfg;
	cfg.sampleRate = kTargetSampleRate;
	cfg.channels = 1;
	cfg.thresholdDb = std::clamp(thresholdDb, -60.0f, -15.0f);
	cfg.preRollMs = 200;
	cfg.silenceCommitMs = std::clamp(silenceCommitMs, 200, 3000);
	cfg.minSpeechMs = 240;
	cfg.maxUtteranceMs = 8000;
	return cfg;
}

bool isLikelyAuthError(const QString &err) {
	return err.contains(QStringLiteral("HTTP 401")) ||
		err.contains(QStringLiteral("HTTP 403")) ||
		err.contains(QStringLiteral("API key"), Qt::CaseInsensitive) ||
		err.contains(QStringLiteral("Unauthorized"), Qt::CaseInsensitive);
}

} // namespace

MeetingTranslatorService::MeetingTranslatorService(
		AgentCoordinator *agentCoordinator,
		MeetingCoordinator *meetingCoordinator,
		std::unique_ptr<IAgentSpeechTransport> speechTransport,
		std::unique_ptr<IAgentTransport> chatTransport,
		QObject *parent)
	: QObject(parent)
	, _agentCoordinator(agentCoordinator)
	, _meetingCoordinator(meetingCoordinator)
	, _speechTransport(speechTransport
		? std::move(speechTransport)
		: std::make_unique<OpenAiCompatibleSpeechTransport>())
	, _chatTransport(chatTransport
		? std::move(chatTransport)
		: std::make_unique<OpenAiCompatibleTransport>())
	, _callbackGate(QtCallbackGate<MeetingTranslatorService>::Create(this)) {
	_idleReapTimer.setInterval(kStreamIdleCheckIntervalMs);
	connect(&_idleReapTimer, &QTimer::timeout, this, &MeetingTranslatorService::reapIdleStreamingSessions);
	if (_agentCoordinator) {
		_agentProfileConn = connect(
			_agentCoordinator,
			&AgentCoordinator::profileChanged,
			this,
			&MeetingTranslatorService::handleAgentConfigChanged);
	}
	if (_meetingCoordinator) {
		connect(_meetingCoordinator, &QObject::destroyed, this, [this] { stop(); });
		connect(_meetingCoordinator, &MeetingCoordinator::localAudioMuteChanged, this, [this](bool muted) {
			if (_audio) _audio->localMuted.store(muted, std::memory_order_release);
		});
		connect(_meetingCoordinator, &MeetingCoordinator::stateChanged, this, [this] {
			if (_state == MeetingTranslatorState::Running && !isCurrentMeeting()) {
				stop();
			}
		});
	}
}

MeetingTranslatorService::~MeetingTranslatorService() {
	if (_agentProfileConn) {
		disconnect(_agentProfileConn);
		_agentProfileConn = {};
	}
	if (_callbackGate) _callbackGate->Revoke();
	_idleReapTimer.stop();
	stop();
}

QString MeetingTranslatorService::buildSpeechConfigSignature() const {
	if (!_agentCoordinator) {
		return {};
	}
	return QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8|%9|%10|%11|%12|%13|%14")
		.arg(static_cast<int>(_agentCoordinator->speechSourceMode()))
		.arg(_agentCoordinator->activeSpeechProfileId().trimmed())
		.arg(static_cast<int>(_agentCoordinator->effectiveDictationSpeechProtocol()))
		.arg(_agentCoordinator->dictationSttBaseUrl().trimmed())
		.arg(_agentCoordinator->profile().baseUrl.trimmed())
		.arg(_agentCoordinator->resolvedSpeechModel().trimmed())
		.arg(_agentCoordinator->dictationLanguage().trimmed())
		.arg(_agentCoordinator->dictationPrompt().trimmed())
		.arg(_agentCoordinator->dictationSttResourceId().trimmed())
		.arg(_agentCoordinator->dictationSttWorkspace().trimmed())
		.arg(_agentCoordinator->hasDictationApiKey() ? 1 : 0)
		.arg(_agentCoordinator->hasDictationAppKey() ? 1 : 0)
		.arg(_agentCoordinator->dictationVadThresholdDb())
		.arg(_agentCoordinator->dictationVadSilenceCommitMs());
}

void MeetingTranslatorService::syncVadConfigFromCoordinator(bool resetSpeakerVads) {
	if (!_audio) return;
	const float prevDb = _audio->vadThresholdDb.load(std::memory_order_acquire);
	const int prevSilence = _audio->vadSilenceCommitMs.load(std::memory_order_acquire);
	const float nextDb = _agentCoordinator
		? static_cast<float>(std::clamp(_agentCoordinator->dictationVadThresholdDb(), -60, -15))
		: -42.0f;
	const int nextSilence = _agentCoordinator
		? std::clamp(_agentCoordinator->dictationVadSilenceCommitMs(), 200, 3000)
		: 600;
	_audio->vadThresholdDb.store(nextDb, std::memory_order_release);
	_audio->vadSilenceCommitMs.store(nextSilence, std::memory_order_release);
	if (resetSpeakerVads && (prevDb != nextDb || prevSilence != nextSilence)) {
		std::lock_guard<std::mutex> lock(_audio->vadMutex);
		_audio->speakerVads.clear();
	}
}

void MeetingTranslatorService::handleAgentConfigChanged() {
	if (_state != MeetingTranslatorState::Running || !_agentCoordinator) {
		return;
	}
	syncVadConfigFromCoordinator(true);
	const QString nextSig = buildSpeechConfigSignature();
	if (nextSig == _activeSpeechConfigSignature) {
		return;
	}
	const bool wantStreaming = isStreamingSpeechProtocol(_agentCoordinator->effectiveDictationSpeechProtocol());
	const bool curStreaming = (_audio && _audio->streaming);
	if (wantStreaming != curStreaming) {
		start(_config);
	} else if (curStreaming) {
		_activeSpeechConfigSignature = nextSig;
		stopAllStreamingSessions();
	} else {
		_activeSpeechConfigSignature = nextSig;
	}
}

void MeetingTranslatorService::setStreamingAsrFactory(StreamingAsrFactory factory) {
	_streamingAsrFactory = std::move(factory);
}

bool MeetingTranslatorService::isBusy() const {
	return !_inFlightStt.isEmpty() ||
		!_inFlightTranslate.isEmpty() ||
		!_speakerPool.empty() ||
		!_drainingSessions.isEmpty();
}

void MeetingTranslatorService::updateActivityState() {
	const bool busyNow = isBusy();
	if (_lastBusyEmitted != busyNow) {
		_lastBusyEmitted = busyNow;
		emit activityChanged(busyNow);
	}
}

void MeetingTranslatorService::setLocalAudioSource(std::shared_ptr<livekit::AudioSource> source) {
	if (_localAudioSource == source) {
		return;
	}
	if (_localMicSubscription) {
		_localMicSubscription->disconnect();
		_localMicSubscription.reset();
	}
	_localAudioSource = std::move(source);
	if (_state == MeetingTranslatorState::Running) {
		bindLocalMicSubscription();
	}
}

bool MeetingTranslatorService::start(const MeetingTranslatorConfig &config) {
	if (_state == MeetingTranslatorState::Stopping || _state == MeetingTranslatorState::Starting) {
		return false;
	}
	const QPointer<MeetingTranslatorService> self(this);
	_config = config;
	_config.maxConcurrentStreamingAsr = std::clamp(_config.maxConcurrentStreamingAsr, 1, 8);
	_config.streamingIdleReleaseMs = std::clamp(_config.streamingIdleReleaseMs, 3000, 120000);
	_lastError.clear();
	_consecutiveFailures = 0;

	const auto failStart = [this, self](const QString &message) {
		_lastError = message;
		if (_state == MeetingTranslatorState::Running) {
			stopWithState(MeetingTranslatorState::Error);
		} else {
			setState(MeetingTranslatorState::Error);
		}
		if (self && _state == MeetingTranslatorState::Error) emit errorOccurred(message);
		return false;
	};

	if (!_meetingCoordinator || _meetingCoordinator->state() != MeetingState::InMeeting) {
		return failStart(QCoreApplication::translate(
			"MeetingUI", "Join a meeting before starting live translation."));
	}
	if (!_agentCoordinator) {
		return failStart(QCoreApplication::translate(
			"MeetingUI", "Copilot coordinator is unavailable."));
	}

	const AgentSpeechProtocolMode effectiveProto = _agentCoordinator->effectiveDictationSpeechProtocol();
	const bool wantStreaming = isStreamingSpeechProtocol(effectiveProto);

	if (wantStreaming) {
		QString cfgErr;
		(void)_agentCoordinator->buildStreamingAsrConfig(&cfgErr);
		if (!cfgErr.isEmpty()) {
			return failStart(cfgErr);
		}
	} else {
		QString sttKeyErr;
		(void)_agentCoordinator->loadApiKeyForSpeech(&sttKeyErr);
		if (!sttKeyErr.isEmpty()) {
			return failStart(sttKeyErr);
		}
		const QString sttUrl = _agentCoordinator->dictationSttBaseUrl().trimmed().isEmpty()
			? _agentCoordinator->profile().baseUrl.trimmed()
			: _agentCoordinator->dictationSttBaseUrl().trimmed();
		if (sttUrl.isEmpty()) {
			return failStart(QCoreApplication::translate(
				"MeetingUI", "Configure a Speech-to-Text (STT) or Copilot endpoint in Settings before starting live translation."));
		}
	}

	if (_config.translateEnabled && !_config.targetLanguage.trimmed().isEmpty()) {
		if (!_agentCoordinator->isTranslationTargetConfigured(
				_config.translationProfileId, _config.translationModelOverride)) {
			return failStart(QCoreApplication::translate(
				"MeetingUI", "Configure Copilot Base URL and Model in Settings to enable translation."));
		}
	}

	if (_state == MeetingTranslatorState::Running && isCurrentMeeting() &&
		_audio && _audio->streaming == wantStreaming) {
		syncVadConfigFromCoordinator(true);
		_activeSpeechConfigSignature = buildSpeechConfigSignature();
		if (wantStreaming) {
			evictOldestSpeakerStreamsIfNeeded(_config.maxConcurrentStreamingAsr);
		}
		if (!self || _state != MeetingTranslatorState::Running) return false;
		bindLocalMicSubscription();
		return true;
	}
	if (_state == MeetingTranslatorState::Running) {
		stop();
		if (!self || _state != MeetingTranslatorState::Stopped || !_meetingCoordinator) return false;
	}

	_meetingId = _meetingCoordinator->currentMeetingId();
	_meetingRoom = _meetingCoordinator->room();
	setState(MeetingTranslatorState::Starting);
	if (!self || _state != MeetingTranslatorState::Starting || !_meetingCoordinator) return false;
	const quint64 gen = _generation.fetch_add(1, std::memory_order_acq_rel) + 1;
	_audio = std::make_shared<AudioState>(gen, wantStreaming, _callbackGate);
	syncVadConfigFromCoordinator(false);
	stopAllStreamingSessions();
	_sttQueue.clear();

	unbindAudioSources();
	_remoteObserverId = _meetingCoordinator->addRemoteAudioFrameObserver(
		[weak = std::weak_ptr<AudioState>(_audio)](
				const QString &speakerIdentity,
				const QString &speakerName,
				const QString &trackSid,
				const livekit::AudioFrame &frame) {
			if (auto audio = weak.lock()) {
				audio->handleAudioFrame(speakerIdentity, speakerName, trackSid, false, frame);
			}
		});

	bindLocalMicSubscription();
	if (wantStreaming) {
		_idleReapTimer.start();
	} else {
		_idleReapTimer.stop();
	}
	_activeSpeechConfigSignature = buildSpeechConfigSignature();
	setState(MeetingTranslatorState::Running);
	return true;
}

void MeetingTranslatorService::stop() {
	stopWithState(MeetingTranslatorState::Stopped);
}

bool MeetingTranslatorService::isCurrentMeeting() const {
	if (!_meetingCoordinator || _meetingCoordinator->currentMeetingId() != _meetingId) {
		return false;
	}
	const auto state = _meetingCoordinator->state();
	const auto current = _meetingCoordinator->room();
	// Rejoining the same meeting ID creates a different room owner.
	return (state == MeetingState::InMeeting || state == MeetingState::Reconnecting) &&
		!_meetingRoom.owner_before(current) && !current.owner_before(_meetingRoom);
}

void MeetingTranslatorService::stopWithState(MeetingTranslatorState terminalState) {
	if (_state == MeetingTranslatorState::Stopping) {
		return;
	}
	if (_state == MeetingTranslatorState::Stopped &&
		!_localMicSubscription &&
		_remoteObserverId == 0 &&
		_inFlightStt.isEmpty() &&
		_inFlightTranslate.isEmpty() &&
		_translateQueue.empty() &&
		_speakerPool.empty() &&
		_drainingSessions.isEmpty()) {
		return;
	}
	const QPointer<MeetingTranslatorService> self(this);
	// Close admission before cleanup. A direct Stopping receiver can delete
	// the service, so detach the sources and release work before notifying it.
	_state = MeetingTranslatorState::Stopping;
	if (_audio) _audio->active.store(false, std::memory_order_release);
	_generation.fetch_add(1, std::memory_order_acq_rel);
	_idleReapTimer.stop();
	unbindAudioSources();
	stopAllStreamingSessions();
	if (!self) return;
	cancelInFlightRequests();
	if (!self) return;
	_sttQueue.clear();
	_audio.reset();
	_activeSpeechConfigSignature.clear();
	_meetingId.clear();
	_meetingRoom.reset();
	emit stateChanged(MeetingTranslatorState::Stopping);
	if (!self) return;
	updateActivityState();
	if (self) setState(terminalState);
}

void MeetingTranslatorService::updateConfig(const MeetingTranslatorConfig &config) {
	const bool micChanged = (_config.includeLocalMic != config.includeLocalMic);
	_config = config;
	_config.maxConcurrentStreamingAsr = std::clamp(_config.maxConcurrentStreamingAsr, 1, 8);
	_config.streamingIdleReleaseMs = std::clamp(_config.streamingIdleReleaseMs, 3000, 120000);
	if (_state == MeetingTranslatorState::Running) {
		const bool streamingNow = (_audio && _audio->streaming);
		if (micChanged) {
			bindLocalMicSubscription();
			if (!_config.includeLocalMic && streamingNow && _meetingCoordinator) {
				const std::string localKey = std::string("local:") +
					SessionManager::instance().userId().toStdString();
				retireSpeakerStream(localKey);
			}
		}
		if (streamingNow) {
			evictOldestSpeakerStreamsIfNeeded(_config.maxConcurrentStreamingAsr);
		}
	}
}

void MeetingTranslatorService::setState(MeetingTranslatorState next) {
	if (_state == next) {
		return;
	}
	_state = next;
	emit stateChanged(_state);
}

void MeetingTranslatorService::bindLocalMicSubscription() {
	if (_audio) _audio->localMuted.store(true, std::memory_order_release);
	if (_localMicSubscription) {
		_localMicSubscription->disconnect();
		_localMicSubscription.reset();
	}
	if (!_audio || !_config.includeLocalMic || !_localAudioSource || !_meetingCoordinator) return;
	_audio->localMuted.store(_meetingCoordinator->isLocalAudioMuted(), std::memory_order_release);
	const QString localId = SessionManager::instance().userId();
	const QString localName = SessionManager::instance().nickname().trimmed().isEmpty()
		? localId
		: SessionManager::instance().nickname().trimmed();

	_localMicSubscription = _localAudioSource->subscribe(
		[weak = std::weak_ptr<AudioState>(_audio), localId, localName](const livekit::AudioFrame &frame) {
			if (auto audio = weak.lock()) {
				audio->handleAudioFrame(localId, localName, QString(), true, frame);
			}
		});
}

void MeetingTranslatorService::unbindAudioSources() {
	if (_localMicSubscription) {
		_localMicSubscription->disconnect();
		_localMicSubscription.reset();
	}
	if (_meetingCoordinator && _remoteObserverId) {
		_meetingCoordinator->removeRemoteAudioFrameObserver(_remoteObserverId);
	}
	_remoteObserverId = 0;
}

std::vector<int16_t> MeetingTranslatorService::resampleTo16kMono(
		const int16_t *samples,
		int sampleRate,
		int channels,
		int framesPerChannel) {
	if (!samples || sampleRate <= 0 || channels <= 0 || framesPerChannel <= 0) {
		return {};
	}
	std::vector<int16_t> mono(static_cast<size_t>(framesPerChannel));
	if (channels == 1) {
		std::copy(samples, samples + framesPerChannel, mono.begin());
	} else {
		for (int i = 0; i < framesPerChannel; ++i) {
			int32_t sum = 0;
			for (int ch = 0; ch < channels; ++ch) {
				sum += samples[static_cast<size_t>(i) * channels + ch];
			}
			mono[static_cast<size_t>(i)] = static_cast<int16_t>(sum / channels);
		}
	}
	if (sampleRate == kTargetSampleRate) {
		return mono;
	}
	return livekit::AudioResampler::resampleBuffer(
		mono.data(), mono.size(), sampleRate, kTargetSampleRate, 1);
}

void MeetingTranslatorService::AudioState::handleAudioFrame(
		const QString &speakerIdentity,
		const QString &speakerName,
		const QString &trackSid,
		bool isLocalSpeaker,
		const livekit::AudioFrame &frame) {
	if (!accepts(isLocalSpeaker) || frame.data().empty() || frame.sampleRate() <= 0 || frame.numChannels() <= 0 ||
		frame.samplesPerChannel() <= 0) {
		return;
	}
	const auto pcm16k = resampleTo16kMono(
		frame.data().data(),
		frame.sampleRate(),
		frame.numChannels(),
		frame.samplesPerChannel());
	handleResampled(speakerIdentity, speakerName, trackSid, isLocalSpeaker, pcm16k);
}

void MeetingTranslatorService::AudioState::handleResampled(
		const QString &speakerIdentity,
		const QString &speakerName,
		const QString &trackSid,
		bool isLocalSpeaker,
		const std::vector<int16_t> &pcm16k) {
	if (pcm16k.empty() || !accepts(isLocalSpeaker)) {
		return;
	}

	const std::string key = (isLocalSpeaker ? std::string("local:") : std::string("remote:")) +
		speakerIdentity.toStdString();

	if (streaming) {
		handleStreamingAudioFrame(key, speakerIdentity, speakerName, trackSid, isLocalSpeaker, pcm16k);
		return;
	}

	std::optional<QByteArray> completedWav;
	{
		const float vadDb = vadThresholdDb.load(std::memory_order_acquire);
		const int vadSilenceMs = vadSilenceCommitMs.load(std::memory_order_acquire);
		std::lock_guard<std::mutex> lock(vadMutex);
		if (!accepts(isLocalSpeaker)) {
			return;
		}
		auto &slot = speakerVads[key];
		if (!slot) {
			slot = std::make_unique<SpeakerVadSlot>(
				SpeakerVadSlot{ DictationVadSegmenter(makeMeetingVadConfig(vadDb, vadSilenceMs)) });
		}
		auto outcome = slot->vad.pushPcm16(pcm16k.data(), pcm16k.size());
		if (outcome.completedWav.has_value() && !outcome.completedWav->isEmpty()) {
			completedWav = std::move(outcome.completedWav);
		}
	}

	if (!completedWav.has_value()) {
		return;
	}

	PendingSttJob job;
	job.generation = generation;
	job.speakerIdentity = speakerIdentity;
	job.speakerName = speakerName;
	job.trackSid = trackSid;
	job.isLocalSpeaker = isLocalSpeaker;
	job.wavBytes = std::move(*completedWav);

	gate->Post([job = std::move(job)](MeetingTranslatorService *self) mutable {
		if (self->_state != MeetingTranslatorState::Running ||
			self->_generation.load(std::memory_order_acquire) != job.generation) {
			return;
		}
		if (job.isLocalSpeaker && self->_meetingCoordinator) {
			job.trackSid = self->_meetingCoordinator->localAudioTrackSid();
		}
		self->enqueueSttJob(std::move(job));
	});
}

void MeetingTranslatorService::AudioState::handleStreamingAudioFrame(
		const std::string &key,
		const QString &speakerIdentity,
		const QString &speakerName,
		const QString &trackSid,
		bool isLocalSpeaker,
		const std::vector<int16_t> &pcm16k) {
	const float rms = livekit::AudioVad::CalculateRmsPcm16(pcm16k.data(), pcm16k.size());
	const float wakeDb = vadThresholdDb.load(std::memory_order_acquire);
	const bool speaking = livekit::AudioVad(wakeDb).IsSpeaking(rms);
	const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();

	std::shared_ptr<IStreamingAsrSession> activeSession;
	bool shouldWake = false;
	{
		std::lock_guard<std::mutex> lock(streamMutex);
		if (!accepts(isLocalSpeaker)) {
			return;
		}
		auto &slot = speakerAudioSlots[key];
		if (!slot) {
			slot = std::make_shared<SpeakerAudioStreamSlot>();
		}
		if (slot->activeSession) {
			if (speaking) {
				slot->lastSpeechAudioMs.store(nowMs, std::memory_order_release);
			}
			activeSession = slot->activeSession;
		} else {
			slot->preRoll.insert(slot->preRoll.end(), pcm16k.begin(), pcm16k.end());
			const size_t maxSamples = slot->wakePending ? kStreamWakePendingMaxSamples : kStreamPreRollSamples;
			while (slot->preRoll.size() > maxSamples) {
				slot->preRoll.pop_front();
			}
			if (speaking) {
				slot->consecutiveSpeechSamples += pcm16k.size();
			} else {
				slot->consecutiveSpeechSamples = 0;
			}
			if (!slot->wakePending && slot->consecutiveSpeechSamples >= kStreamWakeSpeechSamples) {
				slot->wakePending = true;
				slot->lastSpeechAudioMs.store(nowMs, std::memory_order_release);
				shouldWake = true;
			}
		}
	}

	if (activeSession) {
		if (!accepts(isLocalSpeaker)) return;
		activeSession->pushPcm16(pcm16k.data(), pcm16k.size(), kTargetSampleRate);
		return;
	}
	// Once reserved, the wake must reach Qt even if the mic just muted.
	// The owner rejects muted wakes and releases wakePending for the next frame.
	if (shouldWake) {
		gate->Post([id = generation, key, speakerIdentity, speakerName, trackSid, isLocalSpeaker](
				MeetingTranslatorService *self) {
			self->wakeSpeakerStream(
				id, key, speakerIdentity, speakerName, trackSid, isLocalSpeaker);
		});
	}
}

void MeetingTranslatorService::wakeSpeakerStream(
		quint64 generation,
		const std::string &key,
		const QString &speakerIdentity,
		const QString &speakerName,
		const QString &trackSid,
		bool isLocalSpeaker) {
	// A queued wake from an older generation must not clear the new slot.
	const auto audio = _audio;
	if (!audio || audio->generation != generation || !audio->active.load(std::memory_order_acquire)) return;
	const QPointer<MeetingTranslatorService> selfPtr(this);
	const auto current = [&] { return selfPtr && _audio == audio && _state == MeetingTranslatorState::Running; };
	const auto clearWakePending = [&] {
		std::lock_guard<std::mutex> lock(audio->streamMutex);
		const auto it = audio->speakerAudioSlots.find(key);
		if (it != audio->speakerAudioSlots.end() && it->second) {
			it->second->wakePending = false;
			it->second->consecutiveSpeechSamples = 0;
		}
	};

	if (_state != MeetingTranslatorState::Running || !audio->streaming ||
		!audio->accepts(isLocalSpeaker) || !_agentCoordinator) {
		clearWakePending();
		return;
	}
	if (_speakerPool.find(key) != _speakerPool.end()) {
		clearWakePending();
		return;
	}

	const int maxAllowed = std::clamp(_config.maxConcurrentStreamingAsr, 1, 8);
	evictOldestSpeakerStreamsIfNeeded(std::max(0, maxAllowed - 1), key);
	if (!current() || !_agentCoordinator) return;

	QString cfgErr;
	const StreamingAsrConfig streamCfg = _agentCoordinator->buildStreamingAsrConfig(&cfgErr);
	if (!cfgErr.isEmpty()) {
		clearWakePending();
		noteAuthOrFatalFailure(cfgErr);
		return;
	}

	std::shared_ptr<IStreamingAsrSession> session = _streamingAsrFactory
		? _streamingAsrFactory(streamCfg)
		: createStreamingAsrSession(streamCfg);
	if (!current()) return;
	if (!session) {
		clearWakePending();
		emit errorOccurred(QCoreApplication::translate(
			"MeetingUI", "Failed to create speaker streaming ASR session."));
		return;
	}

	const QString effectiveTrackSid = (isLocalSpeaker && _meetingCoordinator)
		? _meetingCoordinator->localAudioTrackSid()
		: trackSid;
	const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();

	ActiveSpeakerStream entry;
	entry.key = key;
	entry.speakerIdentity = speakerIdentity;
	entry.speakerName = speakerName;
	entry.trackSid = effectiveTrackSid;
	entry.isLocalSpeaker = isLocalSpeaker;
	entry.session = session;
	entry.lastSpeechActivityMs = nowMs;
	_speakerPool.emplace(key, std::move(entry));

	const auto gate = _callbackGate;
	std::weak_ptr<IStreamingAsrSession> weakSess = session;
	StreamingAsrCallbacks cbs;
	cbs.onResult = [gate, generation, key, weakSess](const StreamingAsrResult &res) {
		if (!gate || !gate->active()) {
			return;
		}
		gate->Post([generation, key, weakSess, res](MeetingTranslatorService *self) {
			if (auto s = weakSess.lock()) {
				self->handleStreamingResult(generation, key, s, res);
			}
		});
	};
	cbs.onError = [gate, generation, key, weakSess](const QString &safeError) {
		if (!gate || !gate->active()) {
			return;
		}
		gate->Post([generation, key, weakSess, safeError](MeetingTranslatorService *self) {
			self->handleStreamingTerminal(generation, key, 0, weakSess.lock(), safeError);
		});
	};
	cbs.onFinished = [gate, generation, key, weakSess]() {
		if (!gate || !gate->active()) {
			return;
		}
		gate->Post([generation, key, weakSess](MeetingTranslatorService *self) {
			self->handleStreamingTerminal(generation, key, 0, weakSess.lock(), QString());
		});
	};

	session->start(std::move(cbs));
	if (!current()) return;

	std::vector<int16_t> preRollVec;
	{
		std::lock_guard<std::mutex> lock(audio->streamMutex);
		if (_generation.load(std::memory_order_acquire) == generation) {
			auto &slot = audio->speakerAudioSlots[key];
			if (!slot) {
				slot = std::make_shared<SpeakerAudioStreamSlot>();
			}
			slot->activeSession = session;
			slot->wakePending = false;
			slot->consecutiveSpeechSamples = 0;
			slot->lastSpeechAudioMs.store(nowMs, std::memory_order_release);
			preRollVec.assign(slot->preRoll.begin(), slot->preRoll.end());
			slot->preRoll.clear();
		}
	}
	if (!preRollVec.empty()) {
		session->pushPcm16(preRollVec.data(), preRollVec.size(), kTargetSampleRate);
	}
	if (current()) updateActivityState();
}

void MeetingTranslatorService::retireSpeakerStream(const std::string &key) {
	const auto it = _speakerPool.find(key);
	if (it == _speakerPool.end()) {
		return;
	}
	ActiveSpeakerStream active = std::move(it->second);
	_speakerPool.erase(it);

	{
		std::lock_guard<std::mutex> lock(_audio->streamMutex);
		const auto audioIt = _audio->speakerAudioSlots.find(key);
		if (audioIt != _audio->speakerAudioSlots.end() && audioIt->second) {
			audioIt->second->activeSession.reset();
			audioIt->second->wakePending = false;
			audioIt->second->consecutiveSpeechSamples = 0;
		}
	}

	if (!active.session) {
		updateActivityState();
		return;
	}

	const quint64 drainId = ++_drainSeq;
	const quint64 gen = _generation.load(std::memory_order_acquire);
	DrainingSpeakerStream draining;
	draining.speakerIdentity = std::move(active.speakerIdentity);
	draining.speakerName = std::move(active.speakerName);
	draining.trackSid = std::move(active.trackSid);
	draining.isLocalSpeaker = active.isLocalSpeaker;
	draining.session = active.session;
	draining.segmentIdMap = std::move(active.segmentIdMap);
	_drainingSessions.insert(drainId, std::move(draining));

	active.session->finish();
	QPointer<MeetingTranslatorService> selfPtr(this);
	QTimer::singleShot(kStreamDrainTimeoutMs, this, [selfPtr, gen, drainId] {
		if (!selfPtr || selfPtr->_generation.load(std::memory_order_acquire) != gen) {
			return;
		}
		auto drainIt = selfPtr->_drainingSessions.find(drainId);
		if (drainIt != selfPtr->_drainingSessions.end()) {
			if (drainIt->session) {
				drainIt->session->abort();
			}
			selfPtr->_drainingSessions.erase(drainIt);
			selfPtr->updateActivityState();
		}
	});
	updateActivityState();
}

void MeetingTranslatorService::evictOldestSpeakerStreamsIfNeeded(
		int maxAllowed,
		const std::string &excludeKey) {
	const int bound = std::max(0, maxAllowed);
	while (static_cast<int>(_speakerPool.size()) > bound) {
		std::string victimKey;
		qint64 oldestMs = (std::numeric_limits<qint64>::max)();
		for (auto &pair : _speakerPool) {
			if (!excludeKey.empty() && pair.first == excludeKey) {
				continue;
			}
			qint64 lastMs = pair.second.lastSpeechActivityMs;
			{
				std::lock_guard<std::mutex> lock(_audio->streamMutex);
				const auto aIt = _audio->speakerAudioSlots.find(pair.first);
				if (aIt != _audio->speakerAudioSlots.end() && aIt->second) {
					lastMs = std::max(lastMs, aIt->second->lastSpeechAudioMs.load(std::memory_order_acquire));
				}
			}
			if (lastMs < oldestMs) {
				oldestMs = lastMs;
				victimKey = pair.first;
			}
		}
		if (victimKey.empty()) {
			break;
		}
		retireSpeakerStream(victimKey);
	}
}

void MeetingTranslatorService::reapIdleStreamingSessions() {
	if (_state != MeetingTranslatorState::Running || !_audio || !_audio->streaming) {
		return;
	}
	const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
	const qint64 idleLimitMs = std::clamp(_config.streamingIdleReleaseMs, 3000, 120000);
	std::vector<std::string> expiredKeys;
	for (auto &pair : _speakerPool) {
		qint64 lastMs = pair.second.lastSpeechActivityMs;
		{
			std::lock_guard<std::mutex> lock(_audio->streamMutex);
			const auto aIt = _audio->speakerAudioSlots.find(pair.first);
			if (aIt != _audio->speakerAudioSlots.end() && aIt->second) {
				lastMs = std::max(lastMs, aIt->second->lastSpeechAudioMs.load(std::memory_order_acquire));
			}
		}
		if ((nowMs - lastMs) >= idleLimitMs) {
			expiredKeys.push_back(pair.first);
		}
	}
	for (const auto &k : expiredKeys) {
		retireSpeakerStream(k);
	}
}

void MeetingTranslatorService::handleStreamingResult(
		quint64 generation,
		const std::string &speakerKey,
		const std::shared_ptr<IStreamingAsrSession> &sourceSession,
		const StreamingAsrResult &res) {
	if (_state != MeetingTranslatorState::Running ||
		_generation.load(std::memory_order_acquire) != generation) {
		return;
	}
	const QString clean = res.text.trimmed();
	if (clean.isEmpty()) {
		return;
	}

	QString speakerIdentity;
	QString speakerName;
	QString trackSid;
	bool isLocalSpeaker = false;
	QHash<QString, QString> *segMap = nullptr;
	qint64 *lastInterimPtr = nullptr;

	auto activeIt = _speakerPool.find(speakerKey);
	if (activeIt != _speakerPool.end() && activeIt->second.session == sourceSession) {
		speakerIdentity = activeIt->second.speakerIdentity;
		speakerName = activeIt->second.speakerName;
		trackSid = activeIt->second.trackSid;
		isLocalSpeaker = activeIt->second.isLocalSpeaker;
		segMap = &activeIt->second.segmentIdMap;
		lastInterimPtr = &activeIt->second.lastInterimEmitMs;
		activeIt->second.lastSpeechActivityMs = QDateTime::currentMSecsSinceEpoch();
	} else {
		for (auto it = _drainingSessions.begin(); it != _drainingSessions.end(); ++it) {
			if (it.value().session == sourceSession) {
				speakerIdentity = it.value().speakerIdentity;
				speakerName = it.value().speakerName;
				trackSid = it.value().trackSid;
				isLocalSpeaker = it.value().isLocalSpeaker;
				segMap = &it.value().segmentIdMap;
				break;
			}
		}
	}
	if (!segMap) {
		return;
	}

	const QString providerSegKey = res.segmentId.trimmed().isEmpty()
		? QStringLiteral("default")
		: res.segmentId.trimmed();
	QString segId = segMap->value(providerSegKey);
	const bool isNewSegment = segId.isEmpty();
	if (isNewSegment) {
		segId = QStringLiteral("ltr-%1-%2").arg(generation).arg(++_segmentSeq);
		segMap->insert(providerSegKey, segId);
	}

	if (!res.isFinal) {
		const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
		if (!isNewSegment && lastInterimPtr && (nowMs - *lastInterimPtr) < kStreamInterimThrottleMs) {
			return;
		}
		if (lastInterimPtr) {
			*lastInterimPtr = nowMs;
		}
	} else {
		segMap->remove(providerSegKey);
	}

	_consecutiveFailures = 0;
	const bool shouldTranslate = res.isFinal &&
		_config.translateEnabled &&
		!_config.targetLanguage.trimmed().isEmpty() &&
		_agentCoordinator && _agentCoordinator->isTranslationTargetConfigured(
			_config.translationProfileId, _config.translationModelOverride);

	MeetingTranscriptItem item;
	item.segmentId = segId;
	item.speakerIdentity = speakerIdentity;
	item.speakerName = speakerName.isEmpty() ? speakerIdentity : speakerName;
	item.trackSid = trackSid;
	item.text = clean;
	item.sourceText = clean;
	item.sourceLanguage = !res.language.trimmed().isEmpty()
		? res.language.trimmed()
		: (_agentCoordinator ? _agentCoordinator->dictationLanguage() : QString());
	item.language = item.sourceLanguage;
	item.timestampMs = QDateTime::currentMSecsSinceEpoch();
	item.isFinal = res.isFinal && !shouldTranslate;
	item.isLocalSpeaker = isLocalSpeaker;
	item.isAgentGenerated = false;
	item.isTranslated = false;
	item.isLocalTranslator = true;

	if (shouldTranslate) {
		enqueueTranslateJob({generation, std::move(item), _config.targetLanguage.trimmed()});
	} else {
		emitTranscript(item);
	}
}

void MeetingTranslatorService::handleStreamingTerminal(
		quint64 generation,
		const std::string &speakerKey,
		quint64,
		const std::shared_ptr<IStreamingAsrSession> &sourceSession,
		const QString &safeError) {
	if (_generation.load(std::memory_order_acquire) != generation) {
		return;
	}
	bool removedFromActive = false;
	const auto activeIt = _speakerPool.find(speakerKey);
	if (activeIt != _speakerPool.end() && activeIt->second.session == sourceSession) {
		_speakerPool.erase(activeIt);
		removedFromActive = true;
		std::lock_guard<std::mutex> lock(_audio->streamMutex);
		const auto audioIt = _audio->speakerAudioSlots.find(speakerKey);
		if (audioIt != _audio->speakerAudioSlots.end() && audioIt->second) {
			audioIt->second->activeSession.reset();
			audioIt->second->wakePending = false;
			audioIt->second->consecutiveSpeechSamples = 0;
		}
	} else {
		for (auto it = _drainingSessions.begin(); it != _drainingSessions.end(); ++it) {
			if (it.value().session == sourceSession) {
				_drainingSessions.erase(it);
				break;
			}
		}
	}

	if (!safeError.isEmpty() && removedFromActive && _state == MeetingTranslatorState::Running) {
		if (isLikelyAuthError(safeError)) {
			noteAuthOrFatalFailure(safeError);
			return;
		}
		const QPointer<MeetingTranslatorService> self(this);
		emit errorOccurred(safeError);
		if (!self || generation != _generation.load(std::memory_order_acquire)) return;
	}
	updateActivityState();
}

void MeetingTranslatorService::stopAllStreamingSessions() {
	std::unordered_map<std::string, ActiveSpeakerStream> pool;
	pool.swap(_speakerPool);
	QHash<quint64, DrainingSpeakerStream> draining;
	draining.swap(_drainingSessions);

	if (_audio) {
		std::lock_guard<std::mutex> lock(_audio->streamMutex);
		_audio->speakerAudioSlots.clear();
	}

	for (auto &pair : pool) {
		if (pair.second.session) {
			pair.second.session->abort();
		}
	}
	for (auto it = draining.begin(); it != draining.end(); ++it) {
		if (it.value().session) {
			it.value().session->abort();
		}
	}
}

void MeetingTranslatorService::enqueueSttJob(PendingSttJob job) {
	while (_sttQueue.size() >= kMaxQueuedSttJobs) {
		_sttQueue.pop_front();
	}
	_sttQueue.push_back(std::move(job));
	pumpSttQueue();
}

void MeetingTranslatorService::pumpSttQueue() {
	const QPointer<MeetingTranslatorService> owner(this);
	const auto generation = _generation.load(std::memory_order_acquire);
	while (owner && generation == _generation.load(std::memory_order_acquire) &&
			_state == MeetingTranslatorState::Running && _agentCoordinator && _speechTransport &&
			_inFlightStt.size() < kMaxInFlightStt && !_sttQueue.empty()) {
		PendingSttJob job = std::move(_sttQueue.front());
		_sttQueue.pop_front();
		if (job.generation != generation) {
			continue;
		}

		QString keyErr;
		const QString apiKey = _agentCoordinator->loadApiKeyForSpeech(&keyErr);
		if (!keyErr.isEmpty()) {
			noteAuthOrFatalFailure(keyErr);
			return;
		}

		SpeechTranscriptionRequest req;
		req.profile = _agentCoordinator->profile();
		req.apiKey = apiKey;
		req.customSttBaseUrl = _agentCoordinator->dictationSttBaseUrl();
		req.protocolMode = _agentCoordinator->dictationSpeechProtocol();
		req.sttModel = _agentCoordinator->resolvedSpeechModel();
		req.sttModelCapabilities = _agentCoordinator->resolveSpeechModelCapabilities(req.sttModel);
		req.language = _agentCoordinator->dictationLanguage();
		req.prompt = _agentCoordinator->dictationPrompt();
		req.wavAudioBytes = job.wavBytes;

		QPointer<AgentSpeechRequestHandle> handle = _speechTransport->transcribeWav(req, this);
		if (!handle) {
			continue;
		}
		_inFlightStt.push_back(handle);
		connect(handle, &AgentSpeechRequestHandle::finished, this,
			[this, job, handle](bool success, const QString &text, const QString &safeError) {
				_inFlightStt.removeAll(handle);
				if (handle) {
					handle->deleteLater();
				}
				// A direct caption or error receiver can stop, restart or destroy us.
				const auto current = [self = QPointer<MeetingTranslatorService>(this), id = job.generation] {
					return self && self->_generation.load(std::memory_order_acquire) == id &&
						self->_state == MeetingTranslatorState::Running;
				};
				if (!current()) return;
				if (!success) {
					if (isLikelyAuthError(safeError)) {
						noteAuthOrFatalFailure(safeError);
						return;
					}
					emit errorOccurred(safeError);
				} else {
					_consecutiveFailures = 0;
					const QString clean = text.trimmed();
					if (!clean.isEmpty()) {
						const QString segId = QStringLiteral("ltr-%1-%2")
							.arg(job.generation)
							.arg(++_segmentSeq);
						const bool shouldTranslate = _config.translateEnabled &&
							!_config.targetLanguage.trimmed().isEmpty() &&
							_agentCoordinator && _agentCoordinator->isTranslationTargetConfigured(
								_config.translationProfileId, _config.translationModelOverride);

						MeetingTranscriptItem item;
						item.segmentId = segId;
						item.speakerIdentity = job.speakerIdentity;
						item.speakerName = job.speakerName.isEmpty() ? job.speakerIdentity : job.speakerName;
						item.trackSid = job.trackSid;
						item.text = clean;
						item.sourceText = clean;
						item.sourceLanguage = _agentCoordinator ? _agentCoordinator->dictationLanguage() : QString();
						item.language = item.sourceLanguage;
						item.timestampMs = QDateTime::currentMSecsSinceEpoch();
						item.isFinal = !shouldTranslate;
						item.isLocalSpeaker = job.isLocalSpeaker;
						item.isAgentGenerated = false;
						item.isTranslated = false;
						item.isLocalTranslator = true;

						if (shouldTranslate) {
							enqueueTranslateJob({job.generation, std::move(item), _config.targetLanguage.trimmed()});
						} else {
							emitTranscript(item);
						}
					}
				}
				if (!current()) return;
				pumpSttQueue();
				if (current()) updateActivityState();
			});
		// A direct busy receiver may stop the service or finish this request.
		updateActivityState();
	}
}

void MeetingTranslatorService::enqueueTranslateJob(PendingTranslateJob job) {
	const QPointer<MeetingTranslatorService> self(this);
	const auto generation = job.generation;
	const auto interim = job.interimItem;
	if (!isCurrentMeeting()) {
		return;
	}
	// An interim signal can synchronously stop the service. Record its owner
	// first, and never retain a queue reference across a signal.
	while (_translateQueue.size() >= kMaxQueuedTranslateJobs) {
		auto evicted = std::move(_translateQueue.front());
		_translateQueue.pop_front();
		publishTranslationResult(std::move(evicted));
		if (!self || generation != _generation.load(std::memory_order_acquire)) return;
	}
	_translateQueue.push_back(std::move(job));
	emitTranscript(interim);
	if (self && generation == _generation.load(std::memory_order_acquire)) {
		pumpTranslateQueue();
	}
}

QString MeetingTranslatorService::languageDisplayName(const QString &langCode) {
	const QString lower = langCode.trimmed().toLower();
	if (lower == QStringLiteral("zh") || lower == QStringLiteral("zh-cn") || lower == QStringLiteral("zh-hans")) {
		return QStringLiteral("Simplified Chinese (zh-CN)");
	}
	if (lower == QStringLiteral("en")) return QStringLiteral("English");
	if (lower == QStringLiteral("ja")) return QStringLiteral("Japanese");
	if (lower == QStringLiteral("ko")) return QStringLiteral("Korean");
	if (lower == QStringLiteral("fr")) return QStringLiteral("French");
	if (lower == QStringLiteral("de")) return QStringLiteral("German");
	if (lower == QStringLiteral("es")) return QStringLiteral("Spanish");
	return langCode.trimmed();
}

QString MeetingTranslatorService::defaultTranslationPromptTemplate() {
	return QStringLiteral(
		"You are a real-time meeting caption translator. Translate the user's spoken transcript "
		"accurately and concisely into {target_language}. Output ONLY the translated text without quotes, notes, "
		"speaker prefixes, or explanations. If the input is already in {target_language}, return it cleanly as-is.");
}

QString MeetingTranslatorService::buildTranslationSystemPrompt(
		const QString &customTemplate,
		const QString &targetLanguage) {
	const QString langName = languageDisplayName(targetLanguage);
	const QString trimmed = customTemplate.trimmed().left(4000);
	if (trimmed.isEmpty()) {
		QString prompt = defaultTranslationPromptTemplate();
		prompt.replace(QStringLiteral("{target_language}"), langName);
		return prompt;
	}
	const bool hasPlaceholder =
		trimmed.contains(QStringLiteral("{target_language}"), Qt::CaseInsensitive) ||
		trimmed.contains(QStringLiteral("{language}"), Qt::CaseInsensitive);
	QString prompt = trimmed;
	prompt.replace(QStringLiteral("{target_language}"), langName, Qt::CaseInsensitive);
	prompt.replace(QStringLiteral("{language}"), langName, Qt::CaseInsensitive);
	if (!hasPlaceholder && !langName.isEmpty()) {
		prompt.append(QStringLiteral("\nTarget language: %1").arg(langName));
	}
	return prompt;
}

void MeetingTranslatorService::pumpTranslateQueue() {
	const QPointer<MeetingTranslatorService> self(this);
	const auto generation = _generation.load(std::memory_order_acquire);
	while (self && generation == _generation.load(std::memory_order_acquire) &&
			_state == MeetingTranslatorState::Running && isCurrentMeeting() &&
			_inFlightTranslate.size() < kMaxInFlightTranslate && !_translateQueue.empty()) {
		PendingTranslateJob job = std::move(_translateQueue.front());
		_translateQueue.pop_front();
		if (job.generation != generation) {
			continue;
		}

		AgentProfile resolvedProfile;
		QString apiKey;
		QString keyErr;
		if (!_agentCoordinator || !_chatTransport || !_agentCoordinator->resolveTranslationChatTarget(
				_config.translationProfileId,
				_config.translationModelOverride,
				&resolvedProfile,
				&apiKey,
				&keyErr)) {
			publishTranslationResult(std::move(job));
			if (self && generation == _generation.load(std::memory_order_acquire) && !keyErr.isEmpty()) {
				emit errorOccurred(keyErr);
			}
			continue;
		}

		AgentChatRequest req;
		req.profile = std::move(resolvedProfile);
		req.profile.temperature = 0.1;
		req.profile.reasoningEffort = AgentReasoningEffort::Low;
		req.profile.systemPrompt = buildTranslationSystemPrompt(
			_config.translationSystemPrompt, job.targetLanguage);
		req.apiKey = apiKey;
		req.mode = AgentChatMode::Ask;
		req.stream = true;

		AgentChatMessage userMsg;
		userMsg.id = job.interimItem.segmentId;
		userMsg.role = AgentChatMessage::Role::User;
		userMsg.content = job.interimItem.sourceText;
		req.messages.push_back(std::move(userMsg));

		QPointer<AgentRequestHandle> handle = _chatTransport->sendChat(req, this);
		if (!handle) {
			publishTranslationResult(std::move(job));
			continue;
		}
		// The segment key includes generation and a monotonic sequence. Queued
		// callbacks cannot settle a later request even if Qt reuses a handle.
		const QString id = job.interimItem.segmentId;
		_inFlightTranslate.insert(id, ActiveTranslation{std::move(job), handle, {}});
		connect(handle, &AgentRequestHandle::deltaReceived, this,
			[this, id](const AgentStreamDelta &delta) {
				auto it = _inFlightTranslate.find(id);
				if (it == _inFlightTranslate.end() || delta.textDelta.isEmpty()) {
					return;
				}
				constexpr qsizetype kMaxStreamingAccumulatedChars = 2 * 1024 * 1024;
				if (delta.textDelta.size() > kMaxStreamingAccumulatedChars - it->accumulated.size()) {
					finishTranslation(id, false, QCoreApplication::translate(
						"MeetingUI", "AI translation response exceeded the 2 MiB streaming size limit."), true);
					return;
				}
				it->accumulated.append(delta.textDelta);
			});
		connect(handle, &AgentRequestHandle::finished, this, [this, id](bool success, const QString &safeError) {
			finishTranslation(id, success, safeError);
		});
		connect(handle, &QObject::destroyed, this, [this, id] {
			finishTranslation(id, false, {});
		});
		// Network idle timers reset on every byte, even non-text keepalives.
		// A live caption also needs an absolute limit if a stream never closes.
		auto *deadline = new QTimer(handle);
		deadline->setSingleShot(true);
		connect(deadline, &QTimer::timeout, this, [this, id] {
			finishTranslation(id, false, QStringLiteral("Agent translation timed out."), true);
		});
		deadline->start(std::clamp(req.profile.connectTimeoutMs, 2000, 60000) +
			std::clamp(req.profile.idleTimeoutMs, 3000, 180000));
		updateActivityState();
	}
}

void MeetingTranslatorService::finishTranslation(
		const QString &segmentId, bool success, const QString &safeError, bool cancel) {
	auto it = _inFlightTranslate.find(segmentId);
	if (it == _inFlightTranslate.end() || _state != MeetingTranslatorState::Running ||
			it->job.generation != _generation.load(std::memory_order_acquire)) {
		return;
	}
	// Claim before cancellation or any signal. A transport may finish inline
	// from cancel(), or have a second completion already queued.
	ActiveTranslation active = std::move(it.value());
	_inFlightTranslate.erase(it);
	const auto generation = active.job.generation;
	const QPointer<MeetingTranslatorService> self(this);
	if (active.handle) {
		active.handle->disconnect(this);
		active.handle->deleteLater();
		if (cancel) {
			active.handle->cancel();
			if (!self || generation != _generation.load(std::memory_order_acquire)) return;
		}
	}
	publishTranslationResult(std::move(active.job), success ? active.accumulated.trimmed() : QString());
	if (!self || generation != _generation.load(std::memory_order_acquire)) return;
	if (!safeError.isEmpty() && isCurrentMeeting()) {
		emit errorOccurred(safeError);
	}
	if (self && generation == _generation.load(std::memory_order_acquire)) {
		pumpTranslateQueue();
		if (self && generation == _generation.load(std::memory_order_acquire)) updateActivityState();
	}
}

void MeetingTranslatorService::publishTranslationResult(PendingTranslateJob job, const QString &translated) {
	auto &item = job.interimItem;
	item.isFinal = true;
	item.timestampMs = QDateTime::currentMSecsSinceEpoch();
	// Both display modes and lk.transcription need non-empty text. Keep the
	// original text and language on failure; never advertise it as a translation.
	if (!translated.isEmpty()) {
		item.text = translated;
		item.language = job.targetLanguage;
		item.isTranslated = translated != item.sourceText;
	}
	emitTranscript(item);
}

void MeetingTranslatorService::cancelInFlightRequests() {
	const QPointer<MeetingTranslatorService> self(this);
	decltype(_inFlightStt) speech;
	speech.swap(_inFlightStt);
	for (const auto &h : speech) {
		if (h) {
			h->disconnect(this);
			h->deleteLater();
			h->cancel();
			if (!self) return;
		}
	}
	decltype(_inFlightTranslate) active;
	decltype(_translateQueue) queued;
	active.swap(_inFlightTranslate);
	queued.swap(_translateQueue);
	for (auto &translation : active) {
		if (auto handle = translation.handle) {
			handle->disconnect(this);
			handle->deleteLater();
			handle->cancel();
			if (!self) return;
		}
	}
	for (auto &translation : active) {
		publishTranslationResult(std::move(translation.job));
		if (!self) return;
	}
	for (auto &job : queued) {
		publishTranslationResult(std::move(job));
		if (!self) return;
	}
}

void MeetingTranslatorService::noteAuthOrFatalFailure(const QString &safeError) {
	_lastError = safeError;
	++_consecutiveFailures;
	const auto generation = _generation.load(std::memory_order_acquire);
	const QPointer<MeetingTranslatorService> self(this);
	emit errorOccurred(safeError);
	if (self && generation == _generation.load(std::memory_order_acquire) &&
			_consecutiveFailures >= kMaxConsecutiveAuthFailures) {
		stopWithState(MeetingTranslatorState::Error);
	}
}

void MeetingTranslatorService::emitTranscript(const MeetingTranscriptItem &item) {
	if (!isCurrentMeeting()) return;
	const auto generation = _generation.load(std::memory_order_acquire);
	const QPointer<MeetingTranslatorService> self(this);
	_meetingCoordinator->ingestLocalTranscriptItem(item);
	if (self && generation == _generation.load(std::memory_order_acquire) && isCurrentMeeting()) {
		emit transcriptProduced(item);
	}
}

} // namespace OpenMeeting
