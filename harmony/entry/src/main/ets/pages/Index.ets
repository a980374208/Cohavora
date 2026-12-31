// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { componentUtils, curves } from '@kit.ArkUI';
import {
  APP_LANGUAGE_STORAGE_KEY,
  AiCaptionDisplayMode,
  AiChatMode,
  AppStrings,
  AppUpdateCheckPhase,
  AppearanceMode,
  CallPhase,
  CopilotContextChipKind,
  CopilotFollowupUi,
  CopilotSlashCommand,
  FriendRequestStatus,
  UserSettings,
  VoiceInputTarget,
  WorkspaceMode,
  copyUserSettings,
  isGuestAuthSession,
  isLocalOnlyGuestAuthSession
} from 'core_model';
import { CohavoraLogger, KernelNativeBridge } from 'core_kernel';
import {
  EffectInput,
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_IS_EXPANDED_LAYOUT_KEY,
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraCard,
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
import { ChannelRootScreen } from 'feature_channel';
import { SettingsScreen, SettingsCallbacks, createDefaultSettingsCallbacks } from 'feature_settings';
import {
  MeetingScreen,
  MeetingStrings,
  VideoEffectsConfigState,
  VideoEffectsSheet,
  VideoEffectsSplitOverlay,
  VideoPluginCatalogItem,
  VideoSchemaControlItem,
  buildVideoSchemaControls,
  VirtualBgPresetItem,
  createDefaultVideoEffectsConfigState
} from 'feature_meeting';
import {
  BUILTIN_VIDEO_EFFECT_SCHEMA_ID,
  MediaEffectsController,
  MediaEffectsControllerListener,
  MediaEffectsUiState,
  PluginCatalogItemUi,
  StructuredMeetingMinutes,
  FaceReshapeConfigUi,
  SkinBeautyConfigUi,
  VideoEffectConfigUi,
  VideoEffectDiagnosticsUi,
  VirtualBackgroundModeUi,
  VirtualBackgroundPresetKind,
  VirtualBackgroundPresetUi,
  createDefaultVideoEffectConfig,
  defaultVirtualBgPresets,
  parseVirtualBackgroundModeWire,
  videoEffectConfigToJson
} from 'core_media';
import { ShareProtectionOptions } from 'feature_share';
import { WhiteboardScreen } from 'feature_whiteboard';
import { AnnotationScreen } from 'feature_annotation';
import { CallOverlay } from '../CallOverlay';
import { COHAVORA_STARTUP_READY_KEY, EntryRuntimeBridge } from '../EntryRuntimeBridge';
import { EntryStrings } from '../EntryStrings';
import {
  AppSecondaryRoute,
  AppSessionController,
  SessionUiSnapshot
} from '../AppSessionController';

const LOG_TAG: string = 'IndexPage';
const SETTINGS_EFFECTS_STATUS_BAR_OWNER: string = 'settings_video_effects_overlay';

interface SavedBeautyReshapePair {
  beauty: SkinBeautyConfigUi;
  reshape: FaceReshapeConfigUi;
}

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
  @State settingsEffectsSheetVisible: boolean = false;
  @State settingsEffectsSheetHeight: Length = '58%';
  @State settingsEffectsConfig: VideoEffectsConfigState = createDefaultVideoEffectsConfigState();
  @State settingsEffectsPresets: Array<VirtualBgPresetItem> = [];
  @State settingsEffectsPlugins: Array<VideoPluginCatalogItem> = [];
  @State settingsEffectsSchemaControls: Array<VideoSchemaControlItem> = [];
  @State settingsEffectsE2eeRequired: boolean = false;
  @State settingsEffectsE2eeBlockedId: string = '';
  @State settingsEffectsStatusMessage: string = '';
  @State settingsEffectsDiagnostics: VideoEffectDiagnosticsUi | null = null;
  @State settingsEffectsPreviewActive: boolean = false;
  @State settingsEffectsPermDenied: boolean = false;
  @State settingsEffectsFrontCamera: boolean = true;
  @State private meetingHostMounted: boolean = false;

  private mainTabsController: TabsController = new TabsController();
  private tabTransitionSeq: number = 0;

  private controller: AppSessionController | null = null;
  private listener: ((snap: SessionUiSnapshot) => void) | null = null;
  private settingsEffectsLatestState: MediaEffectsUiState | null = null;
  private settingsEffectsListener: MediaEffectsControllerListener | null = null;
  private settingsEffectsPreviewLeaseId: number = 0;
  private settingsSavedFullConfig: VideoEffectConfigUi | null = null;
  private settingsSavedBeautyReshape: SavedBeautyReshapePair | null = null;
  private splashHoldTimerId: number = -1;
  private splashFadeTimerId: number = -1;
  private shareTimerId: number = -1;
  private shareStartedAtMs: number = 0;

  // Hoisted cached callbacks to avoid per-build closure allocations
  private readonly handleCancelUpdate = (): void => {
    this.controller?.cancelUpdateDownload();
  };
  private readonly handleDismissUpdate = (): void => {
    this.controller?.dismissUpdateDialog();
  };
  private readonly handleTriggerUpdate = (): void => {
    this.controller?.triggerUpdateAction().catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'triggerUpdateAction', err);
    });
  };
  private readonly handleDismissBiometricEnroll = (): void => {
    this.controller?.dismissBiometricEnrollPrompt().catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'dismissBiometricEnrollPrompt', err);
    });
  };
  private readonly handleConfirmBiometricEnroll = (): void => {
    this.controller?.confirmBiometricEnrollment().catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'confirmBiometricEnrollment', err);
    });
  };
  private readonly handleDismissDisconnectNotice = (): void => {
    this.controller?.dismissDisconnectNotice();
  };
  private readonly handleKeyDraftChange = (value: string): void => {
    this.keyDraft = value;
  };
  private readonly handleKeyPromptConfirm = (): void => {
    if (this.keyDraft.trim()) {
      this.finishKeyPrompt(this.keyDraft.trim());
    }
  };
  private readonly handleKeyPromptCancel = (): void => {
    this.finishKeyPrompt('');
  };
  private readonly handleKeyPromptDisappear = (): void => {
    if (this.completeKeyPrompt !== null) {
      this.finishKeyPrompt('');
    }
    if (!this.keyPromptVisible) {
      this.keyPromptLabel = '';
    }
  };
  private readonly handleJoinMeetingAndShare = (
    code: string,
    password: string,
    micOn: boolean,
    e2eeEnabled: boolean,
    e2eeKey: string
  ): void => {
    this.controller?.joinMeetingAndWirelessShare(code, password, micOn, e2eeEnabled, e2eeKey).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'joinMeetingAndWirelessShare', err);
    });
  };
  private readonly handleStartInstantShareMeeting = (
    micOn: boolean,
    e2eeEnabled: boolean,
    e2eeKey: string
  ): void => {
    this.controller?.startWirelessShareQuickMeeting(micOn, e2eeEnabled, e2eeKey).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'startWirelessShareQuickMeeting', err);
    });
  };
  private readonly handleSendCopilotPrompt = (text: string, chips: Array<CopilotContextChipKind>): void => {
    this.controller?.sendCopilotPrompt(text, chips);
  };
  private readonly handleSendCopilotFollowup = (followup: CopilotFollowupUi): void => {
    this.controller?.sendCopilotFollowup(followup);
  };
  private readonly handleChangeCopilotChatMode = (mode: AiChatMode): void => {
    this.controller?.changeCopilotChatMode(mode);
  };
  private readonly handleToggleCopilotE2eeAuth = (authorized: boolean): void => {
    this.controller?.toggleCopilotE2eeAuth(authorized);
  };
  private readonly handleCreateCopilotSession = (): void => {
    this.controller?.createCopilotSession();
  };
  private readonly handleSwitchCopilotSession = (sessionId: string): void => {
    this.controller?.switchCopilotSession(sessionId);
  };
  private readonly handleRenameCopilotSession = (sessionId: string, newTitle: string): void => {
    this.controller?.renameCopilotSession(sessionId, newTitle);
  };
  private readonly handleDeleteCopilotSession = (sessionId: string): void => {
    this.controller?.deleteCopilotSession(sessionId);
  };
  private readonly handleExportCopilotMarkdown = (): void => {
    this.controller?.exportCopilotMarkdown();
  };
  private readonly handleRetryCopilotLastTurn = (): void => {
    this.controller?.retryCopilotLastTurn();
  };
  private readonly handleRegenerateCopilotMessage = (messageId: string): void => {
    this.controller?.regenerateCopilotMessage(messageId);
  };
  private readonly handleEditAndResendCopilotMessage = (
    messageId: string,
    newText: string,
    chips: Array<CopilotContextChipKind>
  ): void => {
    this.controller?.editAndResendCopilotMessage(messageId, newText, chips);
  };
  private readonly handleToggleCopilotChip = (chip: CopilotContextChipKind): void => {
    this.controller?.toggleCopilotChip(chip);
  };
  private readonly handleCopilotSlashCommand = (command: CopilotSlashCommand): void => {
    this.controller?.handleCopilotSlashCommand(command);
  };
  private readonly handleOpenLobbyAiSettings = (subTab?: 'config' | 'speech' | 'copilot', highlightId?: string): void => {
    this.controller?.navigateToAiSettingsFromCopilot(
      'lobby',
      subTab !== undefined ? subTab : 'config',
      highlightId
    );
  };
  private readonly handleOpenMeetingAiSettings = (
    subTab?: 'config' | 'speech' | 'copilot',
    highlightId?: string
  ): void => {
    this.controller?.navigateToAiSettingsFromCopilot(
      'meeting',
      subTab !== undefined ? subTab : 'config',
      highlightId
    );
  };
  private readonly handlePickCopilotImages = (): void => {
    this.controller?.pickCopilotImages().catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'pickCopilotImages', err);
    });
  };
  private readonly handleRemovePendingCopilotImage = (id: string): void => {
    this.controller?.removePendingCopilotImage(id);
  };
  private readonly handleToggleLobbyVoiceInput = (): void => {
    this.controller?.toggleCopilotVoiceInput(VoiceInputTarget.LOBBY);
  };
  private readonly handleToggleMeetingVoiceInput = (): void => {
    this.controller?.toggleCopilotVoiceInput(VoiceInputTarget.MEETING);
  };
  private readonly handleCancelCopilotVoiceInput = (): void => {
    this.controller?.cancelCopilotVoiceInput();
  };
  private readonly handleClearCopilotVoiceInputError = (): void => {
    this.controller?.clearCopilotVoiceInputError();
  };
  private pageSettingsCallbacks: SettingsCallbacks = createDefaultSettingsCallbacks();
  private readonly handleClearSavedCredentials = (): void => {
    this.controller?.clearSavedCredentialsFromLogin().catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'clearSavedCredentialsFromLogin', err);
    });
  };
  private readonly handleBiometricAutoPromptConsumed = (): void => {
    this.controller?.consumeBiometricAutoPrompt();
  };
  private readonly handleOpenWhiteboardRoute = (): void => {
    this.controller?.openSecondaryRoute(AppSecondaryRoute.WHITEBOARD);
  };
  private readonly handleDismissSecondaryRoute = (): void => {
    this.controller?.dismissSecondaryRoute();
  };
  private readonly handleSwitchShareSource = (): void => {
    this.controller?.switchShareSource();
  };
  private readonly handleUpdateShareOptionsInMeeting = (nextOpts: ShareProtectionOptions): void => {
    if (this.controller !== null) {
      this.controller.updateShareOptions(nextOpts);
      if (this.snapshot !== null && this.snapshot.meetingState.screenShareEnabled) {
        this.controller.getMeetingEngine().setShareSystemAudioEnabled(nextOpts.captureSystemAudio);
        this.controller.getMeetingEngine().setShareHighClarityEnabled(nextOpts.highClarity);
      }
    }
  };
  private readonly handleToggleShareOrientation = (): void => {
    this.controller?.toggleShareOrientation();
  };
  private readonly handleSetLandscapeLocked = (locked: boolean): void => {
    this.controller?.setLandscapeLocked(locked);
  };
  private readonly handleCancelAiMinutes = (): void => {
    this.controller?.cancelAiMeetingMinutes();
  };
  private readonly handleChangeCaptionDisplayMode = (mode: AiCaptionDisplayMode): void => {
    this.controller?.changeCaptionDisplayMode(mode);
  };
  private readonly handleAskCopilot = (prompt: string): void => {
    this.controller?.askCopilot(prompt);
  };
  private readonly handleCancelCopilot = (): void => {
    this.controller?.cancelCopilot();
  };
  private readonly handleConfirmCopilotAction = (actionId: string): void => {
    this.controller?.confirmCopilotAction(actionId);
  };
  private readonly handleRejectCopilotAction = (actionId: string): void => {
    this.controller?.rejectCopilotAction(actionId);
  };
  private readonly handleClearCopilot = (): void => {
    this.controller?.clearCopilot();
  };
  private readonly handleSaveGeneratedMinutes = (minutes: StructuredMeetingMinutes): void => {
    this.controller?.saveGeneratedMinutes(minutes);
  };
  private readonly handleLeaveCompleted = (endAll: boolean): void => {
    this.controller?.leaveOrEndMeeting(endAll).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'leaveOrEndMeeting', err);
    });
  };
  private readonly handleOpenSubWindowAnnotation = (): void => {
    this.controller?.openSubWindowAnnotation().catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'openSubWindowAnnotation', err);
    });
  };
  private readonly handlePrivacyShieldActiveChanged = (active: boolean): void => {
    this.controller?.updatePrivacyShieldWindow(active);
  };
  private readonly handleRequestManualPip = (): void => {
    this.controller?.requestManualPip();
  };
  private readonly handleVoiceOnlyModeChanged = (voiceOnly: boolean): void => {
    this.controller?.setMeetingVoiceOnlyMode(voiceOnly);
  };
  private readonly handleOpenMeetingSettings = (): void => {
    this.controller?.openMeetingSettings();
  };
  private readonly handleCloseChannelSettings = (): void => {
    this.controller?.closeChannelSettingsOverlay();
  };
  private readonly handleRemoveParticipantRest = (targetId: string): void => {
    this.controller?.removeMeetingParticipant(targetId).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'removeMeetingParticipant', err);
    });
  };
  private readonly handleTransferHostRest = (targetId: string): void => {
    this.controller?.transferMeetingHost(targetId).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'transferMeetingHost', err);
    });
  };
  private readonly handleSelectNavTab = (tabId: string): void => {
    this.selectMainTabWithMotion(tabId);
  };
  private readonly handleOpenSettingsVideoEffects = (): void => {
    this.openSettingsVideoEffectsSheet();
  };
  private readonly handleSettingsEffectsSheetDisappear = (): void => {
    this.closeSettingsVideoEffectsSheet();
  };
  private readonly handleAcceptIncomingCall = (callId: string): void => {
    this.controller?.acceptIncomingCall(callId).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'acceptIncomingCall', err);
    });
  };
  private readonly handleDeclineIncomingCall = (callId: string): void => {
    this.controller?.declineIncomingCall(callId).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'declineIncomingCall', err);
    });
  };
  private readonly handleHangupCall = (): void => {
    this.controller?.hangupCall().catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'hangupCall', err);
    });
  };
  private readonly handleToggleCallMic = (): void => {
    this.controller?.toggleCallMic();
  };
  private readonly handleToggleCallSpeaker = (): void => {
    this.controller?.toggleCallSpeaker();
  };
  private readonly handleToggleCallCamera = (): void => {
    this.controller?.toggleCallCamera();
  };
  private readonly handleCustomTabTransition = (from: number, to: number): TabContentAnimatedTransition => {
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
  };

  aboutToAppear(): void {
    EffectInput.host = {
      attach: KernelNativeBridge.attachVisualEffect,
      configure: KernelNativeBridge.configureVisualEffect,
      touch: KernelNativeBridge.touchVisualEffect,
      detach: KernelNativeBridge.detachVisualEffect,
      ready: KernelNativeBridge.visualEffectReady
    };
    const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
    const ctrl: AppSessionController = AppSessionController.getOrCreate(ctx);
    this.controller = ctrl;
    this.pageSettingsCallbacks = ctrl.createSettingsCallbacks(this.handleOpenSettingsVideoEffects);

    ctrl.requestRoomKey = (label: string): Promise<string> => {
      if (this.completeKeyPrompt !== null) return Promise.resolve('');
      return new Promise<string>((resolve) => {
        this.completeKeyPrompt = resolve;
        this.keyDraft = '';
        this.keyPromptLabel = label || AppStrings.get('meeting_shared_key');
        this.keyPromptVisible = true;
      });
    };
    const listener = (snap: SessionUiSnapshot) => {
      if (this.snapshot !== null && this.snapshot.session !== snap.session) this.finishKeyPrompt('');
      if (
        snap.statusBannerText.length > 0 &&
        (this.snapshot === null ||
          snap.statusBannerNonce !== this.snapshot.statusBannerNonce ||
          snap.statusBannerText !== this.snapshot.statusBannerText)
      ) {
        this.getUIContext().getPromptAction().showToast({
          message: snap.statusBannerText,
          duration: 2500
        });
      }
      if (snap.session !== null && snap.inMeeting) {
        this.meetingHostMounted = true;
      } else if (snap.session === null) {
        this.meetingHostMounted = false;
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
    ctrl.bootstrap().catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'bootstrap', err);
    });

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
    this.handleSettingsCompareOriginalChanged(false);
    this.releaseSettingsEffectsPreviewLease();
    EntryRuntimeBridge.setLightStatusBarOverride(SETTINGS_EFFECTS_STATUS_BAR_OWNER, false);
    this.detachSettingsEffectsListener();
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
    if (this.settingsEffectsSheetVisible) {
      this.closeSettingsVideoEffectsSheet();
      return true;
    }
    if (this.controller !== null && this.controller.onBackPressed()) {
      return true;
    }
    try {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext | undefined;
      if (ctx !== undefined) {
        ctx.moveAbilityToBackground().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'moveAbilityToBackground', err);
        });
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'onBackPress', err as Object);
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

  private isShowingMeetingLayer(snap: SessionUiSnapshot): boolean {
    return snap.activeRoute === AppSecondaryRoute.NONE && snap.activeTab === 'meeting' && snap.inMeeting;
  }

  private isShowingLobbyLayer(snap: SessionUiSnapshot): boolean {
    return snap.activeRoute === AppSecondaryRoute.NONE && !(snap.activeTab === 'meeting' && snap.inMeeting);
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

  private resolveUserAccount(snap: SessionUiSnapshot): string {
    if (snap.profile !== null && snap.profile.account !== undefined && snap.profile.account.trim().length > 0) {
      return snap.profile.account.trim();
    }
    if (snap.session !== null && snap.session.account !== undefined && snap.session.account.trim().length > 0) {
      return snap.session.account.trim();
    }
    if (snap.savedAccount.trim().length > 0) {
      return snap.savedAccount.trim();
    }
    return snap.session !== null ? snap.session.userId : '';
  }

  private resolveAccountEmail(snap: SessionUiSnapshot): string {
    if (snap.profile !== null && snap.profile.email.trim().length > 0) {
      return snap.profile.email;
    }
    return this.resolveUserAccount(snap);
  }

  private resolveTabIndex(activeTab: string): number {
    if (activeTab === 'contacts') {
      return 1;
    }
    if (activeTab === 'settings') {
      return 2;
    }
    return 0;
  }

  private effectiveActiveTab(snap: SessionUiSnapshot): string {
    if (!snap.inMeeting && snap.activeTab === 'meeting') {
      return 'home';
    }
    if (snap.activeTab === 'contacts' && isGuestAuthSession(snap.session)) {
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
    return snap.meetingState.hostIdentity.length > 0 &&
      snap.meetingState.hostIdentity === snap.session.userId;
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
                  onAction: this.handleCancelUpdate
                })
                .width('100%')
              } else {
                Row({ space: 10 }) {
                  if (this.snapshot.updateState.info === null || !this.snapshot.updateState.info.forceUpdate) {
                    CohavoraOutlineButton({
                      label: EntryStrings.updateLater(),
                      onAction: this.handleDismissUpdate
                    })
                    .layoutWeight(1)
                  }
                  CohavoraPrimaryButton({
                    label: this.snapshot.updateState.phase === AppUpdateCheckPhase.READY_TO_INSTALL
                      ? EntryStrings.updateReadyInstall()
                      : EntryStrings.updateDownload(),
                    onAction: this.handleTriggerUpdate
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
  private renderBiometricEnrollModal() {
    if (
      this.snapshot !== null &&
      this.controller !== null &&
      this.snapshot.session !== null &&
      this.snapshot.biometricEnrollPromptVisible
    ) {
      Column() {
        Column() {
          CohavoraCard({ cardPadding: 18 }) {
            Column({ space: 12 }) {
              Text(EntryStrings.biometricEnrollTitle())
                .fontSize(17)
                .fontWeight(FontWeight.Bold)
                .fontColor(paletteForMode(this.themeMode).text)
                .width('100%')

              Text(EntryStrings.biometricEnrollBody())
                .fontSize(13)
                .lineHeight(19)
                .fontColor(paletteForMode(this.themeMode).textSub)
                .width('100%')

              Row({ space: 10 }) {
                CohavoraOutlineButton({
                  label: EntryStrings.biometricEnrollLater(),
                  btnTag: 'cohavora_biometric_enroll_later_btn',
                  onAction: this.handleDismissBiometricEnroll
                })
                .layoutWeight(1)

                CohavoraPrimaryButton({
                  label: EntryStrings.biometricEnrollConfirm(),
                  btnTag: 'cohavora_biometric_enroll_confirm_btn',
                  onAction: this.handleConfirmBiometricEnroll
                })
                .layoutWeight(1)
              }
              .width('100%')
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
                onAction: this.handleDismissDisconnectNotice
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
        .onChange(this.handleKeyDraftChange)
      CohavoraPrimaryButton({
        label: AppStrings.get('action_confirm'),
        onAction: this.handleKeyPromptConfirm
      })
      CohavoraOutlineButton({
        label: AppStrings.get('action_cancel'),
        onAction: this.handleKeyPromptCancel
      })
    }.width('100%').padding(20)
  }

  private detachSettingsEffectsListener(): void {
    if (this.controller !== null && this.settingsEffectsListener !== null) {
      this.controller.getMeetingEngine().getMediaEffectsController().removeListener(
        this.settingsEffectsListener
      );
    }
    this.settingsEffectsListener = null;
  }

  private resolveSettingsEffectsSheetHeight(): Length {
    try {
      const uiCtx = this.getUIContext();
      const compUtils = uiCtx.getComponentUtils();
      const hostRect: componentUtils.ComponentInfo = compUtils.getRectangleById('cohavora_settings_effects_host');
      const previewRect: componentUtils.ComponentInfo = compUtils.getRectangleById('cohavora_settings_camera_preview');
      if (hostRect.size.height > 0 && previewRect.size.height > 0) {
        const hostBottomPx: number = hostRect.windowOffset.y + hostRect.size.height;
        const previewBottomPx: number = previewRect.windowOffset.y + previewRect.size.height;
        const hostHeightVp: number = uiCtx.px2vp(hostRect.size.height);
        const remainingVp: number = Math.floor(uiCtx.px2vp(hostBottomPx - previewBottomPx));
        const targetVp: number = remainingVp - 4;
        const maxVp: number = Math.floor(hostHeightVp * 0.78);
        if (previewBottomPx > hostRect.windowOffset.y && targetVp >= 260) {
          return Math.min(targetVp, maxVp);
        }
      }
    } catch (err) {
      CohavoraLogger.debug(
        LOG_TAG,
        'resolveSettingsEffectsSheetHeight',
        CohavoraLogger.formatSafeError(err as Object)
      );
    }
    return '58%';
  }

  private openSettingsVideoEffectsSheet(): void {
    if (this.controller === null) {
      return;
    }
    const engine = this.controller.getMeetingEngine();
    engine.ensureMediaEffectsRuntimeBound();
    const fxCtrl: MediaEffectsController = engine.getMediaEffectsController();
    this.detachSettingsEffectsListener();
    this.syncSettingsEffectsFromState(fxCtrl.getState());
    fxCtrl.getVideoEffectDiagnosticsJson();
    const fxListener: MediaEffectsControllerListener = {
      onStateChanged: (nextState: MediaEffectsUiState) => {
        this.syncSettingsEffectsFromState(nextState);
      }
    };
    this.settingsEffectsListener = fxListener;
    fxCtrl.addListener(fxListener);
    this.settingsEffectsSheetHeight = this.resolveSettingsEffectsSheetHeight();
    this.settingsEffectsFrontCamera = this.snapshot !== null
      ? this.snapshot.settings.preferFrontCamera
      : true;
    this.settingsEffectsPermDenied = false;
    this.settingsEffectsSheetVisible = true;
    EntryRuntimeBridge.setLightStatusBarOverride(SETTINGS_EFFECTS_STATUS_BAR_OWNER, true);
    if (!this.isSettingsEffectsInMeetingCamActive()) {
      this.acquireSettingsEffectsPreviewLease();
    }
  }

  private closeSettingsVideoEffectsSheet(): void {
    this.handleSettingsCompareOriginalChanged(false);
    this.settingsEffectsSheetVisible = false;
    EntryRuntimeBridge.setLightStatusBarOverride(SETTINGS_EFFECTS_STATUS_BAR_OWNER, false);
    this.releaseSettingsEffectsPreviewLease();
    this.detachSettingsEffectsListener();
  }

  private isSettingsEffectsInMeetingCamActive(): boolean {
    if (this.controller === null) {
      return false;
    }
    const engine = this.controller.getMeetingEngine();
    return engine.getRoomHandle() > 0 && engine.getState().cameraEnabled;
  }

  private acquireSettingsEffectsPreviewLease(): void {
    if (this.controller === null) {
      return;
    }
    const engine = this.controller.getMeetingEngine();
    const front: boolean = this.settingsEffectsFrontCamera;
    const preset = this.snapshot !== null
      ? this.snapshot.settings.videoQuality
      : this.controller.getSettings().videoQuality;
    this.settingsEffectsPermDenied = false;
    engine
      .acquireSettingsCameraPreview(front, preset, true)
      .then((leaseId: number) => {
        if (!this.settingsEffectsSheetVisible || this.isSettingsEffectsInMeetingCamActive()) {
          if (leaseId > 0) {
            engine.releaseSettingsCameraPreview(leaseId).catch(() => {});
          }
          return;
        }
        if (leaseId > 0) {
          this.settingsEffectsPreviewLeaseId = leaseId;
          this.settingsEffectsPreviewActive = true;
          this.settingsEffectsPermDenied = false;
          engine.getMediaEffectsController().getVideoEffectDiagnosticsJson();
        } else if (leaseId === -1) {
          this.settingsEffectsPreviewActive = false;
          this.settingsEffectsPermDenied = true;
        } else {
          this.settingsEffectsPreviewActive = false;
        }
      })
      .catch(() => {
        this.settingsEffectsPreviewActive = false;
      });
  }

  private releaseSettingsEffectsPreviewLease(): void {
    const leaseId: number = this.settingsEffectsPreviewLeaseId;
    this.settingsEffectsPreviewLeaseId = 0;
    this.settingsEffectsPreviewActive = false;
    if (leaseId > 0 && this.controller !== null) {
      this.controller.getMeetingEngine().releaseSettingsCameraPreview(leaseId).catch(() => {});
    }
  }

  private copySettingsBeauty(src: SkinBeautyConfigUi): SkinBeautyConfigUi {
    return {
      enabled: src.enabled,
      smooth: src.smooth,
      whiten: src.whiten,
      rosiness: src.rosiness,
      sharpen: src.sharpen,
      lutStrength: src.lutStrength,
      lutId: src.lutId,
      backlight: src.backlight ?? 0.0,
      underEye: src.underEye ?? 0.0,
      teethWhiten: src.teethWhiten ?? 0.0,
      eyeBrighten: src.eyeBrighten ?? 0.0,
      nasolabial: src.nasolabial ?? 0.0
    };
  }

  private copySettingsReshape(src: FaceReshapeConfigUi): FaceReshapeConfigUi {
    return {
      enabled: src.enabled,
      maxFaces: src.maxFaces,
      slimFace: src.slimFace,
      jawSlim: src.jawSlim,
      chinLength: src.chinLength,
      eyeEnlarge: src.eyeEnlarge,
      noseSlim: src.noseSlim,
      mouthWidth: src.mouthWidth,
      forehead: src.forehead,
      browLift: src.browLift
    };
  }

  private copySettingsVideoConfig(src: VideoEffectConfigUi): VideoEffectConfigUi {
    return {
      schemaVersion: src.schemaVersion,
      virtualBackground: {
        mode: src.virtualBackground.mode,
        blurStrength: src.virtualBackground.blurStrength,
        imagePath: src.virtualBackground.imagePath,
        edgeFeather: src.virtualBackground.edgeFeather
      },
      beauty: this.copySettingsBeauty(src.beauty),
      reshape: this.copySettingsReshape(src.reshape),
      externalPlugin: {
        activePluginId: src.externalPlugin.activePluginId,
        active: src.externalPlugin.active,
        pluginParamsJson: src.externalPlugin.pluginParamsJson
      }
    };
  }

  private handleSettingsCompareOriginalChanged(comparing: boolean): void {
    if (this.controller === null) {
      return;
    }
    const fxCtrl: MediaEffectsController = this.controller.getMeetingEngine().getMediaEffectsController();
    const inMeetingCamActive: boolean = this.isSettingsEffectsInMeetingCamActive();
    if (inMeetingCamActive) {
      if (comparing) {
        if (this.settingsSavedBeautyReshape === null) {
          const cur: VideoEffectConfigUi = fxCtrl.getState().videoConfig;
          this.settingsSavedBeautyReshape = {
            beauty: this.copySettingsBeauty(cur.beauty),
            reshape: this.copySettingsReshape(cur.reshape)
          };
          const next: VideoEffectConfigUi = this.copySettingsVideoConfig(cur);
          next.beauty.enabled = false;
          next.reshape.enabled = false;
          fxCtrl.setVideoEffectConfig(next);
        }
      } else {
        const saved: SavedBeautyReshapePair | null = this.settingsSavedBeautyReshape;
        this.settingsSavedBeautyReshape = null;
        if (saved !== null) {
          const cur: VideoEffectConfigUi = fxCtrl.getState().videoConfig;
          const restored: VideoEffectConfigUi = this.copySettingsVideoConfig(cur);
          restored.beauty = saved.beauty;
          restored.reshape = saved.reshape;
          fxCtrl.setVideoEffectConfig(restored);
        }
      }
      return;
    }
    if (comparing) {
      if (this.settingsSavedFullConfig === null) {
        this.settingsSavedFullConfig = this.copySettingsVideoConfig(fxCtrl.getState().videoConfig);
        fxCtrl.setVideoEffectConfig(createDefaultVideoEffectConfig());
      }
    } else {
      const savedFull: VideoEffectConfigUi | null = this.settingsSavedFullConfig;
      this.settingsSavedFullConfig = null;
      if (savedFull !== null) {
        fxCtrl.setVideoEffectConfig(savedFull);
      }
    }
  }

  private handleSettingsEffectsSwitchCamera(): void {
    if (this.controller === null) {
      return;
    }
    const engine = this.controller.getMeetingEngine();
    if (this.isSettingsEffectsInMeetingCamActive()) {
      engine.switchCamera().catch(() => {});
      return;
    }
    const nextFront: boolean = !this.settingsEffectsFrontCamera;
    this.settingsEffectsFrontCamera = nextFront;
    const nextSettings: UserSettings = copyUserSettings(this.controller.getSettings());
    nextSettings.preferFrontCamera = nextFront;
    this.controller.updateSettings(nextSettings).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'switchEffectsCam.updateSettings', err);
    });
    engine.switchSettingsPreviewCamera(nextFront).catch(() => {});
  }

  private syncSettingsEffectsFromState(state: MediaEffectsUiState): void {
    this.settingsEffectsLatestState = state;
    const cfg: VideoEffectConfigUi = state.videoConfig;
    this.settingsEffectsConfig = {
      schemaVersion: cfg.schemaVersion,
      virtualBackground: {
        mode: cfg.virtualBackground.mode,
        blurStrength: cfg.virtualBackground.blurStrength,
        imagePath: cfg.virtualBackground.imagePath,
        edgeFeather: cfg.virtualBackground.edgeFeather
      },
      beauty: {
        enabled: cfg.beauty.enabled,
        smooth: cfg.beauty.smooth,
        whiten: cfg.beauty.whiten,
        rosiness: cfg.beauty.rosiness,
        sharpen: cfg.beauty.sharpen,
        lutStrength: cfg.beauty.lutStrength,
        lutId: cfg.beauty.lutId,
        backlight: cfg.beauty.backlight,
        underEye: cfg.beauty.underEye,
        teethWhiten: cfg.beauty.teethWhiten,
        eyeBrighten: cfg.beauty.eyeBrighten,
        nasolabial: cfg.beauty.nasolabial
      },
      reshape: {
        enabled: cfg.reshape.enabled,
        maxFaces: cfg.reshape.maxFaces,
        slimFace: cfg.reshape.slimFace,
        jawSlim: cfg.reshape.jawSlim,
        chinLength: cfg.reshape.chinLength,
        eyeEnlarge: cfg.reshape.eyeEnlarge,
        noseSlim: cfg.reshape.noseSlim,
        mouthWidth: cfg.reshape.mouthWidth,
        forehead: cfg.reshape.forehead,
        browLift: cfg.reshape.browLift
      },
      externalPlugin: {
        activePluginId: cfg.externalPlugin.activePluginId,
        active: cfg.externalPlugin.active,
        pluginParamsJson: cfg.externalPlugin.pluginParamsJson
      }
    };

    const presets: Array<VirtualBgPresetItem> = [];
    for (let i: number = 0; i < state.virtualBgPresets.length; i++) {
      const p: VirtualBackgroundPresetUi = state.virtualBgPresets[i];
      presets.push({
        id: p.id,
        title: p.title,
        kind: p.kind,
        imagePath: p.imagePath,
        pluginId: p.pluginId,
        swatchStartHex: p.swatchStartHex,
        swatchEndHex: p.swatchEndHex,
        isCustom: p.isCustom,
        available: p.available
      });
    }
    this.settingsEffectsPresets = presets;

    const plugins: Array<VideoPluginCatalogItem> = [];
    for (let i: number = 0; i < state.catalog.length; i++) {
      const c: PluginCatalogItemUi = state.catalog[i];
      if (!c.supportsVideo && c.supportsAudio) {
        continue;
      }
      plugins.push({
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
    this.settingsEffectsPlugins = plugins;

    this.settingsEffectsSchemaControls = buildVideoSchemaControls(state);
    this.settingsEffectsE2eeRequired = state.e2eeRequired;
    this.settingsEffectsE2eeBlockedId = state.e2eeBlockedPluginId;
    this.settingsEffectsStatusMessage = state.lastActionError ? state.lastActionMessage : '';
    this.settingsEffectsDiagnostics = state.videoDiagnostics ?? null;
  }

  private toNativeSettingsVideoConfig(src: VideoEffectsConfigState): VideoEffectConfigUi {
    const modeEnum: VirtualBackgroundModeUi = parseVirtualBackgroundModeWire(src.virtualBackground.mode);
    const base: VideoEffectConfigUi = createDefaultVideoEffectConfig();
    base.schemaVersion = src.schemaVersion;
    base.virtualBackground = {
      mode: modeEnum,
      blurStrength: src.virtualBackground.blurStrength,
      imagePath: src.virtualBackground.imagePath,
      edgeFeather: src.virtualBackground.edgeFeather
    };
    base.beauty = {
      enabled: src.beauty.enabled,
      smooth: src.beauty.smooth,
      whiten: src.beauty.whiten,
      rosiness: src.beauty.rosiness,
      sharpen: src.beauty.sharpen,
      lutStrength: src.beauty.lutStrength,
      lutId: src.beauty.lutId,
      backlight: src.beauty.backlight,
      underEye: src.beauty.underEye,
      teethWhiten: src.beauty.teethWhiten,
      eyeBrighten: src.beauty.eyeBrighten,
      nasolabial: src.beauty.nasolabial
    };
    base.reshape = {
      enabled: src.reshape.enabled,
      maxFaces: src.reshape.maxFaces,
      slimFace: src.reshape.slimFace,
      jawSlim: src.reshape.jawSlim,
      chinLength: src.reshape.chinLength,
      eyeEnlarge: src.reshape.eyeEnlarge,
      noseSlim: src.reshape.noseSlim,
      mouthWidth: src.reshape.mouthWidth,
      forehead: src.reshape.forehead,
      browLift: src.reshape.browLift
    };
    base.externalPlugin = {
      activePluginId: src.externalPlugin.activePluginId,
      active: src.externalPlugin.active,
      pluginParamsJson: src.externalPlugin.pluginParamsJson
    };
    return base;
  }

  private handleSelectSettingsVirtualBgPreset(preset: VirtualBgPresetItem): void {
    if (this.controller === null) {
      return;
    }
    const ctrl: MediaEffectsController = this.controller.getMeetingEngine().getMediaEffectsController();
    const currentPresets: Array<VirtualBackgroundPresetUi> =
      this.settingsEffectsLatestState !== null
        ? this.settingsEffectsLatestState.virtualBgPresets
        : defaultVirtualBgPresets();
    for (let i: number = 0; i < currentPresets.length; i++) {
      if (currentPresets[i].id === preset.id) {
        ctrl.selectVirtualBackgroundPreset(currentPresets[i]);
        return;
      }
    }
    const fallbackKind: VirtualBackgroundPresetKind =
      preset.kind === 'blur'
        ? VirtualBackgroundPresetKind.BLUR
        : (preset.kind === 'image'
          ? VirtualBackgroundPresetKind.IMAGE
          : (preset.kind === 'plugin' ? VirtualBackgroundPresetKind.PLUGIN : VirtualBackgroundPresetKind.OFF));
    ctrl.selectVirtualBackgroundPreset({
      id: preset.id,
      title: preset.title,
      kind: fallbackKind,
      imagePath: preset.imagePath,
      pluginId: preset.pluginId,
      swatchStartHex: preset.swatchStartHex,
      swatchEndHex: preset.swatchEndHex,
      isCustom: preset.isCustom,
      available: preset.available
    });
  }

  private handleUpdateSettingsVideoSchemaValue(path: string, rawValue: string): void {
    if (this.controller === null) {
      return;
    }
    const ctrl: MediaEffectsController = this.controller.getMeetingEngine().getMediaEffectsController();
    const state: MediaEffectsUiState = ctrl.getState();
    const targetPlugin: string = state.selectedSchemaPluginId.trim().length > 0
      ? state.selectedSchemaPluginId.trim()
      : BUILTIN_VIDEO_EFFECT_SCHEMA_ID;

    let ctrlType: string = 'string';
    for (let i: number = 0; i < this.settingsEffectsSchemaControls.length; i++) {
      if (this.settingsEffectsSchemaControls[i].path === path) {
        ctrlType = this.settingsEffectsSchemaControls[i].type;
        break;
      }
    }
    let typedVal: Object = rawValue;
    if (ctrlType === 'bool') {
      typedVal = rawValue.trim().toLowerCase() === 'true';
    } else if (ctrlType === 'int') {
      const parsedInt: number = Number(rawValue);
      typedVal = Number.isFinite(parsedInt) ? Math.round(parsedInt) : 0;
    } else if (ctrlType === 'float') {
      const parsedFloat: number = Number(rawValue);
      typedVal = Number.isFinite(parsedFloat) ? parsedFloat : 0;
    }

    const baseJson: string = targetPlugin === BUILTIN_VIDEO_EFFECT_SCHEMA_ID
      ? videoEffectConfigToJson(state.videoConfig)
      : state.videoConfig.externalPlugin.pluginParamsJson;
    let root: Record<string, Object> = {};
    try {
      const parsed: Object | null = JSON.parse(baseJson) as Object | null;
      if (parsed !== null && typeof parsed === 'object' && !Array.isArray(parsed)) {
        root = parsed as Record<string, Object>;
      }
    } catch (_) {
      root = {};
    }

    const segments: Array<string> = path.split('.');
    if (segments.length <= 1) {
      root[path] = typedVal;
    } else {
      let cursor: Record<string, Object> = root;
      for (let i: number = 0; i < segments.length - 1; i++) {
        const seg: string = segments[i];
        const existing: Object | undefined = cursor[seg];
        if (existing !== undefined && existing !== null && typeof existing === 'object' && !Array.isArray(existing)) {
          cursor = existing as Record<string, Object>;
        } else {
          const child: Record<string, Object> = {};
          cursor[seg] = child;
          cursor = child;
        }
      }
      cursor[segments[segments.length - 1]] = typedVal;
    }
    ctrl.updateExternalPluginParamsJson(targetPlugin, JSON.stringify(root));
  }

  @Builder
  private renderSettingsVideoEffectsSheet() {
    VideoEffectsSheet({
      themeMode: this.themeMode,
      config: this.settingsEffectsConfig,
      virtualBgPresets: this.settingsEffectsPresets,
      pluginCatalog: this.settingsEffectsPlugins,
      schemaControls: this.settingsEffectsSchemaControls,
      e2eeRequired: this.settingsEffectsE2eeRequired,
      e2eeBlockedPluginId: this.settingsEffectsE2eeBlockedId,
      statusMessage: this.settingsEffectsStatusMessage,
      strings: MeetingStrings.videoEffectsSheetStrings(),
      onSelectVirtualBgPreset: (preset: VirtualBgPresetItem) => {
        this.handleSelectSettingsVirtualBgPreset(preset);
      },
      onAddCustomVirtualBg: (sandboxPath: string, title: string) => {
        if (this.controller !== null) {
          const fxCtrl: MediaEffectsController = this.controller.getMeetingEngine().getMediaEffectsController();
          const added: VirtualBackgroundPresetUi | null = fxCtrl.addCustomVirtualBackground(sandboxPath, title);
          if (added !== null) {
            fxCtrl.selectVirtualBackgroundPreset(added);
          }
        }
      },
      onRemoveCustomVirtualBg: (presetId: string) => {
        this.controller?.getMeetingEngine().getMediaEffectsController().removeCustomVirtualBackground(presetId);
      },
      onUpdateConfig: (nextConfig: VideoEffectsConfigState) => {
        if (this.controller !== null) {
          this.controller.getMeetingEngine().getMediaEffectsController().setVideoEffectConfig(
            this.toNativeSettingsVideoConfig(nextConfig)
          );
        }
      },
      onResetBeauty: () => {
        this.controller?.getMeetingEngine().getMediaEffectsController().resetBeauty();
      },
      onResetReshape: () => {
        this.controller?.getMeetingEngine().getMediaEffectsController().resetReshape();
      },
      onResetAll: () => {
        this.controller?.getMeetingEngine().getMediaEffectsController().resetAllVideoEffects();
      },
      onSetPluginActive: (pluginId: string, active: boolean) => {
        this.controller?.getMeetingEngine().getMediaEffectsController().setPluginActive(pluginId, active);
      },
      onInspectPluginSchema: (pluginId: string) => {
        this.controller?.getMeetingEngine().getMediaEffectsController().loadSchema(pluginId);
      },
      onUpdateSchemaValue: (path: string, rawValue: string) => {
        this.handleUpdateSettingsVideoSchemaValue(path, rawValue);
      },
      onClose: () => {
        this.closeSettingsVideoEffectsSheet();
      }
    })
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
    if (safeTab !== 'meeting') {
      try {
        this.mainTabsController.changeIndex(nextIdx);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'mainTabs.changeIndex', CohavoraLogger.formatSafeError(err as Object));
      }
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
            isTabActive: this.isShowingLobbyLayer(this.snapshot) && this.effectiveActiveTab(this.snapshot) === 'home',
            displayName: this.resolveDisplayName(this.snapshot),
            accountLabel: this.resolveAccountEmail(this.snapshot),
            profileEmail: this.snapshot.profile !== null ? this.snapshot.profile.email : '',
            profilePhone: this.snapshot.profile !== null ? this.snapshot.profile.phoneNumber : '',
            profileSignature: this.snapshot.profile !== null ? (this.snapshot.profile.signature ?? '') : '',
            userMeetingCode: this.resolveUserAccount(this.snapshot),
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
            externalJoinPrefillCode: this.snapshot.externalJoinPrefillCode,
            externalJoinPrefillNonce: this.snapshot.externalJoinPrefillNonce,
            savedMinutesList: this.snapshot.savedMinutesList,
            openMinutesHistorySignal: this.snapshot.openMinutesHistorySignal,
            activeSessions: this.snapshot.activeSessions,
            activeSessionsLoading: this.snapshot.activeSessionsLoading,
            revokingSessionId: this.snapshot.revokingSessionId,
            isGuestSession: isGuestAuthSession(this.snapshot.session),
            isLocalOnlyGuest: isLocalOnlyGuestAuthSession(this.snapshot.session),
            callbacks: this.controller.getHomeCallbacks(),
            onJoinMeetingAndShare: this.handleJoinMeetingAndShare,
            onStartInstantShareMeeting: this.handleStartInstantShareMeeting,
            onSendCopilotPrompt: this.handleSendCopilotPrompt,
            onSendCopilotFollowup: this.handleSendCopilotFollowup,
            onChangeCopilotChatMode: this.handleChangeCopilotChatMode,
            onToggleCopilotE2eeAuth: this.handleToggleCopilotE2eeAuth,
            onCreateCopilotSession: this.handleCreateCopilotSession,
            onSwitchCopilotSession: this.handleSwitchCopilotSession,
            onRenameCopilotSession: this.handleRenameCopilotSession,
            onDeleteCopilotSession: this.handleDeleteCopilotSession,
            onExportCopilotMarkdown: this.handleExportCopilotMarkdown,
            onRetryCopilotLastTurn: this.handleRetryCopilotLastTurn,
            onRegenerateCopilotMessage: this.handleRegenerateCopilotMessage,
            onEditAndResendCopilotMessage: this.handleEditAndResendCopilotMessage,
            onToggleCopilotChip: this.handleToggleCopilotChip,
            onCopilotSlashCommand: this.handleCopilotSlashCommand,
            onOpenAiSettings: this.handleOpenLobbyAiSettings,
            onPickCopilotImages: this.handlePickCopilotImages,
            onRemovePendingCopilotImage: this.handleRemovePendingCopilotImage,
            onToggleCopilotVoiceInput: this.handleToggleLobbyVoiceInput,
            onCancelCopilotVoiceInput: this.handleCancelCopilotVoiceInput,
            onClearCopilotVoiceInputError: this.handleClearCopilotVoiceInputError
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
            isTabActive: this.isShowingLobbyLayer(this.snapshot) && this.effectiveActiveTab(this.snapshot) === 'contacts',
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
          Column() {
            SettingsScreen({
              isTabActive: this.isShowingLobbyLayer(this.snapshot) && this.effectiveActiveTab(this.snapshot) === 'settings',
              settings: this.snapshot.settings,
              displayName: this.resolveDisplayName(this.snapshot),
              accountEmail: this.resolveAccountEmail(this.snapshot),
              accountPhone: this.snapshot.profile !== null ? this.snapshot.profile.phoneNumber : '',
              accountSignature:
                this.snapshot.profile !== null && this.snapshot.profile.signature !== undefined
                  ? this.snapshot.profile.signature
                  : '',
              userId: this.snapshot.session !== null ? this.snapshot.session.userId : '',
              canChangePassword:
                this.snapshot.session !== null &&
                this.snapshot.session.imToken.length > 0 &&
                !isGuestAuthSession(this.snapshot.session),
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
              biometricAvailable: this.snapshot.biometricAvailable,
              biometricProtected: this.snapshot.biometricProtected,
              biometricBusy: this.snapshot.biometricToggleBusy,
              activeWorkspaceMode: this.snapshot.activeWorkspaceMode,
              restartErrorText: this.snapshot.workspaceRestartError,
              restartingBusy: this.snapshot.workspaceRestartBusy,
              callbacks: this.pageSettingsCallbacks
            })
            .width('100%')
            .height('100%')
          }
          .id('cohavora_settings_effects_host')
          .width('100%')
          .height('100%')
        }
        .width('100%')
        .height('100%')
        .opacity(this.resolveTabOpacity(2))
        .zIndex(this.resolveTabZIndex(2))
      }
      .barHeight(0)
      .scrollable(false)
      .animationDuration(0)
      .customContentTransition(this.handleCustomTabTransition)
      .width('100%')
      .height('100%')
    }
  }

  build() {
    Stack({ alignContent: Alignment.Bottom }) {
      if (this.snapshot !== null && this.controller !== null) {
        if (this.snapshot.session === null) {
          LoginScreen({
            showGuestTab: true,
            savedAccount: this.snapshot.savedAccount,
            hasSavedToken: this.snapshot.hasSavedToken,
            biometricAvailable: this.snapshot.biometricAvailable,
            biometricProtected: this.snapshot.biometricProtected,
            shouldAutoPromptBiometric: this.snapshot.shouldAutoPromptBiometric,
            shouldHideUnprotectedResume: this.snapshot.shouldHideUnprotectedResume,
            showBiometricCardOnly: this.snapshot.showBiometricCardOnly,
            rememberAccount: this.snapshot.rememberAccount,
            autoLogin: this.snapshot.autoLogin,
            serverUrl: this.snapshot.settings.serverUrl,
            regUrl: this.snapshot.regUrl,
            allowHttp: this.snapshot.settings.allowHttpCleartext,
            busy: this.snapshot.authBusy,
            errorText: this.snapshot.authError,
            infoText: this.snapshot.authInfo,
            callbacks: this.controller.getLoginCallbacks(),
            onClearSavedCredentials: this.handleClearSavedCredentials,
            onBiometricAutoPromptConsumed: this.handleBiometricAutoPromptConsumed
          })
          .width('100%')
          .height('100%')
          .transition(
            TransitionEffect.OPACITY
              .combine(TransitionEffect.scale({ x: 0.97, y: 0.97 }))
              .animation({ curve: curves.springMotion(0.32, 0.88) })
          )
        } else if (this.snapshot.activeWorkspaceMode === WorkspaceMode.CHANNEL) {
          ChannelRootScreen({
            workspaceController: this.controller.channelWorkspaceController,
            session: this.snapshot.session,
            profile: this.snapshot.profile,
            directory: this.snapshot.directory,
            presence: this.snapshot.presence,
            settings: this.snapshot.settings,
            settingsPendingRestart: this.snapshot.workspaceModeRestartPending,
            hostCallbacks: this.controller.getChannelHostCallbacks()
          })
            .width('100%')
            .height('100%')

          if (this.snapshot.channelSettingsOverlayVisible) {
            Stack({ alignContent: Alignment.TopEnd }) {
              Column() {
                SettingsScreen({
                  isTabActive: true,
                  settings: this.snapshot.settings,
                  displayName: this.resolveDisplayName(this.snapshot),
                  accountEmail: this.resolveAccountEmail(this.snapshot),
                  accountPhone: this.snapshot.profile !== null ? this.snapshot.profile.phoneNumber : '',
                  accountSignature:
                    this.snapshot.profile !== null && this.snapshot.profile.signature !== undefined
                      ? this.snapshot.profile.signature
                      : '',
                  userId: this.snapshot.session !== null ? this.snapshot.session.userId : '',
                  canChangePassword:
                    this.snapshot.session !== null &&
                    this.snapshot.session.imToken.length > 0 &&
                    !isGuestAuthSession(this.snapshot.session),
                  meetingEngine: this.controller.getMeetingEngine(),
                  navRequest: this.snapshot.settingsNavRequest ?? undefined,
                  resetToRootNonce: this.snapshot.settingsResetToRootNonce,
                  bottomNavInsetVp: 0,
                  appVersion: this.snapshot.appVersion,
                  shareConfig: this.snapshot.shareOptions,
                  updateState: this.snapshot.updateState,
                  hasChatSecret: this.snapshot.hasChatSecret,
                  hasSpeechSecret: this.snapshot.hasSpeechSecret,
                  savedChatKeyMismatch: this.snapshot.savedChatKeyMismatch,
                  chatProbeResult: this.snapshot.chatProbeResult,
                  speechProbeResult: this.snapshot.speechProbeResult,
                  returnToCallerOnBack: true,
                  biometricAvailable: this.snapshot.biometricAvailable,
                  biometricProtected: this.snapshot.biometricProtected,
                  biometricBusy: this.snapshot.biometricToggleBusy,
                  activeWorkspaceMode: this.snapshot.activeWorkspaceMode,
                  restartErrorText: this.snapshot.workspaceRestartError,
                  restartingBusy: this.snapshot.workspaceRestartBusy,
                  callbacks: this.pageSettingsCallbacks
                })
                  .width('100%')
                  .height('100%')
              }
              .width('100%')
              .height('100%')
              .backgroundColor(paletteForMode(this.themeMode).bg)

              Button({ type: ButtonType.Circle, stateEffect: true }) {
                SymbolGlyph($r('sys.symbol.xmark'))
                  .fontSize(16)
                  .fontColor([paletteForMode(this.themeMode).text])
                  .accessibilityLevel('no')
              }
              .width(34)
              .height(34)
              .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
              .margin({ top: this.topAvoidInsetVp + 12, right: 16 })
              .accessibilityText(AppStrings.get('action_close'))
              .onClick(this.handleCloseChannelSettings)
            }
            .width('100%')
            .height('100%')
          }
        } else {
          // Layer 1: Persistent Lobby kept mounted across meetings via Visibility.None
          if (this.isExpandedLayout) {
            Row({ space: 0 }) {
              CohavoraNavigationRail({
                activeTabId: this.effectiveActiveTab(this.snapshot),
                inMeeting: this.snapshot.inMeeting,
                showContactsTab: !isGuestAuthSession(this.snapshot.session),
                homeLabel: EntryStrings.tabHome(),
                contactsLabel: EntryStrings.tabContacts(),
                meetingLabel: EntryStrings.tabMeeting(),
                settingsLabel: EntryStrings.tabSettings(),
                contactsBadgeCount: this.pendingFriendRequestCount(this.snapshot),
                settingsPendingRestart: this.snapshot.workspaceModeRestartPending,
                onSelectTab: this.handleSelectNavTab
              })
                .visibility(this.shouldShowNavBar(this.snapshot) ? Visibility.Visible : Visibility.None)
                .hitTestBehavior(this.shouldShowNavBar(this.snapshot) ? HitTestMode.Default : HitTestMode.None)
              Column() {
                this.renderMainTabs(0)
              }
              .layoutWeight(1)
              .height('100%')
            }
            .width('100%')
            .height('100%')
            .visibility(this.isShowingLobbyLayer(this.snapshot) ? Visibility.Visible : Visibility.None)
            .hitTestBehavior(this.isShowingLobbyLayer(this.snapshot) ? HitTestMode.Default : HitTestMode.None)
          } else {
            Column() {
              this.renderMainTabs(88)
            }
            .width('100%')
            .height('100%')
            .visibility(this.isShowingLobbyLayer(this.snapshot) ? Visibility.Visible : Visibility.None)
            .hitTestBehavior(this.isShowingLobbyLayer(this.snapshot) ? HitTestMode.Default : HitTestMode.None)
          }

          // Layer 2: Persistent compact FloatingGlassNavBar
          if (!this.isExpandedLayout) {
            FloatingGlassNavBar({
              activeTabId: this.effectiveActiveTab(this.snapshot),
              inMeeting: this.snapshot.inMeeting,
              showContactsTab: !isGuestAuthSession(this.snapshot.session),
              homeLabel: EntryStrings.tabHome(),
              contactsLabel: EntryStrings.tabContacts(),
              meetingLabel: EntryStrings.tabMeeting(),
              settingsLabel: EntryStrings.tabSettings(),
              contactsBadgeCount: this.pendingFriendRequestCount(this.snapshot),
              settingsPendingRestart: this.snapshot.workspaceModeRestartPending,
              onSelectTab: this.handleSelectNavTab
            })
              .visibility(this.shouldShowNavBar(this.snapshot) ? Visibility.Visible : Visibility.None)
              .hitTestBehavior(this.shouldShowNavBar(this.snapshot) ? HitTestMode.Default : HitTestMode.None)
          }

          // Layer 3: Persistent MeetingScreen mounted after first join and reused across meetings
          if (this.meetingHostMounted) {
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
              pipActive: this.snapshot.pipActive,
              viewportPageSyncPage: this.snapshot.viewportPageSyncPage,
              viewportPageSyncPageSize: this.snapshot.viewportPageSyncPageSize,
              viewportPageSyncLayoutMode: this.snapshot.viewportPageSyncLayoutMode,
              viewportPageSyncNonce: this.snapshot.viewportPageSyncNonce,
              sessionActive: this.snapshot.inMeeting,
              stageVisible: this.isShowingMeetingLayer(this.snapshot),
              onSendCopilotPrompt: this.handleSendCopilotPrompt,
              onSendCopilotFollowup: this.handleSendCopilotFollowup,
              onChangeCopilotChatMode: this.handleChangeCopilotChatMode,
              onToggleCopilotE2eeAuth: this.handleToggleCopilotE2eeAuth,
              onCreateCopilotSession: this.handleCreateCopilotSession,
              onSwitchCopilotSession: this.handleSwitchCopilotSession,
              onRenameCopilotSession: this.handleRenameCopilotSession,
              onDeleteCopilotSession: this.handleDeleteCopilotSession,
              onExportCopilotMarkdown: this.handleExportCopilotMarkdown,
              onRetryCopilotLastTurn: this.handleRetryCopilotLastTurn,
              onRegenerateCopilotMessage: this.handleRegenerateCopilotMessage,
              onEditAndResendCopilotMessage: this.handleEditAndResendCopilotMessage,
              onToggleCopilotChip: this.handleToggleCopilotChip,
              onCopilotSlashCommand: this.handleCopilotSlashCommand,
              onOpenAiSettings: this.handleOpenMeetingAiSettings,
              onCancelAiMinutes: this.handleCancelAiMinutes,
              onPickCopilotImages: this.handlePickCopilotImages,
              onRemovePendingCopilotImage: this.handleRemovePendingCopilotImage,
              onToggleCopilotVoiceInput: this.handleToggleMeetingVoiceInput,
              onCancelCopilotVoiceInput: this.handleCancelCopilotVoiceInput,
              onClearCopilotVoiceInputError: this.handleClearCopilotVoiceInputError,
              onSwitchShareSource: this.handleSwitchShareSource,
              onChangeCaptionDisplayMode: this.handleChangeCaptionDisplayMode,
              onAskCopilot: this.handleAskCopilot,
              onCancelCopilot: this.handleCancelCopilot,
              onConfirmCopilotAction: this.handleConfirmCopilotAction,
              onRejectCopilotAction: this.handleRejectCopilotAction,
              onClearCopilot: this.handleClearCopilot,
              onSaveGeneratedMinutes: this.handleSaveGeneratedMinutes,
              onLeaveCompleted: this.handleLeaveCompleted,
              shareAutoLaunchNonce: this.snapshot.shareAutoLaunchNonce,
              onConsumeWirelessShare: (nonce: number): void => { this.controller?.consumeWirelessShareLaunch(nonce); },
              onStartScreenShare: (opts: ShareProtectionOptions) => this.controller?.startLocalScreenShare(opts),
              onOpenWhiteboardScreen: this.handleOpenWhiteboardRoute,
              onOpenSubWindowAnnotation: this.handleOpenSubWindowAnnotation,
              onShareOptionsChanged: this.handleUpdateShareOptionsInMeeting,
              onPrivacyShieldActiveChanged: this.handlePrivacyShieldActiveChanged,
              onToggleShareOrientation: this.handleToggleShareOrientation,
              onLandscapeLockChanged: this.handleSetLandscapeLocked,
              onRequestManualPip: this.handleRequestManualPip,
              onVoiceOnlyModeChanged: this.handleVoiceOnlyModeChanged,
              onOpenMeetingSettings: this.handleOpenMeetingSettings,
              onRemoveParticipantRest: this.handleRemoveParticipantRest,
              onTransferHostRest: this.handleTransferHostRest
            })
              .width('100%')
              .height('100%')
              .visibility(this.isShowingMeetingLayer(this.snapshot) ? Visibility.Visible : Visibility.None)
              .hitTestBehavior(this.isShowingMeetingLayer(this.snapshot) ? HitTestMode.Default : HitTestMode.None)
          }

          // Layer 4: Conditional secondary routes rendered above Lobby / Meeting layers
          if (this.snapshot.activeRoute === AppSecondaryRoute.WHITEBOARD) {
            WhiteboardScreen({
              roomHandle: this.controller.getMeetingEngine().getRoomHandle(),
              localIdentity: this.snapshot.meetingState.localIdentity,
              isHost: this.isCurrentRoomHost(this.snapshot),
              isLandscape: this.snapshot.landscapeShareRequested,
              meetingEngine: this.controller.getMeetingEngine(),
              onToggleLandscape: this.handleSetLandscapeLocked,
              onClose: this.handleDismissSecondaryRoute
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
              onExit: this.handleDismissSecondaryRoute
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
          }
        }

        // Settings Video Effects split-screen live preview overlay
        if (this.settingsEffectsSheetVisible) {
          VideoEffectsSplitOverlay({
            themeMode: this.themeMode,
            config: this.settingsEffectsConfig,
            virtualBgPresets: this.settingsEffectsPresets,
            pluginCatalog: this.settingsEffectsPlugins,
            schemaControls: this.settingsEffectsSchemaControls,
            e2eeRequired: this.settingsEffectsE2eeRequired,
            e2eeBlockedPluginId: this.settingsEffectsE2eeBlockedId,
            statusMessage: this.settingsEffectsStatusMessage,
            strings: MeetingStrings.videoEffectsSheetStrings(),
            videoDiagnostics: this.settingsEffectsDiagnostics,
            initialTabIndex: 1,
            isInMeeting: this.isSettingsEffectsInMeetingCamActive(),
            roomHandle: this.controller.getMeetingEngine().getRoomHandle(),
            participantIdentity: this.snapshot.meetingState.localIdentity,
            trackSid: '',
            cameraActive: this.isSettingsEffectsInMeetingCamActive() || this.settingsEffectsPreviewActive,
            cameraPermissionDenied: !this.isSettingsEffectsInMeetingCamActive() && this.settingsEffectsPermDenied,
            frontCamera: this.isSettingsEffectsInMeetingCamActive()
              ? this.snapshot.meetingState.frontCamera
              : this.settingsEffectsFrontCamera,
            mirrorLocalCamera: this.snapshot.settings.mirrorLocalCamera,
            isSecure: this.snapshot.settings.e2eeEnabled,
            surfaceComponentId: 'cohavora_settings_effects_overlay_preview',
            onSelectVirtualBgPreset: (preset: VirtualBgPresetItem) => {
              this.handleSelectSettingsVirtualBgPreset(preset);
            },
            onAddCustomVirtualBg: (sandboxPath: string, title: string) => {
              if (this.controller !== null) {
                const fxCtrl: MediaEffectsController = this.controller.getMeetingEngine().getMediaEffectsController();
                const added: VirtualBackgroundPresetUi | null = fxCtrl.addCustomVirtualBackground(sandboxPath, title);
                if (added !== null) {
                  fxCtrl.selectVirtualBackgroundPreset(added);
                }
              }
            },
            onRemoveCustomVirtualBg: (presetId: string) => {
              this.controller?.getMeetingEngine().getMediaEffectsController().removeCustomVirtualBackground(presetId);
            },
            onUpdateConfig: (nextConfig: VideoEffectsConfigState) => {
              if (this.controller !== null) {
                this.controller.getMeetingEngine().getMediaEffectsController().setVideoEffectConfig(
                  this.toNativeSettingsVideoConfig(nextConfig)
                );
              }
            },
            onResetBeauty: () => {
              this.controller?.getMeetingEngine().getMediaEffectsController().resetBeauty();
            },
            onResetReshape: () => {
              this.controller?.getMeetingEngine().getMediaEffectsController().resetReshape();
            },
            onResetAll: () => {
              this.controller?.getMeetingEngine().getMediaEffectsController().resetAllVideoEffects();
            },
            onSetPluginActive: (pluginId: string, active: boolean) => {
              this.controller?.getMeetingEngine().getMediaEffectsController().setPluginActive(pluginId, active);
            },
            onInspectPluginSchema: (pluginId: string) => {
              this.controller?.getMeetingEngine().getMediaEffectsController().loadSchema(pluginId);
            },
            onUpdateSchemaValue: (path: string, rawValue: string) => {
              this.handleUpdateSettingsVideoSchemaValue(path, rawValue);
            },
            onSwitchCamera: () => {
              this.handleSettingsEffectsSwitchCamera();
            },
            onEnableCamera: () => {
              this.acquireSettingsEffectsPreviewLease();
            },
            onCompareOriginalChanged: (comparing: boolean) => {
              this.handleSettingsCompareOriginalChanged(comparing);
            },
            onRefreshVideoDiagnostics: () => {
              this.controller?.getMeetingEngine().getMediaEffectsController().getVideoEffectDiagnosticsJson();
            },
            onRetryVisionPackDownload: () => {
              this.controller?.getMeetingEngine().getMediaEffectsController().triggerVisionPackDownload();
            },
            onClose: () => {
              this.closeSettingsVideoEffectsSheet();
            }
          })
          .width('100%')
          .height('100%')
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
          onAcceptIncoming: this.handleAcceptIncomingCall,
          onDeclineIncoming: this.handleDeclineIncomingCall,
          onHangupCall: this.handleHangupCall,
          onToggleCallMic: this.handleToggleCallMic,
          onToggleCallSpeaker: this.handleToggleCallSpeaker,
          onToggleCallCamera: this.handleToggleCallCamera
        })
        .width('100%')
        .height('100%')
        .hitTestBehavior(HitTestMode.Transparent)

        this.renderUpdatePrompt()
        this.renderDisconnectNoticeModal()
        this.renderBiometricEnrollModal()
      }

      // Cold-start Obsidian splash (<=350ms hold + 140ms smooth opacity fade)
      if (!this.splashDismissed) {
        Column({ space: 14 }) {
          Stack({ alignContent: Alignment.Center }) {
            Column()
              .width(68)
              .height(68)
              .borderRadius(18)
              .backgroundColor('#FFF1F7F6')
            CohavoraLogoMark({ sizeVp: 46, accessibilityLabel: '' })
          }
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
    .direction(Direction.Ltr)
    .backgroundColor(paletteForMode(this.themeMode).bg)
    .bindSheet($$this.keyPromptVisible, this.renderKeyPrompt(), {
      height: SheetSize.FIT_CONTENT,
      backgroundColor: paletteForMode(this.themeMode).surface,
      onDisappear: this.handleKeyPromptDisappear
    })
  }
}
