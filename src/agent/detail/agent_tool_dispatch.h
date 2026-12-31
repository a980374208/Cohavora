// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/agent/agent_transport.h"

#include <QtCore/QPointer>
#include <QtCore/QSet>

#include <optional>
#include <utility>

namespace OpenMeeting::detail {

// Both schedule signals can fire for a single refresh. The owner releases
// both connections before resuming or on cancellation.
struct ScheduleWait {
	QMetaObject::Connection upcoming;
	QMetaObject::Connection history;

	void disconnect() {
		QObject::disconnect(upcoming);
		QObject::disconnect(history);
	}
};

// One Qt-thread request, including the interval between the transport
// finishing and the optional catalog prefetch returning.
class AgentChatRequestOwner final {
public:
	explicit AgentChatRequestOwner(QObject *receiver) : _receiver(receiver) {}
	AgentChatRequestOwner(const AgentChatRequestOwner &) = delete;
	AgentChatRequestOwner &operator=(const AgentChatRequestOwner &) = delete;
	~AgentChatRequestOwner() { cancel(); }

	[[nodiscard]] bool active() const { return !_messageId.isEmpty(); }
	[[nodiscard]] bool waiting() const { return _wait.has_value(); }
	[[nodiscard]] bool meetingScoped() const { return _meetingScoped; }
	[[nodiscard]] const QString &messageId() const { return _messageId; }
	[[nodiscard]] uint64_t nonce() const { return _nonce; }
	[[nodiscard]] bool owns(uint64_t nonce) const { return nonce == _nonce && active(); }
	[[nodiscard]] bool receiving(uint64_t nonce) const { return owns(nonce) && !_finished; }

	uint64_t start(QString messageId, bool meetingScoped) {
		Q_ASSERT(!active());
		_messageId = std::move(messageId);
		_meetingScoped = meetingScoped;
		_finished = false;
		return ++_nonce;
	}

	void attach(AgentRequestHandle *handle) { _handle = handle; }

	bool finishTransport(uint64_t nonce) {
		if (!receiving(nonce)) return false;
		_finished = true;
		releaseHandle(false);
		return true;
	}

	void waitForSchedule(ScheduleWait wait) { _wait = std::move(wait); }
	bool resumeSchedule(uint64_t nonce) {
		if (!owns(nonce) || !waiting()) return false;
		clearWait();
		return true;
	}

	void complete() {
		clearWait();
		_messageId.clear();
		_meetingScoped = false;
	}

	void cancel() {
		complete();
		// Invalidate first: cancel() may emit finished synchronously.
		releaseHandle(true);
	}

private:
	void clearWait() {
		if (_wait) _wait->disconnect();
		_wait.reset();
	}
	void releaseHandle(bool cancel) {
		const auto handle = std::exchange(_handle, QPointer<AgentRequestHandle>{});
		if (handle) {
			handle->disconnect(_receiver);
			handle->deleteLater();
			if (cancel) handle->cancel();
		}
	}

	QObject *_receiver;
	QPointer<AgentRequestHandle> _handle;
	std::optional<ScheduleWait> _wait;
	QString _messageId;
	uint64_t _nonce = 0;
	bool _finished = false;
	bool _meetingScoped = false;
};

// Requesting a new answer detaches the previous continuation. Previously
// submitted operations retain their own card and concurrency reservation
// until their receipt arrives or the owning session invalidates them.
class AgentToolDispatch final {
public:
	static constexpr int maxRounds = 4;
	struct ChatBinding {
		QString key;
		uint64_t revision = 0;
		QSet<QByteArray> reads;
		QSet<QByteArray> writes;
	};
	struct Decision {
		SessionGenerationToken token;
		ChatBinding binding;
		int nextRound = 0;
		QStringList summaries;
	};

	AgentToolDispatch() = default;
	AgentToolDispatch(const AgentToolDispatch &) = delete;
	AgentToolDispatch &operator=(const AgentToolDispatch &) = delete;
	~AgentToolDispatch() { reset(); }

	bool reserve(const AgentPendingToolAction &action, const QString &sessionId) {
		if (_running.contains(action.actionId)) return false;
		if (action.concurrencyGroup != AgentConcurrencyGroup::None) {
			for (const auto &owner : std::as_const(_running)) {
				if (owner.group == action.concurrencyGroup) return false;
			}
		}
		_running.insert(action.actionId, Operation{sessionId, action.concurrencyGroup, {}, false});
		return true;
	}

	[[nodiscard]] bool owns(const QString &id, const QString &sessionId) const {
		const auto it = _running.constFind(id);
		return it != _running.cend() && it->sessionId == sessionId;
	}

	void waitForSchedule(const QString &id, ScheduleWait wait) {
		auto it = _running.find(id);
		if (it == _running.end()) {
			wait.disconnect();
			return;
		}
		it->wait = std::move(wait);
	}

	void awaitCatalogWrite(const QString &id) {
		auto it = _running.find(id);
		if (it != _running.end()) it->awaitingWrite = true;
	}
	[[nodiscard]] QString catalogWrite() const {
		for (auto it = _running.cbegin(); it != _running.cend(); ++it) {
			if (it->awaitingWrite) return it.key();
		}
		return {};
	}

	void release(const QString &id) {
		auto it = _running.find(id);
		if (it == _running.end()) return;
		it->wait.disconnect();
		_running.erase(it);
	}
	void reset() {
		cancelContinuation();
		for (auto &op : _running) op.wait.disconnect();
		_running.clear();
	}
	void cancelContinuation() { _round.reset(); }
	void expire(const QString &id) {
		release(id);
		if (belongsToRound(id)) cancelContinuation();
	}
	[[nodiscard]] bool belongsToRound(const QString &id) const {
		return _round && _round->pending.contains(id);
	}
	[[nodiscard]] QStringList pendingIds() const {
		return _round ? _round->pending.values() : QStringList{};
	}

	void beginRound(uint64_t turn, const SessionGenerationToken &token, ChatBinding binding,
			int number, bool automaticResults, const QStringList &orderedIds) {
		auto &round = _round.emplace();
		round.turn = turn;
		round.token = token;
		round.binding = std::move(binding);
		round.number = number;
		round.needsModel = automaticResults;
		round.orderedIds = orderedIds;
		round.pending = QSet<QString>(orderedIds.cbegin(), orderedIds.cend());
	}

	[[nodiscard]] std::optional<Decision> settle(uint64_t turn, const QString &id,
			bool approved, bool succeeded, bool transition, bool readOnly,
			const QByteArray &signature, const QString &summary) {
		if (!_round || _round->turn != turn || !_round->pending.remove(id)) return {};
		auto &round = *_round;
		round.approved |= approved;
		round.transition |= transition;
		round.failed |= !approved || !succeeded;
		round.needsModel |= summary.isEmpty();
		if (approved && succeeded) {
			if (readOnly) {
				if (!round.wrote) round.binding.reads.insert(signature);
			} else {
				// A read started before a sibling write may complete after it.
				// Do not deduplicate a fresh read using that stale snapshot.
				round.wrote = true;
				round.binding.writes.insert(signature);
				round.binding.reads.clear();
			}
			if (!summary.isEmpty()) round.summaries.insert(id, summary);
		} else if (!approved && !readOnly) {
			round.binding.writes.insert(signature);
		}
		if (!round.pending.isEmpty()) return {};

		Decision result;
		result.token = round.token;
		result.binding = std::move(round.binding);
		if (round.approved && !round.transition && round.number < maxRounds &&
				(round.needsModel || round.failed)) {
			result.nextRound = round.number + 1;
		} else if (round.approved && !round.failed) {
			for (const auto &actionId : round.orderedIds) {
				const auto summary = round.summaries.value(actionId);
				if (!summary.isEmpty()) result.summaries.push_back(summary);
			}
		}
		_round.reset(); // consume before any caller emits or starts a request
		return result;
	}

private:
	struct Operation {
		QString sessionId;
		AgentConcurrencyGroup group;
		ScheduleWait wait;
		bool awaitingWrite = false;
	};
	struct Round {
		uint64_t turn = 0;
		SessionGenerationToken token;
		ChatBinding binding;
		int number = 0;
		QStringList orderedIds;
		QSet<QString> pending;
		QHash<QString, QString> summaries;
		bool approved = false;
		bool wrote = false;
		bool transition = false;
		bool failed = false;
		bool needsModel = false;
	};
	QHash<QString, Operation> _running;
	std::optional<Round> _round;
};

} // namespace OpenMeeting::detail
