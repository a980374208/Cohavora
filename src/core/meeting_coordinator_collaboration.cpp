// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/meeting_coordinator.h"
#include "src/core/detail/meeting_coordinator_internal.h"
#include "src/core/whiteboard/whiteboard_protocol.h"
#include "src/core/whiteboard/whiteboard_session_controller.h"
#include "src/core/danmaku/danmaku_session_controller.h"
#include "src/core/poll/poll_session_controller.h"

#include <QtCore/QPointer>
#include <QtCore/QThread>

#include <algorithm>
#include <set>
#include <utility>

namespace OpenMeeting {
using namespace mc_detail;

void MeetingCoordinator::CollaborationSession::attach(MeetingSessionRuntime &runtime, livekit::Room &room) {
    retire();
    danmaku = std::make_shared<livekit::danmaku::DanmakuSessionController>(
        runtime.strand(), runtime.executorLifetime());
    danmakuListener = std::make_shared<livekit::danmaku::RoomDanmakuListener>(danmaku);
    room.AddListener(danmakuListener);

    polls = std::make_shared<livekit::poll::PollSessionController>(
        runtime.strand(), runtime.executorLifetime());
    pollListener = std::make_shared<livekit::poll::RoomPollListener>(polls);
    room.AddListener(pollListener);
}

void MeetingCoordinator::CollaborationSession::retire() {
    if (danmaku) danmaku->Retire();
    if (polls) polls->Retire();
    *this = {};
}

void MeetingCoordinator::configureWhiteboardRuntimeOnUiThread() {
    Q_ASSERT(QThread::currentThread() == thread());
    auto session = _sessionRuntime;
    auto room = _room;
    if (!session || !room || !_sessionRunning.load(std::memory_order_acquire)) return;
    const auto controller = session->whiteboardController();
    if (!controller || controller->retired()) return;
    const QString authority = _meetingDetail.effectiveHostUserId();
    QString localIdentity = session->localUserId();
    if (localIdentity.isEmpty() && room->local_participant())
        localIdentity = QString::fromStdString(room->local_participant()->identity());
    if (authority.isEmpty() || localIdentity.isEmpty() || _roomInfo.sid.isEmpty()) {
        configureDanmakuAndPollOnUiThread();
        return;
    }
    const auto generation = session->generation();
    if (_whiteboardProjectionSession != generation || !_whiteboardProjectionRevision) {
        _whiteboardProjectionSession = generation;
        _whiteboardProjectionRevision = std::make_shared<uint64_t>(0);
    }
    const auto projectionRevision = _whiteboardProjectionRevision;
    const auto hostRevision = _meetingHostRevision;
    livekit::whiteboard::SessionConfig controllerConfig;
    controllerConfig.documentId = livekit::whiteboard::deriveDocumentId(
        _currentMeetingId.toStdString(), _roomInfo.sid.toStdString());
    controllerConfig.localIdentity = localIdentity.toStdString();
    controllerConfig.authorityIdentity = authority.toStdString();
    controllerConfig.initialPeers.reserve(_roster.participants.size());
    for (const auto &[identity, participant] : _roster.participants) {
        if (participant.participantKey.incarnation == 0) continue;
        controllerConfig.initialPeers.push_back({identity.toStdString(),
            participant.participantKey.native_room_generation,
            participant.participantKey.incarnation});
    }
    session->post([gate = _sessionUiGate, session, controller, room, generation,
                   projectionRevision, hostRevision,
                   controllerConfig = std::move(controllerConfig)]() mutable {
        if (!session->acceptsDataOnStrand() || controller->retired()) return;
        *projectionRevision = hostRevision;
        auto projectedAssetIds = std::make_shared<std::set<std::string>>();
        auto project = [gate, generation, projectionRevision, assetRevision = hostRevision,
                        projectedAssetIds](livekit::whiteboard::Projection value) mutable {
            if (assetRevision != *projectionRevision) {
                assetRevision = *projectionRevision;
                projectedAssetIds->clear();
            }
            QByteArray snapshot(value.snapshot.data(), static_cast<int>(value.snapshot.size()));
            const auto sequence = static_cast<quint64>(value.sequence);
            const auto state = static_cast<int>(value.state);
            QString authorityIdentity = QString::fromStdString(value.authorityIdentity);
            QString localActor = QString::fromStdString(value.localIdentity);
            QString status = QString::fromStdString(value.status);
            QString rejectedCommandId = QString::fromStdString(value.rejectedCommandId);
            QVariantMap assets;
            for (const auto &asset : value.assets) {
                if (!asset || !projectedAssetIds->insert(asset->id).second) continue;
                assets.insert(QString::fromStdString(asset->id),
                    QByteArray(asset->bytes.data(), static_cast<int>(asset->bytes.size())));
            }
            gate->Post([generation, hostRevision = *projectionRevision, snapshot = std::move(snapshot), sequence, state,
                 authorityIdentity = std::move(authorityIdentity), localActor = std::move(localActor),
                 locked = value.locked, writersOpen = value.writersOpen,
                 canEdit = value.canEdit, canAdmin = value.canAdmin,
                 assets = std::move(assets),
                 status = std::move(status), hasContent = value.hasContent,
                 rejectedCommandId = std::move(rejectedCommandId)](MeetingCoordinator* self) mutable {
                    if (self->_meetingHostRevision != hostRevision) return;
                    self->projectWhiteboardOnUiThread(generation, std::move(snapshot), sequence, state,
                        std::move(authorityIdentity), std::move(localActor), locked, writersOpen,
                        canEdit, canAdmin, std::move(assets), std::move(status), hasContent,
                        std::move(rejectedCommandId));
                });
        };
        auto onRejected = [gate, generation](const std::string& commandId) {
            gate->Post([generation, id = QString::fromStdString(commandId)](MeetingCoordinator *self) {
                if (self->isCurrentSessionGenerationOnUiThread(generation))
                    emit self->whiteboardCommandRejected(id);
            });
        };
        controller->ConfigureForRoomOnStrand(
            std::move(controllerConfig), room, std::move(project), std::move(onRejected));
    });
    configureDanmakuAndPollOnUiThread();
}

void MeetingCoordinator::activateWhiteboard() {
    Q_ASSERT(QThread::currentThread() == thread());
    configureWhiteboardRuntimeOnUiThread();
    if (_whiteboardSnapshot.isEmpty()) return;
    emit whiteboardProjectionChanged(_whiteboardSnapshot, _whiteboardSequence, _whiteboardState,
        _whiteboardAuthority, _whiteboardLocalActor, _whiteboardLocked, _whiteboardWritersOpen,
        _whiteboardCanEdit, _whiteboardCanAdmin, _whiteboardAssets, _whiteboardStatus);
}

void MeetingCoordinator::submitWhiteboardCommand(const livekit::whiteboard::Command &command) {
    Q_ASSERT(QThread::currentThread() == thread());
    auto session = _sessionRuntime;
    auto board = session ? session->whiteboardController() : nullptr;
    if (!session || !_sessionRunning.load(std::memory_order_acquire) || !board || board->retired()) {
        emit whiteboardCommandRejected(QString::fromStdString(command.id));
        return;
    }
    board->Propose(command);
}

void MeetingCoordinator::submitWhiteboardImage(
    const QByteArray &png, const QString &assetId, int width, int height,
    const QString &pageId, bool replaceCurrent) {
    Q_ASSERT(QThread::currentThread() == thread());
    auto session = _sessionRuntime;
    auto board = session ? session->whiteboardController() : nullptr;
    if (!session || !_sessionRunning.load(std::memory_order_acquire) || !board || png.isEmpty()) return;
    livekit::whiteboard::Asset asset;
    asset.id = assetId.toStdString();
    asset.mime = "image/png";
    asset.width = static_cast<std::uint32_t>(std::max(0, width));
    asset.height = static_cast<std::uint32_t>(std::max(0, height));
    asset.bytes.assign(png.constData(), static_cast<std::size_t>(png.size()));
    const auto commandId = "image-op-" + asset.id.substr(0, 16) + "-" + pageId.toStdString();
    board->ImportImage(std::move(asset), commandId, pageId.toStdString(), replaceCurrent);
}

void MeetingCoordinator::setWhiteboardLocked(bool locked) {
    Q_ASSERT(QThread::currentThread() == thread());
    auto session = _sessionRuntime;
    auto board = session ? session->whiteboardController() : nullptr;
    if (!session || !_sessionRunning.load(std::memory_order_acquire) || !board) return;
    board->SetLocked(locked);
}

void MeetingCoordinator::setWhiteboardWritersOpen(bool open) {
    Q_ASSERT(QThread::currentThread() == thread());
    auto session = _sessionRuntime;
    auto board = session ? session->whiteboardController() : nullptr;
    if (!session || !_sessionRunning.load(std::memory_order_acquire) || !board) return;
    board->SetWriters(open, {});
}

void MeetingCoordinator::projectWhiteboardOnUiThread(
    uint64_t sessionGeneration, QByteArray snapshot, quint64 sequence,
    int collaborationState, QString authorityIdentity, QString localActor,
    bool locked, bool writersOpen, bool canEdit, bool canAdmin,
    QVariantMap assets, QString status, bool hasContent, QString rejectedCommandId) {
    Q_ASSERT(QThread::currentThread() == thread());
    if (!isCurrentSessionGenerationOnUiThread(sessionGeneration)) return;
    _whiteboardSnapshot = std::move(snapshot);
    _whiteboardSequence = sequence;
    _whiteboardState = collaborationState;
    _whiteboardAuthority = std::move(authorityIdentity);
    _whiteboardLocalActor = std::move(localActor);
    _whiteboardLocked = locked;
    _whiteboardWritersOpen = writersOpen;
    _whiteboardCanEdit = canEdit;
    _whiteboardCanAdmin = canAdmin;
    for (auto it = assets.begin(); it != assets.end(); ++it)
        _whiteboardAssets.insert(it.key(), it.value());
    _whiteboardStatus = std::move(status);
    const QPointer<MeetingCoordinator> owner(this);
    const auto hostRevision = _meetingHostRevision;
    const auto stillCurrent = [&] {
        return owner && owner->isCurrentSessionGenerationOnUiThread(sessionGeneration) &&
            owner->_meetingHostRevision == hostRevision;
    };
    if (std::exchange(_whiteboardHasContent, hasContent) != hasContent) {
        emit whiteboardContentChanged(hasContent);
        if (!stillCurrent()) return;
    }
    emit whiteboardProjectionChanged(_whiteboardSnapshot, _whiteboardSequence, _whiteboardState,
        _whiteboardAuthority, _whiteboardLocalActor, _whiteboardLocked, _whiteboardWritersOpen,
        _whiteboardCanEdit, _whiteboardCanAdmin, _whiteboardAssets, _whiteboardStatus);
    if (!rejectedCommandId.isEmpty() && stillCurrent()) emit whiteboardCommandRejected(rejectedCommandId);
}

void MeetingCoordinator::configureDanmakuAndPollOnUiThread() {
    Q_ASSERT(QThread::currentThread() == thread());
    auto session = _sessionRuntime;
    auto room = _room;
    if (!session || !room || !_sessionRunning.load(std::memory_order_acquire)) {
        return;
    }
    QString localIdentity = session->localUserId();
    if (localIdentity.isEmpty() && room->local_participant()) {
        localIdentity = QString::fromStdString(room->local_participant()->identity());
    }
    if (localIdentity.isEmpty()) {
        return;
    }
    const QString hostIdentity = _meetingDetail.effectiveHostUserId();
    QString roomSid = _roomInfo.sid;
    if (roomSid.isEmpty()) {
        roomSid = !_businessRoomSid.isEmpty() ? _businessRoomSid : _currentMeetingId;
    }
    const bool hasLocalParticipant = static_cast<bool>(room->local_participant());
    const bool localIsHost = !hostIdentity.isEmpty() && hostIdentity == localIdentity;
    const auto generation = session->generation();
    const auto gate = _sessionUiGate;

    if (_collaboration.danmaku) {
        if (!_collaboration.configured) {
            livekit::danmaku::SessionConfig dCfg;
            dCfg.localIdentity = localIdentity.toStdString();
            dCfg.localDisplayName = _currentDisplayName.trimmed().isEmpty()
                ? localIdentity.toStdString()
                : _currentDisplayName.trimmed().toStdString();
            dCfg.hostIdentity = hostIdentity.toStdString();
            dCfg.localIsHost = localIsHost;
            dCfg.localVisible = _sessionManager.mediaPreferences().showDanmaku;
            if (_danmakuViewport) {
                dCfg.viewport = *_danmakuViewport;
            }
            _collaboration.danmaku->ConfigureForRoom(
                std::move(dCfg),
                room,
                [gate, generation](const cohavora::danmaku::DanmakuLaunchedItem &item) {
                    gate->Post([generation, item](MeetingCoordinator *self) {
                        if (self->isCurrentSessionGenerationOnUiThread(generation)) {
                            emit self->danmakuItemLaunched(item);
                        }
                    });
                },
                [gate, generation](const cohavora::danmaku::DanmakuPolicyState &policy) {
                    gate->Post([generation, enabled = policy.enabled, hostOnly = policy.host_only](MeetingCoordinator *self) {
                        if (self->isCurrentSessionGenerationOnUiThread(generation)) {
                            self->_collaboration.policyEnabled = enabled;
                            self->_collaboration.hostOnly = hostOnly;
                            emit self->danmakuPolicyChanged(enabled, hostOnly);
                        }
                    });
                });
        } else if (_collaboration.hostIdentity != hostIdentity) {
            _collaboration.danmaku->SetAuthority(hostIdentity.toStdString(), false, {});
        }
    }

    if (_collaboration.polls) {
        const bool needPollReconfigure = !_collaboration.configured ||
            _collaboration.pollRoomSid != roomSid ||
            (hasLocalParticipant && !_collaboration.pollHasParticipant);
        if (needPollReconfigure) {
            livekit::poll::SessionConfig pCfg;
            pCfg.roomSid = roomSid.toStdString();
            pCfg.localIdentity = localIdentity.toStdString();
            pCfg.hostIdentity = hostIdentity.toStdString();
            pCfg.localIsHost = localIsHost;
            // A provisional room ID can be replaced without a new meeting generation.
            const auto binding = ++_collaboration.pollBinding;
            _collaboration.polls->ConfigureForRoom(
                std::move(pCfg),
                room,
                [gate, generation, binding](std::string stateJson, std::uint64_t revision) {
                    gate->Post([generation, binding, json = QString::fromStdString(stateJson), rev = static_cast<quint64>(revision)](MeetingCoordinator *self) {
                        if (self->isCurrentSessionGenerationOnUiThread(generation) &&
                            self->_collaboration.pollBinding == binding) {
                            self->_collaboration.pollState = json;
                            self->_collaboration.pollRevision = rev;
                            emit self->pollStateJsonChanged(json, rev);
                        }
                    });
                },
                [gate, generation, binding](std::string hostId, bool localIsAuth) {
                    gate->Post([generation, binding, host = QString::fromStdString(hostId), localIsAuth](MeetingCoordinator *self) {
                        if (self->isCurrentSessionGenerationOnUiThread(generation) &&
                            self->_collaboration.pollBinding == binding) {
                            emit self->pollAuthorityChanged(host, localIsAuth);
                        }
                    });
                });
            _collaboration.pollHasParticipant = hasLocalParticipant;
        } else if (_collaboration.hostIdentity != hostIdentity) {
            _collaboration.polls->SetAuthority(hostIdentity.toStdString(), false, {});
        }
    }

    _collaboration.configured = true;
    _collaboration.pollRoomSid = roomSid;
    _collaboration.hostIdentity = hostIdentity;
}

void MeetingCoordinator::updateDanmakuViewport(const cohavora::danmaku::DanmakuViewport &viewport) {
    _danmakuViewport = viewport;
    if (_collaboration.danmaku) {
        _collaboration.danmaku->UpdateViewport(viewport);
    }
}

void MeetingCoordinator::sendDanmaku(const cohavora::danmaku::DanmakuSendInput &input) {
    if (!_collaboration.danmaku) {
        emit danmakuSendFeedback(static_cast<int>(cohavora::danmaku::DanmakuSendStatus::PolicyDisabled), 0);
        return;
    }
    const auto generation = _sessionRuntime ? _sessionRuntime->generation() : 0;
    const auto gate = _sessionUiGate;
    const bool queued = _collaboration.danmaku->SendWithDetails(
        input,
        [gate, generation](cohavora::danmaku::DanmakuSendStatus status,
                           std::int32_t retryAfterMs,
                           std::string itemId,
                           std::string sanitizedText) {
            if (!gate) return;
            gate->Post([generation,
                        st = static_cast<int>(status),
                        retryAfterMs,
                        msgId = QString::fromStdString(itemId),
                        text = QString::fromStdString(sanitizedText)](MeetingCoordinator *self) {
                if (self->isCurrentSessionGenerationOnUiThread(generation)) {
                    if (st == static_cast<int>(cohavora::danmaku::DanmakuSendStatus::Ok) &&
                        !text.isEmpty()) {
                        const QPointer<MeetingCoordinator> owner(self);
                        emit self->danmakuSentToChat(msgId, text);
                        if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation)) return;
                    }
                    emit self->danmakuSendFeedback(st, retryAfterMs);
                }
            });
        });
    if (!queued)
        emit danmakuSendFeedback(static_cast<int>(cohavora::danmaku::DanmakuSendStatus::Retired), 0);
}

void MeetingCoordinator::setDanmakuPolicy(bool enabled, bool hostOnly) {
    if (_collaboration.danmaku) {
        _collaboration.danmaku->SetPolicy(enabled, hostOnly);
    }
}

void MeetingCoordinator::setDanmakuLocalVisible(bool visible) {
    _sessionManager.setShowDanmaku(visible);
    if (_collaboration.danmaku) {
        _collaboration.danmaku->SetLocalVisible(visible);
    }
}

template <typename Enqueue>
void MeetingCoordinator::submitPollAction(const QString &pollId, Enqueue &&enqueue) {
    const auto generation = _sessionRuntime ? _sessionRuntime->generation() : 0;
    auto done = [gate = _sessionUiGate, generation](livekit::poll::PollActionOutcome out) {
        if (!gate) return;
        gate->Post([generation, out = std::move(out)](MeetingCoordinator *self) {
            if (self->isCurrentSessionGenerationOnUiThread(generation)) {
                emit self->pollActionResult(out.ok, QString::fromStdString(out.errorCode),
                                            QString::fromStdString(out.pollId));
            }
        });
    };
    if (!_collaboration.polls || !enqueue(*_collaboration.polls, std::move(done)))
        emit pollActionResult(false, QStringLiteral("poll_unavailable"), pollId);
}

void MeetingCoordinator::createPoll(const QString &createSpecJson) {
    submitPollAction({}, [&](auto &controller, auto done) {
        return controller.CreatePoll(createSpecJson.toStdString(), std::move(done));
    });
}

void MeetingCoordinator::castPollVote(
    const QString &pollId, const std::vector<std::int32_t> &optionIndices) {
    submitPollAction(pollId, [&](auto &controller, auto done) {
        return controller.CastVote(pollId.toStdString(), optionIndices, std::move(done));
    });
}

void MeetingCoordinator::managePoll(const QString &pollId, cohavora::poll::PollManageAction action) {
    submitPollAction(pollId, [&](auto &controller, auto done) {
        return controller.ManagePoll(pollId.toStdString(), action, std::move(done));
    });
}

void MeetingCoordinator::requestPollDetail(const QString &pollId, std::uint32_t offset, quint64 requestId) {
    if (!_collaboration.polls) {
        emit pollDetailResult(requestId, false, pollId, {}, QStringLiteral("poll_unavailable"));
        return;
    }
    const auto generation = _sessionRuntime ? _sessionRuntime->generation() : 0;
    const auto gate = _sessionUiGate;
    const bool queued = _collaboration.polls->RequestDetail(
        pollId.toStdString(),
        offset,
        [gate, generation, requestId](livekit::poll::PollDetailOutcome out) {
            if (!gate) return;
            gate->Post([generation, requestId, out = std::move(out)](MeetingCoordinator *self) {
                if (self->isCurrentSessionGenerationOnUiThread(generation)) {
                    emit self->pollDetailResult(
                        requestId,
                        out.ok,
                        QString::fromStdString(out.pollId),
                        QString::fromStdString(out.detailJson),
                        QString::fromStdString(out.errorCode));
                }
            });
        });
    if (!queued) {
        emit pollDetailResult(requestId, false, pollId, {}, QStringLiteral("poll_unavailable"));
    }
}

void MeetingCoordinator::exportPollSnapshot(
    const QString &pollId,
    cohavora::poll::PollExportFormat format,
    std::function<void(std::optional<QString>)> onDone) {
    if (!_collaboration.polls) {
        if (onDone) {
            onDone(std::nullopt);
        }
        return;
    }
    const auto generation = _sessionRuntime ? _sessionRuntime->generation() : 0;
    const auto gate = _sessionUiGate;
    const bool queued = _collaboration.polls->ExportSnapshot(
        pollId.toStdString(),
        format,
        [gate, generation, onDone](std::optional<std::string> payload) mutable {
            if (!gate) return;
            gate->Post([generation, payload = std::move(payload), onDone = std::move(onDone)](MeetingCoordinator *self) mutable {
                if (!self->isCurrentSessionGenerationOnUiThread(generation)) {
                    return;
                }
                if (onDone) {
                    onDone(payload.has_value()
                        ? std::optional<QString>(QString::fromStdString(*payload))
                        : std::nullopt);
                }
            });
        });
    if (!queued && onDone) onDone(std::nullopt);
}

} // namespace OpenMeeting
