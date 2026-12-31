// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { util } from '@kit.ArkTS';
import { common } from '@kit.AbilityKit';
import { deviceInfo, pasteboard } from '@kit.BasicServicesKit';
import { fileIo, picker } from '@kit.CoreFileKit';
import { CustomThemePersistence } from './CustomThemePersistence';
import {
  BusinessNativeBridge,
  KernelCapabilitySummary,
  KernelInfoProvider,
  KernelNativeBridge,
  KernelTrackSource,
  KernelVideoEncoderPreference,
  NativeE2eeStatus,
  NativeVideoEncoderCapabilities
} from 'core_kernel';
import {
  AiModelCapabilitiesResolver,
  AudioDenoiseModeUi,
  AudioRouteEndpoint,
  AudioRouteKind,
  AudioUplinkDiagnosticsUi,
  CrashEvidenceRecord,
  CrashEvidenceStore,
  DeviceCheckReport,
  DiagnosticsSupport,
  MediaEffectsController,
  MediaEffectsControllerListener,
  MediaEffectsUiState,
  NativeVideoXComponent,
  OhosAudioRouteController,
  OhosCameraCapturer,
  OhosFileExporter,
  PluginCatalogItemUi,
  PrejoinDeviceChecks,
  SpeechModelClass,
  SpeechModelClassification,
  StreamingSpeechPlan,
  SystemSpeechCapabilityStatus,
  VoiceInputSupport,
  dimensionsForPreset,
  isFaceReshapeIdentity,
  isSkinBeautyIdentity,
  MeetingRoomEngine
} from 'core_media';
import {
  AiAgentProfile,
  AiCapabilitySupport,
  AiCaptionDisplayMode,
  AiChatMode,
  AiKeyEndpointMismatch,
  AiKeyEndpointMismatchKind,
  AiKeyEndpointMismatchSeverity,
  AiModelCapabilities,
  AiProtocolDialect,
  AiReasoningEffort,
  AiSecretStoragePolicy,
  AiSpeechProfile,
  AiSpeechSourceMode,
  AiTranslationWorkingMode,
  AiVoiceInputMode,
  APP_LANGUAGE_STORAGE_KEY,
  AppearanceMode,
  AppLanguage,
  AppLanguageOption,
  AppLocale,
  AppStrings,
  SUPPORTED_APP_LANGUAGES,
  AppUpdateCheckPhase,
  AppUpdateUiState,
  CohavoraLazyDataSource,
  CopilotProbeResultUi,
  DEFAULT_AI_AGENT_PROFILE_ID,
  DEFAULT_AI_SPEECH_PROFILE_ID,
  DEFAULT_TRANSLATION_TARGET_LANGUAGE,
  DEFAULT_VAD_SILENCE_COMMIT_MS,
  DEFAULT_VAD_THRESHOLD_DB,
  MAX_AI_PROFILES,
  ParticipantUiState,
  RecordingPhase,
  RecordingStatus,
  UserSettings,
  VideoCodecPreference,
  VideoEncoderMode,
  VideoQualityPreset,
  WorkspaceMode,
  workspaceModeToNativeCode,
  buildRepeatVirtualScrollOptions,
  cloneAiAgentProfile,
  cloneAiSpeechProfile,
  createDefaultAiAgentProfile,
  createDefaultAiSpeechProfile,
  createDefaultUserSettings,
  createEmptyQosSnapshot,
  createIdleAppUpdateUiState,
  MIN_PANEL_OPACITY_PERCENT,
  MAX_PANEL_OPACITY_PERCENT,
  clampPanelOpacityDelta,
  panelOpacityDeltaFromPercent,
  panelOpacityPercentFromDelta,
  normalizeVideoCodecPreference
} from 'core_model';
import {
  AvatarCircle,
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_EFFECT_KEY,
  COHAVORA_IS_EXPANDED_LAYOUT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  EffectBackground, EffectInput, EffectScene, EffectState,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraCard,
  CohavoraOutlineButton,
  CohavoraPalette,
  CohavoraPrimaryButton,
  CohavoraSwitchRow,
  CohavoraTestTags,
  CohavoraTheme,
  StatusBadgePill,
  StatusBadgeTone,
  cardAltGlass,
  cardGlass,
  effectiveGlassBorder,
  inputGlass,
  isSimpleEffectMode,
  paletteForMode,
  topBarGradientColors
} from 'core_designsystem';
import {
  AiModelItemDelegate,
  AiProfileItemDelegate,
  AiProviderPresetItemDelegate,
  DiagEventItemDelegate,
  SettingsChoiceItemDelegate,
  SettingsComboBox,
  SettingsSearchResultDelegate
} from './SettingsDelegates';
import {
  AiChatProviderPreset,
  AiModelCatalogCancelableFetch,
  AiModelCatalogFetchResult,
  AiSpeechProviderPreset,
  AiSpeechSuggestedModel,
  LOCAL_LOOPBACK_OLLAMA_EXAMPLE,
  activeChatProfile,
  activeSpeechProfile,
  chatPresetSubtitle,
  chatPresetTitle,
  detectKeyEndpointMismatch,
  effectiveChatProfiles,
  effectiveSpeechProfiles,
  fetchAiModelCatalog,
  findChatProviderPresetById,
  findInvalidCustomHeaderLines,
  findSpeechProviderPresetById,
  formatCustomHeaders,
  getChatProviderPresets,
  getSpeechProviderPresets,
  inferDefaultSpeechModel,
  inferModelCapabilities,
  isAllowedAiEndpointUri,
  isAllowedSpeechEndpointUri,
  isLoopbackAiEndpoint,
  isSameSpeechOrigin,
  matchChatProviderPreset,
  matchSpeechProviderPreset,
  parseCustomHeaders,
  resolveChatPreviewUrl,
  resolveModelsUrlWithProtocol,
  resolveSpeechEndpointPreviewUrl,
  speechPresetSubtitle,
  speechPresetTitle,
  suggestedSpeechModelsForEndpoint
} from './AiProviderPresets';
import { SettingsMediaTester } from './SettingsMediaTester';
import { SettingsSearchIndex } from './SettingsSearchIndex';
import { SettingsStrings } from './SettingsStrings';
import {
  MediaEffectsSettingsSection,
  SettingsAudio3aDirectiveState,
  SettingsAudioDiagnosticsState,
  SettingsPluginCatalogItem,
  SettingsVideoSummaryState,
  createDefaultAudio3aState,
  createDefaultVideoSummaryState
} from './effects/MediaEffectsSettingsSection';
import {
  AiModelOptionItem,
  AiProfileOptionItem,
  AiProviderPresetOptionItem,
  AiSettingsProfileScope,
  AiSettingsSubTab,
  SettingsCallbacks,
  SettingsChoiceOptionItem,
  SettingsCountSyncListener,
  SettingsNavRequest,
  SettingsPage,
  SettingsSearchEntry,
  SettingsShareProtectionConfig,
  aiModelOptionKey,
  aiModelOptionSameContent,
  aiProfileOptionKey,
  aiProviderPresetKey,
  audioRouteKey,
  audioRouteSameContent,
  createDefaultSettingsCallbacks,
  createDefaultSettingsShareConfig,
  createIdleCopilotProbeResult,
  diagEventKey,
  diagEventSameContent,
  searchEntryKey,
  searchEntrySameContent,
  settingsChoiceOptionKey
} from './SettingsTypes';

class LocalCameraXComponentController extends XComponentController {
  private readonly onReady: (surfaceId: string) => void;
  private readonly onDestroyed: () => void;

  constructor(onReady: (surfaceId: string) => void, onDestroyed: () => void) {
    super();
    this.onReady = onReady;
    this.onDestroyed = onDestroyed;
  }

  override onSurfaceCreated(surfaceId: string): void {
    this.onReady(surfaceId);
  }

  override onSurfaceDestroyed(_surfaceId: string): void {
    this.onDestroyed();
  }
}

@Component
struct SettingsDirectoryRow {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;

  @Prop title: string = '';
  @Prop summary: string = '';
  @Prop highlighted: boolean = false;
  @Prop symbolRes: Resource = $r('sys.symbol.gearshape_fill');
  onTap: () => void = () => {};

  build() {
    Row({ space: 10 }) {
      Row({ space: 11 }) {
        Stack({ alignContent: Alignment.Center }) {
          SymbolGlyph(this.symbolRes)
            .fontSize(17)
            .fontColor([
              this.highlighted
                ? paletteForMode(this.themeMode).onAccent
                : paletteForMode(this.themeMode).accent
            ])
            .accessibilityLevel('no')
        }
        .width(30)
        .height(30)
        .borderRadius(9)
        .backgroundColor(
          this.highlighted
            ? paletteForMode(this.themeMode).accent
            : paletteForMode(this.themeMode).accentSoft
        )

        Text(this.title)
          .fontSize(14)
          .fontWeight(FontWeight.Medium)
          .fontColor(
            this.highlighted ? paletteForMode(this.themeMode).accent : paletteForMode(this.themeMode).text
          )
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
      }
      .layoutWeight(1)
      .alignItems(VerticalAlign.Center)

      Row({ space: 4 }) {
        if (this.summary.length > 0) {
          Text(this.summary)
            .fontSize(12)
            .fontColor(paletteForMode(this.themeMode).textSub)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .constraintSize({ maxWidth: 156 })
        }
        SymbolGlyph($r('sys.symbol.chevron_right'))
          .fontSize(15)
          .fontColor([paletteForMode(this.themeMode).textMuted])
          .accessibilityLevel('no')
      }
      .alignItems(VerticalAlign.Center)
    }
    .width('100%')
    .alignItems(VerticalAlign.Center)
    .padding({ left: 14, right: 14, top: 13, bottom: 13 })
    .backgroundColor(
      this.highlighted ? paletteForMode(this.themeMode).accentSoft : 'transparent'
    )
    .onClick(() => {
      this.onTap();
    })
  }
}

@ComponentV2
struct SettingsSearchResultsRepeatListV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param effectMode: string = 'nebula';
  @Param panelOpacityDelta: number = 0;
  @Param entries: Array<SettingsSearchEntry> = [];
  @Param bottomInsetVp: number = 84;
  @Event onSelect: (chosen: SettingsSearchEntry) => void = (_chosen: SettingsSearchEntry) => {};

  build() {
    List({ space: 10 }) {
      Repeat<SettingsSearchEntry>(this.entries)
        .each((ri: RepeatItem<SettingsSearchEntry>) => {
          ListItem() {
            SettingsSearchResultDelegate({
              themeMode: this.themeMode,
              effectMode: this.effectMode,
              panelOpacityDelta: this.panelOpacityDelta,
              entry: ri.item,
              onSelect: (chosen: SettingsSearchEntry) => {
                this.onSelect(chosen);
              }
            })
          }
        })
        .key((entry: SettingsSearchEntry) => searchEntryKey(entry))
        .virtualScroll(buildRepeatVirtualScrollOptions(this.entries.length, true))
    }
    .width('100%')
    .layoutWeight(1)
    .contentEndOffset(this.bottomInsetVp)
    .scrollBar(BarState.Off)
    .cachedCount(4)
  }
}

@ComponentV2
struct SettingsAiModelsRepeatListV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param appLangCode: string = AppStrings.currentLanguageCode();
  @Param items: Array<AiModelOptionItem> = [];
  @Event onChoose: (modelId: string) => void = (_id: string) => {};

  build() {
    List({ space: 6 }) {
      Repeat<AiModelOptionItem>(this.items)
        .each((ri: RepeatItem<AiModelOptionItem>) => {
          ListItem() {
            AiModelItemDelegate({
              themeMode: this.themeMode,
              appLangCode: this.appLangCode,
              item: ri.item,
              onChoose: (modelId: string) => {
                this.onChoose(modelId);
              }
            })
          }
        })
        .key((item: AiModelOptionItem) => `${aiModelOptionKey(item)}_${item.selected}_${item.badgeText ?? ''}`)
        .virtualScroll(buildRepeatVirtualScrollOptions(this.items.length, true))
    }
    .width('100%')
    .constraintSize({ maxHeight: 320 })
    .cachedCount(6)
  }
}

@ComponentV2
struct AiProviderPresetsRepeatListV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param items: Array<AiProviderPresetOptionItem> = [];
  @Event onChoose: (presetId: string) => void = (_id: string) => {};

  build() {
    List({ space: 8 }) {
      Repeat<AiProviderPresetOptionItem>(this.items)
        .each((ri: RepeatItem<AiProviderPresetOptionItem>) => {
          ListItem() {
            AiProviderPresetItemDelegate({
              themeMode: this.themeMode,
              item: ri.item,
              onChoose: (presetId: string) => {
                this.onChoose(presetId);
              }
            })
          }
        })
        .key((item: AiProviderPresetOptionItem) => `${aiProviderPresetKey(item)}_${item.selected}`)
        .virtualScroll(buildRepeatVirtualScrollOptions(this.items.length, true))
    }
    .width('100%')
    .constraintSize({ maxHeight: 360 })
    .cachedCount(4)
  }
}

@ComponentV2
struct AiProfilesRepeatListV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param appLangCode: string = AppStrings.currentLanguageCode();
  @Param items: Array<AiProfileOptionItem> = [];
  @Event onSelectProfile: (profileId: string) => void = (_id: string) => {};
  @Event onDeleteProfile: (profileId: string) => void = (_id: string) => {};

  build() {
    List({ space: 8 }) {
      Repeat<AiProfileOptionItem>(this.items)
        .each((ri: RepeatItem<AiProfileOptionItem>) => {
          ListItem() {
            AiProfileItemDelegate({
              themeMode: this.themeMode,
              appLangCode: this.appLangCode,
              item: ri.item,
              onSelectProfile: (profileId: string) => {
                this.onSelectProfile(profileId);
              },
              onDeleteProfile: (profileId: string) => {
                this.onDeleteProfile(profileId);
              }
            })
          }
        })
        .key((item: AiProfileOptionItem) => `${aiProfileOptionKey(item)}_${item.selected}_${item.title}_${item.secretBadgeText}`)
        .virtualScroll(buildRepeatVirtualScrollOptions(this.items.length, true))
    }
    .width('100%')
    .constraintSize({ maxHeight: 340 })
    .cachedCount(4)
  }
}

@ComponentV2
struct AiSettingsChoicesRepeatListV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param items: Array<SettingsChoiceOptionItem> = [];
  @Event onChoose: (id: string) => void = (_id: string) => {};

  build() {
    List({ space: 8 }) {
      Repeat<SettingsChoiceOptionItem>(this.items)
        .each((ri: RepeatItem<SettingsChoiceOptionItem>) => {
          ListItem() {
            SettingsChoiceItemDelegate({
              themeMode: this.themeMode,
              item: ri.item,
              onChoose: (id: string) => {
                this.onChoose(id);
              }
            })
          }
        })
        .key((item: SettingsChoiceOptionItem) => `${settingsChoiceOptionKey(item)}_${item.selected}`)
        .virtualScroll(buildRepeatVirtualScrollOptions(this.items.length, true))
    }
    .width('100%')
    .constraintSize({ maxHeight: 340 })
    .cachedCount(4)
  }
}

@ComponentV2
struct SettingsDiagEventsRepeatListV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param appLangCode: string = AppStrings.currentLanguageCode();
  @Param records: Array<CrashEvidenceRecord> = [];

  build() {
    List({ space: 8 }) {
      Repeat<CrashEvidenceRecord>(this.records)
        .each((ri: RepeatItem<CrashEvidenceRecord>) => {
          ListItem() {
            DiagEventItemDelegate({
              themeMode: this.themeMode,
              appLangCode: this.appLangCode,
              record: ri.item
            })
          }
        })
        .key((rec: CrashEvidenceRecord) => diagEventKey(rec))
        .virtualScroll(buildRepeatVirtualScrollOptions(this.records.length, true))
    }
    .width('100%')
    .constraintSize({ maxHeight: 260 })
    .cachedCount(4)
  }
}

@Component({ freezeWhenInactive: true })
export struct SettingsScreen {
  private effectInput: EffectInput = new EffectInput();
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'nebula';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();
  @StorageLink(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;
  @StorageLink(COHAVORA_BOTTOM_INSET_VP_KEY) bottomAvoidInsetVp: number = 0;
  @StorageLink(COHAVORA_IS_EXPANDED_LAYOUT_KEY) @Watch('onExpandedLayoutChanged') isExpandedLayout: boolean = false;

  @Prop @Watch('onTabActiveChanged') isTabActive: boolean = true;
  @Prop @Watch('onSettingsPropChanged') settings: UserSettings = createDefaultUserSettings();
  @Prop @Watch('onProfilePropsChanged') displayName: string = '';
  @Prop @Watch('onProfilePropsChanged') accountEmail: string = '';
  @Prop @Watch('onProfilePropsChanged') accountPhone: string = '';
  @Prop @Watch('onProfilePropsChanged') accountSignature: string = '';
  @Prop userId: string = '';
  @Prop canChangePassword: boolean = true;
  meetingEngine?: MeetingRoomEngine;
  @Prop @Watch('onNavRequestChanged') navRequest: SettingsNavRequest | undefined = undefined;
  @Prop @Watch('onResetToRootNonceChanged') resetToRootNonce: number = 0;
  @Prop bottomNavInsetVp: number = 0;
  @Prop appVersion: string = '1.0.0';
  @Prop shareConfig: SettingsShareProtectionConfig = createDefaultSettingsShareConfig();
  @Prop updateState: AppUpdateUiState = createIdleAppUpdateUiState();
  callbacks: SettingsCallbacks = createDefaultSettingsCallbacks();

  @Prop hasChatSecret: boolean = false;
  @Prop hasSpeechSecret: boolean = false;
  @Prop savedChatKeyMismatch: AiKeyEndpointMismatch | null = null;
  @Prop chatProbeResult: CopilotProbeResultUi = createIdleCopilotProbeResult();
  @Prop speechProbeResult: CopilotProbeResultUi = createIdleCopilotProbeResult();
  @Prop @Watch('onReturnToCallerPropChanged') returnToCallerOnBack: boolean = false;
  @Prop biometricAvailable: boolean = false;
  @Prop biometricProtected: boolean = false;
  @Prop biometricBusy: boolean = false;
  @Prop activeWorkspaceMode: WorkspaceMode = WorkspaceMode.MEETING;
  @Prop restartErrorText: string = '';
  @Prop restartingBusy: boolean = false;

  @State currentPage: SettingsPage = SettingsPage.Root;
  @State avSubTabIndex: number = 0; // 0: Video, 1: Audio
  @State aiSubTab: AiSettingsSubTab = 'config';
  @State isWideLayout: boolean = false;
  @State localReturnToCaller: boolean = false;
  @State searchQuery: string = '';
  @State highlightedEntryId: string = '';
  @State highlightedAiItemId: string = '';
  @State highlightPulseActive: boolean = false;
  @State statusToast: string = '';

  // Profile editor drafts
  @State profileEditNickname: string = '';
  @State profileEditEmail: string = '';
  @State profileEditPhone: string = '';
  @State profileEditSig: string = '';
  @State profileSaving: boolean = false;

  // Local media preview & testers
  @State camPreviewActive: boolean = false;
  @State previewUsingNativeEffectPipeline: boolean = false;
  @State previewFrontCamera: boolean = true;
  @State hasPhysicalCamera: boolean = false;
  @State micTesting: boolean = false;
  @State micLevel: number = 0;
  @State micTestMessage: string = '';
  @State speakerTesting: boolean = false;
  @State speakerTestMessage: string = '';
  @State loopbackTesting: boolean = false;
  @State loopbackLevel: number = 0;
  @State loopbackStatusText: string = '';
  @State deviceCheckText: string = '';

  // E2EE diagnostic state
  @State e2eeKeyInput: string = '';
  @State e2eeDiagStatus: NativeE2eeStatus | null = null;
  @State e2eeKeyMessage: string = '';

  // AI Copilot models & 3-tab state
  @State aiApiKeyVisible: boolean = false;
  @State aiSpeechKeyVisible: boolean = false;
  @State chatApiKeyDraft: string = '';
  @State speechApiKeyDraft: string = '';
  @State localChatSecretFallback: string = '';
  @State localSpeechSecretFallback: string = '';
  @State fetchingAiModels: boolean = false;
  @State fetchingSpeechModels: boolean = false;
  @State hasFetchedSpeechModels: boolean = false;
  @State fetchedModelsRaw: Array<string> = [];
  @State fetchedSpeechModelsRaw: Array<string> = [];
  @State fetchedCapsByModel: Record<string, AiModelCapabilities> = {};
  @State aiModelFilter: string = '';
  @State aiSpeechModelFilter: string = '';
  @State aiModelMessage: string = '';
  @State aiModelMessageIsError: boolean = false;
  @State aiSpeechModelMessage: string = '';
  @State aiSpeechModelMessageIsError: boolean = false;
  @State showAdvancedAiParams: boolean = false;
  @State speechLanguageCustom: boolean = false;
  @State translationLanguageCustom: boolean = false;
  @State translationModelCustom: boolean = false;
  @State showAdvancedSpeechParams: boolean = false;
  @State showAdvancedTranslationParams: boolean = false;
  @State chatCustomHeadersDraft: string = '';
  @State speechCustomHeadersDraft: string = '';
  @State chatConnectTimeoutDraft: string = '10';
  @State chatIdleTimeoutDraft: string = '30';
  @State speechConnectTimeoutDraft: string = '10';
  @State speechIdleTimeoutDraft: string = '60';
  @State systemSpeechCap: SystemSpeechCapabilityStatus = SystemSpeechCapabilityStatus.UNAVAILABLE;
  @State infoDialogTitle: string = '';
  @State infoDialogBody: string = '';
  @State localChatProbeResult: CopilotProbeResultUi = createIdleCopilotProbeResult();
  @State localSpeechProbeResult: CopilotProbeResultUi = createIdleCopilotProbeResult();
  @State aiSheetVisible: boolean = false;
  @State aiActiveSheetKind: string = '';
  @State newProfileNameDraft: string = '';
  @State pendingDeleteProfileScope: AiSettingsProfileScope = 'chat';
  @State pendingDeleteProfileId: string = '';
  @State pendingDeleteProfileName: string = '';
  @StorageLink('cohavora_custom_theme_name') customThemeName: string = '';
  @State customThemeShareDraft: string = '';
  @State customThemeErrorText: string = '';
  @State customThemeBusy: boolean = false;
  private customThemeFallbackReqSeq: number = 0;
  private readonly customThemePersistence: CustomThemePersistence = new CustomThemePersistence();
  private panelOpacityPersistTimerId: number = -1;
  private pendingPanelOpacityDelta: number | null = null;

  // Kernel & Diagnostics state
  @State kernelSummary: KernelCapabilitySummary | null = null;
  @State encoderCaps: NativeVideoEncoderCapabilities | null = null;
  @State redactedReportText: string = '';
  @State diagEventsCount: number = 0;

  // Media Effects / AI Denoise / Plugin Catalog state
  @State fxDenoiseMode: string = 'gtcrn';
  @State fxAudioSourceBound: boolean = false;
  @State fxDirective3a: SettingsAudio3aDirectiveState = createDefaultAudio3aState();
  @State fxAudioDiagnostics: SettingsAudioDiagnosticsState | null = null;
  @State fxVideoSummary: SettingsVideoSummaryState = createDefaultVideoSummaryState();
  @State fxPluginCatalog: Array<SettingsPluginCatalogItem> = [];
  @State fxLastImportedPackId: string = '';
  @State fxE2eeBlockedPluginId: string = '';
  @State fxStatusMessage: string = '';
  private mediaEffectsListener: MediaEffectsControllerListener | null = null;

  // Password change drafts
  @State pwdCurrent: string = '';
  @State pwdNext: string = '';
  @State pwdConfirm: string = '';
  @State pwdSaving: boolean = false;
  @State pwdErrorText: string = '';

  // MVD Lazy data sources
  private searchResultsDataSource: CohavoraLazyDataSource<SettingsSearchEntry> =
    new CohavoraLazyDataSource<SettingsSearchEntry>();
  private aiModelsDataSource: CohavoraLazyDataSource<AiModelOptionItem> =
    new CohavoraLazyDataSource<AiModelOptionItem>();
  private audioRoutesDataSource: CohavoraLazyDataSource<AudioRouteEndpoint> =
    new CohavoraLazyDataSource<AudioRouteEndpoint>();
  private diagEventsDataSource: CohavoraLazyDataSource<CrashEvidenceRecord> =
    new CohavoraLazyDataSource<CrashEvidenceRecord>();

  @State searchResultsCount: number = 0;
  @State aiModelsCount: number = 0;
  @State audioRoutesCount: number = 0;
  @State searchResultsSnapshot: Array<SettingsSearchEntry> = [];
  @State aiModelsSnapshot: Array<AiModelOptionItem> = [];
  @State audioRoutesSnapshot: Array<AudioRouteEndpoint> = [];
  @State diagEventsSnapshot: Array<CrashEvidenceRecord> = [];

  private searchListener: SettingsCountSyncListener | null = null;
  private aiModelsListener: SettingsCountSyncListener | null = null;
  private routesListener: SettingsCountSyncListener | null = null;
  private diagListener: SettingsCountSyncListener | null = null;

  private readonly mediaTester: SettingsMediaTester = new SettingsMediaTester();
  private settingsPreviewLeaseId: number = 0;
  private localPreviewSurfaceId: string = '';
  private readonly localPreviewController: LocalCameraXComponentController = new LocalCameraXComponentController(
    (surfaceId: string) => {
      this.localPreviewSurfaceId = surfaceId;
      const ctx: common.Context | null = this.hostContext();
      if (this.camPreviewActive && ctx !== null && surfaceId.length > 0) {
        this.mediaTester.startLocalCameraPreview(ctx, surfaceId, this.previewFrontCamera).catch(() => {});
      }
    },
    () => {
      this.localPreviewSurfaceId = '';
      this.mediaTester.stopLocalCameraPreview().catch(() => {});
    }
  );
  private fallbackRouteController: OhosAudioRouteController | null = null;
  private lastHandledNavNonce: number = -1;
  private readonly aiListScroller: ListScroller = new ListScroller();
  private readonly subPageScroller: Scroller = new Scroller();
  private chatAutoFetchTimer: number = -1;
  private speechAutoFetchTimer: number = -1;
  private highlightFadeTimer: number = -1;
  private statusToastTimer: number = -1;
  private activeChatFetchHandle: AiModelCatalogCancelableFetch | null = null;
  private activeSpeechFetchHandle: AiModelCatalogCancelableFetch | null = null;
  private chatFetchEpoch: number = 0;
  private speechFetchEpoch: number = 0;
  private lastSyncedChatProfileId: string = '';
  private lastSyncedSpeechProfileId: string = '';
  private lastScheduledChatFetchSig: string = '';
  private lastScheduledSpeechFetchSig: string = '';
  private lastSyncedChatHeadersRaw: string = '';
  private lastSyncedSpeechHeadersRaw: string = '';

  aboutToAppear(): void {
    this.searchListener = new SettingsCountSyncListener(() => {
      this.searchResultsCount = this.searchResultsDataSource.totalCount();
    });
    this.aiModelsListener = new SettingsCountSyncListener(() => {
      this.aiModelsCount = this.aiModelsDataSource.totalCount();
    });
    this.routesListener = new SettingsCountSyncListener(() => {
      this.audioRoutesCount = this.audioRoutesDataSource.totalCount();
    });
    this.diagListener = new SettingsCountSyncListener(() => {
      this.diagEventsCount = this.diagEventsDataSource.totalCount();
    });

    this.searchResultsDataSource.registerDataChangeListener(this.searchListener);
    this.aiModelsDataSource.registerDataChangeListener(this.aiModelsListener);
    this.audioRoutesDataSource.registerDataChangeListener(this.routesListener);
    this.diagEventsDataSource.registerDataChangeListener(this.diagListener);

    this.previewFrontCamera = this.settings.preferFrontCamera;
    this.isWideLayout = this.isExpandedLayout;
    CohavoraTheme.setToneResolver((userTone: number, tonePolicy: number, bgRgb: number, meanLuma: number): number => {
      return KernelNativeBridge.resolveEffectiveTone(userTone, tonePolicy, bgRgb, meanLuma);
    });
    this.callbacks.onEnsureCustomThemeRestored?.();
    if (this.returnToCallerOnBack) {
      this.localReturnToCaller = true;
    }
    this.systemSpeechCap = VoiceInputSupport.probeSystemSpeechCapability('zh-CN');
    this.syncProfileDrafts();
    this.syncAiDraftsFromSettings(true);
    this.probeHardwareAndKernel();
    this.refreshAudioRoutes();
    this.refreshE2eeStatus();
    this.refreshDiagEvidence();
    if (this.meetingEngine !== undefined) {
      this.meetingEngine.ensureMediaEffectsRuntimeBound();
      const fxCtrl: MediaEffectsController = this.meetingEngine.getMediaEffectsController();
      this.syncMediaEffectsState(fxCtrl.getState());
      fxCtrl.getVideoEffectDiagnosticsJson();
      const fxListener: MediaEffectsControllerListener = {
        onStateChanged: (nextState: MediaEffectsUiState) => {
          this.syncMediaEffectsState(nextState);
        }
      };
      this.mediaEffectsListener = fxListener;
      fxCtrl.addListener(fxListener);
    }
    this.applyIncomingNavRequest();

    if (this.callbacks.onBackHandlerRegister !== undefined) {
      this.callbacks.onBackHandlerRegister((): boolean => {
        if (this.infoDialogTitle.length > 0) {
          this.closeAiInfoDialog();
          return true;
        }
        if (this.aiSheetVisible) {
          this.closeAiSheet();
          return true;
        }
        if (this.currentPage === SettingsPage.AiAssistant && this.isReturningToCaller()) {
          return this.handleBackAction();
        }
        if (!this.isWideLayout && this.currentPage !== SettingsPage.Root) {
          return this.handleBackAction();
        }
        return false;
      });
    }
    this.notifySubPageState(this.currentPage);
  }

  aboutToDisappear(): void {
    this.flushPendingPanelOpacityDelta();
    this.commitAllPendingAiApiKeys();
    this.clearAiTimersAndFetches();
    this.releaseNativeSettingsPreview();
    this.mediaTester.stopAll().catch(() => {});
    if (this.fallbackRouteController !== null) {
      this.fallbackRouteController.stop();
      this.fallbackRouteController = null;
    }
    if (this.callbacks.onBackHandlerRegister !== undefined) {
      this.callbacks.onBackHandlerRegister((): boolean => false);
    }
    if (this.searchListener !== null) {
      this.searchResultsDataSource.unregisterDataChangeListener(this.searchListener);
    }
    if (this.aiModelsListener !== null) {
      this.aiModelsDataSource.unregisterDataChangeListener(this.aiModelsListener);
    }
    if (this.routesListener !== null) {
      this.audioRoutesDataSource.unregisterDataChangeListener(this.routesListener);
    }
    if (this.diagListener !== null) {
      this.diagEventsDataSource.unregisterDataChangeListener(this.diagListener);
    }
    if (this.meetingEngine !== undefined && this.mediaEffectsListener !== null) {
      this.meetingEngine.getMediaEffectsController().removeListener(this.mediaEffectsListener);
    }
    this.mediaEffectsListener = null;
  }

  private flushPendingPanelOpacityDelta(): void {
    if (this.panelOpacityPersistTimerId >= 0) {
      clearTimeout(this.panelOpacityPersistTimerId);
      this.panelOpacityPersistTimerId = -1;
    }
    if (this.pendingPanelOpacityDelta !== null) {
      const targetDelta: number = clampPanelOpacityDelta(this.pendingPanelOpacityDelta);
      this.pendingPanelOpacityDelta = null;
      this.patchSettings((draft: UserSettings) => {
        draft.panelOpacityDelta = targetDelta;
      });
    }
  }

  private handlePanelOpacitySliderChange(rawPercent: number, mode: SliderChangeMode): void {
    const nextDelta: number = panelOpacityDeltaFromPercent(rawPercent);
    CohavoraTheme.setPanelOpacityDelta(nextDelta);
    this.pendingPanelOpacityDelta = nextDelta;
    if (mode === SliderChangeMode.End || mode === SliderChangeMode.Click) {
      this.flushPendingPanelOpacityDelta();
      return;
    }
    if (this.panelOpacityPersistTimerId >= 0) {
      clearTimeout(this.panelOpacityPersistTimerId);
    }
    this.panelOpacityPersistTimerId = setTimeout(() => {
      this.panelOpacityPersistTimerId = -1;
      this.flushPendingPanelOpacityDelta();
    }, 150);
  }

  private resolveDenoiseEnum(mode: string): AudioDenoiseModeUi {
    const clean: string = mode.trim().toLowerCase();
    if (clean === 'off') {
      return AudioDenoiseModeUi.OFF;
    }
    if (clean === 'rnnoise') {
      return AudioDenoiseModeUi.RNNOISE;
    }
    if (clean === 'plugin') {
      return AudioDenoiseModeUi.PLUGIN;
    }
    return AudioDenoiseModeUi.GTCRN;
  }

  private syncMediaEffectsState(state: MediaEffectsUiState): void {
    this.fxDenoiseMode = state.audioDenoiseMode;
    this.fxAudioSourceBound = state.audioSourceBound;
    this.fxDirective3a = {
      keepPlatformAec: state.last3aDirective.keepPlatformAec,
      disablePlatformNs: state.last3aDirective.disablePlatformNs,
      keepPlatformAgc: state.last3aDirective.keepPlatformAgc
    };
    const diag: AudioUplinkDiagnosticsUi | null = state.audioDiagnostics;
    this.fxAudioDiagnostics = diag !== null
      ? {
          activeNsBackend: diag.activeNsBackend,
          framesProcessed: diag.framesProcessed,
          framesFailed: diag.framesFailed,
          framesBypassed: diag.framesBypassed,
          lockWaitP50Us: diag.lockWaitP50Us,
          lockWaitP99Us: diag.lockWaitP99Us,
          lockWaitMaxUs: diag.lockWaitMaxUs,
          frameTimeP50Us: diag.frameTimeP50Us,
          frameTimeP99Us: diag.frameTimeP99Us,
          frameTimeMaxUs: diag.frameTimeMaxUs,
          auxSinkP50Us: diag.auxSinkP50Us,
          auxSinkP99Us: diag.auxSinkP99Us,
          auxSinkMaxUs: diag.auxSinkMaxUs,
          pluginErrors: diag.pluginErrors,
          pluginFaulted: diag.pluginFaulted
        }
      : null;
    this.fxVideoSummary = {
      runtimeBound: state.runtimeBound,
      videoSourceAttached: state.videoSourceAttached,
      virtualBgMode: state.videoConfig.virtualBackground.mode,
      beautyActive: state.videoConfig.beauty.enabled && !isSkinBeautyIdentity(state.videoConfig.beauty),
      reshapeActive: state.videoConfig.reshape.enabled && !isFaceReshapeIdentity(state.videoConfig.reshape),
      activeExternalPluginId: state.videoConfig.externalPlugin.active
        ? state.videoConfig.externalPlugin.activePluginId
        : '',
      e2eeRequired: state.e2eeRequired,
      lutId: state.videoConfig.beauty.lutId,
      lutStrength: state.videoConfig.beauty.lutStrength,
      videoDiagnosticsJson: state.videoDiagnosticsJson ?? ''
    };
    const nextCatalog: Array<SettingsPluginCatalogItem> = [];
    for (let i: number = 0; i < state.catalog.length; i++) {
      const c: PluginCatalogItemUi = state.catalog[i];
      nextCatalog.push({
        pluginId: c.pluginId,
        version: c.version,
        moduleLabel: c.moduleLabel,
        capabilitiesMask: c.capabilitiesMask,
        isBuiltin: c.isBuiltin,
        isSignedVerified: c.isSignedVerified,
        active: c.active,
        e2eeBlocked: c.e2eeBlocked,
        supportsAudio: c.supportsAudio,
        supportsVideo: c.supportsVideo,
        supportsInference: c.supportsInference,
        isTrustedForE2ee: c.isTrustedForE2ee
      });
    }
    this.fxPluginCatalog = nextCatalog;
    this.fxLastImportedPackId = state.lastImportedPackId;
    this.fxE2eeBlockedPluginId = state.e2eeBlockedPluginId;
    this.fxStatusMessage = state.lastActionError ? state.lastActionMessage : '';
  }

  onSettingsPropChanged(): void {
    this.syncAiDraftsFromSettings(false);
    this.syncAiModelOptions();
    this.refreshAudioRoutes();
  }

  onProfilePropsChanged(): void {
    if (!this.profileSaving) {
      this.syncProfileDrafts();
    }
  }

  onTabActiveChanged(): void {
    if (!this.isTabActive && this.camPreviewActive) {
      this.releaseNativeSettingsPreview();
    }
  }

  onExpandedLayoutChanged(): void {
    if (this.isExpandedLayout && !this.isWideLayout) {
      this.isWideLayout = true;
      this.notifySubPageState();
    }
  }

  private syncProfileDrafts(): void {
    this.profileEditNickname = this.displayName;
    this.profileEditEmail = this.accountEmail;
    this.profileEditPhone = this.accountPhone;
    this.profileEditSig = this.accountSignature;
  }

  onNavRequestChanged(): void {
    this.applyIncomingNavRequest();
  }

  onReturnToCallerPropChanged(): void {
    if (this.returnToCallerOnBack) {
      this.localReturnToCaller = true;
    }
  }

  onResetToRootNonceChanged(): void {
    this.commitAllPendingAiApiKeys();
    this.closeAiInfoDialog();
    this.closeAiSheet();
    this.releaseNativeSettingsPreview();
    this.mediaTester.stopAll().catch(() => {});
    this.camPreviewActive = false;
    this.micTesting = false;
    this.speakerTesting = false;
    this.loopbackTesting = false;
    this.localReturnToCaller = false;
    this.currentPage = SettingsPage.Root;
    this.searchQuery = '';
    this.notifySubPageState(SettingsPage.Root);
  }

  private applyIncomingNavRequest(): void {
    if (this.navRequest === undefined) {
      return;
    }
    if (this.navRequest.nonce === this.lastHandledNavNonce) {
      return;
    }
    this.lastHandledNavNonce = this.navRequest.nonce;
    this.commitAllPendingAiApiKeys();
    this.localReturnToCaller = this.navRequest.returnToCallerOnBack === true;
    this.searchQuery = '';
    const highlightId: string = (this.navRequest.highlightItemId ?? '').trim();
    let targetAiSubTab: AiSettingsSubTab | undefined = this.navRequest.aiSubTab;
    if (targetAiSubTab === undefined && this.navRequest.page === SettingsPage.AiAssistant) {
      if (highlightId.length > 0) {
        const entry: SettingsSearchEntry | null = SettingsSearchIndex.findEntryById(highlightId, this.appLangCode);
        if (entry !== null && entry.aiSubTab !== undefined) {
          targetAiSubTab = entry.aiSubTab;
        }
      }
      if (targetAiSubTab === undefined) {
        if (this.navRequest.subTabIndex === 1) {
          targetAiSubTab = 'speech';
        } else if (this.navRequest.subTabIndex === 2) {
          targetAiSubTab = 'copilot';
        } else {
          targetAiSubTab = 'config';
        }
      }
    }
    this.navigateToPage(
      this.navRequest.page,
      this.navRequest.subTabIndex,
      targetAiSubTab,
      highlightId
    );
    if (this.callbacks.onConsumeNavRequest !== undefined) {
      this.callbacks.onConsumeNavRequest();
    }
  }

  private hostContext(): common.Context | null {
    try {
      const ctx: Context | undefined = this.getUIContext().getHostContext();
      return ctx !== undefined ? (ctx as common.Context) : null;
    } catch (_) {
      return null;
    }
  }

  private probeHardwareAndKernel(): void {
    const ctx: common.Context | null = this.hostContext();
    if (ctx !== null) {
      try {
        const cap: OhosCameraCapturer = new OhosCameraCapturer(ctx);
        this.hasPhysicalCamera = cap.hasHardwareCamera();
      } catch (_) {
        this.hasPhysicalCamera = false;
      }
    }

    try {
      this.kernelSummary = KernelInfoProvider.getCapabilitiesSummary();
      this.encoderCaps = KernelInfoProvider.getVideoEncoderCapabilities();
      this.redactedReportText = DiagnosticsSupport.buildRedactedReport(
        this.settings.serverUrl,
        this.meetingEngine !== undefined ? this.meetingEngine.getState().meetingId : '',
        this.meetingEngine !== undefined ? this.meetingEngine.getLatestQos() : createEmptyQosSnapshot()
      );
    } catch (_) {
      this.kernelSummary = null;
      this.encoderCaps = null;
    }
  }

  private refreshDiagEvidence(): void {
    const ctx: common.Context | null = this.hostContext();
    if (ctx === null) {
      return;
    }
    try {
      const store: CrashEvidenceStore = new CrashEvidenceStore(ctx);
      const records: Array<CrashEvidenceRecord> = store.loadRecent().slice(0, 10);
      this.diagEventsDataSource.updateItems(records, diagEventKey, diagEventSameContent);
      this.diagEventsSnapshot = this.diagEventsDataSource.getAllSnapshot();
      this.diagEventsCount = this.diagEventsSnapshot.length;
    } catch (_) {
      this.diagEventsDataSource.updateItems([], diagEventKey, diagEventSameContent);
      this.diagEventsSnapshot = [];
      this.diagEventsCount = 0;
    }
  }

  private refreshAudioRoutes(): void {
    let controller: OhosAudioRouteController;
    if (this.meetingEngine !== undefined) {
      controller = this.meetingEngine.getAudioRouteController();
    } else {
      if (this.fallbackRouteController === null) {
        this.fallbackRouteController = new OhosAudioRouteController();
        this.fallbackRouteController.start(this.settings.speakerDefaultOn);
      }
      controller = this.fallbackRouteController;
    }
    const routes: Array<AudioRouteEndpoint> = controller.listAvailableRoutes();
    this.audioRoutesDataSource.updateItems(routes, audioRouteKey, audioRouteSameContent);
    this.audioRoutesSnapshot = this.audioRoutesDataSource.getAllSnapshot();
    this.audioRoutesCount = this.audioRoutesSnapshot.length;
  }

  private refreshE2eeStatus(): void {
    if (this.meetingEngine === undefined || this.meetingEngine.getRoomHandle() <= 0) {
      this.e2eeDiagStatus = null;
      return;
    }
    try {
      this.e2eeDiagStatus = KernelNativeBridge.roomE2eeGetStatus(this.meetingEngine.getRoomHandle());
    } catch (_) {
      this.e2eeDiagStatus = null;
    }
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private t(key: string): string {
    return SettingsStrings.tr(key, this.appLangCode);
  }

  private effectiveBottomInsetVp(): number {
    return Math.max(this.bottomNavInsetVp, this.bottomAvoidInsetVp, 84);
  }

  private notifySubPageState(targetPage?: SettingsPage): void {
    const effectivePage: SettingsPage = targetPage !== undefined ? targetPage : this.currentPage;
    if (this.callbacks.onSubPageChanged !== undefined) {
      this.callbacks.onSubPageChanged(!this.isWideLayout && effectivePage !== SettingsPage.Root);
    }
  }

  private navigateToPage(
    page: SettingsPage,
    subTabIndex: number = 0,
    targetAiSubTab?: AiSettingsSubTab,
    targetHighlightId: string = ''
  ): void {
    if (this.currentPage === SettingsPage.AiAssistant && page !== SettingsPage.AiAssistant) {
      this.commitAllPendingAiApiKeys();
    }
    if (this.currentPage === SettingsPage.Profile && page !== SettingsPage.Profile) {
      this.pwdCurrent = '';
      this.pwdNext = '';
      this.pwdConfirm = '';
      this.pwdErrorText = '';
    }
    this.mediaTester.stopAll().catch(() => {});
    this.releaseNativeSettingsPreview();
    this.camPreviewActive = false;
    this.micTesting = false;
    this.speakerTesting = false;

    const resolvedAiTab: AiSettingsSubTab = targetAiSubTab !== undefined
      ? targetAiSubTab
      : (subTabIndex === 1 ? 'speech' : (subTabIndex === 2 ? 'copilot' : this.aiSubTab));

    let appliedInAnim: boolean = false;
    try {
      this.getUIContext().animateTo({ duration: 180, curve: Curve.EaseOut }, () => {
        appliedInAnim = true;
        this.currentPage = page;
        if (page === SettingsPage.AudioVideo) {
          this.avSubTabIndex = subTabIndex === 1 ? 1 : 0;
        } else if (page === SettingsPage.AiAssistant) {
          this.aiSubTab = resolvedAiTab;
        }
        this.loopbackTesting = false;
      });
    } catch (_) {
      // Fallback when UIContext is unavailable (e.g. initial mount)
    }
    if (!appliedInAnim) {
      this.currentPage = page;
      if (page === SettingsPage.AudioVideo) {
        this.avSubTabIndex = subTabIndex === 1 ? 1 : 0;
      } else if (page === SettingsPage.AiAssistant) {
        this.aiSubTab = resolvedAiTab;
      }
      this.loopbackTesting = false;
    }

    if (page === SettingsPage.AboutDiagnostics) {
      this.probeHardwareAndKernel();
      this.refreshDiagEvidence();
    } else if (page === SettingsPage.SecurityPrivacy) {
      this.refreshE2eeStatus();
    } else if (page === SettingsPage.AudioVideo) {
      this.refreshAudioRoutes();
      this.meetingEngine?.getMediaEffectsController().getVideoEffectDiagnosticsJson();
    } else if (page === SettingsPage.AiAssistant) {
      this.syncAiDraftsFromSettings(false);
      if (resolvedAiTab === 'speech') {
        this.refreshSystemSpeechCapability();
      }
      if (targetHighlightId.length > 0) {
        this.focusAndHighlightAiItem(resolvedAiTab, targetHighlightId);
      }
      if (resolvedAiTab === 'config' && this.fetchedModelsRaw.length === 0) {
        this.scheduleChatModelAutoFetch(120);
      } else if (resolvedAiTab === 'speech' && this.fetchedSpeechModelsRaw.length === 0) {
        this.scheduleSpeechModelAutoFetch(120);
      }
    }
    if (page !== SettingsPage.AiAssistant && page !== SettingsPage.Root) {
      this.scrollNonAiSubPageForTarget(page, targetHighlightId);
    }
    this.notifySubPageState(page);
  }

  private scrollNonAiSubPageForTarget(page: SettingsPage, targetId: string): void {
    const yOffset: number = this.nonAiScrollOffsetForTarget(page, targetId);
    setTimeout(() => {
      try {
        if (yOffset <= 0) {
          this.subPageScroller.scrollEdge(Edge.Top);
        } else {
          this.subPageScroller.scrollTo({
            xOffset: 0,
            yOffset: yOffset,
            animation: { duration: 240, curve: Curve.EaseOut }
          });
        }
      } catch (_err) {
      }
    }, 90);
  }

  private nonAiScrollOffsetForTarget(page: SettingsPage, targetId: string): number {
    if (targetId.length === 0) {
      return 0;
    }
    if (page === SettingsPage.Profile && targetId === 'profile_change_password') {
      return 280;
    }
    if (page === SettingsPage.General) {
      if (targetId === 'app_language') return 260;
      if (targetId === 'network_hud') return 420;
      if (targetId === 'join_defaults') return 520;
    }
    if (page === SettingsPage.AudioVideo) {
      if (targetId === 'video_encoder') return 320;
      if (targetId === 'video_codec_pref') return 480;
      if (targetId === 'local_recorder') return 360;
    }
    if (page === SettingsPage.SecurityPrivacy && targetId === 'security_biometric') {
      return 260;
    }
    return 0;
  }

  private isReturningToCaller(): boolean {
    return this.localReturnToCaller;
  }

  private handleBackAction(): boolean {
    if (this.currentPage === SettingsPage.AiAssistant) {
      this.commitAllPendingAiApiKeys();
    }
    if (this.currentPage === SettingsPage.AiAssistant && this.isReturningToCaller()) {
      const handler: (() => void) | undefined =
        this.callbacks.onNavigateBackToCaller;
      this.localReturnToCaller = false;
      this.currentPage = SettingsPage.Root;
      this.searchQuery = '';
      this.notifySubPageState(SettingsPage.Root);
      if (handler !== undefined) {
        handler();
      }
      return true;
    }
    this.localReturnToCaller = false;
    this.navigateBackToRoot();
    return true;
  }

  private navigateBackToRoot(): void {
    this.localReturnToCaller = false;
    this.navigateToPage(SettingsPage.Root, 0);
  }

  private updateSearchResults(query: string): void {
    this.searchQuery = query;
    const matches: Array<SettingsSearchEntry> = SettingsSearchIndex.search(query, this.appLangCode);
    this.searchResultsDataSource.updateItems(matches, searchEntryKey, searchEntrySameContent);
    this.searchResultsSnapshot = this.searchResultsDataSource.getAllSnapshot();
    this.searchResultsCount = this.searchResultsSnapshot.length;
  }

  private patchSettings(mutator: (draft: UserSettings) => void): void {
    this.callbacks.onUpdateSettings(mutator);
  }

  private selectTheme(mode: AppearanceMode): void {
    CohavoraTheme.setAppearanceMode(mode);
    this.callbacks.onSelectAppearance(mode);
  }

  private beginCustomThemeSeq(): number {
    if (this.callbacks.onBeginCustomThemeMutation !== undefined) {
      return this.callbacks.onBeginCustomThemeMutation();
    }
    this.customThemeFallbackReqSeq += 1;
    return this.customThemeFallbackReqSeq;
  }

  private currentCustomThemeSeq(): number {
    if (this.callbacks.onGetCustomThemeRequestSeq !== undefined) {
      return this.callbacks.onGetCustomThemeRequestSeq();
    }
    return this.customThemeFallbackReqSeq;
  }

  private selectVisualEffectMode(mode: string): void {
    const normalized: string = CohavoraTheme.normalizeVisualEffectMode(mode);
    if (normalized === 'custom' && !CohavoraTheme.hasCustomThemeLoaded()) {
      this.customThemeErrorText = this.t('fx_custom_sub_empty');
      return;
    }
    if (normalized !== 'custom') {
      this.beginCustomThemeSeq();
      this.customThemeBusy = false;
    }
    CohavoraTheme.setVisualEffectMode(normalized);
    this.patchSettings((draft: UserSettings) => {
      draft.visualEffectMode = normalized;
    });
  }

  private customThemeDir(ctx: common.Context): string {
    return `${ctx.filesDir}/visual_effects`;
  }

  private ensureCustomThemeDir(ctx: common.Context): string {
    const dir: string = this.customThemeDir(ctx);
    try {
      if (!fileIo.accessSync(dir)) {
        fileIo.mkdirSync(dir, true);
      }
    } catch (_) {
      try {
        fileIo.mkdirSync(dir, true);
      } catch (_) {
      }
    }
    return dir;
  }

  private deleteFileQuietly(path: string): void {
    try {
      if (fileIo.accessSync(path)) {
        fileIo.unlinkSync(path);
      }
    } catch (_) {
    }
  }

  private async commitVersionedThemeAsync(
    ctx: common.Context,
    kind: string,
    payload: Uint8Array,
    reqSeq: number
  ): Promise<Array<string> | null> {
    const dir: string = this.ensureCustomThemeDir(ctx);
    return this.customThemePersistence.commitVersionedThemeAsync(
      dir,
      kind,
      payload,
      reqSeq,
      (): number => this.currentCustomThemeSeq()
    );
  }

  private async pickAndImportCustomThemeZip(): Promise<void> {
    if (this.customThemeBusy) {
      return;
    }
    const reqSeq: number = this.beginCustomThemeSeq();
    this.customThemeBusy = true;
    this.customThemeErrorText = '';
    try {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const docPicker: picker.DocumentViewPicker = new picker.DocumentViewPicker(ctx);
      const selectOpts: picker.DocumentSelectOptions = new picker.DocumentSelectOptions();
      selectOpts.maxSelectNumber = 1;
      selectOpts.fileSuffixFilters = ['.cohatheme', '.zip', '.*'];
      const uris: Array<string> = await docPicker.select(selectOpts);
      if (reqSeq !== this.currentCustomThemeSeq() || uris.length === 0 || uris[0].length === 0) {
        return;
      }
      const maxArchiveBytes: number = 20 * 1024 * 1024;
      const srcFile: fileIo.File = await fileIo.open(uris[0], fileIo.OpenMode.READ_ONLY);
      let bytes: Uint8Array | null = null;
      try {
        const stat: fileIo.Stat = await fileIo.stat(srcFile.fd);
        if (stat.size <= 0 || stat.size > maxArchiveBytes) {
          if (reqSeq === this.currentCustomThemeSeq()) {
            this.customThemeErrorText = this.t('fx_custom_read_failed');
          }
          return;
        }
        bytes = await this.customThemePersistence.readAllBytesFromFileAsync(srcFile, stat.size);
      } finally {
        await fileIo.close(srcFile);
      }
      if (reqSeq !== this.currentCustomThemeSeq()) {
        return;
      }
      if (bytes === null || bytes.byteLength <= 0) {
        this.customThemeErrorText = this.t('fx_custom_read_failed');
        return;
      }
      const checkRes: Array<string> = KernelNativeBridge.validateThemeZip(bytes);
      if (checkRes[0] !== '1') {
        const reason: string = checkRes.length > 2 && checkRes[2].length > 0 ? checkRes[2] : (checkRes[1] ?? '');
        this.customThemeErrorText = `${this.t('fx_custom_invalid_prefix')}${reason}`;
        return;
      }
      const res: Array<string> | null = await this.commitVersionedThemeAsync(ctx, 'zip', bytes, reqSeq);
      if (reqSeq !== this.currentCustomThemeSeq()) {
        return;
      }
      if (res === null) {
        this.customThemeErrorText = this.t('fx_custom_save_failed');
        return;
      }
      if (res[0] === '1') {
        const resolvedName: string = res.length > 3 && res[3].length > 0 ? res[3] : this.t('fx_custom_unnamed');
        const tonePolicy: number = res.length > 4 ? Number(res[4]) || 0 : 0;
        const bgRgb: number = res.length > 5 ? (Number(res[5]) >>> 0) : 0;
        const rawLuma: number = res.length > 6 ? Number(res[6]) : -1;
        const meanLuma: number = Number.isFinite(rawLuma) ? rawLuma : -1;
        CohavoraTheme.setCustomThemeMeta(true, resolvedName, tonePolicy, bgRgb, meanLuma);
        CohavoraTheme.bumpCustomThemeRevision();
        this.callbacks.onCustomThemeStateChanged?.(true, reqSeq);
        CohavoraTheme.setVisualEffectMode('custom');
        if (this.settings.visualEffectMode !== 'custom') {
          this.patchSettings((draft: UserSettings) => {
            draft.visualEffectMode = 'custom';
          });
        }
        this.showToastMsg(this.t('fx_custom_applied_toast'));
      } else if (res[1] !== 'STALE_REQUEST') {
        const reason: string = res.length > 2 && res[2].length > 0 ? res[2] : (res[1] ?? '');
        this.customThemeErrorText = `${this.t('fx_custom_invalid_prefix')}${reason}`;
      }
    } catch (_) {
      if (reqSeq === this.currentCustomThemeSeq()) {
        this.customThemeErrorText = this.t('fx_custom_read_failed');
      }
    } finally {
      if (reqSeq === this.currentCustomThemeSeq()) {
        this.customThemeBusy = false;
      }
    }
  }

  private async applyCustomThemeShareCode(rawCode: string): Promise<boolean> {
    const code: string = rawCode.trim();
    this.customThemeErrorText = '';
    if (code.length === 0) {
      this.customThemeErrorText = this.t('fx_custom_code_placeholder');
      return false;
    }
    const checkRes: Array<string> = KernelNativeBridge.validateThemeShareCode(code);
    if (checkRes[0] !== '1') {
      const reason: string = checkRes.length > 2 && checkRes[2].length > 0 ? checkRes[2] : (checkRes[1] ?? '');
      this.customThemeErrorText = `${this.t('fx_custom_invalid_prefix')}${reason}`;
      return false;
    }
    const reqSeq: number = this.beginCustomThemeSeq();
    this.customThemeBusy = true;
    try {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const codeBytes: Uint8Array = this.customThemePersistence.encodeUtf8Bytes(code);
      const res: Array<string> | null = await this.commitVersionedThemeAsync(ctx, 'share', codeBytes, reqSeq);
      if (reqSeq !== this.currentCustomThemeSeq()) {
        return false;
      }
      if (res === null) {
        this.customThemeErrorText = this.t('fx_custom_save_failed');
        return false;
      }
      if (res[0] === '1') {
        const resolvedName: string = res.length > 3 && res[3].length > 0 ? res[3] : this.t('fx_custom_unnamed');
        const tonePolicy: number = res.length > 4 ? Number(res[4]) || 0 : 0;
        const bgRgb: number = res.length > 5 ? (Number(res[5]) >>> 0) : 0;
        const rawLuma: number = res.length > 6 ? Number(res[6]) : -1;
        const meanLuma: number = Number.isFinite(rawLuma) ? rawLuma : -1;
        CohavoraTheme.setCustomThemeMeta(true, resolvedName, tonePolicy, bgRgb, meanLuma);
        CohavoraTheme.bumpCustomThemeRevision();
        this.callbacks.onCustomThemeStateChanged?.(true, reqSeq);
        CohavoraTheme.setVisualEffectMode('custom');
        if (this.settings.visualEffectMode !== 'custom') {
          this.patchSettings((draft: UserSettings) => {
            draft.visualEffectMode = 'custom';
          });
        }
        this.closeAiSheet();
        this.showToastMsg(this.t('fx_custom_applied_toast'));
        return true;
      }
      if (res[1] !== 'STALE_REQUEST') {
        const reason: string = res.length > 2 && res[2].length > 0 ? res[2] : (res[1] ?? '');
        this.customThemeErrorText = `${this.t('fx_custom_invalid_prefix')}${reason}`;
      }
      return false;
    } catch (_) {
      if (reqSeq === this.currentCustomThemeSeq()) {
        this.customThemeErrorText = this.t('fx_custom_save_failed');
      }
      return false;
    } finally {
      if (reqSeq === this.currentCustomThemeSeq()) {
        this.customThemeBusy = false;
      }
    }
  }

  private async pasteCustomThemeShareCode(): Promise<void> {
    try {
      const sysPasteboard: pasteboard.SystemPasteboard = pasteboard.getSystemPasteboard();
      const data: pasteboard.PasteData = await sysPasteboard.getData();
      const text: string = data.getPrimaryText().replace(/[\r\n]+/g, '').trim();
      if (text.length === 0 || !text.startsWith('cohatheme1:') || text.length > 16384) {
        this.customThemeShareDraft = '';
        this.showToastMsg(this.t('fx_custom_paste_empty'));
        return;
      }
      this.customThemeShareDraft = text;
      this.customThemeErrorText = '';
      this.showToastMsg(this.t('fx_custom_pasted_toast'));
    } catch (_) {
      this.showToastMsg(this.t('fx_custom_paste_empty'));
    }
  }

  private async clearCustomThemePackage(): Promise<void> {
    const reqSeq: number = this.beginCustomThemeSeq();
    this.customThemeBusy = true;
    this.customThemeErrorText = '';
    let cleared: boolean = false;
    try {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const dir: string = this.ensureCustomThemeDir(ctx);
      cleared = await this.customThemePersistence.clearPersistedThemeAsync(
        dir,
        reqSeq,
        (): number => this.currentCustomThemeSeq(),
        (): void => this.commitCustomThemeClear(reqSeq)
      );
    } catch (_) {
      cleared = false;
    }
    if (reqSeq !== this.currentCustomThemeSeq()) return;
    this.customThemeBusy = false;
    if (!cleared) {
      this.customThemeErrorText = this.t('fx_custom_save_failed');
      return;
    }
    this.showToastMsg(this.t('fx_custom_cleared_toast'));
  }

  private commitCustomThemeClear(reqSeq: number): void {
    KernelNativeBridge.clearCustomTheme(0);
    CohavoraTheme.setCustomThemeMeta(false, '', 0, 0, -1);
    CohavoraTheme.bumpCustomThemeRevision();
    this.callbacks.onCustomThemeStateChanged?.(false, reqSeq);
    this.customThemeShareDraft = '';
    this.patchSettings((draft: UserSettings) => {
      if (draft.visualEffectMode === 'custom') {
        CohavoraTheme.setVisualEffectMode('nebula');
        draft.visualEffectMode = 'nebula';
      }
    });
  }

  private buildVisualEffectTitles(): Array<string> {
    const out: Array<string> = [];
    for (let i: number = 0; i < CohavoraTheme.VISUAL_EFFECT_MODES.length; i++) {
      out.push(this.t('fx_' + CohavoraTheme.VISUAL_EFFECT_MODES[i]));
    }
    return out;
  }

  private selectLanguage(lang: AppLanguage): void {
    AppStrings.setLanguagePreference(lang);
    this.callbacks.onSelectLanguage(lang);
    if (this.searchQuery.trim().length > 0) {
      this.updateSearchResults(this.searchQuery);
    }
  }

  private selectEncoderMode(mode: VideoEncoderMode): void {
    try {
      if (mode === VideoEncoderMode.HARDWARE_FIRST) {
        KernelInfoProvider.setVideoEncoderPreference(KernelVideoEncoderPreference.HARDWARE_FIRST);
      } else if (mode === VideoEncoderMode.SOFTWARE_ONLY) {
        KernelInfoProvider.setVideoEncoderPreference(KernelVideoEncoderPreference.SOFTWARE_ONLY);
      } else {
        KernelInfoProvider.setVideoEncoderPreference(KernelVideoEncoderPreference.AUTO);
      }
      this.encoderCaps = KernelInfoProvider.getVideoEncoderCapabilities();
    } catch (_) {
      // Kernel NAPI may not be attached in UI previewer.
    }
    this.patchSettings((draft: UserSettings) => {
      draft.videoEncoderMode = mode;
    });
  }

  private selectCodecPreference(pref: VideoCodecPreference): void {
    this.patchSettings((draft: UserSettings) => {
      draft.videoCodecPreference = pref;
    });
    if (this.searchQuery.trim().length > 0) {
      this.updateSearchResults(this.searchQuery);
    }
  }

  private showToastMsg(msg: string): void {
    this.statusToast = msg;
    if (this.statusToastTimer >= 0) {
      clearTimeout(this.statusToastTimer);
    }
    this.statusToastTimer = setTimeout(() => {
      this.statusToastTimer = -1;
      this.statusToast = '';
    }, 2600);
  }

  private clearAiTimersAndFetches(): void {
    this.retireChatFetch(true);
    this.retireSpeechFetch(true);
    if (this.highlightFadeTimer >= 0) {
      clearTimeout(this.highlightFadeTimer);
      this.highlightFadeTimer = -1;
    }
    if (this.statusToastTimer >= 0) {
      clearTimeout(this.statusToastTimer);
      this.statusToastTimer = -1;
    }
  }

  private isZhLang(): boolean {
    return this.appLangCode !== 'en';
  }

  private currentChatProfile(): AiAgentProfile {
    return activeChatProfile(this.settings);
  }

  private currentSpeechProfile(): AiSpeechProfile {
    return activeSpeechProfile(this.settings);
  }

  private chatProfilesList(): Array<AiAgentProfile> {
    return effectiveChatProfiles(this.settings);
  }

  private speechProfilesList(): Array<AiSpeechProfile> {
    return effectiveSpeechProfiles(this.settings);
  }

  private chatProfileTitle(profile: AiAgentProfile, index: number): string {
    const trimmed: string = profile.name.trim();
    if (trimmed.length > 0) {
      return trimmed;
    }
    if (profile.id === DEFAULT_AI_AGENT_PROFILE_ID && index === 0) {
      return this.t('ai_profile_default_name');
    }
    return SettingsStrings.fmt('ai_profile_unnamed', this.appLangCode, index + 1);
  }

  private speechProfileTitle(profile: AiSpeechProfile, index: number): string {
    const trimmed: string = profile.name.trim();
    if (trimmed.length > 0) {
      return trimmed;
    }
    if (profile.id === DEFAULT_AI_SPEECH_PROFILE_ID && index === 0) {
      return this.t('ai_profile_default_name');
    }
    return SettingsStrings.fmt('ai_profile_unnamed', this.appLangCode, index + 1);
  }

  private rootAiSummary(): string {
    const prof: AiAgentProfile = this.currentChatProfile();
    const list: Array<AiAgentProfile> = this.chatProfilesList();
    let idx: number = 0;
    for (let i: number = 0; i < list.length; i++) {
      if (list[i].id === prof.id) {
        idx = i;
        break;
      }
    }
    const title: string = this.chatProfileTitle(prof, idx);
    const model: string = prof.model.trim().length > 0 ? prof.model.trim() : this.settings.assistantModel.trim();
    if (model.length > 0) {
      return `${title} · ${model}`;
    }
    return title;
  }

  private usesExternalSecretStore(): boolean {
    return this.callbacks.onSaveProfileSecret !== undefined;
  }

  private effectiveHasChatSecret(): boolean {
    if (this.usesExternalSecretStore()) {
      return this.hasChatSecret;
    }
    return this.localChatSecretFallback.length > 0 || this.settings.assistantApiKey.trim().length > 0;
  }

  private effectiveHasSpeechSecret(): boolean {
    if (this.usesExternalSecretStore()) {
      return this.hasSpeechSecret;
    }
    return this.localSpeechSecretFallback.length > 0 || this.settings.whisperFallbackApiKey.trim().length > 0;
  }

  private effectiveChatKeyForNetwork(): string {
    if (this.chatApiKeyDraft.trim().length > 0) {
      return this.chatApiKeyDraft.trim();
    }
    if (!this.usesExternalSecretStore()) {
      if (this.localChatSecretFallback.length > 0) {
        return this.localChatSecretFallback;
      }
      if (this.settings.assistantApiKey.trim().length > 0) {
        return this.settings.assistantApiKey.trim();
      }
    }
    return '';
  }

  private effectiveSpeechKeyForNetwork(): string {
    if (this.settings.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT) {
      return this.effectiveChatKeyForNetwork();
    }
    if (this.speechApiKeyDraft.trim().length > 0) {
      return this.speechApiKeyDraft.trim();
    }
    if (!this.usesExternalSecretStore()) {
      if (this.localSpeechSecretFallback.length > 0) {
        return this.localSpeechSecretFallback;
      }
      if (this.settings.whisperFallbackApiKey.trim().length > 0) {
        return this.settings.whisperFallbackApiKey.trim();
      }
    }
    const chatEp: string = this.currentChatProfile().endpointUrl.trim();
    const speechEp: string = this.currentSpeechProfile().endpointUrl.trim();
    if (chatEp.length > 0 && speechEp.length > 0 && isSameSpeechOrigin(chatEp, speechEp)) {
      return this.effectiveChatKeyForNetwork();
    }
    return '';
  }

  private hasInvalidAiKeyChars(raw: string): boolean {
    if (raw.length === 0) {
      return false;
    }
    for (let i: number = 0; i < raw.length; i++) {
      const code: number = raw.charCodeAt(i);
      if (code < 0x21 || code > 0x7e) {
        return true;
      }
    }
    return false;
  }

  private normalizeCommitableAiKey(raw: string): string | null {
    if (raw.length === 0 || raw.length > 4096 || this.hasInvalidAiKeyChars(raw)) {
      return null;
    }
    return raw;
  }

  private commitPendingApiKey(scope: AiSettingsProfileScope): string | null {
    const rawDraft: string = scope === 'chat' ? this.chatApiKeyDraft : this.speechApiKeyDraft;
    const validKey: string | null = this.normalizeCommitableAiKey(rawDraft);
    if (validKey === null) {
      return null;
    }
    const profileId: string = scope === 'chat' ? this.currentChatProfile().id : this.currentSpeechProfile().id;
    const policy: AiSecretStoragePolicy =
      scope === 'chat' ? this.currentChatProfile().secretPolicy : this.currentSpeechProfile().secretPolicy;

    const extSave = this.callbacks.onSaveProfileSecret;
    if (extSave !== undefined) {
      extSave(scope, profileId, validKey, policy);
    } else if (scope === 'chat') {
      this.localChatSecretFallback = validKey;
      if (policy === AiSecretStoragePolicy.ENCRYPTED_STORE) {
        this.patchSettings((d: UserSettings) => {
          d.assistantApiKey = validKey;
        });
      }
    } else {
      this.localSpeechSecretFallback = validKey;
      if (policy === AiSecretStoragePolicy.ENCRYPTED_STORE) {
        this.patchSettings((d: UserSettings) => {
          d.whisperFallbackApiKey = validKey;
        });
      }
    }

    if (scope === 'chat') {
      this.chatApiKeyDraft = '';
    } else {
      this.speechApiKeyDraft = '';
    }
    return validKey;
  }

  private commitAllPendingAiApiKeys(): void {
    this.commitPendingApiKey('chat');
    this.commitPendingApiKey('speech');
  }

  private effectiveChatKeyMismatch(): AiKeyEndpointMismatch {
    const draft: string = this.chatApiKeyDraft.trim();
    if (draft.length > 0 && !this.hasInvalidAiKeyChars(this.chatApiKeyDraft)) {
      return detectKeyEndpointMismatch(this.currentChatProfile().endpointUrl, draft);
    }
    if (this.hasChatSecret && this.savedChatKeyMismatch !== null) {
      return this.savedChatKeyMismatch;
    }
    return detectKeyEndpointMismatch(
      this.currentChatProfile().endpointUrl,
      this.effectiveChatKeyForNetwork()
    );
  }

  private effectiveSpeechKeyMismatch(): AiKeyEndpointMismatch {
    const draft: string = this.speechApiKeyDraft.trim();
    const key: string = draft.length > 0 ? draft : this.effectiveSpeechKeyForNetwork();
    return detectKeyEndpointMismatch(this.currentSpeechProfile().endpointUrl, key);
  }

  private effectiveKeyMismatch(isSpeech: boolean): AiKeyEndpointMismatch {
    return isSpeech ? this.effectiveSpeechKeyMismatch() : this.effectiveChatKeyMismatch();
  }

  private currentEffectiveSpeechEndpoint(): string {
    if (this.settings.aiSpeechSourceMode === AiSpeechSourceMode.CUSTOM_PROFILE) {
      return this.currentSpeechProfile().endpointUrl;
    }
    return this.currentChatProfile().endpointUrl;
  }

  private refreshSystemSpeechCapability(): void {
    this.systemSpeechCap = VoiceInputSupport.probeSystemSpeechCapability('zh-CN');
    VoiceInputSupport.probeSystemSpeechCapabilityAsync('zh-CN')
      .then((status: SystemSpeechCapabilityStatus) => {
        this.systemSpeechCap = status;
      })
      .catch(() => {});
  }

  private openAiInfoDialog(titleKey: string, bodyKey: string): void {
    this.infoDialogTitle = this.t(titleKey);
    this.infoDialogBody = this.t(bodyKey);
  }

  private closeAiInfoDialog(): void {
    this.infoDialogTitle = '';
    this.infoDialogBody = '';
  }

  private resolveModelsUrlSafe(endpoint: string, protocol: AiProtocolDialect): string {
    const trimmed: string = endpoint.trim();
    if (trimmed.length === 0) {
      return '';
    }
    try {
      return resolveModelsUrlWithProtocol(trimmed, protocol);
    } catch (_) {
      return '';
    }
  }

  private effectiveChatProbeResult(): CopilotProbeResultUi {
    if (this.callbacks.onProbeChat !== undefined) {
      return this.chatProbeResult;
    }
    return this.localChatProbeResult;
  }

  private effectiveSpeechProbeResult(): CopilotProbeResultUi {
    if (this.callbacks.onProbeSpeech !== undefined) {
      return this.speechProbeResult;
    }
    return this.localSpeechProbeResult;
  }

  private effectiveProbeResult(isSpeech: boolean): CopilotProbeResultUi {
    return isSpeech ? this.effectiveSpeechProbeResult() : this.effectiveChatProbeResult();
  }

  private probeDialectSubtitle(isSpeech: boolean): string {
    const dialect: AiProtocolDialect | undefined = this.effectiveProbeResult(isSpeech).detectedDialect;
    if (dialect === undefined) {
      return '';
    }
    return SettingsStrings.fmt('ai_probe_detected_dialect', this.appLangCode, this.protocolTitle(dialect));
  }

  private syncAiDraftsFromSettings(force: boolean): void {
    const chatProf: AiAgentProfile = this.currentChatProfile();
    const chatConnectSec: number = Math.max(1, Math.min(120, Math.round(chatProf.connectTimeoutMs / 1000)));
    const chatIdleSec: number = Math.max(5, Math.min(600, Math.round(chatProf.idleTimeoutMs / 1000)));
    if (force || this.lastSyncedChatProfileId !== chatProf.id) {
      this.lastSyncedChatProfileId = chatProf.id;
      this.chatApiKeyDraft = '';
      this.aiApiKeyVisible = false;
      this.localChatProbeResult = createIdleCopilotProbeResult();
      this.chatConnectTimeoutDraft = String(chatConnectSec);
      this.chatIdleTimeoutDraft = String(chatIdleSec);
      this.fetchedModelsRaw = [];
      this.fetchedCapsByModel = {};
      this.aiModelMessage = '';
      const formatted: string = formatCustomHeaders(chatProf.customHeaders);
      this.chatCustomHeadersDraft = formatted;
      this.lastSyncedChatHeadersRaw = formatted;
    } else {
      const parsedConnect: number = Number(this.chatConnectTimeoutDraft);
      if (
        this.chatConnectTimeoutDraft.trim().length > 0 &&
        (!Number.isFinite(parsedConnect) || Math.max(1, Math.min(120, Math.round(parsedConnect))) !== chatConnectSec)
      ) {
        this.chatConnectTimeoutDraft = String(chatConnectSec);
      }
      const parsedIdle: number = Number(this.chatIdleTimeoutDraft);
      if (
        this.chatIdleTimeoutDraft.trim().length > 0 &&
        (!Number.isFinite(parsedIdle) || Math.max(5, Math.min(600, Math.round(parsedIdle))) !== chatIdleSec)
      ) {
        this.chatIdleTimeoutDraft = String(chatIdleSec);
      }
      const formatted: string = formatCustomHeaders(chatProf.customHeaders);
      if (this.lastSyncedChatHeadersRaw === this.chatCustomHeadersDraft && formatted !== this.lastSyncedChatHeadersRaw) {
        this.chatCustomHeadersDraft = formatted;
        this.lastSyncedChatHeadersRaw = formatted;
      }
    }

    const speechProf: AiSpeechProfile = this.currentSpeechProfile();
    const speechConnectSec: number = Math.max(1, Math.min(120, Math.round(speechProf.connectTimeoutMs / 1000)));
    const speechIdleSec: number = Math.max(5, Math.min(600, Math.round(speechProf.idleTimeoutMs / 1000)));
    if (force || this.lastSyncedSpeechProfileId !== speechProf.id) {
      this.lastSyncedSpeechProfileId = speechProf.id;
      this.speechApiKeyDraft = '';
      this.aiSpeechKeyVisible = false;
      this.localSpeechProbeResult = createIdleCopilotProbeResult();
      this.speechConnectTimeoutDraft = String(speechConnectSec);
      this.speechIdleTimeoutDraft = String(speechIdleSec);
      this.fetchedSpeechModelsRaw = [];
      this.hasFetchedSpeechModels = false;
      this.aiSpeechModelMessage = '';
      const formattedSpeech: string = formatCustomHeaders(speechProf.customHeaders);
      this.speechCustomHeadersDraft = formattedSpeech;
      this.lastSyncedSpeechHeadersRaw = formattedSpeech;
    } else {
      const parsedSpeechConnect: number = Number(this.speechConnectTimeoutDraft);
      if (
        this.speechConnectTimeoutDraft.trim().length > 0 &&
        (!Number.isFinite(parsedSpeechConnect) || Math.max(1, Math.min(120, Math.round(parsedSpeechConnect))) !== speechConnectSec)
      ) {
        this.speechConnectTimeoutDraft = String(speechConnectSec);
      }
      const parsedSpeechIdle: number = Number(this.speechIdleTimeoutDraft);
      if (
        this.speechIdleTimeoutDraft.trim().length > 0 &&
        (!Number.isFinite(parsedSpeechIdle) || Math.max(5, Math.min(600, Math.round(parsedSpeechIdle))) !== speechIdleSec)
      ) {
        this.speechIdleTimeoutDraft = String(speechIdleSec);
      }
      const formattedSpeech: string = formatCustomHeaders(speechProf.customHeaders);
      if (
        this.lastSyncedSpeechHeadersRaw === this.speechCustomHeadersDraft &&
        formattedSpeech !== this.lastSyncedSpeechHeadersRaw
      ) {
        this.speechCustomHeadersDraft = formattedSpeech;
        this.lastSyncedSpeechHeadersRaw = formattedSpeech;
      }
    }

    const autoFetch = !force && this.resolvedDetailPage() === SettingsPage.AiAssistant;
    if (force || this.chatCatalogKey() !== this.lastScheduledChatFetchSig) {
      if (autoFetch) this.scheduleChatModelAutoFetch(750);
      else this.retireChatFetch(true);
    }
    if (force || this.speechCatalogKey() !== this.lastScheduledSpeechFetchSig) {
      if (autoFetch) this.scheduleSpeechModelAutoFetch(750);
      else this.retireSpeechFetch(true);
    }
  }

  private updateActiveChatProfile(mutator: (draft: AiAgentProfile) => void): void {
    this.patchSettings((draft: UserSettings) => {
      const source: Array<AiAgentProfile> = effectiveChatProfiles(draft);
      const targetId: string = this.currentChatProfile().id;
      const nextList: Array<AiAgentProfile> = [];
      let updatedActive: AiAgentProfile | null = null;
      for (let i: number = 0; i < source.length; i++) {
        const cloned: AiAgentProfile = cloneAiAgentProfile(source[i]);
        if (cloned.id === targetId) {
          mutator(cloned);
          updatedActive = cloned;
        }
        nextList.push(cloned);
      }
      if (updatedActive === null && nextList.length > 0) {
        mutator(nextList[0]);
        updatedActive = nextList[0];
      }
      draft.aiProfiles = nextList;
      if (updatedActive !== null) {
        draft.activeAiProfileId = updatedActive.id;
        draft.assistantEndpointUrl = updatedActive.endpointUrl;
        draft.assistantModel = updatedActive.model;
        const current = this.currentChatProfile();
        if (current.endpointUrl !== updatedActive.endpointUrl || current.protocol !== updatedActive.protocol) {
          this.retireChatFetch(true);
          if (draft.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT) this.retireSpeechFetch(true);
        }
      }
    });
  }

  private updateActiveSpeechProfile(mutator: (draft: AiSpeechProfile) => void): void {
    this.patchSettings((draft: UserSettings) => {
      const source: Array<AiSpeechProfile> = effectiveSpeechProfiles(draft);
      const targetId: string = this.currentSpeechProfile().id;
      const nextList: Array<AiSpeechProfile> = [];
      let updatedActive: AiSpeechProfile | null = null;
      for (let i: number = 0; i < source.length; i++) {
        const cloned: AiSpeechProfile = cloneAiSpeechProfile(source[i]);
        if (cloned.id === targetId) {
          mutator(cloned);
          updatedActive = cloned;
        }
        nextList.push(cloned);
      }
      if (updatedActive === null && nextList.length > 0) {
        mutator(nextList[0]);
        updatedActive = nextList[0];
      }
      draft.aiSpeechProfiles = nextList;
      if (updatedActive !== null) {
        draft.activeAiSpeechProfileId = updatedActive.id;
        draft.whisperFallbackUrl = updatedActive.endpointUrl;
        draft.aiVoiceInputModel = updatedActive.model;
        draft.aiVoiceInputLanguage = updatedActive.language;
        draft.aiVoiceInputPrompt = updatedActive.prompt;
        if (draft.aiSpeechSourceMode !== AiSpeechSourceMode.FOLLOW_CHAT &&
          this.currentSpeechProfile().endpointUrl !== updatedActive.endpointUrl) this.retireSpeechFetch(true);
      }
    });
  }

  private effectiveSpeechEndpoint(): string {
    if (this.settings.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT) {
      return this.currentChatProfile().endpointUrl.trim();
    }
    return this.currentSpeechProfile().endpointUrl.trim();
  }

  private aiListIndexForHighlight(tab: AiSettingsSubTab, itemId: string): number {
    if (tab === 'config') {
      if (itemId === 'ai_profiles') {
        return 0;
      }
      if (itemId === 'ai_provider_preset' || itemId === 'ai_protocol' || itemId === 'ai_endpoint') {
        return 1;
      }
      if (itemId === 'ai_api_key' || itemId === 'ai_key_storage') {
        return 2;
      }
      if (itemId === 'ai_model' || itemId === 'ai_probe') {
        return 3;
      }
      if (itemId === 'ai_reasoning_effort' || itemId === 'ai_system_prompt') {
        return 4;
      }
      if (
        itemId === 'ai_advanced_runtime' ||
        itemId === 'ai_context_history' ||
        itemId === 'ai_custom_headers' ||
        itemId === 'ai_timeouts'
      ) {
        return 5;
      }
      return -1;
    }
    if (tab === 'speech') {
      if (itemId === 'ai_voice_input') {
        return 0;
      }
      if (itemId === 'ai_speech_source' || itemId === 'ai_speech_endpoint_key' || itemId === 'ai_speech_probe') {
        return 1;
      }
      if (itemId === 'ai_vad_segmentation' || itemId === 'ai_speech_language' || itemId === 'ai_speech_advanced') {
        return 2;
      }
      return -1;
    }
    if (itemId === 'ai_chat_mode') {
      return 0;
    }
    if (
      itemId === 'copilot_captions' ||
      itemId === 'ai_caption_display_mode' ||
      itemId === 'copilot_translate' ||
      itemId === 'ai_translation_config' ||
      itemId === 'ai_translation_mode'
    ) {
      return 1;
    }
    if (itemId === 'ai_translation_override') {
      return 2;
    }
    if (
      itemId === 'copilot_minutes' ||
      itemId === 'ai_allow_actions' ||
      itemId === 'ai_allow_directory' ||
      itemId === 'ai_clear_history'
    ) {
      return 3;
    }
    return -1;
  }

  private focusAndHighlightAiItem(tab: AiSettingsSubTab, itemId: string): void {
    if (itemId.length === 0) {
      return;
    }
    if (this.highlightFadeTimer >= 0) {
      clearTimeout(this.highlightFadeTimer);
      this.highlightFadeTimer = -1;
    }
    if (
      itemId === 'ai_advanced_runtime' ||
      itemId === 'ai_context_history' ||
      itemId === 'ai_custom_headers' ||
      itemId === 'ai_timeouts'
    ) {
      this.showAdvancedAiParams = true;
    } else if (
      itemId === 'ai_vad_segmentation' ||
      itemId === 'ai_speech_language' ||
      itemId === 'ai_speech_advanced'
    ) {
      this.showAdvancedSpeechParams = true;
    } else if (itemId === 'ai_translation_override') {
      this.showAdvancedTranslationParams = true;
    }

    this.highlightedAiItemId = itemId;
    this.highlightPulseActive = true;

    const targetIdx: number = this.aiListIndexForHighlight(tab, itemId);
    if (targetIdx >= 0) {
      setTimeout(() => {
        try {
          this.aiListScroller.scrollToIndex(targetIdx, true, ScrollAlign.START);
        } catch (_) {}
      }, 80);
    }

    this.highlightFadeTimer = setTimeout(() => {
      this.highlightFadeTimer = -1;
      this.getUIContext().animateTo({ duration: 320, curve: Curve.EaseOut }, () => {
        this.highlightPulseActive = false;
        this.highlightedAiItemId = '';
      });
    }, 1800);
  }

  private isHighlightedAiItem(itemId: string): boolean {
    return this.highlightPulseActive && this.highlightedAiItemId === itemId;
  }

  private isAnyHighlightedAiItem(itemIds: Array<string>): boolean {
    if (!this.highlightPulseActive || this.highlightedAiItemId.length === 0) {
      return false;
    }
    return itemIds.indexOf(this.highlightedAiItemId) >= 0;
  }

  private async pasteFromClipboardToDraft(scope: AiSettingsProfileScope): Promise<void> {
    try {
      const sysPasteboard: pasteboard.SystemPasteboard = pasteboard.getSystemPasteboard();
      const data: pasteboard.PasteData = await sysPasteboard.getData();
      const text: string = data.getPrimaryText().replace(/[\r\n]+/g, '').trim();
      if (text.length === 0) {
        this.showToastMsg(this.t('ai_key_paste_empty'));
        return;
      }
      if (scope === 'chat') {
        this.chatApiKeyDraft = text.slice(0, 4096);
      } else {
        this.speechApiKeyDraft = text.slice(0, 4096);
      }
      this.showToastMsg(this.t('ai_key_pasted_toast'));
    } catch (_) {
      this.showToastMsg(this.t('ai_key_paste_empty'));
    }
  }

  private saveDraftSecret(scope: AiSettingsProfileScope): void {
    const rawDraft: string = scope === 'chat' ? this.chatApiKeyDraft : this.speechApiKeyDraft;
    if (rawDraft.trim().length === 0) {
      this.showToastMsg(this.t('ai_key_empty_hint'));
      return;
    }
    if (this.hasInvalidAiKeyChars(rawDraft)) {
      this.showToastMsg(this.t('ai_settings_key_invalid_chars'));
      return;
    }
    const committed: string | null = this.commitPendingApiKey(scope);
    if (committed === null) {
      this.showToastMsg(this.t('ai_key_empty_hint'));
      return;
    }
    if (scope === 'chat') {
      this.scheduleChatModelAutoFetch(120);
    } else {
      this.scheduleSpeechModelAutoFetch(120);
    }
    this.showToastMsg(this.t('ai_key_saved_toast'));
  }

  private clearSavedSecret(scope: AiSettingsProfileScope): void {
    const profileId: string = scope === 'chat' ? this.currentChatProfile().id : this.currentSpeechProfile().id;
    const extClear = this.callbacks.onClearProfileSecret;
    if (extClear !== undefined) {
      extClear(scope, profileId);
    } else if (scope === 'chat') {
      this.localChatSecretFallback = '';
      this.patchSettings((d: UserSettings) => {
        d.assistantApiKey = '';
      });
    } else {
      this.localSpeechSecretFallback = '';
      this.patchSettings((d: UserSettings) => {
        d.whisperFallbackApiKey = '';
      });
    }
    if (scope === 'chat') {
      this.chatApiKeyDraft = '';
    } else {
      this.speechApiKeyDraft = '';
    }
    this.showToastMsg(this.t('ai_key_cleared_toast'));
  }

  private changeSecretPolicy(scope: AiSettingsProfileScope, policy: AiSecretStoragePolicy): void {
    const profileId: string = scope === 'chat' ? this.currentChatProfile().id : this.currentSpeechProfile().id;
    const extChange = this.callbacks.onChangeSecretPolicy;
    if (extChange !== undefined) {
      extChange(scope, profileId, policy);
      return;
    }
    if (scope === 'chat') {
      this.updateActiveChatProfile((p: AiAgentProfile) => {
        p.secretPolicy = policy;
      });
      if (policy === AiSecretStoragePolicy.MEMORY_ONLY && this.settings.assistantApiKey.trim().length > 0) {
        this.localChatSecretFallback = this.settings.assistantApiKey.trim();
        this.patchSettings((d: UserSettings) => {
          d.assistantApiKey = '';
        });
      }
    } else {
      this.updateActiveSpeechProfile((p: AiSpeechProfile) => {
        p.secretPolicy = policy;
      });
      if (policy === AiSecretStoragePolicy.MEMORY_ONLY && this.settings.whisperFallbackApiKey.trim().length > 0) {
        this.localSpeechSecretFallback = this.settings.whisperFallbackApiKey.trim();
        this.patchSettings((d: UserSettings) => {
          d.whisperFallbackApiKey = '';
        });
      }
    }
  }

  private selectProfileById(scope: AiSettingsProfileScope, profileId: string): void {
    this.commitAllPendingAiApiKeys();
    const extSelect = this.callbacks.onSelectProfile;
    if (extSelect !== undefined) {
      extSelect(scope, profileId);
    } else {
      this.patchSettings((d: UserSettings) => {
        if (scope === 'chat') {
          d.activeAiProfileId = profileId;
          const list: Array<AiAgentProfile> = effectiveChatProfiles(d);
          for (let i: number = 0; i < list.length; i++) {
            if (list[i].id === profileId) {
              d.assistantEndpointUrl = list[i].endpointUrl;
              d.assistantModel = list[i].model;
              break;
            }
          }
        } else {
          d.activeAiSpeechProfileId = profileId;
          const list: Array<AiSpeechProfile> = effectiveSpeechProfiles(d);
          for (let i: number = 0; i < list.length; i++) {
            if (list[i].id === profileId) {
              d.whisperFallbackUrl = list[i].endpointUrl;
              break;
            }
          }
        }
      });
    }
    if (scope === 'chat') {
      this.fetchedModelsRaw = [];
      this.syncAiModelOptions();
      this.scheduleChatModelAutoFetch(120);
    } else {
      this.fetchedSpeechModelsRaw = [];
      this.scheduleSpeechModelAutoFetch(120);
    }
  }

  private createProfileWithOptionalName(scope: AiSettingsProfileScope, customName: string = ''): void {
    this.commitAllPendingAiApiKeys();
    const listLen: number = scope === 'chat' ? this.chatProfilesList().length : this.speechProfilesList().length;
    if (listLen >= MAX_AI_PROFILES) {
      this.showToastMsg(this.t('ai_profile_limit_toast'));
      return;
    }
    const extCreate = this.callbacks.onCreateProfile;
    if (extCreate !== undefined) {
      extCreate(scope);
      return;
    }
    const newId: string = `${scope}_${Date.now()}`;
    const trimmedName: string = customName.trim();
    this.patchSettings((d: UserSettings) => {
      if (scope === 'chat') {
        const list: Array<AiAgentProfile> = effectiveChatProfiles(d).map((p: AiAgentProfile) => cloneAiAgentProfile(p));
        const created: AiAgentProfile = createDefaultAiAgentProfile(newId);
        created.name = trimmedName.length > 0
          ? trimmedName
          : SettingsStrings.fmt('ai_profile_unnamed', this.appLangCode, list.length + 1);
        list.push(created);
        d.aiProfiles = list;
        d.activeAiProfileId = newId;
        d.assistantEndpointUrl = created.endpointUrl;
        d.assistantModel = created.model;
      } else {
        const list: Array<AiSpeechProfile> = effectiveSpeechProfiles(d).map((p: AiSpeechProfile) => cloneAiSpeechProfile(p));
        const created: AiSpeechProfile = createDefaultAiSpeechProfile(newId);
        created.name = trimmedName.length > 0
          ? trimmedName
          : SettingsStrings.fmt('ai_profile_unnamed', this.appLangCode, list.length + 1);
        list.push(created);
        d.aiSpeechProfiles = list;
        d.activeAiSpeechProfileId = newId;
        d.whisperFallbackUrl = created.endpointUrl;
      }
    });
  }

  private duplicateActiveProfile(scope: AiSettingsProfileScope): void {
    this.commitAllPendingAiApiKeys();
    const listLen: number = scope === 'chat' ? this.chatProfilesList().length : this.speechProfilesList().length;
    if (listLen >= MAX_AI_PROFILES) {
      this.showToastMsg(this.t('ai_profile_limit_toast'));
      return;
    }
    const activeId: string = scope === 'chat' ? this.currentChatProfile().id : this.currentSpeechProfile().id;
    const extDup = this.callbacks.onDuplicateProfile;
    if (extDup !== undefined) {
      extDup(scope, activeId);
      return;
    }
    const newId: string = `${scope}_${Date.now()}`;
    this.patchSettings((d: UserSettings) => {
      if (scope === 'chat') {
        const src: AiAgentProfile = cloneAiAgentProfile(this.currentChatProfile());
        src.id = newId;
        const baseName: string = src.name.trim().length > 0 ? src.name.trim() : this.t('ai_profile_default_name');
        src.name = `${baseName} Copy`;
        const list: Array<AiAgentProfile> = effectiveChatProfiles(d).map((p: AiAgentProfile) => cloneAiAgentProfile(p));
        list.push(src);
        d.aiProfiles = list;
        d.activeAiProfileId = newId;
        d.assistantEndpointUrl = src.endpointUrl;
        d.assistantModel = src.model;
      } else {
        const src: AiSpeechProfile = cloneAiSpeechProfile(this.currentSpeechProfile());
        src.id = newId;
        const baseName: string = src.name.trim().length > 0 ? src.name.trim() : this.t('ai_profile_default_name');
        src.name = `${baseName} Copy`;
        const list: Array<AiSpeechProfile> = effectiveSpeechProfiles(d).map((p: AiSpeechProfile) => cloneAiSpeechProfile(p));
        list.push(src);
        d.aiSpeechProfiles = list;
        d.activeAiSpeechProfileId = newId;
        d.whisperFallbackUrl = src.endpointUrl;
      }
    });
  }

  private confirmDeleteProfile(scope: AiSettingsProfileScope, profileId: string): void {
    const extDel = this.callbacks.onDeleteProfile;
    if (extDel !== undefined) {
      extDel(scope, profileId);
      return;
    }
    this.patchSettings((d: UserSettings) => {
      if (scope === 'chat') {
        const list: Array<AiAgentProfile> = effectiveChatProfiles(d).filter((p: AiAgentProfile) => p.id !== profileId);
        if (list.length === 0) {
          return;
        }
        d.aiProfiles = list;
        if (d.activeAiProfileId === profileId) {
          d.activeAiProfileId = list[0].id;
          d.assistantEndpointUrl = list[0].endpointUrl;
          d.assistantModel = list[0].model;
        }
      } else {
        const list: Array<AiSpeechProfile> = effectiveSpeechProfiles(d).filter((p: AiSpeechProfile) => p.id !== profileId);
        if (list.length === 0) {
          return;
        }
        d.aiSpeechProfiles = list;
        if (d.activeAiSpeechProfileId === profileId) {
          d.activeAiSpeechProfileId = list[0].id;
          d.whisperFallbackUrl = list[0].endpointUrl;
        }
      }
    });
  }

  private async triggerChatProbe(): Promise<void> {
    const profile: AiAgentProfile = this.currentChatProfile();
    if (!this.isCurrentChatRequest(profile)) return;
    const committedKey: string | null = this.commitPendingApiKey('chat');
    const draftKey: string = committedKey !== null ? committedKey : this.chatApiKeyDraft.trim();
    const extProbe = this.callbacks.onProbeChat;
    if (extProbe !== undefined) {
      extProbe(profile, draftKey.length > 0 ? draftKey : undefined);
      return;
    }
    const ep: string = profile.endpointUrl.trim();
    if (ep.length === 0 || !isAllowedAiEndpointUri(ep)) {
      this.localChatProbeResult = {
        ok: false,
        probing: false,
        statusCode: 0,
        latencyMs: 0,
        message: this.t('ai_probe_unconfigured'),
        detectedDialect: undefined
      };
      return;
    }
    const key = this.chatCatalogKey();
    this.retireChatFetch(key !== this.lastScheduledChatFetchSig);
    this.lastScheduledChatFetchSig = key;
    const epoch = this.chatFetchEpoch;
    const speechEpoch = this.speechFetchEpoch;
    this.localChatProbeResult = {
      ok: false,
      probing: true,
      statusCode: 0,
      latencyMs: 0,
      message: this.t('ai_probing'),
      detectedDialect: profile.protocol
    };
    const startedMs: number = Date.now();
    try {
      const netKey: string = committedKey !== null ? committedKey : this.effectiveChatKeyForNetwork();
      const handle: AiModelCatalogCancelableFetch = fetchAiModelCatalog(
        ep,
        netKey,
        profile.protocol,
        profile.customHeaders,
        profile.connectTimeoutMs,
        profile.idleTimeoutMs,
        false
      );
      this.activeChatFetchHandle = handle;
      const res: AiModelCatalogFetchResult = await handle.promise;
      if (epoch !== this.chatFetchEpoch || key !== this.chatCatalogKey() || !this.isCurrentChatRequest(profile)) return;
      this.applyFetchedChatModels(res, speechEpoch);
      const elapsed: number = Math.max(1, Date.now() - startedMs);
      this.localChatProbeResult = {
        ok: true,
        probing: false,
        statusCode: 200,
        latencyMs: elapsed,
        message: SettingsStrings.fmt('ai_probe_ok_fmt', this.appLangCode, 200, elapsed),
        detectedDialect: profile.protocol
      };
    } catch (err) {
      if (epoch !== this.chatFetchEpoch || key !== this.chatCatalogKey() || !this.isCurrentChatRequest(profile)) return;
      const elapsed: number = Math.max(1, Date.now() - startedMs);
      const msg: string = err instanceof Error ? err.message : this.t('ai_fetch_err_failed');
      this.localChatProbeResult = {
        ok: false,
        probing: false,
        statusCode: 0,
        latencyMs: elapsed,
        message: SettingsStrings.fmt('ai_probe_fail_fmt', this.appLangCode, msg),
        detectedDialect: profile.protocol
      };
    } finally {
      if (epoch === this.chatFetchEpoch) this.activeChatFetchHandle = null;
    }
  }

  private async triggerSpeechProbe(): Promise<void> {
    if (this.settings.aiVoiceInputMode === AiVoiceInputMode.SYSTEM) {
      return;
    }
    const isFollow: boolean = this.settings.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT;
    const chatProf: AiAgentProfile = this.currentChatProfile();
    const speechProf: AiSpeechProfile = this.currentSpeechProfile();
    const ep: string = (isFollow ? chatProf.endpointUrl : speechProf.endpointUrl).trim();
    const model: string = speechProf.model.trim().length > 0
      ? speechProf.model.trim()
      : inferDefaultSpeechModel(ep);
    const committedKey: string | null = this.commitPendingApiKey(isFollow ? 'chat' : 'speech');
    const rawOverride: string = committedKey !== null
      ? committedKey
      : (isFollow ? this.chatApiKeyDraft.trim() : this.speechApiKeyDraft.trim());

    const extProbe = this.callbacks.onProbeSpeech;
    if (extProbe !== undefined) {
      extProbe(ep, model, rawOverride.length > 0 ? rawOverride : undefined);
      return;
    }
    if (ep.length === 0 || !isAllowedSpeechEndpointUri(ep)) {
      this.localSpeechProbeResult = {
        ok: false,
        probing: false,
        statusCode: 0,
        latencyMs: 0,
        message: this.t('ai_probe_unconfigured'),
        detectedDialect: undefined
      };
      return;
    }
    this.localSpeechProbeResult = {
      ok: false,
      probing: true,
      statusCode: 0,
      latencyMs: 0,
      message: this.t('ai_probing'),
      detectedDialect: undefined
    };
    try {
      const headers: Record<string, string> = isFollow ? chatProf.customHeaders : speechProf.customHeaders;
      const connectMs: number = isFollow ? chatProf.connectTimeoutMs : speechProf.connectTimeoutMs;
      const idleMs: number = speechProf.idleTimeoutMs;
      const netKey: string = committedKey !== null ? committedKey : this.effectiveSpeechKeyForNetwork();
      const result: CopilotProbeResultUi = await VoiceInputSupport.probeTranscriptionEndpoint({
        endpoint: ep,
        apiKey: netKey,
        model: model,
        languageTag: speechProf.language.trim().length > 0 ? speechProf.language : 'zh-CN',
        usedCustomEndpoint: !isFollow,
        allowCleartextHttp: false,
        prompt: speechProf.prompt,
        customHeaders: headers,
        connectTimeoutMs: connectMs,
        idleTimeoutMs: idleMs
      });
      this.localSpeechProbeResult = result;
    } catch (err) {
      const msg: string = err instanceof Error ? err.message : this.t('ai_fetch_err_failed');
      this.localSpeechProbeResult = {
        ok: false,
        probing: false,
        statusCode: 0,
        latencyMs: 0,
        message: SettingsStrings.fmt('ai_probe_fail_fmt', this.appLangCode, msg),
        detectedDialect: undefined
      };
    }
  }

  private chatCatalogKey(): string {
    const profile = this.currentChatProfile();
    return `${profile.id}|${profile.protocol}|${profile.endpointUrl.trim()}`;
  }

  private sameChatRequest(a: AiAgentProfile, b: AiAgentProfile): boolean {
    return a.id === b.id && a.protocol === b.protocol && a.endpointUrl.trim() === b.endpointUrl.trim() &&
      a.model.trim() === b.model.trim();
  }

  private isCurrentChatRequest(profile: AiAgentProfile): boolean {
    if (!this.sameChatRequest(profile, this.currentChatProfile())) return false;
    const latest = this.callbacks.onGetLatestSettings?.();
    return latest === undefined || this.sameChatRequest(profile, activeChatProfile(latest));
  }

  private isCurrentSpeechRequest(): boolean {
    const latest = this.callbacks.onGetLatestSettings?.();
    if (latest === undefined) return true;
    if (latest.aiSpeechSourceMode !== this.settings.aiSpeechSourceMode) return false;
    if (latest.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT) {
      return this.sameChatRequest(this.currentChatProfile(), activeChatProfile(latest));
    }
    const displayed = this.currentSpeechProfile();
    const pending = activeSpeechProfile(latest);
    return displayed.id === pending.id && displayed.endpointUrl.trim() === pending.endpointUrl.trim() &&
      displayed.model.trim() === pending.model.trim();
  }

  private speechCatalogKey(): string {
    if (this.settings.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT) return 'chat|' + this.chatCatalogKey();
    const profile = this.currentSpeechProfile();
    return `speech|${profile.id}|${profile.endpointUrl.trim()}`;
  }

  private retireChatFetch(clearCatalog: boolean): void {
    ++this.chatFetchEpoch;
    this.fetchingAiModels = false;
    if (clearCatalog || this.localChatProbeResult.probing) this.localChatProbeResult = createIdleCopilotProbeResult();
    if (clearCatalog) {
      this.lastScheduledChatFetchSig = '';
      this.fetchedModelsRaw = [];
      this.fetchedCapsByModel = {};
      this.aiModelMessage = '';
      this.aiModelMessageIsError = false;
      this.syncAiModelOptions();
    }
    if (this.chatAutoFetchTimer >= 0) {
      clearTimeout(this.chatAutoFetchTimer);
      this.chatAutoFetchTimer = -1;
    }
    if (this.activeChatFetchHandle !== null) {
      this.activeChatFetchHandle.cancel();
      this.activeChatFetchHandle = null;
    }
  }

  private scheduleChatModelAutoFetch(delayMs: number = 750): void {
    if (!this.isCurrentChatRequest(this.currentChatProfile())) {
      this.retireChatFetch(true);
      return;
    }
    const ep = this.currentChatProfile().endpointUrl.trim();
    const key = this.chatCatalogKey();
    this.retireChatFetch(key !== this.lastScheduledChatFetchSig);
    this.lastScheduledChatFetchSig = key;
    if (ep.length === 0 || !isAllowedAiEndpointUri(ep)) {
      return;
    }
    this.chatAutoFetchTimer = setTimeout(() => {
      this.chatAutoFetchTimer = -1;
      this.fetchChatModelsNow(true);
    }, delayMs);
  }

  private retireSpeechFetch(clearCatalog: boolean): void {
    ++this.speechFetchEpoch;
    this.fetchingSpeechModels = false;
    if (clearCatalog) {
      this.lastScheduledSpeechFetchSig = '';
      this.fetchedSpeechModelsRaw = [];
      this.hasFetchedSpeechModels = false;
      this.aiSpeechModelMessage = '';
      this.aiSpeechModelMessageIsError = false;
      this.localSpeechProbeResult = createIdleCopilotProbeResult();
    }
    if (this.speechAutoFetchTimer >= 0) {
      clearTimeout(this.speechAutoFetchTimer);
      this.speechAutoFetchTimer = -1;
    }
    if (this.activeSpeechFetchHandle !== null) {
      this.activeSpeechFetchHandle.cancel();
      this.activeSpeechFetchHandle = null;
    }
  }

  private scheduleSpeechModelAutoFetch(delayMs: number = 750): void {
    if (!this.isCurrentSpeechRequest()) {
      this.retireSpeechFetch(true);
      return;
    }
    const ep: string = this.effectiveSpeechEndpoint();
    const key = this.speechCatalogKey();
    this.retireSpeechFetch(key !== this.lastScheduledSpeechFetchSig);
    this.lastScheduledSpeechFetchSig = key;
    if (ep.length === 0 || !isAllowedSpeechEndpointUri(ep)) {
      return;
    }
    const lowerEp: string = ep.toLowerCase();
    if (lowerEp.startsWith('ws://') || lowerEp.startsWith('wss://')) {
      this.fetchedSpeechModelsRaw = AiModelCapabilitiesResolver.suggestedSpeechModelsForEndpoint(ep);
      this.hasFetchedSpeechModels = false;
      this.aiSpeechModelMessage = '';
      this.aiSpeechModelMessageIsError = false;
      return;
    }
    this.speechAutoFetchTimer = setTimeout(() => {
      this.speechAutoFetchTimer = -1;
      this.fetchSpeechModelsNow(true);
    }, delayMs);
  }

  private applyFetchedChatModels(res: AiModelCatalogFetchResult, speechEpoch: number): void {
    this.fetchedModelsRaw = res.models;
    this.fetchedCapsByModel = res.capabilitiesByModel;
    if (speechEpoch === this.speechFetchEpoch &&
      this.settings.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT && res.speechModels.length > 0 &&
      this.isCurrentSpeechRequest()) {
      this.fetchedSpeechModelsRaw = res.speechModels;
      this.hasFetchedSpeechModels = true;
      this.aiSpeechModelMessageIsError = false;
      this.aiSpeechModelMessage = SettingsStrings.fmt(
        'ai_model_fetched_count',
        this.appLangCode,
        res.speechModels.length
      );
    }
    const activeModel: string = this.currentChatProfile().model.trim();
    const cap: AiModelCapabilities | undefined =
      activeModel.length > 0 ? this.fetchedCapsByModel[activeModel] : undefined;
    if (cap !== undefined) {
      const nextVision: boolean = cap.visionSupport === AiCapabilitySupport.SUPPORTED;
      const nextReason: boolean = cap.reasoningSupport === AiCapabilitySupport.SUPPORTED;
      const prof: AiAgentProfile = this.currentChatProfile();
      if (prof.supportsVision !== nextVision || prof.supportsReasoning !== nextReason) {
        this.updateActiveChatProfile((p: AiAgentProfile) => {
          if (!this.sameChatRequest(prof, p)) return;
          p.supportsVision = nextVision;
          p.supportsReasoning = nextReason;
        });
      }
    }
    this.syncAiModelOptions();
    const filteredNote: string = res.filteredNonChatCount > 0
      ? SettingsStrings.fmt('ai_model_filtered_note', this.appLangCode, res.filteredNonChatCount)
      : '';
    this.aiModelMessageIsError = false;
    this.aiModelMessage = `${SettingsStrings.fmt('ai_model_fetched_count', this.appLangCode, res.models.length)}${filteredNote}`;
  }

  private async fetchChatModelsNow(silent: boolean): Promise<void> {
    const prof: AiAgentProfile = this.currentChatProfile();
    if (!this.isCurrentChatRequest(prof)) {
      this.retireChatFetch(true);
      return;
    }
    const ep: string = prof.endpointUrl.trim();
    const committedKey: string | null = !silent ? this.commitPendingApiKey('chat') : null;
    const key = this.chatCatalogKey();
    this.retireChatFetch(key !== this.lastScheduledChatFetchSig);
    this.lastScheduledChatFetchSig = key;
    if (ep.length === 0 || !isAllowedAiEndpointUri(ep)) {
      if (!silent) {
        this.aiModelMessageIsError = true;
        this.aiModelMessage = this.t('ai_fetch_err_endpoint');
      }
      return;
    }
    const myEpoch: number = this.chatFetchEpoch;
    const speechEpoch = this.speechFetchEpoch;
    const current = (): boolean => myEpoch === this.chatFetchEpoch && key === this.chatCatalogKey() &&
      this.isCurrentChatRequest(prof);
    this.fetchingAiModels = true;
    if (!silent) {
      this.aiModelMessageIsError = false;
      this.aiModelMessage = '';
    }

    const netKey: string = committedKey !== null ? committedKey : this.effectiveChatKeyForNetwork();
    const handle: AiModelCatalogCancelableFetch = fetchAiModelCatalog(
      ep,
      netKey,
      prof.protocol,
      prof.customHeaders,
      prof.connectTimeoutMs,
      prof.idleTimeoutMs,
      false
    );
    this.activeChatFetchHandle = handle;

    try {
      const result: AiModelCatalogFetchResult = await handle.promise;
      if (!current()) {
        return;
      }
      this.applyFetchedChatModels(result, speechEpoch);
    } catch (err) {
      if (!current()) {
        return;
      }
      if (netKey.length === 0 && this.effectiveHasChatSecret()) {
        try {
          const fallbackModels: Array<string> = await this.callbacks.onFetchAiModels(ep, '');
          if (current() && fallbackModels.length > 0) {
            const caps: Record<string, AiModelCapabilities> = {};
            for (let i: number = 0; i < fallbackModels.length; i++) {
              caps[fallbackModels[i]] = inferModelCapabilities(fallbackModels[i]);
            }
            this.applyFetchedChatModels({
              models: fallbackModels,
              speechModels: [],
              capabilitiesByModel: caps,
              filteredNonChatCount: 0
            }, speechEpoch);
            return;
          }
        } catch (_) {}
      }
      if (current() && !silent) {
        this.aiModelMessageIsError = true;
        const msg: string = err instanceof Error ? err.message : '';
        this.aiModelMessage = msg.length > 0 ? msg : this.t('ai_fetch_err_failed');
      }
    } finally {
      if (myEpoch === this.chatFetchEpoch) {
        this.activeChatFetchHandle = null;
        this.fetchingAiModels = false;
      }
    }
  }

  private async fetchSpeechModelsNow(silent: boolean): Promise<void> {
    if (!this.isCurrentSpeechRequest()) {
      this.retireSpeechFetch(true);
      return;
    }
    const isFollow: boolean = this.settings.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT;
    const chatProf: AiAgentProfile = this.currentChatProfile();
    const speechProf: AiSpeechProfile = this.currentSpeechProfile();
    const ep: string = (isFollow ? chatProf.endpointUrl : speechProf.endpointUrl).trim();
    const committedKey: string | null = !silent
      ? this.commitPendingApiKey(isFollow ? 'chat' : 'speech')
      : null;
    const key = this.speechCatalogKey();
    this.retireSpeechFetch(key !== this.lastScheduledSpeechFetchSig);
    this.lastScheduledSpeechFetchSig = key;

    if (ep.length === 0 || !isAllowedSpeechEndpointUri(ep)) {
      if (!silent) {
        this.aiSpeechModelMessageIsError = true;
        this.aiSpeechModelMessage = this.t('ai_fetch_err_endpoint');
      }
      return;
    }

    const lowerEp: string = ep.toLowerCase();
    if (lowerEp.startsWith('ws://') || lowerEp.startsWith('wss://')) {
      this.fetchedSpeechModelsRaw = AiModelCapabilitiesResolver.suggestedSpeechModelsForEndpoint(ep);
      this.hasFetchedSpeechModels = false;
      this.aiSpeechModelMessageIsError = false;
      this.aiSpeechModelMessage = '';
      return;
    }

    const myEpoch: number = this.speechFetchEpoch;
    this.fetchingSpeechModels = true;
    if (!silent) {
      this.aiSpeechModelMessageIsError = false;
      this.aiSpeechModelMessage = '';
    }

    const protocolForFetch: AiProtocolDialect = isFollow ? chatProf.protocol : AiProtocolDialect.OPENAI_CHAT_SSE;
    const headersForFetch: Record<string, string> = isFollow ? chatProf.customHeaders : speechProf.customHeaders;
    const connectMsForFetch: number = isFollow ? chatProf.connectTimeoutMs : speechProf.connectTimeoutMs;
    const netKey: string = committedKey !== null ? committedKey : this.effectiveSpeechKeyForNetwork();

    const handle: AiModelCatalogCancelableFetch = fetchAiModelCatalog(
      ep,
      netKey,
      protocolForFetch,
      headersForFetch,
      connectMsForFetch,
      speechProf.idleTimeoutMs,
      true
    );
    this.activeSpeechFetchHandle = handle;
    try {
      const result: AiModelCatalogFetchResult = await handle.promise;
      if (myEpoch !== this.speechFetchEpoch || key !== this.speechCatalogKey() || !this.isCurrentSpeechRequest()) {
        return;
      }
      this.fetchedSpeechModelsRaw = result.speechModels;
      this.hasFetchedSpeechModels = true;
      this.aiSpeechModelMessageIsError = false;
      this.aiSpeechModelMessage = result.speechModels.length > 0
        ? SettingsStrings.fmt('ai_model_fetched_count', this.appLangCode, result.speechModels.length)
        : this.t('ai_speech_fetch_empty_hint');
    } catch (err) {
      if (myEpoch !== this.speechFetchEpoch || key !== this.speechCatalogKey() || !this.isCurrentSpeechRequest()) {
        return;
      }
      if (!silent) {
        this.aiSpeechModelMessageIsError = true;
        const msg: string = err instanceof Error ? err.message : '';
        this.aiSpeechModelMessage = msg.length > 0 ? msg : this.t('ai_fetch_err_failed');
      }
    } finally {
      if (myEpoch === this.speechFetchEpoch) {
        this.activeSpeechFetchHandle = null;
        this.fetchingSpeechModels = false;
      }
    }
  }

  private capabilitiesForModel(modelId: string): AiModelCapabilities {
    const clean: string = modelId.trim();
    const fromServer: AiModelCapabilities | undefined = this.fetchedCapsByModel[clean];
    if (fromServer !== undefined) {
      return fromServer;
    }
    return inferModelCapabilities(clean);
  }

  private syncAiModelOptions(): void {
    const filter: string = this.aiModelFilter.trim().toLowerCase();
    const activeProfile: AiAgentProfile = this.currentChatProfile();
    const matchedPreset: AiChatProviderPreset | null = matchChatProviderPreset(
      activeProfile.endpointUrl,
      activeProfile.protocol
    );
    const out: Array<AiModelOptionItem> = [];
    const seen: Set<string> = new Set<string>();

    const appendModel = (id: string, isRecommended: boolean, isServer: boolean): void => {
      const clean: string = id.trim();
      if (clean.length === 0 || seen.has(clean)) {
        return;
      }
      if (filter.length > 0 && !clean.toLowerCase().includes(filter)) {
        return;
      }
      seen.add(clean);
      const caps: AiModelCapabilities = this.capabilitiesForModel(clean);
      const isSelected: boolean = activeProfile.model === clean;
      let badgeText: string = '';
      let badgeTone: StatusBadgeTone = StatusBadgeTone.NEUTRAL;
      if (isSelected) {
        badgeText = this.t('ai_badge_current');
        badgeTone = StatusBadgeTone.ACCENT;
      } else if (isServer) {
        badgeText = this.t('ai_badge_server');
        badgeTone = StatusBadgeTone.SUCCESS;
      } else if (isRecommended) {
        badgeText = this.t('ai_badge_recommended');
        badgeTone = StatusBadgeTone.ACCENT;
      }
      out.push({
        modelId: clean,
        selected: isSelected,
        subtitle: '',
        reasoningSupport: caps.reasoningSupport,
        visionSupport: caps.visionSupport,
        badgeText: badgeText,
        badgeTone: badgeTone
      });
    };

    for (let i: number = 0; i < this.fetchedModelsRaw.length; i++) {
      appendModel(this.fetchedModelsRaw[i], false, true);
    }
    if (matchedPreset !== null) {
      for (let i: number = 0; i < matchedPreset.suggestedModels.length; i++) {
        appendModel(matchedPreset.suggestedModels[i], i === 0, false);
      }
    }
    this.aiModelsDataSource.updateItems(out, aiModelOptionKey, aiModelOptionSameContent);
    this.aiModelsSnapshot = this.aiModelsDataSource.getAllSnapshot();
    this.aiModelsCount = this.aiModelsSnapshot.length;
  }

  private buildSpeechModelItems(): Array<AiModelOptionItem> {
    const prof: AiSpeechProfile = this.currentSpeechProfile();
    const effectiveEndpoint: string = this.effectiveSpeechEndpoint();
    const filter: string = this.aiSpeechModelFilter.trim().toLowerCase();
    const suggested: Array<AiSpeechSuggestedModel> = suggestedSpeechModelsForEndpoint(
      effectiveEndpoint,
      this.fetchedSpeechModelsRaw
    );
    const out: Array<AiModelOptionItem> = [];
    for (let i: number = 0; i < suggested.length; i++) {
      const item: AiSpeechSuggestedModel = suggested[i];
      if (filter.length > 0 && !item.modelId.toLowerCase().includes(filter)) {
        continue;
      }
      const isSelected: boolean = prof.model === item.modelId;
      out.push({
        modelId: item.modelId,
        selected: isSelected,
        subtitle: '',
        reasoningSupport: AiCapabilitySupport.UNKNOWN,
        visionSupport: AiCapabilitySupport.UNKNOWN,
        badgeText: isSelected
          ? this.t('ai_badge_current')
          : (item.fromServer ? this.t('ai_badge_server') : this.t('ai_badge_recommended')),
        badgeTone: isSelected
          ? StatusBadgeTone.ACCENT
          : (item.fromServer ? StatusBadgeTone.SUCCESS : StatusBadgeTone.NEUTRAL)
      });
    }
    return out;
  }

  private speechModelUnsupportedNotice(effectiveEndpoint: string): string {
    const model: string = this.currentSpeechProfile().model.trim();
    if (model.length === 0 && effectiveEndpoint.trim().length === 0) {
      return '';
    }
    const checkModel: string = model.length > 0 ? model : inferDefaultSpeechModel(effectiveEndpoint);
    const host: string = AiModelCapabilitiesResolver.extractNormalizedHost(effectiveEndpoint);
    const cls: SpeechModelClassification = VoiceInputSupport.classifySpeechModel(checkModel, host);
    if (cls.kind === SpeechModelClass.TTS_ONLY) {
      return this.t('speech_model_tts_unsupported');
    }
    if (cls.kind === SpeechModelClass.ASYNC_FILETRANS) {
      return this.t('speech_model_async_filetrans_unsupported');
    }
    const cleanEp: string = effectiveEndpoint.trim();
    if (cleanEp.length > 0 && isAllowedSpeechEndpointUri(cleanEp)) {
      try {
        const plan: StreamingSpeechPlan = VoiceInputSupport.resolveSpeechEndpointPlan(
          cleanEp,
          model,
          this.settings.aiSpeechSourceMode === AiSpeechSourceMode.CUSTOM_PROFILE,
          false
        );
        if (plan.unsupportedReason.length > 0) {
          return plan.unsupportedReason;
        }
      } catch (_) {}
    }
    return '';
  }

  private speechModelUnsupportedIsCritical(effectiveEndpoint: string): boolean {
    const model: string = this.currentSpeechProfile().model.trim();
    const checkModel: string = model.length > 0 ? model : inferDefaultSpeechModel(effectiveEndpoint);
    const host: string = AiModelCapabilitiesResolver.extractNormalizedHost(effectiveEndpoint);
    const cls: SpeechModelClassification = VoiceInputSupport.classifySpeechModel(checkModel, host);
    return cls.kind === SpeechModelClass.TTS_ONLY;
  }

  private applyChatProviderPreset(preset: AiChatProviderPreset): void {
    this.updateActiveChatProfile((p: AiAgentProfile) => {
      p.protocol = preset.protocol;
      p.endpointUrl = preset.endpointUrl;
      p.model = preset.defaultModel;
      const caps: AiModelCapabilities = inferModelCapabilities(preset.defaultModel);
      p.supportsVision = caps.visionSupport === AiCapabilitySupport.SUPPORTED;
      p.supportsReasoning = caps.reasoningSupport === AiCapabilitySupport.SUPPORTED;
      if (p.name.trim().length === 0 || p.id === DEFAULT_AI_AGENT_PROFILE_ID) {
        p.name = chatPresetTitle(preset, this.isZhLang());
      }
    });
    this.fetchedModelsRaw = [];
    this.syncAiModelOptions();
    this.scheduleChatModelAutoFetch(120);
    this.closeAiSheet();
  }

  private applySpeechProviderPreset(preset: AiSpeechProviderPreset): void {
    this.commitAllPendingAiApiKeys();
    if (preset.mode === AiSpeechSourceMode.FOLLOW_CHAT) {
      this.patchSettings((d: UserSettings) => {
        d.aiSpeechSourceMode = AiSpeechSourceMode.FOLLOW_CHAT;
      });
      this.fetchedSpeechModelsRaw = [];
      this.hasFetchedSpeechModels = false;
      this.scheduleSpeechModelAutoFetch(120);
      this.closeAiSheet();
      return;
    }
    const targetId: string = this.currentSpeechProfile().id;
    const presetTitle: string = speechPresetTitle(preset, this.isZhLang());
    this.patchSettings((d: UserSettings) => {
      d.aiSpeechSourceMode = AiSpeechSourceMode.CUSTOM_PROFILE;
      if (d.asrEngineMode !== 'whisper') {
        d.asrEngineMode = 'whisper';
      }
      const source: Array<AiSpeechProfile> = effectiveSpeechProfiles(d);
      const nextList: Array<AiSpeechProfile> = [];
      let updatedActive: AiSpeechProfile | null = null;
      for (let i: number = 0; i < source.length; i++) {
        const cloned: AiSpeechProfile = cloneAiSpeechProfile(source[i]);
        if (cloned.id === targetId) {
          cloned.endpointUrl = preset.endpointUrl;
          cloned.model = preset.defaultModel;
          if (cloned.name.trim().length === 0 || cloned.id === DEFAULT_AI_SPEECH_PROFILE_ID) {
            cloned.name = presetTitle;
          }
          updatedActive = cloned;
        }
        nextList.push(cloned);
      }
      if (updatedActive === null && nextList.length > 0) {
        nextList[0].endpointUrl = preset.endpointUrl;
        nextList[0].model = preset.defaultModel;
        updatedActive = nextList[0];
      }
      d.aiSpeechProfiles = nextList;
      if (updatedActive !== null) {
        d.activeAiSpeechProfileId = updatedActive.id;
        d.whisperFallbackUrl = updatedActive.endpointUrl;
        d.aiVoiceInputModel = updatedActive.model;
        d.aiVoiceInputLanguage = updatedActive.language;
        d.aiVoiceInputPrompt = updatedActive.prompt;
      }
    });
    this.fetchedSpeechModelsRaw = [];
    this.hasFetchedSpeechModels = false;
    this.scheduleSpeechModelAutoFetch(120);
    this.closeAiSheet();
  }

  private resetChatAdvancedDefaults(): void {
    this.chatCustomHeadersDraft = '';
    this.lastSyncedChatHeadersRaw = '';
    this.chatConnectTimeoutDraft = '10';
    this.chatIdleTimeoutDraft = '30';
    this.updateActiveChatProfile((p: AiAgentProfile) => {
      p.reasoningEffort = AiReasoningEffort.DEFAULT;
      p.temperature = 0.7;
      p.maxContextMessages = 16;
      p.persistHistory = true;
      p.customHeaders = {};
      p.connectTimeoutMs = 10000;
      p.idleTimeoutMs = 30000;
    });
    this.showToastMsg(this.t('ai_adv_reset_toast'));
  }

  private resetSpeechAdvancedDefaults(): void {
    this.speechCustomHeadersDraft = '';
    this.lastSyncedSpeechHeadersRaw = '';
    this.speechConnectTimeoutDraft = '10';
    this.speechIdleTimeoutDraft = '60';
    const targetId: string = this.currentSpeechProfile().id;
    this.patchSettings((d: UserSettings) => {
      d.aiVadAutoSegment = true;
      d.aiVadThresholdDb = DEFAULT_VAD_THRESHOLD_DB;
      d.aiVadSilenceCommitMs = DEFAULT_VAD_SILENCE_COMMIT_MS;
      d.aiVoiceInputLanguage = 'auto';
      d.aiVoiceInputPrompt = '';
      const source: Array<AiSpeechProfile> = effectiveSpeechProfiles(d);
      const nextList: Array<AiSpeechProfile> = [];
      let updatedActive: AiSpeechProfile | null = null;
      for (let i: number = 0; i < source.length; i++) {
        const cloned: AiSpeechProfile = cloneAiSpeechProfile(source[i]);
        if (cloned.id === targetId) {
          cloned.language = 'auto';
          cloned.prompt = '';
          cloned.customHeaders = {};
          cloned.connectTimeoutMs = 10000;
          cloned.idleTimeoutMs = 60000;
          updatedActive = cloned;
        }
        nextList.push(cloned);
      }
      d.aiSpeechProfiles = nextList;
      if (updatedActive !== null) {
        d.activeAiSpeechProfileId = updatedActive.id;
      }
    });
    this.showToastMsg(this.t('ai_adv_reset_toast'));
  }

  private resetTranslationOverrideDefaults(): void {
    this.patchSettings((d: UserSettings) => {
      d.translationProfileId = '';
      d.translationModelOverride = '';
      d.translationSystemPrompt = '';
    });
    this.showToastMsg(this.t('ai_adv_reset_toast'));
  }

  private protocolTitle(dialect: AiProtocolDialect): string {
    switch (dialect) {
      case AiProtocolDialect.OPENAI_RESPONSES_SSE:
        return this.t('ai_protocol_openai_responses');
      case AiProtocolDialect.ANTHROPIC_MESSAGES_SSE:
        return this.t('ai_protocol_anthropic');
      case AiProtocolDialect.GEMINI_SSE:
        return this.t('ai_protocol_gemini');
      default:
        return this.t('ai_protocol_openai_chat');
    }
  }

  private reasoningEffortTitle(effort: AiReasoningEffort): string {
    switch (effort) {
      case AiReasoningEffort.LOW:
        return this.t('ai_reasoning_low');
      case AiReasoningEffort.MEDIUM:
        return this.t('ai_reasoning_medium');
      case AiReasoningEffort.HIGH:
        return this.t('ai_reasoning_high');
      case AiReasoningEffort.XHIGH:
        return this.t('ai_reasoning_xhigh');
      default:
        return this.t('ai_reasoning_default');
    }
  }

  private buildChatPresetItems(): Array<AiProviderPresetOptionItem> {
    const prof: AiAgentProfile = this.currentChatProfile();
    const matched: AiChatProviderPreset | null = matchChatProviderPreset(prof.endpointUrl, prof.protocol);
    const presets: Array<AiChatProviderPreset> = getChatProviderPresets();
    const isZh: boolean = this.isZhLang();
    const out: Array<AiProviderPresetOptionItem> = [];
    for (let i: number = 0; i < presets.length; i++) {
      const p: AiChatProviderPreset = presets[i];
      out.push({
        id: p.id,
        kind: 'chat',
        title: chatPresetTitle(p, isZh),
        subtitle: chatPresetSubtitle(p, isZh),
        endpointPreview: p.endpointUrl,
        defaultModel: p.defaultModel,
        selected: matched !== null && matched.id === p.id,
        badgeText: this.protocolTitle(p.protocol),
        badgeTone: p.isCodingPlan ? StatusBadgeTone.WARNING : StatusBadgeTone.ACCENT
      });
    }
    return out;
  }

  private buildSpeechPresetItems(): Array<AiProviderPresetOptionItem> {
    const speechProf: AiSpeechProfile = this.currentSpeechProfile();
    const matched: AiSpeechProviderPreset | null = matchSpeechProviderPreset(
      this.settings.aiSpeechSourceMode,
      speechProf.endpointUrl
    );
    const presets: Array<AiSpeechProviderPreset> = getSpeechProviderPresets();
    const isZh: boolean = this.isZhLang();
    const out: Array<AiProviderPresetOptionItem> = [];
    for (let i: number = 0; i < presets.length; i++) {
      const p: AiSpeechProviderPreset = presets[i];
      out.push({
        id: p.id,
        kind: 'speech',
        title: speechPresetTitle(p, isZh),
        subtitle: speechPresetSubtitle(p, isZh),
        endpointPreview: p.endpointUrl,
        defaultModel: p.defaultModel,
        selected: matched !== null && matched.id === p.id,
        badgeText: p.mode === AiSpeechSourceMode.FOLLOW_CHAT ? this.t('ai_speech_source_follow') : 'ASR',
        badgeTone: p.mode === AiSpeechSourceMode.FOLLOW_CHAT ? StatusBadgeTone.SUCCESS : StatusBadgeTone.ACCENT
      });
    }
    return out;
  }

  private buildProfileOptionItems(scope: AiSettingsProfileScope): Array<AiProfileOptionItem> {
    const out: Array<AiProfileOptionItem> = [];
    if (scope === 'chat') {
      const list: Array<AiAgentProfile> = this.chatProfilesList();
      const activeId: string = this.currentChatProfile().id;
      for (let i: number = 0; i < list.length; i++) {
        const p: AiAgentProfile = list[i];
        const isCurrent: boolean = p.id === activeId;
        let badgeText: string = p.secretPolicy === AiSecretStoragePolicy.MEMORY_ONLY
          ? this.t('ai_key_policy_memory_badge')
          : this.t('ai_key_policy_encrypted_badge');
        let badgeTone: StatusBadgeTone = p.secretPolicy === AiSecretStoragePolicy.MEMORY_ONLY
          ? StatusBadgeTone.WARNING
          : StatusBadgeTone.NEUTRAL;
        if (isCurrent && this.effectiveHasChatSecret()) {
          badgeText = this.t('ai_readiness_key_saved');
          badgeTone = StatusBadgeTone.SUCCESS;
        }
        out.push({
          id: p.id,
          scope: 'chat',
          title: this.chatProfileTitle(p, i),
          subtitle: `${p.model.trim().length > 0 ? p.model : 'gpt-4o-mini'} · ${p.endpointUrl.trim().length > 0 ? p.endpointUrl : this.t('ai_preset_custom')}`,
          selected: isCurrent,
          canDelete: list.length > 1,
          secretBadgeText: badgeText,
          secretBadgeTone: badgeTone
        });
      }
    } else {
      const list: Array<AiSpeechProfile> = this.speechProfilesList();
      const activeId: string = this.currentSpeechProfile().id;
      for (let i: number = 0; i < list.length; i++) {
        const p: AiSpeechProfile = list[i];
        const isCurrent: boolean = p.id === activeId;
        let badgeText: string = p.secretPolicy === AiSecretStoragePolicy.MEMORY_ONLY
          ? this.t('ai_key_policy_memory_badge')
          : this.t('ai_key_policy_encrypted_badge');
        let badgeTone: StatusBadgeTone = p.secretPolicy === AiSecretStoragePolicy.MEMORY_ONLY
          ? StatusBadgeTone.WARNING
          : StatusBadgeTone.NEUTRAL;
        if (isCurrent && this.effectiveHasSpeechSecret()) {
          badgeText = this.t('ai_readiness_key_saved');
          badgeTone = StatusBadgeTone.SUCCESS;
        }
        out.push({
          id: p.id,
          scope: 'speech',
          title: this.speechProfileTitle(p, i),
          subtitle: `${p.model.trim().length > 0 ? p.model : 'whisper-1'} · ${p.endpointUrl.trim().length > 0 ? p.endpointUrl : this.t('ai_preset_custom')}`,
          selected: isCurrent,
          canDelete: list.length > 1,
          secretBadgeText: badgeText,
          secretBadgeTone: badgeTone
        });
      }
    }
    return out;
  }

  private buildProtocolChoiceItems(): Array<SettingsChoiceOptionItem> {
    const active: AiProtocolDialect = this.currentChatProfile().protocol;
    const protocols: Array<AiProtocolDialect> = [
      AiProtocolDialect.OPENAI_CHAT_SSE,
      AiProtocolDialect.OPENAI_RESPONSES_SSE,
      AiProtocolDialect.ANTHROPIC_MESSAGES_SSE,
      AiProtocolDialect.GEMINI_SSE
    ];
    const subKeys: Array<string> = [
      'ai_protocol_openai_chat_sub',
      'ai_protocol_openai_responses_sub',
      'ai_protocol_anthropic_sub',
      'ai_protocol_gemini_sub'
    ];
    const out: Array<SettingsChoiceOptionItem> = [];
    for (let i: number = 0; i < protocols.length; i++) {
      const d: AiProtocolDialect = protocols[i];
      out.push({
        id: d,
        title: this.protocolTitle(d),
        subtitle: this.t(subKeys[i]),
        selected: active === d,
        badgeText: '',
        badgeTone: StatusBadgeTone.NEUTRAL
      });
    }
    return out;
  }

  private buildReasoningChoiceItems(): Array<SettingsChoiceOptionItem> {
    const active: AiReasoningEffort = this.currentChatProfile().reasoningEffort;
    const efforts: Array<AiReasoningEffort> = [
      AiReasoningEffort.DEFAULT,
      AiReasoningEffort.LOW,
      AiReasoningEffort.MEDIUM,
      AiReasoningEffort.HIGH,
      AiReasoningEffort.XHIGH
    ];
    const out: Array<SettingsChoiceOptionItem> = [];
    for (let i: number = 0; i < efforts.length; i++) {
      const e: AiReasoningEffort = efforts[i];
      out.push({
        id: e,
        title: this.reasoningEffortTitle(e),
        subtitle: '',
        selected: active === e,
        badgeText: '',
        badgeTone: StatusBadgeTone.NEUTRAL
      });
    }
    return out;
  }

  private buildTranslationProfileChoiceItems(): Array<SettingsChoiceOptionItem> {
    const selectedId: string = (this.settings.translationProfileId ?? '').trim();
    const list: Array<AiAgentProfile> = this.chatProfilesList();
    const out: Array<SettingsChoiceOptionItem> = [
      {
        id: '',
        title: this.t('ai_translation_follow_chat'),
        subtitle: this.rootAiSummary(),
        selected: selectedId.length === 0,
        badgeText: '',
        badgeTone: StatusBadgeTone.NEUTRAL
      }
    ];
    for (let i: number = 0; i < list.length; i++) {
      const p: AiAgentProfile = list[i];
      out.push({
        id: p.id,
        title: this.chatProfileTitle(p, i),
        subtitle: `${p.model.trim().length > 0 ? p.model : 'gpt-4o-mini'} · ${p.endpointUrl}`,
        selected: selectedId === p.id,
        badgeText: this.protocolTitle(p.protocol),
        badgeTone: StatusBadgeTone.ACCENT
      });
    }
    return out;
  }

  private parseLanguageChoiceId(id: string): AppLanguage {
    if (id === 'system') {
      return AppLanguage.SYSTEM;
    }
    for (let i: number = 0; i < SUPPORTED_APP_LANGUAGES.length; i++) {
      const opt: AppLanguageOption = SUPPORTED_APP_LANGUAGES[i];
      if (opt.choiceId === id || opt.canonicalId === id || opt.ohosCode === id) {
        return opt.value;
      }
    }
    return AppLanguage.SYSTEM;
  }

  private buildLanguageChoiceItems(): Array<SettingsChoiceOptionItem> {
    const active: AppLanguage = this.settings.appLanguage;
    const out: Array<SettingsChoiceOptionItem> = [
      {
        id: 'system',
        title: this.t('language_system'),
        subtitle: this.t('language_system_sub'),
        selected: active === AppLanguage.SYSTEM,
        badgeText: '',
        badgeTone: StatusBadgeTone.NEUTRAL,
        testTag: CohavoraTestTags.SETTINGS_LANGUAGE_SYSTEM
      }
    ];
    for (let i: number = 0; i < SUPPORTED_APP_LANGUAGES.length; i++) {
      const opt: AppLanguageOption = SUPPORTED_APP_LANGUAGES[i];
      const tag: string = opt.value === AppLanguage.ZH_CN
        ? CohavoraTestTags.SETTINGS_LANGUAGE_ZH
        : (opt.value === AppLanguage.EN_US
          ? CohavoraTestTags.SETTINGS_LANGUAGE_EN
          : `cohavora_settings_language_${opt.choiceId}`);
      const sub: string = opt.value === AppLanguage.ZH_CN
        ? this.t('language_zh_sub')
        : (opt.value === AppLanguage.EN_US
          ? this.t('language_en_sub')
          : opt.englishName);
      out.push({
        id: opt.choiceId,
        title: opt.endonym,
        subtitle: sub,
        selected: active === opt.value,
        badgeText: '',
        badgeTone: StatusBadgeTone.NEUTRAL,
        testTag: tag
      });
    }
    return out;
  }

  private parseEncoderModeChoiceId(id: string): VideoEncoderMode {
    if (id === 'software') {
      return VideoEncoderMode.SOFTWARE_ONLY;
    }
    if (id === 'ohos_avcodec') {
      return VideoEncoderMode.HARDWARE_FIRST;
    }
    return VideoEncoderMode.AUTO;
  }

  private buildEncoderModeChoiceItems(): Array<SettingsChoiceOptionItem> {
    const active: VideoEncoderMode = this.settings.videoEncoderMode;
    return [
      {
        id: 'auto',
        title: this.t('enc_auto'),
        subtitle: '',
        selected: active === VideoEncoderMode.AUTO,
        badgeText: '',
        badgeTone: StatusBadgeTone.NEUTRAL,
        testTag: 'cohavora_settings_enc_auto'
      },
      {
        id: 'software',
        title: this.t('enc_software'),
        subtitle: '',
        selected: active === VideoEncoderMode.SOFTWARE_ONLY,
        badgeText: '',
        badgeTone: StatusBadgeTone.NEUTRAL,
        testTag: 'cohavora_settings_enc_software'
      },
      {
        id: 'ohos_avcodec',
        title: this.t('enc_avcodec'),
        subtitle: '',
        selected: active === VideoEncoderMode.HARDWARE_FIRST,
        badgeText: '',
        badgeTone: StatusBadgeTone.NEUTRAL,
        testTag: 'cohavora_settings_enc_avcodec'
      }
    ];
  }

  private buildCodecPrefChoiceItems(): Array<SettingsChoiceOptionItem> {
    const active: VideoCodecPreference = this.settings.videoCodecPreference;
    const prefs: Array<VideoCodecPreference> = [
      VideoCodecPreference.AUTO,
      VideoCodecPreference.H264,
      VideoCodecPreference.H265,
      VideoCodecPreference.VP8,
      VideoCodecPreference.VP9,
      VideoCodecPreference.AV1
    ];
    const out: Array<SettingsChoiceOptionItem> = [];
    for (let i: number = 0; i < prefs.length; i++) {
      const pref: VideoCodecPreference = prefs[i];
      out.push({
        id: pref,
        title: this.codecPrefTitle(pref),
        subtitle: this.codecPrefDesc(pref),
        selected: active === pref,
        badgeText: '',
        badgeTone: StatusBadgeTone.NEUTRAL,
        testTag: `cohavora_settings_codec_${pref}`
      });
    }
    return out;
  }

  private parseAudioRouteKind(raw: string): AudioRouteKind {
    if (raw === AudioRouteKind.SPEAKER) {
      return AudioRouteKind.SPEAKER;
    }
    if (raw === AudioRouteKind.EARPIECE) {
      return AudioRouteKind.EARPIECE;
    }
    if (raw === AudioRouteKind.BLUETOOTH) {
      return AudioRouteKind.BLUETOOTH;
    }
    if (raw === AudioRouteKind.NEARLINK) {
      return AudioRouteKind.NEARLINK;
    }
    if (raw === AudioRouteKind.WIRED_HEADSET) {
      return AudioRouteKind.WIRED_HEADSET;
    }
    if (raw === AudioRouteKind.USB_AUDIO) {
      return AudioRouteKind.USB_AUDIO;
    }
    return AudioRouteKind.SYSTEM_DEFAULT;
  }

  private audioRouteDesc(kind: AudioRouteKind): string {
    if (kind === AudioRouteKind.SYSTEM_DEFAULT) {
      return this.t('audio_route_system_desc');
    }
    if (kind === AudioRouteKind.SPEAKER) {
      return this.t('audio_route_speaker_desc');
    }
    if (kind === AudioRouteKind.EARPIECE) {
      return this.t('audio_route_earpiece_desc');
    }
    return this.t('audio_route_external_desc');
  }

  private selectedAudioRouteEndpoint(): AudioRouteEndpoint | null {
    for (let i: number = 0; i < this.audioRoutesSnapshot.length; i++) {
      if (this.audioRoutesSnapshot[i].selected) {
        return this.audioRoutesSnapshot[i];
      }
    }
    return this.audioRoutesSnapshot.length > 0 ? this.audioRoutesSnapshot[0] : null;
  }

  private currentTestAudioRoute(): AudioRouteKind {
    if (this.meetingEngine !== undefined) {
      return this.meetingEngine.getAudioRouteController().getActiveRoute();
    }
    if (this.fallbackRouteController !== null) {
      return this.fallbackRouteController.getActiveRoute();
    }
    const selected: AudioRouteEndpoint | null = this.selectedAudioRouteEndpoint();
    return selected !== null ? selected.kind : AudioRouteKind.SYSTEM_DEFAULT;
  }

  private buildAudioRouteChoiceItems(): Array<SettingsChoiceOptionItem> {
    const routes: Array<AudioRouteEndpoint> = this.audioRoutesSnapshot.length > 0
      ? this.audioRoutesSnapshot
      : [
          {
            kind: AudioRouteKind.SYSTEM_DEFAULT,
            label: AppStrings.get('media_route_system_default'),
            deviceId: 0,
            selected: true
          }
        ];
    const out: Array<SettingsChoiceOptionItem> = [];
    for (let i: number = 0; i < routes.length; i++) {
      const route: AudioRouteEndpoint = routes[i];
      out.push({
        id: `${route.kind}`,
        title: route.label,
        subtitle: this.audioRouteDesc(route.kind),
        selected: route.selected,
        badgeText: '',
        badgeTone: StatusBadgeTone.NEUTRAL,
        testTag: `cohavora_settings_audio_route_${route.kind}`
      });
    }
    return out;
  }

  private selectAudioRouteById(id: string): void {
    const chosen: AudioRouteKind = this.parseAudioRouteKind(id);
    if (this.meetingEngine !== undefined) {
      this.meetingEngine.getAudioRouteController().selectRoute(chosen);
    } else {
      if (this.fallbackRouteController === null) {
        this.fallbackRouteController = new OhosAudioRouteController();
        this.fallbackRouteController.start(this.settings.speakerDefaultOn);
      }
      this.fallbackRouteController.selectRoute(chosen);
    }
    this.refreshAudioRoutes();
  }

  private openAiSheet(kind: string): void {
    if (kind === 'chat_model') {
      this.syncAiModelOptions();
    }
    this.aiActiveSheetKind = kind;
    this.aiSheetVisible = true;
  }

  private requestLogout(): void {
    if (this.biometricProtected && this.canChangePassword) {
      this.openAiSheet('logout_choice');
      return;
    }
    if (this.callbacks.onLogoutWithChoice !== undefined) {
      this.callbacks.onLogoutWithChoice(1);
    } else {
      this.callbacks.onLogout();
    }
  }

  private closeAiSheet(): void {
    this.aiSheetVisible = false;
    this.aiActiveSheetKind = '';
  }

  private triggerClearAiHistory(): void {
    const extClear = this.callbacks.onClearAiHistory;
    const cleared: boolean = extClear !== undefined && extClear();
    this.showToastMsg(this.t(cleared ? 'ai_clear_history_done' : 'ai_clear_history_failed'));
    this.closeAiSheet();
  }

  private copyDiagnosticsReport(): void {
    const report: string = this.redactedReportText.length > 0
      ? this.redactedReportText
      : `Cohavora OHOS v${this.appVersion}`;
    OhosFileExporter.copyTextToClipboard(report).catch(() => {});
    this.statusToast = this.t('diag_copied_toast');
  }

  private activeMeetingLocalVideoTrackSid(): string {
    if (this.meetingEngine === undefined) {
      return '';
    }
    const participants: Array<ParticipantUiState> = this.meetingEngine.getState().participants;
    for (let i: number = 0; i < participants.length; i++) {
      if (participants[i].isLocal) {
        return participants[i].cameraTrackSid;
      }
    }
    return '';
  }

  private patchShareConfig(mutator: (draft: SettingsShareProtectionConfig) => void): void {
    const next: SettingsShareProtectionConfig = {
      captureSystemAudio: this.shareConfig.captureSystemAudio,
      privacyMode: this.shareConfig.privacyMode,
      callProtection: this.shareConfig.callProtection,
      floatingBar: this.shareConfig.floatingBar,
      highClarity: this.shareConfig.highClarity,
      skipPromptNextTime: this.shareConfig.skipPromptNextTime
    };
    mutator(next);
    this.callbacks.onUpdateShareConfig(next);
  }

  private releaseNativeSettingsPreview(): void {
    const leaseId: number = this.settingsPreviewLeaseId;
    this.settingsPreviewLeaseId = 0;
    this.previewUsingNativeEffectPipeline = false;
    this.camPreviewActive = false;
    if (leaseId > 0 && this.meetingEngine !== undefined) {
      this.meetingEngine.releaseSettingsCameraPreview(leaseId).catch(() => {});
    }
  }

  private flipPreviewCamera(): void {
    const inMeetingCamActive: boolean =
      this.meetingEngine !== undefined &&
      this.meetingEngine.getRoomHandle() > 0 &&
      this.meetingEngine.getState().cameraEnabled;
    if (inMeetingCamActive && this.meetingEngine !== undefined) {
      this.meetingEngine.switchCamera().catch(() => {});
      return;
    }
    const nextFront: boolean = !this.previewFrontCamera;
    this.previewFrontCamera = nextFront;
    this.patchSettings((d: UserSettings) => {
      d.preferFrontCamera = nextFront;
    });
    if (this.camPreviewActive && this.previewUsingNativeEffectPipeline && this.meetingEngine !== undefined) {
      this.meetingEngine.switchSettingsPreviewCamera(nextFront).catch(() => {});
      return;
    }
    const ctx: common.Context | null = this.hostContext();
    if (this.camPreviewActive && ctx !== null && this.localPreviewSurfaceId.length > 0) {
      this.mediaTester
        .startLocalCameraPreview(ctx, this.localPreviewSurfaceId, nextFront)
        .catch(() => {});
    }
  }

  private toggleLocalCameraPreview(): void {
    if (this.camPreviewActive) {
      this.releaseNativeSettingsPreview();
      this.mediaTester.stopLocalCameraPreview().catch(() => {});
      return;
    }
    if (this.meetingEngine !== undefined) {
      this.camPreviewActive = true;
      this.previewUsingNativeEffectPipeline = true;
      const engine: MeetingRoomEngine = this.meetingEngine;
      engine
        .acquireSettingsCameraPreview(this.previewFrontCamera, this.settings.videoQuality, true)
        .then((leaseId: number) => {
          if (leaseId > 0) {
            if (!this.camPreviewActive) {
              engine.releaseSettingsCameraPreview(leaseId).catch(() => {});
              return;
            }
            this.settingsPreviewLeaseId = leaseId;
            this.previewUsingNativeEffectPipeline = true;
            engine.getMediaEffectsController().getVideoEffectDiagnosticsJson();
          } else {
            this.camPreviewActive = false;
            this.previewUsingNativeEffectPipeline = false;
          }
        })
        .catch(() => {
          this.camPreviewActive = false;
          this.previewUsingNativeEffectPipeline = false;
        });
      return;
    }
    const ctx: common.Context | null = this.hostContext();
    this.camPreviewActive = true;
    this.previewUsingNativeEffectPipeline = false;
    if (ctx !== null && this.localPreviewSurfaceId.length > 0) {
      this.mediaTester
        .startLocalCameraPreview(ctx, this.localPreviewSurfaceId, this.previewFrontCamera)
        .then((ok: boolean) => {
          if (!ok) {
            this.camPreviewActive = false;
          }
        })
        .catch(() => {
          this.camPreviewActive = false;
        });
    }
  }

  private resolvedDetailPage(): SettingsPage {
    if (this.isWideLayout && this.currentPage === SettingsPage.Root) {
      return SettingsPage.General;
    }
    return this.currentPage;
  }

  @Builder
  private renderRootPane() {
    Column({ space: 0 }) {
      Row() {
        Text(this.t('page_root'))
          .fontSize(19)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
        StatusBadgePill({
          text: this.kernelSummary !== null ? `ABI ${this.kernelSummary.abiTag}` : 'Kernel',
          tone: StatusBadgeTone.ACCENT
        })
      }
      .width('100%')
      .justifyContent(FlexAlign.SpaceBetween)
      .alignItems(VerticalAlign.Center)
      .padding({
        left: 16,
        right: 16,
        top: Math.max(12, this.topAvoidInsetVp + 8),
        bottom: 10
      })
      .linearGradient({
        angle: 180,
        colors: topBarGradientColors(this.palette(), this.effectMode, this.panelOpacityDelta)
      })
      .border({
        width: { bottom: isSimpleEffectMode(this.effectMode) ? 1 : 0 },
        color: this.palette().border
      })

      Column() {
        Stack({ alignContent: Alignment.End }) {
          Stack({ alignContent: Alignment.Start }) {
            TextInput({ text: this.searchQuery, placeholder: this.t('search_placeholder') })
              .id(CohavoraTestTags.SETTINGS_SEARCH_INPUT)
              .width('100%')
              .height(44)
              .padding({ left: 38, right: this.searchQuery.length > 0 ? 36 : 14 })
              .borderRadius(14)
              .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
              .border({ width: 1, color: this.palette().border })
              .fontColor(this.palette().text)
              .placeholderColor(this.palette().textMuted)
              .onChange((val: string) => {
                this.updateSearchResults(val);
              })
            SymbolGlyph($r('sys.symbol.magnifyingglass'))
              .fontSize(16)
              .fontColor([this.palette().textSub])
              .margin({ left: 13 })
              .accessibilityLevel('no')
              .hitTestBehavior(HitTestMode.None)
          }
          .width('100%')

          if (this.searchQuery.length > 0) {
            Button() {
              SymbolGlyph($r('sys.symbol.xmark_circle_fill'))
                .fontSize(16)
                .fontColor([this.palette().textMuted])
                .accessibilityLevel('no')
            }
            .width(30)
            .height(30)
            .margin({ right: 6 })
            .borderRadius(15)
            .backgroundColor(Color.Transparent)
            .accessibilityText(AppStrings.get('a11y_btn_clear'))
            .onClick(() => {
              this.updateSearchResults('');
            })
          }
        }
        .width('100%')
      }
      .width('100%')
      .padding({ left: 16, right: 16, top: 6, bottom: 8 })

      if (this.searchQuery.trim().length > 0) {
        Column({ space: 10 }) {
          if (this.searchResultsCount === 0) {
            CohavoraCard({ cardPadding: 16, cardRadius: 16 }) {
              Column({ space: 10 }) {
                Text(SettingsStrings.fmt('search_empty_title', this.appLangCode, this.searchQuery.trim()))
                  .fontSize(14)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().text)
                Text(this.t('search_empty_hint'))
                  .fontSize(12)
                  .fontColor(this.palette().textSub)
                Flex({ wrap: FlexWrap.Wrap }) {
                  this.renderHotKeywordChip(this.t('kw_ai_model'))
                  this.renderHotKeywordChip(this.t('kw_e2ee'))
                  this.renderHotKeywordChip(this.t('kw_audio_route'))
                  this.renderHotKeywordChip(this.t('kw_appearance'))
                  this.renderHotKeywordChip(this.t('kw_recorder'))
                  this.renderHotKeywordChip(this.t('kw_kernel_diag'))
                }
              }
              .width('100%')
              .alignItems(HorizontalAlign.Start)
            }
          } else {
            Text(SettingsStrings.fmt('search_results_count', this.appLangCode, this.searchResultsCount))
              .fontSize(12)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().textMuted)
              .width('100%')

            SettingsSearchResultsRepeatListV2({
              themeMode: this.themeMode,
              effectMode: this.effectMode,
              panelOpacityDelta: this.panelOpacityDelta,
              entries: this.searchResultsSnapshot,
              bottomInsetVp: this.effectiveBottomInsetVp(),
              onSelect: (chosen: SettingsSearchEntry) => {
                this.localReturnToCaller = false;
                const targetHighlight: string = chosen.highlightItemId ?? chosen.id;
                this.highlightedEntryId = targetHighlight;
                this.searchQuery = '';
                this.navigateToPage(
                  chosen.page,
                  chosen.subTabIndex,
                  chosen.aiSubTab,
                  targetHighlight
                );
              }
            })
          }
        }
        .width('100%')
        .layoutWeight(1)
        .padding({ left: 16, right: 16, top: 12 })
      } else {
        List({ space: 12 }) {
          ListItem() {
            CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
              Row({ space: 12 }) {
                AvatarCircle({
                  displayName: this.displayName.length > 0 ? this.displayName : 'C',
                  sizeVp: 44,
                  highlighted: true
                })
                Column({ space: 3 }) {
                  Text(this.displayName.length > 0 ? this.displayName : 'Cohavora')
                    .fontSize(15)
                    .fontWeight(FontWeight.Bold)
                    .fontColor(this.palette().text)
                    .maxLines(1)
                    .textOverflow({ overflow: TextOverflow.Ellipsis })
                  Text(this.accountEmail.length > 0 ? this.accountEmail : this.userId)
                    .fontSize(11.5)
                    .fontColor(this.palette().textSub)
                    .maxLines(1)
                    .textOverflow({ overflow: TextOverflow.Ellipsis })
                }
                .layoutWeight(1)
                .alignItems(HorizontalAlign.Start)

                Column({ space: 4 }) {
                  StatusBadgePill({
                    text: this.t('profile_status_online'),
                    tone: StatusBadgeTone.SUCCESS
                  })
                  Text(this.t('edit_profile_link'))
                    .fontSize(11)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(this.palette().accent)
                }
                .alignItems(HorizontalAlign.End)
              }
              .width('100%')
              .alignItems(VerticalAlign.Center)
              .onClick(() => {
                this.localReturnToCaller = false;
                this.navigateToPage(SettingsPage.Profile, 0);
              })
            }
          }

          if (this.isWorkspaceRestartPending()) {
            ListItem() {
              this.renderWorkspaceRestartBanner()
            }
          }

          ListItem() {
            Column({ space: 6 }) {
              Text(this.t('section_prefs'))
                .fontSize(11.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().textMuted)
                .padding({ left: 4 })
              CohavoraCard({ cardPadding: 0, cardRadius: 18 }) {
                Column() {
                  SettingsDirectoryRow({
                    title: this.t('page_general'),
                    summary: `${this.workspaceModeShortLabel(this.settings.workspaceMode)}${this.isWorkspaceRestartPending() ? ' · ' + this.t('settings_ws_mode_pending_badge') : ''} · ${this.appearanceLabel(this.settings.appearanceMode)} · ${this.languageLabel(this.settings.appLanguage)}`,
                    highlighted: this.isWideLayout && this.currentPage === SettingsPage.General,
                    symbolRes: $r('sys.symbol.slider_horizontal_2'),
                    onTap: () => {
                      this.localReturnToCaller = false;
                      this.navigateToPage(SettingsPage.General, 0);
                    }
                  })
                  Divider().color(this.palette().border).margin({ left: 54 })
                  SettingsDirectoryRow({
                    title: this.t('page_av'),
                    summary: `${this.settings.videoQuality} · ${this.codecShortLabel(this.settings.videoCodecPreference)} · ${this.encoderShortLabel(this.settings.videoEncoderMode)}`,
                    highlighted: this.isWideLayout && this.currentPage === SettingsPage.AudioVideo,
                    symbolRes: $r('sys.symbol.video_fill'),
                    onTap: () => {
                      this.localReturnToCaller = false;
                      this.navigateToPage(SettingsPage.AudioVideo, 0);
                    }
                  })
                  Divider().color(this.palette().border).margin({ left: 54 })
                  SettingsDirectoryRow({
                    title: this.t('page_share'),
                    summary: this.shareConfig.privacyMode ? this.t('share_privacy_title') : this.t('share_clarity_title'),
                    highlighted: this.isWideLayout && this.currentPage === SettingsPage.ShareProtection,
                    symbolRes: $r('sys.symbol.screen_share'),
                    onTap: () => {
                      this.localReturnToCaller = false;
                      this.navigateToPage(SettingsPage.ShareProtection, 0);
                    }
                  })
                  Divider().color(this.palette().border).margin({ left: 54 })
                  SettingsDirectoryRow({
                    title: this.t('page_security'),
                    summary: this.settings.e2eeEnabled ? 'E2EE On' : 'Standard',
                    highlighted: this.isWideLayout && this.currentPage === SettingsPage.SecurityPrivacy,
                    symbolRes: $r('sys.symbol.lock_shield_fill'),
                    onTap: () => {
                      this.localReturnToCaller = false;
                      this.navigateToPage(SettingsPage.SecurityPrivacy, 0);
                    }
                  })
                }
              }
            }
            .width('100%')
            .alignItems(HorizontalAlign.Start)
          }

          ListItem() {
            Column({ space: 6 }) {
              Text(this.t('section_ai_diag'))
                .fontSize(11.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().textMuted)
                .padding({ left: 4 })
              CohavoraCard({ cardPadding: 0, cardRadius: 18 }) {
                Column() {
                  SettingsDirectoryRow({
                    title: this.t('page_ai'),
                    summary: this.rootAiSummary(),
                    highlighted: this.isWideLayout && this.currentPage === SettingsPage.AiAssistant,
                    symbolRes: $r('sys.symbol.wand_and_stars'),
                    onTap: () => {
                      this.localReturnToCaller = false;
                      this.navigateToPage(SettingsPage.AiAssistant, 0, 'config');
                    }
                  })
                  Divider().color(this.palette().border).margin({ left: 54 })
                  SettingsDirectoryRow({
                    title: this.t('page_about'),
                    summary: `v${this.appVersion}`,
                    highlighted: this.isWideLayout && this.currentPage === SettingsPage.AboutDiagnostics,
                    symbolRes: $r('sys.symbol.info_circle_fill'),
                    onTap: () => {
                      this.localReturnToCaller = false;
                      this.navigateToPage(SettingsPage.AboutDiagnostics, 0);
                    }
                  })
                }
              }
            }
            .width('100%')
            .alignItems(HorizontalAlign.Start)
          }

          ListItem() {
            CohavoraOutlineButton({
              label: this.t('logout_btn'),
              danger: false,
              btnTag: 'cohavora_settings_logout_btn',
              onAction: () => {
                this.requestLogout();
              }
            })
          }
        }
        .width('100%')
        .layoutWeight(1)
        .padding({ left: 16, right: 16, top: 12 })
        .contentEndOffset(this.effectiveBottomInsetVp())
        .scrollBar(BarState.Off)
        .edgeEffect(EdgeEffect.Spring)
        .cachedCount(4)
      }
    }
    .width('100%')
    .height('100%')
  }

  @Builder
  private renderHotKeywordChip(label: string) {
    Text(label)
      .fontSize(12)
      .fontWeight(FontWeight.Medium)
      .fontColor(this.palette().accent)
      .padding({ left: 12, right: 12, top: 6, bottom: 6 })
      .borderRadius(999)
      .backgroundColor(this.palette().accentSoft)
      .margin({ right: 8, bottom: 8 })
      .onClick(() => {
        this.updateSearchResults(label);
      })
  }

  @Builder
  private renderSubPageTopBar() {
    Row({ space: 8 }) {
      if (!this.isWideLayout || (this.resolvedDetailPage() === SettingsPage.AiAssistant && this.isReturningToCaller())) {
        Row({ space: 4 }) {
          Text('‹')
            .fontSize(20)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().accent)
          Text(this.t('back_btn'))
            .fontSize(14)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().accent)
        }
        .id(CohavoraTestTags.SETTINGS_BACK_BTN)
        .padding({ left: 6, right: 10, top: 4, bottom: 4 })
        .borderRadius(999)
        .onClick(() => {
          this.handleBackAction();
        })
      }

      Text(SettingsSearchIndex.pageTitle(this.resolvedDetailPage(), this.appLangCode))
        .fontSize(17.5)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.palette().text)
        .layoutWeight(1)
        .maxLines(1)
        .textOverflow({ overflow: TextOverflow.Ellipsis })
    }
    .width('100%')
    .padding({
      left: !this.isWideLayout ? 10 : 16,
      right: 16,
      top: Math.max(12, this.topAvoidInsetVp + 8),
      bottom: 10
    })
    .linearGradient({
      angle: 180,
      colors: topBarGradientColors(this.palette(), this.effectMode, this.panelOpacityDelta)
    })
    .border({
      width: { bottom: isSimpleEffectMode(this.effectMode) ? 1 : 0 },
      color: this.palette().border
    })
    .alignItems(VerticalAlign.Center)
  }

  @Builder
  private renderAppearanceOptionCard(
    mode: AppearanceMode,
    title: string,
    accentHex: string,
    bgHex: string
  ) {
    Column({ space: 6 }) {
      Row({ space: 6 }) {
        Circle({ width: 14, height: 14 }).fill(accentHex)
        Circle({ width: 14, height: 14 })
          .fill(bgHex)
          .stroke('#808080')
          .strokeWidth(1)
      }
      Text(title)
        .fontSize(12)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.settings.appearanceMode === mode ? this.palette().accent : this.palette().text)
        .maxLines(1)
    }
    .layoutWeight(1)
    .padding({ top: 10, bottom: 10, left: 6, right: 6 })
    .borderRadius(14)
    .backgroundColor(
      this.settings.appearanceMode === mode ? this.palette().accentSoft : this.palette().surfaceAlt
    )
    .border({
      width: 1.5,
      color: this.settings.appearanceMode === mode ? this.palette().accent : this.palette().border
    })
    .onClick(() => {
      this.selectTheme(mode);
    })
  }

  @Builder
  private renderProfileSubPage() {
    Column({ space: 12 }) {
      CohavoraCard({ cardPadding: 16, cardRadius: 18 }) {
        Column({ space: 10 }) {
          Row({ space: 12 }) {
            AvatarCircle({
              displayName: this.displayName.length > 0 ? this.displayName : 'C',
              sizeVp: 54,
              highlighted: true
            })
            Column({ space: 3 }) {
              Text(this.displayName.length > 0 ? this.displayName : 'Cohavora')
                .fontSize(17)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
              if (this.accountEmail.length > 0) {
                Text(this.accountEmail)
                  .fontSize(12.5)
                  .fontColor(this.palette().textSub)
              }
            }
            .layoutWeight(1)
            .alignItems(HorizontalAlign.Start)
          }
          .width('100%')

          Divider().color(this.palette().border)

          Row() {
            Text(this.t('profile_user_id')).fontSize(12).fontColor(this.palette().textSub)
            Text(this.userId.length > 0 ? this.userId : '--').fontSize(12.5).fontColor(this.palette().text)
          }
          .width('100%')
          .justifyContent(FlexAlign.SpaceBetween)

          Row() {
            Text(this.t('profile_email')).fontSize(12).fontColor(this.palette().textSub)
            Text(this.accountEmail.length > 0 ? this.accountEmail : '--').fontSize(12.5).fontColor(this.palette().text)
          }
          .width('100%')
          .justifyContent(FlexAlign.SpaceBetween)
        }
      }

      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 8 }) {
          Text(this.t('profile_edit_section'))
            .fontSize(13.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .width('100%')

          TextInput({ text: this.profileEditNickname, placeholder: this.t('profile_nickname_label') })
            .width('100%')
            .height(40)
            .borderRadius(12)
            .backgroundColor(this.palette().surfaceAlt)
            .fontColor(this.palette().text)
            .onChange((val: string) => {
              this.profileEditNickname = val;
            })

          TextInput({ text: this.profileEditEmail, placeholder: this.t('profile_email') })
            .width('100%')
            .height(40)
            .borderRadius(12)
            .backgroundColor(this.palette().surfaceAlt)
            .fontColor(this.palette().text)
            .onChange((val: string) => {
              this.profileEditEmail = val;
            })

          TextInput({ text: this.profileEditPhone, placeholder: this.t('profile_phone_label') })
            .width('100%')
            .height(40)
            .borderRadius(12)
            .backgroundColor(this.palette().surfaceAlt)
            .fontColor(this.palette().text)
            .onChange((val: string) => {
              this.profileEditPhone = val;
            })

          TextInput({ text: this.profileEditSig, placeholder: this.t('profile_sig_label') })
            .width('100%')
            .height(40)
            .borderRadius(12)
            .backgroundColor(this.palette().surfaceAlt)
            .fontColor(this.palette().text)
            .onChange((val: string) => {
              this.profileEditSig = val;
            })

          CohavoraPrimaryButton({
            label: this.t('profile_save_btn'),
            loading: this.profileSaving,
            onAction: () => {
              this.profileSaving = true;
              this.callbacks
                .onUpdateProfile(
                  this.profileEditNickname.trim(),
                  this.profileEditEmail.trim(),
                  this.profileEditPhone.trim(),
                  this.profileEditSig.trim()
                )
                .then((ok: boolean) => {
                  this.profileSaving = false;
                  this.statusToast = this.t(ok ? 'profile_saved_toast' : 'profile_save_failed_toast');
                })
                .catch(() => {
                  this.profileSaving = false;
                  this.statusToast = this.t('profile_save_failed_toast');
                });
            }
          })
        }
      }

      CohavoraCard({ cardPadding: 16, cardRadius: 18 }) {
        Column({ space: 10 }) {
          Text(this.t('profile_pwd_section'))
            .fontSize(13.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .width('100%')

          if (this.canChangePassword) {
            TextInput({
              text: this.pwdCurrent,
              placeholder: this.t('profile_pwd_current')
            })
              .id(CohavoraTestTags.SETTINGS_PASSWORD_CURRENT_INPUT)
              .width('100%')
              .height(40)
              .type(InputType.Password)
              .showPasswordIcon(true)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.pwdCurrent = val;
                this.pwdErrorText = '';
              })

            TextInput({
              text: this.pwdNext,
              placeholder: this.t('profile_pwd_new')
            })
              .id(CohavoraTestTags.SETTINGS_PASSWORD_NEW_INPUT)
              .width('100%')
              .height(40)
              .type(InputType.Password)
              .showPasswordIcon(true)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.pwdNext = val;
                this.pwdErrorText = '';
              })

            TextInput({
              text: this.pwdConfirm,
              placeholder: this.t('profile_pwd_confirm')
            })
              .id(CohavoraTestTags.SETTINGS_PASSWORD_CONFIRM_INPUT)
              .width('100%')
              .height(40)
              .type(InputType.Password)
              .showPasswordIcon(true)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.pwdConfirm = val;
                this.pwdErrorText = '';
              })

            if (this.pwdErrorText.length > 0) {
              Text(this.pwdErrorText)
                .fontSize(12)
                .fontColor(this.palette().danger)
                .width('100%')
            }

            CohavoraPrimaryButton({
              label: this.pwdSaving ? this.t('profile_pwd_saving') : this.t('profile_pwd_submit'),
              btnTag: CohavoraTestTags.SETTINGS_PASSWORD_SUBMIT_BTN,
              loading: this.pwdSaving,
              enabledState: !this.pwdSaving && this.canChangePassword,
              onAction: () => {
                const status: number = BusinessNativeBridge.accountValidatePasswordUpdate(
                  this.pwdCurrent,
                  this.pwdNext,
                  this.pwdConfirm
                );
                if (status === BusinessNativeBridge.PASSWORD_UPDATE_CURRENT_REQUIRED) {
                  this.pwdErrorText = this.t('profile_pwd_err_current');
                  return;
                }
                if (status === BusinessNativeBridge.PASSWORD_UPDATE_NEW_LENGTH) {
                  this.pwdErrorText = this.t('profile_pwd_err_length');
                  return;
                }
                if (status === BusinessNativeBridge.PASSWORD_UPDATE_CONFIRM_MISMATCH) {
                  this.pwdErrorText = this.t('profile_pwd_err_mismatch');
                  return;
                }
                if (status === BusinessNativeBridge.PASSWORD_UPDATE_SAME_AS_CURRENT) {
                  this.pwdErrorText = this.t('profile_pwd_err_same');
                  return;
                }
                const cur: string = this.pwdCurrent;
                const next: string = this.pwdNext;
                const handler = this.callbacks.onUpdatePassword;
                if (handler === undefined) {
                  this.pwdErrorText = this.t('profile_pwd_failed');
                  return;
                }
                this.pwdSaving = true;
                this.pwdErrorText = '';
                handler(cur, next)
                  .then((err: string) => {
                    this.pwdSaving = false;
                    if (err.length === 0) {
                      this.pwdCurrent = '';
                      this.pwdNext = '';
                      this.pwdConfirm = '';
                      this.pwdErrorText = '';
                      this.showToastMsg(this.t('profile_pwd_success'));
                    } else {
                      this.pwdErrorText = err;
                    }
                  })
                  .catch(() => {
                    this.pwdSaving = false;
                    this.pwdErrorText = this.t('profile_pwd_failed');
                  });
              }
            })
          } else {
            Text(this.t('profile_pwd_guest_disabled'))
              .fontSize(12)
              .fontColor(this.palette().textSub)
              .width('100%')
          }
        }
        .id(CohavoraTestTags.SETTINGS_PROFILE_PASSWORD_CARD)
        .width('100%')
        .alignItems(HorizontalAlign.Start)
      }

      CohavoraOutlineButton({
        label: this.t('profile_minutes_btn'),
        onAction: () => {
          this.callbacks.onOpenAiMinutesHistory();
        }
      })

      CohavoraPrimaryButton({
        label: this.t('logout_btn'),
        danger: true,
        onAction: () => {
          this.requestLogout();
        }
      })
    }
    .width('100%')
  }

  private isWorkspaceRestartPending(): boolean {
    return BusinessNativeBridge.workspaceModeNeedsRestart(
      workspaceModeToNativeCode(this.activeWorkspaceMode),
      workspaceModeToNativeCode(this.settings.workspaceMode)
    );
  }

  private workspaceModeShortLabel(mode: WorkspaceMode): string {
    return mode === WorkspaceMode.CHANNEL
      ? this.t('settings_ws_mode_channel_title')
      : this.t('settings_ws_mode_meeting_title');
  }

  private selectWorkspaceMode(nextMode: WorkspaceMode): void {
    this.patchSettings((d: UserSettings) => {
      d.workspaceMode = nextMode;
    });
  }

  @Builder
  private renderWorkspaceRestartBanner() {
    CohavoraCard({ cardPadding: 14, cardRadius: 16 }) {
      Column({ space: 10 }) {
        Row({ space: 8 }) {
          SymbolGlyph($r('sys.symbol.arrow_clockwise'))
            .fontSize(17)
            .fontColor([this.palette().warning])
            .accessibilityLevel('no')
          Text(
            SettingsStrings.fmt(
              'settings_ws_restart_banner_title',
              this.appLangCode,
              this.workspaceModeShortLabel(this.settings.workspaceMode)
            )
          )
            .fontSize(13.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .layoutWeight(1)
          StatusBadgePill({
            text: this.t('settings_ws_mode_pending_badge'),
            tone: StatusBadgeTone.WARNING
          })
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        Text(this.t('settings_ws_restart_banner_body'))
          .fontSize(12)
          .lineHeight(17)
          .fontColor(this.palette().textSub)
          .width('100%')

        if (this.restartErrorText.length > 0) {
          Text(this.restartErrorText)
            .fontSize(11.5)
            .fontColor(this.palette().danger)
            .width('100%')
        }

        CohavoraPrimaryButton({
          label: this.t('settings_ws_restart_now_btn'),
          btnTag: 'cohavora_settings_workspace_restart_now_btn',
          loading: this.restartingBusy,
          enabledState: !this.restartingBusy,
          onAction: () => {
            if (this.callbacks.onRestartAppNow !== undefined) {
              this.callbacks.onRestartAppNow();
            }
          }
        })
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)
    }
  }

  @Builder
  private renderWorkspaceModeOptionCard(
    mode: WorkspaceMode,
    title: string,
    subtitle: string,
    symbolRes: Resource,
    cardTag: string
  ) {
    Column({ space: 8 }) {
      Row({ space: 10 }) {
        Stack({ alignContent: Alignment.Center }) {
          SymbolGlyph(symbolRes)
            .fontSize(18)
            .fontColor([
              this.settings.workspaceMode === mode ? this.palette().accent : this.palette().textSub
            ])
            .accessibilityLevel('no')
        }
        .width(34)
        .height(34)
        .borderRadius(10)
        .backgroundColor(
          this.settings.workspaceMode === mode ? this.palette().accentSoft : this.palette().surface
        )

        Column({ space: 3 }) {
          Row({ space: 6 }) {
            Text(title)
              .fontSize(14)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.settings.workspaceMode === mode ? this.palette().accent : this.palette().text)
              .layoutWeight(1)
            if (this.activeWorkspaceMode === mode) {
              StatusBadgePill({
                text: this.t('settings_ws_mode_active_badge'),
                tone: StatusBadgeTone.SUCCESS
              })
            } else if (this.settings.workspaceMode === mode) {
              StatusBadgePill({
                text: this.t('settings_ws_mode_pending_badge'),
                tone: StatusBadgeTone.WARNING
              })
            }
          }
          .width('100%')
          .alignItems(VerticalAlign.Center)

          Text(subtitle)
            .fontSize(11.5)
            .lineHeight(16)
            .fontColor(this.palette().textSub)
            .width('100%')
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)
    }
    .id(cardTag)
    .width('100%')
    .padding(12)
    .borderRadius(14)
    .backgroundColor(
      this.settings.workspaceMode === mode ? this.palette().accentSoft : this.palette().surfaceAlt
    )
    .border({
      width: 1.5,
      color: this.settings.workspaceMode === mode ? this.palette().accent : this.palette().border
    })
    .accessibilityText(title)
    .onClick(() => {
      this.selectWorkspaceMode(mode);
    })
  }

  @Builder
  private renderGeneralSubPage() {
    Column({ space: 14 }) {
      Column({ space: 6 }) {
        Text(this.t('settings_ws_mode_section'))
          .fontSize(12)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().textSub)
        CohavoraCard({ cardPadding: 12, cardRadius: 18 }) {
          Column({ space: 10 }) {
            Text(this.t('settings_ws_mode_desc'))
              .fontSize(11.5)
              .lineHeight(16)
              .fontColor(this.palette().textSub)
              .width('100%')

            this.renderWorkspaceModeOptionCard(
              WorkspaceMode.MEETING,
              this.t('settings_ws_mode_meeting_title'),
              this.t('settings_ws_mode_meeting_sub'),
              $r('sys.symbol.video_fill'),
              'cohavora_settings_ws_mode_meeting_card'
            )

            this.renderWorkspaceModeOptionCard(
              WorkspaceMode.CHANNEL,
              this.t('settings_ws_mode_channel_title'),
              this.t('settings_ws_mode_channel_sub'),
              $r('sys.symbol.speaker_wave_3_fill'),
              'cohavora_settings_ws_mode_channel_card'
            )
          }
          .width('100%')
        }
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)

      if (this.isWorkspaceRestartPending()) {
        this.renderWorkspaceRestartBanner()
      }

      Column({ space: 6 }) {
        Text(this.t('appearance_section'))
          .fontSize(12)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().textSub)
        CohavoraCard({ cardPadding: 12, cardRadius: 18 }) {
          Column({ space: 8 }) {
            Row({ space: 8 }) {
              this.renderAppearanceOptionCard(
                AppearanceMode.SYSTEM,
                this.t('appearance_system'),
                '#FFF5F7FA',
                '#FF0D1117'
              )
              this.renderAppearanceOptionCard(
                AppearanceMode.OBSIDIAN,
                this.t('appearance_obsidian'),
                '#FF58B4FF',
                '#FF0D1117'
              )
            }
            .width('100%')

            Row({ space: 8 }) {
              this.renderAppearanceOptionCard(
                AppearanceMode.TEAL,
                this.t('appearance_teal'),
                '#FF0D7A67',
                '#FFEFF6F3'
              )
              this.renderAppearanceOptionCard(
                AppearanceMode.BUSINESS_LIGHT,
                this.t('appearance_light'),
                '#FF0969DA',
                '#FFF5F7FA'
              )
            }
            .width('100%')
          }
          .width('100%')
        }
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)

      Column({ space: 6 }) {
        Text(this.t('fx_title'))
          .fontSize(12)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().textSub)
        CohavoraCard({ cardPadding: 12, cardRadius: 18 }) {
          Column({ space: 10 }) {
            SettingsComboBox({
              themeMode: this.themeMode,
              selectedTitle: this.t('fx_' + CohavoraTheme.normalizeVisualEffectMode(this.settings.visualEffectMode)),
              selectedSubtitle: '',
              items: this.settingsChoiceItems(
                CohavoraTheme.VISUAL_EFFECT_MODES,
                this.buildVisualEffectTitles(),
                CohavoraTheme.normalizeVisualEffectMode(this.settings.visualEffectMode)
              ),
              triggerTag: 'cohavora_settings_visual_effect',
              onChoose: (id: string) => {
                this.selectVisualEffectMode(id);
              }
            })

            Text(
              this.customThemeName.length > 0
                ? `${this.t('fx_custom_loaded_prefix')}${this.customThemeName}`
                : this.t('fx_custom_sub_empty')
            )
              .fontSize(11.5)
              .fontColor(this.customThemeName.length > 0 ? this.palette().textSub : this.palette().textMuted)
              .width('100%')

            if (this.customThemeErrorText.length > 0) {
              Text(this.customThemeErrorText)
                .fontSize(11.5)
                .fontColor(this.palette().danger)
                .width('100%')
            }

            Flex({ wrap: FlexWrap.Wrap, justifyContent: FlexAlign.Start }) {
              Button(this.t('fx_custom_import_zip'))
                .id('cohavora_settings_fx_import_zip_btn')
                .height(34)
                .fontSize(12)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().onAccent)
                .backgroundColor(this.palette().accent)
                .borderRadius(10)
                .padding({ left: 12, right: 12 })
                .margin({ right: 8, top: 4 })
                .enabled(!this.customThemeBusy)
                .onClick(() => {
                  this.pickAndImportCustomThemeZip();
                })

              Button(this.t('fx_custom_import_code'))
                .id('cohavora_settings_fx_import_code_btn')
                .height(34)
                .fontSize(12)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().text)
                .backgroundColor(this.palette().surfaceAlt)
                .borderRadius(10)
                .padding({ left: 12, right: 12 })
                .margin({ right: 8, top: 4 })
                .onClick(() => {
                  this.customThemeErrorText = '';
                  this.openAiSheet('custom_theme_share');
                })

              if (this.customThemeName.length > 0 || this.settings.visualEffectMode === 'custom') {
                Button(this.t('fx_custom_clear'))
                  .id('cohavora_settings_fx_clear_btn')
                  .height(34)
                  .fontSize(12)
                  .fontWeight(FontWeight.Medium)
                  .fontColor(this.palette().danger)
                  .backgroundColor(this.palette().dangerSoft)
                  .borderRadius(10)
                  .padding({ left: 12, right: 12 })
                  .margin({ top: 4 })
                  .onClick(() => {
                    this.clearCustomThemePackage();
                  })
              }
            }
            .width('100%')

            Divider().color(this.palette().border)

            Column({ space: 4 }) {
              Row() {
                Text(this.t('fx_panel_opacity_label'))
                  .fontSize(13.5)
                  .fontWeight(FontWeight.Medium)
                  .fontColor(isSimpleEffectMode(this.effectMode) ? this.palette().textMuted : this.palette().text)
                  .layoutWeight(1)
                Text(`${panelOpacityPercentFromDelta(this.panelOpacityDelta)}%`)
                  .fontSize(12.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(isSimpleEffectMode(this.effectMode) ? this.palette().textMuted : this.palette().accent)
              }
              .width('100%')
              .alignItems(VerticalAlign.Center)

              Slider({
                value: panelOpacityPercentFromDelta(this.panelOpacityDelta),
                min: MIN_PANEL_OPACITY_PERCENT,
                max: MAX_PANEL_OPACITY_PERCENT,
                step: 1,
                style: SliderStyle.OutSet
              })
                .id('cohavora_settings_panel_opacity_slider')
                .width('100%')
                .enabled(!isSimpleEffectMode(this.effectMode))
                .selectedColor(isSimpleEffectMode(this.effectMode) ? this.palette().textMuted : this.palette().accent)
                .trackColor(this.palette().surfaceAlt)
                .blockColor(isSimpleEffectMode(this.effectMode) ? this.palette().textMuted : this.palette().accent)
                .accessibilityText(this.t('fx_panel_opacity_label'))
                .onChange((val: number, mode: SliderChangeMode) => {
                  if (!isSimpleEffectMode(this.effectMode)) {
                    this.handlePanelOpacitySliderChange(val, mode);
                  }
                })

              if (isSimpleEffectMode(this.effectMode)) {
                Text(this.t('fx_panel_opacity_simple_hint'))
                  .fontSize(11.5)
                  .fontColor(this.palette().textMuted)
                  .lineHeight(16)
                  .width('100%')
              }
            }
            .width('100%')
            .alignItems(HorizontalAlign.Start)

            Divider().color(this.palette().border)

            CohavoraSwitchRow({
              title: this.t('fx_idle_power_save_title'),
              subtitle: this.t('fx_idle_power_save_sub'),
              isOn: this.settings.backgroundIdlePowerSave,
              switchTag: 'cohavora_settings_fx_idle_power_save_switch',
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.backgroundIdlePowerSave = v;
                });
              }
            })
          }
          .width('100%')
        }
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)

      Column({ space: 6 }) {
        Text(this.t('language_section'))
          .fontSize(12)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().textSub)
        CohavoraCard({ cardPadding: 12, cardRadius: 18, cardTag: CohavoraTestTags.SETTINGS_LANGUAGE_CARD }) {
          SettingsComboBox({
            themeMode: this.themeMode,
            selectedTitle: this.languageLabel(this.settings.appLanguage),
            selectedSubtitle: this.languageSubtitle(this.settings.appLanguage),
            items: this.buildLanguageChoiceItems(),
            triggerTag: 'cohavora_settings_language_combo',
            onChoose: (id: string) => {
              this.selectLanguage(this.parseLanguageChoiceId(id));
            }
          })
        }
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)

      Column({ space: 6 }) {
        Text(this.t('join_defaults_section'))
          .fontSize(12)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().textSub)
        CohavoraCard({ cardPadding: 12, cardRadius: 18 }) {
          Column({ space: 4 }) {
            CohavoraSwitchRow({
              title: this.t('auto_mic_title'),
              subtitle: this.t('auto_mic_sub'),
              isOn: this.settings.defaultMicOn,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.defaultMicOn = v;
                });
              }
            })
            Divider().color(this.palette().border)
            CohavoraSwitchRow({
              title: this.t('auto_cam_title'),
              subtitle: this.t('auto_cam_sub'),
              isOn: this.settings.defaultCameraOn,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.defaultCameraOn = v;
                });
              }
            })
            Divider().color(this.palette().border)
            CohavoraSwitchRow({
              title: this.t('auto_speaker_title'),
              subtitle: this.t('auto_speaker_sub'),
              isOn: this.settings.speakerDefaultOn,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.speakerDefaultOn = v;
                });
                if (this.meetingEngine !== undefined) {
                  this.meetingEngine.getAudioRouteController().setPreferredSpeakerDefault(v);
                }
                if (this.fallbackRouteController !== null) {
                  this.fallbackRouteController.setPreferredSpeakerDefault(v);
                }
              }
            })
            Divider().color(this.palette().border)
            CohavoraSwitchRow({
              title: this.t('network_hud_title'),
              subtitle: this.t('network_hud_sub'),
              isOn: this.settings.showNetworkHud,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.showNetworkHud = v;
                });
              }
            })
            Divider().color(this.palette().border)
            CohavoraSwitchRow({
              title: this.t('keep_screen_on_title'),
              subtitle: this.t('keep_screen_on_sub'),
              isOn: this.settings.keepScreenOnInMeeting,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.keepScreenOnInMeeting = v;
                });
              }
            })
          }
        }
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)
    }
    .width('100%')
  }

  private settingsChoiceItems(ids: Array<string>, titles: Array<string>,
    selected: string): Array<SettingsChoiceOptionItem> {
    return ids.map((id: string, index: number): SettingsChoiceOptionItem => ({
      id: id,
      title: titles[index],
      subtitle: '',
      selected: id === selected,
      badgeText: '',
      badgeTone: StatusBadgeTone.NEUTRAL
    }));
  }

  private aiVoiceInputModeChoices(): Array<SettingsChoiceOptionItem> {
    const ids: Array<string> = [AiVoiceInputMode.AUTO, AiVoiceInputMode.SYSTEM, AiVoiceInputMode.CLOUD];
    const keys: Array<string> = ['ai_settings_voice_mode_auto', 'ai_settings_voice_mode_system', 'ai_settings_voice_mode_cloud'];
    return this.settingsChoiceItems(ids, keys.map((key: string): string => this.t(key)), this.settings.aiVoiceInputMode);
  }

  private asrEngineModeChoices(): Array<SettingsChoiceOptionItem> {
    const ids: Array<string> = ['offline_auto', 'core_speech', 'whisper'];
    const keys: Array<string> = ['ai_asr_offline', 'ai_asr_system', 'ai_asr_whisper'];
    return this.settingsChoiceItems(ids, keys.map((key: string): string => this.t(key)), this.settings.asrEngineMode);
  }

  private captionDisplayModeChoices(): Array<SettingsChoiceOptionItem> {
    const ids: Array<string> = [AiCaptionDisplayMode.BILINGUAL,
      AiCaptionDisplayMode.TRANSLATED_ONLY, AiCaptionDisplayMode.ORIGINAL_ONLY];
    const keys: Array<string> = ['ai_caption_bilingual', 'ai_caption_translated', 'ai_caption_original'];
    return this.settingsChoiceItems(ids, keys.map((key: string): string => this.t(key)), this.settings.captionDisplayMode);
  }

  private settingsChoiceTitle(items: Array<SettingsChoiceOptionItem>): string {
    return items.find((item: SettingsChoiceOptionItem): boolean => item.selected)?.title ?? items[0]?.title ?? '';
  }

  @Builder
  private renderAudioVideoSubPage() {
    Column({ space: 12 }) {
      Row({ space: 6 }) {
        Button(this.t('av_tab_video'))
          .layoutWeight(1)
          .height(34)
          .borderRadius(999)
          .fontSize(12.5)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.avSubTabIndex === 0 ? this.palette().onAccent : this.palette().textSub)
          .backgroundColor(this.avSubTabIndex === 0 ? this.palette().accent : this.palette().surfaceAlt)
          .onClick(() => {
            this.avSubTabIndex = 0;
          })
        Button(this.t('av_tab_audio'))
          .layoutWeight(1)
          .height(34)
          .borderRadius(999)
          .fontSize(12.5)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.avSubTabIndex === 1 ? this.palette().onAccent : this.palette().textSub)
          .backgroundColor(this.avSubTabIndex === 1 ? this.palette().accent : this.palette().surfaceAlt)
          .onClick(() => {
            this.avSubTabIndex = 1;
            this.refreshAudioRoutes();
          })
      }
      .width('100%')

      if (this.avSubTabIndex === 0) {
        CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
          Column({ space: 10 }) {
            Stack({ alignContent: Alignment.Center }) {
              if (
                this.meetingEngine !== undefined &&
                this.meetingEngine.getRoomHandle() > 0 &&
                this.meetingEngine.getState().cameraEnabled
              ) {
                NativeVideoXComponent({
                  roomHandle: this.meetingEngine.getRoomHandle(),
                  participantIdentity: this.meetingEngine.getState().localIdentity,
                  trackSid: this.activeMeetingLocalVideoTrackSid(),
                  trackSource: KernelTrackSource.CAMERA,
                  isLocalCamera: true,
                  surfaceComponentId: 'cohavora_settings_native_preview',
                  mirrorHorizontal: this.settings.mirrorLocalCamera && this.meetingEngine.getState().frontCamera,
                  isSecure: this.settings.e2eeEnabled,
                  placeholderColor: this.palette().stageBg
                })
              } else if (this.camPreviewActive && this.previewUsingNativeEffectPipeline) {
                NativeVideoXComponent({
                  roomHandle: 0,
                  participantIdentity: '',
                  trackSid: '',
                  trackSource: KernelTrackSource.CAMERA,
                  isLocalCamera: true,
                  surfaceComponentId: 'cohavora_settings_effect_preview',
                  mirrorHorizontal: this.settings.mirrorLocalCamera && this.previewFrontCamera,
                  isSecure: this.settings.e2eeEnabled,
                  placeholderColor: this.palette().stageBg
                })
              } else if (this.camPreviewActive) {
                XComponent({
                  type: XComponentType.SURFACE,
                  controller: this.localPreviewController
                })
                  .width('100%')
                  .height('100%')
                  .enableSecure(this.settings.e2eeEnabled)
                  .scale({ x: this.settings.mirrorLocalCamera ? -1 : 1, y: 1 })
              } else {
                AvatarCircle({
                  displayName: this.displayName.length > 0 ? this.displayName : 'C',
                  sizeVp: 54
                })
              }
            }
            .id('cohavora_settings_camera_preview')
            .width('100%')
            .height(170)
            .borderRadius(14)
            .backgroundColor(this.palette().stageBg)
            .clip(true)

            Column({ space: 2 }) {
              Text(this.t('camera_preview_title'))
                .fontSize(14)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
              Text(
                this.meetingEngine !== undefined && this.meetingEngine.getRoomHandle() > 0
                  ? this.t('camera_preview_in_meeting')
                  : (this.hasPhysicalCamera
                    ? this.t('camera_preview_hw_ok')
                    : this.t('camera_preview_hw_missing'))
              )
                .fontSize(11.5)
                .fontColor(this.palette().textSub)
            }
            .width('100%')
            .alignItems(HorizontalAlign.Start)

            Row({ space: 8 }) {
              Button(this.t('camera_flip_preview_btn'))
                .height(34)
                .borderRadius(999)
                .fontSize(12)
                .fontColor(this.palette().accent)
                .backgroundColor(this.palette().accentSoft)
                .onClick(() => {
                  this.flipPreviewCamera();
                })

              if (this.callbacks.onOpenVideoEffects !== undefined) {
                Button(this.t('camera_beauty_btn'))
                  .height(34)
                  .borderRadius(999)
                  .fontSize(12)
                  .fontWeight(
                    (this.fxVideoSummary.beautyActive ||
                     this.fxVideoSummary.reshapeActive ||
                     this.fxVideoSummary.virtualBgMode !== 'off')
                      ? FontWeight.Bold
                      : FontWeight.Medium
                  )
                  .fontColor(
                    (this.fxVideoSummary.beautyActive ||
                     this.fxVideoSummary.reshapeActive ||
                     this.fxVideoSummary.virtualBgMode !== 'off')
                      ? this.palette().onAccent
                      : this.palette().accent
                  )
                  .backgroundColor(
                    (this.fxVideoSummary.beautyActive ||
                     this.fxVideoSummary.reshapeActive ||
                     this.fxVideoSummary.virtualBgMode !== 'off')
                      ? this.palette().accent
                      : this.palette().accentSoft
                  )
                  .onClick(() => {
                    this.callbacks.onOpenVideoEffects?.();
                  })
              }

              Button(this.camPreviewActive ? this.t('camera_preview_stop') : this.t('camera_preview_start'))
                .layoutWeight(1)
                .height(34)
                .borderRadius(999)
                .fontSize(12)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().onAccent)
                .backgroundColor(this.palette().accent)
                .onClick(() => {
                  this.toggleLocalCameraPreview();
                })
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)

            Divider().color(this.palette().border)

            CohavoraSwitchRow({
              title: this.t('prefer_front_cam_title'),
              subtitle: this.t('prefer_front_cam_sub'),
              isOn: this.settings.preferFrontCamera,
              onToggle: (v: boolean) => {
                this.previewFrontCamera = v;
                this.patchSettings((d: UserSettings) => {
                  d.preferFrontCamera = v;
                });
              }
            })

            Divider().color(this.palette().border)

            CohavoraSwitchRow({
              title: this.t('camera_mirror_title'),
              subtitle: this.t('camera_mirror_sub'),
              isOn: this.settings.mirrorLocalCamera,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.mirrorLocalCamera = v;
                });
              }
            })

            if (this.activeWorkspaceMode === WorkspaceMode.CHANNEL) {
              Divider().color(this.palette().border)

              CohavoraSwitchRow({
                title: this.t('channel_show_camera_btn_title'),
                subtitle: this.t('channel_show_camera_btn_sub'),
                isOn: this.settings.showChannelCameraButton,
                onToggle: (v: boolean) => {
                  this.patchSettings((d: UserSettings) => {
                    d.showChannelCameraButton = v;
                  });
                }
              })
            }
          }
        }

        CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
          Column({ space: 8 }) {
            Text(this.t('video_quality_section'))
              .fontSize(13)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .width('100%')

            SettingsComboBox({
              themeMode: this.themeMode,
              selectedTitle: this.settings.videoQuality,
              items: this.settingsChoiceItems(
                [VideoQualityPreset.LOW_360P, VideoQualityPreset.MEDIUM_540P,
                  VideoQualityPreset.HD_720P, VideoQualityPreset.FULL_HD_1080P],
                ['360p', '540p', '720p', '1080p'], this.settings.videoQuality),
              onChoose: (id: string) => {
                this.patchSettings((d: UserSettings) => { d.videoQuality = id as VideoQualityPreset; });
              }
            })

            Text(
              `${dimensionsForPreset(this.settings.videoQuality).width}×${dimensionsForPreset(this.settings.videoQuality).height} @ ${dimensionsForPreset(this.settings.videoQuality).fps}fps`
            )
              .fontSize(11.5)
              .fontColor(this.palette().textMuted)
              .width('100%')
          }
        }

        CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
          Column({ space: 8 }) {
            Row({ space: 8 }) {
              Text(this.t('video_encoder_section'))
                .fontSize(13)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .layoutWeight(1)
              if (this.encoderCaps !== null) {
                StatusBadgePill({
                  text: this.encoderCaps.avcodecOhosAvailable
                    ? this.t('enc_badge_hw_ready')
                    : this.t('enc_badge_sw_only'),
                  tone: this.encoderCaps.avcodecOhosAvailable ? StatusBadgeTone.SUCCESS : StatusBadgeTone.ACCENT
                })
              }
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)

            if (this.encoderCaps !== null) {
              Text(this.encoderCaps.encoderSummary)
                .fontSize(11)
                .fontColor(this.palette().textSub)
                .width('100%')
              Text(this.encoderCaps.decoderSummary)
                .fontSize(11)
                .fontColor(this.palette().textMuted)
                .width('100%')
            }

            SettingsComboBox({
              themeMode: this.themeMode,
              selectedTitle: this.encoderModeTitle(this.settings.videoEncoderMode),
              selectedSubtitle: '',
              items: this.buildEncoderModeChoiceItems(),
              triggerTag: 'cohavora_settings_encoder_combo',
              onChoose: (id: string) => {
                this.selectEncoderMode(this.parseEncoderModeChoiceId(id));
              }
            })

            if (
              this.encoderCaps !== null &&
              !this.encoderCaps.avcodecOhosAvailable &&
              this.settings.videoEncoderMode === VideoEncoderMode.HARDWARE_FIRST
            ) {
              Text(this.t('enc_hw_missing_hint'))
                .fontSize(11)
                .fontColor(this.palette().warning)
                .width('100%')
            }
          }
        }

        CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
          Column({ space: 8 }) {
            Row({ space: 8 }) {
              Text(this.t('video_codec_pref_section'))
                .fontSize(13)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .layoutWeight(1)
              StatusBadgePill({
                text: this.codecShortLabel(this.settings.videoCodecPreference),
                tone: StatusBadgeTone.ACCENT
              })
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)

            SettingsComboBox({
              themeMode: this.themeMode,
              selectedTitle: this.codecPrefTitle(this.settings.videoCodecPreference),
              selectedSubtitle: this.codecPrefDesc(this.settings.videoCodecPreference),
              items: this.buildCodecPrefChoiceItems(),
              triggerTag: 'cohavora_settings_codec_combo',
              onChoose: (id: string) => {
                this.selectCodecPreference(normalizeVideoCodecPreference(id));
              }
            })
          }
        }
      } else {
        CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
          Column({ space: 8 }) {
            Text(this.t('audio_route_section'))
              .fontSize(13)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .width('100%')

            SettingsComboBox({
              themeMode: this.themeMode,
              selectedTitle: this.selectedAudioRouteEndpoint()?.label ?? AppStrings.get('media_route_system_default'),
              selectedSubtitle: this.audioRouteDesc(
                this.selectedAudioRouteEndpoint()?.kind ?? AudioRouteKind.SYSTEM_DEFAULT
              ),
              items: this.buildAudioRouteChoiceItems(),
              triggerTag: 'cohavora_settings_audio_route_combo',
              onChoose: (id: string) => {
                this.selectAudioRouteById(id);
              }
            })
          }
        }

        CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
          Column({ space: 10 }) {
            Row() {
              Text(this.t('mic_test_title'))
                .fontSize(13.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
              Text(`${Math.round(this.micLevel * 100)}%`)
                .fontSize(12)
                .fontColor(this.palette().accent)
            }
            .width('100%')
            .justifyContent(FlexAlign.SpaceBetween)

            Row({ space: 10 }) {
              Progress({ value: Math.round(this.micLevel * 100), total: 100, type: ProgressType.Linear })
                .layoutWeight(1)
                .color(this.palette().accent2)
                .backgroundColor(this.palette().surfaceAlt)

              Button(this.micTesting ? this.t('mic_test_stop') : this.t('mic_test_start'))
                .height(32)
                .borderRadius(999)
                .fontSize(11.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().onAccent)
                .backgroundColor(this.palette().accent)
                .onClick(() => {
                  const ctx: common.Context | null = this.hostContext();
                  if (this.micTesting) {
                    this.micTesting = false;
                    this.micLevel = 0;
                    this.mediaTester.stopMicLevelTest().catch(() => {});
                  } else if (ctx !== null) {
                    this.micTestMessage = '';
                    this.micTesting = true;
                    this.mediaTester
                      .startMicLevelTest(
                        ctx,
                        (lvl: number) => {
                          this.micLevel = lvl;
                        },
                        (err: string) => {
                          this.micTesting = false;
                          this.micTestMessage = err;
                        }
                      )
                      .catch(() => {
                        this.micTesting = false;
                      });
                  }
                })
            }
            .width('100%')

            if (this.micTestMessage.length > 0) {
              Text(this.micTestMessage)
                .fontSize(11.5)
                .fontColor(this.palette().warning)
                .width('100%')
            }

            Divider().color(this.palette().border)

            Row() {
              Text(this.t('speaker_test_title'))
                .fontSize(13.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
              Button(this.speakerTesting ? this.t('speaker_test_stop') : this.t('speaker_test_start'))
                .height(32)
                .borderRadius(999)
                .fontSize(11.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().onAccent)
                .backgroundColor(this.palette().accent)
                .onClick(() => {
                  if (this.speakerTesting) {
                    this.speakerTesting = false;
                    this.mediaTester.stopSpeakerToneTest().catch(() => {});
                  } else {
                    this.speakerTestMessage = '';
                    this.speakerTesting = true;
                    this.mediaTester
                      .startSpeakerToneTest(
                        () => {
                          this.speakerTesting = false;
                        },
                        (err: string) => {
                          this.speakerTesting = false;
                          this.speakerTestMessage = err;
                        },
                        this.currentTestAudioRoute(),
                        this.settings.speakerDefaultOn
                      )
                      .catch(() => {
                        this.speakerTesting = false;
                      });
                  }
                })
            }
            .width('100%')
            .justifyContent(FlexAlign.SpaceBetween)

            if (this.speakerTestMessage.length > 0) {
              Text(this.speakerTestMessage)
                .fontSize(11.5)
                .fontColor(this.palette().warning)
                .width('100%')
            }

            Divider().color(this.palette().border)

            Row({ space: 8 }) {
              Column({ space: 2 }) {
                Text(this.t('loopback_test_title'))
                  .fontSize(13.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().text)
                if (this.loopbackStatusText.length > 0) {
                  Text(this.loopbackStatusText)
                    .fontSize(11.5)
                    .fontColor(this.palette().accent)
                }
              }
              .alignItems(HorizontalAlign.Start)
              .layoutWeight(1)

              Button(this.loopbackTesting ? this.t('loopback_stop_btn') : this.t('loopback_start_btn'))
                .height(32)
                .borderRadius(999)
                .fontSize(11.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().onAccent)
                .backgroundColor(this.palette().accent)
                .onClick(() => {
                  const ctx: common.Context | null = this.hostContext();
                  if (this.loopbackTesting) {
                    this.loopbackTesting = false;
                    this.loopbackLevel = 0;
                    this.loopbackStatusText = '';
                    this.mediaTester.stopMicLoopbackTest().catch(() => {});
                  } else if (ctx !== null) {
                    this.loopbackTesting = true;
                    this.loopbackStatusText = this.t('loopback_phase_recording');
                    this.mediaTester
                      .startMicLoopbackTest(
                        ctx,
                        (lvl: number) => {
                          this.loopbackLevel = lvl;
                        },
                        (phase: 'recording' | 'playing' | 'done') => {
                          if (phase === 'recording') {
                            this.loopbackStatusText = this.t('loopback_phase_recording');
                          } else if (phase === 'playing') {
                            this.loopbackStatusText = this.t('loopback_phase_playing');
                          } else {
                            this.loopbackTesting = false;
                            this.loopbackLevel = 0;
                            this.loopbackStatusText = this.t('loopback_phase_done');
                          }
                        },
                        (err: string) => {
                          this.loopbackTesting = false;
                          this.loopbackLevel = 0;
                          this.loopbackStatusText = err;
                        },
                        this.currentTestAudioRoute(),
                        this.settings.speakerDefaultOn
                      )
                      .catch(() => {
                        this.loopbackTesting = false;
                      });
                  }
                })
            }
            .width('100%')

            if (this.loopbackTesting) {
              Progress({ value: Math.round(this.loopbackLevel * 100), total: 100, type: ProgressType.Linear })
                .width('100%')
                .color(this.palette().accent)
                .backgroundColor(this.palette().surfaceAlt)
            }
          }
        }

        CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
          Column({ space: 4 }) {
            Text(this.t('dsp_section'))
              .fontSize(13)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .width('100%')
            CohavoraSwitchRow({
              title: this.t('dsp_ns'),
              isOn: this.settings.noiseSuppression,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.noiseSuppression = v;
                });
              }
            })
            Divider().color(this.palette().border)
            CohavoraSwitchRow({
              title: this.t('dsp_agc'),
              isOn: this.settings.autoGainControl,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.autoGainControl = v;
                });
              }
            })
            Divider().color(this.palette().border)
            CohavoraSwitchRow({
              title: this.t('dsp_aec'),
              isOn: this.settings.echoCancellation,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.echoCancellation = v;
                });
              }
            })
          }
        }

        CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
          MediaEffectsSettingsSection({
            themeMode: this.themeMode,
            audioDenoiseMode: this.fxDenoiseMode,
            audioSourceBound: this.fxAudioSourceBound,
            directive3a: this.fxDirective3a,
            audioDiagnostics: this.fxAudioDiagnostics,
            videoSummary: this.fxVideoSummary,
            pluginCatalog: this.fxPluginCatalog,
            lastImportedPackId: this.fxLastImportedPackId,
            e2eeBlockedPluginId: this.fxE2eeBlockedPluginId,
            statusMessage: this.fxStatusMessage,
            strings: SettingsStrings.mediaEffectsSettingsStrings(this.appLangCode),
            onSelectDenoiseMode: (mode: string) => {
              if (this.callbacks.onSelectDenoiseMode !== undefined) {
                this.callbacks.onSelectDenoiseMode(mode);
              } else if (this.meetingEngine !== undefined) {
                this.meetingEngine.ensureMediaEffectsRuntimeBound();
                this.meetingEngine.getMediaEffectsController().setAudioDenoiseMode(
                  this.resolveDenoiseEnum(mode)
                );
              }
            },
            onImportChvpack: (sandboxPath: string, requireE2eeSignature: boolean) => {
              if (this.callbacks.onImportChvpack !== undefined) {
                this.callbacks.onImportChvpack(sandboxPath, requireE2eeSignature);
              } else if (this.meetingEngine !== undefined) {
                this.meetingEngine.ensureMediaEffectsRuntimeBound();
                this.meetingEngine.getMediaEffectsController().importChvpack(
                  sandboxPath,
                  requireE2eeSignature
                );
              }
            },
            onRefreshCatalog: () => {
              if (this.callbacks.onRefreshMediaPluginCatalog !== undefined) {
                this.callbacks.onRefreshMediaPluginCatalog();
              } else if (this.meetingEngine !== undefined) {
                this.meetingEngine.ensureMediaEffectsRuntimeBound();
                this.meetingEngine.getMediaEffectsController().refreshCatalog();
              }
            },
            onSetPluginActive: (pluginId: string, active: boolean) => {
              if (this.callbacks.onSetMediaPluginActive !== undefined) {
                this.callbacks.onSetMediaPluginActive(pluginId, active);
              } else if (this.meetingEngine !== undefined) {
                this.meetingEngine.ensureMediaEffectsRuntimeBound();
                this.meetingEngine.getMediaEffectsController().setPluginActive(pluginId, active);
              }
            },
            onRefreshDiagnostics: () => {
              if (this.callbacks.onRefreshAudioDiagnostics !== undefined) {
                this.callbacks.onRefreshAudioDiagnostics();
              } else if (this.meetingEngine !== undefined) {
                this.meetingEngine.getMediaEffectsController().refreshAudioDiagnostics();
              }
            }
          })
        }

        CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
          Column({ space: 8 }) {
            Text(this.t('recorder_section'))
              .fontSize(13)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .width('100%')

            Row() {
              Text(this.recorderPhaseText())
                .fontSize(12.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().textSub)
              Text(this.recorderMetaText())
                .fontSize(12)
                .fontColor(this.palette().accent)
            }
            .width('100%')
            .justifyContent(FlexAlign.SpaceBetween)

            CohavoraOutlineButton({
              label: this.t('device_check_btn'),
              onAction: () => {
                try {
                  const rep: DeviceCheckReport = PrejoinDeviceChecks.runCheck(
                    true,
                    this.hasPhysicalCamera,
                    true,
                    true
                  );
                  this.deviceCheckText = rep.summary;
                } catch (_) {
                  this.deviceCheckText = 'Prejoin check unavailable without native kernel';
                }
              }
            })

            if (this.deviceCheckText.length > 0) {
              Text(this.deviceCheckText)
                .fontSize(11.5)
                .fontColor(this.palette().textSub)
                .width('100%')
            }
          }
        }
      }
    }
    .width('100%')
  }

  private recorderPhaseText(): string {
    if (this.meetingEngine === undefined) {
      return this.t('recorder_phase_idle');
    }
    const rec: RecordingStatus = this.meetingEngine.getState().recordingStatus;
    if (rec.phase === RecordingPhase.RECORDING) {
      return this.t('recorder_phase_recording');
    }
    if (rec.phase === RecordingPhase.PAUSED) {
      return this.t('recorder_phase_paused');
    }
    if (rec.phase === RecordingPhase.ERROR) {
      return rec.errorMessage.length > 0 ? rec.errorMessage : this.t('recorder_phase_error');
    }
    return this.t('recorder_phase_idle');
  }

  private recorderMetaText(): string {
    if (this.meetingEngine === undefined) {
      return '00:00';
    }
    const rec: RecordingStatus = this.meetingEngine.getState().recordingStatus;
    const kb: number = Math.round(rec.bytesWritten / 1024);
    return `${AppLocale.formatDurationMs(rec.durationMs)} · ${kb} KB`;
  }

  @Builder
  private renderShareProtectionSubPage() {
    Column({ space: 12 }) {
      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 6 }) {
          CohavoraSwitchRow({
            title: this.t('share_audio_title'),
            subtitle: this.t('share_audio_sub'),
            isOn: this.shareConfig.captureSystemAudio,
            onToggle: (v: boolean) => {
              this.patchShareConfig((d: SettingsShareProtectionConfig) => {
                d.captureSystemAudio = v;
              });
            }
          })
          Divider().color(this.palette().border)
          CohavoraSwitchRow({
            title: this.t('share_privacy_title'),
            subtitle: this.t('share_privacy_sub'),
            isOn: this.shareConfig.privacyMode,
            onToggle: (v: boolean) => {
              this.patchShareConfig((d: SettingsShareProtectionConfig) => {
                d.privacyMode = v;
              });
            }
          })
          Divider().color(this.palette().border)
          CohavoraSwitchRow({
            title: this.t('share_call_title'),
            subtitle: this.t('share_call_sub'),
            isOn: this.shareConfig.callProtection,
            onToggle: (v: boolean) => {
              this.patchShareConfig((d: SettingsShareProtectionConfig) => {
                d.callProtection = v;
              });
            }
          })
          Divider().color(this.palette().border)
          CohavoraSwitchRow({
            title: this.t('share_floating_title'),
            subtitle: this.t('share_floating_sub'),
            isOn: this.shareConfig.floatingBar,
            onToggle: (v: boolean) => {
              this.patchShareConfig((d: SettingsShareProtectionConfig) => {
                d.floatingBar = v;
              });
            }
          })
          Divider().color(this.palette().border)
          CohavoraSwitchRow({
            title: this.t('share_clarity_title'),
            subtitle: this.t('share_clarity_sub'),
            isOn: this.shareConfig.highClarity,
            onToggle: (v: boolean) => {
              this.patchShareConfig((d: SettingsShareProtectionConfig) => {
                d.highClarity = v;
              });
            }
          })
          Divider().color(this.palette().border)
          CohavoraSwitchRow({
            title: this.t('share_skip_title'),
            subtitle: this.t('share_skip_sub'),
            isOn: this.shareConfig.skipPromptNextTime,
            onToggle: (v: boolean) => {
              this.patchShareConfig((d: SettingsShareProtectionConfig) => {
                d.skipPromptNextTime = v;
              });
            }
          })
        }
      }
    }
    .width('100%')
  }

  @Builder
  private renderSecurityPrivacySubPage() {
    Column({ space: 12 }) {
      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 8 }) {
          CohavoraSwitchRow({
            title: this.t('sec_e2ee_title'),
            subtitle: this.t('sec_e2ee_sub'),
            isOn: this.settings.e2eeEnabled,
            onToggle: (v: boolean) => {
              this.patchSettings((d: UserSettings) => {
                d.e2eeEnabled = v;
              });
            }
          })
          Divider().color(this.palette().border)
          CohavoraSwitchRow({
            title: this.t('sec_trust_ca_title'),
            subtitle: this.t('sec_trust_ca_sub'),
            isOn: this.settings.trustUserCa,
            onToggle: (v: boolean) => {
              this.patchSettings((d: UserSettings) => {
                d.trustUserCa = v;
              });
            }
          })
          Divider().color(this.palette().border)
          Column({ space: 4 }) {
            Text(this.t('sec_preset_key_title'))
              .fontSize(13)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().text)
            Text(this.t('sec_preset_key_sub'))
              .fontSize(11)
              .fontColor(this.palette().textSub)
            TextInput({
              text: this.settings.presetE2eeKey,
              placeholder: this.t('sec_preset_key_placeholder')
            })
              .width('100%')
              .height(40)
              .type(InputType.Password)
              .showPasswordIcon(true)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.patchSettings((d: UserSettings) => {
                  d.presetE2eeKey = val.slice(0, 4096);
                });
              })
          }
          .width('100%')
          .alignItems(HorizontalAlign.Start)
          Divider().color(this.palette().border)
          Row() {
            Text(this.t('sec_backend_label'))
              .fontSize(13)
              .fontColor(this.palette().textSub)
            StatusBadgePill({
              text:
                this.kernelSummary !== null && this.kernelSummary.e2eeBackendAvailable
                  ? this.t('sec_ready')
                  : this.t('sec_unavailable'),
              tone:
                this.kernelSummary !== null && this.kernelSummary.e2eeBackendAvailable
                  ? StatusBadgeTone.SUCCESS
                  : StatusBadgeTone.WARNING
            })
          }
          .width('100%')
          .justifyContent(FlexAlign.SpaceBetween)
        }
      }

      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 8 }) {
          Row() {
            Text(this.t('sec_account_card_title'))
              .fontSize(13.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .layoutWeight(1)
            if (this.canChangePassword) {
              StatusBadgePill({
                text: this.biometricProtected ? this.t('sec_biometric_badge_on') : this.t('sec_biometric_badge_off'),
                tone: this.biometricProtected ? StatusBadgeTone.SUCCESS : StatusBadgeTone.NEUTRAL
              })
            }
          }
          .width('100%')

          Column() {
            CohavoraSwitchRow({
              title: this.t('sec_biometric_title'),
              subtitle: !this.canChangePassword
                ? this.t('sec_biometric_sub_guest')
                : (this.biometricAvailable ? this.t('sec_biometric_sub_ready') : this.t('sec_biometric_sub_unavail')),
              isOn: this.biometricProtected,
              switchTag: 'cohavora_settings_biometric_switch',
              onToggle: (v: boolean) => {
                if (this.biometricBusy) {
                  return;
                }
                if (!this.canChangePassword) {
                  this.showToastMsg(this.t('sec_biometric_sub_guest'));
                  return;
                }
                if (v && !this.biometricAvailable) {
                  this.showToastMsg(this.t('sec_biometric_sub_unavail'));
                  return;
                }
                this.callbacks.onToggleBiometric?.(v);
              }
            })
          }
          .width('100%')
          .padding(this.highlightedEntryId === 'security_biometric' ? 6 : 0)
          .borderRadius(12)
          .backgroundColor(this.highlightedEntryId === 'security_biometric' ? this.palette().accentSoft : 'transparent')

          Divider().color(this.palette().border)

          Text(this.canChangePassword ? this.t('sec_account_pwd_sub') : this.t('profile_pwd_guest_disabled'))
            .fontSize(12)
            .fontColor(this.palette().textSub)
            .width('100%')
          CohavoraOutlineButton({
            label: this.t('sec_account_pwd_btn'),
            btnTag: CohavoraTestTags.SETTINGS_SECURITY_PASSWORD_BTN,
            enabledState: this.canChangePassword,
            onAction: () => {
              this.navigateToPage(SettingsPage.Profile, 0, undefined, 'profile_change_password');
            }
          })
        }
        .width('100%')
        .alignItems(HorizontalAlign.Start)
      }

      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 8 }) {
          Text(this.t('sec_room_status_title'))
            .fontSize(13.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .width('100%')

          if (this.e2eeDiagStatus !== null) {
            Row() {
              Text('Epoch').fontSize(12).fontColor(this.palette().textSub)
              Text(this.e2eeDiagStatus.keyEpoch.toString()).fontSize(12.5).fontColor(this.palette().text)
            }
            .width('100%')
            .justifyContent(FlexAlign.SpaceBetween)

            Row() {
              Text('Fingerprint').fontSize(12).fontColor(this.palette().textSub)
              Text(this.e2eeDiagStatus.keyFingerprint.length > 0 ? this.e2eeDiagStatus.keyFingerprint : '--')
                .fontSize(12)
                .fontColor(this.palette().accent)
            }
            .width('100%')
            .justifyContent(FlexAlign.SpaceBetween)

            Row() {
              Text('Tracks Protected / Active').fontSize(12).fontColor(this.palette().textSub)
              Text(
                `${this.e2eeDiagStatus.protectedTrackCount} / ${this.e2eeDiagStatus.activeTrackCount}`
              )
                .fontSize(12)
                .fontColor(this.palette().text)
            }
            .width('100%')
            .justifyContent(FlexAlign.SpaceBetween)
          } else {
            Text(this.t('sec_no_room'))
              .fontSize(12)
              .fontColor(this.palette().textSub)
              .width('100%')
          }

          if (this.meetingEngine !== undefined && this.meetingEngine.getRoomHandle() > 0) {
            Divider().color(this.palette().border)
            Text(this.t('sec_key_input_label'))
              .fontSize(12)
              .fontColor(this.palette().textSub)
              .width('100%')
            Row({ space: 8 }) {
              TextInput({ text: this.e2eeKeyInput, placeholder: 'ASCII 1..4096' })
                .layoutWeight(1)
                .height(42)
                .type(InputType.Password)
                .showPasswordIcon(true)
                .borderRadius(12)
                .backgroundColor(this.palette().surfaceAlt)
                .fontColor(this.palette().text)
                .onChange((val: string) => {
                  this.e2eeKeyInput = val.slice(0, 4096);
                })
              Button(this.t('sec_key_apply_btn'))
                .height(42)
                .borderRadius(12)
                .fontSize(12)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().onAccent)
                .backgroundColor(this.palette().accent)
                .onClick(() => {
                  const k: string = this.e2eeKeyInput.trim();
                  if (k.length === 0 || k.length > 4096) {
                    this.e2eeKeyMessage = this.t('sec_key_invalid');
                    return;
                  }
                  if (this.meetingEngine !== undefined) {
                    this.e2eeDiagStatus = this.meetingEngine.recoverE2eeWithPassphrase(k);
                    this.e2eeKeyInput = '';
                    this.e2eeKeyMessage = this.t('sec_key_applied');
                  }
                })
            }
            .width('100%')
            if (this.e2eeKeyMessage.length > 0) {
              Text(this.e2eeKeyMessage).fontSize(11.5).fontColor(this.palette().accent).width('100%')
            }
          }
        }
      }

      CohavoraCard({ cardPadding: 14, cardRadius: 16 }) {
        Text(this.t('sec_keystore_note'))
          .fontSize(12)
          .lineHeight(18)
          .fontColor(this.palette().textSub)
          .width('100%')
      }
    }
    .width('100%')
  }

  private matchedChatPresetBadgeText(): string {
    const matched: AiChatProviderPreset | null = matchChatProviderPreset(
      this.currentChatProfile().endpointUrl,
      this.currentChatProfile().protocol
    );
    if (matched === null) {
      return this.t('ai_preset_custom');
    }
    return SettingsStrings.fmt('ai_preset_matched', this.appLangCode, chatPresetTitle(matched, this.isZhLang()));
  }

  private renderPresetTextSummary(): string {
    return this.matchedChatPresetBadgeText();
  }

  private suggestedTranslationOverrideModels(): Array<string> {
    const seen: Set<string> = new Set<string>();
    const out: Array<string> = [];
    const active: string = this.currentChatProfile().model.trim();
    if (active.length > 0) {
      seen.add(active);
      out.push(active);
    }
    for (let i: number = 0; i < this.fetchedModelsRaw.length && out.length < 6; i++) {
      const candidate: string = this.fetchedModelsRaw[i].trim();
      if (candidate.length > 0 && !seen.has(candidate)) {
        seen.add(candidate);
        out.push(candidate);
      }
    }
    const fastDefaults: Array<string> = ['glm-4.5-flash', 'gpt-4o-mini', 'deepseek-chat', 'qwen-turbo'];
    for (let i: number = 0; i < fastDefaults.length && out.length < 6; i++) {
      if (!seen.has(fastDefaults[i])) {
        seen.add(fastDefaults[i]);
        out.push(fastDefaults[i]);
      }
    }
    return out;
  }

  @Builder
  private renderProbeResultBanner(isSpeech: boolean) {
    if (this.effectiveProbeResult(isSpeech).probing === true || this.effectiveProbeResult(isSpeech).message.length > 0) {
      Row({ space: 8 }) {
        if (this.effectiveProbeResult(isSpeech).probing === true) {
          LoadingProgress()
            .width(16)
            .height(16)
            .color(this.palette().accent)
        }
        Column({ space: 2 }) {
          Text(
            this.effectiveProbeResult(isSpeech).probing === true
              ? this.t('ai_probing')
              : this.effectiveProbeResult(isSpeech).message
          )
            .fontSize(12)
            .fontWeight(FontWeight.Medium)
            .fontColor(
              this.effectiveProbeResult(isSpeech).probing === true
                ? this.palette().accent
                : (this.effectiveProbeResult(isSpeech).ok ? this.palette().success : this.palette().danger)
            )
          if (this.probeDialectSubtitle(isSpeech).length > 0) {
            Text(this.probeDialectSubtitle(isSpeech))
              .fontSize(10.5)
              .fontColor(this.palette().textSub)
          }
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)
      }
      .width('100%')
      .padding(10)
      .borderRadius(12)
      .backgroundColor(
        this.effectiveProbeResult(isSpeech).probing === true
          ? this.palette().accentSoft
          : (this.effectiveProbeResult(isSpeech).ok ? this.palette().successSoft : this.palette().dangerSoft)
      )
    }
  }

  @Builder
  private renderKeyEndpointMismatchCard(isSpeech: boolean) {
    if (
      this.effectiveKeyMismatch(isSpeech).severity !== AiKeyEndpointMismatchSeverity.NONE &&
      this.effectiveKeyMismatch(isSpeech).suggestedEndpoint.length > 0
    ) {
      Column({ space: 8 }) {
        Text(
          this.effectiveKeyMismatch(isSpeech).kind === AiKeyEndpointMismatchKind.BAILIAN_CODING_KEY_WITH_STANDARD_ENDPOINT
            ? this.t('ai_mismatch_bailian_coding')
            : (this.effectiveKeyMismatch(isSpeech).kind === AiKeyEndpointMismatchKind.BAILIAN_STANDARD_KEY_WITH_CODING_ENDPOINT
              ? this.t('ai_mismatch_bailian_std')
              : this.t('ai_mismatch_groq'))
        )
          .fontSize(11.5)
          .fontWeight(FontWeight.Medium)
          .fontColor(
            this.effectiveKeyMismatch(isSpeech).severity === AiKeyEndpointMismatchSeverity.CRITICAL
              ? this.palette().danger
              : this.palette().warning
          )
          .width('100%')
        Row() {
          Button(this.t('ai_mismatch_fix_btn'))
            .height(32)
            .fontSize(11.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().onAccent)
            .backgroundColor(
              this.effectiveKeyMismatch(isSpeech).severity === AiKeyEndpointMismatchSeverity.CRITICAL
                ? this.palette().danger
                : this.palette().warning
            )
            .borderRadius(999)
            .onClick(() => {
              const recommendedUrl: string = this.effectiveKeyMismatch(isSpeech).suggestedEndpoint;
              if (recommendedUrl.length > 0) {
                if (isSpeech) {
                  this.updateActiveSpeechProfile((p: AiSpeechProfile) => {
                    p.endpointUrl = recommendedUrl;
                  });
                } else {
                  this.updateActiveChatProfile((p: AiAgentProfile) => {
                    p.endpointUrl = recommendedUrl;
                  });
                }
              }
            })
        }
        .width('100%')
      }
      .width('100%')
      .padding(10)
      .borderRadius(12)
      .backgroundColor(
        this.effectiveKeyMismatch(isSpeech).severity === AiKeyEndpointMismatchSeverity.CRITICAL
          ? this.palette().dangerSoft
          : this.palette().warningSoft
      )
      .border({
        width: 1,
        color: this.effectiveKeyMismatch(isSpeech).severity === AiKeyEndpointMismatchSeverity.CRITICAL
          ? this.palette().danger
          : this.palette().warning
      })
    }
  }

  @Builder
  private renderInfoButton(titleKey: string, bodyKey: string) {
    Button('ⓘ')
      .width(26)
      .height(26)
      .fontSize(13)
      .fontWeight(FontWeight.Bold)
      .fontColor(this.palette().accent)
      .backgroundColor(this.palette().accentSoft)
      .borderRadius(999)
      .padding(0)
      .accessibilityText(SettingsStrings.tr(titleKey, this.appLangCode))
      .onClick(() => {
        this.openAiInfoDialog(titleKey, bodyKey);
      })
  }

  @Builder
  private renderAiInfoDialogOverlay() {
    Stack() {
      Column()
        .width('100%')
        .height('100%')
        .backgroundColor('#80000000')
        .onClick(() => {
          this.closeAiInfoDialog();
        })

      Column() {
        CohavoraCard({ cardPadding: 18, cardRadius: 20 }) {
          Column({ space: 12 }) {
            Text(this.infoDialogTitle)
              .fontSize(16)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .width('100%')

            Scroll() {
              Text(this.infoDialogBody)
                .fontSize(13)
                .lineHeight(20)
                .fontColor(this.palette().textSub)
                .width('100%')
            }
            .constraintSize({ maxHeight: 340 })
            .scrollBar(BarState.Auto)

            Row() {
              Blank().layoutWeight(1)
              Button(this.t('ai_settings_info_dialog_close'))
                .height(36)
                .padding({ left: 18, right: 18 })
                .fontSize(12.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().onAccent)
                .backgroundColor(this.palette().accent)
                .borderRadius(999)
                .onClick(() => {
                  this.closeAiInfoDialog();
                })
            }
            .width('100%')
          }
          .width('100%')
        }
      }
      .width('88%')
      .constraintSize({ maxWidth: 420 })
    }
    .width('100%')
    .height('100%')
    .alignContent(Alignment.Center)
  }

  @Builder
  private renderSpeechModelSelector() {
    Column({ space: 6 }) {
      Text(this.t('ai_speech_model_label'))
        .fontSize(12)
        .fontColor(this.palette().textSub)
        .width('100%')

      Row({ space: 6 }) {
        TextInput({
          text: this.currentSpeechProfile().model,
          placeholder: SettingsStrings.fmt(
            'ai_speech_model_auto_placeholder',
            this.appLangCode,
            inferDefaultSpeechModel(this.currentEffectiveSpeechEndpoint())
          )
        })
          .layoutWeight(1)
          .height(42)
          .borderRadius(12)
          .backgroundColor(this.palette().surfaceAlt)
          .fontColor(this.palette().text)
          .onChange((val: string) => {
            this.updateActiveSpeechProfile((p: AiSpeechProfile) => {
              p.model = val.slice(0, 160);
            });
          })

        if (this.currentSpeechProfile().model.trim().length > 0) {
          Button('✕')
            .width(36)
            .height(36)
            .fontSize(12)
            .fontColor(this.palette().textMuted)
            .backgroundColor(this.palette().surfaceAlt)
            .borderRadius(999)
            .padding(0)
            .accessibilityText(AppStrings.get('a11y_btn_close'))
            .onClick(() => {
              this.updateActiveSpeechProfile((p: AiSpeechProfile) => {
                p.model = '';
              });
            })
        }
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      Row({ space: 8 }) {
        Button(this.fetchingSpeechModels ? this.t('ai_fetching') : this.t('ai_fetch_models'))
          .id(CohavoraTestTags.SETTINGS_AI_SPEECH_FETCH_MODELS_BTN)
          .layoutWeight(1)
          .height(36)
          .fontSize(12)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().onAccent)
          .backgroundColor(this.palette().accent)
          .borderRadius(10)
          .enabled(!this.fetchingSpeechModels)
          .onClick(() => {
            this.fetchSpeechModelsNow(false);
          })

        Button(this.t('ai_model_pick_plain'))
          .layoutWeight(1)
          .height(36)
          .fontSize(12)
          .fontColor(this.palette().text)
          .backgroundColor(this.palette().surfaceAlt)
          .borderRadius(10)
          .onClick(() => {
            this.aiSpeechModelFilter = '';
            this.openAiSheet('speech_model');
          })
      }
      .width('100%')

      if (this.speechModelUnsupportedNotice(this.currentEffectiveSpeechEndpoint()).length > 0) {
        Text(this.speechModelUnsupportedNotice(this.currentEffectiveSpeechEndpoint()))
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor(
            this.speechModelUnsupportedIsCritical(this.currentEffectiveSpeechEndpoint())
              ? this.palette().danger
              : this.palette().warning
          )
          .padding(8)
          .borderRadius(10)
          .backgroundColor(
            this.speechModelUnsupportedIsCritical(this.currentEffectiveSpeechEndpoint())
              ? this.palette().dangerSoft
              : this.palette().warningSoft
          )
          .width('100%')
      }

      if (this.aiSpeechModelMessage.length > 0) {
        Text(this.aiSpeechModelMessage)
          .fontSize(11)
          .fontColor(this.aiSpeechModelMessageIsError ? this.palette().danger : this.palette().textSub)
          .width('100%')
      }
    }
    .width('100%')
    .alignItems(HorizontalAlign.Start)
  }

  @Builder
  private renderReadinessSummaryCard() {
    CohavoraCard({ cardPadding: 12, cardRadius: 16 }) {
      Column({ space: 6 }) {
        Row({ space: 8 }) {
          Text(this.t('ai_readiness_title'))
            .fontSize(13)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .layoutWeight(1)
          StatusBadgePill({
            text: (this.currentChatProfile().endpointUrl.trim().length > 0 &&
              (this.effectiveHasChatSecret() || isLoopbackAiEndpoint(this.currentChatProfile().endpointUrl)))
              ? this.t('ai_readiness_ready')
              : this.t('ai_readiness_partial'),
            tone: (this.currentChatProfile().endpointUrl.trim().length > 0 &&
              (this.effectiveHasChatSecret() || isLoopbackAiEndpoint(this.currentChatProfile().endpointUrl)))
              ? StatusBadgeTone.SUCCESS
              : StatusBadgeTone.WARNING
          })
          StatusBadgePill({
            text: this.effectiveHasChatSecret()
              ? this.t('ai_readiness_key_saved')
              : this.t('ai_readiness_key_empty'),
            tone: this.effectiveHasChatSecret() ? StatusBadgeTone.ACCENT : StatusBadgeTone.NEUTRAL
          })
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        Row({ space: 8 }) {
          Text(
            this.currentChatProfile().endpointUrl.trim().length > 0
              ? SettingsStrings.fmt(
                'ai_readiness_chat_ok',
                this.appLangCode,
                this.currentChatProfile().model.trim().length > 0
                  ? this.currentChatProfile().model
                  : 'gpt-4o-mini'
              )
              : this.t('ai_readiness_chat_missing')
          )
            .fontSize(11.5)
            .fontColor(this.palette().textSub)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)

          Text(
            this.settings.aiVoiceInputMode === AiVoiceInputMode.SYSTEM
              ? this.t('ai_settings_voice_mode_system')
              : (this.settings.asrEngineMode !== 'whisper'
                ? this.t('ai_readiness_speech_device')
                : (this.settings.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT &&
                  this.currentSpeechProfile().model.trim().length === 0
                  ? this.t('ai_readiness_speech_follow')
                  : SettingsStrings.fmt(
                    'ai_readiness_speech_ok',
                    this.appLangCode,
                    this.currentSpeechProfile().model.trim().length > 0
                      ? this.currentSpeechProfile().model
                      : inferDefaultSpeechModel(this.effectiveSpeechEndpoint())
                  )))
          )
            .fontSize(11.5)
            .fontColor(this.palette().textSub)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        }
        .width('100%')
      }
      .width('100%')
    }
  }

  @Builder
  private renderAiSubTabChip(tab: AiSettingsSubTab, labelKey: string, tag: string) {
    Button(this.t(labelKey))
      .id(tag)
      .layoutWeight(1)
      .height(34)
      .fontSize(12)
      .fontWeight(this.aiSubTab === tab ? FontWeight.Bold : FontWeight.Medium)
      .fontColor(this.aiSubTab === tab ? this.palette().onAccent : this.palette().text)
      .backgroundColor(this.aiSubTab === tab ? this.palette().accent : this.palette().surfaceAlt)
      .borderRadius(999)
      .onClick(() => {
        this.getUIContext().animateTo({ duration: 150, curve: Curve.EaseOut }, () => {
          this.aiSubTab = tab;
        });
        if (tab === 'config' && this.fetchedModelsRaw.length === 0) {
          this.scheduleChatModelAutoFetch(120);
        } else if (tab === 'speech') {
          this.refreshSystemSpeechCapability();
          if (this.fetchedSpeechModelsRaw.length === 0) {
            this.scheduleSpeechModelAutoFetch(120);
          }
        }
      })
  }

  @Builder
  private renderAiConfigTab() {
    // 0: Profiles card
    ListItem() {
      Column() {
        CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
          Column({ space: 10 }) {
            Row({ space: 8 }) {
              Text(this.t('ai_profiles_section'))
                .fontSize(13)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .layoutWeight(1)
              Text(`${this.chatProfilesList().length}/${MAX_AI_PROFILES}`)
                .fontSize(11)
                .fontColor(this.palette().textMuted)
            }
            .width('100%')

            Row({ space: 8 }) {
              Column({ space: 2 }) {
                Text(this.t('ai_profile_active_label'))
                  .fontSize(11)
                  .fontColor(this.palette().textMuted)
                Text(this.rootAiSummary())
                  .fontSize(13.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().text)
                  .maxLines(1)
                  .textOverflow({ overflow: TextOverflow.Ellipsis })
              }
              .layoutWeight(1)
              .alignItems(HorizontalAlign.Start)

              Text('›')
                .fontSize(18)
                .fontColor(this.palette().textMuted)
            }
            .id(CohavoraTestTags.SETTINGS_AI_PROFILE_SELECTOR)
            .width('100%')
            .padding({ left: 12, right: 12, top: 10, bottom: 10 })
            .borderRadius(12)
            .backgroundColor(this.palette().surfaceAlt)
            .border({ width: 1, color: this.palette().border })
            .onClick(() => {
              this.openAiSheet('chat_profile');
            })

            Row({ space: 8 }) {
              Button(`+ ${this.t('ai_profile_new_btn')}`)
                .id(CohavoraTestTags.SETTINGS_AI_PROFILE_ADD_BTN)
                .layoutWeight(1)
                .height(34)
                .fontSize(11.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().accent)
                .backgroundColor(this.palette().accentSoft)
                .borderRadius(999)
                .onClick(() => {
                  if (this.callbacks.onCreateProfile !== undefined) {
                    this.createProfileWithOptionalName('chat');
                  } else {
                    this.newProfileNameDraft = '';
                    this.openAiSheet('create_profile_chat');
                  }
                })

              Button(this.t('ai_profile_dup_btn'))
                .id(CohavoraTestTags.SETTINGS_AI_PROFILE_DUPLICATE_BTN)
                .layoutWeight(1)
                .height(34)
                .fontSize(11.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().text)
                .backgroundColor(this.palette().surfaceAlt)
                .borderRadius(999)
                .onClick(() => {
                  this.duplicateActiveProfile('chat');
                })

              Button(this.t('ai_profile_del_btn'))
                .id(CohavoraTestTags.SETTINGS_AI_PROFILE_DELETE_BTN)
                .layoutWeight(1)
                .height(34)
                .fontSize(11.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.chatProfilesList().length > 1 ? this.palette().danger : this.palette().textMuted)
                .backgroundColor(
                  this.chatProfilesList().length > 1 ? this.palette().dangerSoft : this.palette().surfaceAlt
                )
                .borderRadius(999)
                .enabled(this.chatProfilesList().length > 1)
                .onClick(() => {
                  this.pendingDeleteProfileScope = 'chat';
                  this.pendingDeleteProfileId = this.currentChatProfile().id;
                  this.pendingDeleteProfileName = this.rootAiSummary();
                  this.openAiSheet('confirm_delete_profile');
                })
            }
            .width('100%')

            Column({ space: 4 }) {
              Text(this.t('ai_profile_name_label'))
                .fontSize(11.5)
                .fontColor(this.palette().textSub)
              TextInput({
                text: this.currentChatProfile().name,
                placeholder: this.t('ai_profile_name_placeholder')
              })
                .width('100%')
                .height(40)
                .borderRadius(10)
                .backgroundColor(this.palette().surfaceAlt)
                .fontColor(this.palette().text)
                .onChange((val: string) => {
                  this.updateActiveChatProfile((p: AiAgentProfile) => {
                    p.name = val.slice(0, 48);
                  });
                })
            }
            .width('100%')
            .alignItems(HorizontalAlign.Start)
          }
        }
      }
      .width('100%')
      .borderRadius(18)
      .border({
        width: this.isHighlightedAiItem('ai_profiles') ? 2 : 0,
        color: this.isHighlightedAiItem('ai_profiles') ? this.palette().accent : Color.Transparent
      })
      .animation({ duration: 220, curve: Curve.EaseInOut })
    }

    // 1: Provider Presets, Protocol & Endpoint
    ListItem() {
      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 10 }) {
          // Provider Preset block
          Column({ space: 6 }) {
            Row({ space: 8 }) {
              Column({ space: 2 }) {
                Row({ space: 6 }) {
                  Text(this.t('ai_preset_section'))
                    .fontSize(13)
                    .fontWeight(FontWeight.Bold)
                    .fontColor(this.palette().text)
                  this.renderInfoButton('ai_info_protocol_title', 'ai_info_protocol_body')
                }
                Text(this.renderPresetTextSummary())
                  .fontSize(11)
                  .fontColor(this.palette().accent)
              }
              .layoutWeight(1)
              .alignItems(HorizontalAlign.Start)

              Button(this.t('ai_preset_btn'))
                .id(CohavoraTestTags.SETTINGS_AI_PRESET_BTN)
                .height(34)
                .fontSize(11.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().onAccent)
                .backgroundColor(this.palette().accent)
                .borderRadius(999)
                .onClick(() => {
                  this.openAiSheet('chat_preset');
                })
            }
            .width('100%')
          }
          .width('100%')
          .padding(this.isHighlightedAiItem('ai_provider_preset') ? 8 : 0)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('ai_provider_preset') ? this.palette().accentSoft : Color.Transparent)
          .border({
            width: this.isHighlightedAiItem('ai_provider_preset') ? 1.5 : 0,
            color: this.isHighlightedAiItem('ai_provider_preset') ? this.palette().accent : Color.Transparent
          })
          .animation({ duration: 220, curve: Curve.EaseInOut })

          Divider().color(this.palette().border)

          // Protocol Selector block
          Row({ space: 8 }) {
            Column({ space: 2 }) {
              Text(this.t('ai_protocol_label'))
                .fontSize(11.5)
                .fontColor(this.palette().textSub)
              Text(this.protocolTitle(this.currentChatProfile().protocol))
                .fontSize(13.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().text)
            }
            .layoutWeight(1)
            .alignItems(HorizontalAlign.Start)
            Text('›')
              .fontSize(18)
              .fontColor(this.palette().textMuted)
          }
          .width('100%')
          .padding(10)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('ai_protocol') ? this.palette().accentSoft : this.palette().surfaceAlt)
          .border({
            width: this.isHighlightedAiItem('ai_protocol') ? 1.5 : 1,
            color: this.isHighlightedAiItem('ai_protocol') ? this.palette().accent : this.palette().border
          })
          .animation({ duration: 220, curve: Curve.EaseInOut })
          .onClick(() => {
            this.openAiSheet('protocol');
          })

          // Endpoint Input block
          Column({ space: 6 }) {
            Text(this.t('ai_endpoint_label'))
              .fontSize(12)
              .fontColor(this.palette().textSub)
            TextInput({
              text: this.currentChatProfile().endpointUrl,
              placeholder: this.t('ai_endpoint_placeholder')
            })
              .width('100%')
              .height(44)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.updateActiveChatProfile((p: AiAgentProfile) => {
                  p.endpointUrl = val.slice(0, 2048);
                });
              })

            if (
              this.currentChatProfile().endpointUrl.trim().length > 0 &&
              !isAllowedAiEndpointUri(this.currentChatProfile().endpointUrl)
            ) {
              Text(SettingsStrings.fmt('ai_endpoint_invalid', this.appLangCode, LOCAL_LOOPBACK_OLLAMA_EXAMPLE))
                .fontSize(11)
                .fontColor(this.palette().danger)
                .width('100%')
            } else {
              if (
                this.resolveModelsUrlSafe(
                  this.currentChatProfile().endpointUrl,
                  this.currentChatProfile().protocol
                ).length > 0
              ) {
                Text(
                  SettingsStrings.fmt(
                    'ai_settings_models_url_preview',
                    this.appLangCode,
                    this.resolveModelsUrlSafe(
                      this.currentChatProfile().endpointUrl,
                      this.currentChatProfile().protocol
                    )
                  )
                )
                  .fontSize(10.5)
                  .fontColor(this.palette().textMuted)
                  .maxLines(1)
                  .textOverflow({ overflow: TextOverflow.Ellipsis })
                  .width('100%')
              }
              if (
                resolveChatPreviewUrl(
                  this.currentChatProfile().endpointUrl,
                  this.currentChatProfile().protocol,
                  this.currentChatProfile().model
                ).length > 0
              ) {
                Text(
                  SettingsStrings.fmt(
                    'ai_endpoint_preview',
                    this.appLangCode,
                    resolveChatPreviewUrl(
                      this.currentChatProfile().endpointUrl,
                      this.currentChatProfile().protocol,
                      this.currentChatProfile().model
                    )
                  )
                )
                  .fontSize(10.5)
                  .fontColor(this.palette().textMuted)
                  .maxLines(1)
                  .textOverflow({ overflow: TextOverflow.Ellipsis })
                  .width('100%')
              }
            }

            Row({ space: 8 }) {
              Text(SettingsStrings.fmt('ai_preset_loopback_hint', this.appLangCode, LOCAL_LOOPBACK_OLLAMA_EXAMPLE))
                .fontSize(10.5)
                .fontColor(this.palette().textMuted)
                .layoutWeight(1)
              Text(this.t('ai_preset_loopback_apply'))
                .fontSize(11)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().accent)
                .padding({ left: 8, right: 8, top: 4, bottom: 4 })
                .borderRadius(999)
                .backgroundColor(this.palette().accentSoft)
                .onClick(() => {
                  this.updateActiveChatProfile((p: AiAgentProfile) => {
                    p.protocol = AiProtocolDialect.OPENAI_CHAT_SSE;
                    p.endpointUrl = LOCAL_LOOPBACK_OLLAMA_EXAMPLE;
                  });
                })
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)
          }
          .width('100%')
          .padding(this.isHighlightedAiItem('ai_endpoint') ? 8 : 0)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('ai_endpoint') ? this.palette().accentSoft : Color.Transparent)
          .border({
            width: this.isHighlightedAiItem('ai_endpoint') ? 1.5 : 0,
            color: this.isHighlightedAiItem('ai_endpoint') ? this.palette().accent : Color.Transparent
          })
          .animation({ duration: 220, curve: Curve.EaseInOut })
          .alignItems(HorizontalAlign.Start)
        }
      }
    }

    // 2: Non-Prefilled API Key Editor & Storage Policy
    ListItem() {
      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 10 }) {
          Column({ space: 8 }) {
            Row({ space: 6 }) {
              Text(this.t('ai_apikey_label'))
                .fontSize(12.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .layoutWeight(1)

              StatusBadgePill({
                text: this.effectiveHasChatSecret()
                  ? (this.currentChatProfile().secretPolicy === AiSecretStoragePolicy.ENCRYPTED_STORE
                    ? this.t('ai_key_status_encrypted')
                    : this.t('ai_key_status_session'))
                  : this.t('ai_key_status_empty'),
                tone: this.effectiveHasChatSecret()
                  ? (this.currentChatProfile().secretPolicy === AiSecretStoragePolicy.ENCRYPTED_STORE
                    ? StatusBadgeTone.SUCCESS
                    : StatusBadgeTone.WARNING)
                  : StatusBadgeTone.NEUTRAL
              })

              if (this.chatApiKeyDraft.trim().length > 0) {
                StatusBadgePill({
                  text: this.t('ai_key_status_draft'),
                  tone: StatusBadgeTone.ACCENT
                })
              }
            }
            .width('100%')

            Text(this.t('ai_key_section_sub'))
              .fontSize(11)
              .fontColor(this.palette().textSub)
              .width('100%')

            Row({ space: 6 }) {
              TextInput({
                text: this.chatApiKeyDraft,
                placeholder: this.t('ai_key_draft_placeholder')
              })
                .id(CohavoraTestTags.SETTINGS_AI_API_KEY_DRAFT_INPUT)
                .layoutWeight(1)
                .height(42)
                .type(this.aiApiKeyVisible ? InputType.Normal : InputType.Password)
                .showPasswordIcon(false)
                .borderRadius(12)
                .backgroundColor(this.palette().surfaceAlt)
                .fontColor(this.palette().text)
                .onChange((val: string) => {
                  this.chatApiKeyDraft = val.slice(0, 4096);
                })

              Button(this.aiApiKeyVisible ? this.t('ai_key_hide') : this.t('ai_key_show'))
                .height(36)
                .fontSize(11)
                .fontColor(this.palette().text)
                .backgroundColor(this.palette().surfaceAlt)
                .borderRadius(999)
                .onClick(() => {
                  this.aiApiKeyVisible = !this.aiApiKeyVisible;
                })

              PasteButton({
                icon: PasteIconStyle.LINES,
                text: PasteDescription.PASTE,
                buttonType: ButtonType.Capsule
              })
                .fontSize(11.5)
                .iconSize(13)
                .fontColor(this.palette().onAccent)
                .iconColor(this.palette().onAccent)
                .backgroundColor(this.palette().accent)
                .padding({ left: 10, right: 10, top: 6, bottom: 6 })
                .height(36)
                .onClick((_event: ClickEvent, result: PasteButtonOnClickResult) => {
                  if (result === PasteButtonOnClickResult.SUCCESS) {
                    this.pasteFromClipboardToDraft('chat');
                  }
                })
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)

            if (this.hasInvalidAiKeyChars(this.chatApiKeyDraft)) {
              Text(this.t('ai_settings_key_invalid_chars'))
                .fontSize(11)
                .fontColor(this.palette().danger)
                .width('100%')
            }

            Row({ space: 8 }) {
              Button(this.t('ai_key_save_btn'))
                .id(CohavoraTestTags.SETTINGS_AI_KEY_SAVE_BTN)
                .layoutWeight(1)
                .height(36)
                .fontSize(12)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().onAccent)
                .backgroundColor(this.palette().accent)
                .borderRadius(10)
                .enabled(this.chatApiKeyDraft.trim().length > 0 && !this.hasInvalidAiKeyChars(this.chatApiKeyDraft))
                .onClick(() => {
                  this.saveDraftSecret('chat');
                })

              Button(this.t('ai_key_clear_btn'))
                .id(CohavoraTestTags.SETTINGS_AI_KEY_CLEAR_BTN)
                .layoutWeight(1)
                .height(36)
                .fontSize(12)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().danger)
                .backgroundColor(this.palette().dangerSoft)
                .borderRadius(10)
                .enabled(this.effectiveHasChatSecret() || this.chatApiKeyDraft.trim().length > 0)
                .onClick(() => {
                  this.clearSavedSecret('chat');
                })
            }
            .width('100%')

            this.renderKeyEndpointMismatchCard(false)
          }
          .width('100%')
          .padding(this.isHighlightedAiItem('ai_api_key') ? 8 : 0)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('ai_api_key') ? this.palette().accentSoft : Color.Transparent)
          .border({
            width: this.isHighlightedAiItem('ai_api_key') ? 1.5 : 0,
            color: this.isHighlightedAiItem('ai_api_key') ? this.palette().accent : Color.Transparent
          })
          .animation({ duration: 220, curve: Curve.EaseInOut })

          Divider().color(this.palette().border)

          // Key Storage Policy Row
          Row({ space: 10 }) {
            Column({ space: 2 }) {
              Text(this.t('ai_key_storage_title'))
                .fontSize(13)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().text)
              Text(
                this.currentChatProfile().secretPolicy === AiSecretStoragePolicy.ENCRYPTED_STORE
                  ? this.t('ai_key_storage_sub_encrypted')
                  : this.t('ai_key_storage_sub_memory')
              )
                .fontSize(11)
                .fontColor(this.palette().textSub)
            }
            .layoutWeight(1)
            .alignItems(HorizontalAlign.Start)

            Toggle({
              type: ToggleType.Switch,
              isOn: this.currentChatProfile().secretPolicy === AiSecretStoragePolicy.ENCRYPTED_STORE
            })
              .id(CohavoraTestTags.SETTINGS_AI_KEY_STORAGE_SWITCH)
              .selectedColor(this.palette().accent)
              .onChange((isEncrypted: boolean) => {
                const nextPolicy: AiSecretStoragePolicy = isEncrypted
                  ? AiSecretStoragePolicy.ENCRYPTED_STORE
                  : AiSecretStoragePolicy.MEMORY_ONLY;
                if (this.currentChatProfile().secretPolicy !== nextPolicy) {
                  this.changeSecretPolicy('chat', nextPolicy);
                }
              })
          }
          .width('100%')
          .padding(this.isHighlightedAiItem('ai_key_storage') ? 8 : 2)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('ai_key_storage') ? this.palette().accentSoft : Color.Transparent)
          .border({
            width: this.isHighlightedAiItem('ai_key_storage') ? 1.5 : 0,
            color: this.isHighlightedAiItem('ai_key_storage') ? this.palette().accent : Color.Transparent
          })
          .animation({ duration: 220, curve: Curve.EaseInOut })
          .alignItems(VerticalAlign.Center)
        }
      }
    }

    // 3: Model, Auto-Fetch, Capabilities & Chat Probe
    ListItem() {
      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 10 }) {
          Column({ space: 8 }) {
            Text(this.t('ai_model_label'))
              .fontSize(12)
              .fontColor(this.palette().textSub)
              .width('100%')

            TextInput({
              text: this.currentChatProfile().model,
              placeholder: this.t('ai_model_placeholder')
            })
              .width('100%')
              .height(44)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                const clean: string = val.slice(0, 160);
                const caps: AiModelCapabilities = this.capabilitiesForModel(clean);
                this.updateActiveChatProfile((p: AiAgentProfile) => {
                  p.model = clean;
                  p.supportsVision = caps.visionSupport === AiCapabilitySupport.SUPPORTED;
                  p.supportsReasoning = caps.reasoningSupport === AiCapabilitySupport.SUPPORTED;
                });
              })

            Row({ space: 8 }) {
              Button(this.fetchingAiModels ? this.t('ai_fetching') : this.t('ai_fetch_models'))
                .id(CohavoraTestTags.SETTINGS_AI_FETCH_MODELS_BTN)
                .layoutWeight(1)
                .height(38)
                .fontSize(12)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().onAccent)
                .backgroundColor(this.palette().accent)
                .borderRadius(10)
                .enabled(!this.fetchingAiModels)
                .onClick(() => {
                  this.fetchChatModelsNow(false);
                })

              Button(
                this.aiModelsCount > 0
                  ? SettingsStrings.fmt('ai_model_pick_btn', this.appLangCode, this.aiModelsCount)
                  : this.t('ai_model_pick_plain')
              )
                .layoutWeight(1)
                .height(38)
                .fontSize(12)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().text)
                .backgroundColor(this.palette().surfaceAlt)
                .borderRadius(10)
                .onClick(() => {
                  this.aiModelFilter = '';
                  this.openAiSheet('chat_model');
                })
            }
            .width('100%')

            // Active Model Capability Pills
            Row({ space: 6 }) {
              if (this.capabilitiesForModel(this.currentChatProfile().model).visionSupport === AiCapabilitySupport.SUPPORTED) {
                StatusBadgePill({ text: this.t('ai_cap_vision_yes'), tone: StatusBadgeTone.ACCENT })
              } else if (this.capabilitiesForModel(this.currentChatProfile().model).visionSupport === AiCapabilitySupport.UNSUPPORTED) {
                StatusBadgePill({ text: this.t('ai_cap_vision_no'), tone: StatusBadgeTone.NEUTRAL })
              }
              if (this.capabilitiesForModel(this.currentChatProfile().model).reasoningSupport === AiCapabilitySupport.SUPPORTED) {
                StatusBadgePill({ text: this.t('ai_cap_reasoning_yes'), tone: StatusBadgeTone.SUCCESS })
              } else if (this.capabilitiesForModel(this.currentChatProfile().model).reasoningSupport === AiCapabilitySupport.UNSUPPORTED) {
                StatusBadgePill({ text: this.t('ai_cap_reasoning_no'), tone: StatusBadgeTone.NEUTRAL })
              }
            }
            .width('100%')

            Text(
              this.fetchingAiModels
                ? this.t('ai_model_auto_fetching')
                : (this.aiModelMessage.length > 0 ? this.aiModelMessage : this.t('ai_model_auto_fetch_idle'))
            )
              .fontSize(11)
              .fontColor(
                this.fetchingAiModels
                  ? this.palette().accent
                  : (this.aiModelMessageIsError ? this.palette().danger : this.palette().textSub)
              )
              .width('100%')
          }
          .width('100%')
          .padding(this.isHighlightedAiItem('ai_model') ? 8 : 0)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('ai_model') ? this.palette().accentSoft : Color.Transparent)
          .border({
            width: this.isHighlightedAiItem('ai_model') ? 1.5 : 0,
            color: this.isHighlightedAiItem('ai_model') ? this.palette().accent : Color.Transparent
          })
          .animation({ duration: 220, curve: Curve.EaseInOut })

          Divider().color(this.palette().border)

          // Chat Connectivity Probe Block
          Column({ space: 8 }) {
            Button(
              this.effectiveChatProbeResult().probing === true
                ? this.t('ai_probing')
                : this.t('ai_probe_btn')
            )
              .id(CohavoraTestTags.SETTINGS_AI_PROBE_BTN)
              .width('100%')
              .height(40)
              .fontSize(12.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().accent)
              .backgroundColor(this.palette().accentSoft)
              .borderRadius(12)
              .enabled(this.effectiveChatProbeResult().probing !== true)
              .onClick(() => {
                this.triggerChatProbe();
              })

            this.renderProbeResultBanner(false)
          }
          .width('100%')
          .padding(this.isHighlightedAiItem('ai_probe') ? 8 : 0)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('ai_probe') ? this.palette().accentSoft : Color.Transparent)
          .border({
            width: this.isHighlightedAiItem('ai_probe') ? 1.5 : 0,
            color: this.isHighlightedAiItem('ai_probe') ? this.palette().accent : Color.Transparent
          })
          .animation({ duration: 220, curve: Curve.EaseInOut })
        }
      }
    }

    // 4: Reasoning Effort & System Prompt
    ListItem() {
      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 10 }) {
          Row({ space: 8 }) {
            Column({ space: 2 }) {
              Text(this.t('ai_reasoning_label'))
                .fontSize(11.5)
                .fontColor(this.palette().textSub)
              Text(this.reasoningEffortTitle(this.currentChatProfile().reasoningEffort))
                .fontSize(13.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().text)
            }
            .layoutWeight(1)
            .alignItems(HorizontalAlign.Start)
            Text('›')
              .fontSize(18)
              .fontColor(this.palette().textMuted)
          }
          .width('100%')
          .padding(10)
          .borderRadius(12)
          .backgroundColor(
            this.isHighlightedAiItem('ai_reasoning_effort') ? this.palette().accentSoft : this.palette().surfaceAlt
          )
          .border({
            width: this.isHighlightedAiItem('ai_reasoning_effort') ? 1.5 : 1,
            color: this.isHighlightedAiItem('ai_reasoning_effort') ? this.palette().accent : this.palette().border
          })
          .animation({ duration: 220, curve: Curve.EaseInOut })
          .onClick(() => {
            this.openAiSheet('reasoning');
          })

          Column({ space: 4 }) {
            Text(this.t('ai_system_prompt_label'))
              .fontSize(12)
              .fontColor(this.palette().textSub)
            TextArea({
              text: this.currentChatProfile().systemPrompt,
              placeholder: this.t('ai_system_prompt_placeholder')
            })
              .width('100%')
              .height(78)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.updateActiveChatProfile((p: AiAgentProfile) => {
                  p.systemPrompt = val.slice(0, 4096);
                });
              })
          }
          .width('100%')
          .padding(this.isHighlightedAiItem('ai_system_prompt') ? 8 : 0)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('ai_system_prompt') ? this.palette().accentSoft : Color.Transparent)
          .border({
            width: this.isHighlightedAiItem('ai_system_prompt') ? 1.5 : 0,
            color: this.isHighlightedAiItem('ai_system_prompt') ? this.palette().accent : Color.Transparent
          })
          .animation({ duration: 220, curve: Curve.EaseInOut })
          .alignItems(HorizontalAlign.Start)
        }
      }
    }

    // 5: Collapsible Advanced Model & Runtime Parameters
    ListItem() {
      Column() {
        CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
          Column({ space: 10 }) {
            Row({ space: 8 }) {
              Column({ space: 2 }) {
                Text(this.t('ai_adv_toggle_title'))
                  .fontSize(13.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().text)
                Text(this.t('ai_adv_toggle_sub'))
                  .fontSize(11)
                  .fontColor(this.palette().textSub)
              }
              .layoutWeight(1)
              .alignItems(HorizontalAlign.Start)
              Text(this.showAdvancedAiParams ? '▾' : '▸')
                .fontSize(16)
                .fontColor(this.palette().accent)
            }
            .id(CohavoraTestTags.SETTINGS_AI_ADVANCED_TOGGLE)
            .width('100%')
            .onClick(() => {
              this.getUIContext().animateTo({ duration: 180, curve: Curve.EaseOut }, () => {
                this.showAdvancedAiParams = !this.showAdvancedAiParams;
              });
            })

            if (this.showAdvancedAiParams) {
              Divider().color(this.palette().border)

              // Temperature slider (0.00 .. 2.00 via 0.05 steps = 0..40)
              Column({ space: 2 }) {
                Text(
                  SettingsStrings.fmt(
                    'ai_temperature_label',
                    this.appLangCode,
                    this.currentChatProfile().temperature.toFixed(2)
                  )
                )
                  .fontSize(12)
                  .fontColor(this.palette().text)
                Slider({
                  value: Math.round(this.currentChatProfile().temperature * 20),
                  min: 0,
                  max: 40,
                  step: 1,
                  style: SliderStyle.OutSet
                })
                  .selectedColor(this.palette().accent)
                  .trackColor(this.palette().surfaceAlt)
                  .blockColor(this.palette().accent)
                  .onChange((val: number, _mode: SliderChangeMode) => {
                    const nextTemp: number = Math.round(val) / 20;
                    this.updateActiveChatProfile((p: AiAgentProfile) => {
                      p.temperature = nextTemp;
                    });
                  })
              }
              .width('100%')
              .alignItems(HorizontalAlign.Start)

              // Context & History block
              Column({ space: 8 }) {
                Column({ space: 2 }) {
                  Text(
                    SettingsStrings.fmt(
                      'ai_context_msgs_label',
                      this.appLangCode,
                      this.currentChatProfile().maxContextMessages
                    )
                  )
                    .fontSize(12)
                    .fontColor(this.palette().text)
                  Slider({
                    value: Math.max(4, Math.min(40, this.currentChatProfile().maxContextMessages)),
                    min: 4,
                    max: 40,
                    step: 1,
                    style: SliderStyle.OutSet
                  })
                    .selectedColor(this.palette().accent)
                    .trackColor(this.palette().surfaceAlt)
                    .blockColor(this.palette().accent)
                    .onChange((val: number, _mode: SliderChangeMode) => {
                      const nextCount: number = Math.max(4, Math.min(40, Math.round(val)));
                      this.updateActiveChatProfile((p: AiAgentProfile) => {
                        p.maxContextMessages = nextCount;
                      });
                    })
                }
                .width('100%')
                .alignItems(HorizontalAlign.Start)

                CohavoraSwitchRow({
                  title: this.t('ai_persist_history_title'),
                  subtitle: this.t('ai_persist_history_sub'),
                  isOn: this.currentChatProfile().persistHistory,
                  onToggle: (v: boolean) => {
                    this.updateActiveChatProfile((p: AiAgentProfile) => {
                      p.persistHistory = v;
                    });
                  }
                })
              }
              .width('100%')
              .padding(this.isHighlightedAiItem('ai_context_history') ? 8 : 0)
              .borderRadius(12)
              .backgroundColor(
                this.isHighlightedAiItem('ai_context_history') ? this.palette().accentSoft : Color.Transparent
              )
              .border({
                width: this.isHighlightedAiItem('ai_context_history') ? 1.5 : 0,
                color: this.isHighlightedAiItem('ai_context_history') ? this.palette().accent : Color.Transparent
              })

              // Custom HTTP Headers
              Column({ space: 4 }) {
                Text(this.t('ai_custom_headers_label'))
                  .fontSize(12)
                  .fontColor(this.palette().textSub)
                TextArea({
                  text: this.chatCustomHeadersDraft,
                  placeholder: this.t('ai_custom_headers_placeholder')
                })
                  .width('100%')
                  .height(74)
                  .borderRadius(10)
                  .backgroundColor(this.palette().surfaceAlt)
                  .fontColor(this.palette().text)
                  .onChange((val: string) => {
                    this.chatCustomHeadersDraft = val.slice(0, 4096);
                    const invalid: Array<string> = findInvalidCustomHeaderLines(this.chatCustomHeadersDraft);
                    if (invalid.length === 0) {
                      this.lastSyncedChatHeadersRaw = this.chatCustomHeadersDraft;
                      this.updateActiveChatProfile((p: AiAgentProfile) => {
                        p.customHeaders = parseCustomHeaders(this.chatCustomHeadersDraft);
                      });
                    }
                  })
                if (findInvalidCustomHeaderLines(this.chatCustomHeadersDraft).length > 0) {
                  Text(
                    SettingsStrings.fmt(
                      'ai_custom_headers_invalid',
                      this.appLangCode,
                      findInvalidCustomHeaderLines(this.chatCustomHeadersDraft).join(', ')
                    )
                  )
                    .fontSize(11)
                    .fontColor(this.palette().danger)
                    .width('100%')
                }
              }
              .width('100%')
              .padding(this.isHighlightedAiItem('ai_custom_headers') ? 8 : 0)
              .borderRadius(12)
              .backgroundColor(
                this.isHighlightedAiItem('ai_custom_headers') ? this.palette().accentSoft : Color.Transparent
              )
              .border({
                width: this.isHighlightedAiItem('ai_custom_headers') ? 1.5 : 0,
                color: this.isHighlightedAiItem('ai_custom_headers') ? this.palette().accent : Color.Transparent
              })
              .alignItems(HorizontalAlign.Start)

              // Connect / Idle Timeouts (seconds)
              Column({ space: 6 }) {
                Row({ space: 10 }) {
                  Column({ space: 4 }) {
                    Text(this.t('ai_settings_timeout_connect_s')).fontSize(11.5).fontColor(this.palette().textSub)
                    TextInput({ text: this.chatConnectTimeoutDraft })
                      .width('100%')
                      .height(40)
                      .type(InputType.Number)
                      .borderRadius(10)
                      .backgroundColor(this.palette().surfaceAlt)
                      .fontColor(this.palette().text)
                      .onChange((val: string) => {
                        this.chatConnectTimeoutDraft = val;
                        const parsed: number = Number(val);
                        if (Number.isFinite(parsed) && parsed >= 1 && parsed <= 120) {
                          this.updateActiveChatProfile((p: AiAgentProfile) => {
                            p.connectTimeoutMs = Math.round(parsed) * 1000;
                          });
                        }
                      })
                  }
                  .layoutWeight(1)
                  .alignItems(HorizontalAlign.Start)

                  Column({ space: 4 }) {
                    Text(this.t('ai_settings_timeout_idle_s')).fontSize(11.5).fontColor(this.palette().textSub)
                    TextInput({ text: this.chatIdleTimeoutDraft })
                      .width('100%')
                      .height(40)
                      .type(InputType.Number)
                      .borderRadius(10)
                      .backgroundColor(this.palette().surfaceAlt)
                      .fontColor(this.palette().text)
                      .onChange((val: string) => {
                        this.chatIdleTimeoutDraft = val;
                        const parsed: number = Number(val);
                        if (Number.isFinite(parsed) && parsed >= 5 && parsed <= 600) {
                          this.updateActiveChatProfile((p: AiAgentProfile) => {
                            p.idleTimeoutMs = Math.round(parsed) * 1000;
                          });
                        }
                      })
                  }
                  .layoutWeight(1)
                  .alignItems(HorizontalAlign.Start)
                }
                .width('100%')

                Text(this.t('ai_timeouts_hint'))
                  .fontSize(10.5)
                  .fontColor(this.palette().textMuted)
                  .width('100%')
              }
              .width('100%')
              .padding(this.isHighlightedAiItem('ai_timeouts') ? 8 : 0)
              .borderRadius(12)
              .backgroundColor(this.isHighlightedAiItem('ai_timeouts') ? this.palette().accentSoft : Color.Transparent)
              .border({
                width: this.isHighlightedAiItem('ai_timeouts') ? 1.5 : 0,
                color: this.isHighlightedAiItem('ai_timeouts') ? this.palette().accent : Color.Transparent
              })

              Button(this.t('ai_settings_reset_defaults'))
                .id(CohavoraTestTags.SETTINGS_AI_ADVANCED_RESET_BTN)
                .width('100%')
                .height(36)
                .fontSize(12)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().text)
                .backgroundColor(this.palette().surfaceAlt)
                .borderRadius(10)
                .onClick(() => {
                  this.resetChatAdvancedDefaults();
                })
            }
          }
        }
      }
      .width('100%')
      .borderRadius(18)
      .border({
        width: this.isHighlightedAiItem('ai_advanced_runtime') ? 2 : 0,
        color: this.isHighlightedAiItem('ai_advanced_runtime') ? this.palette().accent : Color.Transparent
      })
      .animation({ duration: 220, curve: Curve.EaseInOut })
    }
  }

  @Builder
  private renderAiSpeechTab() {
    // 0: Copilot Voice Input Mode + System Capability + ASR Engine Mode
    ListItem() {
      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 10 }) {
          Column({ space: 8 }) {
            Row({ space: 8 }) {
              Column({ space: 2 }) {
                Text(this.t('ai_settings_voice_mode_title'))
                  .fontSize(13)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().text)
                Text(this.t('ai_settings_voice_mode_sub'))
                  .fontSize(11)
                  .fontColor(this.palette().textSub)
              }
              .layoutWeight(1)
              .alignItems(HorizontalAlign.Start)

              this.renderInfoButton('ai_info_voice_title', 'ai_info_voice_body')
            }
            .width('100%')

            SettingsComboBox({
              themeMode: this.themeMode,
              selectedTitle: this.settingsChoiceTitle(this.aiVoiceInputModeChoices()),
              items: this.aiVoiceInputModeChoices(),
              onChoose: (id: string) => {
                this.patchSettings((d: UserSettings) => { d.aiVoiceInputMode = id as AiVoiceInputMode; });
                this.refreshSystemSpeechCapability();
              }
            })

            Row({ space: 8 }) {
              StatusBadgePill({
                text: this.systemSpeechCap !== SystemSpeechCapabilityStatus.UNAVAILABLE
                  ? this.t('ai_settings_sys_speech_ready')
                  : this.t('ai_settings_sys_speech_unavailable'),
                tone: this.systemSpeechCap !== SystemSpeechCapabilityStatus.UNAVAILABLE
                  ? StatusBadgeTone.SUCCESS
                  : StatusBadgeTone.WARNING
              })
              Blank().layoutWeight(1)
              Button('↻')
                .width(26)
                .height(26)
                .fontSize(12)
                .fontColor(this.palette().accent)
                .backgroundColor(this.palette().surfaceAlt)
                .borderRadius(999)
                .padding(0)
                .accessibilityText(AppStrings.get('action_retry'))
                .onClick(() => {
                  this.refreshSystemSpeechCapability();
                })
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)
          }
          .width('100%')
          .padding(this.isHighlightedAiItem('ai_voice_input') ? 8 : 0)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('ai_voice_input') ? this.palette().accentSoft : Color.Transparent)
          .border({
            width: this.isHighlightedAiItem('ai_voice_input') ? 1.5 : 0,
            color: this.isHighlightedAiItem('ai_voice_input') ? this.palette().accent : Color.Transparent
          })

          Divider().color(this.palette().border)

          Column({ space: 6 }) {
            Text(this.t('ai_asr_mode_label'))
              .fontSize(12.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .width('100%')

            SettingsComboBox({
              themeMode: this.themeMode,
              selectedTitle: this.settingsChoiceTitle(this.asrEngineModeChoices()),
              items: this.asrEngineModeChoices(),
              onChoose: (id: string) => {
                this.patchSettings((d: UserSettings) => { d.asrEngineMode = id; });
              }
            })

          }
          .width('100%')
        }
      }
    }

    // 1: Cloud Speech Source, Preset, Profile/Inherited Card, Speech Model Selector & Probe
    ListItem() {
      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 10 }) {
          Column({ space: 8 }) {
            Row({ space: 8 }) {
              Row({ space: 6 }) {
                Text(this.t('ai_speech_source_label'))
                  .fontSize(12.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().text)
                this.renderInfoButton('ai_info_speech_title', 'ai_info_speech_body')
              }
              .layoutWeight(1)

              Button(this.t('ai_preset_btn'))
                .height(30)
                .fontSize(11)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().accent)
                .backgroundColor(this.palette().accentSoft)
                .borderRadius(999)
                .onClick(() => {
                  this.openAiSheet('speech_preset');
                })
            }
            .width('100%')

            if (this.settings.aiVoiceInputMode === AiVoiceInputMode.SYSTEM) {
              Text(this.t('ai_speech_system_inactive_note'))
                .fontSize(11)
                .fontColor(this.palette().warning)
                .padding(8)
                .borderRadius(10)
                .backgroundColor(this.palette().warningSoft)
                .border({ width: 1, color: this.palette().warning })
                .width('100%')
            }

            Row({ space: 8 }) {
              Button(this.t('ai_speech_source_follow'))
                .id(CohavoraTestTags.SETTINGS_AI_SPEECH_SOURCE_FOLLOW)
                .layoutWeight(1)
                .height(36)
                .fontSize(12)
                .fontWeight(
                  this.settings.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT
                    ? FontWeight.Bold
                    : FontWeight.Medium
                )
                .fontColor(
                  this.settings.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT
                    ? this.palette().onAccent
                    : this.palette().text
                )
                .backgroundColor(
                  this.settings.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT
                    ? this.palette().accent
                    : this.palette().surfaceAlt
                )
                .borderRadius(999)
                .onClick(() => {
                  this.commitAllPendingAiApiKeys();
                  this.patchSettings((d: UserSettings) => {
                    d.aiSpeechSourceMode = AiSpeechSourceMode.FOLLOW_CHAT;
                  });
                  this.scheduleSpeechModelAutoFetch(120);
                })

              Button(this.t('ai_speech_source_custom'))
                .id(CohavoraTestTags.SETTINGS_AI_SPEECH_SOURCE_CUSTOM)
                .layoutWeight(1)
                .height(36)
                .fontSize(12)
                .fontWeight(
                  this.settings.aiSpeechSourceMode === AiSpeechSourceMode.CUSTOM_PROFILE
                    ? FontWeight.Bold
                    : FontWeight.Medium
                )
                .fontColor(
                  this.settings.aiSpeechSourceMode === AiSpeechSourceMode.CUSTOM_PROFILE
                    ? this.palette().onAccent
                    : this.palette().text
                )
                .backgroundColor(
                  this.settings.aiSpeechSourceMode === AiSpeechSourceMode.CUSTOM_PROFILE
                    ? this.palette().accent
                    : this.palette().surfaceAlt
                )
                .borderRadius(999)
                .onClick(() => {
                  this.commitAllPendingAiApiKeys();
                  this.patchSettings((d: UserSettings) => {
                    d.aiSpeechSourceMode = AiSpeechSourceMode.CUSTOM_PROFILE;
                  });
                  this.scheduleSpeechModelAutoFetch(120);
                })
            }
            .width('100%')

            if (this.settings.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT) {
              Column({ space: 6 }) {
                Text(this.t('ai_speech_follow_card_title'))
                  .fontSize(12.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().text)

                Text(
                  this.currentChatProfile().endpointUrl.trim().length > 0
                    ? this.rootAiSummary()
                    : this.t('ai_speech_inherited_unset')
                )
                  .fontSize(11.5)
                  .fontColor(
                    this.currentChatProfile().endpointUrl.trim().length > 0
                      ? this.palette().accent
                      : this.palette().warning
                  )

                if (resolveSpeechEndpointPreviewUrl(this.currentChatProfile().endpointUrl).length > 0) {
                  Text(
                    SettingsStrings.fmt(
                      'ai_endpoint_preview',
                      this.appLangCode,
                      resolveSpeechEndpointPreviewUrl(this.currentChatProfile().endpointUrl)
                    )
                  )
                    .fontSize(10.5)
                    .fontColor(this.palette().textMuted)
                    .maxLines(1)
                    .textOverflow({ overflow: TextOverflow.Ellipsis })
                }

                Text(
                  isLoopbackAiEndpoint(this.currentChatProfile().endpointUrl)
                    ? this.t('ai_speech_inherited_key_loopback')
                    : (this.effectiveHasChatSecret()
                      ? this.t('ai_speech_inherited_key_ok')
                      : this.t('ai_speech_inherited_key_missing'))
                )
                  .fontSize(11)
                  .fontColor(
                    isLoopbackAiEndpoint(this.currentChatProfile().endpointUrl) || this.effectiveHasChatSecret()
                      ? this.palette().accent
                      : this.palette().danger
                  )

                Text(
                  SettingsStrings.fmt(
                    'ai_speech_follow_model_hint',
                    this.appLangCode,
                    inferDefaultSpeechModel(this.currentChatProfile().endpointUrl)
                  )
                )
                  .fontSize(11)
                  .fontColor(this.palette().textSub)
              }
              .width('100%')
              .padding(10)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .alignItems(HorizontalAlign.Start)

              this.renderSpeechModelSelector()
            }
          }
          .width('100%')
          .padding(this.isHighlightedAiItem('ai_speech_source') ? 8 : 0)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('ai_speech_source') ? this.palette().accentSoft : Color.Transparent)
          .border({
            width: this.isHighlightedAiItem('ai_speech_source') ? 1.5 : 0,
            color: this.isHighlightedAiItem('ai_speech_source') ? this.palette().accent : Color.Transparent
          })

          if (this.settings.aiSpeechSourceMode === AiSpeechSourceMode.CUSTOM_PROFILE) {
            Column({ space: 10 }) {
              // Speech profile switcher + actions
              Row({ space: 8 }) {
                Column({ space: 2 }) {
                  Text(this.t('ai_speech_profile_active_label'))
                    .fontSize(11)
                    .fontColor(this.palette().textMuted)
                  Text(
                    `${this.currentSpeechProfile().name.trim().length > 0 ? this.currentSpeechProfile().name : this.t('ai_profile_default_name')} · ${this.currentSpeechProfile().model.trim().length > 0 ? this.currentSpeechProfile().model : inferDefaultSpeechModel(this.currentSpeechProfile().endpointUrl)}`
                  )
                    .fontSize(13)
                    .fontWeight(FontWeight.Bold)
                    .fontColor(this.palette().text)
                    .maxLines(1)
                    .textOverflow({ overflow: TextOverflow.Ellipsis })
                }
                .layoutWeight(1)
                .alignItems(HorizontalAlign.Start)
                Text('›')
                  .fontSize(18)
                  .fontColor(this.palette().textMuted)
              }
              .width('100%')
              .padding(10)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .border({ width: 1, color: this.palette().border })
              .onClick(() => {
                this.openAiSheet('speech_profile');
              })

              Row({ space: 8 }) {
                Button(`+ ${this.t('ai_profile_new_btn')}`)
                  .layoutWeight(1)
                  .height(32)
                  .fontSize(11.5)
                  .fontColor(this.palette().accent)
                  .backgroundColor(this.palette().accentSoft)
                  .borderRadius(999)
                  .onClick(() => {
                    if (this.callbacks.onCreateProfile !== undefined) {
                      this.createProfileWithOptionalName('speech');
                    } else {
                      this.newProfileNameDraft = '';
                      this.openAiSheet('create_profile_speech');
                    }
                  })
                Button(this.t('ai_profile_dup_btn'))
                  .layoutWeight(1)
                  .height(32)
                  .fontSize(11.5)
                  .fontColor(this.palette().text)
                  .backgroundColor(this.palette().surfaceAlt)
                  .borderRadius(999)
                  .onClick(() => {
                    this.duplicateActiveProfile('speech');
                  })
                Button(this.t('ai_profile_del_btn'))
                  .layoutWeight(1)
                  .height(32)
                  .fontSize(11.5)
                  .fontColor(this.speechProfilesList().length > 1 ? this.palette().danger : this.palette().textMuted)
                  .backgroundColor(
                    this.speechProfilesList().length > 1 ? this.palette().dangerSoft : this.palette().surfaceAlt
                  )
                  .borderRadius(999)
                  .enabled(this.speechProfilesList().length > 1)
                  .onClick(() => {
                    this.pendingDeleteProfileScope = 'speech';
                    this.pendingDeleteProfileId = this.currentSpeechProfile().id;
                    this.pendingDeleteProfileName = this.currentSpeechProfile().name.trim().length > 0
                      ? this.currentSpeechProfile().name
                      : this.t('ai_profile_default_name');
                    this.openAiSheet('confirm_delete_profile');
                  })
              }
              .width('100%')

              // Speech Endpoint
              Column({ space: 4 }) {
                Text(this.t('whisper_url_label'))
                  .fontSize(12)
                  .fontColor(this.palette().textSub)
                TextInput({
                  text: this.currentSpeechProfile().endpointUrl,
                  placeholder: 'https://api.openai.com/v1'
                })
                  .width('100%')
                  .height(42)
                  .borderRadius(12)
                  .backgroundColor(this.palette().surfaceAlt)
                  .fontColor(this.palette().text)
                  .onChange((val: string) => {
                    this.updateActiveSpeechProfile((p: AiSpeechProfile) => {
                      p.endpointUrl = val.slice(0, 2048);
                    });
                  })
                if (
                  this.currentSpeechProfile().endpointUrl.trim().length > 0 &&
                  !isAllowedSpeechEndpointUri(this.currentSpeechProfile().endpointUrl)
                ) {
                  Text(
                    SettingsStrings.fmt(
                      'ai_speech_endpoint_invalid',
                      this.appLangCode,
                      LOCAL_LOOPBACK_OLLAMA_EXAMPLE
                    )
                  )
                    .fontSize(11)
                    .fontColor(this.palette().danger)
                    .width('100%')
                } else if (resolveSpeechEndpointPreviewUrl(this.currentSpeechProfile().endpointUrl).length > 0) {
                  Text(
                    SettingsStrings.fmt(
                      'ai_endpoint_preview',
                      this.appLangCode,
                      resolveSpeechEndpointPreviewUrl(this.currentSpeechProfile().endpointUrl)
                    )
                  )
                    .fontSize(10.5)
                    .fontColor(this.palette().textMuted)
                    .maxLines(1)
                    .textOverflow({ overflow: TextOverflow.Ellipsis })
                    .width('100%')
                }

                if (
                  isSameSpeechOrigin(
                    this.currentChatProfile().endpointUrl,
                    this.currentSpeechProfile().endpointUrl
                  )
                ) {
                  Text(this.t('ai_speech_same_origin_warn'))
                    .fontSize(11)
                    .fontColor(this.palette().warning)
                    .padding(8)
                    .borderRadius(10)
                    .backgroundColor(this.palette().warningSoft)
                    .width('100%')
                }
              }
              .width('100%')
              .alignItems(HorizontalAlign.Start)

              // Non-prefilled Speech Draft Key Editor
              Column({ space: 6 }) {
                Row({ space: 6 }) {
                  Text(this.t('whisper_key_label'))
                    .fontSize(12)
                    .fontWeight(FontWeight.Bold)
                    .fontColor(this.palette().text)
                    .layoutWeight(1)
                  StatusBadgePill({
                    text: this.effectiveHasSpeechSecret()
                      ? (this.currentSpeechProfile().secretPolicy === AiSecretStoragePolicy.ENCRYPTED_STORE
                        ? this.t('ai_key_status_encrypted')
                        : this.t('ai_key_status_session'))
                      : this.t('ai_key_status_empty'),
                    tone: this.effectiveHasSpeechSecret()
                      ? (this.currentSpeechProfile().secretPolicy === AiSecretStoragePolicy.ENCRYPTED_STORE
                        ? StatusBadgeTone.SUCCESS
                        : StatusBadgeTone.WARNING)
                      : StatusBadgeTone.NEUTRAL
                  })
                }
                .width('100%')

                Row({ space: 6 }) {
                  TextInput({
                    text: this.speechApiKeyDraft,
                    placeholder: this.t('ai_key_draft_placeholder')
                  })
                    .layoutWeight(1)
                    .height(40)
                    .type(this.aiSpeechKeyVisible ? InputType.Normal : InputType.Password)
                    .showPasswordIcon(false)
                    .borderRadius(10)
                    .backgroundColor(this.palette().surfaceAlt)
                    .fontColor(this.palette().text)
                    .onChange((val: string) => {
                      this.speechApiKeyDraft = val.slice(0, 4096);
                    })

                  Button(this.aiSpeechKeyVisible ? this.t('ai_key_hide') : this.t('ai_key_show'))
                    .height(34)
                    .fontSize(11)
                    .fontColor(this.palette().text)
                    .backgroundColor(this.palette().surfaceAlt)
                    .borderRadius(999)
                    .onClick(() => {
                      this.aiSpeechKeyVisible = !this.aiSpeechKeyVisible;
                    })

                  PasteButton({
                    icon: PasteIconStyle.LINES,
                    text: PasteDescription.PASTE,
                    buttonType: ButtonType.Capsule
                  })
                    .fontSize(11)
                    .iconSize(13)
                    .fontColor(this.palette().onAccent)
                    .iconColor(this.palette().onAccent)
                    .backgroundColor(this.palette().accent)
                    .padding({ left: 8, right: 8, top: 6, bottom: 6 })
                    .height(34)
                    .onClick((_event: ClickEvent, result: PasteButtonOnClickResult) => {
                      if (result === PasteButtonOnClickResult.SUCCESS) {
                        this.pasteFromClipboardToDraft('speech');
                      }
                    })
                }
                .width('100%')

                if (this.hasInvalidAiKeyChars(this.speechApiKeyDraft)) {
                  Text(this.t('ai_settings_key_invalid_chars'))
                    .fontSize(11)
                    .fontColor(this.palette().danger)
                    .width('100%')
                }

                Row({ space: 8 }) {
                  Button(this.t('ai_key_save_btn'))
                    .layoutWeight(1)
                    .height(34)
                    .fontSize(11.5)
                    .fontWeight(FontWeight.Bold)
                    .fontColor(this.palette().onAccent)
                    .backgroundColor(this.palette().accent)
                    .borderRadius(10)
                    .enabled(
                      this.speechApiKeyDraft.trim().length > 0 && !this.hasInvalidAiKeyChars(this.speechApiKeyDraft)
                    )
                    .onClick(() => {
                      this.saveDraftSecret('speech');
                    })
                  Button(this.t('ai_key_clear_btn'))
                    .layoutWeight(1)
                    .height(34)
                    .fontSize(11.5)
                    .fontColor(this.palette().danger)
                    .backgroundColor(this.palette().dangerSoft)
                    .borderRadius(10)
                    .enabled(this.effectiveHasSpeechSecret() || this.speechApiKeyDraft.trim().length > 0)
                    .onClick(() => {
                      this.clearSavedSecret('speech');
                    })
                }
                .width('100%')

                this.renderKeyEndpointMismatchCard(true)

                Row({ space: 8 }) {
                  Text(this.t('ai_key_storage_title'))
                    .fontSize(12)
                    .fontColor(this.palette().textSub)
                    .layoutWeight(1)
                  Toggle({
                    type: ToggleType.Switch,
                    isOn: this.currentSpeechProfile().secretPolicy === AiSecretStoragePolicy.ENCRYPTED_STORE
                  })
                    .selectedColor(this.palette().accent)
                    .onChange((isEncrypted: boolean) => {
                      const nextPolicy: AiSecretStoragePolicy = isEncrypted
                        ? AiSecretStoragePolicy.ENCRYPTED_STORE
                        : AiSecretStoragePolicy.MEMORY_ONLY;
                      if (this.currentSpeechProfile().secretPolicy !== nextPolicy) {
                        this.changeSecretPolicy('speech', nextPolicy);
                      }
                    })
                }
                .width('100%')
                .alignItems(VerticalAlign.Center)
              }
              .width('100%')

              this.renderSpeechModelSelector()
            }
            .width('100%')
            .padding(this.isHighlightedAiItem('ai_speech_endpoint_key') ? 8 : 0)
            .borderRadius(12)
            .backgroundColor(
              this.isHighlightedAiItem('ai_speech_endpoint_key') ? this.palette().accentSoft : Color.Transparent
            )
            .border({
              width: this.isHighlightedAiItem('ai_speech_endpoint_key') ? 1.5 : 0,
              color: this.isHighlightedAiItem('ai_speech_endpoint_key') ? this.palette().accent : Color.Transparent
            })
          }

          // Speech Probe Button + Result Banner (disabled in SYSTEM-only voice mode)
          Column({ space: 8 }) {
            Button(
              this.effectiveSpeechProbeResult().probing === true
                ? this.t('ai_probing')
                : this.t('ai_speech_probe_btn')
            )
              .id(CohavoraTestTags.SETTINGS_SPEECH_PROBE_BTN)
              .width('100%')
              .height(40)
              .fontSize(12.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().accent)
              .backgroundColor(this.palette().accentSoft)
              .borderRadius(12)
              .opacity(this.settings.aiVoiceInputMode === AiVoiceInputMode.SYSTEM ? 0.45 : 1)
              .enabled(
                this.effectiveSpeechProbeResult().probing !== true &&
                  this.settings.aiVoiceInputMode !== AiVoiceInputMode.SYSTEM
              )
              .onClick(() => {
                this.triggerSpeechProbe();
              })

            this.renderProbeResultBanner(true)
          }
          .width('100%')
          .padding(this.isHighlightedAiItem('ai_speech_probe') ? 8 : 0)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('ai_speech_probe') ? this.palette().accentSoft : Color.Transparent)
          .border({
            width: this.isHighlightedAiItem('ai_speech_probe') ? 1.5 : 0,
            color: this.isHighlightedAiItem('ai_speech_probe') ? this.palette().accent : Color.Transparent
          })
        }
      }
    }

    // 2: Collapsible Advanced ASR & VAD Card
    ListItem() {
      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 10 }) {
          Row({ space: 8 }) {
            Column({ space: 2 }) {
              Text(this.t('ai_speech_adv_toggle_title'))
                .fontSize(13.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
              Text(this.t('ai_speech_adv_toggle_sub'))
                .fontSize(11)
                .fontColor(this.palette().textSub)
            }
            .layoutWeight(1)
            .alignItems(HorizontalAlign.Start)
            Text(this.showAdvancedSpeechParams ? '▾' : '▸')
              .fontSize(16)
              .fontColor(this.palette().accent)
          }
          .id(CohavoraTestTags.SETTINGS_AI_SPEECH_ADVANCED_TOGGLE)
          .width('100%')
          .onClick(() => {
            this.getUIContext().animateTo({ duration: 180, curve: Curve.EaseOut }, () => {
              this.showAdvancedSpeechParams = !this.showAdvancedSpeechParams;
            });
          })

          if (this.showAdvancedSpeechParams) {
            Divider().color(this.palette().border)

            Column({ space: 6 }) {
              Text(this.t('ai_speech_lang_label'))
                .fontSize(12)
                .fontColor(this.palette().textSub)
              SettingsComboBox({
                themeMode: this.themeMode,
                selectedTitle: this.selectedSpeechLanguageTitle(),
                items: this.speechLanguageOptions(),
                onChoose: (id: string) => {
                  this.speechLanguageCustom = id.length === 0;
                  if (id.length > 0) {
                    this.updateActiveSpeechProfile((p: AiSpeechProfile) => { p.language = id; });
                  }
                }
              })
              if (this.selectedSpeechLanguageTitle() === this.t('combo_custom')) {
                TextInput({ text: this.currentSpeechProfile().language, placeholder: 'auto' })
                  .width('100%')
                  .height(38)
                  .borderRadius(10)
                  .backgroundColor(this.palette().surfaceAlt)
                  .fontColor(this.palette().text)
                  .onChange((val: string) => {
                    this.speechLanguageCustom = true;
                  this.updateActiveSpeechProfile((p: AiSpeechProfile) => {
                      p.language = val.slice(0, 24);
                    });
                  })
              }

              Text(this.t('ai_speech_prompt_label'))
                .fontSize(12)
                .fontColor(this.palette().textSub)
              TextInput({
                text: this.currentSpeechProfile().prompt,
                placeholder: this.t('ai_speech_prompt_placeholder')
              })
                .width('100%')
                .height(40)
                .borderRadius(10)
                .backgroundColor(this.palette().surfaceAlt)
                .fontColor(this.palette().text)
                .onChange((val: string) => {
                  this.updateActiveSpeechProfile((p: AiSpeechProfile) => {
                    p.prompt = val.slice(0, 512);
                  });
                })
            }
            .width('100%')
            .padding(this.isAnyHighlightedAiItem(['ai_speech_language', 'ai_speech_advanced']) ? 8 : 0)
            .borderRadius(12)
            .backgroundColor(
              this.isAnyHighlightedAiItem(['ai_speech_language', 'ai_speech_advanced'])
                ? this.palette().accentSoft
                : Color.Transparent
            )
            .border({
              width: this.isAnyHighlightedAiItem(['ai_speech_language', 'ai_speech_advanced']) ? 1.5 : 0,
              color: this.isAnyHighlightedAiItem(['ai_speech_language', 'ai_speech_advanced'])
                ? this.palette().accent
                : Color.Transparent
            })
            .alignItems(HorizontalAlign.Start)

            Divider().color(this.palette().border)

            // VAD Auto Segmentation + Threshold + Silence Delay
            Column({ space: 8 }) {
              Row({ space: 10 }) {
                Column({ space: 2 }) {
                  Text(this.t('ai_vad_switch_title'))
                    .fontSize(13)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(this.palette().text)
                  Text(this.t('ai_vad_switch_sub'))
                    .fontSize(11)
                    .fontColor(this.palette().textSub)
                }
                .layoutWeight(1)
                .alignItems(HorizontalAlign.Start)

                Toggle({
                  type: ToggleType.Switch,
                  isOn: this.settings.aiVadAutoSegment
                })
                  .id(CohavoraTestTags.SETTINGS_AI_VAD_SWITCH)
                  .selectedColor(this.palette().accent)
                  .onChange((v: boolean) => {
                    this.patchSettings((d: UserSettings) => {
                      d.aiVadAutoSegment = v;
                    });
                  })
              }
              .width('100%')

              Column({ space: 2 }) {
                Text(SettingsStrings.fmt('ai_vad_threshold_label', this.appLangCode, this.settings.aiVadThresholdDb))
                  .fontSize(12)
                  .fontColor(this.settings.aiVadAutoSegment ? this.palette().text : this.palette().textMuted)
                Slider({
                  value: Math.max(-70, Math.min(-15, this.settings.aiVadThresholdDb)),
                  min: -70,
                  max: -15,
                  step: 1,
                  style: SliderStyle.OutSet
                })
                  .selectedColor(this.palette().accent)
                  .trackColor(this.palette().surfaceAlt)
                  .blockColor(this.palette().accent)
                  .enabled(this.settings.aiVadAutoSegment)
                  .opacity(this.settings.aiVadAutoSegment ? 1 : 0.45)
                  .onChange((val: number, _mode: SliderChangeMode) => {
                    const nextDb: number = Math.max(-70, Math.min(-15, Math.round(val)));
                    this.patchSettings((d: UserSettings) => {
                      d.aiVadThresholdDb = nextDb;
                    });
                  })
              }
              .width('100%')
              .alignItems(HorizontalAlign.Start)

              Column({ space: 2 }) {
                Text(SettingsStrings.fmt('ai_vad_silence_label', this.appLangCode, this.settings.aiVadSilenceCommitMs))
                  .fontSize(12)
                  .fontColor(this.settings.aiVadAutoSegment ? this.palette().text : this.palette().textMuted)
                Slider({
                  value: Math.max(200, Math.min(3000, this.settings.aiVadSilenceCommitMs)),
                  min: 200,
                  max: 3000,
                  step: 50,
                  style: SliderStyle.OutSet
                })
                  .selectedColor(this.palette().accent)
                  .trackColor(this.palette().surfaceAlt)
                  .blockColor(this.palette().accent)
                  .enabled(this.settings.aiVadAutoSegment)
                  .opacity(this.settings.aiVadAutoSegment ? 1 : 0.45)
                  .onChange((val: number, _mode: SliderChangeMode) => {
                    const nextMs: number = Math.max(200, Math.min(3000, Math.round(val / 50) * 50));
                    this.patchSettings((d: UserSettings) => {
                      d.aiVadSilenceCommitMs = nextMs;
                    });
                  })
              }
              .width('100%')
              .alignItems(HorizontalAlign.Start)
            }
            .width('100%')
            .padding(this.isHighlightedAiItem('ai_vad_segmentation') ? 8 : 0)
            .borderRadius(12)
            .backgroundColor(
              this.isHighlightedAiItem('ai_vad_segmentation') ? this.palette().accentSoft : Color.Transparent
            )
            .border({
              width: this.isHighlightedAiItem('ai_vad_segmentation') ? 1.5 : 0,
              color: this.isHighlightedAiItem('ai_vad_segmentation') ? this.palette().accent : Color.Transparent
            })

            if (this.settings.aiSpeechSourceMode === AiSpeechSourceMode.CUSTOM_PROFILE) {
              Divider().color(this.palette().border)

              Column({ space: 4 }) {
                Text(this.t('ai_custom_headers_label'))
                  .fontSize(12)
                  .fontColor(this.palette().textSub)
                TextArea({
                  text: this.speechCustomHeadersDraft,
                  placeholder: this.t('ai_custom_headers_placeholder')
                })
                  .width('100%')
                  .height(68)
                  .borderRadius(10)
                  .backgroundColor(this.palette().surfaceAlt)
                  .fontColor(this.palette().text)
                  .onChange((val: string) => {
                    this.speechCustomHeadersDraft = val.slice(0, 4096);
                    const invalid: Array<string> = findInvalidCustomHeaderLines(this.speechCustomHeadersDraft);
                    if (invalid.length === 0) {
                      this.lastSyncedSpeechHeadersRaw = this.speechCustomHeadersDraft;
                      this.updateActiveSpeechProfile((p: AiSpeechProfile) => {
                        p.customHeaders = parseCustomHeaders(this.speechCustomHeadersDraft);
                      });
                    }
                  })
                if (findInvalidCustomHeaderLines(this.speechCustomHeadersDraft).length > 0) {
                  Text(
                    SettingsStrings.fmt(
                      'ai_custom_headers_invalid',
                      this.appLangCode,
                      findInvalidCustomHeaderLines(this.speechCustomHeadersDraft).join(', ')
                    )
                  )
                    .fontSize(11)
                    .fontColor(this.palette().danger)
                    .width('100%')
                }
              }
              .width('100%')
              .alignItems(HorizontalAlign.Start)

              Column({ space: 6 }) {
                Row({ space: 10 }) {
                  Column({ space: 4 }) {
                    Text(this.t('ai_settings_timeout_connect_s')).fontSize(11.5).fontColor(this.palette().textSub)
                    TextInput({ text: this.speechConnectTimeoutDraft })
                      .width('100%')
                      .height(40)
                      .type(InputType.Number)
                      .borderRadius(10)
                      .backgroundColor(this.palette().surfaceAlt)
                      .fontColor(this.palette().text)
                      .onChange((val: string) => {
                        this.speechConnectTimeoutDraft = val;
                        const parsed: number = Number(val);
                        if (Number.isFinite(parsed) && parsed >= 1 && parsed <= 120) {
                          this.updateActiveSpeechProfile((p: AiSpeechProfile) => {
                            p.connectTimeoutMs = Math.round(parsed) * 1000;
                          });
                        }
                      })
                  }
                  .layoutWeight(1)
                  .alignItems(HorizontalAlign.Start)

                  Column({ space: 4 }) {
                    Text(this.t('ai_settings_timeout_idle_s')).fontSize(11.5).fontColor(this.palette().textSub)
                    TextInput({ text: this.speechIdleTimeoutDraft })
                      .width('100%')
                      .height(40)
                      .type(InputType.Number)
                      .borderRadius(10)
                      .backgroundColor(this.palette().surfaceAlt)
                      .fontColor(this.palette().text)
                      .onChange((val: string) => {
                        this.speechIdleTimeoutDraft = val;
                        const parsed: number = Number(val);
                        if (Number.isFinite(parsed) && parsed >= 5 && parsed <= 600) {
                          this.updateActiveSpeechProfile((p: AiSpeechProfile) => {
                            p.idleTimeoutMs = Math.round(parsed) * 1000;
                          });
                        }
                      })
                  }
                  .layoutWeight(1)
                  .alignItems(HorizontalAlign.Start)
                }
                .width('100%')

                Text(this.t('ai_timeouts_hint'))
                  .fontSize(10.5)
                  .fontColor(this.palette().textMuted)
                  .width('100%')
              }
              .width('100%')
            }

            Button(this.t('ai_settings_reset_defaults'))
              .width('100%')
              .height(36)
              .fontSize(12)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().text)
              .backgroundColor(this.palette().surfaceAlt)
              .borderRadius(10)
              .onClick(() => {
                this.resetSpeechAdvancedDefaults();
              })
          }
        }
      }
    }
  }

  private speechLanguageOptions(): Array<SettingsChoiceOptionItem> {
    const languages: Array<string> = ['auto', 'zh', 'en', 'ja', 'ko'];
    const language: string = this.currentSpeechProfile().language.trim().toLowerCase();
    const selected: string = this.speechLanguageCustom || languages.indexOf(language) < 0 ? '' : language;
    return languages.concat(['']).map((id: string): SettingsChoiceOptionItem => ({
      id: id,
      title: this.t(id.length === 0 ? 'combo_custom' : 'ai_speech_lang_' + id),
      subtitle: '',
      selected: id === selected,
      badgeText: '',
      badgeTone: StatusBadgeTone.NEUTRAL
    }));
  }

  private selectedSpeechLanguageTitle(): string {
    const selected: SettingsChoiceOptionItem | undefined = this.speechLanguageOptions().find(
      (item: SettingsChoiceOptionItem): boolean => item.selected);
    return selected?.title ?? this.t('combo_custom');
  }

  private translationLanguageChoices(): Array<SettingsChoiceOptionItem> {
    const ids: Array<string> = ['zh', 'en', 'ja', 'ko'];
    const current: string = this.settings.copilotTranslateTargetLang;
    const normalized: string = current === 'zh-CN' ? 'zh' : current;
    const selected: string = this.translationLanguageCustom || ids.indexOf(normalized) < 0 ? '' : normalized;
    return this.settingsChoiceItems(ids.concat(['']),
      ids.map((id: string): string => this.t('ai_speech_lang_' + id)).concat([this.t('combo_custom')]), selected);
  }

  private translationModelChoices(): Array<SettingsChoiceOptionItem> {
    const models: Array<string> = this.suggestedTranslationOverrideModels();
    const current: string = this.settings.translationModelOverride;
    const selected: string = this.translationModelCustom || (current.length > 0 && models.indexOf(current) < 0)
      ? '__custom__' : current;
    return this.settingsChoiceItems([''].concat(models).concat(['__custom__']),
      [this.t('ai_translation_model_inherit')].concat(models).concat([this.t('combo_custom')]), selected);
  }

  @Builder
  private renderAiCopilotTab() {
    // 0: Default Copilot Chat Mode
    ListItem() {
      Column() {
        CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
          Column({ space: 8 }) {
            Text(this.t('ai_chat_mode_label'))
              .fontSize(13)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .width('100%')

            Row({ space: 8 }) {
              Button(this.t('ai_chat_mode_agent'))
                .layoutWeight(1)
                .height(36)
                .fontSize(12)
                .fontWeight(this.settings.aiChatMode === AiChatMode.AGENT ? FontWeight.Bold : FontWeight.Medium)
                .fontColor(this.settings.aiChatMode === AiChatMode.AGENT ? this.palette().onAccent : this.palette().text)
                .backgroundColor(
                  this.settings.aiChatMode === AiChatMode.AGENT ? this.palette().accent : this.palette().surfaceAlt
                )
                .borderRadius(999)
                .onClick(() => {
                  this.patchSettings((d: UserSettings) => {
                    d.aiChatMode = AiChatMode.AGENT;
                  });
                })

              Button(this.t('ai_chat_mode_ask'))
                .layoutWeight(1)
                .height(36)
                .fontSize(12)
                .fontWeight(this.settings.aiChatMode === AiChatMode.ASK ? FontWeight.Bold : FontWeight.Medium)
                .fontColor(this.settings.aiChatMode === AiChatMode.ASK ? this.palette().onAccent : this.palette().text)
                .backgroundColor(
                  this.settings.aiChatMode === AiChatMode.ASK ? this.palette().accent : this.palette().surfaceAlt
                )
                .borderRadius(999)
                .onClick(() => {
                  this.patchSettings((d: UserSettings) => {
                    d.aiChatMode = AiChatMode.ASK;
                  });
                })
            }
            .width('100%')
          }
        }
      }
      .width('100%')
      .borderRadius(18)
      .border({
        width: this.isHighlightedAiItem('ai_chat_mode') ? 2 : 0,
        color: this.isHighlightedAiItem('ai_chat_mode') ? this.palette().accent : Color.Transparent
      })
    }

    // 1: Captions & Live Translation
    ListItem() {
      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 10 }) {
          Row({ space: 8 }) {
            Text(this.t('ai_info_captions_title'))
              .fontSize(13)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .layoutWeight(1)
            this.renderInfoButton('ai_info_captions_title', 'ai_info_captions_body')
          }
          .width('100%')

          Column({ space: 8 }) {
            CohavoraSwitchRow({
              title: this.t('ai_auto_captions_title'),
              isOn: this.settings.copilotAutoCaptions,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.copilotAutoCaptions = v;
                });
              }
            })

            Text(this.t('ai_caption_display_label'))
              .fontSize(12)
              .fontColor(this.palette().textSub)
              .width('100%')

            SettingsComboBox({
              themeMode: this.themeMode,
              selectedTitle: this.settingsChoiceTitle(this.captionDisplayModeChoices()),
              items: this.captionDisplayModeChoices(),
              onChoose: (id: string) => {
                this.patchSettings((d: UserSettings) => { d.captionDisplayMode = id as AiCaptionDisplayMode; });
              }
            })

          }
          .width('100%')
          .padding(this.isAnyHighlightedAiItem(['copilot_captions', 'ai_caption_display_mode']) ? 8 : 0)
          .borderRadius(12)
          .backgroundColor(
            this.isAnyHighlightedAiItem(['copilot_captions', 'ai_caption_display_mode'])
              ? this.palette().accentSoft
              : Color.Transparent
          )
          .border({
            width: this.isAnyHighlightedAiItem(['copilot_captions', 'ai_caption_display_mode']) ? 1.5 : 0,
            color: this.isAnyHighlightedAiItem(['copilot_captions', 'ai_caption_display_mode'])
              ? this.palette().accent
              : Color.Transparent
          })

          Divider().color(this.palette().border)

          Column({ space: 8 }) {
            CohavoraSwitchRow({
              title: this.t('ai_translate_title'),
              isOn: this.settings.copilotTranslateEnabled,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.copilotTranslateEnabled = v;
                });
              }
            })

            SettingsComboBox({
              themeMode: this.themeMode,
              selectedTitle: this.settingsChoiceTitle(this.translationLanguageChoices()),
              items: this.translationLanguageChoices(),
              onChoose: (id: string) => {
                this.translationLanguageCustom = id.length === 0;
                if (id.length > 0) {
                  this.patchSettings((d: UserSettings) => { d.copilotTranslateTargetLang = id; });
                }
              }
            })

            if (this.translationLanguageChoices().some((item: SettingsChoiceOptionItem): boolean =>
              item.selected && item.id.length === 0)) {
              TextInput({
                text: this.settings.copilotTranslateTargetLang,
                placeholder: DEFAULT_TRANSLATION_TARGET_LANGUAGE
              })
                .width('100%')
                .height(38)
                .borderRadius(10)
                .backgroundColor(this.palette().surfaceAlt)
                .fontColor(this.palette().text)
                .onChange((val: string) => {
                  this.translationLanguageCustom = true;
                  this.patchSettings((d: UserSettings) => { d.copilotTranslateTargetLang = val.slice(0, 16); });
                })
            }
          }
          .width('100%')
          .padding(this.isAnyHighlightedAiItem(['copilot_translate', 'ai_translation_config']) ? 8 : 0)
          .borderRadius(12)
          .backgroundColor(
            this.isAnyHighlightedAiItem(['copilot_translate', 'ai_translation_config'])
              ? this.palette().accentSoft
              : Color.Transparent
          )
          .border({
            width: this.isAnyHighlightedAiItem(['copilot_translate', 'ai_translation_config']) ? 1.5 : 0,
            color: this.isAnyHighlightedAiItem(['copilot_translate', 'ai_translation_config'])
              ? this.palette().accent
              : Color.Transparent
          })

          Divider().color(this.palette().border)

          Column({ space: 8 }) {
            CohavoraSwitchRow({
              title: this.t('ai_settings_prefer_room_agent'),
              subtitle: this.t('ai_settings_prefer_room_agent_desc'),
              isOn: this.settings.aiPreferRoomAgentTranslation,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.aiPreferRoomAgentTranslation = v;
                  d.translationWorkingMode = v
                    ? AiTranslationWorkingMode.ROOM_AGENT_IF_AVAILABLE
                    : AiTranslationWorkingMode.LOCAL_ONLY;
                });
              }
            })

            Text(this.t('ai_translation_mode_label'))
              .fontSize(12)
              .fontColor(this.palette().textSub)
              .width('100%')

            Row({ space: 8 }) {
              Button(this.t('ai_translation_mode_room'))
                .layoutWeight(1)
                .height(34)
                .fontSize(11)
                .fontColor(
                  this.settings.translationWorkingMode === AiTranslationWorkingMode.ROOM_AGENT_IF_AVAILABLE
                    ? this.palette().onAccent
                    : this.palette().text
                )
                .backgroundColor(
                  this.settings.translationWorkingMode === AiTranslationWorkingMode.ROOM_AGENT_IF_AVAILABLE
                    ? this.palette().accent
                    : this.palette().surfaceAlt
                )
                .borderRadius(10)
                .onClick(() => {
                  this.patchSettings((d: UserSettings) => {
                    d.translationWorkingMode = AiTranslationWorkingMode.ROOM_AGENT_IF_AVAILABLE;
                    d.aiPreferRoomAgentTranslation = true;
                  });
                })

              Button(this.t('ai_translation_mode_local'))
                .layoutWeight(1)
                .height(34)
                .fontSize(11)
                .fontColor(
                  this.settings.translationWorkingMode === AiTranslationWorkingMode.LOCAL_ONLY
                    ? this.palette().onAccent
                    : this.palette().text
                )
                .backgroundColor(
                  this.settings.translationWorkingMode === AiTranslationWorkingMode.LOCAL_ONLY
                    ? this.palette().accent
                    : this.palette().surfaceAlt
                )
                .borderRadius(10)
                .onClick(() => {
                  this.patchSettings((d: UserSettings) => {
                    d.translationWorkingMode = AiTranslationWorkingMode.LOCAL_ONLY;
                    d.aiPreferRoomAgentTranslation = false;
                  });
                })
            }
            .width('100%')

            CohavoraSwitchRow({
              title: this.t('ai_translation_local_mic_title'),
              subtitle: this.t('ai_translation_local_mic_sub'),
              isOn: this.settings.translationIncludeLocalMic,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.translationIncludeLocalMic = v;
                });
              }
            })
          }
          .width('100%')
          .padding(this.isAnyHighlightedAiItem(['ai_translation_mode', 'ai_translation_config']) ? 8 : 0)
          .borderRadius(12)
          .backgroundColor(
            this.isAnyHighlightedAiItem(['ai_translation_mode', 'ai_translation_config'])
              ? this.palette().accentSoft
              : Color.Transparent
          )
          .border({
            width: this.isAnyHighlightedAiItem(['ai_translation_mode', 'ai_translation_config']) ? 1.5 : 0,
            color: this.isAnyHighlightedAiItem(['ai_translation_mode', 'ai_translation_config'])
              ? this.palette().accent
              : Color.Transparent
          })
        }
      }
    }

    // 2: Collapsible Advanced Translation Override
    ListItem() {
      Column() {
        CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
          Column({ space: 10 }) {
            Row({ space: 8 }) {
              Column({ space: 2 }) {
                Text(this.t('ai_translation_adv_toggle_title'))
                  .fontSize(13.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().text)
                Text(this.t('ai_translation_adv_toggle_sub'))
                  .fontSize(11)
                  .fontColor(this.palette().textSub)
              }
              .layoutWeight(1)
              .alignItems(HorizontalAlign.Start)
              Text(this.showAdvancedTranslationParams ? '▾' : '▸')
                .fontSize(16)
                .fontColor(this.palette().accent)
            }
            .id(CohavoraTestTags.SETTINGS_AI_TRANSLATION_ADVANCED_TOGGLE)
            .width('100%')
            .onClick(() => {
              this.getUIContext().animateTo({ duration: 180, curve: Curve.EaseOut }, () => {
                this.showAdvancedTranslationParams = !this.showAdvancedTranslationParams;
              });
            })

            if (this.showAdvancedTranslationParams) {
              Divider().color(this.palette().border)

              Row({ space: 8 }) {
                Column({ space: 2 }) {
                  Text(this.t('ai_translation_profile_label'))
                    .fontSize(11.5)
                    .fontColor(this.palette().textSub)
                  Text(this.selectedTranslationProfileTitle())
                    .fontSize(13)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(this.palette().text)
                }
                .layoutWeight(1)
                .alignItems(HorizontalAlign.Start)
                Text('›')
                  .fontSize(18)
                  .fontColor(this.palette().textMuted)
              }
              .width('100%')
              .padding(10)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .border({ width: 1, color: this.palette().border })
              .onClick(() => {
                this.openAiSheet('translation_profile');
              })

              Column({ space: 6 }) {
                Text(this.t('ai_translation_model_override_label'))
                  .fontSize(11.5)
                  .fontColor(this.palette().textSub)
                SettingsComboBox({
                  themeMode: this.themeMode,
                  selectedTitle: this.settingsChoiceTitle(this.translationModelChoices()),
                  items: this.translationModelChoices(),
                  onChoose: (id: string) => {
                    this.translationModelCustom = id === '__custom__';
                    if (!this.translationModelCustom) {
                      this.patchSettings((d: UserSettings) => { d.translationModelOverride = id; });
                    }
                  }
                })

                if (this.translationModelChoices().some((item: SettingsChoiceOptionItem): boolean =>
                  item.selected && item.id === '__custom__')) {
                  TextInput({
                    text: this.settings.translationModelOverride,
                    placeholder: this.currentChatProfile().model
                  })
                    .width('100%')
                    .height(40)
                    .borderRadius(10)
                    .backgroundColor(this.palette().surfaceAlt)
                    .fontColor(this.palette().text)
                    .onChange((val: string) => {
                      this.translationModelCustom = true;
                      this.patchSettings((d: UserSettings) => { d.translationModelOverride = val.slice(0, 160); });
                    })
                }
              }
              .width('100%')
              .alignItems(HorizontalAlign.Start)

              Column({ space: 4 }) {
                Text(this.t('ai_translation_prompt_label'))
                  .fontSize(11.5)
                  .fontColor(this.palette().textSub)
                TextArea({
                  text: this.settings.translationSystemPrompt,
                  placeholder: this.t('ai_translation_prompt_placeholder')
                })
                  .width('100%')
                  .height(74)
                  .borderRadius(10)
                  .backgroundColor(this.palette().surfaceAlt)
                  .fontColor(this.palette().text)
                  .onChange((val: string) => {
                    this.patchSettings((d: UserSettings) => {
                      d.translationSystemPrompt = val.slice(0, 4096);
                    });
                  })
              }
              .width('100%')
              .alignItems(HorizontalAlign.Start)

              Button(this.t('ai_settings_reset_defaults'))
                .width('100%')
                .height(36)
                .fontSize(12)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().text)
                .backgroundColor(this.palette().surfaceAlt)
                .borderRadius(10)
                .onClick(() => {
                  this.resetTranslationOverrideDefaults();
                })
            }
          }
        }
      }
      .width('100%')
      .borderRadius(18)
      .border({
        width: this.isHighlightedAiItem('ai_translation_override') ? 2 : 0,
        color: this.isHighlightedAiItem('ai_translation_override') ? this.palette().accent : Color.Transparent
      })
    }

    // 3: Minutes, Permissions & Clear History
    ListItem() {
      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 8 }) {
          Row({ space: 8 }) {
            Text(this.t('ai_permissions_section'))
              .fontSize(13)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .layoutWeight(1)
            this.renderInfoButton('ai_info_tools_title', 'ai_info_tools_body')
          }
          .width('100%')

          Column() {
            CohavoraSwitchRow({
              title: this.t('ai_auto_minutes_title'),
              isOn: this.settings.copilotAutoMinutes,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.copilotAutoMinutes = v;
                });
              }
            })
          }
          .width('100%')
          .padding(this.isHighlightedAiItem('copilot_minutes') ? 6 : 0)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('copilot_minutes') ? this.palette().accentSoft : Color.Transparent)

          Divider().color(this.palette().border)

          Column() {
            CohavoraSwitchRow({
              title: this.t('ai_allow_actions_title'),
              isOn: this.settings.copilotAllowActions,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.copilotAllowActions = v;
                });
              }
            })
          }
          .width('100%')
          .padding(this.isHighlightedAiItem('ai_allow_actions') ? 6 : 0)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('ai_allow_actions') ? this.palette().accentSoft : Color.Transparent)

          Divider().color(this.palette().border)

          Column() {
            CohavoraSwitchRow({
              title: this.t('ai_allow_account_tools_title'),
              isOn: this.settings.copilotAllowAccountTools,
              onToggle: (v: boolean) => {
                this.patchSettings((d: UserSettings) => {
                  d.copilotAllowAccountTools = v;
                });
              }
            })
          }
          .width('100%')
          .padding(this.isHighlightedAiItem('ai_allow_directory') ? 6 : 0)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('ai_allow_directory') ? this.palette().accentSoft : Color.Transparent)

          Divider().color(this.palette().border)

          CohavoraOutlineButton({
            label: this.t('ai_minutes_history_btn'),
            onAction: () => {
              this.callbacks.onOpenAiMinutesHistory();
            }
          })

          Column() {
            CohavoraOutlineButton({
              label: this.t('ai_clear_history_btn'),
              danger: true,
              btnTag: CohavoraTestTags.SETTINGS_AI_CLEAR_HISTORY_BTN,
              onAction: () => {
                this.openAiSheet('confirm_clear_history');
              }
            })
          }
          .width('100%')
          .padding(this.isHighlightedAiItem('ai_clear_history') ? 6 : 0)
          .borderRadius(12)
          .backgroundColor(this.isHighlightedAiItem('ai_clear_history') ? this.palette().accentSoft : Color.Transparent)
          .border({
            width: this.isHighlightedAiItem('ai_clear_history') ? 1.5 : 0,
            color: this.isHighlightedAiItem('ai_clear_history') ? this.palette().accent : Color.Transparent
          })
        }
      }
    }
  }

  private selectedTranslationProfileTitle(): string {
    const id: string = (this.settings.translationProfileId ?? '').trim();
    if (id.length === 0) {
      return this.t('ai_translation_follow_chat');
    }
    const list: Array<AiAgentProfile> = this.chatProfilesList();
    for (let i: number = 0; i < list.length; i++) {
      if (list[i].id === id) {
        return this.chatProfileTitle(list[i], i);
      }
    }
    return this.t('ai_translation_follow_chat');
  }

  @Builder
  private renderAiActiveSheet() {
    Column({ space: 12 }) {
      if (this.aiActiveSheetKind === 'chat_preset') {
        Text(this.t('ai_preset_picker_title'))
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .width('100%')

        AiProviderPresetsRepeatListV2({
          themeMode: this.themeMode,
          items: this.buildChatPresetItems(),
          onChoose: (presetId: string) => {
            const preset: AiChatProviderPreset | null = findChatProviderPresetById(presetId);
            if (preset !== null) {
              this.applyChatProviderPreset(preset);
            }
          }
        })
      } else if (this.aiActiveSheetKind === 'speech_preset') {
        Text(this.t('ai_speech_preset_picker_title'))
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .width('100%')

        AiProviderPresetsRepeatListV2({
          themeMode: this.themeMode,
          items: this.buildSpeechPresetItems(),
          onChoose: (presetId: string) => {
            const preset: AiSpeechProviderPreset | null = findSpeechProviderPresetById(presetId);
            if (preset !== null) {
              this.applySpeechProviderPreset(preset);
            }
          }
        })
      } else if (this.aiActiveSheetKind === 'chat_profile' || this.aiActiveSheetKind === 'speech_profile') {
        Text(
          this.aiActiveSheetKind === 'chat_profile'
            ? this.t('ai_profile_picker_title')
            : this.t('ai_speech_profile_picker_title')
        )
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .width('100%')

        AiProfilesRepeatListV2({
          themeMode: this.themeMode,
          appLangCode: this.appLangCode,
          items: this.buildProfileOptionItems(this.aiActiveSheetKind === 'chat_profile' ? 'chat' : 'speech'),
          onSelectProfile: (profileId: string) => {
            const scope: AiSettingsProfileScope = this.aiActiveSheetKind === 'chat_profile' ? 'chat' : 'speech';
            this.selectProfileById(scope, profileId);
            this.closeAiSheet();
          },
          onDeleteProfile: (profileId: string) => {
            const scope: AiSettingsProfileScope = this.aiActiveSheetKind === 'chat_profile' ? 'chat' : 'speech';
            this.pendingDeleteProfileScope = scope;
            this.pendingDeleteProfileId = profileId;
            this.pendingDeleteProfileName = profileId;
            this.aiActiveSheetKind = 'confirm_delete_profile';
          }
        })
      } else if (this.aiActiveSheetKind === 'protocol') {
        Text(this.t('ai_protocol_picker_title'))
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .width('100%')

        AiSettingsChoicesRepeatListV2({
          themeMode: this.themeMode,
          items: this.buildProtocolChoiceItems(),
          onChoose: (id: string) => {
            this.updateActiveChatProfile((p: AiAgentProfile) => {
              p.protocol = id as AiProtocolDialect;
            });
            this.closeAiSheet();
          }
        })
      } else if (this.aiActiveSheetKind === 'reasoning') {
        Text(this.t('ai_reasoning_picker_title'))
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .width('100%')

        AiSettingsChoicesRepeatListV2({
          themeMode: this.themeMode,
          items: this.buildReasoningChoiceItems(),
          onChoose: (id: string) => {
            this.updateActiveChatProfile((p: AiAgentProfile) => {
              p.reasoningEffort = id as AiReasoningEffort;
            });
            this.closeAiSheet();
          }
        })
      } else if (this.aiActiveSheetKind === 'translation_profile') {
        Text(this.t('ai_translation_profile_picker_title'))
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .width('100%')

        AiSettingsChoicesRepeatListV2({
          themeMode: this.themeMode,
          items: this.buildTranslationProfileChoiceItems(),
          onChoose: (id: string) => {
            this.patchSettings((d: UserSettings) => {
              d.translationProfileId = id;
            });
            this.closeAiSheet();
          }
        })
      } else if (this.aiActiveSheetKind === 'chat_model') {
        Text(SettingsStrings.fmt('ai_model_picker_title', this.appLangCode, this.aiModelsCount))
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .width('100%')

        TextInput({ text: this.aiModelFilter, placeholder: this.t('ai_filter_placeholder') })
          .width('100%')
          .height(40)
          .borderRadius(10)
          .backgroundColor(this.palette().surfaceAlt)
          .fontColor(this.palette().text)
          .onChange((val: string) => {
            this.aiModelFilter = val;
            this.syncAiModelOptions();
          })

        if (this.aiModelFilter.trim().length > 0 && this.aiModelsCount === 0) {
          Button(SettingsStrings.fmt('ai_model_custom_use', this.appLangCode, this.aiModelFilter.trim()))
            .width('100%')
            .height(38)
            .fontSize(12)
            .fontColor(this.palette().onAccent)
            .backgroundColor(this.palette().accent)
            .borderRadius(10)
            .onClick(() => {
              const customId: string = this.aiModelFilter.trim();
              const caps: AiModelCapabilities = this.capabilitiesForModel(customId);
              this.updateActiveChatProfile((p: AiAgentProfile) => {
                p.model = customId;
                p.supportsVision = caps.visionSupport === AiCapabilitySupport.SUPPORTED;
                p.supportsReasoning = caps.reasoningSupport === AiCapabilitySupport.SUPPORTED;
              });
              this.closeAiSheet();
            })
        }

        SettingsAiModelsRepeatListV2({
          themeMode: this.themeMode,
          appLangCode: this.appLangCode,
          items: this.aiModelsSnapshot,
          onChoose: (modelId: string) => {
            const caps: AiModelCapabilities = this.capabilitiesForModel(modelId);
            this.updateActiveChatProfile((p: AiAgentProfile) => {
              p.model = modelId;
              p.supportsVision = caps.visionSupport === AiCapabilitySupport.SUPPORTED;
              p.supportsReasoning = caps.reasoningSupport === AiCapabilitySupport.SUPPORTED;
            });
            this.closeAiSheet();
          }
        })
      } else if (this.aiActiveSheetKind === 'speech_model') {
        Row({ space: 8 }) {
          Text(this.t('ai_speech_model_picker_title'))
            .fontSize(16)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .layoutWeight(1)

          Button(this.fetchingSpeechModels ? this.t('ai_fetching') : this.t('ai_fetch_models'))
            .height(30)
            .fontSize(11)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().accent)
            .backgroundColor(this.palette().accentSoft)
            .borderRadius(999)
            .enabled(!this.fetchingSpeechModels)
            .onClick(() => {
              this.fetchSpeechModelsNow(false);
            })
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        TextInput({ text: this.aiSpeechModelFilter, placeholder: this.t('ai_filter_placeholder') })
          .width('100%')
          .height(40)
          .borderRadius(10)
          .backgroundColor(this.palette().surfaceAlt)
          .fontColor(this.palette().text)
          .onChange((val: string) => {
            this.aiSpeechModelFilter = val;
          })

        if (this.aiSpeechModelFilter.trim().length > 0) {
          Button(SettingsStrings.fmt('ai_model_custom_use', this.appLangCode, this.aiSpeechModelFilter.trim()))
            .width('100%')
            .height(38)
            .fontSize(12)
            .fontColor(this.palette().onAccent)
            .backgroundColor(this.palette().accent)
            .borderRadius(10)
            .onClick(() => {
              const customId: string = this.aiSpeechModelFilter.trim();
              this.updateActiveSpeechProfile((p: AiSpeechProfile) => {
                p.model = customId;
              });
              this.closeAiSheet();
            })
        } else {
          Row({ space: 10 }) {
            Column({ space: 2 }) {
              Text(
                SettingsStrings.fmt(
                  'ai_speech_picker_auto_title',
                  this.appLangCode,
                  inferDefaultSpeechModel(this.effectiveSpeechEndpoint())
                )
              )
                .fontSize(13)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
              Text(this.t('ai_speech_picker_auto_sub'))
                .fontSize(11)
                .fontColor(this.palette().textSub)
            }
            .layoutWeight(1)
            .alignItems(HorizontalAlign.Start)

            if (this.currentSpeechProfile().model.trim().length === 0) {
              StatusBadgePill({
                text: this.t('ai_badge_current'),
                tone: StatusBadgeTone.ACCENT
              })
            }
          }
          .width('100%')
          .padding(10)
          .borderRadius(12)
          .backgroundColor(
            this.currentSpeechProfile().model.trim().length === 0
              ? this.palette().accentSoft
              : this.palette().surfaceAlt
          )
          .border({
            width: 1,
            color: this.currentSpeechProfile().model.trim().length === 0
              ? this.palette().accent
              : this.palette().border
          })
          .onClick(() => {
            this.updateActiveSpeechProfile((p: AiSpeechProfile) => {
              p.model = '';
            });
            this.closeAiSheet();
          })
        }

        SettingsAiModelsRepeatListV2({
          themeMode: this.themeMode,
          appLangCode: this.appLangCode,
          items: this.buildSpeechModelItems(),
          onChoose: (modelId: string) => {
            this.updateActiveSpeechProfile((p: AiSpeechProfile) => {
              p.model = modelId;
            });
            this.closeAiSheet();
          }
        })
      } else if (this.aiActiveSheetKind === 'create_profile_chat' || this.aiActiveSheetKind === 'create_profile_speech') {
        Text(this.t('ai_profile_new_title'))
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .width('100%')
        Text(this.t('ai_profile_new_desc'))
          .fontSize(12)
          .fontColor(this.palette().textSub)
          .width('100%')
        TextInput({
          text: this.newProfileNameDraft,
          placeholder: this.t('ai_profile_name_placeholder')
        })
          .width('100%')
          .height(42)
          .borderRadius(10)
          .backgroundColor(this.palette().surfaceAlt)
          .fontColor(this.palette().text)
          .onChange((val: string) => {
            this.newProfileNameDraft = val.slice(0, 48);
          })
        Row({ space: 10 }) {
          Button(this.t('common_cancel'))
            .layoutWeight(1)
            .height(40)
            .fontColor(this.palette().text)
            .backgroundColor(this.palette().surfaceAlt)
            .borderRadius(10)
            .onClick(() => {
              this.closeAiSheet();
            })
          Button(this.t('common_confirm'))
            .layoutWeight(1)
            .height(40)
            .fontColor(this.palette().onAccent)
            .backgroundColor(this.palette().accent)
            .borderRadius(10)
            .onClick(() => {
              const scope: AiSettingsProfileScope = this.aiActiveSheetKind === 'create_profile_chat' ? 'chat' : 'speech';
              this.createProfileWithOptionalName(scope, this.newProfileNameDraft);
              this.closeAiSheet();
            })
        }
        .width('100%')
      } else if (this.aiActiveSheetKind === 'confirm_delete_profile') {
        Text(this.t('ai_profile_del_title'))
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().danger)
          .width('100%')
        Text(SettingsStrings.fmt('ai_profile_del_desc', this.appLangCode, this.pendingDeleteProfileName))
          .fontSize(12.5)
          .fontColor(this.palette().textSub)
          .width('100%')
        Row({ space: 10 }) {
          Button(this.t('common_cancel'))
            .layoutWeight(1)
            .height(40)
            .fontColor(this.palette().text)
            .backgroundColor(this.palette().surfaceAlt)
            .borderRadius(10)
            .onClick(() => {
              this.closeAiSheet();
            })
          Button(this.t('ai_profile_del_btn'))
            .layoutWeight(1)
            .height(40)
            .fontColor(this.palette().onAccent)
            .backgroundColor(this.palette().danger)
            .borderRadius(10)
            .onClick(() => {
              this.confirmDeleteProfile(this.pendingDeleteProfileScope, this.pendingDeleteProfileId);
              this.closeAiSheet();
            })
        }
        .width('100%')
      } else if (this.aiActiveSheetKind === 'confirm_clear_history') {
        Text(this.t('ai_clear_history_title'))
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().danger)
          .width('100%')
        Text(this.t('ai_clear_history_desc'))
          .fontSize(12.5)
          .fontColor(this.palette().textSub)
          .width('100%')
        Row({ space: 10 }) {
          Button(this.t('common_cancel'))
            .layoutWeight(1)
            .height(40)
            .fontColor(this.palette().text)
            .backgroundColor(this.palette().surfaceAlt)
            .borderRadius(10)
            .onClick(() => {
              this.closeAiSheet();
            })
          Button(this.t('common_clear'))
            .layoutWeight(1)
            .height(40)
            .fontColor(this.palette().onAccent)
            .backgroundColor(this.palette().danger)
            .borderRadius(10)
            .onClick(() => {
              this.triggerClearAiHistory();
            })
        }
        .width('100%')
      } else if (this.aiActiveSheetKind === 'logout_choice') {
        Text(this.t('logout_sheet_title'))
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .width('100%')
        Text(this.t('logout_sheet_desc'))
          .fontSize(12.5)
          .lineHeight(18)
          .fontColor(this.palette().textSub)
          .width('100%')
        CohavoraPrimaryButton({
          label: this.t('logout_keep_biometric_btn'),
          btnTag: 'cohavora_settings_logout_keep_bio_btn',
          onAction: () => {
            this.closeAiSheet();
            this.callbacks.onLogoutWithChoice?.(0);
          }
        })
        CohavoraOutlineButton({
          label: this.t('logout_wipe_all_btn'),
          danger: true,
          btnTag: 'cohavora_settings_logout_wipe_btn',
          onAction: () => {
            this.closeAiSheet();
            if (this.callbacks.onLogoutWithChoice !== undefined) {
              this.callbacks.onLogoutWithChoice(1);
            } else {
              this.callbacks.onLogout();
            }
          }
        })
        CohavoraOutlineButton({
          label: this.t('common_cancel'),
          onAction: () => {
            this.closeAiSheet();
          }
        })
      } else if (this.aiActiveSheetKind === 'custom_theme_share') {
        Text(this.t('fx_custom_sheet_title'))
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .width('100%')
        Text(this.t('fx_custom_sheet_desc'))
          .fontSize(12)
          .lineHeight(17)
          .fontColor(this.palette().textSub)
          .width('100%')
        Row({ space: 8 }) {
          TextInput({
            text: this.customThemeShareDraft,
            placeholder: this.t('fx_custom_code_placeholder')
          })
            .id('cohavora_settings_fx_share_input')
            .layoutWeight(1)
            .height(42)
            .borderRadius(10)
            .backgroundColor(this.palette().surfaceAlt)
            .fontColor(this.palette().text)
            .onChange((val: string) => {
              this.customThemeShareDraft = val.slice(0, 16384);
              if (this.customThemeErrorText.length > 0) {
                this.customThemeErrorText = '';
              }
            })

          PasteButton({
            icon: PasteIconStyle.LINES,
            text: PasteDescription.PASTE,
            buttonType: ButtonType.Capsule
          })
            .fontSize(11.5)
            .iconSize(13)
            .fontColor(this.palette().onAccent)
            .iconColor(this.palette().onAccent)
            .backgroundColor(this.palette().accent)
            .padding({ left: 10, right: 10, top: 6, bottom: 6 })
            .height(36)
            .onClick((_event: ClickEvent, result: PasteButtonOnClickResult) => {
              if (result === PasteButtonOnClickResult.SUCCESS) {
                this.pasteCustomThemeShareCode();
              }
            })
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        if (this.customThemeErrorText.length > 0) {
          Text(this.customThemeErrorText)
            .fontSize(11.5)
            .fontColor(this.palette().danger)
            .width('100%')
        }

        Row({ space: 10 }) {
          Button(this.t('common_cancel'))
            .layoutWeight(1)
            .height(40)
            .fontColor(this.palette().text)
            .backgroundColor(this.palette().surfaceAlt)
            .borderRadius(10)
            .onClick(() => {
              this.closeAiSheet();
            })
          Button(this.t('fx_custom_apply'))
            .id('cohavora_settings_fx_apply_code_btn')
            .layoutWeight(1)
            .height(40)
            .fontColor(this.palette().onAccent)
            .backgroundColor(this.palette().accent)
            .borderRadius(10)
            .onClick(() => {
              this.applyCustomThemeShareCode(this.customThemeShareDraft);
            })
        }
        .width('100%')
      }
    }
    .width('100%')
    .padding({ left: 16, right: 16, top: 8, bottom: 24 })
  }

  @Builder
  private renderAiAssistantSubPage() {
    Column({ space: 10 }) {
      Column({ space: 8 }) {
        if (this.isReturningToCaller()) {
          Text(this.t('ai_back_to_caller_hint'))
            .fontSize(11.5)
            .fontColor(this.palette().accent)
            .padding({ left: 10, right: 10, top: 6, bottom: 6 })
            .borderRadius(10)
            .backgroundColor(this.palette().accentSoft)
            .width('100%')
        }

        this.renderReadinessSummaryCard()

        Row({ space: 6 }) {
          this.renderAiSubTabChip('config', 'ai_subtab_config', CohavoraTestTags.SETTINGS_AI_TAB_CONFIG)
          this.renderAiSubTabChip('speech', 'ai_subtab_speech', CohavoraTestTags.SETTINGS_AI_TAB_SPEECH)
          this.renderAiSubTabChip('copilot', 'ai_subtab_copilot', CohavoraTestTags.SETTINGS_AI_TAB_COPILOT)
        }
        .width('100%')
      }
      .width('100%')
      .padding({ left: 16, right: 16, top: 10 })

      List({ space: 12, scroller: this.aiListScroller }) {
        if (this.aiSubTab === 'config') {
          this.renderAiConfigTab()
        } else if (this.aiSubTab === 'speech') {
          this.renderAiSpeechTab()
        } else {
          this.renderAiCopilotTab()
        }
      }
      .width('100%')
      .layoutWeight(1)
      .padding({ left: 16, right: 16 })
      .contentEndOffset(this.effectiveBottomInsetVp())
      .scrollBar(BarState.Off)
      .edgeEffect(EdgeEffect.Spring)
    }
    .width('100%')
    .height('100%')
  }

  private capabilitiesBitmaskSummary(k: KernelCapabilitySummary): string {
    let mask: number = 0;
    if (k.supportsAudio) mask |= 1;
    if (k.supportsVideo) mask |= 2;
    if (k.supportsScreenShare) mask |= 4;
    if (k.supportsDataChannel) mask |= 8;
    if (k.supportsE2ee) mask |= 16;
    if (k.supportsWhiteboard) mask |= 32;
    if (k.supportsVirtualBackground) mask |= 64;
    if (k.avcodecOhosAvailable) mask |= 128;
    return `0x${mask.toString(16).padStart(2, '0').toUpperCase()}`;
  }

  @Builder
  private renderAboutDiagnosticsSubPage() {
    Column({ space: 12 }) {
      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 8 }) {
          Text(this.t('about_version_section'))
            .fontSize(13.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
          Text(`Cohavora HarmonyOS NEXT v${this.appVersion}`)
            .fontSize(14)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().accent)
          Text(`${deviceInfo.brand} ${deviceInfo.marketName} (${deviceInfo.productModel})`)
            .fontSize(11.5)
            .fontColor(this.palette().textSub)

          if (this.updateState.phase === AppUpdateCheckPhase.DOWNLOADING) {
            Progress({
              value: this.updateState.downloadProgressPct ?? 0,
              total: 100,
              type: ProgressType.Linear
            })
              .width('100%')
              .color(this.palette().accent)
            Row({ space: 8 }) {
              Text(SettingsStrings.fmt('update_downloading_inline', this.appLangCode, this.updateState.downloadProgressPct ?? 0))
                .fontSize(12)
                .fontColor(this.palette().textSub)
                .layoutWeight(1)
              Button(this.t('update_cancel_btn'))
                .height(30)
                .fontSize(11)
                .fontColor(this.palette().danger)
                .backgroundColor(this.palette().dangerSoft)
                .borderRadius(999)
                .onClick(() => {
                  this.callbacks.onCancelUpdate();
                })
            }
            .width('100%')
          } else if (
            this.updateState.phase === AppUpdateCheckPhase.AVAILABLE ||
            this.updateState.phase === AppUpdateCheckPhase.READY_TO_INSTALL
          ) {
            CohavoraPrimaryButton({
              label: this.updateState.phase === AppUpdateCheckPhase.READY_TO_INSTALL
                ? this.t('update_install_btn')
                : this.t('update_download_btn'),
              onAction: () => {
                this.callbacks.onTriggerUpdateAction();
              }
            })
          }

          CohavoraOutlineButton({
            label: this.t('check_update_btn'),
            onAction: () => {
              this.callbacks.onCheckUpdate();
            }
          })
        }
        .width('100%')
        .alignItems(HorizontalAlign.Start)
      }

      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 8 }) {
          Row() {
            Text(this.t('kernel_section'))
              .fontSize(13.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
            Button(this.t('reprobe_btn'))
              .height(30)
              .borderRadius(999)
              .fontSize(11)
              .fontColor(this.palette().accent)
              .backgroundColor(this.palette().accentSoft)
              .onClick(() => {
                this.probeHardwareAndKernel();
                this.refreshDiagEvidence();
              })
          }
          .width('100%')
          .justifyContent(FlexAlign.SpaceBetween)

          if (this.kernelSummary !== null) {
            Row() {
              Text('Kernel ABI').fontSize(12).fontColor(this.palette().textSub)
              Text(`v${this.kernelSummary.abiVersion} (${this.kernelSummary.abiTag})`).fontSize(12).fontColor(this.palette().text)
            }
            .width('100%')
            .justifyContent(FlexAlign.SpaceBetween)

            Row() {
              Text('Business ABI').fontSize(12).fontColor(this.palette().textSub)
              Text(`v${this.kernelSummary.businessAbiVersion} (${this.kernelSummary.businessAbiTag})`)
                .fontSize(12)
                .fontColor(this.palette().text)
            }
            .width('100%')
            .justifyContent(FlexAlign.SpaceBetween)

            Row() {
              Text('Capabilities Bitmask').fontSize(12).fontColor(this.palette().textSub)
              Text(this.capabilitiesBitmaskSummary(this.kernelSummary))
                .fontSize(12)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().accent)
            }
            .width('100%')
            .justifyContent(FlexAlign.SpaceBetween)

            Row({ space: 8 }) {
              Text('Video Policy').fontSize(12).fontColor(this.palette().textSub)
              Text(`${this.codecShortLabel(this.settings.videoCodecPreference)} · ${this.encoderShortLabel(this.settings.videoEncoderMode)} (HW=${this.kernelSummary.avcodecOhosAvailable})`)
                .fontSize(12)
                .fontColor(this.palette().text)
                .layoutWeight(1)
                .textAlign(TextAlign.End)
            }
            .width('100%')

            Row({ space: 8 }) {
              Text('Encoders').fontSize(12).fontColor(this.palette().textSub)
              Text(this.kernelSummary.videoEncoderSummary)
                .fontSize(11.5)
                .fontColor(this.palette().text)
                .layoutWeight(1)
                .textAlign(TextAlign.End)
            }
            .width('100%')

            Row({ space: 8 }) {
              Text('Decoders').fontSize(12).fontColor(this.palette().textSub)
              Text(this.kernelSummary.videoDecoderSummary)
                .fontSize(11.5)
                .fontColor(this.palette().text)
                .layoutWeight(1)
                .textAlign(TextAlign.End)
            }
            .width('100%')
          } else {
            Text('libcohavora_ohos_napi.so unavailable in current host')
              .fontSize(12)
              .fontColor(this.palette().warning)
          }

          Row({ space: 8 }) {
            Column() {
              CohavoraOutlineButton({
                label: this.t('diag_copy_btn'),
                onAction: () => {
                  this.copyDiagnosticsReport();
                }
              })
            }
            .layoutWeight(1)

            Column() {
              CohavoraPrimaryButton({
                label: this.t('diag_export_btn'),
                onAction: () => {
                  this.callbacks.onExportDiagnostics();
                }
              })
            }
            .layoutWeight(1)
          }
          .width('100%')
        }
      }

      CohavoraCard({ cardPadding: 14, cardRadius: 18 }) {
        Column({ space: 8 }) {
          Text(SettingsStrings.fmt('diag_events_section', this.appLangCode, this.diagEventsCount))
            .fontSize(13)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .width('100%')

          if (this.diagEventsCount === 0) {
            Text(this.t('diag_no_events'))
              .fontSize(12)
              .fontColor(this.palette().textMuted)
              .width('100%')
          } else {
            SettingsDiagEventsRepeatListV2({
              themeMode: this.themeMode,
              appLangCode: this.appLangCode,
              records: this.diagEventsSnapshot
            })
          }
        }
      }
    }
    .width('100%')
  }

  @Builder
  private renderDetailPane() {
    Column({ space: 0 }) {
      this.renderSubPageTopBar()

      if (this.resolvedDetailPage() === SettingsPage.AiAssistant) {
        Column() {
          this.renderAiAssistantSubPage()
        }
        .width('100%')
        .layoutWeight(1)
      } else {
        Scroll(this.subPageScroller) {
          Column({ space: 12 }) {
            if (this.resolvedDetailPage() === SettingsPage.Profile) {
              this.renderProfileSubPage()
            } else if (this.resolvedDetailPage() === SettingsPage.General) {
              this.renderGeneralSubPage()
            } else if (this.resolvedDetailPage() === SettingsPage.AudioVideo) {
              this.renderAudioVideoSubPage()
            } else if (this.resolvedDetailPage() === SettingsPage.ShareProtection) {
              this.renderShareProtectionSubPage()
            } else if (this.resolvedDetailPage() === SettingsPage.SecurityPrivacy) {
              this.renderSecurityPrivacySubPage()
            } else if (this.resolvedDetailPage() === SettingsPage.AboutDiagnostics) {
              this.renderAboutDiagnosticsSubPage()
            }
          }
          .width('100%')
          .padding({
            left: 16,
            right: 16,
            top: 12,
            bottom: this.effectiveBottomInsetVp()
          })
        }
        .width('100%')
        .layoutWeight(1)
        .scrollBar(BarState.Off)
        .edgeEffect(EdgeEffect.Spring)
      }
    }
    .width('100%')
    .height('100%')
  }

  private appearanceLabel(mode: AppearanceMode): string {
    if (mode === AppearanceMode.SYSTEM) {
      return this.t('appearance_system');
    }
    if (mode === AppearanceMode.OBSIDIAN) {
      return this.t('appearance_obsidian');
    }
    if (mode === AppearanceMode.BUSINESS_LIGHT) {
      return this.t('appearance_light');
    }
    return this.t('appearance_teal');
  }

  private languageLabel(lang: AppLanguage): string {
    if (lang === AppLanguage.SYSTEM) {
      return this.t('language_system');
    }
    return AppLocale.endonymForCode(lang);
  }

  private languageSubtitle(lang: AppLanguage): string {
    if (lang === AppLanguage.ZH_CN) {
      return this.t('language_zh_sub');
    }
    if (lang === AppLanguage.EN_US) {
      return this.t('language_en_sub');
    }
    if (lang === AppLanguage.SYSTEM) {
      return this.t('language_system_sub');
    }
    return AppLocale.englishNameForCode(lang);
  }

  private encoderModeTitle(mode: VideoEncoderMode): string {
    if (mode === VideoEncoderMode.HARDWARE_FIRST) {
      return this.t('enc_avcodec');
    }
    if (mode === VideoEncoderMode.SOFTWARE_ONLY) {
      return this.t('enc_software');
    }
    return this.t('enc_auto');
  }

  private codecPrefTitle(pref: VideoCodecPreference): string {
    if (pref === VideoCodecPreference.H264) {
      return this.t('codec_h264_title');
    }
    if (pref === VideoCodecPreference.H265) {
      return this.t('codec_h265_title');
    }
    if (pref === VideoCodecPreference.VP8) {
      return this.t('codec_vp8_title');
    }
    if (pref === VideoCodecPreference.VP9) {
      return this.t('codec_vp9_title');
    }
    if (pref === VideoCodecPreference.AV1) {
      return this.t('codec_av1_title');
    }
    return this.t('codec_auto_title');
  }

  private codecPrefDesc(pref: VideoCodecPreference): string {
    if (pref === VideoCodecPreference.H264) {
      return this.t('codec_h264_desc');
    }
    if (pref === VideoCodecPreference.H265) {
      return this.t('codec_h265_desc');
    }
    if (pref === VideoCodecPreference.VP8) {
      return this.t('codec_vp8_desc');
    }
    if (pref === VideoCodecPreference.VP9) {
      return this.t('codec_vp9_desc');
    }
    if (pref === VideoCodecPreference.AV1) {
      return this.t('codec_av1_desc');
    }
    return this.t('codec_auto_desc');
  }

  private encoderShortLabel(mode: VideoEncoderMode): string {
    if (mode === VideoEncoderMode.HARDWARE_FIRST) {
      return 'ohos_avcodec';
    }
    if (mode === VideoEncoderMode.SOFTWARE_ONLY) {
      return 'software';
    }
    return 'auto';
  }

  private codecShortLabel(pref: VideoCodecPreference): string {
    if (pref === VideoCodecPreference.H264) {
      return 'H.264';
    }
    if (pref === VideoCodecPreference.H265) {
      return 'H.265';
    }
    if (pref === VideoCodecPreference.VP8) {
      return 'VP8';
    }
    if (pref === VideoCodecPreference.VP9) {
      return 'VP9';
    }
    if (pref === VideoCodecPreference.AV1) {
      return 'AV1';
    }
    return 'Auto';
  }

  build() {
    Stack() {
      EffectBackground({
        scene: EffectScene.FULL_WINDOW,
        input: this.effectInput,
        phase: (this.isTabActive && !this.aiSheetVisible) ? EffectState.IDLE : EffectState.SUSPENDED
      })
      Column() {
        if (this.statusToast.length > 0) {
          Row() {
            Text(this.statusToast)
              .fontSize(12)
              .fontColor(this.palette().accent)
              .layoutWeight(1)
            Text('✕')
              .fontSize(12)
              .fontColor(this.palette().textMuted)
              .onClick(() => {
                this.statusToast = '';
              })
          }
          .width('100%')
          .padding({ left: 16, right: 16, top: 6, bottom: 6 })
          .backgroundColor(this.palette().accentSoft)
        }

        if (this.isWideLayout) {
          Row() {
            Column() {
              this.renderRootPane()
            }
            .width('38%')
            .height('100%')

            Column()
              .width(1)
              .height('100%')
              .backgroundColor(this.palette().border)

            Column() {
              this.renderDetailPane()
            }
            .layoutWeight(1)
            .height('100%')
          }
          .width('100%')
          .layoutWeight(1)
        } else {
          Stack() {
            if (this.currentPage === SettingsPage.Root) {
              Column() {
                this.renderRootPane()
              }
              .width('100%')
              .height('100%')
              .transition(
                TransitionEffect.OPACITY
                  .combine(TransitionEffect.translate({ x: -24 }))
                  .animation({ duration: 180, curve: Curve.EaseOut })
              )
            } else {
              Column() {
                this.renderDetailPane()
              }
              .width('100%')
              .height('100%')
              .transition(
                TransitionEffect.OPACITY
                  .combine(TransitionEffect.translate({ x: 36 }))
                  .animation({ duration: 180, curve: Curve.EaseOut })
              )
            }
          }
          .width('100%')
          .layoutWeight(1)
        }
      }
      .width('100%')
      .height('100%')

      if (this.infoDialogTitle.length > 0) {
        this.renderAiInfoDialogOverlay()
      }
    }
    .id('cohavora_settings_screen')
    .width('100%')
    .height('100%')
    .backgroundColor(this.palette().bg)
    .onTouch((event: TouchEvent) => this.effectInput.handle(event))
    .onSizeChange((_oldSize: SizeOptions, newSize: SizeOptions) => {
      const widthVp: number = Number(newSize.width);
      if (widthVp > 0) {
        const nextWide: boolean = widthVp >= 600 || this.isExpandedLayout;
        if (nextWide !== this.isWideLayout) {
          this.isWideLayout = nextWide;
          this.notifySubPageState();
        }
      }
    })
    .bindSheet($$this.aiSheetVisible, this.renderAiActiveSheet(), {
      height: SheetSize.FIT_CONTENT,
      dragBar: true,
      showClose: true,
      backgroundColor: this.palette().surface,
      onDisappear: () => {
        this.aiSheetVisible = false;
        this.aiActiveSheetKind = '';
      }
    })
  }
}
