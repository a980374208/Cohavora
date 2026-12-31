// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/agent/agent_session_store.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QStringList>
#include <QtCore/QUuid>

#include <algorithm>
#include <utility>

namespace OpenMeeting::detail {

// Qt-thread owner of the account's session list and selection. The stream and
// tools edit one live transcript. Only a snapshot of it goes to disk.
class AgentChatSessions final {
public:
	AgentChatSessions(QVector<AgentChatMessage> &messages, AgentChatMode &mode)
		: _messages(messages), _mode(mode) {}

	[[nodiscard]] const QString &activeId() const { return _activeId; }
	[[nodiscard]] bool available() const { return !_retiring && !_activeId.isEmpty(); }
	[[nodiscard]] bool contains(const QString &id) const { return available() && indexOf(id) >= 0; }

	// During synchronous cancellation the old transcript is still needed for
	// the final save. Do not let a callback export it or start another turn.
	void beginRetirement() { _retiring = true; }

	void restore(AgentSessionStore::LoadedSessions loaded) {
		_items = std::move(loaded.sessions);
		if (_items.isEmpty()) _items.push_back(fresh());
		const int index = indexOf(loaded.activeSessionId);
		activate(index < 0 ? 0 : index, true);
		_retiring = false;
	}

	void retire() {
		_activeId.clear();
		_items.clear();
		_messages.clear();
	}

	void sync(bool updateTimestamp) {
		const int index = indexOf(_activeId);
		if (index < 0) return;
		auto &item = _items[index];
		item.messages = _messages;
		item.summary.chatMode = _mode;
		item.summary.messageCount = _messages.size();
		if (updateTimestamp) item.summary.updatedAt = QDateTime::currentDateTime();
		if (!_messages.isEmpty() &&
				(item.summary.title.trimmed().isEmpty() || item.summary.title == defaultTitle())) {
			item.summary.title = AgentSessionStore::deriveSessionTitle(_messages);
		}
	}

	[[nodiscard]] AgentSessionStore::LoadedSessions snapshot() {
		sync(false);
		return {_activeId, _items};
	}

	[[nodiscard]] QVector<AgentChatSessionSummary> summaries() {
		if (!available()) return {};
		sync(false);
		QVector<AgentChatSessionSummary> out;
		out.reserve(_items.size());
		for (const auto &item : std::as_const(_items)) out.push_back(item.summary);
		std::stable_sort(out.begin(), out.end(), [](const auto &a, const auto &b) {
			return a.updatedAt > b.updatedAt;
		});
		return out;
	}

	[[nodiscard]] QString exportMarkdown(const QString &id) {
		if (!available()) return {};
		sync(false);
		const int index = indexOf(id.isEmpty() ? _activeId : id);
		return index < 0 ? QString() : AgentSessionStore::exportSessionMarkdown(_items.at(index));
	}

	void create() {
		sync(true);
		_items.push_front(fresh());
		activate(0);
	}

	bool select(const QString &id) {
		if (!contains(id)) return false;
		sync(false);
		for (int i = _items.size() - 1; i >= 0; --i) {
			if (_items.at(i).summary.sessionId != id && _items.at(i).messages.isEmpty()) {
				_items.removeAt(i);
			}
		}
		activate(indexOf(id));
		return true;
	}

	bool remove(const QString &id) {
		// Cancellation can synchronously remove another item. Resolve the
		// selection only after all direct slots have returned.
		const int index = indexOf(id);
		if (index < 0) return false;
		_items.removeAt(index);
		if (id != _activeId) return true;
		if (_items.isEmpty()) _items.push_back(fresh());
		std::stable_sort(_items.begin(), _items.end(), [](const auto &a, const auto &b) {
			return a.summary.updatedAt > b.summary.updatedAt;
		});
		activate(0);
		return true;
	}

	bool rename(const QString &id, const QString &title) {
		if (!available()) return false;
		const int index = indexOf(id);
		const auto clean = title.trimmed();
		if (index < 0 || clean.isEmpty()) return false;
		_items[index].summary.title = clean.left(60);
		return true;
	}

	void clearActive() {
		_messages.clear();
		const int index = indexOf(_activeId);
		if (index < 0) return;
		_items[index].summary.title = defaultTitle();
		sync(true);
	}

	void clearAll() {
		retire();
		_items.push_back(fresh());
		activate(0);
	}

	void trimMessages() {
		while (_messages.size() > AgentSessionStore::kMaxMessagesPerSession) _messages.removeFirst();
		// Never retain an orphaned tool message after dropping the start of a turn.
		while (!_messages.isEmpty() && _messages.constFirst().role == AgentChatMessage::Role::Tool) {
			_messages.removeFirst();
		}
	}

	// Commit the edited branch and title before publishing any per-message
	// signals. The canvas removes old replies from the tail towards the user.
	[[nodiscard]] QStringList restart(int userIndex, bool editing, const QString &text,
			const QVector<AgentContextChip> &chips, const QVector<AgentImageAttachment> &images) {
		QStringList removed;
		for (int i = _messages.size() - 1; i > userIndex; --i) removed.push_back(_messages.at(i).id);
		const auto oldTitle = editing ? AgentSessionStore::deriveSessionTitle(_messages) : QString();
		_messages.resize(userIndex + 1);
		if (editing) {
			auto &message = _messages[userIndex];
			message.content = text;
			message.contextChips = chips;
			message.images = images;
			message.timestamp = QDateTime::currentDateTime();
			const int index = indexOf(_activeId);
			if (index >= 0 && _items.at(index).summary.title == oldTitle) {
				_items[index].summary.title = AgentSessionStore::deriveSessionTitle(_messages);
			}
		}
		sync(true);
		return removed;
	}

private:
	static QString defaultTitle() { return QCoreApplication::translate("MeetingUI", "New Chat"); }

	[[nodiscard]] AgentChatSessionData fresh() const {
		AgentChatSessionData item;
		item.summary.sessionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
		item.summary.title = defaultTitle();
		item.summary.createdAt = QDateTime::currentDateTime();
		item.summary.updatedAt = item.summary.createdAt;
		item.summary.chatMode = _mode;
		return item;
	}

	[[nodiscard]] int indexOf(const QString &id) const {
		for (int i = 0; i < _items.size(); ++i) {
			if (_items.at(i).summary.sessionId == id) return i;
		}
		return -1;
	}

	void activate(int index, bool restoring = false) {
		const auto &item = _items.at(index);
		_activeId = item.summary.sessionId;
		_messages = item.messages;
		trimMessages();
		if (!restoring || !_messages.isEmpty()) _mode = item.summary.chatMode;
	}

	QVector<AgentChatMessage> &_messages;
	AgentChatMode &_mode;
	QString _activeId;
	QVector<AgentChatSessionData> _items;
	bool _retiring = false;
};

} // namespace OpenMeeting::detail
