// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/agent/agent_coordinator.h"

#include "src/core/local_archive_cipher.h"

#include "src/agent/agent_speech_probe_audio.h"
#include "src/agent/detail/agent_speech_catalog.h"
#include "src/agent/detail/agent_action_receipt.h"
#include "src/agent/detail/agent_chat_sessions.h"
#include "src/agent/detail/agent_endpoint_requests.h"
#include "src/agent/detail/agent_followup_session.h"
#include "src/agent/detail/agent_history_persistence.h"
#include "src/agent/detail/agent_meeting_context_owner.h"
#include "src/agent/detail/agent_request_history.h"
#include "src/agent/detail/agent_response_stream.h"
#include "src/agent/detail/agent_speech_probe.h"
#include "src/agent/detail/agent_translation_target.h"
#include "src/agent/openai_compatible_transport.h"
#include "src/core/call_invite_controller.h"
#include "src/core/contact_catalog_controller.h"
#include "src/core/meeting_catalog_controller.h"
#include "src/core/meeting_coordinator.h"
#include "src/core/presence_watch_controller.h"
#include "src/net/session_manager.h"

#include <QtCore/QDateTime>
#include <QtCore/QDebug>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLocale>
#include <QtCore/QUuid>

#include <algorithm>
#include <vector>

namespace OpenMeeting {
namespace {

constexpr auto kProfilesRootPrefix = "agent/profiles/";
constexpr auto kProfilesIdsKey = "agent/profiles/ids";
constexpr auto kProfilesActiveIdKey = "agent/profiles/activeId";
constexpr auto kSpeechSourceModeKey = "agent/speech/sourceMode";
constexpr auto kSpeechFollowProtocolKey = "agent/speech/followChatProtocol";
constexpr auto kSpeechFollowModelKey = "agent/speech/followChatModel";
constexpr auto kSpeechProfilesRootPrefix = "agent/speech/profiles/";
constexpr auto kSpeechProfilesIdsKey = "agent/speech/profiles/ids";
constexpr auto kSpeechProfilesActiveIdKey = "agent/speech/profiles/activeId";
constexpr auto kDefaultSpeechResourceId = "volc.seedasr.sauc.duration";
constexpr int kDeltaCoalesceIntervalMs = 40;
constexpr int kMaxToolRounds = detail::AgentToolDispatch::maxRounds;

std::unique_ptr<QSettings> makeDefaultAgentSettings() {
	auto settings = std::make_unique<QSettings>();
	settings->setFallbacksEnabled(false);
	return settings;
}

KeyStoragePolicy policyFromInt(int raw) {
	return raw == static_cast<int>(KeyStoragePolicy::MemoryOnly)
		? KeyStoragePolicy::MemoryOnly
		: KeyStoragePolicy::EncryptedStore;
}

AgentProtocolDialect dialectFromInt(int raw) {
	return agentProtocolDialectFromInt(raw);
}

QString defaultSystemPrompt() {
	return QStringLiteral(
		"You are Cohavora Copilot, a concise and helpful meeting assistant. "
		"Answer accurately, stay structured, and do not invent meeting details you were not given.");
}

QString normalizeConcreteResponseLanguage(const QString &raw) {
	QString clean = raw.trimmed().toLower();
	clean.replace(QLatin1Char('-'), QLatin1Char('_'));
	if (clean == QStringLiteral("zh_tw") || clean == QStringLiteral("zh_hant") ||
		clean == QStringLiteral("zh_hk") || clean == QStringLiteral("zh_mo") ||
		clean.startsWith(QStringLiteral("zh_hant_"))) {
		return QStringLiteral("zh_TW");
	}
	if (clean.startsWith(QStringLiteral("zh"))) return QStringLiteral("zh_CN");
	if (clean.startsWith(QStringLiteral("en"))) return QStringLiteral("en_US");
	if (clean.startsWith(QStringLiteral("ja"))) return QStringLiteral("ja_JP");
	if (clean.startsWith(QStringLiteral("de"))) return QStringLiteral("de_DE");
	if (clean.startsWith(QStringLiteral("es"))) return QStringLiteral("es_ES");
	if (clean.startsWith(QStringLiteral("fr"))) return QStringLiteral("fr_FR");
	if (clean.startsWith(QStringLiteral("it"))) return QStringLiteral("it_IT");
	if (clean.startsWith(QStringLiteral("ko"))) return QStringLiteral("ko_KR");
	if (clean.startsWith(QStringLiteral("pt"))) return QStringLiteral("pt_BR");
	if (clean.startsWith(QStringLiteral("ru"))) return QStringLiteral("ru_RU");
	if (clean.startsWith(QStringLiteral("tr"))) return QStringLiteral("tr_TR");
	if (clean.startsWith(QStringLiteral("pl"))) return QStringLiteral("pl_PL");
	if (clean.startsWith(QStringLiteral("cs"))) return QStringLiteral("cs_CZ");
	if (clean.startsWith(QStringLiteral("ar"))) return QStringLiteral("ar_SA");
	if (clean.startsWith(QStringLiteral("vi"))) return QStringLiteral("vi_VN");
	if (clean.startsWith(QStringLiteral("id")) || clean.startsWith(QStringLiteral("in"))) return QStringLiteral("id_ID");
	return {};
}

QString resolveEffectiveResponseLanguage(const AgentHostSettingsBridge &hostSettings) {
	if (hostSettings.getEffectiveLanguage) {
		const QString lang = normalizeConcreteResponseLanguage(hostSettings.getEffectiveLanguage());
		if (!lang.isEmpty()) {
			return lang;
		}
	}
	if (hostSettings.getLanguage) {
		const QString lang = normalizeConcreteResponseLanguage(hostSettings.getLanguage());
		if (!lang.isEmpty()) {
			return lang;
		}
	}
	if (auto *app = QCoreApplication::instance();
		app && app->property("meetingUiTranslationInstalled").toBool()) {
		const QString active = normalizeConcreteResponseLanguage(QLocale().name());
		return active.isEmpty() ? QStringLiteral("en_US") : active;
	}
	const QLocale systemLocale = QLocale::system();
	const QStringList uiLanguages = systemLocale.uiLanguages();
	const QString primary = uiLanguages.isEmpty() ? systemLocale.name() : uiLanguages.front();
	const QString resolved = normalizeConcreteResponseLanguage(primary);
	return resolved.isEmpty() ? QStringLiteral("en_US") : resolved;
}

QString profileSettingsPrefix(const QString &profileId) {
	return QLatin1String(kProfilesRootPrefix) + profileId + QLatin1Char('/');
}

AgentProfile normalizeProfileValues(AgentProfile prof, const QString &fallbackId) {
	prof.id = prof.id.trimmed();
	if (prof.id.isEmpty()) {
		prof.id = fallbackId.trimmed().isEmpty() ? QStringLiteral("default") : fallbackId.trimmed();
	}
	prof.baseUrl = prof.baseUrl.trimmed();
	prof.model = prof.model.trimmed();
	prof.temperature = qBound(0.0, prof.temperature, 2.0);
	prof.maxContextMessages = qBound(2, prof.maxContextMessages, 64);
	prof.connectTimeoutMs = qBound(2000, prof.connectTimeoutMs, 60000);
	prof.idleTimeoutMs = qBound(3000, prof.idleTimeoutMs, 180000);
	return prof;
}

AgentProfile loadSingleProfileFromPrefix(
		const QSettings &settings,
		const QString &prefix,
		const QString &fallbackId) {
	AgentProfile prof;
	prof.id = settings.value(prefix + QStringLiteral("id"), fallbackId).toString().trimmed();
	if (prof.id.isEmpty()) {
		prof.id = fallbackId;
	}
	prof.name = settings.value(prefix + QStringLiteral("name"),
		QStringLiteral("Custom Agent")).toString();
	prof.protocol = dialectFromInt(
		settings.value(prefix + QStringLiteral("protocol"),
			static_cast<int>(AgentProtocolDialect::OpenAiChatCompletionsSse)).toInt());
	prof.baseUrl = settings.value(prefix + QStringLiteral("baseUrl")).toString().trimmed();
	prof.model = settings.value(prefix + QStringLiteral("model")).toString().trimmed();
	prof.systemPrompt = settings.value(prefix + QStringLiteral("systemPrompt"),
		defaultSystemPrompt()).toString();
	prof.temperature = qBound(0.0,
		settings.value(prefix + QStringLiteral("temperature"), 0.7).toDouble(),
		2.0);
	prof.maxContextMessages = qBound(2,
		settings.value(prefix + QStringLiteral("maxContextMessages"), 16).toInt(),
		64);
	prof.connectTimeoutMs = qBound(2000,
		settings.value(prefix + QStringLiteral("connectTimeoutMs"), 10000).toInt(),
		60000);
	prof.idleTimeoutMs = qBound(3000,
		settings.value(prefix + QStringLiteral("idleTimeoutMs"), 30000).toInt(),
		180000);
	// Default strictly to EncryptedStore per security/UX policy.
	prof.keyStorage = policyFromInt(
		settings.value(prefix + QStringLiteral("keyStorage"),
			static_cast<int>(KeyStoragePolicy::EncryptedStore)).toInt());
	prof.sendMeetingContextByDefault = settings.value(
		prefix + QStringLiteral("sendMeetingContextByDefault"), false).toBool();
	prof.persistChatHistory = settings.value(
		prefix + QStringLiteral("persistChatHistory"), true).toBool();
	prof.enableSemanticFollowups = settings.value(
		prefix + QStringLiteral("enableSemanticFollowups"), true).toBool();
	prof.reasoningEffort = reasoningEffortFromInt(
		settings.value(prefix + QStringLiteral("reasoningEffort"),
			static_cast<int>(AgentReasoningEffort::Default)).toInt());

	const QByteArray headersRaw = settings.value(
		prefix + QStringLiteral("customHeadersJson")).toByteArray();
	if (!headersRaw.isEmpty()) {
		const auto doc = QJsonDocument::fromJson(headersRaw);
		if (doc.isObject()) {
			const auto obj = doc.object();
			for (auto it = obj.begin(); it != obj.end(); ++it) {
				if (isValidCustomHeaderName(it.key()) && isValidCustomHeaderValue(it.value().toString())) {
					prof.customHeaders.insert(it.key().trimmed(), it.value().toString());
				}
			}
		}
	}
	return prof;
}

void saveSingleProfileToPrefix(QSettings &settings, const QString &prefix, const AgentProfile &prof) {
	settings.setValue(prefix + QStringLiteral("id"), prof.id);
	settings.setValue(prefix + QStringLiteral("name"), prof.name);
	settings.setValue(prefix + QStringLiteral("protocol"),
		static_cast<int>(prof.protocol));
	settings.setValue(prefix + QStringLiteral("baseUrl"), prof.baseUrl.trimmed());
	settings.setValue(prefix + QStringLiteral("model"), prof.model.trimmed());
	settings.setValue(prefix + QStringLiteral("systemPrompt"), prof.systemPrompt);
	settings.setValue(prefix + QStringLiteral("temperature"), prof.temperature);
	settings.setValue(prefix + QStringLiteral("maxContextMessages"), prof.maxContextMessages);
	settings.setValue(prefix + QStringLiteral("connectTimeoutMs"), prof.connectTimeoutMs);
	settings.setValue(prefix + QStringLiteral("idleTimeoutMs"), prof.idleTimeoutMs);
	settings.setValue(prefix + QStringLiteral("keyStorage"),
		static_cast<int>(prof.keyStorage));
	settings.setValue(prefix + QStringLiteral("sendMeetingContextByDefault"),
		prof.sendMeetingContextByDefault);
	settings.setValue(prefix + QStringLiteral("persistChatHistory"),
		prof.persistChatHistory);
	settings.setValue(prefix + QStringLiteral("enableSemanticFollowups"),
		prof.enableSemanticFollowups);
	settings.setValue(prefix + QStringLiteral("reasoningEffort"),
		static_cast<int>(prof.reasoningEffort));

	QJsonObject headersObj;
	for (auto it = prof.customHeaders.cbegin(); it != prof.customHeaders.cend(); ++it) {
		if (isValidCustomHeaderName(it.key()) && isValidCustomHeaderValue(it.value())) {
			headersObj.insert(it.key().trimmed(), it.value());
		}
	}
	if (headersObj.isEmpty()) {
		settings.remove(prefix + QStringLiteral("customHeadersJson"));
	} else {
		settings.setValue(prefix + QStringLiteral("customHeadersJson"),
			QString::fromUtf8(QJsonDocument(headersObj).toJson(QJsonDocument::Compact)));
	}
}

QString speechProfileSettingsPrefix(const QString &profileId) {
	return QLatin1String(kSpeechProfilesRootPrefix) + profileId + QLatin1Char('/');
}

AgentSpeechProfile normalizeSpeechProfileValues(AgentSpeechProfile prof, const QString &fallbackId) {
	prof.id = prof.id.trimmed();
	if (prof.id.isEmpty()) {
		prof.id = fallbackId.trimmed().isEmpty() ? QStringLiteral("default_stt") : fallbackId.trimmed();
	}
	prof.name = prof.name.trimmed();
	if (prof.name.isEmpty()) {
		prof.name = QCoreApplication::translate("MeetingUI", "Default Speech");
	}
	prof.baseUrl = prof.baseUrl.trimmed();
	prof.model = prof.model.trimmed();
	prof.resourceId = prof.resourceId.trimmed();
	if (prof.resourceId.isEmpty()) {
		prof.resourceId = QLatin1String(kDefaultSpeechResourceId);
	}
	prof.workspaceId = prof.workspaceId.trimmed();
	return prof;
}

AgentSpeechProfile loadSingleSpeechProfileFromPrefix(
		const QSettings &settings,
		const QString &prefix,
		const QString &fallbackId) {
	AgentSpeechProfile prof;
	prof.id = settings.value(prefix + QStringLiteral("id"), fallbackId).toString().trimmed();
	if (prof.id.isEmpty()) {
		prof.id = fallbackId;
	}
	prof.name = settings.value(prefix + QStringLiteral("name"), QStringLiteral("Default Speech")).toString().trimmed();
	prof.protocol = agentSpeechProtocolModeFromInt(
		settings.value(prefix + QStringLiteral("protocol"),
			static_cast<int>(AgentSpeechProtocolMode::Auto)).toInt());
	prof.baseUrl = settings.value(prefix + QStringLiteral("baseUrl")).toString().trimmed();
	prof.model = settings.value(prefix + QStringLiteral("model")).toString().trimmed();
	prof.resourceId = settings.value(
		prefix + QStringLiteral("resourceId"),
		QLatin1String(kDefaultSpeechResourceId)).toString().trimmed();
	if (prof.resourceId.isEmpty()) {
		prof.resourceId = QLatin1String(kDefaultSpeechResourceId);
	}
	prof.workspaceId = settings.value(prefix + QStringLiteral("workspaceId")).toString().trimmed();
	return normalizeSpeechProfileValues(prof, fallbackId);
}

void saveSingleSpeechProfileToPrefix(QSettings &settings, const QString &prefix, const AgentSpeechProfile &prof) {
	settings.setValue(prefix + QStringLiteral("id"), prof.id);
	settings.setValue(prefix + QStringLiteral("name"), prof.name);
	settings.setValue(prefix + QStringLiteral("protocol"), static_cast<int>(prof.protocol));
	settings.setValue(prefix + QStringLiteral("baseUrl"), prof.baseUrl.trimmed());
	settings.setValue(prefix + QStringLiteral("model"), prof.model.trimmed());
	settings.setValue(prefix + QStringLiteral("resourceId"),
		prof.resourceId.trimmed().isEmpty() ? QLatin1String(kDefaultSpeechResourceId) : prof.resourceId.trimmed());
	settings.setValue(prefix + QStringLiteral("workspaceId"), prof.workspaceId.trimmed());
}

QString extractToolResultSummary(const QString &jsonText, int maxLen = 120) {
	const QString trimmed = jsonText.trimmed();
	if (trimmed.isEmpty()) {
		return {};
	}
	const QJsonDocument doc = QJsonDocument::fromJson(trimmed.toUtf8());
	if (doc.isObject()) {
		QJsonObject obj = doc.object();
		for (const char *key : { "summary", "message", "error" }) {
			const QString val = obj.value(QLatin1String(key)).toString().trimmed();
			if (!val.isEmpty()) {
				return (val.size() > maxLen) ? (val.left(maxLen - 3) + QStringLiteral("...")) : val;
			}
		}
		if (obj.contains(QStringLiteral("count"))) {
			return QStringLiteral("count: %1").arg(obj.value(QStringLiteral("count")).toInt());
		}
		obj.remove(QStringLiteral("ok"));
		if (!obj.isEmpty()) {
			const QString compact = QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
			return (compact.size() > maxLen) ? (compact.left(maxLen - 3) + QStringLiteral("...")) : compact;
		}
	}
	return (trimmed.size() > maxLen) ? (trimmed.left(maxLen - 3) + QStringLiteral("...")) : trimmed;
}

using speech_catalog::isStandardDashScopeHost;

// A transport may synchronously dispose of the coordinator from cancel/abort.
[[nodiscard]] bool cancelSpeechProbeBeforeChange(AgentCoordinator *coordinator) {
	const QPointer<AgentCoordinator> self(coordinator);
	coordinator->cancelSpeechProbe();
	return !self.isNull();
}

QByteArray buildSpeechProbeWav() {
	// Decode the embedded ~1.08 s spoken speech clip ("nihao ceshi", spoken Chinese test phrase) to 16 kHz mono 16-bit PCM WAV.
	// Real spoken speech satisfies server-side neural VAD and ASR validators (e.g. Qwen-ASR /
	// DashScope) that reject digital silence or synthetic tones with HTTP 400.
	const std::vector<int16_t> pcm16k = detail::decodeSpeechProbePcm16k();
	return DictationVadSegmenter::encodePcm16ToWav(pcm16k.data(), pcm16k.size(), 16000, 1);
}

} // namespace

AgentCoordinator::AgentCoordinator(
		SessionManager &sessionManager,
		std::unique_ptr<QSettings> settings,
		std::unique_ptr<IAgentTransport> transport,
		QObject *parent)
	: QObject(parent)
	, _sessionManager(sessionManager)
	, _settings(settings ? std::move(settings) : makeDefaultAgentSettings())
	, _secretStore(*_settings)
	, _transport(transport ? std::move(transport) : std::make_unique<OpenAiCompatibleTransport>())
	, _sessions(std::make_unique<detail::AgentChatSessions>(_messages, _chatMode))
	, _history(std::make_unique<detail::AgentHistoryPersistence>(*_settings, _profile,
		[this] { return _sessions->snapshot(); },
		[this] { emit historyStorageChanged(); }))
	, _meetingContext(std::make_unique<detail::AgentMeetingContextOwner>())
	, _endpoints(std::make_unique<detail::AgentEndpointRequests>(this, sessionManager, *_transport))
	, _followups(std::make_unique<detail::AgentFollowupSession>(
		_sessions->activeId(), _conversationNonce, _messages, _pendingActions)) {
	_settings->setFallbacksEnabled(false);

	_deltaFlushTimer.setSingleShot(true);
	_deltaFlushTimer.setInterval(kDeltaCoalesceIntervalMs);
	connect(&_deltaFlushTimer, &QTimer::timeout, this, [this] { flushPendingDeltas(); });

	loadProfileFromSettings();
	loadAccountSessionsFromDisk();

	connect(&_sessionManager, &SessionManager::authenticationReset,
		this, &AgentCoordinator::onAuthSessionChanged);
	connect(&_sessionManager, &SessionManager::loggedIn,
		this, [this](const UserInfo &) { onAuthSessionChanged(); });
	connect(&_sessionManager, &SessionManager::sessionInvalidated,
		this, &AgentCoordinator::onAuthSessionChanged);
}

AgentCoordinator::~AgentCoordinator() {
	_deltaFlushTimer.stop();
	if (_chatRequest.active()) _history->schedule();
	_toolDispatch.reset();
	_chatRequest.cancel();
	_history->retire(false);
	_endpoints->reset();
	cancelSpeechProbe();
}

void AgentCoordinator::loadProfileFromSettings() {
	_profiles.clear();
	const QStringList storedIds = _settings->value(QLatin1String(kProfilesIdsKey)).toStringList();
	QSet<QString> seenIds;
	for (const QString &rawId : storedIds) {
		const QString cleanId = rawId.trimmed();
		if (cleanId.isEmpty() || seenIds.contains(cleanId)) {
			continue;
		}
		seenIds.insert(cleanId);
		_profiles.push_back(loadSingleProfileFromPrefix(*_settings, profileSettingsPrefix(cleanId), cleanId));
	}
	if (_profiles.isEmpty()) {
		AgentProfile defaultProfile;
		defaultProfile.id = QStringLiteral("default");
		defaultProfile.name = QStringLiteral("Custom Agent");
		defaultProfile.systemPrompt = defaultSystemPrompt();
		_profiles.push_back(std::move(defaultProfile));
	}
	const QString activeId = _settings->value(QLatin1String(kProfilesActiveIdKey)).toString().trimmed();
	_profile = _profiles.front();
	for (const auto &p : _profiles) {
		if (!activeId.isEmpty() && p.id == activeId) {
			_profile = p;
			break;
		}
	}

	_sendMeetingContext = _profile.sendMeetingContextByDefault;
	const int rawMode = _settings->value(QStringLiteral("agent/chatMode"),
		static_cast<int>(AgentChatMode::Agent)).toInt();
	_chatMode = (rawMode == static_cast<int>(AgentChatMode::Ask))
		? AgentChatMode::Ask
		: AgentChatMode::Agent;
	const int rawPerm = _settings->value(QStringLiteral("agent/permissionMode"),
		static_cast<int>(AgentPermissionMode::Manual)).toInt();
	_permissionMode = (rawPerm == static_cast<int>(AgentPermissionMode::ConfirmAll))
		? AgentPermissionMode::ConfirmAll
		: AgentPermissionMode::Manual;

	_speechProfiles.clear();
	const QStringList storedSpeechIds = _settings->value(QLatin1String(kSpeechProfilesIdsKey)).toStringList();
	QSet<QString> seenSpeechIds;
	for (const QString &rawId : storedSpeechIds) {
		const QString cleanId = rawId.trimmed();
		if (cleanId.isEmpty() || seenSpeechIds.contains(cleanId)) {
			continue;
		}
		seenSpeechIds.insert(cleanId);
		_speechProfiles.push_back(loadSingleSpeechProfileFromPrefix(
			*_settings, speechProfileSettingsPrefix(cleanId), cleanId));
	}
	if (_speechProfiles.isEmpty()) {
		AgentSpeechProfile initial;
		initial.id = QStringLiteral("default_stt");
		initial.resourceId = QLatin1String(kDefaultSpeechResourceId);
		_speechSourceMode = AgentSpeechSourceMode::FollowChat;
		initial.name = QCoreApplication::translate("MeetingUI", "Default Speech");
		initial.protocol = AgentSpeechProtocolMode::Auto;
		_followChatSpeechProtocol = AgentSpeechProtocolMode::Auto;
		_followChatSpeechModel.clear();
		initial = normalizeSpeechProfileValues(initial, QStringLiteral("default_stt"));
		_speechProfiles.push_back(initial);
		_speechProfile = initial;
	} else {
		_speechSourceMode = agentSpeechSourceModeFromInt(
			_settings->value(
				QLatin1String(kSpeechSourceModeKey),
				static_cast<int>(AgentSpeechSourceMode::FollowChat)).toInt());
		_followChatSpeechProtocol = agentSpeechProtocolModeFromInt(
			_settings->value(
				QLatin1String(kSpeechFollowProtocolKey),
				static_cast<int>(AgentSpeechProtocolMode::Auto)).toInt());
		_followChatSpeechModel = _settings->value(QLatin1String(kSpeechFollowModelKey)).toString().trimmed();
		const QString activeSpeechId = _settings->value(QLatin1String(kSpeechProfilesActiveIdKey)).toString().trimmed();
		_speechProfile = _speechProfiles.front();
		for (const auto &sp : _speechProfiles) {
			if (!activeSpeechId.isEmpty() && sp.id == activeSpeechId) {
				_speechProfile = sp;
				break;
			}
		}
	}

	_dictationLanguage = _settings->value(QStringLiteral("agent/dictationLanguage")).toString().trimmed();
	_dictationPrompt = _settings->value(QStringLiteral("agent/dictationPrompt")).toString().trimmed().left(1000);
	_dictationSpeechTimeoutMs = qBound(0, _settings->value(QStringLiteral("agent/dictationSpeechTimeoutMs"), 0).toInt(), 10000);
	_dictationVadThresholdDb = qBound(-60, _settings->value(QStringLiteral("agent/dictationVadThresholdDb"), -42).toInt(), -15);
	_dictationVadSilenceCommitMs = qBound(200, _settings->value(QStringLiteral("agent/dictationVadSilenceCommitMs"), 600).toInt(), 3000);
	_dictationDeviceId = _settings->value(QStringLiteral("agent/dictationDeviceId")).toString().trimmed();
	const auto loaded = _secretStore.loadApiKey(_profile.id, _profile.keyStorage);
	_lastSecretStatus = loaded.status;
}

void AgentCoordinator::saveProfileToSettings() const {
	QStringList ids;
	ids.reserve(_profiles.size());
	for (const auto &p : _profiles) {
		if (!p.id.trimmed().isEmpty()) {
			ids.push_back(p.id.trimmed());
			saveSingleProfileToPrefix(*_settings, profileSettingsPrefix(p.id.trimmed()), p);
		}
	}
	_settings->setValue(QLatin1String(kProfilesIdsKey), ids);
	_settings->setValue(QLatin1String(kProfilesActiveIdKey), _profile.id);
	_settings->sync();
}

void AgentCoordinator::saveSpeechProfilesToSettings() const {
	QStringList ids;
	ids.reserve(_speechProfiles.size());
	for (const auto &sp : _speechProfiles) {
		const QString cleanId = sp.id.trimmed();
		if (!cleanId.isEmpty()) {
			ids.push_back(cleanId);
			saveSingleSpeechProfileToPrefix(*_settings, speechProfileSettingsPrefix(cleanId), sp);
		}
	}
	_settings->setValue(QLatin1String(kSpeechProfilesIdsKey), ids);
	_settings->setValue(QLatin1String(kSpeechProfilesActiveIdKey), _speechProfile.id);
	_settings->setValue(QLatin1String(kSpeechSourceModeKey), static_cast<int>(_speechSourceMode));
	_settings->setValue(QLatin1String(kSpeechFollowProtocolKey), static_cast<int>(_followChatSpeechProtocol));
	_settings->setValue(QLatin1String(kSpeechFollowModelKey), _followChatSpeechModel.trimmed());
	_settings->sync();
}

bool AgentCoordinator::resetProfileRequests(const QString &previousBaseUrl,
		bool connectionChanged, bool modelsChanged, bool speechSharedConfigChanged) {
	const QPointer<AgentCoordinator> self(this);
	const QString effectiveSttUrl = dictationSttBaseUrl();
	const bool cancelSharedSpeech = speechSharedConfigChanged && (effectiveSttUrl.isEmpty() ||
		isSameSpeechOrigin(effectiveSttUrl, previousBaseUrl) ||
		isSameSpeechOrigin(effectiveSttUrl, _profile.baseUrl));
	_endpoints->resetChat(connectionChanged, modelsChanged);
	if (self && cancelSharedSpeech) cancelSpeechProbe();
	return !self.isNull();
}

void AgentCoordinator::setProfile(const AgentProfile &profile) {
	const KeyStoragePolicy previousPolicy = _profile.keyStorage;
	const bool previousPersist = _profile.persistChatHistory;
	const QString previousId = _profile.id;
	const QString previousName = _profile.name;
	const int previousCount = _profiles.size();

	const AgentProfile next = normalizeProfileValues(profile, _profile.id);

	bool foundExisting = false;
	bool replacedSingleProfile = false;
	for (int i = 0; i < _profiles.size(); ++i) {
		if (_profiles[i].id == next.id) {
			_profiles[i] = next;
			foundExisting = true;
			break;
		}
	}
	if (!foundExisting) {
		if (_profiles.size() <= 1) {
			if (_profiles.isEmpty()) {
				_profiles.push_back(next);
			} else {
				_profiles[0] = next;
			}
			replacedSingleProfile = true;
		} else {
			_profiles.push_back(next);
		}
	}

	const QString previousBaseUrl = _profile.baseUrl;
	const bool changed = (_profile != next);
	const bool connectionChanged = !_profile.hasSameConnectionConfig(next);
	const bool endpointOrProtocolChanged =
		_profile.id != next.id ||
		_profile.protocol != next.protocol ||
		_profile.baseUrl != next.baseUrl ||
		_profile.customHeaders != next.customHeaders ||
		_profile.keyStorage != next.keyStorage;
	const bool speechSharedConfigChanged =
		_profile.id != next.id ||
		_profile.baseUrl != next.baseUrl ||
		_profile.customHeaders != next.customHeaders;
	const bool listMetaChanged =
		(previousId != next.id) ||
		(previousName != next.name) ||
		(previousCount != _profiles.size());
	_profile = next;
	if (connectionChanged) {
		if (!invalidateChatBinding()) return;
	}
	_sendMeetingContext = _profile.sendMeetingContextByDefault;
	if (!previousBaseUrl.trimmed().isEmpty() && !isSameAgentOrigin(previousBaseUrl, _profile.baseUrl)) {
		const QPointer<AgentCoordinator> self(this);
		revokeAccountDataAuthorization(QCoreApplication::translate("MeetingUI", "Copilot service endpoint changed."));
		if (!self) return;
	}
	if (!resetProfileRequests(previousBaseUrl, connectionChanged, endpointOrProtocolChanged, speechSharedConfigChanged)) return;

	// If switching from EncryptedStore to MemoryOnly while a key exists, purge disk blob
	// while keeping the in-session memory secret (Chat key for the edited profile, and speech profile keys
	// when editing storage policy of the same profile or legacy single-profile rename).
	if (previousId == _profile.id || replacedSingleProfile) {
		const auto migratedStatus = migrateSecretStoragePolicy(previousId, _profile.id, previousPolicy, _profile.keyStorage);
		if (previousPolicy != _profile.keyStorage || replacedSingleProfile) {
			_lastSecretStatus = migratedStatus;
		}
		if (previousPolicy != _profile.keyStorage) {
			for (const auto &sp : _speechProfiles) {
				const QString spId = sp.id.trimmed();
				if (!spId.isEmpty()) {
					migrateSecretStoragePolicy(spId, spId, previousPolicy, _profile.keyStorage);
					const QString appId = spId + QStringLiteral("_app");
					migrateSecretStoragePolicy(appId, appId, previousPolicy, _profile.keyStorage);
				}
			}
		}
	} else {
		_lastSecretStatus = _secretStore.loadApiKey(_profile.id, _profile.keyStorage).status;
	}

	if (replacedSingleProfile && previousId != next.id && !previousId.trimmed().isEmpty()) {
		_settings->remove(QStringLiteral("agent/profiles/") + previousId.trimmed());
	}
	saveProfileToSettings();
	historyPolicyChanged(previousPersist);
	if (listMetaChanged) {
		emit profilesChanged();
	}
	if (changed) {
		emit profileChanged();
		emit contextStateChanged();
	}
}

std::optional<AgentProfile> AgentCoordinator::findProfile(const QString &profileId) const {
	const QString cleanId = profileId.trimmed();
	if (cleanId.isEmpty()) {
		return std::nullopt;
	}
	for (const auto &p : _profiles) {
		if (p.id == cleanId) {
			return p;
		}
	}
	return std::nullopt;
}

QString AgentCoordinator::createProfile(const QString &displayName, const AgentProfile *templateProfile) {
	const QString previousBaseUrl = _profile.baseUrl;
	QString newId;
	do {
		newId = QStringLiteral("profile_%1")
			.arg(QUuid::createUuid().toString(QUuid::Id128).left(8));
	} while (findProfile(newId).has_value());

	AgentProfile created = templateProfile ? *templateProfile : AgentProfile{};
	created.id = newId;
	if (!templateProfile) {
		created.systemPrompt = defaultSystemPrompt();
	}
	const QString trimmedName = displayName.trimmed();
	if (!trimmedName.isEmpty()) {
		created.name = trimmedName;
	} else {
		QSet<QString> existingNames;
		for (const auto &p : _profiles) {
			existingNames.insert(p.name.trimmed());
		}
		int n = 2;
		QString candidate;
		do {
			candidate = QCoreApplication::translate("MeetingUI", "Profile %1").arg(n++);
		} while (existingNames.contains(candidate));
		created.name = candidate;
	}
	created = normalizeProfileValues(created, newId);

	_profiles.push_back(created);
	const bool previousPersist = _profile.persistChatHistory;
	_profile = created;
	if (!invalidateChatBinding()) return {};
	historyPolicyChanged(previousPersist);
	_sendMeetingContext = _profile.sendMeetingContextByDefault;
	if (!previousBaseUrl.trimmed().isEmpty() && !isSameAgentOrigin(previousBaseUrl, _profile.baseUrl)) {
		const QPointer<AgentCoordinator> self(this);
		revokeAccountDataAuthorization(QCoreApplication::translate("MeetingUI", "Copilot service endpoint changed."));
		if (!self) return {};
	}

	if (!resetProfileRequests(previousBaseUrl)) return {};

	_lastSecretStatus = _secretStore.loadApiKey(_profile.id, _profile.keyStorage).status;
	saveProfileToSettings();
	emit profilesChanged();
	emit profileChanged();
	emit contextStateChanged();
	return newId;
}

bool AgentCoordinator::switchProfile(const QString &profileId) {
	const auto targetOpt = findProfile(profileId);
	if (!targetOpt.has_value()) {
		return false;
	}
	if (_profile.id == targetOpt->id) {
		return true;
	}

	const QString previousBaseUrl = _profile.baseUrl;
	const AgentProfile next = normalizeProfileValues(*targetOpt, targetOpt->id);
	const bool previousPersist = _profile.persistChatHistory;
	_profile = next;
	if (!invalidateChatBinding()) return false;
	historyPolicyChanged(previousPersist);
	_sendMeetingContext = _profile.sendMeetingContextByDefault;
	if (!previousBaseUrl.trimmed().isEmpty() && !isSameAgentOrigin(previousBaseUrl, _profile.baseUrl)) {
		const QPointer<AgentCoordinator> self(this);
		revokeAccountDataAuthorization(QCoreApplication::translate("MeetingUI", "Copilot service endpoint changed."));
		if (!self) return false;
	}

	if (!resetProfileRequests(previousBaseUrl)) return false;

	_lastSecretStatus = _secretStore.loadApiKey(_profile.id, _profile.keyStorage).status;
	saveProfileToSettings();
	emit profileChanged();
	emit contextStateChanged();
	return true;
}

bool AgentCoordinator::deleteProfile(const QString &profileId) {
	if (_profiles.size() <= 1) {
		return false;
	}
	const QString cleanId = profileId.trimmed();
	int idx = -1;
	for (int i = 0; i < _profiles.size(); ++i) {
		if (_profiles[i].id == cleanId) {
			idx = i;
			break;
		}
	}
	if (idx < 0) {
		return false;
	}

	const bool deletingActive = (_profile.id == cleanId);
	const QString previousBaseUrl = _profile.baseUrl;
	_secretStore.clearApiKey(cleanId);
	_settings->remove(QStringLiteral("agent/profiles/") + cleanId);
	_profiles.removeAt(idx);

	if (deletingActive) {
		const bool previousPersist = _profile.persistChatHistory;
		_profile = normalizeProfileValues(_profiles.front(), _profiles.front().id);
		if (!invalidateChatBinding()) return false;
		historyPolicyChanged(previousPersist);
		_sendMeetingContext = _profile.sendMeetingContextByDefault;
		if (!previousBaseUrl.trimmed().isEmpty() && !isSameAgentOrigin(previousBaseUrl, _profile.baseUrl)) {
			const QPointer<AgentCoordinator> self(this);
			revokeAccountDataAuthorization(QCoreApplication::translate("MeetingUI", "Copilot service endpoint changed."));
			if (!self) return false;
		}
		if (!resetProfileRequests(previousBaseUrl)) return false;
		_lastSecretStatus = _secretStore.loadApiKey(_profile.id, _profile.keyStorage).status;
	}

	saveProfileToSettings();
	emit profilesChanged();
	if (deletingActive) {
		emit profileChanged();
		emit contextStateChanged();
	}
	return true;
}

bool AgentCoordinator::isTranslationTargetConfigured(
		const QString &profileIdOverride,
		const QString &modelOverride) const {
	return detail::selectTranslationTarget(
		_profile, findProfile(profileIdOverride), modelOverride).has_value();
}

bool AgentCoordinator::resolveTranslationChatTarget(
		const QString &profileIdOverride,
		const QString &modelOverride,
		AgentProfile *outProfile,
		QString *outApiKey,
		QString *outError) {
	if (outError) {
		outError->clear();
	}
	auto target = detail::selectTranslationTarget(
		_profile, findProfile(profileIdOverride), modelOverride);
	if (!target) {
		if (outError) {
			*outError = QCoreApplication::translate(
				"MeetingUI", "Configure Copilot Base URL and Model in Settings to enable translation.");
		}
		return false;
	}
	const auto loaded = _secretStore.loadApiKey(target->id, target->keyStorage);
	if (loaded.status == AgentSecretStore::Status::Corrupted) {
		if (outError) {
			*outError = QCoreApplication::translate(
				"MeetingUI",
				"Saved API key could not be decrypted. Please re-enter it in Settings > Copilot.");
		}
		return false;
	}
	if (loaded.status == AgentSecretStore::Status::StorageUnavailable) {
		if (outError) {
			*outError = QCoreApplication::translate(
				"MeetingUI",
				"Saved API key could not be accessed (OS encrypted storage is locked or unavailable). Please unlock your keyring or re-enter it in Settings > Copilot.");
		}
		return false;
	}
	if (outProfile) {
		*outProfile = std::move(*target);
	}
	if (outApiKey) {
		*outApiKey = loaded.apiKey.trimmed();
	}
	return true;
}

bool AgentCoordinator::isConfigured() const {
	return !_profile.model.trimmed().isEmpty() &&
		evaluateAgentEndpoint(_profile.baseUrl).allowed;
}

bool AgentCoordinator::hasApiKey() const {
	return _secretStore.hasApiKey(_profile.id, _profile.keyStorage);
}

bool AgentCoordinator::isApiKeyPersisted() const {
	return _secretStore.isPersistedOnDisk(_profile.id, _profile.keyStorage);
}

AgentSecretStore::Status AgentCoordinator::saveApiKey(const QString &apiKey) {
	const QPointer<AgentCoordinator> self(this);
	cancelProbe();
	if (!self) return AgentSecretStore::Status::SaveFailed;
	const QString effectiveSttUrl = dictationSttBaseUrl();
	if (!hasDictationApiKey() &&
		(effectiveSttUrl.isEmpty() || isSameAgentOrigin(effectiveSttUrl, _profile.baseUrl))) {
		cancelSpeechProbe();
		if (!self) return AgentSecretStore::Status::SaveFailed;
	}
	_lastSecretStatus = _secretStore.saveApiKey(_profile.id, apiKey, _profile.keyStorage);
	const auto status = _lastSecretStatus;
	invalidateChatBinding();
	if (self) emit profileChanged();
	return status;
}

AgentSecretStore::Status AgentCoordinator::clearApiKey() {
	const QPointer<AgentCoordinator> self(this);
	cancelProbe();
	if (!self) return AgentSecretStore::Status::SaveFailed;
	const QString effectiveSttUrl = dictationSttBaseUrl();
	if (!hasDictationApiKey() &&
		(effectiveSttUrl.isEmpty() || isSameAgentOrigin(effectiveSttUrl, _profile.baseUrl))) {
		cancelSpeechProbe();
		if (!self) return AgentSecretStore::Status::SaveFailed;
	}
	_lastSecretStatus = _secretStore.clearApiKey(_profile.id);
	const auto status = _lastSecretStatus;
	invalidateChatBinding();
	if (self) emit profileChanged();
	return status;
}

MeetingCoordinator *AgentCoordinator::attachedMeeting() const {
	return _meetingContext->meeting();
}

MeetingCatalogController *AgentCoordinator::attachedCatalog() const {
	return _catalog;
}

void AgentCoordinator::setHostSettingsBridge(AgentHostSettingsBridge bridge) {
	_hostSettings = std::move(bridge);
}

static QStringList collectApprovedActionIds(
		const QVector<AgentPendingToolAction> &actions,
		AgentConcurrencyGroup group,
		bool includeScheduleList = false) {
	QStringList ids;
	for (const auto &action : actions) {
		if (action.status == AgentPendingActionStatus::Approved &&
			(action.concurrencyGroup == group ||
				(includeScheduleList && action.toolName == QStringLiteral("list_scheduled_meetings")))) {
			ids.push_back(action.actionId);
		}
	}
	return ids;
}

void AgentCoordinator::attachCatalog(MeetingCatalogController *catalog) {
	if (_catalog == catalog) {
		return;
	}
	if (_chatRequest.waiting()) {
		cancelActiveRequestWithReason(AgentChatMessage::Status::Cancelled,
			QStringLiteral("Meeting catalog changed."));
	}
	for (const auto &conn : _catalogConnections) {
		disconnect(conn);
	}
	_catalogConnections.clear();
	const QStringList toExpire = collectApprovedActionIds(
		_pendingActions, AgentConcurrencyGroup::CatalogWrite, true);

	_catalog = catalog;

	if (_catalog) {
		_catalogConnections.push_back(connect(_catalog, &MeetingCatalogController::writeStateChanged,
			this, &AgentCoordinator::onCatalogWriteStateChanged));
		_catalogConnections.push_back(connect(_catalog, &QObject::destroyed,
			this, [this] {
				_catalog.clear();

				if (_chatRequest.waiting()) {
					cancelActiveRequestWithReason(AgentChatMessage::Status::Cancelled,
						QStringLiteral("Meeting catalog is unavailable."));
				}
				expireActionsByIds(
					collectApprovedActionIds(_pendingActions, AgentConcurrencyGroup::CatalogWrite, true),
					QCoreApplication::translate("MeetingUI", "Meeting catalog is unavailable."));
			}));
	}
	expireActionsByIds(toExpire, QCoreApplication::translate("MeetingUI", "Meeting catalog changed."));
}

void AgentCoordinator::attachContacts(
		ContactCatalogController *contacts,
		PresenceWatchController *presence,
		CallInviteController *callInvite) {
	if (_contacts == contacts && _presence == presence && _callInvite == callInvite) {
		return;
	}
	for (const auto &conn : _contactConnections) {
		disconnect(conn);
	}
	_contactConnections.clear();
	const QStringList toExpire = collectApprovedActionIds(
		_pendingActions, AgentConcurrencyGroup::ContactWrite);

	_contacts = contacts;
	_presence = presence;
	_callInvite = callInvite;

	if (_contacts) {
		_contactConnections.push_back(connect(_contacts, &QObject::destroyed,
			this, [this] {
				_contacts.clear();

				expireActionsByIds(
					collectApprovedActionIds(_pendingActions, AgentConcurrencyGroup::ContactWrite),
					QCoreApplication::translate("MeetingUI", "Contacts service is unavailable."));
			}));
	}
	if (_presence) {
		_contactConnections.push_back(connect(_presence, &QObject::destroyed,
			this, [this] {
				_presence.clear();
			}));
	}
	if (_callInvite) {
		_contactConnections.push_back(connect(_callInvite, &QObject::destroyed,
			this, [this] {
				_callInvite.clear();

				expireActionsByIds(
					collectApprovedActionIds(_pendingActions, AgentConcurrencyGroup::ContactWrite),
					QCoreApplication::translate("MeetingUI", "Call service is unavailable."));
			}));
	}
	expireActionsByIds(toExpire, QCoreApplication::translate("MeetingUI", "Contacts service changed."));
}

void AgentCoordinator::attachMeeting(MeetingCoordinator *coordinator) {
	if (attachedMeeting() != coordinator) replaceMeeting(coordinator, false);
}

void AgentCoordinator::replaceMeeting(MeetingCoordinator *coordinator, bool ended) {
	// Publish the new binding before cancellation: a direct slot may issue
	// a new request, approve an old card, or replace the meeting again.
	const QPointer<AgentCoordinator> self(this);
	_meetingContext->bind(coordinator, this, [this] { replaceMeeting(nullptr, true); },
		[this] { emit contextStateChanged(); });
	const auto attachment = _meetingContext->attachment();
	const auto current = [&] { return self && attachment == _meetingContext->attachment(); };
	_followups->replaceMeeting();
	_toolDispatch.cancelContinuation();
	if (_chatRequest.meetingScoped()) {
		cancelActiveRequestWithReason(AgentChatMessage::Status::Cancelled, ended
			? QStringLiteral("Meeting ended before response completed.")
			: QStringLiteral("Meeting context changed."));
		if (!current()) return;
	}
	expireAllPendingActions(ended
		? QCoreApplication::translate("MeetingUI", "Meeting ended.")
		: QCoreApplication::translate("MeetingUI", "Meeting session changed."), true);
	if (!current()) return;
	publishFollowupChanges(_followups->clearSuggestions());
	if (current()) emit contextStateChanged();
}

bool AgentCoordinator::isInMeeting() const {
	return _meetingContext->active();
}

bool AgentCoordinator::isEncryptedMeeting() const {
	return _meetingContext->encrypted();
}

bool AgentCoordinator::isE2eeContextAuthorized() const {
	return _meetingContext->authorized();
}

void AgentCoordinator::authorizeE2eeContextForCurrentMeeting(bool authorized) {
	_meetingContext->authorize(authorized);
	const QPointer<AgentCoordinator> self(this);
	if (attachedMeeting()) publishFollowupChanges(_followups->authorizationChanged());
	if (self) emit contextStateChanged();
}

bool AgentCoordinator::isCrossDomainAccountScope(AgentToolScope scope) {
	return scope == AgentToolScope::AccountCatalog || scope == AgentToolScope::AccountContacts;
}

bool AgentCoordinator::canAuthorizeAccountData() const {
	return _sessionManager.isLoggedIn() && (_catalog != nullptr || _contacts != nullptr || _callInvite != nullptr);
}

bool AgentCoordinator::isAccountDataAuthorized() const {
	if (!_accountDataAuthorized || !_sessionManager.isLoggedIn()) {
		return false;
	}
	if (_accountDataAuthorizedAuthGen != _sessionManager.authGeneration()) {
		return false;
	}
	if (!_sessions->available() || _accountDataAuthorizedSessionId != _sessions->activeId()) {
		return false;
	}
	if (_accountDataAuthorizedOrigin.isEmpty() || !isSameAgentOrigin(_accountDataAuthorizedOrigin, _profile.baseUrl)) {
		return false;
	}
	return true;
}

void AgentCoordinator::authorizeAccountDataForCurrentSession(bool authorized) {
	if (!authorized || !_sessionManager.isLoggedIn() || !_sessions->available() ||
		!evaluateAgentEndpoint(_profile.baseUrl).allowed) {
		revokeAccountDataAuthorization(QCoreApplication::translate("MeetingUI", "Account data access was revoked."));
		return;
	}
	// A parallel approval must not invalidate a catalog read under the same grant.
	if (isAccountDataAuthorized()) {
		return;
	}
	const QPointer<AgentCoordinator> self(this);
	const auto grant = ++_accountDataAuthNonce;
	_accountDataAuthorized = true;
	_accountDataAuthorizedSessionId = _sessions->activeId();
	_accountDataAuthorizedOrigin = _profile.baseUrl;
	_accountDataAuthorizedAuthGen = _sessionManager.authGeneration();
	publishFollowupChanges(_followups->authorizationChanged());
	if (self && grant == _accountDataAuthNonce) emit contextStateChanged();
}

void AgentCoordinator::revokeAccountDataAuthorization(const QString &expireReason) {
	const bool wasAuthorized = _accountDataAuthorized || !_accountDataAuthorizedSessionId.isEmpty();
	const QPointer<AgentCoordinator> self(this);
	const auto revocation = ++_accountDataAuthNonce;
	_accountDataAuthorized = false;
	_accountDataAuthorizedSessionId.clear();
	_accountDataAuthorizedOrigin.clear();
	_accountDataAuthorizedAuthGen = 0;
	const auto changed = wasAuthorized ? _followups->authorizationChanged() : QStringList{};

	if (!expireReason.isEmpty()) {
		QStringList toExpire;
		for (const auto &action : _pendingActions) {
			if (action.status != AgentPendingActionStatus::Pending &&
				action.status != AgentPendingActionStatus::Approved) {
				continue;
			}
			if (!isCrossDomainAccountScope(action.scope)) {
				continue;
			}
			const auto def = _toolRegistry.findTool(action.toolName);
			if (!def.has_value() || def->risk != AgentToolRisk::ReadOnly) {
				continue;
			}
			toExpire.push_back(action.actionId);
		}
		publishToolActionChanges(commitExpiredActions(toExpire, expireReason, true));
		if (!self) return;
	}

	if (wasAuthorized) {
		publishFollowupChanges(changed);
		if (self && revocation == _accountDataAuthNonce) emit contextStateChanged();
	}
}

void AgentCoordinator::setContextSendingEnabled(bool enabled) {
	if (_sendMeetingContext == enabled) {
		return;
	}
	_sendMeetingContext = enabled;
	emit contextStateChanged();
}

void AgentCoordinator::setChatMode(AgentChatMode mode) {
	if (_chatMode == mode) {
		return;
	}
	_chatMode = mode;
	_settings->setValue(QStringLiteral("agent/chatMode"), static_cast<int>(_chatMode));
	if (_sessions->available()) {
		_sessions->sync(false);
		_history->schedule();
	}
	const QPointer<AgentCoordinator> self(this);
	publishFollowupChanges(_followups->authorizationChanged());
	if (self && _chatMode == mode) emit chatModeChanged(mode);
}

void AgentCoordinator::setPermissionMode(AgentPermissionMode mode) {
	if (_permissionMode == mode) {
		return;
	}
	_permissionMode = mode;
	_settings->setValue(QStringLiteral("agent/permissionMode"), static_cast<int>(_permissionMode));
	if (_permissionMode == AgentPermissionMode::ConfirmAll) {
		const QPointer<AgentCoordinator> self(this);
		revokeAccountDataAuthorization(QCoreApplication::translate("MeetingUI", "Permission mode changed."));
		if (!self || _permissionMode != mode) return;
	}
	emit permissionModeChanged(_permissionMode);
}

bool AgentCoordinator::switchModel(const QString &modelId) {
	const QString clean = modelId.trimmed();
	if (clean.isEmpty() || _profile.model == clean) {
		return false;
	}
	AgentProfile next = _profile;
	next.model = clean;
	setProfile(next);
	return true;
}

bool AgentCoordinator::isSameAgentOrigin(const QString &baseUrlA, const QString &baseUrlB) {
	const AgentEndpointDecision epA = evaluateAgentEndpoint(baseUrlA);
	const AgentEndpointDecision epB = evaluateAgentEndpoint(baseUrlB);
	if (!epA.allowed || !epB.allowed) {
		return false;
	}
	return epA.normalizedUrl.scheme() == epB.normalizedUrl.scheme() &&
		epA.normalizedUrl.host().compare(epB.normalizedUrl.host(), Qt::CaseInsensitive) == 0 &&
		epA.normalizedUrl.port() == epB.normalizedUrl.port();
}

bool AgentCoordinator::isSameSpeechOrigin(const QString &urlA, const QString &urlB) {
	return speech_catalog::isSameSpeechOrigin(urlA, urlB);
}

QString AgentCoordinator::canonicalSpeechEndpointKey(const QString &baseUrl) {
	const AgentEndpointDecision ep = evaluateAgentSpeechEndpoint(baseUrl);
	if (!ep.allowed) {
		return {};
	}
	QUrl url = ep.normalizedUrl;
	url.setQuery(QString());
	QString path = url.path();
	while (path.endsWith(QLatin1Char('/')) && path.size() > 1) {
		path.chop(1);
	}
	for (const QLatin1String suffix : {
			 QLatin1String("/audio/transcriptions"),
			 QLatin1String("/transcriptions"),
		 }) {
		if (path.endsWith(suffix, Qt::CaseInsensitive)) {
			path.chop(suffix.size());
			break;
		}
	}
	if (path == QStringLiteral("/")) {
		path.clear();
	}
	url.setPath(path);
	QString key = url.toString(QUrl::FullyEncoded);
	while (key.endsWith(QLatin1Char('/'))) {
		key.chop(1);
	}
	return key;
}

const QStringList &AgentCoordinator::cachedModels() const {
	return _endpoints->chat().models;
}

const QStringList &AgentCoordinator::cachedSpeechModels() const {
	return _endpoints->chat().speechModels;
}

const QHash<QString, AgentModelCapabilities> &AgentCoordinator::cachedModelCapabilities() const {
	return _endpoints->chat().capabilities;
}

int AgentCoordinator::lastFilteredNonChatModelCount() const {
	return _endpoints->chat().filtered;
}

QStringList AgentCoordinator::cachedExternalSpeechModelsForUrl(const QString &sttBaseUrl) const {
	const auto *cache = _endpoints->speech({dictationSecretId(), canonicalSpeechEndpointKey(sttBaseUrl)});
	return cache ? cache->speechModels : QStringList{};
}

QHash<QString, AgentModelCapabilities> AgentCoordinator::cachedExternalSpeechCapabilitiesForUrl(
		const QString &sttBaseUrl) const {
	const auto *cache = _endpoints->speech({dictationSecretId(), canonicalSpeechEndpointKey(sttBaseUrl)});
	if (!cache) return {};
	return cache->capabilities;
}

QStringList AgentCoordinator::suggestedSpeechModelsForEndpoint(
		const QString &sttBaseUrl,
		const QString &chatBaseUrl,
		const QStringList &chatCachedSpeechModels,
		const QStringList &externalCachedSpeechModels,
		AgentSpeechProtocolMode protocolMode) {
	return speech_catalog::suggestedSpeechModelsForEndpoint(
		sttBaseUrl, chatBaseUrl, chatCachedSpeechModels,
		externalCachedSpeechModels, protocolMode);
}

QString AgentCoordinator::resolveDefaultSpeechModelForEndpoint(
		const QString &sttBaseUrl,
		const QString &chatBaseUrl,
		const QStringList &chatCachedSpeechModels,
		const QHash<QString, AgentModelCapabilities> &modelCaps,
		const QStringList &externalCachedSpeechModels,
		const QHash<QString, AgentModelCapabilities> &externalModelCaps,
		AgentSpeechProtocolMode protocolMode) {
	return speech_catalog::resolveDefaultSpeechModelForEndpoint(
		sttBaseUrl, chatBaseUrl, chatCachedSpeechModels,
		modelCaps, externalCachedSpeechModels, externalModelCaps, protocolMode);
}

QString AgentCoordinator::dictationSttBaseUrl() const {
	return (_speechSourceMode == AgentSpeechSourceMode::FollowChat)
		? QString()
		: _speechProfile.baseUrl;
}

AgentSpeechProtocolMode AgentCoordinator::dictationSpeechProtocol() const {
	return (_speechSourceMode == AgentSpeechSourceMode::FollowChat)
		? _followChatSpeechProtocol
		: _speechProfile.protocol;
}

QString AgentCoordinator::dictationSttModel() const {
	return (_speechSourceMode == AgentSpeechSourceMode::FollowChat)
		? _followChatSpeechModel
		: _speechProfile.model;
}

QString AgentCoordinator::dictationSttResourceId() const {
	if (_speechSourceMode == AgentSpeechSourceMode::FollowChat) {
		return QLatin1String(kDefaultSpeechResourceId);
	}
	return _speechProfile.resourceId.trimmed().isEmpty()
		? QLatin1String(kDefaultSpeechResourceId)
		: _speechProfile.resourceId.trimmed();
}

QString AgentCoordinator::dictationSttWorkspace() const {
	return (_speechSourceMode == AgentSpeechSourceMode::FollowChat)
		? QString()
		: _speechProfile.workspaceId;
}

bool AgentCoordinator::resetExternalSpeechModelCacheIfNeeded(const QString &nextSttBaseUrl) {
	const QPointer<AgentCoordinator> self(this);
	_endpoints->speechTargetChanged({dictationSecretId(), canonicalSpeechEndpointKey(nextSttBaseUrl.trimmed())});
	return !self.isNull();
}

void AgentCoordinator::promoteFollowChatToCustomIfNeeded() {
	if (_speechSourceMode == AgentSpeechSourceMode::CustomProfile) {
		return;
	}
	_speechSourceMode = AgentSpeechSourceMode::CustomProfile;
	const bool untouchedProfile = _speechProfile.baseUrl.trimmed().isEmpty() &&
		!_secretStore.hasApiKey(dictationSecretId(), KeyStoragePolicy::EncryptedStore);
	if (untouchedProfile) {
		if (_speechProfile.protocol == AgentSpeechProtocolMode::Auto) {
			_speechProfile.protocol = _followChatSpeechProtocol;
		}
		if (_speechProfile.model.trimmed().isEmpty()) {
			_speechProfile.model = _followChatSpeechModel.trimmed();
		}
		for (int i = 0; i < _speechProfiles.size(); ++i) {
			if (_speechProfiles[i].id == _speechProfile.id) {
				_speechProfiles[i] = _speechProfile;
				break;
			}
		}
	}
}

void AgentCoordinator::setSpeechSourceMode(AgentSpeechSourceMode mode) {
	if (_speechSourceMode == mode) {
		return;
	}
	if (!cancelSpeechProbeBeforeChange(this)) return;
	_speechSourceMode = mode;
	if (!resetExternalSpeechModelCacheIfNeeded(dictationSttBaseUrl())) return;
	saveSpeechProfilesToSettings();
	emit profileChanged();
}

std::optional<AgentSpeechProfile> AgentCoordinator::findSpeechProfile(const QString &profileId) const {
	const QString cleanId = profileId.trimmed();
	if (cleanId.isEmpty()) {
		return std::nullopt;
	}
	for (const auto &sp : _speechProfiles) {
		if (sp.id == cleanId) {
			return sp;
		}
	}
	return std::nullopt;
}

void AgentCoordinator::setSpeechProfile(const AgentSpeechProfile &profile) {
	const QString previousId = _speechProfile.id;
	const QString previousName = _speechProfile.name;
	const int previousCount = _speechProfiles.size();
	const AgentSpeechProfile next = normalizeSpeechProfileValues(profile, _speechProfile.id);

	bool foundExisting = false;
	for (int i = 0; i < _speechProfiles.size(); ++i) {
		if (_speechProfiles[i].id == next.id) {
			_speechProfiles[i] = next;
			foundExisting = true;
			break;
		}
	}
	if (!foundExisting) {
		if (_speechProfiles.size() <= 1) {
			if (_speechProfiles.isEmpty()) {
				_speechProfiles.push_back(next);
			} else {
				_speechProfiles[0] = next;
			}
		} else {
			_speechProfiles.push_back(next);
		}
	}

	const bool changed = (_speechProfile != next);
	const bool connectionChanged = !_speechProfile.hasSameConnectionConfig(next);
	const bool listMetaChanged =
		(previousId != next.id) ||
		(previousName != next.name) ||
		(previousCount != _speechProfiles.size());
	_speechProfile = next;
	if (connectionChanged) {
		const QPointer<AgentCoordinator> self(this);
		cancelSpeechProbe();
		if (!self || !resetExternalSpeechModelCacheIfNeeded(dictationSttBaseUrl())) return;
	}
	saveSpeechProfilesToSettings();
	if (listMetaChanged) {
		emit speechProfilesChanged();
	}
	if (changed) {
		emit profileChanged();
	}
}

QString AgentCoordinator::createSpeechProfile(
		const QString &displayName,
		const AgentSpeechProfile *templateProfile) {
	QString newId;
	do {
		newId = QStringLiteral("stt_%1")
			.arg(QUuid::createUuid().toString(QUuid::Id128).left(8));
	} while (findSpeechProfile(newId).has_value());

	AgentSpeechProfile created = templateProfile ? *templateProfile : AgentSpeechProfile{};
	created.id = newId;
	const QString trimmedName = displayName.trimmed();
	if (!trimmedName.isEmpty()) {
		created.name = trimmedName;
	} else {
		QSet<QString> existingNames;
		for (const auto &sp : _speechProfiles) {
			existingNames.insert(sp.name.trimmed());
		}
		int n = 2;
		QString candidate;
		do {
			candidate = QCoreApplication::translate("MeetingUI", "Speech Profile %1").arg(n++);
		} while (existingNames.contains(candidate));
		created.name = candidate;
	}
	created = normalizeSpeechProfileValues(created, newId);

	_speechProfiles.push_back(created);
	_speechProfile = created;
	_speechSourceMode = AgentSpeechSourceMode::CustomProfile;
	if (!cancelSpeechProbeBeforeChange(this)) return {};
	if (!resetExternalSpeechModelCacheIfNeeded(dictationSttBaseUrl())) return {};
	saveSpeechProfilesToSettings();
	emit speechProfilesChanged();
	emit profileChanged();
	return newId;
}

bool AgentCoordinator::switchSpeechProfile(const QString &profileId) {
	const auto targetOpt = findSpeechProfile(profileId);
	if (!targetOpt.has_value()) {
		return false;
	}
	if (_speechProfile.id == targetOpt->id) {
		return true;
	}
	_speechProfile = normalizeSpeechProfileValues(*targetOpt, targetOpt->id);
	if (!cancelSpeechProbeBeforeChange(this)) return false;
	if (!resetExternalSpeechModelCacheIfNeeded(dictationSttBaseUrl())) return false;
	saveSpeechProfilesToSettings();
	emit profileChanged();
	return true;
}

bool AgentCoordinator::deleteSpeechProfile(const QString &profileId) {
	if (_speechProfiles.size() <= 1) {
		return false;
	}
	const QString cleanId = profileId.trimmed();
	int idx = -1;
	for (int i = 0; i < _speechProfiles.size(); ++i) {
		if (_speechProfiles[i].id == cleanId) {
			idx = i;
			break;
		}
	}
	if (idx < 0) {
		return false;
	}

	const bool deletingActive = (_speechProfile.id == cleanId);
	_secretStore.clearApiKey(cleanId);
	_secretStore.clearApiKey(cleanId + QStringLiteral("_app"));
	_settings->remove(QStringLiteral("agent/speech/profiles/") + cleanId);
	_speechProfiles.removeAt(idx);

	if (deletingActive) {
		_speechProfile = normalizeSpeechProfileValues(_speechProfiles.front(), _speechProfiles.front().id);
		if (!cancelSpeechProbeBeforeChange(this)) return false;
		if (!resetExternalSpeechModelCacheIfNeeded(dictationSttBaseUrl())) return false;
	}

	saveSpeechProfilesToSettings();
	emit speechProfilesChanged();
	if (deletingActive) {
		emit profileChanged();
	}
	return true;
}

QString AgentCoordinator::resolvedSpeechModel() const {
	const QString explicitModel = dictationSttModel().trimmed();
	if (!explicitModel.isEmpty()) {
		return explicitModel;
	}
	const QString sttUrl = dictationSttBaseUrl();
	return resolveDefaultSpeechModelForEndpoint(
		sttUrl,
		_profile.baseUrl,
		cachedSpeechModels(),
		cachedModelCapabilities(),
		cachedExternalSpeechModelsForUrl(sttUrl),
		cachedExternalSpeechCapabilitiesForUrl(sttUrl),
		dictationSpeechProtocol());
}

AgentSpeechProtocolMode AgentCoordinator::effectiveDictationSpeechProtocol() const {
	return resolveEffectiveSpeechProtocol(
		dictationSpeechProtocol(),
		dictationSttBaseUrl(),
		_profile.baseUrl,
		resolvedSpeechModel());
}

void AgentCoordinator::setDictationSttBaseUrl(const QString &baseUrl) {
	const QString clean = baseUrl.trimmed();
	const bool needPromote = !clean.isEmpty() && (_speechSourceMode == AgentSpeechSourceMode::FollowChat);
	if (!needPromote && _speechProfile.baseUrl == clean) {
		return;
	}
	if (!cancelSpeechProbeBeforeChange(this)) return;
	if (needPromote) {
		promoteFollowChatToCustomIfNeeded();
	}
	_speechProfile.baseUrl = clean;
	for (int i = 0; i < _speechProfiles.size(); ++i) {
		if (_speechProfiles[i].id == _speechProfile.id) {
			_speechProfiles[i] = _speechProfile;
			break;
		}
	}
	if (!resetExternalSpeechModelCacheIfNeeded(dictationSttBaseUrl())) return;
	saveSpeechProfilesToSettings();
	emit profileChanged();
}

void AgentCoordinator::setDictationSpeechProtocol(AgentSpeechProtocolMode mode) {
	if (_speechSourceMode == AgentSpeechSourceMode::FollowChat) {
		if (_followChatSpeechProtocol == mode) {
			return;
		}
		if (!cancelSpeechProbeBeforeChange(this)) return;
		_followChatSpeechProtocol = mode;
	} else {
		if (_speechProfile.protocol == mode) {
			return;
		}
		if (!cancelSpeechProbeBeforeChange(this)) return;
		_speechProfile.protocol = mode;
		for (int i = 0; i < _speechProfiles.size(); ++i) {
			if (_speechProfiles[i].id == _speechProfile.id) {
				_speechProfiles[i] = _speechProfile;
				break;
			}
		}
	}
	saveSpeechProfilesToSettings();
	emit profileChanged();
}

void AgentCoordinator::setDictationSttModel(const QString &model) {
	const QString clean = model.trimmed();
	if (_speechSourceMode == AgentSpeechSourceMode::FollowChat) {
		if (_followChatSpeechModel == clean) {
			return;
		}
		if (!cancelSpeechProbeBeforeChange(this)) return;
		_followChatSpeechModel = clean;
	} else {
		if (_speechProfile.model == clean) {
			return;
		}
		if (!cancelSpeechProbeBeforeChange(this)) return;
		_speechProfile.model = clean;
		for (int i = 0; i < _speechProfiles.size(); ++i) {
			if (_speechProfiles[i].id == _speechProfile.id) {
				_speechProfiles[i] = _speechProfile;
				break;
			}
		}
	}
	saveSpeechProfilesToSettings();
	emit profileChanged();
}

void AgentCoordinator::setDictationLanguage(const QString &language) {
	const QString clean = language.trimmed();
	if (_dictationLanguage == clean) {
		return;
	}
	if (!cancelSpeechProbeBeforeChange(this)) return;
	_dictationLanguage = clean;
	_settings->setValue(QStringLiteral("agent/dictationLanguage"), _dictationLanguage);
	_settings->sync();
	emit profileChanged();
}

void AgentCoordinator::setDictationPrompt(const QString &prompt) {
	const QString clean = prompt.trimmed().left(1000);
	if (_dictationPrompt == clean) {
		return;
	}
	if (!cancelSpeechProbeBeforeChange(this)) return;
	_dictationPrompt = clean;
	_settings->setValue(QStringLiteral("agent/dictationPrompt"), _dictationPrompt);
	_settings->sync();
	emit profileChanged();
}

void AgentCoordinator::setDictationSpeechTimeoutMs(int timeoutMs) {
	const int bounded = qBound(0, timeoutMs, 10000);
	if (_dictationSpeechTimeoutMs == bounded) {
		return;
	}
	_dictationSpeechTimeoutMs = bounded;
	_settings->setValue(QStringLiteral("agent/dictationSpeechTimeoutMs"), _dictationSpeechTimeoutMs);
	_settings->sync();
	emit profileChanged();
}

void AgentCoordinator::setDictationVadThresholdDb(int thresholdDb) {
	const int bounded = qBound(-60, thresholdDb, -15);
	if (_dictationVadThresholdDb == bounded) {
		return;
	}
	_dictationVadThresholdDb = bounded;
	_settings->setValue(QStringLiteral("agent/dictationVadThresholdDb"), _dictationVadThresholdDb);
	_settings->sync();
	emit profileChanged();
}

void AgentCoordinator::setDictationVadSilenceCommitMs(int silenceMs) {
	const int bounded = qBound(200, silenceMs, 3000);
	if (_dictationVadSilenceCommitMs == bounded) {
		return;
	}
	_dictationVadSilenceCommitMs = bounded;
	_settings->setValue(QStringLiteral("agent/dictationVadSilenceCommitMs"), _dictationVadSilenceCommitMs);
	_settings->sync();
	emit profileChanged();
}

void AgentCoordinator::setDictationDeviceId(const QString &deviceId) {
	const QString clean = deviceId.trimmed();
	if (_dictationDeviceId == clean) {
		return;
	}
	_dictationDeviceId = clean;
	_settings->setValue(QStringLiteral("agent/dictationDeviceId"), _dictationDeviceId);
}

void AgentCoordinator::setDictationSttResourceId(const QString &resourceId) {
	const QString clean = resourceId.trimmed().isEmpty()
		? QLatin1String(kDefaultSpeechResourceId)
		: resourceId.trimmed();
	if (_speechProfile.resourceId == clean) {
		return;
	}
	if (!cancelSpeechProbeBeforeChange(this)) return;
	_speechProfile.resourceId = clean;
	for (int i = 0; i < _speechProfiles.size(); ++i) {
		if (_speechProfiles[i].id == _speechProfile.id) {
			_speechProfiles[i] = _speechProfile;
			break;
		}
	}
	saveSpeechProfilesToSettings();
	emit profileChanged();
}

void AgentCoordinator::setDictationSttWorkspace(const QString &workspace) {
	const QString clean = workspace.trimmed();
	if (_speechProfile.workspaceId == clean) {
		return;
	}
	if (!cancelSpeechProbeBeforeChange(this)) return;
	_speechProfile.workspaceId = clean;
	for (int i = 0; i < _speechProfiles.size(); ++i) {
		if (_speechProfiles[i].id == _speechProfile.id) {
			_speechProfiles[i] = _speechProfile;
			break;
		}
	}
	saveSpeechProfilesToSettings();
	emit profileChanged();
}

QString AgentCoordinator::dictationSecretId() const {
	return _speechProfile.id.trimmed().isEmpty()
		? QStringLiteral("default_stt")
		: _speechProfile.id.trimmed();
}

QString AgentCoordinator::dictationAppKeySecretId() const {
	return dictationSecretId() + QStringLiteral("_app");
}

AgentSecretStore::Status AgentCoordinator::migrateSecretStoragePolicy(
		const QString &previousId,
		const QString &nextId,
		KeyStoragePolicy previousPolicy,
		KeyStoragePolicy nextPolicy) {
	if (previousPolicy == KeyStoragePolicy::EncryptedStore &&
		nextPolicy == KeyStoragePolicy::MemoryOnly) {
		const auto existing = _secretStore.loadApiKey(previousId, previousPolicy);
		if (existing.status == AgentSecretStore::Status::Ok) {
			return _secretStore.saveApiKey(nextId, existing.apiKey, KeyStoragePolicy::MemoryOnly);
		}
		return _secretStore.clearApiKey(previousId);
	}
	if (previousPolicy == KeyStoragePolicy::MemoryOnly &&
		nextPolicy == KeyStoragePolicy::EncryptedStore) {
		const auto existing = _secretStore.loadApiKey(previousId, KeyStoragePolicy::MemoryOnly);
		if (existing.status == AgentSecretStore::Status::Ok) {
			return _secretStore.saveApiKey(nextId, existing.apiKey, KeyStoragePolicy::EncryptedStore);
		}
	}
	return _lastSecretStatus;
}

bool AgentCoordinator::hasDictationApiKey() const {
	if (_speechSourceMode == AgentSpeechSourceMode::FollowChat) {
		return false;
	}
	return _secretStore.hasApiKey(dictationSecretId(), KeyStoragePolicy::EncryptedStore);
}

bool AgentCoordinator::isDictationApiKeyPersisted() const {
	if (_speechSourceMode == AgentSpeechSourceMode::FollowChat) {
		return false;
	}
	return _secretStore.isPersistedOnDisk(dictationSecretId(), KeyStoragePolicy::EncryptedStore);
}

AgentKeyEndpointMismatch AgentCoordinator::chatKeyEndpointCompatibility(
		const QString &baseUrlOverride,
		const QString &draftApiKey) {
	const QString effectiveUrl = baseUrlOverride.trimmed().isEmpty()
		? _profile.baseUrl
		: baseUrlOverride.trimmed();
	QString effectiveKey = draftApiKey.trimmed();
	if (effectiveKey.isEmpty()) {
		const auto loaded = _secretStore.loadApiKey(_profile.id, _profile.keyStorage);
		if (loaded.status == AgentSecretStore::Status::Ok) {
			effectiveKey = loaded.apiKey.trimmed();
		}
	}
	return evaluateKeyEndpointCompatibility(effectiveKey, effectiveUrl);
}

AgentKeyEndpointMismatch AgentCoordinator::speechKeyEndpointCompatibility(
		const QString &sttBaseUrlOverride,
		const QString &chatBaseUrlOverride,
		const QString &draftSttApiKey) {
	const QString cleanChat = chatBaseUrlOverride.trimmed().isEmpty()
		? _profile.baseUrl
		: chatBaseUrlOverride.trimmed();
	if (_speechSourceMode == AgentSpeechSourceMode::FollowChat) {
		QString effectiveKey = draftSttApiKey.trimmed();
		if (effectiveKey.isEmpty()) {
			const auto chatLoaded = _secretStore.loadApiKey(_profile.id, _profile.keyStorage);
			if (chatLoaded.status == AgentSecretStore::Status::Ok) {
				effectiveKey = chatLoaded.apiKey.trimmed();
			}
		}
		return evaluateKeyEndpointCompatibility(effectiveKey, cleanChat);
	}
	const QString cleanStt = sttBaseUrlOverride.trimmed();
	const QString effectiveUrl = cleanStt.isEmpty() ? cleanChat : cleanStt;

	QString effectiveKey = draftSttApiKey.trimmed();
	if (effectiveKey.isEmpty()) {
		const auto sttLoaded = _secretStore.loadApiKey(dictationSecretId(), KeyStoragePolicy::EncryptedStore);
		if (sttLoaded.status == AgentSecretStore::Status::Ok && !sttLoaded.apiKey.trimmed().isEmpty()) {
			effectiveKey = sttLoaded.apiKey.trimmed();
		} else if (cleanStt.isEmpty() || isSameSpeechOrigin(cleanStt, cleanChat)) {
			const auto chatLoaded = _secretStore.loadApiKey(_profile.id, _profile.keyStorage);
			if (chatLoaded.status == AgentSecretStore::Status::Ok) {
				effectiveKey = chatLoaded.apiKey.trimmed();
			}
		}
	}
	return evaluateKeyEndpointCompatibility(effectiveKey, effectiveUrl);
}

AgentSecretStore::Status AgentCoordinator::saveDictationApiKey(const QString &apiKey) {
	if (!cancelSpeechProbeBeforeChange(this)) return AgentSecretStore::Status::SaveFailed;
	const bool needPromote = !apiKey.trimmed().isEmpty() && (_speechSourceMode == AgentSpeechSourceMode::FollowChat);
	if (needPromote) {
		promoteFollowChatToCustomIfNeeded();
		saveSpeechProfilesToSettings();
	}
	const auto st = _secretStore.saveApiKey(dictationSecretId(), apiKey, _profile.keyStorage);
	emit profileChanged();
	return st;
}

AgentSecretStore::Status AgentCoordinator::clearDictationApiKey() {
	if (!cancelSpeechProbeBeforeChange(this)) return AgentSecretStore::Status::SaveFailed;
	const auto st = _secretStore.clearApiKey(dictationSecretId());
	emit profileChanged();
	return st;
}

bool AgentCoordinator::hasDictationAppKey() const {
	return _secretStore.hasApiKey(dictationAppKeySecretId(), KeyStoragePolicy::EncryptedStore);
}

bool AgentCoordinator::isDictationAppKeyPersisted() const {
	return _secretStore.isPersistedOnDisk(dictationAppKeySecretId(), KeyStoragePolicy::EncryptedStore);
}

AgentSecretStore::Status AgentCoordinator::saveDictationAppKey(const QString &appKey) {
	if (!cancelSpeechProbeBeforeChange(this)) return AgentSecretStore::Status::SaveFailed;
	const auto st = _secretStore.saveApiKey(dictationAppKeySecretId(), appKey, _profile.keyStorage);
	emit profileChanged();
	return st;
}

AgentSecretStore::Status AgentCoordinator::clearDictationAppKey() {
	if (!cancelSpeechProbeBeforeChange(this)) return AgentSecretStore::Status::SaveFailed;
	const auto st = _secretStore.clearApiKey(dictationAppKeySecretId());
	emit profileChanged();
	return st;
}

QString AgentCoordinator::loadAppKeyForSpeech(QString *outError) {
	if (outError) {
		outError->clear();
	}
	const auto loaded = _secretStore.loadApiKey(dictationAppKeySecretId(), KeyStoragePolicy::EncryptedStore);
	if (loaded.status == AgentSecretStore::Status::Corrupted) {
		if (outError) {
			*outError = QCoreApplication::translate(
				"MeetingUI",
				"Saved Volcengine App Key could not be decrypted. Please re-enter it in Settings > Copilot.");
		}
		return {};
	}
	if (loaded.status == AgentSecretStore::Status::StorageUnavailable) {
		if (outError) {
			*outError = QCoreApplication::translate(
				"MeetingUI",
				"Saved Volcengine App Key could not be accessed (OS encrypted storage is locked or unavailable).");
		}
		return {};
	}
	return loaded.apiKey.trimmed();
}

QString AgentCoordinator::loadApiKeyForSpeech(QString *outError) {
	if (outError) {
		outError->clear();
	}
	if (_speechSourceMode == AgentSpeechSourceMode::CustomProfile) {
		const auto sttLoaded = _secretStore.loadApiKey(dictationSecretId(), KeyStoragePolicy::EncryptedStore);
		if (sttLoaded.status == AgentSecretStore::Status::Corrupted) {
			if (outError) {
				*outError = QCoreApplication::translate(
					"MeetingUI",
					"Saved STT API key could not be decrypted. Please re-enter it in Settings > Copilot.");
			}
			return {};
		}
		if (sttLoaded.status == AgentSecretStore::Status::StorageUnavailable) {
			if (outError) {
				*outError = QCoreApplication::translate(
					"MeetingUI",
					"Saved STT API key could not be accessed (OS encrypted storage is locked or unavailable). Please unlock your keyring or re-enter it in Settings > Copilot.");
			}
			return {};
		}
		if (sttLoaded.status == AgentSecretStore::Status::Ok && !sttLoaded.apiKey.trimmed().isEmpty()) {
			return sttLoaded.apiKey.trimmed();
		}
	}

	// No separate STT key configured: reuse Chat API key only when using the Chat endpoint
	// or a same-origin STT path. Remote third-party STT providers require their own key so
	// Chat credentials are never forwarded cross-origin. Loopback STT servers may be keyless.
	const QString customStt = dictationSttBaseUrl().trimmed();
	const AgentSpeechProtocolMode effectiveProto = effectiveDictationSpeechProtocol();
	QString effectiveSttUrl = customStt;
	if (effectiveSttUrl.isEmpty() && isStreamingSpeechProtocol(effectiveProto)) {
		if (effectiveProto == AgentSpeechProtocolMode::DashScopeInferenceWs ||
			effectiveProto == AgentSpeechProtocolMode::DashScopeQwenRealtimeWs) {
			effectiveSttUrl = isStandardDashScopeHost(QUrl(_profile.baseUrl))
				? _profile.baseUrl.trimmed()
				: defaultStreamingSpeechEndpoint(effectiveProto);
		} else if (effectiveProto == AgentSpeechProtocolMode::XaiSttWs) {
			effectiveSttUrl = isXaiAgentHost(QUrl(_profile.baseUrl))
				? _profile.baseUrl.trimmed()
				: defaultStreamingSpeechEndpoint(effectiveProto);
		} else if (effectiveProto == AgentSpeechProtocolMode::GeminiLiveWs) {
			effectiveSttUrl = (isGoogleGeminiAgentHost(QUrl(_profile.baseUrl)) ||
				(_profile.protocol == AgentProtocolDialect::GoogleGeminiSse &&
				 !_profile.baseUrl.trimmed().isEmpty()))
				? _profile.baseUrl.trimmed()
				: defaultStreamingSpeechEndpoint(effectiveProto);
		} else if (effectiveProto == AgentSpeechProtocolMode::OpenAiRealtimeWs) {
			effectiveSttUrl = _profile.baseUrl.trimmed().isEmpty()
				? defaultStreamingSpeechEndpoint(effectiveProto)
				: _profile.baseUrl.trimmed();
		} else {
			effectiveSttUrl = defaultStreamingSpeechEndpoint(effectiveProto);
		}
	}

	if (!effectiveSttUrl.isEmpty()) {
		const AgentEndpointDecision sttEp = evaluateAgentSpeechEndpoint(effectiveSttUrl);
		const bool sameOrigin = isSameSpeechOrigin(effectiveSttUrl, _profile.baseUrl);
		const bool loopbackStt = sttEp.allowed && isAgentLoopbackHost(sttEp.normalizedUrl.host());
		if (loopbackStt && !sameOrigin) {
			return {};
		}
		if (!sameOrigin) {
			if (outError) {
				*outError = QCoreApplication::translate(
					"MeetingUI",
					"A separate STT API key is required for the custom Speech-to-Text endpoint. Please enter it in Settings > Copilot.");
			}
			return {};
		}
	}

	const auto loaded = _secretStore.loadApiKey(_profile.id, _profile.keyStorage);
	if (loaded.status == AgentSecretStore::Status::Corrupted) {
		if (outError) {
			*outError = QCoreApplication::translate(
				"MeetingUI",
				"Saved API key could not be decrypted. Please re-enter it in Settings > Copilot.");
		}
		return {};
	}
	if (loaded.status == AgentSecretStore::Status::StorageUnavailable) {
		if (outError) {
			*outError = QCoreApplication::translate(
				"MeetingUI",
				"Saved API key could not be accessed (OS encrypted storage is locked or unavailable). Please unlock your keyring or re-enter it in Settings > Copilot.");
		}
		return {};
	}
	return loaded.apiKey;
}

StreamingAsrConfig AgentCoordinator::buildStreamingAsrConfig(QString *outError) {
	if (outError) {
		outError->clear();
	}
	StreamingAsrConfig cfg;
	const AgentSpeechProtocolMode proto = effectiveDictationSpeechProtocol();
	cfg.protocol = proto;
	cfg.model = resolvedSpeechModel();
	cfg.language = _dictationLanguage.trimmed();
	cfg.prompt = _dictationPrompt.trimmed();
	cfg.resourceId = dictationSttResourceId().trimmed();
	cfg.workspaceId = dictationSttWorkspace().trimmed();
	cfg.connectTimeoutMs = _profile.connectTimeoutMs;
	cfg.enableServerVad = true;

	QString effectiveUrl = dictationSttBaseUrl().trimmed();
	if (effectiveUrl.isEmpty()) {
		if (proto == AgentSpeechProtocolMode::OpenAiRealtimeWs && !_profile.baseUrl.trimmed().isEmpty()) {
			effectiveUrl = _profile.baseUrl.trimmed();
		} else if ((proto == AgentSpeechProtocolMode::DashScopeInferenceWs ||
					proto == AgentSpeechProtocolMode::DashScopeQwenRealtimeWs) &&
				   isStandardDashScopeHost(QUrl(_profile.baseUrl))) {
			effectiveUrl = _profile.baseUrl.trimmed();
		} else if (proto == AgentSpeechProtocolMode::XaiSttWs &&
				   isXaiAgentHost(QUrl(_profile.baseUrl))) {
			effectiveUrl = _profile.baseUrl.trimmed();
		} else if (proto == AgentSpeechProtocolMode::GeminiLiveWs &&
				   (isGoogleGeminiAgentHost(QUrl(_profile.baseUrl)) ||
					(_profile.protocol == AgentProtocolDialect::GoogleGeminiSse &&
					 !_profile.baseUrl.trimmed().isEmpty()))) {
			effectiveUrl = _profile.baseUrl.trimmed();
		} else {
			effectiveUrl = defaultStreamingSpeechEndpoint(proto);
		}
	}
	cfg.endpointUrl = effectiveUrl;

	QString keyErr;
	cfg.apiKey = loadApiKeyForSpeech(&keyErr);
	if (!keyErr.isEmpty()) {
		if (outError) *outError = keyErr;
		return {};
	}
	if (proto == AgentSpeechProtocolMode::VolcengineBigModelWs) {
		if (_speechSourceMode == AgentSpeechSourceMode::CustomProfile) {
			QString appErr;
			cfg.appKey = loadAppKeyForSpeech(&appErr);
			if (!appErr.isEmpty()) {
				if (outError) *outError = appErr;
				return {};
			}
		}
		const AgentEndpointDecision ep = evaluateAgentSpeechEndpoint(cfg.endpointUrl);
		const bool loopback = ep.allowed && isAgentLoopbackHost(ep.normalizedUrl.host());
		if (!loopback && cfg.apiKey.trimmed().isEmpty()) {
			if (outError) {
				*outError = QCoreApplication::translate(
					"MeetingUI", "Volcengine streaming ASR requires an API Key (or legacy App Key + Access Key).");
			}
			return {};
		}
	} else {
		const AgentEndpointDecision ep = evaluateAgentSpeechEndpoint(cfg.endpointUrl);
		const bool loopback = ep.allowed && isAgentLoopbackHost(ep.normalizedUrl.host());
		if (!loopback && cfg.apiKey.trimmed().isEmpty()) {
			if (outError) {
				*outError = QCoreApplication::translate(
					"MeetingUI", "An STT API key is required for WebSocket streaming ASR.");
			}
			return {};
		}
	}

	if (isSameSpeechOrigin(cfg.endpointUrl, _profile.baseUrl)) {
		cfg.customHeaders = _profile.customHeaders;
	}
	return cfg;
}

QString AgentCoordinator::loadApiKeyForChat(QString *outError) {
	if (outError) {
		outError->clear();
	}
	const auto loaded = _secretStore.loadApiKey(_profile.id, _profile.keyStorage);
	if (loaded.status == AgentSecretStore::Status::Corrupted) {
		if (outError) {
			*outError = QCoreApplication::translate(
				"MeetingUI",
				"Saved API key could not be decrypted. Please re-enter it in Settings > Copilot.");
		}
		return {};
	}
	if (loaded.status == AgentSecretStore::Status::StorageUnavailable) {
		if (outError) {
			*outError = QCoreApplication::translate(
				"MeetingUI",
				"Saved API key could not be accessed (OS encrypted storage is locked or unavailable). Please unlock your keyring or re-enter it in Settings > Copilot.");
		}
		return {};
	}
	return loaded.apiKey.trimmed();
}

QString AgentCoordinator::buildExplicitContextBlock(const QVector<AgentContextChip> &chips) const {
	if (chips.isEmpty()) {
		return {};
	}
	const AgentToolViewContext viewCtx = buildToolViewContext();
	QStringList sections;
	QSet<int> seenKinds;
	for (const AgentContextChip &chip : chips) {
		const int kindInt = static_cast<int>(chip.kind);
		if (seenKinds.contains(kindInt)) {
			continue;
		}
		seenKinds.insert(kindInt);

		QString toolName;
		QString fallbackLabel;
		QJsonObject args;
		switch (chip.kind) {
		case AgentContextChipKind::MeetingChat:
			toolName = QStringLiteral("get_recent_chat");
			fallbackLabel = QStringLiteral("Recent Meeting Chat");
			args.insert(QStringLiteral("limit"), 20);
			break;
		case AgentContextChipKind::Telemetry:
			toolName = QStringLiteral("get_telemetry_snapshot");
			fallbackLabel = QStringLiteral("Audio/Video Telemetry");
			break;
		case AgentContextChipKind::Participants:
			toolName = QStringLiteral("list_participants");
			fallbackLabel = QStringLiteral("Meeting Participants");
			break;
		case AgentContextChipKind::Schedule:
			toolName = QStringLiteral("list_scheduled_meetings");
			fallbackLabel = QStringLiteral("Scheduled Meetings");
			break;
		case AgentContextChipKind::Transcript:
			toolName = QStringLiteral("get_recent_transcripts");
			fallbackLabel = QStringLiteral("Recent Meeting Transcripts");
			args.insert(QStringLiteral("limit"), 30);
			break;
		}
		const QString label = chip.label.trimmed().isEmpty() ? fallbackLabel : chip.label.trimmed();
		const AgentToolResult res = _toolRegistry.executeReadOnly(toolName, args, viewCtx);
		if (res.success && !res.content.trimmed().isEmpty()) {
			sections.push_back(QStringLiteral("### %1\n%2").arg(label, res.content.trimmed()));
		} else {
			const QString reason = res.errorMessage.trimmed().isEmpty()
				? QStringLiteral("Unavailable")
				: res.errorMessage.trimmed();
			sections.push_back(QStringLiteral("### %1\n{\"available\":false,\"reason\":\"%2\"}")
				.arg(label, QString(reason).replace(QLatin1Char('"'), QLatin1Char('\''))));
		}
	}
	if (sections.isEmpty()) {
		return {};
	}
	return QStringLiteral("## Explicit User-Attached Context\n") + sections.join(QStringLiteral("\n\n"));
}

AgentMeetingContext AgentCoordinator::buildCurrentMeetingContext() const {
	return _meetingContext->overview();
}

SessionGenerationToken AgentCoordinator::currentGenerationToken() const {
	return _meetingContext->token(_sessionManager.authGeneration());
}

bool AgentCoordinator::isGenerationCurrent(const SessionGenerationToken &token) const {
	return _meetingContext->current(token, _sessionManager.authGeneration());
}

bool AgentCoordinator::isGenerationCurrentForScope(
		const SessionGenerationToken &token,
		AgentToolScope scope) const {
	if (!detail::AgentMeetingContextOwner::meetingScope(scope)) {
		return token.authGeneration == _sessionManager.authGeneration();
	}
	return token.coordinatorSession != 0 && isGenerationCurrent(token);
}

int AgentCoordinator::indexOfMessage(const QString &id) const {
	for (int i = 0; i < _messages.size(); ++i) {
		if (_messages[i].id == id) {
			return i;
		}
	}
	return -1;
}

int AgentCoordinator::indexOfPendingAction(const QString &actionId) const {
	for (int i = 0; i < _pendingActions.size(); ++i) {
		if (_pendingActions[i].actionId == actionId) {
			return i;
		}
	}
	return -1;
}

void AgentCoordinator::recordMeetingChatMessage(const QString &senderName, const QString &message, bool isLocal) {
	_meetingContext->recordChat(senderName, message, isLocal);
}

void AgentCoordinator::recordMeetingTranscript(const AgentMeetingTranscriptEntry &entry) {
	_meetingContext->recordTranscript(entry);
}

const QVector<AgentMeetingTranscriptEntry> &AgentCoordinator::recentTranscripts() const {
	return _meetingContext->transcripts();
}

void AgentCoordinator::updateTelemetrySnapshot(const QVariantMap &snapshot) {
	_meetingContext->updateTelemetry(snapshot);
}

bool AgentCoordinator::validateE2eeForAttachments(
		const QVector<AgentImageAttachment> &images,
		const QVector<AgentContextChip> &chips) {
	if (!isInMeeting() || !isEncryptedMeeting() || isE2eeContextAuthorized()) {
		return true;
	}
	if (!images.isEmpty()) {
		emit requestFailed(QCoreApplication::translate(
			"MeetingUI",
			"End-to-end encrypted meeting: please authorize AI sharing in the banner before sending images."));
		return false;
	}
	const bool hasMeetingChip = std::any_of(chips.cbegin(), chips.cend(),
		[](const AgentContextChip &chip) {
			return chip.kind == AgentContextChipKind::MeetingChat ||
				chip.kind == AgentContextChipKind::Telemetry ||
				chip.kind == AgentContextChipKind::Participants ||
				chip.kind == AgentContextChipKind::Transcript;
		});
	if (hasMeetingChip) {
		emit requestFailed(QCoreApplication::translate(
			"MeetingUI",
			"End-to-end encrypted meeting: please authorize AI sharing in the banner before attaching meeting context."));
		return false;
	}
	return true;
}

void AgentCoordinator::sendUserMessage(
		const QString &text,
		const QVector<AgentImageAttachment> &images,
		const QVector<AgentContextChip> &contextChips) {
	appendUserMessage(text, images, contextChips);
}

QString AgentCoordinator::submitUserMessage(
		const QString &text,
		const QVector<AgentImageAttachment> &images,
		const QVector<AgentContextChip> &contextChips,
		const QString &editingUserId) {
	if (!_sessions->available()) return {};
	const int index = editingUserId.isEmpty() ? -1 : indexOfMessage(editingUserId);
	if (!editingUserId.isEmpty() &&
		(index < 0 || _messages.at(index).role != AgentChatMessage::Role::User)) return {};

	// Composer submissions are all-or-nothing. The legacy send path still
	// accepts a filtered subset for its existing callers.
	QVector<AgentImageAttachment> combined;
	if (index >= 0) combined = _messages.at(index).images;
	if (!images.isEmpty()) {
		if (combined.size() + images.size() > kMaxAgentImagesPerMessage) {
			emit requestFailed(QCoreApplication::translate(
				"MeetingUI", "Up to %1 images can be attached per message.").arg(kMaxAgentImagesPerMessage));
			return {};
		}
		qint64 remaining = detail::AgentRequestHistory::maxImageBytes;
		for (const auto &image : combined) remaining -= image.encodedBytes.size();
		for (const auto &image : images) {
			if (!image.isValid() || image.encodedBytes.size() > remaining) {
				emit requestFailed(QCoreApplication::translate(
					"MeetingUI", "Check the selected images. The total size limit is 8 MiB."));
				return {};
			}
			remaining -= image.encodedBytes.size();
			combined.push_back(image);
		}
	}
	if (index < 0) return appendUserMessage(text, images, contextChips);
	QString committedId;
	restartFromUserIndex(index, &text, &contextChips, &combined, &committedId);
	return committedId;
}

QString AgentCoordinator::appendUserMessage(
		const QString &text,
		const QVector<AgentImageAttachment> &images,
		const QVector<AgentContextChip> &contextChips) {
	if (!_sessions->available()) return {};
	const QString trimmed = text.trimmed();
	QVector<AgentImageAttachment> validImages;
	validImages.reserve(std::min(static_cast<int>(images.size()), kMaxAgentImagesPerMessage));
	for (const auto &img : images) {
		if (!img.isValid()) {
			continue;
		}
		validImages.push_back(img);
		if (validImages.size() >= kMaxAgentImagesPerMessage) {
			break;
		}
	}

	QVector<AgentContextChip> validChips;
	QSet<int> seenChipKinds;
	for (const auto &chip : contextChips) {
		const int kindKey = static_cast<int>(chip.kind);
		if (seenChipKinds.contains(kindKey)) {
			continue;
		}
		seenChipKinds.insert(kindKey);
		validChips.push_back(chip);
	}

	if (trimmed.isEmpty() && validImages.isEmpty() && validChips.isEmpty()) {
		return {};
	}

	if (!isConfigured()) {
		const AgentEndpointDecision decision = evaluateAgentEndpoint(_profile.baseUrl);
		const QString err = !decision.allowed
			? decision.reason
			: QStringLiteral("Model name is required.");
		emit requestFailed(err);
		return {};
	}

	if (!validateE2eeForAttachments(validImages, validChips)) {
		return {};
	}

	const QPointer<AgentCoordinator> self(this);
	const auto turn = ++_conversationNonce;
	const auto revision = _chatRevision;
	const auto session = _sessions->activeId();
	const auto token = currentGenerationToken();
	const auto attachment = _meetingContext->attachment();
	const auto permission = permissionMode();
	const bool sharing = isE2eeContextAuthorized();
	const bool account = isAccountDataAuthorized();
	// Cancellation, follow-up changes and user-message publication all run
	// direct slots. Never let a replacement binding inherit this submission.
	const auto current = [&] {
		return self && turn == _conversationNonce && revision == _chatRevision &&
			session == _sessions->activeId() && attachment == _meetingContext->attachment() &&
			token == currentGenerationToken() && sharing == isE2eeContextAuthorized() &&
			account == isAccountDataAuthorized() && permission == permissionMode();
	};
	_toolDispatch.cancelContinuation();
	if (isStreaming()) {
		cancelActiveRequestWithReason(AgentChatMessage::Status::Cancelled,
			QStringLiteral("Replaced by a newer request."));
		if (!current()) return {};
	}
	publishFollowupChanges(_followups->clearSuggestions());
	if (!current()) return {};

	const auto secret = _secretStore.loadApiKey(_profile.id, _profile.keyStorage);
	if (secret.status == AgentSecretStore::Status::Corrupted) {
		const QString err = QStringLiteral("Saved API key could not be decrypted. Please re-enter it in Settings > Copilot.");
		emit requestFailed(err);
		return {};
	}

	AgentChatMessage userMsg;
	userMsg.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	userMsg.role = AgentChatMessage::Role::User;
	userMsg.content = trimmed;
	userMsg.images = validImages;
	userMsg.contextChips = validChips;
	userMsg.status = AgentChatMessage::Status::Complete;
	userMsg.timestamp = QDateTime::currentDateTime();
	_messages.push_back(userMsg);
	_sessions->trimMessages();

	constexpr int kMaxRetainedFullImageMessages = 10;
	int retainedImageMsgCount = 0;
	for (int i = _messages.size() - 1; i >= 0; --i) {
		if (_messages[i].images.isEmpty()) {
			continue;
		}
		++retainedImageMsgCount;
		if (retainedImageMsgCount > kMaxRetainedFullImageMessages) {
			for (auto &att : _messages[i].images) {
				QByteArray{}.swap(att.encodedBytes);
			}
		}
	}

	_sessions->sync(true);
	_history->schedule();
	emit messageAdded(userMsg);
	if (!current()) return userMsg.id;

	dispatchChatRequest(token, ChatBinding{secret.apiKey, revision, {}, {}}, 0);
	return userMsg.id;
}

bool AgentCoordinator::validateAndRecordFollowupClick(const AgentFollowupSuggestion &suggestion) {
	if (!_sessions->available()) return false;
	using Click = detail::AgentFollowupSession::Click;
	const auto result = _followups->recordClick(suggestion, buildFollowupToolFilter());
	if (result == Click::Denied) publishFollowupChanges(_followups->clearSuggestions());
	return result == Click::Accepted;
}

bool AgentCoordinator::sendFollowupMessage(const AgentFollowupSuggestion &suggestion) {
	if (!isConfigured() || isStreaming()) {
		return false;
	}
	if (!validateAndRecordFollowupClick(suggestion)) {
		return false;
	}
	sendUserMessage(suggestion.prompt, {}, {});
	return true;
}

bool AgentCoordinator::canRetryLastTurn() const {
	if (!_sessions->available() || isStreaming() || !isConfigured() || _messages.isEmpty()) {
		return false;
	}
	int lastUserIdx = -1;
	for (int i = _messages.size() - 1; i >= 0; --i) {
		if (_messages[i].role == AgentChatMessage::Role::User) {
			lastUserIdx = i;
			break;
		}
	}
	if (lastUserIdx < 0) {
		return false;
	}
	if (lastUserIdx == _messages.size() - 1) {
		return true;
	}
	const auto tailStatus = _messages.last().status;
	return tailStatus == AgentChatMessage::Status::Failed ||
		tailStatus == AgentChatMessage::Status::Cancelled;
}

bool AgentCoordinator::restartFromUserIndex(
		int userIndex,
		const QString *editedText,
		const QVector<AgentContextChip> *editedChips,
		const QVector<AgentImageAttachment> *editedImages,
		QString *committedId) {
	if (!_sessions->available() || isStreaming() || !isConfigured() ||
		userIndex < 0 || userIndex >= _messages.size() ||
		_messages[userIndex].role != AgentChatMessage::Role::User) {
		return false;
	}

	QVector<AgentContextChip> nextChips = editedChips
		? *editedChips
		: _messages[userIndex].contextChips;
	QVector<AgentContextChip> dedupedChips;
	QSet<int> seenChipKinds;
	for (const auto &chip : nextChips) {
		const int key = static_cast<int>(chip.kind);
		if (!seenChipKinds.contains(key)) {
			seenChipKinds.insert(key);
			dedupedChips.push_back(chip);
		}
	}

	const QString nextContent = editedText ? editedText->trimmed() : _messages[userIndex].content;
	const auto nextImages = editedImages ? *editedImages : _messages.at(userIndex).images;
	if (nextContent.isEmpty() && nextImages.isEmpty() && dedupedChips.isEmpty()) {
		return false;
	}

	if (!validateE2eeForAttachments(nextImages, dedupedChips)) {
		return false;
	}

	const auto revision = _chatRevision;
	const auto secret = _secretStore.loadApiKey(_profile.id, _profile.keyStorage);
	if (secret.status == AgentSecretStore::Status::Corrupted) {
		emit requestFailed(QStringLiteral("Saved API key could not be decrypted. Please re-enter it in Settings > Copilot."));
		return false;
	}

	const QPointer<AgentCoordinator> self(this);
	const auto turn = ++_conversationNonce;
	const auto session = _sessions->activeId();
	const auto token = currentGenerationToken();
	const auto attachment = _meetingContext->attachment();
	const auto permission = permissionMode();
	const bool sharing = isE2eeContextAuthorized();
	const bool account = isAccountDataAuthorized();
	const auto userId = _messages.at(userIndex).id;
	const bool editing = editedText || editedChips;
	// A direct slot can replace the conversation, start a different turn or
	// destroy the coordinator at every publication below.
	const auto sameMessage = [&] {
		return self && session == _sessions->activeId() &&
			userIndex < _messages.size() && _messages.at(userIndex).id == userId;
	};
	const auto current = [&] {
		return sameMessage() && turn == _conversationNonce && revision == _chatRevision &&
			attachment == _meetingContext->attachment() && token == currentGenerationToken() &&
			sharing == isE2eeContextAuthorized() && account == isAccountDataAuthorized() &&
			permission == permissionMode();
	};
	_toolDispatch.cancelContinuation();
	publishFollowupChanges(_followups->clearSuggestions());
	if (!current()) return false;
	expireAllPendingActions(QCoreApplication::translate("MeetingUI", "Turn retried."));
	if (!current()) return false;

	const auto removedIds = _sessions->restart(userIndex, editing, nextContent, dedupedChips, nextImages);
	if (committedId) *committedId = userId;
	_history->schedule();

	// A configuration or meeting change cancels the request, but the same
	// conversation still needs all notifications for the committed removals.
	if (editing) {
		const auto snapshot = _messages.at(userIndex);
		emit messageUpdated(snapshot);
		if (!sameMessage()) return false;
	}
	for (const auto &removedId : removedIds) {
		emit messageRemoved(removedId);
		if (!sameMessage()) return false;
	}

	if (!current()) return false;
	dispatchChatRequest(token, ChatBinding{secret.apiKey, revision, {}, {}}, 0);
	return true;
}

bool AgentCoordinator::retryLastTurn() {
	if (!canRetryLastTurn()) {
		return false;
	}
	int lastUserIdx = -1;
	for (int i = _messages.size() - 1; i >= 0; --i) {
		if (_messages[i].role == AgentChatMessage::Role::User) {
			lastUserIdx = i;
			break;
		}
	}
	return restartFromUserIndex(lastUserIdx, nullptr, nullptr);
}

bool AgentCoordinator::regenerateFromAssistantMessage(const QString &assistantMessageId) {
	if (isStreaming() || !isConfigured()) {
		return false;
	}
	const int assistantIdx = indexOfMessage(assistantMessageId);
	if (assistantIdx < 0) {
		return false;
	}
	int targetUserIdx = -1;
	for (int i = assistantIdx; i >= 0; --i) {
		if (_messages[i].role == AgentChatMessage::Role::User) {
			targetUserIdx = i;
			break;
		}
	}
	if (targetUserIdx < 0) {
		return false;
	}
	return restartFromUserIndex(targetUserIdx, nullptr, nullptr);
}

bool AgentCoordinator::editAndResendUserMessage(
		const QString &userMessageId,
		const QString &newText,
		const QVector<AgentContextChip> *overrideChips) {
	const int userIdx = indexOfMessage(userMessageId);
	if (userIdx < 0 || _messages[userIdx].role != AgentChatMessage::Role::User) {
		return false;
	}
	return restartFromUserIndex(userIdx, &newText, overrideChips);
}

AgentToolViewContext AgentCoordinator::buildToolViewContext(bool includeMeeting) const {
	AgentToolViewContext ctx;
	if (includeMeeting) _meetingContext->project(ctx);
	ctx.catalog = _catalog.data();
	ctx.contacts = _contacts.data();
	ctx.presence = _presence.data();
	ctx.callInvite = _callInvite.data();
	ctx.sessionManager = &_sessionManager;
	ctx.agentCoordinator = this;
	ctx.hostSettings = &_hostSettings;
	ctx.canUseCatalogTools = _sessionManager.isLoggedIn() && (_catalog != nullptr);
	ctx.canUseContactTools = _sessionManager.isLoggedIn() && (_contacts != nullptr || _callInvite != nullptr);
	ctx.canUseClientPrefTools = true;
	return ctx;
}

bool AgentCoordinator::invalidateChatBinding() {
	const QPointer<AgentCoordinator> self(this);
	const auto revision = ++_chatRevision;
	_toolDispatch.cancelContinuation();
	const auto reason = QCoreApplication::translate("MeetingUI", "Copilot service configuration changed.");
	// cancel() may synchronously complete an old lookup or submit a new
	// request under this profile. Revoke only the actions present now.
	const auto changes = commitExpiredActions(pendingActionIds(), reason);
	cancelActiveRequestWithReason(AgentChatMessage::Status::Cancelled, reason);
	if (self) publishToolActionChanges(changes);
	return self && revision == _chatRevision;
}

static QByteArray toolSignature(const QString &name, const QJsonObject &args) {
	return name.toUtf8() + '\0' + QJsonDocument(args).toJson(QJsonDocument::Compact);
}

void AgentCoordinator::dispatchChatRequest(
		const SessionGenerationToken &origin,
		ChatBinding binding,
		int toolRound) {
	if (binding.revision != _chatRevision || _chatRequest.active()) {
		return;
	}
	if (!isGenerationCurrent(origin)) {
		return;
	}
	// A continuation may be the first request built with meeting context.
	// Never replace a meeting generation already bound to this turn.
	const auto token = toolRound > 0 && origin.coordinatorSession == 0
		? currentGenerationToken() : origin;

	AgentChatRequest req;
	req.profile = _profile;
	req.apiKey = binding.key;
	req.mode = _chatMode;
	req.stream = (_profile.protocol != AgentProtocolDialect::CustomWebhookJson);
	req.enableFollowupExtraction = true;
	req.responseLanguage = resolveEffectiveResponseLanguage(_hostSettings);
	req.includeLocalTimeContext = true;

	const auto caps = resolveModelCapabilities(_profile.model);
	auto history = detail::AgentRequestHistory::plan(
		_messages, qBound(2, _profile.maxContextMessages, 64), toolRound, caps.supportsVision);
	req.messages = std::move(history.messages);
	const bool simplePrompt = history.simplePrompt;
	const bool allowToolCalls = !simplePrompt && toolRound < kMaxToolRounds;
	req.finalAnswerOnly = !allowToolCalls;
	req.toolBudgetExhausted = !simplePrompt && toolRound >= kMaxToolRounds;
	if (!history.contextChips.isEmpty()) {
		req.explicitContextPrompt = buildExplicitContextBlock(history.contextChips);
	}

	const AgentToolViewContext viewCtx = buildToolViewContext();
	if (!simplePrompt && _sendMeetingContext && viewCtx.canShareMeetingData) {
		req.meetingContext = viewCtx.meetingOverview;
	}
	// Claude requires tool definitions whenever messages contain tool_use/tool_result blocks;
	// omit them on fresh simple prompts and disable new calls via tool_choice: none when retained.
	const bool needsToolDefinitions = allowToolCalls ||
		(_profile.protocol == AgentProtocolDialect::AnthropicMessagesSse && history.hasTypedTools);
	if (needsToolDefinitions && (viewCtx.canShareMeetingData || viewCtx.canUseCatalogTools ||
			viewCtx.canUseContactTools || viewCtx.canUseClientPrefTools) &&
		(_profile.protocol == AgentProtocolDialect::OpenAiChatCompletionsSse ||
		 _profile.protocol == AgentProtocolDialect::OpenAiResponsesSse ||
		 _profile.protocol == AgentProtocolDialect::AnthropicMessagesSse ||
		 _profile.protocol == AgentProtocolDialect::GoogleGeminiSse)) {
		QVector<AgentToolDefinition> defs = _toolRegistry.toolDefinitions(viewCtx);
		if (_chatMode == AgentChatMode::Ask) {
			defs.erase(std::remove_if(defs.begin(), defs.end(), [](const AgentToolDefinition &def) {
				return def.risk != AgentToolRisk::ReadOnly;
			}), defs.end());
		}
		req.tools = std::move(defs);
	}

	AgentChatMessage assistantMsg;
	assistantMsg.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	assistantMsg.role = AgentChatMessage::Role::Assistant;
	assistantMsg.content.clear();
	assistantMsg.status = AgentChatMessage::Status::Streaming;
	assistantMsg.timestamp = QDateTime::currentDateTime();
	_messages.push_back(assistantMsg);
	const auto nonce = _chatRequest.start(assistantMsg.id, token.coordinatorSession != 0);
	const QPointer<AgentCoordinator> self(this);
	_responseStream = std::make_unique<detail::AgentResponseStream>(
		token, allowToolCalls, _profile.enableSemanticFollowups);
	emit messageAdded(assistantMsg);
	if (!self || !_chatRequest.owns(nonce)) return;
	if (binding.revision != _chatRevision || !isGenerationCurrent(token)) {
		cancelActiveRequestWithReason(AgentChatMessage::Status::Cancelled,
			QStringLiteral("Session changed before completion."));
		return;
	}

	auto *handle = _transport->sendChat(req, this);
	if (!self || !_chatRequest.owns(nonce)) {
		if (handle) {
			handle->deleteLater();
			handle->cancel();
		}
		return;
	}
	_chatRequest.attach(handle);
	const auto receive = [this, nonce](const AgentStreamDelta &delta) {
		if (!_chatRequest.receiving(nonce) || !_responseStream || !isGenerationCurrent(_responseStream->token())) return;
		if (_responseStream->append(delta) && !_deltaFlushTimer.isActive()) _deltaFlushTimer.start();
	};

	const auto finish =
		[this, self, nonce, token, binding, toolRound](bool success, QString safeError) {
			if (!_chatRequest.finishTransport(nonce)) return;
			if (!self || !_chatRequest.owns(nonce) || !_responseStream) return;
			_deltaFlushTimer.stop();
			_responseStream->finishText();
			flushPendingDeltas();
			if (!self || !_chatRequest.owns(nonce)) return;
			const int idx = indexOfMessage(_chatRequest.messageId());
			if (!isGenerationCurrent(token) || binding.revision != _chatRevision) {
				cancelActiveRequestWithReason(AgentChatMessage::Status::Cancelled,
					QStringLiteral("Session changed before completion."));
				return;
			}

			auto stream = std::move(_responseStream);
			auto result = stream->takeResult();
			// Validate the whole response before publishing any declaration or
			// dispatching a valid prefix of a conflicting batch.
			if (success && result.calls.size() > 1) {
				auto batch = detail::collectToolCalls(result.calls);
				if (batch) {
					result.calls = std::move(batch->calls);
				} else {
					success = false;
					safeError = QCoreApplication::translate("MeetingUI", "Request failed");
				}
			}
			const auto &completedCalls = result.calls;

			if (idx >= 0) {
				stream->finishThinking(_messages[idx]);
				if (success && completedCalls.isEmpty() && _messages[idx].content.trimmed().isEmpty()) {
					_messages[idx].status = AgentChatMessage::Status::Failed;
					_messages[idx].errorMessage = QCoreApplication::translate(
						"MeetingUI", "The model returned an empty response.");
				} else if (success) {
					_messages[idx].status = AgentChatMessage::Status::Complete;
					if (!result.thinking.isEmpty()) {
						_messages[idx].thinkingBlocks = std::move(result.thinking);
					}
					if (!completedCalls.isEmpty()) {
						_messages[idx].toolCalls = completedCalls;
					} else {
						_messages[idx].followups = _followups->generate(
							idx, std::move(result.followups), buildFollowupToolFilter());
					}
				} else {
					_messages[idx].status = AgentChatMessage::Status::Failed;
					_messages[idx].errorMessage = safeError;
				}
				const auto snapshot = _messages.at(idx);
				emit messageUpdated(snapshot);
				if (!self || !_chatRequest.owns(nonce)) return;
			}
			_sessions->sync(true);
			_history->schedule();
			if (success && !completedCalls.isEmpty()) {
				handleCompletedToolCalls(token, binding, toolRound, completedCalls);
				return;
			}

			_chatRequest.complete();
			emit streamingStateChanged(false);
			if (self && nonce == _chatRequest.nonce() && !success && !safeError.isEmpty()) {
				emit requestFailed(safeError);
			}
		};
	if (!handle) {
		finish(false, QStringLiteral("Failed to create network request."));
		return;
	}
	connect(handle, &AgentRequestHandle::deltaReceived, this, receive);
	connect(handle, &AgentRequestHandle::finished, this, finish);
	connect(handle, &QObject::destroyed, this, [finish] {
		finish(false, QStringLiteral("Agent request ended before completion."));
	});
	emit streamingStateChanged(true);
}

static bool waitingOnSchedule(const MeetingCatalogController &catalog, bool history) {
	return (!catalog.upcomingState().hasSnapshot && catalog.upcomingState().refreshing) ||
		(history && !catalog.historyState().hasSnapshot && catalog.historyState().refreshing);
}

static void refreshMissingSchedule(QPointer<MeetingCatalogController> catalog, bool history) {
	if (catalog && !catalog->upcomingState().hasSnapshot && !catalog->upcomingState().refreshing) {
		catalog->refreshUpcoming();
	}
	if (catalog && history && !catalog->historyState().hasSnapshot && !catalog->historyState().refreshing) {
		catalog->refreshHistory();
	}
}

void AgentCoordinator::handleCompletedToolCalls(
		const SessionGenerationToken &token,
		ChatBinding binding,
		int toolRound,
		const QVector<AgentToolCall> &toolCalls,
		bool allowCatalogPrefetch) {
	const auto nonce = _chatRequest.nonce();
	const auto turn = _conversationNonce;
	const QPointer<AgentCoordinator> self(this);
	const auto current = [&] {
		if (!self || !_chatRequest.owns(nonce)) return false;
		if (turn == _conversationNonce && binding.revision == _chatRevision && isGenerationCurrent(token)) return true;
		cancelActiveRequestWithReason(AgentChatMessage::Status::Cancelled,
			QStringLiteral("Session changed before completion."));
		return false;
	};
	if (!current()) return;
	const auto hostAssistantId = _chatRequest.messageId();

	const bool canAutoPrefetchCatalog = allowCatalogPrefetch &&
		(_permissionMode != AgentPermissionMode::ConfirmAll) && isAccountDataAuthorized();
	if (canAutoPrefetchCatalog && _catalog) {
		bool needsSchedule = false;
		bool history = false;
		for (const auto &call : toolCalls) {
			QJsonObject args;
			QString error;
			if (call.name == QStringLiteral("list_scheduled_meetings") &&
				MeetingToolRegistry::parseToolArguments(call.argumentsJson, args, error) &&
				!binding.reads.contains(toolSignature(call.name, args))) {
				needsSchedule = true;
				history |= args.value(QStringLiteral("include_history")).toBool();
			}
		}
		if (needsSchedule && (!_catalog->upcomingState().hasSnapshot ||
				(history && !_catalog->historyState().hasSnapshot))) {
			const QPointer<MeetingCatalogController> catalog = _catalog;
			refreshMissingSchedule(catalog, history);
			if (!current()) return;
			if (!catalog || catalog != _catalog) {
				handleCompletedToolCalls(token, binding, toolRound, toolCalls, false);
				return;
			}
			const auto resume = [this, catalog, nonce, token, binding, toolRound, toolCalls, history] {
				if (!_chatRequest.owns(nonce) || !catalog || _catalog != catalog ||
					waitingOnSchedule(*catalog, history) || !_chatRequest.resumeSchedule(nonce)) {
					return;
				}
				// The tool reports an error if refresh failed or was invalidated.
				handleCompletedToolCalls(token, binding, toolRound, toolCalls, false);
			};
			_chatRequest.waitForSchedule({
				connect(catalog, &MeetingCatalogController::upcomingChanged, this, resume),
				connect(catalog, &MeetingCatalogController::historyChanged, this, resume),
			});
			resume();
			return;
		}
	}

	bool executedReadOnly = false;
	QStringList roundActionIds;
	QSet<QByteArray> roundSeen;

	QVector<AgentResponsePart> toolParts;
	QVector<AgentChatMessage> toolMessages;
	QVector<AgentPendingToolAction> pending;
	toolParts.reserve(toolCalls.size());
	toolMessages.reserve(toolCalls.size());

	for (const auto &rawCall : toolCalls) {
		if (!current()) return;
		const QString callId = rawCall.id.trimmed().isEmpty()
			? QUuid::createUuid().toString(QUuid::WithoutBraces)
			: rawCall.id;

		AgentChatMessage toolMsg;
		toolMsg.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
		toolMsg.role = AgentChatMessage::Role::Tool;
		toolMsg.toolCallId = callId;
		toolMsg.toolName = rawCall.name;
		toolMsg.status = AgentChatMessage::Status::Complete;
		toolMsg.timestamp = QDateTime::currentDateTime();

		const auto def = _toolRegistry.findTool(rawCall.name);
		if (!def.has_value()) {
			toolMsg.content = QStringLiteral("{\"ok\":false,\"error\":\"Unknown meeting tool.\"}");
			toolMessages.push_back(std::move(toolMsg));
			const auto pres = MeetingToolRegistry::describeToolInvocation(rawCall.name, {}, false);
			AgentResponsePart part;
			part.type = AgentResponsePart::Type::ToolInvocation;
			part.toolCallId = callId;
			part.toolName = rawCall.name;
			part.invocationMessage = pres.invocationMessage;
			part.pastTenseMessage = pres.pastTenseMessage;
			part.argumentsJson = rawCall.argumentsJson;
			part.resultSummary = QStringLiteral("Unknown meeting tool.");
			part.isReadOnly = false;
			part.toolState = AgentResponsePart::ToolState::Failed;
			toolParts.push_back(std::move(part));
			executedReadOnly = true;
			continue;
		}

		QJsonObject args;
		QString argErr;
		QByteArray signature;
		if (!_meetingContext->permitsCall(token, *def)) {
			argErr = QStringLiteral("Meeting tool unavailable for a request sent outside a meeting.");
		} else if (MeetingToolRegistry::parseToolArguments(rawCall.argumentsJson, args, argErr)) {
			signature = toolSignature(rawCall.name, args);
			const auto &calls = def->risk == AgentToolRisk::ReadOnly ? binding.reads : binding.writes;
			if (calls.contains(signature) || roundSeen.contains(signature)) {
				argErr = QStringLiteral("Duplicate tool call blocked. Use the previous result.");
			}
		} else if (argErr.isEmpty()) {
			argErr = QStringLiteral("Invalid tool arguments.");
		}
		if (!argErr.isEmpty()) {
			QJsonObject errObj;
			errObj.insert(QStringLiteral("ok"), false);
			errObj.insert(QStringLiteral("error"), argErr);
			toolMsg.content = QString::fromUtf8(QJsonDocument(errObj).toJson(QJsonDocument::Compact));
			toolMessages.push_back(std::move(toolMsg));
			_followups->recordToolResult(
				rawCall.name,
				rawCall.argumentsJson.toStdString(),
				toolMessages.last().content);
			const auto pres = MeetingToolRegistry::describeToolInvocation(rawCall.name, {}, false);
			AgentResponsePart part;
			part.type = AgentResponsePart::Type::ToolInvocation;
			part.toolCallId = callId;
			part.toolName = rawCall.name;
			part.invocationMessage = pres.invocationMessage;
			part.pastTenseMessage = pres.pastTenseMessage;
			part.argumentsJson = rawCall.argumentsJson;
			part.resultSummary = argErr;
			part.isReadOnly = (def->risk == AgentToolRisk::ReadOnly);
			part.toolState = AgentResponsePart::ToolState::Failed;
			toolParts.push_back(std::move(part));
			executedReadOnly = true;
			continue;
		}

		roundSeen.insert(signature);
		const bool requiresCrossDomainAuth = isCrossDomainAccountScope(def->scope) && !isAccountDataAuthorized();
		if (def->risk == AgentToolRisk::ReadOnly &&
			_permissionMode != AgentPermissionMode::ConfirmAll &&
			!requiresCrossDomainAuth) {
			const AgentToolResult res = _toolRegistry.executeReadOnly(rawCall.name, args,
				buildToolViewContext(token.coordinatorSession != 0 && isE2eeContextAuthorized()));
			if (!current()) return;
			if (res.success) {
				binding.reads.insert(signature);
			}
			toolMsg.content = res.content;
			toolMessages.push_back(std::move(toolMsg));
			_followups->recordToolResult(
				rawCall.name,
				QJsonDocument(args).toJson(QJsonDocument::Compact).toStdString(),
				res.content);
			const auto pres = MeetingToolRegistry::describeToolInvocation(rawCall.name, args, res.success);
			AgentResponsePart part;
			part.type = AgentResponsePart::Type::ToolInvocation;
			part.toolCallId = callId;
			part.toolName = rawCall.name;
			part.invocationMessage = pres.invocationMessage;
			part.pastTenseMessage = pres.pastTenseMessage;
			part.argumentsJson = QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
			part.resultSummary = res.success
				? extractToolResultSummary(res.content)
				: (res.errorMessage.isEmpty() ? extractToolResultSummary(res.content) : res.errorMessage);
			part.isReadOnly = true;
			part.toolState = res.success
				? AgentResponsePart::ToolState::Completed
				: AgentResponsePart::ToolState::Failed;
			toolParts.push_back(std::move(part));
			executedReadOnly = true;
			continue;
		}

		PreparedPendingAction prepared;
		QString descErr;
		if (def->risk == AgentToolRisk::ReadOnly) {
			const auto pres = MeetingToolRegistry::describeToolInvocation(rawCall.name, args, true);
			prepared.title = pres.invocationMessage.isEmpty() ? rawCall.name : pres.invocationMessage;
			const QString argsCompact = QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
			if (requiresCrossDomainAuth && _permissionMode != AgentPermissionMode::ConfirmAll) {
				const QString baseDesc = QCoreApplication::translate(
					"MeetingUI",
					"Allow Copilot to read account schedule and contacts data in this conversation.");
				prepared.summary = (argsCompact.isEmpty() || argsCompact == QStringLiteral("{}"))
					? baseDesc
					: QStringLiteral("%1 (%2)").arg(baseDesc, argsCompact);
			} else {
				prepared.summary = (argsCompact.isEmpty() || argsCompact == QStringLiteral("{}"))
					? QCoreApplication::translate("MeetingUI", "Read-only query requiring confirmation under current permission mode.")
					: argsCompact;
			}
			prepared.normalizedArgs = args;
		} else if (!_toolRegistry.preparePendingAction(rawCall.name, args, buildToolViewContext(), prepared, descErr)) {
			if (!current()) return;
			QJsonObject errObj;
			errObj.insert(QStringLiteral("ok"), false);
			errObj.insert(QStringLiteral("error"), descErr);
			toolMsg.content = QString::fromUtf8(QJsonDocument(errObj).toJson(QJsonDocument::Compact));
			toolMessages.push_back(std::move(toolMsg));
			_followups->recordToolResult(
				rawCall.name,
				rawCall.argumentsJson.toStdString(),
				toolMessages.last().content);
			const auto pres = MeetingToolRegistry::describeToolInvocation(rawCall.name, args, false);
			AgentResponsePart part;
			part.type = AgentResponsePart::Type::ToolInvocation;
			part.toolCallId = callId;
			part.toolName = rawCall.name;
			part.invocationMessage = pres.invocationMessage;
			part.pastTenseMessage = pres.pastTenseMessage;
			part.argumentsJson = QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
			part.resultSummary = descErr;
			part.isReadOnly = false;
			part.toolState = AgentResponsePart::ToolState::Failed;
			toolParts.push_back(std::move(part));
			executedReadOnly = true;
			continue;
		}

		AgentPendingToolAction action;
		action.actionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
		action.toolCallId = callId;
		action.toolName = rawCall.name;
		action.title = prepared.title;
		action.summary = prepared.summary;
		action.arguments = prepared.normalizedArgs;
		action.scope = def->scope;
		action.concurrencyGroup = def->concurrencyGroup;
		action.generationToken = token;
		if (!detail::AgentMeetingContextOwner::bindsMeeting(action)) {
			action.generationToken.coordinatorSession = 0;
			action.generationToken.nativeRoomGeneration = 0;
		}
		action.status = AgentPendingActionStatus::Pending;
		action.createdAt = QDateTime::currentDateTime();

		toolMsg.pendingActionId = action.actionId;
		toolMsg.content = QStringLiteral("{\"ok\":true,\"status\":\"awaiting_user_confirmation\",\"actionId\":\"%1\"}")
			.arg(action.actionId);
		toolMessages.push_back(std::move(toolMsg));

		const auto pres = MeetingToolRegistry::describeToolInvocation(rawCall.name, prepared.normalizedArgs, true);
		AgentResponsePart part;
		part.type = AgentResponsePart::Type::ToolInvocation;
		part.toolCallId = callId;
		part.toolName = rawCall.name;
		part.invocationMessage = pres.invocationMessage;
		part.pastTenseMessage = prepared.title;
		part.argumentsJson = QString::fromUtf8(QJsonDocument(prepared.normalizedArgs).toJson(QJsonDocument::Compact));
		part.resultSummary = prepared.summary;
		part.actionId = action.actionId;
		part.isReadOnly = (def->risk == AgentToolRisk::ReadOnly);
		part.toolState = AgentResponsePart::ToolState::WaitingForConfirmation;
		toolParts.push_back(std::move(part));

		roundActionIds.push_back(action.actionId);
		pending.push_back(std::move(action));
	}

	if (!current()) return;
	// Commit all messages, cards and continuation state before any direct Qt
	// slot can synchronously approve, cancel or start a different request.
	_messages += toolMessages;
	_pendingActions += pending;
	_sessions->trimMessages();
	const int hostIdx = indexOfMessage(hostAssistantId);
	if (hostIdx >= 0) _messages[hostIdx].parts += toolParts;
	if (!pending.isEmpty()) {
		_toolDispatch.beginRound(turn, token, binding, toolRound, executedReadOnly, roundActionIds);
	}
	_chatRequest.complete();
	_sessions->sync(true);
	_history->schedule();

	const auto sameTurn = [&] {
		return self && turn == _conversationNonce && nonce == _chatRequest.nonce() &&
			binding.revision == _chatRevision;
	};
	if (hostIdx >= 0 && !toolParts.isEmpty()) {
		const auto snapshot = _messages.at(hostIdx);
		emit messageUpdated(snapshot);
	}
	// A direct slot may stop the turn after complete() has released the request.
	// Only a replacement request takes over responsibility for the streaming state.
	if (!self || nonce != _chatRequest.nonce()) return;
	if (!pending.isEmpty() || !sameTurn()) emit streamingStateChanged(false);
	for (const auto &action : pending) {
		if (!sameTurn()) return;
		const auto index = indexOfPendingAction(action.actionId);
		if (index >= 0 && _pendingActions[index].status == AgentPendingActionStatus::Pending) {
			emit pendingActionAdded(action);
		}
	}
	if (!sameTurn() || !pending.isEmpty()) return;
	if (executedReadOnly && toolRound < kMaxToolRounds && isGenerationCurrent(token)) {
		dispatchChatRequest(token, std::move(binding), toolRound + 1);
	} else {
		emit streamingStateChanged(false);
	}
}

void AgentCoordinator::resolvePendingActionInRound(
		const QString &actionId,
		bool approved,
		bool succeeded,
		bool isMeetingTransitionSuccess,
		const QString &localSummaryMessage) {
	const auto idx = indexOfPendingAction(actionId);
	if (idx < 0 || !_toolDispatch.belongsToRound(actionId)) return;
	const auto &action = _pendingActions.at(idx);
	auto decision = _toolDispatch.settle(_conversationNonce, actionId, approved, succeeded,
		isMeetingTransitionSuccess, _toolRegistry.isReadOnlyTool(action.toolName),
		toolSignature(action.toolName, action.arguments), localSummaryMessage);
	if (!decision || decision->binding.revision != _chatRevision || !isGenerationCurrent(decision->token)) return;
	if (decision->nextRound) {
		dispatchChatRequest(decision->token, std::move(decision->binding), decision->nextRound);
		return;
	}

	const auto turn = _conversationNonce;
	const QPointer<AgentCoordinator> self(this);
	for (const auto &summary : decision->summaries) {
		if (!self || turn != _conversationNonce || decision->binding.revision != _chatRevision ||
				!isGenerationCurrent(decision->token)) return;
		AgentChatMessage done;
		done.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
		done.role = AgentChatMessage::Role::Assistant;
		done.content = summary;
		AgentResponsePart part;
		part.type = AgentResponsePart::Type::Markdown;
		part.text = summary;
		done.parts.push_back(std::move(part));
		done.status = AgentChatMessage::Status::Complete;
		done.timestamp = QDateTime::currentDateTime();
		_messages.push_back(std::move(done));
		_sessions->trimMessages();
		_messages.last().followups = _followups->generate(_messages.size() - 1, {}, buildFollowupToolFilter());
		_sessions->sync(true);
		_history->schedule();
		const auto snapshot = _messages.last();
		emit messageAdded(snapshot);
	}
}

bool AgentCoordinator::approvePendingAction(const QString &actionId) {
	if (!_sessions->available()) return false;
	const int idx = indexOfPendingAction(actionId);
	if (idx < 0 || _pendingActions[idx].status != AgentPendingActionStatus::Pending) return false;

	// A host bridge, backend or direct signal can replace the entire conversation.
	// Do not hold a vector reference (including the caller's actionId) across it.
	auto action = _pendingActions.at(idx);
	const auto id = action.actionId;
	const QPointer<AgentCoordinator> self(this);
	if (!_meetingContext->accepts(action, _sessionManager.authGeneration())) {
		expireActionsByIds({id}, QCoreApplication::translate(
			"MeetingUI", "Action expired because the meeting or account session changed."));
		return false;
	}
	if (!_toolRegistry.isToolAvailable(action.toolName, buildToolViewContext())) {
		action.status = AgentPendingActionStatus::Failed;
		action.resultMessage = QCoreApplication::translate(
			"MeetingUI", "Action is no longer available in the current meeting or permission state.");
		const QJsonObject status{{QStringLiteral("ok"), false}, {QStringLiteral("status"), QStringLiteral("failed")},
			{QStringLiteral("error"), action.resultMessage}};
		const auto pres = MeetingToolRegistry::describeToolInvocation(action.toolName, action.arguments, false);
		projectToolAction(action, QString::fromUtf8(QJsonDocument(status).toJson(QJsonDocument::Compact)),
			AgentResponsePart::ToolState::Failed, pres.pastTenseMessage);
		if (self) resolvePendingActionInRound(id, false, false, false, {});
		return false;
	}

	if (!_toolDispatch.reserve(action, _sessions->activeId())) return false;
	action.status = AgentPendingActionStatus::Approved;
	_pendingActions[idx].status = action.status;
	const auto stillOwned = [&] { return self && _toolDispatch.owns(id, _sessions->activeId()); };
	const auto showRunning = [&](const QString &text) {
		action.resultMessage = text;
		const auto pres = MeetingToolRegistry::describeToolInvocation(action.toolName, action.arguments, true);
		projectToolAction(action, {}, AgentResponsePart::ToolState::Running, pres.invocationMessage);
	};
	if (_toolRegistry.isReadOnlyTool(action.toolName)) {
		const bool grantSessionAuth = isCrossDomainAccountScope(action.scope) &&
			_permissionMode != AgentPermissionMode::ConfirmAll;
		if (grantSessionAuth) {
			authorizeAccountDataForCurrentSession(true);
			if (!stillOwned() || !isAccountDataAuthorized()) return false;
		}
		const auto grant = _accountDataAuthNonce;
		const auto catalog = _catalog;
		const bool history = action.arguments.value(QStringLiteral("include_history")).toBool();
		const bool loadSchedule = action.toolName == QStringLiteral("list_scheduled_meetings") && catalog;
		const auto read = [self, action, grant, grantSessionAuth, catalog, history, loadSchedule]() {
			const auto &id = action.actionId;
			if (!self || !self->_toolDispatch.owns(id, self->_sessions->activeId())) return false;
			if (grantSessionAuth && (grant != self->_accountDataAuthNonce || !self->isAccountDataAuthorized())) {
				self->expireActionsByIds({id}, QCoreApplication::translate("MeetingUI", "Account data access was revoked."));
				return false;
			}
			if (loadSchedule && (!catalog || self->_catalog != catalog || waitingOnSchedule(*catalog, history))) {
				return false;
			}
			if (!self->_meetingContext->accepts(action, self->_sessionManager.authGeneration())) {
				self->expireActionsByIds({id}, QCoreApplication::translate(
					"MeetingUI", "Action expired because the meeting or account session changed."));
				return false;
			}
			ToolExecutionOutcome outcome;
			outcome.toolResult = self->_toolRegistry.executeReadOnly(
				action.toolName, action.arguments, self->buildToolViewContext(
					action.generationToken.coordinatorSession != 0 && self->isE2eeContextAuthorized()));
			outcome.uiStatusMessage = outcome.toolResult.success
				? extractToolResultSummary(outcome.toolResult.content)
				: outcome.toolResult.errorMessage;
			return self && self->finalizeActionOutcome(id, outcome);
		};
		if (loadSchedule) {
			refreshMissingSchedule(catalog, history);
			if (!stillOwned() || !catalog || _catalog != catalog) return false;
			if (waitingOnSchedule(*catalog, history)) {
				_toolDispatch.waitForSchedule(id, {
					connect(catalog, &MeetingCatalogController::upcomingChanged, this, read),
					connect(catalog, &MeetingCatalogController::historyChanged, this, read),
				});
				showRunning(QCoreApplication::translate("MeetingUI", "Loading scheduled meetings..."));
				return true;
			}
		}
		return read();
	}

	AgentToolExecuteContext execCtx;
	execCtx.meeting = attachedMeeting();
	execCtx.catalog = _catalog.data();
	execCtx.contacts = _contacts.data();
	execCtx.callInvite = _callInvite.data();
	execCtx.sessionManager = &_sessionManager;
	execCtx.agentCoordinator = this;
	execCtx.hostSettings = &_hostSettings;
	execCtx.completeAsync = [self, id](const ToolExecutionOutcome &result) {
		if (self) self->finalizeActionOutcome(id, result);
	};
	execCtx.canContinueAction = [self, id, session = _sessions->activeId(), revision = _chatRevision,
			auth = _sessionManager.authGeneration(), contacts = _contacts] {
		return self && self->_sessions->available() && self->_sessions->activeId() == session &&
			self->_chatRevision == revision && self->_sessionManager.authGeneration() == auth &&
			contacts && self->_contacts == contacts &&
			self->_toolDispatch.owns(id, session);
	};
	const auto outcome = _toolRegistry.executeConfirmedActionWithOutcome(action.toolName, action.arguments, execCtx);
	if (!stillOwned()) return false;
	if (action.concurrencyGroup == AgentConcurrencyGroup::CatalogWrite && outcome.toolResult.success) {
		if (!outcome.asyncInFlight || !_catalog || !_catalog->lastWriteResult().inFlight) {
			return finalizeCatalogAction(id);
		}
		_toolDispatch.awaitCatalogWrite(id);
	}
	if (outcome.asyncInFlight && outcome.toolResult.success) {
		showRunning(outcome.uiStatusMessage.isEmpty()
			? QCoreApplication::translate("MeetingUI", "Submitting request...") : outcome.uiStatusMessage);
		return true;
	}
	return finalizeActionOutcome(id, outcome);
}

bool AgentCoordinator::acceptsActionReceipt(const AgentPendingToolAction &action) const {
	const auto auth = _sessionManager.authGeneration();
	if (_meetingContext->accepts(action, auth)) return true;
	// A locally submitted leave/end request itself retires the meeting.
	// Its receipt belongs to the original account and chat, and cannot
	// approve an unsubmitted card or resume the old meeting's conversation.
	return action.status == AgentPendingActionStatus::Approved &&
		action.toolName == QStringLiteral("leave_meeting") &&
		action.generationToken.authGeneration == auth && _sessions->available() &&
		_toolDispatch.owns(action.actionId, _sessions->activeId());
}

bool AgentCoordinator::finalizeActionOutcome(const QString &actionId, const ToolExecutionOutcome &outcome) {
	if (!_toolDispatch.owns(actionId, _sessions->activeId())) return false;
	const int idx = indexOfPendingAction(actionId);
	if (idx < 0 || _pendingActions[idx].status != AgentPendingActionStatus::Approved) return false;
	auto action = _pendingActions.at(idx);
	if (!acceptsActionReceipt(action)) {
		expireActionsByIds({action.actionId}, QCoreApplication::translate(
			"MeetingUI", "Action expired because the meeting or account session changed."));
		return false;
	}

	const auto &res = outcome.toolResult;
	const auto projection = detail::AgentActionReceipt::project(action, outcome);
	if (!projection.submittedOnly && _toolDispatch.belongsToRound(action.actionId)) {
		_followups->recordToolResult(
			action.toolName,
			QJsonDocument(action.arguments).toJson(QJsonDocument::Compact).toStdString(),
			res.content);
	}
	const QPointer<AgentCoordinator> self(this);
	projectToolAction(action, res.content, projection.state, projection.pastTenseMessage);
	if (self) {
		resolvePendingActionInRound(action.actionId, true, res.success,
			action.concurrencyGroup == AgentConcurrencyGroup::MeetingTransition && res.success,
			res.success ? outcome.assistantFollowupMessage : QString());
	}
	return res.success;
}

void AgentCoordinator::onCatalogWriteStateChanged() {
	const auto id = _toolDispatch.catalogWrite();
	if (_catalog && !_catalog->lastWriteResult().inFlight && !id.isEmpty()) finalizeCatalogAction(id);
}

bool AgentCoordinator::finalizeCatalogAction(const QString &actionId) {
	const int idx = indexOfPendingAction(actionId);
	if (idx < 0 || !_toolDispatch.owns(actionId, _sessions->activeId())) return false;
	auto action = _pendingActions.at(idx);
	ToolExecutionOutcome outcome;
	outcome.toolResult.toolName = action.toolName;
	if (!_catalog || !_catalog->lastWriteResult().success) {
		auto error = _catalog ? _catalog->lastWriteResult().error.message
			: QCoreApplication::translate("MeetingUI", "Meeting catalog is unavailable.");
		if (error.isEmpty()) error = QCoreApplication::translate("MeetingUI", "Operation failed.");
		const QJsonObject status{{QStringLiteral("ok"), false}, {QStringLiteral("status"), QStringLiteral("failed")},
			{QStringLiteral("error"), error}};
		outcome.toolResult.success = false;
		outcome.toolResult.content = QString::fromUtf8(QJsonDocument(status).toJson(QJsonDocument::Compact));
		outcome.toolResult.errorMessage = error;
		return finalizeActionOutcome(actionId, outcome);
	}
	const auto &writeRes = _catalog->lastWriteResult();
	QString assistantSummary;
	if (action.toolName == QStringLiteral("schedule_meeting")) {
		action.resultMessage = QCoreApplication::translate("MeetingUI", "Scheduled (ID: %1).").arg(writeRes.meetingId);
		assistantSummary = MeetingToolRegistry::formatScheduledMeetingCompletionSummary(
			action.arguments,
			writeRes.meetingId);
	} else if (action.toolName == QStringLiteral("update_scheduled_meeting")) {
		action.resultMessage = QCoreApplication::translate("MeetingUI", "Meeting updated and schedule list refreshed.");
		assistantSummary = QCoreApplication::translate(
			"MeetingUI",
			"Scheduled meeting %1 has been updated, and the schedule list has been refreshed.")
			.arg(writeRes.meetingId);
	} else if (action.toolName == QStringLiteral("cancel_scheduled_meeting")) {
		action.resultMessage = QCoreApplication::translate("MeetingUI", "Meeting cancelled and schedule list refreshed.");
		assistantSummary = QCoreApplication::translate(
			"MeetingUI",
			"Scheduled meeting %1 has been cancelled, and the schedule list has been refreshed.")
			.arg(writeRes.meetingId);
	} else {
		action.resultMessage = QCoreApplication::translate("MeetingUI", "Executed.");
	}

	QJsonObject okObj;
	okObj.insert(QStringLiteral("ok"), true);
	okObj.insert(QStringLiteral("status"), QStringLiteral("executed"));
	if (!writeRes.meetingId.isEmpty()) {
		okObj.insert(QStringLiteral("meetingId"), writeRes.meetingId);
	}
	okObj.insert(QStringLiteral("summary"), action.resultMessage);
	outcome.toolResult.success = true;
	outcome.toolResult.content = QString::fromUtf8(QJsonDocument(okObj).toJson(QJsonDocument::Compact));
	outcome.uiStatusMessage = action.resultMessage;
	outcome.assistantFollowupMessage = assistantSummary;
	return finalizeActionOutcome(actionId, outcome);
}

bool AgentCoordinator::rejectPendingAction(const QString &actionId) {
	if (!_sessions->available()) return false;
	const int idx = indexOfPendingAction(actionId);
	if (idx < 0 || _pendingActions[idx].status != AgentPendingActionStatus::Pending) return false;
	auto action = _pendingActions.at(idx);
	action.status = AgentPendingActionStatus::Rejected;
	action.resultMessage = QCoreApplication::translate("MeetingUI", "Cancelled by user.");
	const QPointer<AgentCoordinator> self(this);
	projectToolAction(action, QStringLiteral("{\"ok\":false,\"status\":\"rejected_by_user\"}"),
		AgentResponsePart::ToolState::Rejected,
		QCoreApplication::translate("MeetingUI", "Cancelled: %1").arg(action.title));
	if (self) resolvePendingActionInRound(action.actionId, false, false, false, {});
	return true;
}

void AgentCoordinator::expireActionsByIds(const QStringList &actionIds, const QString &reason) {
	publishToolActionChanges(commitExpiredActions(actionIds, reason));
}

QVector<AgentCoordinator::ToolActionChange> AgentCoordinator::commitExpiredActions(
		const QStringList &actionIds, const QString &reason, bool revoked) {
	QVector<ToolActionChange> changes;
	if (actionIds.isEmpty()) return changes;
	const QJsonObject status{{QStringLiteral("ok"), false},
		{QStringLiteral("status"), revoked ? QStringLiteral("revoked") : QStringLiteral("expired")},
		{revoked ? QStringLiteral("error") : QStringLiteral("reason"), reason}};
	const auto json = QString::fromUtf8(QJsonDocument(status).toJson(QJsonDocument::Compact));
	// Commit the entire set before a direct slot can approve a sibling card
	// or save a half-expired conversation during a session switch.
	for (const auto &id : actionIds) {
		_toolDispatch.expire(id);
		const int idx = indexOfPendingAction(id);
		if (idx < 0) continue;
		auto action = _pendingActions.at(idx);
		if (action.status != AgentPendingActionStatus::Pending &&
			action.status != AgentPendingActionStatus::Approved) continue;
		action.status = AgentPendingActionStatus::Expired;
		action.resultMessage = reason;
		const auto pres = MeetingToolRegistry::describeToolInvocation(action.toolName, action.arguments, false);
		projectToolAction(action, json, AgentResponsePart::ToolState::Failed, pres.pastTenseMessage, &changes);
	}
	if (!changes.isEmpty()) {
		_sessions->sync(false);
		_history->schedule();
	}
	return changes;
}

QStringList AgentCoordinator::pendingActionIds(bool meetingScopedOnly) const {
	QStringList toExpire;
	for (const auto &action : _pendingActions) {
		if (action.status != AgentPendingActionStatus::Pending &&
			action.status != AgentPendingActionStatus::Approved) {
			continue;
		}
		if (meetingScopedOnly && (!detail::AgentMeetingContextOwner::bindsMeeting(action) ||
			acceptsActionReceipt(action))) {
			continue;
		}
		toExpire.push_back(action.actionId);
	}
	return toExpire;
}

void AgentCoordinator::expireAllPendingActions(const QString &reason, bool meetingScopedOnly) {
	expireActionsByIds(pendingActionIds(meetingScopedOnly), reason);
}

void AgentCoordinator::projectToolAction(
		AgentPendingToolAction action,
		const QString &statusJson,
		AgentResponsePart::ToolState state,
		const QString &pastTenseMessage,
		QVector<ToolActionChange> *batch) {
	const auto index = indexOfPendingAction(action.actionId);
	if (index < 0) return;
	if (action.status != AgentPendingActionStatus::Approved) _toolDispatch.release(action.actionId);
	_pendingActions[index] = action;

	// Both projections must agree before a direct slot can stop, switch
	// conversations, or finish the asynchronous operation.
	QString toolId;
	QString hostId;
	for (int i = _messages.size() - 1; i >= 0; --i) {
		auto &message = _messages[i];
		if (message.role == AgentChatMessage::Role::Tool &&
				message.pendingActionId == action.actionId && !statusJson.isEmpty()) {
			message.content = statusJson;
			toolId = message.id;
		}
		if (message.role != AgentChatMessage::Role::Assistant) continue;
		for (auto &part : message.parts) {
			if (part.type != AgentResponsePart::Type::ToolInvocation || part.actionId != action.actionId) continue;
			part.toolState = state;
			if (!pastTenseMessage.isEmpty()) part.pastTenseMessage = pastTenseMessage;
			if (!action.resultMessage.isEmpty()) part.resultSummary = action.resultMessage;
			hostId = message.id;
			break;
		}
		if (!hostId.isEmpty()) break;
	}
	if (batch) {
		batch->push_back({std::move(action), std::move(toolId), std::move(hostId)});
		return;
	}
	_sessions->sync(false);
	_history->schedule();
	publishToolActionChanges({{std::move(action), std::move(toolId), std::move(hostId)}});
}

void AgentCoordinator::publishToolActionChanges(const QVector<ToolActionChange> &changes) {
	// Save the terminal action, but never project retired account data to
	// the canvas while the next account is being installed.
	if (!_sessions->available()) return;
	const QPointer<AgentCoordinator> self(this);
	for (const auto &change : changes) {
		const auto &action = change.action;
		const auto current = [&] {
			if (!self || !_sessions->available()) return false;
			const auto index = indexOfPendingAction(action.actionId);
			return index >= 0 && _pendingActions.at(index).status == action.status;
		};
		if (!current()) return;
		for (const auto &id : {change.toolId, change.hostId}) {
			if (id.isEmpty()) continue;
			const auto idx = indexOfMessage(id);
			if (idx < 0) continue;
			const auto snapshot = _messages.at(idx);
			emit messageUpdated(snapshot);
			if (!current()) return;
		}
		emit pendingActionUpdated(action);
	}
}

cohavora::agent_core::MeetingToolFilter AgentCoordinator::buildFollowupToolFilter() const {
	cohavora::agent_core::MeetingToolFilter f;
	f.platform = cohavora::agent_core::ToolPlatformProfile::Desktop;
	f.in_meeting = isInMeeting();
	f.allow_in_meeting_tools = true;
	f.writes_enabled = (_chatMode == AgentChatMode::Agent);
	f.is_host = _meetingContext->host();
	f.account_directory_allowed = (_sessionManager.isLoggedIn() && _catalog != nullptr);
	f.client_prefs_allowed = true;
	f.encrypted_meeting = isEncryptedMeeting();
	f.e2ee_context_authorized = isE2eeContextAuthorized();
	return f;
}

void AgentCoordinator::publishFollowupChanges(const QStringList &changed) {
	if (!_sessions->available()) return;
	const QPointer<AgentCoordinator> self(this);
	const auto turn = _conversationNonce;
	const auto session = _sessions->activeId();
	for (const auto &id : changed) {
		const auto index = indexOfMessage(id);
		if (index < 0) continue;
		const auto snapshot = _messages.at(index);
		emit messageUpdated(snapshot);
		if (!self || turn != _conversationNonce || session != _sessions->activeId()) return;
	}
}

void AgentCoordinator::flushPendingDeltas() {
	if (!_responseStream || !_chatRequest.active()) return;
	// The room generation can change while a coalesced delta waits on the Qt thread.
	if (!isGenerationCurrent(_responseStream->token())) {
		cancelActiveRequestWithReason(AgentChatMessage::Status::Cancelled,
			QStringLiteral("Session changed before completion."));
		return;
	}
	const int idx = indexOfMessage(_chatRequest.messageId());
	if (idx >= 0 && _responseStream->flush(_messages[idx])) {
		const auto snapshot = _messages.at(idx);
		emit messageUpdated(snapshot);
	}
}

void AgentCoordinator::cancelActiveRequestWithReason(
		AgentChatMessage::Status terminalStatus,
		const QString &reason) {
	if (!_chatRequest.active()) return;
	const QPointer<AgentCoordinator> self(this);
	const auto nonce = _chatRequest.nonce();
	const auto assistantMessageId = _chatRequest.messageId();
	const bool waiting = _chatRequest.waiting();
	_deltaFlushTimer.stop();
	auto stream = std::move(_responseStream);
	const int idx = indexOfMessage(assistantMessageId);
	if (idx >= 0) {
		if (stream) {
			if (isGenerationCurrent(stream->token())) stream->flush(_messages[idx]);
			stream->finishThinking(_messages[idx]);
		}
		if (waiting || _messages[idx].status == AgentChatMessage::Status::Streaming) {
			_messages[idx].status = terminalStatus;
			_messages[idx].errorMessage = reason;
		}
	}
	_chatRequest.cancel();
	if (!self || nonce != _chatRequest.nonce()) return;
	_sessions->sync(true);
	_history->schedule();
	const auto current = indexOfMessage(assistantMessageId);
	if (_sessions->available() && current >= 0) {
		const auto snapshot = _messages.at(current);
		emit messageUpdated(snapshot);
	}
	if (self && nonce == _chatRequest.nonce()) emit streamingStateChanged(false);
}

void AgentCoordinator::stopActiveRequest() {
	const auto turn = ++_conversationNonce;
	const auto ids = _toolDispatch.pendingIds();
	_toolDispatch.cancelContinuation();
	const QPointer<AgentCoordinator> self(this);
	const auto reason = QStringLiteral("Stopped by user.");
	const auto changes = commitExpiredActions(ids, reason);
	cancelActiveRequestWithReason(AgentChatMessage::Status::Cancelled, reason);
	if (self && turn == _conversationNonce) publishFollowupChanges(_followups->clearSuggestions());
	if (self) publishToolActionChanges(changes);
}

bool AgentCoordinator::prepareSessionChange(const QString &reason, bool revokeAccess) {
	if (!_sessions->available()) return false;
	const QPointer<AgentCoordinator> self(this);
	const auto session = _sessions->activeId();
	const auto auth = _sessionManager.authGeneration();
	const auto turn = _conversationNonce + 1;
	const auto current = [&] {
		return self && auth == _sessionManager.authGeneration() &&
			session == _sessions->activeId() && turn == _conversationNonce;
	};
	// stopActiveRequest advances the turn before notifying direct slots.
	// A replacement turn or account owns its own tools and must not be reset.
	// Older turns can also have pending contact lookups in this conversation.
	const auto changes = commitExpiredActions(pendingActionIds(), reason);
	stopActiveRequest();
	if (self) publishToolActionChanges(changes);
	if (!current()) return false;
	if (revokeAccess) {
		revokeAccountDataAuthorization();
		if (!current()) return false;
	}
	_toolDispatch.reset();
	_pendingActions.clear();
	return true;
}

bool AgentCoordinator::commitActiveSession(AgentChatMode previousMode, bool clearStored) {
	const QPointer<AgentCoordinator> self(this);
	const auto session = _sessions->activeId();
	const auto auth = _sessionManager.authGeneration();
	const auto current = [&] {
		return self && auth == _sessionManager.authGeneration() && session == _sessions->activeId();
	};
	_followups->resetSession();
	bool saved = true;
	if (clearStored) saved = _history->remove(detail::AgentHistoryPersistence::Removal::ClearSessions);
	else _history->flush();

	if (current() && previousMode != _chatMode) emit chatModeChanged(_chatMode);
	if (current()) emit historyCleared();
	if (current()) emit sessionsChanged();
	return saved;
}

void AgentCoordinator::saveSessionMetadata() {
	const QPointer<AgentCoordinator> self(this);
	_history->flush();
	if (self) emit sessionsChanged();
}

void AgentCoordinator::clearHistory() {
	if (!prepareSessionChange(QCoreApplication::translate("MeetingUI", "Conversation cleared."), false)) return;
	_sessions->clearActive();
	commitActiveSession(_chatMode);
}

void AgentCoordinator::onAuthSessionChanged() {
	const QPointer<AgentCoordinator> self(this);
	const auto generation = _sessionManager.authGeneration();
	const auto current = [this, self, generation] { return self && generation == _sessionManager.authGeneration(); };
	_sessions->beginRetirement();
	++_conversationNonce;
	_toolDispatch.cancelContinuation();
	cancelActiveRequestWithReason(AgentChatMessage::Status::Cancelled,
		QStringLiteral("Account session changed."));
	if (!current()) return;
	expireAllPendingActions(QCoreApplication::translate("MeetingUI", "Account session changed."));
	if (!current()) return;
	revokeAccountDataAuthorization();
	if (!current()) return;
	_meetingContext->clearData();
	publishFollowupChanges(_followups->accountChanged());
	if (!current()) return;
	_history->retire(true);
	if (!_sessionManager.isLoggedIn()) {
		_secretStore.clearMemorySecrets();
		LocalArchiveCipher::clearCachedMasterKey();
	}

	_toolDispatch.reset();
	_pendingActions.clear();
	// Cancellation hooks must not be able to retrieve a retired account's
	// summaries or export its archived messages during the handoff.
	_sessions->retire();

	_endpoints->reset();
	if (!current()) return;
	cancelSpeechProbe();
	if (!current()) return;

	loadAccountSessionsFromDisk();
	if (current()) emit historyCleared();
	if (current()) emit sessionsChanged();
}

void AgentCoordinator::loadAccountSessionsFromDisk() {
	const auto previousMode = _chatMode;
	_sessions->restore(_history->open(AgentSessionStore::accountScopeKey(
		_sessionManager.isLoggedIn(),
		_sessionManager.userId(),
		_sessionManager.serverBaseUrl())));
	const QPointer<AgentCoordinator> self(this);
	if (previousMode != _chatMode) emit chatModeChanged(_chatMode);
	if (self) _history->publishError();
}

AgentCoordinator::HistoryError AgentCoordinator::historyError() const {
	return _history->error();
}

void AgentCoordinator::historyPolicyChanged(bool previousPersist) {
	if (previousPersist == _profile.persistChatHistory) return;
	if (_profile.persistChatHistory) _history->retry();
	else _history->remove(detail::AgentHistoryPersistence::Removal::DisablePersistence);
}

void AgentCoordinator::retryHistoryStorage() {
	_history->retry();
}

const QVector<AgentChatMessage> &AgentCoordinator::messages() const {
	static const QVector<AgentChatMessage> empty;
	return _sessions->available() ? _messages : empty;
}

const QVector<AgentPendingToolAction> &AgentCoordinator::pendingActions() const {
	static const QVector<AgentPendingToolAction> empty;
	return _sessions->available() ? _pendingActions : empty;
}

QString AgentCoordinator::activeSessionId() const {
	return _sessions->available() ? _sessions->activeId() : QString();
}

QVector<AgentChatSessionSummary> AgentCoordinator::sessionSummaries() const {
	return _sessions->summaries();
}

QString AgentCoordinator::createNewSession() {
	if (_messages.isEmpty()) return activeSessionId();
	if (!prepareSessionChange(QCoreApplication::translate("MeetingUI", "Switched conversation."), true)) return {};
	_sessions->create();
	const auto created = _sessions->activeId();
	commitActiveSession(_chatMode);
	return created;
}

bool AgentCoordinator::switchSession(const QString &sessionId) {
	const QString target = sessionId;
	if (target.isEmpty() || !_sessions->contains(target)) return false;
	if (target == _sessions->activeId()) return true;
	if (!prepareSessionChange(QCoreApplication::translate("MeetingUI", "Switched conversation."), true)) return false;
	const auto previousMode = _chatMode;
	if (!_sessions->select(target)) return false;
	return commitActiveSession(previousMode);
}

bool AgentCoordinator::deleteSession(const QString &sessionId) {
	const QString target = sessionId;
	if (!_sessions->contains(target)) return false;
	const bool active = target == _sessions->activeId();
	if (active && !prepareSessionChange(QCoreApplication::translate("MeetingUI", "Conversation deleted."), true)) {
		return false;
	}
	const auto previousMode = _chatMode;
	if (!_sessions->remove(target)) return false;
	if (active) return commitActiveSession(previousMode);
	saveSessionMetadata();
	return true;
}

bool AgentCoordinator::renameSession(const QString &sessionId, const QString &newTitle) {
	if (!_sessions->rename(sessionId, newTitle)) return false;
	saveSessionMetadata();
	return true;
}

bool AgentCoordinator::clearAllSavedSessions() {
	if (!prepareSessionChange(QCoreApplication::translate("MeetingUI", "Conversation cleared."), true)) return false;
	_sessions->clearAll();
	return commitActiveSession(_chatMode, true);
}

QString AgentCoordinator::exportSessionMarkdown(const QString &sessionId) const {
	return _sessions->exportMarkdown(sessionId);
}

void AgentCoordinator::setSpeechTransport(std::unique_ptr<IAgentSpeechTransport> transport) {
	if (!cancelSpeechProbeBeforeChange(this)) return;
	_speechTransport = std::move(transport);
}

void AgentCoordinator::setSpeechStreamFactory(StreamingAsrFactory factory) {
	if (!cancelSpeechProbeBeforeChange(this)) return;
	_speechStreamFactory = std::move(factory);
}

bool AgentCoordinator::isProbing() const {
	return _endpoints->probing();
}

bool AgentCoordinator::isFetchingModels() const {
	return _endpoints->fetchingModels();
}

bool AgentCoordinator::isFetchingSpeechModels() const {
	return _endpoints->fetchingSpeechModels();
}

void AgentCoordinator::cancelProbe() {
	_endpoints->cancelProbe();
}

QString AgentCoordinator::resolveDraftApiKey(const AgentProfile &draftProfile, const QString &draftApiKey) {
	const QString key = draftApiKey.trimmed();
	if (!key.isEmpty()) return key;
	const auto loaded = _secretStore.loadApiKey(
		draftProfile.id.trimmed().isEmpty() ? _profile.id : draftProfile.id.trimmed(),
		draftProfile.keyStorage);
	return loaded.status == AgentSecretStore::Status::Ok ? loaded.apiKey : QString();
}

void AgentCoordinator::testConnection(const AgentProfile &draftProfile, const QString &draftApiKey) {
	_endpoints->probe(draftProfile, resolveDraftApiKey(draftProfile, draftApiKey),
		[this](bool success, const QString &message) { emit probeFinished(success, message); });
}

void AgentCoordinator::cancelSpeechProbe() {
	detail::AgentSpeechProbe::Slot{
		_speechProbeNonce, _speechProbePending, _speechProbeTimer, _speechProbeHandle, _speechProbeStreamSession
	}.cancel(this);
}

void AgentCoordinator::testSpeechConnection(const AgentSpeechProbeConfig &config) {
	const detail::AgentSpeechProbe probe(this, _sessionManager,
		{_speechProbeNonce, _speechProbePending, _speechProbeTimer, _speechProbeHandle, _speechProbeStreamSession},
		[this](bool ok, const QString &message) { emit speechProbeFinished(ok, message); });
	if (!probe.begin()) return;

	const AgentSpeechSourceMode effectiveSourceMode = config.sourceModeOverride.value_or(_speechSourceMode);
	const QString cleanSttUrl = (effectiveSourceMode == AgentSpeechSourceMode::FollowChat)
		? QString()
		: config.sttBaseUrl.trimmed();
	const QString cleanChatUrl = config.chatProfile.baseUrl.trimmed().isEmpty()
		? _profile.baseUrl.trimmed()
		: config.chatProfile.baseUrl.trimmed();
	const QString effectiveModel = config.sttModel.trimmed().isEmpty()
		? resolveDefaultSpeechModelForEndpoint(
			cleanSttUrl,
			cleanChatUrl,
			cachedSpeechModels(),
			cachedModelCapabilities(),
			cachedExternalSpeechModelsForUrl(cleanSttUrl),
			cachedExternalSpeechCapabilitiesForUrl(cleanSttUrl),
			config.protocolMode)
		: config.sttModel.trimmed();
	const AgentSpeechProtocolMode effectiveProto = resolveEffectiveSpeechProtocol(
		config.protocolMode, cleanSttUrl, cleanChatUrl, effectiveModel);
	const bool streamingProto = isStreamingSpeechProtocol(effectiveProto);

	QString effectiveBase = cleanSttUrl.isEmpty() ? cleanChatUrl : cleanSttUrl;
	if (cleanSttUrl.isEmpty() && streamingProto) {
		if (effectiveProto == AgentSpeechProtocolMode::DashScopeInferenceWs ||
			effectiveProto == AgentSpeechProtocolMode::DashScopeQwenRealtimeWs) {
			effectiveBase = isStandardDashScopeHost(QUrl(cleanChatUrl))
				? cleanChatUrl
				: defaultStreamingSpeechEndpoint(effectiveProto);
		} else if (effectiveProto == AgentSpeechProtocolMode::XaiSttWs) {
			effectiveBase = isXaiAgentHost(QUrl(cleanChatUrl))
				? cleanChatUrl
				: defaultStreamingSpeechEndpoint(effectiveProto);
		} else if (effectiveProto == AgentSpeechProtocolMode::GeminiLiveWs) {
			const AgentProtocolDialect chatDialect = config.chatProfile.baseUrl.trimmed().isEmpty()
				? _profile.protocol
				: config.chatProfile.protocol;
			effectiveBase = (isGoogleGeminiAgentHost(QUrl(cleanChatUrl)) ||
				(chatDialect == AgentProtocolDialect::GoogleGeminiSse && !cleanChatUrl.isEmpty()))
				? cleanChatUrl
				: defaultStreamingSpeechEndpoint(effectiveProto);
		} else if (effectiveProto == AgentSpeechProtocolMode::OpenAiRealtimeWs) {
			effectiveBase = cleanChatUrl.isEmpty()
				? defaultStreamingSpeechEndpoint(effectiveProto)
				: cleanChatUrl;
		} else {
			effectiveBase = defaultStreamingSpeechEndpoint(effectiveProto);
		}
	}

	const AgentEndpointDecision decision = streamingProto
		? evaluateAgentSpeechEndpoint(effectiveBase)
		: evaluateAgentEndpoint(effectiveBase);
	if (!decision.allowed) {
		probe.deferError(decision.reason);
		return;
	}

	const bool hasCustomSttUrl = !cleanSttUrl.isEmpty();
	const bool sameOrigin = isSameSpeechOrigin(effectiveBase, cleanChatUrl);
	const bool loopbackStt = isAgentLoopbackHost(decision.normalizedUrl.host());
	const QString chatProfileId = config.chatProfile.id.trimmed().isEmpty()
		? _profile.id
		: config.chatProfile.id.trimmed();
	const QString sttSecretId = config.speechProfileId.trimmed().isEmpty()
		? dictationSecretId()
		: config.speechProfileId.trimmed();
	const QString appSecretId = sttSecretId + QStringLiteral("_app");
	const KeyStoragePolicy keyStorage = config.chatProfile.keyStorage;

	QString effectiveKey = (effectiveSourceMode == AgentSpeechSourceMode::CustomProfile)
		? config.draftSttApiKey.trimmed()
		: QString();
	if (effectiveSourceMode == AgentSpeechSourceMode::CustomProfile && effectiveKey.isEmpty()) {
		const auto sttLoaded = _secretStore.loadApiKey(sttSecretId, KeyStoragePolicy::EncryptedStore);
		if (sttLoaded.status == AgentSecretStore::Status::Corrupted) {
			probe.deferError(QCoreApplication::translate(
				"MeetingUI",
				"Saved STT API key could not be decrypted. Please re-enter it in Settings > Copilot."));
			return;
		}
		if (sttLoaded.status == AgentSecretStore::Status::StorageUnavailable) {
			probe.deferError(QCoreApplication::translate(
				"MeetingUI",
				"Saved STT API key could not be accessed (OS encrypted storage is locked or unavailable). Please unlock your keyring or re-enter it in Settings > Copilot."));
			return;
		}
		if (sttLoaded.status == AgentSecretStore::Status::Ok) {
			effectiveKey = sttLoaded.apiKey.trimmed();
		}
	}
	if (effectiveKey.isEmpty()) {
		if (!sameOrigin) {
			if (!loopbackStt) {
				probe.deferError(QCoreApplication::translate(
					"MeetingUI",
					"A separate STT API key is required for the custom Speech-to-Text endpoint. Please enter it in Settings > Copilot."));
				return;
			}
		} else {
			if (!config.draftChatApiKey.trimmed().isEmpty()) {
				effectiveKey = config.draftChatApiKey.trimmed();
			} else {
				const auto chatLoaded = _secretStore.loadApiKey(chatProfileId, keyStorage);
				if (chatLoaded.status == AgentSecretStore::Status::Corrupted) {
					probe.deferError(QCoreApplication::translate(
						"MeetingUI",
						"Saved API key could not be decrypted. Please re-enter it in Settings > Copilot."));
					return;
				}
				if (chatLoaded.status == AgentSecretStore::Status::StorageUnavailable) {
					probe.deferError(QCoreApplication::translate(
						"MeetingUI",
						"Saved API key could not be accessed (OS encrypted storage is locked or unavailable). Please unlock your keyring or re-enter it in Settings > Copilot."));
					return;
				}
				if (chatLoaded.status == AgentSecretStore::Status::Ok) {
					effectiveKey = chatLoaded.apiKey.trimmed();
				}
			}
		}
	}

	if (streamingProto) {
		QString effectiveAppKey = (effectiveSourceMode == AgentSpeechSourceMode::CustomProfile)
			? config.draftAppKey.trimmed()
			: QString();
		if (effectiveSourceMode == AgentSpeechSourceMode::CustomProfile &&
			effectiveProto == AgentSpeechProtocolMode::VolcengineBigModelWs &&
			effectiveAppKey.isEmpty()) {
			const auto appLoaded = _secretStore.loadApiKey(appSecretId, KeyStoragePolicy::EncryptedStore);
			if (appLoaded.status == AgentSecretStore::Status::Corrupted) {
				probe.deferError(QCoreApplication::translate(
					"MeetingUI",
					"Saved Volcengine App Key could not be decrypted. Please re-enter it in Settings > Copilot."));
				return;
			}
			if (appLoaded.status == AgentSecretStore::Status::StorageUnavailable) {
				probe.deferError(QCoreApplication::translate(
					"MeetingUI",
					"Saved Volcengine App Key could not be accessed (OS encrypted storage is locked or unavailable)."));
				return;
			}
			if (appLoaded.status == AgentSecretStore::Status::Ok) {
				effectiveAppKey = appLoaded.apiKey.trimmed();
			}
		}
		if (!loopbackStt && effectiveProto == AgentSpeechProtocolMode::VolcengineBigModelWs &&
			effectiveKey.isEmpty()) {
			probe.deferError(QCoreApplication::translate(
				"MeetingUI",
				"Volcengine streaming ASR requires an API Key (or legacy App Key + Access Key)."));
			return;
		}
		if (!loopbackStt && effectiveKey.isEmpty()) {
			probe.deferError(QCoreApplication::translate(
				"MeetingUI",
				"An STT API key is required for WebSocket streaming ASR."));
			return;
		}

		QString fallbackResourceId = QLatin1String(kDefaultSpeechResourceId);
		QString fallbackWorkspaceId;
		if (effectiveSourceMode == AgentSpeechSourceMode::CustomProfile) {
			if (const auto targetSp = findSpeechProfile(sttSecretId)) {
				fallbackResourceId = targetSp->resourceId;
				fallbackWorkspaceId = targetSp->workspaceId;
			} else {
				fallbackResourceId = dictationSttResourceId();
				fallbackWorkspaceId = dictationSttWorkspace();
			}
		}

		StreamingAsrConfig streamCfg;
		streamCfg.protocol = effectiveProto;
		streamCfg.endpointUrl = effectiveBase;
		streamCfg.apiKey = effectiveKey;
		streamCfg.appKey = effectiveAppKey;
		streamCfg.resourceId = config.resourceId.trimmed().isEmpty()
			? fallbackResourceId
			: config.resourceId.trimmed();
		streamCfg.workspaceId = config.workspaceId.trimmed().isEmpty()
			? fallbackWorkspaceId
			: config.workspaceId.trimmed();
		streamCfg.model = effectiveModel;
		streamCfg.language = config.language.trimmed();
		streamCfg.prompt = config.prompt.trimmed().isEmpty()
			? _dictationPrompt
			: config.prompt.trimmed();
		if (sameOrigin) {
			streamCfg.customHeaders = config.chatProfile.customHeaders;
		}
		streamCfg.connectTimeoutMs = config.chatProfile.connectTimeoutMs;
		streamCfg.enableServerVad = true;

		probe.startStream(_speechStreamFactory, streamCfg);
		return;
	}

	AgentModelCapabilities effectiveCaps;
	if (hasCustomSttUrl && !sameOrigin) {
		effectiveCaps = cachedExternalSpeechCapabilitiesForUrl(cleanSttUrl).value(effectiveModel);
	} else {
		effectiveCaps = cachedModelCapabilities().value(effectiveModel);
	}

	SpeechTranscriptionRequest req;
	req.profile = config.chatProfile;
	if (req.profile.baseUrl.trimmed().isEmpty()) {
		req.profile.baseUrl = cleanChatUrl;
	}
	req.apiKey = effectiveKey;
	req.customSttBaseUrl = cleanSttUrl;
	req.protocolMode = config.protocolMode;
	req.sttModel = effectiveModel;
	req.sttModelCapabilities = effectiveCaps;
	req.language = config.language.trimmed();
	req.prompt = config.prompt.trimmed().isEmpty()
		? _dictationPrompt
		: config.prompt.trimmed();
	req.wavAudioBytes = buildSpeechProbeWav();

	if (!_speechTransport) {
		_speechTransport = std::make_unique<OpenAiCompatibleSpeechTransport>();
	}
	probe.startHttp(*_speechTransport, req);
}

void AgentCoordinator::fetchModels(const AgentProfile &draftProfile, const QString &draftApiKey) {
	_endpoints->fetchModels(draftProfile, resolveDraftApiKey(draftProfile, draftApiKey),
		[this](bool ok, const QStringList &models, const QString &error) { emit modelsFetched(ok, models, error); });
}

void AgentCoordinator::fetchSpeechModels(
		const QString &sttBaseUrl,
		const QString &draftSttApiKey,
		const QString &chatBaseUrl) {
	const QString cleanStt = sttBaseUrl.trimmed();
	if (cleanStt.isEmpty()) {
		_endpoints->resetSpeech();
		return;
	}

	const detail::AgentEndpointRequests::SpeechTarget target{dictationSecretId(), canonicalSpeechEndpointKey(cleanStt)};
	const auto report = [this, profileId = target.profileId](bool ok, const QStringList &models, const QString &error) {
		if (profileId == dictationSecretId()) emit speechModelsFetched(ok, models, error);
	};
	const AgentEndpointDecision sttDecision = evaluateAgentEndpoint(cleanStt);
	if (!sttDecision.allowed) {
		_endpoints->deferSpeechResult(target, false, sttDecision.reason, report);
		return;
	}
	if (isElevenLabsAgentHost(sttDecision.normalizedUrl)) {
		_endpoints->deferSpeechResult(target, true, {}, report);
		return;
	}

	const QString effectiveChatUrl = chatBaseUrl.trimmed().isEmpty() ? _profile.baseUrl : chatBaseUrl.trimmed();
	const bool sameOrigin = isSameAgentOrigin(cleanStt, effectiveChatUrl);
	const bool loopbackStt = isAgentLoopbackHost(sttDecision.normalizedUrl.host());

	QString effectiveKey = draftSttApiKey.trimmed();
	if (effectiveKey.isEmpty() && _speechSourceMode == AgentSpeechSourceMode::CustomProfile) {
		const auto sttLoaded = _secretStore.loadApiKey(target.profileId, KeyStoragePolicy::EncryptedStore);
		if (sttLoaded.status == AgentSecretStore::Status::Corrupted) {
			const QString err = QCoreApplication::translate(
				"MeetingUI",
				"Saved STT API key could not be decrypted. Please re-enter it in Settings > Copilot.");
			_endpoints->deferSpeechResult(target, false, err, report, false);
			return;
		}
		if (sttLoaded.status == AgentSecretStore::Status::StorageUnavailable) {
			const QString err = QCoreApplication::translate(
				"MeetingUI",
				"Saved STT API key could not be accessed (OS encrypted storage is locked or unavailable). Please unlock your keyring or re-enter it in Settings > Copilot.");
			_endpoints->deferSpeechResult(target, false, err, report, false);
			return;
		}
		if (sttLoaded.status == AgentSecretStore::Status::Ok) {
			effectiveKey = sttLoaded.apiKey.trimmed();
		}
	}
	if (effectiveKey.isEmpty()) {
		if (!sameOrigin && !loopbackStt) {
			const QString err = QCoreApplication::translate(
				"MeetingUI",
				"A separate STT API key is required for the custom Speech-to-Text endpoint. Please enter it in Settings > Copilot.");
			_endpoints->deferSpeechResult(target, false, err, report);
			return;
		}
		if (sameOrigin) {
			const auto chatLoaded = _secretStore.loadApiKey(_profile.id, _profile.keyStorage);
			if (chatLoaded.status == AgentSecretStore::Status::Ok) {
				effectiveKey = chatLoaded.apiKey.trimmed();
			}
		}
	}

	AgentProfile speechProfile;
	speechProfile.id = target.profileId;
	speechProfile.protocol = AgentProtocolDialect::OpenAiChatCompletionsSse;
	speechProfile.baseUrl = sttDecision.normalizedUrl.toString(QUrl::FullyEncoded);
	speechProfile.keyStorage = _profile.keyStorage;
	speechProfile.connectTimeoutMs = _profile.connectTimeoutMs;
	speechProfile.idleTimeoutMs = _profile.idleTimeoutMs;

	_endpoints->fetchSpeechModels(speechProfile, effectiveKey, target, report);
}

AgentModelCapabilities AgentCoordinator::resolveModelCapabilities(const QString &modelId) const {
	const QString clean = modelId.trimmed();
	if (clean.isEmpty()) {
		return {};
	}
	const auto it = cachedModelCapabilities().find(clean);
	if (it != cachedModelCapabilities().end()) {
		return it.value();
	}
	return inferModelCapabilitiesById(clean);
}

AgentModelCapabilities AgentCoordinator::resolveSpeechModelCapabilities(const QString &modelId) const {
	const QString clean = modelId.trimmed();
	if (clean.isEmpty()) {
		return {};
	}
	const QString cleanStt = dictationSttBaseUrl().trimmed();
	if (!cleanStt.isEmpty() && !isSameAgentOrigin(cleanStt, _profile.baseUrl)) {
		const auto externalCaps = cachedExternalSpeechCapabilitiesForUrl(cleanStt);
		const auto it = externalCaps.find(clean);
		if (it != externalCaps.end()) {
			return it.value();
		}
		return {};
	}
	const auto it = cachedModelCapabilities().find(clean);
	if (it != cachedModelCapabilities().end()) {
		return it.value();
	}
	return {};
}

} // namespace OpenMeeting
