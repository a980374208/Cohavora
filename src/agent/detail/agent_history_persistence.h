// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/agent/agent_coordinator.h"
#include "src/agent/agent_session_store.h"

#include <QtCore/QTimer>

#include <functional>
#include <future>
#include <optional>
#include <utility>

namespace OpenMeeting::detail {

// One account can have one write in flight and one request for a newer snapshot.
// Only the Qt thread reads live sessions. Workers receive immutable value copies.
class AgentHistoryPersistence final {
public:
	using Error = AgentCoordinator::HistoryError;
	using Snapshot = AgentSessionStore::LoadedSessions;
	enum class Removal { ClearSessions, DisablePersistence };

	AgentHistoryPersistence(QSettings &settings, const AgentProfile &profile,
			std::function<Snapshot()> capture, std::function<void()> changed)
		: _settings(settings)
		, _store(AgentSessionStore::resolveBaseDirectory(settings))
		, _profile(profile)
		, _capture(std::move(capture))
		, _changed(std::move(changed)) {
		_timer.setSingleShot(true);
		_timer.setInterval(250);
		QObject::connect(&_timer, &QTimer::timeout, &_timer, [this] { flush(); });
	}
	~AgentHistoryPersistence() { discardWrites(); }

	[[nodiscard]] Error error() const { return _error; }

	[[nodiscard]] Snapshot open(QString account) {
		Q_ASSERT(!_account);
		_account = std::move(account);
		auto saved = _unsaved.take(*_account);
		const bool hasEdits = _profile.persistChatHistory && !saved.snapshot.sessions.isEmpty();
		const bool removalPending = _settings.value(removalKey(), false).toBool();
		_cleared = removalPending && !hasEdits;
		if (removalPending) {
			if (clearFile()) {
				saved.error = Error::None;
				saved.snapshot.writable = true;
			} else {
				saved.error = Error::Remove;
			}
		}
		if (!hasEdits) {
			saved.snapshot = {};
			if (_profile.persistChatHistory && saved.error != Error::Remove) {
				saved.snapshot = _store.loadAccountSessions(*_account);
				saved.error = saved.snapshot.writable ? Error::None : Error::Save;
			}
		}
		_writable = saved.snapshot.writable;
		_error = saved.error;
		if (hasEdits && _error == Error::None) schedule();
		return std::move(saved.snapshot);
	}

	// Publish only after the coordinator has installed the matching session list.
	void publishError() {
		if (_published == _error || _retiring) return;
		_published = _error;
		const auto changed = _changed;
		changed();
	}

	void schedule() {
		_cleared = false;
		if (canSave() && !_timer.isActive()) _timer.start();
	}

	void flush() {
		_timer.stop();
		_cleared = false;
		if (!canSave()) return;
		if (_write.valid()) {
			_queued = true;
			return;
		}
		const auto revision = ++_revision;
		try {
			_write = std::async(std::launch::async,
				[this, receiver = &_timer, store = _store, account = *_account, snapshot = _capture(), revision] {
					bool saved = false;
					try {
						saved = store.saveAccountSessions(account, snapshot.activeSessionId, snapshot.sessions);
					} catch (const std::exception &) {
						// Preserve the last atomic file and let the owner retry the newest snapshot.
					}
					QMetaObject::invokeMethod(receiver, [this, revision] { finish(revision); }, Qt::QueuedConnection);
					return saved;
				});
		} catch (const std::system_error &) {
			_error = Error::Save;
			publishError();
		}
	}

	// Join before the account key, session list or archive key can change.
	// Do not emit a retiring account's error into the next account's UI.
	void retire(bool keepEdits) {
		if (!_account) return;
		_retiring = true;
		// An explicit clear leaves no dirty work. Never recreate the file on logout.
		if (_timer.isActive() || _error == Error::Save) flush();
		while (_write.valid()) finish(_revision);
		if (keepEdits && !_cleared && _error != Error::None && _profile.persistChatHistory) {
			auto snapshot = _capture();
			snapshot.writable = _writable;
			_unsaved.insert(*_account, Unsaved{std::move(snapshot), _error});
		}
		++_revision;
		_account.reset();
		_retiring = false;
	}

	bool remove(Removal reason) {
		if (!_account) return false;
		discardWrites();
		// Disabling storage leaves the live sessions unchanged. Preserve a
		// previous clear until schedule() or flush() records a real edit.
		if (reason == Removal::ClearSessions) _cleared = true;
		const bool removed = clearFile();
		if (removed) _writable = true;
		_error = removed ? Error::None : Error::Remove;
		publishError();
		return removed;
	}

	void retry() {
		if (!_account) return;
		if (_error == Error::Remove) {
			if (!clearFile()) return;
			_writable = true;
			_error = Error::None;
		}
		if (!_cleared && canSave()) flush();
		else publishError();
	}

private:
	struct Unsaved {
		Snapshot snapshot;
		Error error = Error::None;
	};

	[[nodiscard]] bool canSave() const {
		return _account && _profile.persistChatHistory && _writable && _error != Error::Remove;
	}

	void finish(quint64 revision) {
		if (revision != _revision || !_write.valid()) return;
		const bool saved = _write.get();
		if (std::exchange(_queued, false)) {
			flush();
			return;
		}
		_error = saved ? Error::None : Error::Save;
		publishError();
	}

	void discardWrites() {
		_timer.stop();
		_queued = false;
		++_revision;
		if (_write.valid()) _write.get();
	}

	[[nodiscard]] QString removalKey() const {
		return QStringLiteral("agent/historyRemovalPending/") + *_account;
	}

	bool clearFile() {
		const bool removed = _store.clearAccountSessions(*_account);
		const auto key = removalKey();
		const bool pending = !removed;
		if (_settings.value(key, false).toBool() != pending) {
			if (removed) _settings.remove(key);
			else _settings.setValue(key, true);
			_settings.sync();
		}
		return removed;
	}

	QSettings &_settings;
	AgentSessionStore _store;
	const AgentProfile &_profile;
	std::function<Snapshot()> _capture;
	std::function<void()> _changed;
	std::optional<QString> _account;
	QHash<QString, Unsaved> _unsaved;
	QTimer _timer;
	std::future<bool> _write;
	quint64 _revision = 0;
	bool _queued = false;
	bool _cleared = false;
	bool _writable = true;
	bool _retiring = false;
	Error _error = Error::None;
	Error _published = Error::None;
};

} // namespace OpenMeeting::detail
