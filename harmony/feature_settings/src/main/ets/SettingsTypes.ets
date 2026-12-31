// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { CohavoraComboOptionItem } from 'core_designsystem';
import {
  AiAgentProfile,
  AiCapabilitySupport,
  AiSecretStoragePolicy,
  AppLanguage,
  AppearanceMode,
  CopilotProbeResultUi,
  UserSettings
} from 'core_model';
import { StatusBadgeTone } from 'core_designsystem';
import { AudioRouteEndpoint, AudioRouteKind, CrashEvidenceRecord } from 'core_media';

export enum SettingsPage {
  Root = 'root',
  Profile = 'profile',
  General = 'general',
  AudioVideo = 'audio_video',
  ShareProtection = 'share_protection',
  SecurityPrivacy = 'security_privacy',
  AiAssistant = 'ai_assistant',
  AboutDiagnostics = 'about_diagnostics'
}

export type AiSettingsSubTab = 'config' | 'speech' | 'copilot';

export type AiSettingsProfileScope = 'chat' | 'speech';

export interface SettingsShareProtectionConfig {
  captureSystemAudio: boolean;
  privacyMode: boolean;
  callProtection: boolean;
  floatingBar: boolean;
  highClarity: boolean;
  skipPromptNextTime: boolean;
}

export function createDefaultSettingsShareConfig(): SettingsShareProtectionConfig {
  return {
    captureSystemAudio: true,
    privacyMode: true,
    callProtection: true,
    floatingBar: true,
    highClarity: true,
    skipPromptNextTime: false
  };
}

export function createIdleCopilotProbeResult(): CopilotProbeResultUi {
  return {
    ok: false,
    probing: false,
    statusCode: 0,
    latencyMs: 0,
    message: '',
    detectedDialect: undefined
  };
}

export class SettingsNavRequest {
  public page: SettingsPage;
  public subTabIndex: number;
  public nonce: number;
  public aiSubTab?: AiSettingsSubTab;
  public highlightItemId?: string;
  public returnToCallerOnBack?: boolean;

  constructor(
    page: SettingsPage = SettingsPage.Root,
    nonce: number = Date.now(),
    subTabIndex: number = 0,
    aiSubTab?: AiSettingsSubTab,
    highlightItemId?: string,
    returnToCallerOnBack?: boolean
  ) {
    this.page = page;
    this.nonce = nonce;
    this.subTabIndex = subTabIndex;
    this.aiSubTab = aiSubTab;
    this.highlightItemId = highlightItemId;
    this.returnToCallerOnBack = returnToCallerOnBack;
  }
}

export interface SettingsCallbacks {
  onBackHandlerRegister?: (fn: () => boolean) => void;
  onSubPageChanged?: (inSubPage: boolean) => void;
  onToggleBiometric?: (enabled: boolean) => void;
  onLogoutWithChoice?: (choice: number) => void;
  onSelectDenoiseMode?: (mode: string) => void;
  onImportChvpack?: (sandboxPath: string, requireE2eeSignature: boolean) => void;
  onRefreshMediaPluginCatalog?: () => void;
  onSetMediaPluginActive?: (pluginId: string, active: boolean) => void;
  onRefreshAudioDiagnostics?: () => void;
  onOpenVideoEffects?: () => void;
  onUpdateSettings: (mutator: (draft: UserSettings) => void) => void;
  onGetLatestSettings?: () => UserSettings;
  onSelectAppearance: (mode: AppearanceMode) => void;
  onSelectLanguage: (lang: AppLanguage) => void;
  onLogout: () => void;
  onFetchAiModels: (endpoint: string, apiKey: string) => Promise<string[]>;
  onCheckUpdate: () => void;
  onExportDiagnostics: () => void;
  onOpenAiMinutesHistory: () => void;
  onUpdateProfile: (nickname: string, email: string, phone: string, signature: string) => Promise<boolean>;
  onUpdatePassword?: (currentPassword: string, newPassword: string) => Promise<string>;
  onUpdateShareConfig: (next: SettingsShareProtectionConfig) => void;
  onTriggerUpdateAction: () => void;
  onCancelUpdate: () => void;
  onSaveProfileSecret?: (
    scope: AiSettingsProfileScope,
    profileId: string,
    secret: string,
    policy: AiSecretStoragePolicy
  ) => void;
  onClearProfileSecret?: (scope: AiSettingsProfileScope, profileId: string) => void;
  onChangeSecretPolicy?: (
    scope: AiSettingsProfileScope,
    profileId: string,
    policy: AiSecretStoragePolicy
  ) => void;
  onSelectProfile?: (scope: AiSettingsProfileScope, id: string) => void;
  onCreateProfile?: (scope: AiSettingsProfileScope) => void;
  onDuplicateProfile?: (scope: AiSettingsProfileScope, id: string) => void;
  onDeleteProfile?: (scope: AiSettingsProfileScope, id: string) => void;
  onProbeChat?: (profile: AiAgentProfile, draftKey?: string) => void;
  onProbeSpeech?: (endpointUrl: string, model: string, draftKey?: string) => void;
  onClearAiHistory?: () => boolean;
  onNavigateBackToCaller?: () => void;
  onConsumeNavRequest?: () => void;
  onCustomThemeStateChanged?: (loaded: boolean, expectedSeq?: number) => void;
  onEnsureCustomThemeRestored?: () => void;
  onBeginCustomThemeMutation?: () => number;
  onGetCustomThemeRequestSeq?: () => number;
  onRestartAppNow?: () => void;
}

export function createDefaultSettingsCallbacks(): SettingsCallbacks {
  return {
    onUpdateSettings: (_mutator: (draft: UserSettings) => void) => {},
    onSelectAppearance: (_mode: AppearanceMode) => {},
    onSelectLanguage: (_lang: AppLanguage) => {},
    onLogout: () => {},
    onFetchAiModels: async (_endpoint: string, _apiKey: string): Promise<string[]> => ['gpt-4o-mini'],
    onCheckUpdate: () => {},
    onExportDiagnostics: () => {},
    onOpenAiMinutesHistory: () => {},
    onUpdateProfile: async (_n: string, _e: string, _p: string, _s: string): Promise<boolean> => false,
    onUpdatePassword: async (_c: string, _n: string): Promise<string> => '',
    onUpdateShareConfig: (_next: SettingsShareProtectionConfig) => {},
    onTriggerUpdateAction: () => {},
    onCancelUpdate: () => {}
  };
}

export interface SettingsSearchEntry {
  id: string;
  title: string;
  subtitle: string;
  categoryPath: string;
  page: SettingsPage;
  subTabIndex: number;
  tab?: string;
  aiSubTab?: AiSettingsSubTab;
  highlightItemId?: string;
  keywords: Array<string>;
}

export interface AiModelOptionItem {
  modelId: string;
  selected: boolean;
  subtitle?: string;
  reasoningSupport?: AiCapabilitySupport;
  visionSupport?: AiCapabilitySupport;
  badgeText?: string;
  badgeTone?: StatusBadgeTone;
}

export interface AiProviderPresetOptionItem {
  id: string;
  kind: AiSettingsProfileScope;
  title: string;
  subtitle: string;
  endpointPreview: string;
  defaultModel: string;
  selected: boolean;
  badgeText: string;
  badgeTone: StatusBadgeTone;
}

export interface AiProfileOptionItem {
  id: string;
  scope: AiSettingsProfileScope;
  title: string;
  subtitle: string;
  selected: boolean;
  canDelete: boolean;
  secretBadgeText: string;
  secretBadgeTone: StatusBadgeTone;
}

export type SettingsChoiceOptionItem = CohavoraComboOptionItem;

export function createPlaceholderSearchEntry(): SettingsSearchEntry {
  return {
    id: 'placeholder',
    title: '',
    subtitle: '',
    categoryPath: '',
    page: SettingsPage.Root,
    subTabIndex: 0,
    tab: undefined,
    aiSubTab: undefined,
    highlightItemId: undefined,
    keywords: []
  };
}

export function createPlaceholderAiModelOption(): AiModelOptionItem {
  return {
    modelId: '',
    selected: false,
    subtitle: '',
    reasoningSupport: AiCapabilitySupport.UNKNOWN,
    visionSupport: AiCapabilitySupport.UNKNOWN,
    badgeText: '',
    badgeTone: StatusBadgeTone.NEUTRAL
  };
}

export function createPlaceholderPresetOption(): AiProviderPresetOptionItem {
  return {
    id: '',
    kind: 'chat',
    title: '',
    subtitle: '',
    endpointPreview: '',
    defaultModel: '',
    selected: false,
    badgeText: '',
    badgeTone: StatusBadgeTone.NEUTRAL
  };
}

export function createPlaceholderProfileOption(): AiProfileOptionItem {
  return {
    id: '',
    scope: 'chat',
    title: '',
    subtitle: '',
    selected: false,
    canDelete: false,
    secretBadgeText: '',
    secretBadgeTone: StatusBadgeTone.NEUTRAL
  };
}

export function createPlaceholderChoiceOption(): SettingsChoiceOptionItem {
  return {
    id: '',
    title: '',
    subtitle: '',
    selected: false,
    badgeText: '',
    badgeTone: StatusBadgeTone.NEUTRAL,
    testTag: ''
  };
}

export function createPlaceholderAudioRouteEndpoint(): AudioRouteEndpoint {
  return {
    kind: AudioRouteKind.SPEAKER,
    label: '',
    deviceId: 0,
    selected: false
  };
}

export function createPlaceholderCrashEvidence(): CrashEvidenceRecord {
  return {
    recordedAtMs: 0,
    category: 'INFO',
    summary: '',
    details: ''
  };
}

export function searchEntryKey(item: SettingsSearchEntry): string {
  return item.id;
}

export function searchEntrySameContent(a: SettingsSearchEntry, b: SettingsSearchEntry): boolean {
  return (
    a.id === b.id &&
    a.title === b.title &&
    a.subtitle === b.subtitle &&
    a.categoryPath === b.categoryPath &&
    a.page === b.page &&
    a.subTabIndex === b.subTabIndex &&
    a.aiSubTab === b.aiSubTab &&
    a.highlightItemId === b.highlightItemId
  );
}

export function aiModelOptionKey(item: AiModelOptionItem): string {
  return item.modelId;
}

export function aiModelOptionSameContent(a: AiModelOptionItem, b: AiModelOptionItem): boolean {
  return (
    a.modelId === b.modelId &&
    a.selected === b.selected &&
    (a.subtitle ?? '') === (b.subtitle ?? '') &&
    a.reasoningSupport === b.reasoningSupport &&
    a.visionSupport === b.visionSupport &&
    (a.badgeText ?? '') === (b.badgeText ?? '') &&
    a.badgeTone === b.badgeTone
  );
}

export function aiProviderPresetKey(item: AiProviderPresetOptionItem): string {
  return `${item.kind}:${item.id}`;
}

export function aiProviderPresetSameContent(a: AiProviderPresetOptionItem, b: AiProviderPresetOptionItem): boolean {
  return (
    a.id === b.id &&
    a.kind === b.kind &&
    a.title === b.title &&
    a.subtitle === b.subtitle &&
    a.endpointPreview === b.endpointPreview &&
    a.defaultModel === b.defaultModel &&
    a.selected === b.selected &&
    a.badgeText === b.badgeText &&
    a.badgeTone === b.badgeTone
  );
}

export function aiProfileOptionKey(item: AiProfileOptionItem): string {
  return `${item.scope}:${item.id}`;
}

export function aiProfileOptionSameContent(a: AiProfileOptionItem, b: AiProfileOptionItem): boolean {
  return (
    a.id === b.id &&
    a.scope === b.scope &&
    a.title === b.title &&
    a.subtitle === b.subtitle &&
    a.selected === b.selected &&
    a.canDelete === b.canDelete &&
    a.secretBadgeText === b.secretBadgeText &&
    a.secretBadgeTone === b.secretBadgeTone
  );
}

export function settingsChoiceOptionKey(item: SettingsChoiceOptionItem): string {
  return item.id;
}

export function settingsChoiceOptionSameContent(a: SettingsChoiceOptionItem, b: SettingsChoiceOptionItem): boolean {
  return (
    a.id === b.id &&
    a.title === b.title &&
    a.subtitle === b.subtitle &&
    a.selected === b.selected &&
    a.badgeText === b.badgeText &&
    a.badgeTone === b.badgeTone &&
    (a.testTag ?? '') === (b.testTag ?? '')
  );
}

export function audioRouteKey(item: AudioRouteEndpoint): string {
  return `${item.kind}:${item.deviceId}`;
}

export function audioRouteSameContent(a: AudioRouteEndpoint, b: AudioRouteEndpoint): boolean {
  return (
    a.kind === b.kind &&
    a.label === b.label &&
    a.deviceId === b.deviceId &&
    a.selected === b.selected
  );
}

export function diagEventKey(item: CrashEvidenceRecord): string {
  return `${item.recordedAtMs}:${item.category}:${item.summary}`;
}

export function diagEventSameContent(a: CrashEvidenceRecord, b: CrashEvidenceRecord): boolean {
  return (
    a.recordedAtMs === b.recordedAtMs &&
    a.category === b.category &&
    a.summary === b.summary &&
    a.details === b.details
  );
}

export class SettingsCountSyncListener implements DataChangeListener {
  private readonly onChanged: () => void;

  constructor(onChanged: () => void) {
    this.onChanged = onChanged;
  }

  onDataReloaded(): void {
    this.onChanged();
  }

  onDataAdded(_index: number): void {
    this.onChanged();
  }

  onDataAdd(_index: number): void {
    this.onChanged();
  }

  onDataMoved(_from: number, _to: number): void {
    this.onChanged();
  }

  onDataMove(_from: number, _to: number): void {
    this.onChanged();
  }

  onDataDeleted(_index: number): void {
    this.onChanged();
  }

  onDataDelete(_index: number): void {
    this.onChanged();
  }

  onDataChanged(_index: number): void {
    this.onChanged();
  }

  onDataChange(_index: number): void {
    this.onChanged();
  }

  onDatasetChange(_dataOperations: DataOperation[]): void {
    this.onChanged();
  }
}
