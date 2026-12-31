// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/presence_watch_policy.h"
#include "src/net/contact_types.h"

#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QStringList>
#include <QtCore/QTimer>

#include <vector>

namespace OpenMeeting {

class ContactCatalogController;
class SessionManager;
class UserEventStreamClient;

// Manages local Presence cache, fixed watchlist (up to 500 personal contacts),
// and coalesced viewport watch window (up to 200 visible rows in org tree / search).
class PresenceWatchController final : public QObject {
    Q_OBJECT
public:
    static constexpr int kMaxFixedWatch = 500;
    static constexpr int kMaxViewportWatch = 200;

    PresenceWatchController(SessionManager &session,
                            ContactCatalogController &catalog,
                            UserEventStreamClient &stream,
                            QObject *parent = nullptr);

    UserPresence presenceFor(const QString &userId) const;
    PresenceStatus statusFor(const QString &userId) const { return presenceFor(userId).status; }

    enum class Viewport { Page, Picker };
    void setViewportWatchedUsers(const QObject *source, Viewport viewport, const QStringList &userIds);
    void removeViewport(const QObject *source);
    void setLocalInMeeting(bool inMeeting, const QString &meetingId = {});
    void setManualStatus(PresenceStatus status); // Online or Away

signals:
    void presencesUpdated(const QStringList &userIds);
    void viewportWatchesReset();

private:
    void rebuildFixedWatch();
    void flushViewportWatch();
    void handlePresenceBatch(const std::vector<UserPresence> &items);
    void clearAll();

    SessionManager &_session;
    ContactCatalogController &_catalog;
    UserEventStreamClient &_stream;

    QHash<QString, UserPresence> _presences;
    struct ViewportSource {
        const QObject *owner;
        Viewport viewport;
        QStringList users;
    };
    std::vector<ViewportSource> _viewports;
    cohavora::presence::PresenceWatchCoordinator _watchCore;
    QTimer _viewportThrottleTimer;
    qint64 _lastRemoteSelfUpdatedAtMs = 0;
    bool _localInMeeting = false;
};

} // namespace OpenMeeting
