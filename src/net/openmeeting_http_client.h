// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QList>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#include <chrono>
#include <functional>
#include <memory>
#include "http_types.h"
#include "meeting_types.h"
#include "contact_types.h"
#include "call_types.h"
#include "guild_types.h"

namespace OpenMeeting {

struct LoginClientMetadata {
    static QString desktopPlatformName() {
#if defined(Q_OS_WIN)
        return QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
        return QStringLiteral("macos");
#else
        return QStringLiteral("linux");
#endif
    }

    QString deviceId;
    QString platform;
    QString deviceName;
    QString appVersion;
};

class OpenMeetingHttpClient : public QObject {
    Q_OBJECT
public:
    enum class TokenRefreshStatus {
        Refreshed,
        TransientFailure,
        TerminalFailure,
    };
    using TokenRefreshHandler = std::function<void(
        const QString &failedToken,
        std::function<void(TokenRefreshStatus status, const QString &newToken)>)>;

    explicit OpenMeetingHttpClient(QObject *parent = nullptr);
    ~OpenMeetingHttpClient() override = default;

    // Convenience accessor for singleton instance
    static OpenMeetingHttpClient &instance();

    // Base configuration
    void setBaseUrl(const QString &url);
    QString baseUrl() const { return _baseUrl; }

    void setToken(const QString &token);
    void setTokenRefreshHandler(TokenRefreshHandler handler);
    QString token() const { return _token; }

    void setCurrentUser(const UserInfo &user);
    UserInfo currentUser() const { return _currentUser; }
    bool isLoggedIn() const { return !_token.isEmpty() && !_currentUser.userId.isEmpty(); }
    quint64 authRevision() const { return _authRevision; }

    // -------------------------------------------------------------
    // Business API list (asynchronous calls with Qt event-loop callbacks)
    // -------------------------------------------------------------

    // 1. Login: commits current user, emits userLoggedIn, then invokes callback.
    // Logins superseded by subsequent auth actions, configuration changes, or signal re-entrancy fail.
    void login(const QString &account, const QString &password, ResultCallback<UserInfo> callback);
    void guestLogin(const QString &nickname, ResultCallback<UserInfo> callback);

    // Account registration uses the separate account service (or a shared gateway).
    // Success does not authenticate the client; the service may return null data.
    void registerUser(const QString &account, const QString &password, const QString &nickname,
                      ResultCallback<UserInfo> callback, const QString &registrationBaseUrl = {});

    // 2. Logout: clears this session when the response arrives (including server failure) and emits userLoggedOut.
    // Does not clear a superseded session; callback always reports the result of this server request.
    void logout(ResultCallback<bool> callback = nullptr);

    // 2.1 Dual-token sliding refresh and active device session governance.
    void refreshToken(const QString &refreshToken,
                      const QString &deviceId,
                      const QString &platform,
                      ResultCallback<RefreshTokenResult> callback);
    void listUserSessions(ResultCallback<QList<ActiveSessionInfo>> callback);
    void revokeSession(const QString &sessionId, ResultCallback<bool> callback);

    // 3. Create instant meeting (returns LiveKit url and token)
    void createImmediateMeeting(const QString &title, int durationSeconds, ResultCallback<LiveKitAuthInfo> callback,
                                HttpRequestContext context = {});

    // 4. Join meeting (Phase 1: business validation; legacy bool callback)
    void joinMeeting(const QString &meetingId, const QString &password, ResultCallback<bool> callback,
                     HttpRequestContext context = {});

    // 4.1 Join meeting and parse inline LiveKit credentials when returned by server (empty url/token triggers fallback)
    void joinMeetingWithCredentials(const QString &meetingId, const QString &password,
                                    ResultCallback<LiveKitAuthInfo> callback,
                                    HttpRequestContext context = {});

    // 5. Exchange for meeting LiveKit Token (Phase 2: credential retrieval)
    void getMeetingToken(const QString &meetingId, ResultCallback<LiveKitAuthInfo> callback,
                         HttpRequestContext context = {});

    // 5.1 Request in-meeting translation/transcription Agent Token (server deduplicates and issues least-privilege AGENT JWT)
    void requestMeetingAgentToken(const MeetingAgentTokenRequest &request,
                                  ResultCallback<MeetingAgentTokenResponse> callback,
                                  HttpRequestContext context = {});

    // 5.2 Query current online Agent status in the room
    void getMeetingAgentStatus(const QString &meetingId,
                               ResultCallback<RoomAgentStatusResponse> callback,
                               HttpRequestContext context = {});

    // 6. Query meeting list
    void getMeetings(const std::vector<MeetingStatus> &statusList, ResultCallback<MeetingList> callback);

    // 7. Query single meeting details
    void getMeetingInfo(const QString &meetingId, ResultCallback<MeetingCatalogDetail> callback);

    // 7.1 Book, update, and cancel scheduled meetings
    void bookMeeting(const MeetingBookingRequest &request, ResultCallback<MeetingCatalogDetail> callback);
    void updateMeeting(const MeetingUpdateRequest &request, ResultCallback<bool> callback);
    void cancelMeeting(const QString &meetingId, ResultCallback<bool> callback);

    // 8. Leave meeting
    void leaveMeeting(const QString &meetingId, ResultCallback<bool> callback,
                      HttpRequestContext context = {});

    // 9. End meeting for all participants (host)
    void endMeeting(const QString &meetingId, ResultCallback<bool> callback,
                    HttpRequestContext context = {});

    void removeMeetingParticipant(const QString &meetingId, const QString &participantId,
                                  ResultCallback<bool> callback, HttpRequestContext context = {});

    void setMeetingHost(const QString &meetingId, const QString &hostUserId,
                        ResultCallback<bool> callback, HttpRequestContext context = {});

    // 10. Directory and contacts APIs
    void getUserProfile(const QString &targetUserId, ResultCallback<UserProfileResponse> callback);
    void updateUserProfile(const std::optional<QString> &nickname,
                           const std::optional<QString> &signature,
                           const std::optional<QString> &email,
                           const std::optional<QString> &phone,
                           ResultCallback<UserProfile> callback);
    void updateUserProfile(const std::optional<QString> &nickname,
                           const std::optional<QString> &signature,
                           const std::optional<QString> &email,
                           const std::optional<QString> &phone,
                           const std::optional<QString> &avatarUrl,
                           ResultCallback<UserProfile> callback);
    void updateUserPassword(const QString &currentPassword,
                            const QString &newPassword,
                            ResultCallback<bool> callback);
    void searchDirectory(const QString &keyword, const QString &deptId,
                         const QString &scope, qint64 offset, qint64 limit,
                         ResultCallback<DirectorySearchResponse> callback);
    void getOrgTree(qint64 clientVersion, ResultCallback<OrgTreeResponse> callback);
    void getDeptMembers(const QString &deptId, qint64 offset, qint64 limit,
                        ResultCallback<DeptMembersResponse> callback);
    void syncContactSnapshot(qint64 updatedAfterMs, ResultCallback<ContactSnapshotResponse> callback);
    void upsertContactRelation(const UpsertContactRelationRequest &request,
                               ResultCallback<ContactRelation> callback);
    void removeContactRelation(const QString &targetUserId, ResultCallback<bool> callback);
    void manageContactGroup(const ManageContactGroupRequest &request,
                            ResultCallback<ManageContactGroupResponse> callback);
    void sendContactRequest(const QString &toUserId, const QString &greeting,
                            ResultCallback<SendContactRequestResponse> callback);
    void handleContactRequest(const QString &requestId, bool accept,
                              ResultCallback<HandleContactRequestResponse> callback);
    void listContactRequests(qint64 limit, ResultCallback<ContactRequestsResponse> callback);

    // 11. Call signaling APIs
    void startCall(const StartCallRequest &request, ResultCallback<CallSession> callback);
    void acceptCall(const QString &callId, ResultCallback<AcceptCallResponse> callback);
    void advanceInviteKey(const QString &callId, QJsonObject step, ResultCallback<AcceptCallResponse> callback);
    void rejectCall(const QString &callId, const QString &reason, ResultCallback<QString> callback);
    void cancelCall(const QString &callId, const QString &reason, ResultCallback<QString> callback);

    // 12. Guild / Channel / Voice / DM APIs (Oopz Channel Mode)
    void listJoinedGuilds(ResultCallback<std::vector<GuildSnapshot>> callback);
    void createGuild(const CreateGuildRequest &request, ResultCallback<GuildSnapshot> callback);
    void updateGuild(const UpdateGuildRequest &request, ResultCallback<GuildSnapshot> callback);
    void deleteGuild(const QString &guildId, ResultCallback<bool> callback);
    void joinGuildByInvite(const QString &inviteCode, ResultCallback<GuildSnapshot> callback);
    void leaveGuild(const QString &guildId, ResultCallback<bool> callback);
    void kickGuildMember(const KickGuildMemberRequest &request, ResultCallback<bool> callback);
    void createGuildInvite(const CreateGuildInviteRequest &request,
                           ResultCallback<GuildInviteResponse> callback);
    void listGuildMembers(const GuildListMembersRequest &request,
                          ResultCallback<GuildListMembersResponse> callback);
    void updateGuildMemberRoles(const UpdateGuildMemberRolesRequest &request,
                                ResultCallback<GuildMember> callback);
    void upsertGuildRole(const UpsertGuildRoleRequest &request,
                         ResultCallback<UpsertGuildRoleResponse> callback);
    void deleteGuildRole(const DeleteGuildRoleRequest &request,
                         ResultCallback<DeleteGuildRoleResponse> callback);
    void listGuildBans(const ListGuildBansRequest &request,
                       ResultCallback<ListGuildBansResponse> callback);
    void banGuildMember(const BanGuildMemberRequest &request,
                        ResultCallback<GuildBan> callback);
    void unbanGuildMember(const UnbanGuildMemberRequest &request,
                          ResultCallback<bool> callback);
    void kickGuildVoiceMember(const KickVoiceMemberRequest &request,
                              ResultCallback<bool> callback);
    void createGuildChannel(const CreateGuildChannelRequest &request,
                            ResultCallback<GuildChannel> callback);
    void updateGuildChannel(const UpdateGuildChannelRequest &request,
                            ResultCallback<GuildChannel> callback);
    void deleteGuildChannel(const QString &guildId,
                            const QString &channelId,
                            ResultCallback<bool> callback);
    void setGuildPreference(const SetGuildPrefRequest &request,
                            ResultCallback<bool> callback);
    void joinGuildVoice(const JoinGuildVoiceRequest &request,
                        ResultCallback<JoinGuildVoiceResponse> callback);
    void updateGuildVoiceState(const UpdateGuildVoiceStateRequest &request,
                               ResultCallback<VoiceMemberState> callback);
    void leaveGuildVoice(const QString &guildId,
                         const QString &channelId,
                         ResultCallback<bool> callback = nullptr,
                         HttpRequestContext context = {});

    void getChannelMessageHistory(const ChannelMessageHistoryRequest &request,
                                  ResultCallback<ChannelMessageHistoryResponse> callback);
    void searchChannelMessages(const ChannelMessageSearchRequest &request,
                               ResultCallback<ChannelMessageSearchResponse> callback);
    void sendChannelMessage(const SendChannelMessageRequest &request,
                            ResultCallback<ChannelMessage> callback);
    void reactChannelMessage(const ReactChannelMessageRequest &request,
                             ResultCallback<ChannelMessage> callback);
    void pinChannelMessage(const PinChannelMessageRequest &request,
                           ResultCallback<ChannelMessage> callback);
    void deleteChannelMessage(const DeleteChannelMessageRequest &request,
                              ResultCallback<bool> callback);

    void listDmThreads(ResultCallback<std::vector<DmThread>> callback);
    void openDmThread(const QString &peerUserId, ResultCallback<DmThread> callback);
    void openDmThread(const QString &peerUserId,
                      std::optional<qint64> markReadSeq,
                      ResultCallback<DmThread> callback);
    void getDmHistory(const DmHistoryRequest &request, ResultCallback<DmHistoryResponse> callback);
    void sendDmMessage(const SendDmMessageRequest &request, ResultCallback<DmMessage> callback);
    void sendDmMessageWithThread(const SendDmMessageRequest &request,
                                 ResultCallback<SendDmMessageResponse> callback);

    // 13. Media Upload / Download APIs (Images & Avatars)
    void uploadMedia(const QByteArray &rawBytes,
                     const QString &mimeType,
                     int width,
                     int height,
                     ResultCallback<UploadedMediaInfo> callback);
    void downloadMediaBytes(const QString &urlOrPath,
                            ResultCallback<QByteArray> callback);

signals:
    void credentialRejected(int businessCode);
    void tokenExpired();
    void userLoggedIn(const UserInfo &user);
    void userLoggedOut();

private:
    friend class SessionManager;
    friend class OpenMeetingHttpClientInspectionAccess;
    OpenMeetingHttpClient(std::unique_ptr<QNetworkAccessManager> networkManager,
                          QObject *parent);
    // SessionManager owns its state/persistence transaction and notifications.
    // These transport-only operations must not commit client authentication.
    void requestLogin(const QString &account, const QString &password, ResultCallback<UserInfo> callback);
    void requestLogin(const QString &account,
                      const QString &password,
                      const LoginClientMetadata &metadata,
                      ResultCallback<UserInfo> callback);
    void requestGuestLogin(const QString &nickname,
                           const LoginClientMetadata &metadata,
                           ResultCallback<UserInfo> callback);
    void requestLogout(ResultCallback<bool> callback = nullptr);
    void commitCurrentUser(const UserInfo &user);
    void updateRefreshedToken(const QString &newToken);

    struct PostAttemptContext;
    bool tryHandleRecoverableTokenExpiry(const std::shared_ptr<PostAttemptContext> &attemptContext,
                                         const HttpError &err,
                                         const QJsonValue &dataVal,
                                         const std::function<bool()> &isCurrent);

    void sendPost(const QString &path,
                  const QJsonObject &body,
                  std::function<void(bool ok, const QJsonValue &data, const HttpError &err)> cb,
                  bool authenticated = true,
                  HttpRequestContext context = {});
    void sendPostToEndpoint(const QString &endpointBaseUrl,
                            const QString &path,
                            const QJsonObject &body,
                            std::function<void(bool ok, const QJsonValue &data, const HttpError &err)> cb,
                            bool authenticated,
                            HttpRequestContext context = {});
    void sendPostAttempt(const std::shared_ptr<PostAttemptContext> &attemptContext,
                         int attempt);

    using ExternalHostResolver = std::function<void(
        const QString &host,
        std::function<void(bool ok, const QList<QHostAddress> &addresses)>)>;

    QString _baseUrl;
    QString _standaloneDeviceId;
    QString _token;
    UserInfo _currentUser;
    quint64 _authRevision = 0;
    quint64 _authStateRevision = 0;
    std::optional<quint64> _lastRejectedStateRevision;
    QString _lastRejectedService;
    TokenRefreshHandler _tokenRefreshHandler;
    ExternalHostResolver _externalHostResolver;
    std::unique_ptr<QNetworkAccessManager> _nam;
    int _transferTimeoutMs = 12000;
    int _idleConnectionCacheMaxAgeMs = 25000;
    int _retryDelayMs = 150;
    int _inFlightRequests = 0;
    bool _hasNetworkActivity = false;
    std::chrono::steady_clock::time_point _lastNetworkActivityAt{};
};

} // namespace OpenMeeting
