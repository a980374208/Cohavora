// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "video_encoder_preferences.h"

#include <QtCore/QObject>
#include <QtCore/QMetaType>
#include <QtCore/QString>
#include <QtCore/QSettings>
#include <QtCore/QTimer>
#include <functional>
#include <array>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>
#include "src/net/credential_store.h"
#include "src/core/guild/workspace_mode_policy.h"
#include "src/core/video_resolution_match.h"
#include "src/core/prejoin_device_check.h"
#include "src/media/uplink_noise_suppressor.h"
#include "src/net/http_types.h"
#include "src/net/openmeeting_http_client.h"

namespace livekit {
class MeetingEncryptionKey;
struct MeetingEncryptionRequest;
}

namespace OpenMeeting {

using WorkspaceMode = cohavora::guild::WorkspaceMode;

enum class VideoMirrorMode {
    Off = 0,
    LocalOnly = 1,
    LocalAndRemote = 2,
};

enum class ParticipantNameDisplayMode {
    Auto,
    Always,
    OnHover,
};

enum class MeetingTranslationRoleMode {
    LocalOnly = 0,
    RoomAgentIfAvailable = 1,
};

enum class LiveCaptionDisplayMode {
    Bilingual = 0,
    TranslatedOnly = 1,
    OriginalOnly = 2,
};

enum class ScreenSharePresentationMode {
    SmartMultiMonitor = 0,
    AlwaysFloating = 1,
    KeepMainWindow = 2,
};

enum class ScreenShareFloatingVideoMode {
    ThumbnailStrip = 0,
    ActiveSpeaker = 1,
    Hidden = 2,
};

QString normalizeVideoCodecPreference(const QString &codec);
QString normalizeVideoEncoderPreference(const QString &encoder);

struct MediaPreferences {
    livekit::VideoResolutionMatch receiveResolutionMatch = livekit::VideoResolutionMatch::Auto;
    bool enableMicrophone = true;
    bool enableSpeaker = true;
    bool enableVideo = false;
    bool showChannelCameraButton = false;
    VideoMirrorMode mirrorMode = VideoMirrorMode::Off;
    bool quitOnMainWindowClose = true;
    bool showActiveSpeaker = true;
    bool showLiveCaptions = true;
    bool enableLocalMeetingTranslation = false;
    MeetingTranslationRoleMode meetingTranslationRoleMode = MeetingTranslationRoleMode::LocalOnly;
    bool preferRoomAgentTranscript = true;
    bool enableTranslationOutput = false;
    QString translationTargetLanguage = QStringLiteral("zh");
    QString translationProfileId;
    QString translationModelOverride;
    QString translationSystemPrompt;
    LiveCaptionDisplayMode liveCaptionDisplayMode = LiveCaptionDisplayMode::Bilingual;
    bool translateLocalMicrophone = true;
    int maxConcurrentStreamingAsr = 3;
    int streamingIdleReleaseMs = 12000;
    ParticipantNameDisplayMode participantNameDisplay = ParticipantNameDisplayMode::Auto;
    bool stayInMeetingWhenLocked = true;
    bool enableContinuousStatsSampling = false;
#ifdef Q_OS_LINUX
    ScreenSharePresentationMode screenSharePresentationMode = ScreenSharePresentationMode::KeepMainWindow;
#else
    ScreenSharePresentationMode screenSharePresentationMode = ScreenSharePresentationMode::SmartMultiMonitor;
#endif
    bool screenShareExcludeSelfWindows = true;
    bool screenShareShowRegionBorder = true;
    bool screenShareAutoCollapseToolbar = true;
    bool screenShareShowFloatingVideo = true;
    ScreenShareFloatingVideoMode screenShareFloatingVideoMode = ScreenShareFloatingVideoMode::ThumbnailStrip;
    bool pushToTalkWhenMuted = false;
    bool echoCancellation = true;
    bool noiseSuppression = true;
    livekit::NoiseSuppressionMode noiseSuppressionMode = livekit::NoiseSuppressionMode::AiEnhanced;
    QString aiNoiseFilterPluginPath;
    QString audioDenoisePluginId;
    QString audioDenoiseOptionsJson;
    bool autoGainControl = true;
    QString videoEffectConfigJson;
    bool showDanmaku = true;
    QString cameraDeviceId;
    QString microphoneDeviceId;
    QString speakerDeviceId;
    QString cameraVideoCodec = QStringLiteral("auto");
    QString screenShareVideoCodec = QStringLiteral("auto");
    // Shared by camera and screen share; applies to subsequently created encoders.
    QString videoEncoderPreference = QStringLiteral("auto");
    VideoEncoderPreferenceReason videoEncoderPreferenceReason = VideoEncoderPreferenceReason::None;
    int screenShareResolution = 0; // Auto=0, 720p=1, 1080p=2, 1440p=3, Native=4, 2160p=5
    int screenShareFps = 20;
    // A zero size means "choose the best device mode around 1080p".
    int videoCaptureWidth = 0;
    int videoCaptureHeight = 0;
    int videoCaptureFps = 30;

    bool operator==(const MediaPreferences &) const = default;
};

struct MeetingSecurityPreferences {
    bool quickMeetingsE2ee = false;
    bool screenShareE2ee = false;
    bool meetingDetailsE2ee = false;
    bool allMeetingsE2ee = false;
    bool persistEncryptedMeetingHistory = false;

    bool operator==(const MeetingSecurityPreferences &) const = default;
};

enum class MeetingEncryptionEntry {
    QuickMeeting,
    ScreenShare,
    MeetingDetails,
    JoinMeeting,
};

// Business account session invalidation reason. Strictly separated from LiveKit room disconnect reasons:
// the former clears global auth state, whereas the latter only affects the current meeting.
enum class SessionInvalidationReason {
    Unknown,
    DuplicatedLogin,
    TokenExpired,
    TokenInvalid,
    ServerLogout,
    UserLogout,
    PasswordChanged,
    AccountDisabled,
    TokenRevoked,
    RefreshExpired,
};

class SessionManager : public QObject {
    Q_OBJECT
public:
    static SessionManager &instance();

    // Session and user info
    bool isLoggedIn() const;
    const UserInfo &currentUser() const;
    QString token() const;
    QString userId() const;
    QString nickname() const;
    QString deviceId() const { return _deviceId; }
    QString currentSessionId() const { return _sessionId; }
    const QList<ActiveSessionInfo> &activeSessions() const { return _activeSessions; }
    int otherActiveSessionsCount() const;
    int otherOnlineSessionsCount() const;
    void setActiveSessions(const QList<ActiveSessionInfo> &sessions);
    void refreshActiveSessions(
        std::function<void(bool success, const QList<ActiveSessionInfo> &sessions, const QString &errMsg)> callback = {});
    void revokeRemoteSession(
        const QString &sessionId,
        std::function<void(bool success, const QString &errMsg)> callback = {});
    void requestAccessTokenRefresh(
        const QString &failedToken,
        std::function<void(OpenMeetingHttpClient::TokenRefreshStatus status, const QString &newToken)> callback);
    void updateCurrentUserNickname(const QString &nickname);

    // Persisted login and network configuration
    QString savedAccount() const { return _savedAccount; }
    bool isRememberSession() const { return _rememberSession && (!isLoggedIn() || !isGuestSession()); }
    bool isAutoLogin() const { return _autoLogin && (!isLoggedIn() || !isGuestSession()); }
    QString serverBaseUrl() const { return _serverBaseUrl; }
    QString registrationServerBaseUrl(const QString &serviceUrl = {}) const;
    bool allowInsecureHttp() const { return _allowInsecureHttp; }
    void setAllowInsecureHttp(bool allow);
    bool canPersistSession() const;
    bool isDebugHttp() const;
    bool hasSavedSession() const { return _savedSession.has_value(); }
    // A locked store may permit a user-initiated retry without exposing a
    // decoded session. Automatic login still requires hasSavedSession().
    bool canResumeSavedSession() const {
#ifdef Q_OS_LINUX
        return !_credentialShutdown && (_savedSession.has_value() || _savedSessionRetryAvailable);
#else
        return _savedSession.has_value();
#endif
    }
    bool resumeSavedSession(bool automatic = false, std::optional<bool> autoLoginChoice = std::nullopt);
    bool forgetSavedSession();
    void cancelPendingLogin();
#ifdef Q_OS_LINUX
    // Async completion reports a finished operation, never request admission.
    // Linux callers must wait at this boundary rather than use the synchronous
    // Windows resume entry point above.
    void restoreSavedSessionAsync(std::function<void()> completion);
    void resumeSavedSessionAsync(bool automatic, std::optional<bool> autoLoginChoice,
                                 std::function<void(bool)> completion);
    void forgetSavedSessionAsync(std::function<void(bool)> completion = {});
    void shutdownCredentialsAsync(std::function<void()> completion);
#endif
    // Shared UI projections; Windows completes DPAPI operations synchronously.
#ifdef Q_OS_LINUX
    bool credentialOperationPending() const { return _credentialPending; }
    bool credentialRestoreComplete() const { return _credentialRestoreComplete; }
    quint64 credentialGeneration() const { return _credentialGeneration; }
#else
    bool credentialOperationPending() const { return false; }
    bool credentialRestoreComplete() const { return true; }
#endif
    quint64 authGeneration() const { return _authGeneration; }
    QString persistenceMessage() const { return credentialStatusMessage(_credentialStatus); }
    CredentialStatus credentialStatus() const { return _credentialStatus; }

    // Media preferences
    const MediaPreferences &mediaPreferences() const { return _mediaPrefs; }
    struct DeviceObservation {
        QString endpoint;
        std::chrono::steady_clock::time_point observedAt;
        cohavora::media::DeviceCheckStatus status = cohavora::media::DeviceCheckStatus::Unchecked;
    };
    using DeviceObservations = std::array<DeviceObservation, static_cast<int>(cohavora::media::PrejoinDevice::Count)>;
    const DeviceObservations &deviceObservations() const { return _deviceObservations; }
    void recordDeviceObservation(
            cohavora::media::PrejoinDevice kind, const QString &endpoint,
            cohavora::media::DeviceCheckStatus status = cohavora::media::DeviceCheckStatus::Verified) {
        using cohavora::media::DeviceCheckStatus;
        if (status == DeviceCheckStatus::Verified && endpoint.isEmpty()) status = DeviceCheckStatus::Unchecked;
        _deviceObservations[static_cast<int>(kind)] = {endpoint, std::chrono::steady_clock::now(), status};
    }
    void setMediaPreferences(const MediaPreferences &prefs);
    void setEnableMicrophone(bool enable);
    void setEnableSpeaker(bool enable);
    void setEnableVideo(bool enable);
    void setVideoMirrorMode(VideoMirrorMode mode);
    void setVideoMirroring(bool enable) {
        setVideoMirrorMode(enable ? VideoMirrorMode::LocalOnly : VideoMirrorMode::Off);
    }
    void setVideoEffectConfigJson(const QString &json);
    void setShowDanmaku(bool show);
    void setAudioDenoiseSelection(livekit::NoiseSuppressionMode mode, const QString &pluginId = {});

    // All security preferences/key APIs belong to this QObject's UI thread.
    // Only the enable flags are persisted; key bytes remain in session memory.
    const MeetingSecurityPreferences &meetingSecurityPreferences() const;
    void setMeetingSecurityPreferences(const MeetingSecurityPreferences &prefs);
    bool hasMeetingEncryptionKey() const;
    bool applyRoomEncryptionPolicy(std::optional<bool> required, livekit::MeetingEncryptionRequest &request) const;
    void setMeetingEncryptionKey(std::vector<uint8_t> material);
    void clearMeetingEncryptionKey();
    livekit::MeetingEncryptionRequest meetingEncryptionRequest(MeetingEncryptionEntry entry) const;

    // HTTP client accessor
    OpenMeetingHttpClient &httpClient();

    // Login business operations
    bool setServerBaseUrl(const QString &url);
    bool setRegistrationServerBaseUrl(const QString &url);
    // Linux remember=true waits for the save terminal before completion.
    // success=true with a nonempty message means authenticated in memory,
    // with a persistence warning that must be shown before closing sign-in.
    void loginWithPassword(const QString &account,
                           const QString &password,
                           bool remember,
                           bool autoLogin,
                           std::function<void(bool success, const QString &errMsg)> callback);

    void registerUser(const QString &account,
                      const QString &password,
                      const QString &nickname,
                      std::function<void(bool success, const QString &errMsg, const UserInfo &user)> callback);

    bool isGuestSession() const;
    bool isLocalOnlyGuestSession() const;
    void updateUserPassword(const QString &currentPassword,
                            const QString &newPassword,
                            std::function<void(bool success, const QString &errMsg)> callback);

    // Server-backed ephemeral guest session with automatic local-only direct-LiveKit fallback when server is unreachable
    void loginWithGuestSession(const QString &nickname,
                               std::function<void(bool success, bool localOnlyFallback, const QString &errMsg)> callback);

    // Guest / offline debug join mode
    void loginAsGuest(const QString &nickname, const QString &customUserId = QString());

    // Unified cleanup of in-memory and persisted login state. Skips business-server logout when token is already invalid.
    void logout(bool notifyServer = true);

    // Global invalidation entry point triggered by trusted business-server events or HTTP auth failures. Idempotent,
    // reusing logout(false) to clear the HTTP token and persisted user info.
    void invalidateSession(SessionInvalidationReason reason);
    bool isSessionInvalidating() const { return _sessionInvalidating; }

    // Load and persistence
    void loadFromSettings();
    void saveToSettings();

    // Dual workspace mode (locked at startup for the lifetime of the running process)
    WorkspaceMode activeWorkspaceMode() const noexcept { return _activeWorkspaceMode; }
    WorkspaceMode configuredWorkspaceMode() const noexcept { return _configuredWorkspaceMode; }
    void setConfiguredWorkspaceMode(WorkspaceMode mode);
    bool isWorkspaceModeRestartPending() const noexcept {
        return cohavora::guild::NeedsWorkspaceModeRestart(
            _activeWorkspaceMode, _configuredWorkspaceMode);
    }

signals:
    // Emitted immediately after credentials and the HTTP identity are cleared,
    // including service changes and the beginning of a replacement login.
    void authenticationReset(quint64 generation);
    void loggedIn(const UserInfo &user);
    void currentUserProfileChanged(const UserInfo &user);
    void loggedOut();
    void accessTokenRefreshed(const QString &newToken);
    void activeSessionsChanged(const QList<ActiveSessionInfo> &sessions);
    void sessionInvalidated(SessionInvalidationReason reason);
    void preferencesChanged(const MediaPreferences &prefs);
    void meetingSecurityPreferencesChanged();
    // A single Qt-owner projection for saved/remember/auto-login/status/pending.
    void persistenceStateChanged();
    void workspaceModeConfigurationChanged();

private:
    // The inspection friend may construct instances. Production retains singleton
    // lifetime; inspection may inject temporary storage for synchronous execution.
    friend class SessionManagerInspectionAccess;
    explicit SessionManager(QObject *parent = nullptr);
    // Null storage is rejected rather than falling back to user settings.
    explicit SessionManager(std::unique_ptr<QSettings> settings, QObject *parent = nullptr);
    SessionManager(std::unique_ptr<QSettings> settings,
                   std::unique_ptr<CredentialStore> credentials,
                   OpenMeetingHttpClient *client, QObject *parent = nullptr);
    ~SessionManager() override;

    void resetAuthentication();
    bool announceLogin(quint64 generation);
    void ensureDeviceId();
    void applyAuthenticatedSessionMetadata(const UserInfo &info, qint64 nowMs);
    StoredSession buildStoredSessionRecord(bool autoLoginFlag) const;
    void persistUpdatedSessionAfterRefresh(quint64 authGeneration);
    void scheduleProactiveRefresh(std::optional<qint64> overrideDelayMs = std::nullopt);
    void finishRefreshWaiters(OpenMeetingHttpClient::TokenRefreshStatus status, const QString &newToken);
#ifdef Q_OS_LINUX
    void invalidateCredentialOperation();
    void persistSessionAsync(StoredSession record, quint64 authGeneration,
                             std::function<void(bool)> completion = {});
#endif

    UserInfo _currentUser;
    MediaPreferences _mediaPrefs;
    DeviceObservations _deviceObservations;
    MeetingSecurityPreferences _meetingSecurityPrefs;
    std::unique_ptr<livekit::MeetingEncryptionKey> _meetingEncryptionKey;
    QString _savedAccount;
    bool _rememberSession = false;
    bool _autoLogin = false;
    bool _isGuestSession = false;
    bool _sessionInvalidating = false;
    bool _settingsLoaded = false;
    bool _activeWorkspaceModeLocked = false;
    WorkspaceMode _activeWorkspaceMode = WorkspaceMode::Meeting;
    WorkspaceMode _configuredWorkspaceMode = WorkspaceMode::Meeting;
    bool _loginPending = false;
    quint64 _authGeneration = 0;
#ifdef Q_OS_LINUX
    quint64 _credentialGeneration = 0;
    CredentialStore::RequestId _credentialRequest = 0;
    bool _credentialPending = false;
    bool _credentialRestoreComplete = false;
    bool _credentialShutdown = false;
    bool _credentialShutdownComplete = false;
    std::vector<std::function<void()>> _credentialShutdownWaiters;
    bool _savedSessionRetryAvailable = false;
#endif
    CredentialStatus _credentialStatus = CredentialStatus::Empty;
    std::optional<StoredSession> _savedSession;
    QString _serverBaseUrl;
    bool _allowInsecureHttp = false;
    QString _deviceId;
    QString _sessionId;
    QString _refreshToken;
    qint64 _tokenVersion = 0;
    qint64 _accessIssuedAtMs = 0;
    qint64 _accessTokenExpiresAtMs = 0;
    qint64 _refreshTokenExpiresAtMs = 0;
    qint64 _serverClockOffsetMs = 0;
    QList<ActiveSessionInfo> _activeSessions;
    QTimer _proactiveRefreshTimer;
    bool _refreshInFlight = false;
    quint64 _refreshAuthGeneration = 0;
    quint64 _refreshRequestId = 0;
    std::vector<std::function<void(OpenMeetingHttpClient::TokenRefreshStatus, const QString &)>> _refreshWaiters;

    struct PersistedSettingsSnapshot {
        bool valid = false;
        QString savedAccount;
        QString serverBaseUrl;
        bool allowInsecureHttp = false;
        WorkspaceMode configuredWorkspaceMode = WorkspaceMode::Meeting;
        MediaPreferences mediaPrefs;
        MeetingSecurityPreferences securityPrefs;

        bool operator==(const PersistedSettingsSnapshot &) const = default;
    };
    PersistedSettingsSnapshot _lastPersistedSettings;

    std::unique_ptr<QSettings> _settings;
    std::unique_ptr<CredentialStore> _credentials;
    OpenMeetingHttpClient *_client = nullptr; // injected client outlives this owner
};

} // namespace OpenMeeting

Q_DECLARE_METATYPE(OpenMeeting::SessionInvalidationReason)
