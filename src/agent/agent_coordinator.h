// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/agent/agent_secret_store.h"
#include "src/agent/agent_session_store.h"
#include "src/agent/agent_speech_service.h"
#include "src/agent/agent_transport.h"
#include "src/agent/agent_types.h"
#include "src/agent/detail/agent_tool_dispatch.h"
#include "src/core/agent_core/meeting_tool_specs.h"
#include "src/agent/meeting_tool_registry.h"
#include "src/agent/streaming_asr_session.h"

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QSettings>
#include <QtCore/QTimer>
#include <QtCore/QVariantMap>
#include <QtCore/QVector>

#include <memory>
#include <optional>

namespace OpenMeeting {

namespace detail {
class AgentChatSessions;
class AgentEndpointRequests;
class AgentFollowupSession;
class AgentHistoryPersistence;
class AgentMeetingContextOwner;
class AgentResponseStream;
}

class CallInviteController;
class ContactCatalogController;
class MeetingCatalogController;
class MeetingCoordinator;
class PresenceWatchController;
class SessionManager;

struct AgentSpeechProbeConfig {
	AgentProfile chatProfile;
	std::optional<AgentSpeechSourceMode> sourceModeOverride;
	QString speechProfileId;
	QString sttBaseUrl;
	AgentSpeechProtocolMode protocolMode = AgentSpeechProtocolMode::Auto;
	QString sttModel;
	QString language;
	QString prompt;
	QString draftSttApiKey;
	QString draftChatApiKey;
	QString draftAppKey;
	QString resourceId;
	QString workspaceId;
};

class AgentCoordinator final : public QObject {
	Q_OBJECT
public:
	explicit AgentCoordinator(
		SessionManager &sessionManager,
		std::unique_ptr<QSettings> settings = nullptr,
		std::unique_ptr<IAgentTransport> transport = nullptr,
		QObject *parent = nullptr);
	~AgentCoordinator() override;

	[[nodiscard]] const AgentProfile &profile() const { return _profile; }
	void setProfile(const AgentProfile &profile);
	[[nodiscard]] const QVector<AgentProfile> &profiles() const { return _profiles; }
	[[nodiscard]] QString activeProfileId() const { return _profile.id; }
	[[nodiscard]] std::optional<AgentProfile> findProfile(const QString &profileId) const;
	QString createProfile(const QString &displayName = QString(), const AgentProfile *templateProfile = nullptr);
	bool switchProfile(const QString &profileId);
	bool deleteProfile(const QString &profileId);
	[[nodiscard]] bool isTranslationTargetConfigured(
		const QString &profileIdOverride,
		const QString &modelOverride) const;
	[[nodiscard]] bool resolveTranslationChatTarget(
		const QString &profileIdOverride,
		const QString &modelOverride,
		AgentProfile *outProfile,
		QString *outApiKey,
		QString *outError = nullptr);

	[[nodiscard]] bool isConfigured() const;
	[[nodiscard]] bool hasApiKey() const;
	[[nodiscard]] bool isApiKeyPersisted() const;
	[[nodiscard]] AgentSecretStore::Status lastSecretStatus() const { return _lastSecretStatus; }
	AgentSecretStore::Status saveApiKey(const QString &apiKey);
	AgentSecretStore::Status clearApiKey();

	void attachMeeting(MeetingCoordinator *coordinator);
	[[nodiscard]] MeetingCoordinator *attachedMeeting() const;
	void attachCatalog(MeetingCatalogController *catalog);
	[[nodiscard]] MeetingCatalogController *attachedCatalog() const;
	void attachContacts(ContactCatalogController *contacts,
	                    PresenceWatchController *presence = nullptr,
	                    CallInviteController *callInvite = nullptr);
	void setHostSettingsBridge(AgentHostSettingsBridge bridge);
	[[nodiscard]] bool isInMeeting() const;
	[[nodiscard]] bool isEncryptedMeeting() const;
	[[nodiscard]] bool isE2eeContextAuthorized() const;
	void authorizeE2eeContextForCurrentMeeting(bool authorized);
	[[nodiscard]] bool canAuthorizeAccountData() const;
	[[nodiscard]] bool isAccountDataAuthorized() const;
	void authorizeAccountDataForCurrentSession(bool authorized);

	[[nodiscard]] bool isContextSendingEnabled() const { return _sendMeetingContext; }
	void setContextSendingEnabled(bool enabled);
	[[nodiscard]] AgentChatMode chatMode() const { return _chatMode; }
	void setChatMode(AgentChatMode mode);
	[[nodiscard]] AgentPermissionMode permissionMode() const { return _permissionMode; }
	void setPermissionMode(AgentPermissionMode mode);
	[[nodiscard]] const QStringList &cachedModels() const;
	[[nodiscard]] const QStringList &cachedSpeechModels() const;
	[[nodiscard]] const QHash<QString, AgentModelCapabilities> &cachedModelCapabilities() const;
	[[nodiscard]] QStringList cachedExternalSpeechModelsForUrl(const QString &sttBaseUrl) const;
	[[nodiscard]] QHash<QString, AgentModelCapabilities> cachedExternalSpeechCapabilitiesForUrl(
		const QString &sttBaseUrl) const;
	[[nodiscard]] QString resolvedSpeechModel() const;
	[[nodiscard]] static bool isSameAgentOrigin(const QString &baseUrlA, const QString &baseUrlB);
	[[nodiscard]] static bool isSameSpeechOrigin(const QString &urlA, const QString &urlB);
	[[nodiscard]] static QString canonicalSpeechEndpointKey(const QString &baseUrl);
	[[nodiscard]] static QStringList suggestedSpeechModelsForEndpoint(
		const QString &sttBaseUrl,
		const QString &chatBaseUrl,
		const QStringList &chatCachedSpeechModels,
		const QStringList &externalCachedSpeechModels = {},
		AgentSpeechProtocolMode protocolMode = AgentSpeechProtocolMode::Auto);
	[[nodiscard]] static QString resolveDefaultSpeechModelForEndpoint(
		const QString &sttBaseUrl,
		const QString &chatBaseUrl,
		const QStringList &chatCachedSpeechModels,
		const QHash<QString, AgentModelCapabilities> &modelCaps = {},
		const QStringList &externalCachedSpeechModels = {},
		const QHash<QString, AgentModelCapabilities> &externalModelCaps = {},
		AgentSpeechProtocolMode protocolMode = AgentSpeechProtocolMode::Auto);
	bool switchModel(const QString &modelId);

	[[nodiscard]] AgentSpeechSourceMode speechSourceMode() const { return _speechSourceMode; }
	void setSpeechSourceMode(AgentSpeechSourceMode mode);
	[[nodiscard]] const AgentSpeechProfile &speechProfile() const { return _speechProfile; }
	void setSpeechProfile(const AgentSpeechProfile &profile);
	[[nodiscard]] const QVector<AgentSpeechProfile> &speechProfiles() const { return _speechProfiles; }
	[[nodiscard]] QString activeSpeechProfileId() const { return _speechProfile.id; }
	[[nodiscard]] std::optional<AgentSpeechProfile> findSpeechProfile(const QString &profileId) const;
	QString createSpeechProfile(
		const QString &displayName = QString(),
		const AgentSpeechProfile *templateProfile = nullptr);
	bool switchSpeechProfile(const QString &profileId);
	bool deleteSpeechProfile(const QString &profileId);
	[[nodiscard]] AgentSpeechProtocolMode followChatSpeechProtocol() const { return _followChatSpeechProtocol; }
	[[nodiscard]] QString followChatSpeechModel() const { return _followChatSpeechModel; }

	[[nodiscard]] QString dictationSttBaseUrl() const;
	void setDictationSttBaseUrl(const QString &baseUrl);
	[[nodiscard]] AgentSpeechProtocolMode dictationSpeechProtocol() const;
	void setDictationSpeechProtocol(AgentSpeechProtocolMode mode);
	[[nodiscard]] AgentSpeechProtocolMode effectiveDictationSpeechProtocol() const;
	[[nodiscard]] QString dictationSttModel() const;
	void setDictationSttModel(const QString &model);
	[[nodiscard]] QString dictationLanguage() const { return _dictationLanguage; }
	void setDictationLanguage(const QString &language);
	[[nodiscard]] QString dictationPrompt() const { return _dictationPrompt; }
	void setDictationPrompt(const QString &prompt);
	[[nodiscard]] int dictationSpeechTimeoutMs() const { return _dictationSpeechTimeoutMs; }
	void setDictationSpeechTimeoutMs(int timeoutMs);
	[[nodiscard]] int dictationVadThresholdDb() const { return _dictationVadThresholdDb; }
	void setDictationVadThresholdDb(int thresholdDb);
	[[nodiscard]] int dictationVadSilenceCommitMs() const { return _dictationVadSilenceCommitMs; }
	void setDictationVadSilenceCommitMs(int silenceMs);
	[[nodiscard]] QString dictationDeviceId() const { return _dictationDeviceId; }
	void setDictationDeviceId(const QString &deviceId);
	[[nodiscard]] QString dictationSttResourceId() const;
	void setDictationSttResourceId(const QString &resourceId);
	[[nodiscard]] QString dictationSttWorkspace() const;
	void setDictationSttWorkspace(const QString &workspace);
	[[nodiscard]] bool hasDictationApiKey() const;
	[[nodiscard]] bool isDictationApiKeyPersisted() const;
	[[nodiscard]] bool hasDictationAppKey() const;
	[[nodiscard]] bool isDictationAppKeyPersisted() const;
	[[nodiscard]] AgentKeyEndpointMismatch chatKeyEndpointCompatibility(
		const QString &baseUrlOverride = QString(),
		const QString &draftApiKey = QString());
	[[nodiscard]] AgentKeyEndpointMismatch speechKeyEndpointCompatibility(
		const QString &sttBaseUrlOverride = QString(),
		const QString &chatBaseUrlOverride = QString(),
		const QString &draftSttApiKey = QString());
	AgentSecretStore::Status saveDictationApiKey(const QString &apiKey);
	AgentSecretStore::Status clearDictationApiKey();
	AgentSecretStore::Status saveDictationAppKey(const QString &appKey);
	AgentSecretStore::Status clearDictationAppKey();
	[[nodiscard]] QString loadApiKeyForSpeech(QString *outError = nullptr);
	[[nodiscard]] QString loadAppKeyForSpeech(QString *outError = nullptr);
	[[nodiscard]] StreamingAsrConfig buildStreamingAsrConfig(QString *outError = nullptr);
	[[nodiscard]] QString loadApiKeyForChat(QString *outError = nullptr);
	[[nodiscard]] AgentMeetingContext buildCurrentMeetingContext() const;
	[[nodiscard]] QString buildExplicitContextBlock(const QVector<AgentContextChip> &chips) const;

	[[nodiscard]] const QVector<AgentChatMessage> &messages() const;
	[[nodiscard]] QString activeSessionId() const;
	[[nodiscard]] QVector<AgentChatSessionSummary> sessionSummaries() const;
	QString createNewSession();
	bool switchSession(const QString &sessionId);
	bool deleteSession(const QString &sessionId);
	bool renameSession(const QString &sessionId, const QString &newTitle);
	bool clearAllSavedSessions();
	enum class HistoryError { None, Save, Remove };
	HistoryError historyError() const;
	void retryHistoryStorage();
	[[nodiscard]] QString exportSessionMarkdown(const QString &sessionId = QString()) const;

	[[nodiscard]] const QVector<AgentPendingToolAction> &pendingActions() const;
	[[nodiscard]] const MeetingToolRegistry &toolRegistry() const { return _toolRegistry; }
	[[nodiscard]] bool isStreaming() const { return _chatRequest.active(); }
	[[nodiscard]] bool isProbing() const;
	[[nodiscard]] bool isSpeechProbing() const {
		return _speechProbePending || _speechProbeHandle != nullptr || _speechProbeStreamSession != nullptr;
	}
	[[nodiscard]] bool isFetchingModels() const;
	[[nodiscard]] bool isFetchingSpeechModels() const;
	[[nodiscard]] bool canRetryLastTurn() const;

	void sendUserMessage(
		const QString &text,
		const QVector<AgentImageAttachment> &images = {},
		const QVector<AgentContextChip> &contextChips = {});
	// Returns the committed user message ID. A later transport failure does not
	// undo the submission. Images on an edit are additions to that message.
	[[nodiscard]] QString submitUserMessage(
		const QString &text,
		const QVector<AgentImageAttachment> &images,
		const QVector<AgentContextChip> &contextChips,
		const QString &editingUserId = {});
	[[nodiscard]] bool validateAndRecordFollowupClick(const AgentFollowupSuggestion &suggestion);
	bool sendFollowupMessage(const AgentFollowupSuggestion &suggestion);
	bool retryLastTurn();
	bool regenerateFromAssistantMessage(const QString &assistantMessageId);
	bool editAndResendUserMessage(
		const QString &userMessageId,
		const QString &newText,
		const QVector<AgentContextChip> *overrideChips = nullptr);
	void stopActiveRequest();
	void clearHistory();

	bool approvePendingAction(const QString &actionId);
	bool rejectPendingAction(const QString &actionId);
	void recordMeetingChatMessage(const QString &senderName, const QString &message, bool isLocal = false);
	void recordMeetingTranscript(const AgentMeetingTranscriptEntry &entry);
	[[nodiscard]] const QVector<AgentMeetingTranscriptEntry> &recentTranscripts() const;
	void updateTelemetrySnapshot(const QVariantMap &snapshot);

	void setSpeechTransport(std::unique_ptr<IAgentSpeechTransport> transport);
	void setSpeechStreamFactory(StreamingAsrFactory factory);
	void testConnection(const AgentProfile &draftProfile, const QString &draftApiKey = QString());
	void cancelProbe();
	void testSpeechConnection(const AgentSpeechProbeConfig &config);
	void cancelSpeechProbe();
	void fetchModels(const AgentProfile &draftProfile, const QString &draftApiKey = QString());
	void fetchSpeechModels(
		const QString &sttBaseUrl,
		const QString &draftSttApiKey = QString(),
		const QString &chatBaseUrl = QString());
	[[nodiscard]] AgentModelCapabilities resolveModelCapabilities(const QString &modelId) const;
	[[nodiscard]] AgentModelCapabilities resolveSpeechModelCapabilities(const QString &modelId) const;
	[[nodiscard]] int lastFilteredNonChatModelCount() const;

	[[nodiscard]] SessionGenerationToken currentGenerationToken() const;
	[[nodiscard]] bool isGenerationCurrent(const SessionGenerationToken &token) const;
	[[nodiscard]] bool isGenerationCurrentForScope(
		const SessionGenerationToken &token,
		AgentToolScope scope) const;

signals:
	void profileChanged();
	void profilesChanged();
	void speechProfilesChanged();
	void messageAdded(const OpenMeeting::AgentChatMessage &message);
	void messageUpdated(const OpenMeeting::AgentChatMessage &message);
	void messageRemoved(const QString &messageId);
	void historyCleared();
	void streamingStateChanged(bool streaming);
	void requestFailed(const QString &safeError);
	void probeFinished(bool success, const QString &message);
	void speechProbeFinished(bool success, const QString &message);
	void modelsFetched(bool success, const QStringList &models, const QString &safeError);
	void speechModelsFetched(bool success, const QStringList &speechModels, const QString &safeError);
	void contextStateChanged();
	void chatModeChanged(OpenMeeting::AgentChatMode mode);
	void permissionModeChanged(OpenMeeting::AgentPermissionMode mode);
	void sessionsChanged();
	void historyStorageChanged();
	void pendingActionAdded(const OpenMeeting::AgentPendingToolAction &action);
	void pendingActionUpdated(const OpenMeeting::AgentPendingToolAction &action);

private:
	using ChatBinding = detail::AgentToolDispatch::ChatBinding;
	uint64_t _chatRevision = 0;
	bool invalidateChatBinding();

	void loadProfileFromSettings();
	void saveProfileToSettings() const;
	void saveSpeechProfilesToSettings() const;
	[[nodiscard]] bool resetProfileRequests(const QString &previousBaseUrl,
		bool connectionChanged = true, bool modelsChanged = true, bool speechSharedConfigChanged = true);
	[[nodiscard]] bool resetExternalSpeechModelCacheIfNeeded(const QString &nextSttBaseUrl);
	[[nodiscard]] QString resolveDraftApiKey(const AgentProfile &draftProfile, const QString &draftApiKey);
	void promoteFollowChatToCustomIfNeeded();
	[[nodiscard]] QString dictationSecretId() const;
	[[nodiscard]] QString dictationAppKeySecretId() const;
	AgentSecretStore::Status migrateSecretStoragePolicy(
		const QString &previousId,
		const QString &nextId,
		KeyStoragePolicy previousPolicy,
		KeyStoragePolicy nextPolicy);
	[[nodiscard]] AgentToolViewContext buildToolViewContext(bool includeMeeting = true) const;
	void dispatchChatRequest(const SessionGenerationToken &token, ChatBinding binding, int toolRound);
	void handleCompletedToolCalls(
		const SessionGenerationToken &token,
		ChatBinding binding,
		int toolRound,
		const QVector<AgentToolCall> &toolCalls,
		bool allowCatalogPrefetch = true);
	void resolvePendingActionInRound(
		const QString &actionId,
		bool approved,
		bool succeeded,
		bool isMeetingTransitionSuccess,
		const QString &localSummaryMessage);
	void expireAllPendingActions(const QString &reason, bool meetingScopedOnly = false);
	void expireActionsByIds(const QStringList &actionIds, const QString &reason);
	struct ToolActionChange {
		AgentPendingToolAction action;
		QString toolId;
		QString hostId;
	};
	[[nodiscard]] bool acceptsActionReceipt(const AgentPendingToolAction &action) const;
	[[nodiscard]] QStringList pendingActionIds(bool meetingScopedOnly = false) const;
	[[nodiscard]] QVector<ToolActionChange> commitExpiredActions(
		const QStringList &ids, const QString &reason, bool revoked = false);
	void publishToolActionChanges(const QVector<ToolActionChange> &changes);
	[[nodiscard]] static bool isCrossDomainAccountScope(AgentToolScope scope);
	void revokeAccountDataAuthorization(const QString &expireReason = QString());
	void onCatalogWriteStateChanged();
	bool finalizeCatalogAction(const QString &actionId);
	bool finalizeActionOutcome(const QString &actionId, const ToolExecutionOutcome &outcome);
	void projectToolAction(AgentPendingToolAction action, const QString &statusJson,
		AgentResponsePart::ToolState state, const QString &pastTenseMessage,
		QVector<ToolActionChange> *batch = nullptr);
	[[nodiscard]] cohavora::agent_core::MeetingToolFilter buildFollowupToolFilter() const;
	void publishFollowupChanges(const QStringList &changed);
	void flushPendingDeltas();
	void cancelActiveRequestWithReason(AgentChatMessage::Status terminalStatus, const QString &reason);
	void replaceMeeting(MeetingCoordinator *coordinator, bool ended);
	void onAuthSessionChanged();
	void loadAccountSessionsFromDisk();
	[[nodiscard]] bool prepareSessionChange(const QString &reason, bool revokeAccess);
	bool commitActiveSession(AgentChatMode previousMode, bool clearStored = false);
	void saveSessionMetadata();
	void historyPolicyChanged(bool previousPersist);
	[[nodiscard]] bool validateE2eeForAttachments(
		const QVector<AgentImageAttachment> &images,
		const QVector<AgentContextChip> &chips);
	QString appendUserMessage(const QString &text,
		const QVector<AgentImageAttachment> &images,
		const QVector<AgentContextChip> &contextChips);
	bool restartFromUserIndex(
		int userIndex,
		const QString *editedText,
		const QVector<AgentContextChip> *editedChips,
		const QVector<AgentImageAttachment> *editedImages = nullptr,
		QString *committedId = nullptr);
	int indexOfMessage(const QString &id) const;
	int indexOfPendingAction(const QString &actionId) const;

	SessionManager &_sessionManager;
	std::unique_ptr<QSettings> _settings;
	AgentSecretStore _secretStore;
	std::unique_ptr<IAgentTransport> _transport;
	std::unique_ptr<IAgentSpeechTransport> _speechTransport;

	AgentProfile _profile;
	QVector<AgentProfile> _profiles;
	AgentSecretStore::Status _lastSecretStatus = AgentSecretStore::Status::Empty;
	AgentChatMode _chatMode = AgentChatMode::Agent;
	QVector<AgentChatMessage> _messages;
	std::unique_ptr<detail::AgentChatSessions> _sessions;
	std::unique_ptr<detail::AgentHistoryPersistence> _history;
	std::unique_ptr<detail::AgentMeetingContextOwner> _meetingContext;
	QPointer<MeetingCatalogController> _catalog;
	QVector<QMetaObject::Connection> _catalogConnections;
	QPointer<ContactCatalogController> _contacts;
	QPointer<PresenceWatchController> _presence;
	QPointer<CallInviteController> _callInvite;
	QVector<QMetaObject::Connection> _contactConnections;
	AgentHostSettingsBridge _hostSettings;

	bool _sendMeetingContext = false;
	AgentPermissionMode _permissionMode = AgentPermissionMode::Manual;
	bool _accountDataAuthorized = false;
	QString _accountDataAuthorizedSessionId;
	QString _accountDataAuthorizedOrigin;
	uint64_t _accountDataAuthorizedAuthGen = 0;
	uint64_t _accountDataAuthNonce = 0;

	QVector<AgentPendingToolAction> _pendingActions;
	MeetingToolRegistry _toolRegistry;
	detail::AgentChatRequestOwner _chatRequest{this};
	detail::AgentToolDispatch _toolDispatch;
	std::unique_ptr<detail::AgentEndpointRequests> _endpoints;
	QPointer<AgentSpeechRequestHandle> _speechProbeHandle;
	std::unique_ptr<IStreamingAsrSession> _speechProbeStreamSession;
	QTimer _speechProbeTimer;
	StreamingAsrFactory _speechStreamFactory;
	uint64_t _speechProbeNonce = 0;
	bool _speechProbePending = false;
	AgentSpeechSourceMode _speechSourceMode = AgentSpeechSourceMode::FollowChat;
	AgentSpeechProtocolMode _followChatSpeechProtocol = AgentSpeechProtocolMode::Auto;
	QString _followChatSpeechModel;
	QVector<AgentSpeechProfile> _speechProfiles;
	AgentSpeechProfile _speechProfile;
	QString _dictationLanguage;
	QString _dictationPrompt;
	int _dictationSpeechTimeoutMs = 0;
	int _dictationVadThresholdDb = -42;
	int _dictationVadSilenceCommitMs = 600;
	QString _dictationDeviceId;
	std::unique_ptr<detail::AgentResponseStream> _responseStream;
	QTimer _deltaFlushTimer;

	uint64_t _conversationNonce = 0;
	std::unique_ptr<detail::AgentFollowupSession> _followups;
};

} // namespace OpenMeeting
