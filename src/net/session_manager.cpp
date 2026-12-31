// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/net/session_manager.h"
#include "src/net/account_credentials_policy.h"
#include "src/net/server_error_messages.h"
#include "src/net/service_endpoint_policy.h"
#include "src/core/account_scope.h"
#include "src/e2ee/meeting_encryption_key.h"
#include "src/media/screen_share_quality.h"
#include "src/rtc/webrtc_manager.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QUuid>
#include <QtCore/QDebug>
#include <QtCore/QPointer>
#include <QtCore/QRandomGenerator>
#include <QtCore/QSysInfo>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace OpenMeeting {
namespace {
constexpr auto kDefaultServerBaseUrl = "https://cohavora.com";
constexpr auto kRegistrationBaseUrl = "network/registrationServerBaseUrl";
constexpr auto kRegistrationServiceBinding = "network/registrationServiceBinding";
constexpr auto kAllowInsecureHttp = "network/allowInsecureHttp";
constexpr auto kQuickMeetingsE2ee = "security/quickMeetingsE2ee";
constexpr auto kScreenShareE2ee = "security/screenShareE2ee";
constexpr auto kMeetingDetailsE2ee = "security/meetingDetailsE2ee";
constexpr auto kAllMeetingsE2ee = "security/allMeetingsE2ee";
constexpr auto kPersistEncryptedMeetingHistory = "security/persistEncryptedMeetingHistory";
constexpr auto kWorkspaceModeKey = "general/workspaceMode";
#if defined(__linux__)
constexpr auto kVideoEncoderPreferencePlatform = VideoEncoderPreferencePlatform::Linux;
#else
constexpr auto kVideoEncoderPreferencePlatform = VideoEncoderPreferencePlatform::Windows;
#endif

QString participantNameDisplayId(ParticipantNameDisplayMode mode) {
    switch (mode) {
    case ParticipantNameDisplayMode::Always: return QStringLiteral("always");
    case ParticipantNameDisplayMode::OnHover: return QStringLiteral("hover");
    default: return QStringLiteral("auto");
    }
}

ParticipantNameDisplayMode participantNameDisplayFromId(const QString &id) {
    if (id == QStringLiteral("always")) return ParticipantNameDisplayMode::Always;
    if (id == QStringLiteral("hover")) return ParticipantNameDisplayMode::OnHover;
    return ParticipantNameDisplayMode::Auto;
}

QString screenSharePresentationModeId(ScreenSharePresentationMode mode) {
    switch (mode) {
    case ScreenSharePresentationMode::AlwaysFloating: return QStringLiteral("floating");
    case ScreenSharePresentationMode::KeepMainWindow: return QStringLiteral("keep");
    default: return QStringLiteral("smart");
    }
}

ScreenSharePresentationMode screenSharePresentationModeFromId(const QString &id) {
    const auto normalized = id.trimmed().toLower();
    if (normalized == QStringLiteral("floating") || normalized == QStringLiteral("always_floating")) {
        return ScreenSharePresentationMode::AlwaysFloating;
    }
    if (normalized == QStringLiteral("keep") || normalized == QStringLiteral("keep_main_window")) {
        return ScreenSharePresentationMode::KeepMainWindow;
    }
    if (normalized == QStringLiteral("smart") || normalized == QStringLiteral("smart_multi_monitor")) {
        return ScreenSharePresentationMode::SmartMultiMonitor;
    }
#ifdef Q_OS_LINUX
    return ScreenSharePresentationMode::KeepMainWindow;
#else
    return ScreenSharePresentationMode::SmartMultiMonitor;
#endif
}

QString screenShareFloatingVideoModeId(ScreenShareFloatingVideoMode mode) {
    switch (mode) {
    case ScreenShareFloatingVideoMode::ActiveSpeaker: return QStringLiteral("speaker");
    case ScreenShareFloatingVideoMode::Hidden: return QStringLiteral("hidden");
    default: return QStringLiteral("thumbnail");
    }
}

ScreenShareFloatingVideoMode screenShareFloatingVideoModeFromId(const QString &id) {
    const auto normalized = id.trimmed().toLower();
    if (normalized == QStringLiteral("speaker") || normalized == QStringLiteral("active_speaker")) {
        return ScreenShareFloatingVideoMode::ActiveSpeaker;
    }
    if (normalized == QStringLiteral("hidden")) {
        return ScreenShareFloatingVideoMode::Hidden;
    }
    return ScreenShareFloatingVideoMode::ThumbnailStrip;
}

std::unique_ptr<QSettings> makeApplicationSettings() {
    auto settings = std::make_unique<QSettings>(
        QSettings::defaultFormat(), QSettings::UserScope,
        QStringLiteral("Cohavora"), QStringLiteral("Cohavora"));
    settings->setFallbacksEnabled(false);
    return settings;
}

QString desktopDeviceName() {
    const QString host = QSysInfo::machineHostName().trimmed();
    return host.isEmpty() ? QStringLiteral("Cohavora Desktop") : host.left(128);
}

QString desktopAppVersion() {
    return QCoreApplication::applicationVersion().trimmed();
}

SessionInvalidationReason mapRejectionToInvalidationReason(cohavora::auth::CredentialRejectionV2 rejection) {
    using Rejection = cohavora::auth::CredentialRejectionV2;
    switch (rejection) {
    case Rejection::TerminalDuplicatedLogin:
        return SessionInvalidationReason::DuplicatedLogin;
    case Rejection::TerminalPasswordChanged:
        return SessionInvalidationReason::PasswordChanged;
    case Rejection::TerminalAccountDisabled:
        return SessionInvalidationReason::AccountDisabled;
    case Rejection::TerminalRefreshExpired:
        return SessionInvalidationReason::RefreshExpired;
    case Rejection::TerminalSessionRevoked:
        return SessionInvalidationReason::TokenRevoked;
    case Rejection::RecoverableAccessExpired:
        return SessionInvalidationReason::TokenExpired;
    case Rejection::TransientBackendUnavailable:
    case Rejection::None:
    default:
        return SessionInvalidationReason::TokenInvalid;
    }
}

bool hasStoredSessionTokens(const StoredSession &session) {
    return (!session.sessionId.isEmpty() || !session.user.sessionId.isEmpty()) &&
           (!session.refreshToken.isEmpty() || !session.user.refreshToken.isEmpty());
}
} // namespace

QString normalizeVideoCodecPreference(const QString &codec) {
    const auto normalized = codec.trimmed().toLower();
    static const std::array<QString, 6> supported{
        QStringLiteral("auto"), QStringLiteral("vp8"),
        QStringLiteral("h264"), QStringLiteral("vp9"),
        QStringLiteral("av1"), QStringLiteral("h265")};
    return std::find(supported.begin(), supported.end(), normalized) != supported.end()
        ? normalized : QStringLiteral("auto");
}

QString normalizeVideoEncoderPreference(const QString &encoder) {
    return QString::fromStdString(NormalizeVideoEncoderPreference(
        encoder.toStdString(), kVideoEncoderPreferencePlatform).value);
}

SessionManager::SessionManager(QObject *parent)
    : SessionManager(makeApplicationSettings(), parent) {
}

SessionManager::SessionManager(std::unique_ptr<QSettings> settings, QObject *parent)
    : SessionManager(std::move(settings), nullptr, nullptr, parent) {
}

SessionManager::SessionManager(std::unique_ptr<QSettings> settings,
                               std::unique_ptr<CredentialStore> credentials,
                               OpenMeetingHttpClient *client, QObject *parent)
    : QObject(parent)
    , _settings(std::move(settings))
    , _credentials(std::move(credentials))
    , _client(client ? client : &OpenMeetingHttpClient::instance()) {
    if (!_settings) {
        throw std::invalid_argument("SessionManager requires explicit settings storage");
    }
    if (!_credentials) _credentials = makeCredentialStore(*_settings);
    qRegisterMetaType<SessionInvalidationReason>("OpenMeeting::SessionInvalidationReason");

    _proactiveRefreshTimer.setSingleShot(true);
    connect(&_proactiveRefreshTimer, &QTimer::timeout, this, [this]() {
        if (!isLoggedIn() || isLocalOnlyGuestSession() || _refreshToken.isEmpty()) {
            return;
        }
        requestAccessTokenRefresh(QString(), nullptr);
    });

    httpClient().setTokenRefreshHandler(
        [this](const QString &failedToken,
               std::function<void(OpenMeetingHttpClient::TokenRefreshStatus, const QString &)> cb) {
            requestAccessTokenRefresh(failedToken, std::move(cb));
        });

    // Listen for token-invalidation signals from the HTTP client
    connect(&httpClient(), &OpenMeetingHttpClient::credentialRejected, this, [this](int businessCode) {
        if ((!isLoggedIn() && httpClient().token().isEmpty()) || isLocalOnlyGuestSession()) {
            return;
        }
        const auto rejection = cohavora::auth::ClassifyCredentialRejectionV2(0, businessCode, {});
        if (rejection == cohavora::auth::CredentialRejectionV2::None ||
            rejection == cohavora::auth::CredentialRejectionV2::TransientBackendUnavailable) {
            return;
        }
        auto reason = mapRejectionToInvalidationReason(rejection);
        if (rejection == cohavora::auth::CredentialRejectionV2::TerminalSessionRevoked &&
            (businessCode == 100004 || (businessCode >= 1502 && businessCode <= 1505) || businessCode == 1507)) {
            reason = SessionInvalidationReason::TokenInvalid;
        }
        invalidateSession(reason);
    });

    loadFromSettings();
}

SessionManager &SessionManager::instance() {
    static SessionManager inst;
    return inst;
}

SessionManager::~SessionManager() {
    _proactiveRefreshTimer.stop();
    if (_client) {
        _client->setTokenRefreshHandler({});
    }
    // No late credential or refresh result may project into a destroyed owner.
#ifdef Q_OS_LINUX
    invalidateCredentialOperation();
#endif
}

OpenMeetingHttpClient &SessionManager::httpClient() {
    return *_client;
}

bool SessionManager::isLoggedIn() const {
    return !_currentUser.token.isEmpty() && !_currentUser.userId.isEmpty();
}

bool SessionManager::canPersistSession() const {
    return credentialPersistenceSupported() && serviceAllowsCredentialPersistence(_serverBaseUrl);
}

bool SessionManager::isDebugHttp() const {
    return evaluateServiceEndpoint(_serverBaseUrl).isDebugHttp();
}

const UserInfo &SessionManager::currentUser() const {
    return _currentUser;
}

QString SessionManager::token() const {
    return _currentUser.token;
}

QString SessionManager::userId() const {
    return _currentUser.userId;
}

QString SessionManager::nickname() const {
    if (!_currentUser.nickname.isEmpty()) {
        return _currentUser.nickname;
    }
    return _currentUser.userId.isEmpty() ? QCoreApplication::translate("MeetingUI", "Not Signed In") : _currentUser.userId;
}

void SessionManager::updateCurrentUserNickname(const QString &nickname) {
    const QString trimmed = nickname.trimmed();
    if (!isLoggedIn() || trimmed.isEmpty() || _currentUser.nickname == trimmed) {
        return;
    }
    _currentUser.nickname = trimmed;
    if (_savedSession && _savedSession->user.userId == _currentUser.userId) {
        _savedSession->user.nickname = trimmed;
    }
    emit currentUserProfileChanged(_currentUser);
}

void SessionManager::setMediaPreferences(const MediaPreferences &prefs) {
    const auto encoder = NormalizeVideoEncoderPreference(
        prefs.videoEncoderPreference.toStdString(), kVideoEncoderPreferencePlatform);
    const auto encoderChanged = QString::fromStdString(encoder.value) != _mediaPrefs.videoEncoderPreference;
    MediaPreferences normalized = prefs;
    normalized.participantNameDisplay = participantNameDisplayFromId(
        participantNameDisplayId(normalized.participantNameDisplay));
    normalized.receiveResolutionMatch = livekit::ParseVideoResolutionMatch(
        livekit::VideoResolutionMatchName(normalized.receiveResolutionMatch));
    normalized.cameraVideoCodec = normalizeVideoCodecPreference(
        normalized.cameraVideoCodec);
    normalized.screenShareVideoCodec = normalizeVideoCodecPreference(
        normalized.screenShareVideoCodec);
    normalized.videoEncoderPreference = QString::fromStdString(encoder.value);
    if (encoder.reason != VideoEncoderPreferenceReason::None || encoderChanged)
        normalized.videoEncoderPreferenceReason = encoder.reason;
    normalized.screenShareResolution = std::clamp(normalized.screenShareResolution,
        static_cast<int>(livekit::ScreenShareResolution::Auto),
        static_cast<int>(livekit::ScreenShareResolution::P2160));
    normalized.translationTargetLanguage = normalized.translationTargetLanguage.trimmed().left(64);
    if (normalized.translationTargetLanguage.isEmpty()) {
        normalized.translationTargetLanguage = QStringLiteral("zh");
    }
    normalized.translationProfileId = normalized.translationProfileId.trimmed();
    normalized.translationModelOverride = normalized.translationModelOverride.trimmed().left(256);
    normalized.translationSystemPrompt = normalized.translationSystemPrompt.trimmed().left(4000);
    normalized.maxConcurrentStreamingAsr = std::clamp(normalized.maxConcurrentStreamingAsr, 1, 8);
    normalized.streamingIdleReleaseMs = std::clamp(normalized.streamingIdleReleaseMs, 3000, 120000);
    if (normalized.screenShareFps != 15 && normalized.screenShareFps != 20 && normalized.screenShareFps != 30)
        normalized.screenShareFps = 20;
    normalized.audioDenoisePluginId = normalized.audioDenoisePluginId.trimmed().left(128);
    normalized.audioDenoiseOptionsJson = normalized.audioDenoiseOptionsJson.trimmed().left(4096);
    normalized.videoEffectConfigJson = normalized.videoEffectConfigJson.trimmed().left(16384);
    if (normalized == _mediaPrefs) {
        return;
    }
    _mediaPrefs = std::move(normalized);
    livekit::SetVideoEncoderPreference(_mediaPrefs.videoEncoderPreference.toStdString());
    saveToSettings();
    emit preferencesChanged(_mediaPrefs);
}

void SessionManager::setEnableMicrophone(bool enable) {
    if (_mediaPrefs.enableMicrophone != enable) {
        _mediaPrefs.enableMicrophone = enable;
        saveToSettings();
        emit preferencesChanged(_mediaPrefs);
    }
}

void SessionManager::setEnableSpeaker(bool enable) {
    if (_mediaPrefs.enableSpeaker != enable) {
        _mediaPrefs.enableSpeaker = enable;
        saveToSettings();
        emit preferencesChanged(_mediaPrefs);
    }
}

void SessionManager::setEnableVideo(bool enable) {
    if (_mediaPrefs.enableVideo != enable) {
        _mediaPrefs.enableVideo = enable;
        saveToSettings();
        emit preferencesChanged(_mediaPrefs);
    }
}

void SessionManager::setVideoMirrorMode(VideoMirrorMode mode) {
    if (_mediaPrefs.mirrorMode != mode) {
        _mediaPrefs.mirrorMode = mode;
        saveToSettings();
        emit preferencesChanged(_mediaPrefs);
    }
}

void SessionManager::setVideoEffectConfigJson(const QString &json) {
    const QString normalized = json.trimmed().left(16384);
    if (_mediaPrefs.videoEffectConfigJson != normalized) {
        _mediaPrefs.videoEffectConfigJson = normalized;
        saveToSettings();
        emit preferencesChanged(_mediaPrefs);
    }
}

void SessionManager::setShowDanmaku(bool show) {
    if (_mediaPrefs.showDanmaku != show) {
        _mediaPrefs.showDanmaku = show;
        saveToSettings();
        emit preferencesChanged(_mediaPrefs);
    }
}

void SessionManager::setConfiguredWorkspaceMode(WorkspaceMode mode) {
    const WorkspaceMode normalized =
        cohavora::guild::NormalizeWorkspaceMode(static_cast<int32_t>(mode));
    if (_configuredWorkspaceMode == normalized) {
        return;
    }
    _configuredWorkspaceMode = normalized;
    saveToSettings();
    emit workspaceModeConfigurationChanged();
}

void SessionManager::setAudioDenoiseSelection(
    livekit::NoiseSuppressionMode mode,
    const QString &pluginId) {
    const QString normalizedPlugin = pluginId.trimmed().left(128);
    const bool enabled = (mode != livekit::NoiseSuppressionMode::Off);
    if (_mediaPrefs.noiseSuppression != enabled ||
        _mediaPrefs.noiseSuppressionMode != mode ||
        _mediaPrefs.audioDenoisePluginId != normalizedPlugin) {
        _mediaPrefs.noiseSuppression = enabled;
        _mediaPrefs.noiseSuppressionMode = mode;
        _mediaPrefs.audioDenoisePluginId = normalizedPlugin;
        saveToSettings();
        emit preferencesChanged(_mediaPrefs);
    }
}

const MeetingSecurityPreferences &SessionManager::meetingSecurityPreferences() const {
    Q_ASSERT(QThread::currentThread() == thread());
    return _meetingSecurityPrefs;
}

void SessionManager::setMeetingSecurityPreferences(const MeetingSecurityPreferences &prefs) {
    Q_ASSERT(QThread::currentThread() == thread());
    // The global flag overrides entry behavior without overwriting each
    // entry's independent choice, so turning it off restores those choices.
    if (_meetingSecurityPrefs.quickMeetingsE2ee == prefs.quickMeetingsE2ee &&
        _meetingSecurityPrefs.screenShareE2ee == prefs.screenShareE2ee &&
        _meetingSecurityPrefs.meetingDetailsE2ee == prefs.meetingDetailsE2ee &&
        _meetingSecurityPrefs.allMeetingsE2ee == prefs.allMeetingsE2ee &&
        _meetingSecurityPrefs.persistEncryptedMeetingHistory == prefs.persistEncryptedMeetingHistory) {
        return;
    }
    _meetingSecurityPrefs = prefs;
    saveToSettings();
    emit meetingSecurityPreferencesChanged();
}

bool SessionManager::hasMeetingEncryptionKey() const {
    Q_ASSERT(QThread::currentThread() == thread());
    return static_cast<bool>(_meetingEncryptionKey);
}

void SessionManager::setMeetingEncryptionKey(std::vector<uint8_t> material) {
    Q_ASSERT(QThread::currentThread() == thread());
    // Validate before replacing the previous key. Invalid input is cleansed by
    // the temporary holder and cannot silently erase a usable configuration.
    _meetingEncryptionKey = livekit::MeetingEncryptionKey::Create(std::move(material));
    emit meetingSecurityPreferencesChanged();
}

void SessionManager::clearMeetingEncryptionKey() {
    Q_ASSERT(QThread::currentThread() == thread());
    if (!_meetingEncryptionKey) return;
    _meetingEncryptionKey.reset();
    emit meetingSecurityPreferencesChanged();
}

livekit::MeetingEncryptionRequest SessionManager::meetingEncryptionRequest(MeetingEncryptionEntry entry) const {
    Q_ASSERT(QThread::currentThread() == thread());
    bool entryEnabled = false;
    switch (entry) {
    case MeetingEncryptionEntry::QuickMeeting:
        entryEnabled = _meetingSecurityPrefs.quickMeetingsE2ee;
        break;
    case MeetingEncryptionEntry::ScreenShare:
        entryEnabled = _meetingSecurityPrefs.screenShareE2ee;
        break;
    case MeetingEncryptionEntry::MeetingDetails:
        entryEnabled = _meetingSecurityPrefs.meetingDetailsE2ee;
        break;
    case MeetingEncryptionEntry::JoinMeeting:
        break;
    default:
        throw livekit::EncryptionRequestException(livekit::EncryptionRequestError::InvalidPolicy);
    }
    const bool required = _meetingSecurityPrefs.allMeetingsE2ee || entryEnabled;
    // Preferences become effective only after a usable default key is saved.
    if (!required || !_meetingEncryptionKey) return {};
    return {livekit::MeetingEncryptionMode::Required,
            _meetingEncryptionKey->CreateMeetingSecret()};
}

bool SessionManager::applyRoomEncryptionPolicy(std::optional<bool> required,
                                              livekit::MeetingEncryptionRequest &request) const {
    if (request.mode == livekit::MeetingEncryptionMode::Required)
        return request.secret && request.secret->available();
    if (!required.has_value()) return false;
    if (!*required) return true;
    if (!_meetingEncryptionKey) return false;
    request = {livekit::MeetingEncryptionMode::Required, _meetingEncryptionKey->CreateMeetingSecret()};
    return request.secret && request.secret->available();
}

QString SessionManager::registrationServerBaseUrl(const QString &serviceUrl) const {
    const auto policy = evaluateServiceEndpoint(serviceUrl.isNull() ? _serverBaseUrl : serviceUrl);
    if (policy.canonicalUrl.isEmpty()) return {};
    if (_settings->value(kRegistrationServiceBinding).toString() == policy.canonicalUrl) {
        const auto configured = evaluateServiceEndpoint(_settings->value(kRegistrationBaseUrl).toString());
        if (!configured.canonicalUrl.isEmpty()) return configured.canonicalUrl;
    }
    QUrl endpoint(policy.canonicalUrl);
    // Only infer the stock direct deployment. Reverse-proxy prefixes and custom
    // ports retain their configured address until explicitly overridden in the UI.
    if (endpoint.port() == 11102 && (endpoint.path().isEmpty() || endpoint.path() == "/")) {
        endpoint.setPort(11022);
    }
    return endpoint.toString(QUrl::FullyEncoded);
}

bool SessionManager::setRegistrationServerBaseUrl(const QString &url) {
    if (url.trimmed().isEmpty()) {
        _settings->remove(kRegistrationBaseUrl);
        _settings->remove(kRegistrationServiceBinding);
    } else {
        const auto policy = evaluateServiceEndpoint(url);
        if (!policy.requestAllowed() || !evaluateServiceEndpoint(_serverBaseUrl).requestAllowed()) return false;
        _settings->setValue(kRegistrationBaseUrl, policy.canonicalUrl);
        _settings->setValue(kRegistrationServiceBinding, _serverBaseUrl);
    }
    _settings->sync();
    return true;
}

void SessionManager::setAllowInsecureHttp(bool allow) {
#ifdef Q_OS_LINUX
    if (_credentialShutdown) return;
#endif
    const bool changed = (_allowInsecureHttp != allow);
    _allowInsecureHttp = allow;
    setRuntimeDebugHttpEnabled(_allowInsecureHttp);
    if (!isDebugHttpTransportEnabled() &&
        evaluateServiceEndpoint(_serverBaseUrl).status == ServiceEndpointStatus::InsecureTransportBlocked) {
        if (isLoggedIn() || _loginPending) {
            resetAuthentication();
        }
        _savedSession.reset();
        _rememberSession = false;
        _autoLogin = false;
        _credentialStatus = CredentialStatus::Empty;
    }
    saveToSettings();
    if (changed) {
        emit persistenceStateChanged();
    }
}

bool SessionManager::setServerBaseUrl(const QString &url) {
#ifdef Q_OS_LINUX
    if (_credentialShutdown) return false;
#endif
    const auto policy = evaluateServiceEndpoint(url);
    if (!policy.requestAllowed()) return false;
    const auto &service = policy.canonicalUrl;
    if (_serverBaseUrl != service) {
        resetAuthentication();
        forgetSavedSession();
        _serverBaseUrl = service;
        httpClient().setBaseUrl(service);
        saveToSettings();
    }
    return true;
}

void SessionManager::resetAuthentication() {
    _deviceObservations = {};
    Q_ASSERT(QThread::currentThread() == thread());
    ++_authGeneration;
    ++_refreshRequestId;
    _proactiveRefreshTimer.stop();
    if (_refreshInFlight || !_refreshWaiters.empty()) {
        _refreshInFlight = false;
        finishRefreshWaiters(OpenMeetingHttpClient::TokenRefreshStatus::TerminalFailure, QString());
    }
#ifdef Q_OS_LINUX
    invalidateCredentialOperation();
#endif
    _loginPending = false;
    _isGuestSession = false;
    _currentUser = {};
    _sessionId.clear();
    _refreshToken.clear();
    _tokenVersion = 0;
    _accessIssuedAtMs = 0;
    _accessTokenExpiresAtMs = 0;
    _refreshTokenExpiresAtMs = 0;
    _serverClockOffsetMs = 0;
    const bool hadActiveSessions = !_activeSessions.isEmpty();
    _activeSessions.clear();
    const bool clearedMeetingKey = static_cast<bool>(_meetingEncryptionKey);
    _meetingEncryptionKey.reset();
    httpClient().setCurrentUser({});
    const QPointer<SessionManager> self(this);
    const auto generation = _authGeneration;
    emit authenticationReset(generation);
    if (hadActiveSessions && self && self->_authGeneration == generation) {
        emit activeSessionsChanged({});
    }
    if (clearedMeetingKey && self && self->_authGeneration == generation) {
        emit meetingSecurityPreferencesChanged();
    }
    if (self && self->_authGeneration == generation) emit persistenceStateChanged();
}

void SessionManager::ensureDeviceId() {
    if (!_deviceId.isEmpty()) return;
    if (_settings) {
        _deviceId = _settings->value("auth/deviceId").toString().trimmed();
    }
    if (_deviceId.isEmpty()) {
        _deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (_settings) {
            _settings->setValue("auth/deviceId", _deviceId);
            _settings->sync();
        }
    }
}

void SessionManager::applyAuthenticatedSessionMetadata(const UserInfo &info, qint64 nowMs) {
    _sessionId = info.sessionId;
    _refreshToken = info.refreshToken;
    _tokenVersion = info.tokenVersion;
    _accessTokenExpiresAtMs = info.accessTokenExpiresAtMs;
    _refreshTokenExpiresAtMs = info.refreshTokenExpiresAtMs;
    if (info.serverTimeMs > 0) {
        _serverClockOffsetMs = info.serverTimeMs - nowMs;
        _accessIssuedAtMs = info.serverTimeMs;
    } else {
        _serverClockOffsetMs = 0;
        _accessIssuedAtMs = nowMs;
    }
    setActiveSessions(info.activeSessions);
}

StoredSession SessionManager::buildStoredSessionRecord(bool autoLoginFlag) const {
    StoredSession record;
    record.service = _serverBaseUrl;
    record.account = _savedAccount;
    record.user = _currentUser;
    record.autoLogin = autoLoginFlag;
    record.sessionId = _sessionId;
    record.deviceId = _deviceId;
    record.refreshToken = _refreshToken;
    record.tokenVersion = _tokenVersion;
    record.accessIssuedAtMs = _accessIssuedAtMs;
    record.accessTokenExpiresAtMs = _accessTokenExpiresAtMs;
    record.refreshTokenExpiresAtMs = _refreshTokenExpiresAtMs;
    record.serverClockOffsetMs = _serverClockOffsetMs;
    return record;
}

void SessionManager::persistUpdatedSessionAfterRefresh(quint64 authGeneration) {
    if (!_rememberSession || isGuestSession() || !canPersistSession() || _authGeneration != authGeneration) {
        return;
    }
    StoredSession record = buildStoredSessionRecord(_autoLogin);
#ifdef Q_OS_LINUX
    persistSessionAsync(std::move(record), authGeneration);
#else
    _credentialStatus = _credentials->save(record);
    if (_credentialStatus == CredentialStatus::Ready) {
        _savedSession = std::move(record);
    }
#endif
}

void SessionManager::scheduleProactiveRefresh(std::optional<qint64> overrideDelayMs) {
    if (!isLoggedIn() || isLocalOnlyGuestSession() || _refreshToken.isEmpty() || _sessionInvalidating) {
        _proactiveRefreshTimer.stop();
        return;
    }
    qint64 delayMs = 0;
    if (overrideDelayMs.has_value()) {
        delayMs = std::max<qint64>(1000, *overrideDelayMs);
    } else {
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        const qint32 jitter = static_cast<qint32>(QRandomGenerator::global()->bounded(1001));
        delayMs = cohavora::auth::NextProactiveRefreshDelayMs(
            nowMs, _serverClockOffsetMs, _accessIssuedAtMs, _accessTokenExpiresAtMs, jitter);
    }
    const int timerMs = static_cast<int>(std::clamp<qint64>(delayMs, 1000, INT_MAX));
    _proactiveRefreshTimer.start(timerMs);
}

void SessionManager::finishRefreshWaiters(
    OpenMeetingHttpClient::TokenRefreshStatus status,
    const QString &newToken) {
    auto waiters = std::move(_refreshWaiters);
    _refreshWaiters.clear();
    for (auto &waiter : waiters) {
        if (waiter) {
            waiter(status, newToken);
        }
    }
}

int SessionManager::otherActiveSessionsCount() const {
    int count = 0;
    for (const auto &s : _activeSessions) {
        if (!s.isCurrent && (s.sessionId.isEmpty() || s.sessionId != _sessionId)) {
            ++count;
        }
    }
    return count;
}

int SessionManager::otherOnlineSessionsCount() const {
    int count = 0;
    for (const auto &s : _activeSessions) {
        if (!s.isCurrent && (s.sessionId.isEmpty() || s.sessionId != _sessionId) && s.online) {
            ++count;
        }
    }
    return count;
}

void SessionManager::setActiveSessions(const QList<ActiveSessionInfo> &sessions) {
    QList<ActiveSessionInfo> normalized;
    normalized.reserve(sessions.size());
    for (auto s : sessions) {
        if (!_sessionId.isEmpty() && !s.sessionId.isEmpty()) {
            s.isCurrent = (s.sessionId == _sessionId);
        }
        if (s.isCurrent) {
            s.online = true;
        }
        normalized.append(std::move(s));
    }
    if (_activeSessions == normalized) {
        return;
    }
    _activeSessions = std::move(normalized);
    emit activeSessionsChanged(_activeSessions);
}

void SessionManager::refreshActiveSessions(
    std::function<void(bool success, const QList<ActiveSessionInfo> &sessions, const QString &errMsg)> callback) {
    if (!isLoggedIn() || isGuestSession()) {
        if (callback) callback(false, {}, QString());
        return;
    }
    const auto generation = _authGeneration;
    const QPointer<SessionManager> self(this);
    httpClient().listUserSessions([self, generation, callback](bool ok, const QList<ActiveSessionInfo> &list, const HttpError &err) {
        if (!self || self->_authGeneration != generation) {
            if (callback) callback(false, {}, QString());
            return;
        }
        if (ok) {
            self->setActiveSessions(list);
            if (callback) callback(true, self->_activeSessions, QString());
        } else {
            if (callback) callback(false, self->_activeSessions, localizedServerErrorMessage(err));
        }
    });
}

void SessionManager::revokeRemoteSession(
    const QString &sessionId,
    std::function<void(bool success, const QString &errMsg)> callback) {
    if (!isLoggedIn() || sessionId.trimmed().isEmpty()) {
        if (callback) callback(false, QString());
        return;
    }
    const auto generation = _authGeneration;
    const QPointer<SessionManager> self(this);
    httpClient().revokeSession(sessionId, [self, generation, sessionId, callback](bool ok, bool, const HttpError &err) {
        if (!self || self->_authGeneration != generation) {
            if (callback) callback(false, QString());
            return;
        }
        if (ok) {
            QList<ActiveSessionInfo> remaining;
            remaining.reserve(self->_activeSessions.size());
            for (const auto &s : self->_activeSessions) {
                if (s.sessionId != sessionId) {
                    remaining.append(s);
                }
            }
            self->setActiveSessions(remaining);
            if (sessionId == self->_sessionId) {
                if (callback) callback(true, QString());
                self->invalidateSession(SessionInvalidationReason::TokenRevoked);
                return;
            }
            if (callback) callback(true, QString());
        } else {
            if (callback) callback(false, localizedServerErrorMessage(err));
        }
    });
}

void SessionManager::requestAccessTokenRefresh(
    const QString &failedToken,
    std::function<void(OpenMeetingHttpClient::TokenRefreshStatus status, const QString &newToken)> callback) {
    if (!isLoggedIn() || isLocalOnlyGuestSession() || _sessionInvalidating) {
        if (callback) callback(OpenMeetingHttpClient::TokenRefreshStatus::TerminalFailure, QString());
        return;
    }
    if (!failedToken.isEmpty() && failedToken != _currentUser.token && !_currentUser.token.isEmpty()) {
        if (callback) {
            const QString rotated = _currentUser.token;
            QTimer::singleShot(0, this, [cb = std::move(callback), rotated]() {
                cb(OpenMeetingHttpClient::TokenRefreshStatus::Refreshed, rotated);
            });
        }
        return;
    }
    if (_refreshToken.isEmpty()) {
        invalidateSession(SessionInvalidationReason::TokenExpired);
        if (callback) callback(OpenMeetingHttpClient::TokenRefreshStatus::TerminalFailure, QString());
        return;
    }
    if (callback) {
        _refreshWaiters.push_back(std::move(callback));
    }
    if (_refreshInFlight) {
        return;
    }

    ensureDeviceId();
    _refreshInFlight = true;
    _refreshAuthGeneration = _authGeneration;
    const auto generation = _authGeneration;
    const auto requestId = ++_refreshRequestId;
    const QPointer<SessionManager> self(this);
    httpClient().refreshToken(_refreshToken, _deviceId, LoginClientMetadata::desktopPlatformName(),
        [self, generation, requestId](bool ok, const RefreshTokenResult &res, const HttpError &err) {
            if (!self) return;
            if (self->_authGeneration != generation || self->_refreshRequestId != requestId) {
                return;
            }
            if (!self->isLoggedIn() || self->_sessionInvalidating) {
                self->_refreshInFlight = false;
                self->finishRefreshWaiters(OpenMeetingHttpClient::TokenRefreshStatus::TerminalFailure, QString());
                return;
            }
            self->_refreshInFlight = false;

            if (ok && !res.accessToken.isEmpty()) {
                if (res.tokenVersion > 0 && self->_tokenVersion > 0 &&
                    (res.sessionId.isEmpty() || res.sessionId == self->_sessionId) &&
                    res.tokenVersion < self->_tokenVersion) {
                    const QString current = self->_currentUser.token;
                    self->finishRefreshWaiters(OpenMeetingHttpClient::TokenRefreshStatus::Refreshed, current);
                    return;
                }
                const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
                self->_currentUser.token = res.accessToken;
                self->_currentUser.tokenVersion = res.tokenVersion > 0 ? res.tokenVersion : self->_tokenVersion;
                if (!res.refreshToken.isEmpty()) {
                    self->_refreshToken = res.refreshToken;
                    self->_currentUser.refreshToken = res.refreshToken;
                }
                if (!res.sessionId.isEmpty()) {
                    self->_sessionId = res.sessionId;
                    self->_currentUser.sessionId = res.sessionId;
                }
                if (res.tokenVersion > 0) self->_tokenVersion = res.tokenVersion;
                if (res.accessTokenExpiresAtMs > 0) {
                    self->_accessTokenExpiresAtMs = res.accessTokenExpiresAtMs;
                    self->_currentUser.accessTokenExpiresAtMs = res.accessTokenExpiresAtMs;
                }
                if (res.refreshTokenExpiresAtMs > 0) {
                    self->_refreshTokenExpiresAtMs = res.refreshTokenExpiresAtMs;
                    self->_currentUser.refreshTokenExpiresAtMs = res.refreshTokenExpiresAtMs;
                }
                if (res.serverTimeMs > 0) {
                    self->_serverClockOffsetMs = res.serverTimeMs - nowMs;
                    self->_accessIssuedAtMs = res.serverTimeMs;
                } else {
                    self->_accessIssuedAtMs = nowMs + self->_serverClockOffsetMs;
                }
                self->httpClient().updateRefreshedToken(self->_currentUser.token);
                self->persistUpdatedSessionAfterRefresh(generation);
                self->scheduleProactiveRefresh();
                const QString newToken = self->_currentUser.token;
                emit self->accessTokenRefreshed(newToken);
                self->finishRefreshWaiters(OpenMeetingHttpClient::TokenRefreshStatus::Refreshed, newToken);
                return;
            }

            const int code = err.businessCode != 0 ? err.businessCode : err.code;
            const auto rejection = cohavora::auth::ClassifyCredentialRejectionV2(err.httpStatus, code, {});
            const bool transportFailed = (err.failureLayer == HttpFailureLayer::Network ||
                                          err.failureLayer == HttpFailureLayer::Parse ||
                                          err.httpStatus == 429 ||
                                          err.httpStatus >= 500 ||
                                          (err.httpStatus == 0 && code <= 0));
            const auto action = cohavora::auth::DecideSessionRecoveryAction(rejection, transportFailed, false);
            if (action == cohavora::auth::SessionRecoveryAction::KeepSessionBackoff) {
                qWarning() << "[SessionManager] Transient refresh failure, preserving session and backing off 30s.";
                self->scheduleProactiveRefresh(30000);
                self->finishRefreshWaiters(OpenMeetingHttpClient::TokenRefreshStatus::TransientFailure, QString());
                return;
            }
            auto waiters = std::move(self->_refreshWaiters);
            self->_refreshWaiters.clear();
            self->invalidateSession(mapRejectionToInvalidationReason(rejection));
            for (auto &waiter : waiters) {
                if (waiter) {
                    waiter(OpenMeetingHttpClient::TokenRefreshStatus::TerminalFailure, QString());
                }
            }
        });
}

void SessionManager::cancelPendingLogin() {
    if (_loginPending) resetAuthentication();
}

bool SessionManager::forgetSavedSession() {
#ifdef Q_OS_LINUX
    forgetSavedSessionAsync();
    return false; // The deletion has not completed synchronously.
#else
    if (_loginPending) {
        const QPointer<SessionManager> self(this);
        const auto generation = _authGeneration + 1;
        resetAuthentication();
        if (!self || self->_authGeneration != generation) return false;
    }
    _savedSession.reset();
    _rememberSession = false;
    _autoLogin = false;
    _credentialStatus = _credentials->clear();
    return _credentialStatus == CredentialStatus::Empty;
#endif
}

bool SessionManager::announceLogin(quint64 generation) {
    const QPointer<SessionManager> self(this);
    const auto user = _currentUser;
    emit httpClient().userLoggedIn(user);
    if (!self || _authGeneration != generation) return false;
    emit loggedIn(user);
    if (self && self->_authGeneration == generation && self->isLoggedIn()) {
        if (!self->_activeSessions.isEmpty()) {
            emit self->activeSessionsChanged(self->_activeSessions);
        }
        return true;
    }
    return false;
}

bool SessionManager::resumeSavedSession(bool automatic, std::optional<bool> autoLoginChoice) {
#ifdef Q_OS_LINUX
    if (_credentialShutdown) return false;
    Q_UNUSED(automatic);
    Q_UNUSED(autoLoginChoice);
    return false; // Callers must wait for resumeSavedSessionAsync's actual result.
#else
    if (!canPersistSession() || !_savedSession || (automatic && !_autoLogin) || _loginPending) return false;
    // Recheck the tombstone and binding at activation, not just at startup.
    auto loaded = _credentials->load(_serverBaseUrl, _savedAccount);
    _credentialStatus = loaded.status;
    const auto decision = cohavora::account::EvaluateSavedSession(
        loaded.status == CredentialStatus::Ready && loaded.session.service == _serverBaseUrl &&
            loaded.session.account == _savedAccount && !loaded.session.user.userId.isEmpty() &&
            hasStoredSessionTokens(loaded.session),
        !loaded.session.user.token.isEmpty(), automatic, loaded.session.autoLogin);
    if (decision == cohavora::account::SavedSessionDecision::ManualOnly) {
        _savedSession = std::move(loaded.session);
        _autoLogin = false;
        return false;
    }
    if (decision == cohavora::account::SavedSessionDecision::Invalid) {
        if (loaded.status == CredentialStatus::Ready) {
            _credentialStatus = CredentialStatus::InvalidRecord;
        }
        _savedSession.reset();
        _rememberSession = _autoLogin = false;
        return false;
    }
    const QPointer<SessionManager> self(this);
    const auto generation = _authGeneration + 1;
    resetAuthentication();
    if (!self || self->_authGeneration != generation) return false;
    _sessionInvalidating = false;
    _savedSession = std::move(loaded.session);
    _currentUser = _savedSession->user;
    _sessionId = !_savedSession->sessionId.isEmpty() ? _savedSession->sessionId : _savedSession->user.sessionId;
    _refreshToken = !_savedSession->refreshToken.isEmpty() ? _savedSession->refreshToken : _savedSession->user.refreshToken;
    _tokenVersion = _savedSession->tokenVersion > 0 ? _savedSession->tokenVersion : _savedSession->user.tokenVersion;
    _accessIssuedAtMs = _savedSession->accessIssuedAtMs;
    _accessTokenExpiresAtMs = _savedSession->accessTokenExpiresAtMs > 0
        ? _savedSession->accessTokenExpiresAtMs : _savedSession->user.accessTokenExpiresAtMs;
    _refreshTokenExpiresAtMs = _savedSession->refreshTokenExpiresAtMs > 0
        ? _savedSession->refreshTokenExpiresAtMs : _savedSession->user.refreshTokenExpiresAtMs;
    _serverClockOffsetMs = _savedSession->serverClockOffsetMs;
    if (!_savedSession->deviceId.isEmpty()) _deviceId = _savedSession->deviceId;
    _rememberSession = true;
    _autoLogin = _savedSession->autoLogin;
    if (autoLoginChoice && *autoLoginChoice != _autoLogin) {
        _savedSession->autoLogin = *autoLoginChoice;
        _credentialStatus = _credentials->save(*_savedSession);
        if (_credentialStatus == CredentialStatus::Ready) {
            _autoLogin = *autoLoginChoice;
        } else {
            _savedSession.reset();
            _rememberSession = _autoLogin = false;
        }
    }
    httpClient().setCurrentUser(_currentUser);
    const bool committed = announceLogin(generation);
    if (committed) {
        scheduleProactiveRefresh();
    }
    return committed;
#endif
}

#ifdef Q_OS_LINUX
void SessionManager::invalidateCredentialOperation() {
    Q_ASSERT(QThread::currentThread() == thread());
    ++_credentialGeneration;
    const auto request = std::exchange(_credentialRequest, 0);
    _credentialPending = false;
    _savedSessionRetryAvailable = false;
    if (request && _credentials) _credentials->cancel(request);
}

void SessionManager::restoreSavedSessionAsync(std::function<void()> completion) {
    Q_ASSERT(QThread::currentThread() == thread());
    if (_credentialShutdown || _loginPending || isLoggedIn()) {
        QTimer::singleShot(0, this, [completion = std::move(completion)] { if (completion) completion(); });
        return;
    }
    invalidateCredentialOperation();
    const auto credential = _credentialGeneration;
    const auto authentication = _authGeneration;
    const auto service = _serverBaseUrl;
    const auto account = _savedAccount;
    _credentialRestoreComplete = false;
    _credentialPending = true;
    _savedSession.reset();
    _rememberSession = _autoLogin = false;
    const QPointer<SessionManager> self(this);
    auto finished = [self, credential, authentication, service, account,
                     completion = std::move(completion)](CredentialLoadResult loaded) mutable {
        if (!self || self->_credentialShutdown || self->_credentialGeneration != credential ||
            self->_authGeneration != authentication || self->_serverBaseUrl != service ||
            self->_savedAccount != account) return;
        self->_credentialRequest = 0;
        self->_credentialPending = false;
        self->_credentialRestoreComplete = true;
        self->_credentialStatus = loaded.status;
        if (loaded.status == CredentialStatus::Ready && loaded.session.service == service &&
            loaded.session.account == account && !loaded.session.user.token.isEmpty() &&
            !loaded.session.user.userId.isEmpty() && hasStoredSessionTokens(loaded.session)) {
            self->_savedSession = std::move(loaded.session);
            self->_rememberSession = true;
            self->_autoLogin = self->_savedSession->autoLogin;
        } else {
            // These load terminals follow a matching active local reference.
            // They permit another explicit attempt, never token activation or
            // an inference about the unread auto-login choice.
            self->_savedSessionRetryAvailable = loaded.status == CredentialStatus::Locked ||
                loaded.status == CredentialStatus::Denied;
            if (loaded.status == CredentialStatus::Ready)
                self->_credentialStatus = CredentialStatus::InvalidRecord;
        }
        emit self->persistenceStateChanged();
        if (self && self->_credentialGeneration == credential && self->_authGeneration == authentication && completion)
            completion();
    };
    if (!canPersistSession()) {
        QTimer::singleShot(0, this, [finished = std::move(finished)]() mutable { finished({}); });
    } else {
        _credentialRequest = _credentials->loadAsync(service, account,
            CredentialStore::Interaction::Background, this, std::move(finished));
    }
    emit persistenceStateChanged();
}

void SessionManager::resumeSavedSessionAsync(bool automatic, std::optional<bool> autoLoginChoice,
                                            std::function<void(bool)> completion) {
    Q_ASSERT(QThread::currentThread() == thread());
    if (_credentialShutdown || !canPersistSession() || !canResumeSavedSession() ||
        (automatic && (!_savedSession || !_autoLogin)) || _loginPending || _credentialPending) {
        QTimer::singleShot(0, this, [completion = std::move(completion)] { if (completion) completion(false); });
        return;
    }
    resetAuthentication();
    const auto credential = _credentialGeneration;
    const auto authentication = _authGeneration;
    const auto service = _serverBaseUrl;
    const auto account = _savedAccount;
    _credentialPending = true;
    _loginPending = true;
    const QPointer<SessionManager> self(this);
    _credentialRequest = _credentials->loadAsync(service, account,
        automatic ? CredentialStore::Interaction::Background : CredentialStore::Interaction::UserInitiated,
        this, [self, credential, authentication, service, account, automatic, autoLoginChoice,
               completion = std::move(completion)](CredentialLoadResult loaded) mutable {
            if (!self || self->_credentialShutdown || self->_credentialGeneration != credential ||
                self->_authGeneration != authentication || self->_serverBaseUrl != service ||
                self->_savedAccount != account || !self->_loginPending) return;
            self->_credentialRequest = 0;
            self->_credentialPending = false;
            self->_credentialStatus = loaded.status;
            const auto decision = cohavora::account::EvaluateSavedSession(
                loaded.status == CredentialStatus::Ready && loaded.session.service == service &&
                    loaded.session.account == account && !loaded.session.user.userId.isEmpty() &&
                    hasStoredSessionTokens(loaded.session),
                !loaded.session.user.token.isEmpty(), automatic, loaded.session.autoLogin);
            if (decision != cohavora::account::SavedSessionDecision::Restore) {
                self->_loginPending = false;
                const bool manualOnly = decision == cohavora::account::SavedSessionDecision::ManualOnly;
                if (manualOnly) {
                    self->_savedSession = std::move(loaded.session);
                } else {
                    if (loaded.status == CredentialStatus::Ready)
                        self->_credentialStatus = CredentialStatus::InvalidRecord;
                    self->_savedSession.reset();
                }
                self->_savedSessionRetryAvailable = loaded.status == CredentialStatus::Locked ||
                    loaded.status == CredentialStatus::Denied;
                self->_rememberSession = manualOnly;
                self->_autoLogin = false;
                emit self->persistenceStateChanged();
                if (self && self->_credentialGeneration == credential && self->_authGeneration == authentication && completion)
                    completion(false);
                return;
            }
            // The backend just rechecked tombstone/binding/revision. Activate
            // on this same Qt completion, with no intervening queued hop.
            self->_sessionInvalidating = false;
            self->_savedSession = std::move(loaded.session);
            self->_currentUser = self->_savedSession->user;
            self->_sessionId = !self->_savedSession->sessionId.isEmpty()
                ? self->_savedSession->sessionId : self->_savedSession->user.sessionId;
            self->_refreshToken = !self->_savedSession->refreshToken.isEmpty()
                ? self->_savedSession->refreshToken : self->_savedSession->user.refreshToken;
            self->_tokenVersion = self->_savedSession->tokenVersion > 0
                ? self->_savedSession->tokenVersion : self->_savedSession->user.tokenVersion;
            self->_accessIssuedAtMs = self->_savedSession->accessIssuedAtMs;
            self->_accessTokenExpiresAtMs = self->_savedSession->accessTokenExpiresAtMs > 0
                ? self->_savedSession->accessTokenExpiresAtMs : self->_savedSession->user.accessTokenExpiresAtMs;
            self->_refreshTokenExpiresAtMs = self->_savedSession->refreshTokenExpiresAtMs > 0
                ? self->_savedSession->refreshTokenExpiresAtMs : self->_savedSession->user.refreshTokenExpiresAtMs;
            self->_serverClockOffsetMs = self->_savedSession->serverClockOffsetMs;
            if (!self->_savedSession->deviceId.isEmpty()) self->_deviceId = self->_savedSession->deviceId;
            self->_rememberSession = true;
            self->_autoLogin = self->_savedSession->autoLogin;
            self->httpClient().setCurrentUser(self->_currentUser);
            const bool changedChoice = autoLoginChoice && *autoLoginChoice != self->_autoLogin;
            auto replacement = *self->_savedSession;
            if (changedChoice) replacement.autoLogin = *autoLoginChoice;
            emit self->persistenceStateChanged();
            if (!self || self->_credentialGeneration != credential || self->_authGeneration != authentication) return;
            const bool committed = self->announceLogin(authentication);
            if (!self || self->_authGeneration != authentication) return;
            if (committed) {
                self->scheduleProactiveRefresh();
            }
            if (committed && changedChoice) {
                self->persistSessionAsync(std::move(replacement), authentication,
                    [self, authentication, completion = std::move(completion)](bool) mutable {
                        if (!self || self->_authGeneration != authentication || !self->_loginPending) return;
                        self->_loginPending = false;
                        // Save failure keeps the authenticated identity. The
                        // dialog reads the terminal persistence warning.
                        if (completion) completion(true);
                    });
            } else {
                self->_loginPending = false;
                if (completion) completion(committed);
            }
        });
    emit persistenceStateChanged();
}

void SessionManager::persistSessionAsync(StoredSession record, quint64 authentication,
                                        std::function<void(bool)> completion) {
    if (_credentialShutdown || _authGeneration != authentication || !canPersistSession()) {
        if (completion) completion(false);
        return;
    }
    invalidateCredentialOperation();
    const auto credential = _credentialGeneration;
    _credentialPending = true;
    const auto service = _serverBaseUrl;
    const auto account = _savedAccount;
    const QPointer<SessionManager> self(this);
    // Keep a separate value for the callback: argument evaluation order must
    // not move this token-bearing record before it is passed to the backend.
    const auto resultRecord = record;
    _credentialRequest = _credentials->saveAsync(std::move(record), CredentialStore::Interaction::UserInitiated,
        this, [self, credential, authentication, service, account, resultRecord,
               completion = std::move(completion)](CredentialStatus status) mutable {
            if (!self || self->_credentialShutdown || self->_credentialGeneration != credential ||
                self->_authGeneration != authentication || self->_serverBaseUrl != service ||
                self->_savedAccount != account) return;
            self->_credentialRequest = 0;
            self->_credentialPending = false;
            self->_credentialStatus = status;
            if (status == CredentialStatus::Ready) {
                self->_savedSession = resultRecord;
                self->_rememberSession = true;
                self->_autoLogin = resultRecord.autoLogin;
            } else {
                self->_savedSession.reset();
                self->_rememberSession = self->_autoLogin = false;
            }
            emit self->persistenceStateChanged();
            if (self && self->_credentialGeneration == credential && self->_authGeneration == authentication && completion)
                completion(status == CredentialStatus::Ready);
        });
    emit persistenceStateChanged();
}

void SessionManager::forgetSavedSessionAsync(std::function<void(bool)> completion) {
    Q_ASSERT(QThread::currentThread() == thread());
    if (_loginPending) resetAuthentication();
    else invalidateCredentialOperation();
    const auto credential = _credentialGeneration;
    const auto authentication = _authGeneration;
    _savedSession.reset();
    _rememberSession = _autoLogin = false;
    _credentialRestoreComplete = true;
    _credentialPending = !_credentialShutdown;
    const QPointer<SessionManager> self(this);
    if (_credentialShutdown) {
        _credentialStatus = CredentialStatus::Cancelled;
        QTimer::singleShot(0, this, [completion = std::move(completion)] { if (completion) completion(false); });
    } else {
        // clearAsync commits the tombstone before returning. A subsequent
        // logout/endpoint switch cannot resurrect an in-flight saved token.
        _credentialRequest = _credentials->clearAsync(this,
            [self, credential, authentication, completion = std::move(completion)](CredentialStatus status) mutable {
                if (!self || self->_credentialShutdown || self->_credentialGeneration != credential ||
                    self->_authGeneration != authentication) return;
                self->_credentialRequest = 0;
                self->_credentialPending = false;
                self->_credentialStatus = status;
                emit self->persistenceStateChanged();
                if (self && self->_credentialGeneration == credential && self->_authGeneration == authentication && completion)
                    completion(status == CredentialStatus::Empty);
            });
    }
    emit persistenceStateChanged();
}

void SessionManager::shutdownCredentialsAsync(std::function<void()> completion) {
    Q_ASSERT(QThread::currentThread() == thread());
    if (_credentialShutdownComplete) {
        QTimer::singleShot(0, this, [completion = std::move(completion)] { if (completion) completion(); });
        return;
    }
    if (completion) _credentialShutdownWaiters.push_back(std::move(completion));
    if (_credentialShutdown) return;
    _credentialShutdown = true;
    resetAuthentication();
    const QPointer<SessionManager> self(this);
    _credentials->shutdownAsync(this, [self] {
        if (!self) return;
        self->_credentialShutdownComplete = true;
        auto waiters = std::move(self->_credentialShutdownWaiters);
        emit self->persistenceStateChanged();
        for (auto &waiter : waiters) if (waiter) waiter();
    });
    emit persistenceStateChanged();
}
#endif

void SessionManager::loginWithPassword(const QString &account,
                                       const QString &password,
                                       bool remember,
                                       bool autoLogin,
                                       std::function<void(bool success, const QString &errMsg)> callback) {
#ifdef Q_OS_LINUX
    if (_credentialShutdown) {
        if (callback) callback(false, QCoreApplication::translate("MeetingUI", "The application is closing."));
        return;
    }
#endif
    const auto validation = validateAccountCredentials(account, password);
    if (validation != CredentialValidationError::None) {
        if (callback) callback(false, credentialValidationMessage(validation));
        return;
    }
    resetAuthentication();
    forgetSavedSession();
    const auto generation = _authGeneration;
    const auto service = _serverBaseUrl;
    const auto endpoint = evaluateServiceEndpoint(service);
    if (!endpoint.requestAllowed()) {
        if (callback) callback(false, serviceEndpointErrorMessage(endpoint.status));
        return;
    }
    const bool persist = remember && credentialPersistenceSupported() &&
        serviceAllowsCredentialPersistence(service);
    const bool persistAutomatically = persist && autoLogin;
    ensureDeviceId();
    _loginPending = true;
    const QPointer<SessionManager> self(this);
    const auto httpRevision = httpClient().authRevision();
    LoginClientMetadata metadata;
    metadata.deviceId = _deviceId;
    metadata.platform = LoginClientMetadata::desktopPlatformName();
    metadata.deviceName = desktopDeviceName();
    metadata.appVersion = desktopAppVersion();
    httpClient().requestLogin(account, password, metadata,
        [self, generation, httpRevision, service, account, persist, persistAutomatically, callback]
        (bool ok, const UserInfo &info, const HttpError &err) {
            const auto superseded = QCoreApplication::translate("MeetingUI", "This sign-in attempt was canceled. Please sign in again.");
            if (!self || self->_authGeneration != generation || !self->_loginPending ||
                self->_serverBaseUrl != service || self->httpClient().authRevision() != httpRevision ||
                self->httpClient().baseUrl() != service) {
                if (callback) callback(false, superseded);
                return;
            }
            if (!ok || info.token.isEmpty() || info.userId.isEmpty()) {
                self->_loginPending = false;
                if (callback) callback(false, ok ? QCoreApplication::translate("MeetingUI", "The sign-in response is missing required credentials.") : localizedServerErrorMessage(err));
                return;
            }
            self->_sessionInvalidating = false;
            self->_currentUser = info;
            self->applyAuthenticatedSessionMetadata(info, QDateTime::currentMSecsSinceEpoch());
            self->_savedAccount = account;
            self->saveToSettings();
#ifdef Q_OS_LINUX
            if (persist) {
                // The identity is usable while the keyring request is pending,
                // but keep this login transaction open until its save result.
                // The dialog must still exist to show a persistence failure.
                self->httpClient().setCurrentUser(info);
                if (!self->announceLogin(generation)) {
                    if (callback) callback(false, superseded);
                    return;
                }
                self->scheduleProactiveRefresh();
                self->persistSessionAsync(
                    self->buildStoredSessionRecord(persistAutomatically), generation,
                    [self, generation, service, callback](bool saved) {
                        if (!self || self->_authGeneration != generation ||
                            self->_serverBaseUrl != service || !self->_loginPending) return;
                        self->_loginPending = false;
                        if (callback) callback(true, saved ? QString() : self->persistenceMessage());
                    });
                return;
            }
#else
            if (persist) {
                StoredSession record = self->buildStoredSessionRecord(persistAutomatically);
                self->_credentialStatus = self->_credentials->save(record);
                if (self->_credentialStatus == CredentialStatus::Ready) {
                    self->_savedSession = std::move(record);
                    self->_rememberSession = true;
                    self->_autoLogin = persistAutomatically;
                }
            }
#endif
            if (!self || self->_authGeneration != generation || !self->_loginPending) {
                if (callback) callback(false, superseded);
                return;
            }
            self->_loginPending = false;
            self->httpClient().setCurrentUser(info);
            const bool committed = self->announceLogin(generation);
            if (committed) {
                self->scheduleProactiveRefresh();
            }
            if (callback) callback(committed, committed ? QString() : superseded);
        });
}

void SessionManager::registerUser(const QString &account,
                                  const QString &password,
                                  const QString &nickname,
                                  std::function<void(bool success, const QString &errMsg, const UserInfo &user)> callback) {
    httpClient().registerUser(account, password, nickname, [callback](bool ok, const UserInfo &user, const HttpError &err) {
        if (ok) {
            if (callback) callback(true, QString(), user);
        } else {
            if (callback) callback(false, localizedServerErrorMessage(err), UserInfo{});
        }
    }, registrationServerBaseUrl());
}

bool SessionManager::isGuestSession() const {
    return !isLoggedIn() ||
        _isGuestSession ||
        _currentUser.userId.startsWith(QStringLiteral("guest_")) ||
        _currentUser.token.startsWith(QStringLiteral("guest_token_"));
}

bool SessionManager::isLocalOnlyGuestSession() const {
    return isLoggedIn() &&
        _currentUser.token.startsWith(QStringLiteral("guest_token_"));
}

void SessionManager::updateUserPassword(const QString &currentPassword,
                                        const QString &newPassword,
                                        std::function<void(bool success, const QString &errMsg)> callback) {
    if (isGuestSession()) {
        if (callback) {
            callback(false, QCoreApplication::translate(
                "MeetingUI", "Guest sessions cannot change account passwords."));
        }
        return;
    }
    const auto validation = validatePasswordUpdate(currentPassword, newPassword, newPassword);
    if (validation != PasswordUpdateValidationError::None) {
        if (callback) callback(false, passwordUpdateValidationMessage(validation));
        return;
    }
    const auto generation = _authGeneration;
    const QPointer<SessionManager> self(this);
    httpClient().updateUserPassword(currentPassword, newPassword,
        [self, generation, callback](bool ok, bool, const HttpError &err) {
            if (!self || self->_authGeneration != generation) {
                if (callback) {
                    callback(false, QCoreApplication::translate(
                        "MeetingUI", "Your sign-in session has changed. Please try again."));
                }
                return;
            }
            if (ok) {
                if (callback) callback(true, QString());
                if (self && self->_authGeneration == generation) {
                    self->invalidateSession(SessionInvalidationReason::PasswordChanged);
                }
            } else {
                const QString msg = localizedServerErrorMessage(
                    err, QCoreApplication::translate("MeetingUI", "Failed to update password."));
                if (callback) callback(false, msg);
            }
        });
}

void SessionManager::loginWithGuestSession(
    const QString &nickname,
    std::function<void(bool success, bool localOnlyFallback, const QString &errMsg)> callback) {
#ifdef Q_OS_LINUX
    if (_credentialShutdown) {
        if (callback) callback(false, false, QString());
        return;
    }
#endif
    const QString trimmedNick = nickname.trimmed().isEmpty()
        ? QCoreApplication::translate("MeetingUI", "Guest User")
        : nickname.trimmed();
    const auto service = _serverBaseUrl.trimmed();
    const auto endpoint = evaluateServiceEndpoint(service);
    if (service.isEmpty() || !endpoint.requestAllowed()) {
        loginAsGuest(trimmedNick);
        if (callback) callback(true, true, QString());
        return;
    }

    resetAuthentication();
    const auto generation = _authGeneration;
    ensureDeviceId();
    _loginPending = true;
    const QPointer<SessionManager> self(this);
    const auto httpRevision = httpClient().authRevision();
    LoginClientMetadata metadata;
    metadata.deviceId = _deviceId;
    metadata.platform = LoginClientMetadata::desktopPlatformName();
    metadata.deviceName = desktopDeviceName();
    metadata.appVersion = desktopAppVersion();
    httpClient().requestGuestLogin(trimmedNick, metadata,
        [self, generation, httpRevision, service, trimmedNick, callback]
        (bool ok, const UserInfo &info, const HttpError &err) {
            const auto superseded = QCoreApplication::translate(
                "MeetingUI", "This sign-in attempt was canceled. Please sign in again.");
            if (!self || self->_authGeneration != generation || !self->_loginPending ||
                self->_serverBaseUrl != service || self->httpClient().authRevision() != httpRevision ||
                self->httpClient().baseUrl() != service) {
                if (callback) callback(false, false, superseded);
                return;
            }
            if (!ok || info.token.isEmpty() || info.userId.isEmpty()) {
                self->_loginPending = false;
                const bool serverUnreachable = !ok && (
                    err.failureLayer == HttpFailureLayer::Network ||
                    err.failureLayer == HttpFailureLayer::Http ||
                    err.httpStatus == 404 ||
                    err.httpStatus >= 500);
                if (serverUnreachable) {
                    qWarning() << "[SessionManager] Business server unreachable for /user/guest_login; falling back to local direct-token guest mode.";
                    self->loginAsGuest(trimmedNick);
                    if (callback) callback(true, true, QString());
                    return;
                }
                if (callback) {
                    callback(false, false, ok
                        ? QCoreApplication::translate("MeetingUI", "The sign-in response is missing required credentials.")
                        : localizedServerErrorMessage(err));
                }
                return;
            }
            self->_loginPending = false;
            self->_sessionInvalidating = false;
            self->_isGuestSession = true;
            self->_currentUser = info;
            if (self->_currentUser.nickname.trimmed().isEmpty()) {
                self->_currentUser.nickname = trimmedNick;
            }
            self->applyAuthenticatedSessionMetadata(self->_currentUser, QDateTime::currentMSecsSinceEpoch());
            self->httpClient().setCurrentUser(self->_currentUser);
            const bool committed = self->announceLogin(generation);
            if (committed) {
                self->scheduleProactiveRefresh();
            }
            if (callback) callback(committed, false, committed ? QString() : superseded);
        });
}

void SessionManager::loginAsGuest(const QString &nickname, const QString &customUserId) {
#ifdef Q_OS_LINUX
    if (_credentialShutdown) return;
#endif
    resetAuthentication();
    _sessionInvalidating = false;
    _isGuestSession = true;
    _currentUser.userId = customUserId.isEmpty()
        ? QString("guest_%1").arg(QUuid::createUuid().toString(QUuid::Id128).left(8))
        : customUserId;
    _currentUser.nickname = nickname.isEmpty() ? QCoreApplication::translate("MeetingUI", "Guest User") : nickname;
    _currentUser.token = QString("guest_token_%1").arg(QUuid::createUuid().toString(QUuid::Id128));
    _currentUser.faceURL = "";

    httpClient().setCurrentUser(_currentUser);
    announceLogin(_authGeneration);
}

void SessionManager::logout(bool notifyServer) {
    const bool wasGuest = isLoggedIn() && isGuestSession();
    if (notifyServer && isLoggedIn() && !isLocalOnlyGuestSession()) {
        httpClient().requestLogout();
    }

    resetAuthentication();
    if (!wasGuest) {
        forgetSavedSession();
    }
    const auto generation = _authGeneration;
    const QPointer<SessionManager> self(this);
    emit httpClient().userLoggedOut();
    if (!self || self->_authGeneration != generation) return;
    emit loggedOut();
}

void SessionManager::invalidateSession(SessionInvalidationReason reason) {
    if (reason == SessionInvalidationReason::Unknown) {
        qWarning() << "[SessionManager] Ignore session invalidation with unknown reason.";
        return;
    }
    if (_sessionInvalidating || (!_loginPending && !isLoggedIn() && httpClient().token().isEmpty())) {
        qInfo() << "[SessionManager] Ignore duplicate/stale session invalidation:" << static_cast<int>(reason);
        return;
    }

    _sessionInvalidating = true;
    qWarning() << "[SessionManager] Invalidate complete local session, reason="
               << static_cast<int>(reason);

    // A server-revoked token must not issue /user/logout again; reuse the unified local cleanup path
    // so HTTP client, in-memory user, and QSettings states are reset synchronously.
    const QPointer<SessionManager> self(this);
    const auto invalidatedGeneration = _authGeneration + 1;
    logout(false);
    if (!self || self->_authGeneration != invalidatedGeneration) return;
    emit sessionInvalidated(reason);
}

void SessionManager::loadFromSettings() {
    if (_settingsLoaded) return;
    _settingsLoaded = true;

    ensureDeviceId();
    const QString rawWorkspaceMode =
        _settings->value(kWorkspaceModeKey, QStringLiteral("meeting")).toString();
    const WorkspaceMode parsedWorkspaceMode =
        cohavora::guild::WorkspaceModeFromString(rawWorkspaceMode.toUtf8().toStdString());
    _configuredWorkspaceMode = parsedWorkspaceMode;
    if (!_activeWorkspaceModeLocked) {
        _activeWorkspaceMode = parsedWorkspaceMode;
        _activeWorkspaceModeLocked = true;
    }
    _savedAccount = _settings->value("auth/account", "").toString();
    _allowInsecureHttp = _settings->value(kAllowInsecureHttp, false).toBool();
    setRuntimeDebugHttpEnabled(_allowInsecureHttp);
    const QString rawServerUrl = _settings->value("network/serverBaseUrl", QString()).toString();
    const bool hasStoredServerUrl = !rawServerUrl.trimmed().isEmpty();
    const auto configuredEndpoint = evaluateServiceEndpoint(
        hasStoredServerUrl ? rawServerUrl : QString::fromLatin1(kDefaultServerBaseUrl));
    const bool recognizedEndpoint = configuredEndpoint.status != ServiceEndpointStatus::Unconfigured &&
        configuredEndpoint.status != ServiceEndpointStatus::InvalidUrl;
    _serverBaseUrl = recognizedEndpoint
        ? configuredEndpoint.canonicalUrl
        : QString::fromLatin1(kDefaultServerBaseUrl);

    _mediaPrefs.enableMicrophone = _settings->value("media/enableMicrophone", true).toBool();
    _mediaPrefs.enableSpeaker = _settings->value("media/enableSpeaker", true).toBool();
    _mediaPrefs.enableVideo = _settings->value("media/enableVideo", false).toBool();
    _mediaPrefs.showChannelCameraButton = _settings->value("channel/showCameraButton", false).toBool();
    const auto mirrorValue = _settings->value(
        "media/videoMirrorMode",
        static_cast<int>(VideoMirrorMode::Off)).toInt();
    _mediaPrefs.mirrorMode = mirrorValue >= static_cast<int>(VideoMirrorMode::Off) &&
            mirrorValue <= static_cast<int>(VideoMirrorMode::LocalAndRemote)
        ? static_cast<VideoMirrorMode>(mirrorValue)
        : VideoMirrorMode::Off;
    _mediaPrefs.quitOnMainWindowClose =
        _settings->value("general/quitOnMainWindowClose", true).toBool();
    _mediaPrefs.showActiveSpeaker =
        _settings->value("general/showActiveSpeaker", true).toBool();
    _mediaPrefs.showLiveCaptions =
        _settings->value("general/showLiveCaptions", true).toBool();
    const int captionModeVal = _settings->value(
        "general/liveCaptionDisplayMode", static_cast<int>(LiveCaptionDisplayMode::Bilingual)).toInt();
    _mediaPrefs.liveCaptionDisplayMode = (captionModeVal >= static_cast<int>(LiveCaptionDisplayMode::Bilingual) &&
                                          captionModeVal <= static_cast<int>(LiveCaptionDisplayMode::OriginalOnly))
        ? static_cast<LiveCaptionDisplayMode>(captionModeVal)
        : LiveCaptionDisplayMode::Bilingual;
    _mediaPrefs.enableLocalMeetingTranslation =
        _settings->value("translation/enableLocal", false).toBool();
    const int roleModeVal = _settings->value(
        "translation/roleMode", static_cast<int>(MeetingTranslationRoleMode::LocalOnly)).toInt();
    _mediaPrefs.meetingTranslationRoleMode = (roleModeVal == static_cast<int>(MeetingTranslationRoleMode::RoomAgentIfAvailable))
        ? MeetingTranslationRoleMode::RoomAgentIfAvailable
        : MeetingTranslationRoleMode::LocalOnly;
    _mediaPrefs.preferRoomAgentTranscript =
        _settings->value("translation/preferRoomAgent", true).toBool();
    _mediaPrefs.enableTranslationOutput =
        _settings->value("translation/translateEnabled", false).toBool();
    _mediaPrefs.translationTargetLanguage =
        _settings->value("translation/targetLanguage", QStringLiteral("zh")).toString().trimmed().left(64);
    if (_mediaPrefs.translationTargetLanguage.isEmpty()) {
        _mediaPrefs.translationTargetLanguage = QStringLiteral("zh");
    }
    _mediaPrefs.translationProfileId =
        _settings->value("translation/profileId").toString().trimmed();
    _mediaPrefs.translationModelOverride =
        _settings->value("translation/modelOverride").toString().trimmed().left(256);
    _mediaPrefs.translationSystemPrompt =
        _settings->value("translation/systemPrompt").toString().trimmed().left(4000);
    _mediaPrefs.translateLocalMicrophone =
        _settings->value("translation/includeLocalMic", true).toBool();
    _mediaPrefs.maxConcurrentStreamingAsr = std::clamp(
        _settings->value("translation/maxConcurrentStreams", 3).toInt(), 1, 8);
    _mediaPrefs.streamingIdleReleaseMs = std::clamp(
        _settings->value("translation/streamingIdleReleaseMs", 12000).toInt(), 3000, 120000);
    _mediaPrefs.participantNameDisplay = participantNameDisplayFromId(
        _settings->value("general/participantNameDisplay", QStringLiteral("auto")).toString());
    _mediaPrefs.stayInMeetingWhenLocked =
        _settings->value("general/stayInMeetingWhenLocked", true).toBool();
    _mediaPrefs.enableContinuousStatsSampling =
        _settings->value("general/enableContinuousStatsSampling", false).toBool();
    _mediaPrefs.screenSharePresentationMode = screenSharePresentationModeFromId(
        _settings->value("screenShare/presentationMode").toString());
    _mediaPrefs.screenShareExcludeSelfWindows =
        _settings->value("screenShare/excludeSelfWindows", true).toBool();
    _mediaPrefs.screenShareShowRegionBorder =
        _settings->value("screenShare/showRegionBorder", true).toBool();
    _mediaPrefs.screenShareAutoCollapseToolbar =
        _settings->value("screenShare/autoCollapseToolbar", true).toBool();
    _mediaPrefs.screenShareShowFloatingVideo =
        _settings->value("screenShare/showFloatingVideo", true).toBool();
    _mediaPrefs.screenShareFloatingVideoMode = screenShareFloatingVideoModeFromId(
        _settings->value("screenShare/floatingVideoMode").toString());
    _mediaPrefs.pushToTalkWhenMuted =
        _settings->value("media/pushToTalkWhenMuted", false).toBool();
    _mediaPrefs.echoCancellation =
        _settings->value("media/echoCancellation", true).toBool();
    _mediaPrefs.noiseSuppression =
        _settings->value("media/noiseSuppression", true).toBool();
    if (_settings->contains("media/noiseSuppressionMode")) {
        _mediaPrefs.noiseSuppressionMode = livekit::ParseNoiseSuppressionMode(
            _settings->value("media/noiseSuppressionMode").toString().toStdString());
        _mediaPrefs.noiseSuppression =
            (_mediaPrefs.noiseSuppressionMode != livekit::NoiseSuppressionMode::Off);
    } else {
        _mediaPrefs.noiseSuppressionMode = _mediaPrefs.noiseSuppression
            ? livekit::NoiseSuppressionMode::AiEnhanced
            : livekit::NoiseSuppressionMode::Off;
    }
    _mediaPrefs.aiNoiseFilterPluginPath =
        _settings->value("media/aiNoiseFilterPluginPath").toString();
    _mediaPrefs.audioDenoisePluginId =
        _settings->value("media/audioDenoisePluginId").toString().trimmed().left(128);
    _mediaPrefs.audioDenoiseOptionsJson =
        _settings->value("media/audioDenoiseOptionsJson").toString().trimmed().left(4096);
    _mediaPrefs.autoGainControl =
        _settings->value("media/autoGainControl", true).toBool();
    _mediaPrefs.videoEffectConfigJson =
        _settings->value("media/videoEffectConfigJson").toString().trimmed().left(16384);
    _mediaPrefs.showDanmaku =
        _settings->value("general/showDanmaku", true).toBool();
    _mediaPrefs.cameraDeviceId = _settings->value("media/cameraDeviceId").toString();
    _mediaPrefs.microphoneDeviceId = _settings->value("media/microphoneDeviceId").toString();
    _mediaPrefs.speakerDeviceId = _settings->value("media/speakerDeviceId").toString();
    _mediaPrefs.cameraVideoCodec = normalizeVideoCodecPreference(
        _settings->value("media/cameraVideoCodec", QStringLiteral("auto")).toString());
    _mediaPrefs.screenShareVideoCodec = normalizeVideoCodecPreference(
        _settings->value("media/screenShareVideoCodec", QStringLiteral("auto")).toString());
    const auto encoderKeyText = VideoEncoderPreferenceStorageKey(kVideoEncoderPreferencePlatform);
    const auto encoderKey = QString::fromLatin1(encoderKeyText.data(), static_cast<int>(encoderKeyText.size()));
    const auto storedEncoder = _settings->contains(encoderKey)
        ? std::optional<std::string>(_settings->value(encoderKey).toString().toStdString())
        : std::nullopt;
    const auto encoder = RestoreVideoEncoderPreference(storedEncoder, kVideoEncoderPreferencePlatform);
    _mediaPrefs.videoEncoderPreference = QString::fromStdString(encoder.value);
    _mediaPrefs.videoEncoderPreferenceReason = encoder.reason;
    livekit::SetVideoEncoderPreference(_mediaPrefs.videoEncoderPreference.toStdString());
    _mediaPrefs.videoCaptureWidth =
        std::max(0, _settings->value("media/videoCaptureWidth", 0).toInt());
    _mediaPrefs.videoCaptureHeight =
        std::max(0, _settings->value("media/videoCaptureHeight", 0).toInt());
    _mediaPrefs.screenShareResolution = std::clamp(
        _settings->value("media/screenShareResolution", 0).toInt(),
        static_cast<int>(livekit::ScreenShareResolution::Auto),
        static_cast<int>(livekit::ScreenShareResolution::P2160));
    _mediaPrefs.screenShareFps = _settings->value("media/screenShareFps", 20).toInt();
    _mediaPrefs.receiveResolutionMatch = livekit::ParseVideoResolutionMatch(
        _settings->value("media/receiveResolutionMatch", QStringLiteral("auto")).toString().toStdString());
    if (_mediaPrefs.screenShareFps != 15 && _mediaPrefs.screenShareFps != 20 && _mediaPrefs.screenShareFps != 30)
        _mediaPrefs.screenShareFps = 20;
    _mediaPrefs.videoCaptureFps =
        std::max(1, _settings->value("media/videoCaptureFps", 30).toInt());

    _meetingSecurityPrefs.allMeetingsE2ee = _settings->value(kAllMeetingsE2ee, false).toBool();
    _meetingSecurityPrefs.quickMeetingsE2ee = _settings->value(kQuickMeetingsE2ee, false).toBool();
    _meetingSecurityPrefs.screenShareE2ee = _settings->value(kScreenShareE2ee, false).toBool();
    _meetingSecurityPrefs.meetingDetailsE2ee = _settings->value(kMeetingDetailsE2ee, false).toBool();
    _meetingSecurityPrefs.persistEncryptedMeetingHistory =
        _settings->value(kPersistEncryptedMeetingHistory, false).toBool();

    httpClient().setBaseUrl(_serverBaseUrl);
    resetAuthentication();
#ifdef Q_OS_LINUX
    _credentialRestoreComplete = false;
    _savedSession.reset();
    _rememberSession = _autoLogin = false;
    _credentialStatus = CredentialStatus::Empty;
#else
    if (canPersistSession()) {
        auto loaded = _credentials->load(_serverBaseUrl, _savedAccount);
        _credentialStatus = loaded.status;
        if (loaded.status == CredentialStatus::Ready && hasStoredSessionTokens(loaded.session)) {
            _savedSession = std::move(loaded.session);
            _rememberSession = true;
            _autoLogin = _savedSession->autoLogin;
        } else if (loaded.status == CredentialStatus::Ready) {
            _credentialStatus = CredentialStatus::InvalidRecord;
        }
    } else {
        _credentialStatus = CredentialStatus::Empty;
    }
#endif
    if (hasStoredServerUrl && !recognizedEndpoint) {
        _settings->setValue("network/serverBaseUrl", QString());
        _settings->sync();
    }
    _lastPersistedSettings = PersistedSettingsSnapshot{
        true,
        _savedAccount,
        _serverBaseUrl,
        _allowInsecureHttp,
        _configuredWorkspaceMode,
        _mediaPrefs,
        _meetingSecurityPrefs,
    };
}

void SessionManager::saveToSettings() {
    if (!_settings) return;

    const PersistedSettingsSnapshot nextSnapshot{
        true,
        _savedAccount,
        _serverBaseUrl,
        _allowInsecureHttp,
        _configuredWorkspaceMode,
        _mediaPrefs,
        _meetingSecurityPrefs,
    };
    if (_lastPersistedSettings.valid && _lastPersistedSettings == nextSnapshot) {
        return;
    }

    const auto modeSv = cohavora::guild::WorkspaceModeToString(_configuredWorkspaceMode);
    _settings->setValue(
        kWorkspaceModeKey,
        QString::fromLatin1(modeSv.data(), static_cast<int>(modeSv.size())));
    _settings->setValue("auth/account", _savedAccount);
    _settings->setValue("network/serverBaseUrl", _serverBaseUrl);
    _settings->setValue(kAllowInsecureHttp, _allowInsecureHttp);

    _settings->setValue("media/enableMicrophone", _mediaPrefs.enableMicrophone);
    _settings->setValue("media/enableSpeaker", _mediaPrefs.enableSpeaker);
    _settings->setValue("media/enableVideo", _mediaPrefs.enableVideo);
    _settings->setValue("channel/showCameraButton", _mediaPrefs.showChannelCameraButton);
    _settings->setValue("media/videoMirrorMode", static_cast<int>(_mediaPrefs.mirrorMode));
    _settings->setValue("general/quitOnMainWindowClose", _mediaPrefs.quitOnMainWindowClose);
    _settings->setValue("general/showActiveSpeaker", _mediaPrefs.showActiveSpeaker);
    _settings->setValue("general/showLiveCaptions", _mediaPrefs.showLiveCaptions);
    _settings->setValue("general/liveCaptionDisplayMode", static_cast<int>(_mediaPrefs.liveCaptionDisplayMode));
    _settings->setValue("translation/enableLocal", _mediaPrefs.enableLocalMeetingTranslation);
    _settings->setValue("translation/roleMode", static_cast<int>(_mediaPrefs.meetingTranslationRoleMode));
    _settings->setValue("translation/preferRoomAgent", _mediaPrefs.preferRoomAgentTranscript);
    _settings->setValue("translation/translateEnabled", _mediaPrefs.enableTranslationOutput);
    _settings->setValue("translation/targetLanguage", _mediaPrefs.translationTargetLanguage);
    _settings->setValue("translation/profileId", _mediaPrefs.translationProfileId);
    _settings->setValue("translation/modelOverride", _mediaPrefs.translationModelOverride);
    _settings->setValue("translation/systemPrompt", _mediaPrefs.translationSystemPrompt);
    _settings->setValue("translation/includeLocalMic", _mediaPrefs.translateLocalMicrophone);
    _settings->setValue("translation/maxConcurrentStreams",
        std::clamp(_mediaPrefs.maxConcurrentStreamingAsr, 1, 8));
    _settings->setValue("translation/streamingIdleReleaseMs",
        std::clamp(_mediaPrefs.streamingIdleReleaseMs, 3000, 120000));
    _settings->setValue("general/participantNameDisplay",
        participantNameDisplayId(_mediaPrefs.participantNameDisplay));
    _settings->setValue("general/stayInMeetingWhenLocked", _mediaPrefs.stayInMeetingWhenLocked);
    _settings->setValue("general/enableContinuousStatsSampling", _mediaPrefs.enableContinuousStatsSampling);
    _settings->setValue("screenShare/presentationMode",
        screenSharePresentationModeId(_mediaPrefs.screenSharePresentationMode));
    _settings->setValue("screenShare/excludeSelfWindows", _mediaPrefs.screenShareExcludeSelfWindows);
    _settings->setValue("screenShare/showRegionBorder", _mediaPrefs.screenShareShowRegionBorder);
    _settings->setValue("screenShare/autoCollapseToolbar", _mediaPrefs.screenShareAutoCollapseToolbar);
    _settings->setValue("screenShare/showFloatingVideo", _mediaPrefs.screenShareShowFloatingVideo);
    _settings->setValue("screenShare/floatingVideoMode",
        screenShareFloatingVideoModeId(_mediaPrefs.screenShareFloatingVideoMode));
    _settings->setValue("media/pushToTalkWhenMuted", _mediaPrefs.pushToTalkWhenMuted);
    _settings->setValue("media/echoCancellation", _mediaPrefs.echoCancellation);
    const auto effectiveNsMode = !_mediaPrefs.noiseSuppression
        ? livekit::NoiseSuppressionMode::Off
        : (_mediaPrefs.noiseSuppressionMode == livekit::NoiseSuppressionMode::Off
            ? livekit::NoiseSuppressionMode::AiEnhanced
            : _mediaPrefs.noiseSuppressionMode);
    _settings->setValue("media/noiseSuppression", _mediaPrefs.noiseSuppression);
    _settings->setValue("media/noiseSuppressionMode",
        QString::fromLatin1(livekit::ToString(effectiveNsMode)));
    _settings->setValue("media/aiNoiseFilterPluginPath", _mediaPrefs.aiNoiseFilterPluginPath);
    _settings->setValue("media/audioDenoisePluginId", _mediaPrefs.audioDenoisePluginId);
    _settings->setValue("media/audioDenoiseOptionsJson", _mediaPrefs.audioDenoiseOptionsJson);
    _settings->setValue("media/autoGainControl", _mediaPrefs.autoGainControl);
    _settings->setValue("media/videoEffectConfigJson", _mediaPrefs.videoEffectConfigJson);
    _settings->setValue("general/showDanmaku", _mediaPrefs.showDanmaku);
    _settings->setValue("media/cameraDeviceId", _mediaPrefs.cameraDeviceId);
    _settings->setValue("media/microphoneDeviceId", _mediaPrefs.microphoneDeviceId);
    _settings->setValue("media/speakerDeviceId", _mediaPrefs.speakerDeviceId);
    _settings->setValue("media/cameraVideoCodec", _mediaPrefs.cameraVideoCodec);
    _settings->setValue("media/screenShareVideoCodec", _mediaPrefs.screenShareVideoCodec);
    const auto encoderKey = VideoEncoderPreferenceStorageKey(kVideoEncoderPreferencePlatform);
    _settings->setValue(QString::fromLatin1(encoderKey.data(), static_cast<int>(encoderKey.size())),
        _mediaPrefs.videoEncoderPreference);
    _settings->setValue("media/screenShareResolution", _mediaPrefs.screenShareResolution);
    _settings->setValue("media/screenShareFps", _mediaPrefs.screenShareFps);
    _settings->setValue("media/receiveResolutionMatch",
        QString::fromLatin1(livekit::VideoResolutionMatchName(_mediaPrefs.receiveResolutionMatch)));
    _settings->setValue("media/videoCaptureWidth", _mediaPrefs.videoCaptureWidth);
    _settings->setValue("media/videoCaptureHeight", _mediaPrefs.videoCaptureHeight);
    _settings->setValue("media/videoCaptureFps", _mediaPrefs.videoCaptureFps);

    _settings->setValue(kQuickMeetingsE2ee, _meetingSecurityPrefs.quickMeetingsE2ee);
    _settings->setValue(kScreenShareE2ee, _meetingSecurityPrefs.screenShareE2ee);
    _settings->setValue(kMeetingDetailsE2ee, _meetingSecurityPrefs.meetingDetailsE2ee);
    _settings->setValue(kAllMeetingsE2ee, _meetingSecurityPrefs.allMeetingsE2ee);
    _settings->setValue(
        kPersistEncryptedMeetingHistory, _meetingSecurityPrefs.persistEncryptedMeetingHistory);

    _settings->sync();
    _lastPersistedSettings = nextSnapshot;
}

} // namespace OpenMeeting
