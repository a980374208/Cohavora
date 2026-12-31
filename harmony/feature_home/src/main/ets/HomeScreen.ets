// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { abilityAccessCtrl, common, Permissions } from '@kit.AbilityKit';
import { pasteboard } from '@kit.BasicServicesKit';
import {
  APP_LANGUAGE_STORAGE_KEY,
  ActiveSessionInfo,
  AiChatMode,
  AppearanceMode,
  AppLocale,
  AppStrings,
  CohavoraLazyDataSource,
  ContactUser,
  CopilotContextChipKind,
  CopilotFollowupUi,
  CopilotConversationUiState,
  CopilotImageAttachment,
  CopilotMessageUi,
  CopilotPendingActionUi,
  CopilotSlashCommand,
  MeetingRecordItem,
  MeetingScheduleCatalog,
  SavedMeetingMinutesItem,
  ScheduledMeetingItem,
  UserSettings,
  VoiceInputPhase,
  VoiceInputTarget,
  VoiceInputUiState,
  buildRepeatVirtualScrollOptions,
  contactDisplayName,
  createDefaultUserSettings,
  createEmptyMeetingCatalog,
  createIdleCopilotConversationState,
  createIdleVoiceInputState,
  isScheduledMeetingE2eeEnabled,
  resolveScheduledMeetingE2eeConfirmed
} from 'core_model';
import {
  AvatarCircle,
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_EFFECT_KEY,
  COHAVORA_IS_EXPANDED_LAYOUT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraCard,
  CohavoraHeroCard,
  EffectBackground, EffectInput, EffectScene, EffectState,
  CohavoraOutlineButton,
  CohavoraPalette,
  CohavoraPrimaryButton,
  CohavoraSwitchRow,
  CohavoraTestTags,
  CopilotChatPanel,
  StatusBadgePill,
  CohavoraComboBox,
  CohavoraComboOptionItem,
  StatusBadgeTone,
  cardAltGlass,
  cardGlass,
  controlPillGlass,
  effectiveGlassBorder,
  isSimpleEffectMode,
  paletteForMode,
  topBarGradientColors
} from 'core_designsystem';
import { HomeStrings } from './HomeStrings';
import {
  HomeActiveSheet,
  HomeCallbacks,
  HomeCountSyncListener,
  ScheduleDraft,
  ScheduledMeetingChanges,
  scheduleChanges,
  activeSessionKey,
  activeSessionSameContent,
  createDefaultHomeCallbacks,
  historyRecordKey,
  historyRecordSameContent,
  isValidE2eeAsciiKey,
  normalizeMeetingCodeInput,
  scheduleItemKey,
  scheduleItemSameContent
} from './HomeTypes';
import { MeetingHistoryDelegate, ScheduleMeetingDelegate } from './ScheduleMeetingDelegate';
import {
  HomeMinutesHistoryDelegate,
  sameSavedMinutesItem,
  savedMinutesKey
} from './mvd/HomeCopilotDelegates';

const HOME_SHEET_WIRELESS_SHARE: string = 'wireless_share';

@Component
export struct HomeAssistantEntryCard {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop pendingCount: number = 0;
  @Prop busy: boolean = false;
  @Prop messageCount: number = 0;
  @Prop inMeetingPaused: boolean = false;
  onOpen: () => void = () => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private badgeText(): string {
    if (this.pendingCount > 0) {
      return HomeStrings.fmt('assistant_status_pending', this.appLangCode, this.pendingCount);
    }
    if (this.busy) {
      return HomeStrings.tr('assistant_status_busy', this.appLangCode);
    }
    if (this.messageCount > 0) {
      return HomeStrings.fmt('assistant_status_msgs', this.appLangCode, this.messageCount);
    }
    return HomeStrings.tr('assistant_status_open', this.appLangCode);
  }

  private badgeTone(): StatusBadgeTone {
    if (this.pendingCount > 0) {
      return StatusBadgeTone.WARNING;
    }
    return StatusBadgeTone.ACCENT;
  }

  build() {
    Column() {
      CohavoraCard({ cardPadding: 14, cardRadius: 16 }) {
        Row({ space: 10 }) {
          Stack({ alignContent: Alignment.Center }) {
            Circle({ width: 34, height: 34 })
              .fill(this.palette().accentSoft)
              .accessibilityLevel('no')
            SymbolGlyph($r('sys.symbol.wand_and_stars'))
              .fontSize(18)
              .fontColor([this.palette().accent])
              .accessibilityLevel('no')
          }
          .width(34)
          .height(34)

          Column({ space: 3 }) {
            Text(HomeStrings.tr('assistant_card_title', this.appLangCode))
              .fontSize(14)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
            Text(
              this.inMeetingPaused
                ? HomeStrings.tr('assistant_paused_in_meeting', this.appLangCode)
                : HomeStrings.tr('assistant_card_subtitle', this.appLangCode)
            )
              .fontSize(11.5)
              .lineHeight(16)
              .fontColor(this.palette().textSub)
              .maxLines(2)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
          }
          .layoutWeight(1)
          .alignItems(HorizontalAlign.Start)

          StatusBadgePill({
            text: this.badgeText(),
            tone: this.badgeTone()
          })
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)
      }
    }
    .id(CohavoraTestTags.HOME_ASSISTANT_ENTRY_CARD)
    .width('100%')
    .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.98 })
    .onClick(() => {
      this.onOpen();
    })
  }
}

@ComponentV2
struct HomeMinutesRepeatListV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param effectMode: string = 'nebula';
  @Param panelOpacityDelta: number = 0;
  @Param items: Array<SavedMeetingMinutesItem> = [];
  @Event onOpenDetail: (id: string) => void = (_id: string) => {};

  build() {
    List({ space: 8 }) {
      Repeat<SavedMeetingMinutesItem>(this.items)
        .each((ri: RepeatItem<SavedMeetingMinutesItem>) => {
          ListItem() {
            HomeMinutesHistoryDelegate({
              themeMode: this.themeMode,
              effectMode: this.effectMode,
              panelOpacityDelta: this.panelOpacityDelta,
              itemId: ri.item.id,
              meetingTitle: ri.item.meetingTitle,
              createdAtMs: ri.item.createdAtMs,
              summary: ri.item.summary,
              source: ri.item.source,
              onOpenDetail: (id: string) => {
                this.onOpenDetail(id);
              }
            })
          }
        })
        .key((item: SavedMeetingMinutesItem) => savedMinutesKey(item))
        .virtualScroll(buildRepeatVirtualScrollOptions(this.items.length, true))
    }
    .width('100%')
    .height(360)
    .cachedCount(4)
  }
}

@Component({ freezeWhenInactive: true })
export struct HomeScreen {
  private effectInput: EffectInput = new EffectInput();
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'nebula';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();
  @StorageLink(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;
  @StorageLink(COHAVORA_BOTTOM_INSET_VP_KEY) bottomAvoidInsetVp: number = 0;
  @StorageLink(COHAVORA_IS_EXPANDED_LAYOUT_KEY) expandedWindow: boolean = false;

  @Prop isTabActive: boolean = true;
  @Prop displayName: string = '';
  @Prop accountLabel: string = '';
  @Prop profileEmail: string = '';
  @Prop profilePhone: string = '';
  @Prop profileSignature: string = '';
  @Prop userMeetingCode: string = '';
  @Prop serverUrl: string = '';
  @Prop @Watch('onCatalogPropChanged') catalog: MeetingScheduleCatalog = createEmptyMeetingCatalog();
  scheduleDataSource: CohavoraLazyDataSource<ScheduledMeetingItem> =
    new CohavoraLazyDataSource<ScheduledMeetingItem>();
  historyDataSource: CohavoraLazyDataSource<MeetingRecordItem> =
    new CohavoraLazyDataSource<MeetingRecordItem>();
  contactsDataSource: CohavoraLazyDataSource<ContactUser> =
    new CohavoraLazyDataSource<ContactUser>();
  @Prop activeMeetingId: string = '';
  @Prop activeMeetingNumber: string = '';
  @Prop activeMeetingTitle: string = '';
  @Prop hasActiveMeeting: boolean = false;
  @Prop bottomNavInsetVp: number = 0;
  @Prop catalogLoading: boolean = false;
  @Prop actionBusy: boolean = false;
  @Prop userSettings: UserSettings = createDefaultUserSettings();
  @Prop savedE2eeKey: string = '';
  @Prop copilotMessages: Array<CopilotMessageUi> = [];
  @Prop copilotBusy: boolean = false;
  @Prop copilotConversationState: CopilotConversationUiState = createIdleCopilotConversationState();
  @Prop copilotEndpointConfigured: boolean = false;
  @Prop copilotProfileSummary: string = '';
  @Prop copilotPendingImages: Array<CopilotImageAttachment> = [];
  @Prop voiceInputState: VoiceInputUiState = createIdleVoiceInputState();
  @Prop copilotSlashCommands: Array<CopilotSlashCommand> = [];
  @Prop copilotQuickPromptHints: Array<string> = [];
  @Prop @Watch('onSavedMinutesPropChanged') savedMinutesList: Array<SavedMeetingMinutesItem> = [];
  @Prop @Watch('onOpenMinutesHistorySignalChanged') openMinutesHistorySignal: number = 0;
  @Prop @Watch('onReopenCopilotNonceChanged') reopenCopilotNonce: number = 0;
  @Prop externalJoinPrefillCode: string = '';
  @Prop @Watch('onExternalJoinPrefillNonceChanged') externalJoinPrefillNonce: number = 0;
  @Prop @Watch('onActiveSessionsPropChanged') activeSessions: Array<ActiveSessionInfo> = [];
  @Prop activeSessionsLoading: boolean = false;
  @Prop revokingSessionId: string = '';
  @Prop isGuestSession: boolean = false;
  @Prop isLocalOnlyGuest: boolean = false;
  callbacks: HomeCallbacks = createDefaultHomeCallbacks();

  onJoinMeetingAndShare: (
    meetingCode: string,
    password: string,
    micOn: boolean,
    e2eeEnabled: boolean,
    e2eeKey: string
  ) => void = (
    _code: string,
    _pwd: string,
    _micOn: boolean,
    _e2eeEnabled: boolean,
    _e2eeKey: string
  ) => {};
  onStartInstantShareMeeting: (
    micOn: boolean,
    e2eeEnabled: boolean,
    e2eeKey: string
  ) => void = (_micOn: boolean, _e2eeEnabled: boolean, _e2eeKey: string) => {};

  onSendCopilotPrompt: ((text: string, chips: Array<CopilotContextChipKind>) => void) | undefined = undefined;
  onSendCopilotFollowup: ((followup: CopilotFollowupUi) => void) | undefined = undefined;
  onChangeCopilotChatMode: ((mode: AiChatMode) => void) | undefined = undefined;
  onToggleCopilotE2eeAuth: ((authorized: boolean) => void) | undefined = undefined;
  onCreateCopilotSession: (() => void) | undefined = undefined;
  onSwitchCopilotSession: ((sessionId: string) => void) | undefined = undefined;
  onRenameCopilotSession: ((sessionId: string, newTitle: string) => void) | undefined = undefined;
  onDeleteCopilotSession: ((sessionId: string) => void) | undefined = undefined;
  onExportCopilotMarkdown: (() => void) | undefined = undefined;
  onRetryCopilotLastTurn: (() => void) | undefined = undefined;
  onRegenerateCopilotMessage: ((messageId: string) => void) | undefined = undefined;
  onEditAndResendCopilotMessage: (
    (messageId: string, newText: string, chips: Array<CopilotContextChipKind>) => void
  ) | undefined = undefined;
  onToggleCopilotChip: ((chip: CopilotContextChipKind) => void) | undefined = undefined;
  onCopilotSlashCommand: ((command: CopilotSlashCommand) => void) | undefined = undefined;
  onOpenAiSettings: ((subTab?: 'config' | 'speech' | 'copilot', highlightId?: string) => void) | undefined = undefined;
  onPickCopilotImages: (() => void) | undefined = undefined;
  onRemovePendingCopilotImage: ((id: string) => void) | undefined = undefined;
  onToggleCopilotVoiceInput: (() => void) | undefined = undefined;
  onCancelCopilotVoiceInput: (() => void) | undefined = undefined;
  onClearCopilotVoiceInputError: (() => void) | undefined = undefined;

  savedMinutesDataSource: CohavoraLazyDataSource<SavedMeetingMinutesItem> =
    new CohavoraLazyDataSource<SavedMeetingMinutesItem>();
  activeSessionsDataSource: CohavoraLazyDataSource<ActiveSessionInfo> =
    new CohavoraLazyDataSource<ActiveSessionInfo>();

  @State scheduleCount: number = 0;
  @State historyCount: number = 0;
  @State savedMinutesCount: number = 0;
  @State activeSessionsCount: number = 0;
  @State savedMinutesSnapshot: Array<SavedMeetingMinutesItem> = [];
  @State inspectedMinutes: SavedMeetingMinutesItem | null = null;
  @State isWideLayout: boolean = false;
  @State toastText: string = '';

  @State sheetVisible: boolean = false;
  @State activeSheet: HomeActiveSheet | string = HomeActiveSheet.NONE;

  @State joinCodeDraft: string = '';
  @State joinPasswordDraft: string = '';
  @State joinMicOn: boolean = true;
  @State joinCamOn: boolean = false;
  @State joinE2eeOn: boolean = false;
  @State joinE2eeKeyDraft: string = '';
  @State joinDirectExpanded: boolean = false;
  @State joinDirectUrlDraft: string = 'ws://127.0.0.1:7880';
  @State joinDirectTokenDraft: string = '';
  @State joinErrorText: string = '';

  @State wsCodeDraft: string = '';
  @State wsPasswordDraft: string = '';
  @State wsMicOn: boolean = true;
  @State wsE2eeOn: boolean = false;
  @State wsE2eeKeyDraft: string = '';
  @State wsErrorText: string = '';

  @State scheduleTitleDraft: string = '';
  @State scheduleCustomDelay: boolean = false;
  @State scheduleCustomDuration: boolean = false;
  @State scheduleDelayMinDraft: string = '30';
  @State scheduleDurationMinDraft: string = '45';
  @State schedulePasswordDraft: string = '';
  @State scheduleE2eeOn: boolean = false;
  @State editingScheduleE2eeConfirmed: boolean | null = null;
  @State scheduleRepeatType: string = 'None';
  @State selectedInviteeIds: Array<string> = [];
  @State editingMeetingId: string = '';
  private initialSchedule: ScheduleDraft | null = null;
  @State scheduleErrorText: string = '';

  @State profileNickDraft: string = '';
  @State profileEmailDraft: string = '';
  @State profilePhoneDraft: string = '';
  @State profileSignatureDraft: string = '';
  @State profileSaveError: string = '';
  @State profileSaving: boolean = false;

  @State inspectedMeeting: ScheduledMeetingItem | null = null;
  @State inspectedRecord: MeetingRecordItem | null = null;
  @State detailConfirmCancel: boolean = false;
  @State passwordPromptMeeting: ScheduledMeetingItem | null = null;
  @State scheduledPasswordDraft: string = '';
  @State scheduledPasswordError: string = '';

  private scheduleListener: HomeCountSyncListener | null = null;
  private historyListener: HomeCountSyncListener | null = null;
  private activeSessionsListener: HomeCountSyncListener | null = null;
  private lastHandledReopenCopilotNonce: number = 0;
  private lastHandledExternalJoinPrefillNonce: number = 0;

  aboutToAppear(): void {
    this.scheduleListener = new HomeCountSyncListener(() => {
      this.scheduleCount = this.scheduleDataSource.totalCount();
    });
    this.historyListener = new HomeCountSyncListener(() => {
      this.historyCount = this.historyDataSource.totalCount();
    });
    this.activeSessionsListener = new HomeCountSyncListener(() => {
      this.activeSessionsCount = this.activeSessionsDataSource.totalCount();
    });
    this.scheduleDataSource.registerDataChangeListener(this.scheduleListener);
    this.historyDataSource.registerDataChangeListener(this.historyListener);
    this.activeSessionsDataSource.registerDataChangeListener(this.activeSessionsListener);

    this.syncFallbackCatalogIfNeeded();
    this.scheduleCount = this.scheduleDataSource.totalCount();
    this.historyCount = this.historyDataSource.totalCount();
    this.syncMinutesDataSource();
    this.syncActiveSessionsDataSource();
    this.lastHandledReopenCopilotNonce = this.reopenCopilotNonce;
    if (
      this.externalJoinPrefillNonce > 0 &&
      this.externalJoinPrefillNonce !== this.lastHandledExternalJoinPrefillNonce &&
      this.externalJoinPrefillCode.trim().length > 0
    ) {
      this.lastHandledExternalJoinPrefillNonce = this.externalJoinPrefillNonce;
      this.openExternalPrefilledJoinSheet(this.externalJoinPrefillCode);
    }
  }

  onExternalJoinPrefillNonceChanged(): void {
    if (
      this.externalJoinPrefillNonce > 0 &&
      this.externalJoinPrefillNonce !== this.lastHandledExternalJoinPrefillNonce &&
      this.externalJoinPrefillCode.trim().length > 0
    ) {
      this.lastHandledExternalJoinPrefillNonce = this.externalJoinPrefillNonce;
      this.openExternalPrefilledJoinSheet(this.externalJoinPrefillCode);
    }
  }

  onReopenCopilotNonceChanged(): void {
    if (this.reopenCopilotNonce > 0 && this.reopenCopilotNonce !== this.lastHandledReopenCopilotNonce) {
      this.lastHandledReopenCopilotNonce = this.reopenCopilotNonce;
      this.openAiCopilotSheet();
    }
  }

  onSavedMinutesPropChanged(): void {
    this.syncMinutesDataSource();
  }

  onOpenMinutesHistorySignalChanged(): void {
    if (this.openMinutesHistorySignal > 0) {
      this.openMinutesHistorySheet();
    }
  }

  onActiveSessionsPropChanged(): void {
    this.syncActiveSessionsDataSource();
  }

  private syncActiveSessionsDataSource(): void {
    this.activeSessionsDataSource.updateItems(
      this.activeSessions,
      activeSessionKey,
      activeSessionSameContent
    );
    this.activeSessionsCount = this.activeSessionsDataSource.totalCount();
  }

  private syncMinutesDataSource(): void {
    this.savedMinutesDataSource.updateItems(
      this.savedMinutesList,
      savedMinutesKey,
      sameSavedMinutesItem
    );
    this.savedMinutesSnapshot = this.savedMinutesDataSource.getAllSnapshot();
    this.savedMinutesCount = this.savedMinutesSnapshot.length;
    if (this.inspectedMinutes !== null) {
      let found: SavedMeetingMinutesItem | null = null;
      for (let i: number = 0; i < this.savedMinutesList.length; i++) {
        if (this.savedMinutesList[i].id === this.inspectedMinutes.id) {
          found = this.savedMinutesList[i];
          break;
        }
      }
      this.inspectedMinutes = found;
    }
  }

  private openAiCopilotSheet(): void {
    this.activeSheet = HomeActiveSheet.AI_COPILOT;
    this.sheetVisible = true;
  }

  private openMinutesHistorySheet(): void {
    this.inspectedMinutes = null;
    this.activeSheet = HomeActiveSheet.MINUTES_HISTORY;
    this.sheetVisible = true;
  }

  private onlineSessionsCount(): number {
    let count: number = 0;
    for (let i: number = 0; i < this.activeSessions.length; i++) {
      const item: ActiveSessionInfo = this.activeSessions[i];
      if (item.isCurrent || item.online) {
        count++;
      }
    }
    return count;
  }

  private openActiveSessionsSheet(): void {
    if (this.isGuestSession) {
      return;
    }
    this.syncActiveSessionsDataSource();
    this.activeSheet = HomeActiveSheet.ACTIVE_SESSIONS;
    this.sheetVisible = true;
    this.callbacks.onRefreshActiveSessions?.();
  }

  private formatBulletListText(items: Array<string>): string {
    if (items.length === 0) {
      return '-';
    }
    const out: Array<string> = [];
    for (let i: number = 0; i < items.length; i++) {
      out.push(`• ${items[i]}`);
    }
    return out.join('\n');
  }

  private resolvedEndpointConfigured(): boolean {
    return this.copilotEndpointConfigured;
  }

  private resolvedCopilotConversationState(): CopilotConversationUiState {
    if (
      this.copilotConversationState.activeSessionId.length > 0 ||
      this.copilotConversationState.sessions.length > 0
    ) {
      return this.copilotConversationState;
    }
    return {
      sessions: this.copilotConversationState.sessions,
      activeSessionId: this.copilotConversationState.activeSessionId,
      activeSessionTitle: this.copilotConversationState.activeSessionTitle,
      chatMode: this.userSettings.aiChatMode,
      streaming: this.copilotBusy || this.copilotConversationState.streaming,
      e2eeAuthorized: this.copilotConversationState.e2eeAuthorized,
      canRetryLastTurn: this.copilotConversationState.canRetryLastTurn,
      followupSuggestions: this.copilotConversationState.followupSuggestions,
      activeChips: this.copilotConversationState.activeChips,
      statusText: this.copilotConversationState.statusText
    };
  }

  private countPendingCopilotActions(): number {
    let total: number = 0;
    for (let i: number = 0; i < this.copilotMessages.length; i++) {
      const msg: CopilotMessageUi = this.copilotMessages[i];
      if (msg.pendingActions !== undefined && msg.pendingActions.length > 0) {
        for (let j: number = 0; j < msg.pendingActions.length; j++) {
          const act: CopilotPendingActionUi = msg.pendingActions[j];
          if (act.status === 'pending') {
            total += 1;
          }
        }
      }
    }
    return total;
  }

  private exportLobbyCopilotMarkdownFallback(): void {
    const lines: Array<string> = [`# ${this.t('copilot_lobby_title')}`];
    for (let i: number = 0; i < this.copilotMessages.length; i++) {
      const m: CopilotMessageUi = this.copilotMessages[i];
      const speaker: string = m.role === 'user'
        ? this.t('copilot_user_label')
        : (m.role === 'error' ? this.t('copilot_error_label') : this.t('copilot_assistant_label'));
      lines.push('');
      lines.push(`## ${speaker}`);
      if (m.content.trim().length > 0) {
        lines.push(m.content);
      }
    }
    this.copyPlainText(lines.join('\n'), this.t('minutes_export_btn'));
  }

  aboutToDisappear(): void {
    this.cancelLobbyVoiceInputIfActive();
    if (this.scheduleListener !== null) {
      this.scheduleDataSource.unregisterDataChangeListener(this.scheduleListener);
      this.scheduleListener = null;
    }
    if (this.historyListener !== null) {
      this.historyDataSource.unregisterDataChangeListener(this.historyListener);
      this.historyListener = null;
    }
    if (this.activeSessionsListener !== null) {
      this.activeSessionsDataSource.unregisterDataChangeListener(this.activeSessionsListener);
      this.activeSessionsListener = null;
    }
  }

  onCatalogPropChanged(): void {
    this.syncFallbackCatalogIfNeeded();
  }

  private syncFallbackCatalogIfNeeded(): void {
    if (this.scheduleDataSource.totalCount() === 0 && this.catalog.upcomingMeetings.length > 0) {
      this.scheduleDataSource.updateItems(
        this.catalog.upcomingMeetings,
        scheduleItemKey,
        scheduleItemSameContent
      );
    }
    if (this.historyDataSource.totalCount() === 0 && this.catalog.meetingRecords.length > 0) {
      this.historyDataSource.updateItems(
        this.catalog.meetingRecords,
        historyRecordKey,
        historyRecordSameContent
      );
    }
    this.scheduleCount = this.scheduleDataSource.totalCount();
    this.historyCount = this.historyDataSource.totalCount();
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private t(key: string): string {
    return HomeStrings.tr(key, this.appLangCode);
  }

  private effectiveBottomInsetVp(): number {
    return Math.max(this.bottomNavInsetVp, this.bottomAvoidInsetVp, 84);
  }

  private copyPlainText(text: string, toastMsg: string): void {
    try {
      const pasteData: pasteboard.PasteData = pasteboard.createData(
        pasteboard.MIMETYPE_TEXT_PLAIN,
        text
      );
      try {
        const prop: pasteboard.PasteDataProperty = pasteData.getProperty();
        prop.shareOption = pasteboard.ShareOption.LOCALDEVICE;
        pasteData.setProperty(prop);
      } catch (_) {
      }
      pasteboard.getSystemPasteboard().setData(pasteData).catch(() => {});
      this.toastText = toastMsg;
    } catch (_) {
      this.toastText = toastMsg;
    }
  }

  private openJoinSheet(): void {
    this.joinCodeDraft = '';
    this.joinPasswordDraft = '';
    this.joinMicOn = this.userSettings.defaultMicOn;
    this.joinCamOn = this.userSettings.defaultCameraOn;
    this.joinE2eeOn = this.userSettings.e2eeEnabled;
    this.joinE2eeKeyDraft = this.userSettings.e2eeEnabled ? this.savedE2eeKey : '';
    this.joinDirectExpanded = this.isLocalOnlyGuest;
    this.joinDirectTokenDraft = '';
    this.joinErrorText = '';
    this.activeSheet = HomeActiveSheet.JOIN;
    this.sheetVisible = true;
  }

  private openExternalPrefilledJoinSheet(prefillCode: string): void {
    this.joinCodeDraft = normalizeMeetingCodeInput(prefillCode);
    this.joinPasswordDraft = '';
    this.joinMicOn = false;
    this.joinCamOn = false;
    this.joinE2eeOn = this.userSettings.e2eeEnabled;
    this.joinE2eeKeyDraft = this.userSettings.e2eeEnabled ? this.savedE2eeKey : '';
    this.joinDirectExpanded = this.isLocalOnlyGuest;
    this.joinDirectTokenDraft = '';
    this.joinErrorText = '';
    this.activeSheet = HomeActiveSheet.JOIN;
    this.sheetVisible = true;
  }

  private openWirelessShareSheet(): void {
    this.wsCodeDraft = '';
    this.wsPasswordDraft = '';
    this.wsMicOn = this.userSettings.defaultMicOn;
    this.wsE2eeOn = this.userSettings.e2eeEnabled;
    this.wsE2eeKeyDraft = '';
    this.wsErrorText = '';
    this.activeSheet = HOME_SHEET_WIRELESS_SHARE;
    this.sheetVisible = true;
  }

  private matchesActiveMeeting(item: ScheduledMeetingItem): boolean {
    if (!this.hasActiveMeeting) {
      return false;
    }
    if (this.callbacks.onMatchesActiveMeeting !== undefined) {
      return this.callbacks.onMatchesActiveMeeting(item);
    }
    if (this.activeMeetingId.length > 0 && item.meetingId === this.activeMeetingId) {
      return true;
    }
    if (this.activeMeetingNumber.length > 0 && item.meetingNumber === this.activeMeetingNumber) {
      return true;
    }
    return this.activeMeetingTitle.length > 0 && item.title === this.activeMeetingTitle;
  }

  private async requestPrejoinPermissions(needMic: boolean, needCam: boolean): Promise<boolean> {
    const perms: Array<Permissions> = [];
    if (needMic) {
      perms.push('ohos.permission.MICROPHONE');
    }
    if (needCam) {
      perms.push('ohos.permission.CAMERA');
    }
    if (perms.length === 0) {
      return true;
    }
    try {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const mgr = abilityAccessCtrl.createAtManager();
      const res = await mgr.requestPermissionsFromUser(ctx, perms);
      for (let i: number = 0; i < res.authResults.length; i++) {
        if (res.authResults[i] !== 0) {
          return false;
        }
      }
      return true;
    } catch (_err) {
      return true;
    }
  }

  private handleEnterScheduledClick(item: ScheduledMeetingItem): void {
    if (this.matchesActiveMeeting(item)) {
      this.callbacks.onReturnActiveMeeting();
      return;
    }
    if (item.hasPassword) {
      this.passwordPromptMeeting = item;
      this.scheduledPasswordDraft = '';
      this.scheduledPasswordError = '';
      this.activeSheet = HomeActiveSheet.SCHEDULE_PASSWORD;
      this.sheetVisible = true;
      return;
    }
    this.enterScheduledAsync(item, '');
  }

  private async enterScheduledAsync(item: ScheduledMeetingItem, password: string): Promise<void> {
    const ok: boolean = await this.requestPrejoinPermissions(
      this.userSettings.defaultMicOn,
      this.userSettings.defaultCameraOn
    );
    if (!ok) {
      this.toastText = this.t('err_media_permission_denied');
    }
    this.callbacks.onEnterScheduledMeeting(item, password);
  }

  private submitScheduledPasswordJoin(): void {
    const target: ScheduledMeetingItem | null = this.passwordPromptMeeting;
    const pwd: string = this.scheduledPasswordDraft.trim();
    if (pwd.length === 0) {
      this.scheduledPasswordError = this.t('err_scheduled_pwd_empty');
      return;
    }
    this.passwordPromptMeeting = null;
    this.scheduledPasswordDraft = '';
    this.scheduledPasswordError = '';
    this.closeSheet();
    if (target !== null) {
      this.enterScheduledAsync(target, pwd);
    }
  }

  private openScheduleSheet(): void {
    if (this.isGuestSession) {
      this.toastText = this.t('guest_schedule_requires_account');
      return;
    }
    this.editingMeetingId = '';
    this.editingScheduleE2eeConfirmed = null;
    this.scheduleTitleDraft = this.t('schedule_default_title');
    this.scheduleCustomDelay = false;
    this.scheduleCustomDuration = false;
    this.scheduleDelayMinDraft = '30';
    this.scheduleDurationMinDraft = '45';
    this.schedulePasswordDraft = '';
    this.scheduleE2eeOn = this.userSettings.e2eeEnabled;
    this.scheduleRepeatType = 'None';
    this.selectedInviteeIds = [];
    this.scheduleErrorText = '';
    this.activeSheet = HomeActiveSheet.SCHEDULE;
    this.sheetVisible = true;
  }

  private scheduleDraft(): ScheduleDraft {
    return {
      title: this.scheduleTitleDraft,
      delayMin: this.scheduleDelayMinDraft,
      durationMin: this.scheduleDurationMinDraft,
      password: this.schedulePasswordDraft,
      repeatType: this.scheduleRepeatType,
      inviteeUserIds: this.selectedInviteeIds.slice()
    };
  }

  private openEditScheduleSheet(item: ScheduledMeetingItem): void {
    this.editingMeetingId = item.meetingId;
    this.scheduleTitleDraft = item.title;
    const diffMin: number = Math.max(5, Math.round((item.startTimeMs - Date.now()) / 60000));
    this.scheduleCustomDelay = false;
    this.scheduleCustomDuration = false;
    this.scheduleDelayMinDraft = diffMin.toString();
    this.scheduleDurationMinDraft = Math.max(15, item.durationMinutes).toString();
    this.schedulePasswordDraft = item.password ?? '';
    const confirmedE2ee: boolean | null = resolveScheduledMeetingE2eeConfirmed(item);
    this.editingScheduleE2eeConfirmed = confirmedE2ee;
    this.scheduleE2eeOn = isScheduledMeetingE2eeEnabled(item);
    this.scheduleRepeatType = item.repeatType && item.repeatType.length > 0 ? item.repeatType : 'None';
    this.selectedInviteeIds = item.inviteeIds ? item.inviteeIds.slice() : [];
    this.initialSchedule = this.scheduleDraft();
    this.scheduleErrorText = '';
    this.activeSheet = HomeActiveSheet.SCHEDULE;
    this.sheetVisible = true;
  }

  private scheduledDetailE2eeLabel(item: ScheduledMeetingItem): string {
    const confirmed: boolean | null = resolveScheduledMeetingE2eeConfirmed(item);
    if (confirmed === true && isScheduledMeetingE2eeEnabled(item)) {
      return this.t('detail_e2ee_on');
    }
    if (confirmed === false) {
      return this.t('detail_e2ee_off');
    }
    return this.t('detail_e2ee_unknown');
  }

  private toggleInviteeSelection(userId: string): void {
    const idx: number = this.selectedInviteeIds.indexOf(userId);
    const next: Array<string> = this.selectedInviteeIds.slice();
    if (idx >= 0) {
      next.splice(idx, 1);
    } else {
      next.push(userId);
    }
    this.selectedInviteeIds = next;
  }

  private repeatLabel(repeatType: string): string {
    const lower: string = repeatType.toLowerCase();
    if (lower === 'daily') return this.t('repeat_daily');
    if (lower === 'weekly') return this.t('repeat_weekly');
    if (lower === 'monthly') return this.t('repeat_monthly');
    return this.t('repeat_none');
  }

  private openEditProfileSheet(): void {
    if (this.isGuestSession) {
      return;
    }
    this.profileNickDraft = this.displayName;
    this.profileEmailDraft = this.profileEmail;
    this.profilePhoneDraft = this.profilePhone;
    this.profileSignatureDraft = this.profileSignature;
    this.profileSaveError = '';
    this.profileSaving = false;
    this.activeSheet = HomeActiveSheet.EDIT_PROFILE;
    this.sheetVisible = true;
  }

  private async submitProfileUpdate(): Promise<void> {
    if (this.profileSaving) return;
    this.profileSaving = true;
    this.profileSaveError = '';
    const fn = this.callbacks.onUpdateProfile;
    const ok: boolean = fn !== undefined
      ? await fn(
          this.profileNickDraft.trim(),
          this.profileEmailDraft.trim(),
          this.profilePhoneDraft.trim(),
          this.profileSignatureDraft.trim()
        )
      : false;
    this.profileSaving = false;
    if (ok) {
      this.closeSheet();
      this.toastText = this.t('profile_saved_toast');
    } else {
      this.profileSaveError = this.t('profile_save_failed');
    }
  }

  private openDetailSheet(item: ScheduledMeetingItem): void {
    this.inspectedMeeting = item;
    this.detailConfirmCancel = false;
    this.activeSheet = HomeActiveSheet.DETAIL;
    this.sheetVisible = true;
    const targetId: string = item.meetingId;
    if (targetId.length > 0 && this.callbacks.onFetchMeetingDetail !== undefined) {
      this.callbacks.onFetchMeetingDetail(targetId).then((fresh: ScheduledMeetingItem | null) => {
        if (fresh !== null && this.inspectedMeeting !== null && this.inspectedMeeting.meetingId === fresh.meetingId) {
          this.inspectedMeeting = fresh;
        }
      }).catch(() => {});
    }
  }

  private openRecordSheet(record: MeetingRecordItem): void {
    this.inspectedRecord = record;
    this.activeSheet = HomeActiveSheet.RECORD;
    this.sheetVisible = true;
  }

  private cancelLobbyVoiceInputIfActive(): void {
    if (
      this.voiceInputState.target === VoiceInputTarget.LOBBY &&
      this.voiceInputState.phase !== VoiceInputPhase.IDLE
    ) {
      this.onCancelCopilotVoiceInput?.();
    }
  }

  private closeSheet(): void {
    const wasAiCopilot: boolean = this.activeSheet === HomeActiveSheet.AI_COPILOT;
    this.initialSchedule = null;
    this.schedulePasswordDraft = '';
    this.sheetVisible = false;
    this.joinE2eeKeyDraft = '';
    this.wsE2eeKeyDraft = '';
    this.wsErrorText = '';
    this.activeSheet = HomeActiveSheet.NONE;
    if (wasAiCopilot) {
      this.cancelLobbyVoiceInputIfActive();
    }
  }

  private async submitWirelessShareJoin(): Promise<void> {
    if (this.actionBusy) {
      return;
    }
    const cleanCode: string = normalizeMeetingCodeInput(this.wsCodeDraft);
    const typedKey: string = this.wsE2eeKeyDraft.trim();
    const effectiveKey: string = typedKey.length > 0 ? typedKey : this.savedE2eeKey.trim();
    if (cleanCode.length === 0) {
      this.wsErrorText = this.t('err_invalid_code');
      return;
    }
    if (this.wsE2eeOn && effectiveKey.length === 0) {
      this.wsErrorText = this.t('err_e2ee_key_required');
      return;
    }
    if (this.wsE2eeOn && !isValidE2eeAsciiKey(effectiveKey)) {
      this.wsErrorText = this.t('err_e2ee_key_invalid');
      return;
    }
    const pwd: string = this.wsPasswordDraft;
    const micOn: boolean = this.wsMicOn;
    const e2eeOn: boolean = this.wsE2eeOn;
    const okPerm: boolean = await this.requestPrejoinPermissions(micOn, false);
    if (!okPerm) {
      this.toastText = this.t('err_media_permission_denied');
    }
    this.wsErrorText = '';
    this.closeSheet();
    this.onJoinMeetingAndShare(
      cleanCode,
      pwd,
      micOn && okPerm,
      e2eeOn,
      e2eeOn ? effectiveKey : ''
    );
  }

  private async startInstantWirelessShare(): Promise<void> {
    if (this.actionBusy) {
      return;
    }
    const e2eeOn: boolean = this.userSettings.e2eeEnabled;
    const savedKey: string = this.savedE2eeKey.trim();
    if (e2eeOn && savedKey.length === 0) {
      this.wsErrorText = this.t('wireless_share_quick_e2ee_hint');
      return;
    }
    const micOn: boolean = this.wsMicOn;
    const okPerm: boolean = await this.requestPrejoinPermissions(micOn, false);
    if (!okPerm) {
      this.toastText = this.t('err_media_permission_denied');
    }
    this.wsErrorText = '';
    this.closeSheet();
    this.onStartInstantShareMeeting(
      micOn && okPerm,
      e2eeOn,
      e2eeOn ? savedKey : ''
    );
  }

  private async submitJoinMeeting(): Promise<void> {
    const cleanCode: string = normalizeMeetingCodeInput(this.joinCodeDraft);
    const trimmedKey: string = this.joinE2eeKeyDraft.trim();
    const directToken: string = this.joinDirectTokenDraft.trim();
    const directUrl: string = this.joinDirectUrlDraft.trim();
    const useDirectLiveKit: boolean = this.joinDirectExpanded && directToken.length > 0;
    if (this.joinE2eeOn && !isValidE2eeAsciiKey(trimmedKey)) {
      this.joinErrorText = this.t('err_e2ee_key_invalid');
      return;
    }
    if (useDirectLiveKit) {
      if (directUrl.length === 0) {
        this.joinErrorText = this.t('err_direct_url_empty');
        return;
      }
      const micOnDirect: boolean = this.joinMicOn;
      const camOnDirect: boolean = this.joinCamOn;
      const e2eeOnDirect: boolean = this.joinE2eeOn;
      const roomLabel: string = cleanCode.length > 0 ? cleanCode : 'livekit_room';
      const okPermDirect: boolean = await this.requestPrejoinPermissions(micOnDirect, camOnDirect);
      if (!okPermDirect) {
        this.toastText = this.t('err_media_permission_denied');
      }
      this.joinErrorText = '';
      this.closeSheet();
      if (this.callbacks.onJoinDirectLiveKit !== undefined) {
        this.callbacks.onJoinDirectLiveKit(
          directUrl,
          directToken,
          roomLabel,
          micOnDirect && okPermDirect,
          camOnDirect && okPermDirect,
          e2eeOnDirect,
          trimmedKey
        );
      }
      return;
    }
    if (this.isLocalOnlyGuest) {
      this.joinDirectExpanded = true;
      this.joinErrorText = this.t('err_offline_guest_requires_token');
      return;
    }
    if (cleanCode.length === 0) {
      this.joinErrorText = this.t('err_invalid_code');
      return;
    }
    const pwd: string = this.joinPasswordDraft;
    const micOn: boolean = this.joinMicOn;
    const camOn: boolean = this.joinCamOn;
    const e2eeOn: boolean = this.joinE2eeOn;
    const okPerm: boolean = await this.requestPrejoinPermissions(micOn, camOn);
    if (!okPerm) {
      this.toastText = this.t('err_media_permission_denied');
    }
    this.joinErrorText = '';
    this.closeSheet();
    this.callbacks.onJoinMeeting(
      cleanCode,
      pwd,
      micOn && okPerm,
      camOn && okPerm,
      e2eeOn,
      trimmedKey
    );
  }

  private submitScheduleMeeting(): void {
    const cleanTitle: string = this.scheduleTitleDraft.trim();
    if (cleanTitle.length === 0) {
      this.scheduleErrorText = this.t('err_topic_empty');
      return;
    }
    const editId: string = this.editingMeetingId;
    if (editId.length > 0) {
      if (this.initialSchedule === null || this.callbacks.onUpdateScheduledMeeting === undefined) {
        return;
      }
      const changes: ScheduledMeetingChanges | null =
        scheduleChanges(this.initialSchedule, this.scheduleDraft(), Date.now());
      this.scheduleErrorText = '';
      this.editingMeetingId = '';
      this.closeSheet();
      if (changes !== null) {
        this.callbacks.onUpdateScheduledMeeting(editId, changes);
      }
      return;
    }
    const parsedDelay: number = Number.parseInt(this.scheduleDelayMinDraft, 10);
    const delayMin: number = Number.isFinite(parsedDelay) && parsedDelay > 0 ? parsedDelay : 30;
    const parsedDur: number = Number.parseInt(this.scheduleDurationMinDraft, 10);
    const durationMin: number = Number.isFinite(parsedDur)
      ? Math.min(240, Math.max(15, parsedDur))
      : 45;
    const startTimeMs: number = Date.now() + delayMin * 60 * 1000;
    const repeat: string = this.scheduleRepeatType;
    const invitees: Array<string> = this.selectedInviteeIds.slice();
    const pwd: string = this.schedulePasswordDraft;
    const e2ee: boolean = this.scheduleE2eeOn;
    this.scheduleErrorText = '';
    this.editingMeetingId = '';
    this.closeSheet();
    this.callbacks.onScheduleMeeting(
      cleanTitle,
      startTimeMs,
      durationMin,
      pwd,
      e2ee,
      repeat,
      invitees
    );
  }

  @Builder
  private renderTopBar() {
    Row({ space: 10 }) {
      Row({ space: 10 }) {
        Column() {
          AvatarCircle({
            displayName: this.displayName.length > 0 ? this.displayName : 'C',
            sizeVp: 38,
            highlighted: true
          })
        }
        .onClick(() => {
          this.openEditProfileSheet();
        })
        .accessibilityText(AppStrings.get('a11y_avatar_badge'))
        Column({ space: 3 }) {
          Row({ space: 4 }) {
            Text(this.displayName.length > 0 ? this.displayName : 'Cohavora')
              .fontSize(13.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
              .constraintSize({ maxWidth: 160 })
            if (!this.isGuestSession) {
              SymbolGlyph($r('sys.symbol.square_and_pencil'))
                .fontSize(13)
                .fontColor([this.palette().textSub])
                .accessibilityLevel('no')
            }
          }
          .alignItems(VerticalAlign.Center)
          .onClick(() => {
            this.openEditProfileSheet();
          })

          Row({ space: 6 }) {
            if (this.userMeetingCode.length > 0) {
              Row({ space: 5 }) {
                Text(`ID ${this.userMeetingCode}`)
                  .fontSize(11)
                  .fontColor(this.palette().textSub)
                SymbolGlyph($r('sys.symbol.doc_filled_on_doc'))
                  .fontSize(11)
                  .fontColor([this.palette().textSub])
                  .accessibilityLevel('no')
              }
              .alignItems(VerticalAlign.Center)
              .padding({ left: 9, right: 9, top: 3, bottom: 3 })
              .borderRadius(999)
              .backgroundColor(cardAltGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
              .border({
                width: isSimpleEffectMode(this.effectMode) ? 0 : 1,
                color: this.palette().glassBorder
              })
              .onClick(() => {
                this.copyPlainText(
                  this.userMeetingCode,
                  HomeStrings.fmt('copied_code_toast', this.appLangCode, this.userMeetingCode)
                );
              })
            }
          }
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)
      }
      .layoutWeight(1)

      Row({ space: 8 }) {
        Button() {
          SymbolGlyph($r('sys.symbol.wand_and_stars'))
            .fontSize(17)
            .fontColor([this.palette().text])
            .accessibilityLevel('no')
        }
        .id('cohavora_home_ai_copilot_btn')
        .width(36)
        .height(36)
        .borderRadius(18)
        .backgroundColor(cardAltGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
        .border({ width: 1, color: effectiveGlassBorder(this.palette(), this.effectMode) })
        .accessibilityText(this.t('copilot_btn'))
        .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.94 })
        .onClick(() => {
          this.openAiCopilotSheet();
        })

        Button() {
          SymbolGlyph($r('sys.symbol.arrow_clockwise'))
            .fontSize(17)
            .fontColor([this.palette().text])
            .accessibilityLevel('no')
        }
        .width(36)
        .height(36)
        .borderRadius(18)
        .backgroundColor(cardAltGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
        .border({ width: 1, color: effectiveGlassBorder(this.palette(), this.effectMode) })
        .accessibilityText(this.t('refresh_btn'))
        .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.94 })
        .onClick(() => {
          this.callbacks.onRefreshCatalog();
        })
      }
    }
    .width('100%')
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
  }

  @Builder
  private renderActiveMeetingBanner() {
    CohavoraCard({ cardPadding: 14, cardRadius: 16 }) {
      Row({ space: 10 }) {
        Column({ space: 4 }) {
          StatusBadgePill({
            text: this.t('active_meeting_badge'),
            tone: StatusBadgeTone.SUCCESS
          })
          Text(this.activeMeetingTitle.length > 0 ? this.activeMeetingTitle : 'Cohavora')
            .fontSize(14)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)

        Button(this.t('return_meeting_btn'))
          .height(36)
          .borderRadius(999)
          .fontSize(12.5)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().onAccent)
          .backgroundColor(this.palette().accent)
          .onClick(() => {
            this.callbacks.onReturnActiveMeeting();
          })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)
    }
  }

  @Builder
  private renderAuroraHeroCard() {
    CohavoraHeroCard({ glass: true, cardPadding: 18, cardRadius: 22 }) {
      Column({ space: 14 }) {
        Row({ space: 8 }) {
          Column({ space: 3 }) {
            Text(this.t('hero_badge'))
              .fontSize(11.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().accent)
            Text(this.t('hero_tagline'))
              .width('100%')
              .minFontSize(11)
              .maxFontSize(17)
              .maxLines(1)
              .heightAdaptivePolicy(TextHeightAdaptivePolicy.MAX_LINES_FIRST)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
          }
          .layoutWeight(1)
          .alignItems(HorizontalAlign.Start)

          StatusBadgePill({
            text: this.t('e2ee_ready'),
            tone: StatusBadgeTone.SUCCESS,
            showSymbol: true,
            symbolRes: $r('sys.symbol.lock_fill')
          })
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        Row({ space: 10 }) {
          Column() {
            CohavoraPrimaryButton({
              label: this.t('quick_meeting'),
              btnTag: CohavoraTestTags.HOME_QUICK_MEETING_BTN,
              btnHeight: 42,
              loading: this.actionBusy,
              enabledState: !this.actionBusy,
              showSymbol: true,
              symbolRes: $r('sys.symbol.video_fill'),
              onAction: () => {
                if (!this.actionBusy) {
                  this.callbacks.onQuickMeeting();
                }
              }
            })
          }
          .layoutWeight(1)

          Column() {
            CohavoraOutlineButton({
              label: this.t('join_meeting'),
              btnTag: CohavoraTestTags.HOME_JOIN_MEETING_BTN,
              btnHeight: 42,
              enabledState: !this.actionBusy,
              showSymbol: true,
              symbolRes: $r('sys.symbol.plus'),
              onAction: () => {
                if (!this.actionBusy) {
                  this.openJoinSheet();
                }
              }
            })
          }
          .layoutWeight(1)
        }
        .width('100%')
      }
    }
  }

  @Builder
  private renderQuickActionPills() {
    Row({ space: 8 }) {
      Button() {
        Row({ space: 5 }) {
          SymbolGlyph($r('sys.symbol.calendar'))
            .fontSize(15)
            .fontColor([this.palette().accent])
            .accessibilityLevel('no')
          Text(this.t('pill_schedule'))
            .fontSize(12)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        }
        .justifyContent(FlexAlign.Center)
        .alignItems(VerticalAlign.Center)
      }
      .id('cohavora_home_schedule_pill_btn')
      .layoutWeight(1)
      .height(40)
      .padding({ left: 8, right: 8 })
      .borderRadius(999)
      .backgroundColor(cardGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
      .border({ width: 1, color: effectiveGlassBorder(this.palette(), this.effectMode) })
      .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
      .onClick(() => {
        this.openScheduleSheet();
      })

      Button() {
        Row({ space: 5 }) {
          SymbolGlyph($r('sys.symbol.screen_share'))
            .fontSize(15)
            .fontColor([this.palette().accent])
            .accessibilityLevel('no')
          Text(this.t('pill_wireless_share'))
            .fontSize(12)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        }
        .justifyContent(FlexAlign.Center)
        .alignItems(VerticalAlign.Center)
      }
      .id(CohavoraTestTags.HOME_WIRELESS_SHARE_BTN)
      .layoutWeight(1)
      .height(40)
      .padding({ left: 8, right: 8 })
      .borderRadius(999)
      .backgroundColor(cardGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
      .border({ width: 1, color: effectiveGlassBorder(this.palette(), this.effectMode) })
      .enabled(!this.actionBusy || this.hasActiveMeeting)
      .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
      .onClick(() => {
        if (this.hasActiveMeeting) {
          this.callbacks.onOpenWirelessShare();
        } else if (!this.actionBusy) {
          this.openWirelessShareSheet();
        }
      })

      Button() {
        Row({ space: 5 }) {
          SymbolGlyph($r('sys.symbol.doc_plaintext'))
            .fontSize(15)
            .fontColor([this.palette().accent])
            .accessibilityLevel('no')
          Text(this.t('pill_ai_minutes'))
            .fontSize(12)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        }
        .justifyContent(FlexAlign.Center)
        .alignItems(VerticalAlign.Center)
      }
      .id('cohavora_home_ai_minutes_btn')
      .layoutWeight(1)
      .height(40)
      .padding({ left: 8, right: 8 })
      .borderRadius(999)
      .backgroundColor(cardGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
      .border({ width: 1, color: effectiveGlassBorder(this.palette(), this.effectMode) })
      .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
      .onClick(() => {
        this.openMinutesHistorySheet();
      })
    }
    .width('100%')
  }

  @Builder
  private renderJoinSheetContent() {
    Column({ space: 12 }) {
      Text(this.t('join_sheet_title'))
        .fontSize(17)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.palette().text)
        .width('100%')

      Column({ space: 4 }) {
        Text(this.t('meeting_code_label'))
          .fontSize(12)
          .fontColor(this.palette().textSub)
        TextInput({ text: this.joinCodeDraft, placeholder: this.t('meeting_code_placeholder') })
          .id(CohavoraTestTags.HOME_JOIN_CODE_INPUT)
          .width('100%')
          .height(46)
          .borderRadius(14)
          .backgroundColor(this.palette().surfaceAlt)
          .fontColor(this.palette().text)
          .onChange((val: string) => {
            this.joinCodeDraft = val;
            this.joinErrorText = '';
          })
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)

      Column({ space: 4 }) {
        Text(this.t('join_pwd_label'))
          .fontSize(12)
          .fontColor(this.palette().textSub)
        TextInput({ text: this.joinPasswordDraft, placeholder: this.t('join_pwd_placeholder') })
          .id(CohavoraTestTags.HOME_JOIN_PASSWORD_INPUT)
          .width('100%')
          .height(46)
          .borderRadius(14)
          .backgroundColor(this.palette().surfaceAlt)
          .fontColor(this.palette().text)
          .onChange((val: string) => {
            this.joinPasswordDraft = val;
          })
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)

      CohavoraCard({ cardPadding: 12, cardRadius: 16 }) {
        Column({ space: 4 }) {
          CohavoraSwitchRow({
            title: this.t('join_mic_on'),
            isOn: this.joinMicOn,
            switchTag: CohavoraTestTags.HOME_JOIN_MIC_SWITCH,
            onToggle: (nextValue: boolean) => {
              this.joinMicOn = nextValue;
            }
          })
          Divider().color(this.palette().border)
          CohavoraSwitchRow({
            title: this.t('join_cam_on'),
            isOn: this.joinCamOn,
            switchTag: CohavoraTestTags.HOME_JOIN_CAM_SWITCH,
            onToggle: (nextValue: boolean) => {
              this.joinCamOn = nextValue;
            }
          })
          Divider().color(this.palette().border)
          CohavoraSwitchRow({
            title: this.t('join_e2ee'),
            isOn: this.joinE2eeOn,
            switchTag: CohavoraTestTags.HOME_JOIN_E2EE_SWITCH,
            onToggle: (nextValue: boolean) => {
              this.joinE2eeOn = nextValue;
              this.joinErrorText = '';
            }
          })
        }
      }

      if (this.joinE2eeOn) {
        Column({ space: 4 }) {
          Text(this.t('join_e2ee_key_label'))
            .fontSize(12)
            .fontColor(this.palette().textSub)
          TextInput({ text: this.joinE2eeKeyDraft, placeholder: this.t('join_e2ee_key_placeholder') })
            .id(CohavoraTestTags.HOME_JOIN_E2EE_KEY_INPUT)
            .width('100%')
            .height(46)
            .type(InputType.Password)
            .showPasswordIcon(true)
            .borderRadius(14)
            .backgroundColor(this.palette().surfaceAlt)
            .fontColor(this.palette().text)
            .enableAutoFill(false)
            .onChange((val: string) => {
              this.joinE2eeKeyDraft = val.slice(0, 4096);
              this.joinErrorText = '';
            })
        }
        .width('100%')
        .alignItems(HorizontalAlign.Start)
      }

      Row() {
        Text(
          this.joinDirectExpanded
            ? this.t('join_direct_toggle_expanded')
            : this.t('join_direct_toggle_collapsed')
        )
          .fontSize(12.5)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().accent)
      }
      .id(CohavoraTestTags.HOME_JOIN_DIRECT_TOGGLE)
      .width('100%')
      .padding({ top: 4, bottom: 4 })
      .accessibilityText(
        this.joinDirectExpanded
          ? this.t('join_direct_toggle_expanded')
          : this.t('join_direct_toggle_collapsed')
      )
      .onClick(() => {
        this.joinDirectExpanded = !this.joinDirectExpanded;
        this.joinErrorText = '';
      })

      if (this.joinDirectExpanded) {
        Column({ space: 8 }) {
          Column({ space: 4 }) {
            Text(this.t('join_direct_url_label'))
              .fontSize(12)
              .fontColor(this.palette().textSub)
            TextInput({ text: this.joinDirectUrlDraft, placeholder: this.t('join_direct_url_placeholder') })
              .id(CohavoraTestTags.HOME_JOIN_DIRECT_URL_INPUT)
              .width('100%')
              .height(44)
              .borderRadius(14)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.joinDirectUrlDraft = val;
                this.joinErrorText = '';
              })
          }
          .width('100%')
          .alignItems(HorizontalAlign.Start)

          Column({ space: 4 }) {
            Text(this.t('join_direct_token_label'))
              .fontSize(12)
              .fontColor(this.palette().textSub)
            TextInput({ text: this.joinDirectTokenDraft, placeholder: this.t('join_direct_token_placeholder') })
              .id(CohavoraTestTags.HOME_JOIN_DIRECT_TOKEN_INPUT)
              .width('100%')
              .height(44)
              .borderRadius(14)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.joinDirectTokenDraft = val;
                this.joinErrorText = '';
              })
          }
          .width('100%')
          .alignItems(HorizontalAlign.Start)
        }
        .width('100%')
      }

      if (this.joinErrorText.length > 0) {
        Text(this.joinErrorText)
          .fontSize(12)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().danger)
          .width('100%')
      }

      CohavoraPrimaryButton({
        label: this.t('join_submit_btn'),
        btnTag: CohavoraTestTags.HOME_JOIN_SUBMIT_BTN,
        onAction: () => {
          this.submitJoinMeeting();
        }
      })
    }
    .id(CohavoraTestTags.HOME_JOIN_SHEET)
    .width('100%')
    .padding({ left: 18, right: 18, top: 8, bottom: 24 })
  }

  private scheduleOptions(values: Array<string>, labels: Array<string>, selected: string):
    Array<CohavoraComboOptionItem> {
    return values.map((id: string, index: number): CohavoraComboOptionItem => ({
      id: id,
      title: this.t(labels[index]),
      subtitle: '',
      selected: selected === id,
      badgeText: '',
      badgeTone: StatusBadgeTone.NEUTRAL
    }));
  }

  @Builder
  private schedulePreset(label: string, values: Array<string>, labels: Array<string>, value: string,
    custom: boolean, maxLength: number, onSelect: (id: string) => void, onInput: (input: string) => void) {
    Column({ space: 4 }) {
      Text(this.t(label)).fontSize(11.5).fontColor(this.palette().textSub)
      CohavoraComboBox({
        themeMode: this.themeMode,
        selectedTitle: this.t(custom || values.indexOf(value) < 0 ? 'schedule_custom' : labels[values.indexOf(value)]),
        items: this.scheduleOptions(values.concat(['']), labels.concat(['schedule_custom']),
          custom || values.indexOf(value) < 0 ? '' : value),
        onChoose: onSelect
      })
      if (custom || values.indexOf(value) < 0) {
        TextInput({ text: value })
          .width('100%')
          .height(42)
          .type(InputType.Number)
          .borderRadius(12)
          .backgroundColor(this.palette().surfaceAlt)
          .fontColor(this.palette().text)
          .onChange((input: string) => { onInput(input.replace(/[^0-9]/g, '').slice(0, maxLength)); })
      }
    }
    .width('100%')
    .alignItems(HorizontalAlign.Start)
  }

  @Builder
  private renderScheduleSheetContent() {
    Column({ space: 12 }) {
      Text(this.editingMeetingId.length > 0 ? this.t('schedule_edit_title') : this.t('schedule_sheet_title'))
        .fontSize(17)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.palette().text)
        .width('100%')

      Column({ space: 4 }) {
        Text(this.t('schedule_topic_label'))
          .fontSize(12)
          .fontColor(this.palette().textSub)
        TextInput({ text: this.scheduleTitleDraft, placeholder: this.t('schedule_default_title') })
          .id('cohavora_home_schedule_title_input')
          .width('100%')
          .height(46)
          .borderRadius(14)
          .backgroundColor(this.palette().surfaceAlt)
          .fontColor(this.palette().text)
          .onChange((val: string) => {
            this.scheduleTitleDraft = val;
            this.scheduleErrorText = '';
          })
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)

      this.schedulePreset('schedule_delay_label', ['15', '30', '60', '120'],
        ['delay_15m', 'delay_30m', 'delay_1h', 'delay_2h'], this.scheduleDelayMinDraft, this.scheduleCustomDelay, 4,
        (id: string) => {
          this.scheduleCustomDelay = id.length === 0;
          if (id.length > 0) this.scheduleDelayMinDraft = id;
        }, (input: string) => {
          this.scheduleCustomDelay = true;
          this.scheduleDelayMinDraft = input;
        })
      this.schedulePreset('schedule_duration_label', ['30', '45', '60', '90'],
        ['dur_30m', 'dur_45m', 'dur_60m', 'dur_90m'], this.scheduleDurationMinDraft, this.scheduleCustomDuration, 3,
        (id: string) => {
          this.scheduleCustomDuration = id.length === 0;
          if (id.length > 0) this.scheduleDurationMinDraft = id;
        }, (input: string) => {
          this.scheduleCustomDuration = true;
          this.scheduleDurationMinDraft = input;
        })

      Column({ space: 4 }) {
        Text(this.t('schedule_pwd_label'))
          .fontSize(12)
          .fontColor(this.palette().textSub)
        TextInput({ text: this.schedulePasswordDraft, placeholder: this.t('join_pwd_placeholder') })
          .width('100%')
          .height(44)
          .borderRadius(14)
          .backgroundColor(this.palette().surfaceAlt)
          .fontColor(this.palette().text)
          .onChange((val: string) => {
            this.schedulePasswordDraft = val;
          })
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)

      Column() {
        CohavoraSwitchRow({
          title: this.t('schedule_e2ee_on'),
          subtitle: this.editingMeetingId.length > 0
            ? (this.editingScheduleE2eeConfirmed === null
                ? this.t('schedule_e2ee_unknown_sub')
                : this.t('schedule_e2ee_locked_sub'))
            : '',
          isOn: this.scheduleE2eeOn,
          enabledState: this.editingMeetingId.length === 0,
          switchTag: CohavoraTestTags.HOME_SCHEDULE_E2EE_SWITCH,
          onToggle: (nextValue: boolean) => {
            if (this.editingMeetingId.length === 0) {
              this.scheduleE2eeOn = nextValue;
            }
          }
        })
      }
      .width('100%')
      .padding({ left: 12, right: 12, top: 2, bottom: 2 })
      .borderRadius(14)
      .backgroundColor(this.palette().surfaceAlt)

      Column({ space: 6 }) {
        Text(this.t('schedule_repeat_label'))
          .fontSize(12)
          .fontColor(this.palette().textSub)
          .width('100%')
        CohavoraComboBox({
          themeMode: this.themeMode,
          selectedTitle: this.t('repeat_' + this.scheduleRepeatType.toLowerCase()),
          items: this.scheduleOptions(['None', 'Daily', 'Weekly', 'Monthly'],
            ['repeat_none', 'repeat_daily', 'repeat_weekly', 'repeat_monthly'], this.scheduleRepeatType),
          onChoose: (id: string) => { this.scheduleRepeatType = id; }
        })
      }
      .width('100%')

      Column({ space: 6 }) {
        Text(HomeStrings.fmt('schedule_invitees_label', this.appLangCode, this.selectedInviteeIds.length))
          .fontSize(12)
          .fontColor(this.palette().textSub)
          .width('100%')
        if (this.contactsDataSource.totalCount() === 0) {
          Text(this.t('schedule_invitees_empty'))
            .fontSize(11.5)
            .fontColor(this.palette().textMuted)
            .width('100%')
        } else {
          List({ space: 4 }) {
            LazyForEach(
              this.contactsDataSource,
              (contact: ContactUser) => {
                ListItem() {
                  Row({ space: 8 }) {
                    Checkbox({ name: `inv_${contact.userId}` })
                      .select(this.selectedInviteeIds.indexOf(contact.userId) >= 0)
                      .selectedColor(this.palette().accent)
                      .onChange((_checked: boolean) => {
                        this.toggleInviteeSelection(contact.userId);
                      })
                    Text(contactDisplayName(contact))
                      .fontSize(12.5)
                      .fontColor(this.palette().text)
                      .layoutWeight(1)
                      .maxLines(1)
                    Text(contact.userId)
                      .fontSize(11)
                      .fontColor(this.palette().textMuted)
                  }
                  .width('100%')
                  .padding({ left: 8, right: 8, top: 6, bottom: 6 })
                  .borderRadius(10)
                  .backgroundColor(this.palette().surfaceAlt)
                  .onClick(() => {
                    this.toggleInviteeSelection(contact.userId);
                  })
                }
              },
              (contact: ContactUser) => contact.userId
            )
          }
          .width('100%')
          .height(124)
          .cachedCount(4)
        }
      }
      .width('100%')

      if (this.scheduleErrorText.length > 0) {
        Text(this.scheduleErrorText)
          .fontSize(12)
          .fontColor(this.palette().danger)
          .width('100%')
      }

      CohavoraPrimaryButton({
        label: this.editingMeetingId.length > 0 ? this.t('schedule_update_submit') : this.t('schedule_submit_btn'),
        btnTag: 'cohavora_home_schedule_submit_btn',
        onAction: () => {
          this.submitScheduleMeeting();
        }
      })
    }
    .width('100%')
    .padding({ left: 18, right: 18, top: 8, bottom: 24 })
  }

  @Builder
  private renderDetailSheetContent() {
    Column({ space: 12 }) {
      if (this.inspectedMeeting !== null) {
        Row({ space: 6 }) {
          Text(this.inspectedMeeting.title)
            .fontSize(17)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .layoutWeight(1)
          if (this.inspectedMeeting.canCancel) {
            Button(this.t('detail_edit_btn'))
              .height(32)
              .borderRadius(999)
              .fontSize(11.5)
              .fontColor(this.palette().text)
              .backgroundColor(this.palette().surfaceAlt)
              .onClick(() => {
                if (this.inspectedMeeting !== null) {
                  this.openEditScheduleSheet(this.inspectedMeeting);
                }
              })
          }
          Button(this.t('detail_copy_invite'))
            .height(32)
            .borderRadius(999)
            .fontSize(11.5)
            .fontColor(this.palette().accent)
            .backgroundColor(this.palette().accentSoft)
            .onClick(() => {
              if (this.inspectedMeeting !== null) {
                const text: string =
                  `${this.inspectedMeeting.title}\nID: ${this.inspectedMeeting.meetingNumber}\n${AppLocale.formatMonthDayTime(this.inspectedMeeting.startTimeMs)}`;
                this.copyPlainText(text, this.t('copied_invite_toast'));
              }
            })
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        if (isScheduledMeetingE2eeEnabled(this.inspectedMeeting)) {
          StatusBadgePill({
            text: this.t('e2ee_ready'),
            tone: StatusBadgeTone.SUCCESS
          })
        }

        CohavoraCard({ cardPadding: 14, cardRadius: 16 }) {
          Column({ space: 8 }) {
            Row() {
              Text(this.t('meeting_code_label')).fontSize(12).fontColor(this.palette().textSub)
              Text(this.inspectedMeeting.meetingNumber).fontSize(13).fontWeight(FontWeight.Bold).fontColor(this.palette().text)
            }
            .width('100%')
            .justifyContent(FlexAlign.SpaceBetween)

            Row() {
              Text(this.t('detail_time_label')).fontSize(12).fontColor(this.palette().textSub)
              Text(AppLocale.formatMonthDayTime(this.inspectedMeeting.startTimeMs)).fontSize(12.5).fontColor(this.palette().text)
            }
            .width('100%')
            .justifyContent(FlexAlign.SpaceBetween)

            Row() {
              Text(this.t('detail_duration_label')).fontSize(12).fontColor(this.palette().textSub)
              Text(HomeStrings.fmt('duration_min', this.appLangCode, this.inspectedMeeting.durationMinutes))
                .fontSize(12.5)
                .fontColor(this.palette().text)
            }
            .width('100%')
            .justifyContent(FlexAlign.SpaceBetween)

            Row() {
              Text(this.t('detail_e2ee_label')).fontSize(12).fontColor(this.palette().textSub)
              Text(this.scheduledDetailE2eeLabel(this.inspectedMeeting))
                .fontSize(12.5)
                .fontWeight(isScheduledMeetingE2eeEnabled(this.inspectedMeeting) ? FontWeight.Bold : FontWeight.Normal)
                .fontColor(
                  isScheduledMeetingE2eeEnabled(this.inspectedMeeting)
                    ? this.palette().accent
                    : (resolveScheduledMeetingE2eeConfirmed(this.inspectedMeeting) === false
                        ? this.palette().text
                        : this.palette().textSub)
                )
            }
            .width('100%')
            .justifyContent(FlexAlign.SpaceBetween)

            if (this.inspectedMeeting.repeatType && this.inspectedMeeting.repeatType !== 'None') {
              Row() {
                Text(this.t('detail_repeat_label')).fontSize(12).fontColor(this.palette().textSub)
                Text(this.repeatLabel(this.inspectedMeeting.repeatType)).fontSize(12.5).fontColor(this.palette().text)
              }
              .width('100%')
              .justifyContent(FlexAlign.SpaceBetween)
            }

            if (this.inspectedMeeting.password && this.inspectedMeeting.password.length > 0) {
              Row() {
                Text(this.t('detail_pwd_label')).fontSize(12).fontColor(this.palette().textSub)
                Text(this.inspectedMeeting.password)
                  .fontSize(12.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().accent)
                  .onClick(() => {
                    if (this.inspectedMeeting !== null && this.inspectedMeeting.password) {
                      this.copyPlainText(this.inspectedMeeting.password, this.t('copied_invite_toast'));
                    }
                  })
              }
              .width('100%')
              .justifyContent(FlexAlign.SpaceBetween)
            }

            if (this.inspectedMeeting.inviteeIds && this.inspectedMeeting.inviteeIds.length > 0) {
              Row() {
                Text(this.t('detail_invitees_label')).fontSize(12).fontColor(this.palette().textSub)
                Text(HomeStrings.fmt('detail_invitees_count', this.appLangCode, this.inspectedMeeting.inviteeIds.length))
                  .fontSize(12.5)
                  .fontColor(this.palette().text)
              }
              .width('100%')
              .justifyContent(FlexAlign.SpaceBetween)
            }

            if (this.inspectedMeeting.hostName.length > 0) {
              Row() {
                Text(this.t('detail_host_label')).fontSize(12).fontColor(this.palette().textSub)
                Text(this.inspectedMeeting.hostName).fontSize(12.5).fontColor(this.palette().text)
              }
              .width('100%')
              .justifyContent(FlexAlign.SpaceBetween)
            }
          }
        }

        if (this.inspectedMeeting.canJoin) {
          CohavoraPrimaryButton({
            label: this.t('btn_join_now'),
            onAction: () => {
              const target: ScheduledMeetingItem | null = this.inspectedMeeting;
              this.closeSheet();
              if (target !== null) {
                this.handleEnterScheduledClick(target);
              }
            }
          })
        }

        if (this.inspectedMeeting.canCancel) {
          if (this.detailConfirmCancel) {
            Row({ space: 8 }) {
              Column() {
                CohavoraOutlineButton({
                  label: this.t('btn_keep'),
                  onAction: () => {
                    this.detailConfirmCancel = false;
                  }
                })
              }
              .layoutWeight(1)
              Column() {
                CohavoraPrimaryButton({
                  label: this.t('btn_confirm_cancel'),
                  danger: true,
                  onAction: () => {
                    const id: string = this.inspectedMeeting !== null ? this.inspectedMeeting.meetingId : '';
                    this.detailConfirmCancel = false;
                    this.closeSheet();
                    if (id.length > 0) {
                      this.callbacks.onCancelMeeting(id);
                    }
                  }
                })
              }
              .layoutWeight(1)
            }
            .width('100%')
          } else {
            CohavoraOutlineButton({
              label: this.t('btn_cancel'),
              danger: true,
              onAction: () => {
                this.detailConfirmCancel = true;
              }
            })
          }
        }
      }
    }
    .width('100%')
    .padding({ left: 18, right: 18, top: 8, bottom: 24 })
  }

  @Builder
  private renderRecordSheetContent() {
    Column({ space: 12 }) {
      if (this.inspectedRecord !== null) {
        Text(this.t('record_detail_title'))
          .fontSize(17)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .width('100%')

        Text(this.inspectedRecord.title)
          .fontSize(15)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().accent)
          .width('100%')

        CohavoraCard({ cardPadding: 14, cardRadius: 16 }) {
          Text(
            this.inspectedRecord.summaryText.trim().length > 0
              ? this.inspectedRecord.summaryText
              : this.t('record_no_summary')
          )
            .fontSize(13)
            .lineHeight(20)
            .fontColor(this.palette().text)
            .width('100%')
        }

        CohavoraPrimaryButton({
          label: this.t('record_open_minutes_btn'),
          onAction: () => {
            this.openMinutesHistorySheet();
          }
        })
      }
    }
    .width('100%')
    .padding({ left: 18, right: 18, top: 8, bottom: 24 })
  }

  @Builder
  private renderScheduledPasswordSheetContent() {
    Column({ space: 12 }) {
      Text(this.t('scheduled_pwd_title'))
        .fontSize(17)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.palette().text)
        .width('100%')

      if (this.passwordPromptMeeting !== null) {
        Text(this.passwordPromptMeeting.title)
          .fontSize(13.5)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().accent)
          .width('100%')
      }

      Text(this.t('scheduled_pwd_hint'))
        .fontSize(12)
        .fontColor(this.palette().textSub)
        .width('100%')

      TextInput({ text: this.scheduledPasswordDraft, placeholder: this.t('join_pwd_placeholder') })
        .width('100%')
        .height(46)
        .type(InputType.Password)
        .showPasswordIcon(true)
        .borderRadius(14)
        .backgroundColor(this.palette().surfaceAlt)
        .fontColor(this.palette().text)
        .onChange((val: string) => {
          this.scheduledPasswordDraft = val;
          this.scheduledPasswordError = '';
        })

      if (this.scheduledPasswordError.length > 0) {
        Text(this.scheduledPasswordError)
          .fontSize(12)
          .fontColor(this.palette().danger)
          .width('100%')
      }

      CohavoraPrimaryButton({
        label: this.t('btn_join_now'),
        onAction: () => {
          this.submitScheduledPasswordJoin();
        }
      })
    }
    .width('100%')
    .padding({ left: 18, right: 18, top: 8, bottom: 24 })
  }

  @Builder
  private renderEditProfileSheetContent() {
    Column({ space: 12 }) {
      Text(this.t('profile_edit_title'))
        .fontSize(17)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.palette().text)
        .width('100%')

      Column({ space: 4 }) {
        Text(this.t('profile_nickname_label')).fontSize(12).fontColor(this.palette().textSub)
        TextInput({ text: this.profileNickDraft })
          .width('100%').height(44).borderRadius(12)
          .backgroundColor(this.palette().surfaceAlt).fontColor(this.palette().text)
          .onChange((val: string) => { this.profileNickDraft = val; })
      }.width('100%').alignItems(HorizontalAlign.Start)

      Column({ space: 4 }) {
        Text(this.t('profile_email_label')).fontSize(12).fontColor(this.palette().textSub)
        TextInput({ text: this.profileEmailDraft })
          .width('100%').height(44).borderRadius(12)
          .backgroundColor(this.palette().surfaceAlt).fontColor(this.palette().text)
          .onChange((val: string) => { this.profileEmailDraft = val; })
      }.width('100%').alignItems(HorizontalAlign.Start)

      Column({ space: 4 }) {
        Text(this.t('profile_phone_label')).fontSize(12).fontColor(this.palette().textSub)
        TextInput({ text: this.profilePhoneDraft })
          .width('100%').height(44).borderRadius(12)
          .backgroundColor(this.palette().surfaceAlt).fontColor(this.palette().text)
          .onChange((val: string) => { this.profilePhoneDraft = val; })
      }.width('100%').alignItems(HorizontalAlign.Start)

      Column({ space: 4 }) {
        Text(this.t('profile_signature_label')).fontSize(12).fontColor(this.palette().textSub)
        TextInput({ text: this.profileSignatureDraft })
          .width('100%').height(44).borderRadius(12)
          .backgroundColor(this.palette().surfaceAlt).fontColor(this.palette().text)
          .onChange((val: string) => { this.profileSignatureDraft = val; })
      }.width('100%').alignItems(HorizontalAlign.Start)

      if (this.profileSaveError.length > 0) {
        Text(this.profileSaveError).fontSize(12).fontColor(this.palette().danger).width('100%')
      }

      CohavoraPrimaryButton({
        label: this.t('profile_save_btn'),
        loading: this.profileSaving,
        enabledState: !this.profileSaving,
        onAction: () => {
          this.submitProfileUpdate();
        }
      })
    }
    .width('100%')
    .padding({ left: 18, right: 18, top: 8, bottom: 24 })
  }

  @Builder
  private renderHomeAssistantEntry() {
    HomeAssistantEntryCard({
      pendingCount: this.countPendingCopilotActions(),
      busy: this.copilotBusy || this.copilotConversationState.streaming,
      messageCount: this.copilotMessages.length,
      inMeetingPaused: this.hasActiveMeeting,
      onOpen: () => {
        this.openAiCopilotSheet();
      }
    })
  }

  @Builder
  private renderScheduleSkeletonCard(titleWidth: string, subWidth: string) {
    CohavoraCard({ cardPadding: 14, cardRadius: 16 }) {
      Row({ space: 12 }) {
        Column({ space: 8 }) {
          Row()
            .width(titleWidth)
            .height(14)
            .borderRadius(7)
            .backgroundColor(this.palette().surfaceAlt)
          Row()
            .width(subWidth)
            .height(10)
            .borderRadius(5)
            .backgroundColor(this.palette().border)
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)

        Row()
          .width(56)
          .height(26)
          .borderRadius(999)
          .backgroundColor(this.palette().surfaceAlt)
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)
    }
  }

  @Builder
  private renderWirelessShareSheetContent() {
    Column({ space: 12 }) {
      Text(this.t('wireless_share_sheet_title'))
        .fontSize(17)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.palette().text)
        .width('100%')

      Text(this.t('wireless_share_sheet_subtitle'))
        .fontSize(12.5)
        .lineHeight(18)
        .fontColor(this.palette().textSub)
        .width('100%')

      CohavoraCard({ cardPadding: 14, cardRadius: 16 }) {
        Column({ space: 10 }) {
          Text(this.t('wireless_share_join_section'))
            .fontSize(13.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .width('100%')

          Column({ space: 4 }) {
            Text(this.t('meeting_code_label'))
              .fontSize(12)
              .fontColor(this.palette().textSub)
            TextInput({ text: this.wsCodeDraft, placeholder: this.t('meeting_code_placeholder') })
              .id(CohavoraTestTags.HOME_WIRELESS_JOIN_CODE_INPUT)
              .width('100%')
              .height(44)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.wsCodeDraft = val;
                this.wsErrorText = '';
              })
          }
          .width('100%')
          .alignItems(HorizontalAlign.Start)

          Column({ space: 4 }) {
            Text(this.t('join_pwd_label'))
              .fontSize(12)
              .fontColor(this.palette().textSub)
            TextInput({ text: this.wsPasswordDraft, placeholder: this.t('join_pwd_placeholder') })
              .width('100%')
              .height(44)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.wsPasswordDraft = val;
              })
          }
          .width('100%')
          .alignItems(HorizontalAlign.Start)

          CohavoraSwitchRow({
            title: this.t('join_mic_on'),
            isOn: this.wsMicOn,
            onToggle: (nextValue: boolean) => {
              this.wsMicOn = nextValue;
            }
          })
          Divider().color(this.palette().border)
          CohavoraSwitchRow({
            title: this.t('join_e2ee'),
            isOn: this.wsE2eeOn,
            onToggle: (nextValue: boolean) => {
              this.wsE2eeOn = nextValue;
              this.wsErrorText = '';
            }
          })

          if (this.wsE2eeOn) {
            Column({ space: 4 }) {
              Text(this.t('join_e2ee_key_label'))
                .fontSize(12)
                .fontColor(this.palette().textSub)
              TextInput({
                text: this.wsE2eeKeyDraft,
                placeholder: this.savedE2eeKey.trim().length > 0
                  ? this.t('e2ee_key_optional_hint')
                  : this.t('join_e2ee_key_placeholder')
              })
                .width('100%')
                .height(44)
                .type(InputType.Password)
                .showPasswordIcon(true)
                .borderRadius(12)
                .backgroundColor(this.palette().surfaceAlt)
                .fontColor(this.palette().text)
                .enableAutoFill(false)
                .onChange((val: string) => {
                  this.wsE2eeKeyDraft = val.slice(0, 4096);
                  this.wsErrorText = '';
                })
            }
            .width('100%')
            .alignItems(HorizontalAlign.Start)
          }

          if (this.wsErrorText.length > 0) {
            Text(this.wsErrorText)
              .fontSize(12)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().danger)
              .width('100%')
          }

          CohavoraPrimaryButton({
            label: this.t('wireless_share_join_btn'),
            btnTag: CohavoraTestTags.HOME_WIRELESS_SHARE_JOIN_BTN,
            loading: this.actionBusy,
            enabledState: !this.actionBusy,
            onAction: () => {
              this.submitWirelessShareJoin();
            }
          })
        }
        .width('100%')
      }

      CohavoraCard({ cardPadding: 14, cardRadius: 16 }) {
        Column({ space: 8 }) {
          Text(this.t('wireless_share_quick_section'))
            .fontSize(13.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .width('100%')

          Text(this.t('wireless_share_quick_subtitle'))
            .fontSize(12)
            .lineHeight(17)
            .fontColor(this.palette().textSub)
            .width('100%')

          if (this.userSettings.e2eeEnabled && this.savedE2eeKey.trim().length === 0) {
            Text(this.t('wireless_share_quick_e2ee_hint'))
              .fontSize(11.5)
              .lineHeight(16)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().warning)
              .width('100%')
          }

          CohavoraOutlineButton({
            label: this.t('wireless_share_quick_btn'),
            btnTag: CohavoraTestTags.HOME_WIRELESS_SHARE_QUICK_BTN,
            enabledState: !this.actionBusy && !(this.userSettings.e2eeEnabled && this.savedE2eeKey.trim().length === 0),
            onAction: () => {
              this.startInstantWirelessShare();
            }
          })
        }
        .width('100%')
      }
    }
    .id(CohavoraTestTags.HOME_WIRELESS_SHARE_SHEET)
    .width('100%')
    .padding({ left: 18, right: 18, top: 8, bottom: 24 })
  }

  @Builder
  private renderAiCopilotSheetContent() {
    Column() {
      CopilotChatPanel({
        themeMode: this.themeMode,
        appLangCode: this.appLangCode,
        messages: this.copilotMessages,
        conversationState: this.resolvedCopilotConversationState(),
        inMeeting: false,
        e2eeEnabled: false,
        endpointConfigured: this.resolvedEndpointConfigured(),
        slashCommands: this.copilotSlashCommands,
        quickPromptHints: this.copilotQuickPromptHints,
        title: this.t('copilot_lobby_title'),
        blockedReason: this.hasActiveMeeting ? this.t('assistant_paused_in_meeting') : '',
        busy: this.copilotBusy || this.copilotConversationState.streaming,
        profileSummary: this.copilotProfileSummary,
        pendingImages: this.copilotPendingImages,
        voiceTarget: VoiceInputTarget.LOBBY,
        voiceInputState: this.voiceInputState,
        onSend: (text: string, chips: Array<CopilotContextChipKind>) => {
          if (this.onSendCopilotPrompt !== undefined) {
            this.onSendCopilotPrompt(text, chips);
          } else {
            this.callbacks.onAskCopilot?.(text);
          }
        },
        onSendFollowup: (followup: CopilotFollowupUi) => {
          if (this.onSendCopilotFollowup !== undefined) {
            this.onSendCopilotFollowup(followup);
          } else if (this.onSendCopilotPrompt !== undefined) {
            this.onSendCopilotPrompt(followup.prompt, []);
          } else {
            this.callbacks.onAskCopilot?.(followup.prompt);
          }
        },
        onStop: () => {
          this.callbacks.onCancelCopilot?.();
        },
        onConfirmAction: (actionId: string) => {
          this.callbacks.onConfirmCopilotAction?.(actionId);
        },
        onRejectAction: (actionId: string) => {
          this.callbacks.onRejectCopilotAction?.(actionId);
        },
        onChangeChatMode: (mode: AiChatMode) => {
          this.onChangeCopilotChatMode?.(mode);
        },
        onToggleE2eeAuth: (authorized: boolean) => {
          this.onToggleCopilotE2eeAuth?.(authorized);
        },
        onCreateSession: () => {
          this.onCreateCopilotSession?.();
        },
        onSwitchSession: (sessionId: string) => {
          this.onSwitchCopilotSession?.(sessionId);
        },
        onRenameSession: (sessionId: string, newTitle: string) => {
          this.onRenameCopilotSession?.(sessionId, newTitle);
        },
        onDeleteSession: (sessionId: string) => {
          this.onDeleteCopilotSession?.(sessionId);
        },
        onClearSession: () => {
          this.callbacks.onClearCopilot?.();
        },
        onExportMarkdown: () => {
          if (this.onExportCopilotMarkdown !== undefined) {
            this.onExportCopilotMarkdown();
          } else {
            this.exportLobbyCopilotMarkdownFallback();
          }
        },
        onRetryLastTurn: () => {
          this.onRetryCopilotLastTurn?.();
        },
        onRegenerateMessage: (messageId: string) => {
          this.onRegenerateCopilotMessage?.(messageId);
        },
        onEditAndResend: (messageId: string, newText: string, chips: Array<CopilotContextChipKind>) => {
          this.onEditAndResendCopilotMessage?.(messageId, newText, chips);
        },
        onToggleChip: (chip: CopilotContextChipKind) => {
          this.onToggleCopilotChip?.(chip);
        },
        onSlashCommand: (command: CopilotSlashCommand) => {
          this.onCopilotSlashCommand?.(command);
        },
        onPickImages: () => {
          this.onPickCopilotImages?.();
        },
        onRemovePendingImage: (id: string) => {
          this.onRemovePendingCopilotImage?.(id);
        },
        onToggleVoiceInput: () => {
          this.onToggleCopilotVoiceInput?.();
        },
        onCancelVoiceInput: () => {
          this.onCancelCopilotVoiceInput?.();
        },
        onClearVoiceInputError: () => {
          this.onClearCopilotVoiceInputError?.();
        },
        onOpenVoiceSettings: () => {
          this.closeSheet();
          if (this.onOpenAiSettings !== undefined) {
            this.onOpenAiSettings('speech', 'ai_voice_input');
          } else {
            this.callbacks.onOpenAiMinutes();
          }
        },
        onOpenAiSettings: () => {
          this.closeSheet();
          if (this.onOpenAiSettings !== undefined) {
            this.onOpenAiSettings('config');
          } else {
            this.callbacks.onOpenAiMinutes();
          }
        },
        onClose: () => {
          this.closeSheet();
        }
      })
    }
    .width('100%')
    .height('100%')
    .padding({ left: 14, right: 14, top: 10, bottom: 16 })
  }

  @Builder
  private renderMinutesHistorySheetContent() {
    Column({ space: 12 }) {
      Row({ space: 8 }) {
        Text(this.t('minutes_history_title'))
          .fontSize(17)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .layoutWeight(1)

        if (this.inspectedMinutes !== null) {
          Button(this.t('minutes_back_list'))
            .height(28)
            .fontSize(11)
            .fontColor(this.palette().text)
            .backgroundColor(this.palette().surfaceAlt)
            .borderRadius(999)
            .onClick(() => {
              this.inspectedMinutes = null;
            })
        } else {
          Button(this.t('minutes_ai_settings_btn'))
            .height(28)
            .fontSize(11)
            .fontColor(this.palette().accent)
            .backgroundColor(this.palette().accentSoft)
            .borderRadius(999)
            .onClick(() => {
              this.closeSheet();
              this.callbacks.onOpenAiMinutes();
            })
        }

        Button('✕')
          .width(28)
          .height(28)
          .padding(0)
          .borderRadius(999)
          .fontSize(12)
          .fontColor(this.palette().textSub)
          .backgroundColor(this.palette().surfaceAlt)
          .accessibilityText(AppStrings.get('a11y_btn_close'))
          .onClick(() => {
            this.closeSheet();
          })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      if (this.inspectedMinutes !== null) {
        Column({ space: 10 }) {
          Text(this.inspectedMinutes.meetingTitle)
            .fontSize(15)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().accent)
            .width('100%')

          CohavoraCard({ cardPadding: 12, cardRadius: 14 }) {
            Column({ space: 8 }) {
              Text(this.t('minutes_summary_sec'))
                .fontSize(12)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().accent)
                .width('100%')
              Text(this.inspectedMinutes.summary)
                .fontSize(12.5)
                .fontColor(this.palette().text)
                .width('100%')

              Text(this.t('minutes_keypoints_sec'))
                .fontSize(12)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().accent)
                .width('100%')
              Text(this.formatBulletListText(this.inspectedMinutes.keyPoints))
                .fontSize(12)
                .fontColor(this.palette().text)
                .width('100%')

              Text(this.t('minutes_decisions_sec'))
                .fontSize(12)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().accent)
                .width('100%')
              Text(this.formatBulletListText(this.inspectedMinutes.decisions))
                .fontSize(12)
                .fontColor(this.palette().text)
                .width('100%')

              Text(this.t('minutes_actions_sec'))
                .fontSize(12)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().accent)
                .width('100%')
              Text(this.formatBulletListText(this.inspectedMinutes.actionItems))
                .fontSize(12)
                .fontColor(this.palette().text)
                .width('100%')
            }
            .width('100%')
          }

          Row({ space: 8 }) {
            CohavoraPrimaryButton({
              label: this.t('minutes_export_btn'),
              onAction: () => {
                if (this.inspectedMinutes !== null) {
                  this.callbacks.onExportMinutesMarkdown?.(this.inspectedMinutes);
                }
              }
            })
            .layoutWeight(1)

            CohavoraOutlineButton({
              label: this.t('minutes_delete_btn'),
              onAction: () => {
                if (this.inspectedMinutes !== null) {
                  const delId: string = this.inspectedMinutes.id;
                  this.inspectedMinutes = null;
                  this.callbacks.onDeleteSavedMinutes?.(delId);
                }
              }
            })
            .layoutWeight(1)
          }
          .width('100%')
        }
        .width('100%')
      } else if (this.savedMinutesCount === 0) {
        CohavoraCard({ cardPadding: 14, cardRadius: 14 }) {
          Text(this.t('minutes_history_empty'))
            .fontSize(13)
            .fontColor(this.palette().textSub)
            .width('100%')
        }
      } else {
        HomeMinutesRepeatListV2({
          themeMode: this.themeMode,
          effectMode: this.effectMode,
          panelOpacityDelta: this.panelOpacityDelta,
          items: this.savedMinutesSnapshot,
          onOpenDetail: (id: string) => {
            for (let i: number = 0; i < this.savedMinutesList.length; i++) {
              if (this.savedMinutesList[i].id === id) {
                this.inspectedMinutes = this.savedMinutesList[i];
                break;
              }
            }
          }
        })
      }
    }
    .width('100%')
    .padding({ left: 18, right: 18, top: 12, bottom: 24 })
  }

  @Builder
  private renderActiveSessionsSheetContent() {
    Column({ space: 12 }) {
      Row() {
        Column({ space: 2 }) {
          Text(this.t('sessions_sheet_title'))
            .fontSize(16)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
          Text(this.t('sessions_sheet_subtitle'))
            .fontSize(12)
            .fontColor(this.palette().textSub)
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)

        Text(this.t('sessions_refresh'))
          .fontSize(13)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.activeSessionsLoading ? this.palette().textMuted : this.palette().accent)
          .onClick(() => {
            if (!this.activeSessionsLoading) {
              this.callbacks.onRefreshActiveSessions?.();
            }
          })
      }
      .width('100%')
      .padding({ right: 44 })
      .alignItems(VerticalAlign.Center)

      if (this.activeSessionsLoading && this.activeSessionsCount === 0) {
        Row({ space: 8 }) {
          LoadingProgress()
            .width(18)
            .height(18)
            .color(this.palette().accent)
          Text(this.t('sessions_loading'))
            .fontSize(13)
            .fontColor(this.palette().textSub)
        }
        .width('100%')
        .justifyContent(FlexAlign.Center)
        .padding({ top: 24, bottom: 24 })
      } else if (this.activeSessionsCount === 0) {
        CohavoraCard({ cardPadding: 14, cardRadius: 14 }) {
          Text(this.t('sessions_empty'))
            .fontSize(13)
            .fontColor(this.palette().textSub)
            .width('100%')
        }
      } else {
        List({ space: 10 }) {
          LazyForEach(
            this.activeSessionsDataSource,
            (item: ActiveSessionInfo) => {
              ListItem() {
                CohavoraCard({ cardPadding: 12, cardRadius: 14 }) {
                  Row({ space: 10 }) {
                    Column({ space: 3 }) {
                      Text(item.deviceName.length > 0 ? item.deviceName : this.t('sessions_unknown_device'))
                        .fontSize(14)
                        .fontWeight(FontWeight.Medium)
                        .fontColor(this.palette().text)
                        .maxLines(1)
                        .textOverflow({ overflow: TextOverflow.Ellipsis })
                      Text(
                        HomeStrings.fmt(
                          'sessions_meta',
                          this.appLangCode,
                          formatSessionPlatformLabel(item.platform, item.platformGroup),
                          (item.isCurrent || item.online)
                            ? this.t('sessions_status_online')
                            : this.t('sessions_status_offline'),
                          formatSessionTimeLabel(item.lastActiveAtMs)
                        )
                      )
                        .fontSize(11.5)
                        .fontColor(this.palette().textSub)
                        .maxLines(1)
                        .textOverflow({ overflow: TextOverflow.Ellipsis })
                    }
                    .layoutWeight(1)
                    .alignItems(HorizontalAlign.Start)

                    if (item.isCurrent) {
                      StatusBadgePill({
                        text: this.t('sessions_current_badge'),
                        tone: StatusBadgeTone.SUCCESS
                      })
                    } else {
                      CohavoraOutlineButton({
                        label: this.t('sessions_sign_out_btn'),
                        danger: true,
                        fullWidth: false,
                        btnHeight: 34,
                        horizontalPadding: 12,
                        enabledState: this.revokingSessionId !== item.sessionId,
                        onAction: () => {
                          this.callbacks.onRevokeRemoteSession?.(item.sessionId);
                        }
                      })
                    }
                  }
                  .width('100%')
                  .alignItems(VerticalAlign.Center)
                }
              }
            },
            (item: ActiveSessionInfo) => activeSessionKey(item)
          )
        }
        .width('100%')
        .layoutWeight(1)
        .scrollBar(BarState.Off)
      }
    }
    .width('100%')
    .height('100%')
    .padding({ left: 18, right: 18, top: 12, bottom: 24 })
  }

  @Builder
  private renderActiveSheetBuilder() {
    if (this.activeSheet === HomeActiveSheet.AI_COPILOT) {
      this.renderAiCopilotSheetContent()
    } else if (this.activeSheet === HomeActiveSheet.ACTIVE_SESSIONS) {
      this.renderActiveSessionsSheetContent()
    } else {
      Scroll() {
        if (this.activeSheet === HomeActiveSheet.JOIN) {
          this.renderJoinSheetContent()
        } else if (this.activeSheet === HomeActiveSheet.SCHEDULE) {
          this.renderScheduleSheetContent()
        } else if (this.activeSheet === HomeActiveSheet.DETAIL) {
          this.renderDetailSheetContent()
        } else if (this.activeSheet === HomeActiveSheet.SCHEDULE_PASSWORD) {
          this.renderScheduledPasswordSheetContent()
        } else if (this.activeSheet === HomeActiveSheet.EDIT_PROFILE) {
          this.renderEditProfileSheetContent()
        } else if (this.activeSheet === HOME_SHEET_WIRELESS_SHARE) {
          this.renderWirelessShareSheetContent()
        } else if (this.activeSheet === HomeActiveSheet.MINUTES_HISTORY) {
          this.renderMinutesHistorySheetContent()
        } else {
          this.renderRecordSheetContent()
        }
      }
      .width('100%')
      .scrollBar(BarState.Off)
    }
  }

  @Builder
  private renderCatalogLists() {
    List({ space: 12 }) {
      if (!this.isWideLayout) {
        if (this.hasActiveMeeting) {
          ListItem() {
            this.renderActiveMeetingBanner()
          }
        }
        ListItem() {
          this.renderAuroraHeroCard()
        }
        ListItem() {
          this.renderQuickActionPills()
        }
        ListItem() {
          this.renderHomeAssistantEntry()
        }
      }

      ListItem() {
        Row() {
          Row({ space: 8 }) {
            Text(HomeStrings.fmt('upcoming_header', this.appLangCode, this.scheduleCount))
              .fontSize(14)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
            if (this.catalogLoading) {
              LoadingProgress()
                .width(14)
                .height(14)
                .color(this.palette().accent)
                .accessibilityLevel('no')
            }
          }
          .alignItems(VerticalAlign.Center)
          .padding({
            left: isSimpleEffectMode(this.effectMode) ? 0 : 10,
            right: isSimpleEffectMode(this.effectMode) ? 0 : 10,
            top: isSimpleEffectMode(this.effectMode) ? 0 : 4,
            bottom: isSimpleEffectMode(this.effectMode) ? 0 : 4
          })
          .borderRadius(999)
          .backgroundColor(controlPillGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
          .border({
            width: isSimpleEffectMode(this.effectMode) ? 0 : 1,
            color: this.palette().glassBorder
          })

          Text(this.t('new_schedule_link'))
            .fontSize(12)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().accent)
            .padding({ left: 10, right: 10, top: 5, bottom: 5 })
            .borderRadius(999)
            .backgroundColor(controlPillGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
            .border({
              width: isSimpleEffectMode(this.effectMode) ? 0 : 1,
              color: this.palette().glassBorder
            })
            .onClick(() => {
              this.openScheduleSheet();
            })
        }
        .width('100%')
        .justifyContent(FlexAlign.SpaceBetween)
        .alignItems(VerticalAlign.Center)
      }

      if (this.scheduleCount === 0 && this.catalogLoading) {
        ListItem() {
          this.renderScheduleSkeletonCard('62%', '42%')
        }
        ListItem() {
          this.renderScheduleSkeletonCard('74%', '48%')
        }
        ListItem() {
          this.renderScheduleSkeletonCard('54%', '36%')
        }
      } else if (this.scheduleCount === 0) {
        ListItem() {
          CohavoraCard({ glass: true, cardPadding: 16, cardRadius: 16 }) {
            Column({ space: 4 }) {
              Text(this.t('empty_schedule_title'))
                .fontSize(13.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
              Text(this.t('empty_schedule_hint'))
                .fontSize(12)
                .fontColor(this.palette().textSub)
            }
            .width('100%')
            .alignItems(HorizontalAlign.Start)
          }
        }
      }

      LazyForEach(
        this.scheduleDataSource,
        (item: ScheduledMeetingItem) => {
          ListItem() {
            ScheduleMeetingDelegate({
              item: item,
              isActiveMeeting: this.matchesActiveMeeting(item),
              onInspect: (target: ScheduledMeetingItem) => {
                this.openDetailSheet(target);
              },
              onEnter: (target: ScheduledMeetingItem) => {
                this.handleEnterScheduledClick(target);
              },
              onCancel: (meetingId: string) => {
                this.callbacks.onCancelMeeting(meetingId);
              }
            })
            .reuseId('home_schedule_row')
          }
        },
        (item: ScheduledMeetingItem) => scheduleItemKey(item)
      )

      ListItem() {
        Row() {
          Text(HomeStrings.fmt('history_header', this.appLangCode, this.historyCount))
            .fontSize(14)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .padding({
              left: isSimpleEffectMode(this.effectMode) ? 0 : 10,
              right: isSimpleEffectMode(this.effectMode) ? 0 : 10,
              top: isSimpleEffectMode(this.effectMode) ? 0 : 4,
              bottom: isSimpleEffectMode(this.effectMode) ? 0 : 4
            })
            .borderRadius(999)
            .backgroundColor(controlPillGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
            .border({
              width: isSimpleEffectMode(this.effectMode) ? 0 : 1,
              color: this.palette().glassBorder
            })
        }
        .width('100%')
        .padding({ top: 6 })
      }

      if (this.historyCount === 0) {
        ListItem() {
          CohavoraCard({ cardPadding: 16, cardRadius: 16 }) {
            Column({ space: 4 }) {
              Text(this.t('empty_history_title'))
                .fontSize(13.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
              Text(this.t('empty_history_hint'))
                .fontSize(12)
                .fontColor(this.palette().textSub)
            }
            .width('100%')
            .alignItems(HorizontalAlign.Start)
          }
        }
      }

      LazyForEach(
        this.historyDataSource,
        (record: MeetingRecordItem) => {
          ListItem() {
            MeetingHistoryDelegate({
              record: record,
              onInspectRecord: (target: MeetingRecordItem) => {
                this.openRecordSheet(target);
              }
            })
            .reuseId('home_history_row')
          }
        },
        (record: MeetingRecordItem) => historyRecordKey(record)
      )
    }
    .width('100%')
    .layoutWeight(1)
    .padding({ left: 16, right: 16, top: 12 })
    .contentEndOffset(this.effectiveBottomInsetVp())
    .scrollBar(BarState.Off)
    .edgeEffect(EdgeEffect.Spring)
    .cachedCount(6)
  }

  build() {
    Stack({ alignContent: Alignment.Top }) {
      EffectBackground({
        scene: EffectScene.FULL_WINDOW,
        input: this.effectInput,
        renderBackground: true,
        phase: (this.isTabActive && !this.sheetVisible && !this.hasActiveMeeting) ? EffectState.IDLE : EffectState.SUSPENDED
      })
      Column() {
        this.renderTopBar()

        if (this.toastText.length > 0) {
          Row() {
            Text(this.toastText)
              .fontSize(12)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().accent)
              .layoutWeight(1)
            Text('✕')
              .fontSize(12)
              .fontColor(this.palette().textMuted)
              .onClick(() => {
                this.toastText = '';
              })
          }
          .width('100%')
          .padding({ left: 16, right: 16, top: 6, bottom: 6 })
          .backgroundColor(this.palette().accentSoft)
        }

        if (this.onlineSessionsCount() > 1) {
          Row({ space: 8 }) {
            Text(HomeStrings.fmt('multi_device_banner', this.appLangCode, this.onlineSessionsCount()))
              .fontSize(12)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().text)
              .layoutWeight(1)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
            Text('>')
              .fontSize(12)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().textSub)
          }
          .width('100%')
          .padding({ left: 16, right: 16, top: 8, bottom: 8 })
          .backgroundColor(cardAltGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
          .onClick(() => {
            this.openActiveSessionsSheet();
          })
        }

        Column() {
          if (this.isWideLayout) {
            Row({ space: 16 }) {
              Scroll() {
                Column({ space: 12 }) {
                  if (this.hasActiveMeeting) {
                    this.renderActiveMeetingBanner()
                  }
                  this.renderAuroraHeroCard()
                  this.renderQuickActionPills()
                  this.renderHomeAssistantEntry()
                }
                .width('100%')
                .padding({ left: 16, top: 12, bottom: this.effectiveBottomInsetVp() })
              }
              .width('44%')
              .height('100%')
              .align(Alignment.TopStart)
              .scrollBar(BarState.Off)

              Column() {
                this.renderCatalogLists()
              }
              .layoutWeight(1)
              .height('100%')
            }
            .width('100%')
            .layoutWeight(1)
          } else {
            this.renderCatalogLists()
          }
        }
        .width('100%')
        .layoutWeight(1)
      }
      .width('100%')
      .height('100%')
    }
    .id(CohavoraTestTags.HOME_SCREEN)
    .width('100%')
    .height('100%')
    .backgroundColor(this.palette().bg)
    .onTouch((event: TouchEvent) => this.effectInput.handle(event))
    .onSizeChange((_oldSize: SizeOptions, newSize: SizeOptions) => {
      const widthVp: number = Number(newSize.width);
      if (widthVp > 0) {
        this.isWideLayout = this.expandedWindow || widthVp >= 600;
      }
    })
    .bindSheet($$this.sheetVisible, this.renderActiveSheetBuilder(), {
      keyboardAvoidMode: this.activeSheet === HomeActiveSheet.AI_COPILOT
        ? SheetKeyboardAvoidMode.TRANSLATE_AND_RESIZE : SheetKeyboardAvoidMode.TRANSLATE_AND_SCROLL,
      height: (this.activeSheet === HomeActiveSheet.AI_COPILOT || this.activeSheet === HomeActiveSheet.ACTIVE_SESSIONS)
        ? SheetSize.LARGE
        : SheetSize.FIT_CONTENT,
      dragBar: true,
      showClose: this.activeSheet !== HomeActiveSheet.AI_COPILOT && this.activeSheet !== HomeActiveSheet.MINUTES_HISTORY,
      backgroundColor: this.palette().surface,
      onDisappear: () => {
        this.closeSheet();
      }
    })
  }
}

function formatSessionTimeLabel(tsMs: number): string {
  if (tsMs <= 0) {
    return '--';
  }
  const d: Date = new Date(tsMs);
  const mm: string = String(d.getMonth() + 1).padStart(2, '0');
  const dd: string = String(d.getDate()).padStart(2, '0');
  const hh: string = String(d.getHours()).padStart(2, '0');
  const mi: string = String(d.getMinutes()).padStart(2, '0');
  return `${mm}-${dd} ${hh}:${mi}`;
}

function formatSessionPlatformLabel(platform: string, platformGroup: string): string {
  const clean: string = platform.trim().toLowerCase();
  if (clean === 'windows') {
    return 'Windows';
  }
  if (clean === 'macos') {
    return 'macOS';
  }
  if (clean === 'linux') {
    return 'Linux';
  }
  if (clean === 'android') {
    return 'Android';
  }
  if (clean === 'ios') {
    return 'iOS';
  }
  if (clean === 'harmonyos') {
    return 'HarmonyOS';
  }
  if (clean === 'web') {
    return 'Web';
  }
  if (clean === 'legacy') {
    return 'Legacy';
  }
  if (platform.trim().length > 0) {
    return platform.trim();
  }
  if (platformGroup.trim().length > 0) {
    return platformGroup.trim();
  }
  return '-';
}
