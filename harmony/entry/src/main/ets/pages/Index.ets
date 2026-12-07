// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { curves } from '@kit.ArkUI';
import {
  APP_LANGUAGE_STORAGE_KEY,
  AiAgentProfile,
  AiCaptionDisplayMode,
  AiChatMode,
  AiSecretStoragePolicy,
  AppStrings,
  AppUpdateCheckPhase,
  AppearanceMode,
  CallPhase,
  ContactUser,
  CopilotContextChipKind,
  CopilotSlashCommand,
  FriendRequestStatus,
  MediaIntentOutcome,
  VoiceInputTarget
} from 'core_model';
import {
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_IS_EXPANDED_LAYOUT_KEY,
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraCard,
  CohavoraHeroCard,
  CohavoraLogoMark,
  CohavoraNavigationRail,
  CohavoraOutlineButton,
  CohavoraPrimaryButton,
  CohavoraTestTags,
  FloatingGlassNavBar,
  StatusBadgePill,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';
import { LoginScreen } from 'feature_auth';
import { HomeScreen } from 'feature_home';
import { ContactsScreen } from 'feature_contacts';
import { SettingsScreen, AiSettingsProfileScope } from 'feature_settings';
import { MeetingScreen } from 'feature_meeting';
import { StructuredMeetingMinutes } from 'core_media';
import { ShareScreen } from 'feature_share';
import { WhiteboardScreen } from 'feature_whiteboard';
import { AnnotationScreen } from 'feature_annotation';
import { CallOverlay } from '../CallOverlay';
import { COHAVORA_STARTUP_READY_KEY } from '../EntryRuntimeBridge';
import { EntryStrings } from '../EntryStrings';
import {
  AppSecondaryRoute,
  AppSessionController,
  SessionUiSnapshot
} from '../AppSessionController';
import { PIP_SURFACE_COMPONENT_ID } from '../PipAndSubWindowController';

@Entry
@Component
struct Index {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();
  @StorageLink(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;
  @StorageLink(COHAVORA_BOTTOM_INSET_VP_KEY) bottomAvoidInsetVp: number = 0;
  @StorageLink(COHAVORA_IS_EXPANDED_LAYOUT_KEY) isExpandedLayout: boolean = false;
  @StorageLink(COHAVORA_STARTUP_READY_KEY) @Watch('onStartupReadyChanged') startupReady: boolean = false;

  @State snapshot: SessionUiSnapshot | null = null;
  @State keyPromptVisible: boolean = false;
  @State keyPromptLabel: string = '';
  @State keyDraft: string = '';
  private completeKeyPrompt: ((key: string) => void) | null = null;
  @State splashHoldElapsed: boolean = false;
  @State splashOpacity: number = 1.0;
  @State splashScale: number = 1.0;
  @State splashDismissed: boolean = false;
  @State shareElapsedMs: number = 0;
  @State animFromTabIdx: number = -1;
  @State animToTabIdx: number = -1;
  @State fromTabOpacity: number = 1.0;
  @State toTabOpacity: number = 1.0;

  private mainTabsController: TabsController = new TabsController();
  private tabTransitionSeq: number = 0;

  private controller: AppSessionController | null = null;
  private listener: ((snap: SessionUiSnapshot) => void) | null = null;
  private splashHoldTimerId: number = -1;
  private splashFadeTimerId: number = -1;
  private shareTimerId: number = -1;
  private shareStartedAtMs: number = 0;

  aboutToAppear(): void {
    const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
    const ctrl: AppSessionController = AppSessionController.getOrCreate(ctx);
    this.controller = ctrl;

    ctrl.requestRoomKey = (label: string): Promise<string> => {
      if (this.completeKeyPrompt !== null) return Promise.resolve('');
      return new Promise<string>((resolve) => {
        this.completeKeyPrompt = resolve;
        this.keyPromptLabel = label || AppStrings.get('meeting_shared_key');
        this.keyPromptVisible = true;
      });
    };
    const listener = (snap: SessionUiSnapshot) => {
      if (this.snapshot !== null && this.snapshot.session !== snap.session) this.finishKeyPrompt('');
      if (snap.statusBannerText && snap.statusBannerText !== this.snapshot?.statusBannerText) {
        this.getUIContext().getPromptAction().showToast({ message: snap.statusBannerText });
      }
      this.snapshot = snap;
      if (!snap.inMeeting && snap.activeTab === 'meeting') {
        ctrl.selectTab('home');
      }
      this.syncShareElapsedTimer(snap.meetingState.screenShareEnabled);
      this.tryDismissSplash();
    };
    this.listener = listener;
    ctrl.addListener(listener);
    ctrl.bootstrap();

    // Enforce bounded <= 350ms splash display even when initialization resolves earlier or later
    this.splashHoldTimerId = setTimeout(() => {
      this.splashHoldElapsed = true;
      this.tryDismissSplash();
    }, 350);
  }

  aboutToDisappear(): void {
    if (this.splashHoldTimerId >= 0) {
      clearTimeout(this.splashHoldTimerId);
      this.splashHoldTimerId = -1;
    }
    if (this.splashFadeTimerId >= 0) {
      clearTimeout(this.splashFadeTimerId);
      this.splashFadeTimerId = -1;
    }
    this.stopShareElapsedTimer();
    if (this.controller !== null && this.listener !== null) {
      this.controller.removeListener(this.listener);
      this.controller.requestRoomKey = null;
    }
    this.listener = null;
    this.finishKeyPrompt('');
  }

  onBackPress(): boolean {
    if (this.keyPromptVisible) {
      this.finishKeyPrompt('');
      return true;
    }
    if (this.controller !== null && this.controller.onBackPressed()) {
      return true;
    }
    try {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext | undefined;
      if (ctx !== undefined) {
        ctx.moveAbilityToBackground().catch(() => {});
      }
    } catch (_err) {
    }
    return true;
  }

  onStartupReadyChanged(): void {
    this.tryDismissSplash();
  }

  private syncShareElapsedTimer(active: boolean): void {
    if (active) {
      if (this.shareTimerId < 0) {
        this.shareStartedAtMs = Date.now();
        this.shareElapsedMs = 0;
        this.controller?.updateShareFloatingState(0);
        this.shareTimerId = setInterval(() => {
          this.shareElapsedMs = Math.max(0, Date.now() - this.shareStartedAtMs);
          this.controller?.updateShareFloatingState(this.shareElapsedMs);
        }, 1000);
      }
    } else {
      this.stopShareElapsedTimer();
      this.controller?.updateShareFloatingState(0);
    }
  }

  private stopShareElapsedTimer(): void {
    if (this.shareTimerId >= 0) {
      clearInterval(this.shareTimerId);
      this.shareTimerId = -1;
    }
    this.shareStartedAtMs = 0;
    this.shareElapsedMs = 0;
  }

  private tryDismissSplash(): void {
    if (this.splashDismissed) {
      return;
    }
    const controllerReady: boolean = this.snapshot !== null && this.snapshot.initialized;
    if (this.splashHoldElapsed || (this.startupReady && controllerReady)) {
      if (this.splashOpacity > 0) {
        this.splashOpacity = 0;
        this.splashScale = 1.04;
        if (this.splashFadeTimerId < 0) {
          this.splashFadeTimerId = setTimeout(() => {
            this.splashDismissed = true;
          }, 145);
        }
      }
    }
  }

  private pendingFriendRequestCount(snap: SessionUiSnapshot): number {
    let count: number = 0;
    const reqs = snap.directory.friendRequests;
    for (let i: number = 0; i < reqs.length; i++) {
      if (reqs[i].handleResult === FriendRequestStatus.PENDING) {
        count += 1;
      }
    }
    return count;
  }

  private shouldShowNavBar(snap: SessionUiSnapshot): boolean {
    if (snap.session === null) {
      return false;
    }
    if (snap.activeRoute !== AppSecondaryRoute.NONE) {
      return false;
    }
    if (snap.activeTab === 'meeting' && snap.inMeeting) {
      return false;
    }
    if (snap.activeTab === 'settings' && snap.settingsInSubPage) {
      return false;
    }
    if (
      snap.callSession !== null &&
      snap.callSession.phase !== CallPhase.IDLE &&
      snap.callSession.phase !== CallPhase.ENDED &&
      !snap.callSession.isIncoming
    ) {
      return false;
    }
    return true;
  }

  private resolveDisplayName(snap: SessionUiSnapshot): string {
    if (snap.profile !== null && snap.profile.nickname.trim().length > 0) {
      return snap.profile.nickname;
    }
    if (snap.session !== null && snap.session.nickname.trim().length > 0) {
      return snap.session.nickname;
    }
    return snap.session !== null ? snap.session.userId : '';
  }

  private resolveAccountEmail(snap: SessionUiSnapshot): string {
    if (snap.profile !== null && snap.profile.email.trim().length > 0) {
      return snap.profile.email;
    }
    return snap.savedAccount.length > 0
      ? snap.savedAccount
      : (snap.session !== null ? snap.session.userId : '');
  }

  private resolveTabIndex(activeTab: string): number {
    if (activeTab === 'contacts') {
      return 1;
    }
    if (activeTab === 'meeting') {
      return 2;
    }
    if (activeTab === 'settings') {
      return 3;
    }
    return 0;
  }

  private effectiveActiveTab(snap: SessionUiSnapshot): string {
    if (!snap.inMeeting && snap.activeTab === 'meeting') {
      return 'home';
    }
    return snap.activeTab;
  }

  private resolveCallOverlayIsMeetingInvite(snap: SessionUiSnapshot): boolean {
    if (snap.incomingBanner !== null && snap.incomingBanner.visible) {
      return snap.incomingBanner.isMeetingInvite === true;
    }
    if (snap.callSession !== null) {
      return snap.callSession.isMeetingInvite === true;
    }
    return false;
  }

  private resolveCallOverlayMeetingTitle(snap: SessionUiSnapshot): string {
    if (snap.incomingBanner !== null && snap.incomingBanner.visible) {
      return snap.incomingBanner.meetingTitle !== undefined ? snap.incomingBanner.meetingTitle : '';
    }
    if (snap.callSession !== null) {
      return snap.callSession.meetingTitle !== undefined ? snap.callSession.meetingTitle : '';
    }
    return '';
  }

  private resolveCallOverlayE2eeEnabled(snap: SessionUiSnapshot): boolean {
    if (snap.incomingBanner !== null && snap.incomingBanner.visible) {
      return snap.incomingBanner.e2eeEnabled === true || snap.incomingBanner.e2eeRequired === true;
    }
    if (snap.callSession !== null) {
      return snap.callSession.e2eeEnabled === true || snap.callSession.e2eeRequired;
    }
    return false;
  }

  private isCurrentRoomHost(snap: SessionUiSnapshot): boolean {
    if (snap.session === null) {
      return false;
    }
    return snap.meetingState.hostIdentity.length === 0 ||
      snap.meetingState.hostIdentity === snap.session.userId;
  }

  private findShareParticipantName(snap: SessionUiSnapshot): string {
    const id: string = snap.meetingState.activeShareParticipantId;
    const list = snap.meetingState.participants;
    for (let i: number = 0; i < list.length; i++) {
      if (list[i].identity === id) {
        return list[i].displayName;
      }
    }
    return id;
  }

  @Builder
  private renderMeetingLobby() {
    Column({ space: 18 }) {
      CohavoraHeroCard({ cardPadding: 22 }) {
        Column({ space: 12 }) {
          CohavoraLogoMark({ sizeVp: 48 })
          Text(EntryStrings.meetingLobbyTitle())
            .fontSize(22)
            .fontWeight(FontWeight.Bold)
            .fontColor(paletteForMode(this.themeMode).text)
          Text(EntryStrings.meetingLobbyDesc())
            .fontSize(13)
            .fontColor(paletteForMode(this.themeMode).textSub)

          CohavoraPrimaryButton({
            label: EntryStrings.startQuickMeeting(),
            onAction: () => {
              if (this.controller !== null) {
                this.controller.createImmediateMeeting();
              }
            }
          })

          CohavoraOutlineButton({
            label: EntryStrings.openShareConsole(),
            onAction: () => {
              if (this.controller !== null) {
                this.controller.openSecondaryRoute(AppSecondaryRoute.SHARE_CONSOLE);
              }
            }
          })

          CohavoraOutlineButton({
            label: EntryStrings.goToHomeJoin(),
            onAction: () => {
              if (this.controller !== null) {
                this.controller.selectTab('home');
              }
            }
          })
        }
        .alignItems(HorizontalAlign.Start)
        .width('100%')
      }
    }
    .width('100%')
    .height('100%')
    .justifyContent(FlexAlign.Center)
    .padding({
      left: 20,
      right: 20,
      top: Math.max(16, this.topAvoidInsetVp + 8),
      bottom: 96
    })
    .backgroundColor(paletteForMode(this.themeMode).bg)
  }

  @Builder
  private renderUpdatePrompt() {
    if (
      this.snapshot !== null &&
      this.snapshot.updateState.info !== null &&
      (this.snapshot.updateState.phase === AppUpdateCheckPhase.AVAILABLE ||
        this.snapshot.updateState.phase === AppUpdateCheckPhase.DOWNLOADING ||
        this.snapshot.updateState.phase === AppUpdateCheckPhase.READY_TO_INSTALL)
    ) {
      Column() {
        Column() {
          CohavoraCard({ cardPadding: 18 }) {
            Column({ space: 10 }) {
              Row({ space: 8 }) {
                Text(EntryStrings.updateAvailableTitle())
                  .fontSize(17)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(paletteForMode(this.themeMode).text)
                  .layoutWeight(1)
                if (this.snapshot.updateState.info !== null && this.snapshot.updateState.info.forceUpdate) {
                  StatusBadgePill({
                    text: EntryStrings.updateForceBadge(),
                    tone: StatusBadgeTone.DANGER
                  })
                }
              }
              .width('100%')

              if (this.snapshot.updateState.info !== null) {
                Text(`v${this.snapshot.updateState.info.latestVersionName} · ${this.snapshot.updateState.info.releaseNotes}`)
                  .fontSize(13)
                  .fontColor(paletteForMode(this.themeMode).textSub)
                  .width('100%')
              }

              if (this.snapshot.updateState.phase === AppUpdateCheckPhase.DOWNLOADING) {
                Progress({
                  value: this.snapshot.updateState.downloadProgressPct ?? 0,
                  total: 100,
                  type: ProgressType.Linear
                })
                  .width('100%')
                  .color(paletteForMode(this.themeMode).accent)

                Text(EntryStrings.updateDownloading(this.snapshot.updateState.downloadProgressPct ?? 0))
                  .fontSize(12)
                  .fontColor(paletteForMode(this.themeMode).textSub)
                  .width('100%')

                CohavoraOutlineButton({
                  label: EntryStrings.updateCancel(),
                  onAction: () => {
                    if (this.controller !== null) {
                      this.controller.cancelUpdateDownload();
                    }
                  }
                })
                .width('100%')
              } else {
                Row({ space: 10 }) {
                  if (this.snapshot.updateState.info === null || !this.snapshot.updateState.info.forceUpdate) {
                    CohavoraOutlineButton({
                      label: EntryStrings.updateLater(),
                      onAction: () => {
                        if (this.controller !== null) {
                          this.controller.dismissUpdateDialog();
                        }
                      }
                    })
                    .layoutWeight(1)
                  }
                  CohavoraPrimaryButton({
                    label: this.snapshot.updateState.phase === AppUpdateCheckPhase.READY_TO_INSTALL
                      ? EntryStrings.updateReadyInstall()
                      : EntryStrings.updateDownload(),
                    onAction: () => {
                      if (this.controller !== null) {
                        this.controller.triggerUpdateAction();
                      }
                    }
                  })
                  .layoutWeight(1)
                }
                .width('100%')
              }
            }
            .width('100%')
          }
        }
        .width('90%')
        .constraintSize({ maxWidth: 420 })
        .transition(
          TransitionEffect.OPACITY
            .combine(TransitionEffect.scale({ x: 0.92, y: 0.92 }))
            .animation({ curve: curves.springMotion(0.28, 0.86) })
        )
      }
      .width('100%')
      .height('100%')
      .justifyContent(FlexAlign.Center)
      .backgroundColor('#88000000')
      .transition(TransitionEffect.OPACITY.animation({ duration: 160, curve: Curve.EaseOut }))
    }
  }

  @Builder
  private renderDisconnectNoticeModal() {
    if (
      this.snapshot !== null &&
      this.controller !== null &&
      this.snapshot.disconnectNoticeMessage.length > 0
    ) {
      Column() {
        Column() {
          CohavoraCard({ cardPadding: 18 }) {
            Column({ space: 12 }) {
              Text(EntryStrings.disconnectNoticeTitle())
                .fontSize(17)
                .fontWeight(FontWeight.Bold)
                .fontColor(paletteForMode(this.themeMode).text)
                .width('100%')

              Text(this.snapshot.disconnectNoticeMessage)
                .fontSize(13)
                .fontColor(paletteForMode(this.themeMode).textSub)
                .width('100%')

              CohavoraPrimaryButton({
                label: EntryStrings.disconnectNoticeConfirm(),
                onAction: () => {
                  if (this.controller !== null) {
                    this.controller.dismissDisconnectNotice();
                  }
                }
              })
            }
            .width('100%')
          }
        }
        .width('90%')
        .constraintSize({ maxWidth: 400 })
        .transition(
          TransitionEffect.OPACITY
            .combine(TransitionEffect.scale({ x: 0.92, y: 0.92 }))
            .animation({ curve: curves.springMotion(0.28, 0.86) })
        )
      }
      .width('100%')
      .height('100%')
      .justifyContent(FlexAlign.Center)
      .backgroundColor('#88000000')
      .transition(TransitionEffect.OPACITY.animation({ duration: 160, curve: Curve.EaseOut }))
    }
  }

  private finishKeyPrompt(value: string): void {
    const resolve = this.completeKeyPrompt;
    this.completeKeyPrompt = null;
    this.keyPromptVisible = false;
    this.keyDraft = '';
    resolve?.(value);
  }

  @Builder
  private renderKeyPrompt() {
    Column({ space: 12 }) {
      Text(this.keyPromptLabel).fontColor(paletteForMode(this.themeMode).text)
      TextInput({ text: this.keyDraft, placeholder: AppStrings.get('meeting_shared_key') })
        .type(InputType.Password)
        .enableAutoFill(false)
        .maxLength(4096)
        .onChange((value: string) => { this.keyDraft = value; })
      CohavoraPrimaryButton({
        label: AppStrings.get('action_confirm'),
        onAction: () => { if (this.keyDraft.trim()) this.finishKeyPrompt(this.keyDraft.trim()); }
      })
      CohavoraOutlineButton({
        label: AppStrings.get('action_cancel'),
        onAction: () => { this.finishKeyPrompt(''); }
      })
    }.width('100%').padding(20)
  }

  private resolveTabOpacity(idx: number): number {
    if (idx === this.animFromTabIdx) {
      return this.fromTabOpacity;
    }
    if (idx === this.animToTabIdx) {
      return this.toTabOpacity;
    }
    return 1.0;
  }

  private resolveTabZIndex(idx: number): number {
    const activeIdx: number = this.snapshot !== null
      ? this.resolveTabIndex(this.effectiveActiveTab(this.snapshot))
      : 0;
    return idx === this.animToTabIdx || idx === activeIdx ? 2 : 1;
  }

  private selectMainTabWithMotion(tabId: string): void {
    const safeTab: string = tabId === 'meeting' && this.snapshot !== null && !this.snapshot.inMeeting
      ? 'home'
      : tabId;
    const nextIdx: number = this.resolveTabIndex(safeTab);
    if (this.controller !== null) {
      this.controller.selectTab(safeTab);
    }
    try {
      this.mainTabsController.changeIndex(nextIdx);
    } catch (_err) {
    }
  }

  @Builder
  private renderMainTabs(navBottomInsetVp: number) {
    if (this.snapshot !== null && this.controller !== null) {
      Tabs({
        index: this.resolveTabIndex(this.effectiveActiveTab(this.snapshot)),
        controller: this.mainTabsController
      }) {
        TabContent() {
          HomeScreen({
            displayName: this.resolveDisplayName(this.snapshot),
            accountLabel: this.resolveAccountEmail(this.snapshot),
            profileEmail: this.snapshot.profile !== null ? this.snapshot.profile.email : '',
            profilePhone: this.snapshot.profile !== null ? this.snapshot.profile.phoneNumber : '',
            profileSignature: this.snapshot.profile !== null ? (this.snapshot.profile.signature ?? '') : '',
            userMeetingCode: this.snapshot.session !== null ? this.snapshot.session.userId : '',
            serverUrl: this.snapshot.settings.serverUrl,
            catalog: this.snapshot.catalog,
            scheduleDataSource: this.controller.scheduleDataSource,
            historyDataSource: this.controller.historyDataSource,
            contactsDataSource: this.controller.contactsDataSource,
            activeMeetingId: this.snapshot.meetingState.meetingId,
            activeMeetingNumber: this.snapshot.meetingState.meetingNumber,
            activeMeetingTitle: this.snapshot.meetingState.title,
            hasActiveMeeting: this.snapshot.inMeeting,
            bottomNavInsetVp: navBottomInsetVp,
            catalogLoading: this.snapshot.catalogLoading,
            actionBusy: this.snapshot.actionBusy,
            userSettings: this.snapshot.settings,
            savedE2eeKey: this.snapshot.settings.presetE2eeKey,
            copilotMessages: this.snapshot.copilotMessages,
            copilotBusy: this.snapshot.copilotBusy,
            copilotConversationState: this.snapshot.copilotConversationState,
            copilotEndpointConfigured: this.snapshot.copilotEndpointConfigured,
            copilotProfileSummary: this.snapshot.copilotProfileSummary,
            copilotPendingImages: this.snapshot.copilotPendingImages,
            voiceInputState: this.snapshot.voiceInputState,
            copilotSlashCommands: this.controller.getCopilotSlashCommands('', false),
            copilotQuickPromptHints: this.controller.getCopilotQuickPromptHints(false),
            reopenCopilotNonce: this.snapshot.reopenLobbyCopilotNonce,
            savedMinutesList: this.snapshot.savedMinutesList,
            openMinutesHistorySignal: this.snapshot.openMinutesHistorySignal,
            callbacks: this.controller.getHomeCallbacks(),
            onJoinMeetingAndShare: (
              code: string,
              password: string,
              micOn: boolean,
              e2eeEnabled: boolean,
              e2eeKey: string
            ) => {
              this.controller?.joinMeetingAndWirelessShare(code, password, micOn, e2eeEnabled, e2eeKey);
            },
            onStartInstantShareMeeting: (
              micOn: boolean,
              e2eeEnabled: boolean,
              e2eeKey: string
            ) => {
              this.controller?.startWirelessShareQuickMeeting(micOn, e2eeEnabled, e2eeKey);
            },
            onSendCopilotPrompt: (text: string, chips: Array<CopilotContextChipKind>) => {
              this.controller?.sendCopilotPrompt(text, chips);
            },
            onChangeCopilotChatMode: (mode: AiChatMode) => {
              this.controller?.changeCopilotChatMode(mode);
            },
            onToggleCopilotE2eeAuth: (authorized: boolean) => {
              this.controller?.toggleCopilotE2eeAuth(authorized);
            },
            onCreateCopilotSession: () => {
              this.controller?.createCopilotSession();
            },
            onSwitchCopilotSession: (sessionId: string) => {
              this.controller?.switchCopilotSession(sessionId);
            },
            onRenameCopilotSession: (sessionId: string, newTitle: string) => {
              this.controller?.renameCopilotSession(sessionId, newTitle);
            },
            onDeleteCopilotSession: (sessionId: string) => {
              this.controller?.deleteCopilotSession(sessionId);
            },
            onExportCopilotMarkdown: () => {
              this.controller?.exportCopilotMarkdown();
            },
            onRetryCopilotLastTurn: () => {
              this.controller?.retryCopilotLastTurn();
            },
            onRegenerateCopilotMessage: (messageId: string) => {
              this.controller?.regenerateCopilotMessage(messageId);
            },
            onEditAndResendCopilotMessage: (
              messageId: string,
              newText: string,
              chips: Array<CopilotContextChipKind>
            ) => {
              this.controller?.editAndResendCopilotMessage(messageId, newText, chips);
            },
            onToggleCopilotChip: (chip: CopilotContextChipKind) => {
              this.controller?.toggleCopilotChip(chip);
            },
            onCopilotSlashCommand: (command: CopilotSlashCommand) => {
              this.controller?.handleCopilotSlashCommand(command);
            },
            onOpenAiSettings: (subTab?: 'config' | 'speech' | 'copilot', highlightId?: string) => {
              this.controller?.navigateToAiSettingsFromCopilot(
                'lobby',
                subTab !== undefined ? subTab : 'config',
                highlightId
              );
            },
            onPickCopilotImages: () => {
              this.controller?.pickCopilotImages().catch(() => {});
            },
            onRemovePendingCopilotImage: (id: string) => {
              this.controller?.removePendingCopilotImage(id);
            },
            onToggleCopilotVoiceInput: () => {
              this.controller?.toggleCopilotVoiceInput(VoiceInputTarget.LOBBY);
            },
            onCancelCopilotVoiceInput: () => {
              this.controller?.cancelCopilotVoiceInput();
            },
            onClearCopilotVoiceInputError: () => {
              this.controller?.clearCopilotVoiceInputError();
            }
          })
          .width('100%')
          .height('100%')
        }
        .width('100%')
        .height('100%')
        .opacity(this.resolveTabOpacity(0))
        .zIndex(this.resolveTabZIndex(0))

        TabContent() {
          ContactsScreen({
            directory: this.snapshot.directory,
            presence: this.snapshot.presence,
            orgTreeModel: this.controller.orgTreeModel,
            contactsDataSource: this.controller.contactsDataSource,
            friendRequestsDataSource: this.controller.friendRequestsDataSource,
            starredDataSource: this.controller.starredDataSource,
            searchQuery: this.snapshot.contactSearchQuery,
            busy: this.snapshot.contactsBusy,
            bottomNavInsetVp: navBottomInsetVp,
            callbacks: this.controller.getContactsCallbacks()
          })
          .width('100%')
          .height('100%')
        }
        .width('100%')
        .height('100%')
        .opacity(this.resolveTabOpacity(1))
        .zIndex(this.resolveTabZIndex(1))

        TabContent() {
          this.renderMeetingLobby()
        }
        .width('100%')
        .height('100%')
        .opacity(this.resolveTabOpacity(2))
        .zIndex(this.resolveTabZIndex(2))

        TabContent() {
          SettingsScreen({
            settings: this.snapshot.settings,
            displayName: this.resolveDisplayName(this.snapshot),
            accountEmail: this.resolveAccountEmail(this.snapshot),
            accountPhone: this.snapshot.profile !== null ? this.snapshot.profile.phoneNumber : '',
            accountSignature:
              this.snapshot.profile !== null && this.snapshot.profile.signature !== undefined
                ? this.snapshot.profile.signature
                : '',
            userId: this.snapshot.session !== null ? this.snapshot.session.userId : '',
            meetingEngine: this.controller.getMeetingEngine(),
            navRequest: this.snapshot.settingsNavRequest ?? undefined,
            resetToRootNonce: this.snapshot.settingsResetToRootNonce,
            bottomNavInsetVp: this.snapshot.settingsInSubPage ? 0 : navBottomInsetVp,
            appVersion: this.snapshot.appVersion,
            shareConfig: this.snapshot.shareOptions,
            updateState: this.snapshot.updateState,
            hasChatSecret: this.snapshot.hasChatSecret,
            hasSpeechSecret: this.snapshot.hasSpeechSecret,
            savedChatKeyMismatch: this.snapshot.savedChatKeyMismatch,
            chatProbeResult: this.snapshot.chatProbeResult,
            speechProbeResult: this.snapshot.speechProbeResult,
            returnToCallerOnBack: this.snapshot.settingsNavRequest?.returnToCallerOnBack === true,
            callbacks: this.controller.getSettingsCallbacks(),
            onConsumeNavRequest: () => {
              this.controller?.consumeSettingsNavRequest();
            },
            onSaveProfileSecret: (
              scope: AiSettingsProfileScope,
              profileId: string,
              secret: string,
              policy: AiSecretStoragePolicy
            ) => {
              this.controller?.saveProfileSecret(scope, profileId, secret, policy).catch(() => {});
            },
            onClearProfileSecret: (scope: AiSettingsProfileScope, profileId: string) => {
              this.controller?.clearProfileSecret(scope, profileId).catch(() => {});
            },
            onChangeSecretPolicy: (
              scope: AiSettingsProfileScope,
              profileId: string,
              policy: AiSecretStoragePolicy
            ) => {
              this.controller?.changeSecretPolicy(scope, profileId, policy).catch(() => {});
            },
            onSelectProfile: (scope: AiSettingsProfileScope, id: string) => {
              this.controller?.selectProfile(scope, id).catch(() => {});
            },
            onCreateProfile: (scope: AiSettingsProfileScope) => {
              this.controller?.createProfile(scope).catch(() => {});
            },
            onDuplicateProfile: (scope: AiSettingsProfileScope, id: string) => {
              this.controller?.duplicateProfile(scope, id).catch(() => {});
            },
            onDeleteProfile: (scope: AiSettingsProfileScope, id: string) => {
              this.controller?.deleteProfile(scope, id).catch(() => {});
            },
            onProbeChat: (profile: AiAgentProfile, draftKey?: string) => {
              this.controller?.probeChatProfile(profile, draftKey).catch(() => {});
            },
            onProbeSpeech: (endpointUrl: string, model: string, draftKey?: string) => {
              this.controller?.probeSpeechProfile(endpointUrl, model, draftKey).catch(() => {});
            },
            onClearAiHistory: () => {
              this.controller?.clearCurrentAccountAiHistory();
            },
            onNavigateBackToCaller: () => {
              this.controller?.returnFromAiSettingsToCaller();
            },
            onBackHandlerRegister: (fn: () => boolean) => {
              if (this.controller !== null) {
                this.controller.registerSettingsBackHandler(fn);
              }
            },
            onSubPageChanged: (inSubPage: boolean) => {
              if (this.controller !== null) {
                this.controller.setSettingsInSubPage(inSubPage);
              }
            }
          })
          .width('100%')
          .height('100%')
        }
        .width('100%')
        .height('100%')
        .opacity(this.resolveTabOpacity(3))
        .zIndex(this.resolveTabZIndex(3))
      }
      .barHeight(0)
      .scrollable(false)
      .animationDuration(0)
      .customContentTransition((from: number, to: number): TabContentAnimatedTransition => {
        return {
          timeout: 180,
          transition: (proxy: TabContentTransitionProxy): void => {
            const seq: number = ++this.tabTransitionSeq;
            if (from === to) {
              this.animFromTabIdx = -1;
              this.animToTabIdx = -1;
              this.fromTabOpacity = 1.0;
              this.toTabOpacity = 1.0;
              proxy.finishTransition();
              return;
            }
            this.animFromTabIdx = proxy.from;
            this.animToTabIdx = proxy.to;
            this.fromTabOpacity = 1.0;
            this.toTabOpacity = 0.0;
            this.getUIContext().animateTo(
              {
                duration: 120,
                curve: Curve.EaseOut,
                onFinish: () => {
                  if (seq === this.tabTransitionSeq) {
                    this.animFromTabIdx = -1;
                    this.animToTabIdx = -1;
                    this.fromTabOpacity = 1.0;
                    this.toTabOpacity = 1.0;
                  }
                  proxy.finishTransition();
                }
              },
              () => {
                this.fromTabOpacity = 0.0;
                this.toTabOpacity = 1.0;
              }
            );
          }
        };
      })
      .width('100%')
      .height('100%')
    }
  }

  build() {
    Stack({ alignContent: Alignment.Bottom }) {
      if (this.snapshot !== null && this.controller !== null) {
        if (this.snapshot.session === null) {
          LoginScreen({
            savedAccount: this.snapshot.savedAccount,
            hasSavedToken: this.snapshot.hasSavedToken,
            biometricAvailable: this.snapshot.biometricAvailable,
            biometricProtected: this.snapshot.biometricProtected,
            rememberAccount: this.snapshot.rememberAccount,
            autoLogin: this.snapshot.autoLogin,
            serverUrl: this.snapshot.settings.serverUrl,
            regUrl: this.snapshot.regUrl,
            allowHttp: this.snapshot.settings.allowHttpCleartext,
            busy: this.snapshot.authBusy,
            errorText: this.snapshot.authError,
            infoText: this.snapshot.authInfo,
            callbacks: this.controller.getLoginCallbacks()
          })
          .width('100%')
          .height('100%')
          .transition(
            TransitionEffect.OPACITY
              .combine(TransitionEffect.scale({ x: 0.97, y: 0.97 }))
              .animation({ curve: curves.springMotion(0.32, 0.88) })
          )
        } else {
          if (this.snapshot.activeRoute === AppSecondaryRoute.SHARE_CONSOLE) {
            ShareScreen({
              roomHandle: this.controller.getMeetingEngine().getRoomHandle(),
              meetingTitle: this.snapshot.meetingState.title,
              inMeeting: this.snapshot.inMeeting,
              roomConnected: this.snapshot.meetingState.connected,
              canParticipantsShare: this.snapshot.meetingState.canParticipantsShareScreen,
              isHost: this.isCurrentRoomHost(this.snapshot),
              isLocalSharing: this.snapshot.meetingState.screenShareEnabled,
              isPaused: this.controller.getMeetingEngine().getScreenShareManager().isPaused(),
              capturedContentVisible: this.snapshot.meetingState.screenShareCapturedContentVisible,
              elapsedMs: this.shareElapsedMs,
              remoteSharerId: this.snapshot.meetingState.activeShareParticipantId,
              remoteSharerName: this.findShareParticipantName(this.snapshot),
              remoteShareTrackSid: this.snapshot.meetingState.activeShareTrackSid,
              landscapeRequested: this.snapshot.landscapeShareRequested,
              autoLaunchNonce: this.snapshot.shareAutoLaunchNonce,
              options: this.snapshot.shareOptions,
              remoteControlState: this.controller.getRemoteControlState(),
              qosStats: this.controller.getMeetingEngine().getLatestQos(),
              onOpenWhiteboard: () => {
                if (this.controller !== null) {
                  this.controller.openSecondaryRoute(AppSecondaryRoute.WHITEBOARD);
                }
              },
              onBack: () => {
                if (this.controller !== null) {
                  this.controller.dismissSecondaryRoute();
                }
              },
              onStartShare: (nextOpts) => {
                if (this.controller !== null && this.snapshot !== null) {
                  if (!this.snapshot.inMeeting) {
                    this.getUIContext().getPromptAction().showToast({
                      message: AppStrings.get('error_share_requires_meeting'),
                      duration: 3000
                    });
                    return;
                  }
                  if (!this.snapshot.meetingState.screenShareEnabled) {
                    this.controller.startLocalScreenShare(nextOpts).then((outcome: MediaIntentOutcome) => {
                      if (!outcome.allowed && outcome.reasonMessage.trim().length > 0) {
                        this.getUIContext().getPromptAction().showToast({
                          message: outcome.reasonMessage,
                          duration: 4000
                        });
                      }
                    }).catch(() => {});
                  } else {
                    this.controller.updateShareOptions(nextOpts);
                  }
                }
              },
              onStopShare: () => {
                if (this.controller !== null && this.snapshot !== null && this.snapshot.meetingState.screenShareEnabled) {
                  this.controller.getMeetingEngine().toggleScreenShare(false);
                }
              },
              onTogglePause: () => {
                if (this.controller !== null) {
                  this.controller.toggleScreenSharePaused();
                }
              },
              onSwitchShareSource: () => {
                if (this.controller !== null) {
                  this.controller.switchShareSource();
                }
              },
              onOptionsChange: (nextOpts) => {
                if (this.controller !== null) {
                  this.controller.updateShareOptions(nextOpts);
                  if (this.snapshot !== null && this.snapshot.meetingState.screenShareEnabled) {
                    this.controller.getMeetingEngine().setShareSystemAudioEnabled(nextOpts.captureSystemAudio);
                    this.controller.getMeetingEngine().setShareHighClarityEnabled(nextOpts.highClarity);
                  }
                }
              },
              onToggleRotate: () => {
                if (this.controller !== null) {
                  this.controller.toggleShareOrientation();
                }
              },
              onRequestRemoteControl: () => {
                if (this.controller !== null) {
                  this.controller.requestRemoteControl();
                }
              },
              onReleaseRemoteControl: () => {
                if (this.controller !== null) {
                  this.controller.releaseRemoteControl();
                }
              },
              onSendRemoteControlPayload: (payload: ArrayBuffer) => {
                if (this.controller !== null) {
                  this.controller.sendRemoteControlPayload(payload);
                }
              }
            })
            .width('100%')
            .height('100%')
            .transition(
              TransitionEffect.asymmetric(
                TransitionEffect.OPACITY
                  .combine(TransitionEffect.translate({ y: 24 }))
                  .animation({ duration: 200, curve: Curve.FastOutSlowIn }),
                TransitionEffect.OPACITY
                  .combine(TransitionEffect.translate({ y: 16 }))
                  .animation({ duration: 160, curve: Curve.FastOutSlowIn })
              )
            )
          } else if (this.snapshot.activeRoute === AppSecondaryRoute.WHITEBOARD) {
            WhiteboardScreen({
              roomHandle: this.controller.getMeetingEngine().getRoomHandle(),
              localIdentity: this.snapshot.meetingState.localIdentity,
              isHost: this.isCurrentRoomHost(this.snapshot),
              meetingEngine: this.controller.getMeetingEngine(),
              onClose: () => {
                if (this.controller !== null) {
                  this.controller.dismissSecondaryRoute();
                }
              }
            })
            .width('100%')
            .height('100%')
            .transition(
              TransitionEffect.asymmetric(
                TransitionEffect.OPACITY
                  .combine(TransitionEffect.translate({ y: 24 }))
                  .animation({ duration: 200, curve: Curve.FastOutSlowIn }),
                TransitionEffect.OPACITY
                  .combine(TransitionEffect.translate({ y: 16 }))
                  .animation({ duration: 160, curve: Curve.FastOutSlowIn })
              )
            )
          } else if (this.snapshot.activeRoute === AppSecondaryRoute.ANNOTATION) {
            AnnotationScreen({
              roomHandle: this.controller.getMeetingEngine().getRoomHandle(),
              localIdentity: this.snapshot.meetingState.localIdentity,
              targetStreamId: this.snapshot.meetingState.activeShareTrackSid.length > 0
                ? this.snapshot.meetingState.activeShareTrackSid
                : 'screen_share',
              isSubWindowMode: false,
              annotationBus: this.controller.getMeetingEngine().getAnnotationBus(),
              subWindowController: this.controller.getSubWindowController(),
              onExit: () => {
                if (this.controller !== null) {
                  this.controller.dismissSecondaryRoute();
                }
              }
            })
            .width('100%')
            .height('100%')
            .transition(
              TransitionEffect.asymmetric(
                TransitionEffect.OPACITY
                  .combine(TransitionEffect.translate({ y: 24 }))
                  .animation({ duration: 200, curve: Curve.FastOutSlowIn }),
                TransitionEffect.OPACITY
                  .combine(TransitionEffect.translate({ y: 16 }))
                  .animation({ duration: 160, curve: Curve.FastOutSlowIn })
              )
            )
          } else if (this.snapshot.activeTab === 'meeting' && this.snapshot.inMeeting) {
            MeetingScreen({
              meetingEngine: this.controller.getMeetingEngine(),
              userSettings: this.snapshot.settings,
              initialShareOptions: this.snapshot.shareOptions,
              landscapeShareRequested: this.snapshot.landscapeShareRequested,
              canHostEndAll: this.isCurrentRoomHost(this.snapshot),
              copilotMessages: this.snapshot.copilotMessages,
              copilotBusy: this.snapshot.copilotBusy,
              copilotConversationState: this.snapshot.copilotConversationState,
              copilotEndpointConfigured: this.snapshot.copilotEndpointConfigured,
              copilotProfileSummary: this.snapshot.copilotProfileSummary,
              copilotPendingImages: this.snapshot.copilotPendingImages,
              voiceInputState: this.snapshot.voiceInputState,
              minutesGenerating: this.snapshot.minutesGenerating,
              minutesErrorText: this.snapshot.minutesErrorText,
              minutesSourceLabel: this.snapshot.minutesSourceLabel,
              copilotSlashCommands: this.controller.getCopilotSlashCommands('', true),
              copilotQuickPromptHints: this.controller.getCopilotQuickPromptHints(true),
              reopenCopilotNonce: this.snapshot.reopenMeetingCopilotNonce,
              pipComponentController: this.controller.getPipComponentController(),
              pipSurfaceId: PIP_SURFACE_COMPONENT_ID,
              pipActive: this.snapshot.pipActive,
              onSendCopilotPrompt: (text: string, chips: Array<CopilotContextChipKind>) => {
                this.controller?.sendCopilotPrompt(text, chips);
              },
              onChangeCopilotChatMode: (mode: AiChatMode) => {
                this.controller?.changeCopilotChatMode(mode);
              },
              onToggleCopilotE2eeAuth: (authorized: boolean) => {
                this.controller?.toggleCopilotE2eeAuth(authorized);
              },
              onCreateCopilotSession: () => {
                this.controller?.createCopilotSession();
              },
              onSwitchCopilotSession: (sessionId: string) => {
                this.controller?.switchCopilotSession(sessionId);
              },
              onRenameCopilotSession: (sessionId: string, newTitle: string) => {
                this.controller?.renameCopilotSession(sessionId, newTitle);
              },
              onDeleteCopilotSession: (sessionId: string) => {
                this.controller?.deleteCopilotSession(sessionId);
              },
              onExportCopilotMarkdown: () => {
                this.controller?.exportCopilotMarkdown();
              },
              onRetryCopilotLastTurn: () => {
                this.controller?.retryCopilotLastTurn();
              },
              onRegenerateCopilotMessage: (messageId: string) => {
                this.controller?.regenerateCopilotMessage(messageId);
              },
              onEditAndResendCopilotMessage: (
                messageId: string,
                newText: string,
                chips: Array<CopilotContextChipKind>
              ) => {
                this.controller?.editAndResendCopilotMessage(messageId, newText, chips);
              },
              onToggleCopilotChip: (chip: CopilotContextChipKind) => {
                this.controller?.toggleCopilotChip(chip);
              },
              onCopilotSlashCommand: (command: CopilotSlashCommand) => {
                this.controller?.handleCopilotSlashCommand(command);
              },
              onOpenAiSettings: (subTab?: 'config' | 'speech' | 'copilot', highlightId?: string) => {
                this.controller?.navigateToAiSettingsFromCopilot(
                  'meeting',
                  subTab !== undefined ? subTab : 'config',
                  highlightId
                );
              },
              onCancelAiMinutes: () => {
                this.controller?.cancelAiMeetingMinutes();
              },
              onPickCopilotImages: () => {
                this.controller?.pickCopilotImages().catch(() => {});
              },
              onRemovePendingCopilotImage: (id: string) => {
                this.controller?.removePendingCopilotImage(id);
              },
              onToggleCopilotVoiceInput: () => {
                this.controller?.toggleCopilotVoiceInput(VoiceInputTarget.MEETING);
              },
              onCancelCopilotVoiceInput: () => {
                this.controller?.cancelCopilotVoiceInput();
              },
              onClearCopilotVoiceInputError: () => {
                this.controller?.clearCopilotVoiceInputError();
              },
              onSwitchShareSource: () => {
                this.controller?.switchShareSource();
              },
              onChangeCaptionDisplayMode: (mode: AiCaptionDisplayMode) => {
                this.controller?.changeCaptionDisplayMode(mode);
              },
              onAskCopilot: (prompt: string) => {
                if (this.controller !== null) {
                  this.controller.askCopilot(prompt);
                }
              },
              onCancelCopilot: () => {
                if (this.controller !== null) {
                  this.controller.cancelCopilot();
                }
              },
              onConfirmCopilotAction: (actionId: string) => {
                if (this.controller !== null) {
                  this.controller.confirmCopilotAction(actionId);
                }
              },
              onRejectCopilotAction: (actionId: string) => {
                if (this.controller !== null) {
                  this.controller.rejectCopilotAction(actionId);
                }
              },
              onClearCopilot: () => {
                if (this.controller !== null) {
                  this.controller.clearCopilot();
                }
              },
              onSaveGeneratedMinutes: (minutes: StructuredMeetingMinutes) => {
                if (this.controller !== null) {
                  this.controller.saveGeneratedMinutes(minutes);
                }
              },
              onLeaveCompleted: (endAll: boolean) => {
                if (this.controller !== null) {
                  this.controller.leaveOrEndMeeting(endAll);
                }
              },
              onOpenShareConsole: () => {
                if (this.controller !== null) {
                  this.controller.openSecondaryRoute(AppSecondaryRoute.SHARE_CONSOLE);
                }
              },
              onOpenWhiteboardScreen: () => {
                if (this.controller !== null) {
                  this.controller.openSecondaryRoute(AppSecondaryRoute.WHITEBOARD);
                }
              },
              onOpenSubWindowAnnotation: () => {
                if (this.controller !== null) {
                  this.controller.openSubWindowAnnotation();
                }
              },
              onShareOptionsChanged: (nextOpts) => {
                if (this.controller !== null) {
                  this.controller.updateShareOptions(nextOpts);
                  if (this.snapshot !== null && this.snapshot.meetingState.screenShareEnabled) {
                    this.controller.getMeetingEngine().setShareSystemAudioEnabled(nextOpts.captureSystemAudio);
                    this.controller.getMeetingEngine().setShareHighClarityEnabled(nextOpts.highClarity);
                  }
                }
              },
              onPrivacyShieldActiveChanged: (active: boolean) => {
                if (this.controller !== null) {
                  this.controller.updatePrivacyShieldWindow(active);
                }
              },
              onToggleShareOrientation: () => {
                if (this.controller !== null) {
                  this.controller.toggleShareOrientation();
                }
              },
              onLandscapeLockChanged: (locked: boolean) => {
                if (this.controller !== null) {
                  this.controller.setLandscapeLocked(locked);
                }
              },
              onRequestManualPip: () => {
                if (this.controller !== null) {
                  this.controller.requestManualPip();
                }
              },
              onRemoveParticipantRest: (targetId: string) => {
                if (this.controller !== null) {
                  this.controller.removeMeetingParticipant(targetId);
                }
              },
              onTransferHostRest: (targetId: string) => {
                if (this.controller !== null) {
                  this.controller.transferMeetingHost(targetId);
                }
              }
            })
            .width('100%')
            .height('100%')
            .transition(
              TransitionEffect.asymmetric(
                TransitionEffect.OPACITY
                  .combine(TransitionEffect.translate({ y: 24 }))
                  .animation({ duration: 200, curve: Curve.FastOutSlowIn }),
                TransitionEffect.OPACITY
                  .combine(TransitionEffect.translate({ y: 16 }))
                  .animation({ duration: 160, curve: Curve.FastOutSlowIn })
              )
            )
          } else if (this.isExpandedLayout) {
            Row({ space: 0 }) {
              if (this.shouldShowNavBar(this.snapshot)) {
                CohavoraNavigationRail({
                  activeTabId: this.effectiveActiveTab(this.snapshot),
                  inMeeting: this.snapshot.inMeeting,
                  homeLabel: EntryStrings.tabHome(),
                  contactsLabel: EntryStrings.tabContacts(),
                  meetingLabel: EntryStrings.tabMeeting(),
                  settingsLabel: EntryStrings.tabSettings(),
                  contactsBadgeCount: this.pendingFriendRequestCount(this.snapshot),
                  onSelectTab: (tabId: string) => {
                    this.selectMainTabWithMotion(tabId);
                  }
                })
              }
              Column() {
                this.renderMainTabs(0)
              }
              .layoutWeight(1)
              .height('100%')
            }
            .width('100%')
            .height('100%')
            .transition(
              TransitionEffect.OPACITY
                .combine(TransitionEffect.scale({ x: 0.97, y: 0.97 }))
                .animation({ curve: curves.springMotion(0.32, 0.88) })
            )
          } else {
            Column() {
              this.renderMainTabs(88)
            }
            .width('100%')
            .height('100%')
            .transition(
              TransitionEffect.OPACITY
                .combine(TransitionEffect.scale({ x: 0.97, y: 0.97 }))
                .animation({ curve: curves.springMotion(0.32, 0.88) })
            )
          }

          if (!this.isExpandedLayout && this.shouldShowNavBar(this.snapshot)) {
            FloatingGlassNavBar({
              activeTabId: this.effectiveActiveTab(this.snapshot),
              inMeeting: this.snapshot.inMeeting,
              homeLabel: EntryStrings.tabHome(),
              contactsLabel: EntryStrings.tabContacts(),
              meetingLabel: EntryStrings.tabMeeting(),
              settingsLabel: EntryStrings.tabSettings(),
              contactsBadgeCount: this.pendingFriendRequestCount(this.snapshot),
              onSelectTab: (tabId: string) => {
                this.selectMainTabWithMotion(tabId);
              }
            })
          }
        }

        // Foreground Call Banner & Full-Screen 1v1 Call Stage
        CallOverlay({
          incomingBanner: this.snapshot.incomingBanner,
          callSession: this.snapshot.callSession,
          callRoomHandle: this.snapshot.callRoomHandle,
          callMicOn: this.snapshot.callMicOn,
          callSpeakerOn: this.snapshot.callSpeakerOn,
          callCamOn: this.snapshot.callCamOn,
          isMeetingInvite: this.resolveCallOverlayIsMeetingInvite(this.snapshot),
          meetingTitle: this.resolveCallOverlayMeetingTitle(this.snapshot),
          e2eeEnabled: this.resolveCallOverlayE2eeEnabled(this.snapshot),
          suppressedByShareProtection:
            this.snapshot.meetingState.screenShareEnabled &&
            this.snapshot.shareOptions.callProtection,
          onAcceptIncoming: (callId: string) => {
            if (this.controller !== null) {
              this.controller.acceptIncomingCall(callId);
            }
          },
          onDeclineIncoming: (callId: string) => {
            if (this.controller !== null) {
              this.controller.declineIncomingCall(callId);
            }
          },
          onHangupCall: () => {
            if (this.controller !== null) {
              this.controller.hangupCall();
            }
          },
          onToggleCallMic: () => {
            if (this.controller !== null) {
              this.controller.toggleCallMic();
            }
          },
          onToggleCallSpeaker: () => {
            if (this.controller !== null) {
              this.controller.toggleCallSpeaker();
            }
          },
          onToggleCallCamera: () => {
            if (this.controller !== null) {
              this.controller.toggleCallCamera();
            }
          }
        })
        .width('100%')
        .height('100%')
        .hitTestBehavior(HitTestMode.Transparent)

        this.renderUpdatePrompt()
        this.renderDisconnectNoticeModal()
      }

      // Cold-start Obsidian splash (<=350ms hold + 140ms smooth opacity fade)
      if (!this.splashDismissed) {
        Column({ space: 14 }) {
          CohavoraLogoMark({ sizeVp: 68 })
          Text(EntryStrings.appName())
            .fontSize(26)
            .fontWeight(FontWeight.Bold)
            .fontColor('#FFFFFFFF')
          Text(EntryStrings.splashSubtitle())
            .fontSize(13)
            .fontColor('#FF94A3B8')
        }
        .width('100%')
        .height('100%')
        .justifyContent(FlexAlign.Center)
        .backgroundColor('#FF0D1117')
        .opacity(this.splashOpacity)
        .scale({ x: this.splashScale, y: this.splashScale })
        .animation({ duration: 140, curve: Curve.EaseOut })
      }
    }
    .width('100%')
    .height('100%')
    .backgroundColor(paletteForMode(this.themeMode).bg)
    .bindSheet($$this.keyPromptVisible, this.renderKeyPrompt(), {
      height: SheetSize.FIT_CONTENT,
      backgroundColor: paletteForMode(this.themeMode).surface,
      onDisappear: () => {
        if (this.completeKeyPrompt !== null) {
          this.finishKeyPrompt('');
        }
        if (!this.keyPromptVisible) {
          this.keyPromptLabel = '';
        }
      }
    })
  }
}
