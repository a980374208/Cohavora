// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <QtCore/QCoreApplication>
#include "src/core/meeting_catalog_controller.h"

#include "src/net/openmeeting_http_client.h"
#include "src/net/session_manager.h"

#include <QtCore/QPointer>

#include <algorithm>
#include <utility>

namespace OpenMeeting {
namespace {

HttpError localError(const QString &message) {
    HttpError error;
    error.code = static_cast<int>(ErrorCode::ParseError);
    error.message = message;
    return error;
}

} // namespace

MeetingCatalogController::Backend MeetingCatalogController::defaultBackend(SessionManager &session) {
    Backend backend;
    backend.getMeetings = [&session](const std::vector<MeetingStatus> &statuses,
                                     ResultCallback<MeetingList> callback) {
        session.httpClient().getMeetings(statuses, std::move(callback));
    };
    backend.getMeetingInfo = [&session](const QString &meetingId,
                                        ResultCallback<MeetingCatalogDetail> callback) {
        session.httpClient().getMeetingInfo(meetingId, std::move(callback));
    };
    backend.bookMeeting = [&session](const MeetingBookingRequest &request,
                                     ResultCallback<MeetingCatalogDetail> callback) {
        auto effectiveRequest = request;
        if (!effectiveRequest.e2eeRequired.has_value()) {
            effectiveRequest.e2eeRequired = session.meetingSecurityPreferences().allMeetingsE2ee;
        }
        session.httpClient().bookMeeting(effectiveRequest, std::move(callback));
    };
    backend.updateMeeting = [&session](const MeetingUpdateRequest &request,
                                       ResultCallback<bool> callback) {
        session.httpClient().updateMeeting(request, std::move(callback));
    };
    backend.cancelMeeting = [&session](const QString &meetingId,
                                       ResultCallback<bool> callback) {
        session.httpClient().cancelMeeting(meetingId, std::move(callback));
    };
    return backend;
}

MeetingCatalogController::MeetingCatalogController(SessionManager &session, QObject *parent)
    : MeetingCatalogController(session, defaultBackend(session), parent) {
}

MeetingCatalogController::MeetingCatalogController(
        SessionManager &session, Backend backend, QObject *parent)
    : QObject(parent)
    , _session(session)
    , _backend(std::move(backend)) {
    connect(&_session, &SessionManager::authenticationReset, this,
            [this](quint64) { handleAccountChange(false); });
    connect(&_session, &SessionManager::loggedIn, this,
            [this](const UserInfo &) { handleAccountChange(true); });
    connect(&_session, &SessionManager::loggedOut, this,
            [this] { handleAccountChange(false); });
    connect(&_session, &SessionManager::sessionInvalidated, this,
            [this](SessionInvalidationReason) { handleAccountChange(false); });
    _catalogCore.ResetForAuthGeneration(_session.authGeneration());
}

std::optional<MeetingCatalogController::RequestContext>
MeetingCatalogController::captureContext() const {
    if (!_session.isLoggedIn()) return std::nullopt;
    RequestContext context;
    context.authGeneration = _session.authGeneration();
    context.httpRevision = _session.httpClient().authRevision();
    context.sessionService = _session.serverBaseUrl();
    context.httpService = _session.httpClient().baseUrl();
    context.userId = _session.userId();
    if (context.userId.isEmpty()) return std::nullopt;
    return context;
}

bool MeetingCatalogController::isContextCurrent(const RequestContext &context) const {
    return _session.isLoggedIn() && _session.authGeneration() == context.authGeneration &&
        _session.httpClient().authRevision() == context.httpRevision &&
        _session.serverBaseUrl() == context.sessionService &&
        _session.httpClient().baseUrl() == context.httpService &&
        _session.userId() == context.userId;
}

bool MeetingCatalogController::refreshUpcoming() {
    return startListQuery(false);
}

bool MeetingCatalogController::refreshHistory() {
    return startListQuery(true);
}

MeetingList MeetingCatalogController::projectUpcomingMeetings(
        const MeetingList &meetings, const RequestContext &context) const {
    MeetingList projected = meetings;
    if (_activeMeeting && isContextCurrent(_activeMeeting->context)) {
        const auto &active = _activeMeeting->meeting;
        const auto existing = std::find_if(projected.begin(), projected.end(),
            [&](const MeetingRecord &meeting) { return meeting.meetingId == active.meetingId; });
        auto merged = existing != projected.end() ? *existing : active;
        // Room metadata owns the live identity/role fields. The catalog still
        // supplies scheduling and settings that the room projection omits.
        merged.hostUserId = active.hostUserId;
        merged.status = active.status;
        merged.rawStatus = active.rawStatus;
        merged.title = active.title;
        merged.creatorUserId = active.creatorUserId;
        merged.startTimeSeconds = active.startTimeSeconds;
        projected.erase(std::remove_if(projected.begin(), projected.end(),
            [&](const MeetingRecord &meeting) { return meeting.meetingId == active.meetingId; }),
            projected.end());
        projected.push_back(std::move(merged));
    }
    projected.erase(std::remove_if(projected.begin(), projected.end(),
        [&](const MeetingRecord &meeting) {
            if (meeting.status != MeetingStatus::InProgress) return false;
            const auto &host = meeting.hostUserId.isEmpty()
                ? meeting.creatorUserId : meeting.hostUserId;
            if (!host.isEmpty() && host == context.userId) return false;
            return std::find(meeting.inviteeUserIds.begin(), meeting.inviteeUserIds.end(),
                             context.userId) == meeting.inviteeUserIds.end();
        }), projected.end());
    return projected;
}

void MeetingCatalogController::setActiveMeeting(const MeetingRecord &meeting) {
    const auto context = captureContext();
    if (!context || meeting.meetingId.isEmpty() || meeting.status != MeetingStatus::InProgress) return;
    if (_catalogCore.authGeneration() != context->authGeneration) {
        _catalogCore.ResetForAuthGeneration(context->authGeneration);
    }
    _catalogCore.BeginUpcomingRefresh(context->authGeneration);
    _catalogCore.SetActiveMeeting(
        context->authGeneration,
        meeting.meetingId.toStdString(),
        meeting.meetingId.toStdString());
    // Publish one coherent snapshot. Invalidating through the usual helper
    // would emit before the host change and permit observers to reenter it.
    ++_upcomingGeneration;
    _activeMeeting = ActiveMeeting{*context, meeting};
    _upcoming.meetings = projectUpcomingMeetings(_upcoming.meetings, *context);
    _upcoming.refreshing = false;
    _upcoming.hasSnapshot = true;
    _upcoming.state = _upcoming.meetings.empty()
        ? MeetingCatalogLoadState::Empty : MeetingCatalogLoadState::Ready;
    _upcoming.error = {};
    emit upcomingChanged();
}

void MeetingCatalogController::clearActiveMeeting() {
    if (!_activeMeeting) return;
    _catalogCore.SetActiveMeeting(_catalogCore.authGeneration(), {}, {});
    _activeMeeting.reset();
    // Keep the last visible snapshot until the caller refreshes from the
    // server; no known-meeting cache survives the room or account lifecycle.
    invalidateUpcomingQuery();
}

bool MeetingCatalogController::startListQuery(bool history) {
    auto context = captureContext();
    auto &state = history ? _history : _upcoming;
    auto &generation = history ? _historyGeneration : _upcomingGeneration;
    const auto signal = history ? &MeetingCatalogController::historyChanged
                                : &MeetingCatalogController::upcomingChanged;
    if (!context || !_backend.getMeetings) {
        state = {};
        state.state = MeetingCatalogLoadState::Error;
        state.error = localError(QCoreApplication::translate("MeetingUI", "Meeting catalog requires an authenticated account."));
        emit (this->*signal)();
        return false;
    }

    if (_catalogCore.authGeneration() != context->authGeneration) {
        _catalogCore.ResetForAuthGeneration(context->authGeneration);
    }
    const auto beginRes = history
        ? _catalogCore.BeginHistoryRefresh(context->authGeneration)
        : _catalogCore.BeginUpcomingRefresh(context->authGeneration);
    if (!beginRes.accepted) return false;
    (history ? _historyRefreshPending : _upcomingRefreshPending) = false;
    const auto requestGeneration = ++generation;
    const quint64 coreGeneration = beginRes.generation;
    state.refreshing = true;
    state.error = {};
    if (!state.hasSnapshot) state.state = MeetingCatalogLoadState::Loading;
    const QPointer<MeetingCatalogController> self(this);
    emit (this->*signal)();
    if (!self || !isContextCurrent(*context) || generation != requestGeneration) return false;

    const std::vector<MeetingStatus> statuses = history
        ? std::vector<MeetingStatus>{MeetingStatus::Completed}
        : std::vector<MeetingStatus>{MeetingStatus::Scheduled, MeetingStatus::InProgress};
    auto request = _backend.getMeetings;
    request(statuses,
        [self, context = *context, requestGeneration, coreGeneration, history](
                bool ok, const MeetingList &meetings, const HttpError &error) {
            if (!self || !self->isContextCurrent(context)) return;
            auto &currentGeneration = history ? self->_historyGeneration : self->_upcomingGeneration;
            if (currentGeneration != requestGeneration) return;
            const auto completeRes = history
                ? self->_catalogCore.CompleteHistoryRefresh(context.authGeneration, coreGeneration, ok)
                : self->_catalogCore.CompleteUpcomingRefresh(context.authGeneration, coreGeneration, ok);
            if (!completeRes.accepted || completeRes.ignored_stale) return;
            ++currentGeneration;
            auto &current = history ? self->_history : self->_upcoming;
            current.refreshing = false;
            current.error = error;
            if (completeRes.commit_snapshot && ok) {
                current.meetings = history ? meetings : self->projectUpcomingMeetings(meetings, context);
                current.hasSnapshot = true;
                current.state = current.meetings.empty() ? MeetingCatalogLoadState::Empty
                                                        : MeetingCatalogLoadState::Ready;
                current.error = {};
            } else if (current.hasSnapshot) {
                current.state = current.meetings.empty() ? MeetingCatalogLoadState::Empty
                                                         : MeetingCatalogLoadState::Ready;
            } else if (completeRes.deferred_due_to_write) {
                current.state = MeetingCatalogLoadState::Loading;
            } else {
                current.state = MeetingCatalogLoadState::Error;
                current.meetings.clear();
            }
            if (completeRes.deferred_due_to_write) {
                (history ? self->_historyRefreshPending : self->_upcomingRefreshPending) = true;
            }
            if (history) emit self->historyChanged();
            else emit self->upcomingChanged();
            if (self && completeRes.deferred_due_to_write) self->refreshWhenWritesSettle(context);
        });
    return true;
}

bool MeetingCatalogController::loadMeetingDetail(const QString &meetingId) {
    auto context = captureContext();
    if (meetingId.isEmpty() || !context || !_backend.getMeetingInfo) {
        _detail = {};
        _detail.meetingId = meetingId;
        _detail.state = MeetingCatalogLoadState::Error;
        _detail.error = localError(meetingId.isEmpty()
            ? QCoreApplication::translate("MeetingUI", "Meeting ID is empty.")
            : QCoreApplication::translate("MeetingUI", "Meeting detail requires an authenticated account."));
        emit detailChanged();
        return false;
    }

    const bool sameMeeting = _detail.meetingId == meetingId;
    const auto requestGeneration = ++_detailGeneration;
    if (!sameMeeting) _detail = {};
    _detail.meetingId = meetingId;
    _detail.refreshing = true;
    _detail.error = {};
    if (!_detail.hasSnapshot) _detail.state = MeetingCatalogLoadState::Loading;
    const QPointer<MeetingCatalogController> self(this);
    emit detailChanged();
    if (!self || !isContextCurrent(*context) || _detailGeneration != requestGeneration) return false;

    auto request = _backend.getMeetingInfo;
    request(meetingId,
        [self, context = *context, requestGeneration, meetingId](
                bool ok, const MeetingCatalogDetail &detail, const HttpError &error) {
            if (!self || !self->isContextCurrent(context) ||
                self->_detailGeneration != requestGeneration || self->_detail.meetingId != meetingId) return;
            ++self->_detailGeneration;
            self->_detail.refreshing = false;
            self->_detail.error = error;
            if (ok && detail.record.meetingId == meetingId) {
                self->_detail.detail = detail;
                self->_detail.hasSnapshot = true;
                self->_detail.state = MeetingCatalogLoadState::Ready;
                self->_detail.error = {};
            } else if (ok) {
                self->_detail.state = self->_detail.hasSnapshot
                    ? MeetingCatalogLoadState::Ready : MeetingCatalogLoadState::Error;
                self->_detail.error = localError(QCoreApplication::translate("MeetingUI", "Meeting detail ID does not match the request."));
            } else if (self->_detail.hasSnapshot) {
                self->_detail.state = MeetingCatalogLoadState::Ready;
            } else {
                self->_detail.state = MeetingCatalogLoadState::Error;
                self->_detail.detail.reset();
            }
            emit self->detailChanged();
        });
    return true;
}

void MeetingCatalogController::clearMeetingDetail() {
    ++_detailGeneration;
    _catalogCore.BeginDetailRefresh(_catalogCore.authGeneration(), _detail.meetingId.toStdString());
    _detail = {};
    emit detailChanged();
}

void MeetingCatalogController::invalidateUpcomingQuery() {
    ++_upcomingGeneration;
    _catalogCore.BeginUpcomingRefresh(_catalogCore.authGeneration());
    if (!_upcoming.refreshing) return;
    _upcoming.refreshing = false;
    _upcoming.state = _upcoming.hasSnapshot
        ? (_upcoming.meetings.empty() ? MeetingCatalogLoadState::Empty : MeetingCatalogLoadState::Ready)
        : MeetingCatalogLoadState::Idle;
    emit upcomingChanged();
}

void MeetingCatalogController::invalidateDetailQuery(const QString &meetingId) {
    if (_detail.meetingId != meetingId) return;
    ++_detailGeneration;
    _catalogCore.BeginDetailRefresh(_catalogCore.authGeneration(), meetingId.toStdString());
    if (!_detail.refreshing) return;
    _detail.refreshing = false;
    _detail.state = _detail.hasSnapshot ? MeetingCatalogLoadState::Ready
                                       : MeetingCatalogLoadState::Idle;
    emit detailChanged();
}

void MeetingCatalogController::publishWriteFailure(
        MeetingWriteKind kind, const QString &meetingId, const QString &message) {
    _lastWrite = {};
    _lastWrite.kind = kind;
    _lastWrite.meetingId = meetingId;
    _lastWrite.error = localError(message);
    emit writeStateChanged();
}

void MeetingCatalogController::refreshWhenWritesSettle(const RequestContext &context) {
    if (_catalogCore.inFlightWriteCount() || !isContextCurrent(context)) return;
    const QPointer<MeetingCatalogController> self(this);
    if (_upcomingRefreshPending) refreshUpcoming();
    if (self && _historyRefreshPending && !_catalogCore.inFlightWriteCount() &&
        isContextCurrent(context)) refreshHistory();
}

struct MeetingCatalogController::WriteOpGuard {
    WriteOpGuard(MeetingCatalogController *owner, RequestContext ctx, quint64 writeId,
                 MeetingWriteKind op, QString meeting)
        : self(owner), context(std::move(ctx)), id(writeId), kind(op), meetingId(std::move(meeting)) {}
    WriteOpGuard(const WriteOpGuard &) = delete;
    WriteOpGuard &operator=(const WriteOpGuard &) = delete;

    QPointer<MeetingCatalogController> self;
    RequestContext context;
    quint64 id;
    MeetingWriteKind kind;
    QString meetingId;
    bool completed = false;

    void finish(bool ok, const HttpError &error, const QString &bookedId = {}) {
        if (std::exchange(completed, true) || !self) return;
        self->finishWrite(context, id, kind, kind == MeetingWriteKind::Book ? bookedId : meetingId,
                          ok, error);
    }

    ~WriteOpGuard() {
        if (completed || !self) return;
        // The last copy of a discarded backend callback can die off the UI thread.
        QMetaObject::invokeMethod(self, [owner = self, ctx = context, writeId = id,
                                         op = kind, meeting = meetingId] {
            if (owner) owner->finishWrite(ctx, writeId, op, meeting, false, {});
        }, Qt::QueuedConnection);
    }
};

std::shared_ptr<MeetingCatalogController::WriteOpGuard> MeetingCatalogController::beginWrite(
        const RequestContext &context, MeetingWriteKind kind, const QString &meetingId) {
    if (_catalogCore.authGeneration() != context.authGeneration) {
        _catalogCore.ResetForAuthGeneration(context.authGeneration);
    }
    const auto id = _catalogCore.BeginWriteOperation(context.authGeneration).write_id;
    auto guard = std::make_shared<WriteOpGuard>(this, context, id, kind, meetingId);
    if (kind == MeetingWriteKind::Book) _bookingGeneration = id;
    else _meetingWriteGenerations.insert(meetingId, id);
    const auto current = [&] { return guard->self && isContextCurrent(context); };
    invalidateUpcomingQuery();
    if (!current()) return {};
    if (kind != MeetingWriteKind::Book) invalidateDetailQuery(meetingId);
    if (!current()) return {};
    _lastWrite = {kind, meetingId, true, false, {}};
    emit writeStateChanged();
    return current() ? guard : nullptr;
}

void MeetingCatalogController::finishWrite(RequestContext context, quint64 id,
        MeetingWriteKind kind, QString meetingId, bool ok, const HttpError &error) {
    // A transport revision can expire without a new account. Release only this
    // request's slot even then, without committing the obsolete response.
    const bool current = isContextCurrent(context);
    const auto done = _catalogCore.CompleteWriteOperation(context.authGeneration, id, current && ok);
    if (!done.accepted) return;
    if (kind == MeetingWriteKind::Book) _bookingGeneration.reset();
    else _meetingWriteGenerations.remove(meetingId);
    if (!current) {
        if (_lastWrite.kind == kind && _lastWrite.meetingId == meetingId) _lastWrite = {};
        emit writeStateChanged();
        return;
    }
    _lastWrite = {kind, meetingId, false, ok, error};
    _upcomingRefreshPending |= done.should_refresh_upcoming;
    _historyRefreshPending |= done.should_refresh_history;
    const QPointer<MeetingCatalogController> self(this);
    if (ok && kind == MeetingWriteKind::Cancel && _detail.meetingId == meetingId) {
        clearMeetingDetail();
        if (!self || !isContextCurrent(context)) return;
    }
    emit writeStateChanged();
    if (!self || !isContextCurrent(context)) return;
    if (ok && kind == MeetingWriteKind::Update && !_meetingWriteGenerations.contains(meetingId) &&
        _detail.meetingId == meetingId) loadMeetingDetail(meetingId);
    if (self) refreshWhenWritesSettle(context);
}

bool MeetingCatalogController::bookMeeting(const MeetingBookingRequest &request) {
    QString message;
    auto context = captureContext();
    if (!validateMeetingBookingRequest(request, &message) || !context ||
        !_backend.bookMeeting || _bookingGeneration) {
        if (!context) message = QCoreApplication::translate("MeetingUI", "Meeting booking requires an authenticated account.");
        else if (_bookingGeneration) message = QCoreApplication::translate("MeetingUI", "A meeting booking request is already in progress.");
        else if (!_backend.bookMeeting) message = QCoreApplication::translate("MeetingUI", "Meeting booking backend is unavailable.");
        publishWriteFailure(MeetingWriteKind::Book, {}, message);
        return false;
    }

    auto guard = beginWrite(*context, MeetingWriteKind::Book, {});
    if (!guard) return false;
    auto operation = _backend.bookMeeting;
    operation(request, [guard](bool ok, const MeetingCatalogDetail &detail, const HttpError &error) {
        guard->finish(ok, error, ok ? detail.record.meetingId : QString());
    });
    return true;
}

bool MeetingCatalogController::updateMeeting(const MeetingUpdateRequest &request) {
    QString message;
    auto context = captureContext();
    if (!validateMeetingUpdateRequest(request, &message) || !context ||
        !_backend.updateMeeting || _meetingWriteGenerations.contains(request.meetingId)) {
        if (!context) message = QCoreApplication::translate("MeetingUI", "Meeting update requires an authenticated account.");
        else if (_meetingWriteGenerations.contains(request.meetingId)) {
            message = QCoreApplication::translate("MeetingUI", "A write request for this meeting is already in progress.");
        } else if (!_backend.updateMeeting) message = QCoreApplication::translate("MeetingUI", "Meeting update backend is unavailable.");
        publishWriteFailure(MeetingWriteKind::Update, request.meetingId, message);
        return false;
    }

    auto guard = beginWrite(*context, MeetingWriteKind::Update, request.meetingId);
    if (!guard) return false;
    auto operation = _backend.updateMeeting;
    operation(request, [guard](bool ok, const bool &, const HttpError &error) {
        guard->finish(ok, error);
    });
    return true;
}

bool MeetingCatalogController::cancelMeeting(const QString &meetingId) {
    auto context = captureContext();
    if (meetingId.isEmpty() || !context || !_backend.cancelMeeting ||
        _meetingWriteGenerations.contains(meetingId)) {
        QString message;
        if (meetingId.isEmpty()) message = QCoreApplication::translate("MeetingUI", "Meeting ID is empty.");
        else if (!context) message = QCoreApplication::translate("MeetingUI", "Meeting cancellation requires an authenticated account.");
        else if (_meetingWriteGenerations.contains(meetingId)) {
            message = QCoreApplication::translate("MeetingUI", "A write request for this meeting is already in progress.");
        } else message = QCoreApplication::translate("MeetingUI", "Meeting cancellation backend is unavailable.");
        publishWriteFailure(MeetingWriteKind::Cancel, meetingId, message);
        return false;
    }

    auto guard = beginWrite(*context, MeetingWriteKind::Cancel, meetingId);
    if (!guard) return false;
    auto operation = _backend.cancelMeeting;
    operation(meetingId, [guard](bool ok, const bool &, const HttpError &error) {
        guard->finish(ok, error);
    });
    return true;
}

void MeetingCatalogController::handleAccountChange(bool reload) {
    _catalogCore.ResetForAuthGeneration(_session.authGeneration());
    ++_upcomingGeneration;
    ++_historyGeneration;
    ++_detailGeneration;
    _bookingGeneration.reset();
    _meetingWriteGenerations.clear();
    _upcomingRefreshPending = false;
    _historyRefreshPending = false;
    _activeMeeting.reset();
    _upcoming = {};
    _history = {};
    _detail = {};
    _lastWrite = {};
    const QPointer<MeetingCatalogController> self(this);
    emit upcomingChanged();
    if (!self) return;
    emit historyChanged();
    if (!self) return;
    emit detailChanged();
    if (!self) return;
    emit writeStateChanged();
    if (!self || !reload || !_session.isLoggedIn() || _session.isGuestSession()) return;
    refreshUpcoming();
    if (self && _session.isLoggedIn()) refreshHistory();
}

} // namespace OpenMeeting
