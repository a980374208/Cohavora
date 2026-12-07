// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export { AccountScope } from './src/main/ets/AccountScope';
export { AiSecretStore } from './src/main/ets/AiSecretStore';
export {
  MAX_PERSISTED_AI_SESSIONS,
  MAX_MESSAGES_PER_AI_SESSION,
  MAX_AI_SESSION_FILE_BYTES,
  PersistedCopilotSession,
  PersistedCopilotHistory,
  AiSessionHistoryStore
} from './src/main/ets/AiSessionHistoryStore';
export {
  AppSettingsStore,
  resetActiveAiProfileAdvancedDefaults,
  resetSpeechAdvancedDefaults,
  resetTranslationAdvancedDefaults,
  removeChatProfileAndCleanRefs
} from './src/main/ets/AppSettingsStore';
export { CredentialStore, LoginPrefs } from './src/main/ets/CredentialStore';
export {
  ScopedContactsCacheEntry,
  ContactSnapshotCache
} from './src/main/ets/ContactSnapshotCache';
