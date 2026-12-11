// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export {
  SettingsPage,
  AiSettingsSubTab,
  AiSettingsProfileScope,
  SettingsNavRequest,
  SettingsCallbacks,
  SettingsShareProtectionConfig,
  SettingsSearchEntry,
  AiModelOptionItem,
  AiProviderPresetOptionItem,
  AiProfileOptionItem,
  SettingsChoiceOptionItem,
  createDefaultSettingsCallbacks,
  createDefaultSettingsShareConfig,
  createIdleCopilotProbeResult
} from './src/main/ets/SettingsTypes';
export {
  AiChatProviderPreset,
  AiSpeechProviderPreset,
  AiSpeechSuggestedModel,
  AiModelCatalogFetchResult,
  AiModelCatalogCancelableFetch,
  LOCAL_LOOPBACK_OLLAMA_EXAMPLE,
  CHAT_PROVIDER_PRESETS,
  SPEECH_PROVIDER_PRESETS,
  getChatProviderPresets,
  getSpeechProviderPresets,
  findChatProviderPresetById,
  findSpeechProviderPresetById,
  chatPresetTitle,
  chatPresetSubtitle,
  speechPresetTitle,
  speechPresetSubtitle,
  matchChatProviderPreset,
  matchSpeechProviderPreset,
  detectKeyEndpointMismatch,
  inferModelCapabilities,
  inferDefaultSpeechModel,
  suggestedSpeechModelsForEndpoint,
  isLoopbackAiEndpoint,
  isAllowedAiEndpointUri,
  isAllowedSpeechEndpointUri,
  isSameSpeechOrigin,
  parseCustomHeaders,
  findInvalidCustomHeaderLines,
  formatCustomHeaders,
  resolveModelsUrlWithProtocol,
  resolveChatPreviewUrl,
  resolveSpeechEndpointPreviewUrl,
  isSpeechTranscriptionModel,
  fetchAiModelCatalog,
  effectiveChatProfiles,
  activeChatProfile,
  effectiveSpeechProfiles,
  activeSpeechProfile
} from './src/main/ets/AiProviderPresets';
export { SettingsSearchIndex } from './src/main/ets/SettingsSearchIndex';
export { SettingsStrings } from './src/main/ets/SettingsStrings';
export { SettingsMediaTester } from './src/main/ets/SettingsMediaTester';
export {
  SettingsSearchResultDelegate,
  AiModelItemDelegate,
  AiProviderPresetItemDelegate,
  AiProfileItemDelegate,
  SettingsChoiceItemDelegate,
  AudioRouteItemDelegate,
  DiagEventItemDelegate
} from './src/main/ets/SettingsDelegates';
export { SettingsScreen } from './src/main/ets/SettingsScreen';
export {
  SettingsAudio3aDirectiveState,
  SettingsAudioDiagnosticsState,
  SettingsVideoSummaryState,
  SettingsPluginCatalogItem,
  DenoiseModeOptionItem,
  MediaEffectsSettingsStrings,
  defaultMediaEffectsSettingsStrings,
  createDefaultAudio3aState,
  createDefaultVideoSummaryState,
  createPlaceholderDenoiseOption,
  createPlaceholderSettingsPlugin,
  DenoiseModeOptionDelegate,
  SettingsPluginItemDelegate,
  MediaEffectsSettingsSection
} from './src/main/ets/effects/MediaEffectsSettingsSection';
