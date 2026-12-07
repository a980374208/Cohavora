// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { CredentialStore } from './CredentialStore';
import { preferences } from '@kit.ArkData';
import { deviceInfo } from '@kit.BasicServicesKit';
import { common } from '@kit.AbilityKit';
import { JSON } from '@kit.ArkTS';
import {
  AiAgentProfile,
  AiCaptionDisplayMode,
  AiChatMode,
  AiReasoningEffort,
  AiSpeechProfile,
  AiSpeechSourceMode,
  AiTranslationWorkingMode,
  AiVoiceInputMode,
  AppearanceMode,
  AppLanguage,
  AppLocale,
  DEFAULT_AI_AGENT_PROFILE_ID,
  DEFAULT_AI_SPEECH_PROFILE_ID,
  DEFAULT_TRANSLATION_TARGET_LANGUAGE,
  DEFAULT_VAD_SILENCE_COMMIT_MS,
  DEFAULT_VAD_THRESHOLD_DB,
  MAX_AI_PROFILES,
  UserSettings,
  VideoCodecPreference,
  VideoEncoderMode,
  VideoQualityPreset,
  normalizeVideoCodecPreference,
  aiCaptionDisplayModeFromWire,
  aiChatModeFromWire,
  aiProtocolDialectFromWire,
  aiReasoningEffortFromWire,
  aiSecretPolicyFromWire,
  aiSpeechSourceModeFromWire,
  aiTranslationWorkingModeFromWire,
  aiVoiceInputModeFromWire,
  appearanceModeFromStorage,
  cloneAiAgentProfile,
  cloneAiSpeechProfile,
  copyStringMap,
  copyUserSettings,
  createDefaultAiAgentProfile,
  createDefaultAiSpeechProfile,
  createDefaultUserSettings,
  effectiveAiProfiles,
  effectiveAiSpeechProfiles
} from 'core_model';

const SETTINGS_PREFS_NAME: string = 'cohavora_app_settings';
const SETTINGS_PREFS_GSKV_NAME: string = 'cohavora_app_settings_gskv';
const GSKV_MIGRATED_FLAG: string = '__gskv_migrated';

const KEY_AI_PROFILES_JSON: string = 'ai_profiles_json';
const KEY_ACTIVE_AI_PROFILE_ID: string = 'active_ai_profile_id';
const KEY_AI_SPEECH_SOURCE_MODE: string = 'ai_speech_source_mode';
const KEY_AI_SPEECH_PROFILES_JSON: string = 'ai_speech_profiles_json';
const KEY_ACTIVE_AI_SPEECH_PROFILE_ID: string = 'active_ai_speech_profile_id';
const KEY_AI_CHAT_MODE: string = 'ai_chat_mode';
const KEY_CAPTION_DISPLAY_MODE: string = 'caption_display_mode';
const KEY_TRANSLATION_WORKING_MODE: string = 'translation_working_mode';
const KEY_TRANSLATION_INCLUDE_LOCAL_MIC: string = 'translation_include_local_mic';
const KEY_TRANSLATION_PROFILE_ID: string = 'translation_profile_id';
const KEY_TRANSLATION_MODEL_OVERRIDE: string = 'translation_model_override';
const KEY_TRANSLATION_SYSTEM_PROMPT: string = 'translation_system_prompt';
const KEY_AI_PREFER_ROOM_AGENT_TRANSLATION: string = 'ai_prefer_room_agent_translation';
const KEY_AI_VOICE_INPUT_MODE: string = 'ai_voice_input_mode';
const KEY_AI_VOICE_INPUT_MODEL: string = 'ai_voice_input_model';
const KEY_AI_VOICE_INPUT_LANGUAGE: string = 'ai_voice_input_language';
const KEY_AI_VOICE_INPUT_PROMPT: string = 'ai_voice_input_prompt';
const KEY_AI_VAD_AUTO_SEGMENT: string = 'ai_vad_auto_segment';
const KEY_AI_VAD_THRESHOLD_DB: string = 'ai_vad_threshold_db';
const KEY_AI_VAD_SILENCE_COMMIT_MS: string = 'ai_vad_silence_commit_ms';

const MIN_CONNECT_TIMEOUT_MS: number = 1000;
const MAX_CONNECT_TIMEOUT_MS: number = 120000;
const MIN_IDLE_TIMEOUT_MS: number = 5000;
const MAX_IDLE_TIMEOUT_MS: number = 600000;
const MIN_VAD_THRESHOLD_DB: number = -70;
const MAX_VAD_THRESHOLD_DB: number = -15;
const MIN_VAD_SILENCE_COMMIT_MS: number = 200;
const MAX_VAD_SILENCE_COMMIT_MS: number = 3000;

/**
 * Preferences-backed user settings store (with API 18+ GSKV storage, multi-profile AI migration,
 * secret-stripping serialization, and dirty-checked flushing).
 */
export class AppSettingsStore {
  private static sharedInstance: AppSettingsStore | null = null;
  private readonly secrets: CredentialStore;
  private readonly serviceKeys: Map<string, string> = new Map<string, string>();
  private readonly prefs: preferences.Preferences;
  private lastLoadedOrSaved: UserSettings | null = null;
  private lastSavedPrefsDigest: string = '';

  public static getShared(context: common.Context): AppSettingsStore {
    if (AppSettingsStore.sharedInstance === null) {
      let storeCtx: common.Context = context;
      try {
        const appCtx = context.getApplicationContext();
        if (appCtx !== undefined && appCtx !== null) {
          storeCtx = appCtx;
        }
      } catch (_ctxErr) {
      }
      AppSettingsStore.sharedInstance = new AppSettingsStore(storeCtx);
    }
    return AppSettingsStore.sharedInstance;
  }

  constructor(context: common.Context) {
    this.secrets = new CredentialStore(context);
    this.prefs = AppSettingsStore.openPreferencesStore(context);
  }

  private static openPreferencesStore(context: common.Context): preferences.Preferences {
    if (deviceInfo.sdkApiVersion >= 18) {
      try {
        if (preferences.isStorageTypeSupported(preferences.StorageType.GSKV)) {
          const gskvStore: preferences.Preferences = preferences.getPreferencesSync(context, {
            name: SETTINGS_PREFS_GSKV_NAME,
            storageType: preferences.StorageType.GSKV
          });
          if (!gskvStore.hasSync(GSKV_MIGRATED_FLAG)) {
            try {
              const legacyStore: preferences.Preferences = preferences.getPreferencesSync(context, {
                name: SETTINGS_PREFS_NAME
              });
              const allEntries: Object = legacyStore.getAllSync();
              if (allEntries !== null && typeof allEntries === 'object') {
                const rec = allEntries as Record<string, preferences.ValueType>;
                const keys: Array<string> = Object.keys(rec);
                for (let i: number = 0; i < keys.length; i++) {
                  const k: string = keys[i];
                  const val: preferences.ValueType | undefined = rec[k];
                  if (val !== undefined) {
                    gskvStore.putSync(k, val);
                  }
                }
              }
            } catch (_migErr) {
            }
            gskvStore.putSync(GSKV_MIGRATED_FLAG, true);
          }
          return gskvStore;
        }
      } catch (_gskvErr) {
      }
    }
    return preferences.getPreferencesSync(context, { name: SETTINGS_PREFS_NAME });
  }

  public load(): UserSettings {
    const d: UserSettings = createDefaultUserSettings();
    const rawAppearance: string = String(this.prefs.getSync('appearanceMode', d.appearanceMode));
    const rawLang: string = String(this.prefs.getSync('appLanguage', d.appLanguage));
    const rawQuality: string = String(this.prefs.getSync('videoQuality', d.videoQuality));
    const rawEncoder: number = Number(this.prefs.getSync('videoEncoderMode', d.videoEncoderMode));
    const rawCodecPref: string = String(this.prefs.getSync('videoCodecPreference', d.videoCodecPreference));

    const legacyEndpoint: string = String(this.prefs.getSync('assistantEndpointUrl', d.assistantEndpointUrl));
    const legacyModel: string = String(this.prefs.getSync('assistantModel', d.assistantModel));
    const rawProfilesJson: string = String(this.prefs.getSync(KEY_AI_PROFILES_JSON, ''));
    const parsedProfiles: Array<AiAgentProfile> = this.parseAiProfilesJson(rawProfilesJson);
    let aiProfiles: Array<AiAgentProfile>;
    if (parsedProfiles.length > 0) {
      aiProfiles = parsedProfiles;
    } else {
      const migratedAgent: AiAgentProfile = createDefaultAiAgentProfile(DEFAULT_AI_AGENT_PROFILE_ID);
      migratedAgent.endpointUrl = legacyEndpoint;
      migratedAgent.model = legacyModel;
      aiProfiles = [migratedAgent];
    }

    const rawActiveProfileId: string = String(
      this.prefs.getSync(KEY_ACTIVE_AI_PROFILE_ID, DEFAULT_AI_AGENT_PROFILE_ID)
    ).trim();
    const activeAgent: AiAgentProfile = this.findAgentProfile(aiProfiles, rawActiveProfileId);

    const legacyWhisperUrl: string = String(this.prefs.getSync('whisperFallbackUrl', d.whisperFallbackUrl));
    const legacyVoiceModel: string = String(this.prefs.getSync(KEY_AI_VOICE_INPUT_MODEL, d.aiVoiceInputModel));
    const rawVoiceLanguage: string = String(
      this.prefs.getSync(KEY_AI_VOICE_INPUT_LANGUAGE, d.aiVoiceInputLanguage)
    ).trim();
    const cleanVoiceLanguage: string = rawVoiceLanguage.length > 0 ? rawVoiceLanguage : 'auto';
    const legacyVoicePrompt: string = String(this.prefs.getSync(KEY_AI_VOICE_INPUT_PROMPT, d.aiVoiceInputPrompt));
    const rawSpeechProfilesJson: string = String(this.prefs.getSync(KEY_AI_SPEECH_PROFILES_JSON, ''));
    const parsedSpeechProfiles: Array<AiSpeechProfile> = this.parseAiSpeechProfilesJson(rawSpeechProfilesJson);
    let aiSpeechProfiles: Array<AiSpeechProfile>;
    if (parsedSpeechProfiles.length > 0) {
      aiSpeechProfiles = parsedSpeechProfiles;
    } else {
      const migratedSpeech: AiSpeechProfile = createDefaultAiSpeechProfile(DEFAULT_AI_SPEECH_PROFILE_ID);
      migratedSpeech.endpointUrl = legacyWhisperUrl;
      migratedSpeech.model = legacyVoiceModel;
      migratedSpeech.language = cleanVoiceLanguage;
      migratedSpeech.prompt = legacyVoicePrompt;
      aiSpeechProfiles = [migratedSpeech];
    }

    const rawActiveSpeechId: string = String(
      this.prefs.getSync(KEY_ACTIVE_AI_SPEECH_PROFILE_ID, DEFAULT_AI_SPEECH_PROFILE_ID)
    ).trim();
    const activeSpeech: AiSpeechProfile = this.findSpeechProfile(aiSpeechProfiles, rawActiveSpeechId);

    let speechSourceMode: AiSpeechSourceMode = d.aiSpeechSourceMode;
    if (this.prefs.hasSync(KEY_AI_SPEECH_SOURCE_MODE)) {
      speechSourceMode = aiSpeechSourceModeFromWire(
        String(this.prefs.getSync(KEY_AI_SPEECH_SOURCE_MODE, d.aiSpeechSourceMode))
      );
    } else if (legacyWhisperUrl.trim().length > 0) {
      speechSourceMode = AiSpeechSourceMode.CUSTOM_PROFILE;
    }

    const rawTranslationProfileId: string = String(
      this.prefs.getSync(KEY_TRANSLATION_PROFILE_ID, d.translationProfileId)
    ).trim();
    const resolvedTranslationProfileId: string =
      rawTranslationProfileId.length > 0 && this.hasAgentProfile(aiProfiles, rawTranslationProfileId)
        ? rawTranslationProfileId
        : '';

    const rawTranslateTargetLang: string = String(
      this.prefs.getSync('copilotTranslateTargetLang', d.copilotTranslateTargetLang)
    ).trim();
    const resolvedTranslateTargetLang: string =
      rawTranslateTargetLang.length > 0 ? rawTranslateTargetLang : DEFAULT_TRANSLATION_TARGET_LANGUAGE;
    const activeSpeechLang: string = activeSpeech.language.trim();
    const resolvedSpeechLang: string = activeSpeechLang.length > 0 ? activeSpeechLang : 'auto';

    const loaded: UserSettings = {
      serverUrl: String(this.prefs.getSync('serverUrl', d.serverUrl)),
      allowHttpCleartext: Boolean(this.prefs.getSync('allowHttpCleartext', d.allowHttpCleartext)),
      trustUserCa: Boolean(this.prefs.getSync('trustUserCa', d.trustUserCa)),
      appearanceMode: appearanceModeFromStorage(rawAppearance),
      appLanguage: AppLocale.appLanguageFromStorage(rawLang),
      defaultMicOn: Boolean(this.prefs.getSync('defaultMicOn', d.defaultMicOn)),
      defaultCameraOn: Boolean(this.prefs.getSync('defaultCameraOn', d.defaultCameraOn)),
      speakerDefaultOn: Boolean(this.prefs.getSync('speakerDefaultOn', d.speakerDefaultOn)),
      videoQuality: this.parseQualityPreset(rawQuality),
      videoEncoderMode: this.parseEncoderMode(rawEncoder),
      videoCodecPreference: normalizeVideoCodecPreference(rawCodecPref),
      e2eeEnabled: Boolean(this.prefs.getSync('e2eeEnabled', d.e2eeEnabled)),
      mirrorLocalCamera: Boolean(this.prefs.getSync('mirrorLocalCamera', d.mirrorLocalCamera)),
      noiseSuppression: Boolean(this.prefs.getSync('noiseSuppression', d.noiseSuppression)),
      autoGainControl: Boolean(this.prefs.getSync('autoGainControl', d.autoGainControl)),
      echoCancellation: Boolean(this.prefs.getSync('echoCancellation', d.echoCancellation)),
      showNetworkHud: Boolean(this.prefs.getSync('showNetworkHud', d.showNetworkHud)),
      whisperFallbackUrl: activeSpeech.endpointUrl,
      whisperFallbackApiKey: this.serviceKeys.get('whisperFallbackApiKey') ?? '',
      assistantEndpointUrl: activeAgent.endpointUrl,
      assistantApiKey: this.serviceKeys.get('assistantApiKey') ?? '',
      assistantModel: activeAgent.model,
      keepScreenOnInMeeting: Boolean(this.prefs.getSync('keepScreenOnInMeeting', d.keepScreenOnInMeeting)),
      preferFrontCamera: Boolean(this.prefs.getSync('preferFrontCamera', d.preferFrontCamera)),
      presetE2eeKey: this.serviceKeys.get('presetE2eeKey') ?? '',
      copilotAutoCaptions: Boolean(this.prefs.getSync('copilotAutoCaptions', d.copilotAutoCaptions)),
      copilotTranslateEnabled: Boolean(this.prefs.getSync('copilotTranslateEnabled', d.copilotTranslateEnabled)),
      copilotTranslateTargetLang: resolvedTranslateTargetLang,
      copilotAutoMinutes: Boolean(this.prefs.getSync('copilotAutoMinutes', d.copilotAutoMinutes)),
      copilotAllowActions: Boolean(this.prefs.getSync('copilotAllowActions', d.copilotAllowActions)),
      copilotAllowAccountTools: Boolean(this.prefs.getSync('copilotAllowAccountTools', d.copilotAllowAccountTools)),
      asrEngineMode: String(this.prefs.getSync('asrEngineMode', d.asrEngineMode)),
      activeAiProfileId: activeAgent.id,
      aiProfiles: aiProfiles,
      aiSpeechSourceMode: speechSourceMode,
      activeAiSpeechProfileId: activeSpeech.id,
      aiSpeechProfiles: aiSpeechProfiles,
      aiChatMode: aiChatModeFromWire(String(this.prefs.getSync(KEY_AI_CHAT_MODE, d.aiChatMode))),
      captionDisplayMode: aiCaptionDisplayModeFromWire(
        String(this.prefs.getSync(KEY_CAPTION_DISPLAY_MODE, d.captionDisplayMode))
      ),
      translationWorkingMode: aiTranslationWorkingModeFromWire(
        String(this.prefs.getSync(KEY_TRANSLATION_WORKING_MODE, d.translationWorkingMode))
      ),
      translationIncludeLocalMic: Boolean(
        this.prefs.getSync(KEY_TRANSLATION_INCLUDE_LOCAL_MIC, d.translationIncludeLocalMic)
      ),
      translationProfileId: resolvedTranslationProfileId,
      translationModelOverride: String(
        this.prefs.getSync(KEY_TRANSLATION_MODEL_OVERRIDE, d.translationModelOverride)
      ).trim(),
      translationSystemPrompt: String(
        this.prefs.getSync(KEY_TRANSLATION_SYSTEM_PROMPT, d.translationSystemPrompt)
      ),
      aiPreferRoomAgentTranslation: Boolean(
        this.prefs.getSync(KEY_AI_PREFER_ROOM_AGENT_TRANSLATION, d.aiPreferRoomAgentTranslation)
      ),
      aiVoiceInputMode: aiVoiceInputModeFromWire(
        String(this.prefs.getSync(KEY_AI_VOICE_INPUT_MODE, d.aiVoiceInputMode))
      ),
      aiVoiceInputModel: activeSpeech.model,
      aiVoiceInputLanguage: resolvedSpeechLang,
      aiVoiceInputPrompt: activeSpeech.prompt,
      aiVadAutoSegment: Boolean(this.prefs.getSync(KEY_AI_VAD_AUTO_SEGMENT, d.aiVadAutoSegment)),
      aiVadThresholdDb: this.clampInt(
        Number(this.prefs.getSync(KEY_AI_VAD_THRESHOLD_DB, d.aiVadThresholdDb)),
        MIN_VAD_THRESHOLD_DB,
        MAX_VAD_THRESHOLD_DB,
        d.aiVadThresholdDb
      ),
      aiVadSilenceCommitMs: this.clampInt(
        Number(this.prefs.getSync(KEY_AI_VAD_SILENCE_COMMIT_MS, d.aiVadSilenceCommitMs)),
        MIN_VAD_SILENCE_COMMIT_MS,
        MAX_VAD_SILENCE_COMMIT_MS,
        d.aiVadSilenceCommitMs
      )
    };
    this.lastLoadedOrSaved = copyUserSettings(loaded);
    return loaded;
  }

  private resolveBaselineSettings(current?: UserSettings): UserSettings {
    if (current !== undefined) {
      return current;
    }
    if (this.lastLoadedOrSaved !== null && this.lastLoadedOrSaved !== undefined) {
      return this.lastLoadedOrSaved;
    }
    return this.load();
  }

  public reconcileAiProfileConsistency(rawNext: UserSettings, current?: UserSettings): UserSettings {
    const baseline: UserSettings = this.resolveBaselineSettings(current);
    const next: UserSettings = copyUserSettings(rawNext);

    let sanitizedAgents: Array<AiAgentProfile> = this.normalizeAgentProfilesList(next.aiProfiles);
    if (next.aiProfiles.length === 0) {
      sanitizedAgents[0].endpointUrl = next.assistantEndpointUrl;
      sanitizedAgents[0].model = next.assistantModel;
    }

    const profilesChanged: boolean =
      this.serializeAiProfilesJson(sanitizedAgents) !== this.serializeAiProfilesJson(baseline.aiProfiles);
    const activeProfileChanged: boolean =
      next.activeAiProfileId.trim() !== baseline.activeAiProfileId.trim();
    const flatAgentChanged: boolean =
      next.assistantEndpointUrl !== baseline.assistantEndpointUrl ||
      next.assistantModel !== baseline.assistantModel;

    const activeAgentIdx: number = this.findAgentProfileIndex(sanitizedAgents, next.activeAiProfileId);
    if (profilesChanged || activeProfileChanged) {
      next.aiProfiles = sanitizedAgents;
      next.activeAiProfileId = sanitizedAgents[activeAgentIdx].id;
      next.assistantEndpointUrl = sanitizedAgents[activeAgentIdx].endpointUrl;
      next.assistantModel = sanitizedAgents[activeAgentIdx].model;
    } else if (flatAgentChanged) {
      sanitizedAgents[activeAgentIdx].endpointUrl = next.assistantEndpointUrl;
      sanitizedAgents[activeAgentIdx].model = next.assistantModel;
      next.aiProfiles = sanitizedAgents;
      next.activeAiProfileId = sanitizedAgents[activeAgentIdx].id;
    } else {
      next.aiProfiles = sanitizedAgents;
      next.activeAiProfileId = sanitizedAgents[activeAgentIdx].id;
      next.assistantEndpointUrl = sanitizedAgents[activeAgentIdx].endpointUrl;
      next.assistantModel = sanitizedAgents[activeAgentIdx].model;
    }

    const reconciled: UserSettings = this.reconcileAiSpeechProfileConsistency(next, baseline);

    const cleanTranslationId: string = reconciled.translationProfileId.trim();
    reconciled.translationProfileId =
      cleanTranslationId.length > 0 && this.hasAgentProfile(reconciled.aiProfiles, cleanTranslationId)
        ? cleanTranslationId
        : '';
    reconciled.translationModelOverride = reconciled.translationModelOverride.trim();
    const cleanTargetLang: string = reconciled.copilotTranslateTargetLang.trim();
    reconciled.copilotTranslateTargetLang =
      cleanTargetLang.length > 0 ? cleanTargetLang : DEFAULT_TRANSLATION_TARGET_LANGUAGE;
    reconciled.aiVadThresholdDb = this.clampInt(
      reconciled.aiVadThresholdDb,
      MIN_VAD_THRESHOLD_DB,
      MAX_VAD_THRESHOLD_DB,
      DEFAULT_VAD_THRESHOLD_DB
    );
    reconciled.aiVadSilenceCommitMs = this.clampInt(
      reconciled.aiVadSilenceCommitMs,
      MIN_VAD_SILENCE_COMMIT_MS,
      MAX_VAD_SILENCE_COMMIT_MS,
      DEFAULT_VAD_SILENCE_COMMIT_MS
    );

    return reconciled;
  }

  public reconcileAiSpeechProfileConsistency(rawNext: UserSettings, current?: UserSettings): UserSettings {
    const baseline: UserSettings = this.resolveBaselineSettings(current);
    const next: UserSettings = copyUserSettings(rawNext);
    const cleanNextLang: string = next.aiVoiceInputLanguage.trim().length > 0
      ? next.aiVoiceInputLanguage.trim()
      : 'auto';
    const cleanBaseLang: string = baseline.aiVoiceInputLanguage.trim().length > 0
      ? baseline.aiVoiceInputLanguage.trim()
      : 'auto';

    let sanitizedSpeech: Array<AiSpeechProfile>;
    if (next.aiSpeechProfiles.length > 0) {
      sanitizedSpeech = this.normalizeSpeechProfilesList(next.aiSpeechProfiles);
    } else {
      const seeded: AiSpeechProfile = createDefaultAiSpeechProfile(DEFAULT_AI_SPEECH_PROFILE_ID);
      seeded.endpointUrl = next.whisperFallbackUrl;
      seeded.model = next.aiVoiceInputModel;
      seeded.language = cleanNextLang;
      seeded.prompt = next.aiVoiceInputPrompt;
      sanitizedSpeech = [this.sanitizeSpeechProfile(seeded)];
    }

    const speechProfilesChanged: boolean =
      this.serializeAiSpeechProfilesJson(sanitizedSpeech) !==
      this.serializeAiSpeechProfilesJson(baseline.aiSpeechProfiles);
    const activeSpeechChanged: boolean =
      next.activeAiSpeechProfileId.trim() !== baseline.activeAiSpeechProfileId.trim();
    const flatSpeechChanged: boolean =
      next.whisperFallbackUrl !== baseline.whisperFallbackUrl ||
      next.aiVoiceInputModel !== baseline.aiVoiceInputModel ||
      cleanNextLang !== cleanBaseLang ||
      next.aiVoiceInputPrompt !== baseline.aiVoiceInputPrompt;

    const activeSpeechIdx: number = this.findSpeechProfileIndex(sanitizedSpeech, next.activeAiSpeechProfileId);
    if (speechProfilesChanged || activeSpeechChanged) {
      next.aiSpeechProfiles = sanitizedSpeech;
      next.activeAiSpeechProfileId = sanitizedSpeech[activeSpeechIdx].id;
      next.whisperFallbackUrl = sanitizedSpeech[activeSpeechIdx].endpointUrl;
      next.aiVoiceInputModel = sanitizedSpeech[activeSpeechIdx].model;
      next.aiVoiceInputLanguage = sanitizedSpeech[activeSpeechIdx].language;
      next.aiVoiceInputPrompt = sanitizedSpeech[activeSpeechIdx].prompt;
    } else if (flatSpeechChanged) {
      const updatedActive: AiSpeechProfile = cloneAiSpeechProfile(sanitizedSpeech[activeSpeechIdx]);
      updatedActive.endpointUrl = next.whisperFallbackUrl;
      updatedActive.model = next.aiVoiceInputModel;
      updatedActive.language = cleanNextLang;
      updatedActive.prompt = next.aiVoiceInputPrompt;
      const resanitized: AiSpeechProfile = this.sanitizeSpeechProfile(updatedActive);
      sanitizedSpeech[activeSpeechIdx] = resanitized;
      next.aiSpeechProfiles = sanitizedSpeech;
      next.activeAiSpeechProfileId = resanitized.id;
      next.whisperFallbackUrl = resanitized.endpointUrl;
      next.aiVoiceInputModel = resanitized.model;
      next.aiVoiceInputLanguage = resanitized.language;
      next.aiVoiceInputPrompt = resanitized.prompt;
    } else {
      next.aiSpeechProfiles = sanitizedSpeech;
      next.activeAiSpeechProfileId = sanitizedSpeech[activeSpeechIdx].id;
      next.whisperFallbackUrl = sanitizedSpeech[activeSpeechIdx].endpointUrl;
      next.aiVoiceInputModel = sanitizedSpeech[activeSpeechIdx].model;
      next.aiVoiceInputLanguage = sanitizedSpeech[activeSpeechIdx].language;
      next.aiVoiceInputPrompt = sanitizedSpeech[activeSpeechIdx].prompt;
    }

    return next;
  }

  public static resetActiveAiProfileAdvancedDefaults(settings: UserSettings): UserSettings {
    const next: UserSettings = copyUserSettings(settings);
    const list: Array<AiAgentProfile> = effectiveAiProfiles(next);
    const activeId: string = next.activeAiProfileId.trim();
    let activeIdx: number = 0;
    for (let i: number = 0; i < list.length; i++) {
      if (list[i].id === activeId) {
        activeIdx = i;
        break;
      }
    }
    const defaults: AiAgentProfile = createDefaultAiAgentProfile(list[activeIdx].id);
    const updated: AiAgentProfile = cloneAiAgentProfile(list[activeIdx]);
    updated.reasoningEffort = AiReasoningEffort.DEFAULT;
    updated.temperature = 0.7;
    updated.maxContextMessages = 16;
    updated.persistHistory = defaults.persistHistory;
    updated.customHeaders = {};
    updated.connectTimeoutMs = 10000;
    updated.idleTimeoutMs = 30000;

    const nextProfiles: Array<AiAgentProfile> = [];
    for (let i: number = 0; i < list.length; i++) {
      nextProfiles.push(i === activeIdx ? updated : cloneAiAgentProfile(list[i]));
    }
    next.aiProfiles = nextProfiles;
    next.activeAiProfileId = updated.id;
    return next;
  }

  public resetActiveAiProfileAdvancedDefaults(settings: UserSettings): UserSettings {
    return AppSettingsStore.resetActiveAiProfileAdvancedDefaults(settings);
  }

  public static resetSpeechAdvancedDefaults(settings: UserSettings): UserSettings {
    const next: UserSettings = copyUserSettings(settings);
    const list: Array<AiSpeechProfile> = effectiveAiSpeechProfiles(next);
    const activeId: string = next.activeAiSpeechProfileId.trim();
    let activeIdx: number = 0;
    for (let i: number = 0; i < list.length; i++) {
      if (list[i].id === activeId) {
        activeIdx = i;
        break;
      }
    }
    const defaults: AiSpeechProfile = createDefaultAiSpeechProfile(list[activeIdx].id);
    const updated: AiSpeechProfile = cloneAiSpeechProfile(list[activeIdx]);
    updated.language = 'auto';
    updated.prompt = '';
    updated.customHeaders = {};
    updated.connectTimeoutMs = defaults.connectTimeoutMs;
    updated.idleTimeoutMs = defaults.idleTimeoutMs;

    const nextProfiles: Array<AiSpeechProfile> = [];
    for (let i: number = 0; i < list.length; i++) {
      nextProfiles.push(i === activeIdx ? updated : cloneAiSpeechProfile(list[i]));
    }
    next.aiSpeechProfiles = nextProfiles;
    next.activeAiSpeechProfileId = updated.id;
    next.aiVadAutoSegment = true;
    next.aiVadThresholdDb = DEFAULT_VAD_THRESHOLD_DB;
    next.aiVadSilenceCommitMs = DEFAULT_VAD_SILENCE_COMMIT_MS;
    next.aiVoiceInputLanguage = 'auto';
    next.aiVoiceInputPrompt = '';
    next.whisperFallbackUrl = updated.endpointUrl;
    next.aiVoiceInputModel = updated.model;
    return next;
  }

  public resetSpeechAdvancedDefaults(settings: UserSettings): UserSettings {
    return AppSettingsStore.resetSpeechAdvancedDefaults(settings);
  }

  public static resetTranslationAdvancedDefaults(settings: UserSettings): UserSettings {
    const next: UserSettings = copyUserSettings(settings);
    next.copilotTranslateEnabled = false;
    next.copilotTranslateTargetLang = DEFAULT_TRANSLATION_TARGET_LANGUAGE;
    next.captionDisplayMode = AiCaptionDisplayMode.BILINGUAL;
    next.translationWorkingMode = AiTranslationWorkingMode.ROOM_AGENT_IF_AVAILABLE;
    next.aiPreferRoomAgentTranslation = true;
    next.translationIncludeLocalMic = true;
    next.translationProfileId = '';
    next.translationModelOverride = '';
    next.translationSystemPrompt = '';
    return next;
  }

  public resetTranslationAdvancedDefaults(settings: UserSettings): UserSettings {
    return AppSettingsStore.resetTranslationAdvancedDefaults(settings);
  }

  public static removeChatProfileAndCleanRefs(settings: UserSettings, profileId: string): UserSettings {
    const next: UserSettings = copyUserSettings(settings);
    const targetId: string = profileId.trim();
    if (targetId.length === 0) {
      return next;
    }
    if (next.translationProfileId.trim() === targetId) {
      next.translationProfileId = '';
    }
    const existing: Array<AiAgentProfile> = effectiveAiProfiles(next);
    let targetExists: boolean = false;
    for (let i: number = 0; i < existing.length; i++) {
      if (existing[i].id === targetId) {
        targetExists = true;
        break;
      }
    }
    if (!targetExists || existing.length <= 1) {
      return next;
    }
    const remaining: Array<AiAgentProfile> = [];
    for (let i: number = 0; i < existing.length; i++) {
      if (existing[i].id !== targetId) {
        remaining.push(cloneAiAgentProfile(existing[i]));
      }
    }
    let nextActive: AiAgentProfile = remaining[0];
    const wantedActiveId: string = next.activeAiProfileId.trim();
    if (wantedActiveId !== targetId) {
      for (let i: number = 0; i < remaining.length; i++) {
        if (remaining[i].id === wantedActiveId) {
          nextActive = remaining[i];
          break;
        }
      }
    }
    next.aiProfiles = remaining;
    next.activeAiProfileId = nextActive.id;
    next.assistantEndpointUrl = nextActive.endpointUrl;
    next.assistantModel = nextActive.model;
    return next;
  }

  public removeChatProfileAndCleanRefs(settings: UserSettings, profileId: string): UserSettings {
    return AppSettingsStore.removeChatProfileAndCleanRefs(settings, profileId);
  }

  public async loadServiceKeys(): Promise<void> {
    const keyNames: Array<string> = ['whisperFallbackApiKey', 'assistantApiKey', 'presetE2eeKey'];
    let prefsDirty: boolean = false;
    for (let i: number = 0; i < keyNames.length; i++) {
      const key: string = keyNames[i];
      const legacy: string = String(this.prefs.getSync(key, ''));
      let value: string = await this.secrets.getServiceKey(key);
      if (value.length === 0 && legacy.length > 0) {
        await this.secrets.putServiceKey(key, legacy);
        value = legacy;
      }
      this.serviceKeys.set(key, value);
      if (this.prefs.hasSync(key)) {
        this.prefs.deleteSync(key);
        prefsDirty = true;
      }
    }
    if (prefsDirty) {
      await this.prefs.flush();
    }
  }

  private async saveServiceKey(key: string, value: string): Promise<boolean> {
    const legacyPresent: boolean = this.prefs.hasSync(key);
    if ((this.serviceKeys.get(key) ?? '') === value && !legacyPresent) {
      return false;
    }
    await this.secrets.putServiceKey(key, value);
    this.serviceKeys.set(key, value);
    if (legacyPresent) {
      this.prefs.deleteSync(key);
    }
    return true;
  }

  public async save(next: UserSettings): Promise<boolean> {
    const reconciled: UserSettings = this.reconcileAiProfileConsistency(next);
    // Never persist legacy AI keys via CredentialStore so AiSecretStore MemoryOnly policy cannot be bypassed.
    reconciled.whisperFallbackApiKey = '';
    reconciled.assistantApiKey = '';

    const hadLegacySecretPrefs: boolean =
      this.prefs.hasSync('whisperFallbackApiKey') || this.prefs.hasSync('assistantApiKey');

    let secretDirty: boolean = false;
    secretDirty = (await this.saveServiceKey('whisperFallbackApiKey', '')) || secretDirty;
    secretDirty = (await this.saveServiceKey('assistantApiKey', '')) || secretDirty;
    secretDirty = (await this.saveServiceKey('presetE2eeKey', reconciled.presetE2eeKey)) || secretDirty;

    const profilesJson: string = this.serializeAiProfilesJson(reconciled.aiProfiles);
    const speechProfilesJson: string = this.serializeAiSpeechProfilesJson(reconciled.aiSpeechProfiles);
    const nextDigest: string = this.buildPrefsSnapshotDigest(reconciled, profilesJson, speechProfilesJson);
    if (this.lastSavedPrefsDigest.length > 0 && this.lastSavedPrefsDigest === nextDigest) {
      if (hadLegacySecretPrefs) {
        await this.prefs.flush();
      }
      this.lastLoadedOrSaved = copyUserSettings(reconciled);
      return secretDirty;
    }

    let prefsDirty: boolean = false;
    prefsDirty = this.putStringIfChanged('serverUrl', reconciled.serverUrl) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('allowHttpCleartext', reconciled.allowHttpCleartext) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('trustUserCa', reconciled.trustUserCa) || prefsDirty;
    prefsDirty = this.putStringIfChanged('appearanceMode', reconciled.appearanceMode) || prefsDirty;
    prefsDirty = this.putStringIfChanged('appLanguage', reconciled.appLanguage) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('defaultMicOn', reconciled.defaultMicOn) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('defaultCameraOn', reconciled.defaultCameraOn) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('speakerDefaultOn', reconciled.speakerDefaultOn) || prefsDirty;
    prefsDirty = this.putStringIfChanged('videoQuality', reconciled.videoQuality) || prefsDirty;
    prefsDirty = this.putNumberIfChanged('videoEncoderMode', reconciled.videoEncoderMode) || prefsDirty;
    prefsDirty = this.putStringIfChanged('videoCodecPreference', reconciled.videoCodecPreference) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('e2eeEnabled', reconciled.e2eeEnabled) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('mirrorLocalCamera', reconciled.mirrorLocalCamera) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('noiseSuppression', reconciled.noiseSuppression) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('autoGainControl', reconciled.autoGainControl) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('echoCancellation', reconciled.echoCancellation) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('showNetworkHud', reconciled.showNetworkHud) || prefsDirty;
    prefsDirty = this.putStringIfChanged('whisperFallbackUrl', reconciled.whisperFallbackUrl) || prefsDirty;
    prefsDirty = this.putStringIfChanged('assistantEndpointUrl', reconciled.assistantEndpointUrl) || prefsDirty;
    prefsDirty = this.putStringIfChanged('assistantModel', reconciled.assistantModel) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('keepScreenOnInMeeting', reconciled.keepScreenOnInMeeting) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('preferFrontCamera', reconciled.preferFrontCamera) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('copilotAutoCaptions', reconciled.copilotAutoCaptions) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('copilotTranslateEnabled', reconciled.copilotTranslateEnabled) || prefsDirty;
    prefsDirty =
      this.putStringIfChanged('copilotTranslateTargetLang', reconciled.copilotTranslateTargetLang) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('copilotAutoMinutes', reconciled.copilotAutoMinutes) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('copilotAllowActions', reconciled.copilotAllowActions) || prefsDirty;
    prefsDirty = this.putBoolIfChanged('copilotAllowAccountTools', reconciled.copilotAllowAccountTools) || prefsDirty;
    prefsDirty = this.putStringIfChanged('asrEngineMode', reconciled.asrEngineMode) || prefsDirty;

    prefsDirty = this.putStringIfChanged(KEY_AI_PROFILES_JSON, profilesJson) || prefsDirty;
    prefsDirty = this.putStringIfChanged(KEY_ACTIVE_AI_PROFILE_ID, reconciled.activeAiProfileId) || prefsDirty;
    prefsDirty = this.putStringIfChanged(KEY_AI_SPEECH_SOURCE_MODE, reconciled.aiSpeechSourceMode) || prefsDirty;
    prefsDirty = this.putStringIfChanged(KEY_AI_SPEECH_PROFILES_JSON, speechProfilesJson) || prefsDirty;
    prefsDirty =
      this.putStringIfChanged(KEY_ACTIVE_AI_SPEECH_PROFILE_ID, reconciled.activeAiSpeechProfileId) || prefsDirty;
    prefsDirty = this.putStringIfChanged(KEY_AI_CHAT_MODE, reconciled.aiChatMode) || prefsDirty;
    prefsDirty = this.putStringIfChanged(KEY_CAPTION_DISPLAY_MODE, reconciled.captionDisplayMode) || prefsDirty;
    prefsDirty =
      this.putStringIfChanged(KEY_TRANSLATION_WORKING_MODE, reconciled.translationWorkingMode) || prefsDirty;
    prefsDirty =
      this.putBoolIfChanged(KEY_TRANSLATION_INCLUDE_LOCAL_MIC, reconciled.translationIncludeLocalMic) || prefsDirty;
    prefsDirty = this.putStringIfChanged(KEY_TRANSLATION_PROFILE_ID, reconciled.translationProfileId) || prefsDirty;
    prefsDirty =
      this.putStringIfChanged(KEY_TRANSLATION_MODEL_OVERRIDE, reconciled.translationModelOverride) || prefsDirty;
    prefsDirty =
      this.putStringIfChanged(KEY_TRANSLATION_SYSTEM_PROMPT, reconciled.translationSystemPrompt) || prefsDirty;
    prefsDirty =
      this.putBoolIfChanged(KEY_AI_PREFER_ROOM_AGENT_TRANSLATION, reconciled.aiPreferRoomAgentTranslation) ||
      prefsDirty;
    prefsDirty = this.putStringIfChanged(KEY_AI_VOICE_INPUT_MODE, reconciled.aiVoiceInputMode) || prefsDirty;
    prefsDirty = this.putStringIfChanged(KEY_AI_VOICE_INPUT_MODEL, reconciled.aiVoiceInputModel) || prefsDirty;
    prefsDirty = this.putStringIfChanged(KEY_AI_VOICE_INPUT_LANGUAGE, reconciled.aiVoiceInputLanguage) || prefsDirty;
    prefsDirty = this.putStringIfChanged(KEY_AI_VOICE_INPUT_PROMPT, reconciled.aiVoiceInputPrompt) || prefsDirty;
    prefsDirty = this.putBoolIfChanged(KEY_AI_VAD_AUTO_SEGMENT, reconciled.aiVadAutoSegment) || prefsDirty;
    prefsDirty = this.putNumberIfChanged(KEY_AI_VAD_THRESHOLD_DB, reconciled.aiVadThresholdDb) || prefsDirty;
    prefsDirty = this.putNumberIfChanged(KEY_AI_VAD_SILENCE_COMMIT_MS, reconciled.aiVadSilenceCommitMs) || prefsDirty;

    if (prefsDirty || hadLegacySecretPrefs) {
      await this.prefs.flush();
    }
    this.lastSavedPrefsDigest = nextDigest;
    this.lastLoadedOrSaved = copyUserSettings(reconciled);
    return prefsDirty || secretDirty;
  }

  public async setAppearanceMode(mode: AppearanceMode): Promise<void> {
    if (this.putStringIfChanged('appearanceMode', mode)) {
      this.lastSavedPrefsDigest = '';
      if (this.lastLoadedOrSaved !== null) {
        this.lastLoadedOrSaved.appearanceMode = mode;
      }
      await this.prefs.flush();
    }
  }

  public async setAppLanguage(language: AppLanguage): Promise<void> {
    if (this.putStringIfChanged('appLanguage', language)) {
      this.lastSavedPrefsDigest = '';
      if (this.lastLoadedOrSaved !== null) {
        this.lastLoadedOrSaved.appLanguage = language;
      }
      await this.prefs.flush();
    }
  }

  private buildPrefsSnapshotDigest(
    s: UserSettings,
    profilesJson: string,
    speechProfilesJson: string
  ): string {
    const snap: Record<string, Object> = {};
    snap['serverUrl'] = s.serverUrl;
    snap['allowHttpCleartext'] = s.allowHttpCleartext;
    snap['trustUserCa'] = s.trustUserCa;
    snap['appearanceMode'] = s.appearanceMode;
    snap['appLanguage'] = s.appLanguage;
    snap['defaultMicOn'] = s.defaultMicOn;
    snap['defaultCameraOn'] = s.defaultCameraOn;
    snap['speakerDefaultOn'] = s.speakerDefaultOn;
    snap['videoQuality'] = s.videoQuality;
    snap['videoEncoderMode'] = s.videoEncoderMode;
    snap['videoCodecPreference'] = s.videoCodecPreference;
    snap['e2eeEnabled'] = s.e2eeEnabled;
    snap['mirrorLocalCamera'] = s.mirrorLocalCamera;
    snap['noiseSuppression'] = s.noiseSuppression;
    snap['autoGainControl'] = s.autoGainControl;
    snap['echoCancellation'] = s.echoCancellation;
    snap['showNetworkHud'] = s.showNetworkHud;
    snap['whisperFallbackUrl'] = s.whisperFallbackUrl;
    snap['assistantEndpointUrl'] = s.assistantEndpointUrl;
    snap['assistantModel'] = s.assistantModel;
    snap['keepScreenOnInMeeting'] = s.keepScreenOnInMeeting;
    snap['preferFrontCamera'] = s.preferFrontCamera;
    snap['copilotAutoCaptions'] = s.copilotAutoCaptions;
    snap['copilotTranslateEnabled'] = s.copilotTranslateEnabled;
    snap['copilotTranslateTargetLang'] = s.copilotTranslateTargetLang;
    snap['copilotAutoMinutes'] = s.copilotAutoMinutes;
    snap['copilotAllowActions'] = s.copilotAllowActions;
    snap['copilotAllowAccountTools'] = s.copilotAllowAccountTools;
    snap['asrEngineMode'] = s.asrEngineMode;
    snap[KEY_AI_PROFILES_JSON] = profilesJson;
    snap[KEY_ACTIVE_AI_PROFILE_ID] = s.activeAiProfileId;
    snap[KEY_AI_SPEECH_SOURCE_MODE] = s.aiSpeechSourceMode;
    snap[KEY_AI_SPEECH_PROFILES_JSON] = speechProfilesJson;
    snap[KEY_ACTIVE_AI_SPEECH_PROFILE_ID] = s.activeAiSpeechProfileId;
    snap[KEY_AI_CHAT_MODE] = s.aiChatMode;
    snap[KEY_CAPTION_DISPLAY_MODE] = s.captionDisplayMode;
    snap[KEY_TRANSLATION_WORKING_MODE] = s.translationWorkingMode;
    snap[KEY_TRANSLATION_INCLUDE_LOCAL_MIC] = s.translationIncludeLocalMic;
    snap[KEY_TRANSLATION_PROFILE_ID] = s.translationProfileId;
    snap[KEY_TRANSLATION_MODEL_OVERRIDE] = s.translationModelOverride;
    snap[KEY_TRANSLATION_SYSTEM_PROMPT] = s.translationSystemPrompt;
    snap[KEY_AI_PREFER_ROOM_AGENT_TRANSLATION] = s.aiPreferRoomAgentTranslation;
    snap[KEY_AI_VOICE_INPUT_MODE] = s.aiVoiceInputMode;
    snap[KEY_AI_VOICE_INPUT_MODEL] = s.aiVoiceInputModel;
    snap[KEY_AI_VOICE_INPUT_LANGUAGE] = s.aiVoiceInputLanguage;
    snap[KEY_AI_VOICE_INPUT_PROMPT] = s.aiVoiceInputPrompt;
    snap[KEY_AI_VAD_AUTO_SEGMENT] = s.aiVadAutoSegment;
    snap[KEY_AI_VAD_THRESHOLD_DB] = s.aiVadThresholdDb;
    snap[KEY_AI_VAD_SILENCE_COMMIT_MS] = s.aiVadSilenceCommitMs;
    return JSON.stringify(snap);
  }

  private normalizeAgentProfilesList(rawList: Array<AiAgentProfile>): Array<AiAgentProfile> {
    const seenIds: Set<string> = new Set<string>();
    const out: Array<AiAgentProfile> = [];
    for (let i: number = 0; i < rawList.length; i++) {
      const sanitized: AiAgentProfile = this.sanitizeAgentProfile(rawList[i]);
      if (!seenIds.has(sanitized.id)) {
        seenIds.add(sanitized.id);
        out.push(sanitized);
        if (out.length >= MAX_AI_PROFILES) {
          break;
        }
      }
    }
    if (out.length === 0) {
      out.push(createDefaultAiAgentProfile(DEFAULT_AI_AGENT_PROFILE_ID));
    }
    return out;
  }

  private normalizeSpeechProfilesList(rawList: Array<AiSpeechProfile>): Array<AiSpeechProfile> {
    const seenIds: Set<string> = new Set<string>();
    const out: Array<AiSpeechProfile> = [];
    for (let i: number = 0; i < rawList.length; i++) {
      const sanitized: AiSpeechProfile = this.sanitizeSpeechProfile(rawList[i]);
      if (!seenIds.has(sanitized.id)) {
        seenIds.add(sanitized.id);
        out.push(sanitized);
        if (out.length >= MAX_AI_PROFILES) {
          break;
        }
      }
    }
    if (out.length === 0) {
      out.push(createDefaultAiSpeechProfile(DEFAULT_AI_SPEECH_PROFILE_ID));
    }
    return out;
  }

  private sanitizeAgentProfile(profile: AiAgentProfile): AiAgentProfile {
    const cleanId: string = profile.id.trim().length > 0 ? profile.id.trim() : DEFAULT_AI_AGENT_PROFILE_ID;
    const cleanTemp: number =
      Number.isFinite(profile.temperature)
        ? Math.max(0.0, Math.min(2.0, profile.temperature))
        : 0.7;
    const copied: AiAgentProfile = cloneAiAgentProfile(profile);
    copied.id = cleanId;
    copied.name = profile.name.trim();
    copied.temperature = cleanTemp;
    copied.maxContextMessages = this.clampInt(profile.maxContextMessages, 1, 256, 16);
    copied.customHeaders = this.sanitizeCustomHeaders(profile.customHeaders);
    copied.connectTimeoutMs = this.clampInt(
      profile.connectTimeoutMs,
      MIN_CONNECT_TIMEOUT_MS,
      MAX_CONNECT_TIMEOUT_MS,
      10000
    );
    copied.idleTimeoutMs = this.clampInt(
      profile.idleTimeoutMs,
      MIN_IDLE_TIMEOUT_MS,
      MAX_IDLE_TIMEOUT_MS,
      30000
    );
    return copied;
  }

  private sanitizeSpeechProfile(profile: AiSpeechProfile): AiSpeechProfile {
    const cleanId: string = profile.id.trim().length > 0 ? profile.id.trim() : DEFAULT_AI_SPEECH_PROFILE_ID;
    const cleanLang: string = profile.language.trim().length > 0 ? profile.language.trim() : 'auto';
    const copied: AiSpeechProfile = cloneAiSpeechProfile(profile);
    copied.id = cleanId;
    copied.name = profile.name.trim();
    copied.language = cleanLang;
    copied.customHeaders = this.sanitizeCustomHeaders(profile.customHeaders);
    copied.connectTimeoutMs = this.clampInt(
      profile.connectTimeoutMs,
      MIN_CONNECT_TIMEOUT_MS,
      MAX_CONNECT_TIMEOUT_MS,
      10000
    );
    copied.idleTimeoutMs = this.clampInt(
      profile.idleTimeoutMs,
      MIN_IDLE_TIMEOUT_MS,
      MAX_IDLE_TIMEOUT_MS,
      60000
    );
    return copied;
  }

  private sanitizeCustomHeaders(headers: Record<string, string> | undefined): Record<string, string> {
    const out: Record<string, string> = {};
    if (headers === undefined) {
      return out;
    }
    const safeCopy: Record<string, string> = copyStringMap(headers);
    const keys: Array<string> = Object.keys(safeCopy);
    for (let i: number = 0; i < keys.length; i++) {
      const cleanKey: string = keys[i].trim();
      if (cleanKey.length > 0) {
        out[cleanKey] = safeCopy[keys[i]].trim();
      }
    }
    return out;
  }

  private serializeAiProfilesJson(profiles: Array<AiAgentProfile>): string {
    const sanitizedList: Array<AiAgentProfile> = this.normalizeAgentProfilesList(profiles);
    const outArr: Array<Record<string, Object>> = [];
    for (let i: number = 0; i < sanitizedList.length && i < MAX_AI_PROFILES; i++) {
      const p: AiAgentProfile = sanitizedList[i];
      // Whitelist strictly non-secret metadata fields; never persist API keys into Preferences.
      const obj: Record<string, Object> = {};
      obj['id'] = p.id;
      obj['name'] = p.name;
      obj['protocol'] = p.protocol;
      obj['endpointUrl'] = p.endpointUrl;
      obj['model'] = p.model;
      obj['systemPrompt'] = p.systemPrompt;
      obj['reasoningEffort'] = p.reasoningEffort;
      obj['temperature'] = p.temperature;
      obj['maxContextMessages'] = p.maxContextMessages;
      obj['persistHistory'] = p.persistHistory;
      obj['secretPolicy'] = p.secretPolicy;
      obj['customHeaders'] = this.sanitizeCustomHeaders(p.customHeaders);
      obj['connectTimeoutMs'] = p.connectTimeoutMs;
      obj['idleTimeoutMs'] = p.idleTimeoutMs;
      obj['supportsVision'] = p.supportsVision;
      obj['supportsReasoning'] = p.supportsReasoning;
      outArr.push(obj);
    }
    return JSON.stringify(outArr);
  }

  private parseAiProfilesJson(raw: string): Array<AiAgentProfile> {
    const trimmed: string = raw.trim();
    if (trimmed.length === 0) {
      return [];
    }
    try {
      const parsed: Object | null = JSON.parse(trimmed);
      if (!Array.isArray(parsed)) {
        return [];
      }
      const arr: Array<Object> = parsed as Array<Object>;
      const seenIds: Set<string> = new Set<string>();
      const out: Array<AiAgentProfile> = [];
      for (let i: number = 0; i < arr.length; i++) {
        const item: Object = arr[i];
        if (item === null || typeof item !== 'object' || Array.isArray(item)) {
          continue;
        }
        const rec: Record<string, Object> = item as Record<string, Object>;
        const rawId: string = this.readStr(rec, 'id', '').trim();
        const id: string = rawId.length > 0 ? rawId : DEFAULT_AI_AGENT_PROFILE_ID;
        if (seenIds.has(id)) {
          continue;
        }
        seenIds.add(id);

        const defProfile: AiAgentProfile = createDefaultAiAgentProfile(id);
        defProfile.name = this.readStr(rec, 'name', '').trim();
        defProfile.protocol = aiProtocolDialectFromWire(this.readStr(rec, 'protocol', defProfile.protocol));
        defProfile.endpointUrl = this.readStr(rec, 'endpointUrl', this.readStr(rec, 'endpoint', ''));
        defProfile.model = this.hasField(rec, 'model')
          ? this.readStr(rec, 'model', '')
          : defProfile.model;
        defProfile.systemPrompt = this.readStr(rec, 'systemPrompt', '');
        defProfile.reasoningEffort = aiReasoningEffortFromWire(
          this.readStr(rec, 'reasoningEffort', defProfile.reasoningEffort)
        );
        const rawTemp: number = this.readNum(rec, 'temperature', defProfile.temperature);
        defProfile.temperature = Number.isFinite(rawTemp)
          ? Math.max(0.0, Math.min(2.0, rawTemp))
          : defProfile.temperature;
        defProfile.maxContextMessages = this.clampInt(
          this.readNum(rec, 'maxContextMessages', defProfile.maxContextMessages),
          1,
          256,
          defProfile.maxContextMessages
        );
        defProfile.persistHistory = this.readBool(rec, 'persistHistory', defProfile.persistHistory);
        defProfile.secretPolicy = aiSecretPolicyFromWire(
          this.readStr(rec, 'secretPolicy', this.readStr(rec, 'keyStoragePolicy', defProfile.secretPolicy))
        );
        defProfile.customHeaders = this.parseCustomHeaders(rec['customHeaders']);
        defProfile.connectTimeoutMs = this.clampInt(
          this.readNum(rec, 'connectTimeoutMs', defProfile.connectTimeoutMs),
          MIN_CONNECT_TIMEOUT_MS,
          MAX_CONNECT_TIMEOUT_MS,
          defProfile.connectTimeoutMs
        );
        defProfile.idleTimeoutMs = this.clampInt(
          this.readNum(rec, 'idleTimeoutMs', defProfile.idleTimeoutMs),
          MIN_IDLE_TIMEOUT_MS,
          MAX_IDLE_TIMEOUT_MS,
          defProfile.idleTimeoutMs
        );
        defProfile.supportsVision = this.readBool(rec, 'supportsVision', defProfile.supportsVision);
        defProfile.supportsReasoning = this.readBool(rec, 'supportsReasoning', defProfile.supportsReasoning);

        out.push(defProfile);
        if (out.length >= MAX_AI_PROFILES) {
          break;
        }
      }
      return out;
    } catch (_err) {
      return [];
    }
  }

  private serializeAiSpeechProfilesJson(profiles: Array<AiSpeechProfile>): string {
    const sanitizedList: Array<AiSpeechProfile> = this.normalizeSpeechProfilesList(profiles);
    const outArr: Array<Record<string, Object>> = [];
    for (let i: number = 0; i < sanitizedList.length && i < MAX_AI_PROFILES; i++) {
      const p: AiSpeechProfile = sanitizedList[i];
      // Whitelist strictly non-secret metadata fields; never persist API keys into Preferences.
      const obj: Record<string, Object> = {};
      obj['id'] = p.id;
      obj['name'] = p.name;
      obj['endpointUrl'] = p.endpointUrl;
      obj['model'] = p.model;
      obj['language'] = p.language;
      obj['prompt'] = p.prompt;
      obj['secretPolicy'] = p.secretPolicy;
      obj['customHeaders'] = this.sanitizeCustomHeaders(p.customHeaders);
      obj['connectTimeoutMs'] = p.connectTimeoutMs;
      obj['idleTimeoutMs'] = p.idleTimeoutMs;
      outArr.push(obj);
    }
    return JSON.stringify(outArr);
  }

  private parseAiSpeechProfilesJson(raw: string): Array<AiSpeechProfile> {
    const trimmed: string = raw.trim();
    if (trimmed.length === 0) {
      return [];
    }
    try {
      const parsed: Object | null = JSON.parse(trimmed);
      if (!Array.isArray(parsed)) {
        return [];
      }
      const arr: Array<Object> = parsed as Array<Object>;
      const seenIds: Set<string> = new Set<string>();
      const out: Array<AiSpeechProfile> = [];
      for (let i: number = 0; i < arr.length; i++) {
        const item: Object = arr[i];
        if (item === null || typeof item !== 'object' || Array.isArray(item)) {
          continue;
        }
        const rec: Record<string, Object> = item as Record<string, Object>;
        const rawId: string = this.readStr(rec, 'id', '').trim();
        const id: string = rawId.length > 0 ? rawId : DEFAULT_AI_SPEECH_PROFILE_ID;
        if (seenIds.has(id)) {
          continue;
        }
        seenIds.add(id);

        const defSpeech: AiSpeechProfile = createDefaultAiSpeechProfile(id);
        defSpeech.name = this.readStr(rec, 'name', '').trim();
        defSpeech.endpointUrl = this.readStr(rec, 'endpointUrl', this.readStr(rec, 'endpoint', ''));
        defSpeech.model = this.hasField(rec, 'model')
          ? this.readStr(rec, 'model', '')
          : defSpeech.model;
        const lang: string = this.readStr(rec, 'language', defSpeech.language).trim();
        defSpeech.language = lang.length > 0 ? lang : 'auto';
        defSpeech.prompt = this.readStr(rec, 'prompt', '');
        defSpeech.secretPolicy = aiSecretPolicyFromWire(
          this.readStr(rec, 'secretPolicy', this.readStr(rec, 'keyStoragePolicy', defSpeech.secretPolicy))
        );
        defSpeech.customHeaders = this.parseCustomHeaders(rec['customHeaders']);
        defSpeech.connectTimeoutMs = this.clampInt(
          this.readNum(rec, 'connectTimeoutMs', defSpeech.connectTimeoutMs),
          MIN_CONNECT_TIMEOUT_MS,
          MAX_CONNECT_TIMEOUT_MS,
          defSpeech.connectTimeoutMs
        );
        defSpeech.idleTimeoutMs = this.clampInt(
          this.readNum(rec, 'idleTimeoutMs', defSpeech.idleTimeoutMs),
          MIN_IDLE_TIMEOUT_MS,
          MAX_IDLE_TIMEOUT_MS,
          defSpeech.idleTimeoutMs
        );

        out.push(defSpeech);
        if (out.length >= MAX_AI_PROFILES) {
          break;
        }
      }
      return out;
    } catch (_err) {
      return [];
    }
  }

  private parseCustomHeaders(rawVal: Object | undefined): Record<string, string> {
    const out: Record<string, string> = {};
    if (rawVal === undefined || rawVal === null || typeof rawVal !== 'object' || Array.isArray(rawVal)) {
      return out;
    }
    const rec: Record<string, Object> = rawVal as Record<string, Object>;
    const keys: Array<string> = Object.keys(rec);
    for (let i: number = 0; i < keys.length; i++) {
      const k: string = keys[i];
      const v: Object | undefined = rec[k];
      if (v === undefined || v === null) {
        continue;
      }
      const cleanKey: string = k.trim();
      if (cleanKey.length > 0) {
        out[cleanKey] = String(v).trim();
      }
    }
    return out;
  }

  private findAgentProfile(list: Array<AiAgentProfile>, targetId: string): AiAgentProfile {
    return list[this.findAgentProfileIndex(list, targetId)];
  }

  private findAgentProfileIndex(list: Array<AiAgentProfile>, targetId: string): number {
    const clean: string = targetId.trim();
    if (clean.length > 0) {
      for (let i: number = 0; i < list.length; i++) {
        if (list[i].id === clean) {
          return i;
        }
      }
    }
    return 0;
  }

  private hasAgentProfile(list: Array<AiAgentProfile>, targetId: string): boolean {
    const clean: string = targetId.trim();
    for (let i: number = 0; i < list.length; i++) {
      if (list[i].id === clean) {
        return true;
      }
    }
    return false;
  }

  private findSpeechProfile(list: Array<AiSpeechProfile>, targetId: string): AiSpeechProfile {
    return list[this.findSpeechProfileIndex(list, targetId)];
  }

  private findSpeechProfileIndex(list: Array<AiSpeechProfile>, targetId: string): number {
    const clean: string = targetId.trim();
    if (clean.length > 0) {
      for (let i: number = 0; i < list.length; i++) {
        if (list[i].id === clean) {
          return i;
        }
      }
    }
    return 0;
  }

  private hasField(rec: Record<string, Object>, key: string): boolean {
    const val: Object | undefined = rec[key];
    return val !== undefined && val !== null;
  }

  private readStr(rec: Record<string, Object>, key: string, fallback: string): string {
    const val: Object | undefined = rec[key];
    if (val === undefined || val === null) {
      return fallback;
    }
    return String(val);
  }

  private readNum(rec: Record<string, Object>, key: string, fallback: number): number {
    const val: Object | undefined = rec[key];
    if (val === undefined || val === null) {
      return fallback;
    }
    const parsed: number = Number(val);
    return Number.isFinite(parsed) ? parsed : fallback;
  }

  private readBool(rec: Record<string, Object>, key: string, fallback: boolean): boolean {
    const val: Object | undefined = rec[key];
    if (val === undefined || val === null) {
      return fallback;
    }
    if (typeof val === 'boolean') {
      return val;
    }
    const s: string = String(val).trim().toLowerCase();
    if (s === 'true' || s === '1') {
      return true;
    }
    if (s === 'false' || s === '0') {
      return false;
    }
    return fallback;
  }

  private clampInt(raw: number, minVal: number, maxVal: number, fallback: number): number {
    if (!Number.isFinite(raw)) {
      return fallback;
    }
    const rounded: number = Math.round(raw);
    if (rounded < minVal) {
      return minVal;
    }
    if (rounded > maxVal) {
      return maxVal;
    }
    return rounded;
  }

  private putStringIfChanged(key: string, value: string): boolean {
    const existing: preferences.ValueType = this.prefs.getSync(key, '');
    if (typeof existing === 'string' && existing === value && this.prefs.hasSync(key)) {
      return false;
    }
    this.prefs.putSync(key, value);
    return true;
  }

  private putBoolIfChanged(key: string, value: boolean): boolean {
    if (this.prefs.hasSync(key)) {
      const existing: preferences.ValueType = this.prefs.getSync(key, !value);
      if (typeof existing === 'boolean' && existing === value) {
        return false;
      }
    }
    this.prefs.putSync(key, value);
    return true;
  }

  private putNumberIfChanged(key: string, value: number): boolean {
    if (this.prefs.hasSync(key)) {
      const existing: preferences.ValueType = this.prefs.getSync(key, value - 1);
      if (typeof existing === 'number' && existing === value) {
        return false;
      }
    }
    this.prefs.putSync(key, value);
    return true;
  }

  private parseQualityPreset(raw: string): VideoQualityPreset {
    if (raw === VideoQualityPreset.LOW_360P) {
      return VideoQualityPreset.LOW_360P;
    }
    if (raw === VideoQualityPreset.MEDIUM_540P) {
      return VideoQualityPreset.MEDIUM_540P;
    }
    if (raw === VideoQualityPreset.FULL_HD_1080P) {
      return VideoQualityPreset.FULL_HD_1080P;
    }
    return VideoQualityPreset.HD_720P;
  }

  private parseEncoderMode(raw: number): VideoEncoderMode {
    if (raw === VideoEncoderMode.HARDWARE_FIRST) {
      return VideoEncoderMode.HARDWARE_FIRST;
    }
    if (raw === VideoEncoderMode.SOFTWARE_ONLY) {
      return VideoEncoderMode.SOFTWARE_ONLY;
    }
    return VideoEncoderMode.AUTO;
  }
}

export function resetActiveAiProfileAdvancedDefaults(settings: UserSettings): UserSettings {
  return AppSettingsStore.resetActiveAiProfileAdvancedDefaults(settings);
}

export function resetSpeechAdvancedDefaults(settings: UserSettings): UserSettings {
  return AppSettingsStore.resetSpeechAdvancedDefaults(settings);
}

export function resetTranslationAdvancedDefaults(settings: UserSettings): UserSettings {
  return AppSettingsStore.resetTranslationAdvancedDefaults(settings);
}

export function removeChatProfileAndCleanRefs(settings: UserSettings, profileId: string): UserSettings {
  return AppSettingsStore.removeChatProfileAndCleanRefs(settings, profileId);
}
