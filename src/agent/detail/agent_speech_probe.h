// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/agent/agent_speech_probe_audio.h"
#include "src/agent/agent_speech_service.h"
#include "src/agent/streaming_asr_session.h"
#include "src/net/session_manager.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QPointer>
#include <QtCore/QTimer>

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <utility>

namespace OpenMeeting::detail {

// One connection test, independent of chat discovery and live dictation.
// Only the receiver thread touches the slot. Copies held by queued work
// must match both its receiver lifetime and the attempt that installed it.
class AgentSpeechProbe final {
public:
	struct Slot {
		uint64_t &serial;
		bool &pending;
		QTimer &timer;
		QPointer<AgentSpeechRequestHandle> &http;
		std::unique_ptr<IStreamingAsrSession> &stream;

		void cancel(QObject *receiver) const {
			++serial;
			release(receiver, true);
		}

		void release(QObject *receiver, bool abort) const {
			pending = false;
			timer.stop();
			timer.disconnect(receiver);
			auto session = std::move(stream);
			const auto handle = std::exchange(http, QPointer<AgentSpeechRequestHandle>{});
			if (handle) {
				handle->disconnect(receiver);
				handle->deleteLater();
			}
			// Either operation can start a new test or destroy the receiver.
			if (abort && session) session->abort();
			if (abort && handle) handle->cancel();
		}
	};

	using Report = std::function<void(bool, const QString &)>;
	AgentSpeechProbe(QObject *receiver, SessionManager &session, Slot slot, Report report)
		: _receiver(receiver), _session(session), _slot(slot), _id(slot.serial + 1),
		  _auth(session.authGeneration()), _report(std::move(report)) {}

	[[nodiscard]] bool begin() const {
		_slot.cancel(_receiver);
		if (!current()) return false;
		_slot.pending = true;
		return true;
	}

	void deferError(const QString &message) const {
		if (!active()) return;
		QTimer::singleShot(0, _receiver, [probe = *this, message] { probe.finish(false, message); });
	}

	void startHttp(IAgentSpeechTransport &transport, const SpeechTranscriptionRequest &request) const {
		if (!active()) return;
		const QPointer<AgentSpeechRequestHandle> handle = transport.transcribeWav(request, _receiver);
		if (!active()) {
			if (handle) {
				handle->deleteLater();
				handle->cancel();
			}
			return;
		}
		if (!handle) {
			deferError(QCoreApplication::translate("MeetingUI", "Failed to start speech connection test."));
			return;
		}
		_slot.http = handle;
		QObject::connect(handle, &AgentSpeechRequestHandle::finished, _receiver,
			[probe = *this, model = request.sttModel](bool ok, const QString &, const QString &error) {
				probe.finish(ok, ok
					? QCoreApplication::translate("MeetingUI", "Connection verified (%1).").arg(model)
					: error);
			});
		QObject::connect(handle, &QObject::destroyed, _receiver, [probe = *this] {
			probe.finish(false, QCoreApplication::translate("MeetingUI", "Speech connection test ended without a response."));
		});
	}

	void startStream(StreamingAsrFactory factory, const StreamingAsrConfig &config) const {
		if (!active()) return;
		auto session = factory ? factory(config) : createStreamingAsrSession(config);
		if (!session) {
			deferError(QCoreApplication::translate("MeetingUI", "Failed to create streaming speech recognition session."));
			return;
		}
		if (!active()) {
			session->abort();
			return;
		}

		auto events = std::shared_ptr<StreamEvents>(new StreamEvents, [](StreamEvents *p) { p->deleteLater(); });
		events->report = [probe = *this](bool ok, const QString &message) { probe.finish(ok, message); };
		events->model = config.model;
		_slot.timer.setSingleShot(true);
		QObject::connect(&_slot.timer, &QTimer::timeout, _receiver, [probe = *this] {
			probe.finish(false, QCoreApplication::translate(
				"MeetingUI", "WebSocket speech connection test timed out."), true);
		});
		_slot.timer.start(std::clamp(config.connectTimeoutMs, 1000, 60000) + 4000);

		// Retain the session locally during virtual calls. A synchronous
		// cancellation must neither destroy its stack nor feed its successor.
		session->start(callbacks(events));
		if (active() && !events->terminalPosted) {
			const auto pcm = decodeSpeechProbePcm16k();
			for (size_t off = 0; off < pcm.size() && active() && !events->terminalPosted; off += 1600) {
				session->pushPcm16(pcm.data() + off, std::min<size_t>(1600, pcm.size() - off), 16000);
			}
			if (active() && !events->terminalPosted) session->finish();
		}
		if (active()) _slot.stream = std::move(session);
		else if (!events->terminalPosted) session->abort();
	}

private:
	// Worker callbacks post to a strong reference on the receiver thread,
	// never to a borrowed coordinator pointer during concurrent destruction.
	struct StreamEvents : QObject {
		std::atomic<bool> terminalPosted = false;
		bool ready = false;
		QString recognized;
		QString model;
		Report report;
	};

	static StreamingAsrCallbacks callbacks(const std::shared_ptr<StreamEvents> &events) {
		StreamingAsrCallbacks out;
		out.onStateChanged = [events](StreamingAsrState state) {
			if (state != StreamingAsrState::Ready || events->terminalPosted) return;
			QMetaObject::invokeMethod(events.get(), [events] { events->ready = true; }, Qt::QueuedConnection);
		};
		out.onResult = [events](const StreamingAsrResult &result) {
			if (events->terminalPosted) return;
			QMetaObject::invokeMethod(events.get(), [events, text = result.text.trimmed().left(32)] {
				events->ready = true;
				if (!text.isEmpty()) events->recognized = text;
			}, Qt::QueuedConnection);
		};
		out.onError = [events](const QString &error) {
			if (events->terminalPosted.exchange(true)) return;
			QMetaObject::invokeMethod(events.get(), [events, error] { events->report(false, error); }, Qt::QueuedConnection);
		};
		out.onFinished = [events] {
			if (events->terminalPosted.exchange(true)) return;
			QMetaObject::invokeMethod(events.get(), [events] {
				if (!events->ready) {
					events->report(false, QCoreApplication::translate(
						"MeetingUI", "WebSocket closed before speech session became ready."));
					return;
				}
				events->report(true, events->recognized.isEmpty()
					? QCoreApplication::translate("MeetingUI", "WebSocket connection verified (%1).").arg(events->model)
					: QCoreApplication::translate("MeetingUI", "WebSocket verified (%1: %2).")
						.arg(events->model, events->recognized));
			}, Qt::QueuedConnection);
		};
		return out;
	}

	[[nodiscard]] bool current() const {
		return _receiver && _slot.serial == _id && _auth == _session.authGeneration();
	}
	[[nodiscard]] bool active() const { return current() && _slot.pending; }
	void finish(bool ok, QString message, bool abort = false) const {
		if (!active()) return;
		_slot.release(_receiver, abort);
		if (current()) _report(ok, message);
	}

	QPointer<QObject> _receiver;
	SessionManager &_session;
	Slot _slot;
	uint64_t _id;
	quint64 _auth;
	Report _report;
};

} // namespace OpenMeeting::detail
