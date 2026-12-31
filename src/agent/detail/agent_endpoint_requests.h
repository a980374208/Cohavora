// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/agent/agent_transport.h"
#include "src/net/session_manager.h"

#include <QtCore/QPointer>
#include <QtCore/QTimer>

#include <functional>
#include <utility>

namespace OpenMeeting::detail {

// Connection tests, chat discovery and external speech discovery are
// independent. Only the last request in each can publish a result.
class AgentEndpointRequests final {
public:
	// Cloned speech profiles can share a URL without sharing credentials.
	struct SpeechTarget {
		QString profileId;
		QString endpoint;
		bool operator==(const SpeechTarget &) const = default;
	};
	struct Catalog {
		QStringList models;
		QStringList speechModels;
		QHash<QString, AgentModelCapabilities> capabilities;
		int filtered = 0;
		SpeechTarget target;
	};
	using ProbeResult = std::function<void(bool, const QString &)>;
	using ModelsResult = std::function<void(bool, const QStringList &, const QString &)>;

	AgentEndpointRequests(QObject *receiver, SessionManager &session, IAgentTransport &transport)
		: _receiver(receiver), _session(session), _transport(transport) {}
	AgentEndpointRequests(const AgentEndpointRequests &) = delete;
	AgentEndpointRequests &operator=(const AgentEndpointRequests &) = delete;
	~AgentEndpointRequests() { reset(); }

	[[nodiscard]] bool probing() const { return !_probe.handle.isNull(); }
	[[nodiscard]] bool fetchingModels() const { return !_chat.request.handle.isNull(); }
	[[nodiscard]] bool fetchingSpeechModels() const { return !_speech.request.handle.isNull(); }
	[[nodiscard]] const Catalog &chat() const { return _chat.cache; }
	[[nodiscard]] const Catalog *speech(const SpeechTarget &target) const {
		return !target.endpoint.isEmpty() && _speech.cache.target == target ? &_speech.cache : nullptr;
	}

	void cancelProbe() { discard(_probe.detach(_receiver).data()); }
	void resetChat(bool probeChanged, bool modelsChanged) {
		const auto probe = probeChanged ? _probe.detach(_receiver) : QPointer<AgentRequestHandle>{};
		const auto models = modelsChanged ? _chat.detach(_receiver) : QPointer<AgentModelListHandle>{};
		discard(probe.data());
		discard(models.data());
	}
	void resetSpeech() { discard(_speech.detach(_receiver).data()); }
	void reset() {
		// Any cancel can destroy the coordinator or start another operation.
		// Disconnect all three before the first callback; only touch local
		// weak handles afterwards, never the owner or a replacement request.
		const auto probe = _probe.detach(_receiver);
		const auto chat = _chat.detach(_receiver);
		const auto speech = _speech.detach(_receiver);
		discard(probe.data());
		discard(chat.data());
		discard(speech.data());
	}
	void speechTargetChanged(const SpeechTarget &next) {
		// A draft fetch can target a different endpoint from the last cache.
		if (_speech.cache.target != next) _speech.cache = {};
		if (_speech.pendingTarget != next || next.endpoint.isEmpty()) {
			_speech.pendingTarget = {};
			_speech.request.replace(_receiver);
		}
	}

	void probe(const AgentProfile &profile, const QString &key, ProbeResult report) {
		const QPointer<QObject> receiver(_receiver);
		const auto generation = _session.authGeneration();
		const auto id = _probe.replace(receiver);
		if (!receiver || !_probe.owns(id)) return;
		const auto finish = [this, id, generation, report = std::move(report)](bool ok, const QString &error) {
			if (!_probe.finish(_receiver, id) || generation != _session.authGeneration()) return;
			report(ok, ok ? QStringLiteral("Connection verified.") : error);
		};
		auto *handle = _transport.probe(profile, key, receiver);
		if (!receiver || !_probe.owns(id)) {
			discard(handle);
			return;
		}
		_probe.observe(receiver, handle, finish, [finish] {
			finish(false, QStringLiteral("Connection test ended without a response."));
		});
	}

	void fetchModels(const AgentProfile &profile, const QString &key, ModelsResult report) {
		fetch(_chat, profile, key, {}, std::move(report));
	}
	void fetchSpeechModels(const AgentProfile &profile, const QString &key, const SpeechTarget &target,
			ModelsResult report) {
		fetch(_speech, profile, key, target, std::move(report));
	}
	void deferSpeechResult(const SpeechTarget &target, bool ok, const QString &error,
			ModelsResult report, bool clearCache = true) {
		const QPointer<QObject> receiver(_receiver);
		const auto generation = _session.authGeneration();
		if (clearCache) _speech.cache = {};
		_speech.pendingTarget = target;
		const auto id = _speech.request.replace(receiver);
		if (!receiver || !_speech.request.owns(id)) return;
		QTimer::singleShot(0, receiver, [this, id, generation, ok, error, report = std::move(report)] {
			if (!_speech.request.finish(_receiver, id)) return;
			_speech.pendingTarget = {};
			if (generation != _session.authGeneration()) return;
			report(ok, {}, error);
		});
	}

private:
	template <typename Handle>
	static void discard(Handle *handle) {
		if (!handle) return;
		handle->deleteLater();
		handle->cancel();
	}

	template <typename Handle>
	struct Request {
		QPointer<Handle> handle;
		uint64_t serial = 0;
		[[nodiscard]] bool owns(uint64_t id) const { return serial == id; }

		[[nodiscard]] QPointer<Handle> detach(QObject *receiver) {
			++serial;
			const auto prior = std::exchange(handle, QPointer<Handle>{});
			if (prior) prior->disconnect(receiver);
			return prior;
		}
		uint64_t replace(QObject *receiver) {
			const auto prior = detach(receiver);
			const auto id = serial;
			discard(prior.data());
			return id;
		}
		bool finish(QObject *receiver, uint64_t id) {
			if (!owns(id)) return false;
			const auto prior = detach(receiver);
			if (prior) prior->deleteLater();
			return true;
		}
		template <typename Finish, typename Failed>
		void observe(QObject *receiver, Handle *next, Finish finish, Failed failed) {
			handle = next;
			if (!next) {
				QTimer::singleShot(0, receiver, std::move(failed));
				return;
			}
			QObject::connect(next, &Handle::finished, receiver, std::move(finish));
			QObject::connect(next, &QObject::destroyed, receiver, std::move(failed));
		}
	};
	struct Discovery {
		Request<AgentModelListHandle> request;
		Catalog cache;
		SpeechTarget pendingTarget;
		[[nodiscard]] QPointer<AgentModelListHandle> detach(QObject *receiver) {
			cache = {};
			pendingTarget = {};
			return request.detach(receiver);
		}
	};

	void fetch(Discovery &source, const AgentProfile &profile, const QString &key,
			const SpeechTarget &target, ModelsResult report) {
		const QPointer<QObject> receiver(_receiver);
		const auto generation = _session.authGeneration();
		source.pendingTarget = target;
		const auto id = source.request.replace(receiver);
		if (!receiver || !source.request.owns(id)) return;
		auto *handle = _transport.listModels(profile, key, receiver);
		if (!receiver || !source.request.owns(id)) {
			discard(handle);
			return;
		}
		const auto finish = [this, &source, receiver, id, generation, report = std::move(report)](
				bool ok, const QStringList &models, const QString &error) {
			if (!source.request.owns(id)) return;
			const auto bound = source.request.handle;
			const auto completedTarget = std::exchange(source.pendingTarget, SpeechTarget{});
			if (!source.request.finish(_receiver, id) || generation != _session.authGeneration()) return;
			const bool external = &source == &_speech;
			Catalog result;
			if (ok && bound) {
				const auto completed = source.request.serial;
				result.target = completedTarget;
				if (!external) result.models = models;
				result.capabilities = bound->modelCapabilities();
				if (bound) result.speechModels = bound->speechModels();
				if (bound && !external) result.filtered = bound->filteredNonChatCount();
				if (!receiver || !source.request.owns(completed) || generation != _session.authGeneration()) return;
			}
			if (ok && bound) source.cache = result;
			else if (external) source.cache = {};
			if (ok && !bound) {
				report(false, {}, QStringLiteral("Model discovery ended without a response."));
				return;
			}
			report(ok, external ? result.speechModels : models, error);
		};
		source.request.observe(receiver, handle, finish, [finish] {
			finish(false, {}, QStringLiteral("Model discovery ended without a response."));
		});
	}

	QObject *_receiver;
	SessionManager &_session;
	IAgentTransport &_transport;
	Request<AgentRequestHandle> _probe;
	Discovery _chat;
	Discovery _speech;
};

} // namespace OpenMeeting::detail
