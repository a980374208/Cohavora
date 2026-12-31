// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppearanceMode } from './AppearanceMode';
import { AppLanguage } from './AppLanguage';
import {
  AiAgentProfile,
  AiCaptionDisplayMode,
  AiChatMode,
  AiProtocolDialect,
  AiSpeechProfile,
  AiSpeechSourceMode,
  AiTranslationWorkingMode,
  AiVoiceInputMode,
  DEFAULT_AI_AGENT_PROFILE_ID,
  DEFAULT_AI_SPEECH_PROFILE_ID,
  cloneAiAgentProfile,
  cloneAiSpeechProfile,
  createDefaultAiAgentProfile,
  createDefaultAiSpeechProfile
} from './CopilotModels';

export enum WorkspaceMode {
  MEETING = 'meeting',
  CHANNEL = 'channel'
}

export function workspaceModeToNativeCode(mode: WorkspaceMode): number {
  return mode === WorkspaceMode.CHANNEL ? 1 : 0;
}

export function workspaceModeFromNativeCode(code: number): WorkspaceMode {
  return code === 1 ? WorkspaceMode.CHANNEL : WorkspaceMode.MEETING;
}

export enum VideoQualityPreset {
  LOW_360P = '360p',
  MEDIUM_540P = '540p',
  HD_720P = '720p',
  FULL_HD_1080P = '1080p'
}

export enum VideoEncoderMode {
  AUTO = 0,
  HARDWARE_FIRST = 1,
  SOFTWARE_ONLY = 2
}

export enum VideoCodecPreference {
  AUTO = 'auto',
  H264 = 'h264',
  H265 = 'h265',
  VP8 = 'vp8',
  VP9 = 'vp9',
  AV1 = 'av1'
}

export function normalizeVideoCodecPreference(raw: string): VideoCodecPreference {
  const lower: string = raw.trim().toLowerCase();
  if (lower === 'h264' || lower === 'h.264' || lower === 'avc' || lower === 'h264hardware') {
    return VideoCodecPreference.H264;
  }
  if (lower === 'h265' || lower === 'h.265' || lower === 'hevc' || lower === 'hevcpowersave') {
    return VideoCodecPreference.H265;
  }
  if (lower === 'vp8') {
    return VideoCodecPreference.VP8;
  }
  if (lower === 'vp9') {
    return VideoCodecPreference.VP9;
  }
  if (lower === 'av1' || lower === 'av1fallback') {
    return VideoCodecPreference.AV1;
  }
  return VideoCodecPreference.AUTO;
}

export function resolvePublishVideoCodec(
  codecPref: VideoCodecPreference,
  _encoderMode: VideoEncoderMode,
  e2eeRequired: boolean = false
): string {
  if (e2eeRequired && (codecPref === VideoCodecPreference.H265 || codecPref === VideoCodecPreference.AV1)) {
    return VideoCodecPreference.H264;
  }
  if (
    codecPref === VideoCodecPreference.H264 ||
    codecPref === VideoCodecPreference.H265 ||
    codecPref === VideoCodecPreference.VP8 ||
    codecPref === VideoCodecPreference.VP9 ||
    codecPref === VideoCodecPreference.AV1
  ) {
    return codecPref;
  }
  return VideoCodecPreference.AUTO;
}

export const BASE_PANEL_OPACITY_PERCENT: number = 72;
export const MIN_PANEL_OPACITY_PERCENT: number = 40;
export const MAX_PANEL_OPACITY_PERCENT: number = 100;
export const MIN_PANEL_OPACITY_DELTA: number = MIN_PANEL_OPACITY_PERCENT - BASE_PANEL_OPACITY_PERCENT;
export const MAX_PANEL_OPACITY_DELTA: number = MAX_PANEL_OPACITY_PERCENT - BASE_PANEL_OPACITY_PERCENT;

export function clampPanelOpacityDelta(delta: number): number {
  if (!Number.isFinite(delta)) {
    return 0;
  }
  return Math.max(MIN_PANEL_OPACITY_DELTA, Math.min(MAX_PANEL_OPACITY_DELTA, Math.round(delta)));
}

export function panelOpacityPercentFromDelta(delta: number): number {
  return Math.max(
    MIN_PANEL_OPACITY_PERCENT,
    Math.min(MAX_PANEL_OPACITY_PERCENT, BASE_PANEL_OPACITY_PERCENT + clampPanelOpacityDelta(delta))
  );
}

export function panelOpacityDeltaFromPercent(percent: number): number {
  if (!Number.isFinite(percent)) {
    return 0;
  }
  const clampedPct: number = Math.max(
    MIN_PANEL_OPACITY_PERCENT,
    Math.min(MAX_PANEL_OPACITY_PERCENT, Math.round(percent))
  );
  return clampedPct - BASE_PANEL_OPACITY_PERCENT;
}

export interface UserSettings {
  workspaceMode: WorkspaceMode;
  serverUrl: string;
  allowHttpCleartext: boolean;
  trustUserCa: boolean;
  visualEffectMode: string;
  panelOpacityDelta: number;
  backgroundIdlePowerSave: boolean;
  appearanceMode: AppearanceMode;
  appLanguage: AppLanguage;
  defaultMicOn: boolean;
  defaultCameraOn: boolean;
  showChannelCameraButton: boolean;
  speakerDefaultOn: boolean;
  videoQuality: VideoQualityPreset;
  videoEncoderMode: VideoEncoderMode;
  videoCodecPreference: VideoCodecPreference;
  e2eeEnabled: boolean;
  persistEncryptedMeetingHistory: boolean;
  mirrorLocalCamera: boolean;
  noiseSuppression: boolean;
  autoGainControl: boolean;
  echoCancellation: boolean;
  showNetworkHud: boolean;
  whisperFallbackUrl: string;
  whisperFallbackApiKey: string;
  assistantEndpointUrl: string;
  assistantApiKey: string;
  assistantModel: string;
  keepScreenOnInMeeting: boolean;
  preferFrontCamera: boolean;
  presetE2eeKey: string;
  copilotAutoCaptions: boolean;
  copilotTranslateEnabled: boolean;
  copilotTranslateTargetLang: string;
  copilotAutoMinutes: boolean;
  copilotAllowActions: boolean;
  copilotAllowAccountTools: boolean;
  asrEngineMode: string;
  activeAiProfileId: string;
  aiProfiles: Array<AiAgentProfile>;
  aiSpeechSourceMode: AiSpeechSourceMode;
  activeAiSpeechProfileId: string;
  aiSpeechProfiles: Array<AiSpeechProfile>;
  aiChatMode: AiChatMode;
  captionDisplayMode: AiCaptionDisplayMode;
  translationWorkingMode: AiTranslationWorkingMode;
  translationIncludeLocalMic: boolean;
  translationProfileId: string;
  translationModelOverride: string;
  translationSystemPrompt: string;
  aiTranslationWorkingMode?: AiTranslationWorkingMode;
  aiPreferRoomAgentTranslation: boolean;
  aiVoiceInputMode: AiVoiceInputMode;
  aiVoiceInputModel: string;
  aiVoiceInputLanguage: string;
  aiVoiceInputPrompt: string;
  aiVadAutoSegment: boolean;
  aiVadThresholdDb: number;
  aiVadSilenceCommitMs: number;
}

export const DEFAULT_SERVER_URL: string = 'https://cohavora.com';

export function createDefaultUserSettings(): UserSettings {
  return {
    workspaceMode: WorkspaceMode.MEETING,
    serverUrl: DEFAULT_SERVER_URL,
    allowHttpCleartext: false,
    trustUserCa: false,
    visualEffectMode: 'off',
    panelOpacityDelta: 0,
    backgroundIdlePowerSave: true,
    appearanceMode: AppearanceMode.SYSTEM,
    appLanguage: AppLanguage.SYSTEM,
    defaultMicOn: true,
    defaultCameraOn: false,
    showChannelCameraButton: false,
    speakerDefaultOn: true,
    videoQuality: VideoQualityPreset.HD_720P,
    videoEncoderMode: VideoEncoderMode.AUTO,
    videoCodecPreference: VideoCodecPreference.AUTO,
    e2eeEnabled: false,
    persistEncryptedMeetingHistory: false,
    mirrorLocalCamera: true,
    noiseSuppression: true,
    autoGainControl: true,
    echoCancellation: true,
    showNetworkHud: true,
    whisperFallbackUrl: '',
    whisperFallbackApiKey: '',
    assistantEndpointUrl: '',
    assistantApiKey: '',
    assistantModel: 'gpt-4o-mini',
    keepScreenOnInMeeting: true,
    preferFrontCamera: true,
    presetE2eeKey: '',
    copilotAutoCaptions: false,
    copilotTranslateEnabled: false,
    copilotTranslateTargetLang: 'zh',
    copilotAutoMinutes: false,
    copilotAllowActions: true,
    copilotAllowAccountTools: false,
    asrEngineMode: 'offline_auto',
    activeAiProfileId: DEFAULT_AI_AGENT_PROFILE_ID,
    aiProfiles: [createDefaultAiAgentProfile(DEFAULT_AI_AGENT_PROFILE_ID)],
    aiSpeechSourceMode: AiSpeechSourceMode.FOLLOW_CHAT,
    activeAiSpeechProfileId: DEFAULT_AI_SPEECH_PROFILE_ID,
    aiSpeechProfiles: [createDefaultAiSpeechProfile(DEFAULT_AI_SPEECH_PROFILE_ID)],
    aiChatMode: AiChatMode.AGENT,
    captionDisplayMode: AiCaptionDisplayMode.BILINGUAL,
    translationWorkingMode: AiTranslationWorkingMode.ROOM_AGENT_IF_AVAILABLE,
    translationIncludeLocalMic: true,
    translationProfileId: '',
    translationModelOverride: '',
    translationSystemPrompt: '',
    aiVadAutoSegment: true,
    aiVadThresholdDb: -42,
    aiVadSilenceCommitMs: 600,
    aiPreferRoomAgentTranslation: true,
    aiVoiceInputMode: AiVoiceInputMode.AUTO,
    aiVoiceInputModel: '',
    aiVoiceInputLanguage: 'auto',
    aiVoiceInputPrompt: ''
  };
}

export function copyUserSettings(src: UserSettings): UserSettings {
  const aiProfilesCopy: Array<AiAgentProfile> = [];
  for (let i: number = 0; i < src.aiProfiles.length; i++) {
    aiProfilesCopy.push(cloneAiAgentProfile(src.aiProfiles[i]));
  }
  const speechProfilesCopy: Array<AiSpeechProfile> = [];
  for (let i: number = 0; i < src.aiSpeechProfiles.length; i++) {
    speechProfilesCopy.push(cloneAiSpeechProfile(src.aiSpeechProfiles[i]));
  }
  return {
    workspaceMode: src.workspaceMode,
    serverUrl: src.serverUrl,
    allowHttpCleartext: src.allowHttpCleartext,
    trustUserCa: src.trustUserCa,
    visualEffectMode: src.visualEffectMode,
    panelOpacityDelta: clampPanelOpacityDelta(src.panelOpacityDelta),
    backgroundIdlePowerSave: src.backgroundIdlePowerSave,
    appearanceMode: src.appearanceMode,
    appLanguage: src.appLanguage,
    defaultMicOn: src.defaultMicOn,
    defaultCameraOn: src.defaultCameraOn,
    showChannelCameraButton: src.showChannelCameraButton,
    speakerDefaultOn: src.speakerDefaultOn,
    videoQuality: src.videoQuality,
    videoEncoderMode: src.videoEncoderMode,
    videoCodecPreference: src.videoCodecPreference,
    e2eeEnabled: src.e2eeEnabled,
    persistEncryptedMeetingHistory: src.persistEncryptedMeetingHistory,
    mirrorLocalCamera: src.mirrorLocalCamera,
    noiseSuppression: src.noiseSuppression,
    autoGainControl: src.autoGainControl,
    echoCancellation: src.echoCancellation,
    showNetworkHud: src.showNetworkHud,
    whisperFallbackUrl: src.whisperFallbackUrl,
    whisperFallbackApiKey: src.whisperFallbackApiKey,
    assistantEndpointUrl: src.assistantEndpointUrl,
    assistantApiKey: src.assistantApiKey,
    assistantModel: src.assistantModel,
    keepScreenOnInMeeting: src.keepScreenOnInMeeting,
    preferFrontCamera: src.preferFrontCamera,
    presetE2eeKey: src.presetE2eeKey,
    copilotAutoCaptions: src.copilotAutoCaptions,
    copilotTranslateEnabled: src.copilotTranslateEnabled,
    copilotTranslateTargetLang: src.copilotTranslateTargetLang,
    copilotAutoMinutes: src.copilotAutoMinutes,
    copilotAllowActions: src.copilotAllowActions,
    copilotAllowAccountTools: src.copilotAllowAccountTools,
    asrEngineMode: src.asrEngineMode,
    activeAiProfileId: src.activeAiProfileId,
    aiProfiles: aiProfilesCopy,
    aiSpeechSourceMode: src.aiSpeechSourceMode,
    activeAiSpeechProfileId: src.activeAiSpeechProfileId,
    aiSpeechProfiles: speechProfilesCopy,
    aiChatMode: src.aiChatMode,
    captionDisplayMode: src.captionDisplayMode,
    translationWorkingMode: src.translationWorkingMode,
    translationIncludeLocalMic: src.translationIncludeLocalMic,
    translationProfileId: src.translationProfileId,
    translationModelOverride: src.translationModelOverride,
    translationSystemPrompt: src.translationSystemPrompt,
    aiVadAutoSegment: src.aiVadAutoSegment,
    aiVadThresholdDb: src.aiVadThresholdDb,
    aiVadSilenceCommitMs: src.aiVadSilenceCommitMs,
    aiPreferRoomAgentTranslation: src.aiPreferRoomAgentTranslation,
    aiVoiceInputMode: src.aiVoiceInputMode,
    aiVoiceInputModel: src.aiVoiceInputModel,
    aiVoiceInputLanguage: src.aiVoiceInputLanguage,
    aiVoiceInputPrompt: src.aiVoiceInputPrompt
  };
}

export const DEFAULT_TRANSLATION_TARGET_LANGUAGE: string = 'zh';
export const DEFAULT_VAD_THRESHOLD_DB: number = -42;
export const DEFAULT_VAD_SILENCE_COMMIT_MS: number = 600;

export function effectiveAiProfiles(settings: UserSettings): Array<AiAgentProfile> {
  if (settings.aiProfiles.length > 0) {
    return settings.aiProfiles;
  }
  const fallback: AiAgentProfile = createDefaultAiAgentProfile(DEFAULT_AI_AGENT_PROFILE_ID);
  fallback.protocol = AiProtocolDialect.OPENAI_CHAT_SSE;
  fallback.endpointUrl = settings.assistantEndpointUrl;
  fallback.model = settings.assistantModel;
  return [fallback];
}

export function activeAiProfile(settings: UserSettings): AiAgentProfile {
  const list: Array<AiAgentProfile> = effectiveAiProfiles(settings);
  for (let i: number = 0; i < list.length; i++) {
    if (list[i].id === settings.activeAiProfileId) {
      return list[i];
    }
  }
  return list[0];
}

export function effectiveAiSpeechProfiles(settings: UserSettings): Array<AiSpeechProfile> {
  if (settings.aiSpeechProfiles.length > 0) {
    return settings.aiSpeechProfiles;
  }
  const fallback: AiSpeechProfile = createDefaultAiSpeechProfile(DEFAULT_AI_SPEECH_PROFILE_ID);
  fallback.endpointUrl = settings.whisperFallbackUrl;
  fallback.model = settings.aiVoiceInputModel;
  fallback.language = settings.aiVoiceInputLanguage.trim().length > 0 ? settings.aiVoiceInputLanguage : 'auto';
  fallback.prompt = settings.aiVoiceInputPrompt;
  return [fallback];
}

export function activeAiSpeechProfile(settings: UserSettings): AiSpeechProfile {
  const list: Array<AiSpeechProfile> = effectiveAiSpeechProfiles(settings);
  for (let i: number = 0; i < list.length; i++) {
    if (list[i].id === settings.activeAiSpeechProfileId) {
      return list[i];
    }
  }
  return list[0];
}

export function resolveSpeechProfileForRuntime(settings: UserSettings): AiSpeechProfile {
  if (settings.aiSpeechSourceMode === AiSpeechSourceMode.CUSTOM_PROFILE) {
    return cloneAiSpeechProfile(activeAiSpeechProfile(settings));
  }
  const chat: AiAgentProfile = activeAiProfile(settings);
  const speech: AiSpeechProfile = activeAiSpeechProfile(settings);
  const chatEp: string = chat.endpointUrl.trim();
  const resolvedEndpoint: string = chatEp.length > 0
    ? chatEp
    : (settings.aiSpeechProfiles.length === 0 ? settings.whisperFallbackUrl.trim() : '');
  const cloned: AiSpeechProfile = cloneAiSpeechProfile(speech);
  cloned.id = chat.id;
  cloned.name = chat.name;
  cloned.endpointUrl = resolvedEndpoint;
  cloned.secretPolicy = chat.secretPolicy;
  cloned.customHeaders = cloneAiAgentProfile(chat).customHeaders;
  cloned.connectTimeoutMs = chat.connectTimeoutMs;
  return cloned;
}

export function resolveTranslationProfile(settings: UserSettings): AiAgentProfile {
  const targetId: string = settings.translationProfileId.trim();
  if (targetId.length === 0) {
    return activeAiProfile(settings);
  }
  const list: Array<AiAgentProfile> = effectiveAiProfiles(settings);
  for (let i: number = 0; i < list.length; i++) {
    if (list[i].id === targetId) {
      return list[i];
    }
  }
  return activeAiProfile(settings);
}
