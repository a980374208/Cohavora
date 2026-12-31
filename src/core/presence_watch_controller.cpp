// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/presence_watch_controller.h"

#include "src/core/contact_catalog_controller.h"
#include "src/net/session_manager.h"
#include "src/net/user_event_stream_client.h"

#include <QtCore/QDateTime>
#include <QtCore/QSet>

#include <algorithm>

namespace OpenMeeting {

PresenceWatchController::PresenceWatchController(
        SessionManager &session,
        ContactCatalogController &catalog,
        UserEventStreamClient &stream,
        QObject *parent)
    : QObject(parent)
    , _session(session)
    , _catalog(catalog)
    , _stream(stream) {
    _viewportThrottleTimer.setSingleShot(true);
    _viewportThrottleTimer.setInterval(150);
    connect(&_viewportThrottleTimer, &QTimer::timeout, this, &PresenceWatchController::flushViewportWatch);

    connect(&_catalog, &ContactCatalogController::contactsChanged, this, &PresenceWatchController::rebuildFixedWatch);
    connect(&_stream, &UserEventStreamClient::presenceBatchReceived, this, &PresenceWatchController::handlePresenceBatch);
    connect(&_session, &SessionManager::authenticationReset, this, [this](quint64) { clearAll(); });
    connect(&_session, &SessionManager::loggedIn, this, [this](const UserInfo &) {
        if (_watchCore.authGeneration() != _session.authGeneration()) clearAll();
    });
    connect(&_session, &SessionManager::loggedOut, this, [this]() { clearAll(); });
    connect(&_session, &SessionManager::sessionInvalidated, this, [this](SessionInvalidationReason) { clearAll(); });

    _watchCore.Reset(_session.authGeneration());
    rebuildFixedWatch();
}

UserPresence PresenceWatchController::presenceFor(const QString &userId) const {
    const auto it = _presences.constFind(userId);
    if (it != _presences.constEnd()) return *it;
    UserPresence fallback;
    fallback.userId = userId;
    fallback.status = PresenceStatus::Offline;
    return fallback;
}

void PresenceWatchController::setViewportWatchedUsers(const QObject *source, Viewport viewport,
                                                      const QStringList &userIds) {
    if (!_session.isLoggedIn()) return;
    if (_watchCore.authGeneration() != _session.authGeneration()) {
        _watchCore.Reset(_session.authGeneration());
    }
    QStringList normalized;
    QSet<QString> seen;
    normalized.reserve(std::min<int>(static_cast<int>(userIds.size()), kMaxViewportWatch));
    for (const auto &rawItem : userIds) {
        const QString id = rawItem.trimmed();
        if (id.isEmpty() || seen.contains(id)) continue;
        seen.insert(id);
        normalized.push_back(id);
        if (normalized.size() >= kMaxViewportWatch) break;
    }
    normalized.sort();
    auto it = std::find_if(_viewports.begin(), _viewports.end(),
        [source](const auto &item) { return item.owner == source; });
    if (it == _viewports.end()) {
        _viewports.push_back({source, viewport, std::move(normalized)});
    } else {
        if (it->users == normalized) return;
        it->users = std::move(normalized);
    }

    auto pushSource = [&](Viewport targetViewport, cohavora::presence::ViewportSource coreSource) {
        auto found = std::find_if(_viewports.rbegin(), _viewports.rend(),
            [targetViewport](const auto &item) { return item.viewport == targetViewport; });
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        if (found == _viewports.rend()) {
            _watchCore.ClearViewportSource(_session.authGeneration(), coreSource, nowMs);
            return;
        }
        std::vector<std::string> coreIds;
        coreIds.reserve(static_cast<std::size_t>(found->users.size()));
        for (const auto &u : found->users) coreIds.push_back(u.toStdString());
        _watchCore.SetViewportIds(_session.authGeneration(), coreSource, std::move(coreIds), nowMs);
    };
    pushSource(Viewport::Picker, cohavora::presence::ViewportSource::Picker);
    pushSource(Viewport::Page, cohavora::presence::ViewportSource::Page);
    if (!_viewportThrottleTimer.isActive()) {
        _viewportThrottleTimer.start();
    }
}

void PresenceWatchController::removeViewport(const QObject *source) {
    if (!std::erase_if(_viewports, [source](const auto &item) { return item.owner == source; })) {
        return;
    }
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    auto syncViewport = [&](Viewport targetViewport, cohavora::presence::ViewportSource coreSource) {
        auto found = std::find_if(_viewports.rbegin(), _viewports.rend(),
            [targetViewport](const auto &item) { return item.viewport == targetViewport; });
        if (found == _viewports.rend()) {
            _watchCore.ClearViewportSource(_session.authGeneration(), coreSource, nowMs);
        } else {
            std::vector<std::string> coreIds;
            coreIds.reserve(static_cast<std::size_t>(found->users.size()));
            for (const auto &u : found->users) coreIds.push_back(u.toStdString());
            _watchCore.SetViewportIds(_session.authGeneration(), coreSource, std::move(coreIds), nowMs);
        }
    };
    syncViewport(Viewport::Picker, cohavora::presence::ViewportSource::Picker);
    syncViewport(Viewport::Page, cohavora::presence::ViewportSource::Page);
    if (!_viewportThrottleTimer.isActive()) {
        _viewportThrottleTimer.start();
    }
}

void PresenceWatchController::setLocalInMeeting(bool inMeeting, const QString &meetingId) {
    _localInMeeting = inMeeting;
    const QString me = _session.userId();
    if (me.isEmpty()) return;
    UserPresence rec = _presences.value(me);
    rec.userId = me;
    rec.meetingId = inMeeting ? meetingId : QString();
    rec.status = inMeeting ? PresenceStatus::InMeeting
                           : (_stream.state() == EventStreamState::Connected ? PresenceStatus::Online : PresenceStatus::Offline);
    rec.updatedAtMs = QDateTime::currentMSecsSinceEpoch();
    _presences.insert(me, rec);
    emit presencesUpdated({me});
}

void PresenceWatchController::setManualStatus(PresenceStatus status) {
    _stream.setManualPresenceStatus(status);
}

void PresenceWatchController::rebuildFixedWatch() {
    if (!_session.isLoggedIn()) return;
    if (_watchCore.authGeneration() != _session.authGeneration()) {
        _watchCore.Reset(_session.authGeneration());
    }
    const QStringList fixed = _catalog.trackedContactUserIds(kMaxFixedWatch);
    std::vector<std::string> coreIds;
    coreIds.reserve(static_cast<std::size_t>(fixed.size()));
    for (const auto &id : fixed) coreIds.push_back(id.toStdString());
    const auto plan = _watchCore.SetFixedIds(_session.authGeneration(), std::move(coreIds), true);
    if (!plan.should_send) return;
    _viewportThrottleTimer.stop();
    QStringList outFixed;
    outFixed.reserve(static_cast<int>(plan.fixed_ids.size()));
    for (const auto &id : plan.fixed_ids) outFixed.push_back(QString::fromStdString(id));
    QStringList outViewport;
    outViewport.reserve(static_cast<int>(plan.viewport_ids.size()));
    for (const auto &id : plan.viewport_ids) outViewport.push_back(QString::fromStdString(id));
    _stream.sendPresenceWatch(outFixed, outViewport);
}

void PresenceWatchController::flushViewportWatch() {
    if (!_session.isLoggedIn()) return;
    const auto plan = _watchCore.FlushIfDue(
        _session.authGeneration(),
        QDateTime::currentMSecsSinceEpoch(),
        true,
        /*force=*/true);
    if (!plan.should_send) return;
    QStringList outViewport;
    outViewport.reserve(static_cast<int>(plan.viewport_ids.size()));
    for (const auto &id : plan.viewport_ids) outViewport.push_back(QString::fromStdString(id));
    _stream.sendPresenceWatch(std::nullopt, outViewport);
}

void PresenceWatchController::handlePresenceBatch(const std::vector<UserPresence> &items) {
    QStringList changed;
    changed.reserve(static_cast<int>(items.size()));
    const QString me = _session.userId();
    for (auto rec : items) {
        if (rec.userId.isEmpty()) continue;
        const auto prev = _presences.constFind(rec.userId);
        if (rec.userId == me) {
            // Local entry/exit timestamps are on the device clock. Only compare server timestamps,
            // including updates hidden by the authoritative local meeting.
            // Legacy updates without a timestamp are usable only before the first positive version.
            if (rec.updatedAtMs < 0 ||
                (_lastRemoteSelfUpdatedAtMs > 0 && rec.updatedAtMs <= _lastRemoteSelfUpdatedAtMs)) continue;
            _lastRemoteSelfUpdatedAtMs = rec.updatedAtMs;
            if (_localInMeeting) continue;
        } else if (prev != _presences.constEnd() && rec.updatedAtMs < prev->updatedAtMs) {
            continue;
        }
        const bool visibleChange = prev == _presences.constEnd() || prev->status != rec.status ||
            prev->meetingId != rec.meetingId;
        _presences.insert(rec.userId, rec);
        if (visibleChange) {
            changed.push_back(rec.userId);
        }
    }
    if (!changed.isEmpty()) {
        emit presencesUpdated(changed);
    }
}

void PresenceWatchController::clearAll() {
    _viewportThrottleTimer.stop();
    _presences.clear();
    _viewports.clear();
    _watchCore.Reset(_session.authGeneration());
    _lastRemoteSelfUpdatedAtMs = 0;
    _localInMeeting = false;
    emit presencesUpdated({});
    emit viewportWatchesReset();
}

} // namespace OpenMeeting
